#pragma once
#include "gargantuan/blockgrid/Field.hpp"
#include "gargantuan/runtime/SpatialResidency.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include <chrono>
#include <map>
#include <set>
#include <functional>
#include <stop_token>

namespace gargantuan::blockgrid {
    struct VisualSourceConfiguration {
        std::string Kind, Version, Seed, Configuration;
        std::optional<std::array<std::int32_t,2>> VerticalBounds;
        bool operator==(const VisualSourceConfiguration &)const=default;
    };
    struct VisualSourcePlan:VisualTilePlan {std::vector<VisualTileKey> RequiredLeaves;};
    [[nodiscard]] std::optional<VisualSourcePlan> BuildVisualSourcePlan(glm::dvec3 Position,double Distance,
        const std::optional<std::array<std::int32_t,2>> &VerticalBounds);
    // Derived display boxes are not authoritative cells or collision primitives.
    // Coordinates are exact grid-local cell coordinates, independent of tile LOD.
    struct VisualFeature {
        glm::vec3 Minimum{},Maximum{};
        Block Value{};
        // Native-only Boolean pieces preserve the authored shape chart. Lua
        // source results cannot provide these fields.
        bool Clipped{};
        glm::vec3 GeometryMinimum{},GeometryMaximum{};
        bool operator==(const VisualFeature &)const=default;
    };
    struct VisualSourceResult {
        std::string Token;
        std::vector<VisualFeature> Features;
        bool Failed{},More{};
    };
    struct VisualSourceRequest {
        std::string Token;
        VisualTileKey Key;
        VisualSourceConfiguration Configuration;
        std::size_t Batch{};
    };
    struct VisualProtectedBox {glm::vec3 Minimum{},Maximum{};bool operator==(const VisualProtectedBox &)const=default;};
    struct VisualVariantView {
        glm::dvec3 Position{},Forward{0,0,-1},Up{0,1,0};
        double VerticalFieldOfView{70};
        std::uint32_t Width{1920},Height{1080};
    };
    [[nodiscard]] double VisualVariantAllowance(VisualTileKey Key,const VisualVariantView &View,double ErrorPixels);
    struct VisualSourceTile {
        VisualTileKey Key;
        std::uint64_t Revision{};
        std::uint64_t Identity{};
        std::vector<std::shared_ptr<const VisualSourceResult>> Batches;
        std::shared_ptr<const std::vector<VisualFeature>> Recipe;
        std::size_t Bytes{};
        // Immutable clear/history barriers captured before ordered Boolean
        // composition. They constrain proxies, never replay air over later fills.
        std::shared_ptr<const std::vector<VisualProtectedBox>> Protected;
        bool AggregationAllowed{};
        std::size_t AuthoredRawFeatures{};
    };
    struct VisualSourceInfo {
        std::size_t Requested{},Generating{},Preparing{},Ready{},Failed{},Bytes{},Visible{},PreparationBytes{},GlobalPreparationJobs{},GlobalPreparationBytes{};
        std::size_t VariantPending{},VariantPreparing{},VariantReady{},VariantBytes{},ExactFeatures{},DisplayFeatures{};
        std::size_t RequiredTiles{},RequiredReady{},RequiredPending{},OptionalTiles{};
        std::size_t AuthoredRawFeatures{},AuthoredExactFeatures{};
        std::uint64_t Revision{},Lifetime{},Admissions{},Retirements{},Stale{};
        bool CapacityLimited{};
        std::string LastFailure;
    };
    // Subordinate logical-content participant of the world's existing camera/
    // visual policy owner. It has no public demand registry or physics owner.
    class VisualSource final {
    public:
        static constexpr std::size_t MaximumTiles=256, MaximumFeatures=4096;
        static constexpr std::size_t MaximumBytes=16*1024*1024;
        using Clock=std::chrono::steady_clock;
        explicit VisualSource(VisualSourceConfiguration Configuration);
        ~VisualSource();
        using Queue=std::function<bool(std::function<void()>)>;
        void SetQueue(Queue Value){QueueWork=std::move(Value);}
        using IssuerCheck=std::function<bool(SpatialResidencyAudience)>;
        void SetIssuerCheck(IssuerCheck Value){CurrentIssuer=std::move(Value);}
        void SetPaused(bool Value);
        void SetAuthored(std::shared_ptr<const Field> Value);
        [[nodiscard]] const Field *GetAuthored()const{return Authored?&AuthoredDefinitions:nullptr;}
        void SetDemand(const VisualTilePlan *Plan,std::uint64_t Context,Clock::time_point Now,
            std::optional<std::span<const VisualTileKey>> Coverage={});
        void UpdateVariants(const Field &Definitions,const VisualVariantView &View,double ErrorPixels,std::span<const Region> Residents);
        [[nodiscard]] std::optional<VisualSourceRequest> Take(SpatialResidencyAudience Issuer,Clock::time_point Now);
        [[nodiscard]] std::string Complete(std::shared_ptr<const VisualSourceResult> Result,SpatialResidencyAudience Issuer,
            const Field &Definitions,Clock::time_point Now);
        void Invalidate();
        void InvalidateRegion(Region Bounds);
        [[nodiscard]] std::vector<std::shared_ptr<const VisualSourceTile>> Capture()const;
        [[nodiscard]] VisualSourceInfo GetInfo()const;
        [[nodiscard]] bool Owns(VisualTileKey Key,std::uint64_t Identity)const;
        [[nodiscard]] std::vector<VisualTileKey> CaptureDemand()const{return {CoverageLeaves.begin(),CoverageLeaves.end()};}
        [[nodiscard]] const VisualSourceConfiguration &GetConfiguration()const{return Configuration;}
    private:
        enum class Life {Requested,Generating,Preparing,Ready,Failed};
        struct Work;
        struct Record {
            Life State{Life::Requested};
            std::string Token;
            SpatialResidencyAudience Issuer;
            Clock::time_point Deadline{};
            std::shared_ptr<const VisualSourceTile> Tile;
            std::vector<std::shared_ptr<const VisualSourceResult>> Batches;
            std::size_t Bytes{};
            std::shared_ptr<Work> Preparation;
            std::shared_ptr<Work> VariantWork;
            std::shared_ptr<const VisualSourceTile> Variant;
            double VariantError{},RequestedError{};
            double CurrentAllowance{};
            // Fixed identity family for deterministic tiers of this immutable
            // recipe/protection fence. GPU-owned prior tiers need no CPU copy.
            std::uint64_t VariantFamily{};
            std::uint16_t AdmittedTiers{},ValidTiers{};
            std::vector<VisualProtectedBox> VariantResidents;
            bool VariantAttempted{};
            bool PreserveRefinedChildren{};
        };
        void Expire(Clock::time_point Now);
        void Collect();
        void PrepareAuthored();
        [[nodiscard]] bool Select(VisualTileKey Key,std::vector<std::shared_ptr<const VisualSourceTile>> &Out)const;
        VisualSourceConfiguration Configuration;
        std::map<VisualTileKey,Record> Records;
        std::set<VisualTileKey> Required,Leaves;
        std::vector<VisualTileKey> Roots;
        std::set<VisualTileKey> CoverageLeaves,RequiredSourceKeys;
        std::vector<VisualTileKey> DisplayRoots;
        std::uint64_t Epoch{},Sequence{},Revision{1},Context{};
        std::size_t Bytes{};
        std::uint64_t Admissions{},Retirements{},Stale{};
        bool CapacityLimited{};
        Queue QueueWork;
        IssuerCheck CurrentIssuer;
        std::string LastFailure;
        bool Paused{};
        std::shared_ptr<const Field> Authored;
        Field AuthoredDefinitions;
        std::size_t AuthoredBytes{};
    };
}
