#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"

#include <Luau/Compiler.h>
#include <lua.h>

#include <chrono>
#include <algorithm>
#include <any>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string_view>
#include <variant>

namespace {
	bool CheckScriptProperties(const std::shared_ptr<gargantuan::DataModel> &World) {
		gargantuan::ScriptEngine Runtime(World);
		const auto Bytecode = Luau::compile(R"(
			local Custom = Instance.new("Game.AChild")
			Custom.Parent = game
			assert(Custom.Health == 100 and Custom.Aggressive and Custom.Nameplate == "")
			Custom.Health = 23
			Custom.Aggressive = false
			Custom.Nameplate = "Guard"
			assert(not pcall(function() Custom.Health = 0.5 end))
			assert(Custom.Health == 23 and not Custom.Aggressive and Custom.Nameplate == "Guard")

			local Part = Instance.new("Part")
			Part.Parent = game
			local Extension = "Game.Bootstrap.PartState"
			assert(Part:GetExtensionProperty(Extension, "Damage") == 0)
			Part:SetExtensionProperty(Extension, "Damage", 17)
			assert(not pcall(function() Part:SetExtensionProperty(Extension, "Damage", 1.5) end))
			local Suffix = string.char(0) .. "suffix"
			assert(not pcall(function() Part:GetExtensionProperty(Extension .. Suffix, "Damage") end))
			assert(not pcall(function() Part:SetExtensionProperty(Extension, "Damage" .. Suffix, 22) end))
			assert(Part:GetExtensionProperty(Extension, "Damage") == 17)

			local Changes = 0
			Part:GetAttributeChangedSignal("Key"):Connect(function() Changes += 1 end)
			Part:SetAttribute("Key", true)
			Part:SetAttribute("Key", true)
			assert(not pcall(function() Part:SetAttribute("Key" .. Suffix, false) end))
			assert(not pcall(function() Part:GetAttribute("Key" .. Suffix) end))
			assert(not pcall(function() Part:GetAttributeChangedSignal("Key" .. Suffix) end))
			assert(Changes == 1 and Part:GetAttribute("Key") and Part:GetAttributes().Key)
			Part:SetAttribute("Key", nil)
			assert(Changes == 2 and Part:GetAttribute("Key") == nil)

			Custom:Destroy()
			local Ok, Message = pcall(function() return Custom.Health end)
			assert(not Ok and string.find(Message, "Game.AChild.Health", 1, true))
			Part:Destroy()
		)");
		if (luau_load(Runtime.L, "InstanceProperties", Bytecode.data(), Bytecode.size(), 0) == LUA_OK &&
			lua_pcall(Runtime.L, 0, 0, 0) == LUA_OK) return true;
		const auto *Error = lua_tostring(Runtime.L, -1);
		std::cerr << "[Instance:Luau] " << (Error ? Error : "Unknown script error") << '\n';
		return false;
	}
}

