// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/terrain/ExteriorHeightArchive.hpp"
#include "gargantuan/terrain/RegionSource.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "terrain/ScenePersistence.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::terrain;
	using Bytes = std::vector<std::uint8_t>;
	void Require(bool Value, const char *Detail) {
		if (!Value) throw std::runtime_error(Detail);
	}
	template <class T, class E> T Take(std::expected<T, E> Value) {
		Require(Value.has_value(), "expected baked project/package operation success");
		return std::move(*Value);
	}
	Bytes Read(const std::filesystem::path &Path) {
		std::ifstream In(Path, std::ios::binary);
		Require(bool(In), "fixture artifact read failed");
		return {std::istreambuf_iterator<char>(In), std::istreambuf_iterator<char>()};
	}
	void Write(const std::filesystem::path &Path, std::span<const std::uint8_t> Data) {
		std::ofstream Out(Path, std::ios::binary | std::ios::trunc);
		Out.write(reinterpret_cast<const char *>(Data.data()), Data.size());
		Require(bool(Out), "fixture artifact write failed");
	}
	std::shared_ptr<Terrain> TerrainValue(const std::shared_ptr<DataModel> &World) {
		const auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		Require(bool(Space), "fixture Workspace missing");
		return Space->GetTerrain();
	}
	AssetContentId Digest(std::uint8_t Value) {
		return AssetContentId::Hash(std::array{Value});
	}
	struct Fixture {
		ProjectId Project;
		AssetContentId Canonical, Visual, Manifest;
		ExteriorHeightDefinition Descriptor;
		std::array<ExteriorHeightRequest, 2> Requests;
		std::array<AssetContentId, 2> Patches;
		ExteriorHeightPayload Payload;
	};
	Fixture CreateProject(const std::filesystem::path &Root) {
		Require(!std::filesystem::exists(Root), "baked project fixture destination already exists");
		std::filesystem::create_directories(Root);
		DiskFilesystem Filesystem(Root);
		auto ProjectValue = Project::fromInit(&Filesystem, "Baked exterior archive lifecycle");
		auto World = ProjectValue.DeserializeGame();
		World->InitializeLoadedProjectRevision();
		// A real authored density/material source remains separate from derived
		// height archive bytes. Neither is materialized in the reopened runtime Field.
		Field Storage;
		for (const ChunkKey Key : std::array{ChunkKey{0, 0, 0}, ChunkKey{4, 0, 0}}) {
			std::vector<SampleWrite> Writes;
			Writes.reserve(32 * 32 * 32);
			for (int Z = 0; Z < 32; ++Z)
				for (int Y = 0; Y < 32; ++Y)
					for (int X = 0; X < 32; ++X) {
						const auto D = std::int16_t(std::clamp(Y * 256 - 5184, -1024, 1024));
						Writes.push_back({{Key.X * 32 + X, Y, Z}, {D, D >= 0 ? 0u : Y < 15 ? 3u : Y < 19 ? 2u : 7u}});
					}
			Take(Storage.Commit(Take(Field::Prepare(Take(Storage.Capture(std::array{Key})), Writes))));
		}
		const auto BaselineCapture = Take(
			CaptureTerrain(Storage, ProjectValue.Identity, GetTerrainDatasetId(ProjectValue.Identity))
		);
		const auto *Manifest = FindTerrainArtifact(
			BaselineCapture.Artifacts, {TerrainArtifactPurpose::Manifest, BaselineCapture.ManifestDigest}
		);
		Require(Manifest && Manifest->Bytes, "canonical fixture manifest missing");
		const auto Baseline = Take(
			DecodeTerrainManifest(*Manifest->Bytes, ProjectValue.Identity, GetTerrainDatasetId(ProjectValue.Identity))
		);
		auto Files = std::make_shared<std::map<TerrainArtifactId, Bytes>>();
		for (const auto &Artifact : BaselineCapture.Artifacts)
			Files->emplace(Artifact.Id, *Artifact.Bytes);
		const TerrainArtifactReader Reader =
			[Files](const TerrainArtifactId &Id, std::size_t Maximum) -> std::expected<Bytes, TerrainPersistenceError> {
			const auto It = Files->find(Id);
			if (It == Files->end()) return std::unexpected(TerrainPersistenceError::MissingArtifact);
			if (It->second.size() > Maximum) return std::unexpected(TerrainPersistenceError::LimitExceeded);
			return It->second;
		};
		auto Source = Take(
			RegionSource::Create(
				{RegionSourceKind::Authored,
				 {},
				 "baked-map",
				 "map-v1",
				 {},
				 {},
				 GetDefaultTerrainMaterialContract().ToString()},
				Baseline,
				Reader
			)
		);
		Fixture Result;
		Result.Project = ProjectValue.Identity;
		Result.Canonical = Source->GetBinding();
		Result.Descriptor = {
			ExteriorHeightProvider::Baked, "baked-exterior-v1", -256, -256, 256, 256, -16, 64, .25, 1, 0, 1, Digest(1)
		};
		Result.Payload.Cells.fill(1);
		Result.Payload.MaximumError = .25;
		for (auto &Node : Result.Payload.Nodes)
			Node = {20.25, 7};
		ExteriorHeightArchive Archive{
			Result.Canonical, Take(BindExteriorHeightArchive(Result.Canonical, {}, Result.Descriptor)), {}
		};
		for (unsigned I = 0; I < 2; ++I) {
			const ExteriorHeightKey Key{I ? 4 : 0, 0, 0};
			auto Patch = Take(EncodeExteriorHeightPatch(Key, Result.Payload));
			Result.Patches[I] = AssetContentId::Hash(Patch);
			Files->emplace(
				TerrainArtifactId{TerrainArtifactPurpose::ExteriorPatch, Result.Patches[I]}, std::move(Patch)
			);
			Archive.Entries.push_back({Key, Result.Patches[I]});
		}
		auto Index = Take(EncodeExteriorHeightArchive(Archive));
		Result.Manifest = AssetContentId::Hash(Index);
		Result.Descriptor.Manifest = Result.Manifest;
		Files->emplace(TerrainArtifactId{TerrainArtifactPurpose::ExteriorManifest, Result.Manifest}, std::move(Index));
		Result.Visual = Take(Source->ConfigureExteriorHeight(Result.Descriptor));
		for (unsigned I = 0; I < 2; ++I)
			Result.Requests[I] = {
				{I ? 4 : 0, 0, 0}, Result.Canonical, Result.Visual, Digest(2), 0x100000011ULL, 0x200000009ULL + I
			};
		const auto Space = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		Space->RestoreTerrainField(std::make_unique<Field>(), Source);
		const auto Snapshot = ProjectValue.CaptureGame(World, World->GetAuthoritativeRevision());
		Require(
			Snapshot.Terrain && Snapshot.Terrain->Artifacts.size() == 7,
			"project capture omitted canonical or exterior transitive artifacts"
		);
		// All archive paths are created by the ordinary Project persistence path;
		// the fixture never manually writes a .ghm/.ghp before this operation.
		ProjectValue.PersistGameAtomically(Snapshot);
		for (const auto Purpose : {TerrainArtifactPurpose::ExteriorManifest, TerrainArtifactPurpose::ExteriorPatch}) {
			const auto Id = Purpose == TerrainArtifactPurpose::ExteriorManifest ? Result.Manifest : Result.Patches[1];
			Require(
				std::filesystem::is_regular_file(Root / *GetTerrainArtifactPath({Purpose, Id})),
				"ordinary Project persistence omitted confined exterior path"
			);
		}
		World->Destroy();
		return Result;
	}
	void CheckSource(const std::shared_ptr<DataModel> &World, const Fixture &Expected) {
		const auto T = TerrainValue(World);
		const auto Source = T->GetRegionSource();
		Require(
			Source && Source->GetDefinition().Kind == RegionSourceKind::Authored &&
				Source->GetBinding() == Expected.Canonical && Source->GetRevision() == 1 &&
				Source->GetExteriorHeight() == Expected.Descriptor &&
				Source->GetExteriorHeightBinding() == Expected.Visual,
			"canonical or derived source identity changed across lifecycle"
		);
		Require(
			T->GetField().GetStats().MaterializedPages == 0, "archive lifecycle materialized authoritative far Terrain"
		);
		const std::array<MaterialId, 1> Materials{7};
		for (const auto &Request : Expected.Requests) {
			const auto Frame = Take(Source->ReadExteriorHeight(Request));
			const auto Payload = Take(DecodeExteriorHeight(Frame, Request, Expected.Descriptor, {}, Materials));
			Require(
				Payload.Nodes == Expected.Payload.Nodes && Payload.Cells == Expected.Payload.Cells &&
					Payload.MaximumError == Expected.Payload.MaximumError,
				"baked nonresident request changed exact numerical payload"
			);
		}
		Require(
			Take(Source->ReadAuthored({4, 0, 0})).Bytes != nullptr,
			"canonical authored leaf disappeared behind height sidecar"
		);
		Require(T->GetField().GetStats().MaterializedPages == 0, "immutable source read granted physical residency");
	}
	void Run(const std::filesystem::path &Root, const std::filesystem::path &Runtime) {
		Require(Root.is_absolute() && !std::filesystem::exists(Root), "fixture root must be fresh and absolute");
		std::filesystem::create_directories(Root);
		const auto Origin = Root / "Project", Output = Root / "Package", Relocated = Root / "RelocatedPackage";
		const auto Expected = CreateProject(Origin);
		DiskFilesystem Filesystem(Origin);
		auto ProjectValue = Project::fromExisting(&Filesystem);
		auto World = ProjectValue.DeserializeGame();
		CheckSource(World, Expected);
		World->InitializeLoadedProjectRevision();
		const auto ProjectPatch = Origin /
								  *GetTerrainArtifactPath({TerrainArtifactPurpose::ExteriorPatch, Expected.Patches[1]});
		const auto ProjectBytes = Read(ProjectPatch);
		const auto HeldProject = ProjectPatch.string() + ".held";
		std::filesystem::rename(ProjectPatch, HeldProject);
		Require(
			!TerrainValue(World)->GetRegionSource()->ReadExteriorHeight(Expected.Requests[1]),
			"missing project leaf became successful air"
		);
		bool SaveDenied{};
		try {
			(void)ProjectValue.CaptureGame(World, World->GetAuthoritativeRevision());
		} catch (const std::exception &) {
			SaveDenied = true;
		}
		Require(SaveDenied, "project capture silently omitted a missing nonresident archive leaf");
		std::filesystem::rename(HeldProject, ProjectPatch);
		auto Corrupt = ProjectBytes;
		Corrupt[40] ^= 1;
		Write(ProjectPatch, Corrupt);
		Require(
			!TerrainValue(World)->GetRegionSource()->ReadExteriorHeight(Expected.Requests[1]),
			"corrupt project leaf passed content verification"
		);
		SaveDenied = false;
		try {
			(void)ProjectValue.CaptureGame(World, World->GetAuthoritativeRevision());
		} catch (const std::exception &) {
			SaveDenied = true;
		}
		Require(SaveDenied, "project capture accepted corrupt archive bytes");
		Write(ProjectPatch, ProjectBytes);
		CheckSource(World, Expected);
		const auto Revision = World->GetAuthoritativeRevision();
		const auto Payload = PackageBuilder::Capture(ProjectValue, World, Revision, Revision);
		const auto Built = PackageBuilder::Build(
			{.Payload = Payload, .RuntimeDistributionRoot = Runtime, .OutputDirectory = Output, .ReleaseMode = PackageReleaseMode::Source}
		);
		if (!Built.Ok)
			for (const auto &D : Built.Diagnostics)
				std::cerr << D.Code << ": " << D.Message << " [" << D.Item << "]\n";
		Require(Built.Ok, "source-backed baked exterior package build failed");
		World->Destroy();
		World.reset();
		// Both known paths are direct descendants of this fresh fixture. Relocation
		// must not depend on the original project or the old package absolute path.
		Require(
			Output.parent_path() == Root && Relocated.parent_path() == Root, "package relocation escaped fixture root"
		);
		std::filesystem::rename(Output, Relocated);
		Require(Origin.parent_path() == Root, "project retirement escaped fixture root");
		std::filesystem::rename(Origin, Root / "RetiredProject");
		std::vector<PackageDiagnostic> Diagnostics;
		auto Loaded = PackageBuilder::Load(Relocated, Diagnostics);
		Require(bool(Loaded), "relocated package inspection rejected valid baked closure");
		Require(
			std::ranges::none_of(
				Loaded->TerrainArtifacts,
				[](const auto &A) {
					return A.Id.Purpose == TerrainArtifactPurpose::Chunk ||
						   A.Id.Purpose == TerrainArtifactPurpose::ExteriorPatch;
				}
			),
			"package eagerly retained all canonical/exterior numerical leaves"
		);
		auto Installed = PackageBuilder::LoadWorld(*Loaded, Relocated);
		Loaded.reset();
		CheckSource(Installed, Expected);
		const auto Source = TerrainValue(Installed)->GetRegionSource();
		const auto Patch = Relocated / "content" /
						   *GetTerrainArtifactPath({TerrainArtifactPurpose::ExteriorPatch, Expected.Patches[1]});
		const auto BytesBefore = Read(Patch);
		const auto Held = Patch.string() + ".held";
		std::filesystem::rename(Patch, Held);
		Require(
			!Source->ReadExteriorHeight(Expected.Requests[1]) && !Source->VerifyExteriorHeightArchive(),
			"owning relocated reader accepted a missing nonresident patch"
		);
		Diagnostics.clear();
		Require(
			!PackageBuilder::Load(Relocated, Diagnostics), "package inspection admitted incomplete exterior closure"
		);
		std::filesystem::rename(Held, Patch);
		Corrupt = BytesBefore;
		Corrupt[40] ^= 1;
		Write(Patch, Corrupt);
		Require(
			!Source->ReadExteriorHeight(Expected.Requests[1]) && !Source->VerifyExteriorHeightArchive(),
			"owning relocated reader accepted a corrupt patch"
		);
		Diagnostics.clear();
		Require(!PackageBuilder::Load(Relocated, Diagnostics), "package inspection admitted corrupt exterior closure");
		Write(Patch, BytesBefore);
		CheckSource(Installed, Expected);
		Diagnostics.clear();
		Require(
			bool(PackageBuilder::Load(Relocated, Diagnostics)),
			"restored exact archive bytes did not recover package inspection"
		);
		Installed->Destroy();
		std::cout << "[Terrain:ExteriorProjectPackage] PASS persisted paths, source identities, save/reopen, relocated "
					 "package, payload-retired reader, missing/corrupt failclosed; no gameplay/physical qualification "
					 "Fixture="
				  << Paths::ToUtf8(Root) << '\n';
	}
}
int main(int Argc, char **Argv) try {
	BootstrapNativeRuntimeSchema();
	auto Runtime = Paths::GetExecutableDirectory() / "RuntimeDistribution";
	auto Root = std::filesystem::temp_directory_path() / ("GHEP-" + ProjectId::New().ToString().substr(0, 8));
	if (Argc == 5 && std::string_view(Argv[1]) == "--runtime" && std::string_view(Argv[3]) == "--fixture") {
		Runtime = std::filesystem::absolute(std::filesystem::u8path(Argv[2]));
		Root = std::filesystem::absolute(std::filesystem::u8path(Argv[4]));
	} else
		Require(Argc == 1, "expected --runtime Directory --fixture FreshDirectory");
	Run(Root, Runtime);
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Terrain:ExteriorProjectPackage] " << Error.what() << '\n';
	return 1;
}
