// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/RenderStage.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "terrain/TerrainBlendGeometry.hpp"
#include "terrain/VisualMeshCodec.hpp"
#include "terrain/VisualPayloadAccounting.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"

#include "gargantuan/Profiler.hpp"
#include "gargantuan/Log.hpp"

#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <mutex>
#include <string_view>

namespace gargantuan::terrain {
    namespace {
        constexpr auto MaximumRenderStateBytes = RenderStage::MaximumBytes;
        constexpr std::size_t MaximumVisualPreparations = 4;
        // Conservative old snapshot + selected converted headroom + captured
        // preparation allowance. Aggregate across all optional owners; this
        // is not permission to exceed any world's selected resource shares.
        constexpr std::size_t MaximumVisualPreparationReservation = 768 * 1024 * 1024;
        // Only immutable hierarchy conversion permits use this process-local
        // ledger. It is not a global renderer/GPU residency budget.
        struct VisualPreparationLedger {
            std::mutex Mutex;
            std::size_t Count{}, Bytes{};
        };
        std::shared_ptr<VisualPreparationLedger> GetVisualPreparationLedger() {
            static const auto Ledger = std::make_shared<VisualPreparationLedger>();
            return Ledger;
        }
        struct VisualPreparationLease {
            std::shared_ptr<VisualPreparationLedger> Ledger;
            std::size_t Bytes{};
            bool Held{};
            ~VisualPreparationLease() {
                if (!Held) return;
                std::scoped_lock Lock(Ledger->Mutex);
                --Ledger->Count; Ledger->Bytes -= Bytes;
            }
        };
        // AdmissionBytes includes RenderChunk values and immutable payloads, not
        // the retained snapshot's map keys/nodes, duplicate variant value or draw
        // closure. This allocation graph can outlive the stage's Current owner.
        std::size_t SnapshotMetadataBytes(const std::shared_ptr<const RenderState>&Value){
            if(!Value)return 0;
            constexpr auto NodeOverhead=4*sizeof(void*),ControlOverhead=2*sizeof(void*);
            std::size_t Bytes=sizeof(RenderState)+ControlOverhead;
            Bytes+=Value->Chunks.size()*(sizeof(decltype(Value->Chunks)::value_type)-sizeof(RenderChunk)+NodeOverhead);
            Bytes+=Value->VisualTiles.size()*(sizeof(decltype(Value->VisualTiles)::value_type)-sizeof(RenderChunk)+NodeOverhead);
            // The reduced RenderChunk is already in VisualVariantBytes; the
            // duplicate Fine wrapper in the pair is additional snapshot metadata.
            Bytes+=Value->VisualVariants.size()*(sizeof(decltype(Value->VisualVariants)::value_type)-sizeof(RenderChunk)+NodeOverhead);
            if(Value->Draws)Bytes+=sizeof(RenderTerrainDraws)+ControlOverhead+Value->Draws->capacity()*sizeof(RenderObjectCreate);
            return Bytes;
        }

        // Explicit operator-only instrumentation for measured admission changes.
        // It observes a rejected transaction and never changes admission or residency.
        void ReportAdmissionFootprint(const std::shared_ptr<RenderState> &Current,
            const ChunkPublicationCandidate &Rejected, std::size_t PreparedAdmission, std::size_t CohortChunks) {
            const auto *Enabled = std::getenv("GARGANTUAN_TERRAIN_FOOTPRINT");
            if (!Enabled || std::string_view(Enabled) != "1") return;
            std::size_t VertexCount = 0, VertexBytes = 0, IndexCount = 0, IndexBytes = 0, EligibleIndices = 0, Index16Count = 0;
            if (Current) for (const auto &[Key, Selected] : Current->Chunks) {
                const auto Variant = Current->VisualVariants.find(Key);
                const auto &Fine = Variant == Current->VisualVariants.end() ? Selected : Variant->second.Fine;
                const auto &Resource = Fine.Resource;
                VertexCount += Resource.Vertices->size();
                VertexBytes += Resource.Vertices->capacity() * sizeof(RenderVertex);
                IndexCount += Resource.GetIndexCount();
                IndexBytes += Resource.GetIndexCapacityBytes();
                if (Resource.Indices16) Index16Count += Resource.GetIndexCount();
                else if (std::ranges::all_of(*Resource.Indices, [](auto Index) { return Index <= 65535; }))
                    EligibleIndices += Resource.Indices->size();
            }
            const auto CandidateVertices = Rejected.Visual->Vertices.size();
            const auto CandidateIndices = Rejected.Visual->Indices.size();
            const auto BaseBytes = sizeof(RenderChunk) + CandidateVertices * sizeof(RenderVertex) +
                CandidateIndices * sizeof(std::uint32_t);
            LOG_WARN(App, "[Terrain:RenderFootprint] Limit=%zu RetainedChunks=%zu RetainedAdmission=%zu "
                "VertexCount=%zu VertexCapacityBytes=%zu IndexCount=%zu IndexCapacityBytes=%zu "
                "Eligible16IndexCount=%zu Index16PayloadSaving=%zu Index16Count=%zu PreparedAdmission=%zu "
                "CandidateKey=%lld,%lld,%lld CandidateVertices=%zu CandidateIndices=%zu CandidateBaseBytes=%zu CohortChunks=%zu",
                MaximumRenderStateBytes, Current ? Current->Chunks.size() : 0, Current ? Current->AdmissionBytes : 0,
                VertexCount, VertexBytes, IndexCount, IndexBytes, EligibleIndices,
                EligibleIndices * sizeof(std::uint16_t), Index16Count, PreparedAdmission,
                static_cast<long long>(Rejected.Key.X), static_cast<long long>(Rejected.Key.Y), static_cast<long long>(Rejected.Key.Z),
                CandidateVertices, CandidateIndices, BaseBytes, CohortChunks);
        }
        // Linear swatches. Field material identities remain independent.
        constexpr std::array<std::array<std::uint8_t, 4>, 6> Swatches{{
            {107, 99, 82, 255},
            {61, 94, 41, 255},
            {97, 94, 84, 255},
            {89, 59, 36, 255},
            {161, 135, 79, 255},
            {199, 209, 217, 255},
        }};
        constexpr std::array<std::uint8_t, 4> White{255, 255, 255, 255};
        std::atomic<std::uint64_t> NextSlot{1};

        std::optional<RenderMeshIdentity> AllocateIdentity(const RenderChunk *Previous) noexcept {
            constexpr auto MaxGeneration = std::numeric_limits<std::uint32_t>::max();
            if (Previous && Previous->Resource.Mesh.Generation < MaxGeneration) {
                const auto &Old = Previous->Resource.Mesh;
                return RenderMeshIdentity{Old.Slot, Old.Generation + 1, RenderMeshDomain::Terrain};
            }
            auto Slot = NextSlot.load(std::memory_order_relaxed);
            while (Slot != std::numeric_limits<std::uint64_t>::max()) {
                if (NextSlot.compare_exchange_weak(Slot, Slot + 1, std::memory_order_relaxed))
                    return RenderMeshIdentity{Slot, 1, RenderMeshDomain::Terrain};
            }
            return std::nullopt;
        }

        RenderMaterialState GetMaterial(Revision Revision) noexcept {
            RenderMaterialState Material;
            Material.Revision = Revision;
            Material.ShadingModel = RenderShadingModel::MetallicRoughness;
            Material.Roughness = 0.92f;
            return Material;
        }

        struct MaterialRanges {
            std::shared_ptr<const std::vector<std::uint32_t>> Indices;
            std::shared_ptr<const std::vector<RenderPrimitiveMaterialState>> Primitives;
            RenderMaterialState Material;
        };

