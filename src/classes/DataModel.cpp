#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/runtime/SpatialDomainMember.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"

#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/classes/ScreenGui.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/services/ActionMap.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/CharacterControlService.hpp"
#include "gargantuan/services/EntitlementService.hpp"
#include "gargantuan/services/InteractionService.hpp"
#include "gargantuan/services/InputService.hpp"
#include "gargantuan/services/Lighting.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/services/Tags.hpp"
#include "gargantuan/services/UserInputService.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <limits>
#include <algorithm>
#include <vector>
#include <stdexcept>

namespace gargantuan {
	namespace {
		thread_local DataModel *DeferredRevisionWorld = nullptr;
		thread_local bool *DeferredRevisionChanged = nullptr;

		ApplicationPresentation *CurrentApplication(lua_State *L, Instance *Receiver) {
			auto *Application = ScriptEngine::Get(L)->GetApplicationPresentation();
			return Application && Application->IsCallerCurrent(*static_cast<DataModel *>(Receiver)) ? Application : nullptr;
		}

		int MenuResult(lua_State *L, bool Value, const char *Code = nullptr, const char *Message = nullptr) {
			lua_createtable(L, 0, Code ? 3 : 2);
			lua_pushboolean(L, !Code);
			lua_setfield(L, -2, "Ok");
			if (Code) {
				lua_pushstring(L, Code);
				lua_setfield(L, -2, "Code");
				lua_pushstring(L, Message);
				lua_setfield(L, -2, "Message");
			} else {
				lua_pushboolean(L, Value);
				lua_setfield(L, -2, "Value");
			}
			lua_setreadonly(L, -1, true);
			return 1;
		}
	}

	int DataModel::SetGameplayInputEnabled(lua_State *L, Instance *Receiver) {
		auto *App = CurrentApplication(L, Receiver);
		if (!App) return MenuResult(L, false, "NotAuthorized", "The local application owns gameplay input.");
		if (!lua_isboolean(L, 2)) return MenuResult(L, false, "InvalidOptions", "Input enablement must be a boolean.");
		const bool Enabled = lua_toboolean(L, 2) != 0;
		App->SetGameplayInput(Enabled);
		return MenuResult(L, App->GameplayInputEnabled);
	}

	int DataModel::SetMainMenu(lua_State *L, Instance *Receiver) {
		auto *App = CurrentApplication(L, Receiver);
		if (!App) return MenuResult(L, false, "NotAuthorized", "A live application entry owns the main menu.");
		std::shared_ptr<ScreenGui> Menu;
		if (!lua_isnil(L, 2)) {
			if (!StackValue<std::shared_ptr<ScreenGui>>::Is(L, 2))
				return MenuResult(L, false, "InvalidMenu", "Select a ScreenGui in the application.");
			Menu = StackValue<std::shared_ptr<ScreenGui>>::From(L, 2);
		}
		if (!App->SetMainMenu(std::move(Menu)))
			return MenuResult(L, false, "InvalidMenu", "The application cannot present this ScreenGui.");
		return MenuResult(L, true);
	}

	int DataModel::SetMainMenuVisible(lua_State *L, Instance *Receiver) {
		auto *App = CurrentApplication(L, Receiver);
		if (!App) return MenuResult(L, false, "NotAuthorized", "A live application entry owns the main menu.");
		if (!lua_isboolean(L, 2)) return MenuResult(L, false, "InvalidOptions", "Visibility must be a boolean.");
		if (!App->SetMainMenuVisible(lua_toboolean(L, 2) != 0))
			return MenuResult(L, false, "NoMenu", "Register an application menu first.");
		return MenuResult(L, App->IsMainMenuVisible());
	}

	int DataModel::IsMainMenuVisible(lua_State *L, Instance *Receiver) {
		const auto *App = CurrentApplication(L, Receiver);
		lua_pushboolean(L, App && App->IsMainMenuVisible());
		return 1;
	}
	void DataModel::InitializeWorldOrigin(WorldOrigin Origin) {
		AssertAuthoritativeMutation("DataModel::InitializeWorldOrigin");
		if (!Origin.IsValid()) throw std::invalid_argument("[World:Coordinates] Origin is out of range");
		// Before publishing an identity, adopting content, or negotiating a session.
		if (Coordinates || Id.IsValid() || GetDestroyed() || IsDestroying() || OwnedInstanceCount != 1 ||
			HasDefaultNetworkSpatialProfile() || !GetChildren().empty())
			throw std::logic_error("[World:Coordinates] Origin requires a fresh DataModel");
		Coordinates = Origin;
	}

	std::vector<std::shared_ptr<SpatialRegion>> DataModel::GetSpatialRegions() const {
		std::vector<std::shared_ptr<SpatialRegion>> Result;
		Result.reserve(SpatialRegions.size());
		for (const auto &[Id, Weak] : SpatialRegions)
			if (auto Region = Weak.lock(); Region && !Region->GetDestroyed() && !Region->IsDestroying())
				Result.push_back(std::move(Region));
		return Result;
	}

