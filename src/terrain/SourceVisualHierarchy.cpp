#include "terrain/SourceVisualHierarchy.hpp"
#include "terrain/VisualCoverage.hpp"
#include "terrain/VisualEdgeReconstruction.hpp"
#include "terrain/VisualPayloadAccounting.hpp"
#include "terrain/VisualPhysicalCollar.hpp"
#include "terrain/VisualFaceCertificate.hpp"
#include "terrain/VisualMeshStorage.hpp"
#include "terrain/VisualOverrideFence.hpp"
#include "terrain/SourceVisualReduction.hpp"
#include "terrain/SourceVisualCapacity.hpp"
#include "terrain/SourceVisualGenerationFairness.hpp"
#include "terrain/SourceVisualRefinementService.hpp"
#include "terrain/SourceExteriorPlanning.hpp"
#include "terrain/SourceVisualWork.hpp"
#include "terrain/VisualGroundProbe.hpp"
#include "terrain/GroundProbeLog.hpp"
#include "terrain/ExteriorPreparationRecovery.hpp"
#include "terrain/ExteriorPreparationStatus.hpp"
#include "terrain/SourceVisualQuery.hpp"
#include "terrain/SourceVisualFrontier.hpp"
#include "terrain/VisualAuthoredHalo.hpp"
#include "terrain/SourceExteriorObserver.hpp"
#include "terrain/SourceExteriorInputs.hpp"
#include "terrain/SourceHeightChangeCandidates.hpp"
#include "terrain/SourceHeightLeafLookup.hpp"
#include "terrain/RegionalVisualReads.hpp"
#include "terrain/RegionalNumericReadWait.hpp"
#include "terrain/HeightSurface.hpp"
#include "terrain/ExteriorHeightCover.hpp"
#include "terrain/ExteriorHeightRootCover.hpp"
#include "terrain/ExteriorQuality.hpp"
#include "terrain/ExteriorDemandRetirement.hpp"
#include "terrain/ExteriorVolumeClips.hpp"
#include "terrain/VisualPublicationCover.hpp"
#include "terrain/VisualPublicationNeighbors.hpp"
#include "terrain/VisualPublicationBackpressure.hpp"
#include "terrain/transitions/VisualTileFaces.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <atomic>
#include <bit>
#include <set>
#include <tuple>
#include <limits>
#include <numbers>
#include <cmath>
#include <cstdlib>
#include <string_view>
#include <glm/vec2.hpp>

namespace gargantuan::terrain {
    namespace {
        using Clock=std::chrono::steady_clock;
        constexpr auto Lifetime=std::chrono::seconds(30);
        constexpr std::size_t Side=35,Count=Side*Side*Side;
        bool RegionalReadShadowEnabled(){
            static const bool Enabled=[] {const auto*Value=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
                const auto*Observe=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_SHADOW");
                return Value&&(std::string_view(Value)=="Shadow"||(std::string_view(Value)=="Enabled"&&
                    Observe&&std::string_view(Observe)=="Enabled"));}();
            return Enabled;
        }
        SampleBox HaloBounds(VisualTileKey Key){
            const auto S=Key.Stride(),N=Key.Span();
            return {{Key.X*N-S,Key.Y*N-S,Key.Z*N-S},{Key.X*N+34*S,Key.Y*N+34*S,Key.Z*N+34*S}};
        }
        std::size_t SampleIndex(SamplePoint P){const auto K=GetChunkKey(P);return std::size_t(P.X-K.X*32+32*(P.Y-K.Y*32+32*(P.Z-K.Z*32)));}
        // Current renderer-neutral Volume field, not tuple vertex IDs and not
        // authoritative samples. Used only by bounded existing-owner workers.
        std::expected<std::shared_ptr<const SurfaceMesh>,SurfaceStatus>ExteriorRenderMaterial(
            const RenderMeshCreate&Resource,double Spacing,std::stop_token Stop){
            const auto&B=Resource.TerrainBlend;
            if(!B||B->MaterialMode!=TerrainMaterialFieldMode::VolumeV1||B->MaterialExtent!=glm::uvec3(35)||
                B->MaterialSpacing!=Spacing||!B->MaterialField||B->MaterialField->size()!=Count||!B->Palette||
                B->Palette->Layers.empty()||B->Palette->Layers.size()>64)return std::unexpected(SurfaceStatus::InvalidInput);
            auto Field=std::make_shared<SurfaceMesh>();Field->MaterialMode=TerrainMaterialFieldMode::VolumeV1;
            Field->MaterialExtent={35,35,35};Field->Spacing=Spacing;Field->MaterialField.reserve(Count);
            for(auto Slot:*B->MaterialField){if(Stop.stop_requested())return std::unexpected(SurfaceStatus::Canceled);
                if(Slot==255){Field->MaterialField.push_back(0);continue;}
                if(Slot>=B->Palette->Layers.size()||!B->Palette->Layers[Slot].MaterialId)return std::unexpected(SurfaceStatus::InvalidInput);
                Field->MaterialField.push_back(B->Palette->Layers[Slot].MaterialId);}
            const auto Status=CompactSurfaceMaterialField(*Field);if(Status!=SurfaceStatus::Success)return std::unexpected(Status);
            return std::shared_ptr<const SurfaceMesh>(std::move(Field));
        }
    }
    struct SourceVisualHierarchy::Impl {
        enum class Status{Requested,Generating,Loading,Ready,Failed};
        static_assert(unsigned(Status::Requested)==unsigned(RegionalNumericState::Requested)&&
            unsigned(Status::Generating)==unsigned(RegionalNumericState::Generating)&&unsigned(Status::Loading)==unsigned(RegionalNumericState::Loading)&&
            unsigned(Status::Ready)==unsigned(RegionalNumericState::Ready)&&unsigned(Status::Failed)==unsigned(RegionalNumericState::Failed));
        struct NeighborIdentity{unsigned Face;VisualTileKey Key;std::uint64_t Generation;bool operator==(const NeighborIdentity&)const=default;};
        struct Neighbor{unsigned Face;VisualTileSurface Coarse;std::uint64_t Generation;std::shared_ptr<const PackedVisualMesh>Packed;NeighborIdentity Identity()const{return {Face,Coarse.Key,Generation};}};
        struct ExteriorHeightPin{
            VisualTileKey Key;std::uint64_t Generation{};double YOrigin{};std::shared_ptr<const ExteriorHeightPayload>Payload;
        };
        struct ExteriorVolumePin{
            VisualTileKey Key;std::uint64_t Generation{};bool Physical{},CanonicalBaseTopology{};WorldPoint Origin;RenderBounds Bounds;
            std::shared_ptr<const SurfaceMesh>Base,Final;std::shared_ptr<const PackedVisualMesh>PackedBase,PackedFinal;
            std::optional<RenderChunk>Draw;
            std::vector<VisualCoverageBox>Coverage;std::vector<NeighborIdentity>Neighbors;
        };
        struct ExteriorInputs{
            ExteriorHeightDefinition Definition;GridSpec Grid;AssetContentId CanonicalBinding,VisualBinding;
            std::uint64_t Epoch{},PolicyRevision{};
            std::optional<VisualTileKey>Target; // local cached plan or early per-work volume subset
            bool HeightReadEnvelope{}; // selected numeric Plan closure; Build only via the distinct owned-plan contract
            bool RegionalHeightReads{},RegionalHeightLocalized{},HeightRowsBound{},HeightReadClosureBound{};
            std::shared_ptr<const std::vector<VisualTileKey>>HeightMetadata;
            std::vector<ExteriorHeightPin>Heights;std::vector<ExteriorVolumePin>Volumes;
            std::vector<SampleBox>Domains;std::vector<VisualOverrideIdentity>Overrides;
        };
        struct RegionalHeightReadWait{
            VisualTileKey Key;
            std::shared_ptr<const std::vector<VisualTileKey>>Metadata;
            std::weak_ptr<const RenderState>Physical;
            bool HadPhysical{};
        };
        struct ExteriorRetainedProof{
            VisualTileKey Key;std::uint64_t Version{};bool Compatible{},ComparisonCompleted{};
        };
        struct ExteriorPreparedPlan{
            std::shared_ptr<const ExteriorHeightCoverPlan>Plan;
            // Cache only LOCAL consumed/potential inputs. A per-work complete
            // immutable metadata snapshot must never become one retained whole
            // horizon per target or historical generation.
            std::shared_ptr<const ExteriorInputs>Local;
            std::uint64_t Version{};
            std::vector<std::pair<VisualTileKey,std::uint64_t>>Compatible;
            // Exact optional pair checks against actually published Plans.
            // False suppresses only this immutable pair, never grants readiness.
            std::vector<ExteriorRetainedProof>RetainedProofs;
        };
        enum class ExteriorWorkStage:std::uint8_t{None,Plan,Build,RetainedProof};
        static_assert(std::uint8_t(ExteriorWorkStage::Plan)==1&&std::uint8_t(ExteriorWorkStage::Build)==2);
        enum class FrontierActionKind:std::uint8_t{None,Plan,Build,VolumeCut,Pair};
        struct ExteriorFrontierAction{
            FrontierActionKind Kind{};VisualTileKey Key;
        };
        static constexpr std::size_t MaximumExteriorBuildBatch=4;
        struct ExteriorBuildResult{
            VisualTileKey Key;std::uint64_t Generation{};std::shared_ptr<const ExteriorPreparedPlan>Prior;
            bool Attempted{},Success{},Deferred{};ExteriorHeightCoverFailure Failure{ExteriorHeightCoverFailure::WorkLimit};
            double Error{std::numeric_limits<double>::infinity()};RenderBounds Bounds{};
            std::shared_ptr<const PackedVisualMesh>Packed;
        };
        struct ExteriorWarmInputs{
            std::vector<ExteriorHeightCoverPatch>Heights;
            std::vector<ExteriorHeightCoverVolume>Volumes;
            std::vector<std::shared_ptr<const SurfaceMesh>>Decoded;
            std::vector<std::size_t>VolumeIndices;
            std::size_t Bytes{};
        };
        static std::vector<NeighborIdentity> Identities(const std::vector<Neighbor>&Values){std::vector<NeighborIdentity> Result;Result.reserve(Values.size());for(const auto&N:Values)Result.push_back(N.Identity());return Result;}
        static bool Matches(const std::vector<NeighborIdentity>&Identity,const std::vector<Neighbor>&Values){return Identity.size()==Values.size()&&std::equal(Identity.begin(),Identity.end(),Values.begin(),[](const auto&A,const auto&B){return A==B.Identity();});}
        struct RegionalNumericWaitOwner{std::optional<RegionalNumericReadWait>NumericWait;std::uint64_t NumericContext{1};bool NumericContextExhausted{};};
        struct Tile:RegionalNumericWaitOwner{ExteriorPreparationRecovery Recovery;std::optional<RenderBounds>ExteriorInteriorBounds;std::shared_ptr<const ExteriorPreparedPlan>ExteriorPrepared,ExteriorPublished;std::uint64_t ExteriorBuiltVersion{},ExteriorPublishedVersion{};double PublishedExteriorError{std::numeric_limits<double>::infinity()};RenderBounds PublishedExteriorBounds;std::shared_ptr<const ExteriorHeightPayload>Height;double ExteriorError{std::numeric_limits<double>::infinity()};RenderBounds ExteriorBounds;Status State{Status::Requested};std::uint64_t Generation{},Presentation{},BoundaryRecoveryGeneration{};VisualPublishedContent PublishedContent;SpatialResidencyAudience Issuer;Clock::time_point Deadline;std::shared_ptr<const SurfaceMesh> Mesh,Base;std::shared_ptr<const PackedVisualMesh>PackedMesh,PackedBase;std::shared_ptr<const VisualTileFaces> Faces;std::vector<VisualCoverageBox> Coverage,PublishedCoverage;bool PublishedPhysicalCovered{},CutCurrent{},PayloadRetired{},HasDraw{},PhysicalCovered{},DerivedRetired{},PublicationDirty{},MustRefine{},RefinementService{};std::size_t RetiredDerivedBytes{};RenderMeshIdentity PhysicalMesh,PublishedPhysicalMesh,PublishedVisualMesh;std::vector<NeighborIdentity> PreparedNeighbors,RejectedNeighbors,PublishedNeighbors;std::vector<std::pair<ChunkKey,RenderMeshIdentity>>PublishedPhysical;std::optional<RegionalHeightReadWait>RegionalReadWait;
        };
        using ExteriorQueryFact=SourceVisualQueryFact;
        using ExteriorQuery=SourceVisualQuery;
        struct ExteriorRootWait{
            unsigned Reason{},Flags{};std::optional<VisualTileKey>Leaf,Peer;
            std::uint64_t Generation{},PlanVersion{},BuiltVersion{};
            bool operator==(const ExteriorRootWait&)const=default;
        };
        static_assert(sizeof(ExteriorRootWait)<=128);
        static_assert(sizeof(ExteriorQuery)+sizeof(SourceVisualQueryDomains)<=320*1024);
        void CaptureExteriorQuery(ExteriorQuery&Query)const{
            Query.Capture(Tiles);Query.Domains.Capture(ExteriorVolumes?std::span<const SampleBox>(ExteriorVolumes->Domains):std::span<const SampleBox>{});
            if(!Policy||!Source->GetExteriorHeight()||!RegionalSelection||!RegionalSelection->Current(RegionalSelectionIdentityNow())||!Query.Count)return;
            if(!RegionalSelectionChecked){
                trace::Scope ParityTrace("SourceRegionalSelectionQueryParity",RegionalSelectionMembership);
                Query.CaptureHeightContacts(ExteriorKeys,[&](auto X,auto Z,auto L){return ExteriorRenderKey({X,Z,L},*Source->GetExteriorHeight(),Source->GetDefinition().Grid);});
                if(!Query.HeightContactsIndexed)return;
                RegionalSelectionMatched=Query.HeightContactsMatch(*RegionalSelection,RegionalSelectionIdentityNow());
                RegionalSelectionChecked=true;
                trace::Event("SourceRegionalSelectionParity",RegionalSelectionMembership,RegionalSelectionMatched,0,0,0,RegionalSelection->Size());
            }else if(RegionalSelectionMatched&&RegionalSelectionMode==2){
                trace::Scope ImportTrace("SourceRegionalSelectionQueryImport",RegionalSelectionMembership);
                if(Query.CaptureOwnedHeightContacts(*RegionalSelection,RegionalSelectionIdentityNow())&&!RegionalSelectionImported){
                    RegionalSelectionImported=true;
                    trace::Event("SourceRegionalSelectionImported",RegionalSelectionMembership,RegionalSelection->Size(),0,0,0,RegionalSelection->GetOperations());}
            }
        }
        struct Work:SourceVisualWorkCompletion{
            bool CompletionHeld{};
            Work()=default;explicit Work(const std::stop_source&SharedStop):Stop(SharedStop){}
            std::array<ExteriorBuildResult,MaximumExteriorBuildBatch>ExteriorBuilds;std::size_t ExteriorBuildCount{};
            std::optional<RenderBounds>ExteriorInteriorBounds;
            ExteriorWorkStage ExteriorStage{ExteriorWorkStage::None};std::shared_ptr<const ExteriorInputs>ExteriorCapture;
            std::shared_ptr<const RegionalVisualReads>RegionalReads;
            bool ExteriorLocalBuild{}; // distinct target+owned-plan CPU read closure, never full publication capture
            bool ExteriorProvisionalBuild{}; // singleton CPU output; actual presentation interfaces are proved later
            bool ExteriorPlannedBuild{}; // own CPU output formed with a new immutable Plan, never publication authority
            std::optional<ExteriorHeightKey>ExteriorBuildRoot; // provisional prospective root cohort only
            std::shared_ptr<const ExteriorPreparedPlan>ExteriorPrior;std::shared_ptr<const ExteriorPreparedPlan>ExteriorPlanned;
            std::vector<std::shared_ptr<const ExteriorPreparedPlan>>ExteriorPeers;
            std::vector<VisualTileKey>ExteriorPeerKeys;
            std::optional<ExteriorHeightKey>ExteriorProofRoot;
            std::optional<VisualTileKey>ExteriorProofFrontier;
            bool ExteriorProofCurrentPeers{}; // certificate refresh only; existing immutable Plan/mesh retain identity
            std::uint64_t ExteriorVersion{};ExteriorHeightCoverFailure ExteriorFailure{ExteriorHeightCoverFailure::WorkLimit};
            std::optional<ExteriorHeightKey>MissingHeightRead;
            std::optional<VisualTileKey>BoundaryRefinement;
            bool BoundarySupportEnabled{};
            std::optional<ExteriorHeightRequest>Exterior;std::shared_ptr<const ExteriorHeightPayload>Height;bool ExteriorRefine{};
            double ExteriorError{std::numeric_limits<double>::infinity()};RenderBounds ExteriorBounds;
            VisualTileKey Key;std::uint64_t Epoch{},Generation{};Revision SourceRevision{};SpatialResidencyAudience Issuer;
            std::stop_source Stop;bool Success{},PhysicalCovered{},CanonicalEmpty{},ExteriorExpansion{};
            RenderMeshIdentity PhysicalMesh;unsigned FailureStage{};SurfaceStatus FailureStatus{SurfaceStatus::InvalidInput};Clock::time_point Deadline;
            std::shared_ptr<const SurfaceMesh>Mesh,Base,InputBase;std::shared_ptr<const PackedVisualMesh>PackedMesh,PackedBase,InputPackedBase;
            std::shared_ptr<const VisualTileFaces>Faces,InputFaces;std::shared_ptr<const std::vector<std::uint8_t>>InputData;
            std::vector<VisualCoverageBox>Coverage;std::vector<SampleBox>ExteriorDomains;bool ExteriorDomainCut{};
            std::vector<Neighbor>Neighbors;std::vector<VisualOverrideIdentity>OverrideClosure;
            std::shared_ptr<const SourceRegionMap>InputOverrides;std::optional<VisualTileKey>Refine;std::size_t Budget{MinimumSourceVisualWorkBytes};
        };
        static_assert(sizeof(Work)<=8192); // fixed batch/child metadata, no per-child heap owner
        static bool OwnsWorkKey(const Work&Job,VisualTileKey Key){
            if(Job.Key==Key)return true;
            for(std::size_t N=0;N<Job.ExteriorBuildCount;++N)if(Job.ExteriorBuilds[N].Key==Key)return true;
            return false;
        }
        void ExpireWork(Work&Job,Clock::time_point Now){
            if(Job.Stop.stop_requested()||!Job.Expired(Job.Deadline,Now))return;
            trace::Event("SourceHierarchyWorkExpired",Job.Generation,Job.Done.load(std::memory_order_acquire),Job.Key.X,Job.Key.Y,Job.Key.Z,
                (std::uint64_t(Job.Key.Kind)<<24)|(std::uint64_t(Job.Key.Level)<<16));
            Job.Stop.request_stop();
        }
        struct PublicationStamp{
            VisualTileKey Key;Status State{Status::Requested};std::uint64_t Generation{},Presentation{};bool HasDraw{},CutCurrent{},MustRefine{},Empty{};
            VisualPublishedContent PublishedContent;
            std::shared_ptr<const SurfaceMesh> Mesh;std::shared_ptr<const PackedVisualMesh>PackedMesh;
            std::vector<VisualCoverageBox>Coverage;std::vector<NeighborIdentity>Neighbors;
            std::vector<VisualCoverageBox>PublishedCoverage;std::vector<NeighborIdentity>PublishedNeighbors;
            bool PublishedPhysicalCovered{};RenderMeshIdentity PublishedPhysicalMesh,PublishedMesh;
            std::vector<std::pair<ChunkKey,RenderMeshIdentity>>PublishedPhysical;
            std::shared_ptr<const ExteriorPreparedPlan>ExteriorPlan;
            std::weak_ptr<const ExteriorPreparedPlan>ExteriorPlanIdentity;
            std::uint64_t ExteriorPlanVersion{};
        };
        struct PendingPublication{
#if defined(GARGANTUAN_WORK_TRACE)
            std::uint64_t ConvergenceCohort{}; // diagnostic correlation only; never a permit or currentness witness
#endif
            bool Exterior{},Mixed{};std::vector<ExteriorHeightKey>ExteriorRoots;
            std::optional<ExteriorHeightKey>HeightAddition;
            std::optional<VisualTileKey>FrontierSeed;
            std::vector<ExteriorHeightKey>FrontierDomains;
            bool HeightReplacement{};
            std::vector<SampleBox>ExteriorDomains;
            std::vector<std::pair<VisualTileKey,std::uint64_t>>ExteriorPlans;
            std::map<VisualTileKey,std::tuple<RenderMeshIdentity,std::uint64_t,std::uint64_t>>ExteriorVolumeDraws;
            std::uint64_t Epoch{},PolicyRevision{};
            std::stop_source Stop;std::atomic<bool>Done{};EditStatus Status{EditStatus::PreparationFailed};
            Clock::time_point Deadline;std::shared_ptr<PublicationPreparation>Preparation;
            std::vector<VisualTilePublicationCandidate>Changes;std::set<VisualTileKey>Wanted,Retained,Blocked;
            std::vector<PublicationStamp>Stamps;std::vector<VisualOverrideIdentity>Overrides;
            std::vector<std::pair<ChunkKey,RenderMeshIdentity>>Physical;
            std::vector<VisualTileKey>Roots,Required,Inputs;double Distance{};
            std::uint64_t CapacityRevision{};std::size_t SourceGeometryBytes{};
            WorldVisualPolicy Envelope;std::weak_ptr<const RenderState> RenderAtAttempt;bool HadRender{};
            std::vector<std::uint8_t>ChangeKinds;
        };
        std::shared_ptr<RegionSource> Source;std::shared_ptr<SourceDurability> Durable;Field&Storage;TerrainRuntime&Runtime;SourceResidency::IssuerCheck Check;
        // Invoked on Main only. The physical source owner certifies readiness;
        // sparse resident Field reads alone never prove the upward column.
        std::function<std::optional<Sample>(SamplePoint)>ReadVerified;
        // Main representation intent ONLY. Never captured by Work or used by
        // selectors, derived admission, PendingCurrent or authoritative reads.
        std::function<std::optional<Sample>(SamplePoint)>ReadCommitted;
        std::function<bool(ExteriorHeightKey)>PhysicalContact; // Main only; never captured by workers
        ExteriorObserverProof ExteriorObserver;
        bool ExteriorPendingHold{},ExteriorHoldExitPending{};double ViewDistance{};
        std::uint8_t HybridGenerationDebt{};
        bool RootGenerationOwed{true}; // successful request ordering only, never retained dependency authority
        std::unique_ptr<VisualAccountingScratch>AccountingScratch;
        bool AccountingScratchAttempted{};
        mutable std::uint64_t InputValidationSamples{}; // Main-only diagnostic sampling; no authority
        // Startup opt-in. Adjacent keys are geometry metadata, never a cached
        // source/currentness or publication fact. One allocation per membership.
        unsigned RegionalSelectionMode{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
            return V&&std::string_view(V)=="Enabled"?2u:V&&std::string_view(V)=="Shadow"?1u:0u;}()};
        std::unique_ptr<RegionalVisualSelection>RegionalSelection;
        std::uint64_t RegionalSelectionMembership{1};bool RegionalSelectionAttempted{};
        mutable bool RegionalSelectionChecked{},RegionalSelectionMatched{},RegionalSelectionImported{};
        std::optional<WorldVisualPolicy> Policy;std::uint64_t PolicyRevision{},Epoch{1},Sequence{};Revision SourceRevision{};
        std::map<VisualTileKey,Tile> Tiles;std::set<VisualTileKey> Published;std::optional<VisualTilePlan> Plan;std::shared_ptr<Work> Active;
        // One bounded homogeneous batch of immutable supplied volume packets
        // or opt-in independent exterior Plans. Both use the original Work
        // owners/reservations and typed collectors; no partial batch refill.
        // Active remains the original first job. Structural preparation and
        // publication wait for every extra job to drain; there is no second
        // frontier/Plan owner and no refill of a partially drained batch.
        std::array<std::shared_ptr<Work>,MaximumSourceVisualPreparations-1> SourcePreparations;
        std::size_t SourcePreparationAdmissions{};
        const std::size_t SourcePreparationWidth{GetSourceVisualPreparationWidth()};
        std::size_t SourcePreparationLimit()const{return Policy?GetSourceVisualPreparationLimit(
            Policy->GetTerrainResidentGeometryBudget(),Policy->GetTerrainPreparedGeometryBudget(),SourcePreparationWidth):4u;}
        std::size_t SourcePreparationBudget()const{return Policy?GetSourceVisualPreparationBudget(
            Policy->GetTerrainResidentGeometryBudget(),Policy->GetTerrainPreparedGeometryBudget(),SourcePreparationWidth):0u;}
        bool ExteriorPlanBatchEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PLAN_BATCH");
            return V&&std::string_view(V)=="Enabled";}()};
        bool ExteriorCutBatchEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_CUT_BATCH");
            return V&&std::string_view(V)=="Enabled";}()};
        bool IndependentPlanIntakeEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_INDEPENDENT_PLAN_INTAKE");
            return V&&std::string_view(V)=="Enabled";}()};
        bool MixedPreparationEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_MIXED_PREPARATION");
            return V&&std::string_view(V)=="Enabled";}()};
        bool SharedHeightMetadataEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_SHARED_HEIGHT_METADATA");
            return V&&std::string_view(V)=="Enabled";}()};
        const bool BroadPlanDiscovery{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PLAN_DISCOVERY");
            return V&&std::string_view(V)=="128";}()};
        const std::size_t PlanProbeLimit{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PLAN_PROBE_LIMIT");
            return GetSourceVisualPlanProbeLimit(V?std::string_view(V):std::string_view{});}()};
        const std::size_t CollectionLimit{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_COLLECTION_LIMIT");
            return GetSourceVisualCollectionLimit(V?std::string_view(V):std::string_view{});}()};
        const std::size_t PlanAdmissionLimit{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PLAN_ADMISSION_LIMIT");
            return GetSourceVisualPlanAdmissionLimit(V?std::string_view(V):std::string_view{});}()};
        const bool HeightInvalidationIndexEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_INVALIDATION_INDEX");
            return V&&std::string_view(V)=="Enabled";}()};
        const bool RequiredVolumeFirstEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_REQUIRED_VOLUME_FIRST");
            return V&&std::string_view(V)=="Enabled";}()};
        const bool RetainedProofQueryEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_RETAINED_PROOF_QUERY");
            return V&&std::string_view(V)=="Enabled";}()};
#if defined(GARGANTUAN_WORK_TRACE)
        const bool PeerCaptureProfileEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PEER_CAPTURE_PROFILE");
            return V&&std::string_view(V)=="Enabled";}()};
        const std::uint64_t PeerCaptureProfileBegin{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PEER_CAPTURE_VERSION_BEGIN");
            if(!V)return std::uint64_t{};const std::string_view Text(V);std::uint64_t Value{};
            const auto[End,Error]=std::from_chars(Text.data(),Text.data()+Text.size(),Value);
            return Error==std::errc{}&&End==Text.data()+Text.size()&&Value<=8192?Value:std::uint64_t{};}()};
        std::size_t ProfiledPeerCaptures{};
        const bool GroundProbesEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_GROUND_PROBES");return V&&std::string_view(V)=="Enabled";}()};
        Clock::time_point NextGroundProbe{};unsigned GroundProbeIndex{};std::uint64_t GroundProbeOwner{};
#endif
        bool PublicationCoalescingEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PUBLICATION_COALESCING");
            return V&&std::string_view(V)=="Enabled";}()};
        const Clock::duration PublicationCoalescingDelay{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_PUBLICATION_DELAY_MS");
            return GetSourceVisualPublicationDelay(V?std::string_view(V):std::string_view{});}()};
        Clock::time_point ExteriorPublicationCoalesceAfter{}; // scheduling only, never a stored ready cover
        bool HasSourcePreparations()const{return std::ranges::any_of(SourcePreparations,[](const auto& W){return bool(W);});}
        template<class F>void ForEachWork(F&& Visit)const{if(Active)Visit(*Active);for(const auto& W:SourcePreparations)if(W)Visit(*W);}
        bool CanOverlapSourcePreparation(std::optional<VisualTileKey>Key={})const{
            bool Stopped=false;ForEachWork([&](const Work& W){Stopped|=W.Stop.stop_requested()||W.Expired(W.Deadline,Clock::now());});
            if(MixedPreparationEnabled&&Key&&RegionalSelectionMode==2&&!Pending&&!PhysicalExclusion&&!ExteriorPendingHold&&Policy&&
                !Stopped&&(Active||HasSourcePreparations())&&SourcePreparationAdmissions<SourcePreparationLimit()&&
                std::ranges::any_of(SourcePreparations,[](const auto&W){return !W;})){
                bool Safe=true;std::size_t Reserved{};
                ForEachWork([&](const Work&W){Reserved+=W.Budget;if(!Safe)return;
                    if(OwnsWorkKey(W,*Key)){Safe=false;return;}
                    if(W.ExteriorStage==ExteriorWorkStage::None){
                        Safe=bool(W.InputData)&&!W.InputBase&&!W.InputPackedBase&&W.Neighbors.empty();return;
                    }
                    // Only an immutable own-input Plan can share this wave.
                    // Preserve positive AND absent numerical reads, not merely
                    // target-key disjointness. Mixed/anchored proofs stay serial.
                    if(W.ExteriorStage!=ExteriorWorkStage::Plan||!W.ExteriorCapture||!W.ExteriorCapture->Target||
                        !W.ExteriorCapture->HeightReadEnvelope){Safe=false;return;}
                    const auto&C=*W.ExteriorCapture;const auto Target=*C.Target;
                    if(Key->Kind==VisualTileKind::ExteriorHeight)
                        Safe=!ExteriorHeightRead(C,Target,*Key)&&!ExteriorHeightPotential(Target,*Key,C.Grid.GetSpacing());
                    else{ExteriorVolumePin V;V.Key=*Key;Safe=!ExteriorVolumePotential(Target,V,C.Grid,C.Domains);}
                });
                return Safe&&FitsSourceVisualPayload(Reserved,GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget()),
                    SourcePreparationBudget());
            }
            return RegionalSelectionMode==2&&!Pending&&SourcePreparationAdmissions<SourcePreparationLimit()&&
                !Stopped&&
                ((Active&&Active->ExteriorStage==ExteriorWorkStage::None&&Active->Key.Kind==VisualTileKind::Volume&&Active->InputData&&
                  !Active->InputBase&&!Active->InputPackedBase&&Active->Neighbors.empty())||
                 (!Active&&HasSourcePreparations()))&&
                std::ranges::any_of(SourcePreparations,[](const auto& W){return !W;});
        }
        bool CanOverlapExteriorPlan()const{
            if(!ExteriorPlanBatchEnabled||RegionalSelectionMode!=2||Pending||PhysicalExclusion||ExteriorPendingHold||
                !Active||Active->ExteriorStage!=ExteriorWorkStage::Plan||
                SourcePreparationAdmissions>=SourcePreparationLimit()||!Policy)return false;
            bool Current=true;std::size_t Reserved{};const auto Now=Clock::now();
            ForEachWork([&](const Work&W){Reserved+=W.Budget;Current&=W.ExteriorStage==ExteriorWorkStage::Plan&&
                !W.Stop.stop_requested()&&!W.Expired(W.Deadline,Now);});
            return Current&&FitsSourceVisualPayload(Reserved,GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget()),
                SourcePreparationBudget())&&
                std::ranges::any_of(SourcePreparations,[](const auto&W){return !W;});
        }
        bool ExteriorNumericIntakeIdle()const{
            if(!ExteriorVolumeCurrent||!ExteriorVolumes)return false;
            // This barrier preserves initial intake ordering only. A completed
            // source row can require structural refinement or have retired CPU
            // backing. Neither makes unrelated own-input Plan work unsafe.
            // Individual admission still requires its exact height/base/cuts,
            // and the original collectors/publication retain all final checks.
            const auto Idle=[&](VisualTileKey K){const auto At=Tiles.find(K);
                const bool Ready=At!=Tiles.end()&&At->second.State==Status::Ready;
                if(!Ready)trace::Event("SourceExteriorBatchIntakeBlocked",At==Tiles.end()?0:At->second.Generation,
                    At==Tiles.end()?UINT64_MAX:std::uint64_t(At->second.State),K.X,K.Y,K.Z,K.Level|(std::uint64_t(K.Kind)<<8));
                return Ready;};
            return std::ranges::all_of(ExteriorKeys,Idle)&&std::ranges::all_of(ExteriorVolumes->Leaves,Idle);
        }
        bool CanOverlapExteriorCut()const{
            if(!ExteriorCutBatchEnabled||RegionalSelectionMode!=2||Pending||PhysicalExclusion||ExteriorPendingHold||
                !Active||!Policy||SourcePreparationAdmissions>=SourcePreparationLimit())return false;
            bool Current=true;std::size_t Reserved{};const auto Now=Clock::now();
            ForEachWork([&](const Work&W){Reserved+=W.Budget;
                Current&=W.ExteriorStage==ExteriorWorkStage::None&&W.Key.Kind==VisualTileKind::Volume&&
                    W.ExteriorDomainCut&&!W.InputData&&(W.InputBase||W.InputPackedBase)&&
                    !W.Stop.stop_requested()&&!W.Expired(W.Deadline,Now);});
            return Current&&FitsSourceVisualPayload(Reserved,GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget()),
                SourcePreparationBudget())&&
                std::ranges::any_of(SourcePreparations,[](const auto&W){return !W;});
        }
        bool IndependentExteriorCut(VisualTileKey Key,const std::vector<Neighbor>&Neighbors)const{
            bool Independent=true;
            ForEachWork([&](const Work&W){Independent&=W.Key!=Key&&
                std::ranges::none_of(W.Neighbors,[&](const auto&N){return N.Coarse.Key==Key;})&&
                std::ranges::none_of(Neighbors,[&](const auto&N){return N.Coarse.Key==W.Key;});});
            return Independent;
        }
        std::shared_ptr<PendingPublication>Pending,Denied;
        struct CompletionIdentity{VisualTileKey Key;std::uint64_t Epoch{},Generation{};SpatialResidencyAudience Issuer;bool operator==(const CompletionIdentity&)const=default;};
        const std::size_t SourceClaimLimit{GetSourceVisualClaimLimit()};
        SourceVisualCompletionHandoff<CompletionIdentity> CompletionHandoff{SourceClaimLimit};
        std::uint64_t PresentationSequence{};bool BackpressureTracking{true};
        std::shared_ptr<const ExteriorInputs>ExteriorCapture;std::uint64_t ExteriorPlanSequence{};
        std::shared_ptr<const std::vector<VisualTileKey>>HeightMetadata;
        bool RootPlanOwed{true}; // one priority attempt alternates with an ordinary CPU opportunity
        std::uint8_t RootFrontierCursor{}; // ordering only; always indexes the freshly derived current roots
        std::optional<VisualTileKey>BoundaryRecoveryCursor; // ordering only, never a retained Tile or permit
        static constexpr std::size_t MaximumBoundaryRecoveryKeys=4096;
        std::set<VisualTileKey>BoundaryRecoveryKeys;
        std::optional<VisualTileKey>BoundaryRecoveryIndexedCursor;
        bool BoundaryRecoveryIndexComplete{true},BoundaryRecoveryFallbackTurn{};
        void RememberBoundaryRecovery(VisualTileKey Key)noexcept{
            if(BoundaryRecoveryKeys.contains(Key))return;
            if(BoundaryRecoveryKeys.size()>=MaximumBoundaryRecoveryKeys){BoundaryRecoveryIndexComplete=false;return;}
            try{BoundaryRecoveryKeys.insert(Key);}catch(...){BoundaryRecoveryIndexComplete=false;}
        }
        Clock::time_point RetainedProofRetryAfter{};
        std::optional<ExteriorPreparationPressure> RecoveryPressure;
#if defined(GARGANTUAN_WORK_TRACE)
        std::uint64_t ConvergenceCohortSequence{};
        const bool ConvergenceTraceEnabled{[]{const auto*V=std::getenv("GARGANTUAN_TERRAIN_CONVERGENCE_TRACE");return V&&std::string_view(V)=="1";}()};
        struct ExteriorIntakeDiagnostic{VisualTileKey Key;std::uint64_t Generation{};unsigned Flags{},Reason{};std::optional<VisualTileKey>Target;bool operator==(const ExteriorIntakeDiagnostic&)const=default;};
        std::optional<ExteriorIntakeDiagnostic>LastExteriorIntakeDiagnostic;
        std::array<std::optional<std::pair<ExteriorHeightKey,ExteriorRootWait>>,9>LastExteriorRootWait;
        static_assert(sizeof(LastExteriorRootWait)<=2048);
        std::array<std::optional<std::pair<VisualTileKey,ExteriorRootWait>>,9>LastExteriorFrontierWait;
        static_assert(sizeof(LastExteriorRootWait)+sizeof(LastExteriorFrontierWait)<=4096);
        bool ExteriorObserverFresh{};
        std::array<std::int64_t,3>ExteriorUpdateEye{}; // incoming camera, even before Policy Reset assigns Position
        struct ObserverDiagnostic {
            std::uint64_t Epoch{};std::array<std::int64_t,3>Eye{};ExteriorObserverStatus Status{};
            std::size_t Samples{};SourceExteriorObserverDiagnostic Read;
            bool operator==(const ObserverDiagnostic&)const=default;
        };
        struct ClearDiagnostic {
            unsigned Reason{},Flags{};std::uint64_t Epoch{};ExteriorObserverStatus Status{};
            std::array<std::int64_t,3>Eye{};std::size_t Published{},Heights{},VolumeLeaves{},HeightLeaves{};
            bool operator==(const ClearDiagnostic&)const=default;
        };
        mutable std::optional<ObserverDiagnostic>LastObserverDiagnostic;
        std::optional<ClearDiagnostic>LastClearDiagnostic;
        static_assert(sizeof(ObserverDiagnostic)+sizeof(ClearDiagnostic)<=256);
#endif
        enum class ExteriorClearReason:unsigned {Reset=1,Mode,Observer,Domain,Material,RequiredVolume,Physical,
            RequiredFine,Override,VolumeCapacity,HeightPlan,Candidate,Leaves,Generation,Allocation,CameraBasis,
            GenericAdmission,PolicyReset,PhysicalCollar,CameraRange,GenericRecords,CameraInvalid,Definition,
            PrunePublication,PhysicalPublication,OverridePublication,InvalidationAllocation,QualityPublication,
            PhysicalOverlapPublication,FailedTilePublication,GenericCollar,PendingHoldInvalid};
        std::map<VisualTileKey,std::tuple<RenderMeshIdentity,std::uint64_t,std::uint64_t>>ExteriorVolumeDraws;
        std::optional<ExteriorHeightPlan>ExteriorPlan;
        std::optional<ExteriorVolumePlan>ExteriorVolumes;
        std::map<VisualTileKey,std::vector<VisualCoverageBox>>ExteriorVolumeCuts;
        std::uint64_t ExteriorVolumeForcedEpoch{};
        std::int64_t ExteriorVolumeEyeY{INT64_MAX};std::vector<VisualTileKey>ExteriorVolumeRequired;
        bool ExteriorVolumeCurrent{};
        std::set<ExteriorHeightKey>ExteriorForced,ExteriorVolume;
        std::set<VisualTileKey>ExteriorKeys;
        std::optional<VisualTileKey>EarlyExteriorPlanCursor;
        std::optional<VisualTileKey>ExteriorBatchPlanCursor;
        std::optional<VisualTileKey>ExteriorFreshPlanCursor;
        std::optional<VisualTileKey>ExteriorInterfaceCursor;
        std::optional<VisualTileKey>ExteriorFrontierCursor;
        unsigned ImmediateHeightAttempts{};Clock::duration ImmediateHeightTime{};
        std::optional<std::array<std::int64_t,2>>ExteriorCell;
        bool PublishedExterior{};std::uint32_t ViewWidth{640},ViewHeight{360};double VerticalFov{70},NearPlane{.1};
        glm::dvec3 ViewRight{0,0,1},ViewUp{0,1,0};
        Revision ExteriorSourceRevision{};double ExteriorDistance{};std::size_t ExteriorForcedCount{};
        std::vector<ExteriorHeightKey>ExteriorRequired;
        std::set<VisualTileKey> PlannedKeys;
        std::set<VisualTileKey> PlannedLeaves;
        std::set<VisualTileKey> ProofKeys;
        std::string TokenEpoch{AssetId::New().ToString()+":hierarchy:"};bool PhysicalBusy{true},PhysicalExclusion{true};SourceVisualInfo Counters;glm::dvec3 Position{},Forward{0,0,-1};
        std::vector<ChunkKey> PhysicalKeys;
        std::weak_ptr<const RenderState> PhysicalCapture;
        std::vector<VisualTileKey> RequiredFine;
        std::vector<VisualTileKey> RequiredRoots;
        std::set<VisualTileKey> PriorityKeys;
        bool CollarUnavailable{};
        std::map<VisualTileKey,VisualFaceCertificate> FaceCertificates;
        std::vector<VisualOverrideIdentity> OverrideIdentities;
        std::uint64_t FaceEpoch{},PlanFaceEpoch{};
        std::set<VisualTileKey> ForcedRefinement;
        std::uint64_t ForcedEpoch{},PlanForcedEpoch{};
        std::size_t OptionalSplits{};
        std::uint64_t OptionalEpoch{},PlanOptionalEpoch{};
        bool OptionalBudgetLimited{};
        std::size_t LastDeniedInventory{SIZE_MAX};
        std::tuple<unsigned,VisualTileKey,VisualTileKey,std::size_t,std::uint64_t>LastPublishGate{std::numeric_limits<unsigned>::max(),VisualTileKey{},VisualTileKey{},0,0};
        std::array<std::size_t,5>LastPublishSelection{SIZE_MAX,SIZE_MAX,SIZE_MAX,SIZE_MAX,SIZE_MAX};
#if defined(GARGANTUAN_WORK_TRACE)
        struct RequiredWait{VisualTileKey Root,Key;std::uint64_t Generation{};unsigned Reason{};bool Selected{};bool operator==(const RequiredWait&)const=default;};
        std::vector<RequiredWait>LastRequiredWait,LastRequiredRoots;
        std::array<std::size_t,3>LastRequiredSelection{SIZE_MAX,SIZE_MAX,SIZE_MAX};
        struct CoverWait{VisualTileKey Root,Key;std::uint64_t Generation{},Signature{};unsigned Reason{};bool Valid{};bool operator==(const CoverWait&)const=default;};
        std::array<CoverWait,27>LastCoverageWait{},LastFutureWait{},LastActualWait{};
        std::array<std::uint64_t,21>LastCoverageProgress{};
        std::array<std::size_t,7>LastCoverProgress{};
        std::uint64_t AddedRecords{},PrunedRecords{},PrunedReadyRecords{};
#endif
        std::optional<std::array<std::int64_t,3>> PlanCell;
        double PlanDistance{};glm::dvec3 PlanMinimum{},PlanMaximum{};
        SourceVisualCapacity Capacity()const{return GetSourceVisualCapacity(Policy?Policy->GetTerrainResidentGeometryBudget():0);}
        SourceVisualCapacity ExteriorCapacity()const{return GetSourceExteriorCapacity(Policy?Policy->GetTerrainResidentGeometryBudget():0);}
        std::size_t ExteriorRefinementCapacity(bool Height)const{return Height?
            GetSourceExteriorHeightPlanningCapacity(Policy?Policy->GetTerrainResidentGeometryBudget():0).Leaves:
            GetSourceExteriorPlanningCapacity(Policy?Policy->GetTerrainResidentGeometryBudget():0).Leaves;}
        bool ProceduralExteriorGeneration()const{return ExteriorPlan&&Policy&&Policy->SurfaceView==TerrainSurfaceView::HybridExterior&&
            Source->GetDefinition().Kind==RegionSourceKind::Procedural&&Source->GetExteriorHeight()&&
            Source->GetExteriorHeight()->Provider==ExteriorHeightProvider::Procedural;}
        std::size_t PayloadBudget()const{return Policy?GetSourceVisualPayloadBudget(Policy->GetTerrainResidentGeometryBudget(),Policy->GetTerrainPreparedGeometryBudget()):MinimumSourceVisualPayloadBytes;}
        RegionalSelectionIdentity RegionalSelectionIdentityNow()const{
            return {Epoch,PolicyRevision,RegionalSelectionMembership,Source->GetDefinition().Grid.GetSpacing(),
                Source->GetExteriorHeight()?Source->GetExteriorHeight()->MinimumY:0};
        }
        void InvalidateRegionalSelection(){
            RegionalSelection.reset();RegionalSelectionAttempted=false;
            RegionalSelectionChecked=RegionalSelectionMatched=RegionalSelectionImported=false;
            if(RegionalSelectionMembership==UINT64_MAX)RegionalSelectionMode=0;else ++RegionalSelectionMembership;
        }
        void AdvanceRegionalSelection()try{
            if(!RegionalSelectionMode||!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||
                !Policy->MaterialBlending||!Source->GetExteriorHeight()||ExteriorKeys.empty()||PhysicalExclusion||Pending)return;
            const auto Identity=RegionalSelectionIdentityNow();if(!Identity.IsValid())return;
            if(RegionalSelection&&!RegionalSelection->Matches(Identity))InvalidateRegionalSelection();
            if(!RegionalSelection&&!RegionalSelectionAttempted){
                RegionalSelectionAttempted=true;
                trace::Scope AllocationTrace("SourceRegionalSelectionAllocate",Epoch,RegionalSelectionMembership);
                const auto Before=Charge().Bytes(),Reserved=Active?Active->Budget:0,Limit=PayloadBudget();
                if(!FitsSourceVisualPayload(Before,Reserved,Limit)||
                    !FitsSourceVisualPayload(Before+Reserved,sizeof(RegionalVisualSelection),Limit))return;
                try{RegionalSelection=std::make_unique<RegionalVisualSelection>();}catch(const std::bad_alloc&){return;}
            }
            if(!RegionalSelection||RegionalSelection->Current(RegionalSelectionIdentityNow())||
                RegionalSelection->GetPhase()==RegionalVisualSelection::Phase::Unsupported)return;
            trace::Scope WorkTrace("SourceRegionalSelectionAdvance",Epoch,RegionalSelectionMembership);
            const auto Used=RegionalSelection->Advance(ExteriorKeys,RegionalSelectionIdentityNow(),512);
            trace::Event("SourceRegionalSelectionUnits",RegionalSelectionMembership,Used,0,0,0,512);
            if(RegionalSelection->Current(RegionalSelectionIdentityNow()))
                trace::Event("SourceRegionalSelectionReady",RegionalSelectionMembership,RegionalSelection->Size(),0,0,0,RegionalSelection->GetOperations());
        }catch(const std::bad_alloc&){RegionalSelection.reset();RegionalSelectionAttempted=true;}
        void ClearDenied(){if(Denied){ReleasePendingPins(*Denied);Denied.reset();}}
        void TouchPresentation(Tile&T){
            if(PresentationSequence==UINT64_MAX){BackpressureTracking=false;ClearDenied();T.Presentation=0;return;}
            T.Presentation=++PresentationSequence;
        }
        enum class RefinementStatus{Unchanged,Accepted,Capacity};
        RefinementStatus Refine(VisualTileKey Key){
            if(!Key.Level)return RefinementStatus::Unchanged;
            if(std::ranges::any_of(ForcedRefinement,[&](const auto&K){return Key.Contains(K);}))return RefinementStatus::Unchanged;
            std::erase_if(ForcedRefinement,[&](const auto&K){return K.Contains(Key);});
            if(ForcedRefinement.size()<Capacity().Leaves){ForcedRefinement.insert(Key);++ForcedEpoch;
                if(ProceduralExteriorGeneration())if(const auto At=Tiles.find(Key);At!=Tiles.end())At->second.RefinementService=true;
                return RefinementStatus::Accepted;
            }
            Counters.CapacityLimited=true;return RefinementStatus::Capacity;
        }
        template<template<class>class IdentitySet>
        BasicVisualPayloadAccounting<IdentitySet>ChargeGraph(const Tile*Replaced,const Work*Replacement,bool Rejected,VisualAccountingScratch*Scratch=nullptr)const{
            BasicVisualPayloadAccounting<IdentitySet>Result(Scratch);
            Result.PayloadBytes+=sizeof(Counters.ExteriorContinuationTargets);
            Result.PayloadBytes+=sizeof(AccountingScratch)+sizeof(AccountingScratchAttempted)+(AccountingScratch?sizeof(VisualAccountingScratch):0);
            Result.PayloadBytes+=sizeof(InputValidationSamples);
            Result.PayloadBytes+=sizeof(RegionalSelectionMode)+sizeof(RegionalSelection)+sizeof(RegionalSelectionMembership)+
                sizeof(RegionalSelectionAttempted)+sizeof(RegionalSelectionChecked)+sizeof(RegionalSelectionMatched)+sizeof(RegionalSelectionImported)+
                (RegionalSelection?sizeof(RegionalVisualSelection):0);
            // Fixed source-owned demand envelope and private callable/control.
            // No limits increase; retained snapshots already charge sizeof(I).
            Result.PayloadBytes+=sizeof(SourcePhysicalDemandEnvelope)+sizeof(PhysicalContact)+sizeof(ReadCommitted)+sizeof(ExteriorPendingHold)+sizeof(ExteriorHoldExitPending)+sizeof(ViewDistance)+64;
#if defined(GARGANTUAN_WORK_TRACE)
            // Fixed owner diagnostics and one allocation-free observer frame.
            Result.PayloadBytes+=sizeof(LastObserverDiagnostic)+sizeof(LastClearDiagnostic)+sizeof(ExteriorObserverFresh)+sizeof(ExteriorUpdateEye)+256;
#endif
            IdentitySet<const ExteriorInputs*>Captures(Scratch);
            IdentitySet<const ExteriorPreparedPlan*>Prepared(Scratch);
            IdentitySet<const ExteriorHeightCoverPlan*>CoverPlans(Scratch);
            IdentitySet<const std::vector<VisualTileKey>*>HeightMetadataPins(Scratch);
            const auto MetadataPins=[&](const auto&Value){if(Value&&HeightMetadataPins.insert(Value.get()).second)
                Result.PayloadBytes+=sizeof(*Value)+2*sizeof(void*)+Value->capacity()*sizeof(VisualTileKey);};
            Result.PayloadBytes+=sizeof(HeightMetadata);MetadataPins(HeightMetadata);
            using DrawBufferIdentity=std::tuple<const void*,const void*,const void*,const void*>;
            CurrentVisualAccountingSet<DrawBufferIdentity,IdentitySet>DrawBuffers(Scratch);
            // Current converted buffers already belong to Runtime's resident
            // inventory. Only detached captured revisions add a retained pin
            // charge; sharing them across cached plans does not allocate copies.
            const std::array CurrentDrawStates{Runtime.CaptureRender(),Runtime.CapturePhysicalRender()};
            const auto DrawIdentity=[](const auto&R){return DrawBufferIdentity{R.Vertices.get(),R.Indices.get(),R.Indices16.get(),R.TerrainBlend.get()};};
            const auto CurrentDrawInventory=[&](auto&&Visit){for(const auto&State:CurrentDrawStates)if(State){
                for(const auto&[K,C]:State->Chunks)Visit(DrawIdentity(C.Resource));
                for(const auto&[K,C]:State->VisualTiles)Visit(DrawIdentity(C.Resource));}};
            const auto Capture=[&](const std::shared_ptr<const ExteriorInputs>&I){
                if(!I||!Captures.insert(I.get()).second)return;
                MetadataPins(I->HeightMetadata);
                Result.PayloadBytes+=sizeof(ExteriorInputs)+2*sizeof(void*)+I->Definition.Version.capacity()+
                    I->Heights.capacity()*sizeof(ExteriorHeightPin)+I->Volumes.capacity()*sizeof(ExteriorVolumePin)+
                    I->Domains.capacity()*sizeof(SampleBox)+I->Overrides.capacity()*sizeof(VisualOverrideIdentity);
                for(const auto&H:I->Heights)Result.Retain(H.Payload);
                for(const auto&V:I->Volumes){Result.Retain(V.Base);Result.Retain(V.Final);Result.Retain(V.PackedBase);Result.Retain(V.PackedFinal);
                    Result.PayloadBytes+=V.Coverage.capacity()*sizeof(VisualCoverageBox)+V.Neighbors.capacity()*sizeof(NeighborIdentity);
                    if(V.Draw){const auto&R=V.Draw->Resource;
                        const auto Identity=DrawIdentity(R);
                        const auto KnownCurrent=[&]{for(const auto&State:CurrentDrawStates)if(State){
                            if(const auto At=State->VisualTiles.find(V.Key);At!=State->VisualTiles.end()&&DrawIdentity(At->second.Resource)==Identity)return true;
                            if(!V.Key.Level&&V.Key.Kind==VisualTileKind::Volume)
                                if(const auto At=State->Chunks.find({V.Key.X,V.Key.Y,V.Key.Z});At!=State->Chunks.end()&&DrawIdentity(At->second.Resource)==Identity)return true;
                        }return false;};
                        if(DrawBuffers.RetainDetached(Identity,KnownCurrent,CurrentDrawInventory))
                            Result.GeometryBytes+=V.Draw->AdmissionBytes;
                    }
                }
            };
            const auto PlanPins=[&](const std::shared_ptr<const ExteriorPreparedPlan>&P){
                if(!P||!Prepared.insert(P.get()).second)return;
                Capture(P->Local);Result.PayloadBytes+=sizeof(ExteriorPreparedPlan)+2*sizeof(void*)+P->Compatible.capacity()*sizeof(decltype(P->Compatible)::value_type);
                Result.PayloadBytes+=P->RetainedProofs.capacity()*sizeof(ExteriorRetainedProof);
                if(!P->Plan||!CoverPlans.insert(P->Plan.get()).second)return;const auto&V=*P->Plan;
                Result.PayloadBytes+=sizeof(ExteriorHeightCoverPlan)+2*sizeof(void*)+V.Masters.capacity()*sizeof(ExteriorHeightCoverMaster)+
                    (V.HeightDependencies.capacity()+V.VolumeDependencies.capacity())*sizeof(std::size_t);
                for(const auto&B:V.Boundaries)Result.PayloadBytes+=B.capacity()*sizeof(HeightBoundaryPoint);
                for(const auto&M:V.Masters)Result.Retain(&M.Field);
                for(const auto&M:V.BoundaryMaterials)if(M)Result.Retain(&M->Field);
            };
            Capture(ExteriorCapture);
            if(Replacement&&Replacement->ExteriorStage!=ExteriorWorkStage::None)PlanPins(Replacement->ExteriorPlanned);
            Result.PayloadBytes+=Source->GetExteriorArchiveResidentBytes();
            Result.PayloadBytes+=sizeof(CompletionHandoff)+sizeof(SourceClaimLimit);
            Result.PayloadBytes+=sizeof(EarlyExteriorPlanCursor)+sizeof(ExteriorBatchPlanCursor)+sizeof(ExteriorFreshPlanCursor)+sizeof(ExteriorInterfaceCursor)+sizeof(ExteriorFrontierCursor)+sizeof(ImmediateHeightAttempts)+sizeof(ImmediateHeightTime)+16;
            Result.PayloadBytes+=sizeof(RetainedProofRetryAfter);
            Result.PayloadBytes+=sizeof(RecoveryPressure);
            Result.PayloadBytes+=sizeof(HybridGenerationDebt);
            Result.PayloadBytes+=sizeof(RootGenerationOwed);
            Result.PayloadBytes+=sizeof(RootPlanOwed);
            Result.PayloadBytes+=sizeof(RootFrontierCursor);
            Result.PayloadBytes+=sizeof(BoundaryRecoveryCursor); // Tile intent is already charged by sizeof(Tile)
            // Conservative full scheduling-index envelope, including bounded
            // node links, is charged even when only a few markers are present.
            Result.PayloadBytes+=sizeof(BoundaryRecoveryKeys)+sizeof(BoundaryRecoveryIndexedCursor)+2+
                (MaximumBoundaryRecoveryKeys+1)*(sizeof(VisualTileKey)+4*sizeof(void*));
#if defined(GARGANTUAN_WORK_TRACE)
            Result.PayloadBytes+=sizeof(ConvergenceCohortSequence)+sizeof(ConvergenceTraceEnabled);
#endif
            Result.PayloadBytes+=ExteriorVolumeDraws.size()*(sizeof(decltype(ExteriorVolumeDraws)::value_type)+3*sizeof(void*));
            Result.PayloadBytes+=(RequiredFine.capacity()+RequiredRoots.capacity())*sizeof(VisualTileKey);
#if defined(GARGANTUAN_WORK_TRACE)
            Result.PayloadBytes+=(LastRequiredWait.capacity()+LastRequiredRoots.capacity())*sizeof(RequiredWait);
            Result.PayloadBytes+=sizeof(LastCoverageWait)+sizeof(LastFutureWait)+sizeof(LastActualWait)+sizeof(LastCoverageProgress)+sizeof(LastCoverProgress);
#endif
            Result.PayloadBytes+=OverrideIdentities.capacity()*sizeof(VisualOverrideIdentity);
            Result.PayloadBytes+=FaceCertificates.size()*(sizeof(decltype(FaceCertificates)::value_type)+3*sizeof(void*));
            Result.PayloadBytes+=ProofKeys.size()*(sizeof(VisualTileKey)+3*sizeof(void*));
            Result.PayloadBytes+=ForcedRefinement.size()*(sizeof(VisualTileKey)+3*sizeof(void*));
            Result.PayloadBytes+=(PlannedKeys.size()+PlannedLeaves.size()+Published.size()+PriorityKeys.size())*(sizeof(VisualTileKey)+3*sizeof(void*));
            Result.PayloadBytes+=PhysicalKeys.capacity()*sizeof(ChunkKey);
            Result.PayloadBytes+=ExteriorKeys.size()*(sizeof(VisualTileKey)+3*sizeof(void*))+(ExteriorForced.size()+ExteriorVolume.size())*(sizeof(ExteriorHeightKey)+3*sizeof(void*))+ExteriorRequired.capacity()*sizeof(ExteriorHeightKey);
            if(ExteriorPlan)Result.PayloadBytes+=ExteriorPlan->Roots.capacity()*sizeof(ExteriorHeightKey)+ExteriorPlan->Leaves.capacity()*sizeof(ExteriorHeightLeaf);
            if(ExteriorVolumes)Result.PayloadBytes+=ExteriorVolumes->Domains.capacity()*sizeof(SampleBox)+(ExteriorVolumes->Roots.capacity()+ExteriorVolumes->Leaves.capacity())*sizeof(VisualTileKey);
            Result.PayloadBytes+=ExteriorVolumeRequired.capacity()*sizeof(VisualTileKey);
            for(const auto&[K,V]:ExteriorVolumeCuts)Result.PayloadBytes+=sizeof(decltype(ExteriorVolumeCuts)::value_type)+3*sizeof(void*)+V.capacity()*sizeof(VisualCoverageBox);
            if(Plan)Result.PayloadBytes+=(Plan->Roots.capacity()+Plan->Leaves.capacity()+Plan->EmptyLeaves.capacity()+Plan->RequiredParents.capacity())*sizeof(VisualTileKey);
            const auto Neighbors=[&](const auto&Values){for(const auto&N:Values){Result.Retain(N.Coarse);Result.Retain(N.Packed);}};
            for(const auto&[K,V]:Tiles){
                if(V.RegionalReadWait){MetadataPins(V.RegionalReadWait->Metadata);
                    // Weak control/object storage may outlive a retired snapshot,
                    // never its maps or geometry. Conservative per-wait charge.
                    if(V.RegionalReadWait->HadPhysical)Result.PayloadBytes+=sizeof(RenderState)+2*sizeof(void*);}
                PlanPins(V.ExteriorPrepared);PlanPins(V.ExteriorPublished);
                Result.PayloadBytes+=sizeof(Tile)+(V.Coverage.capacity()+V.PublishedCoverage.capacity())*sizeof(VisualCoverageBox);
                Result.GeometryBytes+=V.RetiredDerivedBytes;
                if(Replacement&&Replacement->Success&& &V!=Replaced&&CanReclaim(K,V,Replaced)){
                    Result.Retain(V.Faces);continue;
                }
                if(&V==Replaced&&Replacement){
                    Result.Retain(Rejected?V.Height:Replacement->Height);
                    if(Rejected){Result.Retain(V.Mesh);Result.Retain(V.Base);Result.Retain(V.PackedMesh);Result.Retain(V.PackedBase);Result.Retain(V.Faces);
                        Result.PayloadBytes+=V.PreparedNeighbors.capacity()*sizeof(NeighborIdentity);}
                    else{Result.Retain(Replacement->Mesh);Result.Retain(Replacement->Base);Result.Retain(Replacement->PackedMesh);Result.Retain(Replacement->PackedBase);Result.Retain(Replacement->Faces);
                        Result.PayloadBytes+=Replacement->Neighbors.size()*sizeof(NeighborIdentity);}
                    // Completed neighbor pins retire with this work scope.
                    // The installed cache retains generation identities only;
                    // running-work pins are charged separately below.
                    Result.PayloadBytes+=(Rejected?Replacement->Neighbors.size():V.RejectedNeighbors.capacity())*sizeof(NeighborIdentity);
                 }else{
                    Result.Retain(V.Height);
                    Result.Retain(V.Mesh);Result.Retain(V.Base);Result.Retain(V.PackedMesh);Result.Retain(V.PackedBase);Result.Retain(V.Faces);
                    Result.PayloadBytes+=(V.PreparedNeighbors.capacity()+V.RejectedNeighbors.capacity())*sizeof(NeighborIdentity);
                }
                Result.PayloadBytes+=V.PublishedNeighbors.capacity()*sizeof(NeighborIdentity)+V.PublishedPhysical.capacity()*sizeof(decltype(V.PublishedPhysical)::value_type);
            }
            const auto WorkPins=[&](const Work&W,bool Completed){
                Capture(W.ExteriorCapture);PlanPins(W.ExteriorPrior);
                if(W.RegionalReads)Result.PayloadBytes+=W.RegionalReads->Bytes()+RegionalVisualReads::MaximumBytes;
                for(std::size_t N=0;N<W.ExteriorBuildCount;++N){PlanPins(W.ExteriorBuilds[N].Prior);if(Completed)Result.Retain(W.ExteriorBuilds[N].Packed);}
                Result.PayloadBytes+=W.ExteriorPeers.capacity()*sizeof(decltype(W.ExteriorPeers)::value_type)+W.ExteriorPeerKeys.capacity()*sizeof(VisualTileKey);
                for(const auto&P:W.ExteriorPeers)PlanPins(P);
                Result.PayloadBytes+=W.ExteriorDomains.capacity()*sizeof(SampleBox);
                // Input identities never change after queueing. Worker output
                // fields are not read until Done's acquire in Step; their
                // allocations are covered by this job's captured reservation.
                Result.Retain(W.InputBase);Result.Retain(W.InputPackedBase);Result.Retain(W.InputFaces);Neighbors(W.Neighbors);
                Result.PayloadBytes+=sizeof(Work)+W.Coverage.capacity()*sizeof(VisualCoverageBox)+W.Neighbors.capacity()*sizeof(Neighbor);
                Result.PayloadBytes+=W.OverrideClosure.capacity()*sizeof(VisualOverrideIdentity);
                if(W.InputOverrides)Result.PayloadBytes+=GetVisualOverridePinBytes(*W.InputOverrides);
            };
            if(Active)WorkPins(*Active,false);
            Result.PayloadBytes+=sizeof(SourcePreparations)+sizeof(SourcePreparationAdmissions)+sizeof(SourcePreparationWidth)+sizeof(ExteriorPlanBatchEnabled)+sizeof(ExteriorCutBatchEnabled)+sizeof(IndependentPlanIntakeEnabled)+sizeof(MixedPreparationEnabled)+sizeof(SharedHeightMetadataEnabled)+sizeof(BroadPlanDiscovery)+sizeof(PublicationCoalescingEnabled)+sizeof(PublicationCoalescingDelay)+sizeof(ExteriorPublicationCoalesceAfter);
            Result.PayloadBytes+=sizeof(HeightInvalidationIndexEnabled)+sizeof(RequiredVolumeFirstEnabled)+sizeof(PlanProbeLimit)+sizeof(CollectionLimit)+sizeof(PlanAdmissionLimit)+sizeof(RetainedProofQueryEnabled)+sizeof(PhysicalExclusion);
#if defined(GARGANTUAN_WORK_TRACE)
            Result.PayloadBytes+=sizeof(PeerCaptureProfileEnabled)+sizeof(PeerCaptureProfileBegin)+sizeof(ProfiledPeerCaptures);
            Result.PayloadBytes+=sizeof(GroundProbesEnabled)+sizeof(NextGroundProbe)+sizeof(GroundProbeIndex)+sizeof(GroundProbeOwner);
#endif
            for(const auto& W:SourcePreparations)if(W){WorkPins(*W,false);Result.PayloadBytes+=W->Budget;}
            if(Replacement&&Replacement->ExteriorBuildCount)WorkPins(*Replacement,true);
            if(Replacement&&Replacement->RegionalReads&&!Replacement->ExteriorBuildCount)WorkPins(*Replacement,true);
            for(const auto&Owner:{Pending,Denied})if(Owner){
                Result.PayloadBytes+=sizeof(PendingPublication)+Owner->Changes.capacity()*sizeof(VisualTilePublicationCandidate)+Owner->ChangeKinds.capacity()+
                    (Owner->Wanted.size()+Owner->Retained.size()+Owner->Blocked.size())*(sizeof(VisualTileKey)+3*sizeof(void*))+Owner->Stamps.capacity()*sizeof(PublicationStamp)+
                    Owner->Overrides.capacity()*sizeof(VisualOverrideIdentity)+Owner->Physical.capacity()*sizeof(decltype(Owner->Physical)::value_type);
                Result.PayloadBytes+=(Owner->Roots.capacity()+Owner->Required.capacity()+Owner->Inputs.capacity())*sizeof(VisualTileKey);
                for(const auto&C:Owner->Changes){Result.Retain(C.Visual);Result.Retain(C.PackedVisual);}
                for(const auto&S:Owner->Stamps){Result.Retain(S.Mesh);Result.Retain(S.PackedMesh);PlanPins(S.ExteriorPlan);
                    if(S.ExteriorPlanVersion)Result.PayloadBytes+=sizeof(ExteriorPreparedPlan)+64; // make_shared object storage plus weak control/allocator slack after denial
                    Result.PayloadBytes+=(S.Coverage.capacity()+S.PublishedCoverage.capacity())*sizeof(VisualCoverageBox)+(S.Neighbors.capacity()+S.PublishedNeighbors.capacity())*sizeof(NeighborIdentity)+S.PublishedPhysical.capacity()*sizeof(decltype(S.PublishedPhysical)::value_type);}
                Result.PayloadBytes+=Owner->ExteriorRoots.capacity()*sizeof(ExteriorHeightKey);
                Result.PayloadBytes+=Owner->ExteriorDomains.capacity()*sizeof(SampleBox)+Owner->FrontierDomains.capacity()*sizeof(ExteriorHeightKey)+Owner->ExteriorPlans.capacity()*sizeof(decltype(Owner->ExteriorPlans)::value_type);
                Result.PayloadBytes+=Owner->ExteriorVolumeDraws.size()*(sizeof(decltype(Owner->ExteriorVolumeDraws)::value_type)+3*sizeof(void*));
                if(Owner->Preparation){const auto Info=RenderStage::GetVisualPreparationInfo(Owner->Preparation);
                    Result.PayloadBytes+=Info.MetadataBytes+Info.OldSnapshotMetadataBytes;}
                // A denied descriptor holds only a weak old-state identity,
                // never its maps/resources. Include the retained control storage.
                if(Owner==Denied&&Owner->HadRender)Result.PayloadBytes+=sizeof(RenderState)+2*sizeof(void*);
            }
            return Result;
        }
        void PrepareAccountingScratch()try{
            if(AccountingScratchAttempted||!Policy||Policy->GetTerrainResidentGeometryBudget()<128u*1024u*1024u)return;
            AccountingScratchAttempted=true; // optional optimization retries only after owner/policy Reset
            const auto Before=ChargeGraph<OrderedVisualAccountingSet>(nullptr,nullptr,false).Totals();
            if(!FitsSourceVisualPayload(Before.Bytes()+(Active?Active->Budget:0),sizeof(VisualAccountingScratch),PayloadBudget())){
                trace::Event("SourceHierarchyAccountingWorkspace",sizeof(VisualAccountingScratch),0,0,0,0,Before.Bytes());return;}
            AccountingScratch=std::make_unique<VisualAccountingScratch>();
            trace::Event("SourceHierarchyAccountingWorkspace",sizeof(VisualAccountingScratch),1,0,0,0,Before.Bytes());
        }catch(const std::bad_alloc&){trace::Event("SourceHierarchyAccountingWorkspace",sizeof(VisualAccountingScratch),2);}
        VisualPayloadTotals Charge(const Tile*Replaced=nullptr,const Work*Replacement=nullptr,bool Rejected=false,
            const std::shared_ptr<const SurfaceMesh>&ExtraMesh={},const std::shared_ptr<const PackedVisualMesh>&ExtraPacked={})const{
            const bool Fast=AccountingScratch&&!AccountingScratch->Used;
            trace::Scope AccountingTrace("SourceHierarchyPayloadCharge",Fast?2:1);
            // Complete augmentation BEFORE returning detached totals. No set
            // borrows this workspace after its scope, including replacement
            // admission and a distinct completed result sharing other pins.
            const auto Ordered=[&]{auto Result=ChargeGraph<OrderedVisualAccountingSet>(Replaced,Replacement,Rejected);
                Result.Retain(ExtraMesh);Result.Retain(ExtraPacked);return Result.Totals();};
            if(!Fast)return Ordered();
            struct ResetScratch{VisualAccountingScratch&Value;~ResetScratch(){Value.Reset();}}Reset{*AccountingScratch};
            AccountingScratch->Reset();
            try{auto Result=ChargeGraph<FlatVisualAccountingSet>(Replaced,Replacement,Rejected,AccountingScratch.get());
                Result.Retain(ExtraMesh);Result.Retain(ExtraPacked);return Result.Totals();}
            catch(const VisualAccountingOverflow&Failure){trace::Event("SourceHierarchyAccountingFallback",AccountingScratch->Used,Failure.Reason,
                Failure.Slots,Failure.Entries,Failure.KeyBytes);AccountingScratch->Reset();
                return Ordered();}
        }
        std::size_t GeometryBytes()const{return Charge().GeometryBytes;}
        bool PhysicalMatches(VisualTileKey K,RenderMeshIdentity Identity)const{
            const auto Fine=Runtime.CapturePhysicalRender();if(!Fine||K.Level)return false;
            const auto At=Fine->Chunks.find({K.X,K.Y,K.Z});return At!=Fine->Chunks.end()&&At->second.Resource.Mesh==Identity;
        }
        static bool PhysicalDependency(VisualTileKey Key,ChunkKey Fine){
            const VisualTileKey Canonical{Fine.X,Fine.Y,Fine.Z,0};return Key.Contains(Canonical)||Key.Touches(Canonical);
        }
        std::vector<std::pair<ChunkKey,RenderMeshIdentity>>CapturePhysicalDependencies(VisualTileKey Key)const{
            std::vector<std::pair<ChunkKey,RenderMeshIdentity>> Result;const auto Fine=Runtime.CapturePhysicalRender();
            if(Fine)for(const auto&[K,V]:Fine->Chunks)if(PhysicalDependency(Key,K))Result.emplace_back(K,V.Resource.Mesh);
            return Result;
        }
        bool PublishedPhysicalCurrent(VisualTileKey Key,const Tile&T)const{
            if(T.PublishedCoverage!=T.Coverage||(T.PublishedPhysicalCovered&&!PhysicalMatches(Key,T.PublishedPhysicalMesh)))return false;
            std::size_t I{};const auto Fine=Runtime.CapturePhysicalRender();
            if(Fine)for(const auto&[K,V]:Fine->Chunks)if(PhysicalDependency(Key,K)){
                if(I==T.PublishedPhysical.size()||T.PublishedPhysical[I++]!=std::pair{K,V.Resource.Mesh})return false;
            }
            return I==T.PublishedPhysical.size();
        }
        bool ValidatePublishedCoverage(){
            std::vector<VisualTilePublicationCandidate> Removed;
            std::vector<VisualTileKey> Obsolete;
            const auto Render=Runtime.CaptureRender();
            for(const auto&K:Published){const auto At=Tiles.find(K);
                const bool Current=PublishedVisualCoverageCurrent(K);
                if(Current)continue;Obsolete.push_back(K);
                if(Render&&Render->VisualTiles.contains(K))Removed.push_back({K,{}});
            }
            if(!Removed.empty()&&Runtime.PublishVisualTiles(Removed,GeometryBytes())!=EditStatus::Committed)return false;
            for(const auto&K:Obsolete)Published.erase(K);
            return true;
        }
        bool PublishedCoverageCurrent()const{
            return std::ranges::all_of(Published,[&](const auto&K){return PublishedVisualCoverageCurrent(K);});
        }
        bool PublishedVisualCoverageCurrent(VisualTileKey K)const{
            const auto At=Tiles.find(K);
            if(PublishedExterior&&ExteriorVolumes&&K.Kind==VisualTileKind::Volume){
                // Restricted forest leaves are explicit prepared source roles,
                // including physical substitutions and cut-empty output. They
                // are not legacy cube proof terminals. Fence the admitted
                // generation/cut/physical state instead of asking stale legacy
                // ProofKeys to certify their unrelated forest membership.
                return PlannedLeaves.contains(K)&&At!=Tiles.end()&&At->second.State==Status::Ready&&!At->second.MustRefine&&
                    At->second.CutCurrent&&At->second.PublishedContent.Epoch==Epoch&&At->second.PublishedContent.Generation==At->second.Generation&&
                    At->second.PublishedNeighbors==At->second.PreparedNeighbors&&PublishedPhysicalCurrent(K,At->second);
            }
            return HasEmptyProof(K)?ProofKeys.contains(K):At!=Tiles.end()&&PublishedPhysicalCurrent(K,At->second);
        }
        bool PhysicalCoverageCurrent()const{
            const auto Fine=Runtime.CapturePhysicalRender();if((Fine?Fine->Chunks.size():0)!=PhysicalKeys.size())return false;
            std::size_t At{};if(Fine)for(const auto&[K,V]:Fine->Chunks)if(K!=PhysicalKeys[At++])return false;
            for(const auto&[K,T]:Tiles)if(T.PhysicalCovered&&!PhysicalMatches(K,T.PhysicalMesh))return false;
            return true;
        }
        void ValidatePhysicalCover(){
            trace::Scope PhysicalTrace("SourceHierarchyValidatePhysicalCover");
            std::vector<VisualTilePublicationCandidate> Removed;
            for(auto&[K,T]:Tiles)if(T.PhysicalCovered&&!PhysicalMatches(K,T.PhysicalMesh)){
                if(Published.contains(K))Removed.push_back({K,{}});
                ForEachWork([&](Work& W){if(OwnsWorkKey(W,K))W.Stop.request_stop();});
                T.PhysicalCovered=false;T.PhysicalMesh={};T.CutCurrent=false;T.Issuer={};T.PayloadRetired=false;
                T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
                if(Sequence==UINT64_MAX)T.State=Status::Failed;else{T.State=Status::Requested;T.Generation=++Sequence;T.BoundaryRecoveryGeneration=0;}
            }
            if(!Removed.empty()){
                if(Runtime.PublishVisualTiles(Removed,GeometryBytes())!=EditStatus::Committed){NoteExteriorClear(ExteriorClearReason::PrunePublication);Runtime.ClearDistantVisuals();Published.clear();}
                else for(const auto&C:Removed)Published.erase(C.Key);
            }
        }
        std::size_t ConvertedBytes()const{
            std::size_t Bytes{};const auto Render=Runtime.CaptureRender();
            if(Render)for(const auto&[K,V]:Render->VisualTiles)Bytes+=V.AdmissionBytes;return Bytes;
        }
        void TraceDeniedInventory(){
            const auto Total=GeometryBytes()+ConvertedBytes();if(Total==LastDeniedInventory)return;LastDeniedInventory=Total;
            trace::Scope InventoryTrace("SourceHierarchyDeniedInventory");
            VisualPayloadAccounting Payload;std::size_t Bases{},Derived{},Physical{};
            for(const auto&[K,T]:Tiles){if(T.Base||T.PackedBase){++Bases;Payload.Retain(T.Base);Payload.Retain(T.PackedBase);}Physical+=T.PhysicalCovered;}
            const auto BaseBytes=Payload.GeometryBytes;
            for(const auto&[K,T]:Tiles)if((T.Mesh&&T.Mesh!=T.Base)||(T.PackedMesh&&T.PackedMesh!=T.PackedBase)){++Derived;Payload.Retain(T.Mesh);Payload.Retain(T.PackedMesh);}
            trace::Event("SourceHierarchyBaseInventory",0,Bases,0,0,0,BaseBytes);
            trace::Event("SourceHierarchyDerivedInventory",0,Derived,0,0,0,Payload.GeometryBytes-BaseBytes);
            trace::Event("SourceHierarchyConvertedInventory",0,Physical,0,0,0,ConvertedBytes());
            for(unsigned Level=0;Level<=6;++Level){VisualPayloadAccounting LevelPayload;std::size_t Count{};
                for(const auto&[K,T]:Tiles)if(K.Level==Level&&(T.Base||T.PackedBase)){++Count;LevelPayload.Retain(T.Base);LevelPayload.Retain(T.PackedBase);}
                if(Count)trace::Event("SourceHierarchyBaseLevelInventory",0,Count,Level,0,0,LevelPayload.GeometryBytes);}
            std::array<VisualPayloadAccounting,4> Roles;std::array<std::size_t,4> Counts{};
            for(const auto&[K,T]:Tiles)if(T.Base||T.PackedBase){const auto Role=PlannedLeaves.contains(K)?0u:UnpublishedAncestor(K)?1u:Published.contains(K)?2u:3u;
                Roles[Role].Retain(T.Base);Roles[Role].Retain(T.PackedBase);++Counts[Role];}
            for(unsigned Role=0;Role<Roles.size();++Role)if(Counts[Role])trace::Event("SourceHierarchyBaseRoleInventory",0,Counts[Role],Role,0,0,Roles[Role].GeometryBytes);
        }
        bool CoarsenOptional(){
            if(!OptionalSplits)return false;
            --OptionalSplits;++OptionalEpoch;OptionalBudgetLimited=true;Counters.CapacityLimited=true;return true;
        }
        void RefineOptional(){
            if(!Policy||!Plan||Active||Pending||CollarUnavailable||OptionalBudgetLimited||PlanOptionalEpoch!=OptionalEpoch||OptionalSplits>=Capacity().Leaves)return;
            for(const auto&R:Plan->Roots)if(!CoversOld(R,Published))return;
            for(const auto&K:Plan->Leaves)if(!Published.contains(K))return;
            for(const auto&K:RequiredFine)if(std::ranges::any_of(Plan->Roots,[&](const auto&R){return R.Contains(K);})&&!Published.contains(K))return;
            const auto Budget=Policy->GetTerrainResidentGeometryBudget(),Geometry=GeometryBytes(),Converted=ConvertedBytes();
            // Stage one additional whole optional cohort only with a bounded
            // work-sized resident margin. Exact admission still checks both
            // immutable source geometry and converted renderer resources.
            if(Geometry<=Budget&&Converted<=Budget-Geometry&&MinimumSourceVisualWorkBytes<=Budget-Geometry-Converted){++OptionalSplits;++OptionalEpoch;}
        }
        bool NeedsBalance(VisualTileKey A,VisualTileKey B)const{
            const auto X=FaceCertificates.find(A),Y=FaceCertificates.find(B);
            return X==FaceCertificates.end()||Y==FaceCertificates.end()||!HasNoVisualBoundary(A,X->second,B,Y->second);
        }
        bool HasEmptyProof(VisualTileKey Key)const{
            const auto At=FaceCertificates.find(Key);return At!=FaceCertificates.end()&&At->second.Empty;
        }
        void RememberFaces(VisualTileKey Key,const std::shared_ptr<const VisualTileFaces>&Faces,bool Empty){
            if(!Faces)return;VisualFaceCertificate Certificate(*Faces,Empty);
            const auto Old=FaceCertificates.find(Key);
            if(Old!=FaceCertificates.end()&&Old->second.Solid==Certificate.Solid&&Old->second.Empty==Empty)return;
            if(Old==FaceCertificates.end()&&FaceCertificates.size()==Capacity().Certificates){
                const auto Unused=std::ranges::find_if(FaceCertificates,[&](const auto&V){return !Tiles.contains(V.first)&&!ProofKeys.contains(V.first)&&!Published.contains(V.first);});
                if(Unused!=FaceCertificates.end())FaceCertificates.erase(Unused);else return;
            }
            FaceCertificates.insert_or_assign(Key,std::move(Certificate));++FaceEpoch;
        }
        bool UnpublishedAncestor(VisualTileKey K)const{
            if(K.Kind==VisualTileKind::ExteriorHeight)return false;
            if(!PlannedKeys.contains(K))return false;
            if(IsUnpublishedCollarAncestor(K,PlannedLeaves.contains(K),Published.contains(K),RequiredFine))return true;
            // Complete disjoint child volume exists in the current plan, even
            // when some immutable inputs are still loading. This payload has
            // never supplied an actual draw and need not be retained merely as
            // a possible preview fallback. Parent selection remains fail-closed
            // until the whole compatible child cohort becomes ready.
            return IsUnpublishedPlannedAncestor(K,PlannedLeaves.contains(K),Published.contains(K),[&](const auto&C){
                return PlannedKeys.contains(C)||(ProofKeys.contains(C)&&HasEmptyProof(C));});
        }
        bool CanReclaim(VisualTileKey K,const Tile&T,const Tile*Completed=nullptr)const{
            if(K.Kind==VisualTileKind::ExteriorHeight)return false;
            if(T.State!=Status::Ready||!K.Level||T.PayloadRetired||PlannedLeaves.contains(K)||(!T.Base&&!T.Mesh&&!T.PackedBase&&!T.PackedMesh))return false;
            if(UnpublishedAncestor(K))return true;
            const auto Children=K.Children();
            return std::ranges::all_of(Children,[&](const auto&C){const auto At=Tiles.find(C);return HasEmptyProof(C)||(At!=Tiles.end()&&(&At->second==Completed||At->second.State==Status::Ready));});
        }
        void ReclaimAncestors(){
            trace::Scope ReclaimTrace("SourceHierarchyReclaimAncestors");
            for(auto&[K,T]:Tiles){
                const bool RetainedCover=Published.contains(K)&&!PlannedKeys.contains(K);
                if(RetainedCover&&T.PayloadRetired&&!T.Base&&!T.Mesh&&!T.PackedBase&&!T.PackedMesh&&!T.Faces)continue;
                if(!RetainedCover&&!CanReclaim(K,T))continue;
                // The renderer keeps its ordinary immutable resource until the
                // child cohort commits. No original SurfaceMesh is required to
                // draw it. Retained neighbor/work signatures remain charged.
                T.Base.reset();T.Mesh.reset();T.PackedBase.reset();T.PackedMesh.reset();T.PayloadRetired=true;T.BoundaryRecoveryGeneration=0;TouchPresentation(T);
                if(RetainedCover)T.Faces.reset();
                std::vector<NeighborIdentity>{}.swap(T.PreparedNeighbors);std::vector<NeighborIdentity>{}.swap(T.RejectedNeighbors);
                trace::Event("SourceHierarchyAncestorPayloadRetired",0,K.Level,K.X,K.Y,K.Z);
            }
        }
        void ReclaimPublishedDerivatives(){
            trace::Scope ReclaimTrace("SourceHierarchyReclaimPublished");
            if(Pending)return;
            const auto Render=Runtime.CaptureRender();
            for(auto&[K,T]:Tiles)if(T.PackedMesh&&T.PackedMesh!=T.PackedBase&&Published.contains(K)&&!T.PublicationDirty&&Render&&Render->VisualTiles.contains(K)){
                T.PackedMesh.reset();T.DerivedRetired=true;TouchPresentation(T);
                trace::Event("SourceHierarchyPackedDerivedRetired",T.Generation,K.Level,K.X,K.Y,K.Z);
            }
            for(auto&[K,T]:Tiles)if(T.Mesh&&T.Mesh!=T.Base&&Published.contains(K)&&!T.PublicationDirty&&Runtime.HasVisualTile(K,T.Mesh)){
                // The weak renderer source identity retains the make_shared
                // wrapper/control metadata after its vectors retire.
                T.RetiredDerivedBytes=sizeof(SurfaceMesh)+2*sizeof(void*);
                T.Mesh.reset();T.DerivedRetired=true;TouchPresentation(T);
                trace::Event("SourceHierarchyDerivedPayloadRetired",T.Generation,K.Level,K.X,K.Y,K.Z);
            }
        }
        std::vector<VisualCoverageBox> CoverageFor(VisualTileKey Key)const{
            std::vector<VisualCoverageBox> Result;const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
            // Height.Y is only a translation chart. A cube inferred from that
            // key neither bounds its surface nor defines canonical exclusion.
            if(Key.Kind==VisualTileKind::ExteriorHeight)return Result;
            const auto Origin=Key.Minimum(Spacing),Maximum=Origin+glm::dvec3(Key.Span()*Spacing);
            for(const auto&K:PhysicalKeys){const auto Low=glm::dvec3(K.X,K.Y,K.Z)*(32*Spacing),High=Low+glm::dvec3(32*Spacing);
                if(glm::any(glm::greaterThanEqual(Low,Maximum))||glm::any(glm::lessThanEqual(High,Origin)))continue;
                const auto A=Low-Origin,B=High-Origin;Result.push_back({{float(A.x),float(A.y),float(A.z)},{float(B.x),float(B.y),float(B.z)}});
            }
            if(const auto At=ExteriorVolumeCuts.find(Key);At!=ExteriorVolumeCuts.end())Result.insert(Result.end(),At->second.begin(),At->second.end());
            return Result;
        }
        void UpdateCoverage(){
            std::vector<VisualTilePublicationCandidate> Changed;
            for(auto&[K,T]:Tiles){auto Coverage=CoverageFor(K);if(Coverage==T.Coverage)continue;
                T.Coverage=std::move(Coverage);T.CutCurrent=!T.Base&&!T.PackedBase&&T.State==Status::Ready;
                if(T.PhysicalCovered){
                    T.PhysicalCovered=false;T.CutCurrent=false;T.Issuer={};T.PayloadRetired=false;
                    T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
                    if(Sequence==UINT64_MAX)T.State=Status::Failed;else{T.State=Status::Requested;T.Generation=++Sequence;T.BoundaryRecoveryGeneration=0;}
                }
                if(Published.contains(K))Changed.push_back({K,{}});
            }
            if(!Changed.empty()){
                if(Runtime.PublishVisualTiles(Changed,GeometryBytes())!=EditStatus::Committed){NoteExteriorClear(ExteriorClearReason::PhysicalPublication);Runtime.ClearDistantVisuals();Published.clear();}
                else for(const auto&C:Changed)Published.erase(C.Key);
            }
        }
        bool Reads(const Work&Job,ChunkKey K)const{
            for(std::size_t N=0;N<Job.ExteriorBuildCount;++N)if(VisualReadsOverride(Job.ExteriorBuilds[N].Key,K))return true;
            return VisualReadsOverride(Job.Key,K)||std::ranges::any_of(Job.Neighbors,[&](const auto&N){return VisualReadsOverride(N.Coarse.Key,K);});
        }
        bool InputsCurrent(const Work&Job)const{
            if(Job.ExteriorDomainCut&&(!ExteriorVolumeCurrent||!ExteriorVolumes||!ExteriorVolumeCuts.contains(Job.Key)||
                !SameExteriorDomains(Job.ExteriorDomains,ExteriorVolumes->Domains)))return false;
            if(Job.Exterior){const auto Current=CaptureExteriorRequest(*Source,Job.Exterior->Key,Job.Epoch,Job.Generation);if(!Current||*Current!=*Job.Exterior)return false;}
            std::size_t At{};
            for(const auto&V:OverrideIdentities)if(Reads(Job,V.Key)){
                if(At==Job.OverrideClosure.size()||Job.OverrideClosure[At]!=V)return false;++At;
            }
            return At==Job.OverrideClosure.size();
        }
        bool RefreshSource()try{
            if(SourceRevision==Source->GetRevision())return true;
            auto Next=CaptureVisualOverrides(Source->GetOverrides());
            const auto Changed=ChangedVisualOverrides(OverrideIdentities,Next);
            if(Pending&&std::ranges::any_of(Changed,[&](auto K){return std::ranges::any_of(Pending->Inputs,[&](auto V){return VisualReadsOverride(V,K);});}))CancelPending();
            const auto Affected=[&](VisualTileKey K){return std::ranges::any_of(Changed,[&](auto C){return VisualReadsOverride(K,C);});};
            std::set<VisualTileKey> Withdraw;
            for(auto&[K,T]:Tiles){
                if(T.NumericWait&&std::ranges::any_of(Changed,[&](auto C){return NumericWaitReadsOverride(K,C);}))InvalidateNumericWait(K,T,20);
                T.RefinementService=false;
                T.RegionalReadWait.reset();
                const bool Own=Affected(K);
                const auto Depends=[&](const auto&Values){return std::ranges::any_of(Values,[&](const auto&N){return Affected(N.Key);});};
                bool Running=false;ForEachWork([&](Work& W){Running|=OwnsWorkKey(W,K)&&std::ranges::any_of(Changed,[&](auto C){return Reads(W,C);});});
                if(!Own&&!Depends(T.PreparedNeighbors)&&!Depends(T.RejectedNeighbors)&&!Depends(T.PublishedNeighbors)&&!Running)continue;
                // This is service intent, never a read/currentness permit.
                // An unrelated revision must not erase a persistent obligation.
                // Affected records and every later capture still use the
                // original all-Y, generation, fallback and publication guards.
                T.BoundaryRecoveryGeneration=0;
                if(Published.contains(K))Withdraw.insert(K);
                if(Running)ForEachWork([&](Work& W){if(OwnsWorkKey(W,K)&&std::ranges::any_of(Changed,[&](auto C){return Reads(W,C);}))W.Stop.request_stop();});
                if(Own&&Sequence==UINT64_MAX){T.State=Status::Failed;continue;}
                if(Own)T=Tile{.Generation=++Sequence,.Coverage=CoverageFor(K)};
                else{
                    T.Issuer={};T.Mesh=T.Base;T.PackedMesh=T.PackedBase;T.CutCurrent=false;TouchPresentation(T);
                    T.Recovery.Reset();RecoveryPressure.reset();
                    T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
                    T.State=T.Faces?Status::Ready:Status::Requested;
                }
            }
            for(const auto&K:ProofKeys)if(Affected(K)&&Published.contains(K))Withdraw.insert(K);
            std::erase_if(ProofKeys,Affected);
            const auto Removed=std::erase_if(FaceCertificates,[&](const auto&V){return Affected(V.first);});
            if(Removed)++FaceEpoch;
            if(std::erase_if(ForcedRefinement,Affected))++ForcedEpoch;
            if(!Withdraw.empty()){
                std::vector<VisualTilePublicationCandidate> Changes;Changes.reserve(Withdraw.size());
                for(const auto&K:Withdraw)Changes.push_back({K,{}});
                if(Runtime.PublishVisualTiles(Changes,GeometryBytes())!=EditStatus::Committed){NoteExteriorClear(ExteriorClearReason::OverridePublication);Runtime.ClearDistantVisuals();Published.clear();Counters.CapacityLimited=true;}
                else for(const auto&K:Withdraw)Published.erase(K);
            }
            OverrideIdentities=std::move(Next);SourceRevision=Source->GetRevision();
            trace::Event("SourceHierarchyRegionalInvalidation",SourceRevision,Changed.size(),0,0,0,Withdraw.size());
            return true;
        }catch(const std::bad_alloc&){NoteExteriorClear(ExteriorClearReason::InvalidationAllocation);CancelPending();Runtime.ClearDistantVisuals();Published.clear();Counters.CapacityLimited=true;return false;}
        void Reset(ExteriorClearReason Reason=ExteriorClearReason::Reset){ForEachWork([](Work& W){W.Stop.request_stop();});ClearExterior(Reason);ClearDenied();AccountingScratch.reset();AccountingScratchAttempted=false;CompletionHandoff.Reset();PresentationSequence=0;BackpressureTracking=true;if(Active)Active->Stop.request_stop();CancelPending();++Epoch;Tiles.clear();PublishedExterior=false;ExteriorPlan.reset();ExteriorForced.clear();ExteriorVolume.clear();ExteriorKeys.clear();ExteriorRequired.clear();ExteriorCell.reset();ExteriorSourceRevision=0;Published.clear();PlannedKeys.clear();PlannedLeaves.clear();ProofKeys.clear();PriorityKeys.clear();Plan.reset();PlanCell.reset();ForcedRefinement.clear();PhysicalCapture.reset();PhysicalKeys.clear();RequiredFine.clear();RequiredRoots.clear();FaceCertificates.clear();OverrideIdentities.clear();SourceRevision=0;OptionalSplits=0;OptionalBudgetLimited=false;++OptionalEpoch;++FaceEpoch;CollarUnavailable=false;Runtime.ClearDistantVisuals();}
        bool CompletionCurrent(const CompletionIdentity&Identity,Clock::time_point Now)const{
            const auto At=Tiles.find(Identity.Key);
            return Identity.Epoch==Epoch&&At!=Tiles.end()&&At->second.Generation==Identity.Generation&&
                At->second.State==Status::Generating&&At->second.Issuer==Identity.Issuer&&
                Now<At->second.Deadline&&Check(Identity.Issuer);
        }
        void PruneCompletionHandoffs(){const auto Now=Clock::now();CompletionHandoff.Prune([&](const auto&Identity){return CompletionCurrent(Identity,Now);});}
        bool OfferCompletionHandoff(){
            PruneCompletionHandoffs();if(!CompletionHandoff.Size())return false;
            const auto*Head=CompletionHandoff.Get();
            const unsigned Blocked=unsigned(!Plan)|(unsigned(CollarUnavailable)<<1)|(unsigned(PhysicalBusy)<<2)|
                (unsigned(bool(Active))<<3)|(unsigned(bool(Pending))<<4)|
                (unsigned(!Policy||Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes)<<5)|
                (unsigned(!PhysicalCoverageCurrent())<<6);
            if(Blocked){trace::Event("SourceHierarchyCompletionGuard",Head->Generation,Blocked,Head->Key.X,Head->Key.Y,Head->Key.Z,CompletionHandoff.Size());return false;}
            // Publication still requires every plan epoch to match. Intake
            // uses its own live token/issuer/deadline and immutable work fences;
            // unrelated face/cohort changes cannot consume that token's grace.
            const unsigned Lag=unsigned(PlanForcedEpoch!=ForcedEpoch)|(unsigned(PlanFaceEpoch!=FaceEpoch)<<1)|
                (unsigned(PlanOptionalEpoch!=OptionalEpoch)<<2);
            const auto Now=Clock::now();
            const auto Offered=CompletionHandoff.Offer([&](const auto&Identity){return CompletionCurrent(Identity,Now);},Now);
            using Opportunity=SourceVisualCompletionHandoff<CompletionIdentity>::Opportunity;
            if(Offered==Opportunity::Grace){const auto&V=*CompletionHandoff.Get();trace::Event("SourceHierarchyCompletionGrace",V.Generation,Lag,V.Key.X,V.Key.Y,V.Key.Z,CompletionHandoff.Size());}
            if(Offered==Opportunity::Due){const auto&V=*CompletionHandoff.Get();trace::Event("SourceHierarchyCompletionHandoff",V.Generation,V.Key.Level,V.Key.X,V.Key.Y,V.Key.Z);}
            return Offered!=Opportunity::None;
        }
        static std::int64_t DiagnosticCell(double Value,double Spacing){
            const auto Cell=std::floor(Value/Spacing);
            return std::isfinite(Cell)&&Cell>=double(INT64_MIN)&&Cell<double(INT64_MAX)?std::int64_t(Cell):INT64_MIN;
        }
        ExteriorObserverProof ObserveExterior()const{
#if defined(GARGANTUAN_WORK_TRACE)
            if(trace::Recording()){
                SourceExteriorObserverDiagnostic Read;
                const auto Proof=ObserveSourceExteriorObserver(*Source,{Position.x,Position.y,Position.z},ReadVerified,Read);
                const std::array Eye{std::bit_cast<std::int64_t>(Position.x),std::bit_cast<std::int64_t>(Position.y),std::bit_cast<std::int64_t>(Position.z)};
                const ObserverDiagnostic Value{Epoch,Eye,Proof.Status,Proof.SamplesRead,Read};
                if(LastObserverDiagnostic!=Value){LastObserverDiagnostic=Value;
                    const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
                    trace::Event("SourceExteriorObserver",unsigned(Proof.Status),Epoch,DiagnosticCell(Position.x,Spacing),DiagnosticCell(Position.y,Spacing),DiagnosticCell(Position.z,Spacing),Proof.SamplesRead);
                    trace::Event("SourceExteriorObserverEye",unsigned(Proof.Status),Epoch,Eye[0],Eye[1],Eye[2],Proof.SamplesRead);
                    if(Read.Failed!=SourceExteriorObserverDiagnostic::Failure::None)
                        trace::Event("SourceExteriorObserverSample",unsigned(Read.Failed),Epoch,Read.Point.X,Read.Point.Y,Read.Point.Z,
                            std::uint64_t(std::uint16_t(Read.Value.Density))|(std::uint64_t(Read.Value.Material)<<16));
                }
                return Proof;
            }
#endif
            return ProveSourceExteriorObserver(*Source,{Position.x,Position.y,Position.z},ReadVerified);
        }
        void RefreshExteriorObserver(){
            trace::Scope ObserverTrace("SourceExteriorRefreshObserver");
            const bool Before=ExteriorPendingHold;ExteriorPendingHold=false;ExteriorObserver={};
            if(Policy&&Policy->SurfaceView==TerrainSurfaceView::HybridExterior){
                ExteriorObserver=ObserveExterior();
                if(Policy->MaterialBlending&&ExteriorPlan&&ReadCommitted&&ExteriorObserver.Status==ExteriorObserverStatus::Unknown&&Runtime.GetEditResourceInfo().PendingEdits){
                    const auto Intent=ProveSourceExteriorObserver(*Source,{Position.x,Position.y,Position.z},ReadCommitted);
                    ExteriorPendingHold=Intent.Status==ExteriorObserverStatus::Exterior;
                }
            }
            // Claim/Complete entry points may observe the transition first.
            // Latch it without erasing any borrowed Tile/iterator there.
            if(ExteriorPendingHold||ExteriorObserver.Status==ExteriorObserverStatus::Exterior)ExteriorHoldExitPending=false;
            else ExteriorHoldExitPending|=Before;
#if defined(GARGANTUAN_WORK_TRACE)
            ExteriorObserverFresh=Policy&&Policy->SurfaceView==TerrainSurfaceView::HybridExterior;
#endif
            if(Before!=ExteriorPendingHold)trace::Event("SourceExteriorPendingHold",ExteriorPendingHold,Epoch,
                DiagnosticCell(Position.x,Source->GetDefinition().Grid.GetSpacing()),DiagnosticCell(Position.y,Source->GetDefinition().Grid.GetSpacing()),
                DiagnosticCell(Position.z,Source->GetDefinition().Grid.GetSpacing()),unsigned(ExteriorObserver.Status));
        }
        void NoteExteriorClear(ExteriorClearReason Reason){
#if defined(GARGANTUAN_WORK_TRACE)
            if(trace::Recording()){
                const unsigned Flags=unsigned(PublishedExterior)|(unsigned(bool(ExteriorPlan))<<1)|(unsigned(bool(ExteriorVolumes))<<2)|
                    (unsigned(bool(ExteriorCapture))<<3)|(unsigned(!ExteriorKeys.empty())<<4)|(unsigned(bool(Active))<<5)|
                    (unsigned(bool(Pending))<<6)|(unsigned(ExteriorObserverFresh)<<7)|(unsigned(ExteriorVolumeCurrent)<<8)|(unsigned(bool(Plan))<<9);
                const auto Eye=ExteriorUpdateEye;
                const ClearDiagnostic Value{unsigned(Reason),Flags,Epoch,ExteriorObserver.Status,Eye,Published.size(),ExteriorKeys.size(),
                    ExteriorVolumes?ExteriorVolumes->Leaves.size():0,ExteriorPlan?ExteriorPlan->Leaves.size():0};
                if(LastClearDiagnostic!=Value){LastClearDiagnostic=Value;
                    const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
                    trace::Event("SourceExteriorClear",unsigned(Reason),Epoch,DiagnosticCell(std::bit_cast<double>(Eye[0]),Spacing),DiagnosticCell(std::bit_cast<double>(Eye[1]),Spacing),DiagnosticCell(std::bit_cast<double>(Eye[2]),Spacing),unsigned(ExteriorObserver.Status)|(std::uint64_t(Flags)<<8));
                    trace::Event("SourceExteriorClearEye",unsigned(Reason),Epoch,Eye[0],Eye[1],Eye[2],unsigned(ExteriorObserver.Status)|(std::uint64_t(Flags)<<8));
                    trace::Event("SourceExteriorClearShape",unsigned(Reason),Epoch,Value.Published,Value.Heights,Value.VolumeLeaves,Value.HeightLeaves);
                }
            }
#else
            (void)Reason;
#endif
        }
        void ClearExterior(ExteriorClearReason Reason){
            NoteExteriorClear(Reason);
            ExteriorPendingHold=ExteriorHoldExitPending=false;
            ExteriorCapture.reset();RootPlanOwed=true;RootFrontierCursor=0;RootGenerationOwed=true;BoundaryRecoveryCursor.reset();
            BoundaryRecoveryKeys.clear();BoundaryRecoveryIndexedCursor.reset();BoundaryRecoveryIndexComplete=true;BoundaryRecoveryFallbackTurn=false;
            if(RegionalSelectionMode==2)trace::Event("SourceHierarchyRootGenerationReset",unsigned(Reason),Epoch);
            ExteriorVolumeDraws.clear();
            if(ExteriorVolumes)PlanCell.reset(); // leaving a restricted forest requires the complete legacy plan again
            ForEachWork([&](Work& W){if(W.ExteriorDomainCut){
                W.Stop.request_stop();const auto At=Tiles.find(W.Key);
                if(At!=Tiles.end()&&At->second.Generation==W.Generation&&At->second.State==Status::Loading){auto&T=At->second;
                    T.Issuer={};T.State=Status::Requested;T.BoundaryRecoveryGeneration=0;if(Sequence!=UINT64_MAX)T.Generation=++Sequence;else T.State=Status::Failed;}
            }});
            if(PublishedExterior){CancelPending();Runtime.ClearDistantVisuals();Published.clear();PublishedExterior=false;}
            ForEachWork([](Work&W){if(W.Key.Kind==VisualTileKind::ExteriorHeight)W.Stop.request_stop();});
            for(auto&[K,T]:Tiles){T.NumericWait.reset();T.RefinementService=false;if(K.Kind==VisualTileKind::ExteriorHeight){PlannedKeys.erase(K);PlannedLeaves.erase(K);}}
            std::erase_if(Tiles,[](const auto&V){return V.first.Kind==VisualTileKind::ExteriorHeight;});
            InvalidateRegionalSelection();ExteriorKeys.clear();HeightMetadata.reset();EarlyExteriorPlanCursor.reset();ExteriorBatchPlanCursor.reset();ExteriorFreshPlanCursor.reset();ExteriorInterfaceCursor.reset();ExteriorFrontierCursor.reset();ExteriorPlan.reset();ExteriorRequired.clear();ExteriorCell.reset();
            ExteriorVolumes.reset();ExteriorVolumeCuts.clear();ExteriorVolumeRequired.clear();ExteriorVolumeEyeY=INT64_MAX;ExteriorVolumeCurrent=false;
        }
        static bool SameExteriorDomains(std::span<const SampleBox>A,std::span<const SampleBox>B){
            return A.size()==B.size()&&std::equal(A.begin(),A.end(),B.begin(),[](const auto&X,const auto&Y){return X.Min==Y.Min&&X.MaxExclusive==Y.MaxExclusive;});
        }
        static bool SameExteriorDraw(const RenderChunk&A,const RenderChunk&B){
            const auto&X=A.Resource;const auto&Y=B.Resource;
            return X.Mesh==Y.Mesh&&X.TopologyRevision==Y.TopologyRevision&&X.VertexRevision==Y.VertexRevision&&
                X.Vertices==Y.Vertices&&X.Indices==Y.Indices&&X.Indices16==Y.Indices16&&X.TerrainBlend==Y.TerrainBlend;
        }
        static bool ExteriorHeightPotential(VisualTileKey A,VisualTileKey B,double Spacing){
            const auto X=A.Minimum(Spacing),Y=B.Minimum(Spacing);
            const auto W=A.Span()*Spacing,V=B.Span()*Spacing;
            const auto Pad=.25*B.Stride()*Spacing+128*std::numeric_limits<float>::epsilon()*
                (1+glm::length(glm::abs(X))+glm::length(glm::abs(Y))+W+V);
            return X.x<=Y.x+V+Pad&&Y.x<=X.x+W+Pad&&X.z<=Y.z+V+Pad&&Y.z<=X.z+W+Pad;
        }
        static bool ExteriorHeightRead(const ExteriorInputs&I,VisualTileKey Target,VisualTileKey Peer){
            if(I.RegionalHeightReads&&I.RegionalHeightLocalized)return std::ranges::any_of(I.Heights,[&](const auto&H){return H.Key==Peer&&H.Payload;});
            if(!I.HeightReadEnvelope)return ExteriorHeightPotential(Target,Peer,I.Grid.GetSpacing());
            return ExteriorHeightReadPotential(I.Definition,I.Grid,{Target.X,Target.Z,Target.Level},
                Target.Minimum(I.Grid.GetSpacing()).y,{Peer.X,Peer.Z,Peer.Level});
        }
        bool CanReadExteriorHeightsLocally(VisualTileKey Target,ExteriorQuery*Query=nullptr)const{
            const ExteriorHeightKey H{Target.X,Target.Z,Target.Level};
            if(!ExteriorVolumes||!Source->GetExteriorHeight()||!PhysicalContact||PhysicalContact(H))return false;
            // COMPLETE desired leaves before any relevance/geometry/empty filter.
            const auto Indexed=Query?Query->HasVolumeAnchor(ExteriorVolumes->Leaves,H):std::optional<bool>{};
            if(Indexed){if(*Indexed)return false;}
            else for(const auto&K:ExteriorVolumes->Leaves)if(!K.Level&&ExteriorHeightCoreContact(H,{K.X,K.Z,0}))return false;
            const auto Raw=Runtime.CaptureRetainedPhysicalRender(),Fine=Runtime.CapturePhysicalRender();
            if(Raw&&!Raw->Chunks.empty()&&!Fine)return false;
            if(Query&&Query->PhysicalAnchorsDisjoint(Raw,Fine,H))return true;
            for(const auto&S:{Raw,Fine})if(S)for(const auto&[K,C]:S->Chunks)
                if(ExteriorHeightCoreContact(H,{K.X,K.Z,0}))return false;
            return true;
        }
        bool HeightMetadataCurrent(const std::shared_ptr<const std::vector<VisualTileKey>>&Value,ExteriorQuery*Query=nullptr)const{
            const auto Evaluate=[&]{trace::Scope MembershipTrace("SourceHeightMetadataMembership",Value?Value->size():0,ExteriorKeys.size());
                return SourceExteriorHeightMetadataCurrent(Value,ExteriorKeys);};
            // The exact immutable vector is pinned by the captured Plan. This
            // synchronous query cannot mutate or release that owning graph.
            // No witness survives Capture or any existing query invalidation.
            return Query?Query->CheckHeightMembership(Value.get(),Evaluate):Evaluate();
        }
        std::shared_ptr<const std::vector<VisualTileKey>>CaptureHeightMetadata(){
            if(!HeightMetadataCurrent(HeightMetadata))HeightMetadata=std::make_shared<const std::vector<VisualTileKey>>(ExteriorKeys.begin(),ExteriorKeys.end());
            return HeightMetadata;
        }
        bool ExteriorVolumePotential(VisualTileKey Target,const ExteriorVolumePin&V)const{
            return ExteriorVolumePotential(Target,V,Source->GetDefinition().Grid,ExteriorVolumes?std::span<const SampleBox>(ExteriorVolumes->Domains):std::span<const SampleBox>{});
        }
        static bool ExteriorVolumePotential(VisualTileKey Target,const ExteriorVolumePin&V,GridSpec Grid,std::span<const SampleBox>Domains,ExteriorQuery*Query=nullptr,const SourceVisualQueryDomains*Index=nullptr){
            const auto Spacing=Grid.GetSpacing();
            if(V.Physical)return ExteriorHeightPotential(Target,V.Key,Spacing);
            if(Query)Index=&Query->Domains;
            return SourceExteriorVolumeDomainPotential(Target,V.Key,Grid,Domains,Index);
        }
        static std::expected<ExteriorWarmInputs,SurfaceStatus>WarmExteriorInputs(const ExteriorInputs&I,VisualTileKey Target,
            std::size_t Budget,std::stop_token Stop){
            ExteriorWarmInputs W;const auto Metadata=65536+I.Heights.size()*sizeof(ExteriorHeightCoverPatch)+
                16*(sizeof(ExteriorHeightCoverVolume)+2*sizeof(std::shared_ptr<const SurfaceMesh>)+sizeof(std::size_t));
            if(Metadata>Budget)return std::unexpected(SurfaceStatus::WorkLimit);
            W.Heights.reserve(I.Heights.size());W.Volumes.reserve(16);W.Decoded.reserve(32);W.VolumeIndices.reserve(16);
            for(const auto&H:I.Heights)W.Heights.push_back({{H.Key.X,H.Key.Z,H.Key.Level},H.Payload.get(),H.YOrigin});
            VisualPayloadAccounting Live;
            const auto Read=[&](const std::shared_ptr<const SurfaceMesh>&Raw,const std::shared_ptr<const PackedVisualMesh>&Cold)
                ->std::expected<std::shared_ptr<const SurfaceMesh>,SurfaceStatus>{
                if(Raw)return Raw;if(!Cold)return std::shared_ptr<const SurfaceMesh>{};
                if(Live.Bytes()>Budget-Metadata||GetPackedVisualMeshDecodeWorkBytes(*Cold)>Budget-Metadata-Live.Bytes())return std::unexpected(SurfaceStatus::WorkLimit);
                auto Value=UnpackVisualMesh(*Cold,Stop);if(!Value)return std::unexpected(Value.error());
                Live.Retain(*Value);W.Decoded.push_back(*Value);return *Value;
            };
            for(std::size_t N=0;N<I.Volumes.size();++N){const auto&V=I.Volumes[N];
                if(!ExteriorVolumePotential(Target,V,I.Grid,I.Domains))continue;
                const bool Geometry=(V.Final&&!V.Final->Indices.empty())||bool(V.PackedFinal)||(V.Draw&&V.Draw->Resource.GetIndexCount());
                if(!Geometry)continue;
                if(W.Volumes.size()==16)return std::unexpected(SurfaceStatus::WorkLimit);
                auto Final=Read(V.Final,V.PackedFinal);if(!Final)return std::unexpected(Final.error());
                std::shared_ptr<const SurfaceMesh>Material;
                if(V.Base==V.Final&&V.PackedBase==V.PackedFinal&&*Final)Material=*Final;
                else{auto Base=Read(V.Base,V.PackedBase);if(!Base)return std::unexpected(Base.error());Material=*Base;}
                if(!Material&&V.Draw){
                    const auto CopyWork=65536+5*Count+sizeof(SurfaceMesh);
                    if(Live.Bytes()>Budget-Metadata||CopyWork>Budget-Metadata-Live.Bytes())return std::unexpected(SurfaceStatus::WorkLimit);
                    trace::Scope MaterialTrace("SourceExteriorMaterialInputs",N,V.Key.Level,V.Key.X,V.Key.Y,V.Key.Z);
                    auto Field=ExteriorRenderMaterial(V.Draw->Resource,V.Key.Stride()*I.Grid.GetSpacing(),Stop);
                    if(!Field)return std::unexpected(Field.error());Material=*Field;Live.Retain(Material);W.Decoded.push_back(Material);
                }
                if(!Material)return std::unexpected(SurfaceStatus::InvalidInput);
                // Grid1 closed-component omission is a canonical topology
                // premise, not a consequence of a level0 address. Added seam
                // topology needs its own witness; exact base/final aliases and
                // the verified canonical Fine role preserve that premise.
                const bool CanonicalTopology=V.Physical||(!V.Key.Level&&
                    ((V.Final&&V.Final==V.Base)||(V.PackedFinal&&V.PackedFinal==V.PackedBase)));
                W.VolumeIndices.push_back(N);W.Volumes.push_back({V.Key,V.Origin,Final->get(),*Final?nullptr:(V.Draw?&V.Draw->Resource:nullptr),Material.get(),true,CanonicalTopology,
                    V.CanonicalBaseTopology&&(CanonicalTopology||(!Material->Vertices.empty()&&!Material->Indices.empty()))});
            }
            W.Bytes=Metadata+Live.Bytes();return W;
        }
        static bool ExteriorLocalVolumeRead(const ExteriorInputs&I,VisualTileKey Target,const ExteriorHeightCoverPlan&P,
            std::span<const std::size_t>VolumeMap,std::size_t N){
            if(ExteriorVolumePotential(Target,I.Volumes[N],I.Grid,I.Domains))return true;
            return std::ranges::any_of(P.VolumeDependencies,[&](auto V){return V<VolumeMap.size()&&VolumeMap[V]==N;});
        }
        static std::size_t ExteriorLocalMetadataBytes(const ExteriorInputs&I,VisualTileKey Target,const ExteriorHeightCoverPlan&P,
            std::span<const std::size_t>VolumeMap,std::size_t Peers){
            std::size_t Heights{},Volumes{},Extra{};
            for(std::size_t N=0;N<I.Heights.size();++N)Heights+=(!I.RegionalHeightReads&&ExteriorHeightRead(I,Target,I.Heights[N].Key))||
                std::ranges::find(P.HeightDependencies,N)!=P.HeightDependencies.end();
            for(std::size_t N=0;N<I.Volumes.size();++N)if(ExteriorLocalVolumeRead(I,Target,P,VolumeMap,N)){
                ++Volumes;const auto&V=I.Volumes[N];Extra+=V.Coverage.size()*sizeof(VisualCoverageBox)+V.Neighbors.size()*sizeof(NeighborIdentity);}
            // Owned output plus temporary override-closure keys and result
            // growth coexist with the completed helper plan and warm decodes.
            // Empty potential addresses are counted independently of warm
            // geometry; the16-resource decoder limit is not their bound.
            return 65536+sizeof(ExteriorPreparedPlan)+sizeof(ExteriorInputs)+I.Definition.Version.capacity()+
                Heights*sizeof(ExteriorHeightPin)+Volumes*sizeof(ExteriorVolumePin)+Extra+
                2*(Heights+Volumes)*sizeof(VisualTileKey)+2*I.Overrides.size()*sizeof(VisualOverrideIdentity)+
                Peers*sizeof(std::pair<VisualTileKey,std::uint64_t>);
        }
        static std::shared_ptr<const ExteriorInputs>LocalizeExteriorInputs(const ExteriorInputs&I,VisualTileKey Target,
            const ExteriorHeightCoverPlan&P,std::span<const std::size_t>VolumeMap){
            auto L=std::make_shared<ExteriorInputs>();L->Definition=I.Definition;L->Grid=I.Grid;L->CanonicalBinding=I.CanonicalBinding;
            L->VisualBinding=I.VisualBinding;L->Epoch=I.Epoch;L->PolicyRevision=I.PolicyRevision;L->Target=Target;L->HeightReadEnvelope=I.HeightReadEnvelope;
            L->RegionalHeightReads=I.RegionalHeightReads;L->RegionalHeightLocalized=I.RegionalHeightReads;L->HeightMetadata=I.HeightMetadata;
            std::size_t HeightCount{},VolumeCount{};
            for(std::size_t N=0;N<I.Heights.size();++N)HeightCount+=(!I.RegionalHeightReads&&ExteriorHeightRead(I,Target,I.Heights[N].Key))||
                std::ranges::find(P.HeightDependencies,N)!=P.HeightDependencies.end();
            for(std::size_t N=0;N<I.Volumes.size();++N)VolumeCount+=ExteriorLocalVolumeRead(I,Target,P,VolumeMap,N);
            L->Heights.reserve(HeightCount);L->Volumes.reserve(VolumeCount);
            std::vector<VisualTileKey>Keys;Keys.reserve(HeightCount+VolumeCount);
            for(std::size_t N=0;N<I.Heights.size();++N)if((!I.RegionalHeightReads&&ExteriorHeightRead(I,Target,I.Heights[N].Key))||
                std::ranges::find(P.HeightDependencies,N)!=P.HeightDependencies.end()){L->Heights.push_back(I.Heights[N]);Keys.push_back(I.Heights[N].Key);}
            for(std::size_t N=0;N<I.Volumes.size();++N)if(ExteriorLocalVolumeRead(I,Target,P,VolumeMap,N)){
                L->Volumes.push_back(I.Volumes[N]);Keys.push_back(I.Volumes[N].Key);}
            L->Overrides=CaptureVisualOverrideClosure(I.Overrides,Keys);
            L->HeightRowsBound=I.HeightRowsBound&&SourceExteriorHeightRowsBound(L->Heights,L->HeightMetadata,L->Grid,true);
            L->HeightReadClosureBound=I.HeightReadClosureBound&&I.Target==Target&&L->HeightRowsBound&&
                SourceExteriorHeightPositiveReadsRetained(I.Heights,L->Heights,[&](auto K){return ExteriorHeightRead(I,Target,K);});return L;
        }
        static const ExteriorHeightPin*ExteriorTarget(const ExteriorInputs&I,VisualTileKey Key){
            const auto At=std::ranges::find(I.Heights,Key,&ExteriorHeightPin::Key);return At==I.Heights.end()?nullptr:&*At;
        }
        static ExteriorHeightCoverInput ExteriorBuildInput(const ExteriorInputs&I,const ExteriorHeightPin&H){
            return {I.Definition,I.Grid,{H.Key.X,H.Key.Z,H.Key.Level},H.YOrigin,*H.Payload,{},{},I.CanonicalBinding,I.HeightReadEnvelope,I.RegionalHeightReads};
        }
        static bool ExteriorTouches(VisualTileKey A,VisualTileKey B){
            return SourceVisualHeightTouches(A,B);
        }
        template<class Visit>void VisitExteriorContacts(Visit&&Pair)const{
            const auto&D=Source->GetExteriorHeight();
            VisitSourceVisualHeightContacts(ExteriorKeys,[&](auto X,auto Z,auto L){return D?ExteriorRenderKey({X,Z,L},*D,Source->GetDefinition().Grid):VisualTileKey{};},
                std::forward<Visit>(Pair),bool(D));
        }
        bool ExteriorPlanCurrent(VisualTileKey Key,ExteriorQuery*Query=nullptr)const{
            const auto Evaluate=[&]{const auto At=Tiles.find(Key);return At!=Tiles.end()&&At->second.ExteriorPrepared&&At->second.ExteriorPrepared->Plan&&
                At->second.ExteriorPrepared->Local&&ExteriorInputsCurrent(*At->second.ExteriorPrepared->Local,Query);};
            return Query?Query->Check(Key,ExteriorQueryFact::Plan,Evaluate):Evaluate();
        }
        bool ExteriorPlansCompatible(VisualTileKey Key,ExteriorQuery*Query=nullptr,ExteriorRootWait*Wait=nullptr)const{
            const auto Evaluate=[&]{
            if(!ExteriorPlanCurrent(Key,Query)){if(Wait)Wait->Reason=5;return false;}const auto&A=*Tiles.at(Key).ExteriorPrepared;
            const auto Check=[&](VisualTileKey Other){
                if(!ExteriorPlanCurrent(Other,Query)){if(Wait){Wait->Reason=7;Wait->Peer=Other;}return false;}const auto&B=*Tiles.at(Other).ExteriorPrepared;
                const bool Forward=std::ranges::find(A.Compatible,std::pair{Other,B.Version})!=A.Compatible.end();
                const bool Backward=std::ranges::find(B.Compatible,std::pair{Key,A.Version})!=B.Compatible.end();
                if(!Forward&&!Backward&&Wait){Wait->Reason=8;Wait->Peer=Other;}
                return Forward||Backward;
            };
            if(Query){const auto&D=Source->GetExteriorHeight();
                Query->CaptureHeightContacts(ExteriorKeys,[&](auto X,auto Z,auto L){return D?ExteriorRenderKey({X,Z,L},*D,Source->GetDefinition().Grid):VisualTileKey{};},bool(D));
                if(const auto Result=Query->AllHeightNeighbors(Key,Check))return *Result;
            }
            for(const auto&Other:ExteriorKeys)if(Other!=Key&&ExteriorTouches(Key,Other)&&!Check(Other))return false;
            return true;};
            return Query?Query->Check(Key,ExteriorQueryFact::Compatible,Evaluate):Evaluate();
        }
        bool ExteriorRootBuildScope(ExteriorHeightKey Root)const{
            if(!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||
                std::ranges::find(ExteriorPlan->Roots,Root)==ExteriorPlan->Roots.end()||
                !HasExteriorHeightRootCover(Root,ExteriorPlan->Leaves))return false;
            for(const auto&K:Published)if(ExteriorRootOverlaps(Root,K)&&
                (K.Kind!=VisualTileKind::ExteriorHeight||!Root.Contains({K.X,K.Z,K.Level})))return false;
            return true;
        }
        bool ExteriorRootPlansCompatible(VisualTileKey Key,ExteriorHeightKey Root,ExteriorQuery*Query=nullptr,ExteriorRootWait*Wait=nullptr)const{
            // This prospective cohort must NEVER populate the global
            // Compatible fact. Only identical own-input Plan facts are shared.
            if(!ExteriorPlanCurrent(Key,Query)){if(Wait)Wait->Reason=5;return false;}
            const auto&A=*Tiles.at(Key).ExteriorPrepared;
            const auto Check=[&](VisualTileKey Other){
                if(!Root.Contains({Other.X,Other.Z,Other.Level}))return true;
                if(!ExteriorPlanCurrent(Other,Query)){if(Wait){Wait->Reason=7;Wait->Peer=Other;}return false;}
                const auto&B=*Tiles.at(Other).ExteriorPrepared;
                const bool Forward=std::ranges::find(A.Compatible,std::pair{Other,B.Version})!=A.Compatible.end();
                const bool Backward=std::ranges::find(B.Compatible,std::pair{Key,A.Version})!=B.Compatible.end();
                if(!Forward&&!Backward&&Wait){Wait->Reason=8;Wait->Peer=Other;}
                return Forward||Backward;
            };
            if(Query){const auto&D=Source->GetExteriorHeight();
                Query->CaptureHeightContacts(ExteriorKeys,[&](auto X,auto Z,auto L){return D?ExteriorRenderKey({X,Z,L},*D,Source->GetDefinition().Grid):VisualTileKey{};},bool(D));
                if(const auto Result=Query->AllHeightNeighbors(Key,Check))return *Result;
            }
            for(const auto&Other:ExteriorKeys)if(Other!=Key&&ExteriorTouches(Key,Other)&&!Check(Other))return false;
            return true;
        }
        bool ExteriorLocalBuildCurrent(const Work&Job,ExteriorQuery*Query=nullptr)const{
            if(!Job.ExteriorLocalBuild||Job.ExteriorStage!=ExteriorWorkStage::Build||!Job.ExteriorPrior||
                !Job.ExteriorPrior->Plan||!Job.ExteriorPrior->Local||Job.ExteriorCapture!=Job.ExteriorPrior->Local||
                !(Job.ExteriorCapture->HeightReadEnvelope||Job.ExteriorCapture->RegionalHeightReads)||Job.ExteriorCapture->Target!=Job.Key||
                !ExteriorPlanCurrent(Job.Key,Query)||Tiles.at(Job.Key).ExteriorPrepared!=Job.ExteriorPrior||
                !(Job.ExteriorBuildRoot?ExteriorRootBuildScope(*Job.ExteriorBuildRoot)&&
                    Job.ExteriorBuildRoot->Contains({Job.Key.X,Job.Key.Z,Job.Key.Level})&&
                    ExteriorRootPlansCompatible(Job.Key,*Job.ExteriorBuildRoot,Query):ExteriorPlansCompatible(Job.Key,Query))||
                !PhysicalCoverageCurrent())return false;
            // Every touching edge/corner is required, including new negative
            // members. Pin exact plan objects/versions, not derived mesh output.
            std::size_t N{};
            for(const auto&K:ExteriorKeys)if(K!=Job.Key&&ExteriorTouches(Job.Key,K)){
                if(Job.ExteriorBuildRoot&&!Job.ExteriorBuildRoot->Contains({K.X,K.Z,K.Level}))continue;
                if(N==Job.ExteriorPeerKeys.size()||Job.ExteriorPeerKeys[N]!=K||
                    N==Job.ExteriorPeers.size()||Tiles.at(K).ExteriorPrepared!=Job.ExteriorPeers[N])return false;
                ++N;
            }
            return N==Job.ExteriorPeerKeys.size()&&N==Job.ExteriorPeers.size();
        }
        bool ExteriorHeightOutput(VisualTileKey K,const Tile&T)const{
            if(T.Mesh||T.PackedMesh)return true;
            if(!T.DerivedRetired||!Published.contains(K)||T.ExteriorPublishedVersion!=T.ExteriorBuiltVersion||
                T.PublishedContent.Epoch!=Epoch||T.PublishedContent.Generation!=T.Generation)return false;
            const auto Current=Runtime.CaptureRender();if(!Current)return false;const auto At=Current->VisualTiles.find(K);
            return At!=Current->VisualTiles.end()&&At->second.Resource.Mesh==T.PublishedVisualMesh;
        }
        bool ExteriorProvisionalBuildCurrent(const Work&Job,ExteriorQuery*Query=nullptr)const{
            if(!Job.ExteriorProvisionalBuild||!Job.ExteriorLocalBuild||Job.ExteriorStage!=ExteriorWorkStage::Build||
                !Job.ExteriorPrior||!Job.ExteriorPrior->Plan||!Job.ExteriorPrior->Local||
                Job.ExteriorCapture!=Job.ExteriorPrior->Local||Job.ExteriorCapture->Target!=Job.Key||
                !Job.ExteriorPeerKeys.empty()||!Job.ExteriorPeers.empty()||Job.ExteriorBuildRoot||
                !ExteriorPlanCurrent(Job.Key,Query)||Tiles.at(Job.Key).ExteriorPrepared!=Job.ExteriorPrior||
                !PhysicalCoverageCurrent())return false;
            // Unrendered singleton only. This proves the immutable numerical
            // read closure, never global or actual presentation compatibility.
            return true;
        }
#if defined(_MSC_VER)
        __declspec(noinline)
#elif defined(__GNUC__)
        __attribute__((noinline))
#endif
        bool SelectMixedExteriorFresh(std::set<VisualTileKey>&Wanted,std::size_t*Interfaces)const{
            // Keep query storage out of the supplied-query call frame. Step
            // may own one query while its collector owns another; never add
            // a third160KiB optional merely to bypass its construction.
            ExteriorQuery Local;CaptureExteriorQuery(Local);
            return SelectMixedExteriorCurrent(Wanted,Interfaces,&Local,false);
        }
        bool SelectMixedExterior(std::set<VisualTileKey>&Wanted,std::size_t*Interfaces=nullptr,ExteriorQuery*Query=nullptr,bool SameStep=false)const{
            return Query?SelectMixedExteriorCurrent(Wanted,Interfaces,Query,SameStep):SelectMixedExteriorFresh(Wanted,Interfaces);
        }
        #if defined(_MSC_VER)
        __declspec(noinline)
        #elif defined(__GNUC__)
        __attribute__((noinline))
        #endif
        bool SelectExteriorHeightAdditionFresh(ExteriorHeightKey Root,VisualPublicationCover&Cover)const{
            ExteriorQuery Query;CaptureExteriorQuery(Query);return SelectExteriorHeightAdditionCurrent(Root,Cover,&Query);
        }
        bool SelectExteriorHeightAddition(ExteriorHeightKey Root,VisualPublicationCover&Cover,ExteriorQuery*Query,std::optional<VisualTileKey>*ProofTarget=nullptr,ExteriorRootWait*Wait=nullptr)const{
            return Query?SelectExteriorHeightAdditionCurrent(Root,Cover,Query,ProofTarget,Wait):SelectExteriorHeightAdditionFresh(Root,Cover);
        }
        static bool ExteriorRootOverlaps(ExteriorHeightKey Root,VisualTileKey K){
            const auto A=Root.Span(),B=K.Span();
            return Root.X*A<(K.X+1)*B&&K.X*B<(Root.X+1)*A&&Root.Z*A<(K.Z+1)*B&&K.Z*B<(Root.Z+1)*A;
        }
        enum class ExteriorRetirementRejection:unsigned{
            Outside=0,MissingPlan,EmptyRoots,MissingVolumes,VolumesNotCurrent,MissingDefinition,MissingPhysicalReader,
            CurrentVolume,CurrentHeight,MissingRenderSnapshot,MissingTile,DrawMeshMismatch,DrawIdentityMismatch,
            NoDrawEpoch,NoDrawGeneration,NoDrawHasDraw,NoDrawPayload,NoDrawCertificate,NoDrawPublishedMesh,NoDrawRenderRow,NoDrawIdentity,
            InvalidFootprint,InvalidRoot,RootContact,InvalidRequiredFine,RequiredFineContact,InvalidRequiredVolume,RequiredVolumeContact,
            InvalidRequiredHeight,RequiredHeightContact,PhysicalCoverUnknown,PhysicalDemandContact,RawWithoutFine,
            RawBoundsUnknown,RawContact,FineBoundsUnknown,FineContact,InvalidHeightPeer,HeightReadPotential,VolumePotential,
            HeightWithoutDraw,UnknownVolumeSupport,CurrentVolumeSupportContact
        };
        ExteriorDrawEnvelope CaptureExteriorVolumeSupport(const RenderState&Current,ExteriorQuery*Query)const{
            if(Query&&Query->VolumeSupport.Captured){const auto&V=Query->VolumeSupport;
                return {V.Known,V.Empty,{V.Minimum,V.Maximum}};}
            ExteriorDrawEnvelope Result;const auto Grid=Source->GetDefinition().Grid;
            for(const auto&K:ExteriorVolumes->Leaves){
                Result.Include(ExteriorVolumeHaloFootprint(K,Grid));
                const auto At=Current.VisualTiles.find(K);if(At==Current.VisualTiles.end())continue;
                const auto Identity=ExteriorVolumeDraws.find(K);
                if(Identity==ExteriorVolumeDraws.end()||Identity->second!=std::tuple{At->second.Resource.Mesh,At->second.Resource.TopologyRevision,At->second.Resource.VertexRevision}){
                    Result.Include(std::nullopt);continue;}
                Result.Include(ExteriorPublishedFootprint(K,Grid,At->second));
            }
            if(Query)Query->VolumeSupport={true,Result.Known,Result.Empty,Result.Bounds.Minimum,Result.Bounds.Maximum};
            return Result;
        }
        ExteriorRetirementRejection EvaluateExteriorRetirement(VisualTileKey Key,ExteriorQuery*Query,
            std::uint64_t*Generation=nullptr,unsigned*NoDraw=nullptr)const{
                using Reason=ExteriorRetirementRejection;
                if(!ExteriorPlan)return Reason::MissingPlan;
                if(ExteriorPlan->Roots.empty())return Reason::EmptyRoots;
                if(!ExteriorVolumes)return Reason::MissingVolumes;
                if(!ExteriorVolumeCurrent)return Reason::VolumesNotCurrent;
                if(!Source->GetExteriorHeight())return Reason::MissingDefinition;
                if(!PhysicalContact)return Reason::MissingPhysicalReader;
                if(std::ranges::find(ExteriorVolumes->Leaves,Key)!=ExteriorVolumes->Leaves.end())return Reason::CurrentVolume;
                if(ExteriorKeys.contains(Key))return Reason::CurrentHeight;
                const auto Grid=Source->GetDefinition().Grid;const auto Current=Runtime.CaptureRender();
                const auto At=Tiles.find(Key);if(!Current)return Reason::MissingRenderSnapshot;
                if(At==Tiles.end())return Reason::MissingTile;
                const auto Draw=Current->VisualTiles.find(Key);
                std::optional<ExteriorDrawFootprint>Footprint;
                if(Draw!=Current->VisualTiles.end()){
                    if(Draw->second.Resource.Mesh!=At->second.PublishedVisualMesh)return Reason::DrawMeshMismatch;
                    if(const auto Identity=ExteriorVolumeDraws.find(Key);Identity!=ExteriorVolumeDraws.end()&&
                        Identity->second!=std::tuple{Draw->second.Resource.Mesh,Draw->second.Resource.TopologyRevision,Draw->second.Resource.VertexRevision})return Reason::DrawIdentityMismatch;
                    Footprint=ExteriorPublishedFootprint(Key,Grid,Draw->second);
                }else{
                    if(Key.Kind==VisualTileKind::ExteriorHeight)return Reason::HeightWithoutDraw;
                    const auto&T=At->second;
                    // This row contributes no admitted output or coverage.
                    // Withdrawal uses committed history and the fresh support
                    // proof below, not retention/admission currentness.
                    const ExteriorCommittedNoDrawState State{.Published=T.PublishedContent,
                        .HasDraw=T.HasDraw,.HasPayload=bool(T.Mesh||T.PackedMesh||T.Base||T.PackedBase),.EmptyCertificate=HasEmptyProof(Key),
                        .PublishedMesh=T.PublishedVisualMesh.IsValid(),.RenderRow=false,.DrawIdentity=ExteriorVolumeDraws.contains(Key)};
                    if(!ExteriorCommittedNoDrawRetirement(State)){
                        if(!State.Published.Epoch)return Reason::NoDrawEpoch;
                        if(!State.Published.Generation)return Reason::NoDrawGeneration;
                        if(State.HasDraw)return Reason::NoDrawHasDraw;
                        if(State.HasPayload)return Reason::NoDrawPayload;
                        if(!State.EmptyCertificate)return Reason::NoDrawCertificate;
                        if(State.PublishedMesh)return Reason::NoDrawPublishedMesh;
                        if(State.RenderRow)return Reason::NoDrawRenderRow;
                        return Reason::NoDrawIdentity;
                    }
                    Footprint=ExteriorLogicalFootprint(Key,Grid);
                }
                if(!Footprint)return Reason::InvalidFootprint;
                const auto Contact=[&](VisualTileKey K,Reason Invalid,Reason Touch){
                    const auto Other=ExteriorLogicalFootprint(K,Grid);
                    return !Other?Invalid:ExteriorFootprintsTouch(*Footprint,*Other)?Touch:Reason::Outside;};
                for(const auto&R:ExteriorPlan->Roots){if(!R.IsValid())return Reason::InvalidRoot;
                    const auto Result=Contact({R.X,0,R.Z,R.Level,VisualTileKind::ExteriorHeight},Reason::InvalidRoot,Reason::RootContact);if(Result!=Reason::Outside)return Result;}
                for(const auto&K:RequiredFine){const auto Result=Contact(K,Reason::InvalidRequiredFine,Reason::RequiredFineContact);if(Result!=Reason::Outside)return Result;}
                for(const auto&K:ExteriorVolumeRequired){const auto Result=Contact(K,Reason::InvalidRequiredVolume,Reason::RequiredVolumeContact);if(Result!=Reason::Outside)return Result;}
                for(const auto&K:ExteriorRequired){if(!K.IsValid())return Reason::InvalidRequiredHeight;
                    if(!ExteriorHeightRequirementInRoots(K,ExteriorPlan->Roots))continue;
                    const auto Result=Contact({K.X,0,K.Z,K.Level,VisualTileKind::ExteriorHeight},Reason::InvalidRequiredHeight,Reason::RequiredHeightContact);if(Result!=Reason::Outside)return Result;}
                if(Key.Kind==VisualTileKind::ExteriorHeight){const auto Support=CaptureExteriorVolumeSupport(*Current,Query);
                    if(!Support.Known)return Reason::UnknownVolumeSupport;
                    if(Support.Touches(*Footprint))return Reason::CurrentVolumeSupportContact;}
                bool PhysicalReported{};
                if(ExteriorPhysicalDemandTouches(*Footprint,Key,Grid,[&](auto H){const bool Result=PhysicalContact(H);PhysicalReported|=Result;return Result;}))
                    return PhysicalReported?Reason::PhysicalDemandContact:Reason::PhysicalCoverUnknown;
                const auto Raw=Runtime.CaptureRetainedPhysicalRender(),Fine=Runtime.CapturePhysicalRender();
                if(Raw&&!Raw->Chunks.empty()&&!Fine)return Reason::RawWithoutFine;
                bool IsRaw=true;
                for(const auto&S:{Raw,Fine}){
                    if(S)for(const auto&[K,C]:S->Chunks){
                        const auto Bounds=ExteriorPublishedFootprint({K.X,K.Y,K.Z,0},Grid,C);
                        if(!Bounds)return IsRaw?Reason::RawBoundsUnknown:Reason::FineBoundsUnknown;
                        if(ExteriorFootprintsTouch(*Footprint,*Bounds))return IsRaw?Reason::RawContact:Reason::FineContact;}
                    IsRaw=false;
                }
                const auto&D=*Source->GetExteriorHeight();ExteriorVolumePin Volume;Volume.Key=Key;
                if(Query&&Key.Kind==VisualTileKind::ExteriorHeight){
                    if(!Query->RetirementHeightReadsCaptured){
                        trace::Scope CaptureTrace("SourceExteriorRetirementHeightUnion",ExteriorKeys.size());
                        for(const auto&H:ExteriorKeys){
                            if(!H.IsValid()||H.Kind!=VisualTileKind::ExteriorHeight){Query->RetirementHeightReads.Known=false;break;}
                            Query->RetirementHeightReads.Include(D,Grid,{H.X,H.Z,H.Level},H.Minimum(Grid.GetSpacing()).y);
                        }
                        Query->RetirementHeightReadsCaptured=true;
                    }
                    if(Query->RetirementHeightReads.Disjoint({Key.X,Key.Z,Key.Level},Grid)){
                        if(Generation)*Generation=At->second.Generation;
                        if(NoDraw)*NoDraw=Draw==Current->VisualTiles.end()?1:0;
                        return Reason::Outside;
                    }
                }
                for(const auto&H:ExteriorKeys){if(!H.IsValid())return Reason::InvalidHeightPeer;
                    if(ExteriorHeightReadPotential(D,Grid,{H.X,H.Z,H.Level},H.Minimum(Grid.GetSpacing()).y,{Key.X,Key.Z,Key.Level}))return Reason::HeightReadPotential;
                    if(Key.Kind==VisualTileKind::Volume&&ExteriorVolumePotential(H,Volume,Grid,ExteriorVolumes->Domains,Query))return Reason::VolumePotential;}
                if(Generation)*Generation=At->second.Generation;
                if(NoDraw)*NoDraw=Draw==Current->VisualTiles.end()?1:0;
                return Reason::Outside;
        }
        bool OutsideCurrentExteriorDemand(VisualTileKey Key,ExteriorQuery*Query)const{
            // Independent of the root being replaced; no fact survives this
            // immutable Main query. Uncached rows evaluate the same full proof.
            if(Key.Kind!=VisualTileKind::Volume&&Key.Kind!=VisualTileKind::ExteriorHeight)return false;
            if(!Query&&Key.Kind==VisualTileKind::Volume)return false; // original volume caller contract
            // This exact current-demand denial is also in the evaluator. Keep
            // ordinary current heights out of the withdrawal-attempt trace;
            // they cannot retire in this immutable read-decision scope.
            if(Key.Kind==VisualTileKind::ExteriorHeight&&ExteriorKeys.contains(Key))return false;
            const auto Evaluate=[&]{
                trace::Scope ProofTrace("SourceExteriorDemandRetirementProof",0,Key.Level,Key.X,Key.Y,Key.Z);
                std::uint64_t Generation{};unsigned NoDraw{};
                if(EvaluateExteriorRetirement(Key,Query,&Generation,&NoDraw)!=ExteriorRetirementRejection::Outside)return false;
                trace::Event("SourceExteriorDemandRetirementEligible",Generation,Key.Level,Key.X,Key.Y,Key.Z,NoDraw|(unsigned(Key.Kind)<<8));return true;
            };
            // Retained-proof role checks also take the identical fresh height
            // proof without a Query. Nothing is cached across that call.
            return Query?Query->OutsideDemand(Key,Evaluate):Evaluate();
        }
        bool RetainExteriorRootDraw(ExteriorHeightKey Root,VisualTileKey Key,ExteriorQuery*Query=nullptr)const{
            if(!Published.contains(Key))return false;
            if(!ExteriorRootOverlaps(Root,Key))return !OutsideCurrentExteriorDemand(Key,Query);
            if(Key.Kind!=VisualTileKind::ExteriorHeight||!ExteriorKeys.contains(Key))return false;
            const auto At=Tiles.find(Key);if(At==Tiles.end())return false;const auto&T=At->second;
            return !T.PublicationDirty&&T.ExteriorPrepared&&T.ExteriorPublished&&T.PublishedContent.Epoch==Epoch&&
                T.PublishedContent.Generation==T.Generation&&T.ExteriorPublishedVersion==T.ExteriorBuiltVersion&&
                T.ExteriorPublished->Version==T.ExteriorPrepared->Version&&
                T.ExteriorPublished->Plan==T.ExteriorPrepared->Plan&&T.ExteriorPublished->Local==T.ExteriorPrepared->Local&&
                RetainedExteriorPlanCurrent(Key,T.ExteriorPublished);
        }
        bool SelectExteriorHeightAdditionCurrent(ExteriorHeightKey Root,VisualPublicationCover&Cover,ExteriorQuery*Query,std::optional<VisualTileKey>*ProofTarget=nullptr,ExteriorRootWait*Wait=nullptr)const{
            const auto Fail=[&](unsigned Reason,std::optional<VisualTileKey>Key={}){
                if(Wait){Wait->Reason=Reason;Wait->Leaf=Key;if(Key){const auto At=Tiles.find(*Key);if(At!=Tiles.end()){
                    Wait->Generation=At->second.Generation;Wait->BuiltVersion=At->second.ExteriorBuiltVersion;
                    Wait->PlanVersion=At->second.ExteriorPrepared?At->second.ExteriorPrepared->Version:0;}}}
                return false;
            };
            if(!Query||!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||
                !ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||SimpleExteriorShape()||
                !ExteriorPlan->RequiredComplete||!ExteriorVolumes->RequiredComplete||!ExteriorContainsView()||
                PhysicalExclusion||!PhysicalCoverageCurrent()||Runtime.GetEditResourceInfo().PendingEdits||
                std::ranges::find(ExteriorPlan->Roots,Root)==ExteriorPlan->Roots.end())return Fail(1);
            if(!HasExteriorHeightRootCover(Root,ExteriorPlan->Leaves))return Fail(2);
            // Replacement is confined to one exact height-only root. A volume
            // or an old parent crossing that root still needs a larger cohort.
            for(const auto&K:Published)if(ExteriorRootOverlaps(Root,K)&&
                (K.Kind!=VisualTileKind::ExteriorHeight||!Root.Contains({K.X,K.Z,K.Level})))return Fail(3,K);
            bool Changed=std::ranges::any_of(Published,[&](auto K){return ExteriorRootOverlaps(Root,K)&&!ExteriorKeys.contains(K);});
            for(const auto&L:ExteriorPlan->Leaves)if(Root.Contains(L.Key)){
                const auto&D=*Source->GetExteriorHeight();const auto K=ExteriorRenderKey(L.Key,D,Source->GetDefinition().Grid);
                const auto At=Tiles.find(K);if(At==Tiles.end())return Fail(4,K);const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.ExteriorPrepared||!T.ExteriorPrepared->Local)return Fail(4,K);
                if(!ExteriorRootPlansCompatible(K,Root,Query,Wait))return Fail(Wait&&Wait->Reason?Wait->Reason:6,K);
                if(T.ExteriorBuiltVersion!=T.ExteriorPrepared->Version)return Fail(9,K);
                if(!ExteriorHeightOutput(K,T))return Fail(10,K);
                if(!ExteriorQuality(K,T))return Fail(11,K);
                if(ExteriorHasOverrides(*Source,L.Key))return Fail(12,K);
                if(!PublishedExteriorInputsCurrent(*T.ExteriorPrepared->Local))return Fail(13,K);
                if(!Changed)Changed=!RetainExteriorRootDraw(Root,K,Query);
            }
            if(!Changed)return Fail(14);
            // Offer certificate work only after the entire new root's current
            // CPU cover passes. Re-certification does not rebuild its geometry.
            for(const auto&L:ExteriorPlan->Leaves)if(Root.Contains(L.Key)){
                const auto K=ExteriorRenderKey(L.Key,*Source->GetExteriorHeight(),Source->GetDefinition().Grid);
                const auto&T=Tiles.at(K);
                if(RetainExteriorRootDraw(Root,K,Query))continue;
                for(const auto&Other:Published)if(Other.Kind==VisualTileKind::ExteriorHeight&&
                    ExteriorTouches(K,Other)&&RetainExteriorRootDraw(Root,Other,Query)){
                    const auto&P=Tiles.at(Other);
                    if(!RetainedExteriorPlanCurrent(Other,P.ExteriorPublished)){if(Wait)Wait->Peer=Other;return Fail(15,K);}
                    if(P.ExteriorPrepared&&P.ExteriorPublished->Version==P.ExteriorPrepared->Version&&
                        P.ExteriorPublished->Plan==P.ExteriorPrepared->Plan&&P.ExteriorPublished->Local==P.ExteriorPrepared->Local&&
                        P.ExteriorPublishedVersion==P.ExteriorBuiltVersion&&
                        ExteriorPlanCurrent(Other,Query)&&
                        (std::ranges::find(T.ExteriorPrepared->Compatible,std::pair{Other,P.ExteriorPublished->Version})!=T.ExteriorPrepared->Compatible.end()||
                         std::ranges::find(P.ExteriorPublished->Compatible,std::pair{K,T.ExteriorPrepared->Version})!=P.ExteriorPublished->Compatible.end()))continue;
                    const auto At=std::ranges::find_if(T.ExteriorPrepared->RetainedProofs,[&](const auto&V){
                        return V.Key==Other&&V.Version==P.ExteriorPublished->Version;});
                    if(At==T.ExteriorPrepared->RetainedProofs.end()){
                        if(ProofTarget)*ProofTarget=K;if(Wait)Wait->Peer=Other;return Fail(16,K);
                    }
                    if(!At->Compatible){if(Wait)Wait->Peer=Other;return Fail(17,K);}
                }
            }
            if(ObserveExterior().Status!=ExteriorObserverStatus::Exterior)return Fail(18);
            const auto Current=Runtime.CaptureRender();
            for(const auto&K:Published)if(RetainExteriorRootDraw(Root,K,Query)){const auto At=Tiles.find(K);if(At==Tiles.end())return Fail(19,K);const auto&T=At->second;
                if(K.Kind==VisualTileKind::ExteriorHeight){
                    if(!T.ExteriorPublished||!T.ExteriorPublished->Local||!ExteriorQuality(K,T,true)||
                        !PublishedExteriorInputsCurrent(*T.ExteriorPublished->Local)||!Current)return Fail(19,K);
                    const auto Draw=Current->VisualTiles.find(K);
                    if(Draw==Current->VisualTiles.end()||Draw->second.Resource.Mesh!=T.PublishedVisualMesh)return Fail(19,K);
                }else{
                    if(!PublishedExterior||std::ranges::find(ExteriorVolumes->Leaves,K)==ExteriorVolumes->Leaves.end()||!PublishedVisualCoverageCurrent(K))return Fail(19,K);
                    if(T.HasDraw){if(!Current)return Fail(19,K);const auto Draw=Current->VisualTiles.find(K);const auto Identity=ExteriorVolumeDraws.find(K);
                        if(Draw==Current->VisualTiles.end()||Identity==ExteriorVolumeDraws.end()||Draw->second.Resource.Mesh!=T.PublishedVisualMesh||
                            Identity->second!=std::tuple{Draw->second.Resource.Mesh,Draw->second.Resource.TopologyRevision,Draw->second.Resource.VertexRevision})return Fail(19,K);}
                }
            }
            // Incomplete roots allocate no selection sets and do not repeatedly
            // walk the complete retained-payload graph merely to report a wait.
            const auto Scratch=65536+(Published.size()+ExteriorKeys.size())*3*(sizeof(VisualTileKey)+3*sizeof(void*));
            if(!FitsSourceVisualPayload(Charge().Bytes(),Scratch,PayloadBudget()))return Fail(20);
            for(const auto&K:Published)if(RetainExteriorRootDraw(Root,K,Query)){Cover.Wanted.insert(K);Cover.Retained.insert(K);}
            for(const auto&L:ExteriorPlan->Leaves)if(Root.Contains(L.Key))Cover.Wanted.insert(ExteriorRenderKey(L.Key,*Source->GetExteriorHeight(),Source->GetDefinition().Grid));
            return (Cover.Wanted!=Published||Cover.Wanted!=Cover.Retained)?true:Fail(14);
        }
        bool SelectMixedExteriorCurrent(std::set<VisualTileKey>&Wanted,std::size_t*Interfaces,ExteriorQuery*Query,bool SameStep)const{
            trace::Scope SelectionTrace("SourceExteriorSelectMixed",0,SameStep?Query->Count:0,0,0,0,SameStep?1:0);
            // All callers, including Poll/publication validation, share one
            // exact currentness traversal within this pure selection. A caller
            // may supply its enclosing immutable read-decision scope.
            if(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||
                !ExteriorPlan->RequiredComplete||!ExteriorVolumes->RequiredComplete||!ExteriorContainsView()||PhysicalExclusion||Runtime.GetEditResourceInfo().PendingEdits||
                ObserveExterior().Status!=ExteriorObserverStatus::Exterior)return false;
            const auto Count=std::ranges::count_if(ExteriorPlan->Leaves,[](const auto&L){return !L.VolumeFallback;});
            if(Count!=ExteriorKeys.size())return false;
            std::size_t Edges{};
            for(const auto&K:ExteriorKeys){const auto At=Tiles.find(K);if(At==Tiles.end())return false;const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.ExteriorPrepared||!ExteriorPlansCompatible(K,Query)||T.ExteriorBuiltVersion!=T.ExteriorPrepared->Version||
                    !ExteriorHeightOutput(K,T)||!ExteriorQuality(K,T)||ExteriorHasOverrides(*Source,{K.X,K.Z,K.Level}))return false;
                Wanted.insert(K);
                if(K.Level==0)for(unsigned Side=0;Side<4;++Side){auto X=K.X,Z=K.Z;if(Side<2)X+=(Side&1)?1:-1;else Z+=(Side&1)?1:-1;
                    if(std::ranges::any_of(ExteriorVolumes->Domains,[&](const auto&D){return D.Min.X==X*32&&D.Min.Z==Z*32;})){
                        if(T.ExteriorPrepared->Plan->Kinds[Side]!=HeightBoundaryKind::CanonicalVolume)return false;++Edges;
                    }}
            }
            if(Interfaces)VisitExteriorContacts([&](auto K,auto Other){
                const auto A=K.Span(),B=Other.Span();const auto X=std::min((K.X+1)*A,(Other.X+1)*B)-std::max(K.X*A,Other.X*B);
                const auto Z=std::min((K.Z+1)*A,(Other.Z+1)*B)-std::max(K.Z*A,Other.Z*B);
                if((X==0&&Z>0)||(Z==0&&X>0))++Edges;
            });
            const auto Current=Runtime.CaptureRender();
            for(const auto&K:ExteriorVolumes->Leaves){const auto At=Tiles.find(K);if(At==Tiles.end())return false;const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.CutCurrent||(T.PhysicalCovered&&!PhysicalMatches(K,T.PhysicalMesh)))return false;
                if(T.HasDraw&&!T.Mesh&&!T.PackedMesh){if(!T.DerivedRetired||!Current)return false;const auto Draw=Current->VisualTiles.find(K);
                    if(!Published.contains(K)||Draw==Current->VisualTiles.end()||Draw->second.Resource.Mesh!=T.PublishedVisualMesh||
                        T.PublishedContent.Epoch!=Epoch||T.PublishedContent.Generation!=T.Generation||T.PublishedCoverage!=T.Coverage||T.PublishedNeighbors!=T.PreparedNeighbors)return false;}
                Wanted.insert(K);
            }
            if(Interfaces)*Interfaces=Edges;return true;
        }
        static bool FrontierPairDenied(VisualTileKey K,const ExteriorPreparedPlan&A,VisualTileKey O,const ExteriorPreparedPlan&B){
            return std::ranges::any_of(A.RetainedProofs,[&](const auto&P){return P.Key==O&&P.Version==B.Version&&P.ComparisonCompleted&&!P.Compatible;})||
                std::ranges::any_of(B.RetainedProofs,[&](const auto&P){return P.Key==K&&P.Version==A.Version&&P.ComparisonCompleted&&!P.Compatible;});
        }
        bool FrontierVolumeRetained(VisualTileKey K,ExteriorQuery*Query=nullptr)const{
            const auto Evaluate=[&]{
            const auto At=Tiles.find(K);if(At==Tiles.end()||!Published.contains(K)||!PublishedExterior)return false;const auto&T=At->second;
            if(!(ExteriorVolumeCuts.contains(K)&&!T.PublicationDirty&&T.State==Status::Ready&&!T.MustRefine&&T.CutCurrent&&
                T.PublishedContent.Epoch==Epoch&&T.PublishedContent.Generation==T.Generation&&
                T.PublishedCoverage==T.Coverage&&T.PublishedNeighbors==T.PreparedNeighbors&&PublishedVisualCoverageCurrent(K)&&
                (!T.PhysicalCovered||PhysicalMatches(K,T.PhysicalMesh))))return false;
            if(!T.HasDraw)return true;
            const auto Current=Runtime.CaptureRender();if(!Current)return false;const auto D=Current->VisualTiles.find(K);const auto I=ExteriorVolumeDraws.find(K);
            return D!=Current->VisualTiles.end()&&I!=ExteriorVolumeDraws.end()&&D->second.Resource.Mesh==T.PublishedVisualMesh&&
                I->second==std::tuple{D->second.Resource.Mesh,D->second.Resource.TopologyRevision,D->second.Resource.VertexRevision};
            };
            return Query?Query->Check(K,ExteriorQueryFact::FrontierRetainedVolume,Evaluate):Evaluate();
        }
        bool FrontierHeightRetained(VisualTileKey K,ExteriorQuery*Query=nullptr)const{
            const auto Evaluate=[&]{
            const auto At=Tiles.find(K);if(At==Tiles.end())return false;const auto&T=At->second;
            return RetainedExteriorPlanCurrent(K,T.ExteriorPublished);
            };
            return Query?Query->Check(K,ExteriorQueryFact::FrontierRetainedHeight,Evaluate):Evaluate();
        }
        bool FrontierHeightUnchanged(VisualTileKey K,ExteriorQuery*Query=nullptr)const{
            const auto At=Tiles.find(K);if(At==Tiles.end()||!ExteriorKeys.contains(K))return false;const auto&T=At->second;
            return !T.PublicationDirty&&T.ExteriorPrepared&&T.ExteriorPublished&&
                T.PublishedContent.Epoch==Epoch&&T.PublishedContent.Generation==T.Generation&&
                T.ExteriorPublishedVersion==T.ExteriorBuiltVersion&&T.ExteriorPublished->Version==T.ExteriorPrepared->Version&&
                T.ExteriorPublished->Plan==T.ExteriorPrepared->Plan&&T.ExteriorPublished->Local==T.ExteriorPrepared->Local&&
                ExteriorPlanCurrent(K,Query)&&FrontierHeightRetained(K,Query);
        }
        // Typed support closure only: no readiness fact or renderer authority.
        // Volume meshes keep their CURRENT whole-domain cut; one shared mesh
        // couples every fallback domain it serves. Height Y is never a cube.
        bool ExteriorFrontierSupport(VisualTileKey Seed,VisualPublicationCover&Cover,std::vector<ExteriorHeightKey>*SelectedDomains=nullptr,const std::size_t*OwnedBytes=nullptr,ExteriorQuery*Query=nullptr)const{
            trace::Scope SupportTrace("SourceExteriorFrontierSupport");
            if(!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent)return false;
            const auto Drawn=[](const ExteriorVolumePin&V){return !V.Physical&&
                ((V.Final&&!V.Final->Indices.empty())||V.PackedFinal||(V.Draw&&V.Draw->Resource.GetIndexCount()));};
            std::size_t Edges{};
            for(const auto&K:Published)if(K.Kind==VisualTileKind::ExteriorHeight){const auto At=Tiles.find(K);
                if(At!=Tiles.end()&&At->second.ExteriorPublished&&At->second.ExteriorPublished->Local)
                    for(const auto&V:At->second.ExteriorPublished->Local->Volumes)if(Drawn(V))++Edges;
            }
            const auto Scratch=GetSourceVisualFrontierWorkBytes(ExteriorKeys.size(),ExteriorVolumes->Leaves.size(),Published.size(),Edges,ExteriorVolumes->Domains.size());
            if(!FitsSourceVisualPayload(OwnedBytes?*OwnedBytes:Charge().Bytes(),Scratch,PayloadBudget()))return false;
            const std::vector<VisualTileKey>Heights(ExteriorKeys.begin(),ExteriorKeys.end()),Old(Published.begin(),Published.end());
            std::vector<std::pair<VisualTileKey,VisualTileKey>>Users;Users.reserve(Edges);
            for(const auto&K:Old)if(K.Kind==VisualTileKind::ExteriorHeight){const auto At=Tiles.find(K);
                if(At!=Tiles.end()&&At->second.ExteriorPublished&&At->second.ExteriorPublished->Local)
                    for(const auto&V:At->second.ExteriorPublished->Local->Volumes)if(Drawn(V))Users.emplace_back(V.Key,K);
            }
            std::ranges::sort(Users);
            const auto Keep=[&](VisualTileKey K){return K.Kind==VisualTileKind::ExteriorHeight?
                FrontierHeightRetained(K,Query)&&!OutsideCurrentExteriorDemand(K,Query):FrontierVolumeRetained(K,Query);};
            const auto Same=[&](VisualTileKey K){return K.Kind==VisualTileKind::ExteriorHeight?
                FrontierHeightUnchanged(K,Query):FrontierVolumeRetained(K,Query);};
            const auto NoDraw=[&](VisualTileKey K){
                const auto T=Tiles.find(K);
                return T!=Tiles.end()&&T->second.State==Status::Ready&&!T->second.MustRefine&&T->second.CutCurrent&&!T->second.HasDraw&&
                    (T->second.PhysicalCovered?PhysicalMatches(K,T->second.PhysicalMesh):
                        ExteriorVolumeNeighborsCurrent(K,T->second.PreparedNeighbors,Query)&&(HasEmptyProof(K)||T->second.Base||T->second.PackedBase));
            };
            const auto Require=[&](VisualTileKey K,const auto&Add){
                const auto T=Tiles.find(K);
                if(T!=Tiles.end()&&T->second.ExteriorPrepared&&T->second.ExteriorPrepared->Local)
                    for(const auto&V:T->second.ExteriorPrepared->Local->Volumes)if(Drawn(V)){
                        if(!ExteriorVolumeCuts.contains(V.Key))return false;Add(V.Key);
                    }
                return true;
            };
            const auto Reject=[&](VisualTileKey K,VisualTileKey O){
                if(std::abs(int(K.Level)-int(O.Level))>1)return true;
                const auto A=Tiles.find(K),B=Tiles.find(O);
                return A!=Tiles.end()&&B!=Tiles.end()&&A->second.ExteriorPrepared&&B->second.ExteriorPublished&&
                    FrontierPairDenied(K,*A->second.ExteriorPrepared,O,*B->second.ExteriorPublished);
            };
            // Existing query-domain index has the exact borrowed lifetime.
            // Non-query callers use the same exhaustive domain predicates.
            SourceVisualFrontierWork Work;
            const bool Result=BuildSourceVisualFrontierSupport(
                SourceVisualFrontierInput{Heights,ExteriorVolumes->Leaves,Old,ExteriorVolumes->Domains,Users},
                Seed,Cover,SelectedDomains,SourceVisualFrontierFacts{Keep,Same,NoDraw,Require,Reject},
                Query?&Query->Domains:nullptr,&Work);
            trace::Event("SourceExteriorFrontierWorklist",Work.NewVisits,Work.OldVisits,
                Work.DomainCandidates,Work.VolumeCandidates,Work.PublishedCandidates,Work.HeightCandidates);
            return Result;
        }
        const std::shared_ptr<const ExteriorPreparedPlan>&FrontierHeightPlan(VisualTileKey K,const VisualPublicationCover&Cover)const{
            const auto&T=Tiles.at(K);return Cover.Retained.contains(K)?T.ExteriorPublished:T.ExteriorPrepared;
        }
        bool FrontierPairProved(VisualTileKey K,const ExteriorPreparedPlan&A,VisualTileKey Other,const ExteriorPreparedPlan&B)const{
            if(std::ranges::find(A.Compatible,std::pair{Other,B.Version})!=A.Compatible.end()||
                std::ranges::find(B.Compatible,std::pair{K,A.Version})!=B.Compatible.end())return true;
            return std::ranges::any_of(A.RetainedProofs,[&](const auto&P){return P.Key==Other&&P.Version==B.Version&&P.Compatible;})||
                std::ranges::any_of(B.RetainedProofs,[&](const auto&P){return P.Key==K&&P.Version==A.Version&&P.Compatible;});
        }
        bool SelectExteriorFrontier(VisualTileKey Seed,VisualPublicationCover&Cover,ExteriorQuery*Query,ExteriorFrontierAction*Action=nullptr,std::vector<ExteriorHeightKey>*SelectedDomains=nullptr,const std::size_t*OwnedBytes=nullptr,ExteriorRootWait*Diagnostic=nullptr)const{
            const auto Fail=[&](unsigned Reason,std::optional<VisualTileKey>Key={},std::optional<VisualTileKey>Peer={}){
                if(Diagnostic){Diagnostic->Reason=Reason;Diagnostic->Leaf=Key;Diagnostic->Peer=Peer;
                    if(Key){const auto At=Tiles.find(*Key);if(At!=Tiles.end()){const auto&T=At->second;
                        Diagnostic->Generation=T.Generation;Diagnostic->BuiltVersion=T.ExteriorBuiltVersion;
                        Diagnostic->PlanVersion=T.ExteriorPrepared?T.ExteriorPrepared->Version:0;
                        Diagnostic->Flags=unsigned(T.State)|(unsigned(T.MustRefine)<<4)|(unsigned(Cover.Retained.contains(*Key))<<5)|
                            (unsigned(Published.contains(*Key))<<6)|(unsigned(ExteriorKeys.contains(*Key))<<7)|(unsigned(Key->Kind)<<8);}}}
                return false;
            };
            const auto Wait=[&](FrontierActionKind Kind,VisualTileKey K){if(Action)*Action={Kind,K};return Fail(100+unsigned(Kind),K);};
            if(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||
                !ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||SimpleExteriorShape()||
                !ExteriorPlan->RequiredComplete||!ExteriorVolumes->RequiredComplete||!ExteriorContainsView()||
                PhysicalExclusion||!PhysicalCoverageCurrent()||Runtime.GetEditResourceInfo().PendingEdits||
                ObserveExterior().Status!=ExteriorObserverStatus::Exterior||
                !ExteriorFrontierSupport(Seed,Cover,SelectedDomains,OwnedBytes,Query))return Fail(1);
            if(Cover.Wanted==Published&&Cover.Retained==Published)return Fail(2);
            for(const auto&K:Cover.Wanted){const auto At=Tiles.find(K);if(At==Tiles.end())return Fail(3,K);const auto&T=At->second;
                if(Cover.Retained.contains(K)){
                    if(!(K.Kind==VisualTileKind::ExteriorHeight?FrontierHeightRetained(K,Query):FrontierVolumeRetained(K,Query)))return Fail(4,K);continue;
                }
                if(T.State!=Status::Ready||T.MustRefine)return Fail(5,K);
                if(K.Kind==VisualTileKind::ExteriorHeight){
                    if(!ExteriorPlanCurrent(K,Query))return Wait(FrontierActionKind::Plan,K);
                    if(T.ExteriorBuiltVersion!=T.ExteriorPrepared->Version||!ExteriorHeightOutput(K,T))return Wait(FrontierActionKind::Build,K);
                    if(!ExteriorQuality(K,T)||ExteriorHasOverrides(*Source,{K.X,K.Z,K.Level}))return Fail(6,K);
                }else{
                    if(!T.CutCurrent||(!T.PhysicalCovered&&!ExteriorVolumeNeighborsCurrent(K,T.PreparedNeighbors,Query)))return Wait(FrontierActionKind::VolumeCut,K);
                    if(T.PhysicalCovered&&!PhysicalMatches(K,T.PhysicalMesh))return Fail(7,K);
                    if(T.HasDraw&&!T.Mesh&&!T.PackedMesh&&!FrontierVolumeRetained(K,Query))return Wait(FrontierActionKind::VolumeCut,K);
                }
            }
            // Support preflight includes the full-key copy/two-axis index and
            // ordered candidate scratch. Exact predicates/order remain below.
            const std::vector<VisualTileKey>Selected(Cover.Wanted.begin(),Cover.Wanted.end());
            SourceVisualFootprintIndex SelectedIndex(Selected);
            std::vector<std::size_t>PairScratch;PairScratch.reserve(Selected.size());
            const auto Current=Runtime.CaptureRender();
            for(const auto&K:Cover.Wanted)if(K.Kind==VisualTileKind::ExteriorHeight){const auto&P=FrontierHeightPlan(K,Cover);
                if(!P||!P->Local)return Fail(8,K);
                // Actual numerical volume inputs can be admitted in THIS same
                // transaction. Retained inputs keep their exact published IDs.
                for(const auto&V:P->Local->Volumes)if(!V.Physical&&
                    ((V.Final&&!V.Final->Indices.empty())||V.PackedFinal||(V.Draw&&V.Draw->Resource.GetIndexCount()))){
                    if(!Cover.Wanted.contains(V.Key))return Fail(9,K,V.Key);
                    if(Cover.Retained.contains(V.Key)){
                        if(!Current||!ExteriorVolumeDraws.contains(V.Key))return Fail(10,K,V.Key);const auto D=Current->VisualTiles.find(V.Key);
                        if(D==Current->VisualTiles.end()||ExteriorVolumeDraws.at(V.Key)!=std::tuple{D->second.Resource.Mesh,D->second.Resource.TopologyRevision,D->second.Resource.VertexRevision})return Fail(11,K,V.Key);
                    }else if(Cover.Retained.contains(K))return Fail(12,K,V.Key); // old height may not borrow a future new cut
                }
                if(!SelectedIndex.VisitOrdered(K,PairScratch,[&](const auto&O){return O!=K&&O.Kind==VisualTileKind::ExteriorHeight&&ExteriorTouches(K,O)&&
                    !(Cover.Retained.contains(K)&&Cover.Retained.contains(O));},[&](const auto&O){
                    const auto&Other=FrontierHeightPlan(O,Cover);if(!Other)return Fail(13,O,K);
                    if(!FrontierPairProved(K,*P,O,*Other)){
                        if(FrontierPairDenied(K,*P,O,*Other)){
                            // Repair a current desired Plan, rather than
                            // repeatedly recertifying an immutable denied pair.
                            if(Cover.Retained.contains(O)&&ExteriorKeys.contains(O))return Wait(FrontierActionKind::Plan,O);
                            if(Cover.Retained.contains(K)&&ExteriorKeys.contains(K))return Wait(FrontierActionKind::Plan,K);
                            if(!Cover.Retained.contains(K))return Wait(FrontierActionKind::Plan,K);
                            if(!Cover.Retained.contains(O))return Wait(FrontierActionKind::Plan,O);
                            return Fail(14,K,O);
                        }
                        const auto Error=[&](const auto&A,auto Key,std::uint64_t Version){return std::ranges::any_of(A.RetainedProofs,[&](const auto&V){
                            return V.Key==Key&&V.Version==Version&&!V.ComparisonCompleted;});};
                        if((Error(*P,O,Other->Version)||Error(*Other,K,P->Version))&&Clock::now()<RetainedProofRetryAfter)return Fail(15,K,O);
                        if(!Cover.Retained.contains(K))return Wait(FrontierActionKind::Pair,K);
                        if(!Cover.Retained.contains(O))return Wait(FrontierActionKind::Pair,O);
                        return Fail(16,K,O);
                    }
                    return true;
                }))return false;
            }
            // Actual retained volume parents must also belong to the current
            // cut forest. This conservative first integration never assumes
            // desired-forest balancing certifies an older retained neighbor.
            for(const auto&K:Cover.Wanted)if(K.Kind==VisualTileKind::Volume)
                if(!SelectedIndex.VisitOrdered(K,PairScratch,[&](const auto&O){return O!=K&&O.Kind==VisualTileKind::Volume&&
                    std::abs(int(K.Level)-int(O.Level))>1&&K.Touches(O)&&
                    !(Cover.Retained.contains(K)&&Cover.Retained.contains(O));},[&](const auto&O){return NeedsBalance(K,O)?Fail(17,K,O):true;}))return false;
            return true;
        }
        void RefineExteriorTarget(VisualTileKey Key,ExteriorHeightCoverFailure Why){
            const auto At=Tiles.find(Key);if(At==Tiles.end())return;
            At->second.BoundaryRecoveryGeneration=0; // fallback retires preference even when bounded admission denies it
            auto&Set=Key.Level?ExteriorForced:ExteriorVolume;
            if(Set.size()>=ExteriorRefinementCapacity(bool(Key.Level))){Counters.CapacityLimited=true;return;}
            const bool Changed=Set.insert({Key.X,Key.Z,Key.Level}).second;
            At->second.MustRefine=true;At->second.ExteriorPrepared.reset();At->second.ExteriorBuiltVersion=0;At->second.BoundaryRecoveryGeneration=0;
            if(Changed){ExteriorCell.reset();ExteriorVolumeCurrent=false;ExteriorCapture.reset();}
            trace::Event("SourceExteriorInterfaceFallback",At->second.Generation,std::uint64_t(Why),Key.X,Key.Y,Key.Z,Key.Level);
        }
        RegionalNumericContext NumericContextNow(const Tile&T)const{return {Epoch,PolicyRevision,T.Generation,T.NumericContext};}
        bool NumericWaitReadsOverride(VisualTileKey Target,ChunkKey Changed)const{
            if(!Source->GetExteriorHeight()||!ExteriorVolumes)return true;
            const auto&D=*Source->GetExteriorHeight();const auto Grid=Source->GetDefinition().Grid;
            for(const auto&K:ExteriorKeys)if(ExteriorHeightReadPotential(D,Grid,{Target.X,Target.Z,Target.Level},Target.Minimum(Grid.GetSpacing()).y,{K.X,K.Z,K.Level})&&VisualReadsOverride(K,Changed))return true;
            for(const auto&K:ExteriorVolumes->Leaves){ExteriorVolumePin V;V.Key=K;
                if(ExteriorVolumePotential(Target,V)&&(VisualReadsOverride(K,Changed)||(!K.Level&&ExteriorReadsOverride({K.X,K.Z,0},Changed))))return true;}
            if(const auto Fine=Runtime.CapturePhysicalRender())for(const auto&[K,C]:Fine->Chunks)
                if(ExteriorHeightPotential(Target,{K.X,K.Y,K.Z,0},Grid.GetSpacing())&&ExteriorReadsOverride({K.X,K.Z,0},Changed))return true;
            return false;
        }
        void NumericVolumeMembershipChanged(const ExteriorVolumePlan&Next,const std::map<VisualTileKey,std::vector<VisualCoverageBox>>&Cuts,std::span<const SampleBox>Changed,bool Indexed){
            if(RegionalSelectionMode!=2)return;
            trace::Scope ContextTrace("SourceRegionalNumericMembership");
            if(std::ranges::none_of(Tiles,[](const auto&V){return V.second.NumericWait.has_value();}))return;
            const auto Grid=Source->GetDefinition().Grid;
            // Borrowed only for this synchronous domain decision. Allocate all
            // workspace before changing waits; failure keeps exhaustive scans.
            // Caller preflight accounts for all three fixed index frames.
            std::unique_ptr<SourceNumericMembershipIndices>Indices;
            if(Indexed)try{
                Indices=std::make_unique<SourceNumericMembershipIndices>();
                if(ExteriorVolumes)(*Indices)[0].Capture(ExteriorVolumes->Domains);
                (*Indices)[1].Capture(Next.Domains);(*Indices)[2].Capture(Changed);
            }catch(const std::bad_alloc&){Indices.reset();}
            trace::Event("SourceRegionalNumericIndex",bool(Indices),SourceNumericMembershipIndexBytes,ExteriorVolumes?ExteriorVolumes->Domains.size():0,Next.Domains.size(),Changed.size());
            for(auto&[Target,T]:Tiles)if(T.NumericWait&&SourceNumericVolumeMembershipAffects(Target,Grid,
                ExteriorVolumes?&*ExteriorVolumes:nullptr,ExteriorVolumeCuts,Next,Cuts,Changed,Indices.get()))InvalidateNumericWait(Target,T,21);
        }
        void InvalidateNumericWait(VisualTileKey Target,Tile&T,unsigned Cause){
            if(!T.NumericWait)return;const auto W=*T.NumericWait;T.NumericWait.reset();
            AdvanceRegionalNumericContext(T.NumericContext,T.NumericContextExhausted);
            trace::Event("SourceRegionalNumericWakeTarget",W.Context.TargetGeneration,T.Generation,Target.X,Target.Y,Target.Z,Cause);
            trace::Event("SourceRegionalNumericWake",W.Context.TargetGeneration,unsigned(RegionalNumericWake::Context),W.Key.X,W.Key.Y,W.Key.Z,Cause);
        }
        void ArmNumericWait(std::optional<VisualTileKey>Target,VisualTileKey Missing,unsigned Cause){
            if(RegionalSelectionMode!=2||!Target||Target->Kind!=VisualTileKind::ExteriorHeight||!Policy||PhysicalExclusion||ExteriorPendingHold||ExteriorHoldExitPending||
                !Source->GetExteriorHeight()||!CanReadExteriorHeightsLocally(*Target))return;
            const auto At=Tiles.find(*Target),Blocker=Tiles.find(Missing);
            if(At==Tiles.end()||Blocker==Tiles.end()||At->second.NumericContextExhausted)return;
            auto&T=At->second;const auto&B=Blocker->second;
            if(!T.Generation||!B.Generation||T.State!=Status::Ready||T.MustRefine||!T.Height||(!T.Base&&!T.PackedBase)||
                !RegionalNumericReadWait::Transient(RegionalNumericState(unsigned(B.State)),B.MustRefine))return;
            if(T.NumericWait&&T.NumericWait->Context==NumericContextNow(T)&&T.NumericWait->Key==Missing&&T.NumericWait->Generation==B.Generation)return;
            if(T.NumericWait)InvalidateNumericWait(*Target,T,25);
            if(T.NumericContextExhausted)return;
            T.NumericWait=RegionalNumericReadWait{NumericContextNow(T),Missing,B.Generation};
            trace::Event("SourceRegionalNumericWaitTarget",T.Generation,Target->Level,Target->X,Target->Y,Target->Z,Cause);
            trace::Event("SourceRegionalNumericWait",T.Generation,B.Generation,Missing.X,Missing.Y,Missing.Z,(std::uint64_t(Missing.Kind)<<8)|Missing.Level);
        }
        bool NumericWaitEligible(VisualTileKey Target,Tile&T){
            if(!T.NumericWait)return true;const auto W=*T.NumericWait;
            trace::Scope EligibilityTrace("SourceRegionalNumericEligibility",W.Context.TargetGeneration,0,Target.X,Target.Y,Target.Z);
            bool Relevant=RegionalSelectionMode==2&&Source->GetExteriorHeight()&&ExteriorVolumes&&ExteriorKeys.contains(Target)&&
                CanReadExteriorHeightsLocally(Target);
            if(Relevant){if(W.Key.Kind==VisualTileKind::ExteriorHeight)
                    Relevant=ExteriorKeys.contains(W.Key)&&ExteriorHeightReadPotential(*Source->GetExteriorHeight(),Source->GetDefinition().Grid,
                        {Target.X,Target.Z,Target.Level},Target.Minimum(Source->GetDefinition().Grid.GetSpacing()).y,{W.Key.X,W.Key.Z,W.Key.Level});
                else{ExteriorVolumePin V;V.Key=W.Key;Relevant=std::ranges::find(ExteriorVolumes->Leaves,W.Key)!=ExteriorVolumes->Leaves.end()&&ExteriorVolumePotential(Target,V);}}
            const auto Missing=Tiles.find(W.Key);const bool Exists=Missing!=Tiles.end();
            const auto Wake=W.Observe(NumericContextNow(T),Relevant,Exists,Exists?Missing->second.Generation:0,
                Exists?RegionalNumericState(unsigned(Missing->second.State)):RegionalNumericState::Requested,Exists&&Missing->second.MustRefine);
            if(Wake==RegionalNumericWake::None){trace::Event("SourceRegionalNumericWaiting",T.Generation,W.Generation,W.Key.X,W.Key.Y,W.Key.Z,0);return false;}
            T.NumericWait.reset();
            trace::Event("SourceRegionalNumericWakeTarget",W.Context.TargetGeneration,T.Generation,Target.X,Target.Y,Target.Z,0);
            trace::Event("SourceRegionalNumericWake",W.Context.TargetGeneration,unsigned(Wake),W.Key.X,W.Key.Y,W.Key.Z,0);return true;
        }
        bool ExteriorRecoveryEligible(VisualTileKey Key,ExteriorWorkStage Stage){
            const auto At=Tiles.find(Key);if(At==Tiles.end())return false;
            if(Stage==ExteriorWorkStage::Plan&&!NumericWaitEligible(Key,At->second))return false;
            if(Stage==ExteriorWorkStage::Plan&&At->second.RegionalReadWait){const auto&W=*At->second.RegionalReadWait;
                const auto Physical=Runtime.CapturePhysicalRender();
                const bool SameMetadata=HeightMetadataCurrent(W.Metadata),SamePhysical=SourceExteriorPhysicalReadCurrent(W.Physical,W.HadPhysical,Physical);
                if(SameMetadata&&SamePhysical){const auto Missing=Tiles.find(W.Key);
                    if(Missing==Tiles.end()||Missing->second.State!=Status::Ready||Missing->second.MustRefine||
                        !Missing->second.Height||(!Missing->second.Base&&!Missing->second.PackedBase)||
                        ExteriorHasOverrides(*Source,{W.Key.X,W.Key.Z,W.Key.Level}))return false;}
                trace::Event("SourceExteriorRegionalWaitWake",At->second.Generation,unsigned(!SameMetadata)|(unsigned(!SamePhysical)<<1)|(unsigned(SameMetadata&&SamePhysical)<<2),W.Key.X,0,W.Key.Z,W.Key.Level);
                At->second.RegionalReadWait.reset();
            }
            auto&R=At->second.Recovery;
            if(!R.IsDeferred(std::uint8_t(Stage)))return true;
            if(!RecoveryPressure){const auto C=Charge();RecoveryPressure=ExteriorPreparationPressure{
                C.Bytes(),C.GeometryBytes,ConvertedBytes(),Policy?GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget()):0};}
            return R.Eligible(std::uint8_t(Stage),*RecoveryPressure);
        }
        void DeferExteriorTarget(VisualTileKey Key,ExteriorWorkStage Stage,ExteriorPreparationDeferral Why){
            const auto At=Tiles.find(Key);if(At==Tiles.end())return;
            // Called only after an unqueued owner is withdrawn or completed
            // Active is moved to its collector. Charge the idle graph, excluding
            // that Work, before reclamation can release a causal resource.
            const auto C=Charge();
            At->second.Recovery.Defer(Why,std::uint8_t(Stage),{C.Bytes(),C.GeometryBytes,ConvertedBytes(),
                Policy?GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget()):0});RecoveryPressure.reset();
            if(Why!=ExteriorPreparationDeferral::Allocation)Counters.CapacityLimited=true;
            trace::Event("SourceExteriorPreparationDeferred",At->second.Generation,std::uint64_t(Why),Key.X,Key.Y,Key.Z,std::uint8_t(Stage));
        }
        void ExteriorPreparationChanged(VisualTileKey Key){
            RecoveryPressure.reset();
            const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
            // Only current blocked attempts need notification. A changed exact
            // neighboring numerical/Plan/cut owner permits a fresh strict probe;
            // this never removes a geometric exclusion or grants publication.
            for(auto&[K,T]:Tiles)if(K.Kind==VisualTileKind::ExteriorHeight){
                // Exact blocker replacement/Ready is read directly by eligibility.
                // Do not clear resource deferrals or create another source claim.
                if(T.RegionalReadWait&&Key.Kind==VisualTileKind::Volume){ExteriorVolumePin V;V.Key=Key;
                    if(ExteriorVolumePotential(K,V))T.RegionalReadWait.reset();}
                if(!T.Recovery.IsDeferred())continue;
                bool Relevant=ExteriorHeightPotential(K,Key,Spacing);
                if(Key.Kind==VisualTileKind::ExteriorHeight){
                    if(const auto&D=Source->GetExteriorHeight())Relevant|=ExteriorHeightReadPotential(*D,Source->GetDefinition().Grid,
                        {K.X,K.Z,K.Level},K.Minimum(Spacing).y,{Key.X,Key.Z,Key.Level});
                }else{ExteriorVolumePin V;V.Key=Key;Relevant|=ExteriorVolumePotential(K,V);}
                if(Relevant)T.Recovery.Reset();
            }
        }
        void CollectExteriorTarget(){
            trace::Scope CollectTrace("SourceExteriorCollectTarget");
            // A finished first Plan cannot escape its sibling reservations or
            // admit another preparation before the complete batch has drained.
            bool Done=true;std::size_t Plans{},Finished{},Reserved{},Cuts{},CutsFinished{},CutsReserved{};
            ForEachWork([&](const Work&W){const bool Ready=W.Done.load(std::memory_order_acquire);Done&=Ready;
                if(W.ExteriorStage==ExteriorWorkStage::Plan){++Plans;Finished+=Ready;Reserved+=W.Budget;}
                if(W.ExteriorStage==ExteriorWorkStage::None&&W.ExteriorDomainCut&&!W.InputData&&(W.InputBase||W.InputPackedBase)){
                    ++Cuts;CutsFinished+=Ready;CutsReserved+=W.Budget;}});
            if(!Done){
                if(Plans>1)trace::Event("SourceExteriorPlanBatchWaiting",Plans,Finished,0,0,0,Reserved);
                if(Cuts>1)trace::Event("SourceExteriorCutBatchWaiting",Cuts,CutsFinished,0,0,0,CutsReserved);
                return;
            }
            std::size_t Collected{};
            const auto Collect=[&](std::shared_ptr<Work>&Owner){
            if(!Owner||Owner->ExteriorStage==ExteriorWorkStage::None||Collected==CollectionLimit)return;
            // CPU preparation, not publication. Preserve the funded terminal
            // owner during transient fine work. Independent physical owners
            // keep priority; this slot retains its pins, charge and deadline.
            const auto Now=Clock::now();
            if(Owner->CanWaitForPhysical(PhysicalExclusion,Owner->Epoch==Epoch,Owner->Stop.stop_requested(),Owner->Deadline,Now)){
                if(!Owner->CompletionHeld)trace::Event("SourceExteriorCompletionHeld",Owner->Generation,std::uint64_t(Owner->ExteriorStage),Owner->Key.X,Owner->Key.Y,Owner->Key.Z,Owner->Budget);
                Owner->CompletionHeld=true;return;
            }
            auto Job=std::move(Owner);
            ++Collected;
            if(Job->CompletionHeld)trace::Event("SourceExteriorCompletionReleased",Job->Generation,std::uint64_t(Job->ExteriorStage),Job->Key.X,Job->Key.Y,Job->Key.Z,unsigned(PhysicalBusy)|(unsigned(Job->Stop.stop_requested())<<1)|(unsigned(Job->Epoch!=Epoch)<<2));
            ExpireWork(*Job,Clock::now()); // completion may race the earlier Step check
            struct Release{Work&J;~Release(){J.RegionalReads.reset();J.ExteriorCapture.reset();J.ExteriorPrior.reset();J.ExteriorPlanned.reset();
                for(auto&R:J.ExteriorBuilds){R.Prior.reset();R.Packed.reset();}
                std::vector<std::shared_ptr<const ExteriorPreparedPlan>>{}.swap(J.ExteriorPeers);std::vector<VisualTileKey>{}.swap(J.ExteriorPeerKeys);J.PackedMesh.reset();J.Mesh.reset();}}ReleasePins{*Job};
            if(!Job->ExteriorBuildCount){
                // Even allocation/admission/stale failures must yield ordinary
                // preparation opportunities rather than requeue every Step.
                if(Job->ExteriorStage==ExteriorWorkStage::RetainedProof)RetainedProofRetryAfter=Clock::now()+std::chrono::seconds(1);
                ApplyExteriorTarget(*Job);return;
            }
            trace::Scope CollectTrace("SourceExteriorBuildCollect",Job->Generation,Job->ExteriorBuildCount,Job->Key.X,Job->Key.Y,Job->Key.Z,Job->Budget);
            for(std::size_t N=0;N<Job->ExteriorBuildCount;++N){auto&R=Job->ExteriorBuilds[N];
                if(!R.Attempted||R.Deferred)continue;
                Work Child(Job->Stop);Child.Key=R.Key;Child.Generation=R.Generation;Child.Epoch=Job->Epoch;
                Child.ExteriorStage=ExteriorWorkStage::Build;Child.ExteriorCapture=Job->ExteriorCapture;Child.ExteriorPrior=R.Prior;
                Child.Budget=Job->Budget;Child.Success=R.Success;Child.ExteriorFailure=R.Failure;
                Child.ExteriorError=R.Error;Child.ExteriorBounds=R.Bounds;Child.PackedMesh=std::move(R.Packed);
                if(!ApplyExteriorTarget(Child,Job.get(),N))break;
            }
            };
            Collect(Active);
            for(auto&Slot:SourcePreparations)Collect(Slot);
            if(Collected){
                std::size_t Remaining{};ForEachWork([&](const Work&W){Remaining+=W.ExteriorStage!=ExteriorWorkStage::None;});
                trace::Event("SourceExteriorCollectionWave",CollectionLimit,Collected,Remaining,0,0,Plans);
            }
        }
        bool ApplyExteriorTarget(Work&Job,Work*Batch=nullptr,std::size_t Index=0){
            trace::Scope CollectTrace("SourceExteriorApplyTarget",Job.Generation,std::uint64_t(Job.ExteriorStage),Job.Key.X,Job.Key.Y,Job.Key.Z);
            const auto At=Tiles.find(Job.Key);
            const auto Stale=[&](unsigned Reason){
                ++Counters.Stale;
                trace::Event("SourceExteriorApplyRejected",Job.Generation,Reason,Job.Key.X,Job.Key.Y,Job.Key.Z,Job.ExteriorVersion);
                return false;
            };
            // Keep the original short-circuit order. Diagnostics must not probe
            // a later source/currentness predicate after the first rejection.
            if(Job.Epoch!=Epoch)return Stale(1);
            if(Job.Stop.stop_requested())return Stale(2);
            if(PhysicalExclusion)return Stale(3);
            if(!Job.ExteriorCapture)return Stale(4);
            ExteriorInputDiagnostic InputDiagnostic;
            const bool ObserveInput=trace::Recording();
            // One fresh Main decision uses the existing exact negative-volume
            // index and membership memo. No fact survives the collector's
            // later mutation; reuse the old final-Build query frame/storage.
            std::optional<ExteriorQuery>Query(std::in_place);CaptureExteriorQuery(*Query);
            const bool OriginalInputsCurrent=ExteriorInputsCurrent(*Job.ExteriorCapture,&*Query,
                ObserveInput?&InputDiagnostic:nullptr);
            CompareRegionalReadShadow(Job,OriginalInputsCurrent); // shadow never changes admission
            if(!OriginalInputsCurrent){
                // Observe the first ORIGINAL collector rejection, including
                // a replacement Plan that never becomes ExteriorPrepared.
                // No second validation, query fact or admission is introduced.
                if(ObserveInput){
                    const auto Key=InputDiagnostic.Key.value_or(Job.Key);
                    trace::Event("SourceExteriorApplyInputTarget",Job.Generation,Job.ExteriorVersion,
                        Job.Key.X,Job.Key.Y,Job.Key.Z,InputDiagnostic.Reason);
                    trace::Event("SourceExteriorApplyInputFailure",InputDiagnostic.Reason,InputDiagnostic.ExpectedGeneration,
                        Key.X,Key.Y,Key.Z,InputDiagnostic.Key?Key.Level:255);
                    trace::Event("SourceExteriorApplyInputState",InputDiagnostic.ActualGeneration,InputDiagnostic.Flags,
                        Key.X,Key.Y,Key.Z,unsigned(Job.ExteriorStage));
                }
                return Stale(5);
            }
            if(Job.ExteriorCapture->Target){
                // The fresh negative closure and every positive read passed
                // above. A sealed no-anchor target does not read unrelated null
                // rows; neither their removal nor aggregate count is a fact.
                const auto&I=*Job.ExteriorCapture;
                const bool ClosedHeightReads=I.HeightRowsBound&&I.HeightReadEnvelope&&!I.RegionalHeightReads;
                if(!Job.ExteriorLocalBuild&&Job.ExteriorStage!=ExteriorWorkStage::RetainedProof&&
                    !ClosedHeightReads&&Job.ExteriorCapture->Heights.size()!=ExteriorKeys.size())return Stale(6);
                if(!PhysicalCoverageCurrent())return Stale(7);
            }
            if(Job.ExteriorLocalBuild){
                if(Job.ExteriorProvisionalBuild){if(!ExteriorProvisionalBuildCurrent(Job,&*Query))return Stale(8);}
                else if(!ExteriorLocalBuildCurrent(Job,&*Query))return Stale(9);
            }
            Query.reset(); // before refinement, deferral or installing any owner
            if(At==Tiles.end())return Stale(10);
            if(At->second.Generation!=Job.Generation)return Stale(11);
            if(ObserveExterior().Status!=ExteriorObserverStatus::Exterior)return Stale(12);
            if(!Job.Success){
                if(Job.ExteriorStage==ExteriorWorkStage::RetainedProof)return false;
                if(Job.ExteriorFailure==ExteriorHeightCoverFailure::Unavailable){
                    if(Job.ExteriorCapture->RegionalHeightReads&&Job.MissingHeightRead){const auto&D=*Source->GetExteriorHeight();
                        const auto Physical=Runtime.CapturePhysicalRender();
                        At->second.RegionalReadWait=RegionalHeightReadWait{ExteriorRenderKey(*Job.MissingHeightRead,D,Source->GetDefinition().Grid),Job.ExteriorCapture->HeightMetadata,Physical,bool(Physical)};
                        trace::Event("SourceExteriorRegionalMissingRead",Job.Generation,Job.MissingHeightRead->Level,Job.MissingHeightRead->X,0,Job.MissingHeightRead->Z);}
                    return false;
                }
                if(Job.ExteriorFailure==ExteriorHeightCoverFailure::Canceled){++Counters.Stale;return false;}
                if(Job.ExteriorFailure==ExteriorHeightCoverFailure::WorkLimit||Job.ExteriorFailure==ExteriorHeightCoverFailure::AllocationFailure){
                    DeferExteriorTarget(Job.Key,Job.ExteriorStage,Job.ExteriorFailure==ExteriorHeightCoverFailure::WorkLimit?
                        ExteriorPreparationDeferral::Work:ExteriorPreparationDeferral::Allocation);return false;}
                if(RegionalSelectionMode==2&&Job.ExteriorStage==ExteriorWorkStage::Plan&&
                    Job.ExteriorFailure==ExteriorHeightCoverFailure::NeedsVolume&&Job.BoundaryRefinement){
                    const auto Key=*Job.BoundaryRefinement;const auto Support=Tiles.find(Key);
                    if(Key.Level&&PlannedLeaves.contains(Key)&&Support!=Tiles.end()&&
                        Support->second.State==Status::Ready&&!Support->second.MustRefine&&Support->second.CutCurrent){
                        const auto Refinement=Refine(Key);
                        if(Refinement==RefinementStatus::Accepted){Support->second.MustRefine=true;ExteriorVolumeCurrent=false;
                            At->second.BoundaryRecoveryGeneration=Job.Generation;
                            RememberBoundaryRecovery(Job.Key);
                            trace::Event("SourceExteriorBoundarySupportRefine",Job.Generation,Support->second.Generation,
                                Key.X,Key.Y,Key.Z,Key.Level);
                            trace::Event("SourceExteriorBoundarySupportTarget",Job.Generation,Job.ExteriorVersion,
                                Job.Key.X,Job.Key.Y,Job.Key.Z,Job.Key.Level);
                            return false;
                        }else if(Refinement==RefinementStatus::Capacity){
                            DeferExteriorTarget(Job.Key,Job.ExteriorStage,ExteriorPreparationDeferral::Admission);return false;
                        }
                    }
                }
                RefineExteriorTarget(Job.Key,Job.ExteriorFailure);return false;
            }
            auto Retained=Charge(nullptr,Batch?Batch:&Job,false,Job.Mesh,Job.PackedMesh);
            const auto Limit=Policy->GetTerrainResidentGeometryBudget();
            const auto Fits=[&]{return Retained.GeometryBytes<=Limit&&ConvertedBytes()<=Limit-Retained.GeometryBytes&&FitsSourceVisualPayload(Retained.Bytes(),Job.Budget,PayloadBudget());};
            if(!Fits()&&Job.ExteriorStage==ExteriorWorkStage::Plan&&Job.ExteriorPlannedBuild){
                // Coalescing pressure may defer the derivative, never turn a
                // valid numerical Plan into a refinement or source failure.
                trace::Event("SourceExteriorPlannedBuildAdmissionDeferred",Job.Generation,Job.ExteriorPlanned->Version,
                    Job.Key.X,Job.Key.Y,Job.Key.Z,Retained.GeometryBytes);
                Job.Mesh.reset();Job.PackedMesh.reset();Job.ExteriorPlannedBuild=false;
                Retained=Charge(nullptr,&Job);
            }
            if(Batch&&!Fits()){
                // Completed tails are transient batching pressure, not proof
                // that this target needs refinement. Retry them fresh later.
                for(std::size_t N=Index+1;N<Batch->ExteriorBuildCount;++N){auto&R=Batch->ExteriorBuilds[N];R.Packed.reset();R.Deferred=true;}
                Retained=Charge(nullptr,Batch,false,Job.Mesh,Job.PackedMesh);
            }
            if(!Fits()){
                if(Job.ExteriorStage==ExteriorWorkStage::RetainedProof){Counters.CapacityLimited=true;return false;}
                Counters.CapacityLimited=true;DeferExteriorTarget(Job.Key,Job.ExteriorStage,ExteriorPreparationDeferral::Admission);return false;
            }
            auto&T=At->second;
            if(Job.ExteriorStage==ExteriorWorkStage::RetainedProof){
                if(T.ExteriorPrepared!=Job.ExteriorPrior)return Stale(20);
                if(!Job.ExteriorPlanned)return Stale(21);
                if(Job.ExteriorPlanned->Version!=Job.ExteriorPrior->Version)return Stale(22);
                if(Job.ExteriorPlanned->Plan!=Job.ExteriorPrior->Plan)return Stale(23);
                if(Job.ExteriorPlanned->Local!=Job.ExteriorPrior->Local)return Stale(24);
                if(!Job.ExteriorProofFrontier&&!Job.ExteriorProofCurrentPeers)for(std::size_t N=0;N<Job.ExteriorPeers.size();++N)
                    if(!RetainedExteriorPlanCurrent(Job.ExteriorPeerKeys[N],Job.ExteriorPeers[N]))return Stale(25);
                // Reuse the released query FRAME, never dispatch-time facts.
                // Capture after all original input/pointer checks. No owner
                // mutation occurs until this fresh role decision is destroyed.
                bool RolesCurrent{};
                {
                    trace::Scope RoleCollection("SourceExteriorRetainedCollectionDecision",Job.Generation,Job.ExteriorPrior->Version,
                        Job.Key.X,Job.Key.Y,Job.Key.Z,RetainedProofQueryEnabled);
                    if(RetainedProofQueryEnabled){Query.emplace();CaptureExteriorQuery(*Query);}
                    RolesCurrent=RetainedProofRolesCurrent(Job,Query?&*Query:nullptr);
                    Query.reset();
                }
                if(!RolesCurrent)return Stale(26);
                // Only certificate metadata changes. Exact CPU mesh, published
                // draw and BuiltVersion stay tied to the same immutable Plan.
                const auto MeshBefore=T.Mesh;const auto PackedBefore=T.PackedMesh;const auto BuiltBefore=T.ExteriorBuiltVersion;
                T.ExteriorPrepared=std::move(Job.ExteriorPlanned);
                RetainedProofRetryAfter=std::ranges::any_of(T.ExteriorPrepared->RetainedProofs,[](const auto&P){return !P.ComparisonCompleted;})?
                    Clock::now()+std::chrono::seconds(1):Clock::time_point{};
                trace::Event("SourceExteriorRetainedProofInstalled",T.Generation,T.ExteriorPrepared->Version,Job.Key.X,Job.Key.Y,Job.Key.Z,T.ExteriorPrepared->RetainedProofs.size());
#if defined(GARGANTUAN_WORK_TRACE)
                if(ConvergenceTraceEnabled)trace::Event("SourceConvergenceCertificateInstalled",T.Generation,T.ExteriorPrepared->Version,
                    Job.Key.X,Job.Key.Y,Job.Key.Z,unsigned(T.Mesh==MeshBefore)|(unsigned(T.PackedMesh==PackedBefore)<<1)|
                    (unsigned(T.ExteriorBuiltVersion==BuiltBefore)<<2)|(unsigned(T.ExteriorPrepared->Plan==Job.ExteriorPrior->Plan)<<3)|
                    (unsigned(T.ExteriorPrepared->Local==Job.ExteriorPrior->Local)<<4));
#endif
                if(Job.ExteriorProofCurrentPeers)trace::Event("SourceExteriorCurrentPeerProofInstalled",T.Generation,T.ExteriorPrepared->Version,
                    Job.Key.X,Job.Key.Y,Job.Key.Z,unsigned(T.Mesh==MeshBefore)|(unsigned(T.PackedMesh==PackedBefore)<<1)|
                    (unsigned(T.ExteriorBuiltVersion==BuiltBefore)<<2)|(unsigned(T.ExteriorPrepared->Plan==Job.ExteriorPrior->Plan)<<3)|
                    (unsigned(T.ExteriorPrepared->Local==Job.ExteriorPrior->Local)<<4));
            }else if(Job.ExteriorStage==ExteriorWorkStage::Plan){
                if(!Job.ExteriorPlanned||!Job.ExteriorPlanned->Plan||!Job.ExteriorPlanned->Local){RefineExteriorTarget(Job.Key,ExteriorHeightCoverFailure::InvalidInput);return false;}
                if(Job.ExteriorPlannedBuild){
                    if(!Job.PackedMesh)return Stale(30);
                    if(Job.ExteriorPlanned->Local->Target!=Job.Key)return Stale(31);
                    // This exact immutable object was checked above, in this
                    // synchronous Main call. Accounting/packing admission has
                    // changed no source, membership, cut, override or draw.
                    if(Job.ExteriorPlanned->Local!=Job.ExteriorCapture){
                        // Revalidate the localized object independently, using
                        // a NEW immutable query in the existing released frame.
                        // No fact is carried across the earlier reset or reused
                        // to authorize localization. This also gives negative
                        // membership the same exact indexed path as its parent.
                        Query.emplace();CaptureExteriorQuery(*Query);
                        if(!ExteriorInputsCurrent(*Job.ExteriorPlanned->Local,&*Query))return Stale(32);
                        Query.reset();
                    }
                    if(!PhysicalCoverageCurrent())return Stale(33);
                }
                T.ExteriorPrepared=std::move(Job.ExteriorPlanned);T.ExteriorBuiltVersion=0;T.BoundaryRecoveryGeneration=0;
                T.RegionalReadWait.reset();
                trace::Event("SourceExteriorInterfacePlanned",T.Generation,T.ExteriorPrepared->Version,Job.Key.X,Job.Key.Y,Job.Key.Z,T.ExteriorPrepared->Plan->LowerResources);
#if defined(GARGANTUAN_WORK_TRACE)
                if(ConvergenceTraceEnabled)for(const auto&V:T.ExteriorPrepared->Local->Volumes){
                    const auto KeyBits=std::uint64_t(V.Key.Level)|(std::uint64_t(V.Key.Kind)<<8);
                    trace::Event("SourceConvergenceLocalVolume",T.Generation,T.ExteriorPrepared->Version,V.Key.X,V.Key.Y,V.Key.Z,
                        KeyBits|(std::uint64_t(V.Physical)<<16));
                    trace::Event("SourceConvergenceLocalVolumeGeneration",V.Generation,T.ExteriorPrepared->Version,V.Key.X,V.Key.Y,V.Key.Z,KeyBits);
                }
#endif
                if(T.ExteriorPrepared->Local->RegionalHeightReads)trace::Event("SourceExteriorRegionalPlan",T.Generation,T.ExteriorPrepared->Version,Job.Key.X,Job.Key.Y,Job.Key.Z,
                    T.ExteriorPrepared->Plan->CanonicalSides|(std::uint64_t(T.ExteriorPrepared->Local->Heights.size())<<8));
                if(Job.ExteriorPlannedBuild){
                    T.Mesh=std::move(Job.Mesh);T.PackedMesh=std::move(Job.PackedMesh);T.ExteriorBuiltVersion=T.ExteriorPrepared->Version;
                    T.ExteriorBounds=Job.ExteriorBounds;T.ExteriorError=Job.ExteriorError;T.HasDraw=bool(T.Mesh||T.PackedMesh);
                    T.DerivedRetired=false;T.PublicationDirty=Published.contains(Job.Key);TouchPresentation(T);
                    if(!T.HasDraw){RefineExteriorTarget(Job.Key,ExteriorHeightCoverFailure::InvalidInput);return false;}
                    if(!ExteriorQuality(Job.Key,T)){RefineExteriorTarget(Job.Key,ExteriorHeightCoverFailure::ErrorLimit);return false;}
                    trace::Event("SourceExteriorInterfaceBuilt",T.Generation,T.ExteriorBuiltVersion,Job.Key.X,Job.Key.Y,Job.Key.Z,0);
                    trace::Event("SourceExteriorPlannedBuildInstalled",T.Generation,T.ExteriorBuiltVersion,Job.Key.X,Job.Key.Y,Job.Key.Z);
                }
            }else{
                Query.emplace();CaptureExteriorQuery(*Query);
                if(!T.ExteriorPrepared)return Stale(40);
                if(T.ExteriorPrepared!=Job.ExteriorPrior)return Stale(41);
                if(!(Job.ExteriorProvisionalBuild?ExteriorProvisionalBuildCurrent(Job,&*Query):
                    Job.ExteriorBuildRoot?ExteriorRootPlansCompatible(Job.Key,*Job.ExteriorBuildRoot,&*Query):ExteriorPlansCompatible(Job.Key,&*Query)))return Stale(42);
                Query.reset(); // no role fact survives installing this child
                T.Mesh=std::move(Job.Mesh);T.PackedMesh=std::move(Job.PackedMesh);T.ExteriorBuiltVersion=T.ExteriorPrepared->Version;
                T.ExteriorBounds=Job.ExteriorBounds;T.ExteriorError=Job.ExteriorError;T.HasDraw=bool(T.Mesh||T.PackedMesh);
                T.DerivedRetired=false;T.PublicationDirty=Published.contains(Job.Key);TouchPresentation(T);
                if(!T.HasDraw){RefineExteriorTarget(Job.Key,ExteriorHeightCoverFailure::InvalidInput);return false;}
                if(!ExteriorQuality(Job.Key,T)){RefineExteriorTarget(Job.Key,ExteriorHeightCoverFailure::ErrorLimit);return false;}
                trace::Event("SourceExteriorInterfaceBuilt",T.Generation,T.ExteriorBuiltVersion,Job.Key.X,Job.Key.Y,Job.Key.Z,0);
                if(Job.ExteriorProvisionalBuild)trace::Event("SourceExteriorFrontierBuildInstalled",T.Generation,T.ExteriorBuiltVersion,Job.Key.X,Job.Key.Y,Job.Key.Z);
            }
            T.Recovery.Reset();ExteriorPreparationChanged(Job.Key);
            return true;
        }
        void PrepareExteriorInterfaces(bool&HandoffHeld,std::optional<ExteriorQuery>&Query){
            trace::Scope PreparationTrace("SourceExteriorPrepareInterfaces");
            Query.reset();
            if(ExteriorPendingHold)return;
            // Only a complete, current, all-built read-only decision may
            // reach this Step's publication path. Every other return drops it.
            struct ReleaseIncomplete{std::optional<ExteriorQuery>&Query;bool Complete{};
                ~ReleaseIncomplete(){if(!Complete)Query.reset();}}Decision{Query};
            if(!ExteriorPlan||Active||Pending||PhysicalExclusion||!Policy)return;
            if(RefineExteriorQualityPreflight())return;
            if(SimpleExteriorShape()||!ExteriorVolumeCurrent)return;
            if(OfferCompletionHandoff()){HandoffHeld=true;return;}
            const auto C=CaptureExteriorInputs();
            Query.emplace();CaptureExteriorQuery(*Query);
            std::array<VisualTileKey,16>EarlyCandidates;std::size_t EarlyCount{};
            if(!C){VisitSourceVisualBatchCandidates(ExteriorKeys,ExteriorInterfaceCursor,EarlyCandidates.size(),[&](auto K){
                    EarlyCandidates[EarlyCount++]=K;return true;});
                std::ranges::sort(std::span(EarlyCandidates).first(EarlyCount));}
            // Before a complete numerical capture exists, discovery gets a
            // bounded fair window. This does not certify a complete cohort or
            // change any own-input/build/publication predicate below.
            const auto VisitBuildCandidates=[&](auto&&Visit){
                if(C){for(const auto&K:ExteriorKeys)Visit(K);}
                else for(const auto&K:std::span(EarlyCandidates).first(EarlyCount))Visit(K);
            };
            // Complete one eligible prospective pure-height root before
            // spending CPU on the existing whole-horizon work classes.
            if(ExteriorPlan->Roots.size()<=9){
                std::array<std::pair<double,ExteriorHeightKey>,9>Roots{};std::size_t Count{};
                const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
                for(const auto&R:ExteriorPlan->Roots){const auto W=R.Span()*Spacing;
                    const auto X=std::max({R.X*W-Position.x,0.,Position.x-(R.X+1)*W});
                    const auto Z=std::max({R.Z*W-Position.z,0.,Position.z-(R.Z+1)*W});Roots[Count++]={X*X+Z*Z,R};}
                std::ranges::sort(std::span(Roots).first(Count));
                for(std::size_t N=0;N<Count;++N){const auto Root=Roots[N].second;if(!ExteriorRootBuildScope(Root))continue;
                    std::optional<VisualTileKey>Next;double Error=-1;
                    VisitBuildCandidates([&](const auto&K){if(!Root.Contains({K.X,K.Z,K.Level}))return;const auto&T=Tiles.at(K);
                        if(T.State!=Status::Ready||T.MustRefine||!T.Height||!T.ExteriorPrepared||!T.ExteriorPrepared->Local||
                            !(T.ExteriorPrepared->Local->HeightReadEnvelope||T.ExteriorPrepared->Local->RegionalHeightReads)||
                            (T.ExteriorBuiltVersion==T.ExteriorPrepared->Version&&ExteriorHeightOutput(K,T))||
                            !ExteriorRootPlansCompatible(K,Root,&*Query)||!ExteriorRecoveryEligible(K,ExteriorWorkStage::Build))return;
                        if(T.Height->MaximumError>Error){Next=K;Error=T.Height->MaximumError;}
                    });
                    if(Next){
#if defined(GARGANTUAN_WORK_TRACE)
                        if(trace::Recording()){const bool Missing=C&&std::ranges::any_of(ExteriorKeys,[&](auto K){return !ExteriorPlanCurrent(K,&*Query);});
                            trace::Event("SourceExteriorReadyBuildPhase",Tiles.at(*Next).Generation,1,Next->X,Next->Y,Next->Z,8u|unsigned(bool(C))|(unsigned(Missing)<<1));}
#endif
                        PrepareExteriorLocalBuild(*Next,Query,Root);return;
                    }
                }
            }
            // A complete numerical capture does not invalidate an owned local
            // Build opportunity or make unrelated Plans a CPU prerequisite.
            std::optional<VisualTileKey>LocalNext;double LocalError=-1;
            VisitBuildCandidates([&](const auto&K){const auto At=Tiles.find(K);if(At==Tiles.end())return;const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.Height||
                    !T.ExteriorPrepared||!T.ExteriorPrepared->Local||!(T.ExteriorPrepared->Local->HeightReadEnvelope||T.ExteriorPrepared->Local->RegionalHeightReads)||
                    (T.ExteriorBuiltVersion==T.ExteriorPrepared->Version&&ExteriorHeightOutput(K,T))||
                    !ExteriorPlansCompatible(K,&*Query)||!ExteriorRecoveryEligible(K,ExteriorWorkStage::Build))return;
                if(T.Height->MaximumError>LocalError){LocalNext=K;LocalError=T.Height->MaximumError;}
            });
            if(LocalNext){
#if defined(GARGANTUAN_WORK_TRACE)
                if(trace::Recording()){const bool Missing=C&&std::ranges::any_of(ExteriorKeys,[&](auto K){return !ExteriorPlanCurrent(K,&*Query);});
                    trace::Event("SourceExteriorReadyBuildPhase",Tiles.at(*LocalNext).Generation,1,LocalNext->X,LocalNext->Y,LocalNext->Z,unsigned(bool(C))|(unsigned(Missing)<<1));}
#endif
                PrepareExteriorLocalBuild(*LocalNext,Query);return;
            }
            if(!C){
                // Full metadata remains captured. Only the reviewed no-anchor
                // subset may skip unrelated numerical height waits.
                SourceVisualQueryDomains Domains;Domains.Capture(ExteriorVolumes->Domains);
                const auto Window=BroadPlanDiscovery?GetSourceVisualPlanDiscoveryWindow(SourcePreparationLimit(),true):4u;
                std::size_t ExactAttempts{};
                const auto Attempts=std::min(Window,ExteriorKeys.size());
                for(std::size_t N=0;N<Attempts&&ExactAttempts<4;++N){
                    // Capture/cut work below can mutate membership. Never carry
                    // a set iterator across that boundary; only the key cursor.
                    auto At=EarlyExteriorPlanCursor?ExteriorKeys.upper_bound(*EarlyExteriorPlanCursor):ExteriorKeys.begin();
                    if(At==ExteriorKeys.end())At=ExteriorKeys.begin();const auto K=*At;EarlyExteriorPlanCursor=K;
                    const auto TileAt=Tiles.find(K);
                    const auto Visit=[&](unsigned Reason){trace::Event("SourceExteriorEarlyPlanVisit",
                        TileAt==Tiles.end()?0:TileAt->second.Generation,Reason,K.X,K.Y,K.Z,K.Level);};
                    if(TileAt==Tiles.end()){Visit(1);continue;}
                    if(TileAt->second.State!=Status::Ready){Visit(2);continue;}
                    if(TileAt->second.MustRefine){Visit(3);continue;}
                    if(!TileAt->second.Height){Visit(4);continue;}
                    if(!TileAt->second.Base&&!TileAt->second.PackedBase){Visit(5);continue;}
                    ++ExactAttempts;
                    if(ExteriorPlanCurrent(K,&*Query)){Visit(6);continue;}
                    if(!ExteriorRecoveryEligible(K,ExteriorWorkStage::Plan)){Visit(7);continue;}
                    Visit(0);
                    // Cut preparation can mutate currentness. No role memo
                    // survives that boundary; the domain-only index is stable.
                    Query.reset();
                    if(PrepareExteriorVolumeCuts(K,&Domains))if(auto Input=CaptureExteriorInputs(K,&Domains)){
                        auto&T=Tiles.at(K);T.ExteriorPrepared.reset();T.ExteriorBuiltVersion=0;
                        PrepareExteriorTarget(K,ExteriorWorkStage::Plan,std::move(Input));return;}
                    if(Active||Pending||!ExteriorVolumeCurrent)return;
                    Query.emplace();CaptureExteriorQuery(*Query);
                }
                trace::Event("SourceExteriorEarlyDiscovery",Window,ExactAttempts);
                return;
            }
            std::array<std::pair<VisualTileKey,double>,MaximumExteriorBuildBatch>Next;std::size_t Count{};
            {
            trace::Scope ScanTrace("SourceExteriorBuildCandidateScan");std::size_t AlreadyBuilt{};
            for(const auto&K:ExteriorKeys){const auto&T=Tiles.at(K);
                // Opportunity selection only. A complete existing output does
                // not need another Build. Stale Plans and missing compatibility
                // still reach the original repair/proof loops below, and all
                // publication selectors retain their complete exact checks.
                if(!T.ExteriorPrepared)continue;
                if(T.ExteriorBuiltVersion==T.ExteriorPrepared->Version&&ExteriorHeightOutput(K,T)){++AlreadyBuilt;continue;}
                if(ExteriorPlansCompatible(K,&*Query)&&ExteriorRecoveryEligible(K,ExteriorWorkStage::Build)){
                // Validate likely quality-limited patches before spending the
                // cohort's remaining builds. This is ordering only; the final
                // actual-output quality/cohort checks remain mandatory.
                const auto Error=T.Height->MaximumError;std::size_t At{};
                while(At<Count&&Next[At].second>=Error)++At;
                if(At<Next.size()){Count=std::min(Count+1,Next.size());
                    for(auto N=Count-1;N>At;--N)Next[N]=Next[N-1];Next[At]={K,Error};}
            }}
            trace::Event("SourceExteriorBuildDiscovery",AlreadyBuilt,Count,0,0,0,ExteriorKeys.size());
            }
            if(Count){
#if defined(GARGANTUAN_WORK_TRACE)
                if(trace::Recording()){const bool Missing=std::ranges::any_of(ExteriorKeys,[&](auto K){return !ExteriorPlanCurrent(K,&*Query);});
                    trace::Event("SourceExteriorReadyBuildPhase",Tiles.at(Next[0].first).Generation,Count,Next[0].first.X,Next[0].first.Y,Next[0].first.Z,1u|(unsigned(Missing)<<1)|4u);}
#endif
                Query.reset();std::array<VisualTileKey,MaximumExteriorBuildBatch>Keys;
                for(std::size_t N=0;N<Count;++N)Keys[N]=Next[N].first;PrepareExteriorBuilds(std::span(Keys).first(Count),C);return;}
            for(const auto&K:ExteriorKeys)if(!Tiles.at(K).BoundaryRecoveryGeneration&&!ExteriorPlanCurrent(K,&*Query)&&ExteriorRecoveryEligible(K,ExteriorWorkStage::Plan)){
                trace::Event("SourceExteriorPlanRepair",Tiles.at(K).Generation,1,K.X,K.Y,K.Z,
                    Tiles.at(K).ExteriorPrepared?Tiles.at(K).ExteriorPrepared->Version:0);
                Query.reset();Tiles.at(K).ExteriorPrepared.reset();Tiles.at(K).ExteriorBuiltVersion=0;PrepareExteriorTarget(K,ExteriorWorkStage::Plan);return;}
            for(const auto&K:ExteriorKeys)if(!Tiles.at(K).BoundaryRecoveryGeneration&&!ExteriorPlansCompatible(K,&*Query)&&ExteriorRecoveryEligible(K,ExteriorWorkStage::Plan)){
                // Missing unrelated Plans do not block the CPU candidates
                // above. Publication still requires this COMPLETE proof.
                if(CanRefreshExteriorPeerCertificates(K,&*Query)){
                    // A temporary proof denial yields this opportunity; it
                    // must not bypass proof backoff by rebuilding geometry.
                    trace::Event("SourceExteriorCurrentPeerProofOpportunity",Tiles.at(K).Generation,
                        Tiles.at(K).ExteriorPrepared->Version,K.X,K.Y,K.Z,K.Level);
                    PrepareExteriorRetainedProof(K,{}, {},&Query,true);return;
                }
                trace::Event("SourceExteriorPlanRepair",Tiles.at(K).Generation,2,K.X,K.Y,K.Z,
                    Tiles.at(K).ExteriorPrepared?Tiles.at(K).ExteriorPrepared->Version:0);
                Query.reset();PrepareExteriorTarget(K,ExteriorWorkStage::Plan);return;
            }
            // Deferred work is still incomplete. Do not lend this decision as
            // the successful all-current/all-compatible proof to publication.
            for(const auto&K:ExteriorKeys)if(!ExteriorPlansCompatible(K,&*Query))return;
            Decision.Complete=true;
        }
        static void BuildExteriorMesh(Work&Job,std::size_t NewPlanMetadata=0){
            const auto WorkLimit=[&](unsigned Stage,std::size_t RequiredBytes,std::size_t BuildAllowance){
                if(!NewPlanMetadata)return; // only the coalesced Plan+Build reservation
                trace::Event("SourceExteriorBuildWorkLimit",Job.Generation,Stage,Job.Key.X,Job.Key.Y,Job.Key.Z,RequiredBytes);
                trace::Event("SourceExteriorBuildWorkBudget",Job.Generation,Job.Budget,Job.Key.X,Job.Key.Y,Job.Key.Z,BuildAllowance);
            };
            if(!Job.ExteriorCapture){Job.ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;return;}
            const auto&C=*Job.ExteriorCapture;const auto*Target=ExteriorTarget(C,Job.Key);
            if(!Target||!Target->Payload){Job.ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;return;}
            if(NewPlanMetadata>=Job.Budget){WorkLimit(1,NewPlanMetadata,0);return;}
            const auto BuildBudget=Job.Budget-NewPlanMetadata;
            ExteriorHeightCoverOptions Options;Options.MaximumWorkBytes=BuildBudget;
            Options.Surface.MaximumWorkBytes=BuildBudget;Options.Surface.MaximumVisualError=4194304;
            if(!Job.ExteriorPrior||!Job.ExteriorPrior->Plan){Job.ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;return;}
            trace::Scope MeshTrace("SourceExteriorHeightMesh",Job.Generation,Job.Key.Level,Job.Key.X,Job.Key.Y,Job.Key.Z);
            auto Built=Job.ExteriorLocalBuild?
                BuildExteriorHeightCover(ExteriorHeightBuildInput{C.Grid,{Target->Key.X,Target->Key.Z,Target->Key.Level},
                    Target->YOrigin,*Target->Payload,C.CanonicalBinding},*Job.ExteriorPrior->Plan,Options,true,Job.Stop.get_token()):
                BuildExteriorHeightCover(ExteriorBuildInput(C,*Target),*Job.ExteriorPrior->Plan,Options,true,Job.Stop.get_token());
            if(!Built){Job.ExteriorFailure=Built.error();
                if(Job.ExteriorFailure==ExteriorHeightCoverFailure::WorkLimit)WorkLimit(2,0,BuildBudget);return;}
            auto Mesh=std::make_shared<SurfaceMesh>(std::move(Built->Mesh));Job.ExteriorError=Built->Metrics.TotalError;
            Job.ExteriorBounds={glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
            for(const auto&V:Mesh->Vertices){const glm::vec3 P(V.Position.X,V.Position.Y,V.Position.Z);Job.ExteriorBounds.Minimum=glm::min(Job.ExteriorBounds.Minimum,P);Job.ExteriorBounds.Maximum=glm::max(Job.ExteriorBounds.Maximum,P);}
            const auto Compacted=CompactExteriorMaterials(*Mesh,Job.FailureStatus);
            if(!Compacted){Job.ExteriorFailure=Compacted.error();
                if(Job.ExteriorFailure==ExteriorHeightCoverFailure::WorkLimit)WorkLimit(3,0,BuildBudget);return;}
            VisualPayloadAccounting Live;Live.Retain(std::shared_ptr<const SurfaceMesh>(Mesh));
            const auto PackWork=GetVisualMeshCodecPackWorkBytes(*Mesh);
            const auto NewPlanBytes=NewPlanMetadata?NewPlanMetadata+Job.ExteriorPrior->Plan->WorkBytes:0;
            const auto LiveBytes=Live.Bytes();
            if(!FitsSourceVisualPayload(NewPlanBytes,LiveBytes+65536,Job.Budget)){
                WorkLimit(4,NewPlanBytes+LiveBytes+65536,BuildBudget);return;}
            if(!FitsSourceVisualPayload(NewPlanBytes+LiveBytes+65536,PackWork,Job.Budget)){
                WorkLimit(5,NewPlanBytes+LiveBytes+65536+PackWork,BuildBudget);return;}
            trace::Scope MaterialTrace("SourceExteriorMaterialPropagation",Job.Generation,Mesh->MaterialTransitions?Mesh->MaterialTransitions->Views.size():0,Job.Key.X,Job.Key.Y,Job.Key.Z);
            auto Packed=PackExteriorMesh(*Mesh,Mesh->MaterialTransitions?MaximumPackedTransitionVisualMeshBytes:MaximumPackedVisualMeshBytes,
                Job.Stop.get_token(),Job.FailureStatus);
            if(!Packed){Job.ExteriorFailure=Packed.error();
                if(Job.ExteriorFailure==ExteriorHeightCoverFailure::WorkLimit)WorkLimit(6,0,BuildBudget);return;}
            if(Job.Stop.stop_requested()){Job.FailureStatus=SurfaceStatus::Canceled;Job.ExteriorFailure=ExteriorHeightCoverFailure::Canceled;return;}
            Job.PackedMesh=*Packed;Job.Success=true;
        }
        static void BuildExteriorPlanned(Work&Job,std::size_t Metadata)noexcept{
            if(!Job.Success||!Job.ExteriorPlanned||!Job.ExteriorPlanned->Plan||!Job.ExteriorPlanned->Local||Job.Stop.stop_requested())return;
            // Warm planning decodes have already retired. Only the captured
            // reservation owns this new Plan, metadata, mesh and pack scratch.
            // A later ordinary Build can use a separate reservation if these
            // stages cannot coexist within this one's original finite limit.
            Work Child(Job.Stop);Child.Key=Job.Key;Child.Generation=Job.Generation;Child.Epoch=Job.Epoch;
            Child.ExteriorStage=ExteriorWorkStage::Build;Child.ExteriorLocalBuild=true;
            Child.ExteriorPrior=Job.ExteriorPlanned;Child.ExteriorCapture=Job.ExteriorPlanned->Local;Child.Budget=Job.Budget;
            trace::Scope BuildTrace("SourceExteriorPlannedBuild",Job.Generation,Job.ExteriorPlanned->Version,Job.Key.X,Job.Key.Y,Job.Key.Z);
            try{BuildExteriorMesh(Child,Metadata);}
            catch(const std::bad_alloc&){Child.ExteriorFailure=ExteriorHeightCoverFailure::AllocationFailure;}
            catch(...){Child.ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;}
            if(!Child.Success||!Child.PackedMesh){
                trace::Event("SourceExteriorPlannedBuildDeferred",Job.Generation,Job.ExteriorPlanned->Version,Job.Key.X,Job.Key.Y,Job.Key.Z,std::uint64_t(Child.ExteriorFailure));return;
            }
            Job.Mesh=std::move(Child.Mesh);Job.PackedMesh=std::move(Child.PackedMesh);
            Job.ExteriorBounds=Child.ExteriorBounds;Job.ExteriorError=Child.ExteriorError;Job.ExteriorPlannedBuild=true;
        }
        bool PrepareExteriorLocalBuild(VisualTileKey Key,std::optional<ExteriorQuery>&Query,std::optional<ExteriorHeightKey>Root={},bool Provisional=false){
            if(Active||Pending||PhysicalExclusion||!Policy||!Durable->IsInitialized()||!Query)return false;
            const auto At=Tiles.find(Key);if(At==Tiles.end()||!At->second.ExteriorPrepared)return false;
            if(!ExteriorRecoveryEligible(Key,ExteriorWorkStage::Build))return false;
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Epoch=Epoch;Job->Generation=At->second.Generation;
            Job->ExteriorStage=ExteriorWorkStage::Build;Job->ExteriorLocalBuild=true;Job->ExteriorPrior=At->second.ExteriorPrepared;
            Job->ExteriorBuildRoot=Root;
            Job->ExteriorProvisionalBuild=Provisional;
            Job->ExteriorCapture=Job->ExteriorPrior->Local;
            for(const auto&K:ExteriorKeys)if(!Provisional&&K!=Key&&ExteriorTouches(Key,K)){
                if(Root&&!Root->Contains({K.X,K.Z,K.Level}))continue;
                const auto Peer=Tiles.find(K);if(Peer==Tiles.end()||!Peer->second.ExteriorPrepared)return false;
                Job->ExteriorPeerKeys.push_back(K);Job->ExteriorPeers.push_back(Peer->second.ExteriorPrepared);
            }
            // Pure selection and pin construction install no source state.
            // Reuse the same decision context, then drop it BEFORE dispatch;
            // do not add another160KiB frame below the domain index.
            if(!(Provisional?ExteriorProvisionalBuildCurrent(*Job,&*Query):ExteriorLocalBuildCurrent(*Job,&*Query)))return false;
            if(ObserveExterior().Status!=ExteriorObserverStatus::Exterior)return false;
            Job->Deadline=Clock::now()+Lifetime;Job->Budget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());
            Query.reset();
            At->second.Recovery.Reset(std::uint8_t(ExteriorWorkStage::Build));Active=Job;
            try{if(!FitsSourceVisualPayload(Charge().Bytes(),Job->Budget,PayloadBudget())){Active.reset();Counters.CapacityLimited=true;
                DeferExteriorTarget(Key,ExteriorWorkStage::Build,ExteriorPreparationDeferral::Admission);return false;}}
            catch(...){Active.reset();throw;}
            SubmitSourceVisualWork(Runtime,[Job]{
                struct Finish{Work&Job;~Finish(){Job.Finish();}}Finished{*Job};
                try{trace::Event("SourceExteriorLocalBuildQueued",Job->Generation,Job->ExteriorPrior->Version,
                    Job->Key.X,Job->Key.Y,Job->Key.Z,Job->ExteriorPeers.size());
                    if(Job->ExteriorBuildRoot){const auto Root=*Job->ExteriorBuildRoot;
                        trace::Event("SourceExteriorRootBuildScope",Job->Generation,Root.Level,Root.X,0,Root.Z,Job->ExteriorPrior->Version);}
                    if(Job->ExteriorProvisionalBuild)trace::Event("SourceExteriorFrontierProvisionalBuild",Job->Generation,Job->ExteriorPrior->Version,Job->Key.X,Job->Key.Y,Job->Key.Z);
                    BuildExteriorMesh(*Job);}
                catch(const std::bad_alloc&){Job->ExteriorFailure=ExteriorHeightCoverFailure::AllocationFailure;}
                catch(...){Job->ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;}
            },[Job]()noexcept{Job->Stop.request_stop();Job->ExteriorFailure=ExteriorHeightCoverFailure::Canceled;Job->Finish();});
            return true;
        }
        bool PrepareExteriorBuilds(std::span<const VisualTileKey>Keys,const std::shared_ptr<const ExteriorInputs>&Capture){
            if(Keys.empty()||Keys.size()>MaximumExteriorBuildBatch||Active||Pending||PhysicalExclusion||!Policy||!Durable->IsInitialized()||!Capture||Capture->HeightReadEnvelope||Capture->RegionalHeightReads)return false;
            auto Job=std::make_shared<Work>();Job->Epoch=Epoch;Job->ExteriorStage=ExteriorWorkStage::Build;Job->ExteriorCapture=Capture;
            Job->Deadline=Clock::now()+Lifetime;Job->Budget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());
            Job->ExteriorBuildCount=Keys.size();
            std::optional<ExteriorQuery>Query(std::in_place);CaptureExteriorQuery(*Query);
            for(std::size_t N=0;N<Keys.size();++N){const auto At=Tiles.find(Keys[N]);
                if(At==Tiles.end()||!ExteriorTarget(*Capture,Keys[N])||!ExteriorPlansCompatible(Keys[N],&*Query))return false;
                if(!ExteriorRecoveryEligible(Keys[N],ExteriorWorkStage::Build))return false;
                auto&R=Job->ExteriorBuilds[N];R.Key=Keys[N];R.Generation=At->second.Generation;R.Prior=At->second.ExteriorPrepared;}
            Query.reset(); // pure selection facts do not survive publishing Active
            Job->Key=Keys.front();Job->Generation=Job->ExteriorBuilds[0].Generation;
            for(const auto K:Keys)Tiles.at(K).Recovery.Reset(std::uint8_t(ExteriorWorkStage::Build));Active=Job;
            try{if(!FitsSourceVisualPayload(Charge().Bytes(),Job->Budget,PayloadBudget())){Active.reset();Counters.CapacityLimited=true;
                for(const auto K:Keys)DeferExteriorTarget(K,ExteriorWorkStage::Build,ExteriorPreparationDeferral::Admission);return false;}}
            catch(...){Active.reset();throw;}
            SubmitSourceVisualWork(Runtime,[Job]{
                struct Finish{Work&Job;~Finish(){Job.Finish();}}Finished{*Job};
                trace::Scope BatchTrace("SourceExteriorBuildBatch",Job->Generation,Job->ExteriorBuildCount,Job->Key.X,Job->Key.Y,Job->Key.Z,Job->Budget);
                SourceVisualBuildBatchBudget Budget{Job->Budget};
                for(std::size_t N=0;N<Job->ExteriorBuildCount;++N){if(Job->Stop.stop_requested())break;auto&R=Job->ExteriorBuilds[N];
                    const auto Remaining=Budget.Remaining();
                    if(!Remaining){R.Deferred=true;break;}
                    R.Attempted=true;
                    try{Work Child(Job->Stop);Child.Key=R.Key;Child.Generation=R.Generation;Child.Epoch=Job->Epoch;
                        Child.ExteriorCapture=Job->ExteriorCapture;Child.ExteriorPrior=R.Prior;Child.Budget=Remaining;
                        BuildExteriorMesh(Child);R.Success=Child.Success;R.Failure=Child.ExteriorFailure;
                        if(R.Success){R.Error=Child.ExteriorError;R.Bounds=Child.ExteriorBounds;R.Packed=std::move(Child.PackedMesh);}
                    }catch(const std::bad_alloc&){R.Failure=ExteriorHeightCoverFailure::AllocationFailure;}
                     catch(...){R.Failure=ExteriorHeightCoverFailure::InvalidInput;}
                    if(!R.Success){
                        if(N&&R.Failure==ExteriorHeightCoverFailure::WorkLimit){R.Deferred=true;
                            trace::Event("SourceExteriorBuildDeferred",R.Generation,R.Prior?R.Prior->Version:0,R.Key.X,R.Key.Y,R.Key.Z,Remaining);}
                        break;
                    }
                    if(!Budget.Retain(GetPackedVisualMeshBytes(*R.Packed))){R.Packed.reset();R.Success=false;R.Deferred=true;break;}
                }
            },[Job]()noexcept{Job->Stop.request_stop();Job->Finish();});
            return true;
        }
        bool PrepareExteriorTarget(VisualTileKey Key,ExteriorWorkStage Stage,std::shared_ptr<const ExteriorInputs>Capture={},bool*Submitted=nullptr,bool Overlap=false,bool BoundaryContinuation=false){
            if(Submitted)*Submitted=false;
            if(Pending||PhysicalExclusion||!Policy||!Durable->IsInitialized()||Stage==ExteriorWorkStage::None)return false;
            if(Overlap){if(Stage!=ExteriorWorkStage::Plan||!CanOverlapExteriorPlan())return false;}
            else if(Active||HasSourcePreparations())return false;
            if(!ExteriorRecoveryEligible(Key,Stage))return false;
            if(Stage==ExteriorWorkStage::Plan&&!BoundaryContinuation){const auto Current=Tiles.find(Key);
                if(Current!=Tiles.end()&&Current->second.BoundaryRecoveryGeneration&&
                    Current->second.BoundaryRecoveryGeneration==Current->second.Generation)return false;
            }
            if(!Capture&&Stage==ExteriorWorkStage::Plan)Capture=CaptureExteriorInputs(Key,nullptr,Overlap);
            if(!Capture&&Stage==ExteriorWorkStage::Plan)return false; // sparse miss never restores global capture
            if(!Capture)Capture=CaptureExteriorInputs();if(!Capture)return false;
            if(Stage==ExteriorWorkStage::Build&&(Capture->HeightReadEnvelope||Capture->RegionalHeightReads))return false;
            const auto At=Tiles.find(Key);if(At==Tiles.end()||!ExteriorTarget(*Capture,Key))return false;
            if(!ExteriorRecoveryEligible(Key,Stage))return false;
            if(Stage==ExteriorWorkStage::Plan){
                // Creator closed-envelope promises apply only to this exact
                // unmodified-density read closure. Paint may retain proof;
                // unknown/geometry edits make a local volume neighborhood.
                std::vector<VisualTileKey>Inputs{Key};
                for(const auto&H:Capture->Heights)if(ExteriorHeightRead(*Capture,Key,H.Key))Inputs.push_back(H.Key);
                for(const auto&V:Capture->Volumes)if(ExteriorVolumePotential(Key,V))Inputs.push_back(V.Key);
                for(const auto&V:OverrideIdentities)if(std::ranges::any_of(Inputs,[&](auto K){return VisualReadsOverride(K,V.Key);})&&
                    Source->GetDensityRelation(V.Key)!=SourceDensityRelation::Unchanged){
                    if(!Overlap)RefineExteriorTarget(Key,ExteriorHeightCoverFailure::NeedsVolume);return false;}
            }
            if(Stage==ExteriorWorkStage::Build&&!ExteriorPlansCompatible(Key))return false;
            if(ExteriorPlanSequence==UINT64_MAX){Counters.CapacityLimited=true;return false;}
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Epoch=Epoch;Job->Generation=At->second.Generation;
            Job->ExteriorStage=Stage;Job->ExteriorVersion=++ExteriorPlanSequence;Job->ExteriorCapture=Capture;
            Job->BoundarySupportEnabled=RegionalSelectionMode==2;
            Job->ExteriorPrior=At->second.ExteriorPrepared;Job->Deadline=Clock::now()+Lifetime;
            Job->Budget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());
            if(Stage==ExteriorWorkStage::Plan){
                trace::Scope PeerTrace("SourceExteriorPlanPeerCapture",Job->Generation,Job->ExteriorVersion,Key.X,Key.Y,Key.Z);
                ExteriorQuery Query;CaptureExteriorQuery(Query);
#if defined(GARGANTUAN_WORK_TRACE)
                const bool Profile=PeerCaptureProfileEnabled&&trace::Recording()&&Job->ExteriorVersion>=PeerCaptureProfileBegin&&ProfiledPeerCaptures<64;
                std::size_t Candidates{};
#endif
                for(const auto&[K,T]:Tiles)if(K!=Key&&K.Kind==VisualTileKind::ExteriorHeight&&T.ExteriorPrepared&&
                    ExteriorHeightRead(*Capture,Key,K)){
#if defined(GARGANTUAN_WORK_TRACE)
                    ++Candidates;
                    std::optional<trace::Scope>Validation;
                    if(Profile)Validation.emplace("SourceExteriorPeerValidation",Job->ExteriorVersion,T.ExteriorPrepared->Version,K.X,K.Y,K.Z,K.Level);
#endif
                    const bool Current=ExteriorInputsCurrent(*T.ExteriorPrepared->Local,&Query);
#if defined(GARGANTUAN_WORK_TRACE)
                    if(Profile)trace::Event("SourceExteriorPeerValidationResult",Job->ExteriorVersion,T.ExteriorPrepared->Version,K.X,K.Y,K.Z,Current);
#endif
                    if(Current){Job->ExteriorPeerKeys.push_back(K);Job->ExteriorPeers.push_back(T.ExteriorPrepared);}}
#if defined(GARGANTUAN_WORK_TRACE)
                if(Profile&&Candidates)++ProfiledPeerCaptures;
                if(PeerCaptureProfileEnabled&&trace::Recording())trace::Event("SourceExteriorPeerCaptureSampled",Job->ExteriorVersion,Candidates,Key.X,Key.Y,Key.Z,Profile);
#endif
            } // destroy every borrowed lookup before publishing the Work owner
            auto&Owner=Overlap?*std::ranges::find_if(SourcePreparations,[](const auto&W){return !W;}):Active;
            At->second.Recovery.Reset(std::uint8_t(Stage));Owner=Job;
            if(Stage==ExteriorWorkStage::Plan&&Capture->HeightReadEnvelope&&RegionalReadShadowEnabled())
                PrepareRegionalReadShadow(*Job);
            try{
                if(!FitsSourceVisualPayload(Charge().Bytes(),Overlap?Active->Budget:Job->Budget,PayloadBudget())){
                    Owner.reset();if(!Overlap){Counters.CapacityLimited=true;DeferExteriorTarget(Key,Stage,ExteriorPreparationDeferral::Admission);}return false;}
            }catch(...){
                // No queue owns this job yet. Allocation in the unique-pin
                // accounting graph must not leave an unfinishable Active slot.
                Owner.reset();throw;
            }
            if(Stage==ExteriorWorkStage::Plan){if(Overlap)++SourcePreparationAdmissions;else SourcePreparationAdmissions=1;}
            const auto Queued=SubmitSourceVisualWork(Runtime,[Job]{
                struct Finish{Work&Job;~Finish(){Job.Finish();}}Finished{*Job};
                try{
                    const auto&C=*Job->ExteriorCapture;const auto*Target=ExteriorTarget(C,Job->Key);if(!Target){Job->ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;return;}
                    ExteriorHeightCoverOptions Options;Options.MaximumWorkBytes=Job->Budget;
                    // This is the helper's existing finite TRANSIENT ceiling,
                    // not the creator's source-graph certificate. Native exact
                    // boundary reconstruction/float output can add error to
                    // the validated payload bound. ALL admission/retention
                    // still uses ExteriorQuality on the actual total error,
                    // actual bounds and current camera/pixel policy.
                    Options.Surface.MaximumVisualError=4194304;
                    Options.Surface.MaximumWorkBytes=Job->Budget;
                    if(Job->ExteriorStage==ExteriorWorkStage::Plan){
                        Options.MissingHeightRead=&Job->MissingHeightRead;
                        if(Job->BoundarySupportEnabled)Options.BoundaryRefinement=&Job->BoundaryRefinement;
                        std::size_t Metadata{};
                        {
                        trace::Scope PlanTrace("SourceExteriorInterfacePlan",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                        trace::Event("SourceExteriorPlanVersion",Job->Generation,Job->ExteriorVersion,Job->Key.X,Job->Key.Y,Job->Key.Z,Job->Key.Level);
                        auto Warm=ExteriorPreparationResult(WarmExteriorInputs(C,Job->Key,Job->Budget,Job->Stop.get_token()),Job->FailureStatus);
                        if(!Warm){Job->ExteriorFailure=Warm.error();return;}
                        if(Warm->Bytes>=Job->Budget)return;
                        Options.MaximumWorkBytes=Job->Budget-Warm->Bytes;Options.Capture.MaximumWorkBytes=std::min<std::size_t>(2*1024*1024,Options.MaximumWorkBytes/3);
                        auto Input=ExteriorBuildInput(C,*Target);Input.Heights=Warm->Heights;Input.Volumes=Warm->Volumes;
                        auto Planned=PlanExteriorHeightCover(Input,Options,Job->Stop.get_token());if(!Planned){Job->ExteriorFailure=Planned.error();return;}
                        Metadata=ExteriorLocalMetadataBytes(C,Job->Key,*Planned,Warm->VolumeIndices,Job->ExteriorPeers.size());
                        if(!FitsSourceVisualPayload(Warm->Bytes,Planned->WorkBytes,Job->Budget)||
                            !FitsSourceVisualPayload(Warm->Bytes+Planned->WorkBytes,Metadata,Job->Budget))return;
                        auto P=std::make_shared<ExteriorPreparedPlan>();P->Version=Job->ExteriorVersion;
                        P->Compatible.reserve(Job->ExteriorPeers.size());
                        P->Local=LocalizeExteriorInputs(C,Job->Key,*Planned,Warm->VolumeIndices);
                        P->Plan=std::make_shared<const ExteriorHeightCoverPlan>(std::move(*Planned));
                        for(std::size_t N=0;N<Job->ExteriorPeers.size();++N){const auto&Peer=Job->ExteriorPeers[N];
                            const auto*Other=ExteriorTarget(C,Job->ExteriorPeerKeys[N]);if(!Other||!Other->Payload)continue;
                            trace::Scope PairTrace("SourceExteriorCommonLayout",Job->Generation,Peer->Version,Other->Key.X,Other->Key.Y,Other->Key.Z);
                            const auto OtherInput=ExteriorBuildInput(C,*Other);
                            auto Compatible=AreExteriorHeightCoverPlansCompatible(Input,*P->Plan,OtherInput,*Peer->Plan,1048576,Job->Stop.get_token());
                            if(!Compatible){Job->ExteriorFailure=Compatible.error();return;}
                            if(!*Compatible){Job->ExteriorFailure=ExteriorHeightCoverFailure::MaterialMismatch;return;}
                            P->Compatible.emplace_back(Other->Key,Peer->Version);
                        }
                        Job->ExteriorPlanned=std::move(P);Job->Success=!Job->Stop.stop_requested();
                        }
                        BuildExteriorPlanned(*Job,Metadata);return;
                    }
                    BuildExteriorMesh(*Job);
                }catch(const std::bad_alloc&){Job->ExteriorFailure=ExteriorHeightCoverFailure::AllocationFailure;}
                 catch(...){Job->ExteriorFailure=ExteriorHeightCoverFailure::InvalidInput;}
            },[Job]()noexcept{Job->Stop.request_stop();Job->ExteriorFailure=ExteriorHeightCoverFailure::Canceled;Job->Finish();});
            if(Queued&&Stage==ExteriorWorkStage::Plan){
                trace::Event("SourceExteriorPlanQueued",Job->Generation,Job->ExteriorVersion,Key.X,Key.Y,Key.Z,Key.Level);
#if defined(GARGANTUAN_WORK_TRACE)
                if(ConvergenceTraceEnabled)for(const auto&V:Job->ExteriorCapture->Volumes)if(V.Physical&&V.Draw){
                    const auto&M=V.Draw->Resource.Mesh;
                    trace::Event("SourceConvergencePlanPhysical",Job->Generation,Job->ExteriorVersion,V.Key.X,V.Key.Y,V.Key.Z,V.Key.Level);
                    trace::Event("SourceConvergencePlanPhysicalMesh",M.Slot,Job->ExteriorVersion,V.Key.X,V.Key.Y,V.Key.Z,
                        std::uint64_t(M.Generation)|(std::uint64_t(M.Domain)<<32));
                }
#endif
            }
            if(Submitted)*Submitted=Queued;
            if(Queued&&Overlap)trace::Event("SourceExteriorPlanOverlap",Job->Generation,Job->ExteriorVersion,Key.X,Key.Y,Key.Z,SourcePreparationAdmissions);
            return true;
        }
        #if defined(_MSC_VER)
        __declspec(noinline)
        #elif defined(__GNUC__)
        __attribute__((noinline))
        #endif
        std::size_t SelectExteriorPlanBatch(std::span<VisualTileKey>Keys,auto&&IndependentReads){
            // This query's stack frame ends before capture/admission creates
            // another query. Its facts never cross a source/Plan mutation.
            ExteriorQuery Query;CaptureExteriorQuery(Query);std::size_t Count{},Probes{},Repairs{};
            const std::size_t Window=GetSourceVisualPlanDiscoveryWindow(SourcePreparationLimit(),BroadPlanDiscovery);
            const auto CandidateLimit=std::min({Keys.size(),SourcePreparationLimit()-1,PlanAdmissionLimit});
            const auto Consider=[&](const auto&K,unsigned Role){const auto&T=Tiles.at(K);bool Owned=false;
                if((Role==1&&!T.ExteriorPrepared)||(Role==2&&T.ExteriorPrepared))return true;
                ForEachWork([&](const Work&W){Owned|=W.Key==K||ExteriorTouches(W.Key,K);});
                for(const auto&Prior:Keys.first(Count))Owned|=ExteriorTouches(Prior,K);
                if(Owned||T.State!=Status::Ready||T.MustRefine||!T.Height||(!T.Base&&!T.PackedBase)||T.BoundaryRecoveryGeneration)return true;
                // Consume the candidate BEFORE stopping, so upper_bound resumes
                // at its successor instead of skipping an unexamined window.
                // No currentness fact or borrowed query crosses this turn.
                const bool More=Role==2||++Probes<PlanProbeLimit;
                if(!ExteriorRecoveryEligible(K,ExteriorWorkStage::Plan)||!IndependentReads(K))return More;
                if(T.ExteriorPrepared&&ExteriorPlanCurrent(K,&Query))return More;
                if(T.ExteriorPrepared)trace::Event("SourceExteriorPlanBatchRepairCandidate",T.Generation,T.ExteriorPrepared->Version,K.X,K.Y,K.Z,K.Level);
                Keys[Count++]=K;return More&&Count<CandidateLimit;
            };
            std::size_t Visited{};
            if(PlanProbeLimit==128){
                // Exact historical one-cursor candidate order and visit window.
                Visited=VisitSourceVisualBatchCandidates(ExteriorKeys,ExteriorBatchPlanCursor,Window,[&](auto K){return Consider(K,0);});
                Repairs=Count;
            }else{
                // Repair receives guaranteed first service. Fresh missing Plans
                // then fill the remaining original batch capacity without
                // spending repair probes on already-current rows. Each cursor
                // is fair on its own role; neither stores a readiness decision.
                Visited=VisitSourceVisualBatchCandidates(ExteriorKeys,ExteriorBatchPlanCursor,Window,[&](auto K){return Consider(K,1);});
                Repairs=Count;
                if(Count<CandidateLimit)
                    Visited+=VisitSourceVisualBatchCandidates(ExteriorKeys,ExteriorFreshPlanCursor,Window,[&](auto K){return Consider(K,2);});
            }
            trace::Event("SourceExteriorPlanBatchSelection",Visited,Count,0,0,0,Window);
            trace::Event("SourceExteriorPlanProbeBudget",PlanProbeLimit,Probes,Repairs,Count-Repairs,PlanProbeLimit!=128,Visited);
            trace::Event("SourceExteriorPlanAdmissionWindow",PlanAdmissionLimit,Count,CandidateLimit,Window,0,Visited);
            return Count;
        }
        void ExtendExteriorPlanBatch(){
            trace::Scope BatchTrace("SourceExteriorExtendPlanBatch");
            if(!CanOverlapExteriorPlan()||!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent)return;
            const bool Early=IndependentPlanIntakeEnabled&&!ExteriorNumericIntakeIdle();
            const auto IndependentReads=[&](VisualTileKey K){
                // Early overlap is limited to the reviewed no-anchor subset.
                // Mixed/anchored planning and accepted coupled source service
                // remain with the original dispatcher until intake drains.
                if(!Early)return true;
                if(!CanReadExteriorHeightsLocally(K))return false;
                bool Independent=true;
                ForEachWork([&](const Work&W){if(!Independent)return;
                    if(!W.ExteriorCapture||!W.ExteriorCapture->Target||!W.ExteriorCapture->HeightReadEnvelope){Independent=false;return;}
                    const auto&C=*W.ExteriorCapture;const auto Spacing=C.Grid.GetSpacing();
                    for(const auto&H:C.Heights)if(H.Payload&&ExteriorHeightRead(C,*C.Target,H.Key)&&
                        (ExteriorHeightPotential(K,H.Key,Spacing)||ExteriorHeightReadPotential(C.Definition,C.Grid,
                            {K.X,K.Z,K.Level},K.Minimum(Spacing).y,{H.Key.X,H.Key.Z,H.Key.Level}))){Independent=false;return;}
                    for(const auto&V:C.Volumes)if(ExteriorVolumePotential(K,V,C.Grid,C.Domains)){Independent=false;return;}
                });
                return Independent;
            };
            std::array<VisualTileKey,MaximumSourceVisualPreparations-1>Keys;
            const auto Count=SelectExteriorPlanBatch(Keys,IndependentReads);
            // An installed stale Plan remains owned and drawn by its existing
            // publication contract until the ordinary typed collector accepts
            // the fresh replacement. No structural cut/refinement is run here.
            for(const auto&K:std::span(Keys).first(Count)){
                if(!IndependentReads(K))continue; // include siblings admitted earlier in this window
                bool Queued=false;
                // Missing cut/capture support simply yields. No structural cut
                // or frontier decision is run beside an outstanding Plan.
                const auto Before=SourcePreparationAdmissions;
                PrepareExteriorTarget(K,ExteriorWorkStage::Plan,{},&Queued,true);
                // Missing capture admitted no owner/reservation: let the other
                // bounded independent candidates try. Failed admitted work
                // or changed ownership still uses the original drain barrier.
                if(!Queued&&(SourcePreparationAdmissions!=Before||!CanOverlapExteriorPlan()))break;
            }
        }
        void InvalidateExteriorPlans(std::span<const VisualTileKey>HeightChanges,std::span<const SampleBox>VolumeChanges){
            if(HeightChanges.empty()&&VolumeChanges.empty())return;
            trace::Scope InvalidationTrace("SourceExteriorPlanInvalidation",HeightChanges.size(),VolumeChanges.size());
            const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
            const std::optional<SourceHeightChangeCandidates> Candidates=HeightInvalidationIndexEnabled?
                std::optional<SourceHeightChangeCandidates>{std::in_place,HeightChanges}:std::nullopt;
            const auto*Definition=Source->GetExteriorHeight()?&*Source->GetExteriorHeight():nullptr;
            std::size_t ExactChecks{};
            const auto Any=[&](VisualTileKey K,const ExteriorHeightDefinition*D,GridSpec Grid,auto&&Predicate,bool Localized=false){
                const auto Exact=[&](auto H){++ExactChecks;return Predicate(H);};
                return Candidates&&!Localized?Candidates->Any(K,D,Grid,Exact):std::ranges::any_of(HeightChanges,Exact);
            };
            for(auto&[K,T]:Tiles)if(K.Kind==VisualTileKind::ExteriorHeight){
                // C1's CURRENT no-anchor footprint is independent of any old
                // anchored/localized Plan's narrower historical numeric deps.
                if(T.NumericWait&&Source->GetExteriorHeight()&&Any(K,Definition,Source->GetDefinition().Grid,[&](auto H){
                    return ExteriorHeightReadPotential(*Source->GetExteriorHeight(),Source->GetDefinition().Grid,
                        {K.X,K.Z,K.Level},K.Minimum(Spacing).y,{H.X,H.Z,H.Level});}))InvalidateNumericWait(K,T,23);
                const auto*Local=T.ExteriorPrepared?T.ExteriorPrepared->Local.get():nullptr;
                bool Changed=Any(K,Local?&Local->Definition:Definition,Local?Local->Grid:Source->GetDefinition().Grid,[&](auto H){if(T.ExteriorPrepared)return ExteriorHeightRead(*T.ExteriorPrepared->Local,K,H);
                    return ExteriorHeightPotential(K,H,Spacing)||(Source->GetExteriorHeight()&&ExteriorHeightReadPotential(*Source->GetExteriorHeight(),
                        Source->GetDefinition().Grid,{K.X,K.Z,K.Level},K.Minimum(Spacing).y,{H.X,H.Z,H.Level}));},
                    Local&&Local->RegionalHeightReads&&Local->RegionalHeightLocalized);
                const auto A=K.Minimum(Spacing);const auto W=K.Span()*Spacing;
                const auto Pad=16*Spacing+128*std::numeric_limits<float>::epsilon()*(1+glm::length(glm::abs(A))+W);
                Changed|=std::ranges::any_of(VolumeChanges,[&](const auto&D){return A.x<=D.MaxExclusive.X*Spacing+Pad&&D.Min.X*Spacing<=A.x+W+Pad&&
                    A.z<=D.MaxExclusive.Z*Spacing+Pad&&D.Min.Z*Spacing<=A.z+W+Pad;});
                if(Changed){
                    if(T.ExteriorPrepared)trace::Event("SourceExteriorPlanInvalidated",T.Generation,T.ExteriorPrepared->Version,K.X,K.Y,K.Z,
                        unsigned(!HeightChanges.empty())|(unsigned(!VolumeChanges.empty())<<1)|(std::uint64_t(HeightChanges.size())<<8)|(std::uint64_t(VolumeChanges.size())<<24));
                    InvalidateNumericWait(K,T,22);T.Recovery.Reset();T.RegionalReadWait.reset();T.ExteriorPrepared.reset();T.ExteriorBuiltVersion=0;}
            }
            RecoveryPressure.reset();
            ExteriorCapture.reset();
            trace::Event("SourceExteriorInvalidationChecks",HeightInvalidationIndexEnabled,HeightChanges.size(),0,0,0,ExactChecks);
        }
        std::shared_ptr<const RegionalVisualReads>CaptureRegionalReadInventory(const std::shared_ptr<const ExteriorInputs>&Input,bool Live)const{
            trace::Scope InventoryTrace("SourceRegionalReadInventoryCapture",Live?1:0);
            if(!Input||!Input->Target||!Input->HeightReadEnvelope||Input->RegionalHeightReads||!ExteriorVolumes||!Source->GetExteriorHeight())return {};
            const auto&I=*Input;const auto Target=*I.Target;const auto Fine=Runtime.CapturePhysicalRender();
            const auto Raw=Runtime.CaptureRetainedPhysicalRender(),Render=Runtime.CaptureRender();
            const ExteriorHeightKey H{Target.X,Target.Z,Target.Level};std::size_t Upper{};
            if(Live){for(const auto&K:ExteriorKeys)Upper+=ExteriorHeightRead(I,Target,K);
                for(const auto&K:ExteriorVolumes->Leaves){ExteriorVolumePin V;V.Key=K;Upper+=ExteriorVolumePotential(Target,V,Source->GetDefinition().Grid,ExteriorVolumes->Domains);}
                if(Fine)for(const auto&[K,C]:Fine->Chunks)Upper+=ExteriorHeightPotential(Target,{K.X,K.Y,K.Z,0},Source->GetDefinition().Grid.GetSpacing());
            }else{for(const auto&P:I.Heights)Upper+=bool(P.Payload);Upper+=I.Volumes.size();}
            for(const auto&K:ExteriorVolumes->Leaves)Upper+=!K.Level&&ExteriorHeightCoreContact(H,{K.X,K.Z,0});
            for(const auto&S:{Raw,Fine})if(S)for(const auto&[K,C]:S->Chunks)Upper+=ExteriorHeightCoreContact(H,{K.X,K.Z,0});
            const auto Metadata=sizeof(RegionalVisualReads)+2*sizeof(void*)+(Live?Source->GetExteriorHeight()->Version.size():I.Definition.Version.size())+
                Upper*sizeof(RegionalVisualReadFact)+ExteriorKeys.size()*sizeof(RegionalVisualReadMetadata)+
                ExteriorVolumes->Domains.size()*sizeof(SampleBox)+OverrideIdentities.size()*sizeof(VisualOverrideIdentity);
            if(Upper>RegionalVisualReads::MaximumFacts||Metadata>RegionalVisualReads::MaximumBytes)return {};
            auto Out=std::make_shared<RegionalVisualReads>();Out->Inputs=Input;
            Out->CanonicalBinding=Live?Source->GetBinding():I.CanonicalBinding;Out->VisualBinding=Live?Source->GetExteriorHeightBinding():I.VisualBinding;
            Out->Definition=Live?*Source->GetExteriorHeight():I.Definition;Out->Grid=Live?Source->GetDefinition().Grid:I.Grid;
            Out->Epoch=Live?Epoch:I.Epoch;Out->PolicyRevision=Live?PolicyRevision:I.PolicyRevision;
            Out->Eligible=!Live||(Policy&&Policy->SurfaceView==TerrainSurfaceView::HybridExterior&&Policy->MaterialBlending&&ExteriorPlan&&ExteriorVolumeCurrent);
            Out->Domains=Live?ExteriorVolumes->Domains:I.Domains;
            Out->PhysicalContact=PhysicalContact&&PhysicalContact({Target.X,Target.Z,Target.Level});
            Out->RawWithoutFine=Raw&&!Raw->Chunks.empty()&&!Fine;
            Out->Facts.reserve(Upper);Out->Metadata.reserve(ExteriorKeys.size());Out->Overrides.reserve(OverrideIdentities.size());
            const auto Draw=[](RegionalVisualReadFact&F,const RenderChunk&C){const auto&R=C.Resource;
                F.Mesh=R.Mesh;F.Topology=R.TopologyRevision;F.Vertices=R.VertexRevision;
                F.Identity[4]=R.Vertices.get();F.Identity[5]=R.Indices.get();F.Identity[6]=R.Indices16.get();F.Identity[7]=R.TerrainBlend.get();};
            const auto Add=[&](RegionalVisualReadFact F){
                if(Out->Bytes()>RegionalVisualReads::MaximumBytes||Out->Facts.size()==Out->Facts.capacity()||
                    F.Bytes()-sizeof(F)>RegionalVisualReads::MaximumBytes-Out->Bytes())return false;
                Out->Facts.push_back(std::move(F));return Out->Bounded();};
            const auto Height=[&](VisualTileKey K,std::uint64_t Generation,const auto&Payload,unsigned Flags){
                RegionalVisualReadFact F;F.Kind=RegionalVisualReadKind::Height;F.Key=K;F.Generation=Generation;F.Flags=Flags;F.Identity[0]=Payload.get();return Add(std::move(F));};
            if(Live){for(const auto&K:ExteriorKeys){Out->Metadata.push_back({K,K.Minimum(Out->Grid.GetSpacing()).y});
                if(!ExteriorHeightRead(I,Target,K))continue;const auto At=Tiles.find(K);
                if(At==Tiles.end())return {};const auto&T=At->second;
                if(!Height(K,T.Generation,T.Height,unsigned(T.State)|(unsigned(T.MustRefine)<<8)))return {};}}
            else for(const auto&H:I.Heights){Out->Metadata.push_back({H.Key,H.YOrigin});
                if(H.Payload&&!Height(H.Key,H.Generation,H.Payload,unsigned(Status::Ready)))return {};}
            const auto Volume=[&](const ExteriorVolumePin&V){
                RegionalVisualReadFact F;F.Kind=V.Physical?RegionalVisualReadKind::Physical:RegionalVisualReadKind::Volume;F.Key=V.Key;F.Generation=V.Generation;
                F.Flags=unsigned(Status::Ready)|(1u<<9)|(unsigned(V.CanonicalBaseTopology)<<12);F.Identity[0]=V.Base.get();F.Identity[1]=V.Final.get();F.Identity[2]=V.PackedBase.get();F.Identity[3]=V.PackedFinal.get();
                if(Out->Bytes()+V.Coverage.size()*sizeof(VisualCoverageBox)+V.Neighbors.size()*sizeof(decltype(F.Neighbors)::value_type)>RegionalVisualReads::MaximumBytes)return false;
                F.Coverage=V.Coverage;F.Neighbors.reserve(V.Neighbors.size());for(const auto&N:V.Neighbors)F.Neighbors.emplace_back(N.Face,N.Key,N.Generation);
                if(V.Draw)Draw(F,*V.Draw);return Add(std::move(F));};
            if(!Live){for(const auto&V:I.Volumes)if(!Volume(V))return {};}
            else{
                for(const auto&K:ExteriorVolumes->Leaves){ExteriorVolumePin V;V.Key=K;
                    if(!ExteriorVolumePotential(Target,V,Out->Grid,ExteriorVolumes->Domains))continue;
                    const auto At=Tiles.find(K);if(At==Tiles.end())return {};const auto&T=At->second;
                    V.Generation=T.Generation;V.Base=T.Base;V.Final=T.Mesh;V.PackedBase=T.PackedBase;V.PackedFinal=T.PackedMesh;
                    const auto Extra=2*(T.Coverage.size()*sizeof(VisualCoverageBox)+T.PreparedNeighbors.size()*
                        std::max(sizeof(NeighborIdentity),sizeof(decltype(RegionalVisualReadFact::Neighbors)::value_type)));
                    if(Out->Bytes()>RegionalVisualReads::MaximumBytes||Extra>RegionalVisualReads::MaximumBytes-Out->Bytes())return {};
                    V.Coverage=T.Coverage;V.Neighbors=T.PreparedNeighbors;
                    const auto Before=std::ranges::find_if(I.Volumes,[&](const auto&P){return !P.Physical&&P.Key==K;});
                    V.CanonicalBaseTopology=Before!=I.Volumes.end()&&Before->CanonicalBaseTopology;
                    // Retirement may release the Tile's derivative while the
                    // immutable captured content still has its admitted draw.
                    if(Before!=I.Volumes.end()&&(T.Mesh!=Before->Final||T.PackedMesh!=Before->PackedFinal)&&
                        T.DerivedRetired&&Published.contains(K)&&T.PublishedContent.Epoch==Epoch&&T.PublishedContent.Generation==T.Generation&&
                        T.PublishedCoverage==T.Coverage&&T.PublishedNeighbors==T.PreparedNeighbors&&Render){
                        const auto D=Render->VisualTiles.find(K);if(D!=Render->VisualTiles.end()&&D->second.Resource.Mesh==T.PublishedVisualMesh){
                            V.Final=Before->Final;V.PackedFinal=Before->PackedFinal;}}
                    if(Before!=I.Volumes.end()&&Before->Draw&&Render){const auto AtDraw=Render->VisualTiles.find(K);if(AtDraw!=Render->VisualTiles.end())V.Draw=AtDraw->second;}
                    if(!Volume(V))return {};auto&F=Out->Facts.back();
                    F.Flags=unsigned(T.State)|(unsigned(T.MustRefine)<<8)|(unsigned(T.CutCurrent)<<9)|
                        (unsigned(!ExteriorVolumeCuts.contains(K))<<10)|
                        (unsigned(!T.PhysicalCovered&&!ExteriorVolumeNeighborsCurrent(K,T.PreparedNeighbors))<<11)|
                        (unsigned(V.CanonicalBaseTopology)<<12)|
                        (unsigned(V.CanonicalBaseTopology&&(K.Level||ExteriorHasOverrides(*Source,{K.X,K.Z,0})))<<13);
                }
                if(Fine)for(const auto&[K,C]:Fine->Chunks){const VisualTileKey V{K.X,K.Y,K.Z,0};
                    if(!ExteriorHeightPotential(Target,V,Out->Grid.GetSpacing()))continue;
                    ExteriorVolumePin P;P.Key=V;P.Physical=true;P.Draw=C;
                    const auto Old=std::ranges::find_if(I.Volumes,[&](const auto&X){return X.Physical&&X.Key==V;});
                    if(Old!=I.Volumes.end()&&Old->Base)P.Base=C.Source.lock();
                    P.CanonicalBaseTopology=Old!=I.Volumes.end()&&Old->CanonicalBaseTopology;
                    if(!Volume(P))return {};
                    Out->Facts.back().Flags|=unsigned(P.CanonicalBaseTopology&&ExteriorHasOverrides(*Source,{V.X,V.Z,0}))<<13;
                }
            }
            const auto Anchor=[&](RegionalVisualReadKind Kind,VisualTileKey K){if(!ExteriorHeightCoreContact(H,{K.X,K.Z,0}))return true;
                RegionalVisualReadFact F;F.Kind=Kind;F.Key=K;return Add(std::move(F));};
            // These absence witnesses include ALL desired L0s, not just ready
            // numeric/potential rows, plus both retained Raw and Fine support.
            for(const auto&K:ExteriorVolumes->Leaves)if(!K.Level&&!Anchor(RegionalVisualReadKind::VolumeAnchor,K))return {};
            for(const auto&[S,Kind]:std::array{std::pair{Raw,RegionalVisualReadKind::RawAnchor},std::pair{Fine,RegionalVisualReadKind::FineAnchor}})
                if(S)for(const auto&[K,C]:S->Chunks)if(!Anchor(Kind,{K.X,K.Y,K.Z,0}))return {};
            for(const auto&V:OverrideIdentities)if(std::ranges::any_of(Out->Facts,[&](const auto&F){return
                (F.Kind==RegionalVisualReadKind::Height||F.Kind==RegionalVisualReadKind::Volume||F.Kind==RegionalVisualReadKind::Physical)&&VisualReadsOverride(F.Key,V.Key);}))Out->Overrides.push_back(V);
            return Out->Bounded()?Out:std::shared_ptr<const RegionalVisualReads>{};
        }
        void PrepareRegionalReadShadow(Work&Job)noexcept{
            try{
                if(!FitsSourceVisualPayload(Charge().Bytes(),Job.Budget+2*RegionalVisualReads::MaximumBytes,PayloadBudget())){
                    trace::Event("SourceRegionalReadInventoryDenied",Job.Generation,1);return;}
                Job.RegionalReads=CaptureRegionalReadInventory(Job.ExteriorCapture,false);
                trace::Event(Job.RegionalReads?"SourceRegionalReadInventory":"SourceRegionalReadInventoryDenied",Job.Generation,Job.RegionalReads?0:2,
                    Job.Key.X,Job.Key.Y,Job.Key.Z,Job.RegionalReads?Job.RegionalReads->Bytes():0);
            }catch(const std::bad_alloc&){Job.RegionalReads.reset();trace::Event("SourceRegionalReadInventoryDenied",Job.Generation,3);}
             catch(...){Job.RegionalReads.reset();trace::Event("SourceRegionalReadInventoryDenied",Job.Generation,4);}
        }
        void CompareRegionalReadShadow(const Work&Job,bool Original)const noexcept{
            if(!Job.RegionalReads)return;
            trace::Scope CompareTrace("SourceRegionalReadShadowCompare",Job.Generation,Original?1:0,Job.Key.X,Job.Key.Y,Job.Key.Z);
            try{const auto Now=CaptureRegionalReadInventory(Job.ExteriorCapture,true);
                const auto Difference=Now?CompareRegionalVisualReads(*Job.RegionalReads,*Now):RegionalVisualReadDifference::Unavailable;
                const bool Shadow=Difference==RegionalVisualReadDifference::None;
                trace::Event("SourceRegionalReadCompared",Job.Generation,unsigned(Difference),Job.Key.X,Job.Key.Y,Job.Key.Z,unsigned(Original)|(unsigned(Shadow)<<1));
                if(Now&&Original!=Shadow)trace::Event("SourceRegionalReadMismatch",Job.Generation,unsigned(Difference),Job.Key.X,Job.Key.Y,Job.Key.Z,unsigned(Original)|(unsigned(Shadow)<<1));
            }catch(...){trace::Event("SourceRegionalReadInventoryDenied",Job.Generation,5);}
        }
        struct ExteriorInputDiagnostic{
            unsigned Reason{},Flags{};std::optional<VisualTileKey>Key;std::uint64_t ExpectedGeneration{},ActualGeneration{};
        };
        bool ExteriorInputsCurrent(const ExteriorInputs&I,ExteriorQuery*Query=nullptr,ExteriorInputDiagnostic*Diagnostic=nullptr)const{
            // Only the exact currently installed Plan's immutable input owner
            // can use this distinct role. A Job, prior/published Plan or other
            // capture with the same tile address must run the full predicate.
            // The borrowed query is destroyed before any owner mutation.
            if(Query&&!Diagnostic&&I.Target){const auto At=Tiles.find(*I.Target);
                if(At!=Tiles.end()&&At->second.ExteriorPrepared&&At->second.ExteriorPrepared->Local.get()==&I)
                    return Query->Check(*I.Target,ExteriorQueryFact::PreparedInputs,[&]{return EvaluateExteriorInputsCurrent(I,Query);});
            }
            return EvaluateExteriorInputsCurrent(I,Query,Diagnostic);
        }
        bool EvaluateExteriorInputsCurrent(const ExteriorInputs&I,ExteriorQuery*Query=nullptr,ExteriorInputDiagnostic*Diagnostic=nullptr)const{
            trace::Scope ValidationTrace("SourceExteriorInputsCurrent",I.Heights.size(),I.Volumes.size());
            const bool Detailed=trace::Recording()&&((InputValidationSamples++&63u)==0);
            std::optional<trace::Scope>Phase;
            if(Detailed)Phase.emplace("SourceInputIdentity");
            const auto Fail=[&](unsigned Reason,std::optional<VisualTileKey>Key={},std::uint64_t Expected=0,unsigned Flags=0){
                if(Diagnostic){Diagnostic->Reason=Reason;Diagnostic->Key=Key;Diagnostic->ExpectedGeneration=Expected;Diagnostic->Flags=Flags;
                    if(Key){const auto At=Tiles.find(*Key);if(At!=Tiles.end()){const auto&T=At->second;Diagnostic->ActualGeneration=T.Generation;
                        Diagnostic->Flags|=unsigned(T.State)|(unsigned(T.MustRefine)<<4)|(unsigned(T.CutCurrent)<<5);}}}
                return false;
            };
            if(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||
                I.Epoch!=Epoch||I.PolicyRevision!=PolicyRevision||I.CanonicalBinding!=Source->GetBinding()||I.VisualBinding!=Source->GetExteriorHeightBinding()||
                !Source->GetExteriorHeight()||I.Definition!=*Source->GetExteriorHeight()||I.Grid!=Source->GetDefinition().Grid)return Fail(10);
            if(!I.Target&&(!SameExteriorDomains(I.Domains,ExteriorVolumes->Domains)||I.Heights.size()!=ExteriorKeys.size()||
                I.Volumes.size()!=ExteriorVolumes->Leaves.size()+(Runtime.CapturePhysicalRender()?Runtime.CapturePhysicalRender()->Chunks.size():0)))return Fail(11);
            const bool SharedRows=I.HeightRowsBound&&HeightMetadataCurrent(I.HeightMetadata,Query);
            if(I.RegionalHeightReads&&!SharedRows&&!HeightMetadataCurrent(I.HeightMetadata,Query))return Fail(12);
            Phase.reset();
            if(I.Target){
                if(Detailed)Phase.emplace("SourceInputNegativeHeight");
                if(I.HeightReadEnvelope&&!CanReadExteriorHeightsLocally(*I.Target,Query))return Fail(13,I.Target);
                // Negative dependencies matter too: a formerly absent peer or
                // empty volume address may introduce a new boundary/master.
                // Positive generation checks below alone cannot fence that.
                if(!I.RegionalHeightReads&&!(I.HeightReadClosureBound&&SharedRows)){
                    const auto HeightCurrent=[&](VisualTileKey K){
                        if(ExteriorHeightRead(I,*I.Target,K)&&std::ranges::none_of(I.Heights,[&](const auto&H){return H.Key==K&&H.Payload;}))return Fail(14,K);
                        return true;
                    };
                    std::optional<bool>Indexed;
                    if(Query&&I.HeightReadEnvelope){
                        Query->CaptureHeightContacts(ExteriorKeys,[&](auto X,auto Z,auto L){return ExteriorRenderKey({X,Z,L},I.Definition,I.Grid);});
                        Indexed=Query->AllHeightReadCandidates(I.Definition,I.Grid,{I.Target->X,I.Target->Z,I.Target->Level},
                            I.Target->Minimum(I.Grid.GetSpacing()).y,HeightCurrent);
                    }
                    if(Indexed){if(!*Indexed)return false;}
                    else for(const auto&K:ExteriorKeys)if(!HeightCurrent(K))return false;
                }
                Phase.reset();if(Detailed)Phase.emplace("SourceInputNegativeVolume");
                const auto VolumeCurrent=[&](const VisualTileKey&K){ExteriorVolumePin V;V.Key=K;
                    if(ExteriorVolumePotential(*I.Target,V,I.Grid,ExteriorVolumes->Domains,Query)&&
                        std::ranges::none_of(I.Volumes,[&](const auto&H){return !H.Physical&&H.Key==K;}))return Fail(15,K);
                    return true;};
                std::optional<bool>Indexed;
                if(Query){const auto A=I.Target->Minimum(I.Grid.GetSpacing());const auto Width=I.Target->Span()*I.Grid.GetSpacing();
                    const auto RoundPadding=128*std::numeric_limits<float>::epsilon()*(1+glm::length(glm::abs(A))+Width);
                    Indexed=Query->AllVolumeCandidates(ExteriorVolumes->Leaves,ExteriorVolumes->Domains,
                        {A.x,A.z},{A.x+Width,A.z+Width},I.Grid.GetSpacing(),RoundPadding,VolumeCurrent);}
                if(Indexed){if(!*Indexed)return false;}
                else for(const auto&K:ExteriorVolumes->Leaves)if(!VolumeCurrent(K))return false;
                Phase.reset();if(Detailed)Phase.emplace("SourceInputNegativePhysical");
                if(const auto Fine=Runtime.CapturePhysicalRender())for(const auto&[K,C]:Fine->Chunks){const VisualTileKey V{K.X,K.Y,K.Z,0};
                    if(ExteriorHeightPotential(*I.Target,V,I.Grid.GetSpacing())&&
                        std::ranges::none_of(I.Volumes,[&](const auto&H){return H.Physical&&H.Key==V;}))return Fail(16,V);}
            }
            Phase.reset();if(Detailed)Phase.emplace("SourceInputPositiveHeight");
            for(const auto&H:I.Heights){
                if(!SharedRows&&SourceExteriorHeightRowRequiresMembership(H,I.HeightRowsBound,I.HeightReadEnvelope,bool(I.Target),
                    [&](auto K){return ExteriorHeightRead(I,*I.Target,K);})&&
                    (H.YOrigin!=H.Key.Minimum(I.Grid.GetSpacing()).y||!ExteriorKeys.contains(H.Key)))return Fail(17,H.Key,H.Generation);
                if(I.RegionalHeightReads&&!H.Payload)continue;
                if(I.HeightReadEnvelope&&!H.Payload){
                    // The complete current key/chart proof and ORIGINAL
                    // negative-read closure above already fence every null row.
                    // Unknown/changed layouts execute the original predicate.
                    if(!I.Target||(!SharedRows&&ExteriorHeightRead(I,*I.Target,H.Key)))return Fail(18,H.Key,H.Generation);continue;}
                const auto At=Tiles.find(H.Key);
                if(At==Tiles.end()||At->second.State!=Status::Ready||At->second.MustRefine||At->second.Generation!=H.Generation||At->second.Height!=H.Payload)
                    return Fail(19,H.Key,H.Generation,Diagnostic&&At!=Tiles.end()?unsigned(At->second.Height==H.Payload)<<8:0);}
            Phase.reset();if(Detailed)Phase.emplace("SourceInputPositiveVolume");
            const auto Fine=Runtime.CapturePhysicalRender();const auto Current=Runtime.CaptureRender();
            for(const auto&V:I.Volumes){
                if(V.CanonicalBaseTopology&&(V.Key.Level||ExteriorHasOverrides(*Source,{V.Key.X,V.Key.Z,0}))){
                    trace::Event("SourceExteriorBaseOverrideInvalidated",0,V.Generation,V.Key.X,V.Key.Y,V.Key.Z);return Fail(20,V.Key,V.Generation);}
                if(V.Physical){if(!Fine)return Fail(21,V.Key,V.Generation);const auto At=Fine->Chunks.find({V.Key.X,V.Key.Y,V.Key.Z});
                    if(At==Fine->Chunks.end()||!V.Draw||!SameExteriorDraw(*V.Draw,At->second)||(V.Base&&At->second.Source.lock()!=V.Base))return Fail(22,V.Key,V.Generation);continue;}
                const auto At=Tiles.find(V.Key);if(!ExteriorVolumeCuts.contains(V.Key)||At==Tiles.end())return Fail(23,V.Key,V.Generation);const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.CutCurrent||T.Generation!=V.Generation||T.Coverage!=V.Coverage||T.PreparedNeighbors!=V.Neighbors||
                    T.Base!=V.Base||T.PackedBase!=V.PackedBase)return Fail(24,V.Key,V.Generation,Diagnostic?
                        (unsigned(T.Coverage==V.Coverage)<<8)|(unsigned(T.PreparedNeighbors==V.Neighbors)<<9)|(unsigned(T.Base==V.Base)<<10)|(unsigned(T.PackedBase==V.PackedBase)<<11):0);
                if(I.Target&&!T.PhysicalCovered&&!ExteriorVolumeNeighborsCurrent(V.Key,V.Neighbors,Query))return Fail(25,V.Key,V.Generation);
                if(T.Mesh==V.Final&&T.PackedMesh==V.PackedFinal){if(V.Draw){if(!Current)return Fail(26,V.Key,V.Generation);const auto Draw=Current->VisualTiles.find(V.Key);
                        if(Draw==Current->VisualTiles.end()||!SameExteriorDraw(*V.Draw,Draw->second))return Fail(27,V.Key,V.Generation);}continue;}
                // Retirement of the CPU derivative does not change its actual
                // admitted geometry. Never depend on a later height material
                // output or generic presentation counter as a geometry fence.
                if(!T.DerivedRetired||!Published.contains(V.Key)||T.PublishedContent.Epoch!=Epoch||T.PublishedContent.Generation!=V.Generation||
                    T.PublishedCoverage!=V.Coverage||T.PublishedNeighbors!=V.Neighbors||!Current)return Fail(28,V.Key,V.Generation);
                const auto Draw=Current->VisualTiles.find(V.Key);if(Draw==Current->VisualTiles.end()||Draw->second.Resource.Mesh!=T.PublishedVisualMesh)return Fail(29,V.Key,V.Generation);
            }
            Phase.reset();if(Detailed)Phase.emplace("SourceInputOverride");
            std::size_t Override{};
            for(const auto&V:OverrideIdentities)if(std::ranges::any_of(I.Heights,[&](const auto&H){return H.Payload&&VisualReadsOverride(H.Key,V.Key);})||
                std::ranges::any_of(I.Volumes,[&](const auto&H){return VisualReadsOverride(H.Key,V.Key);})){if(Override==I.Overrides.size()||I.Overrides[Override++]!=V)return Fail(30);}
            return Override==I.Overrides.size()?true:Fail(31);
        }
        bool PublishedExteriorInputsCurrent(const ExteriorInputs&I)const{
            if(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||I.Epoch!=Epoch||I.PolicyRevision!=PolicyRevision||
                I.CanonicalBinding!=Source->GetBinding()||I.VisualBinding!=Source->GetExteriorHeightBinding()||!Source->GetExteriorHeight()||I.Definition!=*Source->GetExteriorHeight())return false;
            const auto Fine=Runtime.CapturePhysicalRender(),Current=Runtime.CaptureRender();
            for(const auto&V:I.Volumes){
                if(V.CanonicalBaseTopology&&(V.Key.Level||ExteriorHasOverrides(*Source,{V.Key.X,V.Key.Z,0}))){
                    trace::Event("SourceExteriorBaseOverrideInvalidated",1,V.Generation,V.Key.X,V.Key.Y,V.Key.Z);return false;}
                if(V.Physical){if(!Fine||!V.Draw)return false;const auto At=Fine->Chunks.find({V.Key.X,V.Key.Y,V.Key.Z});
                    if(At==Fine->Chunks.end()||!SameExteriorDraw(*V.Draw,At->second))return false;continue;}
                const bool Drawn=(V.Final&&!V.Final->Indices.empty())||bool(V.PackedFinal)||(V.Draw&&V.Draw->Resource.GetIndexCount());
                if(!Drawn)continue;
                const auto Identity=ExteriorVolumeDraws.find(V.Key);if(Identity==ExteriorVolumeDraws.end()||!Current)return false;
                const auto At=Current->VisualTiles.find(V.Key);if(At==Current->VisualTiles.end())return false;const auto&R=At->second.Resource;
                if(Identity->second!=std::tuple{R.Mesh,R.TopologyRevision,R.VertexRevision})return false;
            }
            std::size_t At{};
            for(const auto&V:OverrideIdentities)if(std::ranges::any_of(I.Heights,[&](const auto&H){return VisualReadsOverride(H.Key,V.Key);})||
                std::ranges::any_of(I.Volumes,[&](const auto&H){return VisualReadsOverride(H.Key,V.Key);})){if(At==I.Overrides.size()||I.Overrides[At++]!=V)return false;}
            return At==I.Overrides.size();
        }
        bool RetainedExteriorPlanCurrent(VisualTileKey Key,const std::shared_ptr<const ExteriorPreparedPlan>&P)const{
            if(!P||!P->Plan||!P->Local||!Published.contains(Key))return false;
            const auto At=Tiles.find(Key);if(At==Tiles.end())return false;const auto&T=At->second;
            if(T.ExteriorPublished!=P||T.ExteriorPublishedVersion!=P->Version||!ExteriorQuality(Key,T,true)||
                P->Local->Grid!=Source->GetDefinition().Grid||!PublishedExteriorInputsCurrent(*P->Local))return false;
            const auto Current=Runtime.CaptureRender();if(!Current)return false;
            const auto Draw=Current->VisualTiles.find(Key);
            return Draw!=Current->VisualTiles.end()&&Draw->second.Resource.Mesh==T.PublishedVisualMesh;
        }
        bool RetainedFrontierProofRolesCurrent(const Work&Job,const VisualPublicationCover&Cover,ExteriorQuery*Query=nullptr)const{
            trace::Scope RoleTrace("SourceExteriorRetainedRoleDecision",Job.Generation,Job.ExteriorPrior?Job.ExteriorPrior->Version:0,
                Job.Key.X,Job.Key.Y,Job.Key.Z,Query?1:0);
            return CheckSourceVisualFrontierProofRoles(Job.Key,Cover,Job.ExteriorPeerKeys,Job.ExteriorPeers,
                [&](auto K,bool){return FrontierHeightPlan(K,Cover);},
                [&](auto K,bool Retained,const auto&P){
                    // The exact role/pointer check precedes this role-specific
                    // memo. The facts describe the same immutable Main input.
                    return Retained?(Query?FrontierHeightRetained(K,Query):RetainedExteriorPlanCurrent(K,P)):
                        ExteriorPlanCurrent(K,Query);
                });
        }
        bool RetainedProofRolesCurrent(const Work&Job,ExteriorQuery*Query=nullptr)const{
            if(Job.ExteriorProofCurrentPeers){
                if(RegionalSelectionMode!=2||Job.ExteriorProofRoot||Job.ExteriorProofFrontier||
                    !ExteriorPlanCurrent(Job.Key,Query)||Tiles.at(Job.Key).ExteriorPrepared!=Job.ExteriorPrior)return false;
                // Match negative membership as well as every positive pin.
                // A newly inserted touching key cannot borrow an old proof.
                return CheckSourceVisualCurrentPeerCohort(Job.Key,ExteriorKeys,Job.ExteriorPeerKeys,Job.ExteriorPeers,
                    [&](auto K,const auto&P){return ExteriorPlanCurrent(K,Query)&&Tiles.at(K).ExteriorPrepared==P;});
            }
            if(Job.ExteriorProofFrontier){
                VisualPublicationCover Cover;if(!ExteriorFrontierSupport(*Job.ExteriorProofFrontier,Cover,nullptr,nullptr,Query))return false;
                // Collection/installation never receives a borrowed dispatch
                // query or Cover: its complete support and roles are fresh.
                // The optional query is this synchronous collector's own memo.
                return RetainedFrontierProofRolesCurrent(Job,Cover,Query);
            }
            if(!Job.ExteriorProofRoot||!ExteriorPlan||
                std::ranges::find(ExteriorPlan->Roots,*Job.ExteriorProofRoot)==ExteriorPlan->Roots.end()||
                !HasExteriorHeightRootCover(*Job.ExteriorProofRoot,ExteriorPlan->Leaves)||
                RetainExteriorRootDraw(*Job.ExteriorProofRoot,Job.Key))return false;
            std::size_t N{};
            for(const auto&K:Published)if(K.Kind==VisualTileKind::ExteriorHeight&&
                ExteriorTouches(Job.Key,K)&&RetainExteriorRootDraw(*Job.ExteriorProofRoot,K)){
                if(N>=Job.ExteriorPeerKeys.size()||N>=Job.ExteriorPeers.size()||Job.ExteriorPeerKeys[N]!=K||
                    !RetainedExteriorPlanCurrent(K,Job.ExteriorPeers[N]))return false;++N;
            }
            return N==Job.ExteriorPeerKeys.size()&&N==Job.ExteriorPeers.size();
        }
        bool CanRefreshExteriorPeerCertificates(VisualTileKey Key,ExteriorQuery*Query=nullptr)const{
            if(RegionalSelectionMode!=2||!ExteriorPlanCurrent(Key,Query))return false;
            const auto&P=*Tiles.at(Key).ExteriorPrepared;bool Missing{};
            for(const auto&K:ExteriorKeys)if(K!=Key&&ExteriorTouches(Key,K)){
                if(!ExteriorPlanCurrent(K,Query))return false;
                const auto&Other=*Tiles.at(K).ExteriorPrepared;
                if(FrontierPairDenied(Key,P,K,Other))return false; // original full Plan repair remains mandatory
                Missing|=std::ranges::find(P.Compatible,std::pair{K,Other.Version})==P.Compatible.end()&&
                    std::ranges::find(Other.Compatible,std::pair{Key,P.Version})==Other.Compatible.end();
            }
            return Missing;
        }
        bool PrepareExteriorRetainedProof(VisualTileKey Key,ExteriorHeightKey Root,std::optional<VisualTileKey>Frontier={},
            std::optional<ExteriorQuery>*Decision=nullptr,bool CurrentPeers=false)try{
            // Own no new query frame. Every denial/exception drops the caller's
            // borrowed decision; the success path explicitly drops it before
            // Active/queue mutation below.
            struct DropDecision{std::optional<ExteriorQuery>*Value;~DropDecision(){if(Value)Value->reset();}}Drop{Decision};
            auto*Query=Decision&&*Decision?&**Decision:nullptr;
            if(Active||Pending||PhysicalExclusion||!Policy||Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes||
                !Durable->IsInitialized()||Clock::now()<RetainedProofRetryAfter)return false;
            const auto At=Tiles.find(Key);if(At==Tiles.end()||!ExteriorPlanCurrent(Key,Query)||!At->second.ExteriorPrepared->Local)return false;
            if(CurrentPeers&&(Frontier||!CanRefreshExteriorPeerCertificates(Key,Query)))return false;
            // No owner mutation occurs until Active below. Lend this exact
            // accounting snapshot to support and peer-vector construction.
            const bool Scoped=Frontier.has_value()||CurrentPeers;
            const auto OwnedBytes=Scoped?Charge().Bytes():0;
            const auto Setup=Scoped?GetSourceVisualProofDecisionBytes(0,0,
                sizeof(Work)+64+sizeof(VisualPublicationCover),Query?sizeof(ExteriorQuery):0):0;
            if(Scoped&&!FitsSourceVisualPayload(OwnedBytes,Setup,PayloadBudget()))return false;
            const auto CapturedBytes=OwnedBytes+Setup;
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Epoch=Epoch;Job->Generation=At->second.Generation;
            Job->ExteriorStage=ExteriorWorkStage::RetainedProof;Job->ExteriorPrior=At->second.ExteriorPrepared;
            Job->ExteriorProofCurrentPeers=CurrentPeers;
            if(Frontier)Job->ExteriorProofFrontier=Frontier;else if(!CurrentPeers)Job->ExteriorProofRoot=Root;
            Job->ExteriorCapture=Job->ExteriorPrior->Local;Job->Deadline=Clock::now()+Lifetime;
            Job->Budget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());
            trace::Scope DecisionTrace("SourceExteriorRetainedProofDecision",Job->Generation,Job->ExteriorPrior->Version,
                Key.X,Key.Y,Key.Z,Frontier?1:0);
            {
                VisualPublicationCover Cover;
                if(Frontier&&!ExteriorFrontierSupport(*Frontier,Cover,nullptr,&CapturedBytes,Query))return false;
                const auto&Peers=CurrentPeers?ExteriorKeys:Frontier?Cover.Wanted:Published;
                const auto Needed=[&](auto K){return K!=Key&&K.Kind==VisualTileKind::ExteriorHeight&&ExteriorTouches(Key,K)&&
                    (Scoped||RetainExteriorRootDraw(Root,K));};
                const auto Count=Scoped?std::ranges::count_if(Peers,Needed):0;
                if(Scoped&&(!Count||std::size_t(Count)>Capacity().Leaves))return false;
                // The one local Cover, existing borrowed query, local Work and
                // peer-vector construction coexist before Active accounting.
                // All Plan/source pins already belong to the current graph.
                const auto Roles=Cover.Wanted.size()+Cover.Retained.size()+Cover.Blocked.size();
                if(Scoped){
                    const auto Metadata=GetSourceVisualProofDecisionBytes(Roles,std::size_t(Count),
                        sizeof(Work)+64+sizeof(VisualPublicationCover),Query?sizeof(ExteriorQuery):0);
                    if(!FitsSourceVisualPayload(OwnedBytes,Metadata,PayloadBudget()))return false;
                    Job->ExteriorPeerKeys.reserve(std::size_t(Count));Job->ExteriorPeers.reserve(std::size_t(Count));
                }
                for(const auto&K:Peers)if(Needed(K)){
                    const auto&P=CurrentPeers?Tiles.at(K).ExteriorPrepared:Frontier?FrontierHeightPlan(K,Cover):Tiles.at(K).ExteriorPublished;
                    if(CurrentPeers){if(!ExteriorPlanCurrent(K,Query))return false;}
                    else if(Frontier){
                        if(Cover.Retained.contains(K)?!FrontierHeightRetained(K,Query):!ExteriorPlanCurrent(K,Query))return false;
                    }else if(!RetainedExteriorPlanCurrent(K,P))return false;
                    Job->ExteriorPeerKeys.push_back(K);Job->ExteriorPeers.push_back(P);
                }
                if(Job->ExteriorPeers.empty()||Job->ExteriorPeers.size()>Capacity().Leaves)return false;
                if(Frontier){
                    // No yield or source/render/owner mutation separates this
                    // peer capture and its role check. Do not rebuild support.
                    if(!RetainedFrontierProofRolesCurrent(*Job,Cover,Query))return false;
                }else if(!RetainedProofRolesCurrent(*Job))return false;
            } // Destroy Cover BEFORE Active/queue mutation and fresh accounting.
            if(Decision)Decision->reset();Query=nullptr;
            trace::Event("SourceExteriorRetainedDecisionReleased",Job->Generation,Job->ExteriorPrior->Version,
                Key.X,Key.Y,Key.Z,!Query&&(!Decision||!Decision->has_value())?1:0);
            Active=Job;
            try{if(!FitsSourceVisualPayload(Charge().Bytes(),Job->Budget,PayloadBudget())){Active.reset();Counters.CapacityLimited=true;RetainedProofRetryAfter=Clock::now()+std::chrono::seconds(1);return false;}}
            catch(...){Active.reset();throw;}
            const bool Queued=SubmitSourceVisualWork(Runtime,[Job]{
                struct Finish{Work&Job;~Finish(){Job.Finish();}}Finished{*Job};
                try{
                    trace::Scope ProofTrace("SourceExteriorRetainedProof",Job->Generation,Job->ExteriorPrior->Version,Job->Key.X,Job->Key.Y,Job->Key.Z,Job->ExteriorPeers.size());
                    const auto&Prior=*Job->ExteriorPrior;const auto*Target=ExteriorTarget(*Prior.Local,Job->Key);if(!Target||!Target->Payload)return;
                    const auto CompatibleCount=Job->ExteriorProofCurrentPeers?Job->ExteriorPeers.size():Prior.Compatible.size();
                    const auto Metadata=sizeof(ExteriorPreparedPlan)+128+CompatibleCount*sizeof(decltype(Prior.Compatible)::value_type)+
                        Job->ExteriorPeers.size()*sizeof(ExteriorRetainedProof);
                    if(!FitsSourceVisualPayload(Metadata,65536,Job->Budget))return;
                    auto P=std::make_shared<ExteriorPreparedPlan>();P->Version=Prior.Version;P->Plan=Prior.Plan;P->Local=Prior.Local;
                    if(Job->ExteriorProofCurrentPeers)P->Compatible.reserve(CompatibleCount);else P->Compatible=Prior.Compatible;
                    P->RetainedProofs.reserve(Job->ExteriorPeers.size());
                    const auto Input=ExteriorBuildInput(*Prior.Local,*Target);
                    for(std::size_t N=0;N<Job->ExteriorPeers.size();++N){const auto&Peer=*Job->ExteriorPeers[N];const auto K=Job->ExteriorPeerKeys[N];
                        if(Job->Stop.stop_requested())return;
                        const auto*Other=ExteriorTarget(*Peer.Local,K);if(!Other||!Other->Payload)return;
                        const auto OtherInput=ExteriorBuildInput(*Peer.Local,*Other);
                        auto Compatible=AreExteriorHeightCoverPlansCompatible(Input,*Prior.Plan,OtherInput,*Peer.Plan,1048576,Job->Stop.get_token());
                        if(Job->Stop.stop_requested())return;
                        // A bounded rejection/error suppresses this exact pair
                        // only. It neither refines nor faults the current Plan.
                        const bool Allowed=Compatible&&*Compatible;
                        if(Job->ExteriorProofCurrentPeers&&Allowed)P->Compatible.emplace_back(K,Peer.Version);
                        if(!Compatible)trace::Event("SourceExteriorRetainedPairFailure",Prior.Version,Peer.Version,K.X,K.Y,K.Z,std::uint64_t(Compatible.error()));
                        P->RetainedProofs.push_back({K,Peer.Version,Allowed,bool(Compatible)});
                        trace::Event("SourceExteriorRetainedPair",Prior.Version,Peer.Version,K.X,K.Y,K.Z,Allowed?1:0);
                    }
                    Job->ExteriorPlanned=std::move(P);Job->Success=true;
                }catch(const std::bad_alloc&){}catch(...){}
            },[Job]()noexcept{Job->Stop.request_stop();Job->Finish();});
            if(Queued)trace::Event("SourceExteriorRetainedProofQueued",Job->Generation,Job->ExteriorPrior->Version,
                Key.X,Key.Y,Key.Z,Frontier?1:0);
            if(Queued&&CurrentPeers)trace::Event("SourceExteriorCurrentPeerProofQueued",Job->Generation,Job->ExteriorPrior->Version,
                Key.X,Key.Y,Key.Z,Job->ExteriorPeers.size());
            return true;
        }catch(const std::bad_alloc&){
            RetainedProofRetryAfter=Clock::now()+std::chrono::seconds(1);return false;
        }
        bool PublishedExteriorPhysicalCompatible(VisualTileKey Key,ChunkKey Chunk,const RenderChunk&Raw,const RenderState&RawState)const{
            const auto At=Tiles.find(Key);if(At==Tiles.end()||!At->second.ExteriorPublished||!At->second.ExteriorPublished->Local)return false;
            const auto&Inputs=*At->second.ExteriorPublished->Local;
            const auto Pin=std::ranges::find_if(Inputs.Volumes,[&](const auto&V){return V.Physical&&V.Key==VisualTileKey{Chunk.X,Chunk.Y,Chunk.Z,0};});
            if(Pin==Inputs.Volumes.end()||!Pin->Draw)return false;
            const auto Fine=Runtime.CapturePhysicalRender();if(!Fine)return false;const auto Current=Fine->Chunks.find(Chunk);
            if(Current==Fine->Chunks.end()||!SameExteriorDraw(*Pin->Draw,Current->second))return false;
            if(SameExteriorDraw(Raw,Current->second))return true;
            // The ordinary physical renderer may select its accepted reduced
            // variant, whose canonical edge is unchanged. It must be the
            // immutable variant paired with THIS captured canonical resource,
            // not merely another retained object at the same address.
            const auto Variant=RawState.VisualVariants.find(Chunk);
            return Variant!=RawState.VisualVariants.end()&&SameExteriorDraw(Variant->second.Fine,Current->second)&&
                SameExteriorDraw(Variant->second.Reduced,Raw);
        }
        void TraceExteriorIntake(unsigned Reason,VisualTileKey Key={},std::uint64_t Generation=0,unsigned Flags=0,std::optional<VisualTileKey>Target={}){
#if defined(GARGANTUAN_WORK_TRACE)
            if(!trace::Recording())return;
            const ExteriorIntakeDiagnostic Next{Key,Generation,Flags,Reason,Target};
            if(LastExteriorIntakeDiagnostic==Next)return;
            LastExteriorIntakeDiagnostic=Next;
            if(Target)trace::Event("SourceExteriorIntakeTarget",Generation,Reason,Target->X,Target->Y,Target->Z,Target->Level);
            trace::Event(Reason?"SourceExteriorIntakeBlocked":"SourceExteriorIntakeReady",Generation,Reason,Key.X,Key.Y,Key.Z,
                (std::uint64_t(Key.Kind)<<24)|(std::uint64_t(Key.Level)<<16)|Flags);
#else
            (void)Reason;(void)Key;(void)Generation;(void)Flags;(void)Target;
#endif
        }
        std::shared_ptr<const ExteriorInputs>CaptureExteriorInputs(std::optional<VisualTileKey>Target={},const SourceVisualQueryDomains*Index=nullptr,bool Optional=false){
            trace::Scope CaptureTrace("SourceExteriorCaptureInputs",0,Target.has_value());
            const auto Note=[&](unsigned Reason,VisualTileKey Key={},std::uint64_t Generation=0,unsigned Flags=0){TraceExteriorIntake(Reason,Key,Generation,Flags,Target);};
            if(!ExteriorPlan||!ExteriorVolumeCurrent||!ExteriorVolumes||!ExteriorPlan->RequiredComplete||!ExteriorContainsView()||PhysicalExclusion){Note(1);return {};}
            if(Target&&!PhysicalCoverageCurrent()){Note(13);return {};}
            const auto Observer=ObserveExterior().Status;
            if(Observer!=ExteriorObserverStatus::Exterior){Note(2,{},0,unsigned(Observer));return {};}
            if(!Target&&ExteriorCapture&&ExteriorInputsCurrent(*ExteriorCapture)){Note(0);return ExteriorCapture;}
            if(!Target)ExteriorCapture.reset();
            const auto HeightCount=std::ranges::count_if(ExteriorPlan->Leaves,[](const auto&L){return !L.VolumeFallback;});
            if(HeightCount!=ExteriorKeys.size()){Note(3);return {};}
            const bool HeightEnvelope=Target&&CanReadExteriorHeightsLocally(*Target);
            const bool Regional=Target&&!HeightEnvelope;
            const bool ShareRows=SharedHeightMetadataEnabled&&bool(Target);
            const auto Fine=Runtime.CapturePhysicalRender();const auto Render=Runtime.CaptureRender();
            // Reuse the same exact domain-prefix accelerator for primary
            // captures too. It borrows only this synchronous, unmodified
            // geometry vector; every candidate still runs the original full-Y
            // predicate. The existing 64KiB metadata preflight covers it.
            std::optional<SourceVisualQueryDomains>LocalIndex;
            if(Target&&!Index){LocalIndex.emplace();LocalIndex->Capture(ExteriorVolumes->Domains);Index=&*LocalIndex;}
            const auto Metadata=65536+sizeof(ExteriorQuery)+SourceVisualQuery::MaximumVolumeIndexBytes+ExteriorKeys.size()*sizeof(ExteriorHeightPin)+
                ((Regional||ShareRows)?sizeof(std::vector<VisualTileKey>)+2*sizeof(void*)+ExteriorKeys.size()*sizeof(VisualTileKey):0)+
                (ExteriorVolumes->Leaves.size()+(Fine?Fine->Chunks.size():0))*(sizeof(ExteriorVolumePin)+1024*sizeof(VisualCoverageBox)+6*sizeof(NeighborIdentity));
            const auto CaptureRetained=Charge();
            if(!FitsSourceVisualPayload(CaptureRetained.Bytes(),Metadata,PayloadBudget())){if(!Optional)Counters.CapacityLimited=true;Note(4);return {};}
            auto I=std::make_shared<ExteriorInputs>();I->Definition=*Source->GetExteriorHeight();I->Grid=Source->GetDefinition().Grid;
            I->CanonicalBinding=Source->GetBinding();I->VisualBinding=Source->GetExteriorHeightBinding();I->Epoch=Epoch;I->PolicyRevision=PolicyRevision;
            I->Target=Target;I->HeightReadEnvelope=HeightEnvelope;
            I->RegionalHeightReads=Regional;
            if(I->RegionalHeightReads||ShareRows)I->HeightMetadata=CaptureHeightMetadata();
            I->Domains=ExteriorVolumes->Domains;I->Heights.reserve(ExteriorKeys.size());
            std::vector<VisualTileKey>Keys;Keys.reserve(ExteriorKeys.size()+ExteriorVolumes->Leaves.size()+(Fine?Fine->Chunks.size():0));
            for(const auto&K:ExteriorKeys){
                if(I->HeightReadEnvelope&&!ExteriorHeightRead(*I,*Target,K)){
                    I->Heights.push_back({K,0,K.Minimum(I->Grid.GetSpacing()).y,{}});continue;}
                const auto At=Tiles.find(K);if(At==Tiles.end()){Note(5,K);return {};}const auto&T=At->second;
                if(I->RegionalHeightReads&&K!=*Target&&(T.State!=Status::Ready||T.MustRefine||!T.Height||(!T.Base&&!T.PackedBase)||
                    ExteriorHasOverrides(*Source,{K.X,K.Z,K.Level}))){I->Heights.push_back({K,0,K.Minimum(I->Grid.GetSpacing()).y,{}});continue;}
                if(T.State!=Status::Ready||T.MustRefine||!T.Height||(!T.Base&&!T.PackedBase)){
                    if(HeightEnvelope)ArmNumericWait(Target,K,6);
                    Note(6,K,T.Generation,unsigned(T.State)|(unsigned(T.MustRefine)<<8)|(unsigned(!T.Height)<<9)|(unsigned(!T.Base&&!T.PackedBase)<<10));return {};}
                if(ExteriorHasOverrides(*Source,{K.X,K.Z,K.Level})){Note(12,K,T.Generation);return {};}
                I->Heights.push_back({K,T.Generation,K.Minimum(I->Grid.GetSpacing()).y,T.Height});Keys.push_back(K);}
            I->Volumes.reserve(ExteriorVolumes->Leaves.size()+(Fine?Fine->Chunks.size():0));
            for(const auto&K:ExteriorVolumes->Leaves){ExteriorVolumePin Potential;Potential.Key=K;
                // The index borrows this original domain allocation. This
                // synchronous Main capture does not mutate it after copying
                // the identical ordered values into the worker-owned I.
                if(Target&&!ExteriorVolumePotential(*Target,Potential,I->Grid,ExteriorVolumes->Domains,nullptr,Index))continue;
                const auto At=Tiles.find(K);if(At==Tiles.end()){Note(7,K);return {};}const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.CutCurrent){if(HeightEnvelope)ArmNumericWait(Target,K,8);Note(8,K,T.Generation,unsigned(T.State)|(unsigned(T.MustRefine)<<8)|(unsigned(!T.CutCurrent)<<9));return {};}
                // A localized collector requires the exact selected coarse
                // neighbors, including those outside the target's numerical
                // footprint. CutCurrent alone does not certify those inputs.
                // Reject an already-invalid capture before Plan/Build instead
                // of repeatedly preparing geometry the collector must discard.
                // The existing cut owner repairs it; no readiness is granted.
                if(Target&&!T.PhysicalCovered&&!ExteriorVolumeNeighborsCurrent(K,T.PreparedNeighbors)){
                    trace::Event("SourceExteriorCaptureNeighborWait",T.Generation,0,K.X,K.Y,K.Z,K.Level);
                    Note(15,K,T.Generation);return {};}
                const auto O=K.Minimum(I->Grid.GetSpacing());ExteriorVolumePin V;
                V.Key=K;V.Generation=T.Generation;V.Origin={O.x,O.y,O.z};V.Bounds=T.ExteriorBounds;
                V.Base=T.Base;V.Final=T.Mesh;V.PackedBase=T.PackedBase;V.PackedFinal=T.PackedMesh;V.Coverage=T.Coverage;V.Neighbors=T.PreparedNeighbors;
                V.CanonicalBaseTopology=!K.Level&&(V.Base||V.PackedBase)&&!ExteriorHasOverrides(*Source,{K.X,K.Z,0});
                if(T.HasDraw&&!V.Final&&!V.PackedFinal){if(!Render){Note(9,K,T.Generation);return {};}const auto Draw=Render->VisualTiles.find(K);
                    if(Draw==Render->VisualTiles.end()||Draw->second.Resource.Mesh!=T.PublishedVisualMesh){Note(10,K,T.Generation);return {};}V.Draw=Draw->second;}
                I->Volumes.push_back(std::move(V));Keys.push_back(K);
            }
            if(Fine)for(const auto&[K,C]:Fine->Chunks){ExteriorVolumePin V;V.Key={K.X,K.Y,K.Z,0};V.Physical=true;
                if(Target&&!ExteriorHeightPotential(*Target,V.Key,I->Grid.GetSpacing()))continue;
                const auto O=V.Key.Minimum(I->Grid.GetSpacing());V.Origin={O.x,O.y,O.z};V.Bounds=C.Resource.Bounds;V.Draw=C;
                V.CanonicalBaseTopology=!ExteriorHasOverrides(*Source,{K.X,K.Z,0});
                // Source is intentionally weak. Worker reacquires exact IDs
                // from this pinned typed current field/palette instead.
                I->Volumes.push_back(std::move(V));Keys.push_back({K.X,K.Y,K.Z,0});}
            I->Overrides=CaptureVisualOverrideClosure(OverrideIdentities,Keys);
            I->HeightRowsBound=ShareRows&&SourceExteriorHeightRowsBound(I->Heights,I->HeightMetadata,I->Grid);
            // This full ordered capture visited EVERY layout key above. Every
            // key in the exact no-anchor read envelope has a positive payload;
            // missing/invalid rows returned before this point. This seals
            // membership only, never current generations, readiness or draws.
            I->HeightReadClosureBound=I->HeightRowsBound&&I->HeightReadEnvelope&&bool(I->Target);
            if(Target){
                // Ephemeral job input, never the targetless whole-cover cache.
                // The existing conservative metadata preflight covers this
                // subset; Active admission charges its actual pins/capacities.
                // This synchronous success path only constructs local pins and
                // can replace shared height metadata (payload bytes). It installs
                // no geometry owner. Reuse only the detached geometry total;
                // post-Work admission below still walks the changed full graph.
                const auto Limit=Policy->GetTerrainResidentGeometryBudget();
                if(CaptureRetained.GeometryBytes>Limit||ConvertedBytes()>Limit-CaptureRetained.GeometryBytes){Counters.CapacityLimited=true;Note(14);return {};}
                Note(0);
                return I;
            }
            ExteriorCapture=std::move(I);const auto Retained=Charge();const auto Limit=Policy->GetTerrainResidentGeometryBudget();
            if(!FitsSourceVisualPayload(Retained.Bytes(),0,PayloadBudget())||Retained.GeometryBytes>Limit||ConvertedBytes()>Limit-Retained.GeometryBytes){ExteriorCapture.reset();Counters.CapacityLimited=true;}
            Note(ExteriorCapture?0:11);return ExteriorCapture;
        }
        void UpdateExteriorVolumes()try{
            trace::Scope UpdateTrace("SourceExteriorVolumeDemandUpdate");
            if(!ExteriorPlan)return;
            const auto EyeY=std::int64_t(std::floor(Position.y/(32*Source->GetDefinition().Grid.GetSpacing())));
            if(ExteriorVolumeCurrent&&ExteriorVolumes&&ExteriorVolumeForcedEpoch==ForcedEpoch&&ExteriorVolumeEyeY==EyeY&&ExteriorVolumeRequired==RequiredFine&&
                std::ranges::count_if(PlannedLeaves,[](auto K){return K.Kind==VisualTileKind::Volume;})==ExteriorVolumes->Leaves.size()&&
                std::ranges::all_of(ExteriorVolumes->Leaves,[&](auto K){return PlannedLeaves.contains(K);}))return;
            ExteriorVolumeCurrent=false;
            {
            const auto C=ExteriorCapacity();const auto Grid=Source->GetDefinition().Grid;
            const auto Planning=GetSourceExteriorPlanningCapacity(Policy->GetTerrainResidentGeometryBudget());
            const auto HeightPlanning=GetSourceExteriorHeightPlanningCapacity(Policy->GetTerrainResidentGeometryBudget());
            std::set<ExteriorHeightKey>Islands;
            for(const auto&L:ExteriorPlan->Leaves)if(L.VolumeFallback)Islands.insert(L.Key);
            const auto*LookupMode=std::getenv("GARGANTUAN_TERRAIN_HEIGHT_LEAF_LOOKUP");
            const bool UseLookup=LookupMode&&std::string_view(LookupMode)=="Enabled";
            const std::optional<SourceHeightLeafLookup>LeafLookup=UseLookup?
                std::optional<SourceHeightLeafLookup>{std::in_place,ExteriorPlan->Leaves}:std::nullopt;
            {
            if(ExteriorForced.size()>HeightPlanning.Leaves){Counters.CapacityLimited=true;return;}
            std::set<ExteriorHeightKey>AddedForced;
            // Canonical contact ring; diagonal corners cannot borrow a coarse
            // polyline or a Grid1 declaration from a strided MC resource.
            for(const auto&I:Islands)for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z)if(X||Z){
                const ExteriorHeightKey N{I.X+X,I.Z+Z,0};if(Islands.contains(N))continue;
                if(LeafLookup?LeafLookup->CoarseContains(N):std::ranges::any_of(ExteriorPlan->Leaves,[&](const auto&L){return !L.VolumeFallback&&L.Key.Level&&L.Key.Contains(N);})){const auto Floor=[](auto V){return V/2-(V%2<0);};
                    const ExteriorHeightKey Key{Floor(N.X),Floor(N.Z),1};
                    if(ExteriorForced.contains(Key)||AddedForced.contains(Key))continue;
                    if(ExteriorForced.size()+AddedForced.size()>=HeightPlanning.Leaves){Counters.CapacityLimited=true;
                        trace::Event("SourceExteriorPlanBudgetDenied",8,HeightPlanning.Leaves,ExteriorForced.size(),AddedForced.size());return;}
                    // Stable/no-new rings neither charge nor copy the retained
                    // graph. Reserve detached metadata only on the first key.
                    if(AddedForced.empty()&&!FitsSourceVisualPayload(Charge().Bytes()+(Active?Active->Budget:0),
                        GetSourceExteriorRefinementWorkBytes(HeightPlanning.Leaves-ExteriorForced.size()),PayloadBudget())){Counters.CapacityLimited=true;return;}
                    if(!StageSourceExteriorRefinement(ExteriorForced,AddedForced,Key,HeightPlanning.Leaves)){Counters.CapacityLimited=true;return;}}
            }
            if(!AddedForced.empty()){ExteriorForced.merge(AddedForced);ExteriorCell.reset();return;}
            } // Retire detached refinement staging before volume/tree/cut scratch.
            const auto HeightLeaves=ExteriorPlan->Leaves.size();
            if(!Islands.empty()&&HeightLeaves>=C.Leaves){Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",1,C.Leaves,HeightLeaves,0,C.Records,ExteriorPlan->Records);return;}
            const auto Leaves=Islands.empty()?std::size_t(1):std::min<std::size_t>(Planning.Leaves,C.Leaves-HeightLeaves),
                Records=Planning.Records;
            const auto*HintMode=std::getenv("GARGANTUAN_TERRAIN_TOP_BAND_PLAN");
            const bool TopBandHints=HintMode&&std::string_view(HintMode)=="Enabled";
            const auto HintScratch=TopBandHints?3072*2*sizeof(VisualTileKey)+65536:0;
            const auto Scratch=GetExteriorVolumePlanWorkBytes(Leaves,Records)+GetExteriorVolumeClipWorkBytes()+65536+HintScratch+
                3072*(2*sizeof(VisualTileKey)+4*sizeof(void*))+1024*(sizeof(ExteriorHeightKey)+sizeof(VisualTileKey)+5*sizeof(void*))+
                GetSourceExteriorTileWorkBytes(C.Records,Leaves,sizeof(Tile),C.Leaves)+
                Leaves*(512*sizeof(VisualCoverageBox)+sizeof(std::vector<VisualCoverageBox>)+sizeof(VisualTileKey)+8*sizeof(void*));
            const auto Retained=Charge().Bytes()+(Active?Active->Budget:0);
            if(!FitsSourceVisualPayload(Retained,Scratch,PayloadBudget())){Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",2,C.Leaves,HeightLeaves,Leaves,C.Records,Scratch);return;}
            const auto*NumericIndexMode=std::getenv("GARGANTUAN_TERRAIN_NUMERIC_MEMBERSHIP_INDEX");
            const bool IndexedNumericMembership=RegionalSelectionMode==2&&NumericIndexMode&&std::string_view(NumericIndexMode)=="Enabled"&&
                FitsSourceVisualPayload(Retained+Scratch,SourceNumericMembershipIndexBytes,PayloadBudget());
            // Preserve coarse vertical siblings. Exact immutable geometry below
            // the possible outer top is independently classified later; only
            // actual top candidates trigger further canonical refinement.
            std::set<VisualTileKey>Canonical(RequiredFine.begin(),RequiredFine.end());
            if(TopBandHints&&Source->GetExteriorHeight()){
                const auto&D=*Source->GetExteriorHeight();
                if(const auto Hints=BuildSourceExteriorTopBandHints(Islands,Grid,D.MinimumY,D.MaximumY,
                    3072-std::min<std::size_t>(3072,Canonical.size()))){
                    Canonical.insert(Hints->begin(),Hints->end());
                    trace::Event("SourceExteriorTopBandHints",Hints->size(),Canonical.size(),0,0,0,HintScratch);
                }else trace::Event("SourceExteriorTopBandHintSkipped",Islands.size(),Canonical.size());
            }
            const std::vector<VisualTileKey>Required(Canonical.begin(),Canonical.end()),Forced(ForcedRefinement.begin(),ForcedRefinement.end());
            auto Next=BuildExteriorVolumePlan(*ExteriorPlan,Grid,{Position.x,Position.y,Position.z},ExteriorDistance,Required,Forced,Leaves,Records,Scratch,[&](auto A,auto B){return NeedsBalance(A,B);});
            if(!Next||!Next->RequiredComplete||!IsExteriorVolumePartition(*Next)){Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",3,Leaves,HeightLeaves,Next?Next->Leaves.size():0,Records,Scratch);return;}
            const std::set<VisualTileKey>Needed(Next->Leaves.begin(),Next->Leaves.end());
            const auto Prospective=GetSourceExteriorTileKeys(Tiles,Needed,Published,VisualTileKind::Volume,C.Records);
            if(!Prospective){Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",4,C.Leaves,HeightLeaves,Next->Leaves.size(),C.Records,Tiles.size());return;}
            trace::Event("SourceExteriorPlanningAdmission",1,Records,Next->Records,Next->Leaves.size(),Prospective->size(),Tiles.size());
            const bool Same=ExteriorVolumes&&SameExteriorDomains(ExteriorVolumes->Domains,Next->Domains)&&ExteriorVolumes->Leaves==Next->Leaves;
            std::map<VisualTileKey,std::vector<VisualCoverageBox>>Cuts;
            std::vector<SampleBox>Changed;
            if(!Same){
                for(const auto&K:Next->Leaves){auto Clips=BuildExteriorVolumeClips(K,Grid,Next->Domains,GetExteriorVolumeClipWorkBytes());
                    if(!Clips){Counters.CapacityLimited=true;return;}Cuts.emplace(K,std::move(*Clips));}
                // Fence negative space as well as positive dependencies. A new
                // island/leaf can affect a previously empty neighboring edge.
                // The small immutable source plan supplies the affected areas;
                // no global cache reset or repeated per-target graph scan.
                const auto SameBox=[](const auto&A,const auto&B){return A.Min==B.Min&&A.MaxExclusive==B.MaxExclusive;};
                if(ExteriorVolumes)for(const auto&D:ExteriorVolumes->Domains)
                    if(std::ranges::none_of(Next->Domains,[&](const auto&N){return SameBox(D,N);}))Changed.push_back(D);
                for(const auto&D:Next->Domains)if(!ExteriorVolumes||std::ranges::none_of(ExteriorVolumes->Domains,[&](const auto&N){return SameBox(D,N);}))Changed.push_back(D);
            }
            auto NextPlannedKeys=PlannedKeys,NextPlannedLeaves=PlannedLeaves;
            std::erase_if(NextPlannedKeys,[](auto K){return K.Kind==VisualTileKind::Volume;});
            std::erase_if(NextPlannedLeaves,[](auto K){return K.Kind==VisualTileKind::Volume;});
            NextPlannedKeys.insert(Needed.begin(),Needed.end());NextPlannedLeaves.insert(Needed.begin(),Needed.end());
            if(NextPlannedLeaves.size()>C.Leaves){Counters.CapacityLimited=true;return;}
            auto NextRequired=RequiredFine;
            std::map<VisualTileKey,Tile>Added;
            struct Reentry {VisualTileKey Key;std::uint64_t Before,After;bool Retired;};
            std::vector<Reentry>Reentered;Reentered.reserve(Needed.size());
            auto NextSequence=Sequence;
            for(const auto&K:Needed){const auto At=Tiles.find(K);
                if(At==Tiles.end()){
                    if(NextSequence==UINT64_MAX){Counters.CapacityLimited=true;return;}
                    Added.emplace(K,Tile{.Generation=++NextSequence});
                }else if(At->second.PayloadRetired||(!Same&&At->second.State==Status::Loading)){
                    if(NextSequence==UINT64_MAX){Counters.CapacityLimited=true;return;}
                    Reentered.push_back({K,At->second.Generation,++NextSequence,At->second.PayloadRetired});
                }
            }
            // All candidate structural allocations precede membership mutation.
            // Work/Pending pins are independent and remain charged through drain.
            if(ProceduralExteriorGeneration()){
                const auto Inherited=InheritSourceVisualRefinementService(Needed,Tiles,Added,ForcedRefinement);
                if(Inherited)trace::Event("SourceHierarchyRefinementServiceInherited",Inherited,Needed.size(),0,0,0,Added.size());
            }
            if(!Same){NumericVolumeMembershipChanged(*Next,Cuts,Changed,IndexedNumericMembership);InvalidateExteriorPlans({},Changed);CancelPending();
                for(auto&[K,T]:Tiles)T.RegionalReadWait.reset(); // actual desired volume membership/domain changed
                ForEachWork([](Work& W){if(W.Key.Kind==VisualTileKind::Volume)W.Stop.request_stop();});}
            std::erase_if(Tiles,[&](const auto&V){return !Prospective->contains(V.first);});
            Tiles.merge(Added);PlannedKeys.swap(NextPlannedKeys);PlannedLeaves.swap(NextPlannedLeaves);Sequence=NextSequence;
            for(const auto&R:Reentered){auto&T=Tiles.at(R.Key);T.Issuer={};T.State=Status::Requested;T.Generation=R.After;T.BoundaryRecoveryGeneration=0;
                if(R.Retired){T.PayloadRetired=false;trace::Event("SourceExteriorVolumeReentry",R.Before,R.After,R.Key.X,R.Key.Y,R.Key.Z,R.Key.Level);}}
            if(!Same){ExteriorVolumes=std::move(*Next);ExteriorVolumeCuts.swap(Cuts);}
            ExteriorVolumeForcedEpoch=ForcedEpoch;ExteriorVolumeEyeY=EyeY;ExteriorVolumeRequired.swap(NextRequired);
            ExteriorVolumeCurrent=true;
            } // Retire structural staging/old cut maps before coverage work.
            UpdateCoverage();
        }catch(const std::bad_alloc&){ExteriorVolumeCurrent=false;Counters.CapacityLimited=true;}
        void RefineExteriorTopContacts(){
            trace::Scope ContactTrace("SourceExteriorRefineTopContacts");
            if(!ExteriorVolumeCurrent||!ExteriorVolumes||!ExteriorPlan||!Source->GetExteriorHeight())return;
            const auto&D=*Source->GetExteriorHeight();const auto Grid=Source->GetDefinition().Grid;
            std::set<std::pair<std::int64_t,std::int64_t>>Islands;
            for(const auto&L:ExteriorPlan->Leaves)if(L.VolumeFallback)Islands.emplace(L.Key.X,L.Key.Z);
            for(const auto&K:ExteriorVolumes->Leaves)if(K.Level){const auto At=Tiles.find(K);if(At==Tiles.end())continue;const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.CutCurrent||!T.HasDraw)continue;
                bool Contact=false;
                for(const auto&B:ExteriorVolumes->Domains)if(GetExteriorVolumeIntersection(K,B)){
                    const auto X=B.Min.X/32,Z=B.Min.Z/32;
                    for(const auto O:std::array<std::array<int,2>,4>{{{-1,0},{1,0},{0,-1},{0,1}}})Contact|=!Islands.contains({X+O[0],Z+O[1]});
                }
                if(!Contact)continue;
                const auto Origin=K.Minimum(Grid.GetSpacing());const auto Maximum=Origin.y+double(T.ExteriorBounds.Maximum.y);
                const auto Minimum=Origin.y+double(T.ExteriorBounds.Minimum.y);
                const auto Pad=64*std::numeric_limits<float>::epsilon()*(1+std::abs(Origin.y)+std::abs(double(T.ExteriorBounds.Maximum.y)));
                // This is refinement/discovery only, not an occlusion grant.
                // Deep coarse output remains in the selected volume forest.
                // Omitting its interface later requires the COMPLETE current
                // canonical top and actual native/GPU-rounded below proof.
                if(!std::isfinite(Maximum)||!std::isfinite(Minimum)||Minimum>Maximum||Maximum+Pad>=D.MinimumY){
                    const auto Prior=ForcedEpoch;Refine(K);
                    if(Prior!=ForcedEpoch){Tiles.at(K).MustRefine=true;ExteriorVolumeCurrent=false;
                        trace::Event("SourceExteriorTopCandidateRefine",T.Generation,K.Level,K.X,K.Y,K.Z,0);}
                }
            }
        }
        bool ExteriorContainsView()const{
            if(!ExteriorPlan||ExteriorPlan->Roots.empty()||!Source->GetExteriorHeight())return false;
            const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
            glm::dvec2 Low(std::numeric_limits<double>::infinity()),High(-std::numeric_limits<double>::infinity());
            for(const auto&K:ExteriorPlan->Roots){const glm::dvec2 A(K.X*K.Span()*Spacing,K.Z*K.Span()*Spacing);
                Low=glm::min(Low,A);High=glm::max(High,A+glm::dvec2(K.Span()*Spacing));}
            const auto&D=*Source->GetExteriorHeight();
            return Position.x-ExteriorDistance>=Low.x&&Position.x+ExteriorDistance<=High.x&&Position.z-ExteriorDistance>=Low.y&&Position.z+ExteriorDistance<=High.y&&
                (Position.x-ExteriorDistance)/Spacing>=D.MinX&&(Position.x+ExteriorDistance)/Spacing<D.MaxXExclusive&&
                (Position.z-ExteriorDistance)/Spacing>=D.MinZ&&(Position.z+ExteriorDistance)/Spacing<D.MaxZExclusive;
        }
        bool SimpleExteriorShape()const{
            if(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||!ExteriorPlan||!ExteriorPlan->RequiredComplete||
                ExteriorPlan->Leaves.empty()||ExteriorKeys.size()!=ExteriorPlan->Leaves.size()||!PhysicalKeys.empty()||!RequiredFine.empty()||!ExteriorContainsView()||
                ExteriorObserver.Status!=ExteriorObserverStatus::Exterior||!Runtime.CaptureVisualMaterialIds().front()||Runtime.GetEditResourceInfo().PendingEdits)return false;
            const auto Raw=Runtime.CaptureRetainedPhysicalRender();if(Raw&&!Raw->Chunks.empty())return false;
            const auto Level=ExteriorPlan->Leaves.front().Key.Level;
            return std::ranges::all_of(ExteriorPlan->Leaves,[&](const auto&L){return !L.VolumeFallback&&L.Key.Level==Level;});
        }
        ExteriorQualityView ExteriorView()const{
            return {Position,Forward,ViewRight,ViewUp,ViewWidth,ViewHeight,VerticalFov,NearPlane,Policy?Policy->TerrainSurfaceErrorPixels:0};
        }
        bool ExteriorQuality(VisualTileKey K,const Tile&T,bool Admitted=false)const{
            return Policy&&IsExteriorQualityAllowed(ExteriorView(),K.Minimum(Source->GetDefinition().Grid.GetSpacing()),
                Admitted?T.PublishedExteriorBounds:T.ExteriorBounds,Admitted?T.PublishedExteriorError:T.ExteriorError);
        }
        bool RefineExteriorQualityPreflight(){
            const auto View=ExteriorView();if(!View.IsValid())return false;
            std::array<VisualTileKey,2048>Failed;std::size_t Count{};
            // Only reject: guaranteed interior bounds are contained by the
            // final full bounds; payload error<=finalTotalError and0<=Round.
            // Enlarging an in-view box cannot make it out-of-view or increase
            // its minimum projection depth. Thus optimistic failure implies
            // unchanged final ExteriorQuality failure, never readiness.
            for(const auto&K:ExteriorKeys){const auto&T=Tiles.at(K);
                if(T.State!=Status::Ready||T.MustRefine||!T.Height||!T.ExteriorInteriorBounds)continue;
                if(IsExteriorQualityAllowed(View,K.Minimum(Source->GetDefinition().Grid.GetSpacing()),
                    *T.ExteriorInteriorBounds,T.Height->MaximumError,false))continue;
                if(Count==Failed.size()){Counters.CapacityLimited=true;return true;}Failed[Count++]=K;
            }
            // All decisions use one immutable camera/input graph. Mutate only
            // after the bounded scan, before any interface plan/build work.
            for(std::size_t N=0;N<Count;++N){const auto K=Failed[N];const auto&T=Tiles.at(K);
                trace::Event("SourceExteriorQualityPreflight",T.Generation,std::llround(T.Height->MaximumError*1e6),K.X,K.Y,K.Z,K.Level);
                RefineExteriorTarget(K,ExteriorHeightCoverFailure::ErrorLimit);
            }
            return Count!=0;
        }
        bool SelectSimpleExterior(std::set<VisualTileKey>&Wanted,std::size_t*Interfaces=nullptr,
            std::optional<std::pair<VisualTileKey,unsigned>>*Refinement=nullptr)const{
            if(!SimpleExteriorShape()||ObserveExterior().Status!=ExteriorObserverStatus::Exterior)return false;
            std::size_t Count{};
            for(const auto&K:ExteriorKeys){const auto At=Tiles.find(K);if(At==Tiles.end())return false;const auto&T=At->second;
                if(T.State!=Status::Ready||T.MustRefine||!T.Height||!T.PackedBase||T.PackedMesh!=T.PackedBase||
                    ExteriorHasOverrides(*Source,{K.X,K.Z,K.Level}))return false;
                if(!ExteriorQuality(K,T)){if(Refinement)*Refinement=std::pair{K,2u};return false;}
                for(const auto Offset:std::array<std::array<int,2>,4>{{{1,0},{0,1},{1,1},{1,-1}}}){
                    auto Other=K;Other.X+=Offset[0];Other.Z+=Offset[1];if(!ExteriorKeys.contains(Other))continue;
                    const auto N=Tiles.find(Other);if(N==Tiles.end()||N->second.State!=Status::Ready||!N->second.Height)return false;
                    // Complete overlapping global-lattice halo: positions,
                    // central-difference normals and9tap IDs share one source.
                    for(int Z=std::max(-1,Offset[1]*32-1);Z<=std::min(33,Offset[1]*32+33);++Z)
                        for(int X=std::max(-1,Offset[0]*32-1);X<=std::min(33,Offset[0]*32+33);++X)
                            if(T.Height->Nodes[std::size_t(X+1+35*(Z+1))]!=N->second.Height->Nodes[std::size_t(X-Offset[0]*32+1+35*(Z-Offset[1]*32+1))]){
                                if(Refinement)*Refinement=std::pair{K,1u};return false;}
                    Count+=Offset[0]==0||Offset[1]==0;
                }
                Wanted.insert(K);
            }
            if(Interfaces)*Interfaces=Count;return true;
        }
        void ValidateExteriorQuality(std::optional<ExteriorQuery>*Query=nullptr){
            if(!PublishedExterior)return;
            std::vector<VisualTilePublicationCandidate>Withdraw;
            for(const auto&K:Published)if(K.Kind==VisualTileKind::ExteriorHeight){const auto At=Tiles.find(K);
                if(At==Tiles.end()||!ExteriorQuality(K,At->second,true)||
                    (At->second.ExteriorPublished&&!PublishedExteriorInputsCurrent(*At->second.ExteriorPublished->Local)))Withdraw.push_back({K,{}});}
            if(Withdraw.empty())return;
            if(Query)Query->reset(); // BEFORE cancellation, render or membership mutation
            CancelPending();
            if(Runtime.PublishVisualTiles(Withdraw,GeometryBytes())!=EditStatus::Committed){NoteExteriorClear(ExteriorClearReason::QualityPublication);Runtime.ClearDistantVisuals();Published.clear();}
            else for(const auto&C:Withdraw)Published.erase(C.Key);
            PublishedExterior=std::ranges::any_of(Published,[](auto K){return K.Kind==VisualTileKind::ExteriorHeight;});
        }
        void ValidateExteriorPresentation(){
            ValidateExteriorQuality(); // immediate even while a canceled permit drains
            if(PublishedExterior){
                // Logical-source presentation deliberately filters retained
                // halo/retiring physical resources through verified coverage.
                // Only ACTUALLY presented fine resources can overlap a height
                // draw. Unpresented retained buffers are neither new geometry
                // nor canonical air; their residency/readiness is unchanged.
                const auto Visible=Runtime.CapturePhysicalRender();std::vector<VisualTilePublicationCandidate>Withdraw;
                if(Visible)for(const auto&K:Published)if(K.Kind==VisualTileKind::ExteriorHeight&&std::ranges::any_of(Visible->Chunks,[&](const auto&V){
                    return ExteriorReadsOverride({K.X,K.Z,K.Level},V.first)&&!PublishedExteriorPhysicalCompatible(K,V.first,V.second,*Visible);
                }))Withdraw.push_back({K,{}});
                if(!Withdraw.empty()){
                    CancelPending();
                    if(Runtime.PublishVisualTiles(Withdraw,GeometryBytes())!=EditStatus::Committed){NoteExteriorClear(ExteriorClearReason::PhysicalOverlapPublication);Runtime.ClearDistantVisuals();Published.clear();}
                    else for(const auto&C:Withdraw)Published.erase(C.Key);
                    PublishedExterior=std::ranges::any_of(Published,[](auto K){return K.Kind==VisualTileKind::ExteriorHeight;});
                }
            }
        }
        void MaintainExteriorHold(){
            if(!ExteriorPendingHold)return;
            const auto&D=*Source->GetExteriorHeight();const auto Grid=Source->GetDefinition().Grid;
            if((Position.x-ViewDistance)/Grid.GetSpacing()<D.MinX||(Position.x+ViewDistance)/Grid.GetSpacing()>=D.MaxXExclusive||
                (Position.z-ViewDistance)/Grid.GetSpacing()<D.MinZ||(Position.z+ViewDistance)/Grid.GetSpacing()>=D.MaxZExclusive){ClearExterior(ExteriorClearReason::Domain);return;}
            const auto Before=Published.size();ValidateExteriorPresentation();
            bool Current=Before==Published.size()&&PhysicalCoverageCurrent()&&PublishedCoverageCurrent();
            for(const auto K:Published)Current=Current&&(K.Kind==VisualTileKind::ExteriorHeight?FrontierHeightRetained(K):FrontierVolumeRetained(K));
            if(!Current&&(PublishedExterior||!Published.empty())){
                // Preserve the bounded CPU family, never an unproved draw.
                NoteExteriorClear(ExteriorClearReason::PendingHoldInvalid);
                CancelPending();Runtime.ClearDistantVisuals();Published.clear();PublishedExterior=false;
            }
        }
        void UpdateExterior(double Distance)try{
            trace::Scope UpdateTrace("SourceExteriorDemandUpdate");
            if(ExteriorPendingHold){MaintainExteriorHold();return;}
            if(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending||!Source->GetExteriorHeight()||
                ExteriorObserver.Status!=ExteriorObserverStatus::Exterior){
                ClearExterior(!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||!Policy->MaterialBlending?ExteriorClearReason::Mode:
                    !Source->GetExteriorHeight()?ExteriorClearReason::Definition:ExteriorClearReason::Observer);return;}
            const auto&D=*Source->GetExteriorHeight();const auto Grid=Source->GetDefinition().Grid;
            // The finite exterior declaration cannot cover an out-of-domain
            // demand. Retain the ordinary full-volume owner for that view;
            // missing exterior cells are never empty underground certificates.
            if((Position.x-Distance)/Grid.GetSpacing()<D.MinX||(Position.x+Distance)/Grid.GetSpacing()>=D.MaxXExclusive||
                (Position.z-Distance)/Grid.GetSpacing()<D.MinZ||(Position.z+Distance)/Grid.GetSpacing()>=D.MaxZExclusive){ClearExterior(ExteriorClearReason::Domain);return;}
            ValidateExteriorPresentation();
            if(!Runtime.CaptureVisualMaterialIds().front()){ClearExterior(ExteriorClearReason::Material);Counters.PreparationUnsupported=true;return;}
            if(!FitsSourceVisualPayload(Charge().Bytes()+(Active?Active->Budget:0),65536,PayloadBudget())){Counters.CapacityLimited=true;return;}
            const auto Span=32*Grid.GetSpacing();const std::array Cell{std::int64_t(std::floor(Position.x/Span)),std::int64_t(std::floor(Position.z/Span))};
            std::vector<ExteriorHeightKey>Required;Required.reserve(1024);
            const auto Add=[&](std::int64_t X,std::int64_t Z){const ExteriorHeightKey K{X,Z,0};const auto At=std::ranges::lower_bound(Required,K);
                if(At!=Required.end()&&*At==K)return true;if(Required.size()==1024||!K.IsValid())return false;Required.insert(At,K);return true;};
            for(const auto&K:ExteriorVolume)if(!Add(K.X,K.Z)){ClearExterior(ExteriorClearReason::RequiredVolume);Counters.CapacityLimited=true;return;}
            for(const auto&K:PhysicalKeys)if(!Add(K.X,K.Z)){ClearExterior(ExteriorClearReason::Physical);Counters.CapacityLimited=true;return;}
            for(const auto&K:RequiredFine)if(!Add(K.X,K.Z)){ClearExterior(ExteriorClearReason::RequiredFine);Counters.CapacityLimited=true;return;}
            for(const auto&[K,V]:Source->GetOverrides())if(!Add(K.X,K.Z)){ClearExterior(ExteriorClearReason::Override);Counters.CapacityLimited=true;return;}
            if(ExteriorPlan&&ExteriorCell==Cell&&ExteriorDistance==Distance&&ExteriorContainsView()&&ExteriorSourceRevision==Source->GetRevision()&&
                ExteriorRequired==Required&&ExteriorForcedCount==ExteriorForced.size()){if(!SimpleExteriorShape())UpdateExteriorVolumes();return;}
            {
            const auto C=ExteriorCapacity();
            const auto Planning=GetSourceExteriorHeightPlanningCapacity(Policy->GetTerrainResidentGeometryBudget());
            const auto VolumeRecords=std::ranges::count_if(Tiles,[](const auto&V){return V.first.Kind==VisualTileKind::Volume;});
            const auto VolumeLeaves=std::ranges::count_if(PlannedLeaves,[](auto K){return K.Kind==VisualTileKind::Volume;});
            if(VolumeRecords>=C.Records||std::size_t(VolumeLeaves)>=C.Leaves){ClearExterior(ExteriorClearReason::VolumeCapacity);Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",5,C.Leaves,VolumeLeaves,VolumeRecords,C.Records);return;}
            const auto Leaves=std::min<std::size_t>(Planning.Leaves,C.Leaves-std::size_t(VolumeLeaves)),
                Records=Planning.Records;
            // Old graph remains charged. Bound the new shared Tile/set metadata
            // in addition to the pure planner's tree/output/scratch envelope.
            const auto Metadata=GetSourceExteriorTileWorkBytes(C.Records,Leaves,sizeof(Tile),C.Leaves);
            const auto Scratch=GetExteriorHeightPlanWorkBytes(Leaves,Records)+Metadata;
            if(!FitsSourceVisualPayload(Charge().Bytes()+(Active?Active->Budget:0),Scratch,PayloadBudget())){Counters.CapacityLimited=true;return;}
            const std::vector<ExteriorHeightKey>Forced(ExteriorForced.begin(),ExteriorForced.end());
            auto Next=BuildExteriorHeightPlan(D,Grid,{Position.x,Position.y,Position.z},Distance,Required,Leaves,Records,Scratch,{},Forced);
            if(!Next||!Next->RequiredComplete){ClearExterior(ExteriorClearReason::HeightPlan);Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",6,Leaves,VolumeLeaves,Next?Next->Leaves.size():0,Records,Scratch);return;}
            std::set<VisualTileKey>Needed;
            bool InputsRefining=false;
            const auto Outside=[&](auto K){return std::ranges::none_of(Next->Roots,[&](auto R){return R.Contains(K);});};
            auto NextForced=ExteriorForced,NextVolume=ExteriorVolume;
            std::erase_if(NextForced,Outside);std::erase_if(NextVolume,Outside);
            for(const auto&L:Next->Leaves)if(!L.VolumeFallback){
                // A current digest fences identity; it does not compose edited
                // top IDs into an unchanged procedural/baked baseline. Refine
                // the ENTIRE support footprint, including a coarse halo which
                // reaches an edit outside this patch's geometric core.
                if(ExteriorHasOverrides(*Source,L.Key)){
                    auto&Targets=L.Key.Level?NextForced:NextVolume;
                    if(!AddSourceExteriorRefinement(Targets,L.Key,Planning.Leaves,InputsRefining)){
                        Counters.CapacityLimited=true;ExteriorVolumeCurrent=false;
                        trace::Event("SourceExteriorPlanBudgetDenied",8,Planning.Leaves,ExteriorForced.size(),NextForced.size(),NextVolume.size());return;}
                    continue;
                }
                Needed.insert(ExteriorRenderKey(L.Key,D,Grid));
            }
            const auto Prospective=GetSourceExteriorTileKeys(Tiles,Needed,Published,VisualTileKind::ExteriorHeight,C.Records);
            if(!Prospective){const auto Before=Tiles.size();ClearExterior(ExteriorClearReason::Candidate);Counters.CapacityLimited=true;
                trace::Event("SourceExteriorPlanBudgetDenied",7,Leaves,VolumeLeaves,Needed.size(),Records,Before);return;}
            trace::Event("SourceExteriorPlanningAdmission",0,Records,Next->Records,Next->Leaves.size(),Prospective->size(),Tiles.size());
            auto NextPlannedKeys=PlannedKeys,NextPlannedLeaves=PlannedLeaves;
            std::erase_if(NextPlannedKeys,[](auto K){return K.Kind==VisualTileKind::ExteriorHeight;});
            std::erase_if(NextPlannedLeaves,[](auto K){return K.Kind==VisualTileKind::ExteriorHeight;});
            NextPlannedKeys.insert(Needed.begin(),Needed.end());NextPlannedLeaves.insert(Needed.begin(),Needed.end());
            if(NextPlannedLeaves.size()>C.Leaves){ClearExterior(ExteriorClearReason::Leaves);Counters.CapacityLimited=true;return;}
            std::map<VisualTileKey,Tile>Added;
            struct Reentry {VisualTileKey Key;std::uint64_t Before,After;};
            std::vector<Reentry>Reentered;Reentered.reserve(Needed.size());
            auto NextSequence=Sequence;
            for(const auto&K:Needed){const auto At=Tiles.find(K);
                if(At==Tiles.end()){
                    if(NextSequence==UINT64_MAX){ClearExterior(ExteriorClearReason::Generation);Counters.CapacityLimited=true;return;}
                    Added.emplace(K,Tile{.Generation=++NextSequence});
                }else if(At->second.PayloadRetired){
                    if(NextSequence==UINT64_MAX){ClearExterior(ExteriorClearReason::Generation);Counters.CapacityLimited=true;return;}
                    Reentered.push_back({K,At->second.Generation,++NextSequence});
                }
            }
            std::vector<VisualTileKey>HeightChanges;
            std::ranges::set_symmetric_difference(ExteriorKeys,Needed,std::back_inserter(HeightChanges));
            InvalidateExteriorPlans(HeightChanges,{});
            for(const auto&K:ExteriorKeys)if(!Needed.contains(K)){
                if(const auto At=Tiles.find(K);At!=Tiles.end())At->second.BoundaryRecoveryGeneration=0;
                ForEachWork([&](Work& W){if(OwnsWorkKey(W,K))W.Stop.request_stop();});
            }
            // Preserve published rows; detach obsolete unpublished rows before
            // inserting preallocated nodes so the live map never exceeds C.
            std::erase_if(Tiles,[&](const auto&V){return !Prospective->contains(V.first);});
            Tiles.merge(Added);PlannedKeys.swap(NextPlannedKeys);PlannedLeaves.swap(NextPlannedLeaves);Sequence=NextSequence;
            for(const auto&R:Reentered){auto&T=Tiles.at(R.Key);T.State=Status::Requested;T.Generation=R.After;T.PayloadRetired=false;T.BoundaryRecoveryGeneration=0;
                trace::Event("SourceExteriorHeightReentry",R.Before,R.After,R.Key.X,R.Key.Y,R.Key.Z,R.Key.Level);}
            ExteriorForced.swap(NextForced);ExteriorVolume.swap(NextVolume);
            if(!HeightChanges.empty())InvalidateRegionalSelection();
            ExteriorKeys=std::move(Needed);ExteriorPlan=std::move(*Next);ExteriorVolumeCurrent=false;ExteriorCell=Cell;ExteriorDistance=Distance;
            ExteriorRequired=std::move(Required);ExteriorSourceRevision=Source->GetRevision();ExteriorForcedCount=ExteriorForced.size();
            if(InputsRefining)ExteriorCell.reset();
            } // Nested volume planning cannot borrow uncharged height scratch.
            if(!SimpleExteriorShape())UpdateExteriorVolumes();
        }catch(const std::bad_alloc&){ClearExterior(ExteriorClearReason::Allocation);Counters.CapacityLimited=true;}
        bool PrepareExterior(VisualTileKey Key,std::shared_ptr<const std::vector<std::uint8_t>>Data={},bool Immediate=false,bool Overlap=false){
            if(ExteriorPendingHold)return false;
            if(Immediate&&!Data)return false; // no archive/file I/O on the immediate path
            if(Pending||!Policy||Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes||!Source->GetExteriorHeight()||Key.Kind!=VisualTileKind::ExteriorHeight)return false;
            if(Overlap){if(Immediate||!Data||!MixedPreparationEnabled||!CanOverlapSourcePreparation(Key))return false;}
            else if(Active||HasSourcePreparations())return false;
            std::size_t Reserved{};ForEachWork([&](const Work&W){Reserved+=W.Budget;});
            if(!FitsSourceVisualPayload(Reserved,GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget()),SourcePreparationBudget()))return false;
            auto&T=Tiles.at(Key);const auto Request=CaptureExteriorRequest(*Source,{Key.X,Key.Z,Key.Level},Epoch,T.Generation);if(!Request)return false;
            if(ExteriorHasOverrides(*Source,Request->Key)){ExteriorCell.reset();return false;}
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Exterior=*Request;Job->Epoch=Epoch;Job->Generation=T.Generation;
            Job->Budget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());Job->Deadline=Clock::now()+Lifetime;
            Job->SourceRevision=SourceRevision;Job->InputData=Data;Job->Issuer=Data?T.Issuer:SpatialResidencyAudience{};
            const std::array Inputs{Key};Job->OverrideClosure=CaptureVisualOverrideClosure(OverrideIdentities,Inputs);
            const auto Definition=*Source->GetExteriorHeight();const auto Grid=Source->GetDefinition().Grid;
            const auto Materials=Runtime.CaptureVisualMaterialIds();const auto SourceValue=Source;
            auto&Owner=Overlap?*std::ranges::find_if(SourcePreparations,[](const auto&W){return !W;}):Active;
            Owner=Job;
            try{if(!FitsSourceVisualPayload(Charge().Bytes(),Overlap?(Active?Active->Budget:0):Job->Budget,PayloadBudget())){
                Owner.reset();if(!Overlap)Counters.CapacityLimited=true;return false;}}
            catch(...){Owner.reset();throw;}
            if(Overlap)++SourcePreparationAdmissions;else SourcePreparationAdmissions=1;
            if(Overlap)trace::Event("SourceExteriorHeightBaselineOverlap",Job->Generation,SourcePreparationAdmissions,Key.X,Key.Y,Key.Z,Job->Budget);
            if(Overlap){bool Plan=false;ForEachWork([&](const Work&W){Plan|=W.ExteriorStage==ExteriorWorkStage::Plan;});
                if(Plan)trace::Event("SourceExteriorMixedBaselineOverlap",Job->Generation,SourcePreparationAdmissions,Key.X,Key.Y,Key.Z,Job->Budget);}
            T.State=Status::Loading;T.Deadline=Job->Deadline;
            SubmitSourceVisualWork([&]{auto Prepare=[Job,Data,Definition,Grid,Materials,SourceValue]()mutable{
                struct Finish{Work&Job;std::shared_ptr<const std::vector<std::uint8_t>>&Data;~Finish(){Data.reset();Job.Finish();}}Finished{*Job,Data};
                trace::Scope Trace("SourceExteriorPrepare",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                try{
                    std::vector<std::uint8_t>Stored;
                    if(!Data){auto Read=SourceValue->ReadExteriorHeight(*Job->Exterior,Job->Stop.get_token());
                        if(!Read){if(Read.error()==RegionSourceError::Unavailable){Job->ExteriorRefine=true;Job->Success=true;return;}
                            Job->FailureStage=20;Job->FailureStatus=Read.error()==RegionSourceError::Budget?SurfaceStatus::WorkLimit:SurfaceStatus::InvalidInput;return;}
                        Stored=std::move(*Read);}
                    const auto Bytes=Data?std::span<const std::uint8_t>(*Data):std::span<const std::uint8_t>(Stored);
                    const auto End=std::ranges::find(Materials,0u);const auto Known=std::span<const MaterialId>(Materials.data(),std::size_t(End-Materials.begin()));
                    auto Decoded=DecodeExteriorHeight(Bytes,*Job->Exterior,Definition,Grid,Known,Job->Stop.get_token());
                    if(!Decoded){Job->FailureStage=21;Job->FailureStatus=Decoded.error()==ExteriorHeightError::Canceled?SurfaceStatus::Canceled:SurfaceStatus::InvalidInput;return;}
                    Job->Height=std::make_shared<const ExteriorHeightPayload>(std::move(*Decoded));
                    if(std::ranges::find(Job->Height->Cells,0)!=Job->Height->Cells.end()){Job->ExteriorRefine=true;Job->Success=true;return;}
                    const auto Interior=GetExteriorInteriorBounds(*Job->Height,Grid,Job->Exterior->Key,
                        Job->Key.Y*Job->Key.Span()*Grid.GetSpacing(),Job->Stop.get_token());
                    if(!Interior){Job->FailureStage=23;Job->FailureStatus=Interior.error()==ExteriorHeightError::Canceled?SurfaceStatus::Canceled:SurfaceStatus::InvalidInput;return;}
                    Job->ExteriorInteriorBounds=*Interior;
                    HeightSurfaceOptions Options;
                    const auto YOrigin=Job->Key.Y*Job->Key.Span()*Grid.GetSpacing();
                    // Cache construction only. Actual projected-error and shared
                    // interface allowance are rechecked before any publication.
                    Options.MaximumVisualError=4194304; // bounded transient build; actual pixel-quality checks remain mandatory
                    const auto Retained=sizeof(ExteriorHeightPayload)+ExteriorHeightFrameBytes+65536;
                    if(Job->Budget<Retained||GetHeightSurfaceWorkBytes(Options)>Job->Budget-Retained){Job->FailureStage=22;Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                    Options.MaximumWorkBytes=Job->Budget-Retained;
                    auto Built=BuildHeightSurface({*Job->Height,Grid,Job->Exterior->Key,YOrigin,{}},Options,Job->Stop.get_token());
                    if(!Built){Job->FailureStage=23;Job->FailureStatus=Built.error()==HeightSurfaceFailure::Canceled?SurfaceStatus::Canceled:SurfaceStatus::WorkLimit;return;}
                    auto Mesh=std::make_shared<SurfaceMesh>(std::move(Built->Mesh));
                    Job->ExteriorError=Built->Metrics.TotalError;
                    Job->ExteriorBounds={glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
                    for(const auto&V:Mesh->Vertices){const glm::vec3 P(V.Position.X,V.Position.Y,V.Position.Z);
                        Job->ExteriorBounds.Minimum=glm::min(Job->ExteriorBounds.Minimum,P);Job->ExteriorBounds.Maximum=glm::max(Job->ExteriorBounds.Maximum,P);}
                    if(CompactSurfaceMaterialField(*Mesh)!=SurfaceStatus::Success){Job->FailureStage=24;Job->FailureStatus=SurfaceStatus::AllocationFailure;return;}
                    VisualPayloadAccounting Live;Live.Retain(std::shared_ptr<const SurfaceMesh>(Mesh));
                    if(Live.Bytes()+Retained+MaximumVisualMeshCodecPackWorkBytes>Job->Budget){Job->FailureStage=25;Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                    auto Packed=PackVisualMesh(*Mesh,MaximumPackedVisualMeshBytes,Job->Stop.get_token());
                    if(!Packed){Job->FailureStage=26;Job->FailureStatus=Packed.error();return;}
                    Job->PackedMesh=Job->PackedBase=std::move(*Packed);Job->Success=!Job->Stop.stop_requested();
                }catch(const std::bad_alloc&){Job->FailureStage=27;Job->FailureStatus=SurfaceStatus::AllocationFailure;}
                 catch(...){Job->FailureStage=28;Job->FailureStatus=SurfaceStatus::InvalidInput;}
            };if(Immediate)Prepare();else Runtime.QueueSourceVisualRead(std::move(Prepare),[Job]()noexcept{
                Job->Stop.request_stop();Job->FailureStage=29;Job->FailureStatus=SurfaceStatus::Canceled;Job->Finish();});
            },[Job]()noexcept{Job->Stop.request_stop();Job->FailureStage=29;Job->FailureStatus=SurfaceStatus::Canceled;Job->Finish();});
            if(Immediate){const auto Completed=std::move(Active);ApplySourceResult(Completed);}
            return true;
        }
        void ApplySourceResult(const std::shared_ptr<Work>&Job){
            trace::Scope ApplyTrace("SourceHierarchySourceResult",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,std::uint64_t(Job->ExteriorStage));
            if(Job->ExteriorStage!=ExteriorWorkStage::None){
                ++Counters.Stale;trace::Event("SourceHierarchyTypedBaselineRejected",Job->Generation,std::uint64_t(Job->ExteriorStage),Job->Key.X,Job->Key.Y,Job->Key.Z);
                return;
            }
            const auto At=Tiles.find(Job->Key);
            this->ExpireWork(*Job,Clock::now()); // final acquired completion witness
            if(ExteriorPendingHold&&Job->Success&&(Job->ExteriorDomainCut||Job->InputBase||Job->InputPackedBase||!Job->Neighbors.empty())&&
                Job->Epoch==Epoch&&At!=Tiles.end()&&At->second.Generation==Job->Generation&&At->second.State==Status::Loading&&
                InputsCurrent(*Job)&&!Job->Stop.stop_requested()&&(!Job->Issuer.Owner.IsValid()||Check(Job->Issuer))&&
                (!Job->PhysicalCovered||(Job->Coverage==At->second.Coverage&&PhysicalMatches(Job->Key,Job->PhysicalMesh)))){
                // A completed cut/transition is not baseline-only collection.
                // Retire the work, keep the prior Base, and retry fresh later.
                if(Job->Epoch==Epoch&&At!=Tiles.end()&&At->second.Generation==Job->Generation&&At->second.State==Status::Loading){
                    auto&T=At->second;T.Issuer={};T.CutCurrent=false;
                    if(T.Base||T.PackedBase)T.State=Status::Ready;
                    else if(Sequence!=UINT64_MAX){T.State=Status::Requested;T.Generation=++Sequence;T.BoundaryRecoveryGeneration=0;}
                    else{T.State=Status::Failed;Counters.CapacityLimited=true;} // original generation-exhaustion boundary
                }
                trace::Event("SourceExteriorHeldDerivedDeferred",Job->Generation,0,Job->Key.X,Job->Key.Y,Job->Key.Z,Job->ExteriorDomainCut);
                Job->Height.reset();Job->Mesh.reset();Job->Base.reset();Job->PackedMesh.reset();Job->PackedBase.reset();Job->Faces.reset();
                Job->InputBase.reset();Job->InputPackedBase.reset();Job->InputFaces.reset();Job->InputData.reset();Job->InputOverrides.reset();Job->Neighbors.clear();
                std::vector<SampleBox>{}.swap(Job->ExteriorDomains);return;
            }
            if(Job->Epoch!=this->Epoch||!this->InputsCurrent(*Job)||Job->Stop.stop_requested()||At==this->Tiles.end()||At->second.Generation!=Job->Generation||
                (Job->Issuer.Owner.IsValid()&&!this->Check(Job->Issuer))){
                ++this->Counters.Stale;
                if(Job->Epoch==this->Epoch&&At!=this->Tiles.end()&&At->second.Generation==Job->Generation&&At->second.State==Impl::Status::Loading){
                    if(Job->ExteriorDomainCut&&!this->InputsCurrent(*Job)&&this->Sequence!=UINT64_MAX){
                        At->second.State=Impl::Status::Requested;At->second.Issuer={};At->second.Generation=++this->Sequence;At->second.BoundaryRecoveryGeneration=0;
                    }else if(this->InputsCurrent(*Job)){At->second.State=Impl::Status::Failed;++this->Counters.Failures;}
                }
            }
            else if(Job->PhysicalCovered&&(Job->Coverage!=At->second.Coverage||!this->PhysicalMatches(Job->Key,Job->PhysicalMesh))){
                ++this->Counters.Stale;At->second.PhysicalCovered=false;
                if(this->Sequence==UINT64_MAX)At->second.State=Impl::Status::Failed;
                else{At->second.State=Impl::Status::Requested;At->second.Generation=++this->Sequence;At->second.BoundaryRecoveryGeneration=0;}
            }
            else if(Job->Refine&&!Job->Success&&(At->second.Base||At->second.PackedBase)){
                const auto Charge=this->Charge(&At->second,Job.get(),true);
                const auto Budget=this->Policy?this->Policy->GetTerrainResidentGeometryBudget():0;
                if(!this->Policy||Charge.GeometryBytes>Budget||this->ConvertedBytes()>Budget-std::min(Budget,Charge.GeometryBytes)||!FitsSourceVisualPayload(Charge.Bytes(),Job->Budget,this->PayloadBudget())){
                    trace::Event("SourceHierarchyRefinementChargeDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Charge.Bytes());
                    At->second.State=Impl::Status::Failed;++this->Counters.Failures;this->Counters.CapacityLimited=true;
                    if(this->CoarsenOptional()){At->second.State=Impl::Status::Ready;this->Refine(*Job->Refine);}
                }else{
                    At->second.State=Impl::Status::Ready;At->second.RejectedNeighbors=Impl::Identities(Job->Neighbors);
                    // The rejected coarse fallback is not a compatible new
                    // candidate until its whole finer cohort completes. Keep
                    // any actual old draw separately; never retry this same
                    // immutable fine/coarse signature as though it changed.
                    if(const auto Coarse=this->Tiles.find(*Job->Refine);Coarse!=this->Tiles.end())Coarse->second.MustRefine=true;
                    this->Refine(*Job->Refine);
                    trace::Event("SourceHierarchyTransitionRefinement",Job->Generation,Job->Refine->Level,Job->Refine->X,Job->Refine->Y,Job->Refine->Z);
                }
            }
            else{
                const bool RetireCompleted=Job->Success&&this->UnpublishedAncestor(Job->Key);
                if(RetireCompleted){
                    // This unpublished parent's complete child volume is
                    // already planned. Preserve actual face/empty facts and
                    // explicitly retire the optional fallback, never invent air.
                    Job->Mesh.reset();Job->Base.reset();Job->PackedMesh.reset();Job->PackedBase.reset();
                    trace::Event("SourceHierarchyUnpublishedParentCompleted",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                }
                const auto Charge=this->Charge(&At->second,Job.get());
                if(!Job->Success)trace::Event("SourceHierarchyWorkerFailed",Job->Generation,Job->FailureStage,Job->Key.X,Job->Key.Y,Job->Key.Z,std::uint64_t(Job->FailureStatus));
                const auto Budget=this->Policy?this->Policy->GetTerrainResidentGeometryBudget():0;
                const auto Converted=this->ConvertedBytes();
                const bool GeometryDenied=Charge.GeometryBytes>Budget||Converted>Budget-std::min(Budget,Charge.GeometryBytes);
                if(Job->Success&&GeometryDenied){
                    trace::Event("SourceHierarchyGeometryDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Charge.GeometryBytes+Converted);
                    this->TraceDeniedInventory();
                    VisualPayloadAccounting Candidate;Candidate.Retain(Job->Base);Candidate.Retain(Job->PackedBase);const auto BaseBytes=Candidate.GeometryBytes;Candidate.Retain(Job->Mesh);Candidate.Retain(Job->PackedMesh);
                    trace::Event("SourceHierarchyCandidateGeometry",Job->Generation,Job->Key.Level,BaseBytes,Candidate.GeometryBytes-BaseBytes,this->GeometryBytes(),Charge.GeometryBytes+Converted);
                }
                else if(!FitsSourceVisualPayload(Charge.Bytes(),Job->Budget,this->PayloadBudget())){
                    trace::Event("SourceHierarchyPayloadDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Charge.Bytes());
                    trace::Event("SourceHierarchyPayloadInventory",Job->Generation,this->PayloadBudget(),Charge.GeometryBytes,Charge.PayloadBytes,Job->Budget,Charge.GetFaceBytes());
                }
                if(!this->Policy||!Job->Success||GeometryDenied||!FitsSourceVisualPayload(Charge.Bytes(),Job->Budget,this->PayloadBudget())){
                    At->second.State=Impl::Status::Failed;++this->Counters.Failures;
                    if(Job->Success&&GeometryDenied&&this->CoarsenOptional()&&this->Sequence!=UINT64_MAX){At->second.State=Impl::Status::Requested;At->second.Generation=++this->Sequence;At->second.BoundaryRecoveryGeneration=0;}
                }
                else{At->second.State=Impl::Status::Ready;At->second.Height=std::move(Job->Height);At->second.ExteriorInteriorBounds=Job->ExteriorInteriorBounds;At->second.ExteriorError=Job->ExteriorError;At->second.ExteriorBounds=Job->ExteriorBounds;At->second.Mesh=std::move(Job->Mesh);At->second.Base=std::move(Job->Base);At->second.PackedMesh=std::move(Job->PackedMesh);At->second.PackedBase=std::move(Job->PackedBase);At->second.Faces=std::move(Job->Faces);At->second.PreparedNeighbors=Impl::Identities(Job->Neighbors);At->second.RejectedNeighbors.clear();At->second.PayloadRetired=false;At->second.DerivedRetired=false;At->second.PublicationDirty=this->Published.contains(Job->Key);At->second.MustRefine=PreserveVisualRefinement(At->second.MustRefine,Job->Refine&&*Job->Refine==Job->Key);At->second.HasDraw=bool(At->second.Mesh||At->second.PackedMesh);At->second.PhysicalCovered=Job->PhysicalCovered&&!At->second.Base&&!At->second.PackedBase;At->second.PhysicalMesh=Job->PhysicalMesh;At->second.CutCurrent=At->second.Coverage==Job->Coverage;this->TouchPresentation(At->second);this->RememberFaces(Job->Key,At->second.Faces,Job->CanonicalEmpty);if(Job->Refine)this->Refine(*Job->Refine);
                    // Only this branch installed current immutable cache data.
                    // Worker Success plus a replacement Ready record is not acceptance.
                    this->ExteriorPreparationChanged(Job->Key);
                }
                if(Job->ExteriorExpansion&&At->second.State==Impl::Status::Ready){
                    At->second.CutCurrent=false;this->ExteriorVolumeCurrent=false;
                    if(Job->Key.Level){At->second.MustRefine=true;this->Refine(Job->Key);}
                    else for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z)if(X||Z){const ExteriorHeightKey K{Job->Key.X+X,Job->Key.Z+Z,0};
                        if(K.IsValid()&&this->ExteriorVolume.size()<this->Capacity().Leaves)this->ExteriorVolume.insert(K);else this->Counters.CapacityLimited=true;}
                    this->ExteriorCell.reset();
                    trace::Event("SourceExteriorCoplanarExpansion",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,this->ExteriorVolume.size());
                }
                if(Job->Exterior&&At->second.State==Impl::Status::Ready&&Job->ExteriorRefine){
                    At->second.MustRefine=true;
                    auto&Refinement=Job->Key.Level?this->ExteriorForced:this->ExteriorVolume;
                    if(Refinement.size()<this->ExteriorRefinementCapacity(bool(Job->Key.Level)))Refinement.insert(Job->Exterior->Key);
                    else{At->second.State=Impl::Status::Failed;++this->Counters.Failures;this->Counters.CapacityLimited=true;}
                    this->ExteriorCell.reset();
                }
                if(RetireCompleted&&At->second.State==Impl::Status::Ready)At->second.PayloadRetired=true;
            }
            Job->Height.reset();Job->Mesh.reset();Job->Base.reset();Job->PackedMesh.reset();Job->PackedBase.reset();Job->Faces.reset();Job->InputBase.reset();Job->InputPackedBase.reset();Job->InputFaces.reset();Job->InputData.reset();Job->InputOverrides.reset();Job->Neighbors.clear();std::vector<SampleBox>{}.swap(Job->ExteriorDomains);
        }
        Tile*Owned(std::string_view Token,SpatialResidencyAudience Issuer){
            if(!Check(Issuer))return nullptr;
            for(auto&[K,V]:Tiles)if(V.State==Status::Generating&&V.Issuer==Issuer&&Clock::now()<V.Deadline&&Token==TokenEpoch+std::to_string(V.Generation))return &V;
            return nullptr;
        }
        bool Prepare(VisualTileKey Key,std::shared_ptr<const std::vector<std::uint8_t>> Data={},std::shared_ptr<const SurfaceMesh> Base={},std::vector<Neighbor> Neighbors={},bool Overlap=false){
            if(ExteriorPendingHold)return false;
            if(Pending||!Policy||Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes)return false;
            if(Overlap){
                const bool Supplied=Data&&!Base&&Neighbors.empty()&&Key.Kind==VisualTileKind::Volume&&CanOverlapSourcePreparation(Key);
                const bool Cut=!Data&&Key.Kind==VisualTileKind::Volume&&(Base||Tiles.at(Key).PackedBase)&&
                    CanOverlapExteriorCut()&&IndependentExteriorCut(Key,Neighbors);
                if(!Supplied&&!Cut)return false;
            }
            else if(Active||HasSourcePreparations())return false;
            const auto WorkBudget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());
            std::size_t Reserved{};ForEachWork([&](const Work& W){Reserved+=W.Budget;});
            if(!FitsSourceVisualPayload(Reserved,WorkBudget,SourcePreparationBudget()))return false;
            auto& Owner=Overlap?*std::ranges::find_if(SourcePreparations,[](const auto& W){return !W;}):Active;
            auto&Tile=Tiles.at(Key);
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Epoch=Epoch;Job->Generation=Tile.Generation;Job->SourceRevision=SourceRevision;Job->Deadline=Clock::now()+Lifetime;
            Job->Budget=WorkBudget;
            Job->Coverage=Tile.Coverage;
            Job->ExteriorDomainCut=ExteriorVolumeCurrent&&ExteriorVolumes&&ExteriorVolumeCuts.contains(Key);
            if(Job->ExteriorDomainCut)Job->ExteriorDomains=ExteriorVolumes->Domains;
            if(Key.Level==0&&!Job->Coverage.empty())if(const auto Fine=Runtime.CapturePhysicalRender()){
                const auto At=Fine->Chunks.find({Key.X,Key.Y,Key.Z});if(At!=Fine->Chunks.end()){Job->PhysicalCovered=true;Job->PhysicalMesh=At->second.Resource.Mesh;}
            }
            Job->Faces=Tile.Faces;
            // Alias only, not a second buffer. The captured work allowance
            // includes raw input through Main collection, even if enqueue fails.
            Job->InputData=Data;
            Job->InputBase=Base;Job->InputPackedBase=Base||Data?nullptr:Tile.PackedBase;Job->InputFaces=Tile.Faces;
            Job->Neighbors=std::move(Neighbors);
            std::vector<VisualTileKey> Inputs{Key};for(const auto&N:Job->Neighbors)Inputs.push_back(N.Coarse.Key);
            Job->OverrideClosure=CaptureVisualOverrideClosure(OverrideIdentities,Inputs);
            if(!Base&&!Job->InputPackedBase)Job->InputOverrides=CaptureVisualOverridePins(Source->GetOverrides(),Key);
            if(Data&&!Base&&!Job->InputPackedBase)Job->Issuer=Tile.Issuer;
            Owner=Job;
            try{
                // Extra jobs' reservations are part of Charge; Active retains
                // its original separate reservation. Never borrow the first
                // job's allowance or omit a canceled/finished retained packet.
                if(!FitsSourceVisualPayload(Charge().Bytes(),Overlap?(Active?Active->Budget:0):Job->Budget,PayloadBudget())){
                    Owner.reset();if(!Overlap)Counters.CapacityLimited=true;return false;}
            }catch(...){
                // Accounting allocates temporary deduplication sets. No job or
                // Loading state exists yet; withdraw the unqueued owner before
                // propagating failure instead of leaving an undrainable slot.
                Owner.reset();throw;
            }
            Tile.State=Status::Loading;Tile.Deadline=Job->Deadline;
            if(Key.Kind==VisualTileKind::Volume&&(Data||(Job->ExteriorDomainCut&&(Job->InputBase||Job->InputPackedBase))))++SourcePreparationAdmissions;
            if(Overlap)trace::Event("SourceHierarchyPreparationOverlap",Job->Generation,SourcePreparationAdmissions,Key.X,Key.Y,Key.Z,Job->Budget);
            if(Overlap&&Data&&MixedPreparationEnabled){bool Plan=false;ForEachWork([&](const Work&W){Plan|=W.ExteriorStage==ExteriorWorkStage::Plan;});
                if(Plan)trace::Event("SourceExteriorMixedBaselineOverlap",Job->Generation,SourcePreparationAdmissions,Key.X,Key.Y,Key.Z,Job->Budget);}
            if(Overlap&&!Data)trace::Event("SourceExteriorCutOverlap",Job->Generation,SourcePreparationAdmissions,Key.X,Key.Y,Key.Z,Job->Budget);
            const auto Queued=SubmitSourceVisualWork([&]{
              const auto Definition=Source->GetDefinition();const auto SourceValue=Source;
              const bool CaptureMaterials=Policy->MaterialBlending;
              Runtime.QueueSourceVisualRead([Job,Data,Definition,SourceValue,CaptureMaterials]()mutable{
                trace::Scope WorkTrace("SourceHierarchyPrepare",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                struct Finished {Work&Job;std::shared_ptr<const std::vector<std::uint8_t>>&Data;~Finished(){Data.reset();Job.Finish();}} Completion{*Job,Data};
                try{
                    const auto DomainBytes=Job->ExteriorDomains.capacity()*sizeof(SampleBox);
                    if(DomainBytes>=Job->Budget){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                    const auto WorkBudget=Job->Budget-DomainBytes;
                    auto Base=Job->InputBase;
                    if(Job->InputPackedBase){
                        Job->FailureStage=12;
                        if(GetPackedVisualMeshDecodeWorkBytes(*Job->InputPackedBase)>WorkBudget)return;
                        auto Decoded=UnpackVisualMesh(*Job->InputPackedBase,Job->Stop.get_token());
                        if(!Decoded){Job->FailureStatus=Decoded.error();return;}Base=std::move(*Decoded);
                        trace::Event("SourceHierarchyBaseDecoded",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,GetPackedVisualMeshBytes(*Job->InputPackedBase));
                    }
                    if(Base)Job->Mesh=Base;
                    else {
                    const auto&Overrides=Job->InputOverrides;
                    Job->FailureStage=1; // immutable halo retrieval/validation
                    std::vector<Sample> Halo(Count,AirSample);
                    // Immutable per-job bounded decode cache. Authored retrieval is
                    // outside Main and never admits these pages to Field/physics.
                    std::map<ChunkKey,std::shared_ptr<const std::vector<Sample>>> Cache;
                    std::size_t ReadGeometryBytes{},ReadOrderBytes{};bool ReadLimited=false;
                    const auto CacheBytes=[&]{std::size_t Bytes=Cache.size()*(sizeof(decltype(Cache)::value_type)+4*sizeof(void*));
                        for(const auto&[K,V]:Cache)if(V)Bytes+=sizeof(std::vector<Sample>)+2*sizeof(void*)+V->capacity()*sizeof(Sample);return Bytes;};
                    const auto ReadFits=[&](std::size_t Encoded){
                        const auto Live=ReadGeometryBytes+ReadOrderBytes+Halo.capacity()*sizeof(Sample)+(Data?Data->capacity():0)+(Job->Faces?sizeof(VisualTileFaces):0);
                        const auto Needed=GetVisualAuthoredReadWorkBytes(Live,CacheBytes(),Encoded);
                        if(Needed<=WorkBudget)return true;
                        if(!ReadLimited)trace::Event("SourceHierarchyReadWorkDenied",Job->Generation,WorkBudget,Job->Key.X,Job->Key.Y,Job->Key.Z,Needed);
                        ReadLimited=true;Job->FailureStatus=SurfaceStatus::WorkLimit;return false;
                    };
                    const auto Read=[&](SamplePoint P)->std::optional<Sample>{
                        if(!IsValid(P))return AirSample;
                        const auto Key=GetChunkKey(P);auto Found=Cache.find(Key);
                        if(Found==Cache.end()){
                            // Evict the old decoded page before acquiring or
                            // decoding a replacement, not after its allocation.
                            if(Cache.size()==2)Cache.erase(Cache.begin());
                            const auto Override=Overrides->find(Key);
                            std::size_t Encoded{};
                            if(Override!=Overrides->end())Encoded=Override->second.Bytes?Override->second.Bytes->capacity():0;
                            else{const auto&Refs=SourceValue->GetBaseline().Chunks;const auto Ref=std::ranges::lower_bound(Refs,Key,{},&TerrainChunkRef::Key);
                                if(Ref!=Refs.end()&&Ref->Key==Key)Encoded=Ref->ByteCount;}
                            // Baseline manifest byte counts are verified bounds
                            // before ReadAuthored's reader/validation decode.
                            if(Encoded&&!ReadFits(Encoded))return {};
                            auto R=Override==Overrides->end()?SourceValue->ReadAuthored(Key):std::expected<SourceRegion,RegionSourceError>(Override->second);
                            if(!R)return {};
                            std::shared_ptr<const std::vector<Sample>> Dense;
                            if(R->Bytes){if(!ReadFits(R->Bytes->capacity()))return {};
                                auto Decoded=DecodeChunk(*R->Bytes,Key,Definition.Grid,Job->Stop.get_token());if(!Decoded)return {};
                                auto Values=std::make_shared<std::vector<Sample>>(32*32*32,AirSample);for(const auto&W:Decoded->Writes)(*Values)[SampleIndex(W.Point)]=W.Value;Dense=Values;}
                            Found=Cache.emplace(Key,std::move(Dense)).first;
                        }
                        return Found->second?(*Found->second)[SampleIndex(P)]:AirSample;
                    };
                    const auto Fill=[&](std::size_t At,SamplePoint P)->SurfaceStatus{
                        if(!IsValid(P)){Halo[At]=AirSample;return SurfaceStatus::Success;}
                        const auto Override=Overrides->find(GetChunkKey(P));
                        if(Data&&Override==Overrides->end()){
                            const auto*B=Data->data()+At*6;const auto Bits=std::uint16_t(B[0]|(B[1]<<8));
                            Halo[At]={std::bit_cast<std::int16_t>(Bits),MaterialId(B[2])|(MaterialId(B[3])<<8)|(MaterialId(B[4])<<16)|(MaterialId(B[5])<<24)};
                            if(!IsValid(Halo[At]))return SurfaceStatus::InvalidInput;
                        }else{auto Value=Read(P);if(!Value){
                            return ReadLimited?SurfaceStatus::WorkLimit:SurfaceStatus::InvalidInput;
                        }Halo[At]=*Value;}
                        return SurfaceStatus::Success;
                    };
                    SurfaceStatus Gather=SurfaceStatus::Success;
                    if(Definition.Kind==RegionSourceKind::Authored){
                        ReadOrderBytes=GetVisualAuthoredHaloOrderWorkBytes();
                        if(!ReadFits(0))Gather=SurfaceStatus::WorkLimit;
                        else{trace::Scope GatherTrace("SourceHierarchyAuthoredHalo",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                            Gather=VisitVisualAuthoredHalo(Job->Key,ReadOrderBytes,Fill,Job->Stop.get_token());}
                        ReadOrderBytes=0; // helper order/stack is gone before extraction/reconstruction
                    }else for(std::size_t At=0;At<Count;++At){
                        if(!(At%64)&&Job->Stop.stop_requested()){Gather=SurfaceStatus::Canceled;break;}
                        Gather=Fill(At,GetVisualAuthoredHaloPoint(Job->Key,At));if(Gather!=SurfaceStatus::Success)break;
                    }
                    if(Gather!=SurfaceStatus::Success){
                        Job->FailureStatus=Gather;
                        if(ReadLimited&&Job->Key.Level){Job->Refine=Job->Key;Job->CanonicalEmpty=false;Job->Success=true;}
                        return;
                    }
                    Job->FailureStage=2;
                    Job->Faces=CaptureVisualTileFaces(Halo,Job->Stop.get_token());if(!Job->Faces)return;
                    auto Mesh=std::make_shared<SurfaceMesh>();
                    {trace::Scope ExtractTrace("SourceHierarchyExtract",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                    Job->FailureStage=3;
                    Job->FailureStatus=ExtractSurface({Halo,32,32,32,Definition.Grid.GetSpacing(),CaptureMaterials},{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},*Mesh,Job->Stop.get_token());
                    if(Job->FailureStatus!=SurfaceStatus::Success){
                        trace::Event("SourceHierarchyExtractionDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,std::uint64_t(Job->FailureStatus));
                        if(RefineVisualExtractionWorkLimit(Job->Key.Level,Job->FailureStatus)){
                            Job->Refine=Job->Key;Job->CanonicalEmpty=false;Job->Success=true;
                            trace::Event("SourceHierarchyExtractionRefinement",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                        }
                        return;
                    }}
                    Job->FailureStage=8;
                    Job->FailureStatus=CompactSurfaceMaterialField(*Mesh);
                    if(Job->FailureStatus!=SurfaceStatus::Success)return;
                    if(Definition.Kind==RegionSourceKind::Authored&&Job->Key.Level&&!Mesh->Indices.empty()){
                        Job->FailureStage=4;
                        VisualPayloadAccounting Retained;Retained.Retain(Mesh);
                        // Exact copy output plus the reconstruction helper's
                        // bounded4096-entry sample map can overlap leaf decode.
                        ReadGeometryBytes=Retained.GeometryBytes+sizeof(SurfaceMesh)+2*sizeof(void*)+
                            Mesh->Vertices.size()*sizeof(SurfaceVertex)+Mesh->Indices.size()*sizeof(std::uint32_t)+
                            Mesh->MaterialField.size()*sizeof(MaterialId)+MaximumVisualAuthoredSampleCacheBytes;
                        if(!ReadFits(MaximumChunkArtifactBytes)){
                            Job->Refine=Job->Key;Job->CanonicalEmpty=false;Job->Success=true;return;
                        }
                        auto Reconstructed=std::make_shared<SurfaceMesh>();
                        Job->FailureStatus=ReconstructVisualEdges(*Mesh,Job->Key,Definition.Grid,Read,*Reconstructed,Job->Stop.get_token());
                        if(ReadLimited)Job->FailureStatus=SurfaceStatus::WorkLimit;
                        if(Job->FailureStatus!=SurfaceStatus::Success){if(RefineVisualExtractionWorkLimit(Job->Key.Level,Job->FailureStatus)){
                            Job->Refine=Job->Key;Job->CanonicalEmpty=false;Job->Success=true;}return;}
                        ReadGeometryBytes=0;
                        Mesh=std::move(Reconstructed);
                    }
                    // The canonical extractor keeps its authored spacing
                    // validation. A derived tile has a uniform instance-space
                    // scale, without admitting a new Field/physics lattice.
                    if(Job->Key.Level){
                        trace::Scope ReductionTrace("SourceHierarchyReduction",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                        SurfaceMesh Reduced;VisualDensityMetrics Metrics;
                        const auto Before=Mesh->Vertices.size()*sizeof(SurfaceVertex)+Mesh->Indices.size()*sizeof(std::uint32_t);
                        const auto ReductionWork=GetSourceVisualReductionWorkBytes(*Mesh);
                        if(ReduceSourceVisual(*Mesh,std::uint32_t(Job->Key.Stride()),WorkBudget,Reduced,Metrics,Job->Stop.get_token())){
                            Mesh=std::make_shared<SurfaceMesh>(std::move(Reduced));
                            trace::Event("SourceReductionError",Job->Generation,Metrics.Collapses,std::llround(Metrics.MaximumDisplacement*Job->Key.Stride()*1e6),
                                std::llround(MaximumSourceVisualReductionErrorMetres*1e6),ReductionWork,Before-Mesh->Vertices.capacity()*sizeof(SurfaceVertex)-Mesh->Indices.capacity()*sizeof(std::uint32_t));
                        }
                    }
                    for(auto&V:Mesh->Vertices){V.Position.X*=Job->Key.Stride();V.Position.Y*=Job->Key.Stride();V.Position.Z*=Job->Key.Stride();}
                    Mesh->Spacing*=Job->Key.Stride();
                    CompactVisualMeshStorage(*Mesh);
                    if(!Mesh->Indices.empty())Job->Mesh=std::move(Mesh);
                    else if(Definition.Kind==RegionSourceKind::Authored&&Job->Key.Level&&std::ranges::all_of(Halo,[](Sample S){return S.Density>=0;})){
                        // A sparse authored feature between coarse sample
                        // points is not proof of canonical air. Refine any
                        // empty positive tile intersecting retained nonair
                        // baseline/override leaves rather than losing it.
                        const auto N=Job->Key.Span();const SampleBox Box{{Job->Key.X*N,Job->Key.Y*N,Job->Key.Z*N},{(Job->Key.X+1)*N,(Job->Key.Y+1)*N,(Job->Key.Z+1)*N}};
                        const auto Intersects=[&](ChunkKey K){return K.X*32<Box.MaxExclusive.X&&(K.X+1)*32>Box.Min.X&&K.Y*32<Box.MaxExclusive.Y&&(K.Y+1)*32>Box.Min.Y&&K.Z*32<Box.MaxExclusive.Z&&(K.Z+1)*32>Box.Min.Z;};
                        for(const auto&R:SourceValue->GetBaseline().Chunks){const auto At=Overrides->find(R.Key);if(Intersects(R.Key)&&(At==Overrides->end()||At->second.Bytes)){Job->Refine=Job->Key;break;}}
                        if(!Job->Refine)for(const auto&Entry:*Overrides)if(Entry.second.Bytes&&Intersects(Entry.first)){Job->Refine=Job->Key;break;}
                    }
                    }
                    Job->Base=Job->Mesh;
                    Job->CanonicalEmpty=!Job->Base&&!Job->Refine;
                    std::shared_ptr<SurfaceMesh> Presentation;
                    if(Job->Base&&!Job->Neighbors.empty()){
                        Job->FailureStage=5;
                        trace::Scope TransitionTrace("SourceHierarchyTransitions",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                        std::shared_ptr<SurfaceMesh> Seamed;
                        for(const auto&N:Job->Neighbors){
                            const auto Overhead=(Data?Data->capacity():0)+sizeof(VisualTileFaces)+65536;
                            auto Coarse=N.Coarse;
                            if(N.Packed){
                                VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);Warm.Retain(Seamed);
                                if(Overhead>WorkBudget||Warm.GeometryBytes>WorkBudget-Overhead||GetPackedVisualMeshDecodeWorkBytes(*N.Packed)>WorkBudget-Overhead-Warm.GeometryBytes){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                                auto Decoded=UnpackVisualMesh(*N.Packed,Job->Stop.get_token());
                                if(!Decoded){Job->FailureStatus=Decoded.error();return;}Coarse.Mesh=std::move(*Decoded);
                            }
                            VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);Warm.Retain(Seamed);Warm.Retain(Coarse.Mesh);
                            if(Overhead>WorkBudget||Warm.GeometryBytes>WorkBudget-Overhead){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                            SurfaceMesh Patch;const auto Status=BuildVisualTransitionFace({Job->Key,Job->Base,Job->Faces},N.Face,Coarse,{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},Patch,Job->Stop.get_token(),WorkBudget-Overhead-Warm.GeometryBytes);
                            Job->FailureStatus=Status;
                            if(Status!=SurfaceStatus::Success){if(Status==SurfaceStatus::Degenerate)Job->Refine=N.Coarse.Key;return;}
                            if(Patch.Indices.empty())continue;
                            if(!Seamed){
                                VisualPayloadAccounting Retained;Retained.Retain(Job->Base);Retained.Retain(Job->Mesh);Retained.Retain(Coarse.Mesh);
                                const auto Extra=sizeof(SurfaceMesh)+MaximumPackedVisualMeshVertices*sizeof(SurfaceVertex)+MaximumPackedVisualMeshIndices*sizeof(std::uint32_t)+Job->Base->MaterialField.size()*sizeof(MaterialId)+
                                    Patch.Vertices.capacity()*sizeof(SurfaceVertex)+Patch.Indices.capacity()*sizeof(std::uint32_t)+Patch.MaterialField.capacity()*sizeof(MaterialId);
                                if(Overhead>WorkBudget||Retained.GeometryBytes>WorkBudget-Overhead||Extra>WorkBudget-Overhead-Retained.GeometryBytes){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                                Seamed=std::make_shared<SurfaceMesh>();Seamed->Spacing=Job->Base->Spacing;Seamed->MaterialField=Job->Base->MaterialField;
                                Seamed->SharedMaterialField=Job->Base->SharedMaterialField;Seamed->MaterialExtent=Job->Base->MaterialExtent;
                                Seamed->Vertices.reserve(MaximumPackedVisualMeshVertices);Seamed->Indices.reserve(MaximumPackedVisualMeshIndices);
                                Seamed->Vertices.insert(Seamed->Vertices.end(),Job->Base->Vertices.begin(),Job->Base->Vertices.end());
                                Seamed->Indices.insert(Seamed->Indices.end(),Job->Base->Indices.begin(),Job->Base->Indices.end());
                            }
                            if(Patch.Vertices.size()>MaximumPackedVisualMeshVertices-Seamed->Vertices.size()||Patch.Indices.size()>MaximumPackedVisualMeshIndices-Seamed->Indices.size()){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                            const auto First=std::uint32_t(Seamed->Vertices.size());Seamed->Vertices.insert(Seamed->Vertices.end(),Patch.Vertices.begin(),Patch.Vertices.end());
                            for(auto Index:Patch.Indices)Seamed->Indices.push_back(First+Index);
                        }
                        if(Seamed){CompactVisualMeshStorage(*Seamed);Presentation=Seamed;Job->Mesh=std::move(Seamed);}
                    }
                    if(Job->Mesh&&!Job->Coverage.empty()){
                        Job->FailureStage=6;
                        trace::Scope CoverageTrace("SourceHierarchyCoverage",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                        auto Cut=std::make_shared<SurfaceMesh>();bool Changed=false;
                        VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);
                        const auto Overhead=(Data?Data->capacity():0)+sizeof(VisualTileFaces)+65536;
                        if(Overhead>WorkBudget||Warm.GeometryBytes>WorkBudget-Overhead){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                        // A verified complete level0 physical substitution owns
                        // the entire old cell, including its closed faces. It
                        // has no retained mixed-domain side to protect here.
                        if(Job->ExteriorDomainCut&&!Job->PhysicalCovered){
                            auto Result=SubtractExteriorVolumeCoverage(*Job->Mesh,Job->Coverage,{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},*Cut,Job->Stop.get_token(),WorkBudget-Overhead-Warm.GeometryBytes);
                            if(!Result){
                                if(Result.error()==ExteriorVolumeClipFailure::NeedsVolume){Job->ExteriorExpansion=true;Job->Mesh.reset();Job->CanonicalEmpty=false;Job->Success=true;return;}
                                Job->FailureStatus=Result.error()==ExteriorVolumeClipFailure::Canceled?SurfaceStatus::Canceled:
                                    Result.error()==ExteriorVolumeClipFailure::AllocationFailure?SurfaceStatus::AllocationFailure:SurfaceStatus::WorkLimit;return;
                            }
                            Changed=*Result;Job->FailureStatus=SurfaceStatus::Success;
                        }else Job->FailureStatus=SubtractVisualCoverage(*Job->Mesh,Job->Coverage,{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},*Cut,Job->Stop.get_token(),&Changed,WorkBudget-Overhead-Warm.GeometryBytes);
                        if(Job->FailureStatus!=SurfaceStatus::Success)return;
                        if(Changed){CompactVisualMeshStorage(*Cut);Presentation=Cut->Indices.empty()?nullptr:Cut;Job->Mesh=Presentation;}
                    }
                    if(Presentation){
                        const auto Before=Job->Mesh->Vertices.size();Job->FailureStage=11;
                        VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);
                        const auto Overhead=(Data?Data->capacity():0)+sizeof(VisualTileFaces)+65536;
                        if(Overhead>WorkBudget||Warm.GeometryBytes>WorkBudget-Overhead){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                        Job->FailureStatus=CompactVisualPresentationVertices(*Presentation,Job->Stop.get_token(),WorkBudget-Overhead-Warm.GeometryBytes);
                        if(Job->FailureStatus!=SurfaceStatus::Success)return;
                        trace::Event("SourceHierarchyPresentationVertices",Job->Generation,Before,Presentation->Vertices.size(),sizeof(SurfaceVertex),sizeof(RenderVertex),
                            (Before-Presentation->Vertices.size())*(sizeof(SurfaceVertex)+sizeof(RenderVertex)));
                    }
                    // A verified canonical physical chunk already supplies this
                    // complete level0 cell. It can never serve as a coarser
                    // transition neighbor. Keep its face facts, release the
                    // duplicate base, and regenerate if coverage changes.
                    if(Job->PhysicalCovered&&!Job->Mesh){
                        const auto Bytes=Job->Base?sizeof(SurfaceMesh)+Job->Base->Vertices.capacity()*sizeof(SurfaceVertex)+Job->Base->Indices.capacity()*sizeof(std::uint32_t)+GetSurfaceMaterialFieldBytes(*Job->Base):0;
                        Job->Base.reset();trace::Event("SourceHierarchyPhysicalDuplicateReleased",Job->Generation,0,Job->Key.X,Job->Key.Y,Job->Key.Z,Bytes);
                    }
                    if(Job->Mesh){
                        Job->ExteriorBounds={glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
                        for(const auto&V:Job->Mesh->Vertices){const glm::vec3 P(V.Position.X,V.Position.Y,V.Position.Z);
                            Job->ExteriorBounds.Minimum=glm::min(Job->ExteriorBounds.Minimum,P);Job->ExteriorBounds.Maximum=glm::max(Job->ExteriorBounds.Maximum,P);}
                    }
                    Presentation.reset();Base.reset();
                    // Pack only final immutable worker outputs. Decoded own
                    // base and one coarse neighbor never escape this worker.
                    // Cold bytes retain all fields/halo exactly and carry no
                    // new source generation or authoring authority.
                    Job->FailureStage=13;
                    const bool Same=Job->Mesh&&Job->Mesh==Job->Base;
                    const auto Pack=[&](std::shared_ptr<const SurfaceMesh>&Raw,std::shared_ptr<const PackedVisualMesh>&Cold){
                        if(!Raw)return;
                        VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);
                        const auto InputBytes=(Data?Data->capacity():0)+sizeof(VisualTileFaces)+65536;
                        const auto PriorCold=Job->PackedBase?GetPackedVisualMeshBytes(*Job->PackedBase):0;
                        if(Warm.GeometryBytes+InputBytes+PriorCold>WorkBudget||MaximumVisualMeshCodecPackWorkBytes>WorkBudget-Warm.GeometryBytes-InputBytes-PriorCold)return;
                        const auto Packed=PackVisualMesh(*Raw,MaximumPackedVisualMeshBytes,Job->Stop.get_token());
                        if(!Packed)return;
                        Cold=*Packed;Raw.reset();
                    };
                    if(Job->Base){
                        if(Job->InputPackedBase){Job->PackedBase=Job->InputPackedBase;Job->Base.reset();}
                        else Pack(Job->Base,Job->PackedBase);
                    }
                    if(Same&&Job->PackedBase){Job->PackedMesh=Job->PackedBase;Job->Mesh.reset();}
                    else Pack(Job->Mesh,Job->PackedMesh);
                    if(Job->PackedBase||Job->PackedMesh){VisualPayloadAccounting Packed;Packed.Retain(Job->PackedBase);Packed.Retain(Job->PackedMesh);
                        trace::Event("SourceHierarchyColdMesh",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Packed.GeometryBytes);}
                    Job->Success=!Job->Stop.stop_requested();
                }catch(const std::bad_alloc&){Job->Success=false;Job->FailureStage=7;Job->FailureStatus=SurfaceStatus::AllocationFailure;}
                catch(...){Job->Success=false;Job->FailureStage=9;Job->FailureStatus=SurfaceStatus::InvalidInput;}
              },[Job]()noexcept{Job->Stop.request_stop();Job->Success=false;Job->FailureStage=14;Job->FailureStatus=SurfaceStatus::Canceled;Job->Finish();});
            },[Job]() noexcept{
                Job->Stop.request_stop();Job->Success=false;Job->FailureStage=14;Job->FailureStatus=SurfaceStatus::Canceled;
                Job->Finish();
            });
            if(!Queued)trace::Event("SourceHierarchySubmissionRejected",Job->Generation,14,Key.X,Key.Y,Key.Z,Key.Level);
            return true;
        }
        bool GenerationInputHeld(VisualTileKey Key)const{
            if(Pending&&IsSourceVisualGenerationInputHeld(Key,Pending->Wanted,Pending->Inputs))return true;
            bool Held=false;ForEachWork([&](const Work& W){Held|=OwnsWorkKey(W,Key)||std::ranges::any_of(W.Neighbors,[&](const auto&N){return N.Coarse.Key==Key;});});return Held;
        }
        std::optional<VisualTileKey> Requested(bool ForGeneration=false,bool NativeOnly=false,
            SourceVisualGenerationSelection*FairSelection=nullptr,std::size_t Generating=0)const{
            if(PlanOptionalEpoch!=OptionalEpoch)return {};
            SourceVisualGenerationSelection Selection;
            Selection.RequiredVolumeFirst=RequiredVolumeFirstEnabled&&bool(FairSelection);
            // A root's first unavailable OWN numerical input is a live typed
            // dependency, including paths that never arm a target-local wait.
            // Reconstruct at most nine hints from this immutable decision;
            // never retain a borrowed Tile, key set or readiness permit.
            std::array<VisualTileKey,9>RootRequests{};std::size_t RootRequestCount{};
            if(FairSelection&&RegionalSelectionMode==2&&Source&&Source->GetExteriorHeight()&&ExteriorPlan&&ExteriorPlan->Roots.size()<=RootRequests.size()){
                trace::Scope RootTrace("SourceHierarchyRootGenerationSelection");
                for(const auto&Root:ExteriorPlan->Roots){if(!ExteriorRootBuildScope(Root))continue;
                    for(const auto&Leaf:ExteriorPlan->Leaves)if(Root.Contains(Leaf.Key)){
                        const auto K=ExteriorRenderKey(Leaf.Key,*Source->GetExteriorHeight(),Source->GetDefinition().Grid);
                        const auto At=Tiles.find(K);if(At==Tiles.end())break;const auto&T=At->second;
                        if(T.State!=Status::Ready||T.MustRefine||!T.Height||(!T.Base&&!T.PackedBase)){
                            if(T.State==Status::Requested&&!T.MustRefine)RootRequests[RootRequestCount++]=K;
                            break; // an already issued/failed/refining blocker is not another request
                        }
                    }
                }
            }
            const bool CanRefine=!FairSelection||CanRefineSourceVisualGeneration(bool(Active||Pending||HasSourcePreparations()),Generating);
            for(const auto&[K,T]:Tiles)if(T.State==Status::Requested&&PlannedKeys.contains(K)&&(!ForGeneration||!GenerationInputHeld(K))){
                const bool Height=K.Kind==VisualTileKind::ExteriorHeight;
                if(!Height&&SimpleExteriorShape())continue;
                if(!Height&&ExteriorPlan&&(!ExteriorVolumes||!ExteriorVolumeCurrent||!ExteriorVolumeCuts.contains(K)))continue;
                if(Height&&ExteriorHasOverrides(*Source,{K.X,K.Z,K.Level}))continue;
                const bool Procedural=Height?(Source->GetExteriorHeight()&&Source->GetExteriorHeight()->Provider==ExteriorHeightProvider::Procedural):Source->GetDefinition().Kind==RegionSourceKind::Procedural;
                if((ForGeneration&&!Procedural)||(NativeOnly&&Procedural))continue;
                auto Center=K.Minimum(Source->GetDefinition().Grid.GetSpacing())+glm::dvec3(K.Span()*Source->GetDefinition().Grid.GetSpacing()*.5);
                if(Height)Center.y=(Source->GetExteriorHeight()->MinimumY+Source->GetExteriorHeight()->MaximumY)*.5;
                const auto Delta=Center-Position;
                const auto Distance=glm::length(Delta);const auto Score=Distance*(1.5-.5*glm::dot(Delta,Forward)/std::max(1.,Distance));
                const auto Refinement=[&](auto Candidate){
                    if(FairSelection&&T.RefinementService)return true;
                    // RequiredParents includes complete balancing cohorts for
                    // canonical and forced refinement. Root discovery remains
                    // its lower tier; necessary non-root siblings run first.
                    if(PriorityKeys.contains(Candidate)&&Plan&&std::ranges::find(Plan->Roots,Candidate)==Plan->Roots.end())return true;
                    const auto Half=[](std::int64_t V){return V/2-(V%2<0);};
                    while(Candidate.Level<VisualTileKey::MaximumLevel){Candidate={Half(Candidate.X),Half(Candidate.Y),Half(Candidate.Z),std::uint8_t(Candidate.Level+1)};
                        const auto At=Tiles.find(Candidate);if(ForcedRefinement.contains(Candidate)||(At!=Tiles.end()&&At->second.MustRefine))return true;}
                    return false;
                };
                const auto RequiredVolume=[&](auto Candidate){return std::ranges::any_of(RequiredRoots,[&](auto R){return R.Contains(Candidate);});};
                const auto Tier=Height?1u:GetSourceVisualRequestTier(K,RequiredFine,PriorityKeys.contains(K),Refinement(K),RequiredVolume(K));
                if(FairSelection&&!Height&&!KeepSourceVisualGenerationCandidate(Tier,CanRefine,bool(K.Level),
                    Tier>1&&!CanRefine&&K.Level&&std::ranges::any_of(OverrideIdentities,[&](const auto&V){return VisualReadsOverride(K,V.Key);})))continue;
                Selection.Consider(K,Tier,Score,std::ranges::find(std::span(RootRequests).first(RootRequestCount),K)!=
                    std::span(RootRequests).first(RootRequestCount).end());
            }
            if(FairSelection)*FairSelection=Selection;
            const auto Chosen=Selection.Choose(HybridGenerationDebt,bool(FairSelection),RegionalSelectionMode==2&&RootGenerationOwed);
            return Chosen?std::optional(Chosen->Key):std::nullopt;
        }
        void NoteGenerationIssued(const SourceVisualGenerationSelection&Selection,VisualTileKey Key,bool Fair){
            if(!Fair)return;
            const auto Chosen=Selection.Choose(HybridGenerationDebt,true,RegionalSelectionMode==2&&RootGenerationOwed);if(!Chosen||Chosen->Key!=Key)return;
            const auto Ordinary=Selection.Choose(HybridGenerationDebt,true);
            const bool RootTurn=RegionalSelectionMode==2&&RootGenerationOwed;
            if(RegionalSelectionMode==2)RootGenerationOwed=!RootGenerationOwed;
            const auto Before=HybridGenerationDebt;
            HybridGenerationDebt=AdvanceSourceVisualGenerationDebt(Before,*Chosen,Selection.Roles,true);
            const auto&T=Tiles.at(Key);
            if(RegionalSelectionMode==2)trace::Event("SourceHierarchyRootGenerationClaim",T.Generation,
                unsigned(RootTurn)|(unsigned(Selection.Root&&Selection.Root->Key==Key)<<1)|
                (unsigned(Ordinary&&Ordinary->Key!=Key)<<2),Key.X,Key.Y,Key.Z,Key.Level);
            trace::Event("SourceHierarchyGenerationClaim",T.Generation,(std::uint64_t(Key.Kind)<<32)|Chosen->Tier,
                Key.X,Key.Y,Key.Z,std::uint64_t(Key.Level)|(std::uint64_t(Selection.Roles)<<8)|
                (std::uint64_t(Before)<<16)|(std::uint64_t(HybridGenerationDebt)<<24));
        }
        bool RefineCanonicalOverride(VisualTileKey Key){
            if(!Key.Level||std::ranges::none_of(OverrideIdentities,[&](const auto&V){return VisualReadsOverride(Key,V.Key);}))return false;
            auto&T=Tiles.at(Key);T.State=Status::Ready;T.MustRefine=true;T.Issuer={};
            T.Base.reset();T.Mesh.reset();T.PackedBase.reset();T.PackedMesh.reset();T.Faces.reset();TouchPresentation(T);T.HasDraw=false;T.DerivedRetired=false;T.PhysicalCovered=false;
            T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
            if(FaceCertificates.erase(Key))++FaceEpoch;ProofKeys.erase(Key);
            if(Published.contains(Key)){
                const VisualTilePublicationCandidate Remove{Key,{}};
                if(Runtime.PublishVisualTiles(std::span(&Remove,1),GeometryBytes())!=EditStatus::Committed){NoteExteriorClear(ExteriorClearReason::FailedTilePublication);Runtime.ClearDistantVisuals();Published.clear();Counters.CapacityLimited=true;}
                else Published.erase(Key);
            }
            Refine(Key);
            trace::Event("SourceHierarchyCanonicalOverrideRefinement",T.Generation,Key.Level,Key.X,Key.Y,Key.Z);
            return true;
        }
        bool Select(VisualTileKey Key,std::set<VisualTileKey>&Wanted)const{
            if(ProofKeys.contains(Key)&&HasEmptyProof(Key)){Wanted.insert(Key);return true;}
            const auto At=Tiles.find(Key);if(At==Tiles.end()||At->second.State!=Status::Ready)return false;
            if(Key.Level&&(!PlannedLeaves.contains(Key)||At->second.MustRefine)){const auto Children=Key.Children();const bool Complete=std::ranges::all_of(Children,[&](const auto&C){const auto I=Tiles.find(C);return (ProofKeys.contains(C)&&HasEmptyProof(C))||(I!=Tiles.end()&&I->second.State==Status::Ready);});
                if(Complete){std::set<VisualTileKey> Cohort;bool All=true;for(const auto&C:Children)All=Select(C,Cohort)&&All;
                    if(All){Wanted.insert(Cohort.begin(),Cohort.end());return true;}}
                if(At->second.MustRefine||std::ranges::any_of(RequiredFine,[&](const auto&F){return Key.Contains(F);}))return false;}
            if(At->second.PayloadRetired)return false;
            Wanted.insert(Key); // empty sampled visuals participate in cover
            return true;
        }
#if defined(GARGANTUAN_WORK_TRACE)
        static unsigned WaitReason(Status Value){
            switch(Value){case Status::Requested:return 2;case Status::Generating:return 3;case Status::Loading:return 4;case Status::Failed:return 5;default:return 0;}
        }
        std::optional<RequiredWait> FirstIncomplete(VisualTileKey Key)const{
            if(ProofKeys.contains(Key)&&HasEmptyProof(Key))return {};
            const auto At=Tiles.find(Key);if(At==Tiles.end())return RequiredWait{{},Key,0,1};
            const auto&T=At->second;if(T.State!=Status::Ready)return RequiredWait{{},Key,T.Generation,WaitReason(T.State)};
            if(Key.Level&&(!PlannedLeaves.contains(Key)||T.MustRefine)){
                std::optional<RequiredWait> Missing;
                for(const auto&C:Key.Children())if(const auto Blocked=FirstIncomplete(C)){Missing=Blocked;break;}
                if(!Missing)return {};
                if(T.MustRefine||T.PayloadRetired||std::ranges::any_of(RequiredFine,[&](auto F){return Key.Contains(F);}))return Missing;
                return {}; // this nonrequired ready parent can validly fall back
            }
            if(T.PayloadRetired)return RequiredWait{{},Key,T.Generation,6};
            return {};
        }
        void TraceRequiredSelection(const std::set<VisualTileKey>&Wanted){
            trace::Scope Trace("SourceHierarchyRequiredDependencies");
            const auto TemporaryBytes=(RequiredFine.size()+RequiredRoots.size())*sizeof(RequiredWait);
            if(!FitsSourceVisualPayload(Charge().Bytes(),TemporaryBytes,PayloadBudget())){
                trace::Event("SourceHierarchyRequiredDiagnosticsDenied",0,0,0,0,0,TemporaryBytes);return;
            }
            std::vector<RequiredWait> Keys,Roots;Keys.reserve(RequiredFine.size());Roots.reserve(RequiredRoots.size());
            std::size_t Ready{},Selected{};
            for(const auto&K:RequiredFine){
                const auto R=std::ranges::find_if(RequiredRoots,[&](auto Root){return Root.Contains(K);});if(R==RequiredRoots.end())continue;
                RequiredWait Value{*R,K};const auto At=Tiles.find(K);
                const bool Proof=ProofKeys.contains(K)&&HasEmptyProof(K);
                Value.Reason=Proof?0:At==Tiles.end()?1:WaitReason(At->second.State);Value.Generation=At==Tiles.end()?0:At->second.Generation;
                Ready+=Proof||(At!=Tiles.end()&&At->second.State==Status::Ready);Selected+=Wanted.contains(K);Value.Selected=Wanted.contains(K);
                const auto Old=std::ranges::find(LastRequiredWait,K,&RequiredWait::Key);
                if(Old==LastRequiredWait.end()||*Old!=Value)trace::Event("SourceHierarchyRequiredKey",Value.Generation,Value.Reason,K.X,K.Y,K.Z,Value.Selected);
                Keys.push_back(Value);
            }
            for(const auto&R:RequiredRoots){auto Value=FirstIncomplete(R).value_or(RequiredWait{R,R,0,0,true});Value.Root=R;
                const auto Old=std::ranges::find(LastRequiredRoots,R,&RequiredWait::Root);
                if(Old==LastRequiredRoots.end()||*Old!=Value){
                    trace::Event("SourceHierarchyRequiredRoot",Value.Generation,R.Level,R.X,R.Y,R.Z,Value.Selected);
                    trace::Event("SourceHierarchyRequiredBlocker",Value.Generation,Value.Reason,Value.Key.X,Value.Key.Y,Value.Key.Z,Value.Key.Level);
                }Roots.push_back(Value);
            }
            const std::array Counts{Keys.size(),Ready,Selected};
            if(Counts!=LastRequiredSelection){LastRequiredSelection=Counts;trace::Event("SourceHierarchyRequiredSelection",Ready,Selected,RequiredRoots.size(),Ready-Selected,RequiredFine.size()-Keys.size(),Keys.size());}
            LastRequiredWait=std::move(Keys);LastRequiredRoots=std::move(Roots);
        }
        void TraceCoverageProgress(){
            trace::Scope ProgressTrace("SourceHierarchyTraceCoverageProgress");
            if(!Plan||!trace::Recording())return;
            std::array<std::uint64_t,21> Value{FaceEpoch,ForcedEpoch,OptionalEpoch,Plan->Leaves.size(),Plan->EmptyLeaves.size(),Tiles.size()};
            for(const auto&[K,T]:Tiles){++Value[6+std::size_t(T.State)];Value[11]+=T.PayloadRetired;Value[12]+=T.DerivedRetired;}
            Value[13]=Published.size();Value[14]=FaceCertificates.size();Value[15]=ForcedRefinement.size();Value[16]=OptionalSplits;
            Value[17]=AddedRecords;Value[18]=PrunedRecords;Value[19]=PrunedReadyRecords;Value[20]=bool(Active)+2*bool(Pending);
            if(Value!=LastCoverageProgress){LastCoverageProgress=Value;
                trace::Event("SourceHierarchyPlanEpochs",FaceEpoch,ForcedEpoch,OptionalEpoch,OptionalSplits,ForcedRefinement.size(),FaceCertificates.size());
                trace::Event("SourceHierarchyPlanInventory",Value[9],Value[6],Value[7],Value[8],Value[10],Tiles.size());
                trace::Event("SourceHierarchyPlanTargets",Plan->Leaves.size(),Plan->EmptyLeaves.size(),Value[11],Value[12],Published.size(),Value[20]);
                trace::Event("SourceHierarchyPlanChurn",AddedRecords,PrunedRecords,PrunedReadyRecords,Plan->Roots.size(),0,0);
            }
            std::array<CoverWait,27> Wait{};
            for(std::size_t I=0;I<Plan->Roots.size();++I){const auto Root=Plan->Roots[I];const auto Missing=FirstIncomplete(Root);
                auto&V=Wait[I];V.Root=Root;V.Key=Missing?Missing->Key:Root;V.Generation=Missing?Missing->Generation:0;V.Reason=Missing?Missing->Reason:0;V.Valid=true;
                const auto Old=std::ranges::find_if(LastCoverageWait,[&](const auto&O){return O.Valid&&O.Root==Root;});
                if(Old==LastCoverageWait.end()||*Old!=V){
                    trace::Event("SourceHierarchyCoverageRoot",V.Generation,Root.Level,Root.X,Root.Y,Root.Z,V.Reason);
                    trace::Event("SourceHierarchyCoverageBlocker",V.Generation,V.Reason,V.Key.X,V.Key.Y,V.Key.Z,V.Key.Level);
                }
            }
            LastCoverageWait=Wait;
        }
        template<class Current>void TraceGroundSupport(const std::shared_ptr<const RenderState>&Render,Current&&IsCurrent){
            if(!GroundProbesEnabled||trace::Owner().Path.empty()||!Policy||Policy->SurfaceView!=TerrainSurfaceView::HybridExterior||
                Clock::now()<NextGroundProbe)return;
            NextGroundProbe=Clock::now()+std::chrono::seconds(1);
            trace::Scope ProbeTrace("SourceGroundProbeCpu");
            const auto Started=trace::Now(),StartedCpu=trace::Cpu();auto&Log=GroundProbeLog::Get();
            if(!GroundProbeOwner)GroundProbeOwner=Log.NewOwner();
            const auto Record=[&](const char*Name,std::uint64_t Id,std::uint64_t Related,std::int64_t X,std::int64_t Y,std::int64_t Z,std::uint64_t Units){
                Log.Append(GroundProbeOwner,{Name,trace::Now(),0,0,trace::ThreadId(),Id,Related,Units,X,Y,Z});
            };
            const auto Index=GroundProbeIndex++%9;const auto Angle=(int(Index%3)-1)*0.5235987755982988;
            glm::dvec2 Direction(Forward.x,Forward.z);const auto Length=glm::length(Direction);
            Direction=Length>1e-8?Direction/Length:glm::dvec2(0,-1);
            Direction={Direction.x*std::cos(Angle)-Direction.y*std::sin(Angle),Direction.x*std::sin(Angle)+Direction.y*std::cos(Angle)};
            const auto Point=glm::dvec2(Position.x,Position.z)+Direction*(ViewDistance*.25*(Index/3+1));
            constexpr std::size_t MaximumTriangles=32768;std::size_t Remaining=MaximumTriangles,Visited{};
            bool Unknown=!Render||SourceRevision!=Source->GetRevision()||ExteriorPendingHold||ExteriorHoldExitPending||
                ObserveExterior().Status!=ExteriorObserverStatus::Exterior;VisualGroundSample Sample;
            const auto Visit=[&](const RenderChunk&Chunk){
                const auto Result=ProbeVisualGround(Chunk,Point,Remaining);
                if(Result.Result==VisualGroundResult::Present)Sample=Result;
                Unknown|=Result.Result==VisualGroundResult::Unknown;
            };
            if(Render&&!Unknown){
                for(const auto&[K,Chunk]:Render->Chunks){
                    if(++Visited>4096){Unknown=true;break;}Visit(Chunk);
                    if(Sample.Result==VisualGroundResult::Present)break;
                }
                if(Sample.Result!=VisualGroundResult::Present)for(const auto&[K,Chunk]:Render->VisualTiles){
                    if(++Visited>4096){Unknown=true;break;}
                    // AABB rejection inside the pure helper is not a positive
                    // witness. Validate the source/Plan/mesh with this exact
                    // existing synchronous GetInfo query before counting it.
                    const auto Result=ProbeVisualGround(Chunk,Point,Remaining);
                    if(Result.Result!=VisualGroundResult::Absent){
                        if(!IsCurrent(K)){Unknown=true;continue;}
                        if(Result.Result==VisualGroundResult::Present){Sample=Result;break;}
                        Unknown=true;
                    }
                }
            }
            if(Sample.Result!=VisualGroundResult::Present&&Unknown)Sample.Result=VisualGroundResult::Unknown;
            trace::Event("SourceGroundProbe",Index,unsigned(Sample.Result),std::llround(Point.x*1000),
                std::llround(Sample.Height*1000),std::llround(Point.y*1000),MaximumTriangles-Remaining);
            trace::Event("SourceGroundProbeContext",Index,Epoch,std::llround(ViewDistance*1000),
                std::llround(Position.y*1000),Visited,Published.size());
            Record("SourceGroundProbe",Index,unsigned(Sample.Result),std::llround(Point.x*1000),std::llround(Sample.Height*1000),std::llround(Point.y*1000),MaximumTriangles-Remaining);
            Record("SourceGroundProbeContext",Index,Epoch,std::llround(ViewDistance*1000),std::llround(Position.y*1000),Visited,Published.size());
            const auto Cpu=trace::Cpu();Log.Append(GroundProbeOwner,{"SourceGroundProbeCpu",Started,trace::Now()-Started,
                Cpu>=StartedCpu?Cpu-StartedCpu:0,trace::ThreadId(),Index,0,0,0,0,0});
        }
        void TraceCoverWait(std::array<CoverWait,27>&Wait,VisualTileKey Key,unsigned Reason,const std::vector<Neighbor>&Neighbors)const{
            // Diagnostic fingerprint only; never an authority or cache key.
            std::uint64_t Signature=14695981039346656037ull;
            const auto Mix=[&](std::uint64_t V){for(unsigned B=0;B<8;++B){Signature^=(V>>(B*8))&255;Signature*=1099511628211ull;}};
            for(const auto&N:Neighbors){Mix(N.Face);Mix(N.Coarse.Key.X);Mix(N.Coarse.Key.Y);Mix(N.Coarse.Key.Z);Mix(N.Coarse.Key.Level);Mix(N.Generation);}
            const auto At=Tiles.find(Key);const auto Generation=At==Tiles.end()?0:At->second.Generation;
            for(std::size_t I=0;I<Plan->Roots.size();++I){const auto Root=Plan->Roots[I];if(!Wait[I].Reason&&(Root.Contains(Key)||Key.Contains(Root)))Wait[I]={Root,Key,Generation,Signature,Reason,true};}
        }
        void EmitCoverWait(std::array<CoverWait,27>&Wait,std::array<CoverWait,27>&Previous,const VisualPublicationCover&Cover,bool Future){
            for(std::size_t I=0;I<Plan->Roots.size();++I){auto&V=Wait[I];const auto Root=Plan->Roots[I];
                if(!V.Reason)V={Root,Root,0,0,Cover.Blocked.contains(Root)?19u:0u,true};
                const auto Old=std::ranges::find_if(Previous,[&](const auto&O){return O.Valid&&O.Root==Root;});
                if(Old==Previous.end()||*Old!=V){
                    trace::Event(Future?"SourceHierarchyFutureRoot":"SourceHierarchyActualRoot",V.Signature,Root.Level,Root.X,Root.Y,Root.Z,V.Reason);
                    trace::Event(Future?"SourceHierarchyFutureBlocker":"SourceHierarchyActualBlocker",V.Generation,V.Key.Level,V.Key.X,V.Key.Y,V.Key.Z,V.Signature);
                }
            }Previous=Wait;
        }
#endif
        bool CoversOld(VisualTileKey Key,const std::set<VisualTileKey>&Wanted)const{
            if(!Plan||Plan->Roots.empty())return false;
            std::array<std::int64_t,3> RootLow{INT64_MAX,INT64_MAX,INT64_MAX},RootHigh{INT64_MIN,INT64_MIN,INT64_MIN};
            for(const auto&R:Plan->Roots){const std::array A{R.X*R.Span(),R.Y*R.Span(),R.Z*R.Span()};for(unsigned I=0;I<3;++I){RootLow[I]=std::min(RootLow[I],A[I]);RootHigh[I]=std::max(RootHigh[I],A[I]+R.Span());}}
            std::array Low{Key.X*Key.Span(),Key.Y*Key.Span(),Key.Z*Key.Span()},High=Low;
            for(unsigned I=0;I<3;++I){High[I]=std::min(Low[I]+Key.Span(),RootHigh[I]);Low[I]=std::max(Low[I],RootLow[I]);if(High[I]<=Low[I])return true;}
            const auto Required=(High[0]-Low[0])*(High[1]-Low[1])*(High[2]-Low[2]);std::int64_t Covered{};
            for(const auto&W:Wanted){const std::array A{W.X*W.Span(),W.Y*W.Span(),W.Z*W.Span()};std::int64_t Volume=1;
                for(unsigned I=0;I<3;++I)Volume*=std::max<std::int64_t>(0,std::min(High[I],A[I]+W.Span())-std::max(Low[I],A[I]));Covered+=Volume;}
            return Covered==Required;
        }
        void CancelPending(){if(Pending)Pending->Stop.request_stop();}
        void PublishGate(unsigned Reason,VisualTileKey Key={},VisualTileKey Other={},std::size_t Wanted=0,std::uint64_t Units=0){
#if defined(GARGANTUAN_WORK_TRACE)
            const auto Signature=std::tuple{Reason,Key,Other,Wanted,Units};if(Signature==LastPublishGate)return;LastPublishGate=Signature;
            trace::Event("SourceHierarchyPublishGate",Units,Reason,Key.X,Key.Y,Key.Z,Wanted);
            if(Reason>=9&&Reason<=11)trace::Event("SourceHierarchyPublishGateNeighbor",Units,Other.Level,Other.X,Other.Y,Other.Z,Key.Level);
#else
            static_cast<void>(Reason);static_cast<void>(Key);static_cast<void>(Other);static_cast<void>(Wanted);static_cast<void>(Units);
#endif
        }
        bool PendingCurrent(const PendingPublication&P,bool CompareBuffers=true,ExteriorQuery*Query=nullptr,VisualPublicationCover*Selected=nullptr)const{
            if(P.Stop.stop_requested()||PhysicalExclusion||!Policy||!Plan||!PhysicalCoverageCurrent()||P.Epoch!=Epoch||P.PolicyRevision!=PolicyRevision)return false;
            if(P.Exterior){std::set<VisualTileKey>Wanted;
                if(!ExteriorPlan||P.ExteriorRoots!=ExteriorPlan->Roots||P.Distance!=ExteriorDistance)return false;
                if(P.Mixed){
                    if(P.FrontierSeed){VisualPublicationCover Cover;std::vector<ExteriorHeightKey>Domains;
                        if(!ExteriorVolumes||!SameExteriorDomains(P.ExteriorDomains,ExteriorVolumes->Domains)||
                        !SelectExteriorFrontier(*P.FrontierSeed,Cover,Query,nullptr,&Domains)||Cover.Retained!=P.Retained||Domains!=P.FrontierDomains)return false;Wanted=std::move(Cover.Wanted);}
                    else if(P.HeightAddition){VisualPublicationCover Cover;if(!SelectExteriorHeightAddition(*P.HeightAddition,Cover,Query)||Cover.Retained!=P.Retained)return false;Wanted=std::move(Cover.Wanted);}
                    else if(!ExteriorVolumes||!SameExteriorDomains(P.ExteriorDomains,ExteriorVolumes->Domains)||!SelectMixedExterior(Wanted,nullptr,Query))return false;
                    for(const auto&[K,Version]:P.ExteriorPlans){const auto At=Tiles.find(K);if(At==Tiles.end()||!At->second.ExteriorPrepared||At->second.ExteriorPrepared->Version!=Version||At->second.ExteriorBuiltVersion!=Version)return false;}}
                else if(!SelectSimpleExterior(Wanted))return false;
                if(Wanted!=P.Wanted)return false;
                // This value belongs to this ONE immutable Main decision.
                // It is not a cross-Step currentness or renderer permit cache.
                if(Selected)Selected->Wanted=std::move(Wanted);
            }else if(CollarUnavailable||P.Roots!=Plan->Roots||P.Required!=RequiredFine||P.Distance!=PlanDistance)return false;
            const auto Fine=Runtime.CapturePhysicalRender();
            if(P.Physical.size()!=(Fine?Fine->Chunks.size():0))return false;
            if(Fine){std::size_t I{};for(const auto&[K,V]:Fine->Chunks){if(P.Physical[I++]!=std::pair{K,V.Resource.Mesh})return false;}}
            for(const auto&S:P.Stamps){
                if(P.Retained.contains(S.Key)&&!Published.contains(S.Key))return false;
                if(S.Empty){if((!ProofKeys.contains(S.Key)&&!P.Retained.contains(S.Key))||!HasEmptyProof(S.Key))return false;continue;}
                const auto At=Tiles.find(S.Key);if(At==Tiles.end())return false;const auto&T=At->second;
                if(P.HeightAddition||P.FrontierSeed){const auto&Expected=P.Retained.contains(S.Key)?T.ExteriorPublished:T.ExteriorPrepared;
                    if(S.ExteriorPlanVersion){if(!Expected||Expected->Version!=S.ExteriorPlanVersion||S.ExteriorPlanIdentity.lock()!=Expected)return false;}
                    else if(Expected)return false;}
                if(T.State!=S.State||(!P.Retained.contains(S.Key)&&T.State!=Status::Ready)||T.Generation!=S.Generation||T.Presentation!=S.Presentation||T.HasDraw!=S.HasDraw||T.CutCurrent!=S.CutCurrent||T.MustRefine!=S.MustRefine||
                    (CompareBuffers&&(T.Mesh!=S.Mesh||T.PackedMesh!=S.PackedMesh))||T.Coverage!=S.Coverage||T.PreparedNeighbors!=S.Neighbors)return false;
                if(P.Retained.contains(S.Key)){
                    if(T.PublishedContent!=S.PublishedContent||T.PublishedVisualMesh!=S.PublishedMesh)return false;
                    if(T.PublishedCoverage!=S.PublishedCoverage||T.PublishedNeighbors!=S.PublishedNeighbors||
                        T.PublishedPhysicalCovered!=S.PublishedPhysicalCovered||T.PublishedPhysicalMesh!=S.PublishedPhysicalMesh||T.PublishedPhysical!=S.PublishedPhysical)return false;
                    const auto Current=Runtime.CaptureRender();const auto At=Current?Current->VisualTiles.find(S.Key):decltype(Current->VisualTiles)::const_iterator{};
                    if(S.PublishedMesh.IsValid()&&(!Current||At==Current->VisualTiles.end()||At->second.Resource.Mesh!=S.PublishedMesh))return false;
                }
            }
            std::size_t I{};for(const auto&V:OverrideIdentities)if(std::ranges::any_of(P.Inputs,[&](auto K){return VisualReadsOverride(K,V.Key);})){
                if(I==P.Overrides.size()||P.Overrides[I++]!=V)return false;}
            return I==P.Overrides.size();
        }
        static void ReleasePendingPins(PendingPublication&P){
            P.Preparation.reset();P.RenderAtAttempt.reset();std::vector<std::uint8_t>{}.swap(P.ChangeKinds);std::vector<VisualTilePublicationCandidate>{}.swap(P.Changes);std::set<VisualTileKey>{}.swap(P.Wanted);
            std::set<VisualTileKey>{}.swap(P.Retained);std::set<VisualTileKey>{}.swap(P.Blocked);
            std::vector<PublicationStamp>{}.swap(P.Stamps);std::vector<VisualOverrideIdentity>{}.swap(P.Overrides);
            std::vector<std::pair<ChunkKey,RenderMeshIdentity>>{}.swap(P.Physical);std::vector<ExteriorHeightKey>{}.swap(P.ExteriorRoots);
            std::vector<SampleBox>{}.swap(P.ExteriorDomains);std::vector<std::pair<VisualTileKey,std::uint64_t>>{}.swap(P.ExteriorPlans);
            std::vector<ExteriorHeightKey>{}.swap(P.FrontierDomains);
            decltype(P.ExteriorVolumeDraws){}.swap(P.ExteriorVolumeDraws);
            std::vector<VisualTileKey>{}.swap(P.Roots);std::vector<VisualTileKey>{}.swap(P.Required);std::vector<VisualTileKey>{}.swap(P.Inputs);
        }
        static void ReleasePublicationResources(PendingPublication&P){
            P.Preparation.reset();
            for(auto&C:P.Changes){C.Visual.reset();C.PackedVisual.reset();}
            for(auto&S:P.Stamps){S.Mesh.reset();S.PackedMesh.reset();S.ExteriorPlan.reset();}
        }
        bool RememberDenied(const std::shared_ptr<PendingPublication>&P,EditStatus Result){
            if(!BackpressureTracking||!IsVisualPublicationCapacityDenial(Result))return false;
            ClearDenied();if(Pending==P)Pending.reset();P->Status=Result;ReleasePublicationResources(*P);Denied=P;
            ++Counters.PublicationDenials;
            // Replacing Pending with its metadata-only descriptor never adds
            // retained buffers or another geometry/preparation reservation.
            if(!FitsSourceVisualPayload(Charge().Bytes(),0,PayloadBudget())){ClearDenied();return false;}
            return true;
        }
        bool DeniedCurrent(std::span<const VisualTilePublicationCandidate>Changes,const VisualPublicationCover&Cover)const{
            if(!Denied||!Policy||!Plan||!BackpressureTracking)return false;
            const auto&P=*Denied;const auto Current=Runtime.CaptureRender();
            if(P.Envelope!=*Policy||P.CapacityRevision!=Runtime.GetVisualCapacityRevision()||P.SourceGeometryBytes!=GeometryBytes()||
                P.HadRender!=bool(Current)||(P.HadRender&&P.RenderAtAttempt.lock()!=Current)||P.Wanted!=Cover.Wanted||
                P.Retained!=Cover.Retained||P.Blocked!=Cover.Blocked||P.Changes.size()!=Changes.size()||!PendingCurrent(P,false))return false;
            for(std::size_t I=0;I<Changes.size();++I){const auto&C=Changes[I];
                const auto Kind=std::uint8_t((C.Visual?1:0)|(C.PackedVisual?2:0));
                if(C.Key!=P.Changes[I].Key||Kind!=P.ChangeKinds[I])return false;
            }
            return true;
        }
        void CollectPublication(){
            trace::Scope CollectTrace("SourceHierarchyCollectPublication");
            if(!Pending)return;
            std::optional<ExteriorQuery>Query(std::in_place);CaptureExteriorQuery(*Query);
            const auto Done=Pending->Done.load(std::memory_order_acquire);
            VisualPublicationCover Cover;
            const bool Current=!(!Done&&Clock::now()>=Pending->Deadline)&&
                PendingCurrent(*Pending,true,&*Query,Done?&Cover:nullptr);
            if(!Current)CancelPending();
            if(!Done)return;
            const auto P=std::move(Pending);
            struct Release{PendingPublication&P;bool KeepMetadata{};~Release(){if(!KeepMetadata)Impl::ReleasePendingPins(P);}}Drain{*P};
            if(!Current){++Counters.Stale;trace::Event("SourceHierarchyPublicationStale",P->Epoch);return;}
            Cover.Blocked=P->Blocked;
            if(P->FrontierSeed||P->HeightAddition)Cover.Retained=P->Retained;
            // PendingCurrent already selected and checked this exact exterior
            // cover/domains. No callback, mutation or yield intervenes before
            // the commit. Reconstruct only the distinct generic volume cover.
            if(!P->Exterior){Cover.Build(Plan->Roots,Published,[&](auto K,auto&Wanted){return Select(K,Wanted);});RetainCurrentPublications(Cover);}
            if(Cover.Wanted!=P->Wanted||Cover.Retained!=P->Retained||Cover.Blocked!=P->Blocked){++Counters.Stale;return;}
            Query.reset(); // no query fact survives the renderer/source commit below
            auto Result=P->Status;
            if(Result==EditStatus::Committed&&!(P->Mixed&&P->Changes.empty()))Result=Runtime.PublishPreparedVisualTiles(P->Changes,GeometryBytes(),P->Preparation);
            if(Result!=EditStatus::Committed){
                trace::Event("SourceHierarchyPreparedPublicationDenied",0,std::uint64_t(Result),0,0,0,GeometryBytes());
                if(Result==EditStatus::Stale||Result==EditStatus::Canceled){++Counters.Stale;return;}
                Counters.CapacityLimited=true;Drain.KeepMetadata=RememberDenied(P,Result);
                if(Result==EditStatus::RenderBytesExceeded)CoarsenOptional();return;
            }
            for(const auto&K:Published)Counters.Retirements+=!P->Wanted.contains(K);
            Counters.Publications+=P->Wanted.size();Published=std::move(P->Wanted);PublishedExterior=P->Exterior;
            if(PublishedExterior&&!P->HeightAddition&&!P->FrontierSeed)for(auto&[K,T]:Tiles)if(K.Kind==VisualTileKind::Volume&&T.State==Status::Generating){
                T.Issuer={};T.State=Status::Requested;T.BoundaryRecoveryGeneration=0;if(Sequence!=UINT64_MAX)T.Generation=++Sequence;else T.State=Status::Failed;++Counters.Stale;}
            const auto Committed=Runtime.CaptureRender();
            for(const auto&C:P->Changes)if(const auto At=Tiles.find(C.Key);At!=Tiles.end())At->second.RetiredDerivedBytes=0;
            for(const auto&C:P->Changes)if(!P->Mixed)if(const auto At=Tiles.find(C.Key);At!=Tiles.end()&&Published.contains(C.Key)){
                // Snapshot vectors were allocated before renderer admission;
                // moving them cannot fail after the actual cohort commits.
                const auto Stamp=std::ranges::lower_bound(P->Stamps,C.Key,{},&PublicationStamp::Key);
                At->second.PublicationDirty=false;At->second.PublishedNeighbors=std::move(Stamp->Neighbors);
                At->second.PublishedContent={Epoch,At->second.Generation,SourceRevision};
                At->second.PublishedVisualMesh={};
                if(Committed)if(const auto Draw=Committed->VisualTiles.find(C.Key);Draw!=Committed->VisualTiles.end())At->second.PublishedVisualMesh=Draw->second.Resource.Mesh;
                At->second.PublishedCoverage=std::move(Stamp->Coverage);At->second.PublishedPhysicalCovered=At->second.PhysicalCovered;
                At->second.PublishedPhysicalMesh=At->second.PhysicalMesh;At->second.PublishedPhysical=std::move(Stamp->PublishedPhysical);
                if(C.Key.Kind==VisualTileKind::ExteriorHeight){At->second.PublishedExteriorBounds=At->second.ExteriorBounds;At->second.PublishedExteriorError=At->second.ExteriorError;}
            }
            if(P->Mixed)for(auto&S:P->Stamps){if(P->Retained.contains(S.Key))continue;const auto At=Tiles.find(S.Key);if(At==Tiles.end())continue;auto&T=At->second;
                T.PublicationDirty=false;T.PublishedContent={Epoch,T.Generation,SourceRevision};T.PublishedNeighbors=std::move(S.Neighbors);
                T.PublishedCoverage=std::move(S.Coverage);T.PublishedPhysical=std::move(S.PublishedPhysical);
                T.PublishedPhysicalCovered=T.PhysicalCovered;T.PublishedPhysicalMesh=T.PhysicalMesh;T.PublishedVisualMesh={};
                if(Committed)if(const auto Draw=Committed->VisualTiles.find(S.Key);Draw!=Committed->VisualTiles.end())T.PublishedVisualMesh=Draw->second.Resource.Mesh;
                if(S.Key.Kind==VisualTileKind::ExteriorHeight){T.ExteriorPublished=T.ExteriorPrepared;T.ExteriorPublishedVersion=T.ExteriorBuiltVersion;
                    T.PublishedExteriorBounds=T.ExteriorBounds;T.PublishedExteriorError=T.ExteriorError;}
            }
            if(P->Mixed){for(auto&[K,Identity]:P->ExteriorVolumeDraws)if(Committed){const auto Draw=Committed->VisualTiles.find(K);
                    if(Draw!=Committed->VisualTiles.end()){const auto&R=Draw->second.Resource;Identity={R.Mesh,R.TopologyRevision,R.VertexRevision};}}
                std::erase_if(P->ExteriorVolumeDraws,[&](const auto&V){return !Published.contains(V.first);});
                ExteriorVolumeDraws=std::move(P->ExteriorVolumeDraws);
            }else ExteriorVolumeDraws.clear();
            ReclaimPublishedDerivatives();
            std::erase_if(Tiles,[&](const auto&V){return !PlannedKeys.contains(V.first)&&!Published.contains(V.first);});
            trace::Event("SourceHierarchyPublicationCommitted",P->Epoch,P->FrontierSeed?2:P->HeightAddition?1:0,0,0,0,Published.size());
            TraceConvergenceCohort(*P,true);
            if(P->FrontierSeed){const auto K=*P->FrontierSeed;
                trace::Event("SourceExteriorFrontierCommitted",P->Epoch,K.Level,K.X,K.Y,K.Z,P->Stamps.size()-P->Retained.size());
                std::size_t Heights{},Volumes{};for(const auto&S:P->Stamps)if(!P->Retained.contains(S.Key)){
                    Heights+=S.Key.Kind==VisualTileKind::ExteriorHeight;Volumes+=S.Key.Kind==VisualTileKind::Volume;}
                trace::Event("SourceExteriorFrontierShape",Heights,Volumes,K.X,K.Y,K.Z,P->Retained.size());}
            if(P->FrontierSeed&&Committed){std::size_t Heights{},Volumes{};
                for(const auto&[K,D]:Committed->VisualTiles){Heights+=K.Kind==VisualTileKind::ExteriorHeight;Volumes+=K.Kind==VisualTileKind::Volume;}
                trace::Event("SourceExteriorFrontierPresentedShape",Heights,Volumes,0,0,0,P->Retained.size());}
            if(P->HeightAddition){const auto R=*P->HeightAddition;
                trace::Event(P->HeightReplacement?"SourceExteriorHeightRootReplaced":"SourceExteriorHeightRootAdded",P->Epoch,R.Level,R.X,0,R.Z,P->Stamps.size()-P->Retained.size());}
        }
        void TraceConvergenceCohort(const PendingPublication&P,bool Committed)const{
#if defined(GARGANTUAN_WORK_TRACE)
            if(!ConvergenceTraceEnabled||!P.ConvergenceCohort||!trace::Recording())return;
            if(Committed){trace::Event("SourceConvergenceCohortCommitted",P.ConvergenceCohort,P.Epoch,0,0,0,Published.size());return;}
            trace::Event("SourceConvergenceCohortQueued",P.ConvergenceCohort,P.Epoch,P.Retained.size(),P.Changes.size(),P.Stamps.size(),P.Wanted.size());
            // The existing bounded immutable snapshot supplies these rows.
            // No second snapshot, pins, query, callback or owner is introduced.
            for(const auto&S:P.Stamps){const auto K=S.Key;const bool Retained=P.Retained.contains(K);
                trace::Event("SourceConvergenceCohortMember",P.ConvergenceCohort,Retained?S.PublishedContent.Generation:S.Generation,
                    K.X,K.Y,K.Z,K.Level|(std::uint64_t(K.Kind)<<8)|(std::uint64_t(Retained)<<16)|
                    (std::uint64_t(S.Empty)<<17)|(std::uint64_t(S.HasDraw)<<18));
                trace::Event("SourceConvergenceCohortPlan",P.ConvergenceCohort,S.ExteriorPlanVersion,K.X,K.Y,K.Z,
                    K.Level|(std::uint64_t(K.Kind)<<8));
            }
            for(const auto&C:P.Changes){const auto K=C.Key;
                trace::Event("SourceConvergenceCohortChange",P.ConvergenceCohort,0,K.X,K.Y,K.Z,
                    K.Level|(std::uint64_t(K.Kind)<<8)|(std::uint64_t(bool(C.Visual))<<16)|(std::uint64_t(bool(C.PackedVisual))<<17));}
#else
            static_cast<void>(P);static_cast<void>(Committed);
#endif
        }
        void QueuePublication(std::vector<VisualTilePublicationCandidate>Changes,VisualPublicationCover Cover,bool Exterior=false,bool Mixed=false,
            std::optional<ExteriorHeightKey>HeightAddition={},std::optional<VisualTileKey>Frontier={},std::vector<ExteriorHeightKey>FrontierDomains={}){
            auto&Wanted=Cover.Wanted;
            if(Changes.empty()&&!Mixed){
                // Certified proof terminals have no renderer resource. Their
                // exact source volume can change without spending mutation or
                // worker slots on no-op null resource candidates.
                ClearDenied();for(const auto&K:Published)Counters.Retirements+=!Wanted.contains(K);
                Counters.Publications+=Wanted.size();Published=std::move(Wanted);PublishedExterior=Exterior;return;
            }
            if(DeniedCurrent(Changes,Cover)){
                Counters.CapacityLimited=true;++Counters.PublicationSuppressed;
                if(std::has_single_bit(Counters.PublicationSuppressed))trace::Event("SourceHierarchyPublicationBackpressure",Counters.PublicationSuppressed,std::uint64_t(Denied->Status),0,0,0,Changes.size());
                return;
            }
            ClearDenied();
            auto P=std::make_shared<PendingPublication>();P->Exterior=Exterior;P->Mixed=Mixed;P->HeightAddition=HeightAddition;
            P->FrontierSeed=Frontier;
            P->FrontierDomains=std::move(FrontierDomains);
            P->HeightReplacement=HeightAddition&&std::ranges::any_of(Published,[&](auto K){return ExteriorRootOverlaps(*HeightAddition,K);});
            if(Exterior)P->ExteriorRoots=ExteriorPlan->Roots;
            if(Mixed){P->ExteriorDomains=ExteriorVolumes->Domains;P->ExteriorPlans.reserve((HeightAddition||Frontier)?Cover.Wanted.size()-Cover.Retained.size():ExteriorKeys.size());
                for(const auto&K:ExteriorKeys)if((!HeightAddition&&!Frontier)||(Cover.Wanted.contains(K)&&!Cover.Retained.contains(K)))P->ExteriorPlans.emplace_back(K,Tiles.at(K).ExteriorPrepared->Version);
                if(Frontier){
                    for(const auto&K:Cover.Wanted)if(K.Kind==VisualTileKind::Volume&&Tiles.at(K).HasDraw){
                        if(Cover.Retained.contains(K)){const auto At=ExteriorVolumeDraws.find(K);if(At==ExteriorVolumeDraws.end())return;P->ExteriorVolumeDraws.emplace(*At);}
                        else P->ExteriorVolumeDraws.emplace(K,decltype(ExteriorVolumeDraws)::mapped_type{});}
                }else if(HeightAddition){for(const auto&[K,Identity]:ExteriorVolumeDraws)if(Cover.Wanted.contains(K))P->ExteriorVolumeDraws.emplace(K,Identity);}
                else for(const auto&K:ExteriorVolumes->Leaves)if(Tiles.at(K).HasDraw)P->ExteriorVolumeDraws.emplace(K,decltype(ExteriorVolumeDraws)::mapped_type{});}
            P->Epoch=Epoch;P->PolicyRevision=PolicyRevision;P->Deadline=Clock::now()+Lifetime;
            P->Changes=std::move(Changes);P->Wanted=std::move(Wanted);P->Retained=std::move(Cover.Retained);P->Blocked=std::move(Cover.Blocked);P->Stamps.reserve(P->Wanted.size());
            P->Roots=Plan->Roots;P->Required=RequiredFine;P->Distance=Exterior?ExteriorDistance:PlanDistance;
            P->Envelope=*Policy;P->CapacityRevision=Runtime.GetVisualCapacityRevision();P->SourceGeometryBytes=GeometryBytes();
            const auto Current=Runtime.CaptureRender();P->HadRender=bool(Current);P->RenderAtAttempt=Current;
            P->ChangeKinds.reserve(P->Changes.size());for(const auto&C:P->Changes)P->ChangeKinds.push_back(std::uint8_t((C.Visual?1:0)|(C.PackedVisual?2:0)));
            std::vector<VisualTileKey>Inputs;Inputs.reserve(P->Wanted.size()*7);
            for(const auto&K:P->Wanted){Inputs.push_back(K);PublicationStamp S;S.Key=K;S.Empty=!Mixed&&(ProofKeys.contains(K)||P->Retained.contains(K))&&HasEmptyProof(K);
                if(!S.Empty){const auto&T=Tiles.at(K);S.State=T.State;S.Generation=T.Generation;S.Presentation=T.Presentation;S.HasDraw=T.HasDraw;S.CutCurrent=T.CutCurrent;S.MustRefine=T.MustRefine;
                    S.Mesh=T.Mesh;S.PackedMesh=T.PackedMesh;S.Coverage=T.Coverage;S.Neighbors=T.PreparedNeighbors;
                    S.PublishedPhysical=CapturePhysicalDependencies(K);
                    if(P->Retained.contains(K)){
                        S.PublishedContent=T.PublishedContent;
                        S.PublishedCoverage=T.PublishedCoverage;S.PublishedNeighbors=T.PublishedNeighbors;
                        S.PublishedPhysicalCovered=T.PublishedPhysicalCovered;S.PublishedPhysicalMesh=T.PublishedPhysicalMesh;S.PublishedPhysical=T.PublishedPhysical;
                        const auto Current=Runtime.CaptureRender();if(Current)if(const auto At=Current->VisualTiles.find(K);At!=Current->VisualTiles.end())S.PublishedMesh=At->second.Resource.Mesh;
                        for(const auto&N:S.PublishedNeighbors)Inputs.push_back(N.Key);
                    }
                    for(const auto&N:S.Neighbors)Inputs.push_back(N.Key);
                    if(Mixed){S.ExteriorPlan=P->Retained.contains(K)?T.ExteriorPublished:T.ExteriorPrepared;
                        if(S.ExteriorPlan){S.ExteriorPlanIdentity=S.ExteriorPlan;S.ExteriorPlanVersion=S.ExteriorPlan->Version;}
                        if(S.ExteriorPlan&&S.ExteriorPlan->Local){for(const auto&H:S.ExteriorPlan->Local->Heights)Inputs.push_back(H.Key);for(const auto&V:S.ExteriorPlan->Local->Volumes)Inputs.push_back(V.Key);}}}
                P->Stamps.push_back(std::move(S));}
            std::ranges::sort(Inputs);Inputs.erase(std::unique(Inputs.begin(),Inputs.end()),Inputs.end());
            P->Overrides=CaptureVisualOverrideClosure(OverrideIdentities,Inputs);
            P->Inputs=std::move(Inputs);
            if(const auto Fine=Runtime.CapturePhysicalRender()){P->Physical.reserve(Fine->Chunks.size());for(const auto&[K,V]:Fine->Chunks)P->Physical.emplace_back(K,V.Resource.Mesh);}
            Pending=P;
#if defined(GARGANTUAN_WORK_TRACE)
            if(ConvergenceTraceEnabled&&ConvergenceCohortSequence!=UINT64_MAX)P->ConvergenceCohort=++ConvergenceCohortSequence;
#endif
            if(P->HeightAddition)for(const auto&C:P->Changes)if(C.Key.Kind==VisualTileKind::Volume&&!P->Wanted.contains(C.Key)){
                const auto At=Tiles.find(C.Key);trace::Event("SourceExteriorDemandRetirementQueued",At==Tiles.end()?0:At->second.Generation,
                    P->HeightAddition->Level,C.Key.X,C.Key.Y,C.Key.Z,P->Epoch);}
            if(P->HeightAddition||P->FrontierSeed)for(const auto&C:P->Changes)if(C.Key.Kind==VisualTileKind::ExteriorHeight&&!P->Wanted.contains(C.Key)){
                const auto At=Tiles.find(C.Key);trace::Event("SourceExteriorHeightRetirementQueued",At==Tiles.end()?0:At->second.Generation,
                    P->FrontierSeed?1:0,C.Key.X,C.Key.Y,C.Key.Z,P->Epoch);}
            if(!FitsSourceVisualPayload(Charge().Bytes(),0,PayloadBudget())){Pending.reset();Counters.CapacityLimited=true;return;}
            if(Mixed&&P->Changes.empty()){TraceConvergenceCohort(*P,false);P->Status=EditStatus::Committed;P->Done.store(true,std::memory_order_release);return;}
            auto Reserved=Runtime.ReserveVisualTilePreparation(P->Changes,GeometryBytes());
            if(!Reserved||!*Reserved){Pending.reset();Counters.CapacityLimited=true;
                const auto Result=Reserved?EditStatus::Unavailable:Reserved.error();RememberDenied(P,Result);
                trace::Event("SourceHierarchyPublicationReserveDenied",0,std::uint64_t(Result),0,0,0,GeometryBytes());return;}
            P->Preparation=std::move(*Reserved);
            if(!FitsSourceVisualPayload(Charge().Bytes(),0,PayloadBudget())){Pending.reset();Counters.CapacityLimited=true;return;}
            SubmitSourceVisualWork(Runtime,[P]{
                    trace::Scope Trace("SourceHierarchyDetachedPublication",P->Epoch);
                    try{P->Status=P->Preparation->Prepare(P->Stop.get_token());}catch(...){P->Status=EditStatus::PreparationFailed;}
                    P->Done.store(true,std::memory_order_release);
                },[P]()noexcept{
                // JobSystem publishes no job when Submit throws. Keep the
                // immutable permit in the ordinary owned drain path, marked
                // complete, instead of leaving an unqueueable pending job.
                P->Stop.request_stop();P->Status=EditStatus::PreparationFailed;P->Done.store(true,std::memory_order_release);
            });
            trace::Event("SourceHierarchyPublicationQueued",P->Epoch,P->Changes.size(),0,0,0,GeometryBytes());
            TraceConvergenceCohort(*P,false);
        }
        template<class Wanted,class Retained,class Visit>void VisitPublicationNeighbors(VisualTileKey K,Wanted&&InWanted,Retained&&InRetained,Visit&&Observe,
            std::optional<VisualTileKey>&ProofRefinement,unsigned*DisappearingFace=nullptr,bool*InputsReady=nullptr)const{
            if(InputsReady)*InputsReady=true;
            if(DisappearingFace)*DisappearingFace=6;
            const auto Fine=Tiles.find(K);
            const auto Certificate=FaceCertificates.find(K);
            // These are current Main-owned source facts: RefreshSource erases
            // every affected halo certificate, completed work revalidates its
            // source/override closure before RememberFaces, and Publish checks
            // the current plan epochs and actual physical snapshot. No pending
            // worker snapshot or retired source epoch supplies a preflight.
            const bool FineCurrent=Fine!=Tiles.end()&&Fine->second.State==Status::Ready&&Fine->second.Faces&&
                (Fine->second.Base||Fine->second.PackedBase)&&Certificate!=FaceCertificates.end();
            const std::array<std::int64_t,3> Low{K.X*K.Span(),K.Y*K.Span(),K.Z*K.Span()};
            for(unsigned Face=0;Face<6;++Face){
                if(K.Level==0){ChunkKey Adjacent{K.X,K.Y,K.Z};auto&A=Face/2==0?Adjacent.X:Face/2==1?Adjacent.Y:Adjacent.Z;A+=(Face&1)?1:-1;
                    if(std::ranges::find(PhysicalKeys,Adjacent)!=PhysicalKeys.end())continue;}
                if(K.Kind==VisualTileKind::Volume&&K.Level==0&&ExteriorVolumeCurrent&&ExteriorVolumes){
                    auto Adjacent=K;auto&A=Face/2==0?Adjacent.X:Face/2==1?Adjacent.Y:Adjacent.Z;A+=(Face&1)?1:-1;
                    // An adjacent coarse CUBE may be selected only for another
                    // clipped island. Across this actual height/outside-demand
                    // side it supplies no volume neighbor or transition patch.
                    if(std::ranges::none_of(ExteriorVolumes->Domains,[&](const auto&D){return GetExteriorVolumeIntersection(Adjacent,D)>0;}))continue;
                }
                const auto Coarse=GetVisualCoveringCoarseNeighbor(K,Face);if(!Coarse)continue;
                if(!InWanted(*Coarse))continue;
                const auto Other=*Coarse;
                const std::array<std::int64_t,3> Next{Other.X*Other.Span(),Other.Y*Other.Span(),Other.Z*Other.Span()};const auto Axis=Face/2;
                if((Face&1?Low[Axis]+K.Span()!=Next[Axis]:Low[Axis]!=Next[Axis]+Other.Span()))continue;
                bool Covers=true;for(const auto A:{VisualFaceU(Face),VisualFaceV(Face)})Covers&=Next[A]<=Low[A]&&Next[A]+Other.Span()>=Low[A]+K.Span();
                if(!Covers)continue;
                const auto Found=Tiles.find(Other);
                if(InputsReady&&(Found==Tiles.end()||Found->second.State!=Status::Ready||Found->second.MustRefine))*InputsReady=false;
                if(HasEmptyProof(Other)&&(ProofKeys.contains(Other)||InRetained(Other))){
                    if(NeedsBalance(K,Other)){ProofRefinement=Other;if(DisappearingFace)*DisappearingFace=6;}
                    continue;
                }
                if(Found==Tiles.end())continue;
                const auto&N=Found->second;
                // Complete empty extraction deliberately has no mesh Base.
                // Retain its selected identity/face facts just like ordinary
                // cut preparation; absence without that proof remains unknown.
                if(InputsReady&&(!N.Faces||(!N.Base&&!N.PackedBase&&!HasEmptyProof(Other))))*InputsReady=false;
                if(FineCurrent&&N.State==Status::Ready&&N.Faces&&RequiresVisualTransitionRefinement(K,Face,Certificate->second,Other)){
                    ProofRefinement=Other;if(DisappearingFace)*DisappearingFace=Face;continue;
                }
                Observe(Neighbor{Face,{Other,N.Base,N.Faces},N.Generation,N.PackedBase});
            }
        }
        std::vector<Neighbor> PublicationNeighbors(VisualTileKey K,const VisualPublicationCover&Cover,
            std::optional<VisualTileKey>&ProofRefinement,unsigned*DisappearingFace=nullptr,bool*InputsReady=nullptr)const{
            std::vector<Neighbor>Result;
            VisitPublicationNeighbors(K,[&](auto N){return Cover.Wanted.contains(N);},[&](auto N){return Cover.Retained.contains(N);},
                [&](Neighbor N){Result.push_back(std::move(N));},ProofRefinement,DisappearingFace,InputsReady);
            return Result;
        }
        bool ExteriorVolumeNeighborsCurrent(VisualTileKey K,const std::vector<NeighborIdentity>&Expected,ExteriorQuery*Query=nullptr)const{
            if(Query){const auto At=Tiles.find(K);
                // Expected identity must equal CURRENT prepared-neighbor
                // metadata before this distinct role can be memoized. Different
                // expectations retain the exact original uncached predicate.
                if(At!=Tiles.end()&&At->second.PreparedNeighbors==Expected)
                    return Query->Check(K,ExteriorQueryFact::VolumeNeighbors,[&]{return ExteriorVolumeNeighborsCurrent(K,Expected);});
            }
            if(!ExteriorVolumeCurrent||!ExteriorVolumes)return false;
            std::size_t At{};bool Matches=true,Ready=true;std::optional<VisualTileKey>Refinement;
            // Same selector, no horizon set or neighbor-buffer allocation.
            // This fences added/missing selected coarse inputs as well as
            // source generations, including inputs outside target potential.
            VisitPublicationNeighbors(K,[&](auto N){return ExteriorVolumeCuts.contains(N);},[](auto){return false;},
                [&](const Neighbor&N){if(At>=Expected.size()||Expected[At]!=N.Identity())Matches=false;++At;},Refinement,nullptr,&Ready);
            return Ready&&!Refinement&&Matches&&At==Expected.size();
        }
        void RetainCurrentPublications(VisualPublicationCover&Cover)const{
            const auto Current=Runtime.CaptureRender();
            Cover.RetainPublished(Published,[&](auto K){
                const auto At=Tiles.find(K);if(At==Tiles.end()||!Current||!Current->VisualTiles.contains(K))return false;
                const auto&T=At->second;
                if(!T.PublicationDirty||T.State!=Status::Ready||T.MustRefine||
                    !T.PublishedVisualMesh.IsValid()||Current->VisualTiles.at(K).Resource.Mesh!=T.PublishedVisualMesh||
                    !T.PublishedContent.Current({Epoch,T.Generation,SourceRevision},PublishedPhysicalCurrent(K,T)))return false;
                std::optional<VisualTileKey> Refinement;
                const auto Neighbors=PublicationNeighbors(K,Cover,Refinement);
                return !Refinement&&Matches(T.PublishedNeighbors,Neighbors);
            });
        }
        bool PrepareExteriorVolumeCuts(std::optional<VisualTileKey>Target={},const SourceVisualQueryDomains*Index=nullptr,std::optional<VisualTileKey>VolumeTarget={}){
            if(ExteriorPendingHold)return false;
            if(!ExteriorVolumeCurrent||!ExteriorVolumes||Active||Pending||PhysicalExclusion||!Policy||!Durable->IsInitialized())return false;
            if(!Target&&!VolumeTarget&&std::ranges::any_of(ExteriorVolumes->Leaves,[&](auto K){const auto At=Tiles.find(K);return At==Tiles.end()||At->second.State!=Status::Ready||At->second.MustRefine;}))return false;
            const auto Metadata=2*ExteriorVolumes->Leaves.size()*(sizeof(VisualTileKey)+4*sizeof(void*))+65536;
            if(!FitsSourceVisualPayload(Charge().Bytes(),Metadata,PayloadBudget())){Counters.CapacityLimited=true;return false;}
            std::optional<SourceVisualQueryDomains>LocalIndex;
            if(Target&&!Index){LocalIndex.emplace();LocalIndex->Capture(ExteriorVolumes->Domains);Index=&*LocalIndex;}
            VisualPublicationCover Cover;
            if(!Target)Cover.Wanted.insert(ExteriorVolumes->Leaves.begin(),ExteriorVolumes->Leaves.end());
            const auto Current=Runtime.CaptureRender();
            for(const auto&K:ExteriorVolumes->Leaves){ExteriorVolumePin Potential;Potential.Key=K;
                if(VolumeTarget&&K!=*VolumeTarget)continue;
                if(Target&&!ExteriorVolumePotential(*Target,Potential,Source->GetDefinition().Grid,ExteriorVolumes->Domains,nullptr,Index))continue;
                const auto At=Tiles.find(K);if(At==Tiles.end()||At->second.State!=Status::Ready||At->second.MustRefine){
                    if(Target&&!VolumeTarget)ArmNumericWait(Target,K,101);
                    TraceExteriorIntake(101,K,At==Tiles.end()?0:At->second.Generation,At==Tiles.end()?0:unsigned(At->second.State)|(unsigned(At->second.MustRefine)<<8),Target);return false;}
                auto&T=At->second;
                // A complete verified level0 physical substitution deliberately
                // released its duplicate CPU base. It has no optional geometry
                // to seam against coarse neighbors. Its role is current only
                // while that EXACT physical resource remains present; never
                // reinterpret the missing duplicate as an empty-source proof
                // or repeatedly reacquire it to satisfy irrelevant seams.
                if(T.State==Status::Ready&&T.PhysicalCovered&&PhysicalMatches(K,T.PhysicalMesh)){
                    T.CutCurrent=true;T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();continue;
                }
                bool InputsReady=true;std::optional<VisualTileKey>Refinement;std::vector<Neighbor>Neighbors;
                if(Target||VolumeTarget)VisitPublicationNeighbors(K,[&](auto N){return ExteriorVolumeCuts.contains(N);},[](auto){return false;},
                    [&](Neighbor N){Neighbors.push_back(std::move(N));},Refinement,nullptr,&InputsReady);
                else Neighbors=PublicationNeighbors(K,Cover,Refinement);
                if(!InputsReady){TraceExteriorIntake(102,K,T.Generation,0,Target);return false;}
                if(Refinement){const auto Prior=ForcedEpoch;Refine(*Refinement);if(Prior!=ForcedEpoch){Tiles.at(*Refinement).MustRefine=true;ExteriorVolumeCurrent=false;}return false;}
                bool Output=!T.HasDraw||T.Mesh||T.PackedMesh;
                if(!Output&&T.DerivedRetired&&!T.PublicationDirty&&Published.contains(K)&&
                    T.PublishedContent.Epoch==Epoch&&T.PublishedContent.Generation==T.Generation&&
                    T.PublishedCoverage==T.Coverage&&T.PublishedNeighbors==T.PreparedNeighbors&&PublishedPhysicalCurrent(K,T)&&Current){
                    const auto Draw=Current->VisualTiles.find(K);Output=Draw!=Current->VisualTiles.end()&&Draw->second.Resource.Mesh==T.PublishedVisualMesh;
                }
                // A retired CPU derivative can stand in only while its exact
                // admitted draw is still present. View/coverage withdrawal may
                // remove that sole representation without changing its cut.
                if(T.CutCurrent&&Matches(T.PreparedNeighbors,Neighbors)&&Output)continue;
                if(!T.RejectedNeighbors.empty()&&Matches(T.RejectedNeighbors,Neighbors)){TraceExteriorIntake(103,K,T.Generation,0,Target);return false;}
                if(T.Base||T.PackedBase){if(!Output)trace::Event("SourceExteriorDerivedReprepare",T.Generation,K.Level,K.X,K.Y,K.Z);
                    std::set<VisualTileKey>{}.swap(Cover.Wanted);Prepare(K,{},T.Base,std::move(Neighbors));return false;}
                if(!T.HasDraw&&HasEmptyProof(K)){
                    for(const auto&N:Neighbors)if(NeedsBalance(K,N.Coarse.Key)){const auto Prior=ForcedEpoch;Refine(N.Coarse.Key);
                        if(Prior!=ForcedEpoch){Tiles.at(N.Coarse.Key).MustRefine=true;ExteriorVolumeCurrent=false;}return false;}
                    T.CutCurrent=true;T.PreparedNeighbors=Identities(Neighbors);continue;
                }
                // A retired/nonempty source is not an empty result. Reclaim
                // only its obsolete derived output, request exact input again.
                T.Mesh.reset();T.PackedMesh.reset();T.DerivedRetired=false;T.PayloadRetired=false;T.Issuer={};
                if(Sequence==UINT64_MAX){Counters.CapacityLimited=true;return false;}T.Generation=++Sequence;T.State=Status::Requested;T.BoundaryRecoveryGeneration=0;return false;
            }
            return true;
        }
        void ExtendExteriorCutBatch(){
            trace::Scope BatchTrace("SourceExteriorExtendCutBatch");
            if(!CanOverlapExteriorCut()||!ExteriorVolumeCurrent||!ExteriorVolumes)return;
            // Prove equality with the original whole-cover Wanted set, then
            // borrow its geometry-only membership without another retained
            // set or a selection/currentness cache across owner mutations.
            if(ExteriorVolumeCuts.size()!=ExteriorVolumes->Leaves.size()||
                !std::ranges::all_of(ExteriorVolumes->Leaves,[&](auto K){return ExteriorVolumeCuts.contains(K);}))return;
            const auto Render=Runtime.CaptureRender();
            for(const auto&K:ExteriorVolumes->Leaves){
                if(!CanOverlapExteriorCut())break;
                const auto At=Tiles.find(K);if(At==Tiles.end())continue;auto&T=At->second;
                // Only immutable already-reconstructed cuts can co-service.
                // Missing sources, empty proofs, balance/refinement and domain
                // changes remain with the original serial structural owner.
                if(T.State!=Status::Ready||T.MustRefine||T.PhysicalCovered||(!T.Base&&!T.PackedBase))continue;
                bool InputsReady=true;std::optional<VisualTileKey>Refinement;
                std::vector<Neighbor>Neighbors;
                VisitPublicationNeighbors(K,[&](auto N){return ExteriorVolumeCuts.contains(N);},[](auto){return false;},
                    [&](Neighbor N){Neighbors.push_back(std::move(N));},Refinement,nullptr,&InputsReady);
                if(!InputsReady||Refinement||!IndependentExteriorCut(K,Neighbors))continue;
                bool Output=!T.HasDraw||T.Mesh||T.PackedMesh;
                if(!Output&&T.DerivedRetired&&!T.PublicationDirty&&Published.contains(K)&&
                    T.PublishedContent.Epoch==Epoch&&T.PublishedContent.Generation==T.Generation&&
                    T.PublishedCoverage==T.Coverage&&T.PublishedNeighbors==T.PreparedNeighbors&&PublishedPhysicalCurrent(K,T)&&Render){
                    const auto Draw=Render->VisualTiles.find(K);Output=Draw!=Render->VisualTiles.end()&&Draw->second.Resource.Mesh==T.PublishedVisualMesh;
                }
                if((T.CutCurrent&&Matches(T.PreparedNeighbors,Neighbors)&&Output)||
                    (!T.RejectedNeighbors.empty()&&Matches(T.RejectedNeighbors,Neighbors)))continue;
                if(!Prepare(K,{},T.Base,std::move(Neighbors),true))break;
            }
        }
        bool QueueExteriorFrontier(VisualTileKey Seed,VisualPublicationCover Cover,
            std::vector<ExteriorHeightKey>Domains,std::optional<ExteriorQuery>&Query){
            std::vector<VisualTilePublicationCandidate>Changes;Changes.reserve(Published.size()+Cover.Wanted.size());
            for(const auto&K:Published)if(!Cover.Wanted.contains(K))Changes.push_back({K,{}});
            const auto Current=Runtime.CaptureRender();
            for(const auto&K:Cover.Wanted)if(!Cover.Retained.contains(K)){const auto&T=Tiles.at(K);
                if(!T.HasDraw){if(Current&&Current->VisualTiles.contains(K))Changes.push_back({K,{}});continue;}
                if(!T.Mesh&&!T.PackedMesh){Query.reset();return false;}Changes.push_back({K,T.Mesh,T.PackedMesh});
            }
            std::ranges::sort(Changes,{},&VisualTilePublicationCandidate::Key);
            Query.reset();QueuePublication(std::move(Changes),std::move(Cover),true,true,{},Seed,std::move(Domains));return bool(Pending);
        }
        bool PrepareExteriorFrontierAction(VisualTileKey Seed,ExteriorFrontierAction Action,std::optional<ExteriorQuery>&Query){
            trace::Event("SourceExteriorFrontierActionSeed",std::uint64_t(Action.Kind),Tiles.at(Action.Key).Generation,Seed.X,Seed.Y,Seed.Z,Seed.Level|(unsigned(Seed.Kind)<<8));
            trace::Event("SourceExteriorFrontierAction",std::uint64_t(Action.Kind),Tiles.at(Action.Key).Generation,Action.Key.X,Action.Key.Y,Action.Key.Z,Action.Key.Level);
            if(Action.Kind==FrontierActionKind::Build)return PrepareExteriorLocalBuild(Action.Key,Query,{},true);
            if(Action.Kind==FrontierActionKind::Pair)return PrepareExteriorRetainedProof(Action.Key,{},Seed,&Query);
            Query.reset();
            if(Action.Kind==FrontierActionKind::VolumeCut){PrepareExteriorVolumeCuts({},nullptr,Action.Key);return bool(Active)||bool(Pending);}
            if(Action.Kind==FrontierActionKind::Plan){
                if(!PrepareExteriorVolumeCuts(Action.Key))return bool(Active)||bool(Pending);
                if(auto Input=CaptureExteriorInputs(Action.Key))return PrepareExteriorTarget(Action.Key,ExteriorWorkStage::Plan,std::move(Input));
            }
            return false;
        }
        bool PrepareBoundaryRecovery(std::optional<ExteriorQuery>&Query,bool&HandoffHeld){
            if(RegionalSelectionMode!=2||Tiles.empty())return false;
            trace::Scope ServiceTrace("SourceExteriorBoundaryRecoverySelection");
            bool Indexed=BoundaryRecoveryIndexComplete;
            if(!BoundaryRecoveryIndexComplete){BoundaryRecoveryFallbackTurn=!BoundaryRecoveryFallbackTurn;Indexed=!BoundaryRecoveryFallbackTurn;}
            auto Next=BoundaryRecoveryCursor?Tiles.upper_bound(*BoundaryRecoveryCursor):Tiles.begin();
            auto Marked=BoundaryRecoveryIndexedCursor?BoundaryRecoveryKeys.upper_bound(*BoundaryRecoveryIndexedCursor):BoundaryRecoveryKeys.begin();
            const auto Available=Indexed?BoundaryRecoveryKeys.size():Tiles.size();
            std::size_t Visited{};
            // Bounded fair discovery, including unmarked/ineligible rows.
            // Cursor progress survives an unqueued attempt; no live map view does.
            for(std::size_t N=0;N<std::min<std::size_t>(64,Available);++N){
                ++Visited;
                auto At=Tiles.end();
                if(Indexed){
                    if(BoundaryRecoveryKeys.empty())break;
                    if(Marked==BoundaryRecoveryKeys.end())Marked=BoundaryRecoveryKeys.begin();
                    const auto Candidate=*Marked++;At=Tiles.find(Candidate);
                    if(At==Tiles.end()||!At->second.BoundaryRecoveryGeneration){BoundaryRecoveryKeys.erase(Candidate);continue;}
                }else{if(Next==Tiles.end())Next=Tiles.begin();At=Next++;}
                const auto Key=At->first;auto&T=At->second;
                if(Indexed)BoundaryRecoveryIndexedCursor=Key;else BoundaryRecoveryCursor=Key;
                if(!T.BoundaryRecoveryGeneration)continue;
                if(Key.Kind!=VisualTileKind::ExteriorHeight||!ExteriorKeys.contains(Key)||T.MustRefine||T.PayloadRetired||
                    T.BoundaryRecoveryGeneration!=T.Generation||T.State==Status::Failed){T.BoundaryRecoveryGeneration=0;BoundaryRecoveryKeys.erase(Key);continue;}
                if(T.State!=Status::Ready||!T.Height||(!T.Base&&!T.PackedBase))continue;
                if(ExteriorPlanCurrent(Key,Query?&*Query:nullptr)){T.BoundaryRecoveryGeneration=0;BoundaryRecoveryKeys.erase(Key);continue;}
                if(!ExteriorRecoveryEligible(Key,ExteriorWorkStage::Plan))continue;
                trace::Event("SourceExteriorBoundaryRecoveryScan",Visited,64,Key.X,Key.Y,Key.Z,T.Generation);
                if(OfferCompletionHandoff()){Query.reset();HandoffHeld=true;return true;}
                const auto Generation=T.Generation;
                trace::Event("SourceExteriorBoundaryRecoveryOpportunity",Generation,Epoch,Key.X,Key.Y,Key.Z,Key.Level);
                Query.reset();bool Submitted=false;
                if(PrepareExteriorVolumeCuts(Key))if(auto Input=CaptureExteriorInputs(Key))
                    PrepareExteriorTarget(Key,ExteriorWorkStage::Plan,std::move(Input),&Submitted,false,true);
                trace::Event("SourceExteriorBoundaryRecoveryResult",Generation,
                    Submitted&&Active?Active->ExteriorVersion:0,Key.X,Key.Y,Key.Z,
                    unsigned(Submitted)|(unsigned(bool(Active))<<1)|(unsigned(bool(Pending))<<2));
                // Even a failed cut/capture can mutate the live forest. Consume
                // this turn and never reuse the caller's older frontier decision.
                return true;
            }
            trace::Event("SourceExteriorBoundaryRecoveryScan",Visited,64);
            return false;
        }
        bool PrepareExteriorRootPlan(std::optional<ExteriorQuery>&Query,bool&HandoffHeld,const std::size_t*OwnedBytes){
            if(!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||
                ExteriorPendingHold||Active||Pending||PhysicalExclusion||!Policy||!Durable->IsInitialized())return false;
            trace::Scope ServiceTrace("SourceExteriorRootPlanService");
            // One failed cut/capture must not monopolize the preparation slot.
            // This is an ordinary service opportunity, not a readiness fact.
            if(!RootPlanOwed){RootPlanOwed=true;trace::Event("SourceExteriorRootPlanOrdinary",0,Epoch);return false;}
            // Even a read-only unsuccessful probe yields the next opportunity.
            // In particular, idle roots must not repeat their full scans every
            // ordinary CPU opportunity after their Plans have become current.
            RootPlanOwed=false;trace::Event("SourceExteriorRootPreparationTurn",0,Epoch);
            if(PrepareBoundaryRecovery(Query,HandoffHeld))return true;
            if(ExteriorPlan->Roots.size()>9)return false; // only ordinary pure-root ordering uses the fixed nine slots
            std::array<std::pair<double,ExteriorHeightKey>,9>Roots{};std::size_t Count{};
            std::array<ExteriorHeightKey,9>EligibleRoots{};std::size_t EligibleCount{};
            const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
            for(const auto&R:ExteriorPlan->Roots){const auto W=R.Span()*Spacing;
                const auto X=std::max({R.X*W-Position.x,0.,Position.x-(R.X+1)*W});
                const auto Z=std::max({R.Z*W-Position.z,0.,Position.z-(R.Z+1)*W});Roots[Count++]={X*X+Z*Z,R};}
            std::ranges::sort(std::span(Roots).first(Count));
            for(std::size_t N=0;N<Count;++N){const auto Root=Roots[N].second;if(!ExteriorRootBuildScope(Root))continue;
                EligibleRoots[EligibleCount++]=Root;
                for(const auto&K:ExteriorKeys){if(!Root.Contains({K.X,K.Z,K.Level}))continue;
                    const auto At=Tiles.find(K);if(At==Tiles.end())continue;const auto&T=At->second;
                    if(T.State!=Status::Ready||T.MustRefine||!T.Height||(!T.Base&&!T.PackedBase)||
                        ExteriorPlanCurrent(K,Query?&*Query:nullptr)||!ExteriorRecoveryEligible(K,ExteriorWorkStage::Plan))continue;
                    if(OfferCompletionHandoff()){Query.reset();HandoffHeld=true;return true;}
                    const auto Generation=T.Generation;
                    trace::Event("SourceExteriorRootPlanOpportunity",Generation,Epoch,K.X,K.Y,K.Z,K.Level);
                    trace::Event("SourceExteriorRootPlanScope",Generation,Root.Level,Root.X,0,Root.Z);
                    // Cut preparation can mutate currentness even without a
                    // queued job. Consume this opportunity and never reuse
                    // the caller's earlier frontier action or query afterward.
                    Query.reset();bool Queued=false;
                    if(PrepareExteriorVolumeCuts(K))if(auto Input=CaptureExteriorInputs(K))
                        PrepareExteriorTarget(K,ExteriorWorkStage::Plan,std::move(Input),&Queued);
                    trace::Event("SourceExteriorRootPlanResult",Generation,
                        Queued&&Active?Active->ExteriorVersion:0,K.X,K.Y,K.Z,
                        unsigned(Queued)|(unsigned(bool(Active))<<1)|(unsigned(bool(Pending))<<2));
                    return true;
                }
            }
            if(!EligibleCount)return false;
            const auto Root=EligibleRoots[RootFrontierCursor%EligibleCount];
            RootFrontierCursor=std::uint8_t((RootFrontierCursor+1)%EligibleCount);
            if(!Query){Query.emplace();CaptureExteriorQuery(*Query);}
            ExteriorRootWait Wait;
            {
                // Destroy the root decision before allocating a new frontier
                // closure. Its failed leaf is an ordering hint, never a permit.
                VisualPublicationCover RootCover;
                const bool Ready=SelectExteriorHeightAddition(Root,RootCover,&*Query,nullptr,&Wait);
                trace::Event("SourceExteriorRootFrontierProbe",Wait.Reason,Epoch,Root.X,0,Root.Z,Root.Level);
                if(Ready||(Wait.Reason!=16&&Wait.Reason!=17)||!Wait.Leaf)return false;
            }
            const auto Seed=*Wait.Leaf;
            VisualPublicationCover Cover;ExteriorFrontierAction Action;std::vector<ExteriorHeightKey>Domains;
            const bool Ready=SelectExteriorFrontier(Seed,Cover,&*Query,&Action,&Domains,OwnedBytes);
            if(!Ready){
                const bool Eligible=Action.Kind==FrontierActionKind::Plan?ExteriorRecoveryEligible(Action.Key,ExteriorWorkStage::Plan):
                    Action.Kind==FrontierActionKind::Build?ExteriorRecoveryEligible(Action.Key,ExteriorWorkStage::Build):true;
                if(Action.Kind==FrontierActionKind::None||!Eligible)return false;
                if(OfferCompletionHandoff()){Query.reset();HandoffHeld=true;return true;}
            }
            trace::Event("SourceExteriorRootFrontierOpportunity",Ready?0:std::uint64_t(Action.Kind),Epoch,Seed.X,Seed.Y,Seed.Z,Seed.Level);
            if(Ready)QueueExteriorFrontier(Seed,std::move(Cover),std::move(Domains),Query);
            else{
                // Drop this selection's allocated sets before the original
                // dispatcher constructs its owned work/capture/proof decision.
                Cover={};std::vector<ExteriorHeightKey>{}.swap(Domains);
                PrepareExteriorFrontierAction(Seed,Action,Query);
            }
            trace::Event("SourceExteriorRootFrontierResult",Ready?0:std::uint64_t(Action.Kind),Active?Active->Generation:0,
                Seed.X,Seed.Y,Seed.Z,unsigned(bool(Active))|(unsigned(bool(Pending))<<1));
            // As with a failed Plan capture, never reuse the caller's older
            // Next/OwnBuild after a dispatcher may have changed live cuts.
            return true;
        }
        bool PublishExteriorFrontier(std::optional<ExteriorQuery>&Query,bool&HandoffHeld){
            trace::Scope SelectionTrace("SourceExteriorFrontierSelection");
            if(!ExteriorPlan||!ExteriorVolumes||!ExteriorVolumeCurrent||SimpleExteriorShape()||Active||Pending||PhysicalExclusion||!Durable->IsInitialized())return false;
            ValidateExteriorQuality(&Query);
            const auto Scratch=65536+(ExteriorKeys.size()+ExteriorVolumes->Domains.size())*2*sizeof(VisualTileKey);
            const auto OwnedBytes=Charge().Bytes();
            if(!FitsSourceVisualPayload(OwnedBytes,Scratch,PayloadBudget()))return false;
            std::vector<VisualTileKey>Seeds;Seeds.reserve(ExteriorKeys.size()+ExteriorVolumes->Domains.size());
            Seeds.insert(Seeds.end(),ExteriorKeys.begin(),ExteriorKeys.end());
            for(const auto&D:ExteriorVolumes->Domains)Seeds.push_back({D.Min.X/32,0,D.Min.Z/32,0});
            std::ranges::sort(Seeds);if(Seeds.empty())return false;
            auto At=ExteriorFrontierCursor?std::ranges::upper_bound(Seeds,*ExteriorFrontierCursor):Seeds.begin();
            Query.emplace();CaptureExteriorQuery(*Query);
            std::optional<std::pair<VisualTileKey,ExteriorFrontierAction>>Next;
            std::optional<VisualTileKey>OwnBuild;
            std::optional<VisualTileKey>ReadySeed;
            for(std::size_t Attempt=0;Attempt<std::min<std::size_t>(4,Seeds.size());++Attempt){
                if(At==Seeds.end())At=Seeds.begin();const auto Seed=*At++;ExteriorFrontierCursor=Seed;
                VisualPublicationCover Cover;ExteriorFrontierAction Action;std::vector<ExteriorHeightKey>Domains;
                ExteriorRootWait FrontierWait;ExteriorRootWait*Diagnostic=nullptr;
#if defined(GARGANTUAN_WORK_TRACE)
                std::size_t DiagnosticSlot=LastExteriorRootWait.size();
                if(trace::Recording())for(std::size_t N=0;N<LastExteriorRootWait.size();++N){const auto&Prior=LastExteriorRootWait[N];
                    if(Prior&&Prior->second.Leaf==Seed&&std::ranges::find(ExteriorPlan->Roots,Prior->first)!=ExteriorPlan->Roots.end()){
                        Diagnostic=&FrontierWait;DiagnosticSlot=N;break;}}
                const bool ConvergenceDecision=ConvergenceTraceEnabled&&trace::Recording();
                if(ConvergenceDecision)Diagnostic=&FrontierWait;
#endif
                // No source/render/owner mutation occurs during this bounded
                // seed scan. Only its fixed accounting snapshot is shared;
                // Queue/Pending/proof callers still take fresh charges.
                const bool Ready=SelectExteriorFrontier(Seed,Cover,&*Query,&Action,&Domains,&OwnedBytes,Diagnostic);
#if defined(GARGANTUAN_WORK_TRACE)
                if(ConvergenceDecision){
                    const auto Key=FrontierWait.Leaf.value_or(VisualTileKey{}),Peer=FrontierWait.Peer.value_or(VisualTileKey{});
                    trace::Event("SourceConvergenceDecision",FrontierWait.Reason,FrontierWait.Generation,Seed.X,Seed.Y,Seed.Z,
                        Seed.Level|(std::uint64_t(Seed.Kind)<<8)|(std::uint64_t(Ready)<<16));
                    trace::Event("SourceConvergenceBlocker",FrontierWait.PlanVersion,FrontierWait.BuiltVersion,Key.X,Key.Y,Key.Z,
                        FrontierWait.Leaf?(Key.Level|(std::uint64_t(Key.Kind)<<8)):UINT64_MAX);
                    trace::Event("SourceConvergencePeer",FrontierWait.Generation,FrontierWait.Flags,Peer.X,Peer.Y,Peer.Z,
                        FrontierWait.Peer?(Peer.Level|(std::uint64_t(Peer.Kind)<<8)):UINT64_MAX);
                }
                if(DiagnosticSlot<LastExteriorFrontierWait.size()){const auto Fingerprint=std::pair{Seed,FrontierWait};
                    if(LastExteriorFrontierWait[DiagnosticSlot]!=Fingerprint){LastExteriorFrontierWait[DiagnosticSlot]=Fingerprint;
                        const auto Key=FrontierWait.Leaf.value_or(VisualTileKey{}),Peer=FrontierWait.Peer.value_or(VisualTileKey{});
                        trace::Event("SourceExteriorFrontierWait",FrontierWait.Reason,FrontierWait.Generation,Seed.X,Seed.Y,Seed.Z,Seed.Level|(unsigned(Seed.Kind)<<8));
                        trace::Event("SourceExteriorFrontierBlocker",FrontierWait.Generation,FrontierWait.Leaf?Key.Level:255,Key.X,Key.Y,Key.Z,FrontierWait.PlanVersion);
                        trace::Event("SourceExteriorFrontierBlockerState",FrontierWait.BuiltVersion,FrontierWait.Peer?Peer.Level:255,Peer.X,Peer.Y,Peer.Z,FrontierWait.Flags);
                    }}
#endif
                if(!Ready){
                    const bool Eligible=Action.Kind==FrontierActionKind::Plan?ExteriorRecoveryEligible(Action.Key,ExteriorWorkStage::Plan):
                        Action.Kind==FrontierActionKind::Build?ExteriorRecoveryEligible(Action.Key,ExteriorWorkStage::Build):true;
                    if(Action.Kind!=FrontierActionKind::None&&Eligible&&!Next)Next=std::pair{Seed,Action};
                    // A replacement closure may stop at an unrelated missing
                    // member before visiting this seed's ready immutable Plan.
                    // Remember only an OWN-input CPU opportunity in this same
                    // bounded scan; it grants no support or seam authority.
                    if(!OwnBuild&&Seed.Kind==VisualTileKind::ExteriorHeight){
                        const auto TileAt=Tiles.find(Seed);
                        if(TileAt!=Tiles.end()){const auto&T=TileAt->second;
                            if(T.State==Status::Ready&&!T.MustRefine&&T.ExteriorPrepared&&
                                (T.ExteriorBuiltVersion!=T.ExteriorPrepared->Version||!ExteriorHeightOutput(Seed,T))&&
                                ExteriorPlanCurrent(Seed,&*Query)&&ExteriorRecoveryEligible(Seed,ExteriorWorkStage::Build)){
                                OwnBuild=Seed;
                            }
                        }
                    }
                    continue;
                }
                if(!PublicationCoalescingEnabled||!PublishedExterior||Published.empty())
                    return QueueExteriorFrontier(Seed,std::move(Cover),std::move(Domains),Query);
                // Keep only an ordered seed identity. Discard this borrowed
                // decision before preparing anything; never retain a ready
                // cover/certificate across a mutation or another Step.
                if(!ReadySeed)ReadySeed=Seed;
            }
            if(ReadySeed){
                const auto Now=Clock::now();
                const bool Due=ExteriorPublicationCoalesceAfter!=Clock::time_point{}&&Now>=ExteriorPublicationCoalesceAfter;
                if(Due||(!Next&&!OwnBuild)){
                    ExteriorPublicationCoalesceAfter={};
                    VisualPublicationCover Cover;ExteriorFrontierAction Action;std::vector<ExteriorHeightKey>Domains;
                    if(SelectExteriorFrontier(*ReadySeed,Cover,&*Query,&Action,&Domains,&OwnedBytes))
                        return QueueExteriorFrontier(*ReadySeed,std::move(Cover),std::move(Domains),Query);
                    // No mutation occurred since the earlier decision. A
                    // refusal remains a refusal; original dispatch follows.
                }else{
                    if(ExteriorPublicationCoalesceAfter==Clock::time_point{})ExteriorPublicationCoalesceAfter=Now+PublicationCoalescingDelay;
                    trace::Event("SourceExteriorPublicationCoalesced",Epoch,Next?unsigned(Next->second.Kind):0,ReadySeed->X,ReadySeed->Y,ReadySeed->Z,ReadySeed->Level);
                }
            }else ExteriorPublicationCoalesceAfter={};
            // A ready frontier above keeps publication priority. Before other
            // CPU work, offer an exact missing Plan in a prospective pure root.
            if(PrepareExteriorRootPlan(Query,HandoffHeld,&OwnedBytes))return true;
            if(!Next&&!OwnBuild){Query.reset();return false;}
            if(OfferCompletionHandoff()){Query.reset();HandoffHeld=true;return true;}
            if(OwnBuild){const auto K=*OwnBuild;const auto&T=Tiles.at(K);
                const bool OwnBlocked=!Next||Next->second.Kind!=FrontierActionKind::Build||Next->second.Key!=K;
                trace::Event("SourceExteriorSeedReadyBuild",T.Generation,T.ExteriorPrepared->Version,K.X,K.Y,K.Z,K.Level|(unsigned(OwnBlocked)<<8));
                return PrepareExteriorLocalBuild(K,Query,{},true);
            }
            const auto[Seed,Action]=*Next;
            return PrepareExteriorFrontierAction(Seed,Action,Query);
        }
        bool PublishExteriorHeightAddition(std::optional<ExteriorQuery>&Query,bool&HandoffHeld){
            trace::Scope SelectionTrace("SourceExteriorHeightAdditionSelection");
            if(!ExteriorPlan||SimpleExteriorShape()||Active||Pending||PhysicalExclusion||!Durable->IsInitialized())return false;
            ValidateExteriorQuality(&Query);
            if(ExteriorPlan->Roots.size()>9)return false;
            std::array<std::pair<double,ExteriorHeightKey>,9>Order{};std::size_t Count{};
            const auto Spacing=Source->GetDefinition().Grid.GetSpacing();
            for(const auto&R:ExteriorPlan->Roots){const auto W=R.Span()*Spacing;
                const auto X=std::max({R.X*W-Position.x,0.,Position.x-(R.X+1)*W});
                const auto Z=std::max({R.Z*W-Position.z,0.,Position.z-(R.Z+1)*W});Order[Count++]={X*X+Z*Z,R};}
            std::ranges::sort(std::span(Order).first(Count));
            Query.emplace();CaptureExteriorQuery(*Query);
            std::optional<std::pair<VisualTileKey,ExteriorHeightKey>>NextProof;
            for(std::size_t N=0;N<Count;++N){const auto Root=Order[N].second;VisualPublicationCover Cover;
                std::optional<VisualTileKey>ProofTarget;
                ExteriorRootWait Wait;ExteriorRootWait*Diagnostic=nullptr;
#if defined(GARGANTUAN_WORK_TRACE)
                if(trace::Recording()){
                    Diagnostic=&Wait;
                    Wait.Flags=unsigned(!ExteriorVolumeCurrent)|(unsigned(PhysicalBusy)<<1)|
                        (unsigned(!ExteriorPlan)<<2)|(unsigned(!ExteriorVolumes)<<3)|
                        (unsigned(ExteriorPlan&&!ExteriorPlan->RequiredComplete)<<4)|
                        (unsigned(ExteriorVolumes&&!ExteriorVolumes->RequiredComplete)<<5);
                }
#endif
                const bool Selected=SelectExteriorHeightAddition(Root,Cover,&*Query,&ProofTarget,Diagnostic);
#if defined(GARGANTUAN_WORK_TRACE)
                if(Diagnostic){
                    if(Wait.Reason==19&&Wait.Leaf&&Wait.Leaf->Kind==VisualTileKind::Volume){
                        const auto Leaf=*Wait.Leaf;const auto At=Tiles.find(Leaf);const auto Current=Runtime.CaptureRender();
                        Wait.Flags|=(unsigned(At!=Tiles.end()&&At->second.HasDraw)<<6)|
                            (unsigned(At!=Tiles.end()&&At->second.PublishedVisualMesh.IsValid())<<7)|
                            (unsigned(HasEmptyProof(Leaf))<<8)|(unsigned(Current&&Current->VisualTiles.contains(Leaf))<<9)|
                            (unsigned(At!=Tiles.end())<<10)|(unsigned(bool(Current))<<11)|
                            (unsigned(At!=Tiles.end()&&bool(At->second.Mesh||At->second.PackedMesh||At->second.Base||At->second.PackedBase))<<12)|
                            (unsigned(At!=Tiles.end()&&At->second.PublishedContent.Epoch!=0)<<13)|
                            (unsigned(At!=Tiles.end()&&At->second.PublishedContent.Generation!=0)<<14)|
                            (unsigned(ExteriorVolumeDraws.contains(Leaf))<<15);
                    }
                    const auto Fingerprint=std::pair{Root,Wait};
                    if(LastExteriorRootWait[N]!=Fingerprint){
                        LastExteriorRootWait[N]=Fingerprint;
                        trace::Event("SourceExteriorRootWait",Wait.Reason,Wait.Generation,Root.X,Root.Level,Root.Z,Wait.PlanVersion);
                        const auto Leaf=Wait.Leaf.value_or(VisualTileKey{}),Peer=Wait.Peer.value_or(VisualTileKey{});
                        trace::Event("SourceExteriorRootLeaf",Wait.Generation,Wait.Leaf?Leaf.Level:255,Leaf.X,Leaf.Y,Leaf.Z,Wait.BuiltVersion);
                        const unsigned Role=!Wait.Peer?0:Root.Contains({Peer.X,Peer.Z,Peer.Level})?1:Published.contains(Peer)?2:3;
                        trace::Event("SourceExteriorRootPeer",Wait.Generation,Wait.Peer?Peer.Level:255,Peer.X,Peer.Y,Peer.Z,Role|(std::uint64_t(Wait.Flags)<<8));
                        if(Wait.Reason==7&&Wait.Peer){const auto At=Tiles.find(Peer);ExteriorInputDiagnostic Input;std::uint64_t Generation{},Version{},Built{};unsigned Flags{};
                            if(At==Tiles.end())Input.Reason=1;
                            else{const auto&T=At->second;Generation=T.Generation;Built=T.ExteriorBuiltVersion;
                                Flags=unsigned(T.State)|(unsigned(T.MustRefine)<<4)|(unsigned(Published.contains(Peer))<<5)|(unsigned(ExteriorKeys.contains(Peer))<<6);
                                if(!T.ExteriorPrepared)Input.Reason=2;
                                else{Version=T.ExteriorPrepared->Version;Flags|=1u<<8;
                                    if(!T.ExteriorPrepared->Plan)Input.Reason=3;
                                    else if(!T.ExteriorPrepared->Local)Input.Reason=4;
                                    else{Flags|=(1u<<9)|(unsigned(T.ExteriorPrepared->Local->HeightReadEnvelope)<<10)|(unsigned(T.ExteriorPrepared->Local->RegionalHeightReads)<<11);
                                        if(ExteriorInputsCurrent(*T.ExteriorPrepared->Local,nullptr,&Input))Input.Reason=0;}}}
                            const auto Bad=Input.Key.value_or(Peer);
                            trace::Event("SourceExteriorPeerPlanState",Generation,Version,Peer.X,Peer.Y,Peer.Z,Flags|(Built?1u<<12:0));
                            trace::Event("SourceExteriorPeerInputFailure",Input.Reason,Input.ExpectedGeneration,Bad.X,Bad.Y,Bad.Z,Input.Key?Bad.Level:255);
                            trace::Event("SourceExteriorPeerInputState",Input.ActualGeneration,Input.Flags,Bad.X,Bad.Y,Bad.Z,Built);
                        }
                        if(Wait.Reason==19&&Wait.Leaf&&Leaf.Kind==VisualTileKind::Volume){
                            // Observer only: no query facts, Eligible event or
                            // scheduling decision comes from this fresh proof.
                            const auto Rejection=EvaluateExteriorRetirement(Leaf,nullptr);
                            trace::Event("SourceExteriorRetirementVeto",Wait.Generation,unsigned(Rejection),Leaf.X,Leaf.Y,Leaf.Z,Leaf.Level);
                            if(Rejection==ExteriorRetirementRejection::Outside)
                                trace::Event("SourceExteriorRetirementDiagnosticMismatch",Wait.Generation,0,Leaf.X,Leaf.Y,Leaf.Z,Leaf.Level);
                        }
                    }
                }
#endif
                if(!Selected){
                    if(ProofTarget&&!NextProof)NextProof=std::pair{*ProofTarget,Root};
                    continue;
                }
                std::vector<VisualTilePublicationCandidate>Changes;Changes.reserve(Published.size()+Cover.Wanted.size()-2*Cover.Retained.size());
                for(const auto&K:Published)if(!Cover.Wanted.contains(K))Changes.push_back({K,{},{}});
                for(const auto&K:Cover.Wanted)if(!Cover.Retained.contains(K)){const auto&T=Tiles.at(K);
                    if(!T.Mesh&&!T.PackedMesh){Query.reset();return false;}Changes.push_back({K,T.Mesh,T.PackedMesh});}
                if(Changes.empty())continue;
                std::ranges::sort(Changes,{},&VisualTilePublicationCandidate::Key);
                Query.reset(); // the exact same root/roles are reselected at collection
                QueuePublication(std::move(Changes),std::move(Cover),true,true,Root);
                return bool(Pending);
            }
            Query.reset();
            if(NextProof){
                if(OfferCompletionHandoff()){HandoffHeld=true;return true;}
                return PrepareExteriorRetainedProof(NextProof->first,NextProof->second);
            }
            return false;
        }
        bool PublishMixedExterior(std::optional<ExteriorQuery>*Query=nullptr){
            if(!ExteriorPlan)return false;
            if(Active||Pending||PhysicalExclusion)return true;
            std::set<VisualTileKey>Wanted;
            const bool SameStep=Query&&Query->has_value();
            if(!SelectMixedExterior(Wanted,nullptr,SameStep?&**Query:nullptr,SameStep))return true;
            const auto Current=Runtime.CaptureRender();std::vector<VisualTilePublicationCandidate>Changes;
            Changes.reserve(Published.size()+Wanted.size());
            for(const auto&K:Published)if(!Wanted.contains(K))Changes.push_back({K,{}});
            for(const auto&K:Wanted){const auto&T=Tiles.at(K);const bool Has=Current&&Current->VisualTiles.contains(K);
                if(!T.HasDraw){if(Has)Changes.push_back({K,{}});continue;}
                const bool Same=Published.contains(K)&&!T.PublicationDirty&&T.PublishedContent.Epoch==Epoch&&T.PublishedContent.Generation==T.Generation&&
                    Has&&Current->VisualTiles.at(K).Resource.Mesh==T.PublishedVisualMesh&&
                    (K.Kind==VisualTileKind::ExteriorHeight?T.ExteriorPublishedVersion==T.ExteriorBuiltVersion:
                        T.PublishedCoverage==T.Coverage&&T.PublishedNeighbors==T.PreparedNeighbors);
                if(!Same){if(!T.Mesh&&!T.PackedMesh)return true;Changes.push_back({K,T.Mesh,T.PackedMesh});}
            }
            if(Changes.empty()&&Published==Wanted&&PublishedExterior)return true;
            std::ranges::sort(Changes,{},&VisualTilePublicationCandidate::Key);
            VisualPublicationCover Cover;Cover.Wanted=std::move(Wanted);
            if(Query)Query->reset(); // no fact survives admission/dispatch
            QueuePublication(std::move(Changes),std::move(Cover),true,true);return true;
        }
        bool PublishSimpleExterior(std::optional<ExteriorQuery>*Query=nullptr){
            // Actual old proxies obey the CURRENT camera/error policy too.
            // They may bridge input latency, but never an exceeded quality
            // bound after the desired plan changes to unequal/fallback leaves.
            ValidateExteriorQuality(Query);
            if(!Plan||Active||Pending||PhysicalExclusion)return true;
            if(!SimpleExteriorShape())return PublishMixedExterior(Query)||PublishedExterior; // never feed height charts into cubic selection
            if(Query)Query->reset(); // separate simple-cover refinement/publication path
            std::set<VisualTileKey>Wanted;std::optional<std::pair<VisualTileKey,unsigned>>Refinement;
            if(!SelectSimpleExterior(Wanted,nullptr,&Refinement)){
                if(Refinement){const auto[K,Reason]=*Refinement;auto&Targets=K.Level?ExteriorForced:ExteriorVolume;
                    if(Targets.size()<ExteriorRefinementCapacity(bool(K.Level))){Targets.insert({K.X,K.Z,K.Level});ExteriorCell.reset();
                        trace::Event("SourceExteriorCompatibilityRefinement",Tiles.at(K).Generation,Reason,K.X,K.Y,K.Z,K.Level);}
                    else Counters.CapacityLimited=true;}
                return true; // old actual cover stays until a compatible cohort exists
            }
            std::vector<VisualTilePublicationCandidate>Changes;Changes.reserve(Published.size()+Wanted.size());
            const auto Render=Runtime.CaptureRender();
            for(const auto&K:Published)if(!Wanted.contains(K))Changes.push_back({K,{}});
            for(const auto&K:Wanted){const auto&T=Tiles.at(K);const auto At=Render?Render->VisualTiles.find(K):decltype(Render->VisualTiles)::const_iterator{};
                if(!Published.contains(K)||T.PublicationDirty||T.PublishedContent.Epoch!=Epoch||T.PublishedContent.Generation!=T.Generation||
                    !Render||At==Render->VisualTiles.end()||At->second.Resource.Mesh!=T.PublishedVisualMesh)Changes.push_back({K,T.Mesh,T.PackedMesh});}
            std::ranges::sort(Changes,{},&VisualTilePublicationCandidate::Key);
            if(Changes.empty())return true;
            VisualPublicationCover Cover;Cover.Wanted=std::move(Wanted);QueuePublication(std::move(Changes),std::move(Cover),true);return true;
        }
        void Publish(){
            trace::Scope PublishTrace("SourceHierarchyPublish");
            if(!Plan||Active||Pending||CollarUnavailable){PublishGate(!Plan?1:Active?2:Pending?3:4);return;}
            if(!PhysicalCoverageCurrent()){PublishGate(5);return;}
            if(!ValidatePublishedCoverage()){PublishGate(5);return;}
            if(PlanForcedEpoch!=ForcedEpoch||PlanFaceEpoch!=FaceEpoch||PlanOptionalEpoch!=OptionalEpoch){PublishGate(6,{}, {},0,FaceEpoch);return;}
            std::set<VisualTileKey> Wanted;std::size_t CompleteRoots{},RequiredNotReady{},Missing{},Forced{};
            for(const auto&Key:Plan->Roots)CompleteRoots+=Select(Key,Wanted);
#if defined(GARGANTUAN_WORK_TRACE)
            for(const auto&K:RequiredFine){const auto At=Tiles.find(K);RequiredNotReady+=At==Tiles.end()||At->second.State!=Status::Ready||!Wanted.contains(K);}
            for(const auto&[K,T]:Tiles){Missing+=PlannedLeaves.contains(K)&&T.State!=Status::Ready;Forced+=T.MustRefine;}
            const std::array Selection{CompleteRoots,Wanted.size(),RequiredNotReady,Missing,Forced};
            if(Selection!=LastPublishSelection){LastPublishSelection=Selection;TraceRequiredSelection(Wanted);trace::Event("SourceHierarchyPublishSelection",Forced,CompleteRoots,Wanted.size(),RequiredNotReady,Missing,Plan->Roots.size());}
#else
            static_cast<void>(CompleteRoots);static_cast<void>(RequiredNotReady);static_cast<void>(Missing);static_cast<void>(Forced);
#endif
            if(Wanted==Published&&std::ranges::none_of(Wanted,[&](const auto&K){const auto At=Tiles.find(K);return At!=Tiles.end()&&At->second.PublicationDirty;})){
                PublishGate(7,{}, {},Wanted.size());return;
            }
            VisualPublicationCover Cover;
            // Main scratch has no additional mesh variants or long-lived pins.
            // A bounded key list and one future neighbor snapshot replace the old
            // intermediate-cover snapshot, which could oscillate indefinitely.
            const auto PreparationScratch=sizeof(std::vector<VisualTileKey>)+Tiles.size()*sizeof(VisualTileKey)+
                2*sizeof(std::vector<Neighbor>)+16*sizeof(Neighbor);
            if(!FitsSourceVisualPayload(Charge().Bytes(),PreparationScratch,PayloadBudget())){
                Counters.CapacityLimited=true;PublishGate(18);return;
            }
            std::vector<VisualTileKey> PreparationKeys;PreparationKeys.reserve(Tiles.size());
            struct Preparation {VisualTileKey Key;std::vector<Neighbor>Neighbors;};
            std::optional<Preparation> NextPreparation;
            unsigned TransitionPreflights{};
            constexpr unsigned MaximumTransitionPreflightsPerStep=8;
#if defined(GARGANTUAN_WORK_TRACE)
            const bool TraceRecording=trace::Recording();
            std::optional<std::array<CoverWait,27>> FutureWait,ActualWait;
            if(TraceRecording){FutureWait.emplace();ActualWait.emplace();}
#endif
            const auto BuildCover=[&]{Cover.Build(Plan->Roots,Published,[&](auto K,auto&Keys){return Select(K,Keys);});RetainCurrentPublications(Cover);};
            BuildCover();
            // Each rejected boundary can roll back only a changing root. A
            // retained root keeps the actual old geometry/signature, never a
            // newly prepared dirty cache entry. Closure is bounded by27 roots.
            for(std::size_t Attempt=0;Attempt<=Plan->Roots.size();++Attempt){
                // This phase closes the FUTURE target using only hard contour,
                // retained-neighbor and rejected-transition incompatibilities.
                // Missing preparation must not roll it back to old neighbors.
                PreparationKeys.clear();NextPreparation.reset();
#if defined(GARGANTUAN_WORK_TRACE)
                if(TraceRecording)*FutureWait={};
#endif
                bool Retry=false;
                const auto BlockChanging=[&](VisualTileKey K){return !Cover.Retained.contains(K)&&Cover.Block(Plan->Roots,K);};
                for(const auto&K:Published)if(!Cover.Wanted.contains(K)&&!CoversOld(K,Cover.Wanted))Retry=Cover.Block(Plan->Roots,K)||Retry;
                if(Retry){BuildCover();continue;}
                for(const auto&K:Cover.Wanted){
                    for(const auto&Other:Cover.Wanted)if(std::abs(int(K.Level)-int(Other.Level))>1&&K.Touches(Other)&&NeedsBalance(K,Other)){
                        const bool Blocked=BlockChanging(K)|BlockChanging(Other);
                        if(Blocked){PublishGate(9,K,Other,Cover.Wanted.size());Retry=true;break;}
                    }
                    if(Retry)break;
                }
                if(Retry){BuildCover();continue;}
                for(const auto&K:Cover.Wanted){
                    if(HasEmptyProof(K)&&(ProofKeys.contains(K)||Cover.Retained.contains(K)))continue;
                    const auto At=Tiles.find(K);if(At==Tiles.end()){Retry=BlockChanging(K);if(Retry)break;continue;}
                    auto&T=At->second;
                    if(!T.HasDraw&&!T.Base&&!T.PackedBase)continue;
                    std::optional<VisualTileKey> ProofRefinement;
                    unsigned DisappearingFace=6;
                    auto Neighbors=PublicationNeighbors(K,Cover,ProofRefinement,&DisappearingFace);
                    const bool Retained=Cover.Retained.contains(K);
                    const bool ActualUnchanged=Published.contains(K)&&(Retained||!T.PublicationDirty);
                    if(ProofRefinement){
                        if(DisappearingFace<6){auto&Coarse=Tiles.at(*ProofRefinement);
                            if(!Coarse.MustRefine){
                                if(TransitionPreflights==MaximumTransitionPreflightsPerStep){PublishGate(20,K,*ProofRefinement,Cover.Wanted.size());return;}
                                ++TransitionPreflights;++Counters.TransitionPreflights;Coarse.MustRefine=true;
                                // Same coarse rejection as the full transition
                                // oracle, discovered before native preparation.
                                trace::Event("SourceHierarchyTransitionPreflight",T.Generation,Coarse.Generation,ProofRefinement->X,ProofRefinement->Y,ProofRefinement->Z,
                                    (std::uint64_t(ProofRefinement->Level)<<8)|DisappearingFace);
                            }
                        }
                        Refine(*ProofRefinement);PublishGate(10,K,*ProofRefinement,Cover.Wanted.size());
                        Retry=BlockChanging(K)|BlockChanging(*ProofRefinement);
                        if(Retry)break;
                        continue; // both are unchanged parts of the old cohort
                    }
                    const bool SignatureCurrent=Matches(ActualUnchanged?T.PublishedNeighbors:T.PreparedNeighbors,Neighbors);
                    if(SignatureCurrent&&(ActualUnchanged||T.CutCurrent)&&
                        (ActualUnchanged||!T.DerivedRetired))continue;
#if defined(GARGANTUAN_WORK_TRACE)
                    if(TraceRecording){const bool TraceInputs=(T.Base||T.PackedBase)&&std::ranges::all_of(Neighbors,[](const auto&N){return N.Coarse.Mesh||N.Packed;});
                        TraceCoverWait(*FutureWait,K,Retained?16:!TraceInputs?17:!T.CutCurrent?12:T.DerivedRetired?13:14,Neighbors);}
#endif
                    if(Retained){
                        // Old fine geometry cannot gain/lose a transition patch
                        // merely because an adjacent root is now ready. Defer
                        // those changing neighbors until this whole root can join.
                        for(const auto&N:Neighbors)Retry=BlockChanging(N.Coarse.Key)||Retry;
                        for(const auto&N:T.PublishedNeighbors)Retry=BlockChanging(N.Key)||Retry;
                        if(Retry)break;
                        continue;
                    }
                    if(!Neighbors.empty()&&Matches(T.RejectedNeighbors,Neighbors)){
                        PublishGate(11,K,Neighbors.front().Coarse.Key,Cover.Wanted.size(),T.Generation);
                        Retry=BlockChanging(K);if(Retry)break;continue;
                    }
                    const bool InputsReady=(T.Base||T.PackedBase)&&std::ranges::all_of(Neighbors,[](const auto&N){return N.Coarse.Mesh||N.Packed;});
                    PreparationKeys.push_back(K);
                    if(InputsReady&&!NextPreparation)NextPreparation=Preparation{K,std::move(Neighbors)};
                }
                if(Retry){BuildCover();continue;}
                break;
            }
            // A dirty planning epoch may have just requested exact refinement.
            // The old compatible cover can stay, but no new candidate uses a
            // mixture of planning identities before Update reconstructs it.
            if(PlanForcedEpoch!=ForcedEpoch){PublishGate(6,{}, {},Cover.Wanted.size(),FaceEpoch);return;}
#if defined(GARGANTUAN_WORK_TRACE)
            if(TraceRecording)EmitCoverWait(*FutureWait,LastFutureWait,Cover,true);
            const std::array<std::size_t,4>FutureCounts{Cover.Wanted.size(),Cover.Retained.size(),Cover.Blocked.size(),PreparationKeys.size()};
#endif
            if(NextPreparation){const auto&T=Tiles.at(NextPreparation->Key);
                PublishGate(!T.CutCurrent?12:T.DerivedRetired?13:14,NextPreparation->Key,{},Cover.Wanted.size(),T.Generation);}
            // Preparation retains the immutable stable FUTURE signature. Only
            // actual publication falls back to old roots while work is missing.
            // Two adjacent changing roots can therefore prepare both new sides
            // and commit together, rather than continually preparing old sides.
            Cover.HoldUnprepared(Plan->Roots,Published,PreparationKeys,[&](auto K,auto&Keys){return Select(K,Keys);});
            RetainCurrentPublications(Cover);
            for(std::size_t Attempt=0;Attempt<=Plan->Roots.size();++Attempt){
#if defined(GARGANTUAN_WORK_TRACE)
                if(TraceRecording)*ActualWait={};
#endif
                bool Retry=false;
                const auto BlockChanging=[&](VisualTileKey K){return !Cover.Retained.contains(K)&&Cover.Block(Plan->Roots,K);};
                for(const auto&K:Published)if(!Cover.Wanted.contains(K)&&!CoversOld(K,Cover.Wanted))Retry=Cover.Block(Plan->Roots,K)||Retry;
                if(Retry){BuildCover();continue;}
                for(const auto&K:Cover.Wanted){
                    for(const auto&Other:Cover.Wanted)if(std::abs(int(K.Level)-int(Other.Level))>1&&K.Touches(Other)&&NeedsBalance(K,Other)){
                        Retry=BlockChanging(K)|BlockChanging(Other);if(Retry)break;
                    }
                    if(Retry)break;
                }
                if(Retry){BuildCover();continue;}
                for(const auto&K:Cover.Wanted){
                    if(HasEmptyProof(K)&&(ProofKeys.contains(K)||Cover.Retained.contains(K)))continue;
                    const auto At=Tiles.find(K);if(At==Tiles.end()){Retry=BlockChanging(K);if(Retry)break;continue;}
                    const auto&T=At->second;if(!T.HasDraw&&!T.Base&&!T.PackedBase)continue;
                    std::optional<VisualTileKey> ProofRefinement;const auto Neighbors=PublicationNeighbors(K,Cover,ProofRefinement);
                    const bool Retained=Cover.Retained.contains(K),ActualUnchanged=Published.contains(K)&&(Retained||!T.PublicationDirty);
                    if(!ProofRefinement&&Matches(ActualUnchanged?T.PublishedNeighbors:T.PreparedNeighbors,Neighbors)&&
                        (ActualUnchanged||T.CutCurrent)&&(ActualUnchanged||!T.DerivedRetired))continue;
#if defined(GARGANTUAN_WORK_TRACE)
                    if(TraceRecording)TraceCoverWait(*ActualWait,K,ProofRefinement?10:Retained?16:!T.CutCurrent?12:T.DerivedRetired?13:14,Neighbors);
#endif
                    if(Retained){for(const auto&N:Neighbors)Retry=BlockChanging(N.Coarse.Key)||Retry;
                        for(const auto&N:T.PublishedNeighbors)Retry=BlockChanging(N.Key)||Retry;
                        if(ProofRefinement)Retry=BlockChanging(*ProofRefinement)||Retry;
                    }else Retry=BlockChanging(K);
                    if(Retry)break;
                }
                if(Retry){BuildCover();continue;}
                break;
            }
#if defined(GARGANTUAN_WORK_TRACE)
            if(TraceRecording)EmitCoverWait(*ActualWait,LastActualWait,Cover,false);
            const std::array<std::size_t,7>CoverCounts{FutureCounts[0],FutureCounts[1],FutureCounts[2],FutureCounts[3],Cover.Wanted.size(),Cover.Retained.size(),Cover.Blocked.size()};
            if(TraceRecording&&CoverCounts!=LastCoverProgress){LastCoverProgress=CoverCounts;
                trace::Event("SourceHierarchyFutureCover",0,FutureCounts[3],FutureCounts[0],FutureCounts[1],FutureCounts[2],0);
                trace::Event("SourceHierarchyActualCover",0,0,Cover.Wanted.size(),Cover.Retained.size(),Cover.Blocked.size(),0);
            }
#endif
            // Scratch headroom is not an owner reservation. Return the key
            // allocation before either admission below performs its own Charge.
            std::vector<VisualTileKey>{}.swap(PreparationKeys);
            std::vector<VisualTilePublicationCandidate> Changes;
            const auto Render=Runtime.CaptureRender();
            for(const auto&Key:Published)if(!Cover.Wanted.contains(Key)&&Render&&Render->VisualTiles.contains(Key))Changes.push_back({Key,{}});
            for(const auto&Key:Cover.Wanted)if(!Cover.Retained.contains(Key)&&(!Published.contains(Key)||(!ProofKeys.contains(Key)&&Tiles.at(Key).PublicationDirty))){
                if(ProofKeys.contains(Key)){if(Render&&Render->VisualTiles.contains(Key))Changes.push_back({Key,{}});}
                else Changes.push_back({Key,Tiles.at(Key).Mesh,Tiles.at(Key).PackedMesh});
            }
            if(Changes.empty()&&Cover.Wanted==Published){
                if(NextPreparation){auto&T=Tiles.at(NextPreparation->Key);
                    trace::Event("SourceHierarchyFutureCoverPreparation",T.Generation,NextPreparation->Neighbors.size(),NextPreparation->Key.X,NextPreparation->Key.Y,NextPreparation->Key.Z,NextPreparation->Key.Level);
                    const auto Key=NextPreparation->Key;
                    auto Neighbors=std::move(NextPreparation->Neighbors);NextPreparation.reset();
                    // Prepare moves this allocation into Active->Neighbors
                    // before preflight; Charge then includes its full capacity
                    // and unique immutable inputs. No scratch copy survives.
                    Prepare(Key,{},T.Base,std::move(Neighbors));}
                else PublishGate(7,{}, {},Cover.Wanted.size());
                return;
            }
            std::ranges::sort(Changes,{},&VisualTilePublicationCandidate::Key);
            // This publication will not use the selected preparation. Release
            // its neighbor allocation/pins before pending-owner admission.
            NextPreparation.reset();
            QueuePublication(std::move(Changes),std::move(Cover));
        }
    };
    SourceVisualHierarchy::SourceVisualHierarchy(std::shared_ptr<RegionSource>S,std::shared_ptr<SourceDurability>D,Field&F,TerrainRuntime&R,SourceResidency::IssuerCheck C,
        std::function<std::optional<Sample>(SamplePoint)>ReadVerified,std::function<bool(ExteriorHeightKey)>PhysicalContact,
        std::function<std::optional<Sample>(SamplePoint)>ReadCommitted)
        :State(std::make_unique<Impl>(Impl{.Source=std::move(S),.Durable=std::move(D),.Storage=F,.Runtime=R,.Check=std::move(C),.ReadVerified=std::move(ReadVerified),.ReadCommitted=std::move(ReadCommitted),.PhysicalContact=std::move(PhysicalContact)})){}
    SourceVisualHierarchy::~SourceVisualHierarchy(){State->ForEachWork([](Impl::Work& W){W.Stop.request_stop();});State->CancelPending();}
    void SourceVisualHierarchy::Update(const RenderCameraInput&Camera,const WorldVisualPolicy*P,std::uint64_t Revision,std::uint32_t Width,std::uint32_t Height){
        trace::Scope UpdateTrace("SourceHierarchyDemandOwner");
#if defined(GARGANTUAN_WORK_TRACE)
        State->ExteriorObserverFresh=false; // Reset/camera exits have no fresh observer proof.
        State->ExteriorUpdateEye={std::bit_cast<std::int64_t>(double(Camera.Position.x)),std::bit_cast<std::int64_t>(double(Camera.Position.y)),std::bit_cast<std::int64_t>(double(Camera.Position.z))};
#endif
        State->ViewWidth=Width;State->ViewHeight=Height;State->VerticalFov=Camera.VerticalFieldOfView;State->NearPlane=Camera.NearPlane;
        if(Revision!=State->PolicyRevision){
            State->Reset(Impl::ExteriorClearReason::PolicyReset);State->PolicyRevision=Revision;State->Policy.reset();
            if(P&&P->Enabled&&P->TerrainLod&&P->HierarchicalTerrain&&P->IsValid())State->Policy=*P;
        }
        if(!State->RefreshSource()){State->CollectPublication();return;}
        if(!State->Policy||!State->Durable->IsInitialized())return;
        State->Counters.PreparationUnsupported=State->Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes;
        if(State->Counters.PreparationUnsupported)return;
        State->PrepareAccountingScratch(); // owner mutation entry, never diagnostic GetInfo
        State->Position=glm::dvec3(Camera.Position);
        const auto Look=glm::dvec3(Camera.LookDirection);const auto LookLength=glm::length(Look);if(std::isfinite(LookLength)&&LookLength>0)State->Forward=Look/LookLength;
        const auto Right=glm::cross(State->Forward,glm::dvec3(Camera.UpDirection));const auto Length=glm::length(Right);
        if(!std::isfinite(Length)||Length<1e-9){State->ClearExterior(Impl::ExteriorClearReason::CameraBasis);return;}
        State->ViewRight=Right/Length;State->ViewUp=glm::cross(State->ViewRight,State->Forward);
        if(!std::isfinite(glm::length(State->Position))||!std::isfinite(Camera.FarPlane)||Camera.FarPlane<=0){State->Reset(Impl::ExteriorClearReason::CameraInvalid);return;}
        State->RefreshExteriorObserver();
        if(State->ExteriorHoldExitPending)State->ClearExterior(Impl::ExteriorClearReason::Observer);
        std::vector<ChunkKey> PhysicalKeys;
        const auto Fine=State->Runtime.CapturePhysicalRender();
        if(Fine)for(const auto&[K,V]:Fine->Chunks)PhysicalKeys.push_back(K);
        const bool CoverageChanged=PhysicalKeys!=State->PhysicalKeys;
        if(CoverageChanged){std::vector<ChunkKey>Changed;std::ranges::set_symmetric_difference(State->PhysicalKeys,PhysicalKeys,std::back_inserter(Changed));
            std::vector<SampleBox>Areas;Areas.reserve(Changed.size());
            for(const auto&K:Changed)Areas.push_back({{K.X*32,K.Y*32,K.Z*32},{(K.X+1)*32,(K.Y+1)*32,(K.Z+1)*32}});
            State->InvalidateExteriorPlans({},Areas);}
        State->PhysicalKeys=std::move(PhysicalKeys);
        bool CollarChanged=false;
        if(CoverageChanged||Fine!=State->PhysicalCapture.lock()){
            auto Required=Fine?CaptureVisualPhysicalCollar(*Fine,State->Source->GetDefinition().Grid):std::optional(std::vector<VisualTileKey>{});
            if(!Required){State->Reset(Impl::ExteriorClearReason::PhysicalCollar);State->CollarUnavailable=true;State->Counters.CapacityLimited=true;return;}
            CollarChanged=*Required!=State->RequiredFine;State->RequiredFine=std::move(*Required);State->PhysicalCapture=Fine;
        }
        const auto Distance=std::min(State->Policy->MaximumDistance,double(Camera.FarPlane));
        State->ViewDistance=Distance;
        if(State->ExteriorPendingHold){
            if(CoverageChanged)State->UpdateCoverage();
            State->MaintainExteriorHold();return; // before generic family expansion
        }
        if(State->Plan&&State->ExteriorVolumes&&State->ExteriorObserver.Status==ExteriorObserverStatus::Exterior){
            State->UpdateExterior(Distance);
            if(State->ExteriorPlan){if(CoverageChanged)State->UpdateCoverage();return;}
        }
        const auto CellWidth=32*State->Source->GetDefinition().Grid.GetSpacing();
        const auto CellValue=glm::floor(State->Position/CellWidth);
        if(glm::any(glm::greaterThan(glm::abs(CellValue),glm::dvec3(VisualTileKey::CoordinateLimit)))){State->Reset(Impl::ExteriorClearReason::CameraRange);return;}
        const std::array<std::int64_t,3> Cell{std::int64_t(CellValue.x),std::int64_t(CellValue.y),std::int64_t(CellValue.z)};
        if((CollarChanged||State->PlanCell!=Cell||State->PlanDistance!=Distance)&&(State->OptionalSplits||State->OptionalBudgetLimited)){
            State->OptionalSplits=0;State->OptionalBudgetLimited=false;++State->OptionalEpoch;
        }
        const bool Inside=State->Plan&&glm::all(glm::greaterThanEqual(State->Position-glm::dvec3(Distance),State->PlanMinimum))&&glm::all(glm::lessThanEqual(State->Position+glm::dvec3(Distance),State->PlanMaximum));
        if(!CollarChanged&&State->Plan&&State->PlanCell==Cell&&State->PlanDistance==Distance&&State->PlanForcedEpoch==State->ForcedEpoch&&State->PlanFaceEpoch==State->FaceEpoch&&State->PlanOptionalEpoch==State->OptionalEpoch&&(Inside||State->CollarUnavailable)){if(CoverageChanged&&!State->CollarUnavailable)State->UpdateCoverage();State->UpdateExterior(Distance);return;}
        trace::Scope PlanTrace("SourceHierarchyPlan");
        const auto Capacity=State->Capacity();
        auto RetainedBytes=State->Charge().Bytes()+(State->Active?State->Active->Budget:0);
        if(State->Pending&&State->Pending->Preparation){const auto P=RenderStage::GetVisualPreparationInfo(State->Pending->Preparation);
            RetainedBytes+=P.PreparedRenderBytes;if(!P.CapturedCurrent)RetainedBytes+=P.RetainedOldRenderBytes;}
        const auto Scratch=VisualTilePlan::GetMaximumBuildScratchBytes(Capacity.Leaves,Capacity.Certificates);
        if(!FitsSourceVisualPayload(RetainedBytes,Scratch,State->PayloadBudget())){
            // PhysicalKeys/RequiredFine already describe the new snapshot.
            // Synchronize cached cuts and withdraw incompatible old draws
            // before any later Step can select them against those identities.
            State->CollarUnavailable=true;State->PlanCell.reset();State->CancelPending();
            if(CoverageChanged)State->UpdateCoverage();
            State->Counters.CapacityLimited=true;trace::Event("SourceHierarchyPlanBudgetDenied",0,State->PayloadBudget(),RetainedBytes,0,0,Scratch);return;
        }
        const std::vector<VisualTileKey> Forced(State->ForcedRefinement.begin(),State->ForcedRefinement.end());
        auto Plan=VisualTilePlan::Build(State->Position,std::min(State->Policy->MaximumDistance,double(Camera.FarPlane)),State->Source->GetDefinition().Grid.GetSpacing(),Capacity.Leaves,Forced,State->RequiredFine,[&](auto A,auto B){return State->NeedsBalance(A,B);},[&](auto K){return State->HasEmptyProof(K);},State->OptionalSplits,Capacity.Records,Capacity.Certificates);
        if(!Plan){State->Counters.PreparationUnsupported=true;return;}
        State->Counters.CapacityLimited|=Plan->CapacityLimited||!Plan->RefinementComplete;
        if(!Plan->RefinementComplete)trace::Event("SourceHierarchyForcedPlanDenied",State->ForcedEpoch,State->ForcedRefinement.size(),Plan->Leaves.size(),Plan->EmptyLeaves.size(),Capacity.Leaves,Plan->RequiredComplete);
        State->CollarUnavailable=!Plan->RequiredComplete;
        State->PriorityKeys=std::set<VisualTileKey>(Plan->Roots.begin(),Plan->Roots.end());
        State->RequiredRoots.clear();for(const auto&R:Plan->Roots)if(std::ranges::any_of(State->RequiredFine,[&](auto F){return R.Contains(F);}))State->RequiredRoots.push_back(R);
        State->PlannedLeaves=std::set<VisualTileKey>(Plan->Leaves.begin(),Plan->Leaves.end());
        State->ProofKeys=std::set<VisualTileKey>(Plan->EmptyLeaves.begin(),Plan->EmptyLeaves.end());
        for(const auto&Parent:Plan->RequiredParents)for(const auto&Child:Parent.Children())State->PriorityKeys.insert(Child);
        std::erase_if(State->ForcedRefinement,[&](const auto&K){return std::ranges::none_of(Plan->Roots,[&](const auto&R){return R.Contains(K);});});
        std::set<VisualTileKey> Needed;
        const auto RetainPath=[&](VisualTileKey Key){if(!State->ProofKeys.contains(Key))Needed.insert(Key);while(Key.Level<Plan->Roots.front().Level){const auto Floor=[](std::int64_t V){return V/2-(V%2<0);};Key={Floor(Key.X),Floor(Key.Y),Floor(Key.Z),std::uint8_t(Key.Level+1)};Needed.insert(Key);}};
        for(const auto&Key:Plan->Leaves)RetainPath(Key);
        for(const auto&Key:Plan->EmptyLeaves)RetainPath(Key);
        if(Needed.size()>Capacity.Records){State->Reset(Impl::ExteriorClearReason::GenericRecords);State->Counters.CapacityLimited=true;State->CollarUnavailable=true;return;}
        if(State->CollarUnavailable){
            trace::Event("SourceHierarchyCollarDenied",0,State->RequiredFine.size(),0,0,0,Needed.size());
            State->NoteExteriorClear(Impl::ExteriorClearReason::GenericCollar);
            State->Published.clear();State->Runtime.ClearDistantVisuals();
            // Continue bounded immutable source discovery. Actual face facts
            // can remove irrelevant balance edges; no mismatched cover draws.
        }
        if(Needed.size()>Capacity.Records-State->ExteriorKeys.size()||State->PlannedLeaves.size()>Capacity.Leaves-State->ExteriorKeys.size())State->ClearExterior(Impl::ExteriorClearReason::GenericAdmission);
        for(const auto&K:State->ExteriorKeys){Needed.insert(K);State->PlannedLeaves.insert(K);}
        State->PlannedKeys=Needed;
        // Keep a bounded old visible cover until its compatible replacement
        // cohort commits. Tiles wholly outside the requested cube can retire
        // immediately; their geometry cannot be inside the camera far sphere.
        std::vector<std::pair<double,VisualTileKey>> Retained;
        const auto Spacing=State->Source->GetDefinition().Grid.GetSpacing();
        for(const auto&K:State->Published)if(!Needed.contains(K)&&!State->ProofKeys.contains(K)&&State->Tiles.contains(K)){
            if(K.Kind==VisualTileKind::ExteriorHeight){Retained.emplace_back(0.,K);continue;}
            const auto Low=K.Minimum(Spacing),High=Low+glm::dvec3(K.Span()*Spacing);
            if(glm::any(glm::lessThanEqual(High,State->Position-glm::dvec3(Distance)))||glm::any(glm::greaterThanEqual(Low,State->Position+glm::dvec3(Distance))))continue;
            Retained.emplace_back(glm::length((Low+High)*.5-State->Position),K);
        }
        std::ranges::sort(Retained);
        for(const auto&[Score,K]:Retained){if(Needed.size()==Capacity.Records||Needed.size()+State->ProofKeys.size()==Capacity.Certificates){State->Counters.CapacityLimited=true;break;}Needed.insert(K);}
        // Remove obsolete publications before releasing their CPU ownership.
        std::vector<VisualTilePublicationCandidate> Removed;
        for(const auto&Key:State->Published)if(!Needed.contains(Key)&&!State->ProofKeys.contains(Key))Removed.push_back({Key,{}});
        if(!Removed.empty()&&State->Runtime.PublishVisualTiles(Removed,State->GeometryBytes())!=EditStatus::Committed)return;
        for(const auto&V:Removed)State->Published.erase(V.Key);
#if defined(GARGANTUAN_WORK_TRACE)
        const bool TracePlanRecording=trace::Recording();
        if(TracePlanRecording)for(const auto&[K,T]:State->Tiles)if(!Needed.contains(K)){++State->PrunedRecords;State->PrunedReadyRecords+=T.State==Impl::Status::Ready;}
#endif
        std::erase_if(State->Tiles,[&](const auto&V){return !Needed.contains(V.first);});
        for(const auto&Key:Needed)if(!State->Tiles.contains(Key)&&State->Sequence!=UINT64_MAX){State->Tiles.emplace(Key,Impl::Tile{.Generation=++State->Sequence,.Coverage=State->CoverageFor(Key)});
#if defined(GARGANTUAN_WORK_TRACE)
            if(TracePlanRecording)++State->AddedRecords;
#endif
        }
        for(auto&[K,T]:State->Tiles)if(T.PayloadRetired&&State->PlannedLeaves.contains(K)&&State->Sequence!=UINT64_MAX){T.State=Impl::Status::Requested;T.Generation=++State->Sequence;T.PayloadRetired=false;T.BoundaryRecoveryGeneration=0;}
        State->ReclaimAncestors();
        State->UpdateCoverage();
        State->ForEachWork([&](Impl::Work& W){if(!Needed.contains(W.Key))W.Stop.request_stop();});
        State->Plan=std::move(Plan);
        State->PlanCell=Cell;State->PlanDistance=Distance;State->PlanForcedEpoch=State->ForcedEpoch;
        State->PlanFaceEpoch=State->FaceEpoch;
        State->PlanOptionalEpoch=State->OptionalEpoch;
        State->PlanMinimum=glm::dvec3(std::numeric_limits<double>::infinity());State->PlanMaximum=glm::dvec3(-std::numeric_limits<double>::infinity());
        for(const auto&K:State->Plan->Roots){const auto Low=K.Minimum(State->Source->GetDefinition().Grid.GetSpacing());State->PlanMinimum=glm::min(State->PlanMinimum,Low);State->PlanMaximum=glm::max(State->PlanMaximum,Low+glm::dvec3(K.Span()*State->Source->GetDefinition().Grid.GetSpacing()));}
        State->UpdateExterior(Distance);
    }
    void SourceVisualHierarchy::SuspendSourceGeneration(){
        State->CompletionHandoff.Reset();
        for(auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Generating){
            T.Issuer={};T.Deadline={};T.BoundaryRecoveryGeneration=0;
            if(State->Sequence==UINT64_MAX){T.State=Impl::Status::Failed;++State->Counters.Failures;}
            else{T.State=Impl::Status::Requested;T.Generation=++State->Sequence;}
            ++State->Counters.Stale;
            trace::Event("SourceHierarchyGenerationSuspended",T.Generation,0,K.X,K.Y,K.Z,unsigned(K.Kind));
        }
    }
    void SourceVisualHierarchy::SetPhysicalBusy(bool V){
        State->PhysicalBusy=V;State->PhysicalExclusion=V;
        if(!State->PhysicalExclusion)return;State->CancelPending();
        SuspendSourceGeneration();
    }
    void SourceVisualHierarchy::Step(bool Busy){
        bool HandoffHeld=false;
        State->RecoveryPressure.reset(); // one immutable idle decision snapshot
        State->ImmediateHeightAttempts=0;State->ImmediateHeightTime=Clock::duration::zero();
        // Empty until AFTER collection/reclamation/cut mutations. The complete
        // no-work preparation branch alone lends it to this same Step.
        std::optional<Impl::ExteriorQuery>PublicationQuery;
        {
        // Incoming physical-work intent only; never a readiness/admission fact.
        trace::Scope PreparationTrace("SourceHierarchyPollPreparation",Busy,State->Epoch);
        SetPhysicalBusy(Busy);
        if(!State->RefreshSource()){State->CollectPublication();return;}
        State->ValidatePhysicalCover();
        State->RefreshExteriorObserver();
        if(State->ExteriorHoldExitPending)
            State->ClearExterior(Impl::ExteriorClearReason::Observer);
        State->MaintainExteriorHold();
        State->CollectPublication();
        if(State->Pending)return;
        State->ForEachWork([&](Impl::Work& W){State->ExpireWork(W,Clock::now());});
        State->CollectExteriorTarget();
        for(auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Generating&&Clock::now()>=T.Deadline){
            trace::Event("SourceHierarchyGenerationExpired",T.Generation,0,K.X,K.Y,K.Z,(std::uint64_t(K.Kind)<<24)|(std::uint64_t(K.Level)<<16));
            T.State=Impl::Status::Failed;++State->Counters.Failures;}
        State->PruneCompletionHandoffs();
        // Keep the first owner and all its captured siblings until the entire
        // batch is terminal. A long sibling cannot allow partial refill or
        // a new height/frontier job between collection of earlier members.
        if(State->HasSourcePreparations()&&
            ((State->Active&&!State->Active->Done.load(std::memory_order_acquire))||
             std::ranges::any_of(State->SourcePreparations,[](const auto& W){return W&&!W->Done.load(std::memory_order_acquire);})))return;
        // An interface job may finish after CollectExteriorTarget observed it
        // incomplete. Leave it for that typed collector on the next Step;
        // its Plan/Build outputs are not a generic source/base replacement.
        const auto Baseline=[](const Impl::Work&W){return W.ExteriorStage==Impl::ExteriorWorkStage::None;};
        const auto CollectBaseline=[&](const auto&Job){State->ApplySourceResult(Job);};
        CollectSourceVisualBaseline(State->Active,Baseline,CollectBaseline);
        // Bounded four-job collection. Removing each completed slot before
        // admission keeps its own original reservation and the other jobs'
        // complete reservations disjoint. No incomplete output is inspected.
        for(auto&Slot:State->SourcePreparations)CollectSourceVisualBaseline(Slot,Baseline,CollectBaseline);
        if(State->HasSourcePreparations()||(State->Active&&State->Active->ExteriorStage!=Impl::ExteriorWorkStage::None&&
            State->Active->Done.load(std::memory_order_acquire)))return;
        if(!State->Active)State->SourcePreparationAdmissions=0;
        if(State->ExteriorPendingHold)return; // collect/drain above; no new cuts/refinement/preparation/publication
        State->AdvanceRegionalSelection();
        State->ReclaimAncestors();
        State->ReclaimPublishedDerivatives();
        State->RefineExteriorTopContacts();
        // Offer a proved uncovered root before another CPU job takes Active.
        // Preparation/publication still share the original serial ownership.
        const bool FrontierHandled=State->PublishExteriorFrontier(PublicationQuery,HandoffHeld)||State->PublishExteriorHeightAddition(PublicationQuery,HandoffHeld);
        if(!FrontierHandled){
            State->PrepareExteriorVolumeCuts();
            State->PrepareExteriorInterfaces(HandoffHeld,PublicationQuery);
        }
        // Early root/continuation preparation keeps its established ordering
        // while source intake is still changing. Once that wave drains,
        // unrelated structural refinement/retired CPU backing does not block
        // a frontier-dispatched Plan from using the
        // same independent batch. Serial primary progress never waits on this.
        if(!FrontierHandled||State->IndependentPlanIntakeEnabled||State->ExteriorNumericIntakeIdle())State->ExtendExteriorPlanBatch();
        State->ExtendExteriorCutBatch();
#if defined(GARGANTUAN_WORK_TRACE)
        State->TraceCoverageProgress();
#endif
        }
        if(!State->Policy||State->Active||State->Pending||State->PhysicalExclusion||!State->Durable->IsInitialized())return;
        if(HandoffHeld||State->OfferCompletionHandoff())return;
        trace::Scope PublicationTrace("SourceHierarchyPollPublication");
        {
            const auto Render=State->Runtime.CaptureRender();
            std::erase_if(State->Published,[&](const auto&Key){
                bool Remove;
                if(State->ProofKeys.contains(Key))Remove=!State->HasEmptyProof(Key);
                else{const auto At=State->Tiles.find(Key);Remove=At==State->Tiles.end()||
                    (At->second.HasDraw&&(!Render||!Render->VisualTiles.contains(Key)));}
                if(Remove)PublicationQuery.reset(); // BEFORE erase changes currentness
                return Remove;
            });
            if(State->Published.empty()){if(State->PublishedExterior)PublicationQuery.reset();State->PublishedExterior=false;}
        }
        const bool ExteriorHandled=State->PublishSimpleExterior(&PublicationQuery);
        PublicationQuery.reset(); // before generic publication/refinement/request dispatch
        if(!ExteriorHandled)State->Publish();
        if(!State->PublishedExterior&&!State->ExteriorPlan)State->RefineOptional();
        if(State->Active||State->Pending)return;
        if(const auto Key=State->Requested(false,true)){
            if(Key->Kind==VisualTileKind::ExteriorHeight)State->PrepareExterior(*Key);
            else if(!State->RefineCanonicalOverride(*Key))State->Prepare(*Key);
        }
    }
    std::optional<SourceGenerationRequest> SourceVisualHierarchy::TakeRequest(SpatialResidencyAudience Issuer){
        const auto Denied=[&](unsigned Reason,unsigned Roles=0)->std::optional<SourceGenerationRequest>{
            trace::Event("SourceHierarchyGenerationDenied",Reason,State->Epoch,0,0,0,Roles);return {};};
        if(!State->RefreshSource())return Denied(1);
        bool WorkStopped=false;State->ForEachWork([&](const Impl::Work& W){WorkStopped|=W.Stop.stop_requested()||W.Expired(W.Deadline,Clock::now());});
        // Preserve original left-to-right failure order and evaluation count.
        if(!State->Policy)return Denied(2);
        if(State->Counters.PreparationUnsupported)return Denied(3);
        if(State->PhysicalBusy)return Denied(4);
        if(WorkStopped)return Denied(5);
        if(State->Pending&&(State->Pending->Stop.stop_requested()||Clock::now()>=State->Pending->Deadline))return Denied(6);
        if(!State->Durable->IsInitialized())return Denied(7);
        if(!State->Check(Issuer))return Denied(8);
        State->RefreshExteriorObserver();if(State->ExteriorPendingHold||State->ExteriorHoldExitPending)return Denied(9);
        State->PruneCompletionHandoffs();
        const auto Generating=std::size_t(std::ranges::count_if(State->Tiles,[](const auto&Item){return Item.second.State==Impl::Status::Generating;}));
        const auto ClaimLimit=State->SourceClaimLimit;
        if(Generating>=ClaimLimit)return Denied(10);
        const bool Fair=State->ProceduralExteriorGeneration();
        SourceVisualGenerationSelection Selection;
        if(const auto Key=State->Requested(true,false,Fair?&Selection:nullptr,Generating)){
            if(Key->Kind==VisualTileKind::ExteriorHeight){
                if(!FitsSourceVisualPayload(State->Charge().Bytes()+(State->Active?State->Active->Budget:0),65536,State->PayloadBudget())){State->Counters.CapacityLimited=true;return Denied(11);}
                auto&T=State->Tiles.at(*Key);const auto Request=CaptureExteriorRequest(*State->Source,{Key->X,Key->Z,Key->Level},State->Epoch,T.Generation);
                if(!Request)return Denied(12);const auto Deadline=Clock::now()+Lifetime;
                SourceGenerationRequest Result{State->TokenEpoch+std::to_string(T.Generation),{},true,Key->Level,std::uint32_t(Key->Stride()),35,*Request};
                T.State=Impl::Status::Generating;T.Issuer=Issuer;T.Deadline=Deadline;
                State->NoteGenerationIssued(Selection,*Key,Fair);
                return Result;
            }
            // Overlap only the external immutable computation. Canonical
            // override refinement mutates the plan, so defer it until the
            // native and other external owners drain. Complete still defers
            // extraction until the existing single native slot is available.
            if((State->PhysicalExclusion||!CanRefineSourceVisualGeneration(bool(State->Active||State->Pending||State->HasSourcePreparations()),Generating))&&Key->Level&&std::ranges::any_of(State->OverrideIdentities,[&](const auto&V){return VisualReadsOverride(*Key,V.Key);}))return Denied(13);
            if(State->RefineCanonicalOverride(*Key))return Denied(14);
            auto&T=State->Tiles.at(*Key);const auto Deadline=Clock::now()+Lifetime;
            SourceGenerationRequest Result{State->TokenEpoch+std::to_string(T.Generation),HaloBounds(*Key),true,Key->Level,std::uint32_t(Key->Stride()),35};
            T.State=Impl::Status::Generating;T.Issuer=Issuer;T.Deadline=Deadline;
            State->NoteGenerationIssued(Selection,*Key,Fair);
            return Result;
        }return Denied(15,Selection.Roles);
    }
    std::string SourceVisualHierarchy::Complete(std::string_view Token,SpatialResidencyAudience Issuer,std::span<const std::uint8_t> Bytes){
        if(!State->RefreshSource())return "Busy";
        auto*T=State->Owned(Token,Issuer);if(!T)return "Stale";
        const auto Height=std::ranges::find_if(State->Tiles,[&](const auto&V){return &V.second==T;});
        const bool Exterior=Height!=State->Tiles.end()&&Height->first.Kind==VisualTileKind::ExteriorHeight;
        if(Bytes.size()!=(Exterior?ExteriorHeightFrameBytes:Count*6))return "Invalid";
        if(State->PhysicalExclusion)return "Stale";
        State->RefreshExteriorObserver();if(State->ExteriorPendingHold||State->ExteriorHoldExitPending)return "Busy";
        State->PruneCompletionHandoffs();
        if(Exterior&&!State->Active&&!State->HasSourcePreparations()&&!State->Pending&&State->ImmediateHeightAttempts<2&&State->ImmediateHeightTime<std::chrono::milliseconds(2)){
            // Supplied fixed packets only: execute the COMPLETE bounded cache
            // preparation and original result admission on idle Main. Archive
            // reads and 3D work retain their asynchronous ownership. Repeated
            // callbacks/failed attempts cannot rearm this native-Step budget.
            const auto K=Height->first;const Impl::CompletionIdentity Identity{K,State->Epoch,T->Generation,Issuer};
            ++State->ImmediateHeightAttempts;
            struct FinishImmediate{Impl&State;Clock::time_point Start{Clock::now()};~FinishImmediate(){State.ImmediateHeightTime+=Clock::now()-Start;}}Finished{*State};
            trace::Scope ImmediateTrace("SourceExteriorImmediateHeight",Identity.Generation,K.Level,K.X,K.Y,K.Z);
            const auto Data=std::make_shared<const std::vector<std::uint8_t>>(Bytes.begin(),Bytes.end());
            if(!State->PrepareExterior(K,Data,true))return "Busy";
            trace::Event("SourceHierarchyCompletionAccepted",Identity.Generation,K.Level,K.X,K.Y,K.Z,Bytes.size());
            trace::Event("SourceExteriorImmediateHeightAccepted",Identity.Generation,K.Level,K.X,K.Y,K.Z,State->ImmediateHeightAttempts);
            State->CompletionHandoff.Remove(Identity);return {};
        }
        const bool Overlap=Height!=State->Tiles.end()&&(!Exterior||State->MixedPreparationEnabled)&&State->CanOverlapSourcePreparation(Height->first);
        if((State->Active||State->HasSourcePreparations()||State->Pending)&&!Overlap){for(const auto&[K,V]:State->Tiles)if(&V==T){State->CompletionHandoff.Observe({K,State->Epoch,T->Generation,Issuer});break;}return "Busy";}
        for(auto&[K,V]:State->Tiles)if(&V==T){const Impl::CompletionIdentity Identity{K,State->Epoch,T->Generation,Issuer};const auto Data=std::make_shared<const std::vector<std::uint8_t>>(Bytes.begin(),Bytes.end());if(!(Exterior?State->PrepareExterior(K,Data,false,Overlap):State->Prepare(K,Data,{}, {},Overlap)))return "Busy";
            trace::Event("SourceHierarchyCompletionAccepted",Identity.Generation,K.Level,K.X,K.Y,K.Z,Bytes.size());State->CompletionHandoff.Remove(Identity);return {};}
        return "Stale";
    }
    bool SourceVisualHierarchy::FailRequest(std::string_view Token,SpatialResidencyAudience Issuer){
        if(!State->RefreshSource())return false;auto*T=State->Owned(Token,Issuer);if(!T)return false;
        for(const auto&[K,V]:State->Tiles)if(&V==T){State->CompletionHandoff.Remove({K,State->Epoch,T->Generation,Issuer});
            trace::Event("SourceHierarchyCreatorFailed",T->Generation,0,K.X,K.Y,K.Z,
                (std::uint64_t(K.Kind)<<24)|(std::uint64_t(K.Level)<<16)|unsigned(Impl::Status::Failed));break;}
        T->State=Impl::Status::Failed;++State->Counters.Failures;return true;
    }
    std::size_t SourceVisualHierarchy::RetryFailures(){std::size_t Count{};for(auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Failed&&State->Sequence!=UINT64_MAX){T.State=Impl::Status::Requested;T.Generation=++State->Sequence;T.BoundaryRecoveryGeneration=0;++Count;}return Count;}
    SourceVisualInfo SourceVisualHierarchy::GetInfo()const{
        trace::Scope InfoTrace("SourceHierarchyGetInfo");
        // Main does not yield or install source/render/worker results within
        // this query. Share exact predicate results across counters/selection;
        // the entire memo dies on return and every later query starts fresh.
        Impl::ExteriorQuery Query;
        {
            trace::Scope CaptureTrace("SourceInfoQueryCapture");
            State->CaptureExteriorQuery(Query);
        }
        auto I=State->Counters;I.Configured=State->Policy.has_value();I.Hierarchical=I.Configured;
        I.ExteriorBuildBatchCount=State->Active?(State->Active->ExteriorLocalBuild?1:State->Active->ExteriorBuildCount):0;
        I.ExteriorPlanBuildJobs=0;State->ForEachWork([&](const Impl::Work&W){I.ExteriorPlanBuildJobs+=W.ExteriorStage==Impl::ExteriorWorkStage::Plan;});
        I.CollarUnavailable=State->CollarUnavailable;
        I.Available=I.Configured&&State->Durable->IsInitialized()&&!I.PreparationUnsupported&&!I.CollarUnavailable;I.Targets=State->Tiles.size();
        I.Leaves=State->PlannedLeaves.size();I.ExteriorTargets=State->ExteriorKeys.size();
        if(State->ExteriorVolumes){I.ExteriorVolumeCutTargets=State->ExteriorVolumes->Leaves.size();
            if(State->ExteriorVolumeCurrent)for(const auto&K:State->ExteriorVolumes->Leaves){const auto At=State->Tiles.find(K);
                I.ExteriorVolumeCutsCurrent+=At!=State->Tiles.end()&&At->second.State==Impl::Status::Ready&&!At->second.MustRefine&&At->second.CutCurrent;}}
        for(const auto&K:State->ExteriorKeys){const auto At=State->Tiles.find(K);if(At!=State->Tiles.end()){
            if(At->second.State==Impl::Status::Ready&&At->second.PackedBase)++I.ExteriorPrepared;
            I.ExteriorContinuationTargets+=At->second.BoundaryRecoveryGeneration&&At->second.BoundaryRecoveryGeneration==At->second.Generation;
        }}
        if(State->ExteriorPlan)I.ExteriorFallback=std::ranges::count_if(State->ExteriorPlan->Leaves,[](const auto&L){return L.VolumeFallback;});
        const auto Render=[&]{trace::Scope CaptureTrace("SourceInfoRenderCapture");return State->Runtime.CaptureRender();}();
        if(Render)I.Ready=Render->VisualTiles.size();
        I.Exterior=State->PublishedExterior;
        I.ExteriorFallbackDomains=I.ExteriorFallback;
        const auto CurrentHeight=[&](VisualTileKey K){return Query.Check(K,Impl::ExteriorQueryFact::Height,[&]{const auto At=State->Tiles.find(K);
            if(At==State->Tiles.end()||!State->Published.contains(K)||At->second.State!=Impl::Status::Ready||At->second.MustRefine||At->second.PublicationDirty||
                At->second.PublishedContent.Epoch!=State->Epoch||At->second.PublishedContent.Generation!=At->second.Generation||
                ExteriorHasOverrides(*State->Source,{K.X,K.Z,K.Level})||!Render||!State->ExteriorQuality(K,At->second,true))return false;
            if(At->second.ExteriorPrepared&&(At->second.ExteriorPublishedVersion!=At->second.ExteriorPrepared->Version||
                At->second.ExteriorBuiltVersion!=At->second.ExteriorPrepared->Version||!State->ExteriorPlansCompatible(K,&Query)))return false;
            const auto Draw=Render->VisualTiles.find(K);return Draw!=Render->VisualTiles.end()&&Draw->second.Resource.Mesh==At->second.PublishedVisualMesh;
        });};
        const auto CurrentVolume=[&](VisualTileKey K){return Query.Check(K,Impl::ExteriorQueryFact::Volume,[&]{const auto At=State->Tiles.find(K);if(At==State->Tiles.end())return false;const auto&T=At->second;
            if(!State->Published.contains(K)||T.State!=Impl::Status::Ready||T.MustRefine||!T.CutCurrent||T.PublicationDirty||
                T.PublishedContent.Epoch!=State->Epoch||T.PublishedContent.Generation!=T.Generation||T.PublishedCoverage!=T.Coverage||T.PublishedNeighbors!=T.PreparedNeighbors||
                (T.PhysicalCovered&&!State->PhysicalMatches(K,T.PhysicalMesh)))return false;
            if(!T.HasDraw)return true;if(!Render)return false;const auto Draw=Render->VisualTiles.find(K);
            return Draw!=Render->VisualTiles.end()&&Draw->second.Resource.Mesh==T.PublishedVisualMesh;
        });};
        {
        trace::Scope HeightTrace("SourceInfoHeights");
        for(const auto&K:State->ExteriorKeys)I.ExteriorReady+=CurrentHeight(K);
        if(State->SimpleExteriorShape())for(const auto&K:State->ExteriorKeys){auto X=K,Z=K;++X.X;++Z.Z;
            I.ExteriorInterfaces+=State->ExteriorKeys.contains(X)+State->ExteriorKeys.contains(Z);}
        }
        std::set<VisualTileKey>ReadyWanted;std::size_t Interfaces{};
        if(State->SelectSimpleExterior(ReadyWanted,&Interfaces)){I.ExteriorInterfaces=Interfaces;
            const bool Current=I.ExteriorReady==State->ExteriorKeys.size()&&State->Published==ReadyWanted;
            I.ExteriorInterfacesReady=Current?Interfaces:0;I.ExteriorAvailable=I.Exterior&&Current&&!State->PhysicalExclusion;
        }
        std::vector<ExteriorHeightKey>ReadyDomains;
        if(State->ExteriorPlan&&State->ExteriorVolumes){
            {
            trace::Scope DomainTrace("SourceInfoDomains");
            for(const auto&D:State->ExteriorVolumes->Domains){std::uint64_t Covered{};
                if(State->ExteriorVolumeCurrent)for(const auto&K:State->ExteriorVolumes->Leaves){
                    // A disjoint leaf contributes zero regardless of currentness.
                    // Avoid its memo/map lookup; keep the exact3D intersection.
                    const auto Intersection=GetExteriorVolumeIntersection(K,D);
                    if(Intersection&&CurrentVolume(K))Covered+=Intersection;
                }
                const auto Expected=std::uint64_t(D.MaxExclusive.X-D.Min.X)*std::uint64_t(D.MaxExclusive.Y-D.Min.Y)*std::uint64_t(D.MaxExclusive.Z-D.Min.Z);
                if(Covered==Expected){++I.ExteriorFallbackDomainsReady;ReadyDomains.push_back({D.Min.X/32,D.Min.Z/32,0});}
            }
            }
            if(!State->SimpleExteriorShape()){
                trace::Scope InterfaceTrace("SourceInfoInterfaces");
                I.ExteriorInterfaces=0;I.ExteriorInterfacesReady=0;
                State->VisitExteriorContacts([&](auto K,auto O){
                        const auto A=K.Span(),B=O.Span();const auto X=std::min((K.X+1)*A,(O.X+1)*B)-std::max(K.X*A,O.X*B);
                        const auto Z=std::min((K.Z+1)*A,(O.Z+1)*B)-std::max(K.Z*A,O.Z*B);
                        if((X==0&&Z>0)||(Z==0&&X>0)){++I.ExteriorInterfaces;I.ExteriorInterfacesReady+=CurrentHeight(K)&&CurrentHeight(O)&&State->ExteriorPlansCompatible(K,&Query);}
                });
                for(const auto&K:State->ExteriorKeys){
                    if(K.Level==0)for(unsigned Side=0;Side<4;++Side){auto X=K.X,Z=K.Z;if(Side<2)X+=(Side&1)?1:-1;else Z+=(Side&1)?1:-1;
                        if(std::ranges::any_of(State->ExteriorVolumes->Domains,[&](const auto&D){return D.Min.X==X*32&&D.Min.Z==Z*32;})){
                            ++I.ExteriorInterfaces;I.ExteriorInterfacesReady+=CurrentHeight(K)&&std::ranges::find(ReadyDomains,ExteriorHeightKey{X,Z,0})!=ReadyDomains.end();
                        }}
                }
                std::set<VisualTileKey>Wanted;
                // These exact counters already disprove availability while
                // presentation is partial. Do not select a future cover solely
                // to return false; all positive gates remain mandatory.
                I.ExteriorAvailable=I.Exterior&&I.ExteriorTargets==I.ExteriorReady&&
                    I.ExteriorFallbackDomainsReady==I.ExteriorFallbackDomains&&I.ExteriorInterfacesReady==I.ExteriorInterfaces&&
                    State->SelectMixedExterior(Wanted,nullptr,&Query)&&Wanted==State->Published;
            }
        }

        if(State->Plan)for(const auto&K:State->RequiredFine)if(I.Exterior&&State->ExteriorVolumes?
            std::ranges::any_of(State->ExteriorVolumes->Domains,[&](const auto&D){return GetExteriorVolumeIntersection(K,D)>0;}):
            std::ranges::any_of(State->Plan->Roots,[&](const auto&R){return R.Contains(K);})){
            ++I.CollarTargets;I.CollarReady+=I.Exterior?CurrentVolume(K):(State->Published.contains(K)&&Render&&Render->VisualTiles.contains(K));
        }
        I.CoveredTiles=State->Published.size();
        I.ProofTerminals=State->ProofKeys.size();I.ProofBytes=I.ProofTerminals*(sizeof(decltype(State->FaceCertificates)::value_type)+sizeof(VisualTileKey)+6*sizeof(void*));
        if(State->Plan){I.CoverageRoots=State->Plan->Roots.size();for(const auto&R:State->Plan->Roots){
            std::int64_t Volume{};for(const auto&K:State->Published)if(R.Contains(K))Volume+=K.Span()*K.Span()*K.Span();
            I.CoveredRoots+=Volume==R.Span()*R.Span()*R.Span();}}
        const bool CoverageCurrent=[&]{trace::Scope CoverageTrace("SourceInfoCoverage");
            return State->PhysicalCoverageCurrent()&&State->PublishedCoverageCurrent();}();
        if(!CoverageCurrent){I.Available=false;I.ExteriorAvailable=false;I.ExteriorInterfacesReady=0;I.CollarUnavailable=true;I.CoveredRoots=0;I.CoveredTiles=0;I.CollarReady=0;}
        {
        trace::Scope ChargeTrace("SourceInfoCharge");
        I.Jobs=bool(State->Active)+bool(State->Pending)+std::ranges::count_if(State->SourcePreparations,[](const auto& W){return bool(W);});I.Bytes=State->Charge().Bytes()+(State->Active?State->Active->Budget:0);
        if(State->Pending&&State->Pending->Preparation){const auto P=RenderStage::GetVisualPreparationInfo(State->Pending->Preparation);
            I.PublicationJobs=1;I.PublicationPreparedBytes=P.PreparedRenderBytes;I.PublicationReservedBytes=P.ReservedPreparationBytes;
            I.Bytes+=P.PreparedRenderBytes;if(!P.CapturedCurrent)I.Bytes+=P.RetainedOldRenderBytes;}
        }
        if(I.Exterior&&State->ExteriorPlan){
            trace::Scope RootTrace("SourceInfoRoots");
            if(State->ExteriorVolumes){I.CollarUnavailable=!State->ExteriorVolumeCurrent||!State->ExteriorVolumes->RequiredComplete;
                I.Available=I.Configured&&State->Durable->IsInitialized()&&!I.PreparationUnsupported&&!I.CollarUnavailable&&CoverageCurrent;}
            I.CoverageRoots=State->ExteriorPlan->Roots.size();I.CoveredRoots=0;
            for(const auto&R:State->ExteriorPlan->Roots){std::uint64_t Area{};
                for(const auto&K:State->ExteriorKeys)if(R.Contains({K.X,K.Z,K.Level})&&CurrentHeight(K))Area+=K.Span()*K.Span();
                for(const auto&K:ReadyDomains)if(R.Contains(K))Area+=K.Span()*K.Span();
                I.CoveredRoots+=CoverageCurrent&&Area==std::uint64_t(R.Span()*R.Span());}
            I.Available=I.Available&&I.ExteriorAvailable;
            I.EffectiveDistance=State->ExteriorDistance;
        }else I.EffectiveDistance=State->Plan?State->PlanDistance:0;
        if(State->ExteriorPendingHold||(State->ExteriorPlan&&State->ObserveExterior().Status!=ExteriorObserverStatus::Exterior)){
            I.Available=I.ExteriorAvailable=false;I.CoveredRoots=I.CoveredTiles=I.CollarReady=0;
            I.ExteriorReady=I.ExteriorInterfacesReady=I.ExteriorFallbackDomainsReady=I.ExteriorVolumeCutsCurrent=0;
        }
#if defined(GARGANTUAN_WORK_TRACE)
        State->TraceGroundSupport(Render,[&](VisualTileKey K){return State->PublishedVisualCoverageCurrent(K)&&
            (K.Kind==VisualTileKind::ExteriorHeight?CurrentHeight(K):CurrentVolume(K));});
#endif
        return I;
    }
}