        std::expected<MaterialRanges, EditStatus> MakeMaterialRanges(const SurfaceMesh &Surface,
            const TerrainMaterialPalette &Palette, std::span<const std::uint8_t> Slots, std::vector<RenderVertex> &Vertices,
            RenderMaterialState Default, std::size_t ExtraBytes) {
            constexpr auto BinCount = TerrainMaterialPalette::MaximumBindings + 1;
            constexpr auto UnmappedIndex = std::numeric_limits<std::uint32_t>::max();
            std::array<std::uint32_t, BinCount> Counts{};
            std::vector<std::uint8_t> TriangleBins(Surface.Indices.size() / 3);
            for (std::size_t Triangle = 0; Triangle < TriangleBins.size(); ++Triangle) {
                const auto First = Triangle * 3;
                const auto Slot = Slots[Surface.Indices[First]];
                const auto Bin = Slot == Slots[Surface.Indices[First + 1]] && Slot == Slots[Surface.Indices[First + 2]]
                    ? Slot : std::uint8_t{};
                TriangleBins[Triangle] = Bin;
                Counts[Bin] += 3;
            }
            std::size_t Selected = 0;
            for (std::size_t Bin = 1; Bin < BinCount; ++Bin) {
                if (!Counts[Bin]) continue;
                if (Selected < TerrainMaterialPalette::MaximumChunkMaterials) {
                    ++Selected;
                } else {
                    Counts[0] += Counts[Bin];
                    Counts[Bin] = 0;
                }
            }
            if (!Selected)
                return MaterialRanges{std::make_shared<const std::vector<std::uint32_t>>(Surface.Indices), {}, Default};
            if (Selected == 1 && Counts[0] == 0) {
                for (auto &Vertex : Vertices) Vertex.Tint = White;
                return MaterialRanges{std::make_shared<const std::vector<std::uint32_t>>(Surface.Indices), {},
                    Palette.GetMaterial(TriangleBins.front())};
            }

            constexpr std::uint8_t UsedByFallback = 1;
            constexpr std::uint8_t UsedByMapped = 2;
            std::vector<std::uint8_t> Uses(Vertices.size());
            for (std::size_t Triangle = 0; Triangle < TriangleBins.size(); ++Triangle) {
                if (Counts[TriangleBins[Triangle]] == 0) TriangleBins[Triangle] = 0;
                const auto Use = TriangleBins[Triangle] == 0 ? UsedByFallback : UsedByMapped;
                for (auto Corner = Triangle * 3; Corner < Triangle * 3 + 3; ++Corner)
                    Uses[Surface.Indices[Corner]] |= Use;
            }

            const auto Duplicates = static_cast<std::size_t>(std::ranges::count(Uses, UsedByFallback | UsedByMapped));
            const auto PrimitiveCount = Selected + (Counts[0] > 0);
            if (Duplicates * sizeof(RenderVertex) + PrimitiveCount * sizeof(RenderPrimitiveMaterialState) > ExtraBytes)
                return std::unexpected(EditStatus::RenderBytesExceeded);
            Vertices.reserve(Vertices.size() + Duplicates);
            auto Indices = std::make_shared<std::vector<std::uint32_t>>(Surface.Indices.size());
            auto Primitives = std::make_shared<std::vector<RenderPrimitiveMaterialState>>();
            Primitives->reserve(PrimitiveCount);
            std::array<std::uint32_t, BinCount> Offsets{};
            std::uint32_t First = 0;
            for (std::size_t Bin = 0; Bin < BinCount; ++Bin) {
                if (!Counts[Bin]) continue;
                const auto &Material = Bin == 0 ? Default : Palette.GetMaterial(static_cast<std::uint8_t>(Bin));
                Primitives->push_back({First, Counts[Bin], Material});
                Offsets[Bin] = First;
                First += Counts[Bin];
            }

            std::vector<std::uint32_t> MappedIndices(Surface.Vertices.size(), UnmappedIndex);
            for (std::size_t Triangle = 0; Triangle < TriangleBins.size(); ++Triangle) {
                const auto Bin = TriangleBins[Triangle];
                for (auto Corner = Triangle * 3; Corner < Triangle * 3 + 3; ++Corner) {
                    const auto Index = Surface.Indices[Corner];
                    auto OutputIndex = Index;
                    if (Bin != 0) {
                        auto &Mapped = MappedIndices[Index];
                        if (Mapped == UnmappedIndex) {
                            Mapped = Index;
                            if (Uses[Index] & UsedByFallback) {
                                Mapped = static_cast<std::uint32_t>(Vertices.size());
                                const auto Source = Vertices[Index];
                                Vertices.push_back(Source);
                            }
                            Vertices[Mapped].Tint = White;
                        }
                        OutputIndex = Mapped;
                    }
                    (*Indices)[Offsets[Bin]++] = OutputIndex;
                }
            }
            return MaterialRanges{std::move(Indices), std::move(Primitives), Default};
        }

        std::expected<RenderChunk, EditStatus> MakeChunk(ObjectId Owner, GridSpec Grid,
            const ChunkPublicationCandidate &Candidate, const RenderChunk *Previous,
            const TerrainMaterialPalette *Palette, TerrainMaterialRenderMode Mode, std::size_t BytesRemaining,
            const std::shared_ptr<const RenderTerrainBlendPalette> &BlendPalette = {}, std::optional<glm::vec3> VisualOrigin = {},
            const TerrainBlendGeometry *Prepared = nullptr) {
            const auto Mesh = AllocateIdentity(Previous);
            if (!Mesh) return std::unexpected(EditStatus::LimitExceeded);
            const auto &Surface = *Candidate.Visual;
            if(!IsTerrainMaterialFieldMode(Surface.MaterialMode)||
                (IsSurfaceMaterialField(Surface.MaterialMode)&&(Mode!=TerrainMaterialRenderMode::BlendedPbr||!BlendPalette)))
                return std::unexpected(EditStatus::InvalidInput);
            if (Surface.Indices.empty() || Surface.Indices.size() % 3 != 0 || Surface.Vertices.empty())
                return std::unexpected(EditStatus::InvalidInput);
            const bool SourceFits16 = std::ranges::all_of(Surface.Indices, [](auto Index) { return Index <= 65535; });
            const auto IndexBytes = Surface.Indices.size() * (SourceFits16 ? sizeof(std::uint16_t) : sizeof(std::uint32_t));
            if (Candidate.RenderBytesFloor > BytesRemaining || BytesRemaining < sizeof(RenderChunk) ||
                Surface.Vertices.size() > (BytesRemaining - sizeof(RenderChunk)) / sizeof(RenderVertex) ||
                IndexBytes > BytesRemaining - sizeof(RenderChunk) - Surface.Vertices.size() * sizeof(RenderVertex))
                return std::unexpected(EditStatus::RenderBytesExceeded);
            if (std::ranges::any_of(Surface.Indices, [&](std::uint32_t Index) {
                return Index >= Surface.Vertices.size();
            })) return std::unexpected(EditStatus::InvalidInput);

            if (Mode == TerrainMaterialRenderMode::BlendedPbr && BlendPalette) {
                const auto PaletteBytes = sizeof(RenderTerrainBlendPalette) + BlendPalette->Layers.capacity() * sizeof(RenderTerrainBlendLayer);
                if (BytesRemaining < sizeof(RenderChunk) + PaletteBytes) return std::unexpected(EditStatus::RenderBytesExceeded);
                auto Geometry = Prepared ? std::expected<TerrainBlendGeometry,EditStatus>(*Prepared) :
                    MakeTerrainBlendGeometry(Surface, BlendPalette, BytesRemaining - sizeof(RenderChunk) - PaletteBytes);
                if (!Geometry) return std::unexpected(Geometry.error());
                if(Geometry->Bytes>BytesRemaining-sizeof(RenderChunk)-PaletteBytes) return std::unexpected(EditStatus::RenderBytesExceeded);
                RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::infinity()), glm::vec3(-std::numeric_limits<float>::infinity())};
                for (const auto &Vertex : *Geometry->Vertices) {
                    Bounds.Minimum = glm::min(Bounds.Minimum, Vertex.Position);
                    Bounds.Maximum = glm::max(Bounds.Maximum, Vertex.Position);
                }
                const auto Step = ChunkSide * Grid.GetSpacing();
                const glm::vec3 Origin=VisualOrigin.value_or(glm::vec3{static_cast<float>(Candidate.Key.X * Step), static_cast<float>(Candidate.Key.Y * Step),
                    static_cast<float>(Candidate.Key.Z * Step)});
                RenderItem Item{.Object = Owner, .ModelMatrix = glm::translate(glm::mat4(1.f), Origin),
                    .InverseModelMatrix = glm::translate(glm::mat4(1.f), -Origin)};
                auto Fallback = GetMaterial(Mesh->Generation);
                Fallback.DoubleSided = std::ranges::any_of(BlendPalette->Layers, [](const auto &Layer) { return Layer.Material.DoubleSided; });
                const auto Bytes = sizeof(RenderChunk) + PaletteBytes + Geometry->Bytes;
                return RenderChunk{{*Mesh, Mesh->Generation, Mesh->Generation, Geometry->Vertices, Geometry->Indices, Bounds,
                    {}, {}, 0, {}, Geometry->Blend}, {Item, Mesh, Fallback, true}, Bytes,
                    std::max(Bytes, Candidate.RenderBytesFloor), Candidate.Visual};
            }

