// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/TerrainRuntime.hpp"
#include "terrain/VisualMemoryPolicy.hpp"
#include "terrain/ThroughputTrace.hpp"

#include "terrain/PhysicsStage.hpp"
#include "terrain/VisualDensityView.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/Profiler.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/terrain/RegionSource.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <string_view>

namespace gargantuan::terrain {
    std::array<MaterialId,64>TerrainRuntime::CaptureVisualMaterialIds()const noexcept{
        return VisualPalette?VisualPalette->CaptureIds():std::array<MaterialId,64>{};
    }
    namespace {
        // Rejected service/physical-busy modes have no runtime owner. Refuse
        // explicit requests before materializing Field state or creating native
        // bodies/workers.
        bool LegacyStartupControls()noexcept{
            if(const auto*Value=std::getenv("GARGANTUAN_TERRAIN_SERVICE_POLICY");Value&&std::string_view(Value)!="Legacy")return false;
            for(const auto*Name:{"GARGANTUAN_TERRAIN_NUMERICAL_OVERLAP","GARGANTUAN_TERRAIN_PHYSICAL_PLAN_OVERLAP",
                "GARGANTUAN_TERRAIN_PHYSICAL_PLAN_ADMISSION","GARGANTUAN_TERRAIN_PHYSICAL_PLAN_BUILD","GARGANTUAN_TERRAIN_PHYSICAL_BASELINE_INTAKE"}){
                if(const auto*Value=std::getenv(Name);Value&&std::string_view(Value)!="Disabled")return false;
            }
            return true;
        }
        std::size_t PreparationWorkers()noexcept{
            const auto*Value=std::getenv("GARGANTUAN_TERRAIN_NATIVE_WORKERS");
            return Value&&std::string_view(Value)=="4"?4u:2u;
        }
        std::size_t RenderCharge(const std::shared_ptr<const RenderState> &State) noexcept {
            return State ? State->AdmissionBytes + State->VisualVariantBytes : 0;
        }
        std::expected<std::size_t,EditStatus> PresentedPhysicalCount(const TerrainRuntime&Runtime,
            const std::shared_ptr<const RenderState>&Raw) noexcept {
            const auto Fine=Runtime.CapturePhysicalRender();
            // A valid empty verified mask has a nonnull empty snapshot. Do not
            // turn failure to construct that snapshot into free draw capacity.
            if(Raw&&!Raw->Chunks.empty()&&!Fine)return std::unexpected(EditStatus::Unavailable);
            return Fine?Fine->Chunks.size():0;
        }
        bool ClearVisualStage(RenderStage &Stage, GridSpec Grid, Revision Publication) {
            const auto Before = Stage.Capture();
            if (!Before) return true;
            if(!Before->VisualTiles.empty()) {
                std::vector<VisualTilePublicationCandidate> Removed;
                for(const auto &[Key,Value]:Before->VisualTiles)Removed.push_back({Key,{}});
                auto Prepared=Stage.StageVisualTiles(Grid,Removed,RenderStage::MaximumBytes);
                if(!Prepared)return false;
                (*Prepared)->Install(Publication);
                if(!(*Prepared)->IsInstalled())return false;
            }
            if(Before->Chunks.empty())return true;
            std::vector<ChunkPublicationCandidate> Changes;
            for (const auto &[Key, Chunk] : Before->Chunks) Changes.push_back({Key, {}, {}, false});
            auto Prepared = Stage.Stage(Grid, Changes);
            if (!Prepared) return false;
            (*Prepared)->Install(Publication);
            return (*Prepared)->IsInstalled();
        }
        class CombinedInstall final : public StagedPublication {
        public:
            explicit CombinedInstall(PhysicsStage &Provider) : Provider(Provider) {}
            void Install(Revision Value) noexcept override {
                trace::Scope Trace("ProviderInstall");
                Physical->Install(Value);
                if (!Physical->IsInstalled() || !Provider.IsHealthy()) return;
                Visual->Install(Value);
                Installed = Visual->IsInstalled();
            }
            [[nodiscard]] bool IsInstalled() const noexcept override { return Installed; }
            PhysicsStage &Provider;
            std::unique_ptr<StagedPublication> Visual;
            std::unique_ptr<StagedPublication> Physical;
            bool Installed{};
        };

        class RuntimePreparation final : public PublicationPreparation {
        public:
            std::shared_ptr<PublicationPreparation> Visual,Physical;
            std::size_t GetPreparedRenderBytes() const noexcept override {return Visual?Visual->GetPreparedRenderBytes():0;}
            EditStatus Prepare(std::stop_token Stop) override {
                if(Stop.stop_requested()) return EditStatus::Canceled;
                if(Visual) {const auto Status=Visual->Prepare(Stop);if(Status!=EditStatus::Committed)return Status;}
                if(Physical) return Physical->Prepare(Stop);
                return Stop.stop_requested()?EditStatus::Canceled:EditStatus::Committed;
            }
        };

