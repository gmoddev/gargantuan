// SPDX-License-Identifier: MPL-2.0
// Native adaptation of Fusion's dependency graph; see cmake/notices/Fusion.txt.
#include "gargantuan/reactive/Graph.hpp"

#include <algorithm>
#include <exception>
#include <limits>
#include <list>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gargantuan::reactive {
namespace {
struct IdHash {
    std::size_t operator()(NodeId Id) const {
        return std::hash<std::uint64_t>{}((std::uint64_t(Id.Generation) << 32) | Id.Slot);
    }
};
struct WorkExhausted : std::runtime_error {
    WorkExhausted() : std::runtime_error("[Reactive:Graph] Evaluation work allowance exhausted") {}
};
// Windows production executables use the default 1 MiB native stack. Bound
// recursive callback/preflight frames independently of a caller's work budget;
// Linux's larger native stack is qualified with the existing 512 allowance.
#if defined(_WIN32)
constexpr std::size_t PlatformDepthAllowance = 64;
#else
constexpr std::size_t PlatformDepthAllowance = 512;
#endif
}

struct Graph::Impl {
    enum class Kind { Value, Computed, Observer };
    enum class EntryKind { Node, Scope, Cleanup };
    struct Entry {
        EntryKind Type;
        NodeId Node{};
        ScopeId Scope{};
        Effect Callback;
    };
    using Entries = std::list<Entry>;
    using Edges = std::unordered_map<NodeId, std::uint64_t, IdHash>;
    using NodeSet = std::unordered_set<NodeId, IdHash>;
    // Empty MSVC unordered containers allocate sentinel/bucket storage. Plain
    // values need none until first consumed; retain allocated capacity once used.
    template <typename Container> struct Sparse {
        std::unique_ptr<Container> Data;
        std::size_t *ObjectBytes;
        explicit Sparse(std::size_t &Bytes) : ObjectBytes(&Bytes) {}
        ~Sparse() { if (Data) *ObjectBytes -= sizeof(Container); }
        static const Container &Empty() { static const Container Value; return Value; }
        const Container &View() const { return Data ? *Data : Empty(); }
        auto begin() const { return View().begin(); }
        auto end() const { return View().end(); }
        std::size_t size() const { return Data ? Data->size() : 0; }
        void clear() { if (Data) Data->clear(); }
        Container &Write() {
            if (!Data) { auto New = std::make_unique<Container>(); Data = std::move(New); *ObjectBytes += sizeof(Container); }
            return *Data;
        }
        template<typename T> auto insert(T &&Value) { return Write().insert(std::forward<T>(Value)); }
        template<typename T> std::size_t erase(const T &Key) { return Data ? Data->erase(Key) : 0; }
        void swap(Container &Other) {
            if (!Data && Other.empty()) return;
            Write().swap(Other);
        }
    };
    struct Evaluation {
        Value Result;
        std::exception_ptr Failure;
        bool Exhausted = false;
    };
    struct Node {
        explicit Node(std::size_t &Bytes) : Dependencies(Bytes), Dependents(Bytes), Candidate(Bytes) {}
        NodeId Id{};
        ScopeId Owner{};
        Entries::iterator OwnerEntry;
        bool HasOwnerEntry = false;
        Kind Type = Kind::Value;
        bool Alive = true;
        bool Busy = false;
        bool Dirty = false;
        bool HasValue = false;
        bool Suspended = false;
        bool Force = false;
        Value Cached;
        Compute Processor;
        Effect Callback;
        NodeId Source{};
        Sparse<Edges> Dependencies;
        Sparse<NodeSet> Dependents;
        Sparse<NodeSet> Candidate;
        std::string Error;
        std::uint64_t Revision = 0;
        std::uint64_t Sequence = 0;
        std::uint64_t Attempt = 0;
        std::uint64_t Observed = 0;
        std::uint64_t FlushStamp = 0;
        std::size_t FlushDeliveries = 0;
    };
    struct Scope {
        ScopeId Id{};
        ScopeId Parent{};
        Entries::iterator ParentEntry;
        bool HasParentEntry = false;
        bool Alive = true;
        Entries Tasks;
    };
    template <typename T> struct Slot {
        std::uint32_t Generation = 1;
        std::shared_ptr<T> Record;
    };