            auto Vertices = std::make_shared<std::vector<RenderVertex>>();
            Vertices->reserve(Surface.Vertices.size());
            const bool UsePbrRanges = Palette && Mode == TerrainMaterialRenderMode::PrimitivePbr;
            std::vector<std::uint8_t> Slots;
            if (UsePbrRanges) Slots.reserve(Surface.Vertices.size());
            RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::infinity()),
                glm::vec3(-std::numeric_limits<float>::infinity())};
            for (const auto &Vertex : Surface.Vertices) {
                const glm::vec3 Position{Vertex.Position.X, Vertex.Position.Y, Vertex.Position.Z};
                const glm::vec3 Normal{Vertex.Normal.X, Vertex.Normal.Y, Vertex.Normal.Z};
                const auto Swatch = Vertex.Material < Swatches.size() ? Vertex.Material : 0;
                const auto Slot = Palette ? Palette->Find(Vertex.Material) : std::uint8_t{};
                // A textured project palette opts in per entry. Its other
                // bindings keep the original quantized tint/default material,
                // including when they share a chunk with projected triangles.
                // The detached factor-only PBR probe remains supported.
                if (UsePbrRanges) Slots.push_back(Slot && (!Palette->HasTexturedBindings() ||
                    Palette->GetMaterial(Slot).WorldTextureScale > 0.f) ? Slot : std::uint8_t{});
                Vertices->push_back({.Position = Position, .Normal = Normal,
                    .Tint = Slot ? Palette->GetTint(Slot) : Swatches[Swatch]});
                Bounds.Minimum = glm::min(Bounds.Minimum, Position);
                Bounds.Maximum = glm::max(Bounds.Maximum, Position);
            }

            const auto Default = GetMaterial(Mesh->Generation);
            const auto ExtraBytes = BytesRemaining - sizeof(RenderChunk) -
                Surface.Vertices.size() * sizeof(RenderVertex) - IndexBytes;
            auto MaybeRanges = UsePbrRanges ? MakeMaterialRanges(Surface, *Palette, Slots, *Vertices, Default, ExtraBytes) :
                MaterialRanges{std::make_shared<const std::vector<std::uint32_t>>(Surface.Indices), {}, Default};
            if (!MaybeRanges) return std::unexpected(MaybeRanges.error());
            auto &Ranges = *MaybeRanges;
            // Choose after material-range duplication/rebasing. No index or vertex
            // is discarded, and larger meshes retain their original 32-bit payload.
            std::shared_ptr<const std::vector<std::uint16_t>> Indices16;
            if (std::ranges::all_of(*Ranges.Indices, [](auto Index) { return Index <= 65535; })) {
                auto Compact = std::make_shared<std::vector<std::uint16_t>>();
                Compact->reserve(Ranges.Indices->size());
                for (const auto Index : *Ranges.Indices) Compact->push_back(static_cast<std::uint16_t>(Index));
                Indices16 = std::move(Compact);
                Ranges.Indices.reset();
            }

            const auto Step = ChunkSide * Grid.GetSpacing();
            const glm::vec3 Origin=VisualOrigin.value_or(glm::vec3{
                static_cast<float>(Candidate.Key.X * Step), static_cast<float>(Candidate.Key.Y * Step),
                static_cast<float>(Candidate.Key.Z * Step)
            });
            RenderItem Item{.Object = Owner, .ModelMatrix = glm::translate(glm::mat4(1.f), Origin),
                .InverseModelMatrix = glm::translate(glm::mat4(1.f), -Origin)};
            const auto Bytes = sizeof(RenderChunk) + Vertices->capacity() * sizeof(RenderVertex) +
                (Indices16 ? Indices16->capacity() * sizeof(std::uint16_t) : Ranges.Indices->capacity() * sizeof(std::uint32_t)) +
                (Ranges.Primitives ? Ranges.Primitives->capacity() * sizeof(RenderPrimitiveMaterialState) : 0);
            if (Bytes > BytesRemaining) return std::unexpected(EditStatus::RenderBytesExceeded);
            return RenderChunk{
                {*Mesh, Mesh->Generation, Mesh->Generation, std::move(Vertices), std::move(Ranges.Indices), Bounds, {}, {}, 0, std::move(Indices16)},
                {Item, Mesh, Ranges.Material, true, std::move(Ranges.Primitives)}, Bytes,
                std::max(Bytes, Candidate.RenderBytesFloor), Candidate.Visual};
        }

        std::shared_ptr<const RenderTerrainDraws> MakeDraws(const std::map<ChunkKey, RenderChunk> &Chunks,
            const std::map<VisualTileKey,RenderChunk> *Tiles=nullptr) {
            auto Draws = std::make_shared<RenderTerrainDraws>();
            Draws->reserve(Chunks.size()+(Tiles?Tiles->size():0));
            for (const auto &[Key, Value] : Chunks) {
                static_cast<void>(Key);
                Draws->push_back(Value.Draw);
            }
            if(Tiles)for(const auto &[Key,Value]:*Tiles)Draws->push_back(Value.Draw);
            std::ranges::sort(*Draws, {}, &RenderObjectCreate::Mesh);
            return Draws;
        }
    }

    struct RenderStage::Impl {
        ObjectId Owner;
        std::shared_ptr<const TerrainMaterialPalette> Palette;
        TerrainMaterialRenderMode Mode{TerrainMaterialRenderMode::Tint};
        std::shared_ptr<const RenderTerrainBlendPalette> BlendPalette;
        std::shared_ptr<RenderState> Current;
        bool Alive{true};
        bool Pending{};
        bool UnboundPreview{};
        // Admission is Main-owned; the final worker reference may retire later.
        std::shared_ptr<std::atomic<std::size_t>> PreparedReservations;
        std::weak_ptr<VisualPreparation> ActiveVisualPreparation;
        std::shared_ptr<std::atomic<bool>> VisualLifetime;
        std::uint64_t ModeRevision{1};
    };

    class RenderStage::Preparation final : public PublicationPreparation {
    public:
        struct Entry {ChunkKey Key;std::shared_ptr<const SurfaceMesh> Surface;TerrainBlendGeometry Geometry;};
        std::shared_ptr<Impl> Owner;
        std::shared_ptr<const RenderTerrainBlendPalette> Palette;
        GridSpec Grid;
        std::vector<Entry> Entries;
        bool Reserved{};
        bool SynchronousFallback{};
        std::size_t MaximumBytes{};
        std::atomic<bool> Complete{};
        std::atomic<std::size_t> Bytes{};
        ~Preparation() override {if(Reserved) Owner->PreparedReservations->fetch_sub(1,std::memory_order_relaxed);}
        EditStatus Prepare(std::stop_token Stop) override {
            if(Stop.stop_requested()) return EditStatus::Canceled;
            if(Complete.load(std::memory_order_acquire)) return EditStatus::InvalidInput;
            trace::Scope Trace("DetachedRenderPreparation",0,0,0,0,0,Entries.size());
            const auto Fallback=[&] {
                for(auto &Entry:Entries) Entry.Geometry={};
                Bytes.store(0,std::memory_order_relaxed);SynchronousFallback=true;
                if(Stop.stop_requested()) return EditStatus::Canceled;
                trace::Event("DetachedRenderBudgetFallback",0,0,0,0,0,MaximumBytes);
                Complete.store(true,std::memory_order_release);return EditStatus::Committed;
            };
            if(!MaximumBytes) return Fallback();
            for(auto &Entry:Entries) {
                if(Stop.stop_requested()) return EditStatus::Canceled;
                const auto Remaining=MaximumBytes-Bytes.load(std::memory_order_relaxed);
                if(Entry.Surface->Indices.size()>Remaining/sizeof(std::uint32_t)) return Fallback();
                auto Value=MakeTerrainBlendGeometry(*Entry.Surface,Palette,Remaining);
                if(!Value) {
                    if(Value.error()==EditStatus::RenderBytesExceeded) return Fallback();
                    return Value.error();
                }
                Bytes.fetch_add(Value->Bytes,std::memory_order_relaxed);Entry.Geometry=std::move(*Value);
            }
            if(Stop.stop_requested()) return EditStatus::Canceled;
            Complete.store(true,std::memory_order_release);return EditStatus::Committed;
        }
        std::size_t GetPreparedRenderBytes() const noexcept override {return Bytes.load(std::memory_order_relaxed);}
    };

    class RenderStage::VisualPreparation final : public PublicationPreparation {
    public:
        std::weak_ptr<Impl> Owner;
        std::shared_ptr<std::atomic<bool>> Lifetime;
        std::shared_ptr<VisualPreparationLease> Lease;
        ObjectId Object;
        GridSpec Grid;
        TerrainMaterialRenderMode Mode{};
        std::shared_ptr<const TerrainMaterialPalette> Palette;
        std::shared_ptr<const RenderTerrainBlendPalette> BlendPalette;
        std::shared_ptr<const RenderState> Before;
        std::shared_ptr<RenderState> Output;
        std::vector<VisualTilePublicationCandidate> Inputs;
        std::size_t Limit{}, OtherChunks{}, PreparationBytes{}, OldBytes{}, OldMetadataBytes{}, InputBytes{}, MetadataBytes{}, IncrementalLimit{};
        std::uint64_t CapturedModeRevision{};
        std::chrono::steady_clock::time_point Deadline;
        std::atomic<unsigned> Phase{}; // reserved, running, complete, failed, admitted
        std::atomic<std::size_t> PreparedBytes{}, PeakBytes{};
        EditStatus Status{EditStatus::PreparationFailed};

        EditStatus Prepare(std::stop_token Stop) override {
            unsigned Expected{};
            if (!Phase.compare_exchange_strong(Expected, 1, std::memory_order_acq_rel)) return EditStatus::InvalidInput;
            trace::Scope Trace("DetachedVisualTileConversion", 0, 0, 0, 0, 0, Inputs.size());
            const auto Stopped = [&] {
                return Stop.stop_requested() || !Lifetime->load(std::memory_order_acquire) ||
                    std::chrono::steady_clock::now() >= Deadline;
            };
            const auto Fail = [&](EditStatus Error) {
                Output.reset(); Status = Error; Phase.store(3, std::memory_order_release); return Error;
            };
            const auto DenyEnvelope = [&](unsigned Reason, std::size_t RequiredIncremental) {
                // One bounded event per failed batch. Reasons2/4 expose a
                // strict lower bound; other reasons give the checked charge.
                trace::Event("DetachedVisualTileEnvelopeDenied",Reason,InputBytes,
                    PreparedBytes.load(std::memory_order_relaxed),MetadataBytes,RequiredIncremental,IncrementalLimit);
                return Fail(EditStatus::CohortGeometryBytesExceeded);
            };
            try {
                if (Stopped()) return Fail(EditStatus::Canceled);
                auto Next = Before ? std::make_shared<RenderState>(*Before) : std::make_shared<RenderState>();
                for (const auto &Tile : Inputs) {
                    const auto At = Next->VisualTiles.find(Tile.Key);
                    if (At != Next->VisualTiles.end()) { Next->Bytes -= At->second.Bytes; Next->AdmissionBytes -= At->second.AdmissionBytes; }
                }
                std::size_t Prepared{};
                for (const auto &Tile : Inputs) {
                    if (Stopped()) return Fail(EditStatus::Canceled);
                    const auto At = Next->VisualTiles.find(Tile.Key);
                    if (!Tile.Visual && !Tile.PackedVisual) {
                        if (At != Next->VisualTiles.end()) Next->VisualTiles.erase(At);
                        continue;
                    }
                    if (Next->AdmissionBytes > Limit) return Fail(EditStatus::RenderBytesExceeded);
                    const auto DecodeBytes = Tile.PackedVisual ? GetPackedVisualMeshDecodeWorkBytes(*Tile.PackedVisual) : 0;
                    const auto Fixed = MetadataBytes + InputBytes + Prepared;
                    if (Fixed > IncrementalLimit || DecodeBytes > IncrementalLimit - Fixed)
                        return DenyEnvelope(1,Fixed+DecodeBytes);
                    auto Surface = Tile.Visual;
                    if (Tile.PackedVisual) {
                        trace::Scope DecodeTrace("DetachedVisualTileDecode");
                        auto Decoded = UnpackVisualMesh(*Tile.PackedVisual, Stop);
                        if (!Decoded) return Fail(Stopped() ? EditStatus::Canceled :
                            Decoded.error() == SurfaceStatus::AllocationFailure ? EditStatus::LimitExceeded : EditStatus::InvalidInput);
                        Surface = std::move(*Decoded);
                    }
                    if (Surface->Spacing != Grid.GetSpacing() * Tile.Key.Stride()) return Fail(EditStatus::InvalidInput);
                    const auto V = Surface->Vertices.size(), I = Surface->Indices.size();
                    if (V > IncrementalLimit / (sizeof(RenderVertex) + 12) || I > IncrementalLimit / (3 * sizeof(std::uint32_t) + 1))
                        return DenyEnvelope(2,IncrementalLimit+1);
                    const auto Converter = Mode == TerrainMaterialRenderMode::Tint ? I * sizeof(std::uint32_t) :
                        V * (sizeof(RenderVertex) + 12) + I * (3 * sizeof(std::uint32_t) + 1) +
                        RenderTerrainBlend::MaximumRanges * (sizeof(std::vector<std::uint32_t>) + 4 + 4 * sizeof(void *)) + 4096;
                    const auto Used = Fixed + DecodeBytes;
                    if (Converter > IncrementalLimit - Used) return DenyEnvelope(3,Used+Converter);
                    const auto Remaining = std::min(Limit - Next->AdmissionBytes, IncrementalLimit - Used - Converter);
                    const ChunkPublicationCandidate Input{{}, Surface, {}, false};
                    auto Converted = MakeChunk(Object, Grid, Input, At == Next->VisualTiles.end() ? nullptr : &At->second,
                        Palette.get(), Mode, Remaining, BlendPalette, glm::vec3(Tile.Key.Minimum(Grid.GetSpacing())));
                    if (!Converted) {
                        if(Converted.error()==EditStatus::RenderBytesExceeded&&Remaining<Limit-Next->AdmissionBytes)
                            return DenyEnvelope(4,Used+Converter+Remaining+1);
                        return Fail(Converted.error());
                    }
                    if (Converted->Bytes > IncrementalLimit - Used - Converter) return DenyEnvelope(5,Used+Converter+Converted->Bytes);
                    Prepared += Converted->Bytes;
                    PreparedBytes.store(Prepared, std::memory_order_relaxed);
                    PeakBytes.store(std::max(PeakBytes.load(std::memory_order_relaxed),
                        OldBytes + OldMetadataBytes + MetadataBytes + InputBytes + Prepared + DecodeBytes + Converter), std::memory_order_relaxed);
                    if (Tile.PackedVisual) Converted->Source.reset();
                    Next->Bytes += Converted->Bytes; Next->AdmissionBytes += Converted->AdmissionBytes;
                    Next->VisualTiles.insert_or_assign(Tile.Key, std::move(*Converted));
                }
                if (Next->AdmissionBytes > Limit || Next->VisualVariantBytes > Limit - Next->AdmissionBytes)
                    return Fail(EditStatus::RenderBytesExceeded);
                if (OtherChunks > MaximumRenderTerrainChunks || Next->Chunks.size() + Next->VisualTiles.size() > MaximumRenderTerrainChunks - OtherChunks) {
                    trace::Event("DetachedVisualTileCountDenied",0,OtherChunks,Next->Chunks.size(),Next->VisualTiles.size(),Prepared,MaximumRenderTerrainChunks);
                    return Fail(EditStatus::RenderChunksExceeded);
                }
                Next->Draws = MakeDraws(Next->Chunks, &Next->VisualTiles);
                if (Stopped()) return Fail(EditStatus::Canceled);
                Output = std::move(Next); Status = EditStatus::Committed;
                trace::Event("DetachedVisualTilePeak", 0, InputBytes, OldBytes, MetadataBytes, Prepared,
                    PeakBytes.load(std::memory_order_relaxed));
                Phase.store(2, std::memory_order_release); return Status;
            } catch (const std::bad_alloc &) { return Fail(EditStatus::LimitExceeded); }
            catch (...) { return Fail(EditStatus::PreparationFailed); }
        }
        std::size_t GetPreparedRenderBytes() const noexcept override { return PreparedBytes.load(std::memory_order_relaxed); }
    };

    class RenderStage::Token final : public StagedPublication {
    public:
        Token(std::shared_ptr<Impl> Owner, std::shared_ptr<RenderState> Value,std::shared_ptr<VisualPreparationLease> Lease={})
            : Owner(std::move(Owner)), Value(std::move(Value)), Lease(std::move(Lease)) {}
        ~Token() override {
            if(Value){Value.reset();Owner->Pending=false;}
            // Uninstalled output releases before its permit. A successfully
            // installed output transferred to the stage's resident ownership.
            Lease.reset();
        }
        void Install(Revision) noexcept override {
            if (!Value || !Owner->Alive) return;
            Owner->Current = std::move(Value);
            Owner->Pending = false;
            Installed = true;
            Lease.reset();
        }
        [[nodiscard]] bool IsInstalled() const noexcept override { return Installed; }
    private:
        std::shared_ptr<Impl> Owner;
        std::shared_ptr<RenderState> Value;
        std::shared_ptr<VisualPreparationLease> Lease;
        bool Installed{};
    };

    RenderStage::RenderStage(ObjectId Owner) : RenderStage(Owner, {}) {}
    RenderStage::RenderStage(ObjectId Owner, std::shared_ptr<const TerrainMaterialPalette> Palette, TerrainMaterialRenderMode Mode)
        : State(std::make_shared<Impl>(Impl{Owner, std::move(Palette), Mode})) {
        if (State->Palette && Mode == TerrainMaterialRenderMode::BlendedPbr) State->BlendPalette = State->Palette->CaptureBlendPalette();
    }
    RenderStage::RenderStage() : State(std::make_shared<Impl>(Impl{.UnboundPreview = true})) {}
    RenderStage::~RenderStage() {
        if (State->VisualLifetime) State->VisualLifetime->store(false, std::memory_order_release);
        State->Alive = false;
        State->Current.reset();
    }

    std::shared_ptr<const RenderState> RenderStage::Capture() const noexcept { return State->Current; }
    bool RenderStage::SetModeIfEmpty(TerrainMaterialRenderMode Mode) {
        if (State->ModeRevision == std::numeric_limits<std::uint64_t>::max()) return false;
        if (State->Pending || (State->Current && (!State->Current->Chunks.empty() || !State->Current->VisualTiles.empty() || !State->Current->VisualVariants.empty()))) return false;
        // Initial Runtime configuration may select blending after constructing
        // an empty ordinary stage. Prepare its immutable owner before mutation.
        auto BlendPalette = State->Palette && Mode == TerrainMaterialRenderMode::BlendedPbr ?
            State->Palette->CaptureBlendPalette() : std::shared_ptr<const RenderTerrainBlendPalette>{};
        State->BlendPalette = std::move(BlendPalette);
        State->Mode = Mode;
        ++State->ModeRevision;
        return true;
    }

    std::expected<std::shared_ptr<PublicationPreparation>, EditStatus> RenderStage::ReserveVisualTiles(GridSpec Grid,
        std::span<const VisualTilePublicationCandidate> Tiles, std::size_t Limit, std::size_t OtherChunks,
        std::size_t MaximumPreparationBytes) {
        AssertAuthoritativeMutation("[Terrain:ReserveVisualTiles]");
        if (!State->Alive || State->Pending || !State->ActiveVisualPreparation.expired()) return std::unexpected(EditStatus::Unavailable);
        if (!State->Owner.IsValid() || !Grid.IsValid() || Tiles.size() > MaximumRenderTerrainChunks ||
            Limit > MaximumVisualTileBytes || OtherChunks > MaximumRenderTerrainChunks || MaximumPreparationBytes > MaximumVisualPreparationBytes)
            return std::unexpected(EditStatus::InvalidInput);
        try {
            std::optional<VisualTileKey> Previous;
            VisualPayloadAccounting Input;
            for (const auto &Tile : Tiles) {
                if (!Tile.Key.IsValid() || (Previous && Tile.Key <= *Previous) || (Tile.Visual && Tile.PackedVisual))
                    return std::unexpected(EditStatus::InvalidInput);
                Previous = Tile.Key;
                Input.Retain(Tile.Visual); Input.Retain(Tile.PackedVisual);
            }
            const auto OldBytes = State->Current ? State->Current->AdmissionBytes + State->Current->VisualVariantBytes : 0;
            const auto OldMetadataBytes=SnapshotMetadataBytes(State->Current);
            if (OldBytes > MaximumVisualTileBytes) return std::unexpected(EditStatus::RenderBytesExceeded);
            const auto Headroom = OldBytes < Limit ? Limit - OldBytes : 0;
            auto IncrementalLimit = MaximumPreparationBytes + Headroom;
            const auto Count = (State->Current ? State->Current->Chunks.size() + State->Current->VisualTiles.size() : 0) + Tiles.size();
            // Old immutable payload remains resident; copying its maps/draws is
            // additional metadata. Every input is retained through finalization.
            const auto Metadata = sizeof(VisualPreparation) + sizeof(VisualPreparationLease) + sizeof(RenderState) +
                sizeof(RenderTerrainDraws) + Tiles.size() * sizeof(VisualTilePublicationCandidate) +
                Count * (sizeof(RenderChunk) + sizeof(RenderObjectCreate) + sizeof(VisualTileKey) + 4 * sizeof(void *)) + 4096;
            const auto*Elastic=std::getenv("GARGANTUAN_TERRAIN_ELASTIC_PREPARATION");
            std::size_t Borrow{};
            if(Elastic&&std::string_view(Elastic)=="Enabled"&&MaximumPreparationBytes==MaximumVisualPreparationBytes&&
                Input.Bytes()>=64u*1024u*1024u){
                // A bounded request threshold, not a claim about final output
                // size. Borrow only for a large retained-input cohort in the
                // explicit maximum preparation profile. The full requested
                // permit must fit the existing process ledger below; occupied
                // capacity returns Unavailable, never an unaccounted partial
                // allowance or a deterministic local-capacity verdict. Input
                // being below half the local envelope does not prove that its
                // converted output plus decode/converter prefix will fit.
                const auto Base=OldBytes+OldMetadataBytes+IncrementalLimit;
                if(Base<MaximumVisualPreparationReservation){Borrow=std::min<std::size_t>(128u*1024u*1024u,MaximumVisualPreparationReservation-Base);
                    IncrementalLimit+=Borrow;}
            }
            if (Metadata > IncrementalLimit || Input.Bytes() > IncrementalLimit - Metadata) {
                trace::Event("DetachedVisualTileReservationLocalDenied",0,Input.Bytes(),OldBytes,Metadata,Headroom,IncrementalLimit);
                return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
            }
            auto Lease = std::make_shared<VisualPreparationLease>(); Lease->Ledger = GetVisualPreparationLedger();
            Lease->Bytes = OldBytes + OldMetadataBytes + IncrementalLimit;
            if(Lease->Bytes>MaximumVisualPreparationReservation) {
                trace::Event("DetachedVisualTileReservationIntrinsicDenied",0,Input.Bytes(),OldBytes,OldMetadataBytes,Lease->Bytes,MaximumVisualPreparationReservation);
                return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
            }
            {
                std::scoped_lock Lock(Lease->Ledger->Mutex);
                if (Lease->Ledger->Count >= MaximumVisualPreparations || Lease->Bytes >
                    MaximumVisualPreparationReservation - Lease->Ledger->Bytes) {
                    trace::Event("DetachedVisualTileReservationOccupied",0,Input.Bytes(),Lease->Ledger->Bytes,Lease->Ledger->Count,Lease->Bytes,MaximumVisualPreparationReservation);
                    return std::unexpected(EditStatus::Unavailable);
                }
                ++Lease->Ledger->Count; Lease->Ledger->Bytes += Lease->Bytes; Lease->Held = true;
            }
            if(Borrow)trace::Event("DetachedVisualTileElasticBorrow",Borrow,IncrementalLimit,OldBytes,Input.Bytes(),Metadata,Lease->Bytes);
            auto Result = std::make_shared<VisualPreparation>();
            Result->Lease = std::move(Lease); Result->Owner = State; Result->Object = State->Owner;
            if (!State->VisualLifetime) State->VisualLifetime = std::make_shared<std::atomic<bool>>(true);
            Result->Lifetime = State->VisualLifetime; Result->Grid = Grid; Result->Mode = State->Mode;
            Result->CapturedModeRevision = State->ModeRevision; Result->Palette = State->Palette; Result->BlendPalette = State->BlendPalette;
            Result->Before = State->Current; Result->Inputs.assign(Tiles.begin(), Tiles.end());
            Result->Limit = Limit; Result->OtherChunks = OtherChunks; Result->PreparationBytes = MaximumPreparationBytes;
            Result->OldBytes = OldBytes;Result->OldMetadataBytes=OldMetadataBytes; Result->InputBytes = Input.Bytes(); Result->MetadataBytes = Metadata;
            Result->IncrementalLimit = IncrementalLimit;
            Result->PeakBytes.store(OldBytes + OldMetadataBytes + Metadata + Input.Bytes(), std::memory_order_relaxed);
            Result->Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            State->ActiveVisualPreparation = Result;
            trace::Event("DetachedVisualTileReservation", 0, Result->InputBytes, OldBytes, Metadata, MaximumPreparationBytes, Result->Lease->Bytes);
            trace::Event("DetachedVisualTileOldSnapshotMetadata",0,OldMetadataBytes,OldBytes,0,0,Result->Lease->Bytes);
            return std::shared_ptr<PublicationPreparation>(std::move(Result));
        } catch (const std::bad_alloc &) { return std::unexpected(EditStatus::LimitExceeded); }
    }

    std::expected<std::unique_ptr<StagedPublication>, EditStatus> RenderStage::StagePreparedVisualTiles(GridSpec Grid,
        std::span<const VisualTilePublicationCandidate> Tiles, std::size_t Limit, std::size_t OtherChunks,
        std::size_t MaximumPreparationBytes, const std::shared_ptr<PublicationPreparation> &Value) {
        AssertAuthoritativeMutation("[Terrain:StagePreparedVisualTiles]");
        if (!State->Alive || State->Pending) return std::unexpected(EditStatus::Unavailable);
        const auto Prepared = std::dynamic_pointer_cast<VisualPreparation>(Value);
        if (!Prepared || Prepared->Phase.load(std::memory_order_acquire) != 2 || Prepared->Owner.lock() != State ||
            !Prepared->Lifetime->load(std::memory_order_acquire) || Prepared->Before != State->Current || Prepared->Grid != Grid ||
            Prepared->Mode != State->Mode || Prepared->CapturedModeRevision != State->ModeRevision || Prepared->Palette != State->Palette ||
            Prepared->BlendPalette != State->BlendPalette || Prepared->Limit != Limit || Prepared->OtherChunks != OtherChunks ||
            Prepared->PreparationBytes != MaximumPreparationBytes || Prepared->Inputs.size() != Tiles.size())
            return std::unexpected(EditStatus::Stale);
        for (std::size_t I = 0; I < Tiles.size(); ++I) {
            const auto &A = Prepared->Inputs[I], &B = Tiles[I];
            if (A.Key != B.Key || A.Visual != B.Visual || A.Visual.owner_before(B.Visual) || B.Visual.owner_before(A.Visual) ||
                A.PackedVisual != B.PackedVisual || A.PackedVisual.owner_before(B.PackedVisual) || B.PackedVisual.owner_before(A.PackedVisual))
                return std::unexpected(EditStatus::Stale);
        }
        if (!Prepared->Output) return std::unexpected(EditStatus::PreparationFailed);
        try {
            auto Token = std::make_unique<RenderStage::Token>(State, Prepared->Output,Prepared->Lease);
            State->Pending = true; Prepared->Output.reset(); Prepared->Phase.store(4, std::memory_order_release);
            return std::unique_ptr<StagedPublication>(std::move(Token));
        } catch (const std::bad_alloc &) { return std::unexpected(EditStatus::LimitExceeded); }
    }

    VisualPreparationInfo RenderStage::GetVisualPreparationInfo(const std::shared_ptr<PublicationPreparation> &Value) {
        AssertAuthoritativeMutation("[Terrain:VisualPreparationInfo]");
        const auto Prepared = std::dynamic_pointer_cast<VisualPreparation>(Value);
        if (!Prepared) return {};
        const auto Owner = Prepared->Owner.lock();
        return {.RetainedInputBytes = Prepared->InputBytes,
            .PreparedRenderBytes = Prepared->PreparedBytes.load(std::memory_order_relaxed),
            .ReservedPreparationBytes = Prepared->Lease->Bytes, .PeakPreparationBytes = Prepared->PeakBytes.load(std::memory_order_relaxed),
            .MetadataBytes = Prepared->MetadataBytes, .RetainedOldRenderBytes = Prepared->OldBytes,.OldSnapshotMetadataBytes=Prepared->OldMetadataBytes,
            .Complete = Prepared->Phase.load(std::memory_order_acquire) >= 2,
            .CapturedCurrent = Owner && Owner->Alive && Owner->Current == Prepared->Before};
    }

    std::expected<std::unique_ptr<StagedPublication>, EditStatus> RenderStage::Stage(GridSpec Grid,
        std::span<const ChunkPublicationCandidate> Chunks) {
        return StageVisualDensity(Grid, Chunks, {});
    }

    std::expected<std::shared_ptr<PublicationPreparation>,EditStatus> RenderStage::ReservePreparation(GridSpec Grid,
        std::span<const ChunkPublicationCandidate> Chunks) {
        if(!State->Alive || State->Pending) return std::unexpected(EditStatus::Unavailable);
        if(!Grid.IsValid() || Chunks.size()>MaximumPhysicalChunks) return std::unexpected(EditStatus::InvalidInput);
        if(State->Mode!=TerrainMaterialRenderMode::BlendedPbr || !State->BlendPalette) return std::shared_ptr<PublicationPreparation>{};
        if(Chunks.size()>EditCoordinator::MaximumSourceCohortChunks) return std::shared_ptr<PublicationPreparation>{};
        try {
            auto Result=std::make_shared<Preparation>();Result->Owner=State;Result->Palette=State->BlendPalette;Result->Grid=Grid;
            Result->MaximumBytes=EditCoordinator::MaximumCohortGeometryBytes;
            const auto Charge=[&](std::size_t Count,std::size_t Stride) {
                if(Count>Result->MaximumBytes/Stride) Result->MaximumBytes=0;
                else Result->MaximumBytes-=Count*Stride;
            };
            Charge(1,sizeof(Preparation));
            std::optional<ChunkKey> Previous;
            for(const auto &Chunk:Chunks) {
                if(!IsValid(Chunk.Key) || (Previous && Chunk.Key<=*Previous)) return std::unexpected(EditStatus::InvalidInput);
                Previous=Chunk.Key;
                if(Chunk.Visual) {
                    Charge(1,sizeof(Preparation::Entry));
                    Charge(1,sizeof(SurfaceMesh));
                    Charge(Chunk.Visual->Vertices.capacity(),sizeof(SurfaceVertex));
                    Charge(Chunk.Visual->Indices.capacity(),sizeof(std::uint32_t));
                    Charge(GetSurfaceMaterialFieldBytes(*Chunk.Visual),1);
                    // Conservative dense remap/group scratch allowance. It is
                    // reserved alongside retained output, not hidden by moving
                    // the existing conversion off Main.
                    Charge(Chunk.Visual->Vertices.size(),4*sizeof(std::uint32_t));
                    Charge(Chunk.Visual->Indices.size(),4*sizeof(std::uint32_t));
                    Charge(RenderTerrainBlend::MaximumRanges,128);
                    Result->Entries.push_back({Chunk.Key,Chunk.Visual,{}});
                }
                Charge(Chunk.Collision.Positions.capacity(),sizeof(SurfacePoint));
                Charge(Chunk.Collision.Indices.capacity(),sizeof(std::uint32_t));
                Charge(Chunk.Collision.TriangleMaterials.capacity(),sizeof(MaterialId));
                // Detached physics copies these public canonical inputs before
                // backend cooking. Its opaque allocations retain their own permit.
                Charge(Chunk.Collision.Positions.size(),sizeof(glm::vec3));
                Charge(Chunk.Collision.Indices.size(),sizeof(std::uint32_t));
            }
            if(Result->Entries.empty()) return std::shared_ptr<PublicationPreparation>{};
            if(!State->PreparedReservations) State->PreparedReservations=std::make_shared<std::atomic<std::size_t>>(0);
            // Match the existing outstanding-edit bound and charge converted
            // results only to that cohort's existing geometry slack. Insufficient
            // slack retains the old synchronous path instead of raising a budget
            // or introducing a new rejection of an otherwise valid cohort.
            if(State->PreparedReservations->fetch_add(1,std::memory_order_relaxed)>=EditCoordinator::MaximumOutstanding) {
                State->PreparedReservations->fetch_sub(1,std::memory_order_relaxed);
                return std::unexpected(EditStatus::LimitExceeded);
            }
            Result->Reserved=true;
            return std::shared_ptr<PublicationPreparation>(std::move(Result));
        }catch(const std::bad_alloc&){return std::unexpected(EditStatus::LimitExceeded);}
    }

    std::expected<std::unique_ptr<StagedPublication>,EditStatus> RenderStage::StagePrepared(GridSpec Grid,
        std::span<const ChunkPublicationCandidate> Chunks,const std::shared_ptr<PublicationPreparation> &Preparation) {
        return StageVisualDensity(Grid,Chunks,{},MaximumBytes+MaximumVisualVariantBytes,0,Preparation);
    }

    std::expected<std::unique_ptr<StagedPublication>, EditStatus> RenderStage::StageVisualDensity(GridSpec Grid,
        std::span<const ChunkPublicationCandidate> Chunks, std::span<const RenderVisualChange> Changes,
        std::size_t AggregateAdmissionLimit, std::size_t OtherChunkCount,const std::shared_ptr<PublicationPreparation> &Value) {
        G_PROFILE("Terrain::StageRender");
        if (State->Pending) return std::unexpected(EditStatus::Unavailable);
        if ((!State->Owner.IsValid() && !State->UnboundPreview) || !Grid.IsValid() ||
            Chunks.size() > MaximumPhysicalChunks || Changes.size() > 2 * MaximumVisualVariants)
            return std::unexpected(EditStatus::InvalidInput);
        try {
            const auto Prepared=Value ? std::dynamic_pointer_cast<Preparation>(Value) : nullptr;
            if(Value && (!Prepared || Prepared->Owner!=State || Prepared->Grid!=Grid ||
                !Prepared->Complete.load(std::memory_order_acquire) || Prepared->Palette!=State->BlendPalette || State->Mode!=TerrainMaterialRenderMode::BlendedPbr))
                return std::unexpected(EditStatus::Stale);
            if(Prepared) {
                std::size_t Index=0;
                for(const auto &Chunk:Chunks) if(Chunk.Visual) {
                    if(Index>=Prepared->Entries.size() || Prepared->Entries[Index].Key!=Chunk.Key ||
                        Prepared->Entries[Index].Surface!=Chunk.Visual || Prepared->Entries[Index].Surface.owner_before(Chunk.Visual) ||
                        Chunk.Visual.owner_before(Prepared->Entries[Index].Surface)) return std::unexpected(EditStatus::Stale);
                    ++Index;
                }
                if(Index!=Prepared->Entries.size()) return std::unexpected(EditStatus::Stale);
            }
            auto Candidate = State->Current ? std::make_shared<RenderState>(*State->Current) : std::make_shared<RenderState>();
            std::optional<ChunkKey> Previous;
            for (const auto &Chunk : Chunks) {
                if (!IsValid(Chunk.Key) || (Previous && Chunk.Key <= *Previous))
                    return std::unexpected(EditStatus::InvalidInput);
                Previous = Chunk.Key;
                const auto Found = Candidate->Chunks.find(Chunk.Key);
                if (Found != Candidate->Chunks.end()) {
                    Candidate->Bytes -= Found->second.Bytes;
                    Candidate->AdmissionBytes -= Found->second.AdmissionBytes;
                }
            }
            for (const auto &Chunk : Chunks) {
                const auto Found = Candidate->Chunks.find(Chunk.Key);
                const auto Variant = Candidate->VisualVariants.find(Chunk.Key);
                const auto *PriorFine = Variant != Candidate->VisualVariants.end() ? &Variant->second.Fine :
                    (Found != Candidate->Chunks.end() ? &Found->second : nullptr);
                if (!Chunk.Visual) {
                    if (Found != Candidate->Chunks.end()) Candidate->Chunks.erase(Found);
                } else {
                    const TerrainBlendGeometry *Ready=nullptr;
                    if(Prepared && !Prepared->SynchronousFallback) {
                        const auto At=std::ranges::find(Prepared->Entries,Chunk.Key,&Preparation::Entry::Key);
                        if(At==Prepared->Entries.end()) return std::unexpected(EditStatus::Stale);
                        Ready=&At->Geometry;
                    }
                    if (Candidate->AdmissionBytes > MaximumRenderStateBytes)
                        return std::unexpected(EditStatus::RenderBytesExceeded);
                    auto Next = MakeChunk(State->Owner, Grid, Chunk, PriorFine, State->Palette.get(), State->Mode,
                        MaximumRenderStateBytes - Candidate->AdmissionBytes, State->BlendPalette,{},Ready);
                    if (!Next) {
                        if (Next.error() == EditStatus::RenderBytesExceeded)
                            ReportAdmissionFootprint(State->Current, Chunk, Candidate->AdmissionBytes, Chunks.size());
                        return std::unexpected(Next.error());
                    }
                    Candidate->Bytes += Next->Bytes;
                    Candidate->AdmissionBytes += Next->AdmissionBytes;
                    Candidate->Chunks.insert_or_assign(Chunk.Key, std::move(*Next));
                }
                if (Variant != Candidate->VisualVariants.end()) {
                    Candidate->VisualVariantBytes -= Variant->second.Reduced.Bytes;
                    Candidate->VisualVariants.erase(Variant);
                }
            }
            if (Candidate->Chunks.size() > MaximumPhysicalChunks || OtherChunkCount > MaximumRenderTerrainChunks ||
                Candidate->Chunks.size()+Candidate->VisualTiles.size() > MaximumRenderTerrainChunks - OtherChunkCount)
                return std::unexpected(EditStatus::RenderChunksExceeded);

            bool DrawsChanged = !Chunks.empty();
            bool ResourcesChanged = false;
            std::size_t WarmCount = 0;
            std::size_t WarmBytes = 0;
            Previous.reset();
            for (const auto &Change : Changes) {
                if (!IsValid(Change.Key) || (Previous && Change.Key <= *Previous) ||
                    std::ranges::binary_search(Chunks, Change.Key, {}, &ChunkPublicationCandidate::Key))
                    return std::unexpected(EditStatus::InvalidInput);
                Previous = Change.Key;
                const auto At = Candidate->Chunks.find(Change.Key);
                if (At == Candidate->Chunks.end()) return std::unexpected(EditStatus::Stale);
                const auto Pair = Candidate->VisualVariants.find(Change.Key);
                const auto &Fine = Pair == Candidate->VisualVariants.end() ? At->second : Pair->second.Fine;
                if (Fine.Resource.Mesh != Change.ExpectedFine) return std::unexpected(EditStatus::Stale);
                const auto Bind = [&](const RenderChunk &Value) {
                    if (At->second.Resource.Mesh == Value.Resource.Mesh) return;
                    Candidate->Bytes = Candidate->Bytes - At->second.Bytes + Value.Bytes;
                    At->second = Value;
                    At->second.AdmissionBytes = Fine.AdmissionBytes;
                    DrawsChanged = true;
                };
                if (Change.Action == RenderVisualAction::Warm) {
                    if (++WarmCount > MaximumWarmVariants || Pair != Candidate->VisualVariants.end() ||
                        !Change.Fine || !Change.Reduced)
                        return std::unexpected(EditStatus::InvalidInput);
                    const auto Source = Fine.Source.lock();
                    if (Source != Change.Fine || Source.owner_before(Change.Fine) || Change.Fine.owner_before(Source))
                        return std::unexpected(EditStatus::Stale);
                    if (Change.Fine->Spacing != Grid.GetSpacing() || Change.Reduced->Spacing != Grid.GetSpacing() ||
                        Change.Reduced->Indices.size() >= Change.Fine->Indices.size())
                        return std::unexpected(EditStatus::InvalidInput);
                    if (Candidate->VisualVariants.size() >= MaximumVisualVariants || Fine.Bytes == 0)
                        continue;
                    const auto Remaining = std::min({MaximumVisualVariantBytes - Candidate->VisualVariantBytes,
                        MaximumWarmBytes - WarmBytes, Fine.Bytes - 1});
                    const ChunkPublicationCandidate Input{Change.Key, Change.Reduced, {}, false};
                    auto Reduced = MakeChunk(State->Owner, Grid, Input, nullptr, State->Palette.get(), State->Mode, Remaining, State->BlendPalette);
                    if (!Reduced) {
                        if (Reduced.error() == EditStatus::LimitExceeded || Reduced.error() == EditStatus::RenderBytesExceeded) continue;
                        return std::unexpected(Reduced.error());
                    }
                    WarmBytes += Reduced->Bytes;
                    Candidate->VisualVariantBytes += Reduced->Bytes;
                    Candidate->VisualVariants.emplace(Change.Key, RenderVisualVariant{Fine, std::move(*Reduced)});
                    ResourcesChanged = true;
                    continue;
                }
                if (Pair == Candidate->VisualVariants.end()) return std::unexpected(EditStatus::Stale);
                if (Change.Action == RenderVisualAction::Reduced) {
                    // Selection is tied to a pair from the previous publication.
                    const auto Source = Fine.Source.lock();
                    if (!Source || Source != Change.Fine || Source.owner_before(Change.Fine) || Change.Fine.owner_before(Source))
                        return std::unexpected(EditStatus::Stale);
                    Bind(Pair->second.Reduced);
                } else {
                    if (Change.Action != RenderVisualAction::Fine && Change.Action != RenderVisualAction::Evict)
                        return std::unexpected(EditStatus::InvalidInput);
                    Bind(Fine);
                    if (Change.Action == RenderVisualAction::Evict) {
                        Candidate->VisualVariantBytes -= Pair->second.Reduced.Bytes;
                        Candidate->VisualVariants.erase(Pair);
                        ResourcesChanged = true;
                    }
                }
            }
            if (Candidate->AdmissionBytes > MaximumRenderStateBytes || Candidate->AdmissionBytes > AggregateAdmissionLimit ||
                Candidate->VisualVariantBytes > AggregateAdmissionLimit - Candidate->AdmissionBytes)
                return std::unexpected(EditStatus::RenderBytesExceeded);
            if (DrawsChanged || !Candidate->Draws) Candidate->Draws = MakeDraws(Candidate->Chunks,&Candidate->VisualTiles);
            if (State->Current && !DrawsChanged && !ResourcesChanged)
                Candidate = State->Current;
            auto Installation = std::make_unique<Token>(State, std::move(Candidate));
            State->Pending = true;
            return Installation;
        } catch (const std::bad_alloc &) {
            return std::unexpected(EditStatus::LimitExceeded);
        }
    }

    std::expected<std::unique_ptr<StagedPublication>, EditStatus> RenderStage::StageVisualTiles(GridSpec Grid,
        std::span<const VisualTilePublicationCandidate> Tiles,std::size_t Limit,std::size_t OtherChunks,std::size_t MaximumPreparationBytes,const VisualPublicationTransfer* Transfer) {
        if(State->Pending||!State->Owner.IsValid()||!Grid.IsValid()||Tiles.size()>MaximumRenderTerrainChunks||
            Limit>MaximumVisualTileBytes||OtherChunks>MaximumRenderTerrainChunks)
            return std::unexpected(EditStatus::InvalidInput);
        try {
            const bool Packed=std::ranges::any_of(Tiles,[](const auto&T){return bool(T.PackedVisual);});
            const bool Bounded=MaximumPreparationBytes!=std::numeric_limits<std::size_t>::max();
            if(Bounded&&MaximumPreparationBytes>MaximumVisualPreparationBytes)return std::unexpected(EditStatus::InvalidInput);
            if(Packed&&!Bounded)return std::unexpected(EditStatus::InvalidInput);
            // New converted resources can occupy genuinely unused resident
            // space. Replaced old resources remain alive until atomic install;
            // their bytes cannot be credited as free preparation space.
            const auto OldBytes=State->Current?State->Current->AdmissionBytes+State->Current->VisualVariantBytes:0;
            const auto ResidentHeadroom=Packed&&OldBytes<Limit?Limit-OldBytes:0;
            if(Bounded&&ResidentHeadroom>MaximumVisualTileBytes)return std::unexpected(EditStatus::InvalidInput);
            const auto PreparationLimit=Bounded?MaximumPreparationBytes+ResidentHeadroom:MaximumPreparationBytes;
            std::size_t PreparedBytes{},ScratchBytes{},RemainingSource=Transfer?Transfer->SourceBytes:0,Peak{};
            if(Bounded){
                const auto Count=(State->Current?State->Current->Chunks.size()+State->Current->VisualTiles.size():0)+Tiles.size();
                // Copy-on-write map/draw metadata plus the maximum sequential
                // converter scratch. Persistent output buffers are charged
                // separately as they are constructed below.
                ScratchBytes=sizeof(RenderState)+sizeof(RenderTerrainDraws)+Count*(sizeof(RenderChunk)+sizeof(RenderObjectCreate)+sizeof(VisualTileKey)+4*sizeof(void*));
                if(ScratchBytes>PreparationLimit||RemainingSource>PreparationLimit-ScratchBytes)return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
            }
            auto Next=State->Current?std::make_shared<RenderState>(*State->Current):std::make_shared<RenderState>();
            std::optional<VisualTileKey> Previous;
            for(const auto &Tile:Tiles){
                if(!Tile.Key.IsValid()||(Previous&&Tile.Key<=*Previous))return std::unexpected(EditStatus::InvalidInput);
                if(Tile.Visual&&Tile.PackedVisual)return std::unexpected(EditStatus::InvalidInput);
                Previous=Tile.Key;
                const auto At=Next->VisualTiles.find(Tile.Key);
                if(At!=Next->VisualTiles.end()){Next->Bytes-=At->second.Bytes;Next->AdmissionBytes-=At->second.AdmissionBytes;}
            }
            std::size_t TileIndex{};
            for(const auto &Tile:Tiles){
                const auto Index=TileIndex++;
                const auto At=Next->VisualTiles.find(Tile.Key);
                if(!Tile.Visual&&!Tile.PackedVisual){if(At!=Next->VisualTiles.end())Next->VisualTiles.erase(At);continue;}
                if(Next->AdmissionBytes>Limit)return std::unexpected(EditStatus::RenderBytesExceeded);
                const auto DecodeBytes=Tile.PackedVisual?GetPackedVisualMeshDecodeWorkBytes(*Tile.PackedVisual):0;
                if(Bounded&&(ScratchBytes+PreparedBytes>PreparationLimit||RemainingSource>PreparationLimit-ScratchBytes-PreparedBytes||
                    DecodeBytes>PreparationLimit-ScratchBytes-PreparedBytes-RemainingSource))return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
                auto Surface=Tile.Visual;
                if(Tile.PackedVisual){
                    trace::Scope DecodeTrace("SourceHierarchyPublicationDecode");
                    auto Decoded=UnpackVisualMesh(*Tile.PackedVisual);
                    if(!Decoded)return std::unexpected(Decoded.error()==SurfaceStatus::AllocationFailure?EditStatus::LimitExceeded:EditStatus::InvalidInput);
                    Surface=std::move(*Decoded);
                }
                if(Surface->Spacing!=Grid.GetSpacing()*Tile.Key.Stride())return std::unexpected(EditStatus::InvalidInput);
                ChunkPublicationCandidate Input{{},Surface,{},false};
                std::size_t Converter{};
                if(Bounded){
                    const auto V=Surface->Vertices.size(),I=Surface->Indices.size();
                    if(V>PreparationLimit/(sizeof(RenderVertex)+12)||I>PreparationLimit/(3*sizeof(std::uint32_t)+1))return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
                    Converter=State->Mode==TerrainMaterialRenderMode::Tint?I*sizeof(std::uint32_t):
                        V*(sizeof(RenderVertex)+12)+I*(3*sizeof(std::uint32_t)+1)+RenderTerrainBlend::MaximumRanges*(sizeof(std::vector<std::uint32_t>)+4+4*sizeof(void*))+4096;
                    const auto Used=ScratchBytes+PreparedBytes+DecodeBytes;
                    if(Used>PreparationLimit||RemainingSource>PreparationLimit-Used||Converter>PreparationLimit-Used-RemainingSource){
                        trace::Event("SourceHierarchyPreparationPrefixDenied",0,RemainingSource,PreparedBytes,ScratchBytes,Converter,PreparationLimit);
                        return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
                    }
                }
                const auto Remaining=Bounded?std::min(Limit-Next->AdmissionBytes,PreparationLimit-ScratchBytes-PreparedBytes-RemainingSource-Converter-DecodeBytes):Limit-Next->AdmissionBytes;
                auto Prepared=MakeChunk(State->Owner,Grid,Input,At==Next->VisualTiles.end()?nullptr:&At->second,
                    State->Palette.get(),State->Mode,Remaining,State->BlendPalette,glm::vec3(Tile.Key.Minimum(Grid.GetSpacing())));
                if(!Prepared){
                    if(Prepared.error()==EditStatus::RenderBytesExceeded)
                        trace::Event("SourceHierarchyConvertedResidentDenied",0,Limit,Next->AdmissionBytes,Remaining,Index,
                            sizeof(RenderChunk)+Surface->Vertices.size()*sizeof(RenderVertex)+Surface->Indices.size()*sizeof(std::uint16_t));
                    if(Bounded&&Prepared.error()==EditStatus::RenderBytesExceeded&&Remaining<Limit-Next->AdmissionBytes)return std::unexpected(EditStatus::CohortGeometryBytesExceeded);
                    return std::unexpected(Prepared.error());
                }
                if(Bounded){if(Prepared->Bytes>PreparationLimit-ScratchBytes-PreparedBytes-RemainingSource-Converter-DecodeBytes)return std::unexpected(EditStatus::CohortGeometryBytesExceeded);PreparedBytes+=Prepared->Bytes;Peak=std::max(Peak,ScratchBytes+PreparedBytes+RemainingSource+Converter+DecodeBytes);}
                if(Tile.PackedVisual)Prepared->Source.reset();
                Next->Bytes+=Prepared->Bytes;Next->AdmissionBytes+=Prepared->AdmissionBytes;
                Next->VisualTiles.insert_or_assign(Tile.Key,std::move(*Prepared));
                Input.Visual.reset();
                Surface.reset();
                if(Transfer&&Transfer->Consume){const auto Released=Transfer->Consume(Index);if(Released>RemainingSource)return std::unexpected(EditStatus::InvalidInput);RemainingSource-=Released;}
            }
            if(Next->AdmissionBytes>Limit||Next->VisualVariantBytes>Limit-Next->AdmissionBytes)return std::unexpected(EditStatus::RenderBytesExceeded);
            if(OtherChunks>MaximumRenderTerrainChunks||Next->Chunks.size()+Next->VisualTiles.size()>MaximumRenderTerrainChunks-OtherChunks)
                return std::unexpected(EditStatus::RenderChunksExceeded);
            Next->Draws=MakeDraws(Next->Chunks,&Next->VisualTiles);
            if(Transfer&&Transfer->Consume&&RemainingSource)return std::unexpected(EditStatus::InvalidInput);
            if(Bounded)trace::Event("SourceHierarchyConvertedPreparation",0,ScratchBytes,0,0,0,Peak);
            auto Prepared=std::make_unique<Token>(State,std::move(Next));State->Pending=true;return Prepared;
        }catch(const std::bad_alloc&){return std::unexpected(EditStatus::LimitExceeded);}
    }

    std::expected<TerrainRenderPreview, EditStatus> TerrainRenderPreview::Prepare(const Field &Storage,
        std::shared_ptr<const TerrainMaterialPalette> Palette, bool CaptureMaterials) {
        TerrainRenderPreview Preview;
        if (Storage.GetStats().MaterializedPages == 0) return Preview;
        try {
            JobSystem Jobs(2, JobSystem::StartPolicy::OnFirstSubmission);
            RenderStage Stage;
            // The explicit capture intent selects both the existing blended
            // conversion and its halo material samples before any cohorts.
            Stage.State->Palette = std::move(Palette);
            Stage.State->Mode = CaptureMaterials ? TerrainMaterialRenderMode::BlendedPbr :
                Stage.State->Palette && Stage.State->Palette->HasTexturedBindings()
                    ? TerrainMaterialRenderMode::PrimitivePbr : TerrainMaterialRenderMode::Tint;
            if (CaptureMaterials && Stage.State->Palette) Stage.State->BlendPalette = Stage.State->Palette->CaptureBlendPalette();
            if (auto Ready = PrepareTerrainPreviewCohorts(Storage, Jobs, Stage, CaptureMaterials); !Ready)
                return std::unexpected(Ready.error());
            Preview.State = std::move(Stage.State->Current);
            if (Preview.State && Preview.State->Draws) {
                Preview.Draws = std::make_shared<RenderTerrainDraws>(*Preview.State->Draws);
                Preview.State->Draws = Preview.Draws;
            }
            return Preview;
        } catch (const std::bad_alloc &) {
            return std::unexpected(EditStatus::LimitExceeded);
        } catch (...) {
            return std::unexpected(EditStatus::PreparationFailed);
        }
    }

    std::shared_ptr<const RenderState> TerrainRenderPreview::Bind(ObjectId Owner) && noexcept {
        if (!State || !Draws || !Owner.IsValid()) return nullptr;
        for (auto &[Key, Chunk] : State->Chunks) {
            static_cast<void>(Key);
            Chunk.Draw.Item.Object = Owner;
        }
        for (auto &Draw : *Draws) Draw.Item.Object = Owner;
        Draws.reset();
        return std::move(State);
    }

    std::shared_ptr<const RenderState> GetFineTerrainRenderState(const std::shared_ptr<const RenderState> &State) {
        if (!State || State->VisualVariants.empty()) return State;
        auto Fine = std::make_shared<RenderState>(*State);
        bool DrawsChanged = false;
        for (const auto &[Key, Variant] : State->VisualVariants) {
            auto &Selected = Fine->Chunks.at(Key);
            if (Selected.Resource.Mesh == Variant.Fine.Resource.Mesh) continue;
            Fine->Bytes = Fine->Bytes - Selected.Bytes + Variant.Fine.Bytes;
            Selected = Variant.Fine;
            DrawsChanged = true;
        }
        Fine->VisualVariants.clear();
        Fine->VisualVariantBytes = 0;
        if (DrawsChanged) Fine->Draws = MakeDraws(Fine->Chunks,&Fine->VisualTiles);
        return Fine;
    }

    void AppendTerrainRenderState(RenderPublication &Publication, const std::shared_ptr<const RenderState> &Before,
        const std::shared_ptr<const RenderState> &After) {
        if (!Publication.FullResync && Before == After) return;
        const auto VisitResources = [](const RenderState &State, auto Visit) {
            for (const auto &[Key, Value] : State.Chunks) {
                const auto Pair = State.VisualVariants.find(Key);
                if (Pair == State.VisualVariants.end()) {
                    Visit(Key, Value.Resource);
                } else {
                    Visit(Key, Pair->second.Fine.Resource);
                    Visit(Key, Pair->second.Reduced.Resource);
                }
            }
        };
        const auto Contains = [](const RenderState &State, ChunkKey Key, RenderMeshIdentity Mesh) {
            const auto Pair = State.VisualVariants.find(Key);
            if (Pair != State.VisualVariants.end())
                return Pair->second.Fine.Resource.Mesh == Mesh || Pair->second.Reduced.Resource.Mesh == Mesh;
            const auto Chunk = State.Chunks.find(Key);
            return Chunk != State.Chunks.end() && Chunk->second.Resource.Mesh == Mesh;
        };
        if (After) {
            for(const auto &[Key,Value]:After->VisualTiles){
                const auto At=Before?Before->VisualTiles.find(Key):After->VisualTiles.end();
                if(Publication.FullResync||!Before||At==Before->VisualTiles.end()||At->second.Resource.Mesh!=Value.Resource.Mesh)
                    Publication.MeshCreates.push_back(Value.Resource);
            }
            VisitResources(*After, [&](ChunkKey Key, const RenderMeshCreate &Resource) {
                if (Publication.FullResync || !Before || !Contains(*Before, Key, Resource.Mesh))
                    Publication.MeshCreates.push_back(Resource);
            });
            if (Publication.FullResync || !Before || Before->Draws != After->Draws)
                Publication.TerrainDraws = After->Draws;
        } else if (!Publication.FullResync && Before) {
            static const auto Empty = std::make_shared<const RenderTerrainDraws>();
            Publication.TerrainDraws = Empty;
        }
        if (!Publication.FullResync && Before) {
            for(const auto &[Key,Value]:Before->VisualTiles){
                const auto At=After?After->VisualTiles.find(Key):Before->VisualTiles.end();
                if(!After||At==After->VisualTiles.end()||At->second.Resource.Mesh!=Value.Resource.Mesh)
                    Publication.MeshRemoves.push_back({Value.Resource.Mesh});
            }
            VisitResources(*Before, [&](ChunkKey Key, const RenderMeshCreate &Resource) {
                if (!After || !Contains(*After, Key, Resource.Mesh))
                    Publication.MeshRemoves.push_back({Resource.Mesh});
            });
        }
    }
}
