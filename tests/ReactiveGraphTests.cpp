// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/reactive/Graph.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gargantuan::reactive;
Value Number(int Value) { return std::make_shared<const int>(Value); }
int Integer(const Value &Value) { return *std::static_pointer_cast<const int>(Value); }
bool Equal(const Value &A, const Value &B) { return !A || !B ? A == B : Integer(A) == Integer(B); }
void Check(bool Condition, const char *Message) { if (!Condition) throw std::runtime_error(Message); }
template <typename F> void Reject(F Action, const char *Message) {
    bool Failed = false;
    try { Action(); } catch (const std::exception &) { Failed = true; }
    Check(Failed, Message);
}

void LazyDiamondAndEquality() {
    Graph GraphValue(Equal);
    auto Scope = GraphValue.CreateScope();
    auto Source = GraphValue.CreateValue(Scope, Number(1));
    int LeftCalls = 0, RightCalls = 0, SumCalls = 0, Deliveries = 0, Last = 0;
    auto Left = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { ++LeftCalls; return Number(Integer(Graph.Read(Source)) + 1); });
    auto Right = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { ++RightCalls; return Number(Integer(Graph.Read(Source)) * 2); });
    auto Sum = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { ++SumCalls; return Number(Integer(Graph.Read(Left)) + Integer(Graph.Read(Right))); });
    Check(!LeftCalls && !RightCalls && !SumCalls, "unobserved computations remain lazy");
    auto Observer = GraphValue.Observe(Scope, Sum, [&] { ++Deliveries; Last = Integer(GraphValue.PeekRead(Sum)); });
    Check(LeftCalls == 1 && RightCalls == 1 && SumCalls == 1 && !Deliveries, "observer eagerly establishes source without delivering OnChange");
    Check(!GraphValue.Set(Source, Number(1)), "equivalent assignment suppresses invalidation");
    GraphValue.Set(Source, Number(2));
    Check(!Deliveries, "set queues effects instead of entering them");
    GraphValue.Flush();
    Check(Deliveries == 1 && Last == 7 && LeftCalls == 2 && RightCalls == 2 && SumCalls == 2, "diamond has one coherent delivery and evaluation per affected computation");
    GraphValue.BeginBatch(); GraphValue.BeginBatch();
    GraphValue.Set(Source, Number(3)); GraphValue.Set(Source, Number(4));
    Check(Integer(GraphValue.PeekRead(Sum)) == 13 && Deliveries == 1, "batch reads see writes synchronously");
    Check(GraphValue.Flush().Delivered == 0, "effects do not flush inside a batch");
    GraphValue.EndBatch(); GraphValue.EndBatch(); GraphValue.Flush();
    Check(Deliveries == 2 && Last == 13, "outer batch leaves one final source delivery");
    GraphValue.Deliver(Observer); Check(Deliveries == 3, "explicit OnBind delivery runs initially");
    auto Parity = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(Source)) % 2); });
    int ParityCalls = 0;
    auto ParityObserver = GraphValue.Observe(Scope, Parity, [&] { ++ParityCalls; });
    (void)ParityObserver;
    GraphValue.Set(Source, Number(6)); GraphValue.Flush();
    Check(ParityCalls == 0, "equal computed output suppresses the effect");
    GraphValue.Destroy(Scope);
    Check(!GraphValue.Stats().LiveNodes && !GraphValue.Stats().Edges && !GraphValue.Stats().Pending, "scope cleanup retires diamond and pending edges");
}

