// SPDX-License-Identifier: MPL-2.0
// Native adaptation of Fusion's dependency graph; see cmake/notices/Fusion.txt.
#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

namespace gargantuan::reactive {
struct NodeId {
    std::uint32_t Slot = 0;
    std::uint32_t Generation = 0;
    bool IsValid() const { return Slot && Generation; }
    auto operator<=>(const NodeId &) const = default;
};
struct ScopeId {
    std::uint32_t Slot = 0;
    std::uint32_t Generation = 0;
    bool IsValid() const { return Slot && Generation; }
    auto operator<=>(const ScopeId &) const = default;
};
using Value = std::shared_ptr<const void>;
class Graph {
  public:
    using Equality = std::function<bool(const Value &, const Value &)>;
    using Diagnostic = std::function<void(NodeId, std::string_view)>;
    using Compute = std::function<Value(Graph &, NodeId)>;
    using Effect = std::function<void()>;
    struct Budget {
        std::size_t Work = 65536;
        std::size_t Waves = 64;
        std::size_t Depth = 512;
    };
    struct Statistics {
        std::size_t LiveNodes = 0;
        std::size_t LiveScopes = 0;
        std::size_t Edges = 0;
        std::size_t Pending = 0;
        std::size_t NodeCapacity = 0;
        std::size_t ScopeCapacity = 0;
        std::size_t EstimatedNativeBytes = 0;
        std::uint64_t Reads = 0;
        std::uint64_t Writes = 0;
        std::uint64_t Invalidated = 0;
        std::uint64_t EdgeVisits = 0;
        std::uint64_t Evaluations = 0;
        std::uint64_t Effects = 0;
        std::uint64_t Failures = 0;
        std::uint64_t Exhaustions = 0;
    };
    struct FlushResult {
        std::size_t Work = 0;
        std::size_t Delivered = 0;
        std::size_t Pending = 0;
        bool Exhausted = false;
    };

    explicit Graph(Equality Similar, Diagnostic Report = {});
    ~Graph();
    Graph(const Graph &) = delete;
    Graph &operator=(const Graph &) = delete;

    ScopeId CreateScope(ScopeId Parent = {});
    void OnCleanup(ScopeId Scope, Effect Cleanup);
    NodeId CreateValue(ScopeId Scope, Value Initial);
    NodeId CreateComputed(ScopeId Scope, Compute Processor);
    NodeId Observe(ScopeId Scope, NodeId Source, Effect Callback);
    bool Deliver(NodeId Observer);
    Value Read(NodeId Node, bool Track = true);
    Value PeekRead(NodeId Node) { return Read(Node, false); }
    bool Set(NodeId Node, Value NewValue);
    // Native externally-backed computed source; never runs its processor here.
    void Invalidate(NodeId Node);
    void Destroy(NodeId Node);
    void Destroy(ScopeId Scope);
    void BeginBatch();
    void EndBatch();
    FlushResult Flush();
    FlushResult Flush(Budget Limits);
    void Shutdown();
    bool IsLive(NodeId Node) const;
    bool IsLive(ScopeId Scope) const;
    bool IsComputing() const;
    Statistics Stats() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> State;
};
}
