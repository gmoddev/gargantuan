// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/runtime/JobSystem.hpp"
#include "terrain/EditCoordinator.hpp"
#include "terrain/TerrainMutation.hpp"
#include "gargantuan/terrain/RegionSource.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace gargantuan;
using namespace gargantuan::terrain;

namespace {
    void Require(bool Condition, const char *Message) {
        if (!Condition) throw std::runtime_error(Message);
    }

    class RecordingPublisher final : public CohortPublisher {
    public:
        bool Deny{};
        unsigned Stages{}, Installs{}, Rollbacks{};
        unsigned GeometryChanges{};
        Revision LastRevision{};
        bool PaintOnly{};
        unsigned FailInstallOnStage{};
        std::vector<ChunkKey> *PreviewOrder{};

        std::expected<std::unique_ptr<StagedPublication>, EditStatus>
        Stage(GridSpec, std::span<const ChunkPublicationCandidate> Chunks) override {
            ++Stages;
            if (Deny) return std::unexpected(EditStatus::PublicationDenied);
            for (const auto &Chunk : Chunks) {
                if (PreviewOrder) {
                    if (!Chunk.Visual || !Chunk.Collision.Indices.empty())
                        throw std::logic_error("unexpected preview payload");
                    PreviewOrder->push_back(Chunk.Key);
                } else if (Chunk.Visual && Chunk.Collision.Indices.empty())
                    throw std::logic_error("uncoupled visual and collision candidate");
                if (!Chunk.GeometryChanged) PaintOnly = true;
                else if (Chunk.Visual) ++GeometryChanges;
            }
            return std::make_unique<Token>(*this, Stages != FailInstallOnStage);
        }

    private:
        struct Token final : StagedPublication {
            Token(RecordingPublisher &Owner, bool Readiness) : Owner(Owner), Readiness(Readiness) {}
            ~Token() override { if (!Installed) ++Owner.Rollbacks; }
            void Install(Revision Value) noexcept override {
                Installed = Readiness;
                if (!Installed) return;
                ++Owner.Installs;
                Owner.LastRevision = Value;
            }
            [[nodiscard]] bool IsInstalled() const noexcept override { return Installed; }
            RecordingPublisher &Owner;
            bool Readiness;
            bool Installed{};
        };
    };

    SphereBrush Brush(double X, BrushMode Mode = BrushMode::Add) {
        return {{X, 14.37, 15.61}, 3.25, Mode, 67434};
    }

    void TestOrderedStartup() {
        Field World;
        std::vector<ChunkKey> Expected;
        // One solid sample inside each separated source chunk. Each produces
        // eight contour candidates with exactly one nonempty mesh.
        for (const auto X : {-7, -3, 1, 5, 9}) {
            const SamplePoint Point{X * ChunkSide + 10, 12, 14};
            Expected.push_back(GetChunkKey(Point));
            auto Change = Field::Prepare(World.Capture(std::array{Expected.back()}).value(),
                std::array{SampleWrite{Point, {-32000, 12}}}).value();
            Require(World.Commit(std::move(Change)).has_value(), "preview seed committed");
        }
        const auto Before = World.GetRevision();
        for (const auto Workers : {1u, 2u, 4u}) {
            JobSystem Jobs(Workers, JobSystem::StartPolicy::OnFirstSubmission);
            std::vector<ChunkKey> Order;
            RecordingPublisher Failed;
            Failed.PreviewOrder = &Order;
            Failed.FailInstallOnStage = 2;
            const auto Partial = PrepareTerrainPreviewCohorts(World, Jobs, Failed);
            Require(!Partial && Partial.error() == EditStatus::Unavailable &&
                Failed.Stages == 2 && Failed.Installs == 1 && Failed.Rollbacks == 1 &&
                Order.size() == 2 && std::equal(Order.begin(), Order.end(), Expected.begin()),
                "startup stops in contour order on installation failure");
            Order.clear();
            RecordingPublisher Complete;
            Complete.PreviewOrder = &Order;
            Require(PrepareTerrainPreviewCohorts(World, Jobs, Complete).has_value() && Order == Expected &&
                Complete.Installs == Expected.size() && Complete.LastRevision == Before &&
                World.GetRevision() == Before, "restart publishes once in order at the source revision");
            Jobs.Shutdown(true);
            const auto Closed = PrepareTerrainPreviewCohorts(World, Jobs, Complete);
            Require(!Closed && Closed.error() == EditStatus::PreparationFailed &&
                Order == Expected, "submit failure leaves all earlier admissions alone");
        }
    }