void DynamicAndFailedEdges() {
    Graph GraphValue(Equal);
    auto Scope = GraphValue.CreateScope();
    auto BranchScope = GraphValue.CreateScope(Scope);
    auto Selector = GraphValue.CreateValue(Scope, Number(0));
    auto Left = GraphValue.CreateValue(Scope, Number(5));
    auto Right = GraphValue.CreateValue(BranchScope, Number(-1));
    int Calls = 0, Effects = 0;
    auto Derived = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) {
        ++Calls;
        const auto Selected = Integer(Graph.Read(Selector)) ? Right : Left;
        const auto Result = Integer(Graph.Read(Selected));
        if (Result < 0) throw std::runtime_error("candidate rejected");
        return Number(Result);
    });
    GraphValue.Observe(Scope, Derived, [&] { ++Effects; });
    Check(Integer(GraphValue.PeekRead(Derived)) == 5 && Calls == 1, "initial lazy cache is reused");
    GraphValue.Set(Right, Number(-2)); GraphValue.Flush();
    Check(Calls == 1 && !Effects, "unused branch does no work");
    GraphValue.Set(Selector, Number(1)); GraphValue.Flush();
    Check(Calls == 2 && !Effects, "failed candidate does not publish an effect");
    Reject([&] { GraphValue.PeekRead(Derived); }, "failed read is distinct from successful nil");
    GraphValue.Set(Right, Number(9)); GraphValue.Flush();
    Check(Integer(GraphValue.PeekRead(Derived)) == 9 && Effects == 1, "attempted dependency can recover a failed computation");
    const auto Before = Calls;
    GraphValue.Set(Left, Number(7)); GraphValue.Flush();
    Check(Calls == Before, "successful replacement drops the old branch edge");
    GraphValue.Destroy(BranchScope);
    Reject([&] { GraphValue.PeekRead(Derived); }, "retired sole selected input cannot return a fresh stale cache");
    GraphValue.Set(Selector, Number(0)); GraphValue.Flush();
    Check(Integer(GraphValue.PeekRead(Derived)) == 7 && Effects == 2, "branch switch recovers away from a retired dependency");
    auto Nil = GraphValue.CreateComputed(Scope, [](Graph &, NodeId) { return Value{}; });
    Check(!GraphValue.PeekRead(Nil), "successful nil has a normal cached result");
    auto InitialFailure = GraphValue.CreateComputed(Scope, [](Graph &, NodeId) -> Value { throw std::runtime_error("no result"); });
    Reject([&] { GraphValue.PeekRead(InitialFailure); }, "initial failed node throws instead of returning nil");
}

void CyclesPurityAndDepth() {
    Graph GraphValue(Equal);
    auto Scope = GraphValue.CreateScope();
    auto Selector = GraphValue.CreateValue(Scope, Number(1));
    NodeId Self;
    Self = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) {
        return Integer(Graph.Read(Selector)) ? Graph.Read(Self) : Number(3);
    });
    Reject([&] { GraphValue.PeekRead(Self); }, "direct cycle is rejected");
    GraphValue.Set(Selector, Number(0));
    Check(Integer(GraphValue.PeekRead(Self)) == 3, "dynamic cycle recovers after condition change");
    auto Mutation = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { Graph.Set(Selector, Number(1)); return Number(0); });
    Reject([&] { GraphValue.PeekRead(Mutation); }, "computation cannot write reactive state");
    auto Creation = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { Graph.CreateValue(Scope, Number(0)); return Number(0); });
    Reject([&] { GraphValue.PeekRead(Creation); }, "computation cannot create lifetime resources");
    auto Retirement = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { Graph.Destroy(Scope); return Number(0); });
    Reject([&] { GraphValue.PeekRead(Retirement); }, "computation cannot retire scope lifetime");
    auto Source = GraphValue.CreateValue(Scope, Number(1));
    NodeId Chain = Source;
    for (int Index = 0; Index < 32; ++Index) {
        const auto Previous = Chain;
        Chain = GraphValue.CreateComputed(Scope, [Previous](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(Previous)) + 1); });
    }
    std::cout << "[Reactive:NativeGraph] BEGIN DepthLazy32" << std::endl;
    Check(Integer(GraphValue.PeekRead(Chain)) == 33, "native practical deep chain initially evaluates");
    std::cout << "[Reactive:NativeGraph] BEGIN DepthKnown32" << std::endl;
    GraphValue.Set(Source, Number(2));
    Check(Integer(GraphValue.PeekRead(Chain)) == 34, "known old dependency chain reevaluates safely");
    auto DeepSource = GraphValue.CreateValue(Scope, Number(1));
    NodeId Cold = DeepSource, Warm = DeepSource;
    for (int Index = 0; Index < 600; ++Index) {
        const auto PreviousCold = Cold, PreviousWarm = Warm;
        Cold = GraphValue.CreateComputed(Scope, [PreviousCold](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(PreviousCold)) + 1); });
        Warm = GraphValue.CreateComputed(Scope, [PreviousWarm](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(PreviousWarm)) + 1); });
        // Each predecessor is cached, allowing an arbitrarily long retained
        // graph to be constructed without a deep active evaluation stack.
        Check(Integer(GraphValue.PeekRead(Warm)) == Index + 2, "incremental warming establishes known dependencies");
    }
    std::cout << "[Reactive:NativeGraph] BEGIN DepthLazyRejected" << std::endl;
    Reject([&] { GraphValue.PeekRead(Cold); }, "cold over-depth chain rejects before native stack overflow");
    std::cout << "[Reactive:NativeGraph] PASS DepthLazyRejected" << std::endl;
    GraphValue.Set(DeepSource, Number(2));
    std::cout << "[Reactive:NativeGraph] BEGIN DepthKnownRejected" << std::endl;
    Reject([&] { GraphValue.PeekRead(Warm); }, "known old-dependency chain rejects before native stack overflow");
    std::cout << "[Reactive:NativeGraph] BEGIN DepthRecovery" << std::endl;
    GraphValue.Set(Source, Number(3));
    Check(Integer(GraphValue.PeekRead(Chain)) == 35, "depth rejection leaves unrelated graph evaluation reusable");
    std::cout << "[Reactive:NativeGraph] BEGIN DepthTeardown" << std::endl;
    GraphValue.Destroy(Scope);
    Check(!GraphValue.Stats().LiveNodes && !GraphValue.Stats().Edges, "cycle/depth failures do not poison lifetime teardown");
}

