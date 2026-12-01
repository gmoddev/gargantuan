// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/TerrainRuntime.hpp"
#include "terrain/PhysicsStage.hpp"
#include "gargantuan/render/RenderProjection.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>

using namespace gargantuan;
using namespace gargantuan::terrain;

namespace {
    void Require(bool Value, const char *Message) {
        if (!Value) throw std::runtime_error(Message);
    }

    struct Fixture {
        Field Storage;
        PhysicsWorld Provider{PhysicsWorldConfig{}};
        std::unique_ptr<TerrainRuntime> Runtime{TerrainRuntime::Start(Storage, {31, 1}, Provider, true).value()};
        RenderProjection Projection;
        std::shared_ptr<const RenderState> LastRender;
        std::set<std::pair<int, int>> Regions;
        std::vector<double> ReadyMs;
        double MaximumSubmitUs{};
        double MaximumCommitPollUs{};
        std::size_t PeakFieldBytes{}, PeakRenderBytes{}, PeakCollisionChunks{}, PeakActiveChunks{};

        void Edit(std::vector<SampleWrite> Writes) {
            const auto Begin = std::chrono::steady_clock::now();
            const auto Ticket = Runtime->Submit(std::move(Writes));
            MaximumSubmitUs = std::max(MaximumSubmitUs,
                std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - Begin).count());
            Require(Ticket.has_value(), "region submission denied");
            const auto Deadline = Begin + std::chrono::seconds(5);
            bool Committed{};
            while (std::chrono::steady_clock::now() < Deadline && !Committed) {
                const auto PollBegin = std::chrono::steady_clock::now();
                const auto Receipts = Runtime->Poll();
                const auto PollUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - PollBegin).count();
                for (const auto &Receipt : Receipts) {
                    if (Receipt.Ticket != *Ticket) continue;
                    if (Receipt.Status != EditStatus::Committed)
                        std::cerr << "[Terrain:Residency] TerminalStatus=" << static_cast<int>(Receipt.Status) << '\n';
                    Require(Receipt.Status == EditStatus::Committed, "region commit denied");
                    MaximumCommitPollUs = std::max(MaximumCommitPollUs, PollUs);
                    Committed = true;
                }
                if (!Committed) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            Require(Committed, "region readiness timed out");
            ReadyMs.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Begin).count());
            Observe();
        }

        void Observe() {
            const auto Render = Runtime->CaptureRender();
            const auto Info = Runtime->GetEditResourceInfo();
            PeakFieldBytes = std::max(PeakFieldBytes, Storage.GetStats().OwnedBytes);
            PeakRenderBytes = std::max(PeakRenderBytes, Render ? Render->AdmissionBytes : 0);
            PeakCollisionChunks = std::max(PeakCollisionChunks, Runtime->GetPhysicsStage().GetBodyCount());
            PeakActiveChunks = std::max(PeakActiveChunks, Info.ActiveChunks);
        }

        static Sample Baseline(int X, int Y, int Z, int Shape) {
            const auto Height = Shape == 0 ? 8.0 : 8.0 + 3.0 * std::sin(X * 0.04) + 2.0 * std::cos(Z * 0.05);
            auto Density = (Y - Height) * 256;
            if (Shape == 2) {
                // A continuous cave through adjacent regions, below an intact roof.
                const auto Cave = 3.0 - std::hypot(Y - 3.0, Z - 14.0);
                Density = std::max(Density, Cave * 256);
            }
            const auto D = static_cast<std::int16_t>(std::clamp(Density, -1024.0, 1024.0));
            return {D, D < 0 ? static_cast<MaterialId>(X < 32 ? 3 : 5) : 0u};
        }

        void Region(int RX, int RZ, bool Clear, int Shape = 0) {
            for (int X = RX * 32; X <= RX * 32 + 16; X += 16)
                for (int Z = RZ * 32; Z <= RZ * 32 + 16; Z += 16)
                    for (int Y = -16; Y <= 48; Y += 16) {
                        std::vector<SampleWrite> Writes;
                        Writes.reserve(4096);
                        for (int PZ = Z; PZ < Z + 16; ++PZ)
                            for (int PY = Y; PY < Y + 16; ++PY)
                                for (int PX = X; PX < X + 16; ++PX)
                                    Writes.push_back({{PX, PY, PZ}, Clear ? AirSample : Baseline(PX, PY, PZ, Shape)});
                        Edit(std::move(Writes));
                    }
            if (Clear) Regions.erase({RX, RZ});
            else Regions.emplace(RX, RZ);
            CheckProjection();
        }

        void CheckProjection() {
            const auto Current = Runtime->CaptureRender();
            RenderPublication Publication;
            Publication.BaseId = Projection.GetLastPublicationId();
            Publication.Id = Publication.BaseId + 1;
            Publication.FullResync = Publication.BaseId == 0;
            Publication.Frame.ViewportWidth = 640;
            Publication.Frame.ViewportHeight = 360;
            AppendTerrainRenderState(Publication, LastRender, Current);
            static_cast<void>(Projection.Apply(Publication));
            Require(Projection.GetTerrainDraws().size() == (Current ? Current->Chunks.size() : 0),
                "render projection retains exactly current chunk draws");
            Require(Projection.GetMeshCount() == (Current ? Current->Chunks.size() : 0),
                "incremental render retirement leaves no obsolete mesh resources");
            LastRender = Current;
        }

        std::optional<float> Ground(float X, float Z) {
            const auto Result = Provider.Raycast({{X, 24.0f, Z}, {0.0f, -39.0f, 0.0f}, {}});
            Require(Result.Succeeded(), "native collision query unavailable");
            return Result.HasHit() ? std::optional(Result.Candidates.front().Position.y) : std::nullopt;
        }

        void Finish() {
            const auto Remaining = Regions;
            for (const auto &[X, Z] : Remaining) Region(X, Z, true);
            const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (Runtime->NeedsPoll() && std::chrono::steady_clock::now() < Deadline) {
                static_cast<void>(Runtime->Poll());
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            const auto Info = Runtime->GetEditResourceInfo();
            const auto Stats = Storage.GetStats();
            const auto Render = Runtime->CaptureRender();
            Require(!Runtime->NeedsPoll() && Info.ActiveChunks == 0 && Info.PendingEdits == 0 &&
                Info.RetainedVersionEntries == 0 && Info.ReclaimableFieldEntries == 0 &&
                Stats.Entries == 0 && Stats.OwnedBytes == 0 && (!Render || Render->Chunks.empty()),
                "complete retirement drains field, active owners and current render bindings");
            Require(Runtime->GetPhysicsStage().GetBodyCount() == 0 && Provider.GetCollisionResidency().ActiveResources == 0,
                "complete retirement drains actual native collision resources");
            CheckProjection();
        }

        void Report(const char *Name) {
            std::ranges::sort(ReadyMs);
            std::cout << "[Terrain:Residency] Case=" << Name << " Operations=" << ReadyMs.size()
                << " PeakFieldBytes=" << PeakFieldBytes << " PeakRenderBytes=" << PeakRenderBytes
                << " PeakCollisionChunks=" << PeakCollisionChunks << " PeakActiveChunks=" << PeakActiveChunks
                << " ReadyP50Ms=" << ReadyMs[ReadyMs.size() / 2]
                << " ReadyP95Ms=" << ReadyMs[ReadyMs.size() * 95 / 100]
                << " ReadyMaxMs=" << ReadyMs.back() << " SubmitMaxUs=" << MaximumSubmitUs
                << " CommitPollMaxUs=" << MaximumCommitPollUs << '\n';
        }
    };

    void Boundaries(int Shape) {
        Fixture F;
        for (int X = -1; X <= 1; ++X)
            for (int Z = -1; Z <= 1; ++Z) F.Region(X, Z, false, Shape);
        const auto Neighbor = F.Storage.Read({32, 7, 16}).value();
        const auto Before = F.Ground(32.25f, 16.25f);
        Require(Before.has_value(), "retained region has native collision");
        // Partial clear on a corner, then restore, while all eight neighbors remain.
        F.Edit({{{0, 7, 0}, AirSample}});
        F.Edit({{{0, 7, 0}, Fixture::Baseline(0, 7, 0, Shape)}});
        for (int Cycle = 0; Cycle < 3; ++Cycle) {
            F.Region(0, 0, true, Shape);
            for (const auto &[RX, RZ] : F.Regions)
                for (int Z = RZ * 32; Z < RZ * 32 + 32; ++Z)
                    for (int Y = -16; Y < 64; ++Y)
                        for (int X = RX * 32; X < RX * 32 + 32; ++X)
                            Require(F.Storage.Read({X, Y, Z}).value() == Fixture::Baseline(X, Y, Z, Shape),
                                "all retained neighbor density and material samples remain exact");
            Require(F.Storage.Read({16, 7, 16}).value() == AirSample &&
                F.Storage.Read({32, 7, 16}).value() == Neighbor, "retained density/material ownership unchanged");
            Require(!F.Ground(16.25f, 16.25f), "cleared interior has no stale native collision");
            const auto After = F.Ground(32.25f, 16.25f);
            Require(After && std::abs(*Before - *After) < 0.001f, "retained boundary collision unchanged");
            F.CheckProjection();
            F.Region(0, 0, false, Shape);
            Require(F.Ground(16.25f, 16.25f).has_value(), "readmission restores native collision");
        }
        F.Finish();
        F.Report(Shape == 0 ? "FlatEightNeighbors" : Shape == 1 ? "SlopesEightNeighbors" : "CaveEightNeighbors");
    }

    void MovingWindow() {
        Fixture F;
        for (int X = -1; X <= 1; ++X) F.Region(X, 0, false);
        std::size_t Steps{};
        const auto Move = [&](int Center) {
            for (int X = Center - 1; X <= Center + 1; ++X)
                if (!F.Regions.contains({X, 0})) F.Region(X, 0, false);
            const auto Current = F.Regions;
            for (const auto &[X, Z] : Current)
                if (std::abs(X - Center) > 1) F.Region(X, Z, true);
            const auto Info = F.Runtime->GetEditResourceInfo();
            const auto Stats = F.Storage.GetStats();
            Require(F.Regions.size() == 3 && Stats.MaterializedPages <= 9 && Info.ActiveChunks <= 32,
                "moving window reuses bounded source pages and derived owners");
            Require(F.Ground(Center * 32.0f + 16.25f, 16.25f).has_value(), "current native collision ready");
            if (++Steps % 32 == 0)
                std::cout << "[Terrain:Window] Center=" << Center << " Steps=" << Steps << " FieldBytes=" << Stats.OwnedBytes
                    << " FieldEntries=" << Stats.Entries << " Active=" << Info.ActiveChunks
                    << " RenderBytes=" << F.Runtime->CaptureRender()->AdmissionBytes
                    << " Collision=" << F.Runtime->GetPhysicsStage().GetBodyCount()
                    << " Pending=" << Info.PendingEdits << " Reclaimable=" << Info.ReclaimableFieldEntries
                    << " Retained=" << Info.RetainedVersionEntries << '\n';
        };
        for (int X = 1; X <= 64; ++X) Move(X);
        for (int X = 63; X >= -64; --X) Move(X);
        for (int X = -63; X <= 0; ++X) Move(X);
        F.CheckProjection();
        F.Finish();
        F.Report("MovingWindow8192m");
    }
}

int main(int Argc, char **Argv) try {
    if (Argc == 2 && std::string_view(Argv[1]) == "--moving-window") MovingWindow();
    else for (int Shape = 0; Shape < 3; ++Shape) Boundaries(Shape);
    return 0;
} catch (const std::exception &Error) {
    std::cerr << "[Terrain:Residency] " << Error.what() << '\n';
    return 1;
}
