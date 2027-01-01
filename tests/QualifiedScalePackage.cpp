#include "ContentScaleGameplay.hpp"

#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

#include <SDL3/SDL.h>
#ifdef _WIN32
#include <Windows.h>
#endif
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <nlohmann/json.hpp>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
	using namespace gargantuan;
	namespace Filesystem = std::filesystem;

	constexpr std::size_t QualifiedScaleObjects = 512;
	constexpr std::size_t QualifiedScaleBytes = 273'032;
	constexpr std::string_view QualifiedScaleDigest =
		"c4f5af6f55981de25acc92e9b6ac7247c8e35b67b6e047519b5d59d35d5ec5f0";
	constexpr std::string_view QualifiedSourceManifestDigest =
		"d2d32c7d7e5ae93ea0693caa05e66c87c0f70e96047fa858619e44b1d3ef41a6";
	constexpr std::uint32_t QualifiedProducerPlayerId = 1;

	void Require(bool Condition, std::string_view Message) {
		if (!Condition) throw std::runtime_error(std::string(Message));
	}

	std::string ReadText(const Filesystem::path &Path) {
		std::ifstream Input(Path, std::ios::binary);
		if (!Input) throw std::runtime_error("Could not open scale package input");
		return {std::istreambuf_iterator<char>(Input), std::istreambuf_iterator<char>()};
	}

	void WriteText(const Filesystem::path &Path, std::string_view Value) {
		std::ofstream Output(Path, std::ios::binary | std::ios::trunc);
		Output.write(Value.data(), static_cast<std::streamsize>(Value.size()));
		Require(static_cast<bool>(Output), "Could not write pinned scale fixture");
	}

	void CheckPinnedScaleSemantics(std::string_view Encoded) {
		std::istringstream Input{std::string(Encoded)};
		auto Loaded = InstanceSerialization::DeserializeDetached(
			InstanceSerialization::InstanceFormat::Json, Input);
		auto Root = Loaded.Ok ? std::dynamic_pointer_cast<Folder>(Loaded.Instance) : nullptr;
		Require(Root && Loaded.FormatVersion == 4 && Loaded.ObjectsDecoded == QualifiedScaleObjects &&
			Root->GetName() == test::ScaleRootName,
			"Pinned scale fixture is incompatible with the active Instance schema");
		const auto Children = Root->GetChildren();
		Require(Children.size() + 1 == QualifiedScaleObjects,
			"Pinned scale fixture changed its qualified object count");
		for (std::size_t Index = 1; Index < QualifiedScaleObjects; ++Index) {
			auto PartValue = std::dynamic_pointer_cast<Part>(Children[Index - 1]);
			Require(PartValue && PartValue->GetName() == "ContentScalePart" + std::to_string(Index) &&
				PartValue->GetAnchored() && !PartValue->GetCanCollide() && PartValue->GetCanTouch() &&
				PartValue->GetSize() == glm::vec3(2.0f, 1.0f, 3.0f) &&
				PartValue->GetCFrame().Position == glm::vec3(
					static_cast<float>(Index % 32), 2.0f, static_cast<float>(Index / 32)) &&
				!PartValue->GetKinematic() && PartValue->GetCollisionGroup() == 0 &&
				PartValue->GetCollisionMask() == 65535 && PartValue->GetLinearDamping() == 0.0f &&
				PartValue->GetAngularDamping() == 0.0f && PartValue->GetGravityScale() == 1.0f &&
				PartValue->GetSleepEnabled() && !PartValue->GetMovingBodyCCD(),
				"Pinned scale fixture changed authored values or current default controls");
		}
	}

	struct PinnedScaleFixture {
		PackageContentEntry Entry;
		std::string Payload;
		std::string Manifest;
	};

	PinnedScaleFixture ReadPinnedScaleFixture() {
		const auto Pinned = Filesystem::path(GARGANTUAN_QUALIFIED_SCALE_FIXTURE_ROOT);
		auto SourceBytes = ReadText(Pinned / "scale.instance.json");
		auto SourceManifestText = ReadText(Pinned / "content.manifest.json");
		const auto ExpectedDigest = AssetContentId::Parse(QualifiedScaleDigest);
		const auto ExpectedManifestDigest = AssetContentId::Parse(QualifiedSourceManifestDigest);
		Require(ExpectedDigest && ExpectedManifestDigest && SourceBytes.size() == QualifiedScaleBytes &&
			AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(SourceBytes.data()),
				SourceBytes.size())) == *ExpectedDigest &&
			AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(SourceManifestText.data()),
				SourceManifestText.size())) == *ExpectedManifestDigest,
			"Pinned Foundation 3L scale fixture digest or byte count differs from acceptance");
		CheckPinnedScaleSemantics(SourceBytes);
		auto SourceManifest = ParsePackageContentManifest(SourceManifestText);
		Require(SourceManifest.has_value() && SourceManifest->Entries.size() == 1,
			"Canonical scale fixture did not produce one content unit");
		const auto &SourceEntry = SourceManifest->Entries.front();
		Require(SourceManifest->InstanceSchemaVersion == 4 &&
			SourceManifest->Package.Project == *ProjectId::Parse("0123456789abcdef0123456789abcdef") &&
			SourceManifest->Package.PackageVersion == 17 && SourceEntry.Key == test::ScaleContentKey &&
			SourceEntry.BlobReference == "content/regions/scale.instance.json" &&
			SourceEntry.ObjectCount == QualifiedScaleObjects && SourceEntry.Digest == *ExpectedDigest &&
			SourceEntry.CompressedBytes == QualifiedScaleBytes &&
			SourceEntry.UncompressedBytes == QualifiedScaleBytes &&
			SourceEntry.Dependencies.empty() && SourceEntry.PackageSpaceKey == "default" &&
			SourceEntry.Flags == PackageContentFlags::ImmutableBaseline,
			"Canonical scale fixture differs from the qualified 512-object/273032-byte unit");
		return {SourceEntry, std::move(SourceBytes), std::move(SourceManifestText)};
	}

	bool HasError(const std::vector<PackageDiagnostic> &Diagnostics) {
		return std::ranges::any_of(Diagnostics, [](const auto &Diagnostic) {
			return Diagnostic.Severity == PackageDiagnosticSeverity::Error;
		});
	}

	PackageContentManifest CheckPackage(const Filesystem::path &Root, const GamePayload::ContentUnit &Expected) {
		Require(!HasError(PackageBuilder::Validate(Root)), "Qualified scale package validation failed");
		std::vector<PackageDiagnostic> Diagnostics;
		auto Loaded = PackageBuilder::Load(Root, Diagnostics);
		Require(Loaded.has_value() && !HasError(Diagnostics), "Qualified scale package could not be loaded");
		const auto ManifestText = ReadText(Root / test::ScaleManifestReference);
		auto Manifest = ParsePackageContentManifest(ManifestText);
		Require(Manifest.has_value() && Manifest->Entries.size() == 1,
			"Qualified scale package must have exactly one content unit");
		Require(Manifest->Package.Project == Loaded->Inspection.Identity &&
			Manifest->Package.PackageVersion == Loaded->Inspection.Revision,
			"Qualified scale package identity differs from its content manifest");
		const auto &Entry = Manifest->Entries.front();
		Require(Entry.Key == Expected.Entry.Key && Entry.BlobReference == Expected.Entry.BlobReference &&
			Manifest->InstanceSchemaVersion == 4 &&
			Entry.ObjectCount == QualifiedScaleObjects && Entry.CompressedBytes == QualifiedScaleBytes &&
			Entry.UncompressedBytes == QualifiedScaleBytes && Entry.Digest == Expected.Entry.Digest &&
			ReadText(Root / Entry.BlobReference) == Expected.Payload,
			"Qualified scale package changed canonical content metadata or bytes");
		return *Manifest;
	}

	void BuildPair(const Filesystem::path &Output, const Filesystem::path &PlayerRuntime,
		const Filesystem::path &ServerRuntime) {
		Require(Output.is_absolute() && PlayerRuntime.is_absolute() && ServerRuntime.is_absolute(),
			"All qualified scale package paths must be absolute");
		Require(!Filesystem::exists(Output), "Qualified scale output root must not exist");
		Require(Filesystem::is_directory(Output.parent_path()), "Qualified scale output parent is unavailable");
		Require(Filesystem::is_directory(PlayerRuntime) && Filesystem::is_directory(ServerRuntime),
			"Qualified scale runtime distributions are unavailable");
		Filesystem::create_directory(Output);
		const auto ProjectRoot = Filesystem::path(GARGANTUAN_FIRST_COMPLETE_GAME_ROOT);
		BootstrapProjectRuntimeSchema(ProjectRoot);

		const auto Fixture = Output / "fixture";
		auto Source = ReadPinnedScaleFixture();
		Filesystem::create_directories(Fixture / "content/regions");
		WriteText(Fixture / "content/regions/scale.instance.json", Source.Payload);
		WriteText(Fixture / test::ScaleManifestReference, Source.Manifest);

		DiskFilesystem ProjectFilesystem(ProjectRoot);
		auto ProjectValue = Project::fromExisting(&ProjectFilesystem);
		auto World = std::make_shared<DataModel>();
		World->SetName("Foundation3LQualifiedScale");
		World->Root = ProjectRoot;
		World->Filesystem = &ProjectFilesystem;
		World->InitializeLoadedProjectRevision();
		(void)World->GetService("Workspace");
		test::AddScaleGameplay(World, true, true, QualifiedProducerPlayerId, true);
		World->MarkPersistenceSubtreeArchivable();
		const auto Revision = World->GetAuthoritativeRevision();
		auto Payload = PackageBuilder::Capture(ProjectValue, World, Revision, Revision);
		Require(Payload.ContentUnits.empty(), "Qualified scale bootstrap unexpectedly generated another content unit");
		Payload.ContentInstanceSchemaVersion = 4;
		Payload.ContentUnits.push_back({.Entry = Source.Entry, .Payload = std::move(Source.Payload)});
		Require(Payload.ContentUnits.size() == 1 && Payload.Identity.IsValid() && Payload.AuthoritativeRevision != 0,
			"Qualified scale package identity or content unit is invalid");
		const auto Expected = Payload.ContentUnits.front();
		for (const auto &[Runtime, Name] : {
			std::pair{PlayerRuntime, std::string_view("Player")},
			std::pair{ServerRuntime, std::string_view("Server")}}) {
			auto Result = PackageBuilder::Build({
				.Payload = Payload, .RuntimeDistributionRoot = Runtime,
				.OutputDirectory = Output / Name, .Configuration = PackageConfiguration::Release,
				.ReleaseMode = PackageReleaseMode::Source,
			});
			if (!Result.Ok || HasError(Result.Diagnostics)) {
				const auto Count = std::min<std::size_t>(Result.Diagnostics.size(), 16);
				for (std::size_t Index = 0; Index < Count; ++Index) {
					const auto &Diagnostic = Result.Diagnostics[Index];
					std::cerr << "[Content:ScalePackage] role=" << Name
						<< " category=" << Diagnostic.Category.substr(0, 512)
						<< " code=" << Diagnostic.Code.substr(0, 512)
						<< " message=" << Diagnostic.Message.substr(0, 512)
						<< " item=" << Diagnostic.Item.substr(0, 512) << '\n';
				}
				if (Result.Diagnostics.size() > Count)
					std::cerr << "[Content:ScalePackage] diagnostics_truncated="
						<< Result.Diagnostics.size() - Count << '\n';
			}
			Require(Result.Ok && !HasError(Result.Diagnostics), "Qualified scale runtime package build failed");
		}
		const auto PlayerManifest = CheckPackage(Output / "Player", Expected);
		const auto ServerManifest = CheckPackage(Output / "Server", Expected);
		Require(PlayerManifest.Package == ServerManifest.Package &&
			EncodePackageContentManifest(PlayerManifest) == EncodePackageContentManifest(ServerManifest),
			"Player and Server qualified scale content manifests differ");

		nlohmann::ordered_json Descriptor{
			{"format", "GargantuanQualifiedScalePackage"}, {"version", 1},
			{"project_id", Payload.Identity.ToString()}, {"revision", Payload.AuthoritativeRevision},
			{"player_package", "Player"},
			{"server_package", "Server"},
			{"content_key", Expected.Entry.Key}, {"content_blob", Expected.Entry.BlobReference},
			{"content_objects", QualifiedScaleObjects}, {"content_bytes", QualifiedScaleBytes},
			{"content_digest", Expected.Entry.Digest.ToString()},
			{"producer_policy", "first_server_session_player"},
			{"producer_player_id", QualifiedProducerPlayerId},
			{"expected_clients", 32},
			{"phases", {"baseline", "load", "resident", "evict", "reload"}},
		};
		std::ofstream DescriptorOutput(Output / "qualification-descriptor.json", std::ios::binary);
		DescriptorOutput << Descriptor.dump(2) << '\n';
		Require(static_cast<bool>(DescriptorOutput), "Could not write qualified scale package descriptor");
		std::cout << "[Content:ScalePackage] project=" << Payload.Identity.ToString()
			<< " revision=" << Payload.AuthoritativeRevision << " objects=" << QualifiedScaleObjects
			<< " bytes=" << QualifiedScaleBytes << " digest=" << Expected.Entry.Digest.ToString()
			<< " producer_player_id=" << QualifiedProducerPlayerId << " output=" << Output.string() << '\n';
	}
}

