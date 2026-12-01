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
#include "terrain/SourceVisualWork.hpp"
#include "terrain/VisualPublicationCover.hpp"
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

namespace gargantuan::terrain {
    namespace {
        using Clock=std::chrono::steady_clock;
        constexpr auto Lifetime=std::chrono::seconds(30);
        constexpr std::size_t Side=35,Count=Side*Side*Side;
        SampleBox HaloBounds(VisualTileKey Key){
            const auto S=Key.Stride(),N=Key.Span();
            return {{Key.X*N-S,Key.Y*N-S,Key.Z*N-S},{Key.X*N+34*S,Key.Y*N+34*S,Key.Z*N+34*S}};
        }
        std::size_t SampleIndex(SamplePoint P){const auto K=GetChunkKey(P);return std::size_t(P.X-K.X*32+32*(P.Y-K.Y*32+32*(P.Z-K.Z*32)));}
    }
    struct SourceVisualHierarchy::Impl {
        enum class Status{Requested,Generating,Loading,Ready,Failed};
        struct NeighborIdentity{unsigned Face;VisualTileKey Key;std::uint64_t Generation;bool operator==(const NeighborIdentity&)const=default;};
        struct Neighbor{unsigned Face;VisualTileSurface Coarse;std::uint64_t Generation;std::shared_ptr<const PackedVisualMesh>Packed;NeighborIdentity Identity()const{return {Face,Coarse.Key,Generation};}};
        static std::vector<NeighborIdentity> Identities(const std::vector<Neighbor>&Values){std::vector<NeighborIdentity> Result;Result.reserve(Values.size());for(const auto&N:Values)Result.push_back(N.Identity());return Result;}
        static bool Matches(const std::vector<NeighborIdentity>&Identity,const std::vector<Neighbor>&Values){return Identity.size()==Values.size()&&std::equal(Identity.begin(),Identity.end(),Values.begin(),[](const auto&A,const auto&B){return A==B.Identity();});}
        struct Tile{Status State{Status::Requested};std::uint64_t Generation{},Presentation{};SpatialResidencyAudience Issuer;Clock::time_point Deadline;std::shared_ptr<const SurfaceMesh> Mesh,Base;std::shared_ptr<const PackedVisualMesh>PackedMesh,PackedBase;std::shared_ptr<const VisualTileFaces> Faces;std::vector<VisualCoverageBox> Coverage,PublishedCoverage;bool PublishedPhysicalCovered{},CutCurrent{},PayloadRetired{},HasDraw{},PhysicalCovered{},DerivedRetired{},PublicationDirty{},MustRefine{};std::size_t RetiredDerivedBytes{};RenderMeshIdentity PhysicalMesh,PublishedPhysicalMesh;std::vector<NeighborIdentity> PreparedNeighbors,RejectedNeighbors,PublishedNeighbors;std::vector<std::pair<ChunkKey,RenderMeshIdentity>>PublishedPhysical;};
        struct Work{VisualTileKey Key;std::uint64_t Epoch{},Generation{};Revision SourceRevision{};SpatialResidencyAudience Issuer;std::stop_source Stop;std::atomic<bool> Done{};bool Success{},PhysicalCovered{},CanonicalEmpty{};RenderMeshIdentity PhysicalMesh;unsigned FailureStage{};SurfaceStatus FailureStatus{SurfaceStatus::InvalidInput};Clock::time_point Deadline;std::shared_ptr<const SurfaceMesh> Mesh,Base,InputBase;std::shared_ptr<const PackedVisualMesh>PackedMesh,PackedBase,InputPackedBase;std::shared_ptr<const VisualTileFaces> Faces,InputFaces;std::vector<VisualCoverageBox> Coverage;std::vector<Neighbor> Neighbors;std::vector<VisualOverrideIdentity> OverrideClosure;std::shared_ptr<const SourceRegionMap> InputOverrides;std::optional<VisualTileKey> Refine;std::size_t Budget{MinimumSourceVisualWorkBytes};};
        struct PublicationStamp{
            VisualTileKey Key;Status State{Status::Requested};std::uint64_t Generation{},Presentation{};bool HasDraw{},CutCurrent{},MustRefine{},Empty{};
            std::shared_ptr<const SurfaceMesh> Mesh;std::shared_ptr<const PackedVisualMesh>PackedMesh;
            std::vector<VisualCoverageBox>Coverage;std::vector<NeighborIdentity>Neighbors;
            std::vector<VisualCoverageBox>PublishedCoverage;std::vector<NeighborIdentity>PublishedNeighbors;
            bool PublishedPhysicalCovered{};RenderMeshIdentity PublishedPhysicalMesh,PublishedMesh;
            std::vector<std::pair<ChunkKey,RenderMeshIdentity>>PublishedPhysical;
        };
        struct PendingPublication{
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
        std::optional<WorldVisualPolicy> Policy;std::uint64_t PolicyRevision{},Epoch{1},Sequence{};Revision SourceRevision{};
        std::map<VisualTileKey,Tile> Tiles;std::set<VisualTileKey> Published;std::optional<VisualTilePlan> Plan;std::shared_ptr<Work> Active;
        std::shared_ptr<PendingPublication>Pending,Denied;
        std::uint64_t PresentationSequence{};bool BackpressureTracking{true};
        std::set<VisualTileKey> PlannedKeys;
        std::set<VisualTileKey> PlannedLeaves;
        std::set<VisualTileKey> ProofKeys;
        std::string TokenEpoch{AssetId::New().ToString()+":hierarchy:"};bool PhysicalBusy{true};SourceVisualInfo Counters;glm::dvec3 Position{},Forward{0,0,-1};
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
#endif
        std::optional<std::array<std::int64_t,3>> PlanCell;
        double PlanDistance{};glm::dvec3 PlanMinimum{},PlanMaximum{};
        SourceVisualCapacity Capacity()const{return GetSourceVisualCapacity(Policy?Policy->GetTerrainResidentGeometryBudget():0);}
        std::size_t PayloadBudget()const{return Policy?GetSourceVisualPayloadBudget(Policy->GetTerrainResidentGeometryBudget(),Policy->GetTerrainPreparedGeometryBudget()):MinimumSourceVisualPayloadBytes;}
        void ClearDenied(){if(Denied){ReleasePendingPins(*Denied);Denied.reset();}}
        void TouchPresentation(Tile&T){
            if(PresentationSequence==UINT64_MAX){BackpressureTracking=false;ClearDenied();T.Presentation=0;return;}
            T.Presentation=++PresentationSequence;
        }
        void Refine(VisualTileKey Key){
            if(!Key.Level)return;
            if(std::ranges::any_of(ForcedRefinement,[&](const auto&K){return Key.Contains(K);}))return;
            std::erase_if(ForcedRefinement,[&](const auto&K){return K.Contains(Key);});
            if(ForcedRefinement.size()<Capacity().Leaves){ForcedRefinement.insert(Key);++ForcedEpoch;}else Counters.CapacityLimited=true;
        }
        VisualPayloadAccounting Charge(const Tile*Replaced=nullptr,const Work*Replacement=nullptr,bool Rejected=false)const{
            VisualPayloadAccounting Result;
            Result.PayloadBytes+=(RequiredFine.capacity()+RequiredRoots.capacity())*sizeof(VisualTileKey);
#if defined(GARGANTUAN_WORK_TRACE)
            Result.PayloadBytes+=(LastRequiredWait.capacity()+LastRequiredRoots.capacity())*sizeof(RequiredWait);
#endif
            Result.PayloadBytes+=OverrideIdentities.capacity()*sizeof(VisualOverrideIdentity);
            Result.PayloadBytes+=FaceCertificates.size()*(sizeof(decltype(FaceCertificates)::value_type)+3*sizeof(void*));
            Result.PayloadBytes+=ProofKeys.size()*(sizeof(VisualTileKey)+3*sizeof(void*));
            Result.PayloadBytes+=ForcedRefinement.size()*(sizeof(VisualTileKey)+3*sizeof(void*));
            Result.PayloadBytes+=(PlannedKeys.size()+PlannedLeaves.size()+Published.size()+PriorityKeys.size())*(sizeof(VisualTileKey)+3*sizeof(void*));
            Result.PayloadBytes+=PhysicalKeys.capacity()*sizeof(ChunkKey);
            if(Plan)Result.PayloadBytes+=(Plan->Roots.capacity()+Plan->Leaves.capacity()+Plan->EmptyLeaves.capacity()+Plan->RequiredParents.capacity())*sizeof(VisualTileKey);
            const auto Neighbors=[&](const auto&Values){for(const auto&N:Values){Result.Retain(N.Coarse);Result.Retain(N.Packed);}};
            for(const auto&[K,V]:Tiles){
                Result.PayloadBytes+=sizeof(Tile)+(V.Coverage.capacity()+V.PublishedCoverage.capacity())*sizeof(VisualCoverageBox);
                Result.GeometryBytes+=V.RetiredDerivedBytes;
                if(Replacement&&Replacement->Success&& &V!=Replaced&&CanReclaim(K,V,Replaced)){
                    Result.Retain(V.Faces);continue;
                }
                if(&V==Replaced&&Replacement){
                    if(Rejected){Result.Retain(V.Mesh);Result.Retain(V.Base);Result.Retain(V.PackedMesh);Result.Retain(V.PackedBase);Result.Retain(V.Faces);
                        Result.PayloadBytes+=V.PreparedNeighbors.capacity()*sizeof(NeighborIdentity);}
                    else{Result.Retain(Replacement->Mesh);Result.Retain(Replacement->Base);Result.Retain(Replacement->PackedMesh);Result.Retain(Replacement->PackedBase);Result.Retain(Replacement->Faces);
                        Result.PayloadBytes+=Replacement->Neighbors.size()*sizeof(NeighborIdentity);}
                    // Completed neighbor pins retire with this work scope.
                    // The installed cache retains generation identities only;
                    // running-work pins are charged separately below.
                    Result.PayloadBytes+=(Rejected?Replacement->Neighbors.size():V.RejectedNeighbors.capacity())*sizeof(NeighborIdentity);
                }else{
                    Result.Retain(V.Mesh);Result.Retain(V.Base);Result.Retain(V.PackedMesh);Result.Retain(V.PackedBase);Result.Retain(V.Faces);
                    Result.PayloadBytes+=(V.PreparedNeighbors.capacity()+V.RejectedNeighbors.capacity())*sizeof(NeighborIdentity);
                }
                Result.PayloadBytes+=V.PublishedNeighbors.capacity()*sizeof(NeighborIdentity)+V.PublishedPhysical.capacity()*sizeof(decltype(V.PublishedPhysical)::value_type);
            }
            if(Active){
                // Input identities never change after queueing. Worker output
                // fields are not read until Done's acquire in Step; their
                // allocations are covered by this job's captured reservation.
                Result.Retain(Active->InputBase);Result.Retain(Active->InputPackedBase);Result.Retain(Active->InputFaces);Neighbors(Active->Neighbors);
                Result.PayloadBytes+=sizeof(Work)+Active->Coverage.capacity()*sizeof(VisualCoverageBox)+Active->Neighbors.capacity()*sizeof(Neighbor);
                Result.PayloadBytes+=Active->OverrideClosure.capacity()*sizeof(VisualOverrideIdentity);
                if(Active->InputOverrides)Result.PayloadBytes+=GetVisualOverridePinBytes(*Active->InputOverrides);
            }
            for(const auto&Owner:{Pending,Denied})if(Owner){
                Result.PayloadBytes+=sizeof(PendingPublication)+Owner->Changes.capacity()*sizeof(VisualTilePublicationCandidate)+Owner->ChangeKinds.capacity()+
                    (Owner->Wanted.size()+Owner->Retained.size()+Owner->Blocked.size())*(sizeof(VisualTileKey)+3*sizeof(void*))+Owner->Stamps.capacity()*sizeof(PublicationStamp)+
                    Owner->Overrides.capacity()*sizeof(VisualOverrideIdentity)+Owner->Physical.capacity()*sizeof(decltype(Owner->Physical)::value_type);
                Result.PayloadBytes+=(Owner->Roots.capacity()+Owner->Required.capacity()+Owner->Inputs.capacity())*sizeof(VisualTileKey);
                for(const auto&C:Owner->Changes){Result.Retain(C.Visual);Result.Retain(C.PackedVisual);}
                for(const auto&S:Owner->Stamps){Result.Retain(S.Mesh);Result.Retain(S.PackedMesh);
                    Result.PayloadBytes+=(S.Coverage.capacity()+S.PublishedCoverage.capacity())*sizeof(VisualCoverageBox)+(S.Neighbors.capacity()+S.PublishedNeighbors.capacity())*sizeof(NeighborIdentity)+S.PublishedPhysical.capacity()*sizeof(decltype(S.PublishedPhysical)::value_type);}
                if(Owner->Preparation){const auto Info=RenderStage::GetVisualPreparationInfo(Owner->Preparation);
                    Result.PayloadBytes+=Info.MetadataBytes+Info.OldSnapshotMetadataBytes;}
                // A denied descriptor holds only a weak old-state identity,
                // never its maps/resources. Include the retained control storage.
                if(Owner==Denied&&Owner->HadRender)Result.PayloadBytes+=sizeof(RenderState)+2*sizeof(void*);
            }
            return Result;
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
                const bool Current=HasEmptyProof(K)?ProofKeys.contains(K):At!=Tiles.end()&&PublishedPhysicalCurrent(K,At->second);
                if(Current)continue;Obsolete.push_back(K);
                if(Render&&Render->VisualTiles.contains(K))Removed.push_back({K,{}});
            }
            if(!Removed.empty()&&Runtime.PublishVisualTiles(Removed,GeometryBytes())!=EditStatus::Committed)return false;
            for(const auto&K:Obsolete)Published.erase(K);
            return true;
        }
        bool PublishedCoverageCurrent()const{
            return std::ranges::all_of(Published,[&](const auto&K){const auto At=Tiles.find(K);
                return HasEmptyProof(K)?ProofKeys.contains(K):At!=Tiles.end()&&PublishedPhysicalCurrent(K,At->second);});
        }
        bool PhysicalCoverageCurrent()const{
            const auto Fine=Runtime.CapturePhysicalRender();if((Fine?Fine->Chunks.size():0)!=PhysicalKeys.size())return false;
            std::size_t At{};if(Fine)for(const auto&[K,V]:Fine->Chunks)if(K!=PhysicalKeys[At++])return false;
            for(const auto&[K,T]:Tiles)if(T.PhysicalCovered&&!PhysicalMatches(K,T.PhysicalMesh))return false;
            return true;
        }
        void ValidatePhysicalCover(){
            std::vector<VisualTilePublicationCandidate> Removed;
            for(auto&[K,T]:Tiles)if(T.PhysicalCovered&&!PhysicalMatches(K,T.PhysicalMesh)){
                if(Published.contains(K))Removed.push_back({K,{}});
                if(Active&&Active->Key==K)Active->Stop.request_stop();
                T.PhysicalCovered=false;T.PhysicalMesh={};T.CutCurrent=false;T.Issuer={};T.PayloadRetired=false;
                T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
                if(Sequence==UINT64_MAX)T.State=Status::Failed;else{T.State=Status::Requested;T.Generation=++Sequence;}
            }
            if(!Removed.empty()){
                if(Runtime.PublishVisualTiles(Removed,GeometryBytes())!=EditStatus::Committed){Runtime.ClearDistantVisuals();Published.clear();}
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
            if(T.State!=Status::Ready||!K.Level||T.PayloadRetired||PlannedLeaves.contains(K)||(!T.Base&&!T.Mesh&&!T.PackedBase&&!T.PackedMesh))return false;
            if(UnpublishedAncestor(K))return true;
            const auto Children=K.Children();
            return std::ranges::all_of(Children,[&](const auto&C){const auto At=Tiles.find(C);return HasEmptyProof(C)||(At!=Tiles.end()&&(&At->second==Completed||At->second.State==Status::Ready));});
        }
        void ReclaimAncestors(){
            for(auto&[K,T]:Tiles){
                const bool RetainedCover=Published.contains(K)&&!PlannedKeys.contains(K);
                if(RetainedCover&&T.PayloadRetired&&!T.Base&&!T.Mesh&&!T.PackedBase&&!T.PackedMesh&&!T.Faces)continue;
                if(!RetainedCover&&!CanReclaim(K,T))continue;
                // The renderer keeps its ordinary immutable resource until the
                // child cohort commits. No original SurfaceMesh is required to
                // draw it. Retained neighbor/work signatures remain charged.
                T.Base.reset();T.Mesh.reset();T.PackedBase.reset();T.PackedMesh.reset();T.PayloadRetired=true;TouchPresentation(T);
                if(RetainedCover)T.Faces.reset();
                std::vector<NeighborIdentity>{}.swap(T.PreparedNeighbors);std::vector<NeighborIdentity>{}.swap(T.RejectedNeighbors);
                trace::Event("SourceHierarchyAncestorPayloadRetired",0,K.Level,K.X,K.Y,K.Z);
            }
        }
        void ReclaimPublishedDerivatives(){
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
            const auto Origin=Key.Minimum(Spacing),Maximum=Origin+glm::dvec3(Key.Span()*Spacing);
            for(const auto&K:PhysicalKeys){const auto Low=glm::dvec3(K.X,K.Y,K.Z)*(32*Spacing),High=Low+glm::dvec3(32*Spacing);
                if(glm::any(glm::greaterThanEqual(Low,Maximum))||glm::any(glm::lessThanEqual(High,Origin)))continue;
                const auto A=Low-Origin,B=High-Origin;Result.push_back({{float(A.x),float(A.y),float(A.z)},{float(B.x),float(B.y),float(B.z)}});
            }return Result;
        }
        void UpdateCoverage(){
            std::vector<VisualTilePublicationCandidate> Changed;
            for(auto&[K,T]:Tiles){auto Coverage=CoverageFor(K);if(Coverage==T.Coverage)continue;
                T.Coverage=std::move(Coverage);T.CutCurrent=!T.Base&&!T.PackedBase&&T.State==Status::Ready;
                if(T.PhysicalCovered){
                    T.PhysicalCovered=false;T.CutCurrent=false;T.Issuer={};T.PayloadRetired=false;
                    T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
                    if(Sequence==UINT64_MAX)T.State=Status::Failed;else{T.State=Status::Requested;T.Generation=++Sequence;}
                }
                if(Published.contains(K))Changed.push_back({K,{}});
            }
            if(!Changed.empty()){
                if(Runtime.PublishVisualTiles(Changed,GeometryBytes())!=EditStatus::Committed){Runtime.ClearDistantVisuals();Published.clear();}
                else for(const auto&C:Changed)Published.erase(C.Key);
            }
        }
        bool Reads(const Work&Job,ChunkKey K)const{
            return VisualReadsOverride(Job.Key,K)||std::ranges::any_of(Job.Neighbors,[&](const auto&N){return VisualReadsOverride(N.Coarse.Key,K);});
        }
        bool InputsCurrent(const Work&Job)const{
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
                const bool Own=Affected(K);
                const auto Depends=[&](const auto&Values){return std::ranges::any_of(Values,[&](const auto&N){return Affected(N.Key);});};
                const bool Running=Active&&Active->Key==K&&std::ranges::any_of(Changed,[&](auto C){return Reads(*Active,C);});
                if(!Own&&!Depends(T.PreparedNeighbors)&&!Depends(T.RejectedNeighbors)&&!Depends(T.PublishedNeighbors)&&!Running)continue;
                if(Published.contains(K))Withdraw.insert(K);
                if(Running)Active->Stop.request_stop();
                if(Own&&Sequence==UINT64_MAX){T.State=Status::Failed;continue;}
                if(Own)T=Tile{.Generation=++Sequence,.Coverage=CoverageFor(K)};
                else{
                    T.Issuer={};T.Mesh=T.Base;T.PackedMesh=T.PackedBase;T.CutCurrent=false;TouchPresentation(T);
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
                if(Runtime.PublishVisualTiles(Changes,GeometryBytes())!=EditStatus::Committed){Runtime.ClearDistantVisuals();Published.clear();Counters.CapacityLimited=true;}
                else for(const auto&K:Withdraw)Published.erase(K);
            }
            OverrideIdentities=std::move(Next);SourceRevision=Source->GetRevision();
            trace::Event("SourceHierarchyRegionalInvalidation",SourceRevision,Changed.size(),0,0,0,Withdraw.size());
            return true;
        }catch(const std::bad_alloc&){CancelPending();Runtime.ClearDistantVisuals();Published.clear();Counters.CapacityLimited=true;return false;}
        void Reset(){ClearDenied();PresentationSequence=0;BackpressureTracking=true;if(Active)Active->Stop.request_stop();CancelPending();++Epoch;Tiles.clear();Published.clear();PlannedKeys.clear();PlannedLeaves.clear();ProofKeys.clear();PriorityKeys.clear();Plan.reset();PlanCell.reset();ForcedRefinement.clear();PhysicalCapture.reset();PhysicalKeys.clear();RequiredFine.clear();RequiredRoots.clear();FaceCertificates.clear();OverrideIdentities.clear();SourceRevision=0;OptionalSplits=0;OptionalBudgetLimited=false;++OptionalEpoch;++FaceEpoch;CollarUnavailable=false;Runtime.ClearDistantVisuals();}
        Tile*Owned(std::string_view Token,SpatialResidencyAudience Issuer){
            if(!Check(Issuer))return nullptr;
            for(auto&[K,V]:Tiles)if(V.State==Status::Generating&&V.Issuer==Issuer&&Clock::now()<V.Deadline&&Token==TokenEpoch+std::to_string(V.Generation))return &V;
            return nullptr;
        }
        bool Prepare(VisualTileKey Key,std::shared_ptr<const std::vector<std::uint8_t>> Data={},std::shared_ptr<const SurfaceMesh> Base={},std::vector<Neighbor> Neighbors={}){
            if(Active||Pending||!Policy||Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes)return false;
            auto&Tile=Tiles.at(Key);
            auto Job=std::make_shared<Work>();Job->Key=Key;Job->Epoch=Epoch;Job->Generation=Tile.Generation;Job->SourceRevision=SourceRevision;Job->Deadline=Clock::now()+Lifetime;
            Job->Budget=GetSourceVisualWorkBudget(Policy->GetTerrainPreparedGeometryBudget());
            Job->Coverage=Tile.Coverage;
            if(Key.Level==0&&!Job->Coverage.empty())if(const auto Fine=Runtime.CapturePhysicalRender()){
                const auto At=Fine->Chunks.find({Key.X,Key.Y,Key.Z});if(At!=Fine->Chunks.end()){Job->PhysicalCovered=true;Job->PhysicalMesh=At->second.Resource.Mesh;}
            }
            Job->Faces=Tile.Faces;
            Job->InputBase=Base;Job->InputPackedBase=Base||Data?nullptr:Tile.PackedBase;Job->InputFaces=Tile.Faces;
            Job->Neighbors=std::move(Neighbors);
            std::vector<VisualTileKey> Inputs{Key};for(const auto&N:Job->Neighbors)Inputs.push_back(N.Coarse.Key);
            Job->OverrideClosure=CaptureVisualOverrideClosure(OverrideIdentities,Inputs);
            if(!Base&&!Job->InputPackedBase)Job->InputOverrides=CaptureVisualOverridePins(Source->GetOverrides(),Key);
            if(Data&&!Base&&!Job->InputPackedBase)Job->Issuer=Tile.Issuer;
            Active=Job;
            if(!FitsSourceVisualPayload(Charge().Bytes(),Job->Budget,PayloadBudget())){Active.reset();Counters.CapacityLimited=true;return false;}
            Tile.State=Status::Loading;Tile.Deadline=Job->Deadline;
            const auto Definition=Source->GetDefinition();const auto SourceValue=Source;
            const bool CaptureMaterials=Policy->MaterialBlending;
            Runtime.QueueSourceRead([Job,Data,Definition,SourceValue,CaptureMaterials]()mutable{
                trace::Scope WorkTrace("SourceHierarchyPrepare",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                struct Finished {Work&Job;std::shared_ptr<const std::vector<std::uint8_t>>&Data;~Finished(){Data.reset();Job.Done.store(true,std::memory_order_release);}} Completion{*Job,Data};
                try{
                    auto Base=Job->InputBase;
                    if(Job->InputPackedBase){
                        Job->FailureStage=12;
                        if(GetPackedVisualMeshDecodeWorkBytes(*Job->InputPackedBase)>Job->Budget)return;
                        auto Decoded=UnpackVisualMesh(*Job->InputPackedBase,Job->Stop.get_token());
                        if(!Decoded){Job->FailureStatus=Decoded.error();return;}Base=std::move(*Decoded);
                        trace::Event("SourceHierarchyBaseDecoded",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,GetPackedVisualMeshBytes(*Job->InputPackedBase));
                    }
                    if(Base)Job->Mesh=Base;
                    else {
                    const auto&Overrides=Job->InputOverrides;
                    Job->FailureStage=1; // immutable halo retrieval/validation
                    std::vector<Sample> Halo(Count,AirSample);const auto Bounds=HaloBounds(Job->Key);std::size_t At{};
                    // Immutable per-job bounded decode cache. Authored retrieval is
                    // outside Main and never admits these pages to Field/physics.
                    std::map<ChunkKey,std::shared_ptr<const std::vector<Sample>>> Cache;
                    std::size_t ReadGeometryBytes{};bool ReadLimited=false;
                    const auto CacheBytes=[&]{std::size_t Bytes=Cache.size()*(sizeof(decltype(Cache)::value_type)+4*sizeof(void*));
                        for(const auto&[K,V]:Cache)if(V)Bytes+=sizeof(std::vector<Sample>)+2*sizeof(void*)+V->capacity()*sizeof(Sample);return Bytes;};
                    const auto ReadFits=[&](std::size_t Encoded){
                        const auto Live=ReadGeometryBytes+Halo.capacity()*sizeof(Sample)+(Data?Data->capacity():0)+(Job->Faces?sizeof(VisualTileFaces):0);
                        const auto Needed=GetVisualAuthoredReadWorkBytes(Live,CacheBytes(),Encoded);
                        if(Needed<=Job->Budget)return true;
                        if(!ReadLimited)trace::Event("SourceHierarchyReadWorkDenied",Job->Generation,Job->Budget,Job->Key.X,Job->Key.Y,Job->Key.Z,Needed);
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
                    for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X,++At){
                        if(!(At%64)&&Job->Stop.stop_requested())return;
                        const SamplePoint P{Bounds.Min.X+std::int64_t(X)*Job->Key.Stride(),Bounds.Min.Y+std::int64_t(Y)*Job->Key.Stride(),Bounds.Min.Z+std::int64_t(Z)*Job->Key.Stride()};
                        if(!IsValid(P)){Halo[At]=AirSample;continue;}
                        const auto Override=Overrides->find(GetChunkKey(P));
                        if(Data&&Override==Overrides->end()){
                            const auto*B=Data->data()+At*6;const auto Bits=std::uint16_t(B[0]|(B[1]<<8));
                            Halo[At]={std::bit_cast<std::int16_t>(Bits),MaterialId(B[2])|(MaterialId(B[3])<<8)|(MaterialId(B[4])<<16)|(MaterialId(B[5])<<24)};
                            if(!IsValid(Halo[At]))return;
                        }else{auto Value=Read(P);if(!Value){
                            if(ReadLimited&&Job->Key.Level){Job->Refine=Job->Key;Job->CanonicalEmpty=false;Job->Success=true;}
                            return;
                        }Halo[At]=*Value;}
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
                        if(ReduceSourceVisual(*Mesh,std::uint32_t(Job->Key.Stride()),Job->Budget,Reduced,Metrics,Job->Stop.get_token())){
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
                        if(!Job->Refine)for(const auto&[K,R]:*Overrides)if(R.Bytes&&Intersects(K)){Job->Refine=Job->Key;break;}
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
                                if(Overhead>Job->Budget||Warm.GeometryBytes>Job->Budget-Overhead||GetPackedVisualMeshDecodeWorkBytes(*N.Packed)>Job->Budget-Overhead-Warm.GeometryBytes){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                                auto Decoded=UnpackVisualMesh(*N.Packed,Job->Stop.get_token());
                                if(!Decoded){Job->FailureStatus=Decoded.error();return;}Coarse.Mesh=std::move(*Decoded);
                            }
                            VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);Warm.Retain(Seamed);Warm.Retain(Coarse.Mesh);
                            if(Overhead>Job->Budget||Warm.GeometryBytes>Job->Budget-Overhead){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                            SurfaceMesh Patch;const auto Status=BuildVisualTransitionFace({Job->Key,Job->Base,Job->Faces},N.Face,Coarse,{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},Patch,Job->Stop.get_token(),Job->Budget-Overhead-Warm.GeometryBytes);
                            Job->FailureStatus=Status;
                            if(Status!=SurfaceStatus::Success){if(Status==SurfaceStatus::Degenerate)Job->Refine=N.Coarse.Key;return;}
                            if(Patch.Indices.empty())continue;
                            if(!Seamed){
                                VisualPayloadAccounting Retained;Retained.Retain(Job->Base);Retained.Retain(Job->Mesh);Retained.Retain(Coarse.Mesh);
                                const auto Extra=sizeof(SurfaceMesh)+MaximumPackedVisualMeshVertices*sizeof(SurfaceVertex)+MaximumPackedVisualMeshIndices*sizeof(std::uint32_t)+Job->Base->MaterialField.size()*sizeof(MaterialId)+
                                    Patch.Vertices.capacity()*sizeof(SurfaceVertex)+Patch.Indices.capacity()*sizeof(std::uint32_t)+Patch.MaterialField.capacity()*sizeof(MaterialId);
                                if(Overhead>Job->Budget||Retained.GeometryBytes>Job->Budget-Overhead||Extra>Job->Budget-Overhead-Retained.GeometryBytes){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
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
                        if(Overhead>Job->Budget||Warm.GeometryBytes>Job->Budget-Overhead){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                        Job->FailureStatus=SubtractVisualCoverage(*Job->Mesh,Job->Coverage,{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},*Cut,Job->Stop.get_token(),&Changed,Job->Budget-Overhead-Warm.GeometryBytes);
                        if(Job->FailureStatus!=SurfaceStatus::Success)return;
                        if(Changed){CompactVisualMeshStorage(*Cut);Presentation=Cut->Indices.empty()?nullptr:Cut;Job->Mesh=Presentation;}
                    }
                    if(Presentation){
                        const auto Before=Job->Mesh->Vertices.size();Job->FailureStage=11;
                        VisualPayloadAccounting Warm;Warm.Retain(Job->Base);Warm.Retain(Job->Mesh);
                        const auto Overhead=(Data?Data->capacity():0)+sizeof(VisualTileFaces)+65536;
                        if(Overhead>Job->Budget||Warm.GeometryBytes>Job->Budget-Overhead){Job->FailureStatus=SurfaceStatus::WorkLimit;return;}
                        Job->FailureStatus=CompactVisualPresentationVertices(*Presentation,Job->Stop.get_token(),Job->Budget-Overhead-Warm.GeometryBytes);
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
                        if(Warm.GeometryBytes+InputBytes+PriorCold>Job->Budget||MaximumVisualMeshCodecPackWorkBytes>Job->Budget-Warm.GeometryBytes-InputBytes-PriorCold)return;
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
            });
            return true;
        }
        std::optional<VisualTileKey> Requested()const{
            if(PlanOptionalEpoch!=OptionalEpoch)return {};
            std::optional<VisualTileKey> Key;double Best{};
            for(const auto&[K,T]:Tiles)if(T.State==Status::Requested&&PlannedKeys.contains(K)){
                const auto Delta=K.Minimum(Source->GetDefinition().Grid.GetSpacing())+glm::dvec3(K.Span()*Source->GetDefinition().Grid.GetSpacing()*.5)-Position;
                const auto Distance=glm::length(Delta);const auto Score=Distance*(1.5-.5*glm::dot(Delta,Forward)/std::max(1.,Distance));
                const auto Refinement=[&](auto Candidate){
                    const auto Half=[](std::int64_t V){return V/2-(V%2<0);};
                    while(Candidate.Level<VisualTileKey::MaximumLevel){Candidate={Half(Candidate.X),Half(Candidate.Y),Half(Candidate.Z),std::uint8_t(Candidate.Level+1)};
                        const auto At=Tiles.find(Candidate);if(ForcedRefinement.contains(Candidate)||(At!=Tiles.end()&&At->second.MustRefine))return true;}
                    return false;
                };
                const auto RequiredVolume=[&](auto Candidate){return std::ranges::any_of(RequiredRoots,[&](auto R){return R.Contains(Candidate);});};
                const auto Tier=GetSourceVisualRequestTier(K,RequiredFine,PriorityKeys.contains(K),Refinement(K),RequiredVolume(K));
                const auto PreviousTier=Key?GetSourceVisualRequestTier(*Key,RequiredFine,PriorityKeys.contains(*Key),Refinement(*Key),RequiredVolume(*Key)):5;
                if(!Key||Tier<PreviousTier||(Tier==PreviousTier&&(K.Level>Key->Level||(K.Level==Key->Level&&(Score<Best||(Score==Best&&K<*Key)))))){Key=K;Best=Score;}
            }
            return Key;
        }
        bool RefineCanonicalOverride(VisualTileKey Key){
            if(!Key.Level||std::ranges::none_of(OverrideIdentities,[&](const auto&V){return VisualReadsOverride(Key,V.Key);}))return false;
            auto&T=Tiles.at(Key);T.State=Status::Ready;T.MustRefine=true;T.Issuer={};
            T.Base.reset();T.Mesh.reset();T.PackedBase.reset();T.PackedMesh.reset();T.Faces.reset();TouchPresentation(T);T.HasDraw=false;T.DerivedRetired=false;T.PhysicalCovered=false;
            T.PreparedNeighbors.clear();T.RejectedNeighbors.clear();
            if(FaceCertificates.erase(Key))++FaceEpoch;ProofKeys.erase(Key);
            if(Published.contains(Key)){
                const VisualTilePublicationCandidate Remove{Key,{}};
                if(Runtime.PublishVisualTiles(std::span(&Remove,1),GeometryBytes())!=EditStatus::Committed){Runtime.ClearDistantVisuals();Published.clear();Counters.CapacityLimited=true;}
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
        bool PendingCurrent(const PendingPublication&P,bool CompareBuffers=true)const{
            if(P.Stop.stop_requested()||PhysicalBusy||!Policy||!Plan||CollarUnavailable||!PhysicalCoverageCurrent()||
                P.Epoch!=Epoch||P.PolicyRevision!=PolicyRevision||P.Roots!=Plan->Roots||P.Required!=RequiredFine||P.Distance!=PlanDistance)return false;
            const auto Fine=Runtime.CapturePhysicalRender();
            if(P.Physical.size()!=(Fine?Fine->Chunks.size():0))return false;
            if(Fine){std::size_t I{};for(const auto&[K,V]:Fine->Chunks){if(P.Physical[I++]!=std::pair{K,V.Resource.Mesh})return false;}}
            for(const auto&S:P.Stamps){
                if(P.Retained.contains(S.Key)&&!Published.contains(S.Key))return false;
                if(S.Empty){if((!ProofKeys.contains(S.Key)&&!P.Retained.contains(S.Key))||!HasEmptyProof(S.Key))return false;continue;}
                const auto At=Tiles.find(S.Key);if(At==Tiles.end())return false;const auto&T=At->second;
                if(T.State!=S.State||(!P.Retained.contains(S.Key)&&T.State!=Status::Ready)||T.Generation!=S.Generation||T.Presentation!=S.Presentation||T.HasDraw!=S.HasDraw||T.CutCurrent!=S.CutCurrent||T.MustRefine!=S.MustRefine||
                    (CompareBuffers&&(T.Mesh!=S.Mesh||T.PackedMesh!=S.PackedMesh))||T.Coverage!=S.Coverage||T.PreparedNeighbors!=S.Neighbors)return false;
                if(P.Retained.contains(S.Key)){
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
            std::vector<std::pair<ChunkKey,RenderMeshIdentity>>{}.swap(P.Physical);
            std::vector<VisualTileKey>{}.swap(P.Roots);std::vector<VisualTileKey>{}.swap(P.Required);std::vector<VisualTileKey>{}.swap(P.Inputs);
        }
        static void ReleasePublicationResources(PendingPublication&P){
            P.Preparation.reset();
            for(auto&C:P.Changes){C.Visual.reset();C.PackedVisual.reset();}
            for(auto&S:P.Stamps){S.Mesh.reset();S.PackedMesh.reset();}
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
            if(!Pending)return;
            const auto Done=Pending->Done.load(std::memory_order_acquire);
            if((!Done&&Clock::now()>=Pending->Deadline)||!PendingCurrent(*Pending))CancelPending();
            if(!Done)return;
            const auto P=std::move(Pending);
            struct Release{PendingPublication&P;bool KeepMetadata{};~Release(){if(!KeepMetadata)Impl::ReleasePendingPins(P);}}Drain{*P};
            if(!PendingCurrent(*P)){++Counters.Stale;trace::Event("SourceHierarchyPublicationStale",P->Epoch);return;}
            VisualPublicationCover Cover;Cover.Blocked=P->Blocked;
            Cover.Build(Plan->Roots,Published,[&](auto K,auto&Wanted){return Select(K,Wanted);});
            if(Cover.Wanted!=P->Wanted||Cover.Retained!=P->Retained||Cover.Blocked!=P->Blocked){++Counters.Stale;return;}
            auto Result=P->Status;
            if(Result==EditStatus::Committed)Result=Runtime.PublishPreparedVisualTiles(P->Changes,GeometryBytes(),P->Preparation);
            if(Result!=EditStatus::Committed){
                trace::Event("SourceHierarchyPreparedPublicationDenied",0,std::uint64_t(Result),0,0,0,GeometryBytes());
                if(Result==EditStatus::Stale||Result==EditStatus::Canceled){++Counters.Stale;return;}
                Counters.CapacityLimited=true;Drain.KeepMetadata=RememberDenied(P,Result);
                if(Result==EditStatus::RenderBytesExceeded)CoarsenOptional();return;
            }
            for(const auto&K:Published)Counters.Retirements+=!P->Wanted.contains(K);
            Counters.Publications+=P->Wanted.size();Published=std::move(P->Wanted);
            for(const auto&C:P->Changes)if(const auto At=Tiles.find(C.Key);At!=Tiles.end())At->second.RetiredDerivedBytes=0;
            for(const auto&C:P->Changes)if(const auto At=Tiles.find(C.Key);At!=Tiles.end()&&Published.contains(C.Key)){
                // Snapshot vectors were allocated before renderer admission;
                // moving them cannot fail after the actual cohort commits.
                const auto Stamp=std::ranges::lower_bound(P->Stamps,C.Key,{},&PublicationStamp::Key);
                At->second.PublicationDirty=false;At->second.PublishedNeighbors=std::move(Stamp->Neighbors);
                At->second.PublishedCoverage=std::move(Stamp->Coverage);At->second.PublishedPhysicalCovered=At->second.PhysicalCovered;
                At->second.PublishedPhysicalMesh=At->second.PhysicalMesh;At->second.PublishedPhysical=std::move(Stamp->PublishedPhysical);
            }
            ReclaimPublishedDerivatives();
            std::erase_if(Tiles,[&](const auto&V){return !PlannedKeys.contains(V.first)&&!Published.contains(V.first);});
            trace::Event("SourceHierarchyPublicationCommitted",P->Epoch,0,0,0,0,Published.size());
        }
        void QueuePublication(std::vector<VisualTilePublicationCandidate>Changes,VisualPublicationCover Cover){
            auto&Wanted=Cover.Wanted;
            if(Changes.empty()){
                // Certified proof terminals have no renderer resource. Their
                // exact source volume can change without spending mutation or
                // worker slots on no-op null resource candidates.
                ClearDenied();for(const auto&K:Published)Counters.Retirements+=!Wanted.contains(K);
                Counters.Publications+=Wanted.size();Published=std::move(Wanted);return;
            }
            if(DeniedCurrent(Changes,Cover)){
                Counters.CapacityLimited=true;++Counters.PublicationSuppressed;
                if(std::has_single_bit(Counters.PublicationSuppressed))trace::Event("SourceHierarchyPublicationBackpressure",Counters.PublicationSuppressed,std::uint64_t(Denied->Status),0,0,0,Changes.size());
                return;
            }
            ClearDenied();
            auto P=std::make_shared<PendingPublication>();P->Epoch=Epoch;P->PolicyRevision=PolicyRevision;P->Deadline=Clock::now()+Lifetime;
            P->Changes=std::move(Changes);P->Wanted=std::move(Wanted);P->Retained=std::move(Cover.Retained);P->Blocked=std::move(Cover.Blocked);P->Stamps.reserve(P->Wanted.size());
            P->Roots=Plan->Roots;P->Required=RequiredFine;P->Distance=PlanDistance;
            P->Envelope=*Policy;P->CapacityRevision=Runtime.GetVisualCapacityRevision();P->SourceGeometryBytes=GeometryBytes();
            const auto Current=Runtime.CaptureRender();P->HadRender=bool(Current);P->RenderAtAttempt=Current;
            P->ChangeKinds.reserve(P->Changes.size());for(const auto&C:P->Changes)P->ChangeKinds.push_back(std::uint8_t((C.Visual?1:0)|(C.PackedVisual?2:0)));
            std::vector<VisualTileKey>Inputs;Inputs.reserve(P->Wanted.size()*7);
            for(const auto&K:P->Wanted){Inputs.push_back(K);PublicationStamp S;S.Key=K;S.Empty=(ProofKeys.contains(K)||P->Retained.contains(K))&&HasEmptyProof(K);
                if(!S.Empty){const auto&T=Tiles.at(K);S.State=T.State;S.Generation=T.Generation;S.Presentation=T.Presentation;S.HasDraw=T.HasDraw;S.CutCurrent=T.CutCurrent;S.MustRefine=T.MustRefine;
                    S.Mesh=T.Mesh;S.PackedMesh=T.PackedMesh;S.Coverage=T.Coverage;S.Neighbors=T.PreparedNeighbors;
                    S.PublishedPhysical=CapturePhysicalDependencies(K);
                    if(P->Retained.contains(K)){
                        S.PublishedCoverage=T.PublishedCoverage;S.PublishedNeighbors=T.PublishedNeighbors;
                        S.PublishedPhysicalCovered=T.PublishedPhysicalCovered;S.PublishedPhysicalMesh=T.PublishedPhysicalMesh;S.PublishedPhysical=T.PublishedPhysical;
                        const auto Current=Runtime.CaptureRender();if(Current)if(const auto At=Current->VisualTiles.find(K);At!=Current->VisualTiles.end())S.PublishedMesh=At->second.Resource.Mesh;
                        for(const auto&N:S.PublishedNeighbors)Inputs.push_back(N.Key);
                    }
                    for(const auto&N:S.Neighbors)Inputs.push_back(N.Key);}
                P->Stamps.push_back(std::move(S));}
            std::ranges::sort(Inputs);Inputs.erase(std::unique(Inputs.begin(),Inputs.end()),Inputs.end());
            P->Overrides=CaptureVisualOverrideClosure(OverrideIdentities,Inputs);
            P->Inputs=std::move(Inputs);
            if(const auto Fine=Runtime.CapturePhysicalRender()){P->Physical.reserve(Fine->Chunks.size());for(const auto&[K,V]:Fine->Chunks)P->Physical.emplace_back(K,V.Resource.Mesh);}
            Pending=P;
            if(!FitsSourceVisualPayload(Charge().Bytes(),0,PayloadBudget())){Pending.reset();Counters.CapacityLimited=true;return;}
            auto Reserved=Runtime.ReserveVisualTilePreparation(P->Changes,GeometryBytes());
            if(!Reserved||!*Reserved){Pending.reset();Counters.CapacityLimited=true;
                const auto Result=Reserved?EditStatus::Unavailable:Reserved.error();RememberDenied(P,Result);
                trace::Event("SourceHierarchyPublicationReserveDenied",0,std::uint64_t(Result),0,0,0,GeometryBytes());return;}
            P->Preparation=std::move(*Reserved);
            if(!FitsSourceVisualPayload(Charge().Bytes(),0,PayloadBudget())){Pending.reset();Counters.CapacityLimited=true;return;}
            try{Runtime.QueueSourceRead([P]{
                    trace::Scope Trace("SourceHierarchyDetachedPublication",P->Epoch);
                    try{P->Status=P->Preparation->Prepare(P->Stop.get_token());}catch(...){P->Status=EditStatus::PreparationFailed;}
                    P->Done.store(true,std::memory_order_release);
                });
            }catch(...){
                // JobSystem publishes no job when Submit throws. Keep the
                // immutable permit in the ordinary owned drain path, marked
                // complete, instead of leaving an unqueueable pending job.
                P->Stop.request_stop();P->Status=EditStatus::PreparationFailed;P->Done.store(true,std::memory_order_release);
            }
            trace::Event("SourceHierarchyPublicationQueued",P->Epoch,P->Changes.size(),0,0,0,GeometryBytes());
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
            struct Preparation {VisualTileKey Key;std::vector<Neighbor>Neighbors;};
            std::optional<Preparation> NextPreparation;
            const auto BuildCover=[&]{Cover.Build(Plan->Roots,Published,[&](auto K,auto&Keys){return Select(K,Keys);});};
            BuildCover();
            // Each rejected boundary can roll back only a changing root. A
            // retained root keeps the actual old geometry/signature, never a
            // newly prepared dirty cache entry. Closure is bounded by27 roots.
            for(std::size_t Attempt=0;Attempt<=Plan->Roots.size();++Attempt){
                bool Retry=false;
                const auto BlockChanging=[&](VisualTileKey K){return !Cover.Retained.contains(K)&&Cover.Block(Plan->Roots,K);};
                for(const auto&K:Published)if(!Cover.Wanted.contains(K)&&!CoversOld(K,Cover.Wanted))Retry=Cover.Block(Plan->Roots,K)||Retry;
                if(Retry){BuildCover();continue;}
                for(const auto&K:Cover.Wanted){
                    for(const auto&Other:Cover.Wanted)if(K.Touches(Other)&&std::abs(int(K.Level)-int(Other.Level))>1&&NeedsBalance(K,Other)){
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
                    std::vector<Neighbor> Neighbors;std::optional<VisualTileKey> ProofRefinement;
                    const std::array<std::int64_t,3> Low{K.X*K.Span(),K.Y*K.Span(),K.Z*K.Span()};
                    for(unsigned Face=0;Face<6;++Face){
                        // Verified physical fine is the actual neighbor, even
                        // when a logical coarse base overlaps its excluded box.
                        if(K.Level==0){ChunkKey Adjacent{K.X,K.Y,K.Z};auto&A=Face/2==0?Adjacent.X:Face/2==1?Adjacent.Y:Adjacent.Z;A+=(Face&1)?1:-1;
                            if(std::ranges::find(PhysicalKeys,Adjacent)!=PhysicalKeys.end())continue;}
                        for(const auto&Other:Cover.Wanted){
                            if(Other.Level!=K.Level+1)continue;
                            const std::array<std::int64_t,3> Next{Other.X*Other.Span(),Other.Y*Other.Span(),Other.Z*Other.Span()};const auto Axis=Face/2;
                            if((Face&1?Low[Axis]+K.Span()!=Next[Axis]:Low[Axis]!=Next[Axis]+Other.Span()))continue;
                            bool Covers=true;for(const auto A:{VisualFaceU(Face),VisualFaceV(Face)})Covers&=Next[A]<=Low[A]&&Next[A]+Other.Span()>=Low[A]+K.Span();
                            if(!Covers)continue;
                            if(HasEmptyProof(Other)&&(ProofKeys.contains(Other)||Cover.Retained.contains(Other))){
                                if(NeedsBalance(K,Other))ProofRefinement=Other;
                                continue;
                            }
                            const auto Found=Tiles.find(Other);if(Found==Tiles.end())continue;
                            const auto&N=Found->second;Neighbors.push_back({Face,{Other,N.Base,N.Faces},N.Generation,N.PackedBase});
                        }
                    }
                    const bool Retained=Cover.Retained.contains(K);
                    const bool ActualUnchanged=Published.contains(K)&&(Retained||!T.PublicationDirty);
                    if(ProofRefinement){
                        Refine(*ProofRefinement);PublishGate(10,K,*ProofRefinement,Cover.Wanted.size());
                        Retry=BlockChanging(K)|BlockChanging(*ProofRefinement);
                        if(Retry)break;
                        continue; // both are unchanged parts of the old cohort
                    }
                    const bool SignatureCurrent=Matches(ActualUnchanged?T.PublishedNeighbors:T.PreparedNeighbors,Neighbors);
                    if(SignatureCurrent&&(ActualUnchanged||T.CutCurrent)&&
                        (ActualUnchanged||!T.DerivedRetired))continue;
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
                    if(InputsReady&&!NextPreparation)NextPreparation=Preparation{K,Neighbors};
                    PublishGate(!T.CutCurrent?12:T.DerivedRetired?13:14,K,{},Cover.Wanted.size(),T.Generation);
                    Retry=BlockChanging(K);if(Retry)break;
                }
                if(Retry){BuildCover();continue;}
                break;
            }
            // A dirty planning epoch may have just requested exact refinement.
            // The old compatible cover can stay, but no new candidate uses a
            // mixture of planning identities before Update reconstructs it.
            if(PlanForcedEpoch!=ForcedEpoch){PublishGate(6,{}, {},Cover.Wanted.size(),FaceEpoch);return;}
            std::vector<VisualTilePublicationCandidate> Changes;
            const auto Render=Runtime.CaptureRender();
            for(const auto&Key:Published)if(!Cover.Wanted.contains(Key)&&Render&&Render->VisualTiles.contains(Key))Changes.push_back({Key,{}});
            for(const auto&Key:Cover.Wanted)if(!Cover.Retained.contains(Key)&&(!Published.contains(Key)||(!ProofKeys.contains(Key)&&Tiles.at(Key).PublicationDirty))){
                if(ProofKeys.contains(Key)){if(Render&&Render->VisualTiles.contains(Key))Changes.push_back({Key,{}});}
                else Changes.push_back({Key,Tiles.at(Key).Mesh,Tiles.at(Key).PackedMesh});
            }
            if(Changes.empty()&&Cover.Wanted==Published){
                if(NextPreparation){auto&T=Tiles.at(NextPreparation->Key);Prepare(NextPreparation->Key,{},T.Base,std::move(NextPreparation->Neighbors));}
                else PublishGate(7,{}, {},Cover.Wanted.size());
                return;
            }
            std::ranges::sort(Changes,{},&VisualTilePublicationCandidate::Key);
            QueuePublication(std::move(Changes),std::move(Cover));
        }
    };
    SourceVisualHierarchy::SourceVisualHierarchy(std::shared_ptr<RegionSource>S,std::shared_ptr<SourceDurability>D,Field&F,TerrainRuntime&R,SourceResidency::IssuerCheck C)
        :State(std::make_unique<Impl>(Impl{.Source=std::move(S),.Durable=std::move(D),.Storage=F,.Runtime=R,.Check=std::move(C)})){}
    SourceVisualHierarchy::~SourceVisualHierarchy(){if(State->Active)State->Active->Stop.request_stop();State->CancelPending();}
    void SourceVisualHierarchy::Update(const RenderCameraInput&Camera,const WorldVisualPolicy*P,std::uint64_t Revision){
        if(Revision!=State->PolicyRevision){
            State->Reset();State->PolicyRevision=Revision;State->Policy.reset();
            if(P&&P->Enabled&&P->TerrainLod&&P->HierarchicalTerrain&&P->IsValid())State->Policy=*P;
        }
        if(!State->RefreshSource()){State->CollectPublication();return;}
        if(!State->Policy||!State->Durable->IsInitialized())return;
        State->Counters.PreparationUnsupported=State->Policy->GetTerrainPreparedGeometryBudget()<MinimumSourceVisualWorkBytes;
        if(State->Counters.PreparationUnsupported)return;
        State->Position=glm::dvec3(Camera.Position);
        const auto Look=glm::dvec3(Camera.LookDirection);const auto LookLength=glm::length(Look);if(std::isfinite(LookLength)&&LookLength>0)State->Forward=Look/LookLength;
        if(!std::isfinite(glm::length(State->Position))||!std::isfinite(Camera.FarPlane)||Camera.FarPlane<=0){State->Reset();return;}
        std::vector<ChunkKey> PhysicalKeys;
        const auto Fine=State->Runtime.CapturePhysicalRender();
        if(Fine)for(const auto&[K,V]:Fine->Chunks)PhysicalKeys.push_back(K);
        const bool CoverageChanged=PhysicalKeys!=State->PhysicalKeys;
        State->PhysicalKeys=std::move(PhysicalKeys);
        bool CollarChanged=false;
        if(CoverageChanged||Fine!=State->PhysicalCapture.lock()){
            auto Required=Fine?CaptureVisualPhysicalCollar(*Fine,State->Source->GetDefinition().Grid):std::optional(std::vector<VisualTileKey>{});
            if(!Required){State->Reset();State->CollarUnavailable=true;State->Counters.CapacityLimited=true;return;}
            CollarChanged=*Required!=State->RequiredFine;State->RequiredFine=std::move(*Required);State->PhysicalCapture=Fine;
        }
        const auto Distance=std::min(State->Policy->MaximumDistance,double(Camera.FarPlane));
        const auto CellWidth=32*State->Source->GetDefinition().Grid.GetSpacing();
        const auto CellValue=glm::floor(State->Position/CellWidth);
        if(glm::any(glm::greaterThan(glm::abs(CellValue),glm::dvec3(VisualTileKey::CoordinateLimit)))){State->Reset();return;}
        const std::array<std::int64_t,3> Cell{std::int64_t(CellValue.x),std::int64_t(CellValue.y),std::int64_t(CellValue.z)};
        if((CollarChanged||State->PlanCell!=Cell||State->PlanDistance!=Distance)&&(State->OptionalSplits||State->OptionalBudgetLimited)){
            State->OptionalSplits=0;State->OptionalBudgetLimited=false;++State->OptionalEpoch;
        }
        const bool Inside=State->Plan&&glm::all(glm::greaterThanEqual(State->Position-glm::dvec3(Distance),State->PlanMinimum))&&glm::all(glm::lessThanEqual(State->Position+glm::dvec3(Distance),State->PlanMaximum));
        if(!CollarChanged&&State->Plan&&State->PlanCell==Cell&&State->PlanDistance==Distance&&State->PlanForcedEpoch==State->ForcedEpoch&&State->PlanFaceEpoch==State->FaceEpoch&&State->PlanOptionalEpoch==State->OptionalEpoch&&(Inside||State->CollarUnavailable)){if(CoverageChanged&&!State->CollarUnavailable)State->UpdateCoverage();return;}
        trace::Scope PlanTrace("SourceHierarchyPlan");
        const std::vector<VisualTileKey> Forced(State->ForcedRefinement.begin(),State->ForcedRefinement.end());
        const auto Capacity=State->Capacity();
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
        if(Needed.size()>Capacity.Records){State->Reset();State->Counters.CapacityLimited=true;State->CollarUnavailable=true;return;}
        if(State->CollarUnavailable){
            trace::Event("SourceHierarchyCollarDenied",0,State->RequiredFine.size(),0,0,0,Needed.size());
            State->Published.clear();State->Runtime.ClearDistantVisuals();
            // Continue bounded immutable source discovery. Actual face facts
            // can remove irrelevant balance edges; no mismatched cover draws.
        }
        State->PlannedKeys=Needed;
        // Keep a bounded old visible cover until its compatible replacement
        // cohort commits. Tiles wholly outside the requested cube can retire
        // immediately; their geometry cannot be inside the camera far sphere.
        std::vector<std::pair<double,VisualTileKey>> Retained;
        const auto Spacing=State->Source->GetDefinition().Grid.GetSpacing();
        for(const auto&K:State->Published)if(!Needed.contains(K)&&!State->ProofKeys.contains(K)&&State->Tiles.contains(K)){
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
        std::erase_if(State->Tiles,[&](const auto&V){return !Needed.contains(V.first);});
        for(const auto&Key:Needed)if(!State->Tiles.contains(Key)&&State->Sequence!=UINT64_MAX)State->Tiles.emplace(Key,Impl::Tile{.Generation=++State->Sequence,.Coverage=State->CoverageFor(Key)});
        for(auto&[K,T]:State->Tiles)if(T.PayloadRetired&&State->PlannedLeaves.contains(K)&&State->Sequence!=UINT64_MAX){T.State=Impl::Status::Requested;T.Generation=++State->Sequence;T.PayloadRetired=false;}
        State->ReclaimAncestors();
        State->UpdateCoverage();
        if(State->Active&&!Needed.contains(State->Active->Key))State->Active->Stop.request_stop();
        State->Plan=std::move(Plan);
        State->PlanCell=Cell;State->PlanDistance=Distance;State->PlanForcedEpoch=State->ForcedEpoch;
        State->PlanFaceEpoch=State->FaceEpoch;
        State->PlanOptionalEpoch=State->OptionalEpoch;
        State->PlanMinimum=glm::dvec3(std::numeric_limits<double>::infinity());State->PlanMaximum=glm::dvec3(-std::numeric_limits<double>::infinity());
        for(const auto&K:State->Plan->Roots){const auto Low=K.Minimum(State->Source->GetDefinition().Grid.GetSpacing());State->PlanMinimum=glm::min(State->PlanMinimum,Low);State->PlanMaximum=glm::max(State->PlanMaximum,Low+glm::dvec3(K.Span()*State->Source->GetDefinition().Grid.GetSpacing()));}
    }
    void SourceVisualHierarchy::SetPhysicalBusy(bool V){State->PhysicalBusy=V;if(!V)return;State->CancelPending();for(auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Generating){T.State=Impl::Status::Requested;T.Issuer={};if(State->Sequence!=UINT64_MAX)T.Generation=++State->Sequence;else T.State=Impl::Status::Failed;++State->Counters.Stale;}}
    void SourceVisualHierarchy::Step(bool Busy){
        SetPhysicalBusy(Busy);
        if(!State->RefreshSource()){State->CollectPublication();return;}
        State->ValidatePhysicalCover();
        State->CollectPublication();
        if(State->Pending)return;
        if(State->Active&&Clock::now()>=State->Active->Deadline)State->Active->Stop.request_stop();
        for(auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Generating&&Clock::now()>=T.Deadline){T.State=Impl::Status::Failed;++State->Counters.Failures;}
        if(State->Active&&State->Active->Done.load(std::memory_order_acquire)){
            const auto Job=std::move(State->Active);const auto At=State->Tiles.find(Job->Key);
            if(Job->Epoch!=State->Epoch||!State->InputsCurrent(*Job)||Job->Stop.stop_requested()||At==State->Tiles.end()||At->second.Generation!=Job->Generation||
                (Job->Issuer.Owner.IsValid()&&!State->Check(Job->Issuer))){
                ++State->Counters.Stale;
                if(Job->Epoch==State->Epoch&&State->InputsCurrent(*Job)&&At!=State->Tiles.end()&&At->second.Generation==Job->Generation&&At->second.State==Impl::Status::Loading){
                    At->second.State=Impl::Status::Failed;++State->Counters.Failures;
                }
            }
            else if(Job->PhysicalCovered&&(Job->Coverage!=At->second.Coverage||!State->PhysicalMatches(Job->Key,Job->PhysicalMesh))){
                ++State->Counters.Stale;At->second.PhysicalCovered=false;
                if(State->Sequence==UINT64_MAX)At->second.State=Impl::Status::Failed;
                else{At->second.State=Impl::Status::Requested;At->second.Generation=++State->Sequence;}
            }
            else if(Job->Refine&&!Job->Success&&(At->second.Base||At->second.PackedBase)){
                const auto Charge=State->Charge(&At->second,Job.get(),true);
                const auto Budget=State->Policy?State->Policy->GetTerrainResidentGeometryBudget():0;
                if(!State->Policy||Charge.GeometryBytes>Budget||State->ConvertedBytes()>Budget-std::min(Budget,Charge.GeometryBytes)||!FitsSourceVisualPayload(Charge.Bytes(),Job->Budget,State->PayloadBudget())){
                    trace::Event("SourceHierarchyRefinementChargeDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Charge.Bytes());
                    At->second.State=Impl::Status::Failed;++State->Counters.Failures;State->Counters.CapacityLimited=true;
                    if(State->CoarsenOptional()){At->second.State=Impl::Status::Ready;State->Refine(*Job->Refine);}
                }else{
                    At->second.State=Impl::Status::Ready;At->second.RejectedNeighbors=Impl::Identities(Job->Neighbors);
                    // The rejected coarse fallback is not a compatible new
                    // candidate until its whole finer cohort completes. Keep
                    // any actual old draw separately; never retry this same
                    // immutable fine/coarse signature as though it changed.
                    if(const auto Coarse=State->Tiles.find(*Job->Refine);Coarse!=State->Tiles.end())Coarse->second.MustRefine=true;
                    State->Refine(*Job->Refine);
                    trace::Event("SourceHierarchyTransitionRefinement",Job->Generation,Job->Refine->Level,Job->Refine->X,Job->Refine->Y,Job->Refine->Z);
                }
            }
            else{
                const bool RetireCompleted=Job->Success&&State->UnpublishedAncestor(Job->Key);
                if(RetireCompleted){
                    // This unpublished parent's complete child volume is
                    // already planned. Preserve actual face/empty facts and
                    // explicitly retire the optional fallback, never invent air.
                    Job->Mesh.reset();Job->Base.reset();Job->PackedMesh.reset();Job->PackedBase.reset();
                    trace::Event("SourceHierarchyUnpublishedParentCompleted",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z);
                }
                const auto Charge=State->Charge(&At->second,Job.get());
                if(!Job->Success)trace::Event("SourceHierarchyWorkerFailed",Job->Generation,Job->FailureStage,Job->Key.X,Job->Key.Y,Job->Key.Z,std::uint64_t(Job->FailureStatus));
                const auto Budget=State->Policy?State->Policy->GetTerrainResidentGeometryBudget():0;
                const auto Converted=State->ConvertedBytes();
                const bool GeometryDenied=Charge.GeometryBytes>Budget||Converted>Budget-std::min(Budget,Charge.GeometryBytes);
                if(Job->Success&&GeometryDenied){
                    trace::Event("SourceHierarchyGeometryDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Charge.GeometryBytes+Converted);
                    State->TraceDeniedInventory();
                    VisualPayloadAccounting Candidate;Candidate.Retain(Job->Base);Candidate.Retain(Job->PackedBase);const auto BaseBytes=Candidate.GeometryBytes;Candidate.Retain(Job->Mesh);Candidate.Retain(Job->PackedMesh);
                    trace::Event("SourceHierarchyCandidateGeometry",Job->Generation,Job->Key.Level,BaseBytes,Candidate.GeometryBytes-BaseBytes,State->GeometryBytes(),Charge.GeometryBytes+Converted);
                }
                else if(!FitsSourceVisualPayload(Charge.Bytes(),Job->Budget,State->PayloadBudget())){
                    trace::Event("SourceHierarchyPayloadDenied",Job->Generation,Job->Key.Level,Job->Key.X,Job->Key.Y,Job->Key.Z,Charge.Bytes());
                    trace::Event("SourceHierarchyPayloadInventory",Job->Generation,State->PayloadBudget(),Charge.GeometryBytes,Charge.PayloadBytes,Job->Budget,Charge.GetFaceBytes());
                }
                if(!State->Policy||!Job->Success||GeometryDenied||!FitsSourceVisualPayload(Charge.Bytes(),Job->Budget,State->PayloadBudget())){
                    At->second.State=Impl::Status::Failed;++State->Counters.Failures;
                    if(Job->Success&&GeometryDenied&&State->CoarsenOptional()&&State->Sequence!=UINT64_MAX){At->second.State=Impl::Status::Requested;At->second.Generation=++State->Sequence;}
                }
                else{At->second.State=Impl::Status::Ready;At->second.Mesh=std::move(Job->Mesh);At->second.Base=std::move(Job->Base);At->second.PackedMesh=std::move(Job->PackedMesh);At->second.PackedBase=std::move(Job->PackedBase);At->second.Faces=std::move(Job->Faces);At->second.PreparedNeighbors=Impl::Identities(Job->Neighbors);At->second.RejectedNeighbors.clear();At->second.PayloadRetired=false;At->second.DerivedRetired=false;At->second.PublicationDirty=State->Published.contains(Job->Key);At->second.MustRefine=PreserveVisualRefinement(At->second.MustRefine,Job->Refine&&*Job->Refine==Job->Key);At->second.HasDraw=bool(At->second.Mesh||At->second.PackedMesh);At->second.PhysicalCovered=Job->PhysicalCovered&&!At->second.Base&&!At->second.PackedBase;At->second.PhysicalMesh=Job->PhysicalMesh;At->second.CutCurrent=At->second.Coverage==Job->Coverage;State->TouchPresentation(At->second);State->RememberFaces(Job->Key,At->second.Faces,Job->CanonicalEmpty);if(Job->Refine)State->Refine(*Job->Refine);}
                if(RetireCompleted&&At->second.State==Impl::Status::Ready)At->second.PayloadRetired=true;
            }
            Job->Mesh.reset();Job->Base.reset();Job->PackedMesh.reset();Job->PackedBase.reset();Job->Faces.reset();Job->InputBase.reset();Job->InputPackedBase.reset();Job->InputFaces.reset();Job->InputOverrides.reset();Job->Neighbors.clear();
        }
        State->ReclaimAncestors();
        State->ReclaimPublishedDerivatives();
        if(!State->Policy||State->Active||State->Pending||Busy||!State->Durable->IsInitialized())return;
        {
            const auto Render=State->Runtime.CaptureRender();
            std::erase_if(State->Published,[&](const auto&Key){if(State->ProofKeys.contains(Key))return !State->HasEmptyProof(Key);const auto At=State->Tiles.find(Key);return At==State->Tiles.end()||(At->second.HasDraw&&(!Render||!Render->VisualTiles.contains(Key)));});
        }
        State->Publish();
        State->RefineOptional();
        if(State->Active||State->Pending)return;
        if(State->Source->GetDefinition().Kind==RegionSourceKind::Authored){
            if(const auto Key=State->Requested())if(!State->RefineCanonicalOverride(*Key))State->Prepare(*Key);
        }
    }
    std::optional<SourceGenerationRequest> SourceVisualHierarchy::TakeRequest(SpatialResidencyAudience Issuer){
        if(!State->RefreshSource())return {};
        if(!State->Policy||State->Source->GetDefinition().Kind!=RegionSourceKind::Procedural||State->Counters.PreparationUnsupported||State->PhysicalBusy||State->Active||State->Pending||!State->Durable->IsInitialized()||!State->Check(Issuer))return {};
        for(const auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Generating)return {};
        if(const auto Key=State->Requested()){
            if(State->RefineCanonicalOverride(*Key))return {};
            auto&T=State->Tiles.at(*Key);T.State=Impl::Status::Generating;T.Issuer=Issuer;T.Deadline=Clock::now()+Lifetime;
            return SourceGenerationRequest{State->TokenEpoch+std::to_string(T.Generation),HaloBounds(*Key),true,Key->Level,std::uint32_t(Key->Stride()),35};
        }return {};
    }
    std::string SourceVisualHierarchy::Complete(std::string_view Token,SpatialResidencyAudience Issuer,std::span<const std::uint8_t> Bytes){
        if(!State->RefreshSource())return "Busy";
        auto*T=State->Owned(Token,Issuer);if(!T||State->PhysicalBusy)return "Stale";
        if(Bytes.size()!=Count*6)return "Invalid";
        if(State->Active||State->Pending)return "Busy";
        for(auto&[K,V]:State->Tiles)if(&V==T)return State->Prepare(K,std::make_shared<const std::vector<std::uint8_t>>(Bytes.begin(),Bytes.end()))?std::string{}:"Busy";
        return "Stale";
    }
    bool SourceVisualHierarchy::FailRequest(std::string_view Token,SpatialResidencyAudience Issuer){if(!State->RefreshSource())return false;auto*T=State->Owned(Token,Issuer);if(!T)return false;T->State=Impl::Status::Failed;++State->Counters.Failures;return true;}
    std::size_t SourceVisualHierarchy::RetryFailures(){std::size_t Count{};for(auto&[K,T]:State->Tiles)if(T.State==Impl::Status::Failed&&State->Sequence!=UINT64_MAX){T.State=Impl::Status::Requested;T.Generation=++State->Sequence;++Count;}return Count;}
    SourceVisualInfo SourceVisualHierarchy::GetInfo()const{
        auto I=State->Counters;I.Configured=State->Policy.has_value();I.Hierarchical=I.Configured;
        I.CollarUnavailable=State->CollarUnavailable;
        I.Available=I.Configured&&State->Durable->IsInitialized()&&!I.PreparationUnsupported&&!I.CollarUnavailable;I.Targets=State->Tiles.size();
        I.Leaves=State->PlannedLeaves.size();
        const auto Render=State->Runtime.CaptureRender();if(Render)I.Ready=Render->VisualTiles.size();
        if(State->Plan)for(const auto&K:State->RequiredFine)if(std::ranges::any_of(State->Plan->Roots,[&](const auto&R){return R.Contains(K);})){
            ++I.CollarTargets;I.CollarReady+=State->Published.contains(K)&&Render&&Render->VisualTiles.contains(K);
        }
        I.CoveredTiles=State->Published.size();
        I.ProofTerminals=State->ProofKeys.size();I.ProofBytes=I.ProofTerminals*(sizeof(decltype(State->FaceCertificates)::value_type)+sizeof(VisualTileKey)+6*sizeof(void*));
        if(State->Plan){I.CoverageRoots=State->Plan->Roots.size();for(const auto&R:State->Plan->Roots){
            std::int64_t Volume{};for(const auto&K:State->Published)if(R.Contains(K))Volume+=K.Span()*K.Span()*K.Span();
            I.CoveredRoots+=Volume==R.Span()*R.Span()*R.Span();}}
        if(!State->PhysicalCoverageCurrent()||!State->PublishedCoverageCurrent()){I.Available=false;I.CollarUnavailable=true;I.CoveredRoots=0;I.CoveredTiles=0;I.CollarReady=0;}
        I.Jobs=bool(State->Active||State->Pending);I.Bytes=State->Charge().Bytes()+(State->Active?State->Active->Budget:0);
        if(State->Pending&&State->Pending->Preparation){const auto P=RenderStage::GetVisualPreparationInfo(State->Pending->Preparation);
            I.PublicationJobs=1;I.PublicationPreparedBytes=P.PreparedRenderBytes;I.PublicationReservedBytes=P.ReservedPreparationBytes;
            I.Bytes+=P.PreparedRenderBytes;if(!P.CapturedCurrent)I.Bytes+=P.RetainedOldRenderBytes;}
        I.EffectiveDistance=State->Plan?State->PlanDistance:0;return I;
    }
}
