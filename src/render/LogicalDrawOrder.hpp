#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include <algorithm>
#include <span>

namespace gargantuan::LogicalDrawOrder {
    inline bool Before(const RenderObjectCreate &A, const RenderObjectCreate &B) {
        if (bool(A.LogicalInstance) != bool(B.LogicalInstance)) return !A.LogicalInstance;
        return A.LogicalInstance ? A.LogicalInstance < B.LogicalInstance : *A.Mesh < *B.Mesh;
    }

    struct Run { std::size_t Begin{}, End{}; };

    // Operation-local references only. Inputs stay pinned by the publisher; the
    // caller funds both arrays before allocation and owns the output packet.
    inline void Copy(std::span<const RenderObjectCreate *> Order, std::span<Run> Runs,
                     RenderTerrainDraws &Output) {
        if (Order.empty()) return;
        std::size_t Count{}, Start{};
        for (std::size_t I = 1; I < Order.size(); ++I)
            if (Before(*Order[I], *Order[I - 1])) { Runs[Count++] = {Start, I}; Start = I; }
        Runs[Count++] = {Start, Order.size()};
        auto Heap = Runs.first(Count);
        const auto Later = [&](const Run &A, const Run &B) { return Before(*Order[B.Begin], *Order[A.Begin]); };
        std::ranges::make_heap(Heap, Later);
        while (!Heap.empty()) {
            std::ranges::pop_heap(Heap, Later);
            auto &Current = Heap.back();
            const auto *Next = Heap.size() > 1 ? Order[Heap.front().Begin] : nullptr;
            do { Output.push_back(*Order[Current.Begin++]); }
            while (Current.Begin != Current.End && (!Next || !Before(*Next, *Order[Current.Begin])));
            if (Current.Begin == Current.End) Heap = Heap.first(Heap.size() - 1);
            else std::ranges::push_heap(Heap, Later);
        }
    }
}