        class RuntimePublisher final : public CohortPublisher {
        public:
            RuntimePublisher(RenderStage &Render, PhysicsStage &Physics, std::shared_ptr<RegionSource> Source = {},
                RenderStage *Distant = nullptr, bool VisualBudget = false, std::uint64_t *CapacityRevision = nullptr,
                std::size_t CombinedRenderLimit=RenderStage::MaximumBytes)
                : Render(Render), Physics(Physics), Source(std::move(Source)), Distant(Distant), VisualBudget(VisualBudget), CapacityRevision(CapacityRevision), CombinedRenderLimit(CombinedRenderLimit) {}
            std::expected<std::unique_ptr<ContentPublication>, EditStatus> PrepareContent(const PreparedEdit &Edit) override {
                trace::Scope Trace("OverrideComposition");
                if (!Source) return std::unique_ptr<ContentPublication>{};
                class Prepared final : public ContentPublication {
                public:
                    Prepared(std::shared_ptr<RegionSource> Owner, PreparedSourceOverrides Candidate)
                        : Owner(std::move(Owner)), Candidate(std::move(Candidate)) {}
                    bool IsCurrent() const noexcept override { return Owner->IsCurrent(Candidate); }
                    void Install() noexcept override { static_cast<void>(Owner->Install(std::move(Candidate))); }
                    std::shared_ptr<RegionSource> Owner;
                    PreparedSourceOverrides Candidate;
                };
                auto Candidate = Source->PrepareOverrides(Edit.GetPreview(), Edit.GetChanges());
                if (!Candidate) return std::unexpected(Candidate.error() == RegionSourceError::Budget
                    ? EditStatus::SourceOverridesExceeded : EditStatus::Unavailable);
                return std::unique_ptr<ContentPublication>(new Prepared(Source, std::move(*Candidate)));
            }
            std::optional<Revision> GetContentRevision() const override {
                return Source ? std::optional(Source->GetRevision()) : std::nullopt;
            }
            std::expected<std::unique_ptr<StagedPublication>, EditStatus> Stage(GridSpec Grid,
                std::span<const ChunkPublicationCandidate> Chunks) override {
                return StagePrepared(Grid, Chunks, {});
            }
            std::expected<std::shared_ptr<PublicationPreparation>, EditStatus> ReservePreparation(GridSpec Grid,
                std::span<const ChunkPublicationCandidate> Chunks) override {
                if (!Source) return std::shared_ptr<PublicationPreparation>{};
                auto Visual=Render.ReservePreparation(Grid,Chunks);
                if(!Visual) return std::unexpected(Visual.error());
                auto Physical=Physics.ReservePreparation(Grid,Chunks);
                if(!Physical) return std::unexpected(Physical.error());
                if(!*Visual && !*Physical) return std::shared_ptr<PublicationPreparation>{};
                auto Result=std::make_shared<RuntimePreparation>();
                Result->Visual=std::move(*Visual);Result->Physical=std::move(*Physical);
                return std::shared_ptr<PublicationPreparation>(std::move(Result));
            }
            std::expected<std::unique_ptr<StagedPublication>, EditStatus> StagePrepared(GridSpec Grid,
                std::span<const ChunkPublicationCandidate> Chunks,
                const std::shared_ptr<PublicationPreparation> &Preparation) override {
                const auto Prepared=Preparation?std::dynamic_pointer_cast<RuntimePreparation>(Preparation):nullptr;
                if(Preparation && !Prepared) return std::unexpected(EditStatus::Stale);
                const auto VisualPreparation=Prepared?Prepared->Visual:nullptr;
                const auto PhysicalPreparation=Prepared?Prepared->Physical:nullptr;
                auto Result = std::make_unique<CombinedInstall>(Physics);
                auto Visual = [&] {
                    trace::Scope Trace("MeshMaterialPreparation");
                    if (!VisualBudget) return Render.StagePrepared(Grid, Chunks,VisualPreparation);
                    auto Prepared = Render.StageVisualDensity(Grid, Chunks, {}, std::min(RenderStage::MaximumBytes,CombinedRenderLimit -
                        std::min(CombinedRenderLimit, Distant ? RenderCharge(Distant->Capture()) : 0)),
                        Distant && Distant->Capture() ? Distant->Capture()->Chunks.size()+Distant->Capture()->VisualTiles.size() : 0,VisualPreparation);
                    // Authoritative collision coverage has priority over optional
                    // distant visuals. Eviction changes no Field or source state.
                    if (!Prepared && (Prepared.error() == EditStatus::RenderBytesExceeded || Prepared.error() == EditStatus::RenderChunksExceeded) && Distant &&
                        ClearVisualStage(*Distant, Grid, 1)) {
                        if (CapacityRevision && *CapacityRevision != std::numeric_limits<std::uint64_t>::max()) ++*CapacityRevision;
                        Prepared = Render.StageVisualDensity(Grid, Chunks, {}, RenderStage::MaximumBytes,0,VisualPreparation);
                    }
                    return Prepared;
                }();
                if (!Visual) return std::unexpected(Visual.error());
                auto Physical = [&] { trace::Scope Trace("CollisionPreparation"); return Physics.StagePrepared(Grid, Chunks, PhysicalPreparation); }();
                if (!Physical) return std::unexpected(Physical.error());
                Result->Visual = std::move(*Visual);
                Result->Physical = std::move(*Physical);
                return Result;
            }
        private:
            RenderStage &Render;
            PhysicsStage &Physics;
            std::shared_ptr<RegionSource> Source;
            RenderStage *Distant{};
            bool VisualBudget{};
            std::uint64_t *CapacityRevision{};
            std::size_t CombinedRenderLimit{RenderStage::MaximumBytes};
        };
    }