	DataModel::~DataModel() {
		// Destroy() must leave final records readable while consumers own this
		// world. Only the final shared-owner release retires the process caches.
		// Do not publish a new identity from a destructor.
		if (Id.IsValid()) {
			ChangeJournal::Get().ReleaseScope(Id);
			RenderDirtyAccumulator::Get().ReleaseScope(Id);
		}
	}

	void DataModel::EnsureAuthoritativeRevisionAvailable() const {
		if (AuthoritativeRevision == std::numeric_limits<std::uint64_t>::max())
			throw std::overflow_error("Authoritative project revision is exhausted");
	}

	void DataModel::CheckDefaultNetworkSpatialParticipant(const Instance &Node, bool SpatialContent) {
		if (SpatialContent) return;
		const auto *Assigned = dynamic_cast<const SpatialDomainMember *>(&Node);
		if (dynamic_cast<const SpatialRegion *>(&Node) || dynamic_cast<const BlockGrid *>(&Node) ||
			(Assigned && Assigned->HasAssignedRegion()))
			throw std::invalid_argument("[Spatial:Network] This session protocol cannot materialize independent domains or native BlockGrid cells");
	}

	std::shared_ptr<const DataModel::DefaultNetworkSpatialProfile> DataModel::AcquireDefaultNetworkSpatialProfile(bool SpatialContent) {
		if (auto Existing = NetworkSpatialProfile.lock()) {
			if (Existing->SpatialContent != SpatialContent) throw std::invalid_argument("[Spatial:Network] Runtime spatial profiles differ");
			return Existing;
		}
		for (const auto &Child : GetDescendants()) CheckDefaultNetworkSpatialParticipant(*Child, SpatialContent);
		auto Profile = std::make_shared<const DefaultNetworkSpatialProfile>(DefaultNetworkSpatialProfile{SpatialContent});
		NetworkSpatialProfile = Profile;
		return Profile;
	}

	bool DataModel::HasDeferredRevision() const noexcept {
		return RevisionBatchActive || DeferredRevisionWorld == this;
	}

	void DataModel::AdvanceAuthoritativeRevision() {
		EnsureAuthoritativeRevisionAvailable();
		if (DeferredRevisionWorld == this && DeferredRevisionChanged) {
			*DeferredRevisionChanged = true;
			return;
		}
		if (RevisionBatchActive) {
			RevisionBatchChanged = true;
			return;
		}
		++AuthoritativeRevision;
	}

	void DataModel::BeginAuthoritativeRevisionBatch() {
		EnsureAuthoritativeRevisionAvailable();
		if (RevisionBatchActive) throw std::logic_error("Authoritative project revision batch is already active");
		RevisionBatchActive = true;
		RevisionBatchChanged = false;
	}

	void DataModel::CommitAuthoritativeRevisionBatch() {
		if (!RevisionBatchActive) throw std::logic_error("No authoritative project revision batch is active");
		const bool Changed = RevisionBatchChanged;
		RevisionBatchActive = false;
		RevisionBatchChanged = false;
		if (Changed) AdvanceAuthoritativeRevision();
	}

	void DataModel::CancelAuthoritativeRevisionBatch() noexcept {
		RevisionBatchActive = false;
		RevisionBatchChanged = false;
	}

	bool DataModel::IsProtectedService(const std::shared_ptr<Instance> &InstanceValue) const {
		if (!InstanceValue) return false;
		if (InstanceValue.get() == this) return true;
		if (dynamic_cast<Terrain *>(InstanceValue.get())) return true;
		auto *Definition = InstanceClassRegistry::GetDefinition(InstanceValue.get());
		if (Definition && Definition->Id == SchemaId::FromNativeName("Engine", "PlayerGui")) return true;
		auto Parent = InstanceValue->GetParent();
		if (!Parent || Parent->get() != this) return false;
		if (!Definition) return true;
		return IsProtectedServiceClass(Definition->Id);
	}

	bool DataModel::IsProtectedServiceClass(SchemaId ClassId) const {
		if (ClassId == SchemaId::FromNativeName("Engine", "DataModel") ||
			ClassId == SchemaId::FromNativeName("Engine", "PlayerGui") ||
			ClassId == SchemaId::FromNativeName("Engine", "Terrain")) return true;
		for (const auto &[Name, Id] : GetServiceDefinitions()) {
			(void)Name;
			if (ClassId == Id) return true;
		}
		return false;
	}

	bool DataModel::CanAdoptInstances(std::size_t Count) const {
		return Count <= MaximumPersistenceObjects && OwnedInstanceCount <= MaximumPersistenceObjects - Count;
	}

	void DataModel::AdoptInstances(std::size_t Count) {
		if (!CanAdoptInstances(Count)) throw std::length_error("DataModel object-count limit would be exceeded");
		OwnedInstanceCount += Count;
	}

	void DataModel::ReleaseInstance() noexcept {
		if (OwnedInstanceCount > 1) --OwnedInstanceCount;
	}

