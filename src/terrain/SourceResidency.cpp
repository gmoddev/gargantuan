// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/SourceResidency.hpp"
#include "terrain/SourceVisualResidency.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include "terrain/PhysicsStage.hpp"
#include "terrain/TerrainMutation.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>

namespace gargantuan::terrain {
    namespace {
        using Clock = std::chrono::steady_clock;
        constexpr auto RequestLifetime = std::chrono::seconds(30);
        constexpr std::size_t SamplesPerLeaf = ChunkSide * ChunkSide * ChunkSide;
        // Reserve decoder writes, immutable encoded/packed input, and dense
        // output for each executing job, not just completed dense results.
        constexpr auto WorkerReservation = MaximumChunkArtifactBytes +
            SamplesPerLeaf * (sizeof(SampleWrite) + sizeof(Sample) + 6);
        SampleBox OwnedBox(ChunkKey Key) {
            return {{std::max(Key.X * ChunkSide, -MaximumSampleCoordinate),
                std::max(Key.Y * ChunkSide, -MaximumSampleCoordinate), std::max(Key.Z * ChunkSide, -MaximumSampleCoordinate)},
                {std::min((Key.X + 1) * ChunkSide, MaximumSampleCoordinate + 1),
                std::min((Key.Y + 1) * ChunkSide, MaximumSampleCoordinate + 1),
                std::min((Key.Z + 1) * ChunkSide, MaximumSampleCoordinate + 1)}};
        }
        std::size_t Index(ChunkKey Key, SamplePoint Point) {
            return static_cast<std::size_t>((Point.X - Key.X * 32) + 32 * ((Point.Y - Key.Y * 32) + 32 * (Point.Z - Key.Z * 32)));
        }
        std::size_t SampleCount(SampleBox Box) {
            return static_cast<std::size_t>((Box.MaxExclusive.X - Box.Min.X) *
                (Box.MaxExclusive.Y - Box.Min.Y) * (Box.MaxExclusive.Z - Box.Min.Z));
        }
        std::expected<std::vector<ChunkKey>, FieldError> RequiredKeys(SampleBox Box) {
            // GetRegionChunks' Halo argument is measured in samples, not pages.
            // Materialize the complete source leaves touched by demand, plus
            // their contour/normal dependencies across each native leaf edge.
            const auto Low = GetChunkKey(Box.Min);
            const auto High = GetChunkKey({Box.MaxExclusive.X - 1, Box.MaxExclusive.Y - 1, Box.MaxExclusive.Z - 1});
            const SampleBox Expanded{{std::max(Low.X * ChunkSide - 2, -MaximumSampleCoordinate),
                std::max(Low.Y * ChunkSide - 2, -MaximumSampleCoordinate),
                std::max(Low.Z * ChunkSide - 2, -MaximumSampleCoordinate)},
                {std::min((High.X + 1) * ChunkSide + 2, MaximumSampleCoordinate + 1),
                std::min((High.Y + 1) * ChunkSide + 2, MaximumSampleCoordinate + 1),
                std::min((High.Z + 1) * ChunkSide + 2, MaximumSampleCoordinate + 1)}};
            return GetRegionChunks(Expanded);
        }
    }
    struct SourceResidency::Result {
        std::shared_ptr<const std::vector<Sample>> Dense;
        bool Ready{};
    };
    struct SourceResidency::Work {
        ChunkKey Key;
        std::uint64_t Generation{};
        std::stop_source Stop;
        std::atomic_bool Finished{};
        Result Output;
    };
    struct SourceResidency::Record {
        ChunkKey Key;
        std::uint64_t Generation{};
        SourceRegionState State{SourceRegionState::Requested};
        bool Required{};
        double Score{};
        unsigned PacketIndex{};
        bool UsePackets{};
        SpatialResidencyAudience Issuer;
        Clock::time_point Deadline;
        std::shared_ptr<const std::vector<Sample>> Dense;
    };
    struct SourceResidency::Packet {
        ChunkKey Key;
        std::uint64_t Generation{};
        EditTicket Ticket{};
        bool Clearing{};
        bool WholeLeaf{};
    };