int main() {
	using namespace gargantuan;
	const auto root = std::filesystem::temp_directory_path() /
		("gargantuan-prerun-bootstrap-" + std::to_string(
			std::chrono::steady_clock::now().time_since_epoch().count()
		));
	struct Cleanup {
		std::filesystem::path Root;
		~Cleanup() { std::filesystem::remove_all(Root); }
	} cleanup{root};
	std::filesystem::create_directories(root / ".gargantuan");
	std::ofstream source(root / ".gargantuan" / "prerun.luau", std::ios::binary);
	source << R"(Schema:RegisterEnum({
		Namespace = "Game",
		Name = "BootstrapState",
		Version = 1,
		Items = { Ready = 1 },
	})
	Schema:RegisterExtension({
		Namespace = "Game.Bootstrap",
		Name = "PartState",
		Version = 1,
		Target = "Engine.BasePart",
		Properties = { Damage = { Type = "Integer", Default = 0 } },
	})
	Schema:RegisterClass({
		Namespace = "Game",
		Name = "AChild",
		Version = 1,
		Base = "Game.ZParent",
		Properties = { Aggressive = { Type = "Boolean", Default = true } },
	})
	Schema:RegisterClass({
		Namespace = "Game",
		Name = "ZParent",
		Version = 1,
		Base = "Engine.Folder",
		Properties = {
			Health = { Type = "Integer", Default = 100 },
			Nameplate = { Type = "String", Default = "" },
		},
	})
	Schema:RegisterClass({
		Namespace = "Game",
		Name = "Folder",
		Version = 1,
		Base = "Engine.Folder",
		Properties = { Marker = { Type = "Integer", Default = 0 } },
	})
	Schema:RegisterClass({
		Namespace = "Game",
		Name = "DataModel",
		Version = 1,
		Base = "Engine.Folder",
		Properties = { Marker = { Type = "Integer", Default = 0 } },
	}))";
	source.close();

	try {
		BootstrapProjectRuntimeSchema(root);
		const auto &lifecycle = GetRuntimeSchemaLifecycle();
		if (lifecycle.GetActiveGeneration() != 1 ||
			lifecycle.GetActiveRegistry()->FindEnumByName("Game.BootstrapState") == nullptr ||
			lifecycle.GetActiveRegistry()->FindExtensionByName("Game.Bootstrap.PartState") == nullptr ||
			lifecycle.GetActiveRegistry()->FindClassByName("Game.ZParent") == nullptr ||
			lifecycle.GetActiveRegistry()->FindClassByName("Game.AChild") == nullptr) {
			std::cerr << "Project startup did not publish one complete generation\n";
			return 1;
		}
		auto world = std::make_shared<DataModel>();
		if (!world) return 1;
		auto custom = InstanceClassRegistry::ConstructByName("Game.AChild");
		if (!custom || custom->GetClassName() != "Game.AChild" || !custom->IsA("Game.AChild") ||
			!custom->IsA("Game.ZParent") || !custom->IsA("Engine.Folder") ||
			!custom->IsA("Engine.Instance") || custom->IsA("Engine.Part")) {
			std::cerr << "Custom class construction or schema inheritance is invalid\n";
			return 1;
		}
		auto *health = custom->FindProperty("Health");
		auto *aggressive = custom->FindProperty("Aggressive");
		if (!health || !aggressive || std::any_cast<int>(health->Read(custom.get())) != 100 ||
			!std::any_cast<bool>(aggressive->Read(custom.get()))) {
			std::cerr << "Custom class inherited defaults are invalid\n";
			return 1;
		}
		if (custom->ApplyPropertyMutation("Health", 75, Enums::Permission::None,
			ScriptSecurityContext::CoreTrusted()) != MutationStatus::Success ||
			std::any_cast<int>(health->Read(custom.get())) != 75) {
			std::cerr << "Custom class property mutation was rejected\n";
			return 1;
		}
		const auto &Active = *lifecycle.GetActiveRegistry();
		const auto Classes = Active.EnumerateClasses();
		for (const auto *Class : Classes) {
			const auto Matches = std::ranges::count(Classes, Class->ClassName, &SchemaClassDefinition::ClassName);
			if (Active.FindClassByName(Class->CanonicalName) != Class ||
				Active.FindClassByName(Class->ClassName) != (Matches == 1 ? Class : nullptr)) {
				std::cerr << "[Schema:Bootstrap] Native or project class lookup differs from the frozen definitions\n";
				return 1;
			}
		}
		if (Active.FindClassByName("Folder") || Active.FindClassByName("DataModel") ||
			!Active.FindClassByName("Engine.Folder") || !Active.FindClassByName("Game.Folder") ||
			Active.FindClassByName("AChild") != Active.FindClassByName("Game.AChild") ||
			Active.FindClassByName("BootstrapState") || Active.FindClassByName("PartState") ||
			Active.FindClassByName("MissingClass")) {
			std::cerr << "[Schema:Bootstrap] Frozen short class names lost their identity or ambiguity\n";
			return 1;
		}
		auto collidingName = InstanceClassRegistry::ConstructByName("Game.Folder");
		if (!collidingName) {
			std::cerr << "Namespaced short-name collision class was not constructible\n";
			return 1;
		}
		const auto QueryRoot = InstanceClassRegistry::ConstructByName("Engine.Folder");
		if (!QueryRoot) return 1;
		collidingName->SetParent(QueryRoot);
		custom->SetParent(collidingName);
		if (QueryRoot->FindFirstDescendantOfClass("Folder") || QueryRoot->FindFirstDescendantWhichIsA("Folder") ||
			QueryRoot->FindFirstDescendantOfClass("Engine.Folder") ||
			QueryRoot->FindFirstChildOfClass("Game.Folder", false) != collidingName ||
			QueryRoot->FindFirstDescendantWhichIsA("Engine.Folder") != collidingName ||
			QueryRoot->FindFirstDescendantWhichIsA("Game.ZParent") != custom ||
			QueryRoot->FindFirstDescendantOfClass("AChild") != custom ||
			custom->FindFirstAncestorOfClass("Engine.Folder") != QueryRoot || custom->FindFirstAncestorWhichIsA("Folder") ||
			custom->FindFirstAncestorWhichIsA("Engine.Folder") != collidingName) {
			std::cerr << "[Instance:Query] Class queries lost schema identity or short-name ambiguity\n";
			return 1;
		}
		custom->SetParent(nullptr);
		collidingName->SetParent(nullptr);
		std::shared_ptr<Instance> serializableCollision = collidingName;
		const auto serializedCollision = InstanceSerialization::Serialize(
			InstanceSerialization::InstanceFormat::Json, serializableCollision
		);
		if (serializedCollision.find(
			SchemaId::FromCustomClassName("Game", "Folder").ToString()
		) == std::string::npos) {
			std::cerr << "Namespaced short-name collision did not serialize through stable base identity\n";
			return 1;
		}
		auto spoofedDataModel = InstanceClassRegistry::ConstructByName("Game.DataModel");
		if (!spoofedDataModel || spoofedDataModel->GetDataModel() ||
			spoofedDataModel->GetReplicationScopeId().IsValid()) {
			std::cerr << "Project class short name granted native DataModel lifecycle semantics\n";
			return 1;
		}

		// The DataModel publishes its own identity. The other three creations
		// arrive in a subtree batch, with two ambiguous short names.
		const auto Scope = world->GetObjectId();
		collidingName->SetParent(QueryRoot);
		spoofedDataModel->SetParent(QueryRoot);
		QueryRoot->SetParent(world);
		const auto Initial = ChangeJournal::Get().Read({Scope, 1});
		const auto PublishedAs = [&](const Instance &Object, std::string_view Canonical, std::string_view Name) {
			const auto Id = Object.GetObjectId();
			const auto *Definition = Active.FindClassByName(Canonical);
			const ObjectCreatedChange *Creation = nullptr;
			for (const auto &Record : Initial.Records) {
				if (Record.Object != Id) continue;
				if (const auto *Payload = std::get_if<ObjectCreatedChange>(&Record.Payload)) {
					if (Creation) return false;
					Creation = Payload;
				}
			}
			return Definition && Creation && Object.GetClassName() == Name && Creation->ClassName == Name &&
				Creation->ClassSchemaId == Definition->Id && Creation->DefinitionVersion == Definition->DefinitionVersion;
		};
		if (!PublishedAs(*world, "Engine.DataModel", "DataModel") || !PublishedAs(*QueryRoot, "Engine.Folder", "Folder") ||
			!PublishedAs(*collidingName, "Game.Folder", "Game.Folder") ||
			!PublishedAs(*spoofedDataModel, "Game.DataModel", "Game.DataModel")) {
			std::cerr << "[Instance:Publication] Creation lost schema identity or used the wrong class name\n";
			return 1;
		}

		if (!CheckScriptProperties(world)) return 1;

		std::ofstream ExactSource(root / ".gargantuan" / "prerun.luau", std::ios::binary | std::ios::trunc);
		ExactSource << std::string(MaximumPreRunSourceBytes, ' ');
		ExactSource.close();
		auto ExactRead = ReadProjectPreRunSource(root);
		if (!ExactRead || ExactRead->size() != MaximumPreRunSourceBytes) {
			std::cerr << "PreRun source at the exact byte limit was rejected\n";
			return 1;
		}
		std::ofstream OversizedSource(root / ".gargantuan" / "prerun.luau", std::ios::binary | std::ios::trunc);
		OversizedSource << std::string(MaximumPreRunSourceBytes + 1, ' ');
		OversizedSource.close();
		try {
			static_cast<void>(ReadProjectPreRunSource(root));
			std::cerr << "PreRun source over the byte limit was accepted\n";
			return 1;
		} catch (const PreRunRegistrationError &Error) {
			if (Error.GetDiagnostic().Code != PreRunDiagnosticCode::SourceTooLarge) return 1;
		}

		const auto ExternalSource = root.parent_path() / (root.filename().string() + "-external.luau");
		struct ExternalCleanup {
			std::filesystem::path Path;
			~ExternalCleanup() { std::filesystem::remove(Path); }
		} ExternalCleanupGuard{ExternalSource};
		std::ofstream External(ExternalSource, std::ios::binary);
		External << "error('outside project')";
		External.close();
		std::filesystem::remove(root / ".gargantuan" / "prerun.luau");
		std::error_code SymlinkError;
		std::filesystem::create_symlink(ExternalSource, root / ".gargantuan" / "prerun.luau", SymlinkError);
		if (!SymlinkError) {
			try {
				static_cast<void>(ReadProjectPreRunSource(root));
				std::cerr << "PreRun source symlink escaped the project root\n";
				return 1;
			} catch (const PreRunRegistrationError &) {
			}
		} else {
			std::cerr << "PreRun symlink confinement test skipped: " << SymlinkError.message() << '\n';
		}
	} catch (const std::exception &error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
	std::cout << "PreRun bootstrap ordering passed\n";
	return 0;
}