void WorkFeedbackAndRetirement() {
    std::vector<std::string> Diagnostics;
    Graph GraphValue(Equal, [&](NodeId, std::string_view Message) { Diagnostics.emplace_back(Message); });
    auto Scope = GraphValue.CreateScope();
    auto Source = GraphValue.CreateValue(Scope, Number(0));
    int Seen = 0;
    auto Derived = GraphValue.CreateComputed(Scope, [Source](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(Source)) + 1); });
    GraphValue.Observe(Scope, Derived, [&] { ++Seen; });
    GraphValue.Set(Source, Number(1));
    auto Limited = GraphValue.Flush({1, 64, 512});
    Check(Limited.Exhausted && Limited.Pending && !Seen, "work exhaustion preserves pending effect and coherent prior sink");
    GraphValue.Flush(); Check(Seen == 1, "pending closure completes with another eligible flush");
    auto RecoverySource = GraphValue.CreateValue(Scope, Number(1));
    auto Recovery = GraphValue.CreateComputed(Scope, [RecoverySource](Graph &Graph, NodeId) {
        const int Current = Integer(Graph.Read(RecoverySource));
        if (Current < 0) throw std::runtime_error("recover inside one effect");
        return Number(Current);
    });
    GraphValue.PeekRead(Recovery);
    auto Trigger = GraphValue.CreateValue(Scope, Number(0));
    int Recovered = 0;
    GraphValue.Observe(Scope, Trigger, [&] {
        GraphValue.Set(RecoverySource, Number(-1));
        Reject([&] { GraphValue.PeekRead(Recovery); }, "first read fails inside an effect");
        GraphValue.Set(RecoverySource, Number(2));
        Recovered = Integer(GraphValue.PeekRead(Recovery));
    });
    GraphValue.Set(Trigger, Number(1)); GraphValue.Flush();
    Check(Recovered == 2, "changed dependency permits immediate error recovery within the same effect operation");
    auto Feedback = GraphValue.Observe(Scope, Source, [&] { GraphValue.Set(Source, Number(Integer(GraphValue.PeekRead(Source)) + 1)); });
    GraphValue.Set(Source, Number(2)); GraphValue.Flush({65536, 4, 512});
    Check(GraphValue.Stats().Pending == 0 && !Diagnostics.empty(), "repeated feedback suspends its offending observer");
    GraphValue.Destroy(Feedback);
    auto Short = GraphValue.CreateScope(Scope);
    auto ShortSource = GraphValue.CreateValue(Short, Number(1));
    auto DirectObserver = GraphValue.Observe(Scope, ShortSource, [] {});
    GraphValue.Destroy(Short);
    Check(!GraphValue.IsLive(DirectObserver), "source retirement immediately releases direct observer records");
    auto Destroyer = GraphValue.Observe(Scope, Source, [&] { GraphValue.Destroy(Scope); });
    (void)Destroyer;
    GraphValue.Set(Source, Number(9)); GraphValue.Flush();
    Check(!GraphValue.IsLive(Scope) && !GraphValue.Stats().LiveNodes && !GraphValue.Stats().Pending,
        "scope disposal during delivery cannot invoke freed callbacks");
    GraphValue.Shutdown(); GraphValue.Destroy(Scope);
}