    SourceResidency::SourceResidency(std::shared_ptr<RegionSource> Source,
        std::shared_ptr<SourceDurability> Durable, Field &Field, TerrainRuntime &Runtime, IssuerCheck Check)
        : Source(std::move(Source)), Durable(std::move(Durable)), FieldValue(Field), Runtime(Runtime), Check(std::move(Check)),
          Epoch(AssetId::New().ToString()) {
        if (this->Source->GetDefinition().Grid != Field.GetGrid())
            throw std::invalid_argument("[Terrain:Source] Source and resident Field lattices differ");
        Jobs.reserve(MaximumJobs);
        const auto Existing = Field.GetMaterializedChunkKeys(MaximumRegions);
        if (!Existing) throw std::length_error("[Terrain:Source] Convert a large authored source before runtime admission");
        for (const auto Key : *Existing)
            Regions.emplace(Key, Record{.Key = Key, .Generation = ++Sequence});
    }
    SourceResidency::~SourceResidency() {
        for (const auto &Job : Jobs) Job->Stop.request_stop();
        if (Pending) static_cast<void>(Runtime.Cancel(Pending->Ticket));
        Runtime.SetSourceVisualCoverage({});
        Runtime.ClearDistantVisuals();
    }
    void SourceResidency::UpdateFineVisualCoverage(){
        trace::Scope Trace("SourceFineVisualCoverage");
        std::vector<ChunkKey> Verified;
        if(Durable->IsInitialized())if(const auto Raw=Runtime.CaptureRetainedPhysicalRender()){
            Verified.reserve(Raw->Chunks.size());
            for(const auto&[Key,Chunk]:Raw->Chunks){
                const auto Support=RequiredKeys(OwnedBox(Key));
                if(Support&&std::ranges::all_of(*Support,[&](auto K){const auto At=Regions.find(K);return At!=Regions.end()?At->second.State==SourceRegionState::Ready:KnownAir(K);}))Verified.push_back(Key);
            }
        }
        Runtime.SetSourceVisualCoverage(std::move(Verified));
    }
    void SourceResidency::UpdateVisualDemand(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height,
        const WorldVisualPolicy *Policy, std::uint64_t Revision) {
        if (!Visual && Policy && Policy->Enabled && Policy->TerrainLod && Policy->IsValid())
            Visual = std::make_unique<SourceVisualResidency>(Source, Durable, FieldValue, Runtime, Check);
        if (Visual) Visual->Update(Camera, Width, Height, Policy, Revision);
    }
    std::optional<SampleBox> SourceResidency::LatticeBounds(GridSpec Grid, const SpatialDestinationBounds &Bounds) {
        SampleBox Result;
        std::int64_t *Minimum[]{&Result.Min.X, &Result.Min.Y, &Result.Min.Z};
        std::int64_t *Maximum[]{&Result.MaxExclusive.X, &Result.MaxExclusive.Y, &Result.MaxExclusive.Z};
        for (unsigned I = 0; I < 3; ++I) {
            const auto Low = std::floor(static_cast<double>(Bounds.Minimum[I]) / Grid.GetSpacing());
            const auto High = std::floor(static_cast<double>(Bounds.Maximum[I]) / Grid.GetSpacing()) + 1;
            if (!std::isfinite(Low) || !std::isfinite(High) || Low < -MaximumSampleCoordinate ||
                High > MaximumSampleCoordinate + 1 || Low >= High) return {};
            *Minimum[I] = static_cast<std::int64_t>(Low); *Maximum[I] = static_cast<std::int64_t>(High);
        }
        return Result;
    }
    bool SourceResidency::KnownAir(ChunkKey Key) const {
        if (const auto Override = Source->ReadOverride(Key)) return !Override->Bytes;
        if (Source->GetDefinition().Kind != RegionSourceKind::Authored) return false;
        const auto &Leaves = Source->GetBaseline().Chunks;
        const auto At = std::ranges::lower_bound(Leaves, Key, {}, &TerrainChunkRef::Key);
        return At == Leaves.end() || At->Key != Key;
    }
    bool SourceResidency::Covers(const SpatialDestinationBounds &Bounds) const {
        if (!Durable->IsInitialized()) return false;
        const auto Box = LatticeBounds(Source->GetDefinition().Grid, Bounds);
        if (!Box) return false;
        const auto Keys = RequiredKeys(*Box);
        if (!Keys) return false;
        return std::ranges::all_of(*Keys, [&](ChunkKey Key) {
            const auto At = Regions.find(Key);
            // An explicit-air override may still have an old physical page
            // during its semantic publication; never bypass a live transition.
            if (At != Regions.end()) return At->second.State == SourceRegionState::Ready;
            return KnownAir(Key);
        });
    }
    bool SourceResidency::TrackEdit(SampleBox Bounds) {
        const auto Keys = GetRegionChunks(Bounds);
        if (!Keys || Keys->size() > MaximumRegions) return false;
        std::map<ChunkKey, Record> Additions;
        for (const auto Key : *Keys) {
            if (const auto At = Regions.find(Key); At != Regions.end()) {
                if (At->second.State != SourceRegionState::Ready) return false;
                continue;
            }
            if (!KnownAir(Key) || Sequence == UINT64_MAX || Regions.size() + Additions.size() == MaximumRegions) return false;
            Additions.emplace(Key, Record{.Key = Key, .Generation = ++Sequence, .State = SourceRegionState::Ready});
        }
        Regions.merge(Additions);
        return true;
    }
    std::vector<SourceResidency::Record *> SourceResidency::Ordered() {
        std::vector<Record *> Result;
        Result.reserve(Regions.size());
        for (auto &[Key, Record] : Regions) { static_cast<void>(Key); Result.push_back(&Record); }
        std::ranges::sort(Result, [](const Record *A, const Record *B) {
            if (A->Score != B->Score) return A->Score < B->Score;
            return A->Generation < B->Generation;
        });
        return Result;
    }
    bool SourceResidency::SetDemand(std::span<const SpatialDestinationBounds> Areas) {
        trace::Scope Trace("DemandDiscovery", 0, 0, 0, 0, 0, Areas.size());
        std::map<ChunkKey, double> Wanted;
        const auto Add = [&](ChunkKey Key, double Score) {
            const auto [At, New] = Wanted.emplace(Key, Score);
            if (!New) At->second = std::min(At->second, Score);
            return Wanted.size() <= MaximumRegions;
        };
        for (const auto &Area : Areas) {
            const auto Box = LatticeBounds(Source->GetDefinition().Grid, Area);
            if (!Box) { Counters.DemandBudgetExceeded = true; return false; }
            const auto Keys = RequiredKeys(*Box);
            if (!Keys || Keys->size() > MaximumRegions) { Counters.DemandBudgetExceeded = true; return false; }
            const auto CenterX = (Box->Min.X + Box->MaxExclusive.X) * .5 / ChunkSide;
            const auto CenterY = (Box->Min.Y + Box->MaxExclusive.Y) * .5 / ChunkSide;
            const auto CenterZ = (Box->Min.Z + Box->MaxExclusive.Z) * .5 / ChunkSide;
            for (const auto Key : *Keys) {
                const auto X = Key.X + .5 - CenterX, Y = Key.Y + .5 - CenterY, Z = Key.Z + .5 - CenterZ;
                if (!Add(Key, X * X + Y * Y + Z * Z)) { Counters.DemandBudgetExceeded = true; return false; }
            }
        }
        // Dirty/uncertain current regions and their halos retain independent
        // demand even if a gameplay owner has already released its area.
        if (Durable->IsDirty())
            for (const auto &[Key, Override] : Source->GetOverrides()) {
                static_cast<void>(Override);
                const auto At = Regions.find(Key);
                if (At == Regions.end() || At->second.State != SourceRegionState::Ready) continue;
                const auto Neighbors = RequiredKeys(OwnedBox(Key));
                if (!Neighbors) { Counters.DemandBudgetExceeded = true; return false; }
                for (const auto Neighbor : *Neighbors)
                    if (!Add(Neighbor, 0)) { Counters.DemandBudgetExceeded = true; return false; }
            }
        Required = Wanted.size(); Counters.DemandBudgetExceeded = false;
        for (auto &[Key, Record] : Regions) {
            const auto At = Wanted.find(Key);
            Record.Required = At != Wanted.end();
            if (Record.Required) Record.Score = At->second;
            if (!Record.Required && Record.State != SourceRegionState::Retiring) {
                Cancel(Record); Record.State = SourceRegionState::Retiring; Record.PacketIndex = 0; Record.Dense.reset();
            } else if (Record.Required && Record.State == SourceRegionState::Retiring &&
                (!Pending || Pending->Key != Key)) {
                if (Sequence == UINT64_MAX) { Record.State = SourceRegionState::Failed; continue; }
                Cancel(Record); Record.Generation = ++Sequence; Record.State = SourceRegionState::Requested;
                Record.PacketIndex = 0; Record.UsePackets = false; Record.Dense.reset(); Record.Issuer = {};
            }
        }
        for (const auto &[Key, Score] : Wanted) {
            if (Regions.contains(Key) || KnownAir(Key)) continue;
            // Retiring records also count. Backpressure preserves current safe
            // contents instead of creating a continuously growing working set.
            if (Regions.size() == MaximumRegions || Sequence == UINT64_MAX) {
                trace::Event("SourceCapacityDeferred", 0, 0, Key.X, Key.Y, Key.Z, Regions.size()); break;
            }
            Regions.emplace(Key, Record{.Key = Key, .Generation = ++Sequence, .Required = true, .Score = Score});
            trace::Event("SourceRequested", Sequence, 0, Key.X, Key.Y, Key.Z);
        }
        UpdateFineVisualCoverage();
        if (Visual) Visual->SetPhysicalBusy(HasPhysicalWork());
        return true;
    }
    bool SourceResidency::HasPhysicalWork() const {
        return Pending != nullptr || !Jobs.empty() || std::ranges::any_of(Regions, [](const auto &Value) {
            return Value.second.Required && Value.second.State != SourceRegionState::Ready;
        });
    }
    void SourceResidency::Cancel(Record &Record) {
        for (const auto &Job : Jobs)
            if (Job->Key == Record.Key && Job->Generation == Record.Generation) Job->Stop.request_stop();
        if (Pending && Pending->Key == Record.Key) static_cast<void>(Runtime.Cancel(Pending->Ticket));
        ++Counters.Canceled;
    }
    void SourceResidency::StartJob(Record &Record, std::function<Result(std::stop_token)> Compute) {
        auto Job = std::make_shared<Work>(); Job->Key = Record.Key; Job->Generation = Record.Generation;
        trace::Event("SourceDecodeQueued", Job->Generation, 0, Job->Key.X, Job->Key.Y, Job->Key.Z);
        Runtime.QueueSourceRead([Job, Compute = std::move(Compute)] {
            trace::Scope Trace("SourceDecode", Job->Generation, 0, Job->Key.X, Job->Key.Y, Job->Key.Z);
            try { if (!Job->Stop.stop_requested()) Job->Output = Compute(Job->Stop.get_token()); }
            catch (...) { Job->Output = {}; }
            Job->Finished.store(true, std::memory_order_release);
        });
        Jobs.push_back(std::move(Job)); Record.State = SourceRegionState::Loading;
        Record.Deadline = Clock::now() + RequestLifetime;
    }
    void SourceResidency::NativeRead(Record &Record) {
        Record.Issuer = {};
        const auto Override = Source->ReadOverride(Record.Key);
        const auto Key = Record.Key; const auto Grid = Source->GetDefinition().Grid;
        auto Owner = Source;
        StartJob(Record, [Owner = std::move(Owner), Override, Key, Grid](std::stop_token Stop) -> Result {
            auto Region = Override ? std::expected<SourceRegion, RegionSourceError>(*Override) : Owner->ReadAuthored(Key);
            if (!Region || Stop.stop_requested()) return {};
            if (!Region->Bytes) return {{}, true};
            auto Decoded = DecodeChunk(*Region->Bytes, Key, Grid, Stop);
            if (!Decoded) return {};
            auto Dense = std::make_shared<std::vector<Sample>>(SamplesPerLeaf, AirSample);
            for (const auto &Write : Decoded->Writes) (*Dense)[Index(Key, Write.Point)] = Write.Value;
            return {std::move(Dense), true};
        });
    }
    void SourceResidency::Collect() {
        trace::Scope Trace("SourceResultsCollect", 0, 0, 0, 0, 0, Jobs.size());
        std::size_t Held{};
        for (const auto &[Key, Record] : Regions) { static_cast<void>(Key); if (Record.Dense) Held += Record.Dense->size() * sizeof(Sample); }
        std::erase_if(Jobs, [&](const auto &Job) {
            if (!Job->Finished.load(std::memory_order_acquire)) return false;
            const auto At = Regions.find(Job->Key);
            if (At == Regions.end() || At->second.Generation != Job->Generation || !At->second.Required ||
                At->second.State != SourceRegionState::Loading || Job->Stop.stop_requested()) { ++Counters.StaleResults; return true; }
            auto &Record = At->second;
            if (Record.Issuer.Owner.IsValid() && !Check(Record.Issuer)) {
                Record.State = SourceRegionState::Failed; ++Counters.Failures; return true;
            }
            if (!Job->Output.Ready) { Record.State = SourceRegionState::Failed; ++Counters.Failures; return true; }
            const auto Bytes = Job->Output.Dense ? Job->Output.Dense->size() * sizeof(Sample)
                : (FieldValue.IsMaterialized(Record.Key).value() ? SamplesPerLeaf * sizeof(Sample) : 0);
            constexpr auto WorkerReservations = MaximumJobs * WorkerReservation;
            if (Bytes > MaximumPreparedBytes - WorkerReservations - Held) return false;
            Held += Bytes; Record.Dense = std::move(Job->Output.Dense); Record.PacketIndex = 0;
            if (!Record.Dense && FieldValue.IsMaterialized(Record.Key).value()) {
                // Reopening can replace a warm authored baseline with a saved
                // explicit-air override. Retire that old physical page first.
                Record.Dense = std::make_shared<const std::vector<Sample>>(SamplesPerLeaf, AirSample);
            }
            Record.State = Record.Dense ? SourceRegionState::Admitting : SourceRegionState::Ready;
            trace::Event(Record.Dense ? "SourceResultAdmitted" : "SourceAirReady", Record.Generation, 0, Record.Key.X, Record.Key.Y, Record.Key.Z);
            return true;
        });
    }
    void SourceResidency::AdvancePacket() {
        trace::Scope Trace("SourcePacketScheduling");
        if (Pending || !Runtime.GetPhysicsStage().IsHealthy()) return;
        unsigned CheckedPackets{};
        auto Order = Ordered();
        std::stable_sort(Order.begin(), Order.end(), [](const auto *A, const auto *B) {
            return (A->State == SourceRegionState::Retiring) > (B->State == SourceRegionState::Retiring);
        });
        for (auto *Record : Order) {
            const bool Clear = Record->State == SourceRegionState::Retiring;
            if (!Clear && Record->State != SourceRegionState::Admitting) continue;
            if (Clear && !FieldValue.IsMaterialized(Record->Key).value()) {
                Regions.erase(Record->Key); ++Counters.Retirements; continue;
            }
            // A packet whose exact values are already committed needs neither
            // an immutable worker transaction nor another frame. Check at most
            // eight packets total at this Main safe point.
            // Unavailable and merely same-sign samples are never treated as air.
            for (;;) {
                const bool Whole = !Record->UsePackets;
                const auto Charge = Whole ? 8u : 1u;
                if (CheckedPackets + Charge > 8) return;
                CheckedPackets += Charge;
                std::vector<SampleWrite> Writes; Writes.reserve(Whole ? SamplesPerLeaf : 4096);
                const auto Box = OwnedBox(Record->Key);
                const auto X = Whole ? Box.Min.X : Record->Key.X * 32 + (Record->PacketIndex & 1) * 16;
                const auto Y = Whole ? Box.Min.Y : Record->Key.Y * 32 + ((Record->PacketIndex >> 1) & 1) * 16;
                const auto Z = Whole ? Box.Min.Z : Record->Key.Z * 32 + ((Record->PacketIndex >> 2) & 1) * 16;
                const auto Side = Whole ? ChunkSide : 16;
                for (auto PZ = std::max(Z, Box.Min.Z); PZ < std::min(Z + Side, Box.MaxExclusive.Z); ++PZ)
                    for (auto PY = std::max(Y, Box.Min.Y); PY < std::min(Y + Side, Box.MaxExclusive.Y); ++PY)
                        for (auto PX = std::max(X, Box.Min.X); PX < std::min(X + Side, Box.MaxExclusive.X); ++PX) {
                            const SamplePoint Point{PX, PY, PZ};
                            const auto Value = Clear ? AirSample : (*Record->Dense)[Index(Record->Key, Point)];
                            if (FieldValue.Read(Point).value() != Value) Writes.push_back({Point, Value});
                        }
                if (Writes.empty()) {
                    trace::Event("SourceExactPacketNoop", Record->Generation, 0, Record->Key.X,
                        Record->Key.Y, Record->Key.Z, Record->PacketIndex);
                    const bool Last = Whole || Record->PacketIndex == 7;
                    FinishPacket(*Record, Clear, 0, Whole);
                    if (Last) break;
                    continue;
                }
                auto Reservation = std::make_unique<Packet>(Packet{Record->Key, Record->Generation, 0, Clear, Whole});
                auto Ticket = Whole ? Runtime.SubmitSourceMaterialization(Record->Key, std::move(Writes))
                    : Runtime.SubmitMaterialization(std::move(Writes));
                if (!Ticket) {
                    Counters.LastAdmissionFailure = Ticket.error();
                    if (Whole && GetEditStatusName(Ticket.error()) == "LimitExceeded") Record->UsePackets = true;
                    return;
                }
                Reservation->Ticket = *Ticket;
                trace::Event(Clear ? "RetirementPacket" : "MaterializationPacket", Record->Generation, *Ticket,
                    Record->Key.X, Record->Key.Y, Record->Key.Z, Whole ? 8 : Record->PacketIndex);
                Pending = std::move(Reservation);
                return;
            }
        }
    }
    void SourceResidency::FinishPacket(Record &Record, bool Clearing, EditTicket Ticket, bool WholeLeaf) {
        if (WholeLeaf) Record.PacketIndex = 7;
        if (++Record.PacketIndex != 8) return;
        const auto Key = Record.Key; const auto Generation = Record.Generation;
        Record.PacketIndex = 0; Record.Dense.reset();
        if (Clearing) { Regions.erase(Key); ++Counters.Retirements; }
        else { Record.State = SourceRegionState::Ready; ++Counters.Admissions; }
        trace::Event(Clearing ? "SourceRetired" : "SourceReady", Generation, Ticket, Key.X, Key.Y, Key.Z);
    }
    bool SourceResidency::Consume(const EditReceipt &Receipt) {
        if (!Pending || Pending->Ticket != Receipt.Ticket){UpdateFineVisualCoverage();return false;}
        const auto Packet = *Pending; Pending.reset();
        // Poll has already finished publication and released its target leases.
        // Refill the single bounded slot at this safe point rather than leaving
        // both preparation workers idle until another frame/poll opportunity.
        const auto Continue = [&] { UpdateFineVisualCoverage();AdvancePacket(); return true; };
        trace::Event("SourcePacketReceipt", Packet.Generation, Receipt.Ticket, Packet.Key.X, Packet.Key.Y, Packet.Key.Z, static_cast<std::uint64_t>(Receipt.Status));
        const auto At = Regions.find(Packet.Key);
        if (At == Regions.end() || At->second.Generation != Packet.Generation) { ++Counters.StaleResults; return Continue(); }
        auto &Record = At->second;
        if (Receipt.Status != EditStatus::Committed) {
            Counters.LastAdmissionFailure = Receipt.Status;
            if (Receipt.Status == EditStatus::Canceled || Receipt.Status == EditStatus::Stale) return Continue();
            if (Packet.WholeLeaf && GetEditStatusName(Receipt.Status) == "LimitExceeded") {
                Record.UsePackets = true; Record.PacketIndex = 0;
                trace::Event("SourceLeafCapacityFallback", Packet.Generation, Receipt.Ticket, Packet.Key.X, Packet.Key.Y, Packet.Key.Z);
                return Continue();
            }
            Record.State = SourceRegionState::Failed; ++Counters.Failures; return Continue();
        }
        if (Packet.Clearing && Record.Required) {
            if (Sequence == UINT64_MAX) { Record.State = SourceRegionState::Failed; ++Counters.Failures; return Continue(); }
            Record.Generation = ++Sequence; Record.State = SourceRegionState::Requested;
            Record.PacketIndex = 0; Record.UsePackets = false; Record.Dense.reset(); Record.Issuer = {}; return Continue();
        }
        if (!Packet.Clearing && Record.State == SourceRegionState::Retiring) {
            // Withdrawal can race a packet that already committed before its
            // cancellation. The subsequent clear must still start at packet0.
            Record.PacketIndex = 0; return Continue();
        }
        FinishPacket(Record, Packet.Clearing, Receipt.Ticket, Packet.WholeLeaf);
        return Continue();
    }
    void SourceResidency::Step() {
        ClaimsThisStep = 0;
        Durable->Step();
        if (!Durable->IsInitialized()){UpdateFineVisualCoverage();return;}
        Collect();
        if (!Runtime.GetPhysicsStage().IsHealthy()) { Counters.LastAdmissionFailure = EditStatus::Unavailable; return; }
        const auto Now = Clock::now();
        for (auto &[Key, Record] : Regions) {
            static_cast<void>(Key);
            if ((Record.State == SourceRegionState::Generating || Record.State == SourceRegionState::Loading) &&
                Now >= Record.Deadline) { Cancel(Record); Record.State = SourceRegionState::Failed; ++Counters.Failures; }
        }
        for (auto *Record : Ordered()) {
            if (Jobs.size() == MaximumJobs) break;
            if (Record->State != SourceRegionState::Requested) continue;
            if (Source->ReadOverride(Record->Key) || Source->GetDefinition().Kind == RegionSourceKind::Authored)
                NativeRead(*Record);
        }
        AdvancePacket();
        UpdateFineVisualCoverage();
        if (Visual) Visual->Step(Runtime.HasVisualPreparation() || HasPhysicalWork());
    }
    SourceResidency::Record *SourceResidency::Owned(std::string_view Token, SpatialResidencyAudience Issuer) {
        if (!Check(Issuer)) return nullptr;
        for (auto &[Key, Record] : Regions) {
            static_cast<void>(Key);
            if (Record.Issuer == Issuer && Token == Epoch + ":" + std::to_string(Record.Generation) &&
                Record.State == SourceRegionState::Generating && Clock::now() < Record.Deadline) return &Record;
        }
        return nullptr;
    }
    std::optional<SourceGenerationRequest> SourceResidency::TakeRequest(SpatialResidencyAudience Issuer) {
        if (!Durable->IsInitialized() || !Check(Issuer) || ClaimsThisStep == 2 || Jobs.size() == MaximumJobs) return {};
        for (auto *Record : Ordered()) {
            if (Record->State != SourceRegionState::Requested || Source->GetDefinition().Kind != RegionSourceKind::Procedural ||
                Source->ReadOverride(Record->Key)) continue;
            Record->Issuer = Issuer; Record->State = SourceRegionState::Generating;
            Record->Deadline = Clock::now() + RequestLifetime; ++ClaimsThisStep;
            trace::Event("SourceDispatch", Record->Generation, 0, Record->Key.X, Record->Key.Y, Record->Key.Z);
            return SourceGenerationRequest{Epoch + ":" + std::to_string(Record->Generation), OwnedBox(Record->Key)};
        }
        if (Visual) Visual->SetPhysicalBusy(Runtime.HasVisualPreparation() || HasPhysicalWork());
        return Visual ? Visual->TakeRequest(Issuer) : std::nullopt;
    }
    std::string SourceResidency::Complete(std::string_view Token, SpatialResidencyAudience Issuer,
        std::span<const std::uint8_t> Samples) {
        auto *Record = Owned(Token, Issuer);
        if (!Record) {
            if (Visual) Visual->SetPhysicalBusy(Runtime.HasVisualPreparation() || HasPhysicalWork());
            return Visual ? Visual->Complete(Token, Issuer, Samples) : "Stale";
        }
        trace::Scope Trace("SourceCompletion", Record->Generation, 0, Record->Key.X, Record->Key.Y, Record->Key.Z, Samples.size());
        if (Samples.size() != SampleCount(OwnedBox(Record->Key)) * 6) return "Invalid";
        if (Jobs.size() == MaximumJobs) {
            trace::Event("SourceDecodeBusy", Record->Generation, 0, Record->Key.X, Record->Key.Y, Record->Key.Z, Jobs.size());
            return "Busy";
        }
        auto Data = std::make_shared<const std::vector<std::uint8_t>>(Samples.begin(), Samples.end());
        const auto Key = Record->Key;
        StartJob(*Record, [Data, Key](std::stop_token Stop) -> Result {
            auto Dense = std::make_shared<std::vector<Sample>>(SamplesPerLeaf, AirSample);
            const auto Box = OwnedBox(Key); std::size_t Offset{}; bool Nondefault{};
            for (auto Z = Box.Min.Z; Z < Box.MaxExclusive.Z; ++Z)
                for (auto Y = Box.Min.Y; Y < Box.MaxExclusive.Y; ++Y)
                    for (auto X = Box.Min.X; X < Box.MaxExclusive.X; ++X) {
                        if ((Offset % (6 * 512)) == 0 && Stop.stop_requested()) return {};
                        const auto *P = Data->data() + Offset; Offset += 6;
                        const auto Density = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(P[0] | (P[1] << 8)));
                        const MaterialId Material = P[2] | (static_cast<MaterialId>(P[3]) << 8) |
                            (static_cast<MaterialId>(P[4]) << 16) | (static_cast<MaterialId>(P[5]) << 24);
                        const Sample Value{Density, Material}; if (!IsValid(Value)) return {};
                        (*Dense)[Index(Key, {X, Y, Z})] = Value; Nondefault |= Value != AirSample;
                    }
            return {Nondefault ? std::move(Dense) : nullptr, true};
        });
        return {};
    }
    bool SourceResidency::FailRequest(std::string_view Token, SpatialResidencyAudience Issuer) {
        auto *Record = Owned(Token, Issuer); if (!Record) return Visual && Visual->FailRequest(Token, Issuer);
        Record->State = SourceRegionState::Failed; ++Counters.Failures; return true;
    }
    std::size_t SourceResidency::RetryFailures() {
        std::size_t Count{};
        for (auto &[Key, Record] : Regions) {
            if (Record.State != SourceRegionState::Failed || !Record.Required || (Pending && Pending->Key == Key) || Sequence == UINT64_MAX) continue;
            Cancel(Record); Record.Generation = ++Sequence; Record.State = SourceRegionState::Requested;
            Record.PacketIndex = 0; Record.UsePackets = false; Record.Dense.reset(); Record.Issuer = {}; ++Count;
        }
        return Count + (Visual ? Visual->RetryFailures() : 0);
    }
    SourceResidencyInfo SourceResidency::GetInfo() const {
        auto Info = Counters; Info.Required = Required; Info.Jobs = Jobs.size();
        const auto Raw=Runtime.CaptureRetainedPhysicalRender(),Visible=Runtime.CapturePhysicalRender();
        Info.VerifiedFineChunks=Visible?Visible->Chunks.size():0;
        Info.SupportFineChunks=(Raw?Raw->Chunks.size():0)-Info.VerifiedFineChunks;
        Info.RetainedFineRenderBytes=Raw?Raw->AdmissionBytes+Raw->VisualVariantBytes:0;
        Info.FinePresentationMaskBytes=Runtime.GetSourceVisualMaskBytes();
        if (Visual) Info.Visual = Visual->GetInfo();
        Info.PreparedBytes += Jobs.size() * WorkerReservation;
        for (const auto &[Key, Record] : Regions) {
            static_cast<void>(Key);
            if (Record.Dense) Info.PreparedBytes += Record.Dense->size() * sizeof(Sample);
            switch (Record.State) {
                case SourceRegionState::Requested: ++Info.Requested; break;
                case SourceRegionState::Generating: ++Info.Generating; break;
                case SourceRegionState::Loading: ++Info.Loading; break;
                case SourceRegionState::Admitting: ++Info.Admitting; break;
                case SourceRegionState::Ready: ++Info.Ready; break;
                case SourceRegionState::Retiring: ++Info.Retiring; break;
                case SourceRegionState::Failed: ++Info.Failed; break;
            }
        }
        return Info;
    }
}