    Graph &Owner;
    Equality Similar;
    Diagnostic Report;
    std::size_t AdjacencyObjectBytes = 0;
    std::vector<Slot<Node>> Nodes{1};
    std::vector<Slot<Scope>> Scopes{1};
    std::vector<std::uint32_t> FreeNodes;
    std::vector<std::uint32_t> FreeScopes;
    std::map<std::uint64_t, NodeId> Pending;
    std::vector<std::shared_ptr<Node>> Evaluating;
    Statistics Counters;
    std::size_t EntriesCount = 0;
    std::size_t BatchDepth = 0;
    std::size_t Comparing = 0;
    std::size_t ReadDepth = 0;
    std::size_t EvaluationDepth = 0;
    std::size_t EffectDepth = 0;
    std::uint64_t Epoch = 0;
    std::uint64_t Sequence = 0;
    std::uint64_t Operation = 0;
    std::uint64_t FlushStamp = 0;
    bool Flushing = false;
    bool Stopping = false;
    bool Stopped = false;
    Budget Limits{};
    std::size_t Work = 0;

    Impl(Graph &Value, Equality Equal, Diagnostic Reporter)
        : Owner(Value), Similar(std::move(Equal)), Report(std::move(Reporter)) {
        if (!Similar) throw std::invalid_argument("[Reactive:Graph] Equality policy is required");
    }
    std::shared_ptr<Node> Find(NodeId Id) const {
        if (!Id.IsValid() || Id.Slot >= Nodes.size()) return {};
        const auto &SlotValue = Nodes[Id.Slot];
        return SlotValue.Generation == Id.Generation && SlotValue.Record && SlotValue.Record->Alive ? SlotValue.Record : nullptr;
    }
    std::shared_ptr<Scope> FindScope(ScopeId Id, bool IncludeRetiring = false) const {
        if (!Id.IsValid() || Id.Slot >= Scopes.size()) return {};
        const auto &SlotValue = Scopes[Id.Slot];
        return SlotValue.Generation == Id.Generation && SlotValue.Record &&
            (IncludeRetiring || SlotValue.Record->Alive) ? SlotValue.Record : nullptr;
    }
    void Writable() const {
        if (Stopping || Stopped) throw std::runtime_error("[Reactive:Graph] Runtime is retired");
        if (!Evaluating.empty() || Comparing) throw std::runtime_error("[Reactive:Computed] Mutation and lifetime changes are prohibited during computation/equality");
    }
    void Diagnose(NodeId Id, const std::string &Message) noexcept {
        ++Counters.Failures;
        if (Report) try { Report(Id, std::string_view(Message).substr(0, 2048)); } catch (...) {}
    }
    std::uint64_t Next(std::uint64_t &Counter) {
        if (Counter == std::numeric_limits<std::uint64_t>::max()) throw std::runtime_error("[Reactive:Graph] Monotonic identity exhausted");
        return ++Counter;
    }
    void Charge() {
        if (Flushing && ++Work > Limits.Work) throw WorkExhausted();
    }
    std::size_t DepthAllowance() const { return std::min(Limits.Depth, PlatformDepthAllowance); }
    std::shared_ptr<Scope> Require(ScopeId Id) const {
        auto ScopeValue = FindScope(Id);
        if (!ScopeValue) throw std::runtime_error("[Reactive:Scope] Scope is disposed or belongs to another graph");
        return ScopeValue;
    }
    template <typename T> std::uint32_t Allocate(std::vector<Slot<T>> &Arena, std::vector<std::uint32_t> &Free) {
        if (!Free.empty()) { const auto Index = Free.back(); Free.pop_back(); return Index; }
        if (Arena.size() >= std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("[Reactive:Graph] Handle address space exhausted");
        Arena.emplace_back();
        return static_cast<std::uint32_t>(Arena.size() - 1);
    }
    template <typename T> void Release(std::vector<Slot<T>> &Arena, std::vector<std::uint32_t> &Free, std::uint32_t Index) {
        auto &Value = Arena[Index];
        Value.Record.reset();
        if (Value.Generation != std::numeric_limits<std::uint32_t>::max()) {
            ++Value.Generation;
            Free.push_back(Index);
        }
    }
    NodeId Make(ScopeId ScopeValue, Kind Type) {
        Writable();
        auto ScopeRecord = Require(ScopeValue);
        auto Value = std::make_shared<Node>(AdjacencyObjectBytes);
        Value->Owner = ScopeValue;
        Value->Type = Type;
        Value->Sequence = Next(Sequence);
        const auto Index = Allocate(Nodes, FreeNodes);
        Value->Id = {Index, Nodes[Index].Generation};
        try {
            ScopeRecord->Tasks.push_back({EntryKind::Node, Value->Id, {}, {}});
        } catch (...) { FreeNodes.push_back(Index); throw; }
        Value->OwnerEntry = std::prev(ScopeRecord->Tasks.end());
        Value->HasOwnerEntry = true;
        Nodes[Index].Record = std::move(Value);
        ++Counters.LiveNodes;
        ++EntriesCount;
        return {Index, Nodes[Index].Generation};
    }
    void Queue(const std::shared_ptr<Node> &Value) {
        if (Value->Alive && Value->Type == Kind::Observer && !Value->Suspended)
            Pending.emplace(Value->Sequence, Value->Id);
    }
    void Invalidate(NodeId Id) {
        // Mark on insertion, not after traversal: reconverging paths visit once.
        std::vector<NodeId> Worklist{Id};
        NodeSet Visited;
        Visited.insert(Id);
        for (std::size_t Index = 0; Index < Worklist.size(); ++Index) {
            const auto Source = Find(Worklist[Index]);
            if (!Source) continue;
            for (const auto DependentId : Source->Dependents) {
                ++Counters.EdgeVisits;
                if (Flushing) ++Work;
                const auto Dependent = Find(DependentId);
                if (!Dependent) continue;
                if (Visited.insert(DependentId).second) {
                    if (Dependent->Dirty && Dependent->Error.empty() && Dependent->Type == Kind::Computed) continue;
                    Dependent->Dirty = true;
                    Dependent->Attempt = 0;
                    ++Counters.Invalidated;
                    Queue(Dependent);
                    Worklist.push_back(DependentId);
                }
            }
        }
    }
    bool Equal(const Value &A, const Value &B) {
        ++Comparing;
        try { const bool Result = Similar(A, B); --Comparing; return Result; }
        catch (...) { --Comparing; throw; }
    }
    void ReplaceEdges(const std::shared_ptr<Node> &Value, const NodeSet &New) {
        Edges Replacement;
        Replacement.reserve(New.size());
        for (const auto Id : New) if (const auto Dependency = Find(Id)) Replacement.emplace(Id, Dependency->Revision);
        std::vector<NodeId> Added;
        Added.reserve(Replacement.size());
        try {
            for (const auto &[Id, Revision] : Replacement) {
                const auto Dependency = Find(Id);
                if (Dependency && Dependency->Dependents.insert(Value->Id).second) Added.push_back(Id);
            }
        } catch (...) {
            for (const auto Id : Added) if (const auto Dependency = Find(Id)) Dependency->Dependents.erase(Value->Id);
            throw;
        }
        for (const auto &[Id, Revision] : Value->Dependencies)
            if (!Replacement.contains(Id)) if (const auto Dependency = Find(Id)) Dependency->Dependents.erase(Value->Id);
        Counters.Edges -= Value->Dependencies.size();
        Value->Dependencies.swap(Replacement);
        Counters.Edges += Value->Dependencies.size();
    }
    Evaluation TryEvaluate(const std::shared_ptr<Node> &Value) {
        // Return from the handler before a caller raises the error again.
        // Repeated catch/rethrow through recursive callbacks otherwise retains
        // Windows SEH dispatch frames independently of evaluation stack depth.
        try { return Evaluate(Value); }
        catch (const WorkExhausted &) { return {{}, std::current_exception(), true}; }
        catch (...) { return {{}, std::current_exception(), Flushing && Work > Limits.Work}; }
    }
    Evaluation Evaluate(const std::shared_ptr<Node> &Value) {
        if (EvaluationDepth >= DepthAllowance()) throw std::runtime_error("[Reactive:Computed] Native evaluation depth allowance exceeded");
        struct DepthGuard {
            std::size_t &Depth;
            explicit DepthGuard(std::size_t &Value) : Depth(Value) { ++Depth; }
            ~DepthGuard() { --Depth; }
        } Depth(EvaluationDepth);
        Charge();
        if (!Value || !Value->Alive) throw std::runtime_error("[Reactive:Read] State is disposed");
        if (Value->Type == Kind::Observer) throw std::runtime_error("[Reactive:Read] Observer is not readable state");
        if (Value->Busy) throw std::runtime_error("[Reactive:Computed] Dependency cycle at node " + std::to_string(Value->Id.Slot));
        if (Value->Type == Kind::Value) return {Value->Cached, {}};
        if (!Value->Dirty && Value->HasValue && Value->Error.empty()) return {Value->Cached, {}};
        if (Value->Attempt == Operation && !Value->Error.empty()) throw std::runtime_error(Value->Error);
        if (Evaluating.size() >= DepthAllowance()) throw std::runtime_error("[Reactive:Computed] Native evaluation depth allowance exceeded");
        bool NeedsCompute = Value->Force || !Value->HasValue || !Value->Error.empty();
        Value->Busy = true;
        try {
            for (const auto &[Id, Revision] : Value->Dependencies) {
                Charge(); ++Counters.EdgeVisits;
                const auto Dependency = Find(Id);
                if (!Dependency) { NeedsCompute = true; continue; }
                const auto DependencyResult = TryEvaluate(Dependency);
                if (DependencyResult.Failure) {
                    if (DependencyResult.Exhausted) {
                        Value->Busy = false; Value->Dirty = true; Value->Candidate.clear();
                        return DependencyResult;
                    }
                    NeedsCompute = true; continue;
                }
                NeedsCompute = NeedsCompute || Dependency->Revision != Revision;
            }
            if (!NeedsCompute) {
                Value->Busy = false;
                Value->Dirty = false;
                return {Value->Cached, {}};
            }
            Value->Attempt = Operation;
            Value->Candidate.clear();
            Evaluating.push_back(Value);
            Value->Busy = true;
            ++Counters.Evaluations;
            const auto Processor = Value->Processor;
            auto Result = Processor(Owner, Value->Id);
            // Lua pcall can catch a rejected nested read. The operational
            // allowance remains exhausted even if the processor returns.
            if (Flushing && Work > Limits.Work) throw WorkExhausted();
            if (!Value->Alive) throw std::runtime_error("[Reactive:Computed] State retired during evaluation");
            const bool Changed = !Value->HasValue || !Equal(Value->Cached, Result);
            if (Flushing && Work > Limits.Work) throw WorkExhausted();
            ReplaceEdges(Value, Value->Candidate.View());
            if (Changed) { Value->Cached = std::move(Result); Value->Revision = Next(Epoch); }
            Value->HasValue = true;
            Value->Dirty = false;
            Value->Force = false;
            Value->Error.clear();
            Value->Candidate.clear();
            Value->Busy = false;
            Evaluating.pop_back();
            return {Value->Cached, {}};
        } catch (const WorkExhausted &) {
            if (!Evaluating.empty() && Evaluating.back() == Value) Evaluating.pop_back();
            Value->Candidate.clear();
            Value->Busy = false;
            Value->Dirty = true;
            return {{}, std::current_exception(), true};
        } catch (const std::exception &Error) {
            if (!Evaluating.empty() && Evaluating.back() == Value) Evaluating.pop_back();
            Value->Busy = false;
            Value->Dirty = true;
            Value->Force = true;
            if (Flushing && Work > Limits.Work) {
                Value->Candidate.clear(); Value->Busy = false; Value->Dirty = true;
                return {{}, std::current_exception(), true};
            }
            if (Value->Alive) {
                try {
                    NodeSet Recovery = Value->Candidate.View();
                    for (const auto &[Id, Revision] : Value->Dependencies) Recovery.insert(Id);
                    ReplaceEdges(Value, Recovery);
                } catch (...) {}
                try {
                    Value->Error = std::string("[Reactive:Computed] Node ") + std::to_string(Value->Id.Slot) + ": " +
                        std::string(std::string_view(Error.what()).substr(0, 1800));
                } catch (...) {}
                Value->Attempt = Operation;
            }
            Value->Candidate.clear();
            Value->Busy = false;
            return {{}, std::current_exception(), false};
        } catch (...) {
            if (!Evaluating.empty() && Evaluating.back() == Value) Evaluating.pop_back();
            Value->Busy = false; Value->Dirty = true; Value->Force = true;
            if (Flushing && Work > Limits.Work) { Value->Candidate.clear(); return {{}, std::current_exception(), true}; }
            try {
                NodeSet Recovery = Value->Candidate.View();
                for (const auto &[Id, Revision] : Value->Dependencies) Recovery.insert(Id);
                ReplaceEdges(Value, Recovery);
                Value->Error = "[Reactive:Computed] Unknown processor error";
            } catch (...) {}
            Value->Candidate.clear(); Value->Attempt = Operation;
            return {{}, std::make_exception_ptr(std::runtime_error("[Reactive:Computed] Unknown processor error")), false};
        }
    }
    void Retire(NodeId Id) {
        auto Value = Find(Id);
        if (!Value) return;
        // Wake consumers while reverse edges still exist. A fresh conditional
        // processor may recover by no longer reading the retired dependency.
        Invalidate(Id);
        Value->Alive = false;
        Pending.erase(Value->Sequence);
        for (const auto &[DependencyId, Revision] : Value->Dependencies)
            if (auto Dependency = Find(DependencyId)) Dependency->Dependents.erase(Id);
        Counters.Edges -= Value->Dependencies.size();
        Value->Dependencies.clear();
        for (const auto DependentId : Value->Dependents) {
            if (auto Dependent = Find(DependentId)) {
                if (Dependent->Dependencies.erase(Id)) --Counters.Edges;
                Dependent->Dirty = true;
                Dependent->Force = true;
                Dependent->Attempt = 0;
                if (Dependent->Type == Kind::Observer) Retire(DependentId);
            }
        }
        Value->Dependents.clear();
        if (Value->HasOwnerEntry) if (auto ScopeValue = FindScope(Value->Owner, true)) {
            ScopeValue->Tasks.erase(Value->OwnerEntry); --EntriesCount;
        }
        Value->HasOwnerEntry = false;
        Value->Processor = {};
        Value->Callback = {};
        Value->Cached.reset();
        --Counters.LiveNodes;
        Release(Nodes, FreeNodes, Id.Slot);
    }
    void Retire(ScopeId Id) {
        auto ScopeValue = FindScope(Id);
        if (!ScopeValue) return;
        ScopeValue->Alive = false;
        if (ScopeValue->HasParentEntry) if (auto Parent = FindScope(ScopeValue->Parent, true)) {
            Parent->Tasks.erase(ScopeValue->ParentEntry); --EntriesCount;
        }
        ScopeValue->HasParentEntry = false;
        std::vector<std::shared_ptr<Scope>> Stack{ScopeValue};
        while (!Stack.empty()) {
            auto Current = Stack.back();
            if (Current->Tasks.empty()) {
                --Counters.LiveScopes;
                Release(Scopes, FreeScopes, Current->Id.Slot);
                Stack.pop_back();
                continue;
            }
            auto Task = std::move(Current->Tasks.back());
            Current->Tasks.pop_back(); --EntriesCount;
            if (Task.Type == EntryKind::Node) {
                if (auto NodeValue = Find(Task.Node)) { NodeValue->HasOwnerEntry = false; Retire(Task.Node); }
            } else if (Task.Type == EntryKind::Scope) {
                if (auto Child = FindScope(Task.Scope)) {
                    Child->Alive = false; Child->HasParentEntry = false; Stack.push_back(Child);
                }
            } else if (Task.Callback) {
                try { Task.Callback(); }
                catch (const std::exception &Error) { Diagnose({}, std::string("[Reactive:Cleanup] ") + std::string(std::string_view(Error.what()).substr(0, 1800))); }
                catch (...) { Diagnose({}, "[Reactive:Cleanup] Unknown cleanup error"); }
            }
        }
    }
    bool EffectNow(const std::shared_ptr<Node> &Value, bool Initial) {
        if (!Value || !Value->Alive || Value->Suspended || Value->Type != Kind::Observer) return false;
        auto Source = Find(Value->Source);
        if (!Source) { Retire(Value->Id); return false; }
        const auto Result = TryEvaluate(Source);
        if (Result.Exhausted) throw WorkExhausted();
        if (Result.Failure) std::rethrow_exception(Result.Failure);
        if (!Initial && Source->Revision == Value->Observed) { Value->Dirty = false; return false; }
        Charge();
        if (EffectDepth >= DepthAllowance()) throw std::runtime_error("[Reactive:Observer] Native reentrant delivery depth allowance exceeded");
        Value->Observed = Source->Revision;
        Value->Dirty = false;
        const auto Callback = Value->Callback;
        ++Counters.Effects;
        struct EffectGuard {
            std::size_t &Depth;
            explicit EffectGuard(std::size_t &Value) : Depth(Value) { ++Depth; }
            ~EffectGuard() { --Depth; }
        } Depth(EffectDepth);
        try { Callback(); return true; }
        catch (const std::exception &Error) { Value->Suspended = true; Pending.erase(Value->Sequence); Diagnose(Value->Id, std::string("[Reactive:Observer] ") + std::string(std::string_view(Error.what()).substr(0, 1800))); }
        catch (...) { Value->Suspended = true; Pending.erase(Value->Sequence); Diagnose(Value->Id, "[Reactive:Observer] Unknown callback error"); }
        return false;
    }
};

Graph::Graph(Equality Similar, Diagnostic Report) : State(std::make_unique<Impl>(*this, std::move(Similar), std::move(Report))) {}
Graph::~Graph() { try { Shutdown(); } catch (...) {} }
ScopeId Graph::CreateScope(ScopeId Parent) {
    auto &S = *State; S.Writable();
    auto ParentValue = Parent.IsValid() ? S.Require(Parent) : nullptr;
    auto Value = std::make_shared<Impl::Scope>();
    const auto Index = S.Allocate(S.Scopes, S.FreeScopes);
    Value->Id = {Index, S.Scopes[Index].Generation}; Value->Parent = Parent;
    if (ParentValue) {
        try { ParentValue->Tasks.push_back({Impl::EntryKind::Scope, {}, Value->Id, {}}); }
        catch (...) { S.FreeScopes.push_back(Index); throw; }
        Value->ParentEntry = std::prev(ParentValue->Tasks.end()); Value->HasParentEntry = true; ++S.EntriesCount;
    }
    S.Scopes[Index].Record = Value; ++S.Counters.LiveScopes;
    return Value->Id;
}
void Graph::OnCleanup(ScopeId Scope, Effect Cleanup) {
    auto &S = *State; S.Writable();
    if (!Cleanup) throw std::invalid_argument("[Reactive:Scope] Cleanup callback is required");
    S.Require(Scope)->Tasks.push_back({Impl::EntryKind::Cleanup, {}, {}, std::move(Cleanup)}); ++S.EntriesCount;
}
NodeId Graph::CreateValue(ScopeId Scope, Value Initial) {
    auto &S = *State; auto Id = S.Make(Scope, Impl::Kind::Value); auto Value = S.Find(Id);
    Value->Cached = std::move(Initial); Value->HasValue = true; Value->Revision = S.Next(S.Epoch);
    return Id;
}
NodeId Graph::CreateComputed(ScopeId Scope, Compute Processor) {
    if (!Processor) throw std::invalid_argument("[Reactive:Computed] Processor is required");
    auto &S = *State; auto Id = S.Make(Scope, Impl::Kind::Computed); auto Value = S.Find(Id);
    Value->Processor = std::move(Processor); Value->Dirty = true;
    return Id;
}
NodeId Graph::Observe(ScopeId Scope, NodeId Source, Effect Callback) {
    auto &S = *State; S.Writable();
    S.Require(Scope);
    if (!Callback) throw std::invalid_argument("[Reactive:Observer] Callback is required");
    Read(Source, false);
    auto Dependency = S.Find(Source);
    auto Id = S.Make(Scope, Impl::Kind::Observer); auto Value = S.Find(Id);
    Value->Source = Source; Value->Callback = std::move(Callback); Value->Observed = Dependency->Revision;
    try { Impl::NodeSet Dependencies{Source}; S.ReplaceEdges(Value, Dependencies); }
    catch (...) { S.Retire(Id); throw; }
    return Id;
}
Value Graph::Read(NodeId Id, bool Track) {
    auto &S = *State;
    if (S.Stopped) throw std::runtime_error("[Reactive:Read] Runtime is retired");
    if (!S.ReadDepth && !S.Flushing && !S.EvaluationDepth) { S.Next(S.Operation); S.Limits = Budget{}; }
    if (Track && !S.Evaluating.empty()) S.Evaluating.back()->Candidate.insert(Id);
    struct ReadGuard {
        std::size_t &Depth;
        explicit ReadGuard(std::size_t &Value) : Depth(Value) { ++Depth; }
        ~ReadGuard() { --Depth; }
    } Depth(S.ReadDepth);
    ++S.Counters.Reads;
    auto Result = S.TryEvaluate(S.Find(Id));
    if (Result.Exhausted) throw WorkExhausted();
    if (Result.Failure) std::rethrow_exception(Result.Failure);
    return std::move(Result.Result);
}
bool Graph::Set(NodeId Id, Value NewValue) {
    auto &S = *State; S.Writable();
    auto Value = S.Find(Id);
    if (!Value || Value->Type != Impl::Kind::Value) throw std::runtime_error("[Reactive:Set] Live writable Value required");
    if (S.Equal(Value->Cached, NewValue)) return false;
    Value->Cached = std::move(NewValue); Value->Revision = S.Next(S.Epoch); ++S.Counters.Writes;
    S.Invalidate(Id);
    return true;
}
void Graph::Invalidate(NodeId Id) {
    auto &S = *State; S.Writable();
    auto Value = S.Find(Id);
    if (!Value || Value->Type != Impl::Kind::Computed)
        throw std::runtime_error("[Reactive:Source] Live computed source required");
    Value->Dirty = true; Value->Force = true; Value->Attempt = 0;
    S.Invalidate(Id);
}
void Graph::Destroy(NodeId Id) { if (State->Find(Id)) { State->Writable(); State->Retire(Id); } }
void Graph::Destroy(ScopeId Id) { if (State->FindScope(Id)) { State->Writable(); State->Retire(Id); } }
void Graph::BeginBatch() { State->Writable(); ++State->BatchDepth; }
void Graph::EndBatch() {
    if (!State->BatchDepth) throw std::runtime_error("[Reactive:Batch] Unbalanced batch exit");
    --State->BatchDepth;
}
bool Graph::Deliver(NodeId Id) {
    auto &S = *State; S.Writable();
    if (!S.Flushing && !S.EffectDepth) S.Limits = Budget{};
    S.Next(S.Operation);
    try { return S.EffectNow(S.Find(Id), true); }
    catch (const std::exception &Error) { S.Diagnose(Id, Error.what()); return false; }
}
Graph::FlushResult Graph::Flush() { return Flush(Budget{}); }
Graph::FlushResult Graph::Flush(Budget Limits) {
    auto &S = *State; FlushResult Result;
    if (S.Stopped || S.Stopping || S.BatchDepth || S.Flushing || S.Pending.empty()) { Result.Pending = S.Pending.size(); return Result; }
    if (!Limits.Work || !Limits.Waves || !Limits.Depth) throw std::invalid_argument("[Reactive:Flush] Positive work, feedback and depth allowances required");
    S.Limits = Limits; S.Work = 0; S.Flushing = true; S.Next(S.FlushStamp); S.Next(S.Operation);
    try {
        while (!S.Pending.empty()) {
            const auto [Sequence, Id] = *S.Pending.begin();
            S.Pending.erase(S.Pending.begin());
            auto Value = S.Find(Id);
            if (!Value || Value->Suspended) continue;
            if (Value->FlushStamp != S.FlushStamp) { Value->FlushStamp = S.FlushStamp; Value->FlushDeliveries = 0; }
            if (Value->FlushDeliveries >= Limits.Waves) {
                Value->Suspended = true;
                S.Diagnose(Id, "[Reactive:Observer] Repeated feedback suspended this observer");
                continue;
            }
            try {
                if (S.EffectNow(Value, false)) { ++Result.Delivered; ++Value->FlushDeliveries; }
            } catch (const WorkExhausted &) {
                S.Queue(Value); Result.Exhausted = true; ++S.Counters.Exhaustions; break;
            } catch (const std::exception &Error) { S.Diagnose(Id, Error.what()); }
            if (S.Work >= Limits.Work) { Result.Exhausted = !S.Pending.empty(); if (Result.Exhausted) ++S.Counters.Exhaustions; break; }
            S.Next(S.Operation);
        }
    } catch (...) { S.Flushing = false; throw; }
    S.Flushing = false;
    Result.Work = S.Work; Result.Pending = S.Pending.size();
    return Result;
}
void Graph::Shutdown() {
    auto &S = *State;
    if (S.Stopped || S.Stopping) return;
    S.Stopping = true;
    for (std::size_t I = 1; I < S.Scopes.size(); ++I)
        if (S.Scopes[I].Record && S.Scopes[I].Record->Alive) S.Retire(S.Scopes[I].Record->Id);
    S.Pending.clear(); S.Stopped = true;
}
bool Graph::IsLive(NodeId Id) const { return bool(State->Find(Id)); }
bool Graph::IsLive(ScopeId Id) const { return bool(State->FindScope(Id)); }
bool Graph::IsComputing() const { return !State->Evaluating.empty() || State->Comparing; }
Graph::Statistics Graph::Stats() const {
    const auto &S = *State; auto Result = S.Counters;
    Result.Pending = S.Pending.size(); Result.NodeCapacity = S.Nodes.capacity(); Result.ScopeCapacity = S.Scopes.capacity();
    Result.EstimatedNativeBytes = sizeof(Impl) + S.AdjacencyObjectBytes + S.Nodes.capacity() * sizeof(Impl::Slot<Impl::Node>) +
        S.Scopes.capacity() * sizeof(Impl::Slot<Impl::Scope>) + S.FreeNodes.capacity() * sizeof(std::uint32_t) +
        S.FreeScopes.capacity() * sizeof(std::uint32_t) + Result.LiveNodes * sizeof(Impl::Node) +
        Result.LiveScopes * sizeof(Impl::Scope) + S.EntriesCount * (sizeof(Impl::Entry) + 2 * sizeof(void *)) +
        Result.Edges * (sizeof(NodeId) + sizeof(std::uint64_t) + 5 * sizeof(void *)) +
        Result.Pending * (sizeof(std::uint64_t) + sizeof(NodeId) + 4 * sizeof(void *));
    return Result;
}
}