    void TestDetachedPreparationSequencing() {
        struct Preparation final : PublicationPreparation {
            std::atomic<bool> Released{}, Finished{};
            bool Blocked{};
            EditStatus Result{EditStatus::Committed};
            EditStatus Prepare(std::stop_token Stop) override {
                const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                while (Blocked && !Released.load(std::memory_order_acquire) && !Stop.stop_requested() &&
                    std::chrono::steady_clock::now() < Deadline) std::this_thread::yield();
                const auto Status = Stop.stop_requested() ? EditStatus::Canceled :
                    Blocked && !Released.load(std::memory_order_acquire) ? EditStatus::PreparationFailed : Result;
                Finished.store(true, std::memory_order_release);
                return Status;
            }
        };
        class Publisher final : public CohortPublisher {
        public:
            RecordingPublisher Physical;
            std::vector<std::shared_ptr<Preparation>> Work;
            bool BlockFirst{true};
            EditStatus NextResult{EditStatus::Committed};
            std::expected<std::shared_ptr<PublicationPreparation>, EditStatus>
            ReservePreparation(GridSpec, std::span<const ChunkPublicationCandidate>) override {
                auto Value = std::make_shared<Preparation>();
                Value->Blocked = BlockFirst && Work.empty(); Value->Result = NextResult;
                Work.push_back(Value); return Value;
            }
            std::expected<std::unique_ptr<StagedPublication>, EditStatus>
            Stage(GridSpec Grid, std::span<const ChunkPublicationCandidate> Chunks) override {
                return Physical.Stage(Grid, Chunks);
            }
            std::expected<std::unique_ptr<StagedPublication>, EditStatus>
            StagePrepared(GridSpec Grid, std::span<const ChunkPublicationCandidate> Chunks,
                const std::shared_ptr<PublicationPreparation> &Value) override {
                const auto Ready = std::dynamic_pointer_cast<Preparation>(Value);
                Require(Ready && Ready->Finished.load(std::memory_order_acquire), "live staging waits for detached completion");
                return Stage(Grid, Chunks);
            }
        } Output;
        Field World;
        JobSystem Jobs(2);
        EditCoordinator Coordinator(World, Jobs);
        const auto First = Coordinator.Submit(Brush(14.21)).value();
        const auto Second = Coordinator.Submit(Brush(142.81)).value();
        Jobs.Drain();
        Require(Coordinator.Poll(Output).empty() && Output.Work.size() == 2 && World.GetRevision() == 0,
            "Poll dispatches detached work without waiting or early Field commit");
        const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto Independent = Coordinator.Poll(Output);
        while (Independent.empty() && std::chrono::steady_clock::now() < Deadline) {
            std::this_thread::yield(); Independent = Coordinator.Poll(Output);
        }
        // Release even on assertion failure, preserving bounded worker teardown.
        Output.Work[0]->Released.store(true, std::memory_order_release);
        Require(Independent.size() == 1 && Independent.front().Ticket == Second &&
            Independent.front().Status == EditStatus::Committed && Output.Physical.Installs == 1,
            "unrelated ready publication progresses around unfinished detached cook");
        Jobs.Drain();
        const auto Completed = Coordinator.Poll(Output);
        Require(Completed.size() == 1 && Completed.front().Ticket == First &&
            Completed.front().Status == EditStatus::Committed && Output.Physical.Installs == 2,
            "delayed disjoint preparation commits after independent publication");

        const auto Canceled = Coordinator.Submit(Brush(270.4)).value();
        Jobs.Drain(); Require(Coordinator.Poll(Output).empty(), "cancel fixture enters detached phase");
        Require(Coordinator.Cancel(Canceled), "running detached cancellation admitted");
        Jobs.Drain();
        Require(Coordinator.Poll(Output).front().Status == EditStatus::Canceled && Output.Physical.Installs == 2,
            "canceled detached result cannot publish Field or collision");
        Output.NextResult = EditStatus::PreparationFailed;
        Require(Coordinator.Submit(Brush(398.4)).has_value(), "failed detached fixture submitted");
        Jobs.Drain(); Require(Coordinator.Poll(Output).empty(), "failure fixture dispatches"); Jobs.Drain();
        Require(Coordinator.Poll(Output).front().Status == EditStatus::PreparationFailed && Output.Physical.Installs == 2,
            "detached failure preserves installed state");
    }