    TerrainRuntime::TerrainRuntime(Field &World, ObjectId TerrainOwner, PhysicsWorld &Physics, bool AllowEdits,
        bool AllowReplicaReplacement, bool ExperimentalVisualDensity, std::shared_ptr<const TerrainMaterialPalette> Palette, bool MaterialBlending)
        : VisualOwner(TerrainOwner), Grid(World.GetGrid()), AllowEdits(AllowEdits), AllowReplicaReplacement(AllowReplicaReplacement),
          MaterialContract(Palette ? Palette->GetContract() : GetDefaultTerrainMaterialContract()),
          Physics(AllowReplicaReplacement ? std::make_unique<PhysicsStage>(Physics,
              PhysicsStageLimits{.MaxCohortChunks = 2 * MaximumReplicaContourChunks})
                                          : std::make_unique<PhysicsStage>(Physics,
              PhysicsStageLimits{.MaxCohortChunks = EditCoordinator::MaximumSourceCohortChunks})),
          Render(TerrainOwner, Palette, MaterialBlending ? TerrainMaterialRenderMode::BlendedPbr : Palette && Palette->HasTexturedBindings() ? TerrainMaterialRenderMode::PrimitivePbr : TerrainMaterialRenderMode::Tint),
          VisualPalette(Palette), MaterialBlending(MaterialBlending),
          Jobs(PreparationWorkers(),JobSystem::StartPolicy::OnFirstSubmission), Edits(std::in_place, World, Jobs,MaterialBlending) {
        SourceEdits.reserve(EditCoordinator::MaximumOutstanding);
        if (ExperimentalVisualDensity) Detail = std::make_unique<VisualDensityView>(Jobs, Render);
    }

    TerrainRuntime::~TerrainRuntime() {
        Detail.reset();Edits.reset();Jobs.Shutdown(true);
    }

    std::expected<std::unique_ptr<TerrainRuntime>, EditStatus>
    TerrainRuntime::Start(Field &World, ObjectId TerrainOwner, PhysicsWorld &Physics, bool AllowEdits,
        bool AllowReplicaReplacement, bool ExperimentalVisualDensity, std::shared_ptr<const TerrainMaterialPalette> Palette, bool MaterialBlending) {
        if (!LegacyStartupControls() || !TerrainOwner.IsValid() || !Physics.IsValid() || (AllowEdits && AllowReplicaReplacement))
            return std::unexpected(EditStatus::Unavailable);
        try {
            auto Candidate = std::unique_ptr<TerrainRuntime>(
                new TerrainRuntime(World, TerrainOwner, Physics, AllowEdits, AllowReplicaReplacement,
                    ExperimentalVisualDensity, std::move(Palette), MaterialBlending));
            RuntimePublisher Publisher(Candidate->Render, *Candidate->Physics);
            const auto Ready = Candidate->Edits->BuildInitialResidency(Publisher);
            if (!Ready) return std::unexpected(Ready.error());
            if (AllowReplicaReplacement) {
                Candidate->ReplicaSurfaces = Candidate->Edits->TakeResidentSurfaces();
                Candidate->Edits.reset();
            }
            return Candidate;
        } catch (const std::bad_alloc &) {
            return std::unexpected(EditStatus::LimitExceeded);
        }
    }

    std::expected<EditTicket, EditStatus> TerrainRuntime::Submit(EditRequest Request,
        std::optional<Revision> ExpectedRevision) {
        if (!AllowEdits || !Physics->IsHealthy()) return std::unexpected(EditStatus::Unavailable);
        if (LogicalSource) {
            if (ExpectedRevision && *ExpectedRevision != LogicalSource->GetRevision())
                return std::unexpected(EditStatus::Stale);
            const auto Bounds = GetTerrainEditBounds(Grid, Request);
            if (!Bounds) return std::unexpected(EditStatus::InvalidInput);
            if (SourceEdits.size() == EditCoordinator::MaximumOutstanding)
                return std::unexpected(EditStatus::OutstandingEditsExceeded);
            auto Ticket = Edits->SubmitLogical(std::move(Request), ExpectedRevision);
            if (Ticket) SourceEdits.emplace_back(*Ticket, *Bounds);
            return Ticket;
        }
        return Edits->Submit(std::move(Request), ExpectedRevision);
    }

    bool TerrainRuntime::Cancel(EditTicket Ticket) noexcept {
        return Edits && Edits->Cancel(Ticket);
    }
    bool TerrainRuntime::HasPendingEditDependency(ChunkKey Key)const noexcept{
        if(GetCurrentExecutionDomain()!=ExecutionDomain::Main||!IsValid(Key))return true;
        return Edits&&Edits->HasPendingDependency(Key);
    }

    std::expected<EditTicket, EditStatus> TerrainRuntime::SubmitMaterialization(EditRequest Request, bool RequireDisjoint) {
        if (!Edits || !AllowEdits || !Physics->IsHealthy()) return std::unexpected(EditStatus::Unavailable);
        return Edits->SubmitMaterialization(std::move(Request), RequireDisjoint);
    }

    std::expected<EditTicket, EditStatus> TerrainRuntime::SubmitSourceMaterialization(ChunkKey Key,
        std::vector<SampleWrite> Writes, bool RequireDisjoint) {
        if (!Edits || !AllowEdits || AllowReplicaReplacement || !LogicalSource || !Physics->IsHealthy())
            return std::unexpected(EditStatus::Unavailable);
        return Edits->SubmitSourceMaterialization(Key, std::move(Writes), RequireDisjoint);
    }

