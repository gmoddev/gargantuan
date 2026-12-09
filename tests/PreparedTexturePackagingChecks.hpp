// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

// Include from PackagingTests.cpp inside its existing anonymous namespace,
// after Build, CopyPackage and ExpectInvalid. Add the following at TU scope:
//   #include "../src/assets/AssetImporter.hpp"
//   #include "gargantuan/classes/ImageLabel.hpp"
// Existing ApplicationTemplate.hpp and AssetService.hpp includes are required.
// This helper does not bootstrap/replace the current reflection generation.

inline void CheckPreparedTexturePackaging(const GamePayload &BasePayload,
	const std::filesystem::path &Runtime, const std::filesystem::path &FreshRoot) {
	Require(!std::filesystem::exists(FreshRoot), "prepared package fixture requires a fresh owned root");
	Require(!BasePayload.DistributedPlayer, "prepared package fixture requires the trusted base capture");
	Require(std::filesystem::create_directory(FreshRoot), "prepared package fixture root creation failed");
	const auto ImageId = AssetId::FromBuiltInName("PreparedPackagingQualificationImage");
	const auto MaterialId = AssetId::FromBuiltInName("PreparedPackagingQualificationMaterial");
	const auto ImageReference = AssetReference::FromAssetId(ImageId).Value;
	const auto MaterialReference = AssetReference::FromAssetId(MaterialId).Value;
	AssetProjectSnapshot CanonicalFixture;
	Json CanonicalRecords = Json::array();
	const auto AddCanonical = [&](const AssetId &Id, AssetKind Kind, const char *Name,
		const ImportedAsset &Value, const std::vector<AssetId> &Dependencies) {
		auto Encoded = EncodeAssetArtifact(Value, Kind);
		Require(bool(Encoded), "prepared package canonical fixture encoding failed");
		const auto Content = AssetContentId::Hash(**Encoded);
		CanonicalFixture.Artifacts.push_back({".gargantuan/assets/artifacts/" + Content.ToString() + ".gasset", *Encoded});
		Json Edges = Json::array();
		for (const auto &Dependency : Dependencies) Edges.push_back(Dependency.ToString());
		CanonicalRecords.push_back({{"AssetId", Id.ToString()}, {"Reference", AssetReference::FromAssetId(Id).Value},
			{"Kind", GetAssetKindName(Kind)}, {"Name", Name}, {"Source", std::string("assets/") + Name + ".fixture"},
			{"ContentId", Content.ToString()}, {"ContentRevision", 1}, {"State", "Ready"}, {"Diagnostic", nullptr},
			{"SourceGroupId", Id.ToString()}, {"LogicalKey", "asset"}, {"PrimarySourceAsset", true}, {"Dependencies", Edges}});
	};
	auto Pixels = std::make_shared<std::vector<std::uint8_t>>(8 * 8 * 4);
	for (std::size_t I = 0; I < Pixels->size(); I += 4) {
		(*Pixels)[I] = static_cast<std::uint8_t>((I * 7 + 19) & 255);
		(*Pixels)[I + 1] = static_cast<std::uint8_t>((I * 3 + 73) & 255);
		(*Pixels)[I + 2] = static_cast<std::uint8_t>((I + 151) & 255); (*Pixels)[I + 3] = 255;
	}
	AddCanonical(ImageId, AssetKind::Image, "PreparedPackageImage", ImportedImage{8, 8, Pixels}, {});
	ImportedMaterial Material;
	Material.BaseColorTexture = ImageId; Material.MetallicRoughnessTexture = ImageId;
	AddCanonical(MaterialId, AssetKind::Material, "PreparedPackageMaterial", Material, {ImageId});
	CanonicalFixture.CatalogJson = Json{{"Version", 2}, {"Assets", CanonicalRecords}}.dump();
	AssetService Producer;
	Producer.LoadProjectAssetSnapshot(CanonicalFixture);
	const auto Before = Producer.GetAsset(ImageReference);
	AssetTexturePreparationOptions Options;
	Options.MaximumImages = 1; Options.CompressBc7 = true; Options.IncludeUncompressedFallback = false;
	const auto Preparation = Producer.PrepareProjectTextures(Options);
	const auto PreparedRecord = Producer.GetAsset(ImageReference);
	Require(Preparation.Prepared == 1 && Preparation.Reused == 0 && Preparation.Deferred == 0 &&
		!Preparation.Cancelled && PreparedRecord && Before && PreparedRecord->PreparedContentId && PreparedRecord->PreparedViews &&
		PreparedRecord->ContentId == Before->ContentId && PreparedRecord->ContentRevision == Before->ContentRevision,
		"automatic package preparation did not admit a canonical-identity-preserving image bundle");
	Require(PreparedRecord->PreparedViews->size() == 2 &&
		std::ranges::any_of(*PreparedRecord->PreparedViews, [](const auto &View) {
			return View.Storage == RenderPreparedTextureStorage::Bc7RgbaSrgb && View.Key.Semantic == RenderPreparedTextureSemantic::SrgbColor;
		}) && std::ranges::any_of(*PreparedRecord->PreparedViews, [](const auto &View) {
			return View.Storage == RenderPreparedTextureStorage::Bc7RgbaUnorm && View.Key.Semantic == RenderPreparedTextureSemantic::LinearData;
		}), "material bindings did not prepare both actual supported BC7 semantic roles");
	const auto Prepared = Producer.CaptureRuntimeAssets();
	const auto PreparedCatalog = Json::parse(Prepared.CatalogJson);
	Require(PreparedCatalog["Version"] == 2 && PreparedCatalog["Assets"].size() == 2 && Prepared.Artifacts.size() == 3,
		"prepared runtime v2 fixture lacks canonical and derived closure");
	const auto DerivedRelative = "assets/artifacts/" + PreparedRecord->PreparedContentId->ToString() + ".gasset";
	const auto Derived = std::ranges::find(Prepared.Artifacts, DerivedRelative, &AssetArtifactFile::RelativePath);
	Require(Derived != Prepared.Artifacts.end() && Derived->Bytes && !Derived->Bytes->empty(), "prepared fixture has no encoded artifact");

	// Append a closed fixture to a copy. The original payload and its v1
	// assertions remain untouched; every v2 record has exactly ten fields.
	auto Payload = BasePayload;
	auto Catalog = Json::parse(Payload.Assets.CatalogJson);
	Require(Catalog.value("Format", "") == "GargantuanRuntimeAssets" &&
		(Catalog.value("Version", 0) == 1 || Catalog.value("Version", 0) == 2), "base package runtime catalog is unsupported");
	for (auto &Record : Catalog["Assets"]) {
		Require(Record["Reference"] != ImageReference && Record["Reference"] != MaterialReference,
			"prepared qualification identifiers collide with the base capture");
		if (!Record.contains("PreparedContentId")) Record["PreparedContentId"] = nullptr;
		if (!Record.contains("PreparedDiagnostic")) Record["PreparedDiagnostic"] = nullptr;
	}
	for (const auto &Record : PreparedCatalog["Assets"]) Catalog["Assets"].push_back(Record);
	Catalog["Version"] = 2; Payload.Assets.CatalogJson = Catalog.dump();
	for (const auto &Artifact : Prepared.Artifacts) {
		const auto Existing = std::ranges::find(Payload.Assets.Artifacts, Artifact.RelativePath, &AssetArtifactFile::RelativePath);
		if (Existing == Payload.Assets.Artifacts.end()) Payload.Assets.Artifacts.push_back(Artifact);
		else Require(Existing->Bytes && *Existing->Bytes == *Artifact.Bytes, "canonical package artifact identity collision");
	}
	std::ranges::sort(Payload.Assets.Artifacts, {}, &AssetArtifactFile::RelativePath);
	{
		auto UnknownVersion=Payload;auto Unsupported=Catalog;
		Unsupported["Version"]=std::uint64_t(4'294'967'298ull);UnknownVersion.Assets.CatalogJson=Unsupported.dump();
		const auto Refused=Build(UnknownVersion,Runtime,FreshRoot/"UnknownVersion");
		Require(!Refused.Ok && HasError(Refused.Diagnostics),"unknown high runtime catalog version narrowed into v2");
	}
	const auto A = FreshRoot / "A", B = FreshRoot / "B", Relocated = FreshRoot / "R";
	const auto First = Build(Payload, Runtime, A);
	const auto Second = Build(Payload, Runtime, B);
	Require(First.Ok && Second.Ok && !HasError(First.Diagnostics) && !HasError(Second.Diagnostics), "prepared package build failed");
	Require(First.ManifestSha256 == Second.ManifestSha256 && ReadText(A / "game.package.json") == ReadText(B / "game.package.json") &&
		ReadText(A / "content/assets/catalog.json") == ReadText(B / "content/assets/catalog.json"),
		"identical prepared package inputs produced different package identities or catalogs");
	Require(!HasError(PackageBuilder::Validate(A)) && !HasError(PackageBuilder::Validate(B)), "built prepared package failed validation");
	const auto Manifest = Json::parse(ReadText(A / "game.package.json"));
	const auto PackageDerived = std::string("content/") + DerivedRelative;
	Require(std::ranges::count_if(Manifest["Content"], [&](const Json &Entry) {
		return Entry.value("Path", "") == PackageDerived && Entry.value("Category", "") == "Asset";
	}) == 1, "prepared artifact has no unique declared package integrity entry");
	const std::string DerivedBytes(reinterpret_cast<const char *>(Derived->Bytes->data()), Derived->Bytes->size());
	Require(ReadText(A / PackageDerived) == DerivedBytes && ReadText(B / PackageDerived) == DerivedBytes,
		"package copied different prepared artifact bytes");
	CopyPackage(A, Relocated);
	Require(!HasError(PackageBuilder::Validate(Relocated)), "relocated prepared package depended on its original directory");
	for (const auto &Root : {A, Relocated}) {
		std::vector<PackageDiagnostic> Diagnostics;
		const auto Loaded = PackageBuilder::Load(Root, Diagnostics);
		Require(Loaded && !HasError(Diagnostics) && Loaded->Assets.CatalogJson == Payload.Assets.CatalogJson,
			"validated prepared package did not load its exact runtime catalog");
		AssetService Consumer;
		Consumer.LoadRuntimeAssetSnapshot(Loaded->Assets);
		const auto Record = Consumer.GetAsset(ImageReference);
		Require(Record && Record->State == AssetState::Ready && Record->ContentId == Before->ContentId &&
			Record->PreparedContentId == PreparedRecord->PreparedContentId && Record->PreparedViews && !Record->PreparedDiagnostic,
			"actual loaded/relocated package did not restore canonical and prepared owner state");
		const auto LoadedDerived = std::ranges::find(Loaded->Assets.Artifacts, DerivedRelative, &AssetArtifactFile::RelativePath);
		Require(LoadedDerived != Loaded->Assets.Artifacts.end() && *LoadedDerived->Bytes == *Derived->Bytes,
			"package load omitted or changed the prepared artifact closure");
	}

	for (const bool Corrupt : {false, true}) {
		auto Broken = Payload;
		const auto At = std::ranges::find(Broken.Assets.Artifacts, DerivedRelative, &AssetArtifactFile::RelativePath);
		Require(At != Broken.Assets.Artifacts.end(), "prepared failure control lacks its declared bundle");
		if (Corrupt) {
			auto Bytes = std::make_shared<std::vector<std::uint8_t>>(*At->Bytes); Bytes->back() ^= 1; At->Bytes = Bytes;
		} else Broken.Assets.Artifacts.erase(At);
		const auto Output = FreshRoot / (Corrupt ? "IC" : "IM");
		const auto Refused = Build(Broken, Runtime, Output);
		Require(!Refused.Ok && HasError(Refused.Diagnostics) && !std::filesystem::exists(Output),
			"package build bypassed integrity for missing/corrupt declared prepared content");
		// An owner-only captured snapshot has a different contract: optional
		// cache failure falls back without making its canonical image Failed.
		AssetService Fallback;
		Fallback.LoadRuntimeAssetSnapshot(Broken.Assets);
		const auto Record = Fallback.GetAsset(ImageReference);
		Require(Record && Record->State == AssetState::Ready && Record->ContentId == Before->ContentId &&
			!Record->PreparedContentId && !Record->PreparedViews && Record->PreparedDiagnostic,
			"owner-only snapshot cache failure damaged canonical availability or lacked a bounded diagnostic");
		const auto Damaged = FreshRoot / (Corrupt ? "DC" : "DM");
		CopyPackage(A, Damaged);
		if (Corrupt) WriteText(Damaged / PackageDerived, DerivedBytes + "corrupt");
		else Require(std::filesystem::remove(Damaged / PackageDerived), "missing-file control could not remove its owned artifact");
		Require(HasError(PackageBuilder::Validate(Damaged)), "package validation ignored damaged declared prepared content");
		std::vector<PackageDiagnostic> Diagnostics;
		Require(!PackageBuilder::Load(Damaged, Diagnostics) && HasError(Diagnostics),
			"package load silently used owner fallback to bypass manifest integrity");
	}

	// Construct the admitted application document through native instances and
	// the established serializer/extractor, rather than hand-writing its schema.
	auto ApplicationWorld = std::make_shared<DataModel>();
	struct ReleaseWorld final {
		std::shared_ptr<DataModel> World;
		~ReleaseWorld() { if (World) World->Destroy(); }
	} Release{ApplicationWorld};
	auto FolderValue = std::make_shared<Folder>();
	FolderValue->SetName("PreparedAssets"); FolderValue->SetArchivable(true); FolderValue->SetParent(ApplicationWorld);
	// SelectAssets already treats authored asset-valued attributes as explicit
	// closure roots. Declare the material too; this tests selection/persistence,
	// not a new capability to display a material through ImageLabel.
	Require(FolderValue->ApplyAttributeMutation("PreparedMaterial", WireValue(MaterialReference), ScriptSecurityContext::CoreTrusted()) ==
		MutationStatus::Success, "native application material dependency declaration failed");
	Require(FolderValue->ApplyAttributeMutation("UnrelatedNumber", WireValue(7), ScriptSecurityContext::CoreTrusted()) ==
		MutationStatus::Success, "native application non-string attribute fixture failed");
	auto Entry = std::make_shared<Script>();
	Entry->SetArchivable(true); Entry->SetRunContext(Enums::RunContext::Client); Entry->SetSource("-- prepared asset selection fixture");
	Entry->SetParent(FolderValue);
	auto Image = std::make_shared<ImageLabel>();
	Image->SetArchivable(true); Image->SetImage(ImageReference); Image->SetParent(FolderValue);
	ApplicationWorld->SetApplicationEntry(Entry->GetSourceId());
	ApplicationWorld->MarkPersistenceSubtreeArchivable();
	std::shared_ptr<Instance> ApplicationRoot = ApplicationWorld;
	auto Project = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, ApplicationRoot);
	const auto Template = application_template::Extract(Project, Entry->GetSourceId());
	const auto Selected = application_template::SelectAssets(Template, Payload.Assets);
	const auto SelectedCatalog = Json::parse(Selected.CatalogJson);
	{
		auto Malformed = Json::parse(Template);
		Malformed["Template"]["Attributes"]["PreparedMaterial"] = {{"Type", "String"}, {"Value", 42}};
		bool Refused = false;
		try { (void)application_template::SelectAssets(Malformed.dump(), Payload.Assets); }
		catch (const std::invalid_argument &) { Refused = true; }
		Require(Refused, "application asset selection accepted malformed encoded attributes");
	}
	Require(SelectedCatalog["Version"] == 2 && SelectedCatalog["Assets"].size() == 2 &&
		std::ranges::any_of(SelectedCatalog["Assets"], [&](const Json &Record) {
			return Record["Reference"] == ImageReference && Record["PreparedContentId"] == PreparedRecord->PreparedContentId->ToString();
		}) && std::ranges::any_of(SelectedCatalog["Assets"], [&](const Json &Record) { return Record["Reference"] == MaterialReference; }) &&
		Selected.Artifacts.size() == 3, "application selection lost the selected prepared closure or retained unrelated assets");
	AssetService ApplicationAssets;
	ApplicationAssets.LoadRuntimeAssetSnapshot(Selected);
	const auto SelectedImage = ApplicationAssets.GetAsset(ImageReference);
	Require(SelectedImage && SelectedImage->PreparedContentId == PreparedRecord->PreparedContentId && SelectedImage->PreparedViews,
		"selected application snapshot omitted prepared artifact bytes");
	std::cout << "[Package:PreparedTexture] Determinism, integrity, relocation, owner fallback and application closure passed\n";
}