    void TestCompleteAndStale() {
        Field World;
        JobSystem Jobs(2, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        Require(!Coordinator.NeedsPoll(), "fresh terrain has no poll work");
        const auto First = Coordinator.Submit(Brush(14.21)).value();
        const auto Overlap = Coordinator.Submit(Brush(16.42)).value();
        const auto Disjoint = Coordinator.Submit(Brush(142.81)).value();
        Require(World.GetRevision() == 0 && Coordinator.GetPendingCount() == 3 && Coordinator.NeedsPoll(),
            "unpublished jobs keep the coordinator pollable");
        Jobs.Drain();
        const auto Prepared = Coordinator.GetResourceInfo();
        Require(Prepared.PendingEdits == 3 && Prepared.PreparedEdits == 3 &&
            Prepared.PreparedFieldBytes > 0 && Prepared.PreparedGeometryBytes > 0 && World.GetRevision() == 0,
            "completed immutable preparation is observed separately from publication");
        const auto Receipts = Coordinator.Poll(Publisher);
        Require(Receipts.size() == 3 && Receipts[0].Ticket == First && Receipts[0].Status == EditStatus::Committed,
            "first edit committed");
        Require(Receipts[1].Ticket == Overlap && Receipts[1].Status == EditStatus::Stale, "overlapping base rejected");
        Require(Receipts[2].Ticket == Disjoint && Receipts[2].Status == EditStatus::Committed,
            "disjoint base remains valid");
        Require(Publisher.Stages == 2 && Publisher.Installs == 2 && Publisher.LastRevision == 2,
            "field and publisher share committed revision");
        Require(World.Read({14, 14, 16})->Density < 0 && Coordinator.GetActiveCount() == 2,
            "resident chunks own committed visual candidates");
        Require(!Coordinator.NeedsPoll(), "materialized terrain alone has no poll work");
        const auto Published = Coordinator.GetResourceInfo();
        Require(Published.PendingEdits == 0 && Published.PreparedEdits == 0 && Published.ResidentGeometryBytes > 0,
            "published resources leave preparation accounting");

        auto Paint = Brush(14.21, BrushMode::Paint);
        Paint.Material = 223145;
        Require(Coordinator.Submit(Paint).has_value(), "paint submitted");
        Jobs.Drain();
        Require(Coordinator.Poll(Publisher).front().Status == EditStatus::Committed && Publisher.PaintOnly &&
            World.Read({14, 14, 16})->Material == Paint.Material, "paint commits without geometry extraction path");

        const auto Expected = World.GetRevision();
        Require(Coordinator.Submit(Brush(270.4), Expected).has_value() &&
            Coordinator.Submit(Brush(398.4), Expected).has_value(), "disjoint explicit preconditions admitted");
        Jobs.Drain();
        const auto Conditional = Coordinator.Poll(Publisher);
        Require(Conditional.size() == 2 && Conditional[0].Status == EditStatus::Committed &&
            Conditional[1].Status == EditStatus::Stale && World.GetRevision() == Expected + 1,
            "explicit revision checked again before disjoint commit");
    }

    void TestExactGeometryReuse() {
        Field World;
        JobSystem Jobs(2);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        Require(Coordinator.Submit(Brush(14.21)).has_value(), "reuse surface fixture admitted");
        Jobs.Drain(); Require(Coordinator.Poll(Publisher).front().Status == EditStatus::Committed, "reuse fixture committed");
        const auto Changes = Publisher.GeometryChanges;
        const SamplePoint Interior{14, 14, 16};
        const Sample Value{-2048, World.Read(Interior)->Material};
        Require(Coordinator.Submit(std::vector{SampleWrite{Interior, Value}}).has_value(), "interior density edit admitted");
        Jobs.Drain(); Require(Coordinator.Poll(Publisher).front().Status == EditStatus::Committed, "interior density committed");
        Require(World.Read(Interior).value() == Value && Publisher.GeometryChanges == Changes,
            "exactly unchanged edge geometry reuses collision while retaining semantic density");
        Require(Coordinator.Submit(Brush(18.21)).has_value(), "changed surface admitted");
        Jobs.Drain(); Require(Coordinator.Poll(Publisher).front().Status == EditStatus::Committed &&
            Publisher.GeometryChanges > Changes, "changed topology still requires collision publication");
    }

    void TestDenialAndCancellation() {
        Field World;
        JobSystem Jobs(2, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        Publisher.Deny = true;
        const auto Denied = Coordinator.Submit(Brush(14.21)).value();
        const auto Canceled = Coordinator.Submit(Brush(142.81)).value();
        Require(Coordinator.Cancel(Canceled), "queued cancellation admitted");
        Jobs.Drain();
        const auto Receipts = Coordinator.Poll(Publisher);
        Require(Receipts.size() == 2 && Receipts[0].Ticket == Denied &&
            Receipts[0].Status == EditStatus::PublicationDenied && Receipts[1].Ticket == Canceled &&
            Receipts[1].Status == EditStatus::Canceled, "expected terminal denial and cancellation");
        Require(World.GetRevision() == 0 && World.GetStats().Entries == 0 && Publisher.Installs == 0 &&
            Coordinator.GetActiveCount() == 0, "failed edits release field and registry reservations");
    }

    void TestFieldAdmissionRollback() {
        Field World({}, {32, 64});
        JobSystem Jobs(1, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        Require(Coordinator.Submit(Brush(14.21)).has_value(), "tight field admits asynchronous preparation");
        Jobs.Drain();
        Require(Coordinator.Poll(Publisher).front().Status == EditStatus::FieldBytesExceeded, "owner byte cap checked at commit");
        Require(Publisher.Stages == 1 && Publisher.Installs == 0 && Publisher.Rollbacks == 1 &&
            World.GetRevision() == 0 && Coordinator.GetActiveCount() == 0, "stage is discarded after commit denial");
    }

    void TestPollAfterLastReaderReleases() {
        Field World;
        JobSystem Jobs(1, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        const SamplePoint Point{0, 1, 0};
        const std::array Keys{GetChunkKey(Point)};
        const auto Write = [&](Sample Value) {
            auto Candidate = Field::Prepare(World.Capture(Keys).value(), std::array{SampleWrite{Point, Value}}).value();
            Require(World.Commit(std::move(Candidate)).has_value(), "single-sample edit committed");
        };
        {
            const auto Reader = World.Capture(Keys).value();
            Write({-102, 65});
            Write(AirSample);
            Require(Coordinator.NeedsPoll() && Coordinator.Poll(Publisher).empty() && World.GetStats().Entries == 1,
                "retirement retains the cleared chunk version while a snapshot exists");
        }
        Require(Coordinator.NeedsPoll() && Coordinator.Poll(Publisher).empty() &&
            World.GetStats().Entries == 0 && !Coordinator.NeedsPoll(),
            "idle poll reclaims the version after the last reader releases");
    }

    void TestRetirementWhileJobsRun() {
        JobSystem Jobs(1, JobSystem::StartPolicy::OnFirstSubmission);
        {
            Field World;
            EditCoordinator Coordinator(World, Jobs);
            for (int I = 0; I < 4; ++I) Require(Coordinator.Submit(Brush(14.21 + 128 * I)).has_value(), "four jobs admitted");
            Require(Coordinator.Submit(Brush(526.21)).error() == EditStatus::OutstandingEditsExceeded, "outstanding limit checked");
        }
        Jobs.Drain();
    }

    void TestPostCommitProviderFault() {
        Field World;
        JobSystem Jobs(2, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        Publisher.FailInstallOnStage = 2;
        Require(Coordinator.Submit(Brush(14.21)).has_value() && Coordinator.Submit(Brush(142.81)).has_value(),
            "two disjoint jobs admitted");
        Jobs.Drain();
        const auto Receipts = Coordinator.Poll(Publisher);
        Require(Receipts.size() == 2 && Receipts[0].Status == EditStatus::Committed &&
            Receipts[0].CommittedRevision == 1, "prior successful install stays acknowledged");
        Require(Receipts[1].Status == EditStatus::Unavailable && Receipts[1].CommittedRevision == 2 &&
            World.GetRevision() == 2, "provider fault cannot masquerade as readiness or precommit denial");
    }

    // Exact creator-037 lattice/packet order, including a retained neighbor.
    // This native coordinator fixture does not substitute for real providers.
    void TestAdjacentRetirement(BrickStorageMode Mode = BrickStorageMode::DensePalette) {
        Field World({}, {.BrickStorage = Mode});
        JobSystem Jobs(2, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(World, Jobs);
        RecordingPublisher Publisher;
        const auto Region = [&](int RX, bool Clear) {
            for (int X = RX * 32; X <= RX * 32 + 16; X += 16)
                for (int Z = 0; Z <= 16; Z += 16)
                    for (int Y = -16; Y <= 48; Y += 16) {
                        std::vector<SampleWrite> Writes;
                        Writes.reserve(4096);
                        for (int PZ = Z; PZ < Z + 16; ++PZ)
                            for (int PY = Y; PY < Y + 16; ++PY)
                                for (int PX = X; PX < X + 16; ++PX) {
                                    const auto D = static_cast<std::int16_t>(std::clamp((PY - 8) * 256, -1024, 1024));
                                    Writes.push_back({{PX, PY, PZ}, Clear ? AirSample : Sample{D, D < 0 ? 3u : 0u}});
                                }
                        auto Ticket = Coordinator.Submit(std::move(Writes));
                        if (!Ticket) {
                            std::cerr << "[Terrain:Adjacent] Submission=" << (Clear ? "Clear" : "Write")
                                << " Min=" << X << ',' << Y << ',' << Z << " Status="
                                << static_cast<int>(Ticket.error()) << " Active=" << Coordinator.GetActiveCount()
                                << " FieldEntries=" << World.GetStats().Entries << '\n';
                            throw std::runtime_error("adjacent packed-region submission rejected");
                        }
                        Jobs.Drain();
                        const auto Receipts = Coordinator.Poll(Publisher);
                        Require(Receipts.size() == 1 && Receipts.front().Status == EditStatus::Committed,
                            "adjacent packed-region commit failed");
                    }
        };
        Region(0, false);
        Region(1, false);
        const auto Neighbor = World.Read({32, 7, 16}).value();
        Region(0, true);
        Require(World.Read({16, 7, 16}).value() == AirSample && World.Read({32, 7, 16}).value() == Neighbor,
            "retirement clears exact samples and preserves adjacent owner");
        Require(World.GetStats().Entries > World.GetStats().MaterializedPages && !Coordinator.NeedsPoll(),
            "settled boundary version metadata does not cause perpetual retirement polling");
        Region(0, false);
        Require(World.Read({16, 7, 16})->Density < 0, "retired coordinates can be readmitted");
        Region(0, true);
        Region(0, false);
        Region(0, true);
        Region(1, true);
        for (int I = 0; I < 8 && Coordinator.NeedsPoll(); ++I) static_cast<void>(Coordinator.Poll(Publisher));
        Require(Coordinator.GetActiveCount() == 0 && World.GetStats().Entries == 0 &&
            World.GetStats().OwnedBytes == 0 && !Coordinator.NeedsPoll(),
            "last neighbor retirement releases all active identities and field metadata");
        std::cout << "[Terrain:Adjacent] Exact retained-neighbor clear/readmit passed\n";
    }
}

namespace {
    void TestLogicalContentFollowsFieldCommit() {
        Field Storage; JobSystem Jobs(2, JobSystem::StartPolicy::OnFirstSubmission);
        EditCoordinator Coordinator(Storage, Jobs);
        auto Source = RegionSource::Create({RegionSourceKind::Procedural, {}, "terrain", "test-v1", {}, {}, "materials"}).value();
        class Publisher final : public CohortPublisher {
        public:
            std::shared_ptr<RegionSource> Source;
            RecordingPublisher Physical;
            std::expected<std::unique_ptr<ContentPublication>, EditStatus> PrepareContent(const PreparedEdit &Edit) override {
                class Token final : public ContentPublication {
                public:
                    std::shared_ptr<RegionSource> Source; PreparedSourceOverrides Prepared;
                    bool IsCurrent() const noexcept override { return Source->IsCurrent(Prepared); }
                    void Install() noexcept override { (void)Source->Install(std::move(Prepared)); }
                };
                auto Candidate = Source->PrepareOverrides(Edit.GetPreview(), Edit.GetChanges());
                if (!Candidate) return std::unexpected(EditStatus::SourceOverridesExceeded);
                auto Value = std::make_unique<Token>(); Value->Source = Source; Value->Prepared = std::move(*Candidate);
                return Value;
            }
            std::optional<Revision> GetContentRevision() const override { return Source->GetRevision(); }
            std::expected<std::unique_ptr<StagedPublication>, EditStatus> Stage(GridSpec Grid,
                std::span<const ChunkPublicationCandidate> Chunks) override { return Physical.Stage(Grid, Chunks); }
        } Output;
        Output.Source = Source; Output.Physical.Deny = true;
        Require(Coordinator.Submit(Brush(14.21)).has_value(), "source denial fixture admitted"); Jobs.Drain();
        Require(Coordinator.Poll(Output).front().Status == EditStatus::PublicationDenied && Storage.GetRevision() == 0 &&
            Source->GetRevision() == 1 && Source->GetOverrides().empty(), "provider stage denial changes neither logical nor physical content");
        Output.Physical.Deny = false; Output.Physical.FailInstallOnStage = 2;
        Require(Coordinator.Submit(Brush(14.21)).has_value(), "source final-failure fixture admitted"); Jobs.Drain();
        const auto Receipt = Coordinator.Poll(Output).front();
        Require(Receipt.Status == EditStatus::Unavailable && Storage.GetRevision() == 1 && Source->GetRevision() == 2 &&
            Receipt.ContentRevision == 2 && !Source->GetOverrides().empty(),
            "successful Field commit preserves logical overrides even when final physical installation fails");
    }
}

int main(int Argc, char **Argv) try {
    if (Argc == 2 && std::string_view(Argv[1]) == "--adjacent-retirement") {
        TestAdjacentRetirement();
        return 0;
    }
    for (const auto Status : {EditStatus::FieldBytesExceeded, EditStatus::FieldEntriesExceeded,
        EditStatus::PreparedFieldBytesExceeded, EditStatus::OutstandingEditsExceeded,
        EditStatus::AffectedChunksExceeded, EditStatus::ActiveChunksExceeded,
        EditStatus::CohortGeometryBytesExceeded, EditStatus::ResidentGeometryBytesExceeded,
        EditStatus::RenderBytesExceeded, EditStatus::RenderChunksExceeded}) {
        Require(GetEditStatusName(Status) == "LimitExceeded", "public limit status stays compatible");
        Require(!GetEditResourceName(Status).empty() && !GetEditStatusDiagnostic(Status).empty(),
            "resource limit has actionable stable category and diagnostic");
    }
    TestCompleteAndStale();
    TestOrderedStartup();
    TestDetachedPreparationSequencing();
    TestExactGeometryReuse();
    TestDenialAndCancellation();
    TestFieldAdmissionRollback();
    TestPollAfterLastReaderReleases();
    TestRetirementWhileJobsRun();
    TestPostCommitProviderFault();
    TestLogicalContentFollowsFieldCommit();
    TestAdjacentRetirement();
    TestAdjacentRetirement(BrickStorageMode::LosslessColumns);
    std::cout << "[Terrain:CoordinatorTests] Passed\n";
    return 0;
} catch (const std::exception &Error) {
    std::cerr << "[Terrain:CoordinatorTests] " << Error.what() << '\n';
    return 1;
}