    void TerrainRuntime::BindLogicalSource(std::shared_ptr<RegionSource> Source){
        AssertAuthoritativeMutation("[Terrain:Source] Bind logical source");
        if(Source==LogicalSource)return;
        LogicalSource=std::move(Source);SourceVisualCoverage.clear();SourceFineInput.reset();SourceFineRender.reset();
        CombinedFine.reset();CombinedRender.reset();
    }
    void TerrainRuntime::SetSourceVisualCoverage(std::vector<ChunkKey> Keys){
        AssertAuthoritativeMutation("[Terrain:Source] Set verified visual coverage");
        if((!LogicalSource&&!Keys.empty())||Keys.size()>RenderStage::MaximumPhysicalChunks||!std::ranges::is_sorted(Keys)||
            std::adjacent_find(Keys.begin(),Keys.end())!=Keys.end()||std::ranges::any_of(Keys,[](auto K){return !IsValid(K);}))
            throw std::invalid_argument("[Terrain:Source] Invalid verified visual coverage");
        if(Keys==SourceVisualCoverage)return;
        SourceVisualCoverage=std::move(Keys);SourceFineInput.reset();SourceFineRender.reset();CombinedFine.reset();CombinedRender.reset();
    }
    std::shared_ptr<const RenderState> TerrainRuntime::CapturePhysicalRender()const noexcept{
        const auto Raw=Render.Capture();if(!LogicalSource)return Raw;
        if(Raw==SourceFineInput)return SourceFineRender;
        try{
            const auto Fine=GetFineTerrainRenderState(Raw);
            if(!Fine){SourceFineInput=Raw;SourceFineRender.reset();return {};}
            auto Visible=std::make_shared<RenderState>(*Fine);
            for(auto At=Visible->Chunks.begin();At!=Visible->Chunks.end();)if(!std::ranges::binary_search(SourceVisualCoverage,At->first)){
                Visible->Bytes-=At->second.Bytes;Visible->AdmissionBytes-=At->second.AdmissionBytes;At=Visible->Chunks.erase(At);
            }else ++At;
            auto Draws=std::make_shared<RenderTerrainDraws>();Draws->reserve(Visible->Chunks.size());
            for(const auto&[K,V]:Visible->Chunks)Draws->push_back(V.Draw);
            std::ranges::sort(*Draws,{},&RenderObjectCreate::Mesh);Visible->Draws=std::move(Draws);
            SourceFineInput=Raw;SourceFineRender=std::move(Visible);return SourceFineRender;
        }catch(const std::bad_alloc&){return {};}
    }
    std::vector<EditReceipt> TerrainRuntime::Poll() {
        const auto Before = Render.Capture();
        RuntimePublisher Publisher(Render, *Physics, LogicalSource, DistantRender.get(), VisualPolicy.has_value(), &VisualCapacityRevision,
            GetCombinedTerrainRenderLimit(VisualPolicy?&*VisualPolicy:nullptr));
        auto Receipts = Edits ? Edits->Poll(Publisher) : std::vector<EditReceipt>{};
        if (Render.Capture() != Before && VisualCapacityRevision != std::numeric_limits<std::uint64_t>::max()) ++VisualCapacityRevision;
        for (const auto &Receipt : Receipts)
            std::erase_if(SourceEdits, [&](const auto &Entry) { return Entry.first == Receipt.Ticket; });
        return Receipts;
    }
    std::vector<SampleBox> TerrainRuntime::GetSourceEditBounds() const {
        std::vector<SampleBox> Result;
        for (const auto &Entry : SourceEdits) Result.push_back(Entry.second);
        return Result;
    }

    std::shared_ptr<const RenderState> TerrainRuntime::CaptureRender() const noexcept {
        const auto Fine = CapturePhysicalRender();
        const auto Distant = DistantRender ? DistantRender->Capture() : nullptr;
        if (!Distant || (Distant->Chunks.empty()&&Distant->VisualTiles.empty())) return Fine;
        if (Fine == CombinedFine && Distant == CombinedDistant) return CombinedRender;
        try {
            auto Result = Fine ? std::make_shared<RenderState>(*Fine) : std::make_shared<RenderState>();
            for (const auto &[Key, Chunk] : Distant->Chunks) {
                if (Result->Chunks.contains(Key)) continue;
                Result->Chunks.emplace(Key, Chunk); Result->Bytes += Chunk.Bytes; Result->AdmissionBytes += Chunk.AdmissionBytes;
            }
            Result->VisualTiles=Distant->VisualTiles;
            for(const auto &[Key,Chunk]:Distant->VisualTiles){Result->Bytes+=Chunk.Bytes;Result->AdmissionBytes+=Chunk.AdmissionBytes;}
            if (Result->Chunks.size()+Result->VisualTiles.size() > MaximumRenderTerrainChunks ||
                Result->AdmissionBytes + Result->VisualVariantBytes > GetCombinedTerrainRenderLimit(VisualPolicy?&*VisualPolicy:nullptr)) return Fine;
            auto Draws = std::make_shared<RenderTerrainDraws>(); Draws->reserve(Result->Chunks.size());
            for (const auto &[Key, Chunk] : Result->Chunks) Draws->push_back(Chunk.Draw);
            for (const auto &[Key, Chunk] : Result->VisualTiles) Draws->push_back(Chunk.Draw);
            std::ranges::sort(*Draws, {}, &RenderObjectCreate::Mesh);
            Result->Draws = std::move(Draws);
            CombinedFine = Fine; CombinedDistant = Distant; CombinedRender = std::move(Result);
            return CombinedRender;
        } catch (const std::bad_alloc &) { return Fine; }
    }

