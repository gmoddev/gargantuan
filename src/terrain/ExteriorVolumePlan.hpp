#pragma once
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "gargantuan/runtime/VisualTile.hpp"

namespace gargantuan::terrain {
    struct ExteriorVolumePlan {
        // Disjoint level0 XZ islands across a canonical-cell enclosure of the
        // complete requested camera Y interval throughout its observer Y cell
        // (less than64samples fringe/side, never omitted canonical volume).
        // Graph height bounds never imply missing underground canonical air.
        std::vector<SampleBox>Domains;
        std::vector<VisualTileKey>Roots,Leaves;
        std::size_t Records{},ExcludedChildren{};
        bool RequiredComplete{true},CapacityLimited{};
    };
    enum class ExteriorVolumePlanFailure:std::uint8_t{InvalidInput,WorkLimit,Canceled,AllocationFailure};
    [[nodiscard]]std::size_t GetExteriorVolumePlanWorkBytes(std::size_t MaximumLeaves,std::size_t MaximumRecords)noexcept;
    // Pure planning under the owner's remaining shared leaf allowance and own
    // per-profile cumulative-node/work bounds. Actual live Tile records are
    // admitted separately. Excluded children are omitted demand, never empty
    // source proofs.
    // Predicates describe immutable facts during this call, not event callbacks.
    [[nodiscard]]std::expected<ExteriorVolumePlan,ExteriorVolumePlanFailure>BuildExteriorVolumePlan(
        const ExteriorHeightPlan&Height,GridSpec Grid,WorldPoint Eye,double Distance,
        std::span<const VisualTileKey>RequiredFine,std::span<const VisualTileKey>ForcedRefinement,
        std::size_t MaximumLeaves,std::size_t MaximumRecords,std::size_t MaximumWorkBytes,
        const std::function<bool(VisualTileKey,VisualTileKey)>&NeedsBalance={},std::stop_token Stop={});
    [[nodiscard]]std::uint64_t GetExteriorVolumeIntersection(VisualTileKey Key,const SampleBox&Domain)noexcept;
    // Structural partition only. It does not check native jobs, immutable
    // certificate freshness, source authority, render admission or collision.
    [[nodiscard]]bool IsExteriorVolumePartition(const ExteriorVolumePlan&Plan)noexcept;
}