void CaughtWorkCannotPublish() {
    {
        Graph GraphValue(Equal);
        auto Scope = GraphValue.CreateScope();
        auto Source = GraphValue.CreateValue(Scope, Number(0));
        auto Scratch = GraphValue.CreateValue(Scope, Number(5));
        bool Probe = false;
        int Caught = 0, Seen = 0, Last = 0;
        auto Derived = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) {
            const int Current = Integer(Graph.Read(Source));
            if (Probe) {
                try { for (int Index = 0; Index < 8; ++Index) Graph.PeekRead(Scratch); }
                catch (const std::exception &) { ++Caught; return Number(-999); }
            }
            return Number(Current);
        });
        GraphValue.Observe(Scope, Derived, [&] { ++Seen; Last = Integer(GraphValue.PeekRead(Derived)); });
        GraphValue.Set(Source, Number(1)); Probe = true;
        const auto Limited = GraphValue.Flush({4, 64, 512});
        Check(Caught == 1 && Limited.Exhausted && Limited.Pending && !Seen,
            "caught nested read exhaustion cannot publish a fallback result");
        GraphValue.Flush();
        Check(Seen == 1 && Last == 1, "next flush reevaluates the complete processor after a caught work rejection");
    }
    {
        Graph *Owner = nullptr;
        NodeId Scratch;
        bool Probe = false;
        int Caught = 0;
        Graph GraphValue([&](const Value &A, const Value &B) {
            if (Probe) {
                try { Owner->PeekRead(Scratch); }
                catch (const std::exception &) { ++Caught; return true; }
            }
            return Equal(A, B);
        });
        Owner = &GraphValue;
        auto Scope = GraphValue.CreateScope();
        auto Source = GraphValue.CreateValue(Scope, Number(0));
        Scratch = GraphValue.CreateValue(Scope, Number(5));
        auto Derived = GraphValue.CreateComputed(Scope, [&](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(Source)) + 100); });
        int Seen = 0, Last = 0;
        GraphValue.Observe(Scope, Derived, [&] { ++Seen; Last = Integer(GraphValue.PeekRead(Derived)); });
        GraphValue.Set(Source, Number(1)); Probe = true;
        const auto Limited = GraphValue.Flush({4, 64, 512});
        Check(Caught == 1 && Limited.Exhausted && Limited.Pending && !Seen,
            "caught equality read exhaustion cannot suppress a changed result");
        GraphValue.Flush();
        Check(Seen == 1 && Last == 101, "equality is retried under the next complete work allowance");
    }
}

