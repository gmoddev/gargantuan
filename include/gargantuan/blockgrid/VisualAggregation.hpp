#pragma once
#include "gargantuan/blockgrid/VisualSource.hpp"
#include <expected>

namespace gargantuan::blockgrid {
    struct VisualAggregationOptions {
        // Grid-local cell units. Presentation policy converts its explicit
        // screen-error preference into this conservative per-tile allowance.
        double MaximumError{};
        double GroupingSpan{32};
        std::size_t MaximumOutput{65536},MaximumWork{2'000'000};
    };
    struct VisualAggregationResult {
        std::vector<VisualFeature> Features;
        std::size_t MergedGroups{},ExactGroups{},ProtectedGroups{},Work{};
        bool WorkLimited{};
        double MaximumErrorBound{};
    };
    // Peak module-owned output, indices, BVH, proof buffers and control storage.
    // Borrowed recipe/protection/catalog owners must be charged separately by
    // the caller for their complete asynchronous retention lifetime.
    // Counts above the supported input bound return size_t's maximum value.
    [[nodiscard]] std::size_t GetVisualAggregationScratchBytes(std::size_t InputCount)noexcept;
    // Immutable display-only final recipe; no Field access beyond definitions.
    // Every original solid is contained in its output proxy. Outward error is
    // certified against original boxes, never compounded through prior proxies.
    // Clear/history/exact-resident barriers are eligibility constraints, not
    // commands to reapply after later authored fills.
    [[nodiscard]] std::expected<VisualAggregationResult,std::string> AggregateVisualFeatures(
        const Field &Definitions,std::span<const VisualFeature> Features,
        std::span<const VisualProtectedBox> Protected,const VisualAggregationOptions &Options,
        std::stop_token Stop={});
}