    bool TerrainRuntime::CanConfigureMaterialBlending(bool Value) const noexcept {
        if (Value == MaterialBlending) return true;
        const auto Fine = Render.Capture();
        const auto Distant = DistantRender ? DistantRender->Capture() : nullptr;
        // Logical source identity and read-only durability/decode work do not
        // capture a renderer mode. Actual staging still happens on Main.
        return (!Edits || Edits->CanConfigureMaterialCapture(Value)) && !Physics->GetBodyCount() && !HasVisualPreparation() &&
            ReplicaSurfaces.empty() && (!Fine || Fine->Chunks.empty()) && (!Distant || (Distant->Chunks.empty()&&Distant->VisualTiles.empty()));
    }
    bool TerrainRuntime::ConfigureVisuals(const WorldVisualPolicy *Policy, std::uint64_t Revision) {
        if (Revision == VisualPolicyRevision) return true;
        if (Revision < VisualPolicyRevision || (Policy && !Policy->IsValid())) return false;
        const bool Blend = Policy && Policy->Enabled && Policy->MaterialBlending;
        if (!CanConfigureMaterialBlending(Blend)) return false;
        std::unique_ptr<VisualDensityView> NextDetail;
        std::unique_ptr<StagedPublication> Restore;
        if (Policy && Policy->Enabled && Policy->TerrainLod && !Detail)
            NextDetail = std::make_unique<VisualDensityView>(Jobs, Render);
        const auto Before = Render.Capture();
        if (Before && !Before->VisualVariants.empty()) {
            std::vector<RenderVisualChange> Changes;
            for (const auto &[Key, Pair] : Before->VisualVariants)
                Changes.push_back({Key, Pair.Fine.Resource.Mesh, RenderVisualAction::Evict});
            auto Prepared = Render.StageVisualDensity(Grid, {}, Changes);
            if (!Prepared) return false;
            Restore = std::move(*Prepared);
        }
        if (Blend != MaterialBlending) {
            // BlendedPbr is supplied by the coordinated material checkpoint.
            if (!Render.SetModeIfEmpty(Blend ? TerrainMaterialRenderMode::BlendedPbr :
                VisualPalette && VisualPalette->HasTexturedBindings() ? TerrainMaterialRenderMode::PrimitivePbr : TerrainMaterialRenderMode::Tint)) return false;
            MaterialBlending = Blend;
            if(Edits && !Edits->ConfigureMaterialCapture(Blend)) return false;
        }
        if (Restore && VisualPublication == std::numeric_limits<terrain::Revision>::max()) return false;
        if (Restore) Restore->Install(++VisualPublication);
        ClearDistantVisuals();
        if (Detail) Detail->Invalidate();
        else Detail = std::move(NextDetail);
        VisualPolicyRevision = Revision; VisualPolicy.reset();
        if (Policy && Policy->Enabled && Policy->IsValid()) {
            VisualPolicy = *Policy;
        }
        return true;
    }
    EditStatus TerrainRuntime::PublishDistantVisuals(std::span<const ChunkPublicationCandidate> Changes, std::size_t SourceGeometryBytes) {
        if (!VisualPolicy || !VisualPolicy->TerrainLod || !LogicalSource || AllowReplicaReplacement || !AllowEdits) return EditStatus::Unavailable;
        if (DistantPublication == std::numeric_limits<Revision>::max()) return EditStatus::Unavailable;
        if (!DistantRender) {
            DistantRender = std::make_unique<RenderStage>(VisualOwner, VisualPalette,
                MaterialBlending ? TerrainMaterialRenderMode::BlendedPbr : VisualPalette && VisualPalette->HasTexturedBindings() ? TerrainMaterialRenderMode::PrimitivePbr : TerrainMaterialRenderMode::Tint);
        }
        const auto OptionalBudget = VisualPolicy->GetTerrainResidentGeometryBudget();
        if (SourceGeometryBytes > OptionalBudget) return EditStatus::RenderBytesExceeded;
        const auto Ceiling = RenderStage::MaximumBytes;
        const auto FineCharge = RenderCharge(Render.Capture());
        const auto Fine = Render.Capture();
        const auto Variants = Fine ? Fine->VisualVariantBytes : 0;
        if (Variants > OptionalBudget - SourceGeometryBytes) return EditStatus::RenderBytesExceeded;
        const auto Limit = std::min(Ceiling - std::min(Ceiling, FineCharge), OptionalBudget - SourceGeometryBytes - Variants);
        auto Prepared = DistantRender->StageVisualDensity(Grid, Changes, {}, Limit, Fine ? Fine->Chunks.size() : 0);
        if (!Prepared) return Prepared.error();
        // Count cap is shared too, conservatively charging duplicate keys.
        const auto Old = DistantRender->Capture();
        std::size_t Count = Old ? Old->Chunks.size() : 0;
        for (const auto &Change : Changes) {
            if (Old && Old->Chunks.contains(Change.Key)) --Count;
            Count += Change.Visual != nullptr;
        }
        if (Count + (Fine ? Fine->Chunks.size() : 0) > MaximumRenderTerrainChunks) return EditStatus::RenderChunksExceeded;
        (*Prepared)->Install(++DistantPublication);
        if (!(*Prepared)->IsInstalled()) return EditStatus::Unavailable;
        if (std::ranges::any_of(Changes, [](const auto &Value) { return !Value.Visual; }) &&
            VisualCapacityRevision != std::numeric_limits<std::uint64_t>::max()) ++VisualCapacityRevision;
        return EditStatus::Committed;
    }
    EditStatus TerrainRuntime::PublishVisualTiles(std::span<const VisualTilePublicationCandidate> Changes,std::size_t SourceGeometryBytes,VisualPublicationTransfer Transfer) {
        if(!VisualPolicy||!VisualPolicy->HierarchicalTerrain||!VisualPolicy->TerrainLod||!LogicalSource||AllowReplicaReplacement||!AllowEdits)
            return EditStatus::Unavailable;
        if(DistantPublication==std::numeric_limits<Revision>::max())return EditStatus::Unavailable;
        if(!DistantRender)DistantRender=std::make_unique<RenderStage>(VisualOwner,VisualPalette,
            MaterialBlending?TerrainMaterialRenderMode::BlendedPbr:VisualPalette&&VisualPalette->HasTexturedBindings()?TerrainMaterialRenderMode::PrimitivePbr:TerrainMaterialRenderMode::Tint);
        const auto Budget=VisualPolicy->GetTerrainResidentGeometryBudget();
        if(SourceGeometryBytes>Budget)return EditStatus::RenderBytesExceeded;
        auto Preparation=std::numeric_limits<std::size_t>::max();
        const bool Packed=std::ranges::any_of(Changes,[](const auto&C){return bool(C.PackedVisual);});
        if(Packed){
            if(HasVisualPreparation())return EditStatus::PublicationDenied;
            Preparation=VisualPolicy->GetTerrainPreparedGeometryBudget();
        }
        if(Transfer.SourceBytes){
            // Source owns this synchronous transfer scope and restores it on
            // failure. The consumed duplicate vectors occupy the existing
            // optional preparation partition until conversion commits.
            const auto PreparedBudget=VisualPolicy->GetTerrainPreparedGeometryBudget();
            if(!Transfer.Consume)return EditStatus::InvalidInput;
            if(HasVisualPreparation())return EditStatus::PublicationDenied;
            if(Transfer.SourceBytes>Budget-SourceGeometryBytes||RenderCharge(DistantRender->Capture())>Budget-SourceGeometryBytes-Transfer.SourceBytes)
                return EditStatus::RenderBytesExceeded;
            if(Transfer.SourceBytes>PreparedBudget||Transfer.MetadataBytes>PreparedBudget-Transfer.SourceBytes)return EditStatus::CohortGeometryBytesExceeded;
            Preparation=PreparedBudget-Transfer.MetadataBytes;
            trace::Event("SourceHierarchyPublicationTransfer",0,Transfer.MetadataBytes,0,0,0,Transfer.SourceBytes);
        }
        const auto Fine=Render.Capture();const auto FineBytes=RenderCharge(Fine);
        const auto Ceiling=GetCombinedTerrainRenderLimit(&*VisualPolicy);
        const auto Limit=std::min(Ceiling-std::min(Ceiling,FineBytes),Budget-SourceGeometryBytes);
        const auto Count=PresentedPhysicalCount(*this,Fine);if(!Count)return Count.error();
        trace::Event("SourceHierarchyResidentLimits",0,SourceGeometryBytes,FineBytes,Budget-SourceGeometryBytes,Ceiling-std::min(Ceiling,FineBytes),Limit);
        auto Prepared=DistantRender->StageVisualTiles(Grid,Changes,Limit,*Count,Preparation,Transfer.SourceBytes?&Transfer:nullptr);
        if(!Prepared)return Prepared.error();
        (*Prepared)->Install(++DistantPublication);
        if(!(*Prepared)->IsInstalled())return EditStatus::Unavailable;
        CombinedRender.reset();CombinedFine.reset();CombinedDistant.reset();
        return EditStatus::Committed;
    }
    std::expected<std::shared_ptr<PublicationPreparation>,EditStatus> TerrainRuntime::ReserveVisualTilePreparation(
        std::span<const VisualTilePublicationCandidate> Changes,std::size_t SourceGeometryBytes) {
        if(!VisualPolicy||!VisualPolicy->HierarchicalTerrain||!VisualPolicy->TerrainLod||!LogicalSource||AllowReplicaReplacement||!AllowEdits||
            DistantPublication==std::numeric_limits<Revision>::max()||HasVisualPreparation())return std::unexpected(EditStatus::Unavailable);
        const auto Budget=VisualPolicy->GetTerrainResidentGeometryBudget();
        if(SourceGeometryBytes>Budget)return std::unexpected(EditStatus::RenderBytesExceeded);
        try{
            if(!DistantRender)DistantRender=std::make_unique<RenderStage>(VisualOwner,VisualPalette,
                MaterialBlending?TerrainMaterialRenderMode::BlendedPbr:VisualPalette&&VisualPalette->HasTexturedBindings()?TerrainMaterialRenderMode::PrimitivePbr:TerrainMaterialRenderMode::Tint);
            const auto Fine=Render.Capture();const auto FineBytes=RenderCharge(Fine);
            const auto Ceiling=GetCombinedTerrainRenderLimit(&*VisualPolicy);
            const auto Limit=std::min(Ceiling-std::min(Ceiling,FineBytes),Budget-SourceGeometryBytes);
            const auto Count=PresentedPhysicalCount(*this,Fine);if(!Count)return std::unexpected(Count.error());
            trace::Event("SourceHierarchyDetachedReservation",0,SourceGeometryBytes,FineBytes,Budget-SourceGeometryBytes,VisualPolicy->GetTerrainPreparedGeometryBudget(),Limit);
            const auto Old=DistantRender->Capture();
            trace::Event("SourceHierarchyDetachedCounts",0,Fine?Fine->Chunks.size():0,*Count,
                Old?Old->Chunks.size()+Old->VisualTiles.size():0,Changes.size(),MaximumRenderTerrainChunks);
            return DistantRender->ReserveVisualTiles(Grid,Changes,Limit,*Count,VisualPolicy->GetTerrainPreparedGeometryBudget());
        }catch(const std::bad_alloc&){return std::unexpected(EditStatus::LimitExceeded);}
    }
    EditStatus TerrainRuntime::PublishPreparedVisualTiles(std::span<const VisualTilePublicationCandidate> Changes,
        std::size_t SourceGeometryBytes,const std::shared_ptr<PublicationPreparation>&Preparation) {
        if(!VisualPolicy||!VisualPolicy->HierarchicalTerrain||!VisualPolicy->TerrainLod||!LogicalSource||AllowReplicaReplacement||!AllowEdits||
            !DistantRender||!Preparation||DistantPublication==std::numeric_limits<Revision>::max()||HasVisualPreparation())return EditStatus::Unavailable;
        const auto Budget=VisualPolicy->GetTerrainResidentGeometryBudget();
        if(SourceGeometryBytes>Budget)return EditStatus::RenderBytesExceeded;
        const auto Fine=Render.Capture();const auto FineBytes=RenderCharge(Fine);
        const auto Ceiling=GetCombinedTerrainRenderLimit(&*VisualPolicy);
        const auto Limit=std::min(Ceiling-std::min(Ceiling,FineBytes),Budget-SourceGeometryBytes);
        const auto Count=PresentedPhysicalCount(*this,Fine);if(!Count)return Count.error();
        auto Prepared=DistantRender->StagePreparedVisualTiles(Grid,Changes,Limit,*Count,
            VisualPolicy->GetTerrainPreparedGeometryBudget(),Preparation);
        if(!Prepared)return Prepared.error();
        (*Prepared)->Install(++DistantPublication);
        if(!(*Prepared)->IsInstalled())return EditStatus::Unavailable;
        CombinedRender.reset();CombinedFine.reset();CombinedDistant.reset();
        return EditStatus::Committed;
    }
    bool TerrainRuntime::HasVisualTile(VisualTileKey Key,const std::shared_ptr<const SurfaceMesh> &Source)const noexcept {
        const auto Current=DistantRender?DistantRender->Capture():nullptr;
        if(!Current)return false;const auto At=Current->VisualTiles.find(Key);
        return At!=Current->VisualTiles.end()&&At->second.Source.lock()==Source;
    }
    void TerrainRuntime::ClearDistantVisuals() {
        DistantRender.reset();
        if (VisualCapacityRevision != std::numeric_limits<std::uint64_t>::max()) ++VisualCapacityRevision;
        CombinedRender.reset(); CombinedFine.reset(); CombinedDistant.reset();
    }
    bool TerrainRuntime::HasVisualPreparation() const noexcept { return Detail && Detail->IsPreparing(); }
    bool TerrainRuntime::HasDistantVisual(ChunkKey Key, const std::shared_ptr<const SurfaceMesh> &Source) const noexcept {
        const auto Current = DistantRender ? DistantRender->Capture() : nullptr;
        if (!Current || !Source) return false;
        const auto At = Current->Chunks.find(Key);
        if (At == Current->Chunks.end()) return false;
        const auto Actual = At->second.Source.lock();
        return Actual == Source && !Actual.owner_before(Source) && !Source.owner_before(Actual);
    }

