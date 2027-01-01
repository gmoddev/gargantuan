// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/ScenePersistence.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    void Require(bool Value, const char *Detail) { if (!Value) throw std::runtime_error(Detail); }
    template<class T, class E> T Take(std::expected<T, E> Value) {
        Require(Value.has_value(), "authored-source operation rejected"); return std::move(*Value);
    }
    std::string ReadFixture(const std::filesystem::path &Path) {
        std::ifstream Input(Path, std::ios::binary); Require(bool(Input), "fixture read failed");
        return {std::istreambuf_iterator<char>(Input), std::istreambuf_iterator<char>()};
    }
    void Write(const std::filesystem::path &Path, std::span<const std::uint8_t> Bytes) {
        std::filesystem::create_directories(Path.parent_path());
        std::ofstream Output(Path, std::ios::binary); Output.write(reinterpret_cast<const char *>(Bytes.data()), Bytes.size());
        Require(bool(Output), "fixture write failed");
    }
    void BuildFixture(const std::filesystem::path &Root) {
        Require(!std::filesystem::exists(Root), "authored fixture destination already exists");
        std::filesystem::create_directories(Root);
        DiskFilesystem Filesystem(Root); auto ProjectValue = Project::fromInit(&Filesystem, "Source-backed authored landmarks");
        auto World = ProjectValue.DeserializeGame();
        auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
        auto Storage = std::make_unique<Field>();
        for (int Index = 0; Index < 513; ++Index) {
            const ChunkKey Key{Index * 4, 0, 0}; std::vector<SampleWrite> Writes;
            // Landmark silhouettes have different heights and materials; their
            // sparse gaps ensure they are not all simultaneously resident.
            for (int Y = 2; Y < 4 + Index % 7; ++Y)
                for (int Z = 3; Z < 6; ++Z) for (int X = 3; X < 6; ++X)
                    Writes.push_back({{Key.X * 32 + X, Y, Z}, {-1024, static_cast<MaterialId>(Index + 1)}});
            Take(Storage->Commit(Take(Field::Prepare(Take(Storage->Capture(std::array{Key})), Writes))));
        }
        const auto Capture = Take(CaptureTerrain(*Storage, ProjectValue.Identity, GetTerrainDatasetId(ProjectValue.Identity)));
        Space->RestoreTerrainField(std::move(Storage));
        for (const auto &Artifact : Capture.Artifacts) Write(Root / *GetTerrainArtifactPath(Artifact.Id), *Artifact.Bytes);
        std::shared_ptr<Instance> InstanceRoot = World;
        const auto Scene = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, InstanceRoot, Capture.ManifestDigest);
        Write(ProjectValue.InstanceFilePath, std::span(reinterpret_cast<const std::uint8_t *>(Scene.data()), Scene.size()));
        World->Destroy();
    }
}
int main(int Argc, char **Argv) try {
    BootstrapNativeRuntimeSchema();
    const auto Root = Argc == 3 && std::string_view(Argv[1]) == "--write-project"
        ? std::filesystem::absolute(std::filesystem::u8path(Argv[2]))
        : std::filesystem::temp_directory_path() / ("GSA-" + ProjectId::New().ToString().substr(0, 8));
    BuildFixture(Root);
    DiskFilesystem Filesystem(Root); auto ProjectValue = Project::fromExisting(&Filesystem);
    const auto OriginalScene = ReadFixture(ProjectValue.InstanceFilePath);
    bool LegacyDenied{}; try { (void)ProjectValue.PrepareGameLoad(); } catch (...) { LegacyDenied = true; }
    Require(LegacyDenied, "large authored fixture bypassed legacy startup ceiling");
    auto World = ProjectValue.LoadAuthoredTerrainSource("AuthoredMap", "landmarks-v1");
    const auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
    Require(Space->GetTerrain()->GetField().GetStats().MaterializedPages == 0 &&
        Space->GetTerrain()->GetRegionSource()->GetBaseline().Chunks.size() == 513,
        "offline creator conversion materialized or truncated the large authored map");
    const auto Room = std::make_shared<SpatialRegion>(); Room->SetName("SourceRoom"); Room->SetArchivable(true); Room->SetParent(Space);
    (void)Room->GetTerrain();
    auto Wrong = Take(RegionSource::Create({RegionSourceKind::Authored, GridSpec{-1}, "Room", "room-v1", {}, {},
        GetDefaultTerrainMaterialContract().ToString()}, TerrainManifest{ProjectValue.Identity, {3, 4}, GridSpec{-1}, {}}));
    bool MismatchDenied{};
    try { Room->RestoreTerrainField(std::make_unique<Field>(), Wrong); } catch (const std::invalid_argument &) { MismatchDenied = true; }
    Require(MismatchDenied && !Room->GetTerrain()->GetRegionSource(), "wrong source/Field lattice mutated the owner");
    auto RoomSource = Take(RegionSource::Create({RegionSourceKind::Authored, {}, "Room", "room-v1", {}, {},
        GetDefaultTerrainMaterialContract().ToString()}, TerrainManifest{ProjectValue.Identity, {3, 4}, {}, {}}));
    Room->RestoreTerrainField(std::make_unique<Field>(), RoomSource);
    bool CloneDenied{}; try { (void)Room->Clone(); } catch (const std::exception &) { CloneDenied = true; }
    Require(CloneDenied, "unloaded source domain cloned as empty or reused a logical source slot");
    std::shared_ptr<Instance> RawRoot = World; bool MissingBindingDenied{};
    try { (void)InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, RawRoot); }
    catch (const std::exception &) { MissingBindingDenied = true; }
    Require(MissingBindingDenied, "raw serialization silently omitted a logical source with an empty Field");
    const auto Export = Root / "SourceBacked.gasp";
    ProjectValue.ExportGasPlace(World, Export, {});
    Require(ReadFixture(ProjectValue.InstanceFilePath) == OriginalScene, "source export replaced the preserved original scene");
    const auto Bytes = ReadFixture(Export);
    const auto Document = Take(Gas::Decode(std::span(reinterpret_cast<const std::uint8_t *>(Bytes.data()), Bytes.size())));
    auto Reopened = ProjectValue.LoadGasPlace(Document);
    auto ReopenedSpace = std::dynamic_pointer_cast<Workspace>(Reopened->GetService("Workspace"));
    Require(ReopenedSpace->GetTerrain()->GetRegionSource()->GetBaseline().Chunks.size() == 513 &&
        ReopenedSpace->GetTerrain()->GetField().GetStats().MaterializedPages == 0, "GAS source export did not reopen lazily");
    if (Argc == 3) {
        std::cout << "[Terrain:SourceAuthoring] Fixture=" << Paths::ToUtf8(Root) << " Leaves=513 ResidentPages=0\n";
        World->Destroy(); Reopened->Destroy(); return 0;
    }
    Reopened->InitializeLoadedProjectRevision();
    const auto Payload = PackageBuilder::Capture(ProjectValue, Reopened, Reopened->GetAuthoritativeRevision(), Reopened->GetAuthoritativeRevision());
    const auto Output = Root / "Package";
    const auto Result = PackageBuilder::Build({.Payload = Payload,
        .RuntimeDistributionRoot = Paths::GetExecutableDirectory() / "RuntimeDistribution", .OutputDirectory = Output, .ReleaseMode = PackageReleaseMode::Source});
    if (!Result.Ok) for (const auto &Diagnostic : Result.Diagnostics) std::cerr << Diagnostic.Code << ": " << Diagnostic.Message << " [" << Diagnostic.Item << "]\n";
    Require(Result.Ok, "complete source-backed authored package did not build");
    std::vector<PackageDiagnostic> Diagnostics;
    auto Loaded = PackageBuilder::Load(Output, Diagnostics); Require(bool(Loaded), "authored source package admission failed");
    const auto Retained = std::ranges::count_if(Loaded->TerrainArtifacts,
        [](const auto &Artifact) { return Artifact.Id.Purpose == TerrainArtifactPurpose::Chunk; });
    Require(Retained == 0, "runtime payload eagerly retained complete authored sample leaves");
    auto Installed = PackageBuilder::LoadWorld(*Loaded, Output);
    const auto InstalledSpace = std::dynamic_pointer_cast<Workspace>(Installed->GetService("Workspace"));
    const auto Source = InstalledSpace->GetTerrain()->GetRegionSource();
    Loaded.reset(); // Deferred reader must not borrow the transient payload.
    Require(Source && Take(Source->ReadAuthored({2048, 0, 0})).Bytes &&
        InstalledSpace->GetTerrain()->GetField().GetStats().MaterializedPages == 0,
        "owning confined installed source reader did not survive payload retirement");
    const auto StaleShell = InstalledSpace->GetTerrain();
    std::dynamic_pointer_cast<Players>(Installed->GetService("Players"))->SetDefaultControllerEnabled(false);
    {
        HeadlessRenderer Renderer(Vector2(64.f, 64.f));
        Engine Runtime(Installed, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false, .Persistence = MakeMemoryPersistenceProvider()});
        Runtime.ProcessService->Alive = true;
        const auto Requested = InstalledSpace->RequestSpatialCollision({Installed->GetObjectId(), 1},
            {{65536.f, 0.f, 0.f}, {65550.f, 16.f, 16.f}}, {}, SpatialDemandPriority::Interactive, std::chrono::seconds(30), SpatialResidencyClock::now());
        Require(bool(Requested), "native authored-map demand was denied");
        const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while ((*Requested)->GetStatus(SpatialResidencyClock::now()).Collision != SpatialCollisionCondition::Ready && std::chrono::steady_clock::now() < Deadline) {
            Runtime.Step(); std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require((*Requested)->GetStatus(SpatialResidencyClock::now()).Collision == SpatialCollisionCondition::Ready &&
            InstalledSpace->GetTerrain()->GetField().GetStats().MaterializedPages == 1,
            "installed authored source did not partially materialize its distant landmark");
        RaycastParams Params; Params.IncludeTerrain = true;
        const auto Hit = InstalledSpace->ResolveRaycast({65540.f, 12.f, 4.f}, {0.f, -12.f, 0.f}, Params);
        Require(Hit.Succeeded() && Hit.HasHit(), "partially materialized authored landmark lacks native collision");
        (*Requested)->Release(); Runtime.Destroy();
    }
    Require(!StaleShell->GetRegionSource(), "destroyed Terrain shell retained the complete logical source graph");
    const auto MissingPath = Output / "content" / *GetTerrainArtifactPath(
        {TerrainArtifactPurpose::Chunk, AssetContentId{Source->GetBaseline().Chunks.back().Digest.Bytes}});
    std::filesystem::rename(MissingPath, MissingPath.string() + ".held");
    Require(!Source->ReadAuthored({2048, 0, 0}), "missing source artifact became successful air");
    Require(!PackageBuilder::Load(Output, Diagnostics), "package admitted an incomplete source closure");
    Installed->Destroy(); Reopened->Destroy(); World->Destroy();
    // Preserve the native fixture path for diagnosis; no broad filesystem cleanup.
    std::cout << "[Terrain:SourceAuthoringTests] Passed Leaves=513 RetainedBaselineChunks=0 Fixture=" << Paths::ToUtf8(Root) << '\n';
    return 0;
} catch (const std::exception &Error) { std::cerr << "[Terrain:SourceAuthoringTests] " << Error.what() << '\n'; return 1; }