int main(int Count, char **Arguments) {
#ifdef _WIN32
	SetErrorMode(0x8003u);
#endif
	const bool VerifyFixtureOnly = Count == 2 && std::string_view(Arguments[1]) == "--verify-fixture";
	if (!VerifyFixtureOnly && Count != 4) {
		std::cerr << "[Content:ScalePackage] Usage: QualifiedScalePackage --verify-fixture | <new-output-root> <player-runtime-distribution> <server-runtime-distribution>\n";
		return 2;
	}
	if (!SDL_Init(0)) {
		std::cerr << "[Content:ScalePackage] SDL initialization failed\n";
		return 3;
	}
	try {
		if (VerifyFixtureOnly) {
			BootstrapProjectRuntimeSchema(Filesystem::path(GARGANTUAN_FIRST_COMPLETE_GAME_ROOT));
			const auto Fixture = ReadPinnedScaleFixture();
			std::cout << "[Content:ScalePackage] fixture=pass objects=" << QualifiedScaleObjects
				<< " bytes=" << Fixture.Payload.size() << " digest=" << Fixture.Entry.Digest.ToString() << '\n';
		} else BuildPair(Filesystem::path(Arguments[1]), Filesystem::path(Arguments[2]), Filesystem::path(Arguments[3]));
		SDL_Quit();
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Content:ScalePackage] " << Error.what() << '\n';
		SDL_Quit();
		return 1;
	}
}