    void TerrainRuntime::UpdateVisualDensity(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height) {
        if (!Detail || VisualPublication == std::numeric_limits<Revision>::max()) return;
        if (VisualPolicyRevision && (!VisualPolicy || LogicalSource || !VisualPolicy->TerrainLod)) {
            // Drain canceled derived work before another optional owner can
            // consume this world's shared preparation partition.
            static_cast<void>(Detail->Advance(Grid, {}, {}, ++VisualPublication));
            return;
        }
        G_PROFILE("Terrain::VisualInterest");
        std::optional<VisualDensityCamera> View;
        std::array<VisualDensityInterest, VisualDensityView::MaximumCandidates> Interests;
        std::array<double, VisualDensityView::MaximumCandidates> Scores;
        std::size_t Count = 0;
        const auto Fov = static_cast<double>(Camera.VerticalFieldOfView) * std::numbers::pi_v<double> / 180.0;
        const auto Look = glm::dvec3(Camera.LookDirection);
        const auto InitialRight = glm::cross(Look, glm::dvec3(Camera.UpDirection));
        if (Height && Width && Fov > 0.0 && Fov < std::numbers::pi_v<double> &&
            glm::dot(InitialRight, InitialRight) > 0.0) {
            const auto Forward = glm::normalize(Look);
            const auto Right = glm::normalize(InitialRight);
            const auto Up = glm::cross(Right, Forward);
            const auto TanY = std::tan(Fov * 0.5);
            const auto TanX = TanY * Width / Height;
            const auto Position = glm::dvec3(Camera.Position);
            View.emplace(VisualDensityCamera{{Position.x, Position.y, Position.z},
                {Forward.x, Forward.y, Forward.z}, Height * 0.5 / TanY});

            const auto Span = ChunkSide * Grid.GetSpacing();
            const auto Radius = std::sqrt(3.0) * Span * 0.5;
            const auto &Surfaces = Edits ? Edits->GetResidentSurfaces() : ReplicaSurfaces;
            for (const auto &[Key, Fine] : Surfaces) {
                const glm::dvec3 Center((Key.X + 0.5) * Span, (Key.Y + 0.5) * Span, (Key.Z + 0.5) * Span);
                const auto Delta = Center - Position;
                const auto Depth = glm::dot(Delta, Forward);
                if (Depth - Radius <= Camera.NearPlane || Depth + Radius >= Camera.FarPlane ||
                    std::abs(glm::dot(Delta, Right)) > (Depth + Radius) * TanX + Radius ||
                    std::abs(glm::dot(Delta, Up)) > (Depth + Radius) * TanY + Radius) continue;
                const auto Pixels = GetVisualDensityPixelBound(Grid, Key, *View);
                if (VisualPolicy) {
                    if (!VisualPolicy->TerrainLod || glm::length(Delta) < VisualPolicy->LodExitDistance ||
                        glm::length(Delta) > VisualPolicy->MaximumDistance) continue;
                } else if (Pixels > VisualDensityView::PrefetchPixels) continue;
                std::size_t Index = Count;
                if (Count == Interests.size()) {
                    const auto Worst = std::ranges::max_element(Scores);
                    if (Pixels >= *Worst) continue;
                    Index = static_cast<std::size_t>(Worst - Scores.begin());
                } else {
                    ++Count;
                }
                Interests[Index] = {Key, Fine};
                Scores[Index] = Pixels;
            }
        }
        const auto DistantCharge = DistantRender ? RenderCharge(DistantRender->Capture()) : 0;
        const auto Ceiling=GetCombinedTerrainRenderLimit(VisualPolicy?&*VisualPolicy:nullptr);
        const auto Updated = Detail->Advance(Grid, View, std::span(Interests).first(Count), ++VisualPublication,
            VisualPolicy ? &*VisualPolicy : nullptr, VisualPolicy ? std::min(RenderStage::MaximumBytes,Ceiling -
                std::min(Ceiling, DistantCharge)) : VisualDensityView::RenderStageBudgetDefault);
        if (!Updated && !VisualAdmissionLogged) {
            LOG_WARN(App, "[Terrain:LOD] Visual detail update exceeded its admission limits");
            VisualAdmissionLogged = true;
        }
    }