	void DataModel::InitializeLoadedProjectRevision() {
		// Canonical services required to inspect an ordinary project are part of
		// project establishment, not a later authoring mutation. Construct them
		// before publishing the initial revision.
		(void)GetService("Workspace");
		(void)GetService("AssetService");
		(void)GetService("Lighting");
		(void)GetService("ReplicatedStorage");
		GetService("StarterGui")->SetArchivable(true);
		std::vector<std::string> CustomServices;
		for (const auto &[Name, Id] : GetServiceDefinitions()) {
			const auto *Definition = InstanceClassRegistry::GetDefinitionBySchemaId(Id);
			if (Definition && Definition->ConstructionKind == SchemaClassConstructionKind::CustomData)
				CustomServices.push_back(Name);
		}
		std::ranges::sort(CustomServices);
		for (const auto &Name : CustomServices) (void)GetService(Name);
		// The editor cannot insert protected services through CreateInstance.
		// Establish persistent input and player-policy roots before revision 1.
		// Players construction does not initialize runtime players or controllers.
		GetService("InputService")->SetArchivable(true);
		GetService("Players")->SetArchivable(true);
		AuthoritativeRevision = InitialProjectRevision;
		Transactions.Reset();
	}

	ScopedAuthoritativeRevisionDeferral::ScopedAuthoritativeRevisionDeferral(DataModel &WorldValue, bool &Changed)
		: World(&WorldValue) {
		if (DeferredRevisionWorld) throw std::logic_error("Authoritative project revision deferral is already active");
		DeferredRevisionWorld = World;
		DeferredRevisionChanged = &Changed;
	}

	ScopedAuthoritativeRevisionDeferral::~ScopedAuthoritativeRevisionDeferral() {
		if (DeferredRevisionWorld == World) {
			DeferredRevisionWorld = nullptr;
			DeferredRevisionChanged = nullptr;
		}
	}

	const DataModel::ServiceDefinitions &DataModel::GetServiceDefinitions() const {
		if (ApplicationGraph) {
			static const ServiceDefinitions Application{
				{"AudioMixService", SchemaId::FromNativeName("Engine", "AudioMixService")},
				{"RunService", SchemaId::FromNativeName("Engine", "RunService")},
				{"SessionService", SchemaId::FromNativeName("Engine", "SessionService")},
				{"WorldSaveService", SchemaId::FromNativeName("Engine", "WorldSaveService")},
				{"ApplicationService", SchemaId::FromNativeName("Engine", "ApplicationService")},
				{"TweenService", SchemaId::FromNativeName("Engine", "TweenService")},
				{"AssetService", SchemaId::FromNativeName("Engine", "AssetService")},
				{"InputService", SchemaId::FromNativeName("Engine", "InputService")},
			};
			return Application;
		}
		static const DataModel::ServiceDefinitions CONSTRUCTORS = {
			{"ActionMap", SchemaId::FromNativeName("Engine", "ActionMap")},
			{"AssetService", SchemaId::FromNativeName("Engine", "AssetService")},
			{"AudioMixService", SchemaId::FromNativeName("Engine", "AudioMixService")},
			{"CharacterControlService", SchemaId::FromNativeName("Engine", "CharacterControlService")},
			{"DataStoreService", SchemaId::FromNativeName("Engine", "DataStoreService")},
			{"WorldSaveService", SchemaId::FromNativeName("Engine", "WorldSaveService")},
			{"EntitlementService", SchemaId::FromNativeName("Engine", "EntitlementService")},
			{"InteractionService", SchemaId::FromNativeName("Engine", "InteractionService")},
			{"InputService", SchemaId::FromNativeName("Engine", "InputService")},
			{"Lighting", SchemaId::FromNativeName("Engine", "Lighting")},
			{"Players", SchemaId::FromNativeName("Engine", "Players")},
			{"ProcessService", SchemaId::FromNativeName("Engine", "ProcessService")},
			{"ReplicatedStorage", SchemaId::FromNativeName("Engine", "ReplicatedStorage")},
			{"RunService", SchemaId::FromNativeName("Engine", "RunService")},
			{"StarterGui", SchemaId::FromNativeName("Engine", "StarterGui")},
			{"Tags", SchemaId::FromNativeName("Engine", "Tags")},
			{"TweenService", SchemaId::FromNativeName("Engine", "TweenService")},
			{"UserInputService", SchemaId::FromNativeName("Engine", "UserInputService")},
			{"Workspace", SchemaId::FromNativeName("Engine", "Workspace")},
		};
		const auto Generation = GetRuntimeSchemaLifecycle().GetActiveGeneration();
		if (RegisteredServices.empty() || ServiceSchemaGeneration != Generation) {
			auto Definitions = CONSTRUCTORS;
			for (const auto *Definition : GetActiveRuntimeSchemaRegistry().EnumerateClasses()) {
				if (Definition->ConstructionKind == SchemaClassConstructionKind::CustomData &&
					Definition->ServicePolicy != SchemaServicePolicy::None)
					Definitions.emplace(Definition->CanonicalName, Definition->Id);
			}
			RegisteredServices = std::move(Definitions);
			ServiceSchemaGeneration = Generation;
		}
		return RegisteredServices;
	};
}
