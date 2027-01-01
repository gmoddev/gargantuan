// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "ApplicationTemplate.hpp"
#include "gargantuan/packaging/PackageBuilder.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/assets/AssetTypes.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/persistence/PersistenceProvider.hpp"
#include "serialization/JsonCodec.hpp"

#include <algorithm>
#include <array>
#include <sstream>
#include <unordered_set>

namespace gargantuan::application_template {
	namespace {
		using Json = JsonCodec::Json;
		std::string Digest(std::string_view Value) {
			return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Value.data()), Value.size())).ToString();
		}
		Json WorldProperties(std::string_view Project) {
			const auto Scene = JsonCodec::Parse(Project, 16 * 1024 * 1024, "world compatibility");
			if (!Scene || !Scene->is_object() || !Scene->contains("Properties") || !Scene->at("Properties").is_object())
				throw std::invalid_argument("[WorldSave:Compatibility] Invalid gameplay document");
			return Scene->at("Properties");
		}
		std::string ReadDeclaration(const Json &Properties, const char *Name, std::size_t Maximum) {
			if (!Properties.contains(Name)) return {};
			const auto &Value = Properties.at(Name);
			if (!Value.is_object() || Value.size() != 1 || !Value.contains("String") || !Value.at("String").is_string())
				throw std::invalid_argument("[WorldSave:Compatibility] Expected a string declaration");
			auto Text = Value.at("String").get<std::string>();
			if (Text.size() > Maximum || !IsPersistenceUtf8(Text) ||
				std::ranges::any_of(Text, [](unsigned char Byte) { return Byte < 32 || Byte == 127; }))
				throw std::invalid_argument("[WorldSave:Compatibility] Declaration exceeds its bounds");
			return Text;
		}
	}

	std::optional<std::string> DeclaredWorldBaseline(const ProjectId &Identity, std::string_view Project,
		std::string_view PreRunSource) {
		const auto Properties = WorldProperties(Project);
		const auto Data = ReadDeclaration(Properties, "WorldDataVersion", 96);
		const auto Generator = ReadDeclaration(Properties, "WorldGeneratorVersion", 96);
		if (Data.empty() && Generator.empty()) return {};
		if (!Identity.IsValid() || Data.empty() || Generator.empty())
			throw std::invalid_argument("[WorldSave:Compatibility] Both world data and generator versions are required");
		// The creator explicitly owns data/generator compatibility. Package hashes,
		// script bytes and replaceable asset catalogs are not persistent format IDs.
		return "world-v2/" + Digest(Json{{"Project", Identity.ToString()}, {"Runtime", RuntimeCompatibilityVersion},
			{"Data", Data}, {"Generator", Generator}, {"Schema", Digest(PreRunSource)}}.dump());
	}

	std::vector<std::string> CompatibleWorldBaselines(std::string_view Project) {
		const auto Properties = WorldProperties(Project);
		const auto Text = ReadDeclaration(Properties, "WorldCompatibleBaselines", 16 * 512 + 128);
		if (Text.empty()) return {};
		if (ReadDeclaration(Properties, "WorldDataVersion", 96).empty() ||
			ReadDeclaration(Properties, "WorldGeneratorVersion", 96).empty())
			throw std::invalid_argument("[WorldSave:Compatibility] Predecessors require an explicit world contract");
		const auto Values = JsonCodec::Parse(Text, 16 * 512 + 128, "compatible world baselines");
		if (!Values || !Values->is_array() || Values->size() > 16)
			throw std::invalid_argument("[WorldSave:Compatibility] Expected at most 16 predecessor baselines");
		std::vector<std::string> Result;
		for (const auto &Value : *Values) {
			if (!Value.is_string()) throw std::invalid_argument("[WorldSave:Compatibility] Invalid predecessor baseline");
			const auto Baseline = Value.get<std::string>();
			const bool Hex = [](std::string_view Part) {
				return Part.size() == 64 && std::ranges::all_of(Part, [](char Byte) {
					return (Byte >= '0' && Byte <= '9') || (Byte >= 'a' && Byte <= 'f');
				});
			}(Baseline.starts_with("world-v2/") ? std::string_view(Baseline).substr(9) : std::string_view{});
			// Legacy: four SHA-256 components, including the possibly empty content
			// manifest component used by Studio. Admit exact generated spellings only.
			bool Legacy = !Baseline.empty() && Baseline.size() <= 259;
			std::size_t Begin = 0, Parts = 0;
			while (Legacy && Begin <= Baseline.size()) {
				const auto End = Baseline.find('/', Begin);
				const auto Part = std::string_view(Baseline).substr(Begin, End == std::string::npos ? End : End - Begin);
				Legacy = (Part.size() == 64 || (Parts == 2 && Part.empty())) &&
					std::ranges::all_of(Part, [](char Byte) { return (Byte >= '0' && Byte <= '9') || (Byte >= 'a' && Byte <= 'f'); });
				++Parts;
				if (End == std::string::npos) break;
				Begin = End + 1;
			}
			if ((!Hex && !(Legacy && Parts == 4)) || std::ranges::find(Result, Baseline) != Result.end())
				throw std::invalid_argument("[WorldSave:Compatibility] Invalid or duplicate predecessor baseline");
			Result.push_back(Baseline);
		}
		return Result;
	}

	std::string WorldBaseline(const RuntimePackagePayload &Package) {
		if (const auto Declared = DeclaredWorldBaseline(Package.Inspection.Identity, Package.ProjectJson, Package.PreRunSource.value_or("")))
			return *Declared;
		const auto Gameplay = Package.LegacyWorldProjectSha256 ? *Package.LegacyWorldProjectSha256 : Digest(Package.ProjectJson);
		return Gameplay + "/" + Digest(Package.Assets.CatalogJson) + "/" +
			Package.ContentManifestDigest.ToString() + "/" + Digest(Package.PreRunSource.value_or(""));
	}
	bool MatchesWorldBaseline(const RuntimePackagePayload &Package, std::string_view Baseline) {
		if (WorldBaseline(Package) == Baseline) return true;
		const auto Accepted = CompatibleWorldBaselines(Package.ProjectJson);
		return std::ranges::find(Accepted, Baseline) != Accepted.end();
	}

	namespace {
		using Json = JsonCodec::Json;
		[[noreturn]] void Invalid(const char *Reason) { throw std::invalid_argument(std::string("[Package:Application] ") + Reason); }
		bool IsEntry(const Json &Node, std::string_view SourceId) {
			const auto &Props = Node.at("Properties");
			return Node.at("ClassName") == "Script" && Props.contains("SourceId") &&
				Props.at("SourceId").at("String").get_ref<const std::string &>() == SourceId;
		}

		Json Admit(std::string_view Text) {
			auto Parsed = JsonCodec::Parse(Text, MaximumBytes, "application template");
			if (!Parsed || !Parsed->is_object() || Parsed->size() != 3 || Parsed->at("Version") != 1)
				Invalid("Unsupported application template");
			const auto &Entry = Parsed->at("Entry").get_ref<const std::string &>();
			const auto &Folder = Parsed->at("Template");
			if (!ProjectId::Parse(Entry) || Folder.at("ClassName") != "Folder" || Folder.at("Version") != 5)
				Invalid("Invalid application entry binding");
			if (std::ranges::count_if(Folder.at("Children"), [&](const Json &Child) { return IsEntry(Child, Entry); }) != 1)
				Invalid("Entry must identify one direct client Script in the application Folder");
			std::vector<const Json *> Pending{&Folder};
			std::unordered_set<std::uint32_t> Ids;
			std::unordered_set<std::string> SourceIds;
			std::vector<std::uint32_t> Targets;
			std::size_t Viewports = 0;
			while (!Pending.empty()) {
				const auto &Node = *Pending.back();
				Pending.pop_back();
				const auto &Class = Node.at("ClassName").get_ref<const std::string &>();
				if (!ApplicationPresentation::SupportsClass(Class) ||
					Node.at("ClassSchemaId") != SchemaId::FromNativeName("Engine", Class).ToString())
					Invalid("Template contains a class outside the admitted presentation surface");
				const auto Id = JsonCodec::DecodeUnsigned32(Node.at("NodeId"));
				if (!Id || !*Id || !Ids.insert(*Id).second) Invalid("Invalid template node identity");
				const auto &Props = Node.at("Properties");
				if (Class == "ViewportFrame" && ++Viewports > 8) Invalid("Too many viewports");
				if (Class == "Script" || Class == "ModuleScript") {
					const auto &Source = Props.at("SourceId").at("String").get_ref<const std::string &>();
					if (!ProjectId::Parse(Source) || !SourceIds.insert(Source).second) Invalid("Invalid template source identity");
					if (Class == "Script" && Props.at("RunContext").at("EnumItem") != Json::array({"RunContext", "Client"}))
						Invalid("Template scripts require client context");
					if (Source == Entry && Props.at("Enabled").at("Bool") != true) Invalid("Entry is disabled");
				}
				for (const auto &[Name, Value] : Props.items()) {
					if (!Value.contains("InstanceReference") || Value.at("InstanceReference").is_null()) continue;
					const auto Target = JsonCodec::DecodeUnsigned32(Value.at("InstanceReference"));
					if (!Target || !*Target || Targets.size() >= 16384) Invalid("Invalid application reference");
					Targets.push_back(*Target);
				}
				const auto &Children = Node.at("Children");
				if (!Children.is_array() || Children.size() + Pending.size() > 1024 - Ids.size())
					Invalid("Template exceeds the application object limit");
				for (const auto &Child : Children) Pending.push_back(&Child);
			}
			for (const auto Target : Targets) if (!Ids.contains(Target)) Invalid("Application reference leaves the template");
			return std::move(*Parsed);
		}
	}

	const Instance *FindFolder(const DataModel &World) {
		const auto &Id = World.GetApplicationEntry();
		if (Id.empty()) return nullptr;
		const Instance *Found = nullptr;
		for (const auto &Child : World.Children) {
			if (Child->GetClassName() != "Folder") continue;
			for (const auto &Node : Child->Children) {
				const auto Entry = std::dynamic_pointer_cast<Script>(Node);
				if (!Entry || Entry->GetSourceId() != Id) continue;
				if (Found) Invalid("Application entry is ambiguous");
				Found = Child.get();
			}
		}
		if (!Found) Invalid("Application entry has no direct Folder");
		return Found;
	}

	Bindings GetBindings(std::string_view Template) {
		const auto Document = Admit(Template);
		Bindings Result;
		std::vector<std::string> Path;
		const auto Visit = [&](auto &Self, const Json &Node) -> void {
			Path.push_back(Node.at("Name").get<std::string>());
			const auto Class = Node.at("ClassName").get<std::string>();
			if (Class == "Script" || Class == "ModuleScript") {
				const auto &Properties = Node.at("Properties");
				const auto Id = Properties.at("SourceId").at("String").get<std::string>();
				const auto Source = Properties.contains("Source") ? Properties.at("Source").at("String").get<std::string>() : std::string{};
				Result.emplace(Id, SourceBinding{Path, Class, Source});
			}
			for (const auto &Child : Node.at("Children")) Self(Self, Child);
			Path.pop_back();
		};
		Visit(Visit, Document.at("Template"));
		return Result;
	}

	std::string Extract(std::string &Project, std::string_view SourceId) {
		auto Scene = JsonCodec::Parse(Project, 16 * 1024 * 1024, "application capture");
		if (!Scene || !ProjectId::Parse(SourceId)) Invalid("Invalid application project or entry identity");
		auto &Children = Scene->at("Children");
		const auto Folder = std::ranges::find_if(Children, [&](const Json &Child) {
			return Child.at("ClassName") == "Folder" && std::ranges::any_of(Child.at("Children"),
				[&](const Json &Node) { return IsEntry(Node, SourceId); });
		});
		if (Folder == Children.end()) Invalid("Designated entry is missing from its application Folder");
		auto Template = std::move(*Folder);
		Children.erase(Folder);
		Scene->at("Properties").erase("ApplicationEntry");
		Template["Version"] = 5;
		std::unordered_set<std::uint32_t> ApplicationIds;
		std::vector<const Json *> Pending{&Template};
		while (!Pending.empty()) {
			const auto &Node = *Pending.back();
			Pending.pop_back();
			ApplicationIds.insert(Node.at("NodeId").get<std::uint32_t>());
			for (const auto &Child : Node.at("Children")) Pending.push_back(&Child);
		}
		Pending.push_back(&*Scene);
		while (!Pending.empty()) {
			const auto &Node = *Pending.back();
			Pending.pop_back();
			for (const auto &[Name, Property] : Node.at("Properties").items()) {
				if (Property.contains("InstanceReference") && Property.at("InstanceReference").is_number_unsigned() &&
					ApplicationIds.contains(Property.at("InstanceReference").get<std::uint32_t>()))
					Invalid("Gameplay reference crosses the application boundary");
			}
			for (const auto &Child : Node.at("Children")) Pending.push_back(&Child);
		}
		auto Packed = JsonCodec::Encode(Json{{"Version", 1}, {"Entry", std::string(SourceId)}, {"Template", std::move(Template)}}, "application template");
		if (!Packed) Invalid("Application template encoding failed");
		Validate(*Packed);
		auto Gameplay = JsonCodec::Encode(*Scene, "gameplay projection");
		if (!Gameplay || !InstanceSerialization::InspectTerrainManifest(*Gameplay)) Invalid("Gameplay reference crosses the application boundary");
		Project = std::move(*Gameplay);
		return std::move(*Packed);
	}

	void Validate(std::string_view Template) { (void)Admit(Template); }

	AssetRuntimeSnapshot SelectAssets(std::string_view Template, const AssetRuntimeSnapshot &PackageAssets) {
		const auto Document = Admit(Template);
		auto Catalog = JsonCodec::Parse(PackageAssets.CatalogJson, 1024 * 1024, "application asset catalog");
		if (!Catalog) Invalid("Invalid runtime asset catalog");
		auto &Records = Catalog->at("Assets");
		std::unordered_map<std::string, const Json *> ById;
		for (const auto &Record : Records) ById.emplace(Record.at("AssetId").get<std::string>(), &Record);
		std::vector<const Json *> Nodes{&Document.at("Template")};
		std::vector<std::string> Pending;
		while (!Nodes.empty()) {
			const auto &Node = *Nodes.back();
			Nodes.pop_back();
			for (const auto &[Name, Value] : Node.at("Properties").items()) {
				if (Name == "Source" || !Value.contains("String")) continue;
				const auto &Reference = Value.at("String").get_ref<const std::string &>();
				if (Reference.starts_with("asset://")) Pending.push_back(Reference.substr(8));
			}
			for (const auto &[Name, Encoded] : Node.at("Attributes").items()) {
				const auto Value = JsonCodec::DecodeWireValue(Encoded);
				if (!Value) Invalid("Invalid encoded application attribute");
				const auto *Reference = std::get_if<std::string>(&*Value);
				if (Reference && Reference->starts_with("asset://")) Pending.push_back(Reference->substr(8));
			}
			for (const auto &Child : Node.at("Children")) Nodes.push_back(&Child);
		}
		std::unordered_set<std::string> Selected, Files;
		while (!Pending.empty()) {
			auto Id = std::move(Pending.back());
			Pending.pop_back();
			if (!Selected.insert(Id).second) continue;
			const auto Found = ById.find(Id);
			if (Found == ById.end()) Invalid("An application asset is missing from the package");
			const auto &Record = *Found->second;
			Files.insert("assets/artifacts/" + Record.at("ContentId").get<std::string>() + ".gasset");
			if (Record.contains("PreparedContentId") && Record["PreparedContentId"].is_string())
				Files.insert("assets/artifacts/" + Record["PreparedContentId"].get<std::string>() + ".gasset");
			for (const auto &Dependency : Record.at("Dependencies")) Pending.push_back(Dependency.get<std::string>());
		}
		Json Kept = Json::array();
		for (const auto &Record : Records)
			if (Selected.contains(Record.at("AssetId").get_ref<const std::string &>())) Kept.push_back(Record);
		Records = std::move(Kept);
		AssetRuntimeSnapshot Result{Catalog->dump(), {}};
		for (const auto &File : PackageAssets.Artifacts)
			if (Files.contains(File.RelativePath)) Result.Artifacts.push_back(File);
		if (Result.Artifacts.size() != Files.size()) Invalid("An application artifact is missing from the package");
		return Result;
	}

	Graph Load(std::string_view Template) {
		const auto Document = Admit(Template);
		std::istringstream Input(Document.at("Template").dump());
		auto Decoded = InstanceSerialization::DeserializeDetached(InstanceSerialization::InstanceFormat::Json, Input);
		if (!Decoded.Ok || !Decoded.Instance) Invalid("Unable to materialize the admitted template");
		Graph Result{ApplicationPresentation::CreateGraph(), {}};
		Decoded.Instance->SetParent(Result.World);
		for (const auto &Child : Decoded.Instance->Children) {
			auto Candidate = std::dynamic_pointer_cast<Script>(Child);
			if (Candidate && Candidate->GetSourceId() == Document.at("Entry")) Result.Entry = std::move(Candidate);
		}
		if (!Result.Entry) Invalid("Materialized application entry is missing");
		return Result;
	}
}
