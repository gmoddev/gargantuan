#pragma once
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/terrain/Types.hpp"
#include <array>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace gargantuan::terrain {
    enum class ExteriorHeightProvider : std::uint8_t { Procedural, Baked };
    enum class ExteriorHeightError : std::uint8_t { Invalid, Stale, Corrupt, WorkLimit, Canceled, AllocationFailure };
    // ClosedOuterEnvelopeV1 / SurfaceLayersV1. Render-only declarations never
    // certify absent canonical samples, collision readiness or physical air.
    struct ExteriorHeightDefinition {
        ExteriorHeightProvider Provider{ExteriorHeightProvider::Procedural};
        std::string Version;
        // Supported column/sample addresses [Min,MaxExclusive), including halo.
        // A node exactly on MaxExclusive is outside the declared source domain.
        std::int64_t MinX{},MinZ{},MaxXExclusive{},MaxZExclusive{};
        double MinimumY{},MaximumY{},MaximumError{}; // world metres
        double ErrorLinear{},ErrorQuadratic{}; // bound in horizontal world step / step²
        // Declared positive baseline ideal-height depth of solid canonical
        // cell-corner samples separating closed interior air from original
        // exterior air (world metres). NOT distance between MC mesh surfaces.
        // Native omission still proves actual complete lower face components.
        double ClosedShellDepth{};
        AssetContentId Manifest; // required only for a confined baked provider
        bool operator==(const ExteriorHeightDefinition&)const=default;
        [[nodiscard]] bool IsValid(GridSpec Grid)const;
    };
    struct ExteriorHeightKey {
        std::int64_t X{},Z{};std::uint8_t Level{};
        auto operator<=>(const ExteriorHeightKey&)const=default;
        [[nodiscard]] bool IsValid()const noexcept;
        [[nodiscard]] std::int64_t Stride()const noexcept{return 1LL<<Level;}
        [[nodiscard]] std::int64_t Span()const noexcept{return 32*Stride();}
        [[nodiscard]] bool Contains(ExteriorHeightKey Other)const noexcept;
        [[nodiscard]] std::array<ExteriorHeightKey,4>Children()const noexcept;
    };
    struct ExteriorHeightRequest {
        ExteriorHeightKey Key;
        AssetContentId CanonicalBinding,VisualBinding,OverrideDigest;
        std::uint64_t Epoch{},Generation{};
        bool operator==(const ExteriorHeightRequest&)const=default;
        [[nodiscard]] bool IsValid()const noexcept;
    };
    inline constexpr std::size_t ExteriorHeightSide=35;
    inline constexpr std::size_t ExteriorHeightNodeCount=35*35;
    inline constexpr std::size_t ExteriorHeightCellCount=32*32;
    inline constexpr std::size_t ExteriorHeightFrameBytes=156+ExteriorHeightNodeCount*12+ExteriorHeightCellCount;
    struct ExteriorHeightNode {double Height{};MaterialId Material{};bool operator==(const ExteriorHeightNode&)const=default;};
    struct ExteriorHeightPayload {
        // X-fast [-1,33] XZ halo, world-metre heights. No density/Y-slab data.
        std::array<ExteriorHeightNode,ExteriorHeightNodeCount>Nodes;
        // 0 requires volume fallback; 1 declares an eligible closed exterior
        // cell with its complete normal/material interpolation support.
        std::array<std::uint8_t,ExteriorHeightCellCount>Cells{};
        double MaximumError{};
    };
    [[nodiscard]] std::expected<AssetContentId,ExteriorHeightError>BindExteriorHeight(
        AssetContentId CanonicalBinding,GridSpec Grid,const ExteriorHeightDefinition&Definition);
    [[nodiscard]] double GetExteriorHeightError(const ExteriorHeightDefinition&Definition,GridSpec Grid,std::uint8_t Level)noexcept;
    [[nodiscard]] std::expected<std::vector<std::uint8_t>,ExteriorHeightError>EncodeExteriorHeight(
        const ExteriorHeightRequest&Request,const ExteriorHeightPayload&Payload);
    [[nodiscard]] std::expected<ExteriorHeightPayload,ExteriorHeightError>DecodeExteriorHeight(
        std::span<const std::uint8_t>Bytes,const ExteriorHeightRequest&Expected,
        const ExteriorHeightDefinition&Definition,GridSpec Grid,std::span<const MaterialId>Materials,std::stop_token Stop={});

    enum class ExteriorObserverStatus : std::uint8_t { Exterior, Volume, Unknown, Invalid, WorkLimit, Canceled };
    struct ExteriorObserverProof {ExteriorObserverStatus Status{ExteriorObserverStatus::Unknown};std::size_t SamplesRead{};};
    // Reader MUST return nullopt for an unverified/noncurrent canonical sample;
    // ordinary sparse Field::Read alone is not a source-readiness certificate.
    // Owner caches by eye cell + physical/source/override identities and fences
    // those immutable inputs again at publication. This helper owns no cache.
    [[nodiscard]] ExteriorObserverProof ProveExteriorObserver(const ExteriorHeightDefinition&Definition,GridSpec Grid,
        WorldPoint Eye,const std::function<std::optional<Sample>(SamplePoint)>&ReadVerified,
        std::span<const ChunkKey>ModifiedChunks={},std::size_t MaximumSamples=4096,std::stop_token Stop={});

    struct ExteriorHeightLeaf {ExteriorHeightKey Key;bool VolumeFallback{};};
    struct ExteriorHeightPlan {
        std::vector<ExteriorHeightKey>Roots;
        std::vector<ExteriorHeightLeaf>Leaves;
        std::size_t Records{};
        bool RequiredComplete{true},CapacityLimited{};
    };
    // Pure 2D surface-demand plan, not a volume/air proof or readiness grant.
    // Leaves are the owner's remaining shared leaf allowance. Records bounds
    // cumulative pure-tree nodes; actual live Tile union is admitted separately.
    [[nodiscard]] std::size_t GetExteriorHeightPlanWorkBytes(std::size_t MaximumLeaves,std::size_t MaximumRecords)noexcept;
    [[nodiscard]] std::expected<ExteriorHeightPlan,ExteriorHeightError>BuildExteriorHeightPlan(
        const ExteriorHeightDefinition&Definition,GridSpec Grid,WorldPoint Eye,double Distance,
        std::span<const ExteriorHeightKey>RequiredVolume,std::size_t MaximumLeaves,std::size_t MaximumRecords,
        std::size_t WorkBytes,std::stop_token Stop={},std::span<const ExteriorHeightKey>ForcedRefinement={});
}