void ScaleAndOrderedCleanup() {
    Graph GraphValue(Equal);
    auto Root = GraphValue.CreateScope();
    std::vector<NodeId> Retained;
    Retained.reserve(100000);
    for (int Index = 0; Index < 100000; ++Index) Retained.push_back(GraphValue.CreateValue(Root, Number(Index)));
    const auto Before = GraphValue.Stats();
    for (int Step = 0; Step < 100; ++Step) Check(GraphValue.Flush().Work == 0, "inactive graph has no scheduled scanning");
    Check(GraphValue.Stats().EdgeVisits == Before.EdgeVisits && GraphValue.Stats().Evaluations == Before.Evaluations,
        "inactive populations do not evaluate or visit edges");
    auto Parent = GraphValue.CreateScope(Root);
    for (int Index = 0; Index < 10000; ++Index) Parent = GraphValue.CreateScope(Parent);
    std::vector<int> Cleanup;
    GraphValue.OnCleanup(Root, [&] { Cleanup.push_back(1); });
    GraphValue.OnCleanup(Root, [&] { Cleanup.push_back(2); throw std::runtime_error("cleanup control"); });
    GraphValue.OnCleanup(Root, [&] { Cleanup.push_back(3); });
    GraphValue.Destroy(Root);
    Check(Cleanup == std::vector<int>({3, 2, 1}), "reverse cleanup continues after one callback error");
    Check(!GraphValue.Stats().LiveNodes && !GraphValue.Stats().LiveScopes && !GraphValue.Stats().Edges && !GraphValue.Stats().Pending,
        "large scope retirement releases native payload/callback ownership");
    auto NewRoot = GraphValue.CreateScope();
    auto NewValue = GraphValue.CreateValue(NewRoot, Number(8));
    Check(!GraphValue.IsLive(Retained.back()), "reused slots never resolve retired generation handles");
    Check(Integer(GraphValue.PeekRead(NewValue)) == 8, "arena remains reusable after full retirement");
    GraphValue.Shutdown();
}
}

void ExternalSourceInvalidation() {
    Graph G(Equal); auto Scope = G.CreateScope();
    int External = 1, Computes = 0, Effects = 0;
    auto Source = G.CreateComputed(Scope, [&](Graph &, NodeId) { ++Computes; return Number(External); });
    auto Derived = G.CreateComputed(Scope, [Source](Graph &Graph, NodeId) { return Number(Integer(Graph.Read(Source)) * 2); });
    G.Observe(Scope, Derived, [&] { ++Effects; });
    Check(Computes == 1, "external source starts demanded");
    External = 2; G.Invalidate(Source); G.Invalidate(Source);
    Check(Computes == 1 && !Effects, "external invalidation does not execute processors or effects");
    Check(Integer(G.PeekRead(Derived)) == 4 && Computes == 2, "demanded read observes latest external value");
    G.Flush(); Check(Effects == 1, "external source invalidations coalesce");
    G.Invalidate(Source); G.Flush(); Check(Effects == 1, "unchanged external results suppress sinks");
    G.Destroy(Scope); Check(!G.Stats().LiveNodes, "external source retires normally");
}
int main() {
    try {
        const auto Run = [](const char *Name, void (*Test)()) {
            std::cout << "[Reactive:NativeGraph] BEGIN " << Name << std::endl;
            Test();
            std::cout << "[Reactive:NativeGraph] PASS " << Name << std::endl;
        };
        Run("LazyDiamondAndEquality", LazyDiamondAndEquality);
        Run("DynamicAndFailedEdges", DynamicAndFailedEdges);
        Run("CyclesPurityAndDepth", CyclesPurityAndDepth);
        Run("WorkFeedbackAndRetirement", WorkFeedbackAndRetirement);
        Run("CaughtWorkCannotPublish", CaughtWorkCannotPublish);
        Run("ScaleAndOrderedCleanup", ScaleAndOrderedCleanup);
        Run("ExternalSourceInvalidation", ExternalSourceInvalidation);
        std::cout << "[Reactive:NativeGraph] PASS lazy/dynamic/diamond/equality/error/cycle/depth/work/lifetime/100000-retained controls\n";
        return 0;
    } catch (const std::exception &Error) {
        std::cerr << "[Reactive:NativeGraph] " << Error.what() << '\n';
        return 1;
    }
}