    std::expected<void, EditStatus> TerrainRuntime::InstallReplica(
        GridSpec Grid, std::vector<ChunkPublicationCandidate> Prepared, Revision Publication) {
        if (!AllowReplicaReplacement || !Physics->IsHealthy()) return std::unexpected(EditStatus::Unavailable);
        if (Publication <= ReplicaPublication) return std::unexpected(EditStatus::Stale);
        if (Prepared.size() > MaximumReplicaContourChunks) return std::unexpected(EditStatus::LimitExceeded);
        try {
            std::map<ChunkKey, std::shared_ptr<const SurfaceMesh>> NextSurfaces;
            std::vector<ChunkPublicationCandidate> Changed;
            const auto Previous = Render.Capture();
            Changed.reserve(Prepared.size() + (Previous ? Previous->Chunks.size() : 0));
            for (auto &Chunk : Prepared) {
                if (!Chunk.Visual || !NextSurfaces.emplace(Chunk.Key, Chunk.Visual).second)
                    return std::unexpected(EditStatus::InvalidInput);
                const auto Old = ReplicaSurfaces.find(Chunk.Key);
                if (Old != ReplicaSurfaces.end() && Old->second->Spacing == Chunk.Visual->Spacing &&
                    Old->second->Indices == Chunk.Visual->Indices) {
                    if (Old->second->Vertices == Chunk.Visual->Vertices) {
                        NextSurfaces.find(Chunk.Key)->second = Old->second;
                        continue;
                    }
                    // Material and normal changes leave the collision shape in place.
                    Chunk.GeometryChanged = !std::ranges::equal(Old->second->Vertices, Chunk.Visual->Vertices,
                        [](const auto &Left, const auto &Right) {
                            return Left.Position == Right.Position && Left.EdgeAxis == Right.EdgeAxis &&
                                Left.EdgeStart == Right.EdgeStart;
                        });
                }
                Changed.push_back(std::move(Chunk));
            }
            if (Previous)
                for (const auto &[Key, Chunk] : Previous->Chunks) {
                    static_cast<void>(Chunk);
                    if (!NextSurfaces.contains(Key)) Changed.push_back({.Key = Key, .GeometryChanged = true});
                }
            if (!Changed.empty()) {
                std::ranges::sort(Changed, {}, &ChunkPublicationCandidate::Key);
                RuntimePublisher Publisher(Render, *Physics);
                auto Staged = Publisher.Stage(Grid, Changed);
                if (!Staged) return std::unexpected(Staged.error());
                (*Staged)->Install(Publication);
                if (!(*Staged)->IsInstalled()) return std::unexpected(EditStatus::Unavailable);
            }
            ReplicaSurfaces.swap(NextSurfaces);
            ReplicaPublication = Publication;
            return {};
        } catch (const std::bad_alloc &) {
            return std::unexpected(EditStatus::LimitExceeded);
        }
    }
}
