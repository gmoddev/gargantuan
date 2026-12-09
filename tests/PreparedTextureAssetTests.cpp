#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/services/Lighting.hpp"
#include "gargantuan/classes/ReflectionProbe.hpp"
#include "gargantuan/classes/Sky.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/AttachmentMesh.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "assets/AssetImporter.hpp"
#include "assets/PreparedTextureArtifact.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <thread>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace gargantuan;
using Json = nlohmann::ordered_json;

namespace {
void Require(bool Value, const char *Message) {
	if (!Value) throw std::runtime_error(std::string("[Asset:PreparedTest] ") + Message);
}
struct Fixture {
	AssetProjectSnapshot Snapshot;
	std::array<AssetId, 2> Images{AssetId::New(), AssetId::New()};
	std::array<AssetId, 2> Materials{AssetId::New(), AssetId::New()};
};
Fixture MakeFixture(std::uint32_t Extent = 8, bool Normal = false, bool Masked = false, bool Distinct = false) {
	Fixture Result;
	Json Records = Json::array();
	const auto Add = [&](AssetId Id, AssetKind Kind, std::string Name, ImportedAsset Value, std::vector<AssetId> Dependencies) {
		auto Encoded = EncodeAssetArtifact(Value, Kind);
		Require(bool(Encoded), "fixture canonical encoding failed");
		const auto Content = AssetContentId::Hash(**Encoded);
		if (!std::ranges::any_of(Result.Snapshot.Artifacts, [&](const auto &A) {
			return A.RelativePath.ends_with(Content.ToString() + ".gasset"); }))
			Result.Snapshot.Artifacts.push_back({".gargantuan/assets/artifacts/" + Content.ToString() + ".gasset", *Encoded});
		Json Edges = Json::array(); for (const auto Edge : Dependencies) Edges.push_back(Edge.ToString());
		Records.push_back({{"AssetId", Id.ToString()}, {"Reference", AssetReference::FromAssetId(Id).Value},
			{"Kind", GetAssetKindName(Kind)}, {"Name", Name}, {"Source", "assets/" + Name + ".bmp"},
			{"ContentId", Content.ToString()}, {"ContentRevision", 1}, {"State", "Ready"}, {"Diagnostic", nullptr},
			{"SourceGroupId", Id.ToString()}, {"LogicalKey", "asset"}, {"PrimarySourceAsset", true}, {"Dependencies", Edges}});
	};
	auto Pixels = std::make_shared<std::vector<std::uint8_t>>(std::size_t(Extent) * Extent * 4);
	for (std::size_t I = 0; I < Pixels->size(); I += 4) {
		(*Pixels)[I] = std::uint8_t(I); (*Pixels)[I + 1] = std::uint8_t(I / 4); (*Pixels)[I + 2] = 127; (*Pixels)[I + 3] = 255;
	}
	for (unsigned I = 0; I < 2; ++I) {
		auto ImagePixels = std::make_shared<std::vector<std::uint8_t>>(*Pixels);
		if (Distinct) (*ImagePixels)[0] = std::uint8_t(I);
		Add(Result.Images[I], AssetKind::Image, "Image" + std::to_string(I), ImportedImage{Extent, Extent, ImagePixels}, {});
		ImportedMaterial Material;
		Material.BaseColorTexture = Result.Images[I];
		Material.MetallicRoughnessTexture = Result.Images[I];
		if (Normal) Material.NormalTexture = Result.Images[I];
		if (Masked) Material.AlphaMode = AssetMaterialAlphaMode::Mask;
		Add(Result.Materials[I], AssetKind::Material, "Material" + std::to_string(I), Material, {Result.Images[I]});
	}
	Result.Snapshot.CatalogJson = Json{{"Version", 2}, {"Assets", Records}}.dump();
	return Result;
}
std::string Ref(AssetId Id) { return AssetReference::FromAssetId(Id).Value; }

void WriteImage(const std::filesystem::path &File, const ImportedImage &Image, bool Changed) {
	std::vector<std::uint8_t> Bytes;
	const auto U16 = [&](std::uint16_t V) { Bytes.push_back(std::uint8_t(V)); Bytes.push_back(std::uint8_t(V >> 8)); };
	const auto U32 = [&](std::uint32_t V) { for (unsigned I = 0; I < 4; ++I) Bytes.push_back(std::uint8_t(V >> (I * 8))); };
	Bytes = {'B', 'M'}; U32(54 + Image.Width * Image.Height * 4); U16(0); U16(0); U32(54);
	U32(40); U32(Image.Width); U32(Image.Height); U16(1); U16(32); U32(0);
	U32(Image.Width * Image.Height * 4); U32(2835); U32(2835); U32(0); U32(0);
	for (std::uint32_t Y = Image.Height; Y-- > 0;) for (std::uint32_t X = 0; X < Image.Width; ++X) {
		const auto At = (std::size_t(Y) * Image.Width + X) * 4;
		Bytes.insert(Bytes.end(), {Image.Pixels->at(At + 2), Image.Pixels->at(At + 1),
			std::uint8_t(Image.Pixels->at(At) ^ (Changed ? 1 : 0)), 255});
	}
	std::filesystem::create_directories(File.parent_path());
	std::ofstream Stream(File, std::ios::binary); Stream.write(reinterpret_cast<const char *>(Bytes.data()), Bytes.size());
	Require(bool(Stream), "reimport fixture image write failed");
}

void PersistenceAndReuse() {
	auto Fixture = MakeFixture();
	AssetService Service;
	Service.LoadProjectAssetSnapshot(Fixture.Snapshot);
	const auto InitialChanges = Service.DrainTextureChanges();
	Require(!InitialChanges.Creates.empty() && std::ranges::all_of(InitialChanges.Creates,
		[](const auto &Create) { return !Create.PreparedViews; }), "ordinary initial image publication changed");
	const auto Original = Service.CaptureProjectAssets();
	Require(Json::parse(Original.CatalogJson)["Version"] == 2 &&
		Json::parse(Service.CaptureRuntimeAssets().CatalogJson)["Version"] == 1, "ordinary catalogs changed version");
	const auto Canonical = Service.GetAsset(Ref(Fixture.Images[0]));
	AssetTexturePreparationOptions Options; Options.CompressBc7 = false;
	const auto Cook = Service.PrepareProjectTextures(Options);
	Require(Cook.Prepared == 1 && Cook.Reused == 1 && !Cook.Cancelled && Cook.Stale == 0, "same source/recipe did not deduplicate cooking");
	const auto First = Service.GetAsset(Ref(Fixture.Images[0])), Second = Service.GetAsset(Ref(Fixture.Images[1]));
	Require(First->PreparedViews && First->PreparedContentId && First->PreparedViews == Second->PreparedViews &&
		First->ContentId == Canonical->ContentId && First->ContentRevision == Canonical->ContentRevision && First->State == AssetState::Ready,
		"derived admission changed canonical identity/state or duplicated backing");
	Require(First->PreparedViews->size() == 2 && First->PreparedViews->front().Mips.back().Width == 1,
		"automatic color/data semantics or complete mip chain missing");
	const auto PreparedChanges = Service.DrainTextureChanges();
	Require(PreparedChanges.Updates.size() == 2 && std::ranges::all_of(PreparedChanges.Updates,
		[&](const auto &Update) { return Update.PreparedViews == First->PreparedViews; }),
		"admitted prepared image views were not forwarded to renderer updates");
	const auto Before = Service.ReadTexturePreparationStats();
	const auto Warm = Service.PrepareProjectTextures(Options);
	const auto After = Service.ReadTexturePreparationStats();
	Require(Warm.Prepared == 0 && Warm.Reused == 2 && Before.CookedBundles == After.CookedBundles &&
		Before.PreparedPayloadBytes == After.PreparedPayloadBytes && Before.PreparedArtifactBytes == After.PreparedArtifactBytes,
		"warm recipe reuse reconstructed or double-counted prepared content");
	Require(Service.DrainTextureChanges().Updates.empty(), "warm prepared hit emitted an unnecessary source update");
	const auto Project = Service.CaptureProjectAssets();
	const auto Runtime = Service.CaptureRuntimeAssets();
	Require(Json::parse(Project.CatalogJson)["Version"] == 3 && Json::parse(Runtime.CatalogJson)["Version"] == 2 &&
		Project.Artifacts.size() == Original.Artifacts.size() + 1, "prepared project/runtime closure is incomplete");
	for(const bool RuntimeCatalog:{false,true}) {
		AssetService UnknownVersion;
		bool Denied=false;
		try {
			if(RuntimeCatalog) {
				auto Bad=Runtime;auto Catalog=Json::parse(Bad.CatalogJson);
				Catalog["Version"]=std::uint64_t(4'294'967'298ull);Bad.CatalogJson=Catalog.dump();
				UnknownVersion.LoadRuntimeAssetSnapshot(Bad);
			} else {
				auto Bad=Project;auto Catalog=Json::parse(Bad.CatalogJson);
				Catalog["Version"]=std::uint64_t(4'294'967'299ull);Bad.CatalogJson=Catalog.dump();
				UnknownVersion.LoadProjectAssetSnapshot(Bad);
			}
		} catch(const std::runtime_error &) {Denied=true;}
		Require(Denied && !UnknownVersion.GetAsset(Ref(Fixture.Images[0])),
			"unknown high catalog version narrowed into a supported version or partially loaded");
	}
	std::size_t Backings = 0, LogicalBytes = 0;
	std::unordered_set<const void *> UniquePreparedBackings;
	Service.VisitPreparedTextureBackings([&](const void *Identity, std::size_t Logical, std::size_t Capacity, std::string_view Role) {
		Require(Capacity >= Logical && UniquePreparedBackings.insert(Identity).second,
			"prepared backing visitor duplicated an identity or inverted capacity");
		if (Role != "AssetPreparedArtifact") return;
		++Backings; LogicalBytes += Logical;
		Require(Capacity >= Logical && Role == "AssetPreparedArtifact" && std::ranges::any_of(Project.Artifacts,
			[&](const auto &Artifact) { return Artifact.Bytes.get() == Identity && Artifact.RelativePath.ends_with(First->PreparedContentId->ToString() + ".gasset"); }),
			"prepared encoded backing visitor lost owner identity or allocation scope");
	});
	Require(Backings == 1 && LogicalBytes == Before.PreparedArtifactBytes, "shared prepared encoded backing was counted twice");
	AssetService Reopened; Reopened.LoadProjectAssetSnapshot(Project);
	AssetService PlayClone; PlayClone.LoadRuntimeAssetSnapshot(Runtime);
	Require(Reopened.GetAsset(Ref(Fixture.Images[0]))->PreparedContentId == First->PreparedContentId &&
		PlayClone.GetAsset(Ref(Fixture.Images[0]))->PreparedContentId == First->PreparedContentId &&
		Reopened.GetAsset(Ref(Fixture.Images[0]))->PreparedViews == Reopened.GetAsset(Ref(Fixture.Images[1]))->PreparedViews,
		"offline reopen/Play clone lost prepared bytes or shared identity");
	const auto LoadedChanges = Reopened.DrainTextureChanges();
	Require(std::ranges::count_if(LoadedChanges.Creates, [](const auto &Create) { return bool(Create.PreparedViews); }) == 2,
		"loaded prepared image views were not forwarded to renderer creates");
	for (const bool Corrupt : {false, true}) {
		auto Broken = Project;
		const auto Suffix = First->PreparedContentId->ToString() + ".gasset";
		for (auto At = Broken.Artifacts.begin(); At != Broken.Artifacts.end(); ++At) if (At->RelativePath.ends_with(Suffix)) {
			if (!Corrupt) Broken.Artifacts.erase(At);
			else { auto Bytes = std::make_shared<std::vector<std::uint8_t>>(*At->Bytes); Bytes->back() ^= 1; At->Bytes = Bytes; }
			break;
		}
		AssetService Fallback; Fallback.LoadProjectAssetSnapshot(Broken);
		const auto Record = Fallback.GetAsset(Ref(Fixture.Images[0]));
		Require(Record->State == AssetState::Ready && Record->ContentId == Canonical->ContentId &&
			!Record->PreparedViews && !Record->PreparedContentId && Record->PreparedDiagnostic,
			"missing/corrupt derived content damaged canonical availability or lacked diagnostic");
	}
	for (unsigned Mismatch = 0; Mismatch < 3; ++Mismatch) {
		// Re-encode a structurally valid, correctly content-addressed bundle so
		// only the producer recipe policy (rather than a corrupt checksum) denies it.
		auto Views = *First->PreparedViews;
		if (Mismatch == 0) Views.front().Recipe.SettingsSha256.front() ^= 1;
		else if (Mismatch == 1) Views.front().Recipe.CodecSha256.front() ^= 1;
		else ++Views.front().Recipe.CodecVersion;
		const auto &Image = std::get<ImportedImage>(*Canonical->Asset);
		auto Encoded = EncodePreparedTextureArtifact(Views, Canonical->ContentId, Image.Width, Image.Height);
		Require(bool(Encoded), "stale recipe fixture encoding failed");
		const auto Derived = AssetContentId::Hash(**Encoded);
		auto Stale = Project;
		for (auto &Artifact : Stale.Artifacts) if (Artifact.RelativePath.ends_with(First->PreparedContentId->ToString() + ".gasset")) {
			Artifact = {".gargantuan/assets/artifacts/" + Derived.ToString() + ".gasset", *Encoded}; break;
		}
		auto Catalog = Json::parse(Stale.CatalogJson);
		for (auto &Record : Catalog["Assets"]) if (!Record["PreparedContentId"].is_null()) Record["PreparedContentId"] = Derived.ToString();
		Stale.CatalogJson = Catalog.dump();
		AssetService Fallback; Fallback.LoadProjectAssetSnapshot(Stale);
		const auto Record = Fallback.GetAsset(Ref(Fixture.Images[0]));
		Require(Record->State == AssetState::Ready && Record->ContentId == Canonical->ContentId &&
			!Record->PreparedViews && Record->PreparedDiagnostic, "stale producer recipe bypassed canonical fallback");
	}
	{
		auto Metadata = Project;
		auto Catalog = Json::parse(Metadata.CatalogJson);
		for (auto &Record : Catalog["Assets"]) if (Record["AssetId"] == Fixture.Images[0].ToString()) Record["Name"] = "RenamedImage";
		Metadata.CatalogJson = Catalog.dump();
		AssetService ReopenedMetadata; ReopenedMetadata.LoadProjectAssetSnapshot(Metadata);
		const auto Record = ReopenedMetadata.GetAsset(Ref(Fixture.Images[0]));
		Require(Record->Name == "RenamedImage" && Record->ContentId == Canonical->ContentId &&
			Record->PreparedContentId == First->PreparedContentId, "metadata-only reload invalidated matching prepared content");
	}
	{
		auto Stale = Project;
		auto Image = std::get<ImportedImage>(*Canonical->Asset);
		auto Pixels = std::make_shared<std::vector<std::uint8_t>>(*Image.Pixels); Pixels->front() ^= 1; Image.Pixels = Pixels;
		auto Encoded = EncodeAssetArtifact(Image, AssetKind::Image); Require(bool(Encoded), "stale fixture encode failed");
		const auto NewContent = AssetContentId::Hash(**Encoded);
		auto Catalog = Json::parse(Stale.CatalogJson);
		for (auto &R : Catalog["Assets"]) if (R["AssetId"] == Fixture.Images[0].ToString()) R["ContentId"] = NewContent.ToString();
		Stale.CatalogJson = Catalog.dump();
		Stale.Artifacts.push_back({".gargantuan/assets/artifacts/" + NewContent.ToString() + ".gasset", *Encoded});
		AssetService Fallback; Fallback.LoadProjectAssetSnapshot(Stale);
		const auto R = Fallback.GetAsset(Ref(Fixture.Images[0]));
		Require(R->State == AssetState::Ready && !R->PreparedViews && R->PreparedDiagnostic,
			"source-stale derived artifact was consumed");
	}
	{
		AssetService Reimported; Reimported.LoadProjectAssetSnapshot(Project);
		const auto Directory = std::filesystem::temp_directory_path() / ("gargantuan-prepared-" + AssetId::New().ToString());
		struct Scratch { std::filesystem::path Path; ~Scratch() { std::error_code Error; std::filesystem::remove_all(Path, Error); } } Cleanup{Directory};
		WriteImage(Directory / "assets/Image0.bmp", std::get<ImportedImage>(*Canonical->Asset), false);
		DiskFilesystem Filesystem(Directory); SourceMount Mount(Filesystem);
		const auto Same = Reimported.ReimportProjectAsset(Mount, Ref(Fixture.Images[0]));
		Require(Same.Ok && Reimported.GetAsset(Ref(Fixture.Images[0]))->PreparedContentId == First->PreparedContentId,
			"unchanged reimport discarded the exact prepared recipe");
		(void)Reimported.DrainTextureChanges();
		WriteImage(Directory / "assets/Image0.bmp", std::get<ImportedImage>(*Canonical->Asset), true);
		const auto Changed = Reimported.ReimportProjectAsset(Mount, Ref(Fixture.Images[0]));
		Require(Changed.Ok && !Reimported.GetAsset(Ref(Fixture.Images[0]))->PreparedViews &&
			Reimported.GetAsset(Ref(Fixture.Images[0]))->ContentId != Canonical->ContentId,
			"changed source retained stale prepared content");
		const auto ChangedChanges = Reimported.DrainTextureChanges();
		Require(!ChangedChanges.Updates.empty() && std::ranges::all_of(ChangedChanges.Updates,
			[](const auto &Update) { return !Update.PreparedViews; }), "reimport did not clear stale renderer prepared views");
	}
	AssetCancellationToken Cancelled; Cancelled.Cancel();
	Require(Service.PrepareProjectTextures(Options, Cancelled).Cancelled, "pre-cancelled batch was admitted");
	Options.MaximumPreparedBytes = 1; Options.Quality = 2;
	const auto Pressure = Service.PrepareProjectTextures(Options);
	Require(Pressure.Prepared == 0 && Pressure.Deferred == 2 &&
		Service.GetAsset(Ref(Fixture.Images[0]))->PreparedContentId == First->PreparedContentId,
		"denied optional refinement discarded valid prepared/canonical resource");
	(void)Service.DrainTextureChanges();
	Require(Service.DeleteProjectAsset(Ref(Fixture.Materials[0])).Ok, "semantic consumer deletion failed");
	const auto RoleChanges = Service.DrainTextureChanges();
	Require(RoleChanges.Updates.size() == 1 && !RoleChanges.Updates.front().PreparedViews &&
		!Service.GetAsset(Ref(Fixture.Images[0]))->PreparedViews &&
		Service.GetAsset(Ref(Fixture.Images[0]))->ContentId == Canonical->ContentId,
		"semantic role loss failed to publish current raw fallback");
	Require(Service.DeleteProjectAsset(Ref(Fixture.Images[0])).Ok &&
		Service.ReadTexturePreparationStats().PreparedRecords == 1, "deletion retired a still-shared bundle");
	Require(Service.DeleteProjectAsset(Ref(Fixture.Materials[1])).Ok && Service.DeleteProjectAsset(Ref(Fixture.Images[1])).Ok &&
		Service.ReadTexturePreparationStats().PreparedArtifactBytes == 0, "last consumer deletion leaked optional artifact ownership");
}

void PendingTextureRemoval() {
	for (bool Published : {false,true}) {
		auto Fixture = MakeFixture(); AssetService Service; Service.LoadProjectAssetSnapshot(Fixture.Snapshot);
		const auto Identity = Service.ResolveImage(Ref(Fixture.Images[0]))->Texture;
		if (Published) (void)Service.DrainTextureChanges();
		AssetTexturePreparationOptions Options; Options.CompressBc7 = false;
		Options.MaterialRoots = std::vector<AssetId>{Fixture.Materials[0]};
		(void)Service.PrepareProjectTextures(Options);
		Require(Service.DeleteProjectAsset(Ref(Fixture.Materials[0])).Ok && Service.DeleteProjectAsset(Ref(Fixture.Images[0])).Ok,
			"pending texture removal fixture could not delete its source");
		const auto Changes = Service.DrainTextureChanges();
		Require(std::ranges::none_of(Changes.Creates,[&](const auto &V){return V.Texture==Identity;}) &&
			std::ranges::none_of(Changes.Updates,[&](const auto &V){return V.Texture==Identity;}) &&
			std::ranges::count_if(Changes.Removes,[&](const auto &V){return V.Texture==Identity;})==(Published?1:0),
			"unpublished texture deletion leaked an operation or published deletion lost retirement");
		Require(Service.IsAvailable(Ref(Fixture.Images[1])) && Service.ReadTexturePreparationStats().PendingPreparedPayloadBytes==0,
			"source deletion damaged another image or retained a cancelled prepared queue hold");
	}
}

void SemanticAndStale() {
	AssetTexturePreparationOptions Options; Options.CompressBc7 = false;
	{
		auto Fixture = MakeFixture(8, false, false, true); AssetService Service; Service.LoadProjectAssetSnapshot(Fixture.Snapshot);
		auto Bounded = Options; Bounded.MaximumSourceBytes = 1;
		const auto Pressure = Service.PrepareProjectTextures(Bounded);
		Require(Pressure.Prepared == 0 && Pressure.Deferred == 2 && Service.ReadTexturePreparationStats().CookedBundles == 0,
			"source byte budget did not defer before worker cooking");
		Bounded = Options; Bounded.MaximumImages = 1;
		const auto Count = Service.PrepareProjectTextures(Bounded);
		Require(Count.Prepared == 1 && Count.Deferred == 1 && Service.ReadTexturePreparationStats().PreparedRecords == 1,
			"image count bound did not constrain the batch");
	}
	for (const bool Masked : {false, true}) {
		auto Fixture = MakeFixture(8, true, Masked);
		AssetService Service; Service.LoadProjectAssetSnapshot(Fixture.Snapshot);
		const auto Result = Service.PrepareProjectTextures(Options);
		if (Masked) Require(Result.Prepared == 0 && !Service.GetAsset(Ref(Fixture.Images[0]))->PreparedViews,
			"MASK bypassed the existing coverage path");
		else {
			const auto Record = Service.GetAsset(Ref(Fixture.Images[0]));
			Require(Record->PreparedViews && Record->PreparedViews->size() == 1 &&
				Record->PreparedViews->front().Key.Semantic == RenderPreparedTextureSemantic::SrgbColor,
				"normal-used image acquired a generic linear-data prepared view");
		}
	}
	// Native owner concurrency control: no callbacks or test hooks enter cooking.
	// Wait for the observable admitted reservation, then remove the two material
	// consumers while the immutable image snapshots are held by the real worker.
	auto Fixture = MakeFixture(512);
	AssetService Service; Service.LoadProjectAssetSnapshot(Fixture.Snapshot);
	auto Work = std::async(std::launch::async, [&] { return Service.PrepareProjectTextures(Options); });
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	bool Observed = false;
	while (Work.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready && std::chrono::steady_clock::now() < Deadline) {
		if (Service.ReadTexturePreparationStats().InFlightReservedBytes) { Observed = true; break; }
		std::this_thread::yield();
	}
	Require(Observed, "stale-completion fixture did not observe admitted worker ownership");
	Require(Service.DeleteProjectAsset(Ref(Fixture.Materials[0])).Ok && Service.DeleteProjectAsset(Ref(Fixture.Materials[1])).Ok,
		"stale fixture could not remove semantic consumers");
	const auto Stale = Work.get();
	Require(Stale.Stale >= 1 && Service.ReadTexturePreparationStats().InFlightReservedBytes == 0,
		"stale semantic completion was admitted or failed to drain its reservation");
	AssetService CancelService; CancelService.LoadProjectAssetSnapshot(Fixture.Snapshot);
	AssetCancellationToken Token;
	auto CancelWork = std::async(std::launch::async, [&] { return CancelService.PrepareProjectTextures(Options, Token); });
	const auto CancelDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	Observed = false;
	while (CancelWork.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready &&
		std::chrono::steady_clock::now() < CancelDeadline) {
		if (CancelService.ReadTexturePreparationStats().InFlightReservedBytes) { Observed = true; Token.Cancel(); break; }
		std::this_thread::yield();
	}
	Require(Observed && CancelWork.get().Cancelled && CancelService.ReadTexturePreparationStats().InFlightReservedBytes == 0,
		"in-flight native cancellation did not drain without admitting derived state");
}

void UsefulFairPreparation() {
	auto Fixture = MakeFixture(8, false, false, true);
	AssetService Service; Service.LoadProjectAssetSnapshot(Fixture.Snapshot);
	AssetTexturePreparationOptions Options; Options.CompressBc7 = false; Options.MaximumImages = 1;
	Options.MaterialRoots = std::vector<AssetId>{};
	Require(Service.PrepareProjectTextures(Options).Eligible == 0, "empty demand widened to catalog");
	Options.MaterialRoots = std::vector<AssetId>{AssetId::New(), Fixture.Images[0]};
	Require(Service.PrepareProjectTextures(Options).Eligible == 0, "unknown or image root invented a material role");
	Options.MaterialRoots = std::vector<AssetId>{Fixture.Materials[0], Fixture.Materials[0]};
	const auto First = Service.PrepareProjectTextures(Options);
	Require(First.Eligible == 1 && First.Prepared == 1 && First.Attempted == 1,
		"duplicate roots widened useful work");
	Options.MaterialRoots = std::vector<AssetId>{Fixture.Materials[1]};
	const auto Changed = Service.PrepareProjectTextures(Options);
	Require(Changed.Eligible == 1 && Changed.ReleasedRecords == 1 &&
		!Service.GetAsset(Ref(Fixture.Images[0]))->PreparedViews && Service.IsAvailable(Ref(Fixture.Images[0])),
		"changed demand retained unused optional owner or damaged canonical fallback");
	const auto Changes = Service.DrainTextureChanges();
	Require(std::ranges::any_of(Changes.Creates, [&](const auto &Value) {
		return Value.Texture == Service.ResolveImage(Ref(Fixture.Images[0]))->Texture && !Value.PreparedViews && Value.Revision > 1;
	}), "scoped retirement did not coalesce a current ordinary replacement");
	Options.MaterialRoots.reset();
	const auto Tail = Service.PrepareProjectTextures(Options);
	Require(Service.ReadTexturePreparationStats().PreparedRecords == 2 && Tail.Deferred == 0,
		"warm entries consumed fresh image quota");
	Options.MaterialRoots = std::vector<AssetId>{};
	Require(Service.PrepareProjectTextures(Options).ReleasedRecords == 2 &&
		Service.ReadTexturePreparationStats().PreparedArtifactBytes == 0,
		"empty complete demand did not retire optional service owners");
	Options.MaterialRoots.reset(); Options.MaximumPreparedBytes = 1;
	const auto Denied = Service.PrepareProjectTextures(Options);
	(void)Service.PrepareProjectTextures(Options); // The second feasible attempt gets its own fresh quota.
	const auto Again = Service.PrepareProjectTextures(Options);
	Require(Denied.Attempted != 0 && Again.Attempted == 0 && Again.SkippedUnchanged == 2,
		"unchanged admission denial repeated cooking");
	Options.MaximumPreparedBytes = 16 * 1024 * 1024;
	const auto Relieved = Service.PrepareProjectTextures(Options);
	Require(Relieved.Prepared == 1, "changed policy did not wake feasible work");
	const auto Finished = Service.PrepareProjectTextures(Options);
	Require(Finished.Prepared == 1 && Service.ReadTexturePreparationStats().PreparedRecords == 2,
		"finite feasible tail was starved by a warm prefix");
	// Per-call prepared allowance is replenished without a policy change.
	AssetService Probe; Probe.LoadProjectAssetSnapshot(Fixture.Snapshot);
	Options.MaterialRoots = std::vector<AssetId>{Fixture.Materials[0]};
	const auto OneBundleBytes = Probe.PrepareProjectTextures(Options).PreparedBytes;
	AssetService Limited; Limited.LoadProjectAssetSnapshot(Fixture.Snapshot);
	Options.MaterialRoots.reset(); Options.MaximumImages = 2; Options.MaximumPreparedBytes = OneBundleBytes;
	const auto Prefix = Limited.PrepareProjectTextures(Options);
	const auto FreshQuota = Limited.PrepareProjectTextures(Options);
	Require(Prefix.Prepared == 1 && Prefix.Deferred == 1 && FreshQuota.Prepared == 1 && FreshQuota.Reused == 1 &&
		Limited.ReadTexturePreparationStats().PreparedRecords == 2, "unchanged per-call quota denial permanently stranded the tail");
	// Scope changes retain exact immutable reuse between canonical aliases.
	auto Aliases = MakeFixture(); AssetService AliasOwner; AliasOwner.LoadProjectAssetSnapshot(Aliases.Snapshot);
	Options.MaximumPreparedBytes = 16 * 1024 * 1024;
	Options.MaterialRoots = std::vector<AssetId>{Aliases.Materials[0]};
	(void)AliasOwner.PrepareProjectTextures(Options);
	const auto BeforeAlias = AliasOwner.GetAsset(Ref(Aliases.Images[0]))->PreparedViews;
	Options.MaterialRoots = std::vector<AssetId>{Aliases.Materials[1]};
	const auto AliasResult = AliasOwner.PrepareProjectTextures(Options);
	Require(AliasResult.Prepared == 0 && AliasResult.Reused == 1 && AliasResult.ReleasedRecords == 1 &&
		AliasOwner.GetAsset(Ref(Aliases.Images[1]))->PreparedViews == BeforeAlias,
		"changed scope reconstructed an exact reusable canonical alias");
	Options.MaterialRoots = std::vector<AssetId>{};
	(void)AliasOwner.PrepareProjectTextures(Options);
	Require(AliasOwner.ReadTexturePreparationStats().PreparedPayloadBytes == 0 &&
		AliasOwner.ReadTexturePreparationStats().PendingPreparedPayloadBytes == 0,
		"coalesced undrained changes retained superseded prepared payload");
}

void EffectiveMaterialDemand() {
	auto Fixture = MakeFixture();
	const auto MeshId = AssetId::New();
	auto Vertices = std::make_shared<std::vector<RenderVertex>>(3);
	(*Vertices)[1].Position = {1,0,0}; (*Vertices)[2].Position = {0,1,0};
	ImportedMesh Mesh{Vertices, std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2}),
		{{0,0,0},{1,1,0}}, 1, std::make_shared<const std::vector<ImportedMeshPrimitive>>(
			std::initializer_list<ImportedMeshPrimitive>{{0,3,Fixture.Materials[0]}})};
	const auto Encoded = EncodeAssetArtifact(ImportedAsset(Mesh), AssetKind::Mesh);
	Require(bool(Encoded), "effective demand mesh encoding failed");
	const auto Content = AssetContentId::Hash(**Encoded);
	Fixture.Snapshot.Artifacts.push_back({".gargantuan/assets/artifacts/"+Content.ToString()+".gasset",*Encoded});
	auto Catalog = Json::parse(Fixture.Snapshot.CatalogJson);
	Catalog["Assets"].push_back({{"AssetId",MeshId.ToString()},{"Reference",Ref(MeshId)},{"Kind","Mesh"},{"Name","DemandMesh"},
		{"Source","assets/DemandMesh.obj"},{"ContentId",Content.ToString()},{"ContentRevision",1},{"State","Ready"},
		{"Diagnostic",nullptr},{"SourceGroupId",MeshId.ToString()},{"LogicalKey","asset"},{"PrimarySourceAsset",true},
		{"Dependencies",Json::array({Fixture.Materials[0].ToString()})}});
	Fixture.Snapshot.CatalogJson = Catalog.dump();
	auto Game = std::make_shared<DataModel>();
	struct ReleaseWorld { std::shared_ptr<DataModel> World; ~ReleaseWorld() { World->Destroy(); } } Release{Game};
	auto Assets = std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
	Assets->LoadProjectAssetSnapshot(Fixture.Snapshot);
	auto Template = std::make_shared<Folder>(); Template->SetParent(Game);
	auto Part = std::make_shared<MeshPart>(); Part->SetMesh(Ref(MeshId));
	Part->SetMaterial(Ref(Fixture.Materials[1])); Part->SetParent(Template);
	Require(Assets->CaptureTexturePreparationMaterials(*Game) == std::vector<AssetId>{Fixture.Materials[1]},
		"explicit override prepared an unused mesh-default material or excluded stored template");
	Part->SetMaterial("");
	Require(Assets->CaptureTexturePreparationMaterials(*Game) == std::vector<AssetId>{Fixture.Materials[0]},
		"primitive default material was omitted");
	auto Attachment = std::make_shared<AttachmentMesh>(); Attachment->SetMesh(Ref(MeshId));
	Attachment->SetMaterial(Ref(Fixture.Materials[1])); Attachment->SetParent(Template);
	const auto Roots = Assets->CaptureTexturePreparationMaterials(*Game);
	Require(Roots.size() == 2 && std::ranges::contains(Roots, Fixture.Materials[0]) &&
		std::ranges::contains(Roots, Fixture.Materials[1]), "AttachmentMesh potential material demand was omitted");
}

void DefaultTailAndPressureRecovery() {
	AssetProjectSnapshot Many;
	Json Records=Json::array();
	for (unsigned I=0; I<9; ++I) {
		auto Pair=MakeFixture(8+I,false,false,true);
		const auto PairCatalog=Json::parse(Pair.Snapshot.CatalogJson);
		for (const auto &Record:PairCatalog["Assets"]) Records.push_back(Record);
		Many.Artifacts.insert(Many.Artifacts.end(),Pair.Snapshot.Artifacts.begin(),Pair.Snapshot.Artifacts.end());
	}
	Many.CatalogJson=Json{{"Version",2},{"Assets",Records}}.dump();
	AssetService DefaultOwner;DefaultOwner.LoadProjectAssetSnapshot(Many);
	AssetTexturePreparationOptions Options;Options.CompressBc7=false;
	const auto Prefix=DefaultOwner.PrepareProjectTextures(Options);
	const auto Tail=DefaultOwner.PrepareProjectTextures(Options);
	const auto Warm=DefaultOwner.PrepareProjectTextures(Options);
	Require(Prefix.Prepared==16 && Prefix.Deferred==2 && Tail.Prepared==2 && Tail.Reused==16 &&
		Warm.Attempted==0 && Warm.Reused==18 && DefaultOwner.ReadTexturePreparationStats().PreparedRecords==18,
		"default sixteen-image allowance did not eventually serve eighteen distinct feasible images");
	// Actual canonical-owner pressure, then removal without changing preparation
	// options or replacing the demanded sources. No admission/test hooks are used.
	auto Pressure=MakeFixture(512,false,false,true);
	auto Catalog=Json::parse(Pressure.Snapshot.CatalogJson);
	std::vector<AssetId> Temporary;
	for (unsigned I=0;I<14;++I) {
		const auto Id=AssetId::New();Temporary.push_back(Id);
		auto Pixels=std::make_shared<std::vector<std::uint8_t>>(4*1024*1024,255);Pixels->front()=std::uint8_t(I);
		auto Encoded=EncodeAssetArtifact(ImportedAsset(ImportedImage{1024,1024,Pixels}),AssetKind::Image);
		Require(bool(Encoded),"pressure fixture encoding failed");
		const auto Content=AssetContentId::Hash(**Encoded);
		Pressure.Snapshot.Artifacts.push_back({".gargantuan/assets/artifacts/"+Content.ToString()+".gasset",*Encoded});
		Catalog["Assets"].push_back({{"AssetId",Id.ToString()},{"Reference",Ref(Id)},{"Kind","Image"},
			{"Name","Temporary"+std::to_string(I)},{"Source","assets/Temporary"+std::to_string(I)+".bmp"},
			{"ContentId",Content.ToString()},{"ContentRevision",1},{"State","Ready"},{"Diagnostic",nullptr},
			{"SourceGroupId",Id.ToString()},{"LogicalKey","asset"},{"PrimarySourceAsset",true},{"Dependencies",Json::array()}});
	}
	Pressure.Snapshot.CatalogJson=Catalog.dump();
	AssetService PressureOwner;PressureOwner.LoadProjectAssetSnapshot(Pressure.Snapshot);
	Options.MaterialRoots=std::vector<AssetId>{Pressure.Materials[0],Pressure.Materials[1]};
	const auto Denied=PressureOwner.PrepareProjectTextures(Options);
	const auto Unchanged=PressureOwner.PrepareProjectTextures(Options);
	Require(Denied.Attempted==0 && Denied.Deferred==2 && Unchanged.SkippedUnchanged==2 &&
		PressureOwner.IsAvailable(Ref(Pressure.Images[0])),"unchanged owner pressure recooked work or removed canonical availability");
	for (unsigned I=0;I<4;++I) Require(PressureOwner.DeleteProjectAsset(Ref(Temporary[I])).Ok,"pressure source removal failed");
	const auto Relieved=PressureOwner.PrepareProjectTextures(Options);
	Require(Relieved.Prepared==2 && PressureOwner.ReadTexturePreparationStats().PreparedRecords==2 &&
		PressureOwner.ReadTexturePreparationStats().InFlightReservedBytes==0,
		"changed available owner capacity did not wake and complete feasible unchanged demand");
}

void SharedEnvironmentTextureRevision(std::uint64_t CanonicalRevision) {
	auto Fixture = MakeFixture();
	auto Catalog = Json::parse(Fixture.Snapshot.CatalogJson);
	for (auto &Record : Catalog["Assets"]) if (Record["Kind"] == "Image")
		Record["ContentRevision"] = CanonicalRevision;
	Fixture.Snapshot.CatalogJson = Catalog.dump();
	auto Game = std::make_shared<DataModel>();
	struct ReleaseWorld final {
		std::shared_ptr<DataModel> World;
		~ReleaseWorld() { if (World) World->Destroy(); }
	} Release{Game};
	auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
	auto LightingValue = std::dynamic_pointer_cast<Lighting>(Game->GetService("Lighting"));
	auto Assets = std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
	Require(World && LightingValue && Assets, "shared environment fixture has no native services");
	Assets->LoadProjectAssetSnapshot(Fixture.Snapshot);
	const auto Reference = Ref(Fixture.Images[0]);
	const auto Canonical = Assets->GetAsset(Reference);
	auto SkyValue = std::make_shared<Sky>();
	SkyValue->SetSkyboxPositiveX(Reference); SkyValue->SetSkyboxNegativeX(Reference);
	SkyValue->SetSkyboxPositiveY(Reference); SkyValue->SetSkyboxNegativeY(Reference);
	SkyValue->SetSkyboxPositiveZ(Reference); SkyValue->SetSkyboxNegativeZ(Reference);
	SkyValue->SetParent(LightingValue);
	auto Probe = std::make_shared<ReflectionProbe>();
	Probe->SetProbePositiveX(Reference); Probe->SetProbeNegativeX(Reference);
	Probe->SetProbePositiveY(Reference); Probe->SetProbeNegativeY(Reference);
	Probe->SetProbePositiveZ(Reference); Probe->SetProbeNegativeZ(Reference);
	Probe->SetParent(World);
	RenderPublisher Publisher;
	RenderProjection Projection;
	RenderCameraInput Camera;
	const auto Publish = [&](bool Prepared, bool DenyCanonicalFaces, std::uint64_t ExpectedTextureRevision, bool FullResync = false) {
		const auto Resource = Assets->ResolveImage(Reference);
		const auto Record = Assets->GetAsset(Reference);
		Require(Resource && Record && Resource->TextureRevision == ExpectedTextureRevision &&
			Resource->ContentRevision == CanonicalRevision &&
			Resource->ContentRevision == Canonical->ContentRevision && Record->ContentId == Canonical->ContentId &&
			Record->ContentRevision == Canonical->ContentRevision && bool(Record->PreparedViews) == Prepared,
			"derived preparation/fallback changed canonical identity or lost current native revision");
		auto Changes = Assets->DrainTextureChanges();
		const bool Emitted = std::ranges::any_of(Changes.Creates, [&](const auto &Create) {
			return Create.Texture == Resource->Texture && Create.Revision == Resource->TextureRevision && bool(Create.PreparedViews) == Prepared;
		}) || std::ranges::any_of(Changes.Updates, [&](const auto &Update) {
			return Update.Texture == Resource->Texture && Update.Revision == Resource->TextureRevision && bool(Update.PreparedViews) == Prepared;
		});
		Require(Emitted || FullResync, "resolved native revision disagrees with its emitted texture operation");
		Publisher.SetUiTextureChanges(std::move(Changes.Creates), std::move(Changes.Updates), std::move(Changes.Removes));
		if (FullResync) Publisher.RequestFullResync();
		const auto Publication = Publisher.Publish(*World, Camera, 640, 360);
		if (FullResync) Require(Publication->FullResync && std::ranges::any_of(Publication->TextureCreates, [&](const auto &Create) {
			return Create.Texture == Resource->Texture && Create.Revision == ExpectedTextureRevision && bool(Create.PreparedViews) == Prepared;
		}), "full resync lost current native revision or prepared state");
		const auto &Environment = Publication->Frame.Environment;
		Require(Environment.Sky && Environment.ReflectionProbes && Environment.ReflectionProbes->size() == 1,
			"shared image Sky/probe was dropped while canonical source remains ready");
		const auto FaceMatches = [&](const RenderSkyFaceState &Face) {
			return Face.Texture == Resource->Texture && Face.ContentRevision == Resource->TextureRevision;
		};
		Require(std::ranges::all_of(Environment.Sky->Faces, FaceMatches) &&
			std::ranges::all_of(Environment.ReflectionProbes->front().Source.Faces, FaceMatches),
			"Sky/probe faces used canonical revision instead of current native texture revision");
		if (DenyCanonicalFaces) {
			Require(Resource->TextureRevision != Resource->ContentRevision, "negative control lacks a distinct native revision");
			const auto BeforeProjectionId = Projection.GetLastPublicationId();
			for (const bool ProbeOnly : {false, true}) {
				auto Invalid = *Publication;
				if (ProbeOnly) {
					auto Probes = std::make_shared<std::vector<RenderReflectionProbeState>>(*Environment.ReflectionProbes);
					for (auto &Face : Probes->front().Source.Faces) Face.ContentRevision = Resource->ContentRevision;
					Invalid.Frame.Environment.ReflectionProbes = Probes;
				} else for (auto &Face : Invalid.Frame.Environment.Sky->Faces) Face.ContentRevision = Resource->ContentRevision;
				bool Denied = false;
				try { (void)Projection.Apply(Invalid); } catch (const std::invalid_argument &) { Denied = true; }
				Require(Denied && Projection.GetLastPublicationId() == BeforeProjectionId,
					"projection admitted stale canonical environment faces or partially changed on rejection");
			}
		}
		(void)Projection.Apply(*Publication);
		Require(Projection.GetLastPublicationId() == Publication->Id, "coherent shared environment publication failed projection");
	};
	Publish(false, CanonicalRevision != 1, 1);
	AssetTexturePreparationOptions Options; Options.CompressBc7 = false;
	const auto Prepared = Assets->PrepareProjectTextures(Options);
	Require(Prepared.Prepared == 1 && Prepared.Reused == 1, "shared environment fixture did not prepare its material images");
	Publish(true, true, 2);
	Require(Assets->DeleteProjectAsset(Ref(Fixture.Materials[0])).Ok, "shared environment semantic role removal failed");
	Publish(false, true, 3);
	Publish(false, true, 3, true);
}
}

int main() {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
	try {
		BootstrapNativeRuntimeSchema();
		PersistenceAndReuse(); SemanticAndStale(); UsefulFairPreparation(); EffectiveMaterialDemand(); PendingTextureRemoval(); DefaultTailAndPressureRecovery(); SharedEnvironmentTextureRevision(1);
		SharedEnvironmentTextureRevision(std::numeric_limits<std::uint64_t>::max());
		std::cout << "[Asset:PreparedTest] Automatic roles, warm reuse, bounded persistence, fallback, deletion and stale completion passed\n";
		return 0;
	} catch (const std::exception &Failure) {
		std::cerr << "[Asset:PreparedTest] " << Failure.what() << '\n'; return 1;
	}
}
