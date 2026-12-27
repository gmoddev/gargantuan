#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/FileLink.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Frame.hpp"
#include "gargantuan/classes/ModuleScript.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/WeldConstraint.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/editor/EditorHost.hpp"
#include "gargantuan/editor/PlaySession.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/services/RunService.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Paths.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/render/Renderer.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/DataModelRoot.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
#include "gargantuan/runtime/InProcessReplicationSession.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/RuntimeMode.hpp"
#include "gargantuan/runtime/Snapshot.hpp"
#include "gargantuan/runtime/TagIndex.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/runtime/WireJournal.hpp"
#ifdef GARGANTUAN_WITH_GLAZE_SERIALIZATION_PROTOTYPE
#include "serialization/GlazePrototype.hpp"
#endif
#include "gargantuan/reflection/PreRunRegistration.hpp"
#include "gargantuan/reflection/RuntimeSchema.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/scripting/ModuleResolution.hpp"
#include "gargantuan/scripting/NativeCallback.hpp"
#include "gargantuan/scripting/RuntimeScriptCode.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/services/ProcessService.hpp"
#include "gargantuan/services/Tags.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "../src/runtime/RuntimeWorkDiagnostics.hpp"
#include "../src/runtime/PreparedPropertyCommit.hpp"
#include "../src/serialization/JsonCodec.hpp"
#include "../src/terrain/PhysicsStage.hpp"
#include "../src/terrain/TerrainMutation.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <lua.h>
#include <luacode.h>
#include <lualib.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <sstream>
#include <set>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace gargantuan {
	struct WorldRootTestAccess {
		static std::size_t BodyCount(const WorldRoot &world) { return world.PartBodies.size(); }
		static std::size_t JointCount(const WorldRoot &world) { return world.ConstraintJoints.size(); }
		static bool HasAcceptedAnchoredBody(const WorldRoot &World, const BasePart &Part) {
			auto Found = World.PartBodies.find(Part.GetObjectId());
			if (Found == World.PartBodies.end()) return false;
			auto State = World.Physics.GetBodyState(Found->second);
			return State && State->Description.Anchored;
		}
		static terrain::PhysicsStage *AttachTerrainQueryFixture(WorldRoot &World) {
			World.InitializeTerrainRuntime(RuntimeMode::Offline);
			// The fixture stages a synthetic cohort in the runtime-owned, mutable provider.
			return const_cast<terrain::PhysicsStage *>(World.GetTerrainPhysics());
		}
		static void PollTerrain(WorldRoot &World) { World.PollTerrainWork(); }
		static bool IsTerrainTicketCanceled(const WorldRoot &World, std::uint64_t Ticket) {
			const auto Receipt = World.GetTerrainTicket(Ticket);
			return Receipt && Receipt->Status == "Canceled";
		}
	};
}

namespace {
	template <typename Needle, typename Variant> struct VariantContains;
	template <typename Needle, typename... Values>
	struct VariantContains<Needle, std::variant<Values...>> : std::bool_constant<(std::is_same_v<Needle, Values> || ...)> {};
	static_assert(!VariantContains<std::any, gargantuan::WireValue>::value);
	static_assert(std::is_same_v<
		decltype(gargantuan::PropertyUpdatedChange::Value),
		gargantuan::WireValue
	>);
	template <typename T>
	concept ExposesGpuMesh = requires(T &value) { value.GetMesh(); };
	static_assert(!ExposesGpuMesh<gargantuan::Part>);
	template <typename T>
	concept ExposesMutableAttributeStorage = requires(T &value) { value.Attributes; };
	static_assert(!ExposesMutableAttributeStorage<gargantuan::Instance>);
	static_assert(std::is_same_v<
		gargantuan::RenderSnapshotPtr,
		std::shared_ptr<const gargantuan::RenderSnapshot>
	>);
	static_assert(std::is_abstract_v<gargantuan::BaseRenderer>);

	int Failures = 0;

	void Check(bool condition, const char *message) {
		if (!condition) {
			std::cerr << "FAIL: " << message << '\n';
			++Failures;
		}
	}

	template <typename Exception, typename Callback> void CheckThrows(Callback callback, const char *message) {
		try {
			callback();
		} catch (const Exception &) {
			return;
		} catch (...) {
		}
		Check(false, message);
	}

	class FaultingSourceFilesystem final : public gargantuan::BaseFilesystem {
	  public:
		explicit FaultingSourceFilesystem(const std::filesystem::path &Root)
			: BaseFilesystem(Root), Backend(Root) {}

		bool FailEnumeration = false;

		[[nodiscard]] gargantuan::FileMetadata Metadata(const std::filesystem::path &Path) const override {
			return Backend.Metadata(Path);
		}
		[[nodiscard]] bool Exists(const std::filesystem::path &Path) const override { return Backend.Exists(Path); }
		[[nodiscard]] std::unique_ptr<gargantuan::FileHandle> Open(
			const std::filesystem::path &Path,
			const gargantuan::FileOpen &Mode = gargantuan::FileOpen::Read
		) override {
			return Backend.Open(Path, Mode);
		}
		void CreateDirectory(const std::filesystem::path &Path) override { Backend.CreateDirectory(Path); }
		void Remove(const std::filesystem::path &Path) override { Backend.Remove(Path); }
		[[nodiscard]] std::vector<gargantuan::DirectoryEntry> GetChildren(
			const std::filesystem::path &Path
		) override {
			if (FailEnumeration) throw std::runtime_error("injected enumeration failure");
			return Backend.GetChildren(Path);
		}
		[[nodiscard]] std::vector<gargantuan::DirectoryEntry> GetDescendants(
			const std::filesystem::path &Path
		) override {
			return Backend.GetDescendants(Path);
		}

	  private:
		gargantuan::DiskFilesystem Backend;
	};

	struct SchemaTestTypeA {};
	struct SchemaTestTypeB {};
	struct SchemaTestTypeC {};
	struct SchemaTestTypeD {};

	gargantuan::SchemaClassDefinition MakeSchemaDefinition(
		std::string name,
		std::optional<std::string> baseName = std::nullopt,
		std::optional<gargantuan::SchemaId> id = std::nullopt
	) {
		using namespace gargantuan;
		SchemaClassDefinition definition;
		definition.Namespace = "Test";
		definition.ClassName = std::move(name);
		definition.Id = id.value_or(SchemaId::FromNativeName(definition.Namespace, definition.ClassName));
		definition.DefinitionVersion = 1;
		definition.Provenance = SchemaProvenance::NativeEngine;
		definition.Superclass = std::move(baseName);
		definition.BaseSchemaId = definition.Superclass
			? std::optional(SchemaId::FromNativeName(definition.Namespace, *definition.Superclass))
			: std::nullopt;
		return definition;
	}

	gargantuan::SchemaEnumDefinition MakeSchemaEnumDefinition(
		std::string schemaNamespace,
		std::string name,
		std::uint32_t version = 1,
		std::vector<gargantuan::SchemaEnumItem> items = {
			{"Idle", 0}, {"Attacking", 1}, {"Blocking", 2},
		}
	) {
		using namespace gargantuan;
		SchemaEnumDefinition definition;
		definition.Id = SchemaId::FromEnumName(schemaNamespace, name);
		definition.Namespace = std::move(schemaNamespace);
		definition.Name = std::move(name);
		definition.DefinitionVersion = version;
		definition.Provenance = SchemaProvenance::Game;
		definition.OriginDetail = ".gargantuan/prerun.luau";
		definition.Items = std::move(items);
		return definition;
	}

	gargantuan::SchemaExtensionDefinition MakeSchemaExtensionDefinition(
		std::string schemaNamespace,
		std::string name,
		std::vector<gargantuan::SchemaExtensionProperty> properties = {
			{.Name = "Damage", .Type = gargantuan::SchemaExtensionPropertyType::Integer, .DefaultValue = 0},
		}
	) {
		using namespace gargantuan;
		return {
			.Id = SchemaId::FromExtensionName(schemaNamespace, name),
			.Namespace = std::move(schemaNamespace),
			.Name = std::move(name),
			.DefinitionVersion = 1,
			.Provenance = SchemaProvenance::Game,
			.OriginDetail = ".gargantuan/prerun.luau",
			.Properties = std::move(properties),
		};
	}

	std::string ReadSerializationFixture(std::string_view Name) {
		const auto Path = std::filesystem::path(__FILE__).parent_path() / "fixtures" / "serialization" / Name;
		std::ifstream Input(Path, std::ios::binary);
		if (!Input) throw std::runtime_error("Unable to open serialization fixture: " + Path.string());
		std::string Contents((std::istreambuf_iterator<char>(Input)), std::istreambuf_iterator<char>());
		while (!Contents.empty() && (Contents.back() == '\n' || Contents.back() == '\r')) Contents.pop_back();
		return Contents;
	}

	gargantuan::SchemaClassDefinition MakeCustomClassDefinition(
		std::string schemaNamespace,
		std::string name,
		std::vector<gargantuan::SchemaClassProperty> properties = {
			{.Name = "Health", .Type = gargantuan::SchemaExtensionPropertyType::Integer, .DefaultValue = 100},
		}
	) {
		using namespace gargantuan;
		return {
			.Id = SchemaId::FromCustomClassName(schemaNamespace, name),
			.Namespace = std::move(schemaNamespace),
			.ClassName = std::move(name),
			.DefinitionVersion = 1,
			.Provenance = SchemaProvenance::Game,
			.ConstructionKind = SchemaClassConstructionKind::CustomData,
			.ProjectSubclassPolicy = CustomSubclassPolicy::DataOnly,
			.Constructor = nullptr,
			.DeclaredCustomProperties = std::move(properties),
			.OriginDetail = ".gargantuan/prerun.luau",
		};
	}

	gargantuan::SchemaClassDefinition MakeCustomSubclassableHost(std::string name) {
		auto Definition = MakeSchemaDefinition(std::move(name));
		Definition.ProjectSubclassPolicy = gargantuan::CustomSubclassPolicy::DataOnly;
		Definition.Constructor = []() -> std::shared_ptr<gargantuan::Instance> {
			return std::make_shared<gargantuan::Folder>();
		};
		return Definition;
	}

	gargantuan::InstanceProperty MakeReadOnlySchemaProperty(std::string name, std::string type = "string") {
		gargantuan::InstanceProperty property(std::move(name));
		property.SetReflectedTypedef(std::move(type)).SetEditable(false);
		property.Read = [](gargantuan::Instance *) -> std::any { return std::string("value"); };
		return property;
	}

	void FreezeSchemaRegistry(gargantuan::RuntimeSchemaRegistry &registry) {
		registry.Validate();
		registry.Freeze();
	}

	void TestTerrainWorkspaceOwnership() {
		using namespace gargantuan;
		auto World = std::make_shared<DataModel>();
		const auto WorldId = World->GetObjectId();
		const auto BootstrapCursor = ChangeJournal::Get().CreateCursor(WorldId);
		World->MarkPersistenceSubtreeArchivable();
		World->InitializeLoadedProjectRevision();
		auto Space = std::static_pointer_cast<Workspace>(World->GetService("Workspace"));
		auto TerrainValue = Space->GetTerrain();
		if (!TerrainValue) {
			Check(false, "Workspace bootstrap establishes the terrain shell");
			return;
		}
		const auto TerrainId = TerrainValue->GetObjectId();
		const auto Sample = TerrainValue->GetField().Read({-1, 0, 0});
		Check(Space->GetTerrain() == TerrainValue && TerrainValue->GetDataModel() == World &&
			TerrainValue->GetParent().value_or(nullptr) == Space && World->IsProtectedService(TerrainValue) &&
			World->GetAuthoritativeRevision() == DataModel::InitialProjectRevision &&
			Sample && *Sample == terrain::AirSample, "terrain identity and empty field belong to the bootstrapped world");

		const auto BootstrapChanges = ChangeJournal::Get().Read(BootstrapCursor, 128);
		Check(std::ranges::none_of(BootstrapChanges.Records, [TerrainId](const auto &Record) {
			return Record.Object == TerrainId;
		}), "terrain bootstrap does not publish a structural lifecycle record");
		const auto Editor = CaptureSnapshot(World, SnapshotAudience::Editor);
		const auto Structural = CaptureSnapshot(World);
		Check(std::ranges::count(Editor.Objects, "Terrain", &SnapshotObject::ClassName) == 1 &&
			std::ranges::count(Structural.Objects, "Terrain", &SnapshotObject::ClassName) == 0 &&
			LoadSnapshot(Structural).Succeeded(), "the authoring projection includes terrain while structural snapshots remain loadable");

		CheckThrows<std::runtime_error>([&] { TerrainValue->Destroy(); }, "direct terrain retirement is refused");
		CheckThrows<std::runtime_error>([&] { TerrainValue->SetParent(std::nullopt); }, "reparenting terrain is refused");
		CheckThrows<std::invalid_argument>([&] { (void)TerrainValue->Clone(); }, "cloning terrain is refused");
		auto PartValue = std::make_shared<Part>();
		CheckThrows<std::runtime_error>([&] { PartValue->SetParent(TerrainValue); }, "terrain refuses Instance children");
		PartValue->SetParent(Space);
		Space->ClearAllChildren();
		Check(PartValue->GetDestroyed() && !TerrainValue->GetDestroyed(), "clearing Workspace children retains its terrain");

		std::shared_ptr<Instance> Root = World;
		const auto Json = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		std::istringstream Input(Json);
		const auto Loaded = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Input);
		Check(Loaded.Ok && Loaded.Instance && Json.find(R"("ClassName":"Terrain")") == std::string::npos,
			"scene JSON excludes the synthesized terrain object");
		if (auto LoadedWorld = std::dynamic_pointer_cast<DataModel>(Loaded.Instance)) {
			LoadedWorld->InitializeLoadedProjectRevision();
			auto LoadedSpace = std::static_pointer_cast<Workspace>(LoadedWorld->GetService("Workspace"));
			auto LoadedTerrain = LoadedSpace->GetTerrain();
			Check(LoadedTerrain && LoadedTerrain->GetObjectId() != TerrainId &&
				LoadedTerrain->GetField().GetLifetime() != TerrainValue->GetField().GetLifetime(),
				"reopening ordinary scene data bootstraps a new terrain lifetime");
			LoadedWorld->Destroy();
		}

		const auto Run = [&](RuntimeMode Mode, ScriptSecurityContext Context, std::string_view Source) {
			ScriptEngine Script(World, {}, Mode);
			ScriptSecurityScope Security(std::move(Context));
			std::size_t BytecodeSize = 0;
			auto *Bytecode = luau_compile(Source.data(), Source.size(), &Script.CompileOptions, &BytecodeSize);
			if (!Bytecode) return false;
			const auto LoadStatus = luau_load(Script.L, "terrain-foundation", Bytecode, BytecodeSize, 0);
			std::free(Bytecode);
			const auto Status = LoadStatus == LUA_OK ? lua_pcall(Script.L, 0, 0, 0) : LoadStatus;
			if (Status != LUA_OK) {
				const auto *Message = lua_tostring(Script.L, -1);
				if (Message) std::cerr << "[Terrain:Test] " << Message << '\n';
			}
			return Status == LUA_OK;
		};
		Check(Run(RuntimeMode::Offline, ScriptSecurityContext::ServerRuntime(), R"(
			local Terrain = game.Workspace.Terrain
			assert(Terrain:IsA("Terrain") and Terrain == game.Workspace:FindFirstChild("Terrain"))
			local Grid = Terrain:GetGridInfo()
			assert(Grid.FieldAvailable and Grid.Revision == "0" and Grid.SampleSpacing == 1)
			local Usage = Terrain:GetResourceInfo()
			assert(Usage.FieldAvailable and not Usage.RuntimeAvailable and Usage.FieldBytes == 0)
			assert(Usage.RenderBytes == nil and Usage.CollisionChunks == nil)
			local Region, Revision = Terrain:ReadRegion(Vector3.new(-1, 0, 0), Vector3.new(1, 1, 1))
			assert(Revision == "0" and buffer.len(Region) == 12)
			assert(buffer.readi16(Region, 0) == 32767 and buffer.readu32(Region, 2) == 0)
			assert(buffer.readi16(Region, 6) == 32767 and buffer.readu32(Region, 8) == 0)
			assert(not pcall(function() return Terrain:ReadRegion(Vector3.new(0, 0, 0), Vector3.new(17, 17, 17)) end))
			assert(not pcall(function() return Terrain:ReadRegion(Vector3.new(0, 0, 0), Vector3.new(0.25, 1, 1)) end))
			assert(not pcall(function() return Instance.new("Terrain") end))
			assert(not pcall(function() Terrain.Name = "Other" end))
			assert(not pcall(function() Terrain:SetAttribute("Test", true) end))
			local Filter = RaycastParams.new()
			assert(Filter.IncludeTerrain == false)
			Filter.IncludeTerrain = true
			assert(Filter.IncludeTerrain == true)
		)"), "authoritative Luau reads bounded packed terrain and preserves shell ownership");
		Check(Run(RuntimeMode::NetworkClient, ScriptSecurityContext::ClientRuntime(), R"(
			local Terrain = game.Workspace.Terrain
			local Grid = Terrain:GetGridInfo()
			assert(not Grid.FieldAvailable and Grid.Revision == nil and Grid.SampleSpacing == nil)
			local Usage = Terrain:GetResourceInfo()
			assert(not Usage.FieldAvailable and not Usage.RuntimeAvailable)
			assert(Usage.FieldBytes == nil and Usage.ActiveChunks == nil and Usage.MaximumFieldBytes == nil)
			assert(not pcall(function() Terrain:ReadRegion(Vector3.new(0, 0, 0), Vector3.new(1, 1, 1)) end))
		)"), "network-client shell distinguishes unsynchronized terrain from authoritative air");

		World->Destroy();
		Check(TerrainValue->GetDestroyed() && !ObjectRegistry::Get().Lookup(TerrainId),
			"world teardown retires the terrain identity while a caller still holds the shell");
		CheckThrows<std::runtime_error>([&] { (void)TerrainValue->GetField(); },
			"a retired terrain wrapper cannot read a field");

		std::shared_ptr<Terrain> Retained;
		{
			auto ReleasedWorld = std::make_shared<DataModel>();
			auto ReleasedSpace = std::static_pointer_cast<Workspace>(ReleasedWorld->GetService("Workspace"));
			Retained = ReleasedSpace->GetTerrain();
		}
		if (Retained)
			CheckThrows<std::runtime_error>([&] { (void)Retained->GetField(); },
				"final native Workspace owner release also retires retained terrain field storage");
	}

	void TestTerrainColliderQueryProjection() {
		using namespace gargantuan;
		auto World = std::make_shared<DataModel>();
		auto Space = std::static_pointer_cast<Workspace>(World->GetService("Workspace"));
		const auto TerrainValue = Space->GetTerrain();
		auto LegacyPart = std::make_shared<Part>();
		LegacyPart->SetName("BelowTerrain");
		LegacyPart->SetAnchored(true);
		LegacyPart->SetCFrame(CFrame(glm::vec3(6.0f, 1.0f, 6.5f)));
		LegacyPart->SetSize({4.0f, 1.0f, 4.0f});
		LegacyPart->SetParent(Space);

		const terrain::CollisionSurfaceMesh Surface{
			.Positions = {{0, 4, 0}, {32, 4, 0}, {32, 4, 12}, {0, 4, 12}},
			.Indices = {0, 2, 1, 0, 3, 2},
			.TriangleMaterials = {1, 1},
		};
		const std::array<terrain::ChunkPublicationCandidate, 2> Cohort{{
			{.Key = {0, 0, 0}, .Collision = Surface, .GeometryChanged = true},
			{.Key = {1, 0, 0}, .Collision = Surface, .GeometryChanged = true},
		}};
		auto *Stage = WorldRootTestAccess::AttachTerrainQueryFixture(*Space);
		if (!Stage) {
			Check(false, "native terrain runtime owns the provider under test");
			World->Destroy();
			return;
		}
		auto Publication = Stage->Stage({}, Cohort);
		if (!Publication) {
			Check(false, "provider admits the terrain query fixture");
			World->Destroy();
			return;
		}

		const glm::vec3 Origin(6.0f, 10.0f, 6.5f), Direction(0.0f, -15.0f, 0.0f);
		RaycastParams WithTerrain;
		WithTerrain.IncludeTerrain = true;
		Check(!Space->ResolveRaycast(Origin, Direction, WithTerrain).Succeeded(),
			"query rejects an unfinished native terrain cohort");
		(*Publication)->Install(1);
		Publication->reset();
		const auto Ordinary = Space->ResolveRaycast(Origin, Direction);
		const auto Complete = Space->ResolveRaycast(Origin, Direction, WithTerrain);
		Check(Ordinary.Succeeded() && Ordinary.Instance == LegacyPart && !Ordinary.TerrainInstance,
			"legacy ray excludes installed terrain colliders");
		Check(Complete.Succeeded() && Complete.GetHitInstance() == TerrainValue && !Complete.Instance,
			"terrain-aware ray resolves the same semantic Terrain ahead of a lower Part");

		RaycastParams Include = WithTerrain;
		Include.FilterType = Enums::RaycastFilterType::Include;
		Include.FilterDescendantsInstances.Values = {TerrainValue};
		const PhysicsQueryShape CastShape{.Kind = PhysicsQueryShapeKind::Sphere, .Transform = CFrame(Origin),
			.Radius = 0.5f};
		const auto ShapeHit = Space->ResolveShapeCast(CastShape, Direction, Include);
		Check(ShapeHit.Succeeded() && ShapeHit.TerrainInstance == TerrainValue,
			"a terrain-only Include filter participates in a shape cast");
		RaycastParams Exclude = Include;
		Exclude.FilterType = Enums::RaycastFilterType::Exclude;
		const auto Excluded = Space->ResolveRaycast(Origin, Direction, Exclude);
		Check(Excluded.Succeeded() && Excluded.Instance == LegacyPart && !Excluded.TerrainInstance,
			"excluding the Terrain hierarchy root removes every installed terrain chunk");

		const PhysicsQueryShape QueryShape{.Kind = PhysicsQueryShapeKind::Sphere,
			.Transform = CFrame(glm::vec3(32.0f, 4.2f, 6.5f)), .Radius = 1.0f};
		const auto Overlap = Space->ResolveOverlap(QueryShape, WithTerrain, 1);
		Check(Overlap.Succeeded() && Overlap.TerrainInstance == TerrainValue && Overlap.Parts.empty() &&
			!Overlap.Truncated, "overlap across two chunk bodies returns one Terrain owner independently of the Parts limit");

		const std::array<terrain::ChunkPublicationCandidate, 1> Remove{{
			{.Key = {0, 0, 0}, .GeometryChanged = true},
		}};
		auto Retirement = Stage->Stage({}, Remove);
		if (Retirement) {
			(*Retirement)->Install(2);
			Retirement->reset();
			const auto Replaced = Space->ResolveRaycast(Origin, Direction, WithTerrain);
			Check(Replaced.Succeeded() && Replaced.Instance == LegacyPart && !Replaced.TerrainInstance,
				"retired terrain body no longer participates in the semantic hit");
		} else Check(false, "provider admits a terrain chunk retirement");
		World->Destroy();
	}

	void TestTerrainGatewayOutstandingEditLimit() {
		using namespace gargantuan;
		auto World = std::make_shared<DataModel>();
		auto Space = std::static_pointer_cast<Workspace>(World->GetService("Workspace"));
		auto TerrainValue = Space->GetTerrain();
		Check(WorldRootTestAccess::AttachTerrainQueryFixture(*Space) != nullptr,
			"terrain gateway admission fixture starts the native edit runtime");
		MutationGateway Gateway;
		const auto Security = ScriptSecurityContext::ServerRuntime();
		const auto ProjectRevision = World->GetAuthoritativeRevision();
		const auto FieldRevision = TerrainValue->GetField().GetRevision();
		const terrain::SamplePoint Point{2, 2, 2};
		const auto Before = TerrainValue->GetField().Read(Point);
		std::shared_ptr<Instance> Root = World;
		const auto Source = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		auto Payload = std::make_shared<terrain::TerrainMutation>();
		Payload->ExpectedRevision = FieldRevision;
		Payload->Request = std::vector<terrain::SampleWrite>{{Point, {-730, 3}}};
		const SubmitTerrainEditCommand Command{TerrainValue->GetObjectId(), World->GetObjectId(), Payload};
		std::vector<std::uint64_t> Tickets;
		// Worker preparation may finish; only main-thread polling can install or
		// retire a pending edit. Do not poll before the fifth actual gateway call.
		for (int Index = 0; Index < 4; ++Index) {
			const auto Accepted = Gateway.Apply(Command, Security);
			Check(Accepted.Succeeded() && Accepted.TerrainTicket.has_value(),
				"four terrain gateway submissions are admitted before polling");
			if (Accepted.TerrainTicket) Tickets.push_back(*Accepted.TerrainTicket);
		}
		const auto Denied = Gateway.Apply(Command, Security);
		Check(Tickets.size() == 4 && Denied.Status == MutationStatus::ResourceLimit && !Denied.TerrainTicket &&
			Denied.Message.find("Resource=OutstandingEdits") != std::string::npos &&
			Denied.Message.find("The terrain outstanding edit limit is full. Wait for an earlier edit to finish.") != std::string::npos,
			"fifth terrain edit keeps ResourceLimit compatibility and concrete diagnostics without inventing a ticket");
		Check(World->GetAuthoritativeRevision() == ProjectRevision && TerrainValue->GetField().GetRevision() == FieldRevision &&
			TerrainValue->GetField().Read(Point) == Before &&
			InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root) == Source,
			"synchronous terrain admission denial preserves accepted revisions and authored source");
		for (const auto Ticket : Tickets)
			Check(Gateway.Apply(CancelTerrainEditCommand{TerrainValue->GetObjectId(), World->GetObjectId(), Ticket}, Security).Succeeded(),
				"accepted terrain admission fixture tickets cancel through the gateway");
		const auto AllCanceled = [&] {
			return std::ranges::all_of(Tickets, [&](auto Ticket) { return WorldRootTestAccess::IsTerrainTicketCanceled(*Space, Ticket); });
		};
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (!AllCanceled() && std::chrono::steady_clock::now() < Deadline) {
			WorldRootTestAccess::PollTerrain(*Space);
			if (!AllCanceled()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		Check(AllCanceled() && TerrainValue->GetField().GetRevision() == FieldRevision &&
			TerrainValue->GetField().Read(Point) == Before && World->GetAuthoritativeRevision() == ProjectRevision,
			"canceled pending gateway edits retire deterministically without committing field or project revisions");
		World->Destroy();
	}

	void TestTerrainRuntimeLuau() {
		using namespace gargantuan;
		auto World = std::make_shared<DataModel>();
		auto TerrainScript = std::make_shared<Script>();
		TerrainScript->SetName("TerrainFoundationLuau");
		TerrainScript->SetSource(R"(
			local Terrain = game.Workspace.Terrain
			assert(Terrain:GetGridInfo().EditingAvailable)
			local Resources = Terrain:GetResourceInfo()
			assert(Resources.FieldAvailable and Resources.RuntimeAvailable and not Resources.GpuRetirementObserved)
			assert(Resources.MaximumFieldBytes == 64 * 1024 * 1024 and Resources.MaximumActiveChunks == 512)
			assert(Resources.PendingEdits == 0 and Resources.PreparedEdits == 0 and Resources.CollisionHealthy)
			assert(not pcall(function() Resources.FieldBytes = 0 end), "resource snapshot must be read-only")
			assert(Terrain:GetEditStatus("0:1") == nil and not Terrain:CancelEdit("0:1"))
			local function Commit(Ticket)
				local Receipt = Terrain:GetEditStatus(Ticket)
				assert(Receipt and Receipt.Status == "Pending" and not Receipt.CollisionReady)
				for Step = 1, 1200 do
					task.wait()
					Receipt = Terrain:GetEditStatus(Ticket)
					if Receipt.Status ~= "Pending" then
						assert(Receipt.Status == "Committed" and Receipt.CollisionReady, Receipt.Status)
						return Receipt.Revision
					end
				end
				error("terrain edit did not commit")
			end

			local Center = Vector3.new(12, 8.4, 12)
			local Revision = Commit(Terrain:FillBlock(Center, Vector3.new(8.4, 4.4, 8.4), 9))
			Resources = Terrain:GetResourceInfo()
			assert(Resources.FieldBytes > 0 and Resources.ActiveChunks > 0 and Resources.RenderBytes > 0)
			assert(Resources.CollisionChunks > 0 and Resources.UnretiredCollisionChunks == 0)
			local Params = RaycastParams.new()
			Params.IncludeTerrain = true
			local Origin = Vector3.new(12, 15, 12.25)
			local Direction = Vector3.new(0, -15, 0)
			local Hit = game.Workspace:Raycast(Origin, Direction, Params)
			assert(Hit and Hit.Instance == Terrain and Hit.Normal.Y > 0.9)

			local Min = Vector3.new(12, 8, 12)
			local MaxExclusive = Vector3.new(13, 9, 13)
			local Packet, ReadRevision = Terrain:ReadRegion(Min, MaxExclusive)
			assert(ReadRevision == Revision and buffer.readi16(Packet, 0) < 0 and buffer.readu32(Packet, 2) == 9)
			assert(not pcall(function() Terrain:WriteRegion(Min, MaxExclusive, Packet, "0") end))
			buffer.writeu32(Packet, 2, 16)
			Commit(Terrain:WriteRegion(Min, MaxExclusive, Packet, Revision))
			local Painted = Terrain:ReadRegion(Min, MaxExclusive)
			assert(buffer.readu32(Painted, 2) == 16)
			Commit(Terrain:SmoothRegion(Min, MaxExclusive, 0.2))

			local Canceled = Terrain:PaintBall(Center, 2, 4)
			assert(Terrain:CancelEdit(Canceled))
			for Step = 1, 1200 do
				task.wait()
				local Receipt = Terrain:GetEditStatus(Canceled)
				if Receipt.Status ~= "Pending" then
					assert(Receipt.Status == "Canceled" and not Receipt.CollisionReady)
					break
				end
			end
			assert(Terrain:GetEditStatus(Canceled).Status == "Canceled")
			Commit(Terrain:RemoveBall(Center, 7.5))
			assert(game.Workspace:Raycast(Origin, Direction, Params) == nil)
			local Removed = Terrain:ReadRegion(Min, MaxExclusive)
			assert(buffer.readi16(Removed, 0) >= 0 and buffer.readu32(Removed, 2) == 0)

			local Character = game:GetService("Players"):GetPlayers()[1].Character
			assert(Character and Character:IsA("KinematicCharacter"), "stock Character unavailable")
			Commit(Terrain:FillBlock(Vector3.new(32, 6.4, 12), Vector3.new(15.4, 4.4, 9.4), 9))
			Character.CFrame = CFrame.new(28, 10.8, 12)
			local GroundedSteps = 0
			for Step = 1, 9 do
				local Movement = Character:Move(Vector3.new(1, -0.15, 0), Vector3.new(1, 0, 0))
				assert(Movement.Position.Y > 10.3, "Character lost support over the chunk boundary")
				if Movement.HasFloor and Movement.FloorNormal.Y > 0.9 then
					GroundedSteps += 1
				end
			end
			assert(Character.Position.X > 35 and GroundedSteps >= 5, "Character failed its cross-chunk grounding check")
			local Before = Character.Position
			Commit(Terrain:RemoveBall(Vector3.new(Before.X, 7.5, Before.Z), 4.2))
			local Fallen = Character:Move(Vector3.new(0, -2, 0))
			assert(Fallen.Position.Y < Before.Y - 1, "Character did not descend after support excavation")
			script:SetAttribute("TerrainVerified", true)
		)");
		TerrainScript->SetParent(World);
		HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
		Engine Runtime(World, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
		Runtime.ProcessService->Alive = true;
		for (int Tick = 0; Tick < 1800 && TerrainScript->Status != ScriptStatus::Finished &&
			TerrainScript->Status != ScriptStatus::Error; ++Tick) {
			Runtime.Step();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		const auto Verified = TerrainScript->GetAttributeValue("TerrainVerified");
		if (!Verified) std::cerr << "[Terrain:Test] " << TerrainScript->ErrorMessage << '\n';
		Check(Verified && std::get_if<bool>(&*Verified) && std::get<bool>(*Verified),
			"headless Luau edits publish validated collision, honor revision and cancellation, and support excavation");
		if (Verified) {
			std::shared_ptr<Instance> Root = World;
			CheckThrows<std::runtime_error>([&] {
				(void)InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
			}, "direct JSON and package scene capture cannot silently omit edited terrain");
		}
		Runtime.Destroy();
	}

	void TestHierarchyAndDestruction() {
		using namespace gargantuan;
		auto parent = std::make_shared<Folder>();
		auto child = std::make_shared<Folder>();
		auto grandchild = std::make_shared<Folder>();
		child->SetParent(parent);
		grandchild->SetParent(child);
		ChangeJournal::Get().Clear();
		CheckThrows<std::invalid_argument>([&] { parent->SetParent(parent); }, "self-parenting is rejected");
		CheckThrows<std::invalid_argument>([&] { parent->SetParent(grandchild); }, "descendant cycles are rejected");
		Check(ChangeJournal::Get().ReadSince(0).empty(), "rejected hierarchy cycles emit no committed records");

		int destroyingCalls = 0;
		auto childId = child->GetObjectId();
		child->Destroying->Connect([&](std::monostate) {
			++destroyingCalls;
			Check(!ObjectRegistry::Get().Lookup(childId), "lookup is invalid before destruction callbacks");
			child->Destroy();
		});
		child->Destroy();
		child->Destroy();
		Check(child->GetDestroyed(), "Destroy commits destroyed state before callbacks");
		Check(destroyingCalls == 1, "Destroy is reentrant-safe and idempotent");
		Check(!child->GetParent().has_value(), "Destroy detaches the child");

		auto retainedChild = std::make_shared<Folder>();
		{
			auto temporaryParent = std::make_shared<Folder>();
			retainedChild->SetParent(temporaryParent);
		}
		Check(!retainedChild->GetParent().has_value(), "expired parent references do not dangle");
	}

	void TestServiceProviderSemantics() {
		using namespace gargantuan;
		auto Execute = [](const std::shared_ptr<DataModel> &World, std::string_view Source, const char *Name) {
			ScriptEngine Engine(World);
			size_t BytecodeSize = 0;
			char *Bytecode = luau_compile(Source.data(), Source.size(), &Engine.CompileOptions, &BytecodeSize);
			if (!Bytecode) return false;
			const auto LoadStatus = luau_load(Engine.L, Name, Bytecode, BytecodeSize, 0);
			std::free(Bytecode);
			const auto Status = LoadStatus == LUA_OK ? lua_pcall(Engine.L, 0, 0, 0) : LoadStatus;
			if (Status != LUA_OK)
				std::cerr << "SERVICE LUAU ERROR: " <<
					(lua_tostring(Engine.L, -1) ? lua_tostring(Engine.L, -1) : "unknown Luau error") << '\n';
			return Status == LUA_OK;
		};

		auto DirectFirstWorld = std::make_shared<DataModel>();
		Check(!DirectFirstWorld->FindService("Tags"), "FindService remains non-constructing before direct service access");
		Check(Execute(DirectFirstWorld, R"(
			local Direct = game.Tags
			assert(Direct ~= nil and Direct:IsA("Tags"))
			assert(game:FindService("Tags") == Direct)
			assert(game:GetService("Tags") == Direct)
			Direct.Name = "RenamedTags"
			assert(game.Tags == Direct)
		)", "service-direct-first"),
			"direct DataModel access lazily constructs the canonical service and survives visible Name changes");
		auto DirectFirstService = DirectFirstWorld->FindService("Tags");
		Check(DirectFirstService && (*DirectFirstService)->GetName() == "RenamedTags" &&
			DirectFirstWorld->GetService("Tags") == *DirectFirstService,
			"direct-first, FindService, and GetService preserve canonical identity");

		auto GetFirstWorld = std::make_shared<DataModel>();
		Check(Execute(GetFirstWorld, R"(
			local FromGet = game:GetService("Tags")
			assert(FromGet ~= nil and FromGet:IsA("Tags"))
			assert(game.Tags == FromGet)
			assert(game:GetService("Tags") == FromGet)
		)", "service-get-first"),
			"GetService-first access and canonical direct access preserve identity");
		auto GetFirstService = GetFirstWorld->FindService("Tags");
		Check(GetFirstService && DirectFirstService && *GetFirstService != *DirectFirstService &&
			(*GetFirstService)->GetDataModel() == GetFirstWorld && (*DirectFirstService)->GetDataModel() == DirectFirstWorld,
			"service singletons are isolated between DataModels");

		auto OrdinaryWorld = std::make_shared<DataModel>();
		auto OrdinaryChild = std::make_shared<Folder>();
		OrdinaryChild->SetName("UnregisteredStorage");
		OrdinaryChild->SetParent(OrdinaryWorld);
		auto ServiceNameDecoy = std::make_shared<Folder>();
		ServiceNameDecoy->SetName("Tags");
		ServiceNameDecoy->SetParent(OrdinaryWorld);
		Check(Execute(OrdinaryWorld, R"(
			local Ordinary = game.UnregisteredStorage
			assert(Ordinary == game:FindFirstChild("UnregisteredStorage"))
			assert(game:FindService("UnregisteredStorage") == nil)
			assert(not pcall(function() game:GetService("UnregisteredStorage") end))
			assert(game.DefinitelyUnknown == nil)
			assert(game:FindService("DefinitelyUnknown") == nil)
			assert(not pcall(function() game:GetService("DefinitelyUnknown") end))
			local Decoy = game:FindFirstChild("Tags")
			local Canonical = game.Tags
			assert(Canonical:IsA("Tags") and Canonical ~= Decoy)
		)", "service-unknown-and-decoy"),
			"unknown names remain safe ordinary members while registered service identity ignores child Name decoys");
		Check(!OrdinaryWorld->FindService("UnregisteredStorage") && OrdinaryWorld->FindService("Tags") &&
			OrdinaryWorld->GetService("Tags") != ServiceNameDecoy,
			"unregistered child names never enter the canonical service registry");

		auto LoadedWorld = std::make_shared<DataModel>();
		auto LoadedTags = std::make_shared<Tags>();
		LoadedTags->SetName("LoadedTags");
		LoadedTags->SetParent(LoadedWorld);
		Check(!LoadedWorld->FindService("Tags") && LoadedWorld->GetService("Tags") == LoadedTags &&
			LoadedWorld->ResolveService("Tags") == LoadedTags && LoadedTags->GetName() == "LoadedTags",
			"an already-instantiated registered service in the provider scope becomes canonical by schema identity");

		auto DetachedWorld = std::make_shared<DataModel>();
		auto DetachedTags = std::make_shared<Tags>();
		DetachedTags->SetName("Tags");
		auto ConstructedTags = DetachedWorld->GetService("Tags");
		Check(ConstructedTags != DetachedTags && ConstructedTags->GetDataModel() == DetachedWorld,
			"a detached service object cannot become canonical by class or visible Name alone");
		ConstructedTags->SetParent(nullptr);
		Check(!DetachedWorld->FindService("Tags"), "detaching a canonical service clears non-constructing lookup state");
		auto ReplacementTags = DetachedWorld->GetService("Tags");
		Check(ReplacementTags != ConstructedTags && ReplacementTags->GetParent() &&
			ReplacementTags->GetParent()->get() == DetachedWorld.get(),
			"GetService replaces detached canonical state through the registered construction path");
		ReplacementTags->Destroy();
		Check(!DetachedWorld->FindService("Tags") && DetachedWorld->GetService("Tags") != ReplacementTags,
			"destroyed service state is discarded before lazy reconstruction");

		auto ForeignWorld = std::make_shared<DataModel>();
		auto ForeignTags = ForeignWorld->GetService("Tags");
		auto LocalWorld = std::make_shared<DataModel>();
		CheckThrows<std::invalid_argument>([&] { ForeignTags->SetParent(LocalWorld); },
			"a service owned by another DataModel cannot migrate into the local provider");
		Check(LocalWorld->GetService("Tags") != ForeignTags,
			"wrong-scope service objects cannot become canonical accidentally");

		std::weak_ptr<Instance> ReleasedService;
		{
			auto LifetimeWorld = std::make_shared<DataModel>();
			ReleasedService = LifetimeWorld->GetService("Tags");
			Check(!ReleasedService.expired(), "the ServiceProvider owns its constructed service lifetime");
		}
		Check(ReleasedService.expired(), "destroying the DataModel releases its canonical service ownership");
	}

	void TestObjectIdsAndChanges() {
		using namespace gargantuan;
		ChangeJournal::Get().Clear();
		auto first = std::make_shared<Folder>();
		auto firstId = first->GetObjectId();
		Check(firstId.IsValid(), "ObjectId is allocated");
		Check(ObjectRegistry::Get().Lookup(firstId) == first, "live ObjectId lookup succeeds");
		first->Destroy();
		Check(!ObjectRegistry::Get().Lookup(firstId), "destroy invalidates ObjectId lookup");
		auto second = std::make_shared<Folder>();
		auto secondId = second->GetObjectId();
		Check(firstId != secondId, "reused slots receive a new generation");
		Check(!ObjectRegistry::Get().Lookup(firstId), "stale generation remains invalid");

		auto parent = std::make_shared<Folder>();
		auto game = std::make_shared<DataModel>();
		auto workspace = std::dynamic_pointer_cast<Workspace>(game->GetService("Workspace"));
		parent->SetParent(workspace);
		ChangeJournal::Get().Clear();
		auto cursor = ChangeJournal::Get().CreateCursor(game->GetObjectId());
		second->SetParent(parent);
		second->SetName("CommittedName");
		second->Destroy();
		auto records = ChangeJournal::Get().Read(cursor).Records;
		bool sawProperty = false;
		bool sawReparent = false;
		bool sawDestroy = false;
		for (const auto &record : records) {
			sawProperty = sawProperty || std::holds_alternative<PropertyUpdatedChange>(record.Payload);
			sawReparent = sawReparent || std::holds_alternative<ObjectReparentedChange>(record.Payload);
			sawDestroy = sawDestroy || std::holds_alternative<ObjectDestroyedChange>(record.Payload);
		}
		for (std::size_t i = 1; i < records.size(); ++i)
			Check(records[i - 1].Sequence < records[i].Sequence, "change records are strictly ordered");
		Check(!records.empty(), "committed mutations produce change records");
		Check(sawProperty && sawReparent && sawDestroy, "journal represents property, reparent, and destroy commits");

		auto foreignGame = std::make_shared<DataModel>();
		auto foreignWorkspace = std::dynamic_pointer_cast<Workspace>(foreignGame->GetService("Workspace"));
		auto owned = std::make_shared<Folder>();
		owned->SetParent(workspace);
		CheckThrows<std::invalid_argument>([&] { owned->SetParent(foreignWorkspace); },
			"an adopted Instance cannot migrate to a different DataModel");
		owned->SetParent(nullptr);
		Check(owned->GetDataModel() == game, "Parent nil retains the originating DataModel association");
		CheckThrows<std::invalid_argument>([&] { owned->SetParent(foreignWorkspace); },
			"unparenting cannot turn an adopted Instance into a cross-DataModel migration loophole");

		auto detachedRoot = std::make_shared<Folder>();
		auto detachedPart0 = std::make_shared<Part>();
		auto detachedPart1 = std::make_shared<Part>();
		auto detachedWeld = std::make_shared<WeldConstraint>();
		detachedPart0->SetName("Nested lookup Part");
		detachedPart0->SetParent(detachedRoot);
		detachedPart1->SetParent(detachedRoot);
		detachedWeld->SetPart0(detachedPart0);
		detachedWeld->SetPart1(detachedPart1);
		detachedWeld->SetParent(detachedRoot);
		detachedRoot->SetParent(workspace);
		Check(!workspace->FindFirstChild("Nested lookup Part", false) &&
			workspace->FindFirstChild("Nested lookup Part", true) == detachedPart0 &&
			!workspace->FindFirstChildOfClass("WeldConstraint", false) &&
			workspace->FindFirstChildOfClass("WeldConstraint", true) == detachedWeld &&
			!workspace->FindFirstChildWhichIsA("Constraint", false) &&
			workspace->FindFirstChildWhichIsA("Constraint", true) == detachedWeld,
			"explicit false limits native child lookup to direct children");
		Check(detachedPart0->GetDataModel() == game && detachedPart1->GetDataModel() == game &&
			detachedWeld->GetDataModel() == game,
			"first adoption validates and adopts a detached constraint subtree atomically");
		const auto OwnedBeforeDetachedDestroy = game->GetOwnedInstanceCount();
		detachedRoot->Destroy();
		Check(game->GetOwnedInstanceCount() + 4 == OwnedBeforeDetachedDestroy &&
			!detachedPart0->GetParent() && !detachedPart1->GetParent(),
			"destroying an adopted subtree releases hierarchy and DataModel ownership for every node");

		auto invalidRoot = std::make_shared<Folder>();
		auto invalidWeld = std::make_shared<WeldConstraint>();
		auto outsidePart = std::make_shared<Part>();
		invalidWeld->SetPart0(outsidePart);
		invalidWeld->SetParent(invalidRoot);
		CheckThrows<std::invalid_argument>([&] { invalidRoot->SetParent(workspace); },
			"first adoption rejects detached object references outside the adopted subtree");
		Check(!invalidRoot->GetParent() && !invalidRoot->GetDataModel() && !invalidWeld->GetDataModel(),
			"failed subtree adoption publishes no partial hierarchy ownership");

		auto deepRoot = std::make_shared<Folder>();
		auto deepLeaf = deepRoot;
		for (std::size_t Depth = 1; Depth < MaximumProtocolJsonDepth; ++Depth) {
			auto Child = std::make_shared<Folder>();
			Child->SetParent(deepLeaf);
			deepLeaf = std::move(Child);
		}
		CheckThrows<std::length_error>([&] { deepRoot->SetParent(workspace); },
			"first adoption rejects a subtree that exceeds the hierarchy depth limit");
		Check(!deepRoot->GetParent() && !deepRoot->GetDataModel(),
			"depth-limit rejection leaves the detached subtree unowned and unpublished");
	}

	void TestObservedMutationSignals() {
		using namespace gargantuan;
		auto &Journal = ChangeJournal::Get();
		auto World = std::make_shared<DataModel>();
		auto WorkspaceValue = World->GetService("Workspace");
		auto PartValue = std::make_shared<Part>();
		PartValue->SetCFrame(CFrame(glm::vec3(0.0f)));
		Check(!PartValue->PropertyChangedSignals.contains("CFrame"),
			"unobserved detached property changes do not allocate property signals");
		PartValue->SetParent(WorkspaceValue);
		Check(!PartValue->PropertyChangedSignals.contains("Parent"),
			"unobserved ancestry changes do not allocate a Parent signal");

		std::vector<float> ObservedPositions;
		auto CFrameConnection = PartValue->GetPropertyChangedSignal("CFrame")->Connect(
			[&](std::monostate) {
				ObservedPositions.push_back(PartValue->GetCFrame().Position.x);
				if (ObservedPositions.size() == 1)
					PartValue->SetCFrame(CFrame(glm::vec3(2.0f, 0.0f, 0.0f)));
			});
		const auto Cursor = Journal.CreateCursor(World->GetObjectId());
		PartValue->SetCFrame(CFrame(glm::vec3(1.0f, 0.0f, 0.0f)));
		PartValue->SetCFrame(CFrame(glm::vec3(2.0f, 0.0f, 0.0f)));
		Check(ObservedPositions == std::vector<float>{1.0f, 2.0f, 2.0f},
			"subscribed callbacks observe immediate nested and equal-value native writes");
		std::vector<float> CommittedPositions;
		for (const auto &Record : Journal.Read(Cursor).Records)
			if (const auto *Property = std::get_if<PropertyUpdatedChange>(&Record.Payload);
				Property && Record.Object == PartValue->GetObjectId() && Property->PropertyName == "CFrame")
				CommittedPositions.push_back(std::get<WireCFrame>(Property->Value).Components[0]);
		Check(CommittedPositions == ObservedPositions,
			"journal preserves the order and intermediate values of reentrant CFrame writes");

		const auto BeforeInvalid = Journal.CreateCursor(World->GetObjectId());
		CheckThrows<std::invalid_argument>([&] { PartValue->SetTransparency(-1.0f); },
			"invalid property value remains rejected");
		Check(Journal.Read(BeforeInvalid).Records.empty() &&
			!PartValue->PropertyChangedSignals.contains("Transparency"),
			"rejected mutation emits no journal record or property signal");

		int ParentSignals = 0;
		auto ParentConnection = PartValue->GetPropertyChangedSignal("Parent")->Connect(
			[&](std::monostate) {
				++ParentSignals;
				Check(!PartValue->GetParent().has_value(),
					"parent callback sees the committed unparented hierarchy");
			});
		PartValue->SetParent(nullptr);
		Check(ParentSignals == 1, "subscribed Parent signal fires after reparenting");

		int DestroyedSignals = 0;
		auto DestroyedConnection = PartValue->GetPropertyChangedSignal("Destroyed")->Connect(
			[&](std::monostate) {
				++DestroyedSignals;
				Check(PartValue->GetDestroyed(), "destroy callback observes the committed lifecycle state");
			});
		const auto Object = PartValue->GetObjectId();
		PartValue->Destroy();
		Check(DestroyedSignals == 1 && !ObjectRegistry::Get().Lookup(Object),
			"observed destruction fires once after generation-safe identity invalidation");

		auto CallbackVictim = std::make_shared<Folder>();
		CallbackVictim->SetParent(WorkspaceValue);
		const auto VictimObject = CallbackVictim->GetObjectId();
		int VictimSignals = 0;
		auto VictimConnection = CallbackVictim->GetPropertyChangedSignal("Name")->Connect(
			[&](std::monostate) {
				++VictimSignals;
				CallbackVictim->Destroy();
			});
		CallbackVictim->SetName("DestroyedFromCallback");
		Check(VictimSignals == 1 && CallbackVictim->GetDestroyed() &&
			!ObjectRegistry::Get().Lookup(VictimObject),
			"property callback can destroy its own object without losing signal lifetime");
		(void)CFrameConnection;
		(void)ParentConnection;
		(void)DestroyedConnection;
		(void)VictimConnection;
	}

	void TestWorldRootConstraintValidation() {
		using namespace gargantuan;
		auto game = std::make_shared<DataModel>();
		auto workspace = std::dynamic_pointer_cast<Workspace>(game->GetService("Workspace"));
		Check(workspace != nullptr, "WorldRoot regression fixture obtains Workspace");
		if (!workspace) return;
		auto adoptedPart = std::make_shared<Part>();
		const auto bodyCountBeforeAdoption = WorldRootTestAccess::BodyCount(*workspace);
		adoptedPart->SetParent(workspace);
		Check(WorldRootTestAccess::BodyCount(*workspace) == bodyCountBeforeAdoption + 1,
			"first-adopted Part establishes its physics body");
		adoptedPart->SetParent(nullptr);
		Check(!adoptedPart->GetParent() && adoptedPart->GetDataModel() == game &&
			WorldRootTestAccess::BodyCount(*workspace) == bodyCountBeforeAdoption,
			"Parent nil removes physics presence while retaining runtime DataModel ownership");
		adoptedPart->SetParent(workspace);
		Check(WorldRootTestAccess::BodyCount(*workspace) == bodyCountBeforeAdoption + 1,
			"same-DataModel reparent restores physics presence");
		adoptedPart->Destroy();

		auto unrelated = std::make_shared<Folder>();
		unrelated->SetParent(workspace);
		const auto bodiesBeforeRemoval = WorldRootTestAccess::BodyCount(*workspace);
		const auto jointsBeforeRemoval = WorldRootTestAccess::JointCount(*workspace);
		unrelated->SetParent(nullptr);
		Check(
			WorldRootTestAccess::BodyCount(*workspace) == bodiesBeforeRemoval &&
				WorldRootTestAccess::JointCount(*workspace) == jointsBeforeRemoval,
			"removing an unrelated descendant does not enter physics teardown paths"
		);

		auto bothMissing = std::make_shared<WeldConstraint>();
		bothMissing->SetParent(workspace);
		Check(WorldRootTestAccess::JointCount(*workspace) == 0, "constraint with both endpoints missing is rejected");
		bothMissing->SetParent(nullptr);

		auto part0 = std::make_shared<Part>();
		auto part1 = std::make_shared<Part>();
		part0->SetParent(workspace);
		part1->SetParent(workspace);

		auto part0Missing = std::make_shared<WeldConstraint>();
		part0Missing->SetPart1(part1);
		part0Missing->SetParent(workspace);
		Check(WorldRootTestAccess::JointCount(*workspace) == 0, "constraint with only Part0 missing is rejected");
		part0Missing->SetParent(nullptr);

		auto part1Missing = std::make_shared<WeldConstraint>();
		part1Missing->SetPart0(part0);
		part1Missing->SetParent(workspace);
		Check(WorldRootTestAccess::JointCount(*workspace) == 0, "constraint with only Part1 missing is rejected");
		part1Missing->SetParent(nullptr);

		auto valid = std::make_shared<WeldConstraint>();
		valid->SetPart0(part0);
		valid->SetPart1(part1);
		valid->SetParent(workspace);
		auto [activePart0, activePart1] = valid->GetActiveParts();
		Check(activePart0 == part0 && activePart1 == part1, "WeldConstraint resolves both distinct endpoints");
		Check(WorldRootTestAccess::JointCount(*workspace) == 1, "constraint with valid endpoints creates one joint");
		valid->SetParent(nullptr);
		Check(WorldRootTestAccess::JointCount(*workspace) == 0, "removing a valid constraint tears down its joint");

		auto selfConstraint = std::make_shared<WeldConstraint>();
		selfConstraint->SetPart0(part0);
		selfConstraint->SetPart1(part0);
		selfConstraint->SetParent(workspace);
		Check(WorldRootTestAccess::JointCount(*workspace) == 0, "self constraints are rejected");
		selfConstraint->SetParent(nullptr);
	}

	void TestCheckedResolutionAndOwnedPaths() {
		using namespace gargantuan;
		auto folder = std::make_shared<Folder>();
		CheckThrows<std::invalid_argument>([&] { ResolveRequiredModule(folder); }, "wrong require target is rejected");
		auto module = std::make_shared<ModuleScript>();
		Check(ResolveRequiredModule(module) == module, "ModuleScript require target is accepted");
		auto game = PrepareDataModelRoot(folder);
		Check(game != nullptr && folder->GetParent().has_value(), "standalone non-DataModel root is wrapped safely");
		Check(PrepareDataModelRoot(game) == game, "DataModel root preserves checked identity");

		std::string source = "Owned";
		InstanceSerialization::DeserializationState state;
		state.CurrentPath.push_back(source);
		source.assign("Changed");
		Check(state.CurrentPath.back() == "Owned", "deserialization paths own retained strings");
	}

	void TestDiskFilesystemRecursiveHardening() {
		using namespace gargantuan;
		const auto Unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		const auto Root = std::filesystem::temp_directory_path() / ("gargantuan-disk-recursion-" + Unique);
		const auto Outside = std::filesystem::temp_directory_path() / ("gargantuan-disk-outside-" + Unique);
		struct Cleanup final {
			std::filesystem::path Root;
			std::filesystem::path Outside;
			~Cleanup() {
				std::error_code Ignored;
				std::filesystem::remove_all(Root, Ignored);
				std::filesystem::remove_all(Outside, Ignored);
			}
		} CleanupValue{Root, Outside};
		std::filesystem::create_directories(Root / "safe");
		std::filesystem::create_directories(Outside);
		std::ofstream(Outside / "escaped.txt") << "outside";
		std::error_code LinkError;
		std::filesystem::create_directory_symlink(Outside, Root / "safe" / "link", LinkError);
		if (!LinkError) {
			DiskFilesystem Filesystem(Root);
			const auto Entries = Filesystem.GetDescendants(Root);
			Check(std::ranges::none_of(Entries, [](const DirectoryEntry &Entry) {
				return Entry.Name == "escaped.txt";
			}), "DiskFilesystem recursive enumeration followed a directory link outside its root");
		}

		auto Deep = Root / "deep";
		std::filesystem::create_directories(Deep);
		for (std::size_t Depth = 0; Depth <= DiskFilesystem::MaximumDescendantDepth; ++Depth) {
			Deep /= "d";
			std::filesystem::create_directory(Deep);
		}
		DiskFilesystem Filesystem(Root);
		CheckThrows<std::length_error>([&] { (void)Filesystem.GetDescendants(Root / "deep"); },
			"DiskFilesystem recursive enumeration did not enforce its depth bound");
	}

	void TestJobSystem() {
		using namespace gargantuan;
		JobSystem jobs(3);
		auto group = std::make_shared<JobGroup>();
		std::atomic<int> count = 0;
		for (int i = 0; i < 100; ++i) jobs.Submit([&] { ++count; }, group);
		group->Wait();
		Check(count == 100, "jobs execute exactly once and group waits");

		auto exceptionGroup = std::make_shared<JobGroup>();
		jobs.Submit([] { throw std::runtime_error("contained"); }, exceptionGroup);
		exceptionGroup->Wait();
		Check(exceptionGroup->GetFirstException() != nullptr, "job exceptions are contained in their group");

		auto folder = std::make_shared<Folder>();
		auto affinityGroup = std::make_shared<JobGroup>();
		jobs.Submit([folder] { folder->SetName("Illegal"); }, affinityGroup);
		affinityGroup->Wait();
		Check(affinityGroup->GetFirstException() != nullptr, "worker hierarchy/property mutation is rejected");

		std::vector<std::thread> submitters;
		auto concurrentGroup = std::make_shared<JobGroup>();
		for (int i = 0; i < 4; ++i) {
			submitters.emplace_back([&] {
				for (int j = 0; j < 25; ++j) jobs.Submit([&] { ++count; }, concurrentGroup);
			});
		}
		for (auto &thread : submitters) thread.join();
		concurrentGroup->Wait();
		Check(count == 200, "concurrent submission is safe");
		jobs.Shutdown(true);
		CheckThrows<std::runtime_error>([&] { jobs.Submit([] {}); }, "submission after shutdown is rejected");

		JobSystem drainingJobs(2);
		auto drainingGroup = std::make_shared<JobGroup>();
		std::atomic<int> drainedCount = 0;
		for (int i = 0; i < 50; ++i) drainingJobs.Submit([&] { ++drainedCount; }, drainingGroup);
		drainingJobs.Shutdown(true);
		Check(drainingGroup->IsComplete() && drainedCount == 50, "draining shutdown completes queued jobs");

		JobSystem Unused(2, JobSystem::StartPolicy::OnFirstSubmission);
		Check(Unused.GetWorkerCount() == 0, "an unused deferred pool starts no threads");
		Unused.Drain();
		Unused.Shutdown();
		Check(Unused.GetWorkerCount() == 0, "unused deferred pool shutdown starts no threads");
		CheckThrows<std::runtime_error>([&] { Unused.Submit([] {}); }, "unused deferred pool stays shut down");

		JobSystem Deferred(3, JobSystem::StartPolicy::OnFirstSubmission);
		auto DeferredGroup = std::make_shared<JobGroup>();
		std::atomic<int> DeferredCount = 0;
		std::thread First([&] { Deferred.Submit([&] { ++DeferredCount; }, DeferredGroup); });
		std::thread Second([&] { Deferred.Submit([&] { ++DeferredCount; }, DeferredGroup); });
		First.join();
		Second.join();
		DeferredGroup->Wait();
		Check(Deferred.GetWorkerCount() == 3 && DeferredCount == 2, "concurrent first submission starts one bounded pool");
	}

	void TestSchemaMetadata() {
		using namespace gargantuan;
		auto *destroyed = InstanceClassRegistry::GetDefinitionByName("Instance")->AllProperties.at("Destroyed");
		auto *name = InstanceClassRegistry::GetDefinitionByName("Instance")->AllProperties.at("Name");
		auto *archivable = InstanceClassRegistry::GetDefinitionByName("Instance")->AllProperties.at("Archivable");
		Check(!destroyed->Editable && !destroyed->Write, "Destroyed lifecycle metadata is read-only and non-editable");
		Check(
			name->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated,
			"Name is selected for replication by explicit schema metadata"
		);
		Check(
			archivable->ReplicationPolicy == InstanceProperty::Replication::None,
			"Archivable remains excluded from replication by explicit schema metadata"
		);
		InstanceProperty property("SchemaProbe");
		property.SetSerializable().SetReplication(InstanceProperty::Replication::FutureReplicated).SetAuthority(
			InstanceProperty::Authority::Any
		);
		Check(property.PersistencePolicy == InstanceProperty::Persistence::Saved, "serializable maps to saved persistence");
		Check(
			property.ReplicationPolicy == InstanceProperty::Replication::FutureReplicated,
			"replication metadata is retained"
		);
		Check(property.WriteAuthority == InstanceProperty::Authority::Any, "authority metadata is retained");
		Check(
			name->RequiredReadCapability == ScriptCapability::ReadDataModel &&
				name->RequiredWriteCapability == ScriptCapability::MutateDataModel,
			"property metadata carries enforceable read and mutation capabilities"
		);
		Check(
			name->ReadDomains.Contains(ScriptExecutionDomain::Studio) &&
				name->WriteDomains.Contains(ScriptExecutionDomain::Server),
			"property metadata represents domains as independent set membership"
		);
	}

	void TestRuntimeSchemaRegistry() {
		using namespace gargantuan;

		constexpr auto expectedPartId = SchemaId::FromNativeName("Engine", "Part");
		auto *partDefinition = InstanceClassRegistry::GetDefinitionByName("Part");
		auto *qualifiedPartDefinition = InstanceClassRegistry::GetDefinitionByName("Engine.Part");
		Check(partDefinition && partDefinition->Id == expectedPartId, "native classes have deterministic SchemaIds");
		Check(qualifiedPartDefinition == partDefinition, "canonical and compatibility class lookup share one definition");
		Check(
			InstanceClassRegistry::GetDefinitionBySchemaId(expectedPartId) == partDefinition,
			"schema lookup by native ID succeeds"
		);
		Check(
			InstanceClassRegistry::GetDefinitionBySchemaId(SchemaId::FromParts(0x1234, 0x5678)) == nullptr,
			"unknown SchemaId lookup fails safely"
		);
		auto serializedId = expectedPartId.ToString();
		Check(SchemaId::Parse(serializedId) == expectedPartId, "SchemaId has a deterministic serialized form");
		Check(!SchemaId::Parse(std::string(32, 'z')), "malformed SchemaId fails safely");
		Check(!SchemaId{}.IsValid() && !SchemaId::Parse(std::string(32, '0')), "zero SchemaId is explicitly invalid");

		RuntimeSchemaRegistry firstConstruction;
		RuntimeSchemaRegistry secondConstruction;
		firstConstruction.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Stable"));
		secondConstruction.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Stable"));
		FreezeSchemaRegistry(firstConstruction);
		FreezeSchemaRegistry(secondConstruction);
		Check(
			firstConstruction.FindByName("Test.Stable")->Id == secondConstruction.FindByName("Test.Stable")->Id,
			"SchemaId survives repeated registry construction"
		);
		Check(
			SchemaId::FromNativeName("Engine", "Part") != SchemaId::FromNativeName("Engine", "Folder"),
			"distinct native classes have distinct SchemaIds"
		);

		RuntimeSchemaRegistry duplicateIds;
		const auto sharedId = SchemaId::FromParts(1, 1);
		duplicateIds.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("First", std::nullopt, sharedId));
		CheckThrows<std::invalid_argument>(
			[&] { duplicateIds.RegisterNative<SchemaTestTypeB>(MakeSchemaDefinition("Second", std::nullopt, sharedId)); },
			"duplicate SchemaIds are rejected"
		);

		RuntimeSchemaRegistry duplicateNames;
		duplicateNames.RegisterNative<SchemaTestTypeA>(
			MakeSchemaDefinition("SameName", std::nullopt, SchemaId::FromParts(2, 1))
		);
		CheckThrows<std::invalid_argument>(
			[&] {
				duplicateNames.RegisterNative<SchemaTestTypeB>(
					MakeSchemaDefinition("SameName", std::nullopt, SchemaId::FromParts(2, 2))
				);
			},
			"duplicate canonical names are rejected"
		);

		RuntimeSchemaRegistry invalidIdentity;
		auto invalidDefinition = MakeSchemaDefinition("InvalidId");
		invalidDefinition.Id = {};
		CheckThrows<std::invalid_argument>(
			[&] { invalidIdentity.RegisterNative<SchemaTestTypeA>(std::move(invalidDefinition)); },
			"invalid default SchemaIds are rejected"
		);

		RuntimeSchemaRegistry invalidMembers;
		auto wrongOwner = MakeSchemaDefinition("WrongOwner");
		auto wrongOwnerProperty = MakeReadOnlySchemaProperty("Value");
		wrongOwnerProperty.DeclaringSchemaId = SchemaId::FromParts(9, 9);
		wrongOwner.Properties.emplace("Value", std::move(wrongOwnerProperty));
		CheckThrows<std::invalid_argument>(
			[&] { invalidMembers.RegisterNative<SchemaTestTypeA>(std::move(wrongOwner)); },
			"members with a different declaring SchemaId are rejected"
		);
		auto unsupportedMember = MakeSchemaDefinition("UnsupportedMember");
		unsupportedMember.Properties.emplace("Value", MakeReadOnlySchemaProperty("Value", ""));
		CheckThrows<std::invalid_argument>(
			[&] { invalidMembers.RegisterNative<SchemaTestTypeB>(std::move(unsupportedMember)); },
			"members without reflected value types are rejected"
		);
		auto memberCollision = MakeSchemaDefinition("MemberCollision");
		memberCollision.Properties.emplace("Value", MakeReadOnlySchemaProperty("Value"));
		memberCollision.Methods.emplace("Value", UserdataMethod<Instance>{.Call = [](lua_State *, Instance *) { return 0; }});
		CheckThrows<std::invalid_argument>(
			[&] { invalidMembers.RegisterNative<SchemaTestTypeC>(std::move(memberCollision)); },
			"property and method name collisions are rejected"
		);

		RuntimeSchemaRegistry missingBase;
		missingBase.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Child", "Missing"));
		CheckThrows<std::invalid_argument>([&] { missingBase.Validate(); }, "missing schema base classes are rejected");

		RuntimeSchemaRegistry inheritanceCycle;
		inheritanceCycle.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("CycleA", "CycleB"));
		inheritanceCycle.RegisterNative<SchemaTestTypeB>(MakeSchemaDefinition("CycleB", "CycleA"));
		CheckThrows<std::invalid_argument>([&] { inheritanceCycle.Validate(); }, "schema inheritance cycles are rejected");

		RuntimeSchemaRegistry orderedOne;
		RuntimeSchemaRegistry orderedTwo;
		orderedOne.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Zulu"));
		orderedOne.RegisterNative<SchemaTestTypeB>(MakeSchemaDefinition("Alpha"));
		orderedTwo.RegisterNative<SchemaTestTypeC>(MakeSchemaDefinition("Alpha"));
		orderedTwo.RegisterNative<SchemaTestTypeD>(MakeSchemaDefinition("Zulu"));
		FreezeSchemaRegistry(orderedOne);
		FreezeSchemaRegistry(orderedTwo);
		auto firstOrder = orderedOne.Enumerate();
		auto secondOrder = orderedTwo.Enumerate();
		Check(
			firstOrder.size() == 2 && secondOrder.size() == 2 &&
				firstOrder[0]->CanonicalName == "Test.Alpha" && firstOrder[1]->CanonicalName == "Test.Zulu" &&
				firstOrder[0]->CanonicalName == secondOrder[0]->CanonicalName &&
				firstOrder[1]->CanonicalName == secondOrder[1]->CanonicalName,
			"schema enumeration is deterministic and independent of registration order"
		);

		auto *instanceDefinition = InstanceClassRegistry::GetDefinitionByName("Instance");
		auto *basePartDefinition = InstanceClassRegistry::GetDefinitionByName("BasePart");
		Check(
			partDefinition && basePartDefinition && partDefinition->BaseSchemaId == basePartDefinition->Id,
			"schema inheritance uses stable base identity"
		);
		Check(
			partDefinition && instanceDefinition && partDefinition->AllProperties.at("Name")->DeclaringSchemaId ==
				instanceDefinition->Id,
			"inherited members retain their declaring schema identity"
		);
		auto *cframe = partDefinition ? partDefinition->AllProperties.at("CFrame") : nullptr;
		Check(
			cframe && cframe->PersistencePolicy == InstanceProperty::Persistence::Saved &&
				cframe->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated,
			"canonical schema exposes serialization and replication metadata"
		);
		Check(
			partDefinition && partDefinition->DefinitionVersion == 1 &&
				partDefinition->Provenance == SchemaProvenance::NativeEngine &&
				partDefinition->Namespace == "Engine",
			"native schema version, provenance, and namespace are populated"
		);

		auto part = std::make_shared<Part>();
		Check(part->IsA("Part") && part->IsA("BasePart") && part->IsA("Instance"), "existing IsA behavior remains compatible");
		ScriptSecurityContext noMutation{ScriptExecutionDomain::Studio, {ScriptCapability::ReadDataModel}};
		Check(
			part->ApplyPropertyMutation("Name", std::string("Denied"), Enums::Permission::None, noMutation) ==
				MutationStatus::Unauthorized,
			"schema-backed reflected mutation still enforces its native capability boundary"
		);
	}

	void TestRuntimeSchemaLifecycle() {
		using namespace gargantuan;
		const auto &authority = GetRuntimeSchemaBootstrapAuthority();

		static_assert(std::is_same_v<
			decltype(std::declval<const RuntimeSchemaRegistry &>().FindByName(std::string_view{})),
			const SchemaClassDefinition *
		>);

		RuntimeSchemaRegistry directRegistry;
		directRegistry.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Direct"));
		CheckThrows<std::logic_error>(
			[&] { static_cast<void>(directRegistry.FindByName("Test.Direct")); },
			"candidate definitions are not observable before freeze"
		);
		directRegistry.Validate();
		CheckThrows<std::logic_error>(
			[&] { static_cast<void>(directRegistry.FindByName("Test.Direct")); },
			"validated candidate definitions remain hidden before freeze"
		);
		directRegistry.Freeze();
		const auto *stableDefinition = directRegistry.FindByName("Test.Direct");
		Check(stableDefinition != nullptr, "frozen registry lookup succeeds");
		Check(
			stableDefinition == directRegistry.FindByName("Test.Direct"),
			"frozen compatibility definitions remain stable"
		);
		CheckThrows<std::logic_error>([&] { directRegistry.Freeze(); }, "a frozen registry cannot freeze twice");
		CheckThrows<std::logic_error>(
			[&] { directRegistry.RegisterNative<SchemaTestTypeB>(MakeSchemaDefinition("Late")); },
			"post-freeze registration is rejected"
		);

		RuntimeSchemaLifecycle invalidTransition;
		invalidTransition.BeginCandidate(authority);
		CheckThrows<std::logic_error>(
			[&] {
				invalidTransition.AdvanceRegistrationPhase(
					authority, RuntimeSchemaLifecyclePhase::PreRunRegistration
				);
			},
			"runtime schema lifecycle rejects phase jumps"
		);
		invalidTransition.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
		CheckThrows<std::logic_error>(
			[&] {
				invalidTransition.RegisterNative<SchemaTestTypeA>(authority, MakeSchemaDefinition("OutsideNative"));
			},
			"native registration outside its phase is rejected"
		);
		invalidTransition.AbortCandidate(authority);

		RuntimeSchemaLifecycle freezeBeforeValidation;
		freezeBeforeValidation.BeginCandidate(authority);
		freezeBeforeValidation.RegisterNative<SchemaTestTypeA>(authority, MakeSchemaDefinition("Unvalidated"));
		freezeBeforeValidation.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
		freezeBeforeValidation.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::PreRunRegistration);
		freezeBeforeValidation.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::Validation);
		CheckThrows<std::runtime_error>(
			[&] { freezeBeforeValidation.FreezeCandidate(authority); },
			"freeze before whole-candidate validation is rejected"
		);
		Check(
			freezeBeforeValidation.GetPhase() == RuntimeSchemaLifecyclePhase::Bootstrap &&
				!freezeBeforeValidation.HasCandidate(),
			"failed freeze discards the unpublished candidate"
		);

		auto PublishSingle = [&](RuntimeSchemaLifecycle &lifecycle, std::string name, std::uint32_t version) {
			lifecycle.BeginCandidate(authority);
			auto definition = MakeSchemaDefinition(std::move(name));
			definition.DefinitionVersion = version;
			lifecycle.RegisterNative<SchemaTestTypeA>(authority, std::move(definition));
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::PreRunRegistration);
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::Validation);
			lifecycle.ValidateCandidate(authority);
			lifecycle.FreezeCandidate(authority);
			lifecycle.PublishCandidate(authority);
		};

		RuntimeSchemaLifecycle lifecycle;
		Check(
			lifecycle.GetActiveGeneration() == InvalidRuntimeSchemaGeneration && !lifecycle.HasActiveRegistry(),
			"unpublished schema lifecycle starts with invalid generation zero"
		);
		PublishSingle(lifecycle, "PublishedOne", 7);
		const auto firstActive = lifecycle.GetActiveRegistry();
		const auto firstGeneration = lifecycle.GetActiveGeneration();
		Check(
			lifecycle.GetPhase() == RuntimeSchemaLifecyclePhase::Runtime && firstActive->IsFrozen(),
			"valid bootstrap publishes one frozen active registry"
		);
		Check(firstGeneration == 1, "first successful schema publication receives generation one");
		Check(
			firstActive->FindByName("Test.PublishedOne")->DefinitionVersion == 7 && firstGeneration != 7,
			"definition version remains independent from registry generation"
		);

		lifecycle.BeginCandidate(authority);
		lifecycle.RegisterNative<SchemaTestTypeB>(authority, MakeSchemaDefinition("Broken", "Missing"));
		lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
		lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::PreRunRegistration);
		lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::Validation);
		CheckThrows<std::runtime_error>(
			[&] { lifecycle.ValidateCandidate(authority); },
			"one invalid candidate definition aborts publication"
		);
		Check(
			lifecycle.GetActiveRegistry() == firstActive && lifecycle.GetActiveGeneration() == firstGeneration,
			"candidate failure preserves the previous active registry and generation"
		);
		Check(
			firstActive->FindByName("Test.Broken") == nullptr,
			"candidate failure leaks no definitions into the active registry"
		);

		PublishSingle(lifecycle, "PublishedTwo", 1);
		Check(
			lifecycle.GetActiveGeneration() == firstGeneration + 1 &&
				lifecycle.GetActiveRegistry()->FindByName("Test.PublishedTwo") != nullptr,
			"a successful complete replacement increments generation"
		);

		Check(
			GetRuntimeSchemaLifecycle().GetPhase() == RuntimeSchemaLifecyclePhase::Runtime &&
				GetRuntimeSchemaLifecycle().GetActiveGeneration() != InvalidRuntimeSchemaGeneration,
			"native bootstrap reaches the frozen runtime phase with a valid generation"
		);
		CheckThrows<std::logic_error>(
			[] { BootstrapNativeRuntimeSchema(); },
			"published native runtime schema cannot be reopened by bootstrap"
		);
	}

	void TestCustomEnumPreRun() {
		using namespace gargantuan;
		const auto &authority = GetRuntimeSchemaBootstrapAuthority();
		const auto enumId = SchemaId::FromEnumName("Game", "CombatState");
		Check(enumId == SchemaId::FromEnumName("Game", "CombatState"), "custom enum SchemaId is deterministic");
		Check(enumId != SchemaId::FromEnumName("Game", "MovementState"), "custom enum names domain-separate identity");
		Check(enumId != SchemaId::FromEnumName("Tools", "CombatState"), "custom enum namespaces domain-separate identity");
		Check(enumId != SchemaId::FromNativeName("Game", "CombatState"), "class and enum SchemaIds use distinct domains");
		Check(
			WireSchemaEnumValue{enumId, 1, 1} !=
				WireSchemaEnumValue{SchemaId::FromEnumName("Game", "MovementState"), 1, 1},
			"enum item identity includes the owning enum SchemaId"
		);

		RuntimeSchemaRegistry registry;
		registry.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Host"));
		registry.RegisterEnum(MakeSchemaEnumDefinition("Game", "CombatState"));
		registry.Validate();
		registry.Freeze();
		const auto *customEnum = registry.FindEnumById(enumId);
		Check(
			customEnum && customEnum->CanonicalName == "Game.CombatState" &&
				customEnum->DefinitionVersion == 1 && customEnum->Provenance == SchemaProvenance::Game,
			"canonical registry exposes frozen custom enum identity, version, and provenance"
		);
		Check(
			customEnum && customEnum->Items == std::vector<SchemaEnumItem>({
				{"Attacking", 1}, {"Blocking", 2}, {"Idle", 0},
			}),
			"custom enum item enumeration is deterministic"
		);
		Check(registry.FindClassById(enumId) == nullptr, "typed class lookup rejects enum definitions");
		Check(registry.FindEnumById(SchemaId::FromNativeName("Test", "Host")) == nullptr,
			"typed enum lookup rejects class definitions");

		RuntimeSchemaRegistry registrationOrder;
		registrationOrder.RegisterEnum(MakeSchemaEnumDefinition("Game", "CombatState"));
		registrationOrder.RegisterNative<SchemaTestTypeB>(MakeSchemaDefinition("Host"));
		registrationOrder.Validate();
		registrationOrder.Freeze();
		auto names = [](const RuntimeSchemaRegistry &source) {
			std::vector<std::string> result;
			for (const auto *definition : source.EnumerateDefinitions())
				result.emplace_back(GetSchemaDefinitionCanonicalName(*definition));
			return result;
		};
		Check(names(registry) == names(registrationOrder), "schema enumeration is independent of registration order");

		RuntimeSchemaRegistry canonicalCollision;
		auto collidingClass = MakeSchemaDefinition("CombatState");
		collidingClass.Namespace = "Game";
		collidingClass.Id = SchemaId::FromNativeName("Game", "CombatState");
		canonicalCollision.RegisterNative<SchemaTestTypeA>(std::move(collidingClass));
		CheckThrows<std::invalid_argument>(
			[&] { canonicalCollision.RegisterEnum(MakeSchemaEnumDefinition("Game", "CombatState")); },
			"class and enum canonical-name collision is rejected rather than load-order resolved"
		);
		RuntimeSchemaRegistry itemCollision;
		CheckThrows<std::invalid_argument>(
			[&] { itemCollision.RegisterEnum(MakeSchemaEnumDefinition("Game", "Alias", 1, {{"A", 1}, {"B", 1}})); },
			"custom enum numeric aliases are rejected"
		);
		RuntimeSchemaRegistry invalidUtf8;
		auto malformedName = MakeSchemaEnumDefinition("Game", "Malformed");
		malformedName.Items[0].Name = std::string("\xc0", 1);
		CheckThrows<std::invalid_argument>(
			[&] { invalidUtf8.RegisterEnum(std::move(malformedName)); },
			"custom enum registration rejects malformed UTF-8"
		);
		RuntimeSchemaRegistry AggregatePayload;
		auto LargeItems = [] {
			std::vector<SchemaEnumItem> Items;
			for (std::size_t Index = 0; Index < MaximumCustomEnumItems; ++Index) {
				auto Suffix = std::to_string(Index);
				Items.push_back({std::string(MaximumCustomEnumItemNameBytes - Suffix.size(), 'x') + Suffix,
					static_cast<std::int32_t>(Index)});
			}
			return Items;
		};
		AggregatePayload.RegisterEnum(MakeSchemaEnumDefinition("Game", "LargeA", 1, LargeItems()));
		AggregatePayload.RegisterEnum(MakeSchemaEnumDefinition("Game", "LargeB", 1, LargeItems()));
		CheckThrows<std::invalid_argument>(
			[&] { AggregatePayload.RegisterEnum(MakeSchemaEnumDefinition("Game", "LargeC", 1, LargeItems())); },
			"canonical registry enforces the aggregate custom schema payload limit"
		);

		const WireSchemaEnumValue value{enumId, 1, 1};
		using Json = nlohmann::ordered_json;
		const auto encodedText = EncodeWireValueJson(WireValue(value));
		Check(encodedText.has_value(), "custom enum WireValue JSON encodes through the public codec boundary");
		auto encoded = Json::parse(*encodedText);
		const auto decoded = DecodeWireValueJson(encoded.dump());
		Check(
			decoded && std::get_if<WireSchemaEnumValue>(&*decoded) &&
				*std::get_if<WireSchemaEnumValue>(&*decoded) == value,
			"custom enum value round-trips with stable schema identity and definition version"
		);
		auto malformedWire = encoded;
		malformedWire["SchemaId"] = "not-a-schema-id";
		Check(!DecodeWireValueJson(malformedWire.dump()), "malformed custom enum wire identity is rejected");
		auto OversizedUnsignedWire = encoded;
		OversizedUnsignedWire["Value"] = std::numeric_limits<std::uint64_t>::max();
		Check(!DecodeWireValueJson(OversizedUnsignedWire.dump()), "oversized unsigned custom enum wire values are rejected before narrowing");
		Check(DecodeWireObjectIdJson(Json{{"Slot", std::numeric_limits<std::uint32_t>::max()}, {"Generation", 1}}.dump()) &&
			!DecodeWireObjectIdJson(Json{{"Slot", std::uint64_t{4294967296}}, {"Generation", 1}}.dump()),
			"wire uint32 decoding accepts the exact maximum and rejects maximum plus one before narrowing");
		auto MaximumWire = encoded;
		MaximumWire["Value"] = std::numeric_limits<std::int32_t>::max();
		Check(DecodeWireValueJson(MaximumWire.dump()).has_value(), "signed 32-bit maximum custom enum wire value is accepted");
		auto MinimumWire = encoded;
		MinimumWire["Value"] = std::numeric_limits<std::int32_t>::min();
		Check(DecodeWireValueJson(MinimumWire.dump()).has_value(), "signed 32-bit minimum custom enum wire value is accepted");
		Check(FormatSchemaEnumValue(value, registry) == "Game.CombatState.Attacking",
			"custom enum values format deterministically through the frozen registry");
		WireJournalRecord replicatedValue{
			.Version = WireJournalFormatVersion,
			.Sequence = 1,
			.Scope = {1, 1},
			.Operation = WireJournalOperation::PropertyUpdate,
			.Object = {2, 1},
			.PropertyName = "State",
			.Value = WireValue(value),
		};
		const auto replicatedRoundTrip = DeserializeWireJournalRecords(
			SerializeWireJournalRecords({replicatedValue})
		);
		Check(
			replicatedRoundTrip.Succeeded() && replicatedRoundTrip.Value->size() == 1 &&
				std::get<WireSchemaEnumValue>(*replicatedRoundTrip.Value->front().Value) == value,
			"loopback journal wire transport retains typed custom enum identity"
		);
		if (replicatedRoundTrip.Succeeded())
			static_cast<void>(ValidateSchemaEnumValue(
				std::get<WireSchemaEnumValue>(*replicatedRoundTrip.Value->front().Value), registry
			));
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(ValidateSchemaEnumValue({enumId, 2, 1}, registry)); },
			"custom enum materialization fails closed on definition-version mismatch"
		);
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(ValidateSchemaEnumValue({SchemaId::FromParts(99, 99), 1, 1}, registry)); },
			"custom enum materialization fails closed on missing definitions"
		);
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(ValidateSchemaEnumValue({SchemaId::FromNativeName("Test", "Host"), 1, 1}, registry)); },
			"custom enum materialization fails closed on wrong-kind definitions"
		);
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(ValidateSchemaEnumValue({enumId, 1, 999}, registry)); },
			"custom enum materialization fails closed on unknown items"
		);
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(ValidateAttributeValue(WireValue(value))); },
			"enum-valued Attributes remain explicitly unsupported"
		);

		auto PreparePreRun = [&](RuntimeSchemaLifecycle &lifecycle) {
			lifecycle.BeginCandidate(authority);
			lifecycle.RegisterNative<SchemaTestTypeA>(authority, MakeSchemaDefinition("PreRunHost"));
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::PreRunRegistration);
		};
		const std::string validSource = R"(
			assert(os == nil and io == nil and debug == nil and require == nil)
			Schema:RegisterEnum({
				Namespace = "Game",
				Name = "CombatState",
				Version = 1,
				Items = { Idle = 0, Attacking = 1, Blocking = 2 },
			})
		)";
		RuntimeSchemaLifecycle successful;
		PreparePreRun(successful);
		ExecutePreRunRegistration(successful, authority, validSource, "valid-prerun");
		successful.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::Validation);
		successful.ValidateCandidate(authority);
		successful.FreezeCandidate(authority);
		successful.PublishCandidate(authority);
		Check(
			successful.GetActiveRegistry()->FindEnumByName("Game.CombatState") != nullptr &&
				successful.GetActiveGeneration() == 1,
			"bounded authorized PreRun registers and atomically publishes a custom enum"
		);
		Check(
			!ScriptSecurityContext::PreRunRegistration().HasCapability(ScriptCapability::MutateDataModel),
			"PreRun definition capability does not grant DataModel mutation authority"
		);
		auto MutationTarget = std::make_shared<Folder>();
		Check(
			MutationTarget->ApplyPropertyMutation(
				"Name", std::string("Denied"), Enums::Permission::None, ScriptSecurityContext::PreRunRegistration()
			) == MutationStatus::Unauthorized,
			"DefineSchema alone cannot cross the DataModel mutation boundary"
		);
		CheckThrows<std::logic_error>(
			[&] { successful.RegisterEnum(authority, MakeSchemaEnumDefinition("Game", "Late"), ScriptSecurityContext::PreRunRegistration()); },
			"post-freeze schema registration fails even with DefineSchema capability"
		);

		for (const auto domain : {ScriptExecutionDomain::PreRun, ScriptExecutionDomain::Core,
			ScriptExecutionDomain::Studio, ScriptExecutionDomain::Server, ScriptExecutionDomain::Client}) {
			RuntimeSchemaLifecycle denied;
			PreparePreRun(denied);
			CheckThrows<PreRunRegistrationError>(
				[&] { ExecutePreRunRegistration(denied, authority, validSource, "unauthorized-prerun", {domain, {}}); },
				"execution domain without DefineSchema cannot register custom schema"
			);
			Check(!denied.HasCandidate() && !denied.HasActiveRegistry(),
				"unauthorized PreRun aborts the complete hidden candidate");
		}

		RuntimeSchemaLifecycle runaway;
		PreparePreRun(runaway);
		try {
			ExecutePreRunRegistration(runaway, authority, "while true do end", "runaway-prerun");
			Check(false, "runaway PreRun is interrupted");
		} catch (const PreRunRegistrationError &error) {
			Check(error.GetDiagnostic().Code == PreRunDiagnosticCode::ExecutionBudgetExceeded,
				"runaway PreRun reports a structured execution-budget diagnostic");
		}
		Check(!runaway.HasCandidate(), "runaway PreRun publishes no candidate state");

		RuntimeSchemaLifecycle allocation;
		PreparePreRun(allocation);
		try {
			ExecutePreRunRegistration(
				allocation, authority,
				"local value = string.rep('x', 20000000)",
				"allocation-prerun"
			);
			Check(false, "excessive PreRun allocation is rejected");
		} catch (const PreRunRegistrationError &error) {
			Check(error.GetDiagnostic().Code == PreRunDiagnosticCode::MemoryBudgetExceeded,
				"excessive PreRun allocation reports a structured memory-budget diagnostic");
		}
		Check(!allocation.HasCandidate(), "allocation failure publishes no candidate state");

		RuntimeSchemaLifecycle sourceLimit;
		PreparePreRun(sourceLimit);
		try {
			ExecutePreRunRegistration(
				sourceLimit, authority, std::string(MaximumPreRunSourceBytes + 1, ' '), "oversized-prerun"
			);
			Check(false, "oversized PreRun source is rejected");
		} catch (const PreRunRegistrationError &error) {
			Check(error.GetDiagnostic().Code == PreRunDiagnosticCode::SourceTooLarge,
				"oversized PreRun source reports a structured source-limit diagnostic");
		}
		RuntimeSchemaLifecycle ExactSourceLimit;
		PreparePreRun(ExactSourceLimit);
		ExecutePreRunRegistration(
			ExactSourceLimit, authority, std::string(MaximumPreRunSourceBytes, ' '), "exact-source-limit"
		);
		Check(ExactSourceLimit.HasCandidate(), "PreRun source exactly at its byte limit is accepted");
		ExactSourceLimit.AbortCandidate(authority);

		auto BuildDefinitionLimitSource = [](std::size_t Count) {
			std::string Source;
			for (std::size_t Index = 0; Index < Count; ++Index) {
				Source += "Schema:RegisterEnum({Namespace='Game',Name='Limit" +
					std::to_string(Index) + "',Version=1,Items={Value=0}})\n";
			}
			return Source;
		};
		RuntimeSchemaLifecycle ExactDefinitionLimit;
		PreparePreRun(ExactDefinitionLimit);
		ExecutePreRunRegistration(
			ExactDefinitionLimit, authority, BuildDefinitionLimitSource(MaximumCustomEnumDefinitions), "exact-definition-limit"
		);
		Check(ExactDefinitionLimit.HasCandidate(), "PreRun enum count exactly at its limit is accepted");
		ExactDefinitionLimit.AbortCandidate(authority);

		const auto TooManyDefinitions = BuildDefinitionLimitSource(MaximumCustomEnumDefinitions + 1);
		RuntimeSchemaLifecycle definitionLimit;
		PreparePreRun(definitionLimit);
		CheckThrows<PreRunRegistrationError>(
			[&] { ExecutePreRunRegistration(definitionLimit, authority, TooManyDefinitions, "definition-limit"); },
			"PreRun definition-count overflow aborts registration"
		);
		Check(!definitionLimit.HasCandidate(), "definition-count overflow leaks no earlier definitions");

		std::string tooManyItems = "local items = {}\n";
		tooManyItems += "for index = 0, " + std::to_string(MaximumCustomEnumItems) +
			" do items['Item' .. index] = index end\n";
		tooManyItems += "Schema:RegisterEnum({Namespace='Game',Name='TooManyItems',Version=1,Items=items})";
		RuntimeSchemaLifecycle itemLimit;
		PreparePreRun(itemLimit);
		CheckThrows<PreRunRegistrationError>(
			[&] { ExecutePreRunRegistration(itemLimit, authority, tooManyItems, "item-limit"); },
			"PreRun enum-item overflow aborts registration"
		);
		Check(!itemLimit.HasCandidate(), "enum-item overflow publishes no partial definition");
		RuntimeSchemaLifecycle ExactItemLimit;
		PreparePreRun(ExactItemLimit);
		const auto ExactItems = "local items = {}\nfor index = 1, " +
			std::to_string(MaximumCustomEnumItems) +
			" do items['Item' .. index] = index end\nSchema:RegisterEnum({Namespace='Game',Name='ExactItems',Version=1,Items=items})";
		ExecutePreRunRegistration(ExactItemLimit, authority, ExactItems, "exact-item-limit");
		Check(ExactItemLimit.HasCandidate(), "PreRun enum item count exactly at its limit is accepted");
		ExactItemLimit.AbortCandidate(authority);

		auto BuildAggregatePayloadSource = [](std::size_t ShortItemCount) {
			return "local global = 0\nfor definition = 0, 15 do\n"
				"local items = {}\nfor item = 0, 255 do\nlocal itemName\n"
				"if global < " + std::to_string(ShortItemCount) +
				" then itemName = string.format('Item%07d', item) else itemName = string.format('Item%08d', item) end\n"
				"items[itemName] = item\nglobal += 1\nend\n"
				"Schema:RegisterEnum({Namespace='Game',Name='Payload' .. definition,Version=1,Items=items})\nend";
		};
		RuntimeSchemaLifecycle ExactAggregatePayload;
		PreparePreRun(ExactAggregatePayload);
		ExecutePreRunRegistration(
			ExactAggregatePayload, authority, BuildAggregatePayloadSource(198), "exact-aggregate-payload"
		);
		Check(ExactAggregatePayload.HasCandidate(), "PreRun aggregate payload exactly at its byte limit is accepted");
		ExactAggregatePayload.AbortCandidate(authority);
		RuntimeSchemaLifecycle OversizedAggregatePayload;
		PreparePreRun(OversizedAggregatePayload);
		CheckThrows<PreRunRegistrationError>(
			[&] {
				ExecutePreRunRegistration(
					OversizedAggregatePayload, authority, BuildAggregatePayloadSource(197), "oversized-aggregate-payload"
				);
			},
			"PreRun aggregate payload one byte over its limit is rejected"
		);

		for (const auto Source : {
			"Schema:RegisterEnum({Namespace='Game',Name='StringVersion',Version='1',Items={Value=1}})",
			"Schema:RegisterEnum({Namespace='Game',Name='StringItem',Version=1,Items={Value='1'}})",
		}) {
			RuntimeSchemaLifecycle StrictTypes;
			PreparePreRun(StrictTypes);
			CheckThrows<PreRunRegistrationError>(
				[&] { ExecutePreRunRegistration(StrictTypes, authority, Source, "strict-registration-types"); },
				"PreRun registration rejects numeric strings without coercion"
			);
			Check(!StrictTypes.HasCandidate(), "type rejection aborts the complete candidate");
		}

		RuntimeSchemaLifecycle transactional;
		PreparePreRun(transactional);
		ExecutePreRunRegistration(transactional, authority, validSource, "initial-prerun");
		transactional.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::Validation);
		transactional.ValidateCandidate(authority);
		transactional.FreezeCandidate(authority);
		transactional.PublishCandidate(authority);
		const auto previous = transactional.GetActiveRegistry();
		const auto previousGeneration = transactional.GetActiveGeneration();
		PreparePreRun(transactional);
		const std::string invalidBatch = R"(
			Schema:RegisterEnum({ Namespace="Game", Name="A", Version=1, Items={ One=1 } })
			Schema:RegisterEnum({ Namespace="Game", Name="B", Version=1, Items={ Two=2 } })
			Schema:RegisterEnum({ Namespace="Game", Name="C", Version=1, Items={ X=3, Y=3 } })
		)";
		CheckThrows<PreRunRegistrationError>(
			[&] { ExecutePreRunRegistration(transactional, authority, invalidBatch, "invalid-batch"); },
			"one malformed custom enum aborts the complete PreRun transaction"
		);
		Check(
			transactional.GetActiveRegistry() == previous &&
				transactional.GetActiveGeneration() == previousGeneration &&
				previous->FindEnumByName("Game.A") == nullptr && previous->FindEnumByName("Game.B") == nullptr,
			"failed replacement leaks no definitions and does not advance registry generation"
		);
		PreparePreRun(transactional);
		const std::string RuntimeFailureBatch = R"(
			Schema:RegisterEnum({ Namespace="Game", Name="RuntimeA", Version=1, Items={ One=1 } })
			Schema:RegisterEnum({ Namespace="Game", Name="RuntimeB", Version=1, Items={ Two=2 } })
			error("abort after valid registrations")
		)";
		CheckThrows<PreRunRegistrationError>(
			[&] { ExecutePreRunRegistration(transactional, authority, RuntimeFailureBatch, "runtime-failure-batch"); },
			"a runtime failure after valid registrations aborts the complete PreRun transaction"
		);
		Check(
			transactional.GetActiveRegistry() == previous &&
				transactional.GetActiveGeneration() == previousGeneration &&
				previous->FindEnumByName("Game.RuntimeA") == nullptr && previous->FindEnumByName("Game.RuntimeB") == nullptr,
			"runtime failure leaks no registered definitions and does not advance generation"
		);
	}

	void TestClassExtensionSchema() {
		using namespace gargantuan;
		const auto extensionId = SchemaId::FromExtensionName("Game.Combat", "CombatProperties");
		Check(extensionId == SchemaId::FromExtensionName("Game.Combat", "CombatProperties"),
			"extension SchemaId is deterministic");
		Check(extensionId != SchemaId::FromNativeName("Game.Combat", "CombatProperties") &&
			extensionId != SchemaId::FromEnumName("Game.Combat", "CombatProperties"),
			"class, enum, and extension SchemaIds use distinct identity domains");

		RuntimeSchemaRegistry registry;
		registry.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Host"));
		registry.RegisterNative<SchemaTestTypeB>(MakeSchemaDefinition("Derived", "Host"));
		registry.RegisterNative<SchemaTestTypeC>(MakeSchemaDefinition("Unrelated"));
		registry.RegisterExtension(MakeSchemaExtensionDefinition(
			"Game.Combat", "CombatProperties", {
				{.Name = "Team", .Type = SchemaExtensionPropertyType::String, .DefaultValue = std::string()},
				{.Name = "Damage", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 0},
			}
		), "Test.Host");
		registry.RegisterExtension(MakeSchemaExtensionDefinition(
			"Package.Vehicle", "VehicleProperties", {
				{.Name = "Fuel", .Type = SchemaExtensionPropertyType::Number, .DefaultValue = 1.0},
			}
		), "Test.Host");
		FreezeSchemaRegistry(registry);
		auto *extension = registry.FindExtensionById(extensionId);
		Check(extension && extension->TargetClassId == SchemaId::FromNativeName("Test", "Host") &&
			extension->Properties[0].Name == "Damage" && extension->Properties[1].Name == "Team",
			"extension target identity and property order are canonicalized in the frozen registry");
		Check(registry.IsExtensionApplicableToClass(extensionId, SchemaId::FromNativeName("Test", "Host")) &&
			registry.IsExtensionApplicableToClass(extensionId, SchemaId::FromNativeName("Test", "Derived")) &&
			!registry.IsExtensionApplicableToClass(extensionId, SchemaId::FromNativeName("Test", "Unrelated")),
			"extension applicability follows class inheritance without changing extension identity");
		Check(registry.FindApplicableExtensions(SchemaId::FromNativeName("Test", "Derived")).size() == 2,
			"multiple independent extensions apply deterministically to one derived class");
		Check(registry.FindClassById(extensionId) == nullptr && registry.FindEnumById(extensionId) == nullptr,
			"typed class and enum lookup reject extension definitions");

		RuntimeSchemaRegistry missingTarget;
		missingTarget.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Host"));
		CheckThrows<std::invalid_argument>([&] {
			missingTarget.RegisterExtension(MakeSchemaExtensionDefinition("Game", "Missing"), "Test.Absent");
		}, "extension registration rejects a nonexistent target");

		RuntimeSchemaRegistry wrongTarget;
		wrongTarget.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Host"));
		wrongTarget.RegisterEnum(MakeSchemaEnumDefinition("Game", "State"));
		CheckThrows<std::invalid_argument>([&] {
			wrongTarget.RegisterExtension(MakeSchemaExtensionDefinition("Game", "WrongKind"), "Game.State");
		}, "extension registration rejects an enum target");
		wrongTarget.RegisterExtension(MakeSchemaExtensionDefinition("Game", "First"), "Test.Host");
		CheckThrows<std::invalid_argument>([&] {
			wrongTarget.RegisterExtension(MakeSchemaExtensionDefinition("Game", "Second"), "Game.First");
		}, "extension registration rejects an extension target");

		RuntimeSchemaRegistry duplicateProperty;
		duplicateProperty.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Host"));
		CheckThrows<std::invalid_argument>([&] {
			duplicateProperty.RegisterExtension(MakeSchemaExtensionDefinition("Game", "DuplicateProperty", {
				{.Name = "Damage", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 0},
				{.Name = "Damage", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 1},
			}), "Test.Host");
		}, "duplicate extension property names are rejected");

		RuntimeSchemaRegistry invalidDefault;
		invalidDefault.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Host"));
		CheckThrows<std::invalid_argument>([&] {
			invalidDefault.RegisterExtension(MakeSchemaExtensionDefinition("Game", "InvalidDefault", {
				{.Name = "Damage", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = std::string("0")},
			}), "Test.Host");
		}, "extension property defaults must exactly match their declared type");

		RuntimeSchemaRegistry nativeCollision;
		auto protectedTarget = MakeSchemaDefinition("Host");
		protectedTarget.Properties.emplace("Name", MakeReadOnlySchemaProperty("Name"));
		nativeCollision.RegisterNative<SchemaTestTypeA>(std::move(protectedTarget));
		nativeCollision.RegisterExtension(MakeSchemaExtensionDefinition("Game", "Collision", {
			{.Name = "Name", .Type = SchemaExtensionPropertyType::String, .DefaultValue = std::string()},
		}), "Test.Host");
		CheckThrows<std::invalid_argument>([&] { nativeCollision.Validate(); },
			"extension validation rejects shadowing a protected native member");

		const auto &authority = GetRuntimeSchemaBootstrapAuthority();
		auto Prepare = [&](RuntimeSchemaLifecycle &lifecycle) {
			lifecycle.BeginCandidate(authority);
			lifecycle.RegisterNative<SchemaTestTypeA>(authority, MakeSchemaDefinition("PreRunHost"));
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
			lifecycle.AdvanceRegistrationPhase(authority, RuntimeSchemaLifecyclePhase::PreRunRegistration);
		};
		RuntimeSchemaLifecycle atomic;
		Prepare(atomic);
		CheckThrows<PreRunRegistrationError>([&] {
			ExecutePreRunRegistration(atomic, authority, R"(
				Schema:RegisterEnum({ Namespace="Game", Name="PublishedNever", Version=1, Items={ A=1 } })
				Schema:RegisterExtension({ Namespace="Game", Name="ValidNever", Version=1, Target="Test.PreRunHost",
					Properties={ Damage={ Type="Integer", Default=0 } } })
				Schema:RegisterExtension({ Namespace="Game", Name="Invalid", Version=1, Target="Test.Missing",
					Properties={ Damage={ Type="Integer", Default=0 } } })
			)", "extension-atomicity");
		}, "one invalid extension aborts enum and extension registration together");
		Check(!atomic.HasCandidate() && !atomic.HasActiveRegistry(),
			"failed mixed PreRun registration publishes no partial candidate");

		RuntimeSchemaLifecycle denied;
		Prepare(denied);
		CheckThrows<PreRunRegistrationError>([&] {
			ExecutePreRunRegistration(denied, authority, R"(
				Schema:RegisterExtension({ Namespace="Game", Name="Denied", Version=1, Target="Test.PreRunHost",
					Properties={ Damage={ Type="Integer", Default=0 } } })
			)", "extension-capability", {ScriptExecutionDomain::PreRun, {}});
		}, "PreRun domain without DefineSchema cannot register an extension");

		RuntimeSchemaLifecycle Malformed;
		Prepare(Malformed);
		try {
			ExecutePreRunRegistration(Malformed, authority, R"(
				Schema:RegisterExtension({ Namespace="Game", Name="BadDefault", Version=1, Target="Test.PreRunHost",
					Properties={ Damage={ Type="Integer", Default="0" } } })
			)", "extension-malformed-diagnostic");
			Check(false, "malformed extension registration is rejected");
		} catch (const PreRunRegistrationError &Error) {
			Check(Error.GetDiagnostic().Code == PreRunDiagnosticCode::SchemaRegistrationError &&
				Error.GetDiagnostic().Definition == "Game.BadDefault",
				"malformed extension registration reports its schema failure class and definition context");
		}

		RuntimeSchemaLifecycle LaterRuntimeFailure;
		Prepare(LaterRuntimeFailure);
		try {
			ExecutePreRunRegistration(LaterRuntimeFailure, authority, R"(
				Schema:RegisterExtension({ Namespace="Game", Name="ValidThenAbort", Version=1, Target="Test.PreRunHost",
					Properties={ Damage={ Type="Integer", Default=0 } } })
				error("abort after extension registration")
			)", "extension-runtime-diagnostic");
			Check(false, "runtime failure after extension registration is rejected");
		} catch (const PreRunRegistrationError &Error) {
			Check(Error.GetDiagnostic().Code == PreRunDiagnosticCode::RuntimeError &&
				Error.GetDiagnostic().Definition.empty(),
				"a later script failure is not misclassified as an extension registration failure");
		}
	}

	void TestCustomClassSchema() {
		using namespace gargantuan;
		const auto ClassId = SchemaId::FromCustomClassName("Game", "DamageableFolder");
		Check(ClassId == SchemaId::FromCustomClassName("Game", "DamageableFolder") &&
			ClassId != SchemaId::FromCustomClassName("Package", "DamageableFolder") &&
			ClassId != SchemaId::FromCustomClassName("Game", "OtherFolder"),
			"custom class identity is deterministic and namespace/name sensitive");
		Check(ClassId != SchemaId::FromNativeName("Game", "DamageableFolder") &&
			ClassId != SchemaId::FromEnumName("Game", "DamageableFolder") &&
			ClassId != SchemaId::FromExtensionName("Game", "DamageableFolder"),
			"native class, custom class, enum, and extension identities are domain separated");

		RuntimeSchemaRegistry Registry;
		Registry.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		Registry.RegisterClass(MakeCustomClassDefinition("Game", "Child", {
			{.Name = "Faction", .Type = SchemaExtensionPropertyType::String, .DefaultValue = std::string()},
		}), "Game.Parent");
		Registry.RegisterClass(MakeCustomClassDefinition("Game", "Parent", {
			{.Name = "Health", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 100},
			{.Name = "Enabled", .Type = SchemaExtensionPropertyType::Boolean, .DefaultValue = true},
		}), "Test.Host");
		FreezeSchemaRegistry(Registry);
		const auto *Parent = Registry.FindClassByName("Game.Parent");
		const auto *Child = Registry.FindClassByName("Game.Child");
		Check(Parent && Child && Parent->ConstructionKind == SchemaClassConstructionKind::CustomData &&
			Child->BaseSchemaId == Parent->Id && Child->NativeHostClassId == SchemaId::FromNativeName("Test", "Host") &&
			Child->InheritedClassIds.contains(Parent->Id) && Child->InheritedClassIds.contains(Child->Id),
			"whole-candidate validation resolves ordered custom inheritance to one approved native host");
		Check(Child && Child->AllProperties.contains("Health") && Child->AllProperties.contains("Faction") &&
			Child->AllProperties.at("Health")->DeclaringSchemaId == Parent->Id &&
			Registry.IsClassConstructible(*Child),
			"custom classes inherit bounded declarative properties without changing their declaring identity");

		RuntimeSchemaRegistry MissingBase;
		MissingBase.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		MissingBase.RegisterClass(MakeCustomClassDefinition("Game", "MissingBase"), "Game.Absent");
		CheckThrows<std::invalid_argument>([&] { MissingBase.Validate(); },
			"custom class validation rejects a missing base");

		RuntimeSchemaRegistry ForbiddenBase;
		ForbiddenBase.RegisterNative<SchemaTestTypeA>(MakeSchemaDefinition("Forbidden"));
		ForbiddenBase.RegisterClass(MakeCustomClassDefinition("Game", "Denied"), "Test.Forbidden");
		CheckThrows<std::invalid_argument>([&] { ForbiddenBase.Validate(); },
			"custom class validation rejects a native base without data-only subclass policy");

		RuntimeSchemaRegistry Cycle;
		Cycle.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		Cycle.RegisterClass(MakeCustomClassDefinition("Game", "A"), "Game.B");
		Cycle.RegisterClass(MakeCustomClassDefinition("Game", "B", {
			{.Name = "Other", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 0},
		}), "Game.A");
		CheckThrows<std::invalid_argument>([&] { Cycle.Validate(); },
			"custom-on-custom inheritance cycles reject the complete candidate");

		RuntimeSchemaRegistry DuplicateProperty;
		DuplicateProperty.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		CheckThrows<std::invalid_argument>([&] {
			DuplicateProperty.RegisterClass(MakeCustomClassDefinition("Game", "Duplicate", {
				{.Name = "Value", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 0},
				{.Name = "Value", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 1},
			}), "Test.Host");
		}, "custom class registration rejects duplicate property identities");

		RuntimeSchemaRegistry InvalidDefault;
		InvalidDefault.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		CheckThrows<std::invalid_argument>([&] {
			InvalidDefault.RegisterClass(MakeCustomClassDefinition("Game", "InvalidDefault", {
				{.Name = "Value", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = std::string("0")},
			}), "Test.Host");
		}, "custom class defaults must exactly match their declared scalar type");

		RuntimeSchemaRegistry ProtectedNamespace;
		ProtectedNamespace.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		CheckThrows<std::invalid_argument>([&] {
			ProtectedNamespace.RegisterClass(MakeCustomClassDefinition("Engine", "Impostor"), "Test.Host");
		}, "project classes cannot impersonate the protected Engine namespace");

		RuntimeSchemaRegistry NativeCollision;
		auto NativeHost = MakeCustomSubclassableHost("Host");
		NativeHost.Properties.emplace("Name", MakeReadOnlySchemaProperty("Name"));
		NativeCollision.RegisterNative<SchemaTestTypeA>(std::move(NativeHost));
		NativeCollision.RegisterClass(MakeCustomClassDefinition("Game", "Collision", {
			{.Name = "Name", .Type = SchemaExtensionPropertyType::String, .DefaultValue = std::string()},
		}), "Test.Host");
		CheckThrows<std::invalid_argument>([&] { NativeCollision.Validate(); },
			"custom classes cannot shadow inherited protected native members");

		RuntimeSchemaRegistry InheritedCollision;
		InheritedCollision.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		InheritedCollision.RegisterClass(MakeCustomClassDefinition("Game", "Base", {
			{.Name = "Value", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 0},
		}), "Test.Host");
		InheritedCollision.RegisterClass(MakeCustomClassDefinition("Game", "Derived", {
			{.Name = "Value", .Type = SchemaExtensionPropertyType::Integer, .DefaultValue = 1},
		}), "Game.Base");
		CheckThrows<std::invalid_argument>([&] { InheritedCollision.Validate(); },
			"custom classes cannot shadow inherited custom properties");

		RuntimeSchemaRegistry CanonicalCollision;
		CanonicalCollision.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		CanonicalCollision.RegisterEnum(MakeSchemaEnumDefinition("Game", "SharedIdentity"));
		CheckThrows<std::invalid_argument>([&] {
			CanonicalCollision.RegisterClass(
				MakeCustomClassDefinition("Game", "SharedIdentity"), "Test.Host"
			);
		}, "custom class and enum canonical-name collisions fail independently of their separated SchemaIds");

		auto MakeProperties = [](std::size_t Count) {
			std::vector<SchemaClassProperty> Properties;
			Properties.reserve(Count);
			for (std::size_t Index = 0; Index < Count; ++Index)
				Properties.push_back({
					.Name = "Value" + std::to_string(Index),
					.Type = SchemaExtensionPropertyType::Integer,
					.DefaultValue = static_cast<int>(Index),
				});
			return Properties;
		};
		RuntimeSchemaRegistry ExactPropertyLimit;
		ExactPropertyLimit.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		ExactPropertyLimit.RegisterClass(MakeCustomClassDefinition(
			"Game", "ExactProperties", MakeProperties(MaximumCustomClassProperties)
		), "Test.Host");
		FreezeSchemaRegistry(ExactPropertyLimit);
		Check(
			ExactPropertyLimit.FindClassByName("Game.ExactProperties")->DeclaredCustomProperties.size() ==
				MaximumCustomClassProperties,
			"custom class property count exactly at its canonical limit is accepted"
		);
		RuntimeSchemaRegistry PropertyOverflow;
		PropertyOverflow.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		CheckThrows<std::invalid_argument>([&] {
			PropertyOverflow.RegisterClass(MakeCustomClassDefinition(
				"Game", "TooManyProperties", MakeProperties(MaximumCustomClassProperties + 1)
			), "Test.Host");
		}, "custom class property count over its canonical limit is rejected");

		RuntimeSchemaRegistry ExactClassLimit;
		ExactClassLimit.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		for (std::size_t Index = 0; Index < MaximumCustomClassDefinitions; ++Index)
			ExactClassLimit.RegisterClass(
				MakeCustomClassDefinition("Game", "Limit" + std::to_string(Index)), "Test.Host"
			);
		FreezeSchemaRegistry(ExactClassLimit);
		Check(
			ExactClassLimit.EnumerateClasses().size() == MaximumCustomClassDefinitions + 1,
			"custom class definition count exactly at its canonical limit is accepted"
		);
		RuntimeSchemaRegistry ClassOverflow;
		ClassOverflow.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		for (std::size_t Index = 0; Index < MaximumCustomClassDefinitions; ++Index)
			ClassOverflow.RegisterClass(
				MakeCustomClassDefinition("Game", "Limit" + std::to_string(Index)), "Test.Host"
			);
		CheckThrows<std::invalid_argument>([&] {
			ClassOverflow.RegisterClass(MakeCustomClassDefinition("Game", "Overflow"), "Test.Host");
		}, "custom class definition count over its canonical limit is rejected");

		RuntimeSchemaRegistry ExactDepth;
		ExactDepth.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		std::string BaseName = "Test.Host";
		for (std::size_t Index = 0; Index < MaximumCustomClassInheritanceDepth - 1; ++Index) {
			const auto Name = "Depth" + std::to_string(Index);
			ExactDepth.RegisterClass(MakeCustomClassDefinition("Game", Name, {{
				.Name = "Value" + std::to_string(Index),
				.Type = SchemaExtensionPropertyType::Integer,
				.DefaultValue = 0,
			}}), BaseName);
			BaseName = "Game." + Name;
		}
		FreezeSchemaRegistry(ExactDepth);
		Check(
			ExactDepth.FindClassByName(BaseName) != nullptr,
			"custom inheritance depth exactly at its canonical limit is accepted"
		);
		RuntimeSchemaRegistry DepthOverflow;
		DepthOverflow.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		BaseName = "Test.Host";
		for (std::size_t Index = 0; Index < MaximumCustomClassInheritanceDepth; ++Index) {
			const auto Name = "Depth" + std::to_string(Index);
			DepthOverflow.RegisterClass(MakeCustomClassDefinition("Game", Name, {{
				.Name = "Value" + std::to_string(Index),
				.Type = SchemaExtensionPropertyType::Integer,
				.DefaultValue = 0,
			}}), BaseName);
			BaseName = "Game." + Name;
		}
		CheckThrows<std::invalid_argument>([&] { DepthOverflow.Validate(); },
			"custom inheritance depth over its canonical limit is rejected");

		RuntimeSchemaRegistry EmbeddedNull;
		EmbeddedNull.RegisterNative<SchemaTestTypeA>(MakeCustomSubclassableHost("Host"));
		CheckThrows<std::invalid_argument>([&] {
			EmbeddedNull.RegisterClass(MakeCustomClassDefinition("Game", "EmbeddedNull", {{
				.Name = std::string("Bad\0Name", 8),
				.Type = SchemaExtensionPropertyType::Integer,
				.DefaultValue = 0,
			}}), "Test.Host");
		}, "custom class property names reject embedded nulls");

		const auto &Authority = GetRuntimeSchemaBootstrapAuthority();
		auto Prepare = [&](RuntimeSchemaLifecycle &Lifecycle) {
			Lifecycle.BeginCandidate(Authority);
			Lifecycle.RegisterNative<SchemaTestTypeA>(Authority, MakeCustomSubclassableHost("Host"));
			Lifecycle.AdvanceRegistrationPhase(Authority, RuntimeSchemaLifecyclePhase::CoreRegistration);
			Lifecycle.AdvanceRegistrationPhase(Authority, RuntimeSchemaLifecyclePhase::PreRunRegistration);
		};
		RuntimeSchemaLifecycle Denied;
		Prepare(Denied);
		CheckThrows<std::runtime_error>([&] {
			Denied.RegisterClass(Authority, MakeCustomClassDefinition("Game", "Denied"), "Test.Host",
				{ScriptExecutionDomain::PreRun, {}});
		}, "PreRun domain without DefineSchema cannot register a custom class");
		Check(!Denied.HasCandidate(), "capability-denied custom registration discards the hidden candidate");

		RuntimeSchemaLifecycle Atomic;
		Prepare(Atomic);
		ExecutePreRunRegistration(Atomic, Authority, R"(
			Schema:RegisterEnum({ Namespace="Game", Name="NeverPublished", Version=1, Items={ Value=0 } })
			Schema:RegisterClass({ Namespace="Game", Name="A", Version=1, Base="Game.B",
				Properties={ Value={ Type="Integer", Default=0 } } })
			Schema:RegisterClass({ Namespace="Game", Name="B", Version=1, Base="Game.A",
				Properties={ Other={ Type="Integer", Default=0 } } })
		)", "custom-class-cycle");
		Atomic.AdvanceRegistrationPhase(Authority, RuntimeSchemaLifecyclePhase::Validation);
		CheckThrows<std::runtime_error>([&] { Atomic.ValidateCandidate(Authority); },
			"late custom inheritance validation failure aborts the complete mixed candidate");
		Check(!Atomic.HasCandidate() && !Atomic.HasActiveRegistry(),
			"failed custom class candidate publishes no enum, class, generation, or partial state");

		auto BuildClassLimitSource = [](std::size_t Count) {
			return "for index = 1, " + std::to_string(Count) + " do "
				"Schema:RegisterClass({Namespace='Game',Name='Class' .. index,Version=1,Base='Test.Host',"
				"Properties={Value={Type='Integer',Default=0}}}) end";
		};
		RuntimeSchemaLifecycle ExactPreRunClassLimit;
		Prepare(ExactPreRunClassLimit);
		ExecutePreRunRegistration(
			ExactPreRunClassLimit, Authority,
			BuildClassLimitSource(MaximumCustomClassDefinitions), "exact-custom-class-limit"
		);
		Check(ExactPreRunClassLimit.HasCandidate(),
			"PreRun custom class count exactly at its facade limit is accepted");
		ExactPreRunClassLimit.AbortCandidate(Authority);

		RuntimeSchemaLifecycle PreRunClassOverflow;
		Prepare(PreRunClassOverflow);
		CheckThrows<PreRunRegistrationError>([&] {
			ExecutePreRunRegistration(
				PreRunClassOverflow, Authority,
				BuildClassLimitSource(MaximumCustomClassDefinitions + 1), "custom-class-limit-overflow"
			);
		}, "PreRun custom class count over its facade limit aborts registration");
		Check(!PreRunClassOverflow.HasCandidate(),
			"PreRun custom class count overflow leaks no earlier definitions");

		auto BuildPropertyLimitSource = [](std::size_t Count) {
			return "local properties = {} for index = 1, " + std::to_string(Count) + " do "
				"properties['Value' .. index] = {Type='Integer',Default=0} end "
				"Schema:RegisterClass({Namespace='Game',Name='PropertyLimit',Version=1,Base='Test.Host',"
				"Properties=properties})";
		};
		RuntimeSchemaLifecycle ExactPreRunPropertyLimit;
		Prepare(ExactPreRunPropertyLimit);
		ExecutePreRunRegistration(
			ExactPreRunPropertyLimit, Authority,
			BuildPropertyLimitSource(MaximumCustomClassProperties), "exact-custom-property-limit"
		);
		Check(ExactPreRunPropertyLimit.HasCandidate(),
			"PreRun custom property count exactly at its facade limit is accepted");
		ExactPreRunPropertyLimit.AbortCandidate(Authority);

		RuntimeSchemaLifecycle PreRunPropertyOverflow;
		Prepare(PreRunPropertyOverflow);
		CheckThrows<PreRunRegistrationError>([&] {
			ExecutePreRunRegistration(
				PreRunPropertyOverflow, Authority,
				BuildPropertyLimitSource(MaximumCustomClassProperties + 1), "custom-property-limit-overflow"
			);
		}, "PreRun custom property count over its facade limit aborts registration");
		Check(!PreRunPropertyOverflow.HasCandidate(),
			"PreRun custom property count overflow publishes no partial class");

		for (const auto Source : {
			"Schema:RegisterClass({Namespace='Game',Name='StringVersion',Version='1',Base='Test.Host',Properties={Value={Type='Integer',Default=0}}})",
			"Schema:RegisterClass({Namespace='Game',Name='Callback',Version=1,Base='Test.Host',Properties={Value={Type='Integer',Default=0}},Callback=function() end})",
		}) {
			RuntimeSchemaLifecycle StrictClassPayload;
			Prepare(StrictClassPayload);
			CheckThrows<PreRunRegistrationError>([&] {
				ExecutePreRunRegistration(
					StrictClassPayload, Authority, Source, "strict-custom-class-payload"
				);
			}, "PreRun custom class registration rejects wrong types and behavior fields");
			Check(!StrictClassPayload.HasCandidate(),
				"strict custom class payload rejection aborts the complete candidate");
		}
	}

	void TestViewportPickClipPlanes() {
		using namespace gargantuan;
		auto CheckBox = [](float PixelX, float CenterX, float Depth, float DepthSize,
			std::optional<float> Expected, const char *Message) {
			RenderSnapshot Snapshot;
			Snapshot.Id = 1;
			Snapshot.ViewportWidth = Snapshot.ViewportHeight = 100;
			Snapshot.Camera.VerticalFieldOfView = 90.0f;
			Snapshot.Camera.NearPlane = 1.0f;
			Snapshot.Camera.FarPlane = 10.0f;
			RenderItem Item;
			Item.Object = {1, 1};
			Item.ModelMatrix[2][2] = DepthSize;
			Item.ModelMatrix[3] = {CenterX, 0.0f, -Depth, 1.0f};
			Item.InverseModelMatrix = glm::inverse(Item.ModelMatrix);
			Snapshot.Items.push_back(Item);
			RenderPublication Publication;
			Publication.Id = 1;
			Publication.FullResync = true;
			Publication.Frame.ViewportWidth = Publication.Frame.ViewportHeight = 100;
			Publication.Frame.Camera = Snapshot.Camera;
			Publication.Creates.push_back({Item});
			RenderProjection Projection;
			(void)Projection.Apply(Publication);
			for (const auto &Pick : {PickEditorViewport(Snapshot, PixelX, 49.5f), PickEditorViewport(Projection, PixelX, 49.5f)}) {
				Check(Expected ? Pick && Pick->Object == Item.Object && std::abs(Pick->Distance - *Expected) < 0.001f :
					!Pick, Message);
			}
		};
		CheckBox(49.5f, 0, 0.6f, 0.2f, std::nullopt, "geometry clipped before the near plane cannot be picked");
		CheckBox(49.5f, 0, 1.0f, 0.4f, 1.0f, "bounds straddling the near plane start at the visible ray interval");
		CheckBox(49.5f, 0, 11.0f, 0.4f, std::nullopt, "geometry beyond the far plane cannot be picked");
		CheckBox(49.5f, 0, 10.1f, 0.6f, 9.8f, "geometry straddling the far plane remains pickable");
		CheckBox(89.5f, 7.2f, 9.0f, 0.5f, 8.75f * std::sqrt(1.64f),
			"off-center picks reach the far plane along the oblique ray");
		CheckBox(89.5f, 0.68f, 0.85f, 0.16f, std::nullopt,
			"off-center geometry before the near plane stays clipped even beyond its radial distance");

		auto Game = std::make_shared<DataModel>();
		auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Grid = std::make_shared<BlockGrid>();
		blockgrid::Field Field;
		const std::array<blockgrid::Write, 2> Cells{{
			{blockgrid::SingleCell({0,0,-1}), {blockgrid::Stone}},
			{blockgrid::SingleCell({0,0,-3}), {blockgrid::Brick}},
		}};
		Check(Field.Apply(Cells), "grid clipping fixture contains separated surfaces on one ray");
		Grid->RestoreField(std::move(Field));
		Grid->SetParent(Space);
		RenderPublisher Publisher;
		RenderProjection Projection;
		RenderCameraInput Camera;
		Camera.Position = {.5f, .5f, 0};
		Camera.NearPlane = 1.125f;
		auto PickGrid = [&](float FarPlane) {
			Camera.FarPlane = FarPlane;
			(void)Projection.Apply(*Publisher.Publish(*Space, Camera, 100, 100));
			return PickEditorViewport(Projection, 49.5f, 49.5f, Space.get());
		};
		Check(!PickGrid(1.5f), "an entirely clipped cell does not select the grid's mesh bounds");
		const auto Deeper = PickGrid(10);
		Check(Deeper && Deeper->Object == Grid->GetObjectId() && Deeper->Cell == glm::ivec3(0,0,-3) &&
			Deeper->LocalNormal == glm::ivec3(0,0,1) && std::abs(Deeper->Distance - 2) < 1e-5f,
			"the visible cell behind a clipped foreground cell returns its own distance and face");
		auto Coincident = std::make_shared<Part>();
		Coincident->SetSize({1,1,1});
		Coincident->SetCFrame(CFrame(glm::vec3(.5f,.5f,-2.5f)));
		Coincident->SetParent(Space);
		const auto Tied = PickGrid(10);
		Check(Tied && Tied->Object == std::min(Grid->GetObjectId(), Coincident->GetObjectId()),
			"coincident grid and Part surfaces select the stable lower object identity");
	}

	void TestRenderSnapshotExtraction() {
		using namespace gargantuan;
		auto game = std::make_shared<DataModel>();
		auto workspace = std::dynamic_pointer_cast<Workspace>(game->GetService("Workspace"));
		Check(workspace != nullptr, "render extraction fixture obtains Workspace");

		auto primary = std::make_shared<Part>();
		primary->SetName("PrimaryRenderPart");
		primary->SetSize({2.0f, 4.0f, 6.0f});
		primary->SetColor(Color3(0.25f, 0.5f, 0.75f));
		primary->SetTransparency(0.2f);
		primary->SetShape(Enums::PartType::Wedge);
		primary->SetCFrame(CFrame(glm::vec3(0.0f, 0.0f, 0.0f)));
		primary->SetParent(workspace);
		const auto primaryId = primary->GetObjectId();

		auto secondary = std::make_shared<Part>();
		secondary->SetName("SecondaryRenderPart");
		secondary->SetCFrame(CFrame(glm::vec3(5.0f, 0.0f, 0.0f)));
		secondary->SetParent(workspace);
		const auto secondaryId = secondary->GetObjectId();

		auto camera = std::make_shared<Camera>();
		camera->SetCFrame(CFrame::lookAt({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
		camera->SetFieldOfView(60.0f);

		RenderExtractor extractor;
		auto invalidCamera = MakeRenderCameraInput(*camera);
		invalidCamera.LookDirection = {};
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(extractor.Extract(*workspace, invalidCamera, 320, 200)); },
			"invalid camera prevents RenderSnapshot publication"
		);
		Check(
			extractor.GetLastSnapshotId() == InvalidRenderSnapshotId,
			"failed extraction does not consume a RenderSnapshot identity"
		);
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(extractor.Extract(*workspace, MakeRenderCameraInput(*camera), 0, 200)); },
			"invalid viewport dimensions prevent RenderSnapshot publication"
		);

		auto first = extractor.Extract(*workspace, MakeRenderCameraInput(*camera), 320, 200);
		Check(
			first && first->Id == 1 && first->ViewportWidth == 320 && first->ViewportHeight == 200,
			"valid world produces a complete first RenderSnapshot"
		);
		Check(
			first->Camera.Position == glm::vec3(0.0f, 0.0f, 10.0f) &&
				std::abs(first->Camera.VerticalFieldOfView - 60.0f) < 1e-5f,
			"camera values are extracted into owned snapshot state"
		);
		Check(first->Items.size() == 2, "all valid primitive render items are extracted");
		Check(
			std::ranges::is_sorted(first->Items, {}, &RenderItem::Object),
			"RenderSnapshot items have deterministic ObjectId ordering"
		);
		auto primaryItem = std::ranges::find(first->Items, primaryId, &RenderItem::Object);
		Check(
			primaryItem != first->Items.end() && primaryItem->Geometry == RenderGeometry::Wedge &&
				primaryItem->Object == primaryId && primaryItem->Color == glm::vec4(0.25f, 0.5f, 0.75f, 0.8f),
			"primitive geometry, visual state, and stable picking identity are extracted"
		);
		const auto firstPrimaryModel = primaryItem->ModelMatrix;
		const auto firstCameraPosition = first->Camera.Position;

		primary->SetCFrame(CFrame(glm::vec3(2.0f, 3.0f, 4.0f)));
		primary->SetColor(Color3(1.0f, 0.0f, 0.0f));
		camera->SetCFrame(CFrame::lookAt({0.0f, 5.0f, 15.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
		Check(
			primaryItem->ModelMatrix == firstPrimaryModel && primaryItem->Color == glm::vec4(0.25f, 0.5f, 0.75f, 0.8f) &&
				first->Camera.Position == firstCameraPosition,
			"runtime and camera mutation cannot alter an already published RenderSnapshot"
		);

		auto second = extractor.Extract(*workspace, MakeRenderCameraInput(*camera), 320, 200);
		Check(second->Id == 2, "successful RenderSnapshot extraction increments frame identity");
		auto updatedPrimary = std::ranges::find(second->Items, primaryId, &RenderItem::Object);
		Check(
			updatedPrimary != second->Items.end() && updatedPrimary->ModelMatrix != firstPrimaryModel &&
				second->Camera.Position != firstCameraPosition,
			"a later snapshot observes newly committed runtime state"
		);

		primary->SetCFrame(CFrame(glm::vec3(0.0f, 0.0f, 0.0f)));
		auto visibleSnapshot = extractor.Extract(
			*workspace,
			MakeLookAtRenderCameraInput({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 60.0f),
			320,
			200
		);
		auto pick = PickEditorViewport(*visibleSnapshot, 159.5f, 99.5f);
		Check(pick && pick->Object == primaryId, "snapshot picking returns the stable ObjectId for the visible item");

		primary->Destroy();
		Check(!ObjectRegistry::Get().Lookup(primaryId), "destroyed render item identity is stale in the ObjectRegistry");
		Check(
			std::ranges::find(visibleSnapshot->Items, primaryId, &RenderItem::Object) != visibleSnapshot->Items.end(),
			"destroying an Instance does not invalidate an in-flight RenderSnapshot"
		);
		pick = PickEditorViewport(*visibleSnapshot, 159.5f, 99.5f);
		Check(
			pick && pick->Object == primaryId,
			"the displayed snapshot retains its frame-local picking identity after runtime destruction"
		);
		auto afterDestroy = extractor.Extract(*workspace, MakeRenderCameraInput(*camera), 320, 200);
		Check(
			std::ranges::find(afterDestroy->Items, primaryId, &RenderItem::Object) == afterDestroy->Items.end(),
			"a newly extracted snapshot excludes destroyed objects"
		);

		secondary->SetSize({0.0f, 1.0f, 1.0f});
		auto invalidItem = extractor.Extract(*workspace, MakeRenderCameraInput(*camera), 320, 200);
		Check(
			std::ranges::find(invalidItem->Items, secondaryId, &RenderItem::Object) == invalidItem->Items.end() &&
				!invalidItem->Diagnostics.empty(),
			"singular item transforms are rejected with an explicit extraction diagnostic"
		);

		const auto identityBeforeWorkerAttempt = extractor.GetLastSnapshotId();
		{
			ExecutionDomainScope worker(ExecutionDomain::Worker);
			CheckThrows<std::logic_error>(
				[&] { static_cast<void>(extractor.Extract(*workspace, MakeRenderCameraInput(*camera), 320, 200)); },
				"RenderSnapshot extraction is confined to the authoritative Main domain"
			);
		}
		Check(
			extractor.GetLastSnapshotId() == identityBeforeWorkerAttempt,
			"rejected off-domain extraction does not publish a snapshot"
		);
	}

	void TestScriptSecurityModel() {
		using namespace gargantuan;
		Check(GetScriptExecutionDomainName(ScriptExecutionDomain::Core) == "Core", "Core script domain is represented");
		Check(GetScriptExecutionDomainName(ScriptExecutionDomain::PreRun) == "PreRun", "PreRun script domain is represented");
		Check(GetScriptExecutionDomainName(ScriptExecutionDomain::Studio) == "Studio", "Studio script domain is represented");
		Check(GetScriptExecutionDomainName(ScriptExecutionDomain::Server) == "Server", "Server script domain is represented");
		Check(GetScriptExecutionDomainName(ScriptExecutionDomain::Client) == "Client", "Client script domain is represented");

		ScriptSecurityContext coreWithoutCapabilities{ScriptExecutionDomain::Core, {}};
		ScriptSecurityContext serverMutator{
			ScriptExecutionDomain::Server,
			{ScriptCapability::MutateDataModel},
		};
		ScriptSecurityContext clientProcessOnly{
			ScriptExecutionDomain::Client,
			{ScriptCapability::ProcessControl},
		};
		Check(
			!coreWithoutCapabilities.HasCapability(ScriptCapability::MutateDataModel),
			"Core domain does not imply mutation capability"
		);
		Check(
			!coreWithoutCapabilities.HasCapability(ScriptCapability::DefineSchema) &&
				ScriptSecurityContext::PreRunRegistration().HasCapability(ScriptCapability::DefineSchema),
			"schema definition authority is an explicit capability rather than a domain rank"
		);
		Check(
			!clientProcessOnly.HasCapability(ScriptCapability::ReadDataModel),
			"capabilities are independent rather than a numeric privilege hierarchy"
		);

		for (const auto Runtime : {ScriptSecurityContext::ServerRuntime(), ScriptSecurityContext::ClientRuntime()}) {
			Check(
				Runtime.HasCapability(ScriptCapability::ReadDataModel) &&
					Runtime.HasCapability(ScriptCapability::MutateDataModel),
				"ordinary runtime scripts receive gameplay DataModel capabilities"
			);
			Check(
				!Runtime.HasCapability(ScriptCapability::EditorCommands) &&
					!Runtime.HasCapability(ScriptCapability::FilesystemRead) &&
					!Runtime.HasCapability(ScriptCapability::FilesystemWrite) &&
					!Runtime.HasCapability(ScriptCapability::ProcessControl) &&
					!Runtime.HasCapability(ScriptCapability::DefineSchema),
				"runtime scripts do not inherit editor, filesystem, process, or schema authority"
			);
		}
		auto Process = std::make_shared<ProcessService>();
		{
			ScriptSecurityScope RuntimeScope(ScriptSecurityContext::ClientRuntime());
			CheckThrows<std::runtime_error>(
				[&] { Process->FlushStdout(); }, "ProcessService enforces ProcessControl for ordinary runtime scripts"
			);
		}

		auto folder = std::make_shared<Folder>();
		const auto id = folder->GetObjectId();
		MutationGateway gateway;
		auto deniedCore = gateway.Apply(
			UpdatePropertyCommand{id, "Name", std::string("DeniedCore")},
			coreWithoutCapabilities
		);
		Check(deniedCore.Status == MutationStatus::Unauthorized, "native gateway enforces explicit capabilities for Core");
		auto allowedServer = gateway.Apply(
			UpdatePropertyCommand{id, "Name", std::string("AllowedServer")},
			serverMutator
		);
		Check(
			allowedServer.Succeeded() && folder->GetName() == "AllowedServer",
			"Server domain can mutate only when explicitly granted MutateDataModel"
		);
		auto deniedClient = gateway.Apply(
			UpdatePropertyCommand{id, "Name", std::string("DeniedClient")},
			clientProcessOnly
		);
		Check(deniedClient.Status == MutationStatus::Unauthorized, "unrelated ProcessControl does not grant mutation");
		folder->Destroy();
	}

	void TestMutationGateway() {
		using namespace gargantuan;
		auto &journal = ChangeJournal::Get();
		journal.Clear();
		auto folder = std::make_shared<Folder>();
		const auto id = folder->GetObjectId();
		journal.Clear();

		MutationGateway gateway;
		JobSystem jobs(2);
		auto submitted = std::make_shared<JobGroup>();
		std::shared_ptr<MutationCompletion> completion;
		jobs.Submit(
			[&] { completion = gateway.Submit(UpdatePropertyCommand{id, "Name", std::string("FromWorker")}); },
			submitted
		);
		submitted->Wait();
		Check(folder->GetName() != "FromWorker", "worker submission does not mutate authoritative state");
		Check(journal.ReadSince(0).empty(), "queued command is not recorded before commit");
		Check(gateway.Drain() == 1, "Main drains one queued mutation");
		Check(completion->Wait().Succeeded(), "queued property mutation succeeds");
		Check(folder->GetName() == "FromWorker", "Main applies worker property mutation");
		auto records = journal.ReadSince(0);
		Check(records.size() == 1, "successful property command emits exactly one change record");
		Check(
			std::holds_alternative<PropertyUpdatedChange>(records.front().Payload) &&
				std::get<PropertyUpdatedChange>(records.front().Payload).PropertyName == "Name" &&
				std::get<std::string>(std::get<PropertyUpdatedChange>(records.front().Payload).Value) == "FromWorker",
			"property command records the committed property value"
		);

		journal.Clear();
		auto invalid = gateway.Apply(UpdatePropertyCommand{id, "Missing", std::string("value")});
		Check(invalid.Status == MutationStatus::InvalidProperty, "invalid property command is rejected");
		Check(journal.ReadSince(0).empty(), "invalid property command emits no record");
		auto wrongType = gateway.Apply(UpdatePropertyCommand{id, "Name", 42});
		Check(wrongType.Status == MutationStatus::ValidationFailed, "wrong native property type is rejected");
		Check(journal.ReadSince(0).empty(), "wrong native property type emits no record");

		auto *nameProperty = const_cast<InstanceProperty *>(folder->FindProperty("Name"));
		const auto originalValidator = nameProperty->Validate;
		nameProperty->Validate = [](const std::any &value) {
			auto *name = std::any_cast<std::string>(&value);
			return name && *name != "Rejected";
		};
		auto validation = gateway.Apply(UpdatePropertyCommand{id, "Name", std::string("Rejected")});
		Check(validation.Status == MutationStatus::ValidationFailed, "schema validation rejects command value");
		Check(journal.ReadSince(0).empty(), "validation failure emits no record");
		nameProperty->Validate = originalValidator;

		const auto originalPermission = nameProperty->WritePermission;
		nameProperty->WritePermission = Enums::Permission::Engine;
		auto unauthorized = gateway.Apply(UpdatePropertyCommand{id, "Name", std::string("Unauthorized")});
		Check(unauthorized.Status == MutationStatus::Unauthorized, "property permission rejects command origin");
		Check(journal.ReadSince(0).empty(), "unauthorized command emits no record");
		nameProperty->WritePermission = originalPermission;

		auto readOnly = gateway.Apply(UpdatePropertyCommand{id, "Destroyed", true});
		Check(readOnly.Status == MutationStatus::ReadOnly, "read-only property command is rejected");
		Check(journal.ReadSince(0).empty(), "read-only command emits no record");

		MutationResult bypass;
		auto bypassGroup = std::make_shared<JobGroup>();
		jobs.Submit([&] { bypass = gateway.Apply(UpdatePropertyCommand{id, "Name", std::string("Bypass")}); }, bypassGroup);
		bypassGroup->Wait();
		Check(bypass.Status == MutationStatus::WrongExecutionDomain, "worker direct apply is unauthorized");
		Check(journal.ReadSince(0).empty(), "unauthorized worker apply emits no record");

		auto ProjectRoot = std::make_shared<DataModel>();
		auto parent = std::make_shared<Folder>();
		parent->SetParent(ProjectRoot);
		const auto parentId = parent->GetObjectId();
		journal.Clear();
		auto created = gateway.Apply(CreateObjectCommand{
			SchemaId::FromNativeName("Engine", "Folder"), 1, parentId, std::nullopt
		});
		Check(created.Succeeded() && created.Object.has_value(), "create command constructs an owned object");
		auto createdObject = ObjectRegistry::Get().Lookup(*created.Object);
		Check(createdObject && createdObject->GetParent() == parent, "created object is attached to its authoritative parent");
		auto otherParent = std::make_shared<Folder>();
		otherParent->SetParent(ProjectRoot);
		const auto otherParentId = otherParent->GetObjectId();
		journal.Clear();
		const auto ReparentCursor = journal.CreateCursor(ProjectRoot->GetObjectId());
		auto reparented = gateway.Apply(ReparentObjectCommand{*created.Object, otherParentId});
		Check(reparented.Succeeded() && createdObject->GetParent() == otherParent, "reparent command applies on Main");
		Check(journal.Read(ReparentCursor).Records.size() == 1,
			"reparent command emits one committed record");
		auto CycleResult = gateway.Apply(ReparentObjectCommand{otherParentId, *created.Object});
		Check(CycleResult.Status == MutationStatus::InvalidParent &&
			CycleResult.Message.find("hierarchy cycle") != std::string::npos,
			"reparent diagnostics distinguish hierarchy cycles");
		auto ForeignWorld = std::make_shared<DataModel>();
		auto ForeignParent = std::make_shared<Folder>();
		ForeignParent->SetParent(ForeignWorld);
		auto CrossScopeResult = gateway.Apply(ReparentObjectCommand{*created.Object, ForeignParent->GetObjectId()});
		Check(CrossScopeResult.Status == MutationStatus::InvalidParent &&
			CrossScopeResult.Message.find("different DataModel") != std::string::npos,
			"reparent diagnostics distinguish cross-DataModel targets");
		journal.Clear();
		auto destroyed = gateway.Apply(DestroyObjectCommand{*created.Object});
		Check(destroyed.Succeeded() && createdObject->GetDestroyed(), "destroy command applies on Main");
		Check(!ObjectRegistry::Get().Lookup(*created.Object), "destroy command invalidates lookup");

		auto ScriptValue = std::make_shared<ModuleScript>();
		ScriptValue->SetParent(ProjectRoot);
		const auto RevisionBeforeInvalidSource = ProjectRoot->GetAuthoritativeRevision();
		bool InvalidUtf8Rejected = false;
		try { ScriptValue->SetSource(std::string("\xC0", 1)); }
		catch (const std::invalid_argument &) { InvalidUtf8Rejected = true; }
		Check(InvalidUtf8Rejected && ScriptValue->GetSource().empty() &&
			ProjectRoot->GetAuthoritativeRevision() == RevisionBeforeInvalidSource,
			"script source rejects malformed UTF-8 without changing authoritative state");

		folder->Destroy();
		journal.Clear();
		auto dead = gateway.Apply(UpdatePropertyCommand{id, "Name", std::string("Dead")});
		Check(dead.Status == MutationStatus::StaleObject, "destroyed object command is rejected as stale");
		Check(journal.ReadSince(0).empty(), "destroyed object command emits no record");
		jobs.Shutdown(true);
	}

	void TestBoundedJournalCursor() {
		using namespace gargantuan;
		auto &journal = ChangeJournal::Get();
		const auto originalCapacity = journal.GetCapacity();
		journal.Clear();
		journal.SetCapacity(2);
		auto folder = std::make_shared<Folder>();
		const auto id = folder->GetObjectId();
		auto cursor = journal.CreateCursor();
		folder->SetName("One");
		folder->SetName("Two");
		auto available = journal.Read(cursor, 1);
		Check(available.Status == ChangeReadStatus::Available, "live cursor reads retained changes");
		Check(available.Records.size() == 1, "cursor read respects its record bound");
		folder->SetName("Three");
		folder->SetName("Four");
		auto stale = journal.Read(cursor);
		Check(stale.Status == ChangeReadStatus::ResnapshotRequired, "evicted cursor requires resnapshot");
		const auto beforeClear = journal.CreateCursor().NextSequence;
		journal.Clear();
		folder->SetName("Five");
		Check(
			journal.CreateCursor().NextSequence > beforeClear,
			"clearing retained records does not reuse journal sequence numbers"
		);
		journal.SetCapacity(originalCapacity);
		journal.Clear();
	}

	void TestJournalCursorRangeReference() {
		using namespace gargantuan;
		auto &Journal = ChangeJournal::Get();
		const auto OriginalCapacity = Journal.GetCapacity();
		auto World = std::make_shared<DataModel>();
		const auto Scope = World->GetObjectId();
		Journal.SetCapacity(137);
		const auto Start = Journal.CreateCursor(Scope);
		for (std::size_t Index = 0; Index < 500; ++Index)
			(void)Journal.Commit(Scope, Scope, TagAddedChange{std::to_string(Index)});
		const auto End = Journal.CreateCursor(Scope);
		const auto Oldest = End.NextSequence - 137;
		const auto Window = Journal.GetRetentionWindow(Scope);
		Check(Window.OldestSequence == Oldest && Window.NextSequence == End.NextSequence &&
			Window.RetainedRecords == 137 && Window.Capacity == 137,
			"read-only journal retention window matches bounded cursor reference");
		for (std::uint64_t Sequence = Start.NextSequence; Sequence <= End.NextSequence + 1; ++Sequence) {
			for (const auto Limit : {0u, 1u, 17u, 137u, 512u}) {
				const auto Read = Journal.Read({Scope, Sequence}, Limit);
				const auto Pinned = Journal.ReadPinned({Scope, Sequence}, Limit);
				const bool Stale = Sequence < Oldest;
				const auto ExpectedCount = Stale || Sequence >= End.NextSequence ? std::uint64_t{0}
					: std::min<std::uint64_t>(Limit, End.NextSequence - Sequence);
				Check(Read.Status == (Stale ? ChangeReadStatus::ResnapshotRequired : ChangeReadStatus::Available) &&
					Read.Records.size() == ExpectedCount && Read.Cursor.Scope == Scope &&
					Read.Cursor.NextSequence == (Stale ? Oldest : Sequence + ExpectedCount),
					"journal cursor range equals independent sequence reference including zero limits and future cursors");
				Check(Pinned.Status == Read.Status && Pinned.Cursor.Scope == Read.Cursor.Scope &&
					Pinned.Cursor.NextSequence == Read.Cursor.NextSequence && Pinned.Records.size() == Read.Records.size(),
					"pinned read retains the value-read cursor, status and bound for every range");
				for (std::size_t Index = 0; Index < Read.Records.size(); ++Index)
					Check(Pinned.Records[Index]->Sequence == Read.Records[Index].Sequence &&
						Pinned.Records[Index]->Scope == Read.Records[Index].Scope &&
						std::get<TagAddedChange>(Pinned.Records[Index]->Payload).TagName ==
							std::get<TagAddedChange>(Read.Records[Index].Payload).TagName &&
						Read.Records[Index].Sequence == Sequence + Index && Read.Records[Index].Scope == Scope &&
						std::get<TagAddedChange>(Read.Records[Index].Payload).TagName ==
							std::to_string(Sequence + Index - Start.NextSequence),
						"journal bounded range preserves record identity, payload and order");
			}
		}
		Journal.Clear();
		Check(Journal.Read({Scope, Oldest}, 0).Status == ChangeReadStatus::ResnapshotRequired &&
			Journal.Read(End, 17).Records.empty(), "cleared journal preserves lag detection and its end cursor");
		std::vector<std::pair<ObjectId, ChangePayload>> Batch;
		for (std::size_t Index = 0; Index < 200; ++Index) Batch.emplace_back(Scope, TagAddedChange{"Batch"});
		Journal.CommitBatch(Scope, std::move(Batch));
		const auto BatchEnd = Journal.CreateCursor(Scope);
		const auto Tail = Journal.Read({Scope, BatchEnd.NextSequence - 17}, 512);
		Check(Tail.Records.size() == 17 && Tail.Cursor.NextSequence == BatchEnd.NextSequence &&
			Tail.Records.front().Sequence == BatchEnd.NextSequence - 17,
			"batch retention and clear leave a contiguous readable tail");
		Journal.SetCapacity(0);
		Check(Journal.Read(BatchEnd).Records.empty() &&
			Journal.Read({Scope, BatchEnd.NextSequence - 1}).Status == ChangeReadStatus::ResnapshotRequired,
			"zero retention keeps end-cursor and stale-cursor semantics");
		Journal.SetCapacity(OriginalCapacity);
	}

	void TestPinnedJournalRead() {
		using namespace gargantuan;
		auto &Journal = ChangeJournal::Get();
		const auto OriginalCapacity = Journal.GetCapacity();
		auto World = std::make_shared<DataModel>();
		const auto Scope = World->GetObjectId();
		Journal.SetCapacity(4);
		const auto Cursor = Journal.CreateCursor(Scope);
		const std::string Value(24 * 1024, 'N');
		(void)Journal.Commit(Scope, Scope, PropertyUpdatedChange{"Name", Value, true});
		auto First = Journal.ReadPinned(Cursor, 1);
		auto Again = Journal.ReadPinned(Cursor, 1);
		auto ValueRead = Journal.Read(Cursor, 1);
		const auto &PinnedValue = std::get<std::string>(
			std::get<PropertyUpdatedChange>(First.Records.front()->Payload).Value);
		const auto &CopiedValue = std::get<std::string>(
			std::get<PropertyUpdatedChange>(ValueRead.Records.front().Payload).Value);
		Check(First.Status == ChangeReadStatus::Available && First.Records.size() == 1 &&
			First.Cursor.NextSequence == Cursor.NextSequence + 1 && First.Records.front() == Again.Records.front() &&
			PinnedValue.data() != CopiedValue.data() && PinnedValue == CopiedValue,
			"pinned reads share one immutable large value while legacy reads remain independent copies");
		std::atomic<bool> Stop = false;
		std::atomic<bool> ReaderValid = true;
		std::thread Reader([&] {
			while (!Stop.load(std::memory_order_relaxed)) {
				auto Snapshot = Journal.ReadPinned(Cursor, 4);
				if (Snapshot.Status == ChangeReadStatus::Available) {
					for (const auto &Record : Snapshot.Records)
						if (!Record || Record->Scope != Scope || Record->Sequence >= Snapshot.Cursor.NextSequence)
							ReaderValid.store(false, std::memory_order_relaxed);
				} else if (!Snapshot.Records.empty()) ReaderValid.store(false, std::memory_order_relaxed);
				if (PinnedValue != Value) ReaderValid.store(false, std::memory_order_relaxed);
			}
		});
		for (std::size_t Index = 0; Index < 256; ++Index)
			(void)Journal.Commit(Scope, Scope, TagAddedChange{std::to_string(Index)});
		Journal.Clear();
		Stop.store(true, std::memory_order_relaxed);
		Reader.join();
		Check(ReaderValid.load(std::memory_order_relaxed) && PinnedValue == Value &&
			Journal.ReadPinned(Cursor).Status == ChangeReadStatus::ResnapshotRequired,
			"pinned record survives concurrent reads, eviction and clear without changing stale cursor behavior");
		World.reset();
		Check(PinnedValue == Value && Journal.CreateCursor(Scope).NextSequence == 1,
			"pinned record survives scope retirement without retaining its stream");
		Journal.SetCapacity(OriginalCapacity);
	}

	void TestSnapshotBaseline() {
		using namespace gargantuan;
		auto &journal = ChangeJournal::Get();
		journal.Clear();
		auto game = std::make_shared<DataModel>();
		game->SetName("SnapshotGame");
		auto first = std::make_shared<Part>();
		first->SetName("First");
		first->SetTransparency(0.25f);
		first->SetParent(game);
		auto second = std::make_shared<Part>();
		second->SetName("Second");
		second->SetParent(game);
		auto weld = std::make_shared<WeldConstraint>();
		weld->SetName("Link");
		weld->SetPart0(first);
		weld->SetPart1(second);
		weld->SetParent(game);
		auto frame = std::make_shared<Frame>();
		frame->SetName("Panel");
		frame->SetAutomaticSize(Enums::AutomaticSize::XY);
		frame->SetPosition(UDim2(0.5f, 8, 1.0f, -4));
		frame->SetParent(game);

		auto snapshot = CaptureSnapshot(game);
		Check(snapshot.Cursor.Scope == game->GetObjectId(), "snapshot cursor identifies its DataModel scope");
		CheckThrows<std::runtime_error>(
			[&] { (void)CaptureSnapshot(first); },
			"snapshot capture requires the DataModel scope root"
		);
		const auto serialized = SerializeSnapshot(snapshot);
		const auto repeated = SerializeSnapshot(CaptureSnapshot(game));
		Check(serialized == repeated, "the same DataModel produces a deterministic snapshot");
		Check(serialized.find("ObjectReference") != std::string::npos, "snapshot uses an explicit reference wire type");
		Check(serialized.find("\"Slot\"") != std::string::npos, "snapshot uses explicit serialized ObjectIds");

		auto parsed = DeserializeSnapshot(serialized);
		Check(parsed.Succeeded(), "serialized snapshot parses successfully");
		Check(SerializeSnapshot(*parsed.Value) == serialized, "snapshot wire document round-trips deterministically");
		auto loaded = LoadSnapshot(*parsed.Value);
		Check(loaded.Succeeded(), "parsed snapshot materializes successfully");
		Check(loaded.Root && loaded.Root->GetName() == "SnapshotGame", "snapshot restores its root");
		auto loadedWeld = std::dynamic_pointer_cast<WeldConstraint>(loaded.Root->FindFirstChild("Link", false));
		auto loadedFirst = std::dynamic_pointer_cast<Part>(loaded.Root->FindFirstChild("First", false));
		auto loadedSecond = std::dynamic_pointer_cast<Part>(loaded.Root->FindFirstChild("Second", false));
		auto loadedFrame = std::dynamic_pointer_cast<Frame>(loaded.Root->FindFirstChild("Panel", false));
		Check(loadedWeld && loadedFirst && loadedSecond && loadedFrame, "snapshot restores hierarchy and classes");
		Check(
			loadedWeld->GetPart0() == loadedFirst && loadedWeld->GetPart1() == loadedSecond,
			"object references survive snapshot serialization and materialization"
		);
		Check(loadedFirst->GetTransparency() == 0.25f, "closed wire values restore serializable properties");
		Check(loadedFrame->GetAutomaticSize() == Enums::AutomaticSize::XY, "wire enums restore by type and item");
		Check(
			loadedFrame->GetPosition().X.Scale == 0.5f && loadedFrame->GetPosition().X.Offset == 8 &&
				loadedFrame->GetPosition().Y.Scale == 1.0f && loadedFrame->GetPosition().Y.Offset == -4,
			"compound wire values restore without native type erasure"
		);

		journal.Clear();
		auto transition = CaptureSnapshot(game);
		first->SetTransparency(0.5f);
		auto incremental = journal.Read(transition.Cursor);
		Check(incremental.Status == ChangeReadStatus::Available, "snapshot cursor transitions to journal consumption");
		Check(incremental.Records.size() == 1, "post-snapshot mutation appears exactly once after the cursor");

		const auto originalCapacity = journal.GetCapacity();
		journal.SetCapacity(1);
		first->SetTransparency(0.6f);
		first->SetTransparency(0.7f);
		auto evicted = journal.Read(transition.Cursor);
		Check(evicted.Status == ChangeReadStatus::ResnapshotRequired, "stale snapshot cursor requires resnapshot");
		journal.SetCapacity(originalCapacity);

		auto dangling = snapshot;
		auto danglingWeld = std::find_if(
			dangling.Objects.begin(), dangling.Objects.end(), [](const SnapshotObject &object) { return object.Name == "Link"; }
		);
		auto &reference = std::get<WireObjectReference>(danglingWeld->Properties.at("Part0"));
		reference.Object = {999999, 1};
		auto rejected = LoadSnapshot(dangling);
		Check(!rejected.Succeeded(), "dangling serialized references cannot resolve");
		auto wrongScope = snapshot;
		wrongScope.Cursor.Scope = second->GetObjectId();
		Check(!LoadSnapshot(wrongScope).Succeeded(), "snapshot root must match its declared replication scope");
		Check(!loaded.Resolve({999999, 1}), "unknown or stale snapshot IDs resolve to null");
		const auto loadedFirstId = snapshot.Objects[1].Id;
		loadedFirst->Destroy();
		Check(!loaded.Resolve(loadedFirstId), "destroyed snapshot objects no longer resolve");
		journal.Clear();
	}

	void TestWireJournalAndLoopbackReplication() {
		using namespace gargantuan;
		auto &journal = ChangeJournal::Get();
		const auto originalCapacity = journal.GetCapacity();
		journal.Clear();
		journal.SetCapacity(64);

		auto source = std::make_shared<DataModel>();
		source->SetName("SourceGame");
		auto first = std::make_shared<Part>();
		first->SetName("First");
		first->SetTransparency(0.1f);
		first->SetParent(source);
		auto weld = std::make_shared<WeldConstraint>();
		weld->SetName("Link");
		weld->SetPart0(first);
		weld->SetParent(source);

		auto started = InProcessReplicationSession::Start(source);
		Check(started.Succeeded(), "loopback session loads a serialized snapshot baseline");
		auto session = started.Session;
		Check(session && session->GetReceiverRoot(), "loopback session owns a receiver root");
		Check(session->GetReceiverRoot() != source, "receiver state is distinct from authoritative source state");
		Check(
			session->ApplyAvailable().Status == ReplicationApplyStatus::NoChanges,
			"snapshot plus zero deltas is already synchronized"
		);
		first->SetArchivable(true);
		Check(
			session->ApplyAvailable().Status == ReplicationApplyStatus::NoChanges,
			"properties without replication metadata do not enter the scoped wire stream"
		);
		auto otherScope = std::make_shared<DataModel>();
		otherScope->SetName("OtherGame");
		auto otherPart = std::make_shared<Part>();
		otherPart->SetName("OtherPart");
		otherPart->SetParent(otherScope);
		Check(
			session->ApplyAvailable().Status == ReplicationApplyStatus::NoChanges,
			"mutations in another DataModel do not enter this replication session"
		);

		auto second = std::make_shared<Part>();
		second->SetName("Second");
		second->SetTransparency(0.4f);
		second->SetParent(source);
		weld->SetPart1(second);
		first->SetTransparency(0.75f);

		auto applied = session->ApplyAvailable();
		Check(applied.Succeeded() && applied.AppliedRecords > 0, "ordered wire journal deltas apply successfully");
		auto receiverFirst = std::dynamic_pointer_cast<Part>(
			session->GetReceiverRoot()->FindFirstChild("First", false)
		);
		auto receiverSecond = std::dynamic_pointer_cast<Part>(
			session->GetReceiverRoot()->FindFirstChild("Second", false)
		);
		auto receiverWeld = std::dynamic_pointer_cast<WeldConstraint>(
			session->GetReceiverRoot()->FindFirstChild("Link", false)
		);
		Check(receiverFirst && receiverFirst->GetTransparency() == 0.75f, "property delta reproduces source state");
		Check(receiverSecond && receiverSecond->GetTransparency() == 0.4f, "create and pre-parent properties reproduce source state");
		Check(receiverWeld && receiverWeld->GetPart1() == receiverSecond, "create-before-reference ordering resolves correctly");

		const auto cursor = session->GetCursor();
		const auto scope = WireObjectId::FromObjectId(cursor.Scope);
		WireJournalRecord duplicate{
			.Sequence = cursor.NextSequence - 1,
			.Scope = scope,
			.Operation = WireJournalOperation::Destroy,
			.Object = WireObjectId::FromObjectId(first->GetObjectId()),
		};
		Check(
			session->ApplyWireRecords({duplicate}).Status == ReplicationApplyStatus::DuplicateRecord,
			"duplicate records are explicitly rejected"
		);
		auto outOfOrder = duplicate;
		outOfOrder.Sequence = cursor.NextSequence + 1;
		Check(
			session->ApplyWireRecords({outOfOrder}).Status == ReplicationApplyStatus::OutOfOrderRecord,
			"out-of-order records are rejected"
		);
		auto wrongScope = duplicate;
		wrongScope.Sequence = cursor.NextSequence;
		wrongScope.Scope = WireObjectId::FromObjectId(otherScope->GetObjectId());
		Check(
			session->ApplyWireRecords({wrongScope}).Status == ReplicationApplyStatus::ApplyRejected,
			"records from another replication scope are rejected"
		);

		const auto secondWireId = WireObjectId::FromObjectId(second->GetObjectId());
		CheckThrows<std::invalid_argument>([&] { second->SetParent(otherScope); },
			"replicated Instances cannot migrate across DataModels");
		second->Destroy();
		Check(session->ApplyAvailable().Succeeded(), "scoped destruction applies in source order");
		Check(!session->ResolveReceiver(secondWireId), "leaving the scope invalidates receiver reference lookup");
		WireJournalRecord staleReference{
			.Sequence = session->GetCursor().NextSequence,
			.Scope = scope,
			.Operation = WireJournalOperation::PropertyUpdate,
			.Object = WireObjectId::FromObjectId(weld->GetObjectId()),
			.PropertyName = "Part1",
			.Value = WireObjectReference{secondWireId},
		};
		Check(
			session->ApplyWireRecords({staleReference}).Status == ReplicationApplyStatus::ApplyRejected,
			"later references to destroyed objects are rejected"
		);
		weld->SetPart1(std::nullopt);

		auto encodedRecords = std::vector{
			WireJournalRecord{
				.Sequence = 1,
				.Scope = scope,
				.Operation = WireJournalOperation::PropertyUpdate,
				.Object = WireObjectId::FromObjectId(first->GetObjectId()),
				.PropertyName = "Transparency",
				.Value = WireFloat{0.5f},
			}
		};
		const auto serializedRecords = SerializeWireJournalRecords(encodedRecords);
		auto parsedRecords = DeserializeWireJournalRecords(serializedRecords);
		Check(parsedRecords.Succeeded(), "wire journal records round-trip through the shared WireValue codec");
		Check(serializedRecords.find("\"Type\":\"Float\"") != std::string::npos, "journal property values use WireValue encoding");
		Check(serializedRecords.find("\"Scope\"") != std::string::npos, "journal records serialize their replication scope");
		Check(
			!DeserializeWireJournalRecords("{\"Version\":999,\"Records\":[]}").Succeeded(),
			"unknown wire journal envelope versions fail closed"
		);
		Check(
			!DeserializeWireJournalRecords(
				"{\"Version\":2,\"Records\":[{\"Version\":3,\"Sequence\":1,\"Scope\":{\"Slot\":1,\"Generation\":1},\"Operation\":\"Destroy\",\"ObjectId\":{\"Slot\":1,\"Generation\":1}}]}"
			).Succeeded(),
			"unknown wire journal record versions fail closed"
		);

		journal.Clear();
		auto staleStarted = InProcessReplicationSession::Start(source);
		Check(staleStarted.Succeeded(), "stale-cursor probe session starts");
		journal.SetCapacity(1);
		first->SetTransparency(0.2f);
		first->SetTransparency(0.3f);
		Check(
			staleStarted.Session->ApplyAvailable().Status == ReplicationApplyStatus::ResnapshotRequired,
			"evicted replication cursor requires a new snapshot"
		);

		const auto sourceName = first->GetName();
		receiverFirst->SetName("ReceiverOnly");
		Check(first->GetName() == sourceName, "receiver mutation cannot mutate authoritative source state");
		journal.SetCapacity(originalCapacity);
		journal.Clear();
	}

	void TestSharedFrameRing() {
		using namespace gargantuan;
		if (!SharedFrameRing::IsSupported()) return;
		SharedFrameRing ring;
		Check(!ring.GetName().empty(), "shared frame ring has an unguessable session name");
		Check(
			ring.GetMappingBytes() == SharedFrameRingLayout::MappingBytes,
			"shared frame ring allocation is fixed and bounded"
		);
		std::vector<std::uint8_t> pixels(4 * 4 * 3, 0x5a);
		for (std::uint64_t sequence = 1; sequence <= 100; ++sequence) {
			Check(
				ring.Publish(4, 4, pixels, sequence) == sequence,
				"shared frame publication sequence is monotonic"
			);
		}
		Check(ring.GetLatestSequence() == 100, "shared frame ring retains the latest publication sequence");
		CheckThrows<std::invalid_argument>(
			[&] { ring.Publish(4, 4, std::span<const std::uint8_t>(pixels.data(), pixels.size() - 1), 101); },
			"shared frame ring rejects impossible payload sizes"
		);
		ring.Close();
		CheckThrows<std::runtime_error>(
			[&] { ring.Publish(4, 4, pixels, 102); },
			"closed shared frame rings reject publication"
		);
	}

	void TestInstanceAttributes() {
		using namespace gargantuan;
		auto &journal = ChangeJournal::Get();
		journal.Clear();
		auto game = std::make_shared<DataModel>();
		game->SetArchivable(true);
		auto part = std::make_shared<Part>();
		part->SetName("AttributedPart");
		part->SetParent(game);
		const auto id = part->GetObjectId();
		const auto schemaGeneration = GetRuntimeSchemaLifecycle().GetActiveGeneration();
		auto *instanceSchema = InstanceClassRegistry::GetDefinitionByName("Instance");
		Check(instanceSchema && instanceSchema->AllMethods.contains("SetAttribute") &&
			instanceSchema->AllMethods.contains("GetAttribute") && instanceSchema->AllMethods.contains("GetAttributes") &&
			instanceSchema->AllMethods.contains("GetAttributeChangedSignal"),
			"frozen Instance schema describes attribute behavior without dynamic definitions");
		MutationGateway gateway;
		journal.Clear();
		auto attributeCursor = journal.CreateCursor(game->GetObjectId());
		auto AttributeRecordCount = [&] { return journal.Read(attributeCursor).Records.size(); };

		int signalCalls = 0;
		part->GetAttributeSignal("Health")->Connect([&](std::monostate) { ++signalCalls; });
		auto created = gateway.Apply(UpdateAttributeCommand{id, "Health", WireValue(100)});
		Check(created.Succeeded(), "attribute creation succeeds through MutationGateway");
		Check(part->GetAttributeValue("Health") == std::optional<WireValue>(100), "attribute read returns committed value");
		Check(part->GetAttributeValues().size() == 1, "attribute enumeration returns committed state");
		Check(signalCalls == 1 && AttributeRecordCount() == 1, "attribute creation signals and journals exactly once");

		auto updated = gateway.Apply(UpdateAttributeCommand{id, "Health", WireValue(75)});
		Check(updated.Succeeded() && part->GetAttributeValue("Health") == std::optional<WireValue>(75), "attribute update replaces its value");
		Check(signalCalls == 2 && AttributeRecordCount() == 2, "attribute update signals and journals exactly once");
		auto noOp = gateway.Apply(UpdateAttributeCommand{id, "Health", WireValue(75)});
		Check(noOp.Succeeded() && signalCalls == 2 && AttributeRecordCount() == 2, "identical attribute assignment is a true no-op");
		auto removed = gateway.Apply(UpdateAttributeCommand{id, "Health", std::nullopt});
		Check(removed.Succeeded() && !part->GetAttributeValue("Health"), "nil attribute mutation removes the value");
		Check(signalCalls == 3 && AttributeRecordCount() == 3, "attribute removal signals and journals exactly once");
		auto removeNoOp = gateway.Apply(UpdateAttributeCommand{id, "Health", std::nullopt});
		Check(removeNoOp.Succeeded() && signalCalls == 3 && AttributeRecordCount() == 3, "removing a missing attribute is a no-op");

		auto ExpectRejected = [&](std::string name, std::optional<WireValue> value, const char *message) {
			const auto before = part->GetAttributeValues();
			const auto records = AttributeRecordCount();
			auto result = gateway.Apply(UpdateAttributeCommand{id, std::move(name), std::move(value)});
			Check(!result.Succeeded() && part->GetAttributeValues() == before && AttributeRecordCount() == records &&
				signalCalls == 3, message);
		};
		ExpectRejected("", WireValue(true), "empty attribute name is rejected atomically");
		ExpectRejected(std::string(MaximumAttributeNameBytes + 1, 'a'), WireValue(true), "oversized attribute name is rejected");
		ExpectRejected(std::string("\xc3\x28", 2), WireValue(true), "malformed UTF-8 attribute name is rejected");
		ExpectRejected("Reference", WireValue(WireObjectReference{WireObjectId::FromObjectId(id)}), "unsupported reference attribute is rejected");
		ExpectRejected("Infinite", WireValue(std::numeric_limits<double>::infinity()), "non-finite attribute number is rejected");
		ExpectRejected("Large", WireValue(std::string(MaximumAttributeValueBytes + 1, 'x')), "oversized attribute value is rejected");

		auto signalBounded = std::make_shared<Folder>();
		for (std::size_t index = 0; index < MaximumAttributeSignalsPerInstance; ++index)
			(void)signalBounded->GetAttributeSignal("Signal" + std::to_string(index));
		CheckThrows<std::invalid_argument>(
			[&] { (void)signalBounded->GetAttributeSignal("SignalOverflow"); },
			"per-name attribute signal creation is bounded"
		);
		Check(signalBounded->GetAttributeSignal("Signal0") != nullptr,
			"existing attribute signals remain accessible at the creation limit");

		auto counted = std::make_shared<Folder>();
		const auto countedId = counted->GetObjectId();
		for (std::size_t index = 0; index < MaximumAttributesPerInstance; ++index)
			Check(gateway.Apply(UpdateAttributeCommand{countedId, "A" + std::to_string(index), WireValue(true)}).Succeeded(),
				"attributes up to the count limit are accepted");
		Check(!gateway.Apply(UpdateAttributeCommand{countedId, "Overflow", WireValue(true)}).Succeeded(),
			"attribute count limit is enforced");
		Check(counted->GetAttributeValues().size() == MaximumAttributesPerInstance, "count rejection preserves prior attributes");

		auto aggregate = std::make_shared<Folder>();
		const auto aggregateId = aggregate->GetObjectId();
		bool aggregateRejected = false;
		for (std::size_t index = 0; index < MaximumAttributesPerInstance; ++index) {
			auto result = gateway.Apply(UpdateAttributeCommand{
				aggregateId, "B" + std::to_string(index), WireValue(std::string(1024, 'b'))
			});
			if (!result.Succeeded()) { aggregateRejected = true; break; }
		}
		Check(aggregateRejected, "aggregate attribute byte limit is enforced");
		Check(ValidateAttributeCollection(aggregate->GetAttributeValues()) <= MaximumAttributeBytesPerInstance,
			"aggregate rejection preserves a valid collection");

		ScriptSecurityContext readOnly{ScriptExecutionDomain::Studio, {ScriptCapability::ReadDataModel}};
		ScriptSecurityContext writeOnly{ScriptExecutionDomain::Studio, {ScriptCapability::MutateDataModel}};
		Check(
			gateway.Apply(UpdateAttributeCommand{id, "Denied", WireValue(true)}, readOnly).Status == MutationStatus::Unauthorized,
			"attribute write requires MutateDataModel"
		);
		CheckThrows<std::runtime_error>([&] { (void)part->GetAttributeValues(writeOnly); }, "attribute read requires ReadDataModel");
		Check(GetRuntimeSchemaLifecycle().GetActiveGeneration() == schemaGeneration, "attribute mutation does not change frozen schema generation");

		Check(gateway.Apply(UpdateAttributeCommand{id, "Persisted", WireValue(std::string("value"))}).Succeeded(),
			"persistence test attribute is accepted");
		const WireVector2 Offset{10.0f, 20.0f};
		Check(gateway.Apply(UpdateAttributeCommand{id, "Offset", WireValue(Offset)}).Succeeded() &&
			part->GetAttributeValue("Offset") == std::optional<WireValue>(Offset),
			"Vector2 attribute mutation retains its closed WireValue representation");
		const auto EncodedOffset = EncodeWireValueJson(WireValue(Offset));
		const auto DecodedOffset = EncodedOffset ? DecodeWireValueJson(*EncodedOffset) : SerializationResult<WireValue>(
			SerializationFailure(SerializationErrorCode::InternalFailure, "encode failed")
		);
		Check(DecodedOffset && *DecodedOffset == WireValue(Offset),
			"Vector2 WireValue encoding round-trips without a format change");
		const auto NativeOffset = DecodeNativeWireValue(WireValue(Offset));
		const auto *DecodedNativeOffset = NativeOffset ? std::any_cast<Vector2>(&*NativeOffset) : nullptr;
		Check(DecodedNativeOffset && DecodedNativeOffset->GetX() == 10.0f && DecodedNativeOffset->GetY() == 20.0f &&
			EncodeNativeWireValue(std::any(*DecodedNativeOffset)) == std::optional<WireValue>(Offset),
			"Vector2 tagged userdata materializes through the existing WireValue codec");
		std::shared_ptr<Instance> persistenceRoot = game;
		auto serialized = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, persistenceRoot);
		Check(serialized == InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, persistenceRoot),
			"attribute persistence output is deterministic");
		std::istringstream serializedInput(serialized);
		auto deserialized = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, serializedInput);
		Check(deserialized.Ok, "attribute project persistence round-trips");
		auto deserializedPart = deserialized.Instance ? deserialized.Instance->FindFirstChild("AttributedPart", false) : nullptr;
		Check(deserializedPart && deserializedPart->GetAttributeValue("Persisted") == std::optional<WireValue>(std::string("value")),
			"deserialized Instance restores attributes");
		Check(deserializedPart && deserializedPart->GetAttributeValue("Offset") == std::optional<WireValue>(Offset),
			"Vector2 attributes persist without changing their wire meaning");
		auto versionOne = nlohmann::ordered_json::parse(serialized);
		versionOne["Version"] = 1;
		std::function<void(nlohmann::ordered_json &)> RemoveTags = [&](nlohmann::ordered_json &node) {
			node.erase("Tags");
			for (auto &child : node["Children"]) RemoveTags(child);
		};
		RemoveTags(versionOne);
		std::istringstream versionOneInput(versionOne.dump());
		auto loadedVersionOne = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, versionOneInput);
		auto versionOnePart = loadedVersionOne.Instance
			? loadedVersionOne.Instance->FindFirstChild("AttributedPart", false)
			: nullptr;
		Check(loadedVersionOne.Ok && versionOnePart && versionOnePart->GetAttributeValue("Persisted") ==
			std::optional<WireValue>(std::string("value")), "project version 1 retains attributes and defaults tags empty");
		auto versionZero = versionOne;
		versionZero["Version"] = 0;
		std::function<void(nlohmann::ordered_json &)> RemoveAttributes = [&](nlohmann::ordered_json &node) {
			node.erase("Attributes");
			for (auto &child : node["Children"]) RemoveAttributes(child);
		};
		RemoveAttributes(versionZero);
		std::istringstream versionZeroInput(versionZero.dump());
		auto loadedVersionZero = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, versionZeroInput);
		auto versionZeroPart = loadedVersionZero.Instance
			? loadedVersionZero.Instance->FindFirstChild("AttributedPart", false)
			: nullptr;
		Check(loadedVersionZero.Ok && versionZeroPart && versionZeroPart->GetAttributeValues().empty(),
			"project version 0 deterministically defaults attributes and tags empty");
		auto malformedDocument = nlohmann::ordered_json::parse(serialized);
		for (auto &child : malformedDocument["Children"]) {
			if (child["Name"] == "AttributedPart") child["Attributes"]["Bad"] = {{"Type", "Double"}, {"Value", "not-number"}};
		}
		std::istringstream malformedInput(malformedDocument.dump());
		Check(!InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, malformedInput).Ok,
			"malformed persisted attribute data is rejected");

		auto snapshot = CaptureSnapshot(game);
		auto snapshotPart = std::find_if(snapshot.Objects.begin(), snapshot.Objects.end(), [](const SnapshotObject &object) {
			return object.Name == "AttributedPart";
		});
		Check(snapshotPart != snapshot.Objects.end() && snapshotPart->Attributes.at("Persisted") == WireValue(std::string("value")),
			"snapshot contains initial attribute state");
		Check(snapshotPart != snapshot.Objects.end() && snapshotPart->Attributes.at("Offset") == WireValue(Offset),
			"snapshot contains Vector2 attribute state");
		auto parsedSnapshot = DeserializeSnapshot(SerializeSnapshot(snapshot));
		Check(parsedSnapshot.Succeeded() && LoadSnapshot(*parsedSnapshot.Value).Succeeded(), "attribute snapshot parses and loads");

		auto sessionStart = InProcessReplicationSession::Start(game);
		Check(sessionStart.Succeeded(), "attribute replication session starts from snapshot state");
		auto session = sessionStart.Session;
		auto receiverPart = session ? session->GetReceiverRoot()->FindFirstChild("AttributedPart", false) : nullptr;
		Check(receiverPart && receiverPart->GetAttributeValue("Persisted") == std::optional<WireValue>(std::string("value")),
			"initial attribute state replicates");
		Check(receiverPart && receiverPart->GetAttributeValue("Offset") == std::optional<WireValue>(Offset),
			"initial Vector2 attribute state replicates");
		Check(gateway.Apply(UpdateAttributeCommand{id, "Persisted", WireValue(std::string("updated"))}).Succeeded() &&
			session->ApplyAvailable().Succeeded(), "attribute update replicates through ordered journal");
		Check(receiverPart->GetAttributeValue("Persisted") == std::optional<WireValue>(std::string("updated")),
			"receiver observes replicated attribute update");
		const WireVector2 UpdatedOffset{-5.0f, 4.0f};
		Check(gateway.Apply(UpdateAttributeCommand{id, "Offset", WireValue(UpdatedOffset)}).Succeeded() &&
			session->ApplyAvailable().Succeeded() &&
			receiverPart->GetAttributeValue("Offset") == std::optional<WireValue>(UpdatedOffset),
			"Vector2 attribute journal updates replicate without coercion");
		Check(gateway.Apply(UpdateAttributeCommand{id, "Persisted", std::nullopt}).Succeeded() &&
			session->ApplyAvailable().Succeeded() && !receiverPart->GetAttributeValue("Persisted"),
			"attribute removal replicates");
		const auto duplicateAttributeCursor = session->GetCursor();
		WireJournalRecord duplicateAttribute{
			.Sequence = duplicateAttributeCursor.NextSequence,
			.Scope = WireObjectId::FromObjectId(duplicateAttributeCursor.Scope),
			.Operation = WireJournalOperation::AttributeUpdate,
			.Object = WireObjectId::FromObjectId(id),
			.AttributeName = "Persisted",
			.Value = WireValue(std::monostate{}),
		};
		auto duplicateAttributeResult = session->ApplyWireRecords({duplicateAttribute});
		Check(duplicateAttributeResult.Status == ReplicationApplyStatus::ApplyRejected &&
			session->GetCursor().NextSequence == duplicateAttributeCursor.NextSequence,
			"semantic no-op attribute replication is rejected without advancing the cursor");

		part->Destroy();
		journal.Clear();
		Check(gateway.Apply(UpdateAttributeCommand{id, "Dead", WireValue(true)}).Status == MutationStatus::StaleObject,
			"stale attribute target is rejected");
		Check(journal.ReadSince(0).empty(), "stale attribute target produces no journal record");
	}

	void TestAttributeLuauTypePreservation() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto Target = std::make_shared<Folder>();
		Target->SetName("TypedAttributeTarget");
		Target->SetParent(Game);
		auto ScriptValue = std::make_shared<Script>();
		ScriptValue->SetSource(R"(
			local Target = script.Parent:FindFirstChild("TypedAttributeTarget")
			local Seen = {}
			Target:GetAttributeChangedSignal("Typed"):Connect(function()
				table.insert(Seen, type(Target:GetAttribute("Typed")))
			end)
			Target:SetAttribute("Typed", false)
			Target:SetAttribute("Typed", 0)
			Target:SetAttribute("Typed", "0")
			assert(type(Target:GetAttribute("Typed")) == "string")
			assert(type(Target:GetAttributes().Typed) == "string")
			assert(#Seen == 3 and Seen[1] == "boolean" and Seen[2] == "number" and Seen[3] == "string")
		)");
		ScriptValue->SetParent(Game);
		ScriptEngine Engine(Game);
		Engine.RunBootstrapScript(ScriptValue);
		Check(ScriptValue->Status == ScriptStatus::Finished &&
			Target->GetAttributeValue("Typed") == std::optional<WireValue>(std::string("0")),
			"Luau preserves numeric-looking attribute strings and all typed notifications");
	}

	void TestInstanceTags() {
		using namespace gargantuan;
		auto &journal = ChangeJournal::Get();
		journal.Clear();
		auto game = std::make_shared<DataModel>();
		game->SetArchivable(true);
		auto first = std::make_shared<Folder>();
		auto second = std::make_shared<Folder>();
		auto third = std::make_shared<Folder>();
		first->SetName("FirstTagged");
		second->SetName("SecondTagged");
		third->SetName("ThirdTagged");
		first->SetParent(game);
		second->SetParent(game);
		third->SetParent(game);
		const auto scope = game->GetObjectId();
		const auto firstId = first->GetObjectId();
		const auto secondId = second->GetObjectId();
		const auto thirdId = third->GetObjectId();
		const auto schemaGeneration = GetRuntimeSchemaLifecycle().GetActiveGeneration();
		auto *tagsSchema = InstanceClassRegistry::GetDefinitionByName("Tags");
		Check(tagsSchema && tagsSchema->AllMethods.contains("GetTagged") && tagsSchema->AllMethods.contains("GetTaggedAll"),
			"frozen schema describes the bounded Tags service API");
		Check(game->GetService("Tags")->GetClassName() == "Tags", "DataModel constructs the scoped Tags service from frozen schema");

		MutationGateway gateway;
		journal.Clear();
		auto cursor = journal.CreateCursor(scope);
		auto RecordCount = [&] { return journal.Read(cursor).Records.size(); };
		Check(gateway.Apply(AddTagCommand{firstId, "Enemy"}).Succeeded(), "tag add succeeds through MutationGateway");
		Check(gateway.Apply(AddTagCommand{secondId, "Enemy"}).Succeeded() &&
			gateway.Apply(AddTagCommand{secondId, "Alive"}).Succeeded() &&
			gateway.Apply(AddTagCommand{thirdId, "Alive"}).Succeeded(), "multiple bounded memberships are accepted");
		Check(game->Tags.Has(scope, firstId, "Enemy", ScriptSecurityContext::CoreTrusted()), "tag membership lookup succeeds");
		Check(game->Tags.GetTags(scope, secondId, ScriptSecurityContext::CoreTrusted()) == std::vector<std::string>({"Alive", "Enemy"}),
			"object-side tags enumerate in deterministic name order");
		auto expectedEnemies = std::vector<ObjectId>({firstId, secondId});
		std::sort(expectedEnemies.begin(), expectedEnemies.end());
		Check(game->Tags.GetTagged(scope, "Enemy", ScriptSecurityContext::CoreTrusted()) == expectedEnemies,
			"reverse query returns deterministic ObjectId order");
		Check(game->Tags.GetTaggedAll(scope, {"Enemy", "Alive"}, ScriptSecurityContext::CoreTrusted()) == std::vector<ObjectId>({secondId}),
			"multi-tag query intersects indexed candidate sets");
		Check(game->Tags.GetTagged(scope, "Unknown", ScriptSecurityContext::CoreTrusted()).empty(), "unknown tag query is empty");
		auto otherGame = std::make_shared<DataModel>();
		auto foreign = std::make_shared<Folder>();
		foreign->SetParent(otherGame);
		Check(gateway.Apply(AddTagCommand{foreign->GetObjectId(), "Enemy"}).Succeeded() &&
			otherGame->Tags.GetTagged(otherGame->GetObjectId(), "Enemy", ScriptSecurityContext::CoreTrusted()) ==
				std::vector<ObjectId>({foreign->GetObjectId()}) &&
			game->Tags.GetTagged(scope, "Enemy", ScriptSecurityContext::CoreTrusted()) == expectedEnemies,
			"tag indexes remain isolated between DataModels");
		Check(
			gateway.Apply(AddTagCommand{foreign->GetObjectId(), "CrossScope", scope}).Status == MutationStatus::Rejected &&
			!otherGame->Tags.Has(otherGame->GetObjectId(), foreign->GetObjectId(), "CrossScope", ScriptSecurityContext::CoreTrusted()),
			"scope-bound tag commands cannot mutate another DataModel"
		);
		const auto recordsBeforeNoOps = RecordCount();
		Check(gateway.Apply(AddTagCommand{firstId, "Enemy"}).Succeeded() &&
			gateway.Apply(RemoveTagCommand{firstId, "Absent"}).Succeeded() && RecordCount() == recordsBeforeNoOps,
			"duplicate add and absent remove are journal-free no-ops");

		auto ExpectRejected = [&](MutationCommand command, const char *message) {
			const auto before = game->Tags.GetTags(scope, firstId, ScriptSecurityContext::CoreTrusted());
			const auto records = RecordCount();
			Check(!gateway.Apply(std::move(command)).Succeeded() &&
				game->Tags.GetTags(scope, firstId, ScriptSecurityContext::CoreTrusted()) == before && RecordCount() == records, message);
		};
		ExpectRejected(AddTagCommand{firstId, ""}, "empty tag is rejected atomically");
		ExpectRejected(AddTagCommand{firstId, std::string(MaximumTagNameBytes + 1, 'x')}, "oversized tag is rejected atomically");
		ExpectRejected(AddTagCommand{firstId, std::string("\xc3\x28", 2)}, "malformed UTF-8 tag is rejected atomically");

		auto counted = std::make_shared<Folder>();
		counted->SetParent(game);
		const auto countedId = counted->GetObjectId();
		for (std::size_t index = 0; index < MaximumTagsPerInstance; ++index)
			Check(gateway.Apply(AddTagCommand{countedId, "Tag" + std::to_string(index)}).Succeeded(), "tags up to the per-object limit are accepted");
		Check(!gateway.Apply(AddTagCommand{countedId, "Overflow"}).Succeeded() &&
			game->Tags.GetTags(scope, countedId, ScriptSecurityContext::CoreTrusted()).size() == MaximumTagsPerInstance,
			"per-object tag limit rejection preserves prior membership");
		CheckThrows<std::invalid_argument>([&] {
			(void)game->Tags.GetTaggedAll(
				scope,
				std::vector<std::string>(MaximumTagsPerQuery + 1, "Enemy"),
				ScriptSecurityContext::CoreTrusted()
			);
		}, "multi-tag query input is bounded before allocation/intersection work");

		auto distinctGame = std::make_shared<DataModel>();
		MutationGateway distinctGateway;
		std::vector<std::shared_ptr<Folder>> distinctObjects;
		for (std::size_t objectIndex = 0; objectIndex < MaximumDistinctTagsPerDataModel / MaximumTagsPerInstance; ++objectIndex) {
			auto object = std::make_shared<Folder>();
			object->SetParent(distinctGame);
			for (std::size_t tagIndex = 0; tagIndex < MaximumTagsPerInstance; ++tagIndex) {
				const auto ordinal = objectIndex * MaximumTagsPerInstance + tagIndex;
				Check(distinctGateway.Apply(AddTagCommand{object->GetObjectId(), "Distinct" + std::to_string(ordinal)}).Succeeded(),
					"distinct tags up to the DataModel limit are accepted");
			}
			distinctObjects.push_back(std::move(object));
		}
		auto distinctOverflow = std::make_shared<Folder>();
		distinctOverflow->SetParent(distinctGame);
		Check(!distinctGateway.Apply(AddTagCommand{distinctOverflow->GetObjectId(), "DistinctOverflow"}).Succeeded(),
			"distinct tag limit is enforced at the authoritative index");
		auto DetachedTaggedOverflow = std::make_shared<Folder>();
		DetachedTaggedOverflow->SetDetachedTagsForAdoption({"DetachedDistinctOverflow"});
		const auto OwnedBeforeRejectedAdoption = distinctGame->GetOwnedInstanceCount();
		CheckThrows<std::length_error>([&] { DetachedTaggedOverflow->SetParent(distinctGame); },
			"detached tag adoption preflights the target DataModel distinct-tag limit");
		Check(!DetachedTaggedOverflow->GetDataModel() && !DetachedTaggedOverflow->GetParent() &&
			distinctGame->GetOwnedInstanceCount() == OwnedBeforeRejectedAdoption,
			"rejected detached tag adoption leaves ownership, hierarchy, and object count unchanged");

		ScriptSecurityContext readOnly{ScriptExecutionDomain::Studio, {ScriptCapability::ReadDataModel}};
		ScriptSecurityContext writeOnly{ScriptExecutionDomain::Studio, {ScriptCapability::MutateDataModel}};
		Check(gateway.Apply(AddTagCommand{thirdId, "Denied"}, readOnly).Status == MutationStatus::Unauthorized,
			"tag mutation requires MutateDataModel");
		CheckThrows<std::runtime_error>([&] { (void)game->Tags.GetTagged(scope, "Alive", writeOnly); },
			"tag query requires ReadDataModel");
		Check(GetRuntimeSchemaLifecycle().GetActiveGeneration() == schemaGeneration,
			"tag changes do not alter frozen schema generation");

		std::shared_ptr<Instance> persistenceRoot = game;
		auto serialized = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, persistenceRoot);
		Check(serialized == InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, persistenceRoot),
			"tag persistence is deterministic");
		std::istringstream persistedInput(serialized);
		auto deserialized = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, persistedInput);
		Check(deserialized.Ok, "tag project persistence round-trips");
		auto loadedGame = std::dynamic_pointer_cast<DataModel>(deserialized.Instance);
		auto loadedFirst = loadedGame ? loadedGame->FindFirstChild("FirstTagged", false) : nullptr;
		Check(loadedGame && loadedFirst && loadedGame->Tags.Has(loadedGame->GetObjectId(), loadedFirst->GetObjectId(), "Enemy", ScriptSecurityContext::CoreTrusted()),
			"deserialization rebuilds the reverse tag index");
		auto malformed = nlohmann::ordered_json::parse(serialized);
		for (auto &child : malformed["Children"]) if (child["Name"] == "FirstTagged") child["Tags"] = {"Enemy", "Enemy"};
		std::istringstream malformedInput(malformed.dump());
		Check(!InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, malformedInput).Ok,
			"duplicate persisted tag membership is rejected");

		auto snapshot = CaptureSnapshot(game);
		auto snapshotFirst = std::find_if(snapshot.Objects.begin(), snapshot.Objects.end(), [](const SnapshotObject &object) { return object.Name == "FirstTagged"; });
		Check(snapshotFirst != snapshot.Objects.end() && snapshotFirst->Tags == std::vector<std::string>({"Enemy"}),
			"snapshot captures canonical tag membership");
		auto parsed = DeserializeSnapshot(SerializeSnapshot(snapshot));
		Check(parsed.Succeeded() && LoadSnapshot(*parsed.Value).Succeeded(), "tag snapshot parses and rebuilds indexes");

		auto sessionStart = InProcessReplicationSession::Start(game);
		Check(sessionStart.Succeeded(), "tag replication starts from snapshot membership");
		auto receiverGame = sessionStart.Session ? std::dynamic_pointer_cast<DataModel>(sessionStart.Session->GetReceiverRoot()) : nullptr;
		auto receiverFirst = receiverGame ? receiverGame->FindFirstChild("FirstTagged", false) : nullptr;
		Check(receiverGame && receiverFirst && receiverGame->Tags.Has(receiverGame->GetObjectId(), receiverFirst->GetObjectId(), "Enemy", ScriptSecurityContext::CoreTrusted()),
			"initial tag membership replicates");
		Check(gateway.Apply(AddTagCommand{firstId, "Boss"}).Succeeded() && sessionStart.Session->ApplyAvailable().Succeeded(),
			"tag add replicates through the ordered journal");
		Check(receiverGame->Tags.Has(receiverGame->GetObjectId(), receiverFirst->GetObjectId(), "Boss", ScriptSecurityContext::CoreTrusted()),
			"receiver reverse index observes replicated add");
		Check(gateway.Apply(RemoveTagCommand{firstId, "Boss"}).Succeeded() && sessionStart.Session->ApplyAvailable().Succeeded() &&
			!receiverGame->Tags.Has(receiverGame->GetObjectId(), receiverFirst->GetObjectId(), "Boss", ScriptSecurityContext::CoreTrusted()),
			"tag removal replicates");

		auto ancestor = std::make_shared<Folder>();
		auto descendant = std::make_shared<Folder>();
		ancestor->SetParent(game);
		descendant->SetParent(ancestor);
		const auto descendantId = descendant->GetObjectId();
		Check(gateway.Apply(AddTagCommand{descendantId, "Temporary"}).Succeeded(), "descendant tag fixture is indexed");
		ancestor->Destroy();
		Check(game->Tags.GetTagged(scope, "Temporary", ScriptSecurityContext::CoreTrusted()).empty(),
			"ancestor destruction removes descendant reverse entries");

		auto movingAncestor = std::make_shared<Folder>();
		auto movingDescendant = std::make_shared<Folder>();
		movingAncestor->SetParent(game);
		movingDescendant->SetParent(movingAncestor);
		const auto movingDescendantId = movingDescendant->GetObjectId();
		Check(gateway.Apply(AddTagCommand{movingDescendantId, "OldWorld"}).Succeeded(),
			"cross-scope subtree fixture is tagged");
		CheckThrows<std::invalid_argument>([&] { movingAncestor->SetParent(otherGame); },
			"an adopted tagged subtree cannot migrate between DataModels");
		Check(game->Tags.Has(scope, movingDescendantId, "OldWorld", ScriptSecurityContext::CoreTrusted()),
			"rejected cross-DataModel parenting preserves the authoritative tag membership");

		first->Destroy();
		auto replacement = std::make_shared<Folder>();
		replacement->SetParent(game);
		const auto replacementId = replacement->GetObjectId();
		Check(replacementId.Slot == firstId.Slot && replacementId.Generation != firstId.Generation &&
			!game->Tags.Has(scope, replacementId, "Enemy", ScriptSecurityContext::CoreTrusted()),
			"generation-reused slots do not inherit old tags");
		Check(sessionStart.Session->ApplyAvailable().Succeeded(), "tagged destroy and subsequent generation-safe create replicate");
		Check(game->Tags.GetTagged(scope, "Enemy", ScriptSecurityContext::CoreTrusted()) == std::vector<ObjectId>({secondId}),
			"destroy removes authoritative reverse membership");
		Check(receiverGame->Tags.GetTagged(receiverGame->GetObjectId(), "Enemy", ScriptSecurityContext::CoreTrusted()).size() == 1,
			"receiver query cannot return destroyed membership");

		auto duplicateSessionStart = InProcessReplicationSession::Start(game);
		Check(duplicateSessionStart.Succeeded(), "duplicate tag replication fixture starts");
		const auto duplicateCursor = duplicateSessionStart.Session->GetCursor();
		WireJournalRecord duplicateTag{
			.Sequence = duplicateCursor.NextSequence,
			.Scope = WireObjectId::FromObjectId(duplicateCursor.Scope),
			.Operation = WireJournalOperation::TagAdded,
			.Object = WireObjectId::FromObjectId(secondId),
			.TagName = "Enemy",
		};
		auto duplicateResult = duplicateSessionStart.Session->ApplyWireRecords({duplicateTag});
		Check(duplicateResult.Status == ReplicationApplyStatus::ApplyRejected &&
			duplicateSessionStart.Session->GetCursor().NextSequence == duplicateCursor.NextSequence,
			"semantically duplicate tag replication is rejected without advancing the cursor");
	}

	void TestClassExtensionRuntime() {
		using namespace gargantuan;
		const auto temporaryRoot = std::filesystem::temp_directory_path() /
			("gargantuan-extension-runtime-" + std::to_string(
				std::chrono::steady_clock::now().time_since_epoch().count()
			));
		struct TemporaryExtensionCleanup {
			std::filesystem::path Root;
			~TemporaryExtensionCleanup() { std::filesystem::remove_all(Root); }
		} cleanup{temporaryRoot};
		std::filesystem::create_directories(temporaryRoot / ".gargantuan");
		std::ofstream preRun(temporaryRoot / ".gargantuan" / "prerun.luau", std::ios::binary);
		preRun << R"(
			Schema:RegisterExtension({
				Namespace = "Game.Combat",
				Name = "CombatProperties",
				Version = 1,
				Target = "Engine.BasePart",
				Properties = {
					Team = { Type = "String", Default = "" },
					Damage = { Type = "Integer", Default = 0 },
				},
			})
			Schema:RegisterExtension({
				Namespace = "Game.Data",
				Name = "FolderProperties",
				Version = 1,
				Target = "Engine.Folder",
				Properties = { Label = { Type = "String", Default = "" } },
			})
			Schema:RegisterClass({
				Namespace = "Game",
				Name = "CombatFolder",
				Version = 1,
				Base = "Game.DamageableFolder",
				Properties = { Faction = { Type = "String", Default = "Neutral" } },
			})
			Schema:RegisterClass({
				Namespace = "Game",
				Name = "DamageableFolder",
				Version = 1,
				Base = "Engine.Folder",
				Properties = {
					Enabled = { Type = "Boolean", Default = true },
					Health = { Type = "Integer", Default = 100 },
					Rating = { Type = "Number", Default = 1.5 },
					Title = { Type = "String", Default = "Unit" },
				},
			})
		)";
		for (std::size_t ExtensionIndex = 0; ExtensionIndex < 3; ++ExtensionIndex) {
			preRun << "Schema:RegisterExtension({ Namespace='Game.Bounds', Name='Dense" << ExtensionIndex <<
				"', Version=1, Target='Engine.BasePart', Properties={";
			const auto PropertyCount = ExtensionIndex < 2 ? MaximumExtensionProperties : 1;
			for (std::size_t PropertyIndex = 0; PropertyIndex < PropertyCount; ++PropertyIndex)
				preRun << "Value" << PropertyIndex << "={ Type='Integer', Default=0 },";
			preRun << "} })\n";
		}
		preRun.close();
		BootstrapProjectRuntimeSchema(temporaryRoot);
		const auto extensionId = SchemaId::FromExtensionName("Game.Combat", "CombatProperties");
		auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(extensionId);
		Check(extension && extension->TargetClassId == SchemaId::FromNativeName("Engine", "BasePart"),
			"project PreRun publishes one canonical extension targeting stable class identity");

		auto game = std::make_shared<DataModel>();
		game->SetArchivable(true);
		auto part = std::make_shared<Part>();
		part->SetName("ExtendedPart");
		part->SetParent(game);
		auto unrelated = std::make_shared<Folder>();
		unrelated->SetParent(game);
		auto BoundedPart = std::make_shared<Part>();
		for (std::size_t ExtensionIndex = 0; ExtensionIndex < 2; ++ExtensionIndex) {
			const auto BoundedExtensionId = SchemaId::FromExtensionName(
				"Game.Bounds", "Dense" + std::to_string(ExtensionIndex)
			);
			for (std::size_t PropertyIndex = 0; PropertyIndex < MaximumExtensionProperties; ++PropertyIndex)
				Check(BoundedPart->ApplyExtensionPropertyMutation(
					BoundedExtensionId,
					1,
					"Value" + std::to_string(PropertyIndex),
					1,
					ScriptSecurityContext::CoreTrusted()
				) == MutationStatus::Success, "extension runtime accepts its exact per-Instance override count limit");
		}
		Check(BoundedPart->GetExtensionPropertyOverrides().size() == 2,
			"exactly bounded extension overrides remain grouped by canonical extension identity");
		MutationGateway BoundedGateway;
		Check(BoundedGateway.Apply(UpdateExtensionPropertyCommand{
			BoundedPart->GetObjectId(), SchemaId::FromExtensionName("Game.Bounds", "Dense2"), 1, "Value0", 1
		}, ScriptSecurityContext::CoreTrusted()).Status == MutationStatus::ValidationFailed,
			"extension runtime rejects one override beyond its per-Instance count limit");
		BoundedPart->Destroy();
		Check(std::get<int>(part->GetExtensionPropertyValue(extensionId, "Damage")) == 0,
			"missing extension override reads the immutable schema default");
		CheckThrows<std::invalid_argument>([&] {
			static_cast<void>(unrelated->GetExtensionPropertyValue(extensionId, "Damage"));
		}, "unrelated class cannot read an inapplicable extension property");
		CheckThrows<std::runtime_error>([&] {
			static_cast<void>(part->GetExtensionPropertyValue(
				extensionId, "Damage", {ScriptExecutionDomain::Server, {}}
			));
		}, "extension property reads require explicit DataModel read authority");

		auto &journal = ChangeJournal::Get();
		journal.Clear();
		const auto scope = game->GetObjectId();
		auto cursor = journal.CreateCursor(scope);
		MutationGateway gateway;
		const auto defineOnly = ScriptSecurityContext::PreRunRegistration();
		Check(gateway.Apply(UpdateExtensionPropertyCommand{
			part->GetObjectId(), extensionId, 1, "Damage", 5
		}, defineOnly).Status == MutationStatus::Unauthorized,
			"DefineSchema does not imply extension-value mutation authority");
		Check(journal.Read(cursor).Records.empty(), "unauthorized extension mutation emits no journal record");
		Check(gateway.Apply(UpdateExtensionPropertyCommand{
			part->GetObjectId(), extensionId, 2, "Damage", 5
		}, ScriptSecurityContext::CoreTrusted()).Status == MutationStatus::InvalidProperty,
			"extension mutation rejects an incompatible definition version");
		Check(gateway.Apply(UpdateExtensionPropertyCommand{
			unrelated->GetObjectId(), extensionId, 1, "Damage", 5
		}, ScriptSecurityContext::CoreTrusted()).Status == MutationStatus::InvalidProperty,
			"extension mutation rejects a target-class mismatch");
		Check(gateway.Apply(UpdateExtensionPropertyCommand{
			part->GetObjectId(), extensionId, 1, "Damage", std::string("5")
		}, ScriptSecurityContext::CoreTrusted()).Status == MutationStatus::ValidationFailed,
			"extension mutation rejects a WireValue with the wrong declared type");
		auto mutation = gateway.Apply(UpdateExtensionPropertyCommand{
			part->GetObjectId(), extensionId, 1, "Damage", 5
		}, ScriptSecurityContext::CoreTrusted());
		Check(mutation.Succeeded() && std::get<int>(part->GetExtensionPropertyValue(extensionId, "Damage")) == 5,
			"authorized extension mutation commits authoritative Instance state");
		auto changes = journal.Read(cursor);
		Check(changes.Records.size() == 1 &&
			std::holds_alternative<ExtensionPropertyUpdatedChange>(changes.Records[0].Payload),
			"extension mutation emits one dedicated semantic journal record");

		auto snapshot = CaptureSnapshot(game);
		auto snapshotPart = std::find_if(snapshot.Objects.begin(), snapshot.Objects.end(), [](const auto &object) {
			return object.Name == "ExtendedPart";
		});
		Check(snapshotPart != snapshot.Objects.end() && snapshotPart->Extensions.size() == 1 &&
			std::get<int>(snapshotPart->Extensions[0].Properties.at("Damage")) == 5,
			"snapshot v5 carries sparse extension overrides with stable identity and version");
		auto parsedSnapshot = DeserializeSnapshot(SerializeSnapshot(snapshot));
		Check(parsedSnapshot.Succeeded(), "extension snapshot state round-trips through the bounded wire format");
		auto OversizedSnapshot = snapshot;
		auto OversizedPart = std::find_if(OversizedSnapshot.Objects.begin(), OversizedSnapshot.Objects.end(), [](const auto &Object) {
			return Object.Name == "ExtendedPart";
		});
		for (std::size_t ExtensionIndex = 0; ExtensionIndex < 2; ++ExtensionIndex) {
			SnapshotExtensionState State{
				SchemaId::FromExtensionName("Game.Bounds", "Dense" + std::to_string(ExtensionIndex)), 1, {}
			};
			for (std::size_t PropertyIndex = 0; PropertyIndex < MaximumExtensionProperties; ++PropertyIndex)
				State.Properties.emplace("Value" + std::to_string(PropertyIndex), 1);
			OversizedPart->Extensions.push_back(std::move(State));
		}
		std::sort(OversizedPart->Extensions.begin(), OversizedPart->Extensions.end(), [](const auto &Left, const auto &Right) {
			return Left.ExtensionSchemaId < Right.ExtensionSchemaId;
		});
		Check(!DeserializeSnapshot(SerializeSnapshot(OversizedSnapshot)).Succeeded(),
			"snapshot parsing rejects extension state beyond the canonical per-Instance override limit");

		auto started = InProcessReplicationSession::Start(game);
		Check(started.Succeeded(), "loopback replication materializes extension state from the initial snapshot");
		part->ApplyExtensionPropertyMutation(
			extensionId, 1, "Damage", 9, ScriptSecurityContext::CoreTrusted()
		);
		Check(started.Session->ApplyAvailable().Succeeded(), "extension property delta replicates through journal v6");
		auto receiverPart = started.Session->GetReceiverRoot()->FindFirstChild("ExtendedPart", false);
		Check(receiverPart && std::get<int>(receiverPart->GetExtensionPropertyValue(extensionId, "Damage")) == 9,
			"replicated receiver resolves extension meaning through the frozen schema");

		std::shared_ptr<Instance> serializableRoot = game;
		const auto serialized = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, serializableRoot);
		Check(serialized.find(extensionId.ToString()) != std::string::npos &&
			serialized.find("\"Version\":5") != std::string::npos,
			"persistence stores extension SchemaId, version, property identity, and WireValue");
		std::istringstream persistedStream(serialized);
		auto loaded = InstanceSerialization::Deserialize(
			InstanceSerialization::InstanceFormat::Json, persistedStream
		);
		auto loadedPart = loaded.Instance ? loaded.Instance->FindFirstChild("ExtendedPart", false) : nullptr;
		Check(loaded.Ok && loadedPart &&
			std::get<int>(loadedPart->GetExtensionPropertyValue(extensionId, "Damage")) == 9,
			"persistence reconstructs extension state under exact-version and target validation");

		part->ApplyExtensionPropertyMutation(
			extensionId, 1, "Damage", 0, ScriptSecurityContext::CoreTrusted()
		);
		Check(part->GetExtensionPropertyOverrides().empty(),
			"writing the schema default removes the physical override deterministically");
		const auto sparseSerialized = InstanceSerialization::Serialize(
			InstanceSerialization::InstanceFormat::Json, serializableRoot
		);
		Check(sparseSerialized.find(extensionId.ToString()) == std::string::npos,
			"default-valued extension state is omitted from canonical persistence");
		journal.Clear();
	}

	void TestProtocolInputHardening() {
		using namespace gargantuan;
		using namespace gargantuan::InstanceSerialization;
		using Json = nlohmann::ordered_json;

		Check(
			!DecodeWireObjectIdJson(Json{{"Slot", 1}, {"Generation", 1}, {"Extra", true}}.dump()),
			"wire ObjectIds reject unknown fields"
		);
		Check(!DecodeWireObjectIdJson(Json{{"Slot", 0}, {"Generation", 1}}.dump()), "wire ObjectIds reject zero slots");
		Check(
			!DecodeWireObjectIdJson(Json{{"Slot", std::uint64_t{1} << 32}, {"Generation", 1}}.dump()),
			"wire ObjectIds reject narrowing overflow"
		);
		Check(
			!DecodeWireValueJson(Json{{"Type", "Vector3"}, {"Value", Json::array({1.0, 2.0})}}.dump()),
			"WireValue rejects truncated compound values"
		);
		Check(
			!DecodeWireValueJson(Json{{"Type", "Bool"}, {"Value", true}, {"Capabilities", "all"}}.dump()),
			"WireValue rejects packet-supplied extra metadata"
		);
		Check(
			!DecodeWireValueJson(Json{{"Type", "Int"}, {"Value", std::uint64_t{1} << 32}}.dump()),
			"WireValue rejects signed integer narrowing overflow"
		);
		Check(
			!DecodeWireValueJson(Json{{"Type", "String"}, {"Value", std::string(MaximumProtocolStringBytes + 1, 'x')}}.dump()),
			"WireValue rejects oversized strings"
		);
		Check(
			!EncodeWireValueJson(WireFloat{std::numeric_limits<float>::infinity()}),
			"structured WireValue rejects non-finite numerics"
		);
		const auto TruncatedWireValue = DecodeWireValueJson("{");
		Check(
			!TruncatedWireValue && TruncatedWireValue.error().Code == SerializationErrorCode::TruncatedInput,
			"serializer-specific truncated-input exceptions normalize to Gargantuan errors"
		);
		const auto DuplicateWireValue = DecodeWireValueJson(R"({"Type":"Bool","Value":false,"Value":true})");
		Check(
			DuplicateWireValue && std::get_if<bool>(&*DuplicateWireValue) && *std::get_if<bool>(&*DuplicateWireValue),
			"the existing last-value-wins duplicate-field behavior is compatibility-locked explicitly"
		);

		Json Deep = nullptr;
		for (std::size_t Index = 0; Index <= MaximumProtocolJsonDepth; ++Index) Deep = Json::array({std::move(Deep)});
		Check(
			!DecodeWireValueJson(Deep.dump()),
			"protocol JSON rejects excessive nesting"
		);
		std::string DeepDocument(MaximumProtocolJsonDepth + 1, '[');
		DeepDocument += "null";
		DeepDocument.append(MaximumProtocolJsonDepth + 1, ']');
		Check(
			!DeserializeWireJournalRecords(DeepDocument).Succeeded(),
			"wire decoder rejects excessive nesting before JSON parsing"
		);
		Check(
			!DeserializeSnapshot(std::string(MaximumProtocolDocumentBytes + 1, ' ')).Succeeded(),
			"snapshot decoder rejects oversized documents before parsing"
		);
		Json OversizedJournal{{"Version", WireJournalFormatVersion}, {"Records", Json::array()}};
		for (std::size_t Index = 0; Index <= MaximumWireJournalRecords; ++Index)
			OversizedJournal["Records"].push_back(Json::object());
		Check(
			!DeserializeWireJournalRecords(OversizedJournal.dump()).Succeeded(),
			"wire journal decoder rejects oversized record batches"
		);

		auto PersistedPart = std::make_shared<Part>();
		std::shared_ptr<Instance> PersistedRoot = PersistedPart;
		auto PersistedDocument = Json::parse(Serialize(InstanceFormat::Json, PersistedRoot));
		PersistedDocument["Properties"]["Size"] = Json{{"Vector3", Json::array({1.0, 2.0})}};
		std::istringstream TruncatedPersistence(PersistedDocument.dump());
		auto TruncatedResult = Deserialize(InstanceFormat::Json, TruncatedPersistence);
		Check(!TruncatedResult.Ok, "persistence decoder rejects truncated compound values without throwing");

		auto FirstWorld = std::make_shared<DataModel>();
		auto FirstPart = std::make_shared<Part>();
		FirstPart->SetParent(FirstWorld);
		auto FirstWeld = std::make_shared<WeldConstraint>();
		FirstWeld->SetParent(FirstWorld);
		auto SecondWorld = std::make_shared<DataModel>();
		auto SecondPart = std::make_shared<Part>();
		SecondPart->SetParent(SecondWorld);
		std::optional<std::shared_ptr<BasePart>> ForeignReference = SecondPart;
		Check(
			FirstWeld->ApplyPropertyMutation(
				"Part0", ForeignReference, Enums::Permission::Engine, ScriptSecurityContext::CoreTrusted()
			) == MutationStatus::ValidationFailed,
			"authoritative object-reference mutation rejects another DataModel scope"
		);
		Check(!FirstWeld->GetPart0(), "rejected cross-scope reference does not commit");

		ScriptSecurityContext PeerSecurity{
			ScriptExecutionDomain::Client,
			{ScriptCapability::MutateDataModel},
		};
		auto PeerAuthority = MutationAuthorityContext::AuthenticatedPeer(PeerSecurity, FirstWorld->GetObjectId());
		MutationGateway Gateway;
		Check(
			Gateway.Apply(
				UpdatePropertyCommand{SecondPart->GetObjectId(), "Name", std::string("CrossScope")}, PeerAuthority
			).Status == MutationStatus::Rejected,
			"host-owned peer authority cannot mutate outside its assigned DataModel scope"
		);
		Check(
			Gateway.Apply(
				UpdatePropertyCommand{FirstPart->GetObjectId(), "Name", std::string("InScope")}, PeerAuthority
			).Succeeded(),
			"host-owned peer authority can carry an explicitly assigned in-scope capability context"
		);

		auto Source = std::make_shared<DataModel>();
		auto SourcePart = std::make_shared<Part>();
		SourcePart->SetParent(Source);
		auto CycleParent = std::make_shared<Folder>();
		CycleParent->SetParent(Source);
		auto CycleChild = std::make_shared<Folder>();
		CycleChild->SetParent(CycleParent);
		auto ReferenceWeld = std::make_shared<WeldConstraint>();
		ReferenceWeld->SetName("ReferenceWeld");
		ReferenceWeld->SetParent(Source);
		auto Started = InProcessReplicationSession::Start(Source);
		Check(Started.Succeeded(), "hostile batch test starts from a valid baseline");
		auto Session = Started.Session;
		auto ReceiverPart = std::dynamic_pointer_cast<Part>(Session->GetReceiverRoot()->Children.front());
		auto Cursor = Session->GetCursor();
		const auto Scope = WireObjectId::FromObjectId(Source->GetObjectId());
		const auto PartId = WireObjectId::FromObjectId(SourcePart->GetObjectId());
		std::vector<WireJournalRecord> RejectedBatch{
			{
				.Sequence = Cursor.NextSequence,
				.Scope = Scope,
				.Operation = WireJournalOperation::AttributeUpdate,
				.Object = PartId,
				.AttributeName = "Prefix",
				.Value = std::string("must-not-commit"),
			},
			{
				.Sequence = Cursor.NextSequence + 1,
				.Scope = Scope,
				.Operation = WireJournalOperation::TagRemoved,
				.Object = PartId,
				.TagName = "Absent",
			},
		};
		auto Rejected = Session->ApplyWireRecords(RejectedBatch);
		Check(
			Rejected.Status == ReplicationApplyStatus::ApplyRejected && Rejected.AppliedRecords == 0 &&
				Session->GetCursor().NextSequence == Cursor.NextSequence &&
				!ReceiverPart->GetAttributeValue("Prefix", ScriptSecurityContext::CoreTrusted()),
			"semantic rejection after a valid batch prefix commits no state or cursor prefix"
		);

		auto ReferenceCursor = Session->GetCursor();
		bool RejectedPrefixNotified = false;
		auto RejectedPrefixConnection = ReceiverPart->GetAttributeSignal(
			"ReferencePrefix", ScriptSecurityContext::CoreTrusted()
		)->Connect([&](std::monostate) { RejectedPrefixNotified = true; });
		std::vector<WireJournalRecord> WrongReferenceClassBatch{
			{
				.Sequence = ReferenceCursor.NextSequence,
				.Scope = Scope,
				.Operation = WireJournalOperation::AttributeUpdate,
				.Object = PartId,
				.AttributeName = "ReferencePrefix",
				.Value = 1,
			},
			{
				.Sequence = ReferenceCursor.NextSequence + 1,
				.Scope = Scope,
				.Operation = WireJournalOperation::PropertyUpdate,
				.Object = WireObjectId::FromObjectId(ReferenceWeld->GetObjectId()),
				.PropertyName = "Part0",
				.Value = WireObjectReference{WireObjectId::FromObjectId(CycleParent->GetObjectId())},
			},
		};
		auto WrongReferenceClass = Session->ApplyWireRecords(WrongReferenceClassBatch);
		Check(
			WrongReferenceClass.Status == ReplicationApplyStatus::ApplyRejected &&
				WrongReferenceClass.AppliedRecords == 0 &&
				Session->GetCursor().NextSequence == ReferenceCursor.NextSequence &&
				!ReceiverPart->GetAttributeValue("ReferencePrefix", ScriptSecurityContext::CoreTrusted()) &&
				!RejectedPrefixNotified,
			"reference class compatibility is preflighted before batch state, cursor, or notifications commit"
		);
		RejectedPrefixConnection->Disconnect();

		bool NotificationSawCommittedBatch = false;
		auto Connection = ReceiverPart->GetAttributeSignal(
			"First", ScriptSecurityContext::CoreTrusted()
		)->Connect([&](std::monostate) {
			NotificationSawCommittedBatch = ReceiverPart->GetAttributeValue(
				"Second", ScriptSecurityContext::CoreTrusted()
			).has_value();
		});
		std::vector<WireJournalRecord> ValidBatch{
			{
				.Sequence = Cursor.NextSequence,
				.Scope = Scope,
				.Operation = WireJournalOperation::AttributeUpdate,
				.Object = PartId,
				.AttributeName = "First",
				.Value = 1,
			},
			{
				.Sequence = Cursor.NextSequence + 1,
				.Scope = Scope,
				.Operation = WireJournalOperation::AttributeUpdate,
				.Object = PartId,
				.AttributeName = "Second",
				.Value = 2,
			},
		};
		Check(Session->ApplyWireRecords(ValidBatch).Succeeded(), "fully preflighted hostile-shaped batch commits");
		Check(NotificationSawCommittedBatch, "batch notifications observe the complete committed batch state");
		Connection->Disconnect();

		Cursor = Session->GetCursor();
		WireJournalRecord Cycle{
			.Sequence = Cursor.NextSequence,
			.Scope = Scope,
			.Operation = WireJournalOperation::Reparent,
			.Object = WireObjectId::FromObjectId(CycleParent->GetObjectId()),
			.Parent = WireObjectId::FromObjectId(CycleChild->GetObjectId()),
		};
		Check(
			Session->ApplyWireRecords({Cycle}).Status == ReplicationApplyStatus::ApplyRejected,
			"wire reparent preflight rejects hierarchy cycles"
		);

		auto SnapshotValue = CaptureSnapshot(Source);
		auto SnapshotCycle = SnapshotValue;
		auto ParentPosition = std::find_if(
			SnapshotCycle.Objects.begin(), SnapshotCycle.Objects.end(),
			[&](const SnapshotObject &Object) { return Object.Id == WireObjectId::FromObjectId(CycleParent->GetObjectId()); }
		);
		ParentPosition->Parent = WireObjectId::FromObjectId(CycleChild->GetObjectId());
		auto SnapshotRejected = LoadSnapshot(SnapshotCycle);
		Check(
			!SnapshotRejected.Succeeded() && !SnapshotRejected.Root && SnapshotRejected.Objects.empty(),
			"snapshot semantic preflight rejects cycles before publishing candidate state"
		);

		MutationGateway BoundedGateway;
		std::shared_ptr<MutationCompletion> OverflowCompletion;
		for (std::size_t Index = 0; Index <= MaximumPendingMutations; ++Index)
			OverflowCompletion = BoundedGateway.Submit(
				UpdatePropertyCommand{FirstPart->GetObjectId(), "Name", std::string("Queued")}
			);
		Check(
			OverflowCompletion->IsReady() && OverflowCompletion->Wait().Status == MutationStatus::Rejected,
			"mutation gateway rejects work beyond its fixed pending-command ceiling"
		);
	}

	void TestRenderBackendBoundary() {
		using namespace gargantuan;
		class RecordingRenderer final : public BaseRenderer {
		  public:
			using BaseRenderer::Draw;
			void Draw(RenderPublicationPtr Publication) override { LastPublication = std::move(Publication); }
			void Resize(int WidthValue, int HeightValue) override {
				Width = WidthValue;
				Height = HeightValue;
			}
			void Destroy() override { Destroyed = true; }
			[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> GetViewportSize() const override {
				return {static_cast<std::uint32_t>(Width), static_cast<std::uint32_t>(Height)};
			}

			RenderPublicationPtr LastPublication;
			int Width = 0;
			int Height = 0;
			bool Destroyed = false;
		};

		auto Published = std::make_shared<RenderSnapshot>();
		Published->Id = 1;
		Published->ViewportWidth = 320;
		Published->ViewportHeight = 200;
		RenderSnapshotPtr Immutable = Published;
		RecordingRenderer Renderer;
		Renderer.Resize(320, 200);
		Renderer.Draw(Immutable);
		Renderer.Destroy();
		Check(
			Renderer.LastPublication && Renderer.LastPublication->FullResync &&
			Renderer.LastPublication->Creates.size() == Immutable->Items.size() &&
			Renderer.GetViewportSize() == std::pair<std::uint32_t, std::uint32_t>{320, 200} &&
				Renderer.Destroyed,
			"backend-neutral renderer receives immutable publications and owns resize/shutdown behavior"
		);

		RenderProjection Projection;
		RenderSnapshot First;
		First.Id = 1;
		First.Items = {
			{.Object = {10, 1}, .Geometry = RenderGeometry::Block},
			{.Object = {11, 1}, .Geometry = RenderGeometry::Ball},
		};
		auto FirstChanges = Projection.Apply(First);
		Check(
			FirstChanges.Created == 2 && FirstChanges.Updated == 0 && FirstChanges.Removed == 0 &&
				Projection.GetSize() == 2,
			"render projection creates one disposable entry per ObjectId"
		);
		auto Unchanged = Projection.Apply(First);
		Check(
			Unchanged.Unchanged == 2 && Unchanged.Created == 0 && Unchanged.Updated == 0 && Unchanged.Removed == 0,
			"render projection preserves unchanged renderer-side objects"
		);

		RenderSnapshot Second;
		Second.Id = 2;
		Second.Items = {
			{.Object = {10, 1}, .Geometry = RenderGeometry::Cylinder, .Color = {0.5f, 0.25f, 0.75f, 1.0f}},
			{.Object = {11, 2}, .Geometry = RenderGeometry::Ball},
		};
		auto SecondChanges = Projection.Apply(Second);
		Check(
			SecondChanges.Created == 1 && SecondChanges.Updated == 1 && SecondChanges.Removed == 1 &&
				Projection.GetItem({11, 1}) == nullptr && Projection.GetItem({11, 2}) != nullptr,
			"generation reuse removes the stale ObjectId projection before retaining its replacement"
		);

		RenderSnapshot Duplicate = Second;
		Duplicate.Id = 3;
		Duplicate.Items.push_back(Duplicate.Items.front());
		CheckThrows<std::invalid_argument>(
			[&] { static_cast<void>(Projection.Apply(Duplicate)); },
			"render projection rejects duplicate ObjectIds"
		);
		Check(
			Projection.GetSize() == 2 && Projection.GetItem({10, 1}) != nullptr && Projection.GetItem({11, 2}) != nullptr,
			"invalid projection publication does not partially replace the previous projection"
		);
		Projection.Clear();
		Check(Projection.GetSize() == 0, "render projection shutdown releases every disposable entry");
	}

	void TestCustomClassRuntime() {
		using namespace gargantuan;
		const auto ParentId = SchemaId::FromCustomClassName("Game", "DamageableFolder");
		const auto ChildId = SchemaId::FromCustomClassName("Game", "CombatFolder");
		const auto FolderExtensionId = SchemaId::FromExtensionName("Game.Data", "FolderProperties");
		const auto *ParentDefinition = GetActiveRuntimeSchemaRegistry().FindClassById(ParentId);
		const auto *ChildDefinition = GetActiveRuntimeSchemaRegistry().FindClassById(ChildId);
		Check(ParentDefinition && ChildDefinition && ChildDefinition->BaseSchemaId == ParentId &&
			ChildDefinition->NativeHostClassId == SchemaId::FromNativeName("Engine", "Folder"),
			"published custom class identities resolve to their custom base and approved Folder host");

		auto Game = std::make_shared<DataModel>();
		Game->SetArchivable(true);
		auto Custom = InstanceClassRegistry::ConstructByName("Game.CombatFolder");
		Check(Custom && std::dynamic_pointer_cast<Folder>(Custom) &&
			Custom->GetClassName() == "Game.CombatFolder" &&
			Custom->IsA("Game.CombatFolder") && Custom->IsA("Game.DamageableFolder") &&
			Custom->IsA("Folder") && Custom->IsA("Instance") && !Custom->IsA("Part"),
			"custom construction preserves real schema identity, host behavior, and ID-based IsA ancestry");
		if (!Custom) return;
		Custom->SetArchivable(true);
		Custom->SetName("CustomCombatFolder");
		Custom->SetParent(Game);
		Check(std::get<int>(Custom->GetCustomClassPropertyValue(ParentId, "Health")) == 100 &&
			std::get<std::string>(Custom->GetCustomClassPropertyValue(ChildId, "Faction")) == "Neutral",
			"custom properties read immutable sparse defaults across custom inheritance");
		Check(std::get<std::string>(Custom->GetExtensionPropertyValue(FolderExtensionId, "Label")).empty(),
			"class extensions targeting a native ancestor apply to a custom class without copying definitions");

		auto &Journal = ChangeJournal::Get();
		Journal.Clear();
		auto Cursor = Journal.CreateCursor(Game->GetObjectId());
		MutationGateway Gateway;
		Check(Gateway.Apply(UpdatePropertyCommand{Custom->GetObjectId(), "Health", 75},
			ScriptSecurityContext::PreRunRegistration()).Status == MutationStatus::Unauthorized,
			"DefineSchema does not imply custom class runtime mutation authority");
		Check(Journal.Read(Cursor).Records.empty(), "unauthorized custom property mutation emits no journal record");
		Check(Gateway.Apply(UpdatePropertyCommand{Custom->GetObjectId(), "Health", std::string("75")},
			ScriptSecurityContext::CoreTrusted()).Status == MutationStatus::ValidationFailed,
			"custom property mutation rejects values outside its declared type");
		Check(Gateway.Apply(UpdatePropertyCommand{Custom->GetObjectId(), "Health", 75},
			ScriptSecurityContext::CoreTrusted()).Succeeded(),
			"MutationGateway commits an authorized custom property update");
		auto Changes = Journal.Read(Cursor);
		Check(Changes.Records.size() == 1 && std::holds_alternative<PropertyUpdatedChange>(Changes.Records[0].Payload) &&
			std::get<PropertyUpdatedChange>(Changes.Records[0].Payload).DeclaringClassSchemaId == ParentId,
			"custom property updates use the normal property journal with stable declaring identity");
		Check(Custom->ApplyAttributeMutation("Health", WireValue(12), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success && Custom->GetAttributeValue("Health") == WireValue(12),
			"same-named Attributes remain independent dynamic state on custom Instances");
		Check(Gateway.Apply(AddTagCommand{Custom->GetObjectId(), "CustomEnemy"},
			ScriptSecurityContext::CoreTrusted()).Succeeded(),
			"custom Instances participate in the existing indexed tag architecture");

		auto Snapshot = CaptureSnapshot(Game);
		auto SnapshotCustom = std::find_if(Snapshot.Objects.begin(), Snapshot.Objects.end(), [](const auto &Object) {
			return Object.Name == "CustomCombatFolder";
		});
		Check(SnapshotCustom != Snapshot.Objects.end() && SnapshotCustom->ClassSchemaId == ChildId &&
			SnapshotCustom->ClassDefinitionVersion == 1 && SnapshotCustom->CustomProperties.size() == 1 &&
			std::get<int>(SnapshotCustom->CustomProperties[0].Properties.at("Health")) == 75,
			"snapshot v6 carries custom class and sparse property identity/version independently from Attributes");
		auto ParsedSnapshot = DeserializeSnapshot(SerializeSnapshot(Snapshot));
		Check(ParsedSnapshot.Succeeded() && LoadSnapshot(*ParsedSnapshot.Value).Succeeded(),
			"custom class snapshots validate and materialize against the active frozen schema");
		auto OversizedSnapshotVersion = nlohmann::ordered_json::parse(SerializeSnapshot(Snapshot));
		for (auto &Object : OversizedSnapshotVersion["Objects"])
			if (Object["Name"] == "CustomCombatFolder")
				Object["ClassDefinitionVersion"] = std::uint64_t{4294967297};
		Check(!DeserializeSnapshot(OversizedSnapshotVersion.dump()).Succeeded(),
			"custom class snapshots reject oversized definition versions before uint32 narrowing");

		auto Started = InProcessReplicationSession::Start(Game);
		Check(Started.Succeeded(), "loopback replication materializes custom class state from the initial snapshot");
		Check(Gateway.Apply(UpdatePropertyCommand{Custom->GetObjectId(), "Health", 60},
			ScriptSecurityContext::CoreTrusted()).Succeeded() && Started.Session->ApplyAvailable().Succeeded(),
			"custom class property deltas replicate through the canonical property journal");
		auto Receiver = Started.Session->GetReceiverRoot()->FindFirstChild("CustomCombatFolder", false);
		Check(Receiver && Receiver->GetClassName() == "Game.CombatFolder" &&
			std::get<int>(Receiver->GetCustomClassPropertyValue(ParentId, "Health")) == 60 &&
			Receiver->GetAttributeValue("Health") == WireValue(12),
			"replication reconstructs exact custom schema identity plus distinct custom and dynamic state");
		const auto AtomicCursor = Started.Session->GetCursor();
		const auto ReceiverCustomId = SnapshotCustom->Id;
		WireJournalRecord ValidThenRejected{
			.Sequence = AtomicCursor.NextSequence,
			.Scope = WireObjectId::FromObjectId(AtomicCursor.Scope),
			.Operation = WireJournalOperation::PropertyUpdate,
			.Object = ReceiverCustomId,
			.PropertyName = "Health",
			.DeclaringClassSchemaId = ParentId,
			.DefinitionVersion = 1,
			.Value = 59,
		};
		auto InvalidAfterValid = ValidThenRejected;
		InvalidAfterValid.Sequence++;
		InvalidAfterValid.DefinitionVersion = 2;
		InvalidAfterValid.Value = 58;
		Check(Started.Session->ApplyWireRecords({ValidThenRejected, InvalidAfterValid}).Status ==
			ReplicationApplyStatus::ApplyRejected &&
			Started.Session->GetCursor().NextSequence == AtomicCursor.NextSequence && Receiver &&
			std::get<int>(Receiver->GetCustomClassPropertyValue(ParentId, "Health")) == 60,
			"custom replication preflights a batch so malformed later schema state cannot partially mutate the receiver");
		auto DuplicateAfterValid = ValidThenRejected;
		DuplicateAfterValid.Sequence++;
		Check(Started.Session->ApplyWireRecords({ValidThenRejected, DuplicateAfterValid}).Status ==
			ReplicationApplyStatus::ApplyRejected &&
			Started.Session->GetCursor().NextSequence == AtomicCursor.NextSequence && Receiver &&
			std::get<int>(Receiver->GetCustomClassPropertyValue(ParentId, "Health")) == 60,
			"custom replication simulates effective values so a later semantic no-op cannot commit a batch prefix");
		auto OversizedJournalVersion = nlohmann::ordered_json::parse(
			SerializeWireJournalRecords({ValidThenRejected})
		);
		OversizedJournalVersion["Records"][0]["DefinitionVersion"] = std::uint64_t{4294967297};
		Check(!DeserializeWireJournalRecords(OversizedJournalVersion.dump()).Succeeded(),
			"custom property journal records reject oversized definition versions before uint32 narrowing");
		auto Created = Gateway.Apply(CreateObjectCommand{
			SchemaId::FromCustomClassName("Game", "CombatFolder"), 1, Game->GetObjectId(), std::nullopt
		},
			ScriptSecurityContext::CoreTrusted());
		Check(Created.Succeeded() && Created.Object && Gateway.Apply(UpdatePropertyCommand{
			*Created.Object, "Name", std::string("ReplicatedCustom")
		}, ScriptSecurityContext::CoreTrusted()).Succeeded() && Started.Session->ApplyAvailable().Succeeded(),
			"runtime construction and create journal accept a canonical custom class name under mutation authority");
		auto ReceiverCreated = Started.Session->GetReceiverRoot()->FindFirstChild("ReplicatedCustom", false);
		Check(ReceiverCreated && ReceiverCreated->GetClassName() == "Game.CombatFolder" &&
			std::get<int>(ReceiverCreated->GetCustomClassPropertyValue(ParentId, "Health")) == 100,
			"journal Create carries stable custom class identity/version and preserves sparse defaults");
		const auto ReceiverCursor = Started.Session->GetCursor();
		WireJournalRecord WrongKindCreate{
			.Sequence = ReceiverCursor.NextSequence,
			.Scope = WireObjectId::FromObjectId(ReceiverCursor.Scope),
			.Operation = WireJournalOperation::Create,
			.Object = {999999, 1},
			.ClassName = "Game.CombatFolder",
			.ClassSchemaId = SchemaId::FromEnumName("Game", "CombatState"),
			.DefinitionVersion = 1,
		};
		Check(Started.Session->ApplyWireRecords({WrongKindCreate}).Status == ReplicationApplyStatus::ApplyRejected &&
			Started.Session->GetCursor().NextSequence == ReceiverCursor.NextSequence,
			"replication rejects wrong-kind custom class identity without advancing receiver state");

		std::shared_ptr<Instance> Serializable = Game;
		const auto Serialized = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Serializable);
		Check(Serialized.find(ChildId.ToString()) != std::string::npos &&
			Serialized.find(ParentId.ToString()) != std::string::npos && Serialized.find("\"Version\":5") != std::string::npos,
			"persistence v5 stores custom class, declaring property identity, and exact definition versions");
		auto OversizedPersistedVersion = nlohmann::ordered_json::parse(Serialized);
		for (auto &Child : OversizedPersistedVersion["Children"])
			if (Child["Name"] == "CustomCombatFolder")
				Child["ClassDefinitionVersion"] = std::uint64_t{4294967297};
		std::istringstream OversizedPersistedStream(OversizedPersistedVersion.dump());
		Check(!InstanceSerialization::Deserialize(
			InstanceSerialization::InstanceFormat::Json, OversizedPersistedStream
		).Ok, "custom class persistence rejects oversized definition versions before uint32 narrowing");
		std::istringstream Persisted(Serialized);
		auto Loaded = InstanceSerialization::Deserialize(InstanceSerialization::InstanceFormat::Json, Persisted);
		auto LoadedCustom = Loaded.Instance ? Loaded.Instance->FindFirstChild("CustomCombatFolder", false) : nullptr;
		Check(Loaded.Ok && LoadedCustom && LoadedCustom->GetClassName() == "Game.CombatFolder" &&
			std::get<int>(LoadedCustom->GetCustomClassPropertyValue(ParentId, "Health")) == 60,
			"persistence reconstructs the exact constructible custom class without base-class fallback");

		Check(Custom->ApplyExtensionPropertyMutation(FolderExtensionId, 1, "Label", WireValue(std::string("Network")),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"custom-class replication fixture commits extension state");
		auto RuntimeCustomClone = Custom->Clone();
		Check(RuntimeCustomClone && !RuntimeCustomClone->GetParent() &&
			RuntimeCustomClone->GetClassName() == "Game.CombatFolder" &&
			std::get<int>(RuntimeCustomClone->GetCustomClassPropertyValue(ParentId, "Health")) == 60 &&
			std::get<std::string>(RuntimeCustomClone->GetExtensionPropertyValue(FolderExtensionId, "Label")) == "Network" &&
			RuntimeCustomClone->GetAttributeValue("Health") == WireValue(12),
			"runtime Clone preserves exact custom class identity, sparse custom state, extensions, and Attributes");
		RuntimeCustomClone->SetParent(Game);
		Check(Game->Tags.Has(Game->GetObjectId(), RuntimeCustomClone->GetObjectId(), "CustomEnemy",
			ScriptSecurityContext::CoreTrusted()),
			"runtime custom Clone publishes copied Tags during first adoption");
		Check(RuntimeCustomClone->ApplyCustomClassPropertyMutation(ParentId, 1, "Health", WireValue(5),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success &&
			std::get<int>(Custom->GetCustomClassPropertyValue(ParentId, "Health")) == 60,
			"runtime custom Clone state is independent from its source");
		RuntimeCustomClone->Destroy();
		network::ReplicationCoordinator NetworkCoordinator(Game);
		auto NetworkBaseline = NetworkCoordinator.AddPeer({701, 1}, network::ReplicationEpoch(1));
		network::ReplicaApplier NetworkReplica;
		Check(NetworkBaseline.Succeeded() && NetworkReplica.ApplyFrame(*NetworkBaseline.Frame).Succeeded(),
			"game replication baseline materializes custom classes against exact schema compatibility");
		auto NetworkCustom = NetworkReplica.GetReplicaRoot()
			? NetworkReplica.GetReplicaRoot()->FindFirstChild("CustomCombatFolder", false) : nullptr;
		Check(NetworkCustom && NetworkCustom->GetClassName() == "Game.CombatFolder" &&
			std::get<int>(NetworkCustom->GetCustomClassPropertyValue(ParentId, "Health")) == 60 &&
			std::get<std::string>(NetworkCustom->GetExtensionPropertyValue(FolderExtensionId, "Label")) == "Network",
			"game replication preserves custom identity, sparse custom properties, and Class Extension state");
		Check(Gateway.Apply(UpdatePropertyCommand{Custom->GetObjectId(), "Health", 59},
			ScriptSecurityContext::CoreTrusted()).Succeeded() &&
			Custom->ApplyExtensionPropertyMutation(FolderExtensionId, 1, "Label", WireValue(std::string("Network2")),
				ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"custom and extension incremental replication fixture mutates authoritative state");
		auto NetworkDelta = NetworkCoordinator.ProduceIncremental({701, 1});
		Check(NetworkDelta.Succeeded() && NetworkReplica.ApplyFrame(*NetworkDelta.Frame).Succeeded(),
			"game replication applies custom and extension changes through typed replication operations");
		NetworkCustom = NetworkReplica.GetReplicaRoot()
			? NetworkReplica.GetReplicaRoot()->FindFirstChild("CustomCombatFolder", false) : nullptr;
		Check(NetworkCustom && std::get<int>(NetworkCustom->GetCustomClassPropertyValue(ParentId, "Health")) == 59 &&
			std::get<std::string>(NetworkCustom->GetExtensionPropertyValue(FolderExtensionId, "Label")) == "Network2",
			"incremental game replication preserves exact custom and extension definition versions");

		Check(Gateway.Apply(UpdatePropertyCommand{Custom->GetObjectId(), "Health", 100},
			ScriptSecurityContext::CoreTrusted()).Succeeded() &&
			Custom->GetCustomClassPropertyOverrides().empty(),
			"writing a custom property default removes its physical override deterministically");
		Journal.Clear();
	}

	void TestSerializationGoldenFixtures() {
		using namespace gargantuan;
		using namespace gargantuan::InstanceSerialization;
		using Json = nlohmann::ordered_json;

		const auto ProjectMinimal = ReadSerializationFixture("project_v4_minimal.json");
		auto MinimalRoot = std::make_shared<DataModel>();
		MinimalRoot->SetName("FixtureProject");
		MinimalRoot->SetArchivable(true);
		std::shared_ptr<Instance> MinimalSerializable = MinimalRoot;
		const auto CurrentMinimal = Serialize(InstanceFormat::Json, MinimalSerializable);
		Check(
			Json::parse(CurrentMinimal)["Version"] == 5 && Json::parse(CurrentMinimal)["NodeId"] == 1,
			"minimal project writer emits deterministic persistence v5 identity"
		);
		std::istringstream MinimalInput(ProjectMinimal);
		auto MinimalDecoded = Deserialize(InstanceFormat::Json, MinimalInput);
		std::shared_ptr<Instance> MinimalDecodedRoot = MinimalDecoded.Instance;
		Check(
			MinimalDecoded.Ok && MinimalDecodedRoot &&
				Serialize(InstanceFormat::Json, MinimalDecodedRoot) == CurrentMinimal,
			"legacy minimal project fixture upgrades to canonical v5 output"
		);

		const auto ProjectComplex = ReadSerializationFixture("project_v4_complex.json");
		std::istringstream ProjectInput(ProjectComplex);
		auto ProjectDecoded = Deserialize(InstanceFormat::Json, ProjectInput);
		std::shared_ptr<Instance> ProjectRoot = ProjectDecoded.Instance;
		const auto ProjectChild = ProjectRoot && ProjectRoot->Children.size() == 1
			? ProjectRoot->Children.front() : std::shared_ptr<Instance>{};
		Check(
			ProjectDecoded.Ok && ProjectChild && ProjectChild->GetName() == "FixtureCustom" &&
				ProjectChild->GetAttributeValue("Health") == std::optional<WireValue>(12),
			"complex project fixture decodes its child and Attribute semantic state"
		);
		// Project v4 child emission is gated by the root's non-persisted runtime Archivable flag.
		// Reapply that existing serializer precondition without changing the durable format.
		if (ProjectRoot) ProjectRoot->SetArchivable(true);
		const auto ProjectReencoded = ProjectRoot ? Serialize(InstanceFormat::Json, ProjectRoot) : std::string{};
		Check(
			ProjectDecoded.Ok && ProjectRoot && Json::parse(ProjectReencoded)["Version"] == 5 &&
				Json::parse(ProjectReencoded)["Children"].size() == 1 &&
				ProjectReencoded.find("FixtureCustom") != std::string::npos,
			"legacy complex project fixture preserves semantic state when upgraded to v5"
		);

		for (const auto Name : {"snapshot_v6_minimal.json", "snapshot_v6_complex.json"}) {
			const auto Fixture = ReadSerializationFixture(Name);
			auto Decoded = DeserializeSnapshot(Fixture);
			Check(
				Decoded.Succeeded() && SerializeSnapshot(*Decoded.Value) == Fixture,
				"snapshot fixtures decode to semantic state and re-encode canonically"
			);
			#ifdef GARGANTUAN_WITH_GLAZE_SERIALIZATION_PROTOTYPE
			auto GlazeDecoded = GlazePrototype::DecodeSnapshot(Fixture);
			auto GlazeEncoded = GlazeDecoded ? GlazePrototype::EncodeSnapshot(*GlazeDecoded) :
				SerializationResult<std::string>(std::unexpected(GlazeDecoded.error()));
			Check(
				GlazeDecoded.has_value() && GlazeEncoded.has_value() && *GlazeEncoded == Fixture,
				"Glaze Snapshot prototype preserves golden canonical bytes"
			);
			#endif
		}

		const auto JournalFixture = ReadSerializationFixture("journal_v6_representative.json");
		auto JournalDecoded = DeserializeWireJournalRecords(JournalFixture);
		Check(
			JournalDecoded.Succeeded() && SerializeWireJournalRecords(*JournalDecoded.Value) == JournalFixture,
			"journal fixture preserves custom, extension, enum, and Tag wire semantics"
		);
		#ifdef GARGANTUAN_WITH_GLAZE_SERIALIZATION_PROTOTYPE
		auto GlazeJournalDecoded = GlazePrototype::DecodeJournal(JournalFixture);
		auto GlazeJournalEncoded = GlazeJournalDecoded ? GlazePrototype::EncodeJournal(*GlazeJournalDecoded) :
			SerializationResult<std::string>(std::unexpected(GlazeJournalDecoded.error()));
		Check(
			GlazeJournalDecoded.has_value() && GlazeJournalEncoded.has_value() && *GlazeJournalEncoded == JournalFixture,
			"Glaze Journal prototype preserves golden canonical bytes"
		);
		#endif

		EditorHost Host("fixture-token");
		Check(
			Host.HandleRequest(ReadSerializationFixture("editorhost_v1_request.json")) ==
				ReadSerializationFixture("editorhost_v1_response.json"),
			"EditorHost request and response fixtures preserve the versioned JSON envelope"
		);
	}

	void TestSourceMountAndFileLink() {
		using namespace gargantuan;
		const auto Unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		const auto TemporaryRoot = std::filesystem::temp_directory_path() / ("gargantuan-source-mount-" + Unique);
		const auto ExternalRoot = std::filesystem::temp_directory_path() / ("gargantuan-source-external-" + Unique);
		struct TemporarySourceCleanup {
			std::filesystem::path Root;
			std::filesystem::path External;
			~TemporarySourceCleanup() {
				std::error_code Error;
				std::filesystem::remove_all(Root, Error);
				Error.clear();
				std::filesystem::remove_all(External, Error);
			}
		} Cleanup{TemporaryRoot, ExternalRoot};

		auto WriteFile = [](const std::filesystem::path &Path, std::string_view Contents) {
			std::filesystem::create_directories(Path.parent_path());
			std::ofstream Output(Path, std::ios::binary | std::ios::trunc);
			if (!Output) throw std::runtime_error("source-mount test could not open fixture file");
			Output.write(Contents.data(), static_cast<std::streamsize>(Contents.size()));
			if (!Output) throw std::runtime_error("source-mount test could not write fixture file");
		};
		auto WriteModel = [&](const std::filesystem::path &Path, const std::shared_ptr<Instance> &Root) {
			auto SerializableRoot = Root;
			WriteFile(Path, InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, SerializableRoot));
		};

		std::filesystem::create_directories(TemporaryRoot / "Source" / "Package");
		std::filesystem::create_directories(ExternalRoot);
		WriteFile(TemporaryRoot / "Source" / "old.luau", "return 'old'");
		WriteFile(TemporaryRoot / "Source" / "Package" / "utility.luau", "return 1");
		WriteFile(ExternalRoot / "outside.luau", "error('outside mount')");

		auto NestedRoot = std::make_shared<Folder>();
		NestedRoot->SetArchivable(true);
		NestedRoot->SetName("NestedModel");
		auto NestedPart = std::make_shared<Part>();
		NestedPart->SetArchivable(true);
		NestedPart->SetName("NestedPart");
		NestedPart->SetParent(NestedRoot);
		WriteModel(TemporaryRoot / "Source" / "model.instance.json", NestedRoot);

		FaultingSourceFilesystem Filesystem(TemporaryRoot);
		SourceMount Mount(Filesystem);
		auto Parent = std::make_shared<Folder>();
		Parent->SetName("LinkedParent");
		auto Link = std::make_shared<FileLink>();
		Link->SetName("Sources");
		Link->SetPath("Source");
		Link->SetParent(Parent);

		auto Initial = Link->Synchronize(Mount);
		auto Old = Parent->FindFirstChild("old", false);
		auto Package = Parent->FindFirstChild("Package", false);
		auto ImportedModel = Parent->FindFirstChild("NestedModel", false);
		Check(
			Initial && *Initial == 3 && std::dynamic_pointer_cast<ModuleScript>(Old) && Package &&
				std::dynamic_pointer_cast<ModuleScript>(Package->FindFirstChild("utility", false)) && ImportedModel &&
				std::dynamic_pointer_cast<Part>(ImportedModel->FindFirstChild("NestedPart", false)),
			"SourceMount imports normal linked directories, scripts, and bounded nested Instance models"
		);

		Link->SetPath("Missing");
		auto Missing = Link->Synchronize(Mount);
		Check(
			!Missing && Missing.error().Code == SourceMountErrorCode::Missing && Old && !Old->GetDestroyed() &&
				Old->GetParent() == Parent,
			"missing source returns structured failure and preserves the last-known-good linked tree"
		);
		Link->SetPath("Source/old.luau");
		auto FileAsDirectory = Link->Synchronize(Mount);
		Check(
			!FileAsDirectory && FileAsDirectory.error().Code == SourceMountErrorCode::WrongType,
			"FileLink rejects a file where a source directory is required"
		);
		Link->SetPath("../" + ExternalRoot.filename().string());
		auto Traversal = Link->Synchronize(Mount);
		Check(
			!Traversal && Traversal.error().Code == SourceMountErrorCode::PathEscape,
			"SourceMount rejects parent traversal before host filesystem access"
		);
		Link->SetPath(ExternalRoot.string());
		auto Absolute = Link->Synchronize(Mount);
		Check(
			!Absolute && Absolute.error().Code == SourceMountErrorCode::AbsolutePath,
			"SourceMount rejects absolute FileLink paths"
		);

		std::error_code SymlinkError;
		std::filesystem::create_directory_symlink(ExternalRoot, TemporaryRoot / "Escape", SymlinkError);
		if (!SymlinkError) {
			Link->SetPath("Escape");
			auto LinkEscape = Link->Synchronize(Mount);
			Check(
				!LinkEscape && LinkEscape.error().Code == SourceMountErrorCode::LinkNotAllowed &&
					!Parent->FindFirstChild("outside", false),
				"SourceMount rejects symlink or reparse-point escapes without importing outside content"
			);
		} else {
			std::cerr << "SourceMount symlink/reparse policy test skipped: " << SymlinkError.message() << '\n';
		}

		Link->SetPath("Source");
		Filesystem.FailEnumeration = true;
		auto TransientFailure = Link->Synchronize(Mount);
		Check(
			!TransientFailure && TransientFailure.error().Code == SourceMountErrorCode::Inaccessible && Old &&
				!Old->GetDestroyed() && Old->GetParent() == Parent,
			"transient backend enumeration failure preserves linked content and returns structured failure"
		);
		Filesystem.FailEnumeration = false;
		std::filesystem::remove(TemporaryRoot / "Source" / "old.luau");
		WriteFile(TemporaryRoot / "Source" / "new.luau", "return 'new'");
		bool ObservedOldDuringCommit = false;
		auto AddedConnection = Parent->ChildAdded->Connect([&](std::shared_ptr<Instance> Added) {
			if (Added->GetName() == "new")
				ObservedOldDuringCommit = Old && !Old->GetDestroyed() && Old->GetParent() == Parent;
		});
		auto Recovered = Link->Synchronize(Mount);
		auto New = Parent->FindFirstChild("new", false);
		Check(
			Recovered && New && std::dynamic_pointer_cast<ModuleScript>(New) && ObservedOldDuringCommit &&
				Old->GetDestroyed() && !Parent->FindFirstChild("old", false),
			"later synchronization succeeds after failure and removes old linked state only after candidate publication"
		);
		AddedConnection->Disconnect();

		std::filesystem::create_directories(TemporaryRoot / "Malformed");
		WriteFile(TemporaryRoot / "Malformed" / "a.luau", "return 'candidate'");
		WriteFile(TemporaryRoot / "Malformed" / "z.instance.json", "{not valid json");
		Link->SetPath("Malformed");
		auto Malformed = Link->Synchronize(Mount);
		Check(
			!Malformed && Malformed.error().Code == SourceMountErrorCode::MalformedInstance && New &&
				!New->GetDestroyed() && New->GetParent() == Parent && !Parent->FindFirstChild("a", false),
			"malformed nested model publishes no partial candidate and preserves authoritative linked state"
		);

		std::filesystem::create_directories(TemporaryRoot / "Recursive");
		auto RecursiveLink = std::make_shared<FileLink>();
		RecursiveLink->SetArchivable(true);
		RecursiveLink->SetName("RecursiveLink");
		RecursiveLink->SetPath("Recursive");
		WriteModel(TemporaryRoot / "Recursive" / "recursive.instance.json", RecursiveLink);
		Link->SetPath("Recursive");
		auto Recursive = Link->Synchronize(Mount);
		Check(
			!Recursive && Recursive.error().Code == SourceMountErrorCode::RecursiveMount && New &&
				!New->GetDestroyed(),
			"nested Instance models reject FileLink self-reference before publication"
		);

		auto DepthPath = TemporaryRoot / "Depth";
		for (int Index = 0; Index < 4; ++Index) DepthPath /= std::format("Level{}", Index);
		std::filesystem::create_directories(DepthPath);
		WriteFile(DepthPath / "deep.luau", "return true");
		SourceMountLimits DepthLimits;
		DepthLimits.TraversalDepth = 2;
		SourceMount DepthMount(Filesystem, DepthLimits);
		Link->SetPath("Depth");
		auto TooDeep = Link->Synchronize(DepthMount);
		Check(
			!TooDeep && TooDeep.error().Code == SourceMountErrorCode::TraversalDepthLimit,
			"SourceMount enforces its directory traversal depth limit"
		);

		std::filesystem::create_directories(TemporaryRoot / "Entries");
		for (int Index = 0; Index < 3; ++Index)
			WriteFile(TemporaryRoot / "Entries" / std::format("{}.txt", Index), "ignored");
		SourceMountLimits EntryLimits;
		EntryLimits.Entries = 2;
		SourceMount EntryMount(Filesystem, EntryLimits);
		Link->SetPath("Entries");
		auto TooManyEntries = Link->Synchronize(EntryMount);
		Check(
			!TooManyEntries && TooManyEntries.error().Code == SourceMountErrorCode::EntryLimit,
			"SourceMount bounds enumerated entries even when their types are not imported"
		);

		std::filesystem::create_directories(TemporaryRoot / "Objects");
		WriteFile(TemporaryRoot / "Objects" / "first.luau", "return 1");
		WriteFile(TemporaryRoot / "Objects" / "second.luau", "return 2");
		SourceMountLimits ObjectLimits;
		ObjectLimits.Objects = 1;
		SourceMount ObjectMount(Filesystem, ObjectLimits);
		Link->SetPath("Objects");
		auto TooManyObjects = Link->Synchronize(ObjectMount);
		Check(
			!TooManyObjects && TooManyObjects.error().Code == SourceMountErrorCode::ObjectLimit &&
				!Parent->FindFirstChild("first", false),
			"SourceMount bounds aggregate candidate objects without partial publication"
		);

		std::filesystem::create_directories(TemporaryRoot / "Bytes");
		WriteFile(TemporaryRoot / "Bytes" / "first.luau", "1234");
		WriteFile(TemporaryRoot / "Bytes" / "second.luau", "5678");
		SourceMountLimits ByteLimits;
		ByteLimits.AggregateBytes = 6;
		SourceMount ByteMount(Filesystem, ByteLimits);
		Link->SetPath("Bytes");
		auto TooManyBytes = Link->Synchronize(ByteMount);
		Check(
			!TooManyBytes && TooManyBytes.error().Code == SourceMountErrorCode::AggregateByteLimit,
			"SourceMount enforces aggregate imported byte limits"
		);
		SourceMountLimits FileLimits;
		FileLimits.FileBytes = 3;
		SourceMount FileMount(Filesystem, FileLimits);
		auto OversizedFile = Link->Synchronize(FileMount);
		Check(
			!OversizedFile && OversizedFile.error().Code == SourceMountErrorCode::FileSizeLimit,
			"SourceMount enforces individual source file size limits"
		);

		std::filesystem::create_directories(TemporaryRoot / "NestedDepth");
		auto ModelRoot = std::make_shared<Folder>();
		ModelRoot->SetArchivable(true);
		ModelRoot->SetName("ModelRoot");
		auto ModelMiddle = std::make_shared<Folder>();
		ModelMiddle->SetArchivable(true);
		ModelMiddle->SetName("ModelMiddle");
		ModelMiddle->SetParent(ModelRoot);
		auto ModelLeaf = std::make_shared<Folder>();
		ModelLeaf->SetArchivable(true);
		ModelLeaf->SetName("ModelLeaf");
		ModelLeaf->SetParent(ModelMiddle);
		WriteModel(TemporaryRoot / "NestedDepth" / "deep.instance.json", ModelRoot);
		SourceMountLimits NestedLimits;
		NestedLimits.NestedInstanceDepth = 2;
		SourceMount NestedMount(Filesystem, NestedLimits);
		Link->SetPath("NestedDepth");
		auto NestedTooDeep = Link->Synchronize(NestedMount);
		Check(
			!NestedTooDeep && NestedTooDeep.error().Code == SourceMountErrorCode::NestedInstanceDepthLimit,
			"SourceMount bounds recursion inside nested Instance JSON models"
		);

		SourceMountLimits PathLimits;
		PathLimits.PathBytes = 4;
		SourceMount PathMount(Filesystem, PathLimits);
		Link->SetPath("Source");
		auto LongPath = Link->Synchronize(PathMount);
		Check(
			!LongPath && LongPath.error().Code == SourceMountErrorCode::PathTooLong,
			"SourceMount enforces mount-relative path byte limits"
		);

		auto FinalRecovery = Link->Synchronize(Mount);
		Check(
			FinalRecovery && Parent->FindFirstChild("new", false),
			"RAII synchronization state resets after every prior failure path"
		);
	}

	void TestProjectCreationJsonNames() {
		using Json = nlohmann::ordered_json;
		using namespace gargantuan;
		const auto TemporaryRoot = std::filesystem::temp_directory_path() /
			("gargantuan-project-name-" + std::to_string(
				std::chrono::steady_clock::now().time_since_epoch().count()
			));
		struct TemporaryProjectCleanup {
			std::filesystem::path Root;
			~TemporaryProjectCleanup() { std::filesystem::remove_all(Root); }
		} Cleanup{TemporaryRoot};

		const std::vector<std::string> Names{
			"Ordinary Project",
			"Quoted \"Project\"",
			R"(Backslash\Project)",
			"Unicode \xE2\x98\x83",
			"Line\nTab\tControl\x01",
		};
		for (std::size_t Index = 0; Index < Names.size(); ++Index) {
			const auto CaseRoot = TemporaryRoot / std::to_string(Index);
			std::filesystem::create_directories(CaseRoot);
			DiskFilesystem Filesystem(CaseRoot);
			auto Created = Project::fromInit(&Filesystem, Names[Index]);
			const auto Contents = Filesystem.ReadFileToString(Created.InstanceFilePath);
			const auto Document = Json::parse(Contents, nullptr, false);
			Check(
				!Document.is_discarded() && Document.is_object() &&
					Document.value("Name", std::string{}) == Names[Index],
				"project creation JSON round-trips names through the canonical encoder"
			);
		}
	}

	void TestAuthoritativeTransactions() {
		using namespace gargantuan;
		auto World = std::make_shared<DataModel>();
		World->SetArchivable(true);
		auto FirstParent = std::make_shared<Folder>();
		FirstParent->SetArchivable(true);
		FirstParent->SetParent(World);
		auto SecondParent = std::make_shared<Folder>();
		SecondParent->SetArchivable(true);
		SecondParent->SetParent(World);
		auto Target = std::make_shared<Part>();
		Target->SetArchivable(true);
		Target->SetName("Before");
		Target->SetParent(FirstParent);
		const auto Scope = World->GetObjectId();
		const auto TargetId = Target->GetObjectId();
		auto &Journal = ChangeJournal::Get();
		auto Cursor = Journal.CreateCursor(Scope);
		MutationGateway Gateway;
		const auto StartingRevision = World->GetAuthoritativeRevision();

		auto Began = World->Transactions.Begin(*World, 41, "Grouped Edit", TransactionOrigin::Studio);
		Check(
			Began.Succeeded() && Began.Id.IsValid() && Began.StartingRevision == StartingRevision,
			"engine issues a nonzero project-local transaction identity"
		);
		auto Authority = MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, Began.Id, 41);
		Check(
			Gateway.Apply(UpdatePropertyCommand{TargetId, "Name", std::string("After")}, Authority).Succeeded() &&
				Gateway.Apply(UpdateAttributeCommand{TargetId, "Grouped", WireValue(7)}, Authority).Succeeded() &&
				Gateway.Apply(ReparentObjectCommand{TargetId, SecondParent->GetObjectId()}, Authority).Succeeded(),
			"current scalar, Attribute, and structural mutations participate in one explicit transaction"
		);
		Check(
			World->GetAuthoritativeRevision() == StartingRevision && Journal.Read(Cursor).Records.empty(),
			"open explicit transaction defers project revision and committed journal publication"
		);
		auto Committed = World->Transactions.Commit(*World, Began.Id, 41);
		Check(
			Committed.Succeeded() && Committed.ChangeCount == 3 &&
				World->GetAuthoritativeRevision() == StartingRevision + 1,
			"one grouped transaction advances the project revision exactly once"
		);
		auto Records = Journal.Read(Cursor);
		Check(
			Records.Records.size() == 3 && World->Transactions.GetCommitted().size() == 1 &&
				World->Transactions.GetCommitted().back()->Changes.size() == 3,
			"transaction commit publishes all journal records and one semantic history entry"
		);
		Check(
			World->Transactions.Commit(*World, Began.Id, 41).Status == TransactionStatus::NotFound,
			"committed transaction identity cannot be committed twice"
		);
		auto CreatedForIdentity = Gateway.Apply(
			CreateObjectCommand{SchemaId::FromNativeName("Engine", "Folder"), 1, FirstParent->GetObjectId(), "IdentityHistory"},
			MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
		);
		Check(CreatedForIdentity.Succeeded() && CreatedForIdentity.Object,
			"ObjectId restoration fixture creates an authoritative object");
		const auto HistoricalCreatedId = *CreatedForIdentity.Object;
		Check(Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded() &&
			!ObjectRegistry::Get().Lookup(HistoricalCreatedId),
			"Undo Create destroys the historical generation");
		auto ReusedSlotObject = std::make_shared<Folder>();
		ReusedSlotObject->SetArchivable(true);
		ReusedSlotObject->SetParent(FirstParent);
		Check(Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
			"Redo Create restores the captured semantic object");
		const auto RestoredCreatedId = World->Transactions.ResolveIdentity(HistoricalCreatedId);
		Check(RestoredCreatedId != HistoricalCreatedId && ObjectRegistry::Get().Lookup(RestoredCreatedId) &&
			!Gateway.Apply(DestroyObjectCommand{HistoricalCreatedId}, ScriptSecurityContext::CoreTrusted()).Succeeded(),
			"Redo Create allocates a fresh identity and the stale generation cannot affect it after slot reuse");
		Check(Gateway.Apply(DestroyObjectCommand{RestoredCreatedId},
			MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)).Succeeded() &&
			Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
			"identity alias chain fixture restores a later Delete of a previously restored Create");
		const auto TwiceRestoredCreatedId = World->Transactions.ResolveIdentity(HistoricalCreatedId);
		Check(TwiceRestoredCreatedId != RestoredCreatedId &&
			Gateway.Apply(UpdatePropertyCommand{TwiceRestoredCreatedId, "Name", std::string("AliasBranch")},
				MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)).Succeeded() &&
			World->Transactions.ResolveIdentity(HistoricalCreatedId) == TwiceRestoredCreatedId,
			"redo-branch truncation flattens retained identity aliases onto the current generation");

		const auto NoOpRevision = World->GetAuthoritativeRevision();
		const auto HistoryBeforeNoOp = World->Transactions.GetCommitted().size();
		auto NoOp = World->Transactions.Begin(*World, 41, "No-op", TransactionOrigin::Studio);
		auto NoOpAuthority = MutationAuthorityContext::Studio(
			ScriptSecurityContext::StudioCoreUi(), Scope, NoOp.Id, 41
		);
		Check(
			Gateway.Apply(UpdatePropertyCommand{TargetId, "Name", std::string("After")}, NoOpAuthority).Succeeded(),
			"explicit transaction accepts a validated no-op mutation"
		);
		auto NoOpCommit = World->Transactions.Commit(*World, NoOp.Id, 41);
		Check(
			NoOpCommit.Status == TransactionStatus::NoChanges && World->GetAuthoritativeRevision() == NoOpRevision &&
				World->Transactions.GetCommitted().size() == HistoryBeforeNoOp,
			"no-op transaction creates no history and advances no revision"
		);

		auto Owned = World->Transactions.Begin(*World, 41, "Owner Guard", TransactionOrigin::Studio);
		Check(
			World->Transactions.Commit(*World, Owned.Id, 99).Status == TransactionStatus::WrongOwner &&
				World->Transactions.Commit(*World, Owned.Id, 41).Status == TransactionStatus::NoChanges,
			"another session cannot commit an engine-issued transaction identity"
		);
		auto Expiring = World->Transactions.Begin(*World, 41, "Lifetime Guard", TransactionOrigin::Studio);
		Check(
			World->Transactions
						.ExpireOwner(*World, 41, std::chrono::steady_clock::now() + MaximumOpenTransactionLifetime)
						.Status == TransactionStatus::NoChanges &&
				!World->Transactions.IsOpen(Expiring.Id, 41),
			"bounded transaction lifetime terminates an abandoned empty group"
		);
		const auto ExpiringRevision = World->GetAuthoritativeRevision();
		auto ChangedExpiry = World->Transactions.Begin(*World, 41, "Changed Lifetime Guard", TransactionOrigin::Studio);
		auto ChangedExpiryAuthority = MutationAuthorityContext::Studio(
			ScriptSecurityContext::StudioCoreUi(), Scope, ChangedExpiry.Id, 41
		);
		Check(
			Gateway
				.Apply(UpdatePropertyCommand{TargetId, "Name", std::string("Expired Change")}, ChangedExpiryAuthority)
				.Succeeded(),
			"changed lifetime setup mutation succeeds"
		);
		auto ExpiredCommit = World->Transactions.ExpireOwner(
			*World, 41, std::chrono::steady_clock::now() + MaximumOpenTransactionLifetime
		);
		Check(
			ExpiredCommit.Status == TransactionStatus::Success &&
				World->GetAuthoritativeRevision() == ExpiringRevision + 1 &&
				!World->Transactions.IsOpen(ChangedExpiry.Id, 41),
			"expired commit-only grouping commits already-applied changes instead of implying rollback"
		);

		const auto RejectedRevision = World->GetAuthoritativeRevision();
		auto RejectedGroup = World->Transactions.Begin(*World, 41, "Rejected Later Change", TransactionOrigin::Studio);
		auto RejectedAuthority = MutationAuthorityContext::Studio(
			ScriptSecurityContext::StudioCoreUi(), Scope, RejectedGroup.Id, 41
		);
		Check(
			Gateway.Apply(
					   UpdatePropertyCommand{TargetId, "Name", std::string("Valid Before Rejection")}, RejectedAuthority
			)
					.Succeeded() &&
				!Gateway
					 .Apply(
						 UpdatePropertyCommand{TargetId, "MissingProperty", std::string("Rejected")}, RejectedAuthority
					 )
					 .Succeeded(),
			"a rejected later mutation leaves the explicit commit-only group open and deterministic"
		);
		auto RejectedCommit = World->Transactions.Commit(*World, RejectedGroup.Id, 41);
		Check(
			RejectedCommit.Status == TransactionStatus::Success && RejectedCommit.ChangeCount == 1 &&
				World->GetAuthoritativeRevision() == RejectedRevision + 1,
			"only successful changes enter and advance a commit-only transaction"
		);

		const auto ImplicitStart = World->GetAuthoritativeRevision();
		Check(
			Gateway.Apply(
					   UpdatePropertyCommand{TargetId, "Name", std::string("Implicit")},
					   MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
			)
					.Succeeded() &&
				World->GetAuthoritativeRevision() == ImplicitStart + 1 &&
				World->Transactions.GetCommitted().back()->Label == "Set Name",
			"one-shot Studio mutation creates and commits one implicit transaction"
		);
		const auto BeforeHistoryExecution = World->GetAuthoritativeRevision();
		auto UndoImplicit = Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi());
		auto RedoImplicit = Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi());
		Check(UndoImplicit.Succeeded() && RedoImplicit.Succeeded() && Target->GetName() == "Implicit" &&
			World->GetAuthoritativeRevision() == BeforeHistoryExecution + 2 &&
			World->Transactions.GetStatus().CanUndo && !World->Transactions.GetStatus().CanRedo,
			"authoritative property Undo and Redo move the cursor and each advance monotonic revision once");
		Check(Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
			"branch-invalidation fixture moves behind the newest transaction");
		Check(Gateway.Apply(
			UpdatePropertyCommand{TargetId, "Name", std::string("Divergent")},
			MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
		).Succeeded() && !World->Transactions.GetStatus().CanRedo &&
			Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi()).Status == TransactionStatus::NothingToRedo,
			"new persistent authoring after Undo deterministically truncates the redo branch");

		for (std::size_t Index = 0; Index < MaximumRetainedTransactions + 4; ++Index)
			Check(
				Gateway
					.Apply(
						UpdatePropertyCommand{TargetId, "Name", std::string("Eviction-") + std::to_string(Index)},
						MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
					)
					.Succeeded(),
				"bounded history setup mutation succeeds"
			);
		Check(
			World->Transactions.GetCommitted().size() == MaximumRetainedTransactions &&
				World->Transactions.GetRetainedBytes() <= MaximumRetainedTransactionBytes,
			"history evicts oldest entries deterministically at the exact count bound"
		);
		for (std::size_t Index = 0; Index < 50; ++Index)
			Check(Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
				"bounded cursor stress Undo succeeds");
		for (std::size_t Index = 0; Index < 25; ++Index)
			Check(Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
				"bounded cursor stress Redo succeeds");
		Check(Gateway.Apply(
			UpdatePropertyCommand{TargetId, "Name", std::string("Stress-Divergence")},
			MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
		).Succeeded() && !World->Transactions.GetStatus().CanRedo &&
			World->Transactions.GetStatus().Cursor == World->Transactions.GetStatus().RetainedCount,
			"100-plus transaction stress preserves the cursor through Undo, Redo, branch truncation, and eviction");

		PropertyTransactionChange AggregatePrototype{
			TargetId,
			SchemaId::FromNativeName("Engine", "Instance"),
			1,
			"Name",
			WireValue(std::string(192, 'a')),
			WireValue(std::string(192, 'b')),
		};
		const auto AggregateChangeBytes = EstimateTransactionChangeBytes(AggregatePrototype);
		AuthoritativeTransactionHistory AggregateHistory(16, AggregateChangeBytes * 2);
		TransactionId FirstAggregateId;
		for (std::size_t Index = 0; Index < 3; ++Index) {
			auto Aggregate = AggregateHistory.Begin(
				*World, 73, "Aggregate Bound", TransactionOrigin::InternalAuthoring
			);
			if (Index == 0) FirstAggregateId = Aggregate.Id;
			AggregateHistory.RecordMutation(Aggregate.Id, 73, AggregatePrototype, {});
			Check(
				AggregateHistory.Commit(*World, Aggregate.Id, 73).Succeeded(),
				"aggregate history fixture commits a bounded semantic record"
			);
		}
		Check(
			AggregateHistory.GetCommitted().size() == 2 &&
				AggregateHistory.GetCommitted().front()->Id != FirstAggregateId &&
				AggregateHistory.GetRetainedBytes() == AggregateChangeBytes * 2,
			"aggregate byte bound independently evicts the oldest transaction exactly"
		);

		auto DeleteRoot = std::make_shared<Folder>();
		DeleteRoot->SetArchivable(true);
		DeleteRoot->SetParent(FirstParent);
		auto DeleteChild = std::make_shared<Folder>();
		DeleteChild->SetArchivable(true);
		DeleteChild->SetParent(DeleteRoot);
		DeleteChild->ApplyAttributeMutation(
			"State", WireValue(std::string("retained")), ScriptSecurityContext::CoreTrusted()
		);
		World->Tags.Add(Scope, DeleteChild->GetObjectId(), "HistoryTag", ScriptSecurityContext::CoreTrusted());
		const auto DeleteStarted = std::chrono::steady_clock::now();
		Check(
			Gateway
				.Apply(
					DestroyObjectCommand{DeleteRoot->GetObjectId()},
					MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
				)
				.Succeeded(),
			"bounded subtree delete commits through an implicit transaction"
		);
		const auto DeleteElapsed =
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - DeleteStarted).count();
		const auto &DeleteRecord = *World->Transactions.GetCommitted().back();
		const auto *DeleteChange = std::get_if<SubtreeTransactionChange>(&DeleteRecord.Changes.front());
		Check(
			DeleteChange && DeleteChange->Kind == SubtreeTransactionKind::Destroy &&
				DeleteChange->Objects.size() == 2 &&
				DeleteChange->PersistentSnapshot.find("HistoryTag") != std::string::npos &&
				DeleteChange->PersistentSnapshot.find("retained") != std::string::npos,
			"delete history owns a bounded persistent subtree snapshot and stable destroyed identities"
		);

		const auto CustomClassId = SchemaId::FromCustomClassName("Game", "CombatFolder");
		const auto ExtensionId = SchemaId::FromExtensionName("Game.Data", "FolderProperties");
		double UndoDuplicateElapsed = 0.0;
		double RedoDuplicateElapsed = 0.0;
		double UndoDeleteElapsed = 0.0;
		double RedoDeleteElapsed = 0.0;
		auto CustomSource = InstanceClassRegistry::ConstructByName("Game.CombatFolder");
		Check(CustomSource != nullptr, "transaction duplicate fixture constructs the active custom class");
		if (CustomSource) {
			CustomSource->SetArchivable(true);
			CustomSource->SetName("TransactionCustomSource");
			CustomSource->SetParent(FirstParent);
			Check(
				CustomSource->ApplyPropertyMutation(
					"Health", 73, Enums::Permission::None, ScriptSecurityContext::CoreTrusted()
				) == MutationStatus::Success &&
					CustomSource->ApplyAttributeMutation(
						"HistoryAttribute",
						WireValue(std::string("attribute-state")),
						ScriptSecurityContext::CoreTrusted()
					) == MutationStatus::Success &&
					CustomSource->ApplyExtensionPropertyMutation(
						ExtensionId,
						1,
						"Label",
						WireValue(std::string("extension-state")),
						ScriptSecurityContext::CoreTrusted()
					) == MutationStatus::Success,
				"transaction duplicate fixture establishes custom, Attribute, and extension state"
			);
			World->Tags.Add(
				Scope, CustomSource->GetObjectId(), "transaction-tag", ScriptSecurityContext::CoreTrusted()
			);
			auto CustomChild = std::make_shared<Folder>();
			CustomChild->SetArchivable(true);
			CustomChild->SetName("TransactionCustomChild");
			CustomChild->SetParent(CustomSource);
			const auto SourceId = CustomSource->GetObjectId();
			const auto ChildId = CustomChild->GetObjectId();
			auto Duplicated = Gateway.Apply(
				DuplicateObjectCommand{SourceId},
				MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)
			);
			const auto &DuplicateRecord = *World->Transactions.GetCommitted().back();
			const auto *DuplicateChange = std::get_if<SubtreeTransactionChange>(&DuplicateRecord.Changes.front());
			Check(
				Duplicated.Succeeded() && Duplicated.Object && *Duplicated.Object != SourceId && DuplicateChange &&
					DuplicateChange->Kind == SubtreeTransactionKind::Duplicate &&
					DuplicateChange->Objects.size() == 2 &&
					std::ranges::none_of(
						DuplicateChange->Objects, [&](ObjectId Id) { return Id == SourceId || Id == ChildId; }
					) &&
					DuplicateChange->PersistentSnapshot.find(CustomClassId.ToString()) != std::string::npos &&
					DuplicateChange->PersistentSnapshot.find("attribute-state") != std::string::npos &&
					DuplicateChange->PersistentSnapshot.find("transaction-tag") != std::string::npos &&
					DuplicateChange->PersistentSnapshot.find("extension-state") != std::string::npos &&
					DuplicateChange->PersistentSnapshot.find("TransactionCustomChild") != std::string::npos,
				"duplicate history captures fresh subtree identities plus custom, extension, Attribute, Tag, and "
				"descendant state"
			);
			if (DuplicateChange && Duplicated.Object) {
				const auto HistoricalDuplicate = *Duplicated.Object;
				const auto UndoDuplicateStarted = std::chrono::steady_clock::now();
				const auto UndoDuplicateResult = Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi());
				UndoDuplicateElapsed = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - UndoDuplicateStarted).count();
				Check(UndoDuplicateResult.Succeeded() &&
					!ObjectRegistry::Get().Lookup(HistoricalDuplicate),
					"Undo Duplicate destroys the captured duplicate generation");
				CustomSource->Destroy();
				const auto RedoDuplicateStarted = std::chrono::steady_clock::now();
				const auto RedoDuplicateResult = Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi());
				RedoDuplicateElapsed = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - RedoDuplicateStarted).count();
				Check(RedoDuplicateResult.Succeeded(),
					"Redo Duplicate restores captured state without depending on the source object");
				const auto RestoredId = World->Transactions.ResolveIdentity(HistoricalDuplicate);
				auto Restored = ObjectRegistry::Get().Lookup(RestoredId);
				Check(Restored && RestoredId != HistoricalDuplicate && Restored->FindFirstChild("TransactionCustomChild", false) &&
					Restored->ReadPropertyWireValue("Health") == std::optional<WireValue>(73) &&
					Restored->GetAttributeValue("HistoryAttribute", ScriptSecurityContext::CoreTrusted()) ==
						std::optional<WireValue>(std::string("attribute-state")) &&
					World->Tags.Has(Scope, RestoredId, "transaction-tag", ScriptSecurityContext::CoreTrusted()) &&
					Restored->GetExtensionPropertyValue(ExtensionId, "Label", ScriptSecurityContext::CoreTrusted()) ==
						WireValue(std::string("extension-state")),
					"Redo Duplicate allocates fresh identities and restores descendants, Attributes, Tags, extensions, and custom state");
				Check(Gateway.Apply(DestroyObjectCommand{RestoredId},
					MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)).Succeeded(),
					"Delete restoration performance fixture destroys the restored custom subtree");
				const auto UndoDeleteStarted = std::chrono::steady_clock::now();
				const auto UndoDeleteResult = Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi());
				UndoDeleteElapsed = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - UndoDeleteStarted).count();
				const auto RedoDeleteStarted = std::chrono::steady_clock::now();
				const auto RedoDeleteResult = Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi());
				RedoDeleteElapsed = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - RedoDeleteStarted).count();
				Check(UndoDeleteResult.Succeeded() && RedoDeleteResult.Succeeded(),
					"small custom subtree Delete Undo/Redo performance cycle succeeds");
			}
		}

		auto MissingParent = std::make_shared<Folder>();
		MissingParent->SetArchivable(true);
		MissingParent->SetParent(World);
		auto StableParent = std::make_shared<Folder>();
		StableParent->SetArchivable(true);
		StableParent->SetParent(World);
		auto AtomicTarget = std::make_shared<Folder>();
		AtomicTarget->SetArchivable(true);
		AtomicTarget->SetParent(MissingParent);
		Check(Gateway.Apply(ReparentObjectCommand{AtomicTarget->GetObjectId(), StableParent->GetObjectId()},
			MutationAuthorityContext::Studio(ScriptSecurityContext::StudioCoreUi(), Scope, std::nullopt, 41)).Succeeded(),
			"failed-history atomicity fixture commits a reparent transaction");
		MissingParent->Destroy();
		const auto FailedUndoRevision = World->GetAuthoritativeRevision();
		const auto FailedUndoStatus = World->Transactions.GetStatus();
		auto FailedUndo = Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi());
		Check(FailedUndo.Status == TransactionStatus::ExecutionFailed &&
			World->GetAuthoritativeRevision() == FailedUndoRevision &&
			World->Transactions.GetStatus().Cursor == FailedUndoStatus.Cursor &&
			AtomicTarget->GetParent() && *AtomicTarget->GetParent() == StableParent,
			"incompatible Reparent Undo fails before mutation with cursor, revision, and hierarchy unchanged");

		auto MeasurePropertyEdits = [&](std::size_t Count, bool Explicit) {
			const auto Started = std::chrono::steady_clock::now();
			std::optional<TransactionResult> Group;
			if (Explicit)
				Group = World->Transactions.Begin(*World, 41, "Performance Sanity", TransactionOrigin::Studio);
			for (std::size_t Index = 0; Index < Count; ++Index) {
				auto PerformanceAuthority = MutationAuthorityContext::Studio(
					ScriptSecurityContext::StudioCoreUi(), Scope, Group ? std::optional(Group->Id) : std::nullopt, 41
				);
				Check(
					Gateway
						.Apply(
							UpdatePropertyCommand{
								TargetId,
								"Name",
								std::string("Performance-") + std::to_string(Count) + "-" + std::to_string(Index)
							},
							PerformanceAuthority
						)
						.Succeeded(),
					"transaction performance sanity mutation succeeds"
				);
			}
			if (Group)
				Check(
					World->Transactions.Commit(*World, Group->Id, 41).Succeeded(),
					"transaction performance sanity group commits"
				);
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Started).count();
		};
		const auto SinglePropertyElapsed = MeasurePropertyEdits(1, false);
		const auto TenPropertyElapsed = MeasurePropertyEdits(10, true);
		const auto HundredPropertyElapsed = MeasurePropertyEdits(100, true);
		const auto UndoHundredStarted = std::chrono::steady_clock::now();
		Check(Gateway.Undo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
			"100-change transaction performance Undo succeeds");
		const auto UndoHundredElapsed = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - UndoHundredStarted).count();
		const auto RedoHundredStarted = std::chrono::steady_clock::now();
		Check(Gateway.Redo(*World, ScriptSecurityContext::StudioCoreUi()).Succeeded(),
			"100-change transaction performance Redo succeeds");
		const auto RedoHundredElapsed = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - RedoHundredStarted).count();
		std::cout << "METRIC transaction_single_property_ms " << SinglePropertyElapsed << '\n'
				  << "METRIC transaction_explicit_10_ms " << TenPropertyElapsed << '\n'
				  << "METRIC transaction_explicit_100_ms " << HundredPropertyElapsed << '\n'
				  << "METRIC transaction_delete_subtree_2_ms " << DeleteElapsed << '\n'
				  << "METRIC undo_property_transaction_100_ms " << UndoHundredElapsed << '\n'
				  << "METRIC redo_property_transaction_100_ms " << RedoHundredElapsed << '\n';
		std::cout << "METRIC undo_duplicate_subtree_2_ms " << UndoDuplicateElapsed << '\n'
				  << "METRIC redo_duplicate_subtree_2_ms " << RedoDuplicateElapsed << '\n'
				  << "METRIC undo_delete_subtree_2_ms " << UndoDeleteElapsed << '\n'
				  << "METRIC redo_delete_subtree_2_ms " << RedoDeleteElapsed << '\n';
	}

	void TestProjectRevisionPersistence() {
		using namespace gargantuan;
		const auto TemporaryRoot = std::filesystem::temp_directory_path() /
			("gargantuan-project-revision-" + std::to_string(
				std::chrono::steady_clock::now().time_since_epoch().count()
			));
		struct TemporaryProjectCleanup {
			std::filesystem::path Root;
			~TemporaryProjectCleanup() { std::filesystem::remove_all(Root); }
		} Cleanup{TemporaryRoot};
		std::filesystem::create_directories(TemporaryRoot);
		DiskFilesystem Filesystem(TemporaryRoot);
		auto ProjectState = Project::fromInit(&Filesystem, "RevisionWorld");
		auto World = ProjectState.DeserializeGame();
		World->InitializeLoadedProjectRevision();
		Check(
			World->GetAuthoritativeRevision() == DataModel::InitialProjectRevision &&
				World->Filesystem == &Filesystem && World->Root == TemporaryRoot,
			"loaded projects initialize revision and retain their explicit project filesystem/root ownership"
		);

		for (int Revision = 2; Revision <= 10; ++Revision)
			World->SetName("Revision" + std::to_string(Revision));
		Check(World->GetAuthoritativeRevision() == 10,
			"saved reflected mutations advance the project revision monotonically");
		auto Captured = ProjectState.CaptureGame(World, World->GetAuthoritativeRevision());
		ProjectState.PersistGameAtomically(Captured, [&] { World->SetName("Revision11"); });
		Check(Captured.Revision == 10 && World->GetAuthoritativeRevision() == 11,
			"mutation during persistence leaves the exact saved revision behind the authoritative revision");
		auto PersistedWorld = ProjectState.DeserializeGame();
		Check(PersistedWorld->GetName() == "Revision10" && World->GetName() == "Revision11",
			"the persistence snapshot is coherent and excludes a later mutation");

		const auto Original = Filesystem.ReadFileToString(ProjectState.InstanceFilePath);
		bool FailedBeforeReplace = false;
		try {
			auto FailureSnapshot = ProjectState.CaptureGame(World, World->GetAuthoritativeRevision());
			ProjectState.PersistGameAtomically(FailureSnapshot, [] {
				throw std::runtime_error("deterministic pre-replacement failure");
			});
		} catch (const std::runtime_error &) {
			FailedBeforeReplace = true;
		}
		Check(FailedBeforeReplace && Filesystem.ReadFileToString(ProjectState.InstanceFilePath) == Original,
			"failure before atomic replacement preserves the prior valid project file");
	}

	void TestEditorHostPropertyBatch() {
		using namespace gargantuan;
		using Json = nlohmann::ordered_json;
		const auto Root = std::filesystem::temp_directory_path() /
			("gargantuan-property-batch-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		struct Cleanup {
			std::filesystem::path Root;
			~Cleanup() { std::error_code Error; std::filesystem::remove_all(Root, Error); }
		} CleanupValue{Root};
		std::filesystem::create_directories(Root / ".gargantuan");
		auto Node = [](const std::string &Name, const std::string &Class, Json Children) {
			return Json{{"Name", Name}, {"ClassName", Class}, {"ClassSchemaId", SchemaId::FromNativeName("Engine", Class).ToString()},
				{"ClassDefinitionVersion", 1}, {"Properties", Json::object()}, {"Attributes", Json::object()},
				{"Extensions", Json::array()}, {"CustomProperties", Json::array()}, {"Tags", Json::array()}, {"Children", Children}};
		};
		Json Children = Json::array();
		for (std::size_t Index = 0; Index < 256; ++Index) Children.push_back(Node("Part" + std::to_string(Index), "Part", Json::array()));
		Children.push_back(Node("BatchFrame", "Frame", Json::array()));
		Children.push_back(Node("BatchScript", "ModuleScript", Json::array()));
		Children.push_back(Node("BatchWeld", "WeldConstraint", Json::array()));
		auto Document = Node("BatchWorld", "DataModel", Json::array({Node("Workspace", "Workspace", std::move(Children))}));
		Document["Version"] = 4;
		std::ofstream(Root / ".gargantuan" / "project.instance.json", std::ios::binary) << Document.dump();
		EditorHost Host("batch-token");
		auto Envelope = [](std::string Method, Json Params, std::string Token = "batch-token") {
			return Json{{"Version", 1}, {"RequestId", "batch\"\\request"}, {"SessionToken", Token},
				{"Method", Method}, {"Params", std::move(Params)}};
		};
		auto Call = [&](std::string Method, Json Params) {
			return Json::parse(Host.HandleRequest(Envelope(std::move(Method), std::move(Params)).dump()));
		};
		auto Handshake = Call("Handshake", Json::object());
		Check(Handshake["Result"]["ProtocolVersion"] == 1 && Handshake["Result"]["PropertyBatchVersion"] == 1 &&
			std::ranges::find(Handshake["Result"]["Capabilities"], "SetPropertyBatch") != Handshake["Result"]["Capabilities"].end(),
			"batch capability is additive to protocol 1");
		Check(Call("OpenProject", {{"Root", Root.string()}})["Ok"].get<bool>(), "batch fixture opens through EditorHost");
		auto SnapshotResponse = Call("GetSnapshot", Json::object());
		const auto Scope = SnapshotResponse["Result"]["Snapshot"]["Cursor"]["Scope"];
		const auto ScopeId = JsonCodec::DecodeObjectId(Scope);
		auto World = ScopeId ? std::dynamic_pointer_cast<DataModel>(ObjectRegistry::Get().Lookup(ScopeId->ToObjectId())) : nullptr;
		Check(World != nullptr, "batch snapshot identifies its live world");
		if (!World) return;
		std::vector<std::shared_ptr<Instance>> Parts;
		for (std::size_t Index = 0; Index < 256; ++Index) Parts.push_back(World->FindFirstChild("Part" + std::to_string(Index), true));
		auto FrameObject = World->FindFirstChild("BatchFrame", true);
		auto ScriptObject = World->FindFirstChild("BatchScript", true);
		auto WeldObject = World->FindFirstChild("BatchWeld", true);
		auto Write = [](const std::shared_ptr<Instance> &Object, const std::string &Name, const WireValue &Value) {
			const auto *Property = Object->FindProperty(Name);
			return Json{{"Object", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Object->GetObjectId()))},
				{"DeclaringClassSchemaId", Property->DeclaringSchemaId.ToString()},
				{"DeclaringDefinitionVersion", Property->DeclaringDefinitionVersion}, {"Property", Name},
				{"Value", JsonCodec::EncodeWireValue(Value)}};
		};
		auto Params = [&](Json Writes) {
			return Json{{"PropertyBatchVersion", 1}, {"Scope", Scope},
				{"ExpectedRevision", World->GetAuthoritativeRevision()}, {"Writes", std::move(Writes)}};
		};
		auto Batch = [&](Json Writes) { return Call("SetPropertyBatch", Params(std::move(Writes))); };
		auto Schema = Call("GetSchema", Json::object());
		Check(Schema["Result"]["SchemaDiscoveryVersion"] == 6, "legacy discovery retains batch metadata in version 6");
		std::size_t Advertised = 0;
		for (const auto &Definition : Schema["Result"]["Definitions"]) {
			if (!Definition.contains("Properties")) continue;
			for (const auto &Property : Definition["Properties"]) {
				const auto Name = Property["Name"].get<std::string>();
				if (Property["AtomicBatchWritable"].get<bool>()) {
					++Advertised;
					Check(Name != "Source" && Property["DataType"] != "ObjectReference", "batch discovery excludes source and references");
				}
				if (Definition["CanonicalName"] == "Engine.BasePart" && Name == "Position")
					Check(!Property["AtomicBatchWritable"].get<bool>(), "override setter is not batch advertised");
				if ((Definition["CanonicalName"] == "Engine.Instance" && Name == "Name") ||
					(Definition["CanonicalName"] == "Engine.Part" && Name == "Shape"))
					Check(Property["AtomicBatchWritable"].get<bool>(), "generated string and enum properties are batch advertised");
			}
		}
		Check(Advertised > 0, "schema advertises generated prepared-safe properties");
		auto State = [&] {
			return std::tuple{SerializeSnapshot(CaptureSnapshot(World)), World->GetAuthoritativeRevision(),
				World->Transactions.GetCommitted(), World->Transactions.GetStatus().Cursor,
				World->Transactions.GetRetainedBytes(), ChangeJournal::Get().CreateCursor(World->GetObjectId()).NextSequence};
		};
		auto Reject = [&](Json Parameters, std::string_view Code, std::string Token = "batch-token") {
			const auto Before = State();
			const auto Response = Json::parse(Host.HandleRequest(Envelope("SetPropertyBatch", std::move(Parameters), Token).dump()));
			Check(!Response["Ok"].get<bool>() && Response["Error"]["Code"].get<std::string>() == Code,
				("batch rejection has stable category: " + std::string(Code) + " " + Response.dump()).c_str());
			Check(State() == Before, "rejected batch preserves snapshot, revision, history, and journal");
		};
		const auto Rename = Write(Parts[0], "Name", std::string("Renamed"));
		const auto BeforeBadEnvelope = State();
		auto BadEnvelope = Envelope("SetPropertyBatch", Params(Json::array({Rename})));
		BadEnvelope["Version"] = (std::uint64_t{1} << 32) + 1;
		const auto BadVersion = Json::parse(Host.HandleRequest(BadEnvelope.dump()));
		Check(!BadVersion["Ok"].get<bool>() && BadVersion["Error"]["Code"] == "MalformedRequest" && State() == BeforeBadEnvelope,
			"protocol version cannot wrap to version 1");
		auto Invalid = Params(Json::array({Rename}));
		Invalid["ExpectedRevision"] = World->GetAuthoritativeRevision() + 1;
		Reject(Invalid, "Conflict");
		Invalid = Params(Json::array({Rename})); Invalid["PropertyBatchVersion"] = 2;
		Reject(Invalid, "UnsupportedCapabilityVersion");
		Invalid.erase("PropertyBatchVersion"); Reject(Invalid, "MalformedRequest");
		Invalid = Params(Json::array({Rename})); Invalid.erase("ExpectedRevision"); Reject(Invalid, "MalformedRequest");
		Reject(Params(Json::array({Rename})), "Unauthorized", "previous-launch-token");
		Reject(Params(Json::array()), "MalformedRequest");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"] = 256; Reject(Invalid, "MalformedRequest");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["Property"] = std::string(257, 'p'); Reject(Invalid, "MalformedRequest");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["DeclaringClassSchemaId"] = "invalid"; Reject(Invalid, "MalformedRequest");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["DeclaringDefinitionVersion"] = std::uint64_t{1} << 32; Reject(Invalid, "MalformedRequest");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["DeclaringDefinitionVersion"] = 2; Reject(Invalid, "StaleSchema");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["DeclaringClassSchemaId"] = SchemaId::FromNativeName("Engine", "Part").ToString(); Reject(Invalid, "StaleSchema");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["Property"] = "MissingProperty"; Reject(Invalid, "StaleSchema");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["Object"] = "not-an-object-id"; Reject(Invalid, "MalformedRequest");
		auto Stale = std::make_shared<Part>(); Stale->SetParent(World);
		auto StaleWrite = Write(Stale, "Name", std::string("stale")); Stale->Destroy();
		auto Replacement = std::make_shared<Part>(); Replacement->SetParent(World);
		Reject(Params(Json::array({Rename, StaleWrite})), "StaleObject");
		Replacement->Destroy();
		Reject(Params(Json::array({Rename, Rename})), "DuplicateWrite");
		Reject(Params(Json::array({Rename, Write(Parts[0], "Name", std::string("conflict"))})), "DuplicateWrite");
		Reject(Params(Json::array({Rename, Write(Parts[1], "Transparency", WireFloat{2.0f})})), "ValidationFailed");
		Reject(Params(Json::array({Rename, Write(Parts[1], "Name", WireFloat{1.0f})})), "ValidationFailed");
		Reject(Params(Json::array({Rename, Write(Parts[1], "Shape", WireEnumItem{"PartType", "Missing"})})), "ValidationFailed");
		Reject(Params(Json::array({Write(Parts[0], "Destroyed", false)})), "ReadOnly");
		Reject(Params(Json::array({Write(Parts[0], "Position", WireVector3{1, 2, 3})})), "UnsupportedProperty");
		Reject(Params(Json::array({Write(ScriptObject, "Source", std::string("return 1"))})), "UnsupportedProperty");
		Reject(Params(Json::array({Write(WeldObject, "Part0", std::monostate{})})), "UnsupportedProperty");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["Value"] = {{"Type", "Vector3"}, {"Value", {1, 2}}}; Reject(Invalid, "ValidationFailed");
		Invalid = Params(Json::array({Rename})); Invalid["Writes"][0]["Value"] = {{"Type", "String"}, {"Value", std::string(65537, 's')}}; Reject(Invalid, "MalformedRequest");
		Json Maximum = Json::array();
		for (const auto &PartObject : Parts) Maximum.push_back(Write(PartObject, "Transparency", WireFloat{0.25f}));
		auto TooMany = Maximum; TooMany.push_back(Rename);
		Reject(Params(TooMany), "ResourceLimit");
		Json Large = Json::array();
		for (std::size_t Index = 0; Index < 17; ++Index) Large.push_back(Write(Parts[Index], "Name", std::string(65536, 's')));
		Check(Envelope("SetPropertyBatch", Params(Large)).dump().size() > EditorHostMaximumRequestBytes, "oversize fixture exceeds framing limit");
		Reject(Params(Large), "MalformedRequest");
		// The coordinator's conservative escaped-byte budget can be stricter than
		// the actual envelope; it still rejects the entire request before mutation.
		Large = Json::array();
		for (std::size_t Index = 0; Index < 16; ++Index) Large.push_back(Write(Parts[Index], "Name", std::string(64700, 's')));
		Check(Envelope("SetPropertyBatch", Params(Large)).dump().size() <= EditorHostMaximumRequestBytes, "resource budget fixture fits framing limit");
		Reject(Params(Large), "ResourceLimit");
		const auto Open = Call("BeginTransaction", {{"Label", "Existing group"}});
		Check(Open["Ok"].get<bool>(), "ordinary transaction opens before batch denial");
		Reject(Params(Json::array({Rename})), "TransactionOpen");
		Check(Call("CommitTransaction", {{"TransactionId", Open["Result"]["TransactionId"]}})["Ok"].get<bool>(), "ordinary empty group still commits normally");
		EditorHost Restricted("restricted", {ScriptExecutionDomain::Studio, ScriptCapabilitySet{ScriptCapability::ReadDataModel}});
		const auto RestrictedResult = Json::parse(Restricted.HandleRequest(Envelope("SetPropertyBatch", Params(Json::array({Rename})), "restricted").dump()));
		Check(!RestrictedResult["Ok"].get<bool>() && RestrictedResult["Error"]["Code"] == "Unauthorized", "batch requires authoring capability");
		const auto BeforeSingle = World->GetAuthoritativeRevision();
		auto Single = Batch(Json::array({Rename}));
		Check(Single["Ok"].get<bool>() && Single["RequestId"] == "batch\"\\request" &&
			Single["Result"]["StartingRevision"] == BeforeSingle && Single["Result"]["ResultingRevision"] == BeforeSingle + 1 &&
			Single["Result"]["ChangedWriteCount"] == 1 && Single["Result"]["TransactionId"].is_string(), "single batch returns authoritative whole-action result");
		const auto BeforeNoOp = State();
		const auto NoOp = Batch(Json::array({Rename}));
		Check(NoOp["Ok"].get<bool>() && NoOp["Result"]["ChangedWriteCount"] == 0 && NoOp["Result"]["TransactionId"].is_null() &&
			NoOp["Result"]["StartingRevision"] == NoOp["Result"]["ResultingRevision"] && State() == BeforeNoOp, "complete no-op preserves revision, history, and journal");
		const auto HistoryBefore = World->Transactions.GetCommitted().size();
		const auto RevisionBefore = World->GetAuthoritativeRevision();
		const auto CursorBefore = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		auto Replica = InProcessReplicationSession::Start(World);
		Check(Replica.Succeeded(), "batch replication baseline loads");
		std::size_t ObserverCalls = 0;
		Parts[0]->GetPropertyChangedSignal("Transparency")->Connect([&](std::monostate) {
			++ObserverCalls;
			const auto FirstValue = Parts[0]->ReadPropertyWireValue("Transparency");
			for (const auto &PartObject : Parts)
				Check(PartObject->ReadPropertyWireValue("Transparency") == FirstValue, "first observer sees the entire batch, Undo, or Redo");
			Check(World->GetAuthoritativeRevision() > RevisionBefore, "observer sees committed revision");
		});
		const auto MaxResult = Batch(Maximum);
		Check(MaxResult["Ok"].get<bool>() && MaxResult["Result"]["ChangedWriteCount"] == 256 &&
			World->GetAuthoritativeRevision() == RevisionBefore + 1 && World->Transactions.GetCommitted().size() == HistoryBefore + 1,
			"256 writes produce exactly one revision and history action");
		const auto Published = ChangeJournal::Get().Read(CursorBefore);
		Check(Published.Records.size() == 256 && std::ranges::all_of(Published.Records, [](const auto &Record) {
			return std::holds_alternative<PropertyUpdatedChange>(Record.Payload);
		}), "batch publishes normal property journal records");
		if (Replica.Session) {
			Check(Replica.Session->ApplyAvailable().AppliedRecords == 256, "normal replica consumes all batch records");
			for (const auto &PartObject : Parts)
				Check(Replica.Session->ResolveReceiver(WireObjectId::FromObjectId(PartObject->GetObjectId()))->ReadPropertyWireValue("Transparency") ==
					PartObject->ReadPropertyWireValue("Transparency"), "replica values match the committed batch");
		}
		const auto Undo = Call("Undo", {{"ExpectedRevision", World->GetAuthoritativeRevision()}});
		Check(Undo["Ok"].get<bool>() && World->GetAuthoritativeRevision() == RevisionBefore + 2 &&
			World->Transactions.GetStatus().Cursor == HistoryBefore, "one Undo restores entire batch atomically");
		const auto Redo = Call("Redo", {{"ExpectedRevision", World->GetAuthoritativeRevision()}});
		Check(Redo["Ok"].get<bool>() && World->GetAuthoritativeRevision() == RevisionBefore + 3 && ObserverCalls == 3 &&
			World->Transactions.GetCommitted().size() == HistoryBefore + 1, "one Redo reapplies entire batch atomically");
		Parts[0]->GetPropertyChangedSignal("Transparency")->DisconnectAll();
		if (Replica.Session) {
			Check(Replica.Session->ApplyAvailable().AppliedRecords == 512, "prepared Undo/Redo follow normal replica publication");
			Replica.Session->GetReceiverRoot()->Destroy();
			Replica.Session.reset();
		}
		const auto Mixed = Batch(Json::array({Rename, Write(Parts[1], "Name", std::string("Second"))}));
		Check(Mixed["Ok"].get<bool>() && Mixed["Result"]["ChangedWriteCount"] == 1 &&
			World->Transactions.GetCommitted().back()->Changes.size() == 1, "mixed batch drops no-op writes from history");
		const auto Multi = Batch(Json::array({Write(Parts[0], "Shape", WireEnumItem{"PartType", "Ball"}),
			Write(Parts[0], "Size", WireVector3{2, 3, 4}), Write(Parts[0], "Color", WireColor3{0.1f, 0.2f, 0.3f}),
			Write(Parts[0], "Anchored", true), Write(FrameObject, "Size", WireUDim2{{0.5f, 1}, {0.25f, 2}}),
			Write(FrameObject, "AnchorPoint", WireVector2{0.5f, 0.5f}),
			Write(Parts[0], "CFrame", WireCFrame{{1, 2, 3, 1, 0, 0, 0, 1, 0, 0, 0, 1}})}));
		Check(Multi["Ok"].get<bool>() && Multi["Result"]["ChangedWriteCount"] == 7, "batch accepts multiple generated native property types");
		Parts[0]->GetPropertyChangedSignal("Name")->Connect([](std::monostate) { throw std::runtime_error("observer fixture"); });
		const auto Notification = Batch(Json::array({Write(Parts[0], "Name", std::string("ObserverSuccess"))}));
		Check(Notification["Ok"].get<bool>() && Notification["Result"]["NotificationFailures"] == 1 && Parts[0]->GetName() == "ObserverSuccess",
			"post-commit observer failure remains whole-batch success");
		Parts[0]->GetPropertyChangedSignal("Name")->DisconnectAll();
		// An old client never opts into PropertyBatchVersion and keeps using Name.
		Check(Call("SetProperty", {{"Object", Rename["Object"]}, {"Property", "Name"},
			{"Value", {{"Type", "String"}, {"Value", "LegacyClient"}}}})["Ok"].get<bool>(), "older single-property client remains compatible");
		for (const std::size_t Count : {1u, 32u, 256u}) {
			std::vector<double> EncodeTimes, HandleTimes;
			std::size_t RequestBytes = 0, ResponseBytes = 0;
			for (std::size_t Iteration = 0; Iteration < 7; ++Iteration) {
				Json Writes = Json::array();
				for (std::size_t Index = 0; Index < Count; ++Index)
					Writes.push_back(Write(Parts[Index], "Transparency", WireFloat{Iteration % 2 == 0 ? 0.5f : 0.75f}));
				auto Request = Envelope("SetPropertyBatch", Params(std::move(Writes)));
				const auto Start = std::chrono::steady_clock::now();
				const auto Encoded = Request.dump();
				const auto EncodedAt = std::chrono::steady_clock::now();
				const auto Response = Host.HandleRequest(Encoded);
				const auto Done = std::chrono::steady_clock::now();
				Check(Json::parse(Response)["Ok"].get<bool>(), "batch protocol measurement succeeds");
				if (Iteration != 0) {
					EncodeTimes.push_back(std::chrono::duration<double, std::micro>(EncodedAt - Start).count());
					HandleTimes.push_back(std::chrono::duration<double, std::micro>(Done - EncodedAt).count());
				}
				RequestBytes = Encoded.size(); ResponseBytes = Response.size();
			}
			std::ranges::sort(EncodeTimes); std::ranges::sort(HandleTimes);
			std::cout << "[EditorHost:PropertyBatch] Writes=" << Count << " EncodeMedianUs=" << EncodeTimes[3]
				<< " HandleMedianUs=" << HandleTimes[3] << " RequestBytes=" << RequestBytes << " ResponseBytes=" << ResponseBytes << '\n';
		}
		const auto Delayed = Params(Json::array({Rename}));
		Check(Call("OpenProject", {{"Root", Root.string()}})["Ok"].get<bool>(), "replacement project opens");
		const auto ReplacementSnapshot = Call("GetSnapshot", Json::object());
		const auto NewScope = JsonCodec::DecodeObjectId(ReplacementSnapshot["Result"]["Snapshot"]["Cursor"]["Scope"]);
		World = std::dynamic_pointer_cast<DataModel>(ObjectRegistry::Get().Lookup(NewScope->ToObjectId()));
		auto DelayedAtResetRevision = Delayed;
		DelayedAtResetRevision["ExpectedRevision"] = World->GetAuthoritativeRevision();
		Reject(DelayedAtResetRevision, "StaleProject");
		DelayedAtResetRevision["Scope"] = ReplacementSnapshot["Result"]["Snapshot"]["Cursor"]["Scope"];
		Reject(DelayedAtResetRevision, "StaleObject");
	}

	void TestEditorHostUnicodeProjectRoot() {
		using namespace gargantuan;
		using Json = nlohmann::ordered_json;
		const auto Parent = std::filesystem::temp_directory_path() /
			("gargantuan-unicode-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		struct TemporaryProjectCleanup {
			std::filesystem::path Root;
			~TemporaryProjectCleanup() { std::error_code Error; std::filesystem::remove_all(Root, Error); }
		} Cleanup{Parent};
		std::filesystem::create_directories(Parent);
		const auto Root = Parent / std::filesystem::path(u8"Cafe\u0301-\u6e2c\u8a66-\U0001f680");
		const auto Copy = Parent / std::filesystem::path(u8"\u4fdd\u5b58-\U0001f680");
		const auto EncodedRoot = Paths::ToUtf8(Root);
		EditorHost Host("unicode-test");
		std::size_t Number = 0;
		auto Call = [&](std::string_view Method, Json Parameters) {
			return Json::parse(Host.HandleRequest(Json{{"Version", EditorHostProtocolVersion},
				{"RequestId", std::to_string(++Number)}, {"SessionToken", "unicode-test"},
				{"Method", Method}, {"Params", std::move(Parameters)}}.dump()));
		};
		(void)Call("Handshake", Json::object());
		const auto Created = Call("CreateProject", {{"Destination", EncodedRoot}, {"Name", "UnicodeProject"}});
		Check(Created.value("Ok", false) && std::filesystem::is_regular_file(Root / ".gargantuan" / "project.json"),
			"EditorHost creates the exact UTF-8 project root");
		if (!Created.value("Ok", false)) return;

		const auto PreRunPath = Root / ".gargantuan" / "prerun.luau";
		std::ofstream(PreRunPath, std::ios::binary) << "-- UTF-8 root fixture\n";
		const auto Opened = Call("OpenProject", {{"Root", EncodedRoot}});
		const auto PreRun = Call("GetPreRunSource", Json::object());
		const auto Saved = Call("SaveProject", Json::object());
		Check(Opened.value("Ok", false) && PreRun.value("Ok", false) && Saved.value("Ok", false),
			"Unicode project opens with PreRun and saves atomically");

		const auto Copied = Call("SaveProjectAs", {{"Destination", Paths::ToUtf8(Copy)}});
		Check(Copied.value("Ok", false) && std::filesystem::is_regular_file(Copy / ".gargantuan" / "prerun.luau"),
			"Save As preserves PreRun at the exact Unicode destination");
		const auto Reopened = Call("OpenProject", {{"Root", Paths::ToUtf8(Copy)}});
		const auto State = Call("GetProjectState", Json::object());
		Check(Reopened.value("Ok", false) && State.value("Ok", false) &&
			std::filesystem::u8path(State["Result"]["CurrentDestination"].get<std::string>()) ==
				std::filesystem::weakly_canonical(Copy),
			"EditorHost round-trips the canonical UTF-8 destination");

		const auto EmbeddedNull = Call("OpenProject", {{"Root", EncodedRoot + '\0' + "suffix"}});
		Check(!EmbeddedNull.value("Ok", true) && EmbeddedNull["Error"]["Code"] == "MalformedRequest",
			"OpenProject rejects embedded NUL without reopening a truncated path");
		std::filesystem::remove(PreRunPath);
		std::filesystem::create_directory(PreRunPath);
		const auto BrokenSource = Call("OpenProject", {{"Root", EncodedRoot}});
		Check(!BrokenSource.value("Ok", true) && BrokenSource["RequestId"] == std::to_string(Number) &&
			BrokenSource["Error"]["Code"] == "RequestRejected",
			"invalid PreRun source at a Unicode root keeps the rejection correlated");
		const auto Preserved = Call("GetProjectState", Json::object());
		Check(Preserved.value("Ok", false) && Preserved["Result"]["CurrentDestination"] == State["Result"]["CurrentDestination"],
			"failed Unicode root staging preserves the open project");
	}

	void TestEditorRequestQueue() {
		using Json = nlohmann::ordered_json;
		using namespace gargantuan;
		EditorHost Host("queue-test");
		// Exceed the reader capacity, include rejected lines and omit the
		// final newline. EOF must be delivered only after the last response.
		constexpr int Count = 150;
		std::string Wire;
		for (int Index = 0; Index < Count; ++Index) {
			if (Index) Wire.push_back('\n');
			if (Index == 23) Wire.append(EditorHostMaximumRequestBytes + 1, 'x');
			else if (Index == 84) Wire.append("a\0b", 3);
			else Wire += Json{{"Version", EditorHostProtocolVersion}, {"RequestId", std::to_string(Index)},
				{"Method", "GetPlaySessionState"}, {"Params", Json::object()}, {"SessionToken", "queue-test"}}.dump();
		}
		std::istringstream Input(Wire);
		std::ostringstream Output;
		bool Observed = false;
		Check(Host.Run(Input, Output, [&] {
			Observed = true;
			throw std::runtime_error("simulated observer failure");
		}) == 0 && Observed, "observer failure must not stop the owner loop");
		std::istringstream Responses(Output.str());
		std::string Line;
		for (int Index = 0; Index < Count; ++Index) {
			Check(std::getline(Responses, Line) && Line.starts_with(EditorHostResponsePrefix), "missing response");
			const auto Reply = Json::parse(Line.substr(EditorHostResponsePrefix.size()));
			if (Index == 23 || Index == 84)
				Check(Reply["Ok"] == false && Reply["Error"]["Code"] == "RequestTooLarge", "bounded line denial");
			else
				Check(Reply["Ok"] == true && Reply["RequestId"] == std::to_string(Index), "request order drift");
		}
		Check(!std::getline(Responses, Line), "unexpected response after EOF");
		// Stream exception masks are a caller choice. A final unterminated
		// request at the exact limit remains legal in either mode.
		const auto First = Wire.substr(0, Wire.find('\n'));
		auto Full = First;
		Full.resize(EditorHostMaximumRequestBytes, ' ');
		std::istringstream Exact(Full);
		Exact.exceptions(std::ios::eofbit | std::ios::failbit | std::ios::badbit);
		struct TiedBuffer final : std::streambuf {
			int Flushes = 0;
			int sync() override { ++Flushes; return 0; }
		} Tied;
		std::ostream TiedOutput(&Tied);
		Exact.tie(&TiedOutput);
		std::ostringstream Single;
		Check(Host.Run(Exact, Single) == 0 && Exact.eof() &&
			Json::parse(Single.str().substr(EditorHostResponsePrefix.size()))["Ok"] == true,
			"exception-enabled EOF discarded the final exact-size request");
		Check(Tied.Flushes <= 1, "reader flushed the tied output for each byte");
		Exact.tie(nullptr);
		std::istringstream Request(First);
		std::ostream Throwing(&Tied); // Default streambuf denies writes.
		Throwing.exceptions(std::ios::badbit | std::ios::failbit);
		Check(Host.Run(Request, Throwing) == 1, "throwing output failed to retire input");
		struct FailingBuffer final : std::streambuf {
			int_type underflow() override { throw std::runtime_error("reader lost"); }
		} Lost;
		std::istream ThrowingInput(&Lost);
		Check(Host.Run(ThrowingInput, Output) == 1, "reader failure escaped the worker");
		std::istringstream BadInput;
		BadInput.setstate(std::ios::badbit);
		Check(Host.Run(BadInput, Output) == 1, "broken input is distinct from EOF");
		std::istringstream Remaining(Wire);
		std::ostringstream Broken;
		Broken.setstate(std::ios::badbit);
		Check(Host.Run(Remaining, Broken) == 1, "output loss retires the reader and releases a blocked producer");
	}

	void TestEditorHostProtocol() {
		using Json = nlohmann::ordered_json;
		using namespace gargantuan;
		const auto temporaryRoot = std::filesystem::temp_directory_path() /
			("gargantuan-editor-host-" + std::to_string(
				std::chrono::steady_clock::now().time_since_epoch().count()
			));
		struct TemporaryProjectCleanup {
			std::filesystem::path Root;
			~TemporaryProjectCleanup() { std::filesystem::remove_all(Root); }
		} cleanup{temporaryRoot};
		std::filesystem::create_directories(temporaryRoot / ".gargantuan");
		std::ofstream project(temporaryRoot / ".gargantuan" / "project.instance.json", std::ios::binary);
		auto PersistedNode = [](std::string Name, std::string ClassName, SchemaId ClassId, Json Children) {
			return Json{
				{"Name", std::move(Name)}, {"ClassName", std::move(ClassName)},
				{"ClassSchemaId", ClassId.ToString()}, {"ClassDefinitionVersion", 1},
				{"Properties", Json::object()}, {"Attributes", Json::object()},
				{"Extensions", Json::array()}, {"CustomProperties", Json::array()},
				{"Tags", Json::array()}, {"Children", std::move(Children)},
			};
		};
		Json WorkspaceChildren = Json::array({PersistedNode(
			"PickTarget", "Part", SchemaId::FromNativeName("Engine", "Part"), Json::array()
		)});
		Json ProjectChildren = Json::array({
			PersistedNode("Editable", "Folder", SchemaId::FromNativeName("Engine", "Folder"), Json::array()),
			PersistedNode("CustomEditable", "Game.StudioFolder",
				SchemaId::FromCustomClassName("Game", "StudioFolder"), Json::array()),
			PersistedNode("Workspace", "Workspace", SchemaId::FromNativeName("Engine", "Workspace"),
				std::move(WorkspaceChildren)),
		});
		auto ProjectDocument = PersistedNode(
			"EditorWorld", "DataModel", SchemaId::FromNativeName("Engine", "DataModel"), std::move(ProjectChildren)
		);
		ProjectDocument["Version"] = 4;
		project << ProjectDocument.dump();
		project.close();
		std::ofstream preRun(temporaryRoot / ".gargantuan" / "prerun.luau", std::ios::binary);
		preRun << R"(Schema:RegisterEnum({
			Namespace = "Game",
			Name = "CombatState",
			Version = 1,
			Items = { Idle = 0, Attacking = 1, Blocking = 2 },
		})
		Schema:RegisterExtension({
			Namespace = "Game.Combat",
			Name = "CombatProperties",
			Version = 1,
			Target = "Engine.BasePart",
			Properties = { Damage = { Type = "Integer", Default = 0 } },
		})
		Schema:RegisterClass({
			Namespace = "Game",
			Name = "StudioFolder",
			Version = 1,
			Base = "Engine.Folder",
			Properties = { Score = { Type = "Integer", Default = 10 } },
		}))";
		preRun.close();
		const auto rejectedRoot = temporaryRoot / "rejected";
		std::filesystem::create_directories(rejectedRoot / ".gargantuan");
		std::ofstream rejectedProject(rejectedRoot / ".gargantuan" / "project.instance.json", std::ios::binary);
		rejectedProject << R"({"Version":0,"Name":"RejectedWorld","ClassName":"DataModel","Properties":{},"Children":[]})";
		rejectedProject.close();
		std::ofstream rejectedPreRun(rejectedRoot / ".gargantuan" / "prerun.luau", std::ios::binary);
		rejectedPreRun << R"(Schema:RegisterEnum({ Namespace="Game", Name="Broken", Version=1, Items={ A=1, B=1 } }))";
		rejectedPreRun.close();

		EditorHost host("test-token");
		std::size_t requestNumber = 0;
		auto call = [&](std::string method, Json parameters, std::string token) {
			Json request{
				{"Version", EditorHostProtocolVersion},
				{"RequestId", std::to_string(++requestNumber)},
				{"SessionToken", std::move(token)},
				{"Method", std::move(method)},
				{"Params", std::move(parameters)},
			};
			return Json::parse(host.HandleRequest(request.dump()));
		};

		auto unauthorized = call("Handshake", Json::object(), "wrong-token");
		Check(!unauthorized["Ok"].get<bool>() && unauthorized["Error"]["Code"] == "Unauthorized", "EditorHost rejects the wrong launch token");
		auto handshake = call("Handshake", Json::object(), "test-token");
		Check(handshake["Ok"].get<bool>() && handshake["Result"]["ProtocolVersion"] == 1, "EditorHost negotiates protocol version 1");
		Check(std::ranges::contains(handshake["Result"]["Capabilities"], "ViewportGraphicsQualityV1") &&
			std::ranges::contains(handshake["Result"]["Capabilities"], "ViewportEffectsQualityV1"),
			"EditorHost advertises optional graphics capture while preserving the effects-v1 capability");
		Check(std::ranges::contains(handshake["Result"]["Capabilities"], "PickPresentedViewportV1") ==
				LatestFrameMailbox::IsSupported(),
			"frame-bound scene picking is offered only on a producing mailbox transport");
		Check(
			handshake["Result"]["StudioExecutionDomain"] == "Studio" &&
				handshake["Result"]["StudioCapabilities"] == Json::array({
					"ReadDataModel", "MutateDataModel", "EditorCommands", "SelectionAccess", "ViewportControl"
				}),
			"EditorHost exposes the narrow Studio-domain capability grant"
		);
		Check(
			std::ranges::contains(handshake["Result"]["Capabilities"], "CreateProject") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "SaveProject") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "SaveProjectAs") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "AuthoritativeRevision") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "OptimisticProjectRevision") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "CreateInstance") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "CreateInstanceInitialProperties") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "SetCustomProperty") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "DestroyInstance") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "DuplicateInstance") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "ReparentInstance") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "BeginTransaction") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "CommitTransaction") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "Undo") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "Redo") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "AuthoritativeHistoryStatus") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "ReadScriptSource") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "WriteScriptSource") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "PlaySession") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "DiagnosticStream") &&
				std::ranges::contains(handshake["Result"]["Capabilities"], "SendPlayInput") &&
				!std::ranges::contains(handshake["Result"]["Capabilities"], "AbortTransaction"),
			"EditorHost advertises persistence, structural authoring, and honest commit-only transaction capabilities"
		);
		auto SaveWithoutProject = call("SaveProject", Json::object(), "test-token");
		Check(!SaveWithoutProject["Ok"].get<bool>() && SaveWithoutProject["Error"]["Code"] == "NoProjectLoaded",
			"EditorHost returns a structured error when Save has no loaded project");
		const auto EmptyPresentation = call("GetViewportPresentationState", Json::object(), "test-token");
		Check(EmptyPresentation.at("Ok") && !EmptyPresentation.at("Result").at("Active").get<bool>() &&
			call("StopViewportPresentation", Json::object(), "test-token").at("Ok") &&
			call("CloseViewportTransport", Json::object(), "test-token").at("Ok") &&
			call("StartViewportPresentation", {{"FrameRateMode", "60"}}, "test-token").at("Error").at("Code") ==
				"ViewportTransportRequired",
			"viewport negotiation and idle queries precede document admission");
		for (const auto *Method : {"SetViewportCamera", "CaptureViewport", "ConfigureViewport", "PickViewport",
				"PickPresentedViewportV1", "SetGuiPreview", "GetGuiPreview", "PickGuiPreview"})
			Check(call(Method, Json::object(), "test-token").at("Error").at("Code") == "ProjectRequired",
				"edit viewport commands require a document before field validation");
		EditorHost restrictedHost("restricted-token", {
			ScriptExecutionDomain::Studio,
			{ScriptCapability::ReadDataModel},
		});
		for (const auto method : {
			"OpenViewportTransport", "CloseViewportTransport", "ConfigureViewport",
			"SetViewportCamera", "CaptureViewport", "PickViewport", "SetGuiPreview",
			"GetGuiPreview", "PickGuiPreview",
			"PickPresentedViewportV1", "GetViewportPresentationState",
			"StartViewportPresentation", "StopViewportPresentation",
		}) {
			Json restrictedRequest{
				{"Version", EditorHostProtocolVersion},
				{"RequestId", method},
				{"SessionToken", "restricted-token"},
				{"Method", method},
				{"Params", Json::object()},
			};
			auto restrictedViewport = Json::parse(restrictedHost.HandleRequest(restrictedRequest.dump()));
			Check(
				!restrictedViewport["Ok"].get<bool>() && restrictedViewport["Error"]["Code"] == "Unauthorized",
				"EditorHost enforces ViewportControl for every viewport method"
			);
		}
		const auto RestrictedGraphics = Json::parse(restrictedHost.HandleRequest(Json{
			{"Version", EditorHostProtocolVersion}, {"RequestId", "graphics-denial"}, {"SessionToken", "restricted-token"},
			{"Method", "ConfigureViewport"}, {"Params", {{"Width", 320}, {"Height", 200},
				{"GraphicsQuality", {{"Antialiasing", "FXAA"}, {"ShadowQuality", "Off"}}}}}}.dump()));
		Check(!RestrictedGraphics["Ok"].get<bool>() && RestrictedGraphics["Error"]["Code"] == "Unauthorized",
			"graphics capture override retains the existing ViewportControl authority gate");
		for (const auto Method : {"Undo", "Redo"}) {
			Json RestrictedRequest{{"Version", EditorHostProtocolVersion}, {"RequestId", Method},
				{"SessionToken", "restricted-token"}, {"Method", Method}, {"Params", Json::object()}};
			auto RestrictedHistory = Json::parse(restrictedHost.HandleRequest(RestrictedRequest.dump()));
			Check(!RestrictedHistory["Ok"].get<bool>() && RestrictedHistory["Error"]["Code"] == "Unauthorized",
				"EditorHost history execution requires trusted authoring mutation capability");
		}
		for (const auto Method : {"GetScriptSource", "SetScriptSource"}) {
			Json RestrictedRequest{{"Version", EditorHostProtocolVersion}, {"RequestId", Method},
				{"SessionToken", "restricted-token"}, {"Method", Method}, {"Params", Json::object()}};
			auto RestrictedSource = Json::parse(restrictedHost.HandleRequest(RestrictedRequest.dump()));
			Check(!RestrictedSource["Ok"].get<bool>() && RestrictedSource["Error"]["Code"] == "Unauthorized",
				"EditorHost script source access requires trusted editor authority");
		}
		for (const auto *Method : {"SetPropertyBatch", "BeginTransaction", "CommitTransaction"}) {
			const Json RestrictedRequest{{"Version", EditorHostProtocolVersion}, {"RequestId", Method},
				{"SessionToken", "restricted-token"}, {"Method", Method}, {"Params", Json::object()}};
			const auto Response = Json::parse(restrictedHost.HandleRequest(RestrictedRequest.dump()));
			Check(Response.at("Error").at("Code") == "Unauthorized",
				"batch and transaction authority checks precede document admission");
		}
		{
			Json RestrictedRequest{{"Version", EditorHostProtocolVersion}, {"RequestId", "StartPlaySession"},
				{"SessionToken", "restricted-token"}, {"Method", "StartPlaySession"}, {"Params", Json::object()}};
			auto RestrictedPlay = Json::parse(restrictedHost.HandleRequest(RestrictedRequest.dump()));
			Check(!RestrictedPlay["Ok"].get<bool>() && RestrictedPlay["Error"]["Code"] == "Unauthorized",
				"EditorHost Play requires trusted editor authority");
		}
		{
			Json RestrictedRequest{{"Version", EditorHostProtocolVersion}, {"RequestId", "CreateProject"},
				{"SessionToken", "restricted-token"}, {"Method", "CreateProject"},
				{"Params", {{"Destination", (temporaryRoot / "restricted-new").string()}, {"Name", "Restricted"}}}};
			auto RestrictedCreate = Json::parse(restrictedHost.HandleRequest(RestrictedRequest.dump()));
			Check(!RestrictedCreate["Ok"].get<bool>() && RestrictedCreate["Error"]["Code"] == "Unauthorized",
				"EditorHost project creation requires trusted EditorCommands authority");
		}
		auto sharedTransport = std::find_if(
			handshake["Result"]["ViewportTransports"].begin(),
			handshake["Result"]["ViewportTransports"].end(),
			[](const Json &transport) { return transport["Name"] == "SharedMemoryRing"; }
		);
		Check(
			SharedFrameRing::IsSupported()
				? sharedTransport != handshake["Result"]["ViewportTransports"].end()
				: sharedTransport == handshake["Result"]["ViewportTransports"].end(),
			"EditorHost advertises shared-memory viewport transport only when supported"
		);
		auto invalidTransport = call("OpenViewportTransport", {
			{"Transport", "SharedMemoryRing"}, {"Version", 999}, {"PixelFormat", "RGB8"}
		}, "test-token");
		Check(
			!invalidTransport["Ok"].get<bool>() &&
				invalidTransport["Error"]["Code"] == "UnsupportedViewportTransport",
			"EditorHost rejects unknown shared-memory transport versions"
		);
		if (SharedFrameRing::IsSupported()) {
			auto openedTransport = call("OpenViewportTransport", {
				{"Transport", "SharedMemoryRing"}, {"Version", 1}, {"PixelFormat", "RGB8"}
			}, "test-token");
			Check(
				openedTransport["Ok"].get<bool>() &&
					openedTransport["Result"]["SlotCount"] == SharedFrameRingLayout::SlotCount &&
					openedTransport["Result"]["MappingBytes"] == SharedFrameRingLayout::MappingBytes,
				"EditorHost opens the fixed-capacity shared-memory viewport ring"
			);
			auto closedTransport = call("CloseViewportTransport", Json::object(), "test-token");
			Check(closedTransport["Ok"].get<bool>(), "EditorHost closes the shared-memory viewport ring explicitly");
		}

		auto InvalidCreatePath = call("CreateProject", {
			{"Destination", "relative-project"}, {"Name", "Relative"}
		}, "test-token");
		Check(!InvalidCreatePath["Ok"].get<bool>() && InvalidCreatePath["Error"]["Code"] == "InvalidDestination",
			"CreateProject rejects non-absolute destinations");
		auto InvalidCreateName = call("CreateProject", {
			{"Destination", (temporaryRoot / "invalid-name").string()}, {"Name", "   "}
		}, "test-token");
		Check(!InvalidCreateName["Ok"].get<bool>() && InvalidCreateName["Error"]["Code"] == "InvalidProjectName",
			"CreateProject rejects non-visible project names");
		auto SpoofedCreateState = call("CreateProject", {
			{"Destination", (temporaryRoot / "spoofed-state").string()}, {"Name", "Spoofed"},
			{"AuthoritativeRevision", 99}
		}, "test-token");
		Check(!SpoofedCreateState["Ok"].get<bool>() && SpoofedCreateState["Error"]["Code"] == "MalformedRequest",
			"CreateProject rejects request-supplied revision authority");
		auto MissingParentCreate = call("CreateProject", {
			{"Destination", (temporaryRoot / "missing-parent" / "project").string()}, {"Name", "Missing Parent"}
		}, "test-token");
		Check(!MissingParentCreate["Ok"].get<bool>() && MissingParentCreate["Error"]["Code"] == "InvalidDestination",
			"CreateProject rejects a destination whose parent is absent");

		const auto EmptyDestination = temporaryRoot / "existing-empty";
		std::filesystem::create_directory(EmptyDestination);
		auto ExistingEmpty = call("CreateProject", {
			{"Destination", EmptyDestination.string()}, {"Name", "Existing Empty"}
		}, "test-token");
		Check(!ExistingEmpty["Ok"].get<bool>() && ExistingEmpty["Error"]["Code"] == "DestinationExists" &&
			std::filesystem::is_empty(EmptyDestination),
			"CreateProject conservatively preserves and rejects an existing empty directory");

		const auto NonemptyDestination = temporaryRoot / "existing-nonempty";
		std::filesystem::create_directory(NonemptyDestination);
		std::ofstream(NonemptyDestination / "user-file.txt") << "preserve";
		auto ExistingNonempty = call("CreateProject", {
			{"Destination", NonemptyDestination.string()}, {"Name", "Existing Nonempty"}
		}, "test-token");
		Check(!ExistingNonempty["Ok"].get<bool>() && ExistingNonempty["Error"]["Code"] == "DestinationExists" &&
			std::filesystem::is_regular_file(NonemptyDestination / "user-file.txt"),
			"CreateProject rejects an existing nonempty directory without touching user content");

		const auto FailedCreateDestination = temporaryRoot / "failed-create";
		host.SetPersistenceCheckpointForTesting([] { throw std::runtime_error("injected create failure"); });
		auto FailedCreate = call("CreateProject", {
			{"Destination", FailedCreateDestination.string()}, {"Name", "Failed Project"}
		}, "test-token");
		host.SetPersistenceCheckpointForTesting({});
		Check(!FailedCreate["Ok"].get<bool>() && FailedCreate["Error"]["Code"] == "PersistenceFailure" &&
			!std::filesystem::exists(FailedCreateDestination),
			"CreateProject removes only its owned staging artifacts after persistence failure");

		const auto CreatedRoot = temporaryRoot / "created-project";
		auto CreatedProject = call("CreateProject", {
			{"Destination", CreatedRoot.string()}, {"Name", "Created Project"}
		}, "test-token");
		Check(CreatedProject["Ok"].get<bool>() &&
			CreatedProject["Result"]["ProjectState"]["AuthoritativeRevision"] == DataModel::InitialProjectRevision &&
			CreatedProject["Result"]["ProjectState"]["PersistedRevision"] == DataModel::InitialProjectRevision &&
			!CreatedProject["Result"]["ProjectState"]["Dirty"].get<bool>() &&
			!CreatedProject["Result"]["ProjectState"]["History"]["CanUndo"].get<bool>() &&
			!CreatedProject["Result"]["ProjectState"]["History"]["CanRedo"].get<bool>(),
			"CreateProject activates a clean revision-one session with empty history");
		const auto CreatedProjectPath = CreatedRoot / ".gargantuan" / "project.instance.json";
		std::ifstream CreatedProjectStream(CreatedProjectPath, std::ios::binary);
		const auto CreatedProjectDocument = Json::parse(CreatedProjectStream);
		CreatedProjectStream.close();
		Check(CreatedProjectDocument["Version"] == 5 && CreatedProjectDocument["Name"] == "Created Project" &&
			CreatedProjectDocument["Children"].size() == 7 &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "Workspace" && Child["Name"] == "Workspace";
			}) &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "AssetService" && Child["Name"] == "AssetService";
			}) &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "Lighting" && Child["Name"] == "Lighting";
			}) &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "ReplicatedStorage" && Child["Name"] == "ReplicatedStorage";
			}) &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "InputService" && Child["Name"] == "InputService";
			}) &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "Players" && Child["Name"] == "Players";
			}) &&
			std::ranges::any_of(CreatedProjectDocument["Children"], [](const Json &Child) {
				return Child["ClassName"] == "StarterGui" && Child["Name"] == "StarterGui";
			}),
			"CreateProject persists all seven canonical authoring services, including Players policy and StarterGui, in project format v5");
		auto ExistingProjectCreate = call("CreateProject", {
			{"Destination", CreatedRoot.string()}, {"Name", "Overwrite Attempt"}
		}, "test-token");
		Check(!ExistingProjectCreate["Ok"].get<bool>() && ExistingProjectCreate["Error"]["Code"] == "ExistingProject",
			"CreateProject never overwrites an existing Gargantuan project");
		auto CreatedSnapshot = call("GetSnapshot", Json::object(), "test-token");
		Check(CreatedSnapshot["Ok"].get<bool>() && CreatedSnapshot["Result"]["Snapshot"]["Objects"].size() == 9,
			"the minimum new project is immediately available through the normal authoritative snapshot path");
		auto CreatedWorkspace = std::find_if(
			CreatedSnapshot["Result"]["Snapshot"]["Objects"].begin(),
			CreatedSnapshot["Result"]["Snapshot"]["Objects"].end(),
			[](const Json &Object) { return Object["ClassName"] == "Workspace"; }
		);
		Check(CreatedWorkspace != CreatedSnapshot["Result"]["Snapshot"]["Objects"].end(),
			"the minimum new project exposes its canonical Workspace");
		if (CreatedWorkspace != CreatedSnapshot["Result"]["Snapshot"]["Objects"].end()) {
			auto NewFolder = call("CreateInstance", {
				{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Folder").ToString()},
				{"DefinitionVersion", 1}, {"Parent", (*CreatedWorkspace)["Id"]}, {"Name", "First Folder"}
			}, "test-token");
			auto EditedCreatedState = call("GetProjectState", Json::object(), "test-token");
			Check(NewFolder["Ok"].get<bool>() &&
				EditedCreatedState["Result"]["AuthoritativeRevision"] == DataModel::InitialProjectRevision + 1 &&
				EditedCreatedState["Result"]["PersistedRevision"] == DataModel::InitialProjectRevision &&
				EditedCreatedState["Result"]["Dirty"].get<bool>() &&
				EditedCreatedState["Result"]["History"]["CanUndo"].get<bool>(),
				"a new project immediately supports normal structural authoring, revision, and history semantics");
			auto SavedCreatedProject = call("SaveProject", Json::object(), "test-token");
			Check(SavedCreatedProject["Ok"].get<bool>() &&
				!SavedCreatedProject["Result"]["Dirty"].get<bool>() &&
				SavedCreatedProject["Result"]["History"]["CanUndo"].get<bool>(),
				"saving a new project makes it clean without clearing authoritative history");
			auto ReopenedCreatedProject = call("OpenProject", {{"Root", CreatedRoot.string()}}, "test-token");
			auto ReopenedCreatedSnapshot = call("GetSnapshot", Json::object(), "test-token");
			Check(ReopenedCreatedProject["Ok"].get<bool>() &&
				!ReopenedCreatedProject["Result"]["ProjectState"]["Dirty"].get<bool>() &&
				!ReopenedCreatedProject["Result"]["ProjectState"]["History"]["CanUndo"].get<bool>() &&
				std::ranges::any_of(ReopenedCreatedSnapshot["Result"]["Snapshot"]["Objects"],
					[](const Json &Object) { return Object["Name"] == "First Folder"; }),
				"a saved new project reopens clean with persisted hierarchy and session-local history cleared");
			const auto FailedReplacementRoot = temporaryRoot / "failed-replacement";
			host.SetPersistenceCheckpointForTesting([] { throw std::runtime_error("injected replacement failure"); });
			auto FailedReplacement = call("CreateProject", {
				{"Destination", FailedReplacementRoot.string()}, {"Name", "Failed Replacement"}
			}, "test-token");
			host.SetPersistenceCheckpointForTesting({});
			auto StateAfterFailedReplacement = call("GetProjectState", Json::object(), "test-token");
			auto SnapshotAfterFailedReplacement = call("GetSnapshot", Json::object(), "test-token");
			Check(!FailedReplacement["Ok"].get<bool>() &&
				FailedReplacement["Error"]["Code"] == "PersistenceFailure" &&
				!std::filesystem::exists(FailedReplacementRoot) &&
				StateAfterFailedReplacement["Result"] == ReopenedCreatedProject["Result"]["ProjectState"] &&
				std::ranges::any_of(SnapshotAfterFailedReplacement["Result"]["Snapshot"]["Objects"],
					[](const Json &Object) { return Object["Name"] == "First Folder"; }),
				"failed CreateProject staging preserves the prior active session and removes no user destination");

			// The destination can appear after Save As captures the document. Only
			// the staging directory belongs to this operation, never the new writer.
			const auto ContestedCopy = temporaryRoot / "contested-copy";
			const auto OtherFile = ContestedCopy / "other-writer.txt";
			host.SetPersistenceCheckpointForTesting([&] {
				std::filesystem::create_directory(ContestedCopy);
				std::ofstream(OtherFile) << "owned by another writer";
			});
			const auto Contested = call("SaveProjectAs", {{"Destination", ContestedCopy.string()}}, "test-token");
			host.SetPersistenceCheckpointForTesting({});
			std::ifstream Preserved(OtherFile);
			std::string ContestedContents;
			std::getline(Preserved, ContestedContents);
			Check(!Contested.at("Ok").get<bool>() && Contested.at("Error").at("Code") == "PersistenceFailure" &&
				ContestedContents == "owned by another writer" && !std::filesystem::exists(ContestedCopy / ".gargantuan") &&
				call("GetProjectState", Json::object(), "test-token").at("Result") == StateAfterFailedReplacement.at("Result") &&
				call("GetSnapshot", Json::object(), "test-token").at("Result").at("Snapshot").at("Cursor").at("Scope") ==
					SnapshotAfterFailedReplacement.at("Result").at("Snapshot").at("Cursor").at("Scope"),
				"failed Save As preserves the active project and the competing destination");
			for (const auto &Entry : std::filesystem::directory_iterator(temporaryRoot))
				Check(!Entry.path().filename().string().starts_with(".garg-creating-"),
					"create and Save As failures retire their owned staging directories");

			auto ScriptSnapshot = call("GetSnapshot", Json::object(), "test-token");
			auto ScriptWorkspace = std::find_if(
				ScriptSnapshot["Result"]["Snapshot"]["Objects"].begin(),
				ScriptSnapshot["Result"]["Snapshot"]["Objects"].end(),
				[](const Json &Object) { return Object["ClassName"] == "Workspace"; }
			);
			Check(ScriptWorkspace != ScriptSnapshot["Result"]["Snapshot"]["Objects"].end(),
				"script authoring fixture resolves the authoritative Workspace");
			if (ScriptWorkspace != ScriptSnapshot["Result"]["Snapshot"]["Objects"].end()) {
				auto BeforeAtomicCreate = call("GetProjectState", Json::object(), "test-token");
				auto AtomicScript = call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "ModuleScript").ToString()},
					{"DefinitionVersion", 1}, {"Parent", (*ScriptWorkspace)["Id"]},
					{"Name", "AtomicModule"}, {"InitialSource", "return 1\n"},
					{"ExpectedRevision", BeforeAtomicCreate["Result"]["AuthoritativeRevision"]}
				}, "test-token");
				Check(AtomicScript["Ok"].get<bool>() &&
					AtomicScript["Result"]["AuthoritativeRevision"] ==
						BeforeAtomicCreate["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1,
					"script create commits identity, name, and initial source in one authoritative revision");
				const auto AtomicScriptId = AtomicScript["Result"]["Object"];
				auto AtomicSource = call("GetScriptSource", {{"Object", AtomicScriptId}}, "test-token");
				Check(AtomicSource["Ok"].get<bool>() && AtomicSource["Result"]["Source"] == "return 1\n" &&
					AtomicSource["Result"]["SourceVersion"].get<int>() > 1,
					"atomic script create publishes exact source with a generation-safe source revision");
				(void)call("PollChanges", Json::object(), "test-token");
				auto BeforeRejectedAtomicCreate = call("GetProjectState", Json::object(), "test-token");
				auto RejectedAtomicCreate = call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Part").ToString()},
					{"DefinitionVersion", 1}, {"Parent", (*ScriptWorkspace)["Id"]},
					{"Name", "NotAScript"}, {"InitialSource", "return 2\n"},
					{"ExpectedRevision", BeforeRejectedAtomicCreate["Result"]["AuthoritativeRevision"]}
				}, "test-token");
				Check(!RejectedAtomicCreate["Ok"].get<bool>() &&
					RejectedAtomicCreate["Error"]["Code"] == "InvalidClass" &&
					call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"] ==
						BeforeRejectedAtomicCreate["Result"]["AuthoritativeRevision"] &&
					call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
					"initial source on a non-script class rejects without a partial object or revision");
				auto CreatedScript = call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Script").ToString()},
					{"DefinitionVersion", 1}, {"Parent", (*ScriptWorkspace)["Id"]}, {"Name", "AuthoringScript"}
				}, "test-token");
				Check(CreatedScript["Ok"].get<bool>(), "Script is constructible through normal structural authoring");
				(void)call("PollChanges", Json::object(), "test-token");
				const auto ScriptId = CreatedScript["Result"]["Object"];
				auto InitialSource = call("GetScriptSource", {{"Object", ScriptId}}, "test-token");
				Check(InitialSource["Ok"].get<bool>() && InitialSource["Result"]["Source"] == "" &&
					InitialSource["Result"]["SourceVersion"].get<int>() > 0,
					"new Script has empty authoritative source and a bounded conflict token");
				const auto InitialVersion = InitialSource["Result"]["SourceVersion"].get<int>();
				auto SourcePrivacySnapshot = call("GetSnapshot", Json::object(), "test-token");
				auto SourcePrivacyObject = std::find_if(
					SourcePrivacySnapshot["Result"]["Snapshot"]["Objects"].begin(),
					SourcePrivacySnapshot["Result"]["Snapshot"]["Objects"].end(),
					[&](const Json &Object) { return Object["Id"] == ScriptId; }
				);
				Check(SourcePrivacyObject != SourcePrivacySnapshot["Result"]["Snapshot"]["Objects"].end() &&
					!(*SourcePrivacyObject)["Properties"].contains("Source") &&
					(*SourcePrivacyObject)["Properties"].contains("SourceVersion"),
					"gameplay/editor snapshots expose only source invalidation state, never source text");
				auto GenericSourceWrite = call("SetProperty", {
					{"Object", ScriptId}, {"Property", "Source"},
					{"Value", {{"Type", "String"}, {"Value", "bypass"}}}
				}, "test-token");
				Check(!GenericSourceWrite["Ok"].get<bool>() && GenericSourceWrite["Error"]["Code"] == "Unauthorized",
					"generic property mutation cannot bypass source conflict semantics");
				const std::string SourceA =
					"-- unicode: \xF0\x9F\x9A\x80\n"
					"print(\"hello\")\n"
					"print(\"value\", 123, true)\n"
					"warn(\"warning\", 456)\n"
					"error(\"runtime failure\")\n";
				auto BeforeSourceState = call("GetProjectState", Json::object(), "test-token");
				auto SetSourceA = call("SetScriptSource", {
					{"Object", ScriptId}, {"ExpectedSourceVersion", InitialVersion}, {"Source", SourceA}
				}, "test-token");
				auto AfterSourceState = call("GetProjectState", Json::object(), "test-token");
				Check(SetSourceA["Ok"].get<bool>() &&
					SetSourceA["Result"]["AuthoritativeRevision"] ==
						BeforeSourceState["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1 &&
					AfterSourceState["Result"]["History"]["UndoLabel"] == "Edit Script" &&
					AfterSourceState["Result"]["History"]["SemanticBytes"].get<std::uint64_t>() > 0,
					"one source commit advances the project revision exactly once");
				auto SourceChanges = call("PollChanges", Json::object(), "test-token");
				Check(SourceChanges["Ok"].get<bool>() && SourceChanges["Result"]["Records"].size() == 1 &&
					SourceChanges["Result"]["Records"][0]["Operation"] == "PropertyUpdate" &&
					SourceChanges["Result"]["Records"][0]["PropertyName"] == "SourceVersion" &&
					SourceChanges["Result"]["Records"][0].dump().find(SourceA) == std::string::npos,
					"source commit journals only its invalidation token, never source text");
				const auto SourceAVersion = SetSourceA["Result"]["SourceVersion"].get<int>();
				auto StaleProjectSourceWrite = call("SetScriptSource", {
					{"Object", ScriptId}, {"ExpectedSourceVersion", SourceAVersion}, {"Source", "project stale"},
					{"ExpectedRevision", BeforeSourceState["Result"]["AuthoritativeRevision"]}
				}, "test-token");
				Check(!StaleProjectSourceWrite["Ok"].get<bool>() &&
					StaleProjectSourceWrite["Error"]["Code"] == "Conflict" &&
					call("GetScriptSource", {{"Object", ScriptId}}, "test-token")["Result"]["Source"] == SourceA,
					"optional project revision conflicts before script source mutation");
				auto StaleWrite = call("SetScriptSource", {
					{"Object", ScriptId}, {"ExpectedSourceVersion", InitialVersion}, {"Source", "stale overwrite"}
				}, "test-token");
				auto AfterStale = call("GetScriptSource", {{"Object", ScriptId}}, "test-token");
				Check(!StaleWrite["Ok"].get<bool>() && StaleWrite["Error"]["Code"] == "SourceConflict" &&
					AfterStale["Result"]["Source"] == SourceA &&
					call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
					"stale source token rejects without mutation, revision, or journal publication");
				auto StateBeforePlay = call("GetProjectState", Json::object(), "test-token")["Result"];
				auto StartPlay = call("StartPlaySession", Json::object(), "test-token");
				Check(StartPlay["Ok"].get<bool>() && StartPlay["Result"]["State"] == "Running" &&
					StartPlay["Result"]["LaunchAuthoritativeRevision"] == StateBeforePlay["AuthoritativeRevision"],
					"Play starts an isolated runtime from the current authoritative in-memory revision");
				const auto PlayId = StartPlay["Result"]["PlaySessionId"];
				for (const auto *Method : {"GetPlayRootDebugState", "ResumePlayRootDebug", "GetStreamingDiagnostics",
						"ConfigureStreamingDiagnostics", "PollPlayDiagnostics"}) {
					const auto Rejected = call(Method, {{"PlaySessionId", "01"}}, "test-token");
					Check(Rejected.at("Error").at("Code") == "StalePlaySession",
						"Play diagnostics require the exact session before inspecting command-specific fields");
				}
				Check(call("StopPlaySession", {{"PlaySessionId", "01"}}, "test-token").at("Error").at("Code") ==
						"MalformedRequest", "Stop distinguishes a malformed identity from an unowned one");
				for (const auto *Method : {"InspectPlayPersistenceRecord", "ResetPlayPersistenceRecord"})
					Check(call(Method, Json::object(), "test-token").at("Error").at("Code") == "PlayPersistenceBusy",
						"Play storage commands cannot compete with the live writer");
				Check(call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "Focus"}, {"Focused", true}
				}, "test-token")["Ok"].get<bool>(), "focused viewport input reaches the exact active Play session");
				const auto SendPlayKey = [&](std::uint32_t Physical, std::uint32_t Logical, const char *State) {
					return call("SendPlayInput", {
						{"PlaySessionId", PlayId}, {"Type", "Key"}, {"Physical", Physical},
						{"Logical", Logical}, {"State", State}, {"Modifiers", 1}, {"Repeat", false}
					}, "test-token");
				};
				for (const auto &[Physical, Logical] : std::array{
					std::pair{4u, 97u},    // A: ordinary ASCII logical key
					std::pair{82u, 273u},  // Up: high physical and logical IDs
					std::pair{225u, 304u}, // LeftShift: modifier IDs
				}) {
					Check(SendPlayKey(Physical, Logical, "Pressed")["Ok"].get<bool>(),
						"Play admits a declared physical/logical key press");
					Check(SendPlayKey(Physical, Logical, "Released")["Ok"].get<bool>(),
						"Play admits the matching declared key release");
				}
				const auto WrongSessionKey = call("SendPlayInput", {
					{"PlaySessionId", "999999"}, {"Type", "Key"}, {"Physical", 82u},
					{"Logical", 273u}, {"State", "Pressed"}
				}, "test-token");
				Check(!WrongSessionKey["Ok"].get<bool>() && WrongSessionKey["Error"]["Code"] == "StalePlaySession",
					"Play rejects key input addressed to a different session while running");
				for (const auto Physical : {1u, 45u, 83u, 223u, 232u, 65536u + 82u, 4294967295u}) {
					const auto Rejected = SendPlayKey(Physical, 273u, "Pressed");
					Check(!Rejected["Ok"].get<bool>() && Rejected["Error"]["Code"] == "InvalidPlayInput",
						"Play rejects physical-key holes, out-of-range IDs, and narrowing aliases");
				}
				for (const auto Logical : {0u, 33u, 65u, 128u, 255u, 297u, 299u, 323u, 2047u, 65536u + 273u, 4294967295u}) {
					const auto Rejected = SendPlayKey(82u, Logical, "Pressed");
					Check(!Rejected["Ok"].get<bool>() && Rejected["Error"]["Code"] == "InvalidPlayInput",
						"Play rejects logical-key holes and narrowing aliases");
				}
				Check(SendPlayKey(0u, 2048u, "Pressed")["Ok"].get<bool>() &&
					SendPlayKey(0u, 2048u, "Released")["Ok"].get<bool>(),
					"Play admits the declared unknown physical and logical key values");
				auto RightDown = call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "PointerButton"},
					{"Button", "Right"}, {"State", "Pressed"}, {"X", 10.0}, {"Y", 20.0}
				}, "test-token");
				Check(RightDown["Ok"].get<bool>() && RightDown["Result"]["RelativePointerMode"] == true,
					"Play RMB down reaches the runtime camera and requests relative pointer capture");
				Check(call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "PointerMove"},
					{"X", 12.0}, {"Y", 19.0}, {"DeltaX", 2.0}, {"DeltaY", -1.0}
				}, "test-token")["Ok"].get<bool>(), "Play pointer movement reaches the active runtime exactly once");
				Check(call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "Wheel"},
					{"X", 12.0}, {"Y", 19.0}, {"DeltaX", 0.0}, {"DeltaY", -1.0}
				}, "test-token")["Ok"].get<bool>(), "Play wheel input follows the semantic HostEvent path");
				Check(call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "Touch"}, {"PointerId", 42}, {"Action", "Down"},
					{"X", 12.0}, {"Y", 19.0}, {"DeltaX", 0.0}, {"DeltaY", 0.0}
				}, "test-token")["Ok"].get<bool>(), "Play touch input preserves its pointer identity through HostEvent");
				Check(call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "TextInput"}, {"Text", "\xCF\x89"}
				}, "test-token")["Ok"].get<bool>(), "Play UTF-8 text input follows the bounded semantic path");
				Check(call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "TextEditing"}, {"Text", "\xE3\x81\x82"},
					{"SelectionStart", 0}, {"SelectionLength", 1}
				}, "test-token")["Ok"].get<bool>(), "Play IME preedit input follows the bounded semantic path");
				auto RightUp = call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "PointerButton"},
					{"Button", "Right"}, {"State", "Released"}, {"X", 12.0}, {"Y", 19.0}
				}, "test-token");
				Check(RightUp["Ok"].get<bool>() && RightUp["Result"]["RelativePointerMode"] == false,
					"Play RMB up reaches the runtime camera and releases relative pointer capture");
				(void)call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "PointerButton"},
					{"Button", "Right"}, {"State", "Pressed"}, {"X", 12.0}, {"Y", 19.0}
				}, "test-token");
				auto FocusLoss = call("SendPlayInput", {
					{"PlaySessionId", PlayId}, {"Type", "Focus"}, {"Focused", false}
				}, "test-token");
				Check(FocusLoss["Ok"].get<bool>() && FocusLoss["Result"]["RelativePointerMode"] == false,
					"Play focus loss clears runtime input and releases relative pointer capture");
				Check(!call("StartPlaySession", Json::object(), "test-token")["Ok"].get<bool>(),
					"a second Play request cannot start another local session");
				auto RejectedPlayMutation = call("SetScriptSource", {
					{"Object", ScriptId}, {"ExpectedSourceVersion", SourceAVersion}, {"Source", "return 1"}
				}, "test-token");
				Check(!RejectedPlayMutation["Ok"].get<bool>() && RejectedPlayMutation["Error"]["Code"] == "PlaySessionActive",
					"authoritative source mutation is disabled during Play");
				const auto RejectedPlayBatch = call("SetPropertyBatch", Json::object(), "test-token");
				Check(!RejectedPlayBatch["Ok"].get<bool>() && RejectedPlayBatch["Error"]["Code"] == "PlaySessionActive",
					"prepared batch authoring is disabled during Play");
				for (const auto *Method : {"SetProperty", "SetTransform", "SetAttribute", "SetExtensionProperty",
						"SetCustomProperty", "AddTag", "RemoveTag", "CreateInstance", "DestroyInstance",
						"DuplicateInstance", "ReparentInstance", "BeginTransaction", "CommitTransaction", "Undo", "Redo"})
					Check(call(Method, Json::object(), "test-token").at("Error").at("Code") == "PlaySessionActive",
						"Play blocks object and history edits before command-specific validation");
				auto PlayDiagnostics = call("PollPlayDiagnostics", {{"PlaySessionId", PlayId}}, "test-token");
				const auto HasLuauError = [](const Json &Diagnostics) {
					return std::ranges::any_of(Diagnostics, [](const Json &Diagnostic) {
						return Diagnostic["Category"] == "Luau" && Diagnostic["Severity"] == "Error";
					});
				};
				const auto HasDiagnostic = [](const Json &Diagnostics, std::string_view Severity, std::string_view Message) {
					return std::ranges::any_of(Diagnostics, [&](const Json &Diagnostic) {
						return Diagnostic["Category"] == "Luau" &&
							Diagnostic["Severity"].get<std::string>() == Severity &&
							Diagnostic["Message"].get<std::string>() == Message;
					});
				};
				Check(PlayDiagnostics["Ok"].get<bool>() &&
					(HasLuauError(StartPlay["Result"]["Diagnostics"]) ||
						HasLuauError(PlayDiagnostics["Result"]["Diagnostics"])),
					"runtime Script errors are contained and reported through bounded diagnostics");
				Check(
					(HasDiagnostic(StartPlay["Result"]["Diagnostics"], "Information", "hello") ||
						HasDiagnostic(PlayDiagnostics["Result"]["Diagnostics"], "Information", "hello")) &&
					(HasDiagnostic(StartPlay["Result"]["Diagnostics"], "Information", "value\t123\ttrue") ||
						HasDiagnostic(PlayDiagnostics["Result"]["Diagnostics"], "Information", "value\t123\ttrue")) &&
					(HasDiagnostic(StartPlay["Result"]["Diagnostics"], "Warning", "warning\t456") ||
						HasDiagnostic(PlayDiagnostics["Result"]["Diagnostics"], "Warning", "warning\t456")),
					"Play transports print and warn through the ordered Luau diagnostic stream with distinct severity");
				auto StaleStop = call("StopPlaySession", {{"PlaySessionId", "999999"}}, "test-token");
				Check(!StaleStop["Ok"].get<bool>() && StaleStop["Error"]["Code"] == "StalePlaySession",
					"stale PlaySessionId cannot stop the owned runtime");
				auto StopPlay = call("StopPlaySession", {{"PlaySessionId", PlayId}}, "test-token");
				Check(StopPlay["Ok"].get<bool>() && StopPlay["Result"]["State"] == "Stopped" &&
					call("GetProjectState", Json::object(), "test-token")["Result"] == StateBeforePlay,
					"Stop destroys runtime state without changing authoring revision, dirty state, or history");
				const auto Retired = call("GetPlaySessionState", Json::object(), "test-token").at("Result");
				Check(Retired.at("PlaySessionId") == PlayId && !Retired.at("Active").get<bool>() &&
					Retired.at("State") == "Stopped" &&
					call("StopPlaySession", {{"PlaySessionId", PlayId}}, "test-token").at("Error").at("Code") == "StalePlaySession",
					"Play retains the last identity for inspection without allowing a second Stop");
				const auto StaleKey = SendPlayKey(82u, 273u, "Pressed");
				Check(!StaleKey["Ok"].get<bool>() && StaleKey["Error"]["Code"] == "StalePlaySession",
					"Play rejects key input after the owned session stops");
				for (int Cycle = 0; Cycle < 10; ++Cycle) {
					auto RepeatedStart = call("StartPlaySession", Json::object(), "test-token");
					Check(RepeatedStart["Ok"].get<bool>(), "repeated Play starts successfully");
					Check(RepeatedStart.at("Result").at("PlaySessionId") != PlayId &&
						call("StopPlaySession", {{"PlaySessionId", PlayId}}, "test-token").at("Error").at("Code") == "StalePlaySession",
						"a retired identity cannot stop a replacement Play session");
					Check(call("StopPlaySession", {{"PlaySessionId", RepeatedStart["Result"]["PlaySessionId"]}}, "test-token")["Ok"].get<bool>(),
						"repeated Stop destroys the exact session");
				}
				Check(call("GetProjectState", Json::object(), "test-token")["Result"] == StateBeforePlay,
					"ten Play/Stop cycles preserve authoring state and history");
				auto NonScriptSource = call("GetScriptSource", {{"Object", (*ScriptWorkspace)["Id"]}}, "test-token");
				Check(!NonScriptSource["Ok"].get<bool>() && NonScriptSource["Error"]["Code"] == "NotScript",
					"source reads reject non-script objects");
				auto MaximumSource = std::string(MaximumScriptSourceBytes, 'x');
				auto MaximumWrite = call("SetScriptSource", {
					{"Object", ScriptId}, {"ExpectedSourceVersion", SourceAVersion}, {"Source", MaximumSource}
				}, "test-token");
				Check(MaximumWrite["Ok"].get<bool>(), "script source accepts the exact 64 KiB UTF-8 bound");
				auto OversizedWrite = call("SetScriptSource", {
					{"Object", ScriptId}, {"ExpectedSourceVersion", MaximumWrite["Result"]["SourceVersion"]},
					{"Source", std::string(MaximumScriptSourceBytes + 1, 'x')}
				}, "test-token");
				Check(!OversizedWrite["Ok"].get<bool>(), "script source rejects input above the UTF-8 byte bound");
				(void)call("PollChanges", Json::object(), "test-token");
				const auto BeforeSourceUndoRevision = call("GetProjectState", Json::object(), "test-token")
					["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
				auto UndoSource = call("Undo", Json::object(), "test-token");
				(void)call("PollChanges", Json::object(), "test-token");
				auto AfterUndoSource = call("GetScriptSource", {{"Object", ScriptId}}, "test-token");
				auto RedoSource = call("Redo", Json::object(), "test-token");
				(void)call("PollChanges", Json::object(), "test-token");
				auto AfterRedoSource = call("GetScriptSource", {{"Object", ScriptId}}, "test-token");
				Check(UndoSource["Ok"].get<bool>() &&
					UndoSource["Result"]["ResultingRevision"] == BeforeSourceUndoRevision + 1 &&
					AfterUndoSource["Result"]["Source"] == SourceA &&
					RedoSource["Ok"].get<bool>() &&
					RedoSource["Result"]["ResultingRevision"] == BeforeSourceUndoRevision + 2 &&
					AfterRedoSource["Result"]["Source"] == MaximumSource,
					"authoritative Undo and Redo restore exact script source state");
				auto RestoreA = call("SetScriptSource", {
					{"Object", ScriptId},
					{"ExpectedSourceVersion", AfterRedoSource["Result"]["SourceVersion"]}, {"Source", SourceA}
				}, "test-token");
				Check(RestoreA["Ok"].get<bool>(), "representative source is restored before duplicate persistence proof");
				(void)call("PollChanges", Json::object(), "test-token");
				auto DuplicateScript = call("DuplicateInstance", {{"Object", ScriptId}}, "test-token");
				Check(DuplicateScript["Ok"].get<bool>(), "script Duplicate captures authoritative source state");
				(void)call("PollChanges", Json::object(), "test-token");
				auto DuplicateSource = call("GetScriptSource", {{"Object", DuplicateScript["Result"]["Object"]}}, "test-token");
				Check(call("SetProperty", {
					{"Object", DuplicateScript["Result"]["Object"]}, {"Property", "Name"},
					{"Value", {{"Type", "String"}, {"Value", "AuthoringScriptCopy"}}}
				}, "test-token")["Ok"].get<bool>(), "duplicated script can be renamed independently");
				const std::string SourceB = "local Duplicate = true\n";
				auto EditDuplicate = call("SetScriptSource", {
					{"Object", DuplicateScript["Result"]["Object"]},
					{"ExpectedSourceVersion", DuplicateSource["Result"]["SourceVersion"]}, {"Source", SourceB}
				}, "test-token");
				Check(DuplicateSource["Result"]["Source"] == SourceA && EditDuplicate["Ok"].get<bool>() &&
					call("GetScriptSource", {{"Object", ScriptId}}, "test-token")["Result"]["Source"] == SourceA,
					"duplicated script source is independent from its original");
				(void)call("PollChanges", Json::object(), "test-token");
				Check(call("SaveProject", Json::object(), "test-token")["Ok"].get<bool>(),
					"script source persists through normal project Save");
				Check(call("OpenProject", {{"Root", CreatedRoot.string()}}, "test-token")["Ok"].get<bool>(),
					"saved script project reopens");
				auto ReopenedScriptSnapshot = call("GetSnapshot", Json::object(), "test-token");
				auto OriginalReopened = std::find_if(
					ReopenedScriptSnapshot["Result"]["Snapshot"]["Objects"].begin(),
					ReopenedScriptSnapshot["Result"]["Snapshot"]["Objects"].end(),
					[](const Json &Object) { return Object["Name"] == "AuthoringScript"; }
				);
				Check(OriginalReopened != ReopenedScriptSnapshot["Result"]["Snapshot"]["Objects"].end() &&
					call("GetScriptSource", {{"Object", (*OriginalReopened)["Id"]}}, "test-token")["Result"]["Source"] == SourceA,
					"project v4 Save/reopen preserves exact invalid Unicode, multiline, and trailing-newline source");
				if (OriginalReopened != ReopenedScriptSnapshot["Result"]["Snapshot"]["Objects"].end()) {
					const auto ReopenedId = (*OriginalReopened)["Id"];
					const auto ReopenedSource = call("GetScriptSource", {{"Object", ReopenedId}}, "test-token");
					Check(call("DestroyInstance", {{"Object", ReopenedId}}, "test-token")["Ok"].get<bool>(),
						"script destruction succeeds before stale-generation source proof");
					(void)call("PollChanges", Json::object(), "test-token");
					const auto StaleRead = call("GetScriptSource", {{"Object", ReopenedId}}, "test-token");
					const auto StaleMutation = call("SetScriptSource", {
						{"Object", ReopenedId},
						{"ExpectedSourceVersion", ReopenedSource["Result"]["SourceVersion"]},
						{"Source", "must not target a reused slot"}
					}, "test-token");
					Check(!StaleRead["Ok"].get<bool>() && StaleRead["Error"]["Code"] == "StaleObject" &&
						!StaleMutation["Ok"].get<bool>() && StaleMutation["Error"]["Code"] == "StaleObject",
						"destroyed script generations cannot read or mutate a later slot occupant");
				}
			}
		}
		auto schema = call("GetSchema", Json::object(), "test-token");
		Check(
			schema["Ok"].get<bool>() && schema["Result"]["SchemaDiscoveryVersion"] == 6 &&
				!schema["Result"]["Classes"].empty() && !schema["Result"]["Definitions"].empty(),
			"EditorHost exposes versioned frozen schema discovery without removing the class adapter"
		);

		auto opened = call("OpenProject", {{"Root", temporaryRoot.string()}}, "test-token");
		Check(opened["Ok"].get<bool>() &&
			opened["Result"]["ProjectState"]["AuthoritativeRevision"] == DataModel::InitialProjectRevision &&
			opened["Result"]["ProjectState"]["PersistedRevision"] == DataModel::InitialProjectRevision &&
			!opened["Result"]["ProjectState"]["Dirty"].get<bool>(),
			"EditorHost opens a project clean with coherent authoritative and persisted revisions");
		auto projectSchema = call("GetSchema", Json::object(), "test-token");
		for (const auto &Definition : projectSchema["Result"]["Definitions"])
			if (Definition["Kind"] == "Extension" || Definition.value("ConstructionKind", "") == "CustomData")
				for (const auto &Property : Definition["Properties"])
					Check(!Property["AtomicBatchWritable"].get<bool>(), "custom and extension maps never advertise prepared batch support");
		auto discoveredEnum = std::find_if(
			projectSchema["Result"]["Definitions"].begin(), projectSchema["Result"]["Definitions"].end(),
			[](const Json &definition) { return definition["CanonicalName"] == "Game.CombatState"; }
		);
		auto discoveredExtension = std::find_if(
			projectSchema["Result"]["Definitions"].begin(), projectSchema["Result"]["Definitions"].end(),
			[](const Json &definition) { return definition["CanonicalName"] == "Game.Combat.CombatProperties"; }
		);
		auto DiscoveredCustomClass = std::find_if(
			projectSchema["Result"]["Definitions"].begin(), projectSchema["Result"]["Definitions"].end(),
			[](const Json &Definition) { return Definition["CanonicalName"] == "Game.StudioFolder"; }
		);
		auto FindSchemaDefinition = [&](std::string_view CanonicalName) {
			return std::find_if(projectSchema["Result"]["Definitions"].begin(),
				projectSchema["Result"]["Definitions"].end(), [&](const Json &Definition) {
					return Definition["CanonicalName"].get<std::string>() == CanonicalName;
				});
		};
		auto PartSchema = FindSchemaDefinition("Engine.Part");
		auto BasePartSchema = FindSchemaDefinition("Engine.BasePart");
		auto CameraSchema = FindSchemaDefinition("Engine.Camera");
		auto WorkspaceSchema = FindSchemaDefinition("Engine.Workspace");
		auto DeformableBodySchema = FindSchemaDefinition("Engine.DeformableBody");
		auto WeldConstraintSchema = FindSchemaDefinition("Engine.WeldConstraint");
		auto FindProperty = [](const Json &Definition, std::string_view Name) -> const Json * {
			if (!Definition.contains("Properties")) return nullptr;
			auto Property = std::find_if(Definition["Properties"].begin(), Definition["Properties"].end(),
				[&](const Json &Candidate) { return Candidate["Name"].get<std::string>() == Name; });
			return Property == Definition["Properties"].end() ? nullptr : &*Property;
		};
		const auto *ShapeMetadata = PartSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*PartSchema, "Shape");
		const auto *TransparencyMetadata = BasePartSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*BasePartSchema, "Transparency");
		const auto *ColorMetadata = BasePartSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*BasePartSchema, "Color");
		const auto *CFrameMetadata = BasePartSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*BasePartSchema, "CFrame");
		const auto *CameraFieldOfView = CameraSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*CameraSchema, "FieldOfView");
		const auto *CameraViewport = CameraSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*CameraSchema, "ViewportSize");
		const auto *CurrentCameraMetadata = WorkspaceSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*WorkspaceSchema, "CurrentCamera");
		const auto *SoftBodyMaterialMetadata = DeformableBodySchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*DeformableBodySchema, "Material");
		const auto *WeldPartMetadata = WeldConstraintSchema == projectSchema["Result"]["Definitions"].end()
			? nullptr : FindProperty(*WeldConstraintSchema, "Part0");
		std::set<std::string> NativeDataTypes;
		for (const auto &Definition : projectSchema["Result"]["Definitions"])
			if (Definition.value("Kind", "") == "Class")
				for (const auto &Property : Definition["Properties"])
					NativeDataTypes.insert(Property["DataType"].get<std::string>());
		Check(ShapeMetadata && (*ShapeMetadata)["DataType"] == "NativeEnum" &&
			(*ShapeMetadata)["WireType"] == "EnumItem" && (*ShapeMetadata)["EnumKind"] == "Native" &&
			(*ShapeMetadata)["EnumType"] == "PartType" && (*ShapeMetadata)["EnumItems"].size() >= 5 &&
			TransparencyMetadata && (*TransparencyMetadata)["NumericRange"]["Minimum"] == 0.0 &&
			(*TransparencyMetadata)["NumericRange"]["Maximum"] == 1.0 &&
			ColorMetadata && (*ColorMetadata)["CompoundType"] == "Color3" &&
			CFrameMetadata && (*CFrameMetadata)["EditorHint"] == "CFrameComponents" &&
			CameraFieldOfView && (*CameraFieldOfView)["Editable"].get<bool>() &&
			CameraViewport && !(*CameraViewport)["Editable"].get<bool>() &&
			CurrentCameraMetadata && (*CurrentCameraMetadata)["DataType"] == "ObjectReference" &&
			!(*CurrentCameraMetadata)["Editable"].get<bool>() && (*CurrentCameraMetadata)["Nullable"].get<bool>() &&
			(*CurrentCameraMetadata)["ObjectReferenceClassSchemaId"] ==
				SchemaId::FromNativeName("Engine", "Camera").ToString() &&
			SoftBodyMaterialMetadata && (*SoftBodyMaterialMetadata)["DataType"] == "ObjectReference" &&
			(*SoftBodyMaterialMetadata)["Editable"].get<bool>() && (*SoftBodyMaterialMetadata)["Nullable"].get<bool>() &&
			(*SoftBodyMaterialMetadata)["ObjectReferenceClassSchemaId"] ==
				SchemaId::FromNativeName("Engine", "SoftBodyMaterial").ToString() &&
			WeldPartMetadata && (*WeldPartMetadata)["Editable"].get<bool>() && (*WeldPartMetadata)["Nullable"].get<bool>() &&
			(*WeldPartMetadata)["ObjectReferenceClassSchemaId"] ==
				SchemaId::FromNativeName("Engine", "BasePart").ToString(),
			"EditorHost round-trips native editor semantics, ranges, exact enum identity, and safe reference constraints");
		Check(std::ranges::all_of(std::array{
			"Bool", "Integer", "Number", "String", "Vector2", "Vector3", "Color3", "CFrame",
			"NativeEnum", "ObjectReference",
		}, [&](std::string_view Type) { return NativeDataTypes.contains(std::string(Type)); }),
			"the frozen native schema emits metadata for the primitive and compound datatypes it currently declares");
		Check(
			projectSchema["Ok"].get<bool>() && discoveredEnum != projectSchema["Result"]["Definitions"].end() &&
				(*discoveredEnum)["Kind"] == "Enum" && (*discoveredEnum)["Provenance"] == "Game" &&
				(*discoveredEnum)["Items"].size() == 3,
			"EditorHost exposes immutable project enum metadata after PreRun publication"
		);
		Check(
			discoveredExtension != projectSchema["Result"]["Definitions"].end() &&
				(*discoveredExtension)["Kind"] == "Extension" &&
				(*discoveredExtension)["TargetClassSchemaId"] ==
					SchemaId::FromNativeName("Engine", "BasePart").ToString() &&
				(*discoveredExtension)["Properties"].size() == 1 &&
				(*discoveredExtension)["Properties"][0]["Default"]["Type"] == "Int",
			"EditorHost schema discovery v5 exposes immutable bounded extension metadata"
		);
		Check(DiscoveredCustomClass != projectSchema["Result"]["Definitions"].end() &&
			(*DiscoveredCustomClass)["Kind"] == "Class" &&
			(*DiscoveredCustomClass)["ConstructionKind"] == "CustomData" &&
			(*DiscoveredCustomClass)["NativeHostClassSchemaId"] ==
				SchemaId::FromNativeName("Engine", "Folder").ToString() &&
			(*DiscoveredCustomClass)["Properties"].size() == 1,
			"EditorHost schema discovery exposes immutable custom class construction and property metadata");
		const auto publishedGeneration = projectSchema["Result"]["RegistryGeneration"];
		auto rejectedOpen = call("OpenProject", {{"Root", rejectedRoot.string()}}, "test-token");
		Check(
			!rejectedOpen["Ok"].get<bool>() && rejectedOpen["Error"]["Code"] == "RequestRejected",
			"EditorHost reports failed PreRun project bootstrap as a structured error"
		);
		auto preservedSchema = call("GetSchema", Json::object(), "test-token");
		Check(
			preservedSchema["Result"]["RegistryGeneration"] == publishedGeneration &&
				std::any_of(
					preservedSchema["Result"]["Definitions"].begin(), preservedSchema["Result"]["Definitions"].end(),
					[](const Json &definition) { return definition["CanonicalName"] == "Game.CombatState"; }
				),
			"failed project PreRun preserves the prior frozen schema and generation"
		);
		auto ClosedSnapshot = call("GetSnapshot", Json::object(), "test-token");
		Check(
			!ClosedSnapshot["Ok"].get<bool>() && ClosedSnapshot["Error"]["Code"] == "ProjectRequired",
			"schema replacement closes the previous live world before running project PreRun"
		);
		auto Reopened = call("OpenProject", {{"Root", temporaryRoot.string()}}, "test-token");
		Check(Reopened["Ok"].get<bool>(), "EditorHost can construct a fresh world after a rejected replacement");
		auto snapshot = call("GetSnapshot", Json::object(), "test-token");
		Check(snapshot["Ok"].get<bool>(), "EditorHost returns a cursor-paired snapshot");
		auto &objects = snapshot["Result"]["Snapshot"]["Objects"];
		auto editable = std::find_if(objects.begin(), objects.end(), [](const Json &object) {
			return object["Name"] == "Editable";
		});
		auto extensionTarget = std::find_if(objects.begin(), objects.end(), [](const Json &object) {
			return object["Name"] == "PickTarget";
		});
		auto CustomEditable = std::find_if(objects.begin(), objects.end(), [](const Json &Object) {
			return Object["Name"] == "CustomEditable";
		});
		auto WorkspaceObject = std::find_if(objects.begin(), objects.end(), [](const Json &Object) {
			return Object["Name"] == "Workspace";
		});
		Check(editable != objects.end(), "EditorHost snapshot contains the project hierarchy");
		Check(CustomEditable != objects.end() && (*CustomEditable)["ClassName"] == "Game.StudioFolder" &&
			(*CustomEditable)["ClassSchemaId"] == SchemaId::FromCustomClassName("Game", "StudioFolder").ToString(),
			"EditorHost snapshot carries stable custom class identity/version");
		Check(WorkspaceObject != objects.end(), "EditorHost snapshot contains the protected Workspace service");
		Check(snapshot["Result"]["Snapshot"]["EditorPropertyValuesVersion"] == 1 &&
			extensionTarget != objects.end() && (*extensionTarget).contains("EditorProperties") &&
			(*extensionTarget)["EditorProperties"].contains("Shape") &&
			(*extensionTarget)["EditorProperties"].contains("CFrame"),
			"EditorHost snapshot carries a versioned authoritative native-property projection");
		if (extensionTarget != objects.end() && WorkspaceObject != objects.end() && ShapeMetadata &&
			PartSchema != projectSchema["Result"]["Definitions"].end() &&
			BasePartSchema != projectSchema["Result"]["Definitions"].end() &&
			WorkspaceSchema != projectSchema["Result"]["Definitions"].end()) {
			auto SetNative = [&](std::string_view Property, const Json &Value, const Json &DeclaringId,
				std::uint32_t DeclaringVersion = 1) {
				return call("SetProperty", {
					{"Object", (*extensionTarget)["Id"]}, {"ClassSchemaId", (*PartSchema)["SchemaId"]},
					{"ClassDefinitionVersion", (*PartSchema)["DefinitionVersion"]},
					{"DeclaringClassSchemaId", DeclaringId},
					{"DeclaringDefinitionVersion", DeclaringVersion},
					{"Property", Property}, {"Value", Value},
				}, "test-token");
			};
			const auto BeforeRejectedNative = (*extensionTarget)["EditorProperties"];
			auto StaleNative = SetNative("Shape", {{"Type", "EnumItem"}, {"Enum", "PartType"}, {"Value", "Ball"}},
				(*PartSchema)["SchemaId"], 2);
			auto MalformedNative = SetNative("CFrame", {{"Type", "CFrame"}, {"Value", {1.0, 2.0}}},
				(*BasePartSchema)["SchemaId"]);
			auto OutOfRangeNative = SetNative("Transparency", {{"Type", "Float"}, {"Value", 2.0}},
				(*BasePartSchema)["SchemaId"]);
			auto ReadOnlyNative = SetNative("Position", {{"Type", "Vector3"}, {"Value", {1.0, 2.0, 3.0}}},
				(*BasePartSchema)["SchemaId"]);
			auto WrongEnumType = SetNative("Shape",
				{{"Type", "EnumItem"}, {"Enum", "CameraType"}, {"Value", "Ball"}},
				(*PartSchema)["SchemaId"]);
			auto DisplayEnumIdentity = SetNative("Shape",
				{{"Type", "EnumItem"}, {"Enum", "PartType"}, {"Value", "Ball (1)"}},
				(*PartSchema)["SchemaId"]);
			auto ReadOnlyReference = call("SetProperty", {
				{"Object", (*WorkspaceObject)["Id"]},
				{"ClassSchemaId", (*WorkspaceSchema)["SchemaId"]},
				{"ClassDefinitionVersion", (*WorkspaceSchema)["DefinitionVersion"]},
				{"DeclaringClassSchemaId", (*WorkspaceSchema)["SchemaId"]},
				{"DeclaringDefinitionVersion", (*WorkspaceSchema)["DefinitionVersion"]},
				{"Property", "CurrentCamera"}, {"Value", {{"Type", "Null"}}},
			}, "test-token");
			auto AfterRejectedSnapshot = call("GetSnapshot", Json::object(), "test-token");
			auto AfterRejectedPart = std::find_if(AfterRejectedSnapshot["Result"]["Snapshot"]["Objects"].begin(),
				AfterRejectedSnapshot["Result"]["Snapshot"]["Objects"].end(), [&](const Json &Object) {
					return Object["Id"] == (*extensionTarget)["Id"];
				});
			Check(!StaleNative["Ok"].get<bool>() && StaleNative["Error"]["Code"] == "StaleSchema" &&
				!MalformedNative["Ok"].get<bool>() && !OutOfRangeNative["Ok"].get<bool>() &&
				!ReadOnlyNative["Ok"].get<bool>() && ReadOnlyNative["Error"]["Code"] == "ReadOnly" &&
				!WrongEnumType["Ok"].get<bool>() && !DisplayEnumIdentity["Ok"].get<bool>() &&
				!ReadOnlyReference["Ok"].get<bool>() && ReadOnlyReference["Error"]["Code"] == "ReadOnly" &&
				AfterRejectedPart != AfterRejectedSnapshot["Result"]["Snapshot"]["Objects"].end() &&
				(*AfterRejectedPart)["EditorProperties"] == BeforeRejectedNative &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
				"malformed, out-of-range, stale, display-enum, and read-only native edits preserve authoritative state");

			Check(SetNative("Anchored", {{"Type", "Bool"}, {"Value", true}},
				(*BasePartSchema)["SchemaId"])["Ok"].get<bool>(), "Studio edits native Bool values");
			Check(SetNative("Transparency", {{"Type", "Float"}, {"Value", 0.25}},
				(*BasePartSchema)["SchemaId"])["Ok"].get<bool>(), "Studio edits bounded finite Number values");
			Check(SetNative("Size", {{"Type", "Vector3"}, {"Value", {2.0, 3.0, 4.0}}},
				(*BasePartSchema)["SchemaId"])["Ok"].get<bool>(), "Studio edits native Vector3 values");
			Check(SetNative("Color", {{"Type", "Color3"}, {"Value", {0.2, 0.4, 0.6}}},
				(*BasePartSchema)["SchemaId"])["Ok"].get<bool>(), "Studio edits bounded native Color3 values");
			Check(SetNative("CFrame", {{"Type", "CFrame"},
				{"Value", {0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0}}},
				(*BasePartSchema)["SchemaId"])["Ok"].get<bool>(), "Studio edits bounded-component native CFrame values");
			Check(SetNative("Shape", {{"Type", "EnumItem"}, {"Enum", "PartType"}, {"Value", "Ball"}},
				(*PartSchema)["SchemaId"])["Ok"].get<bool>(), "Studio mutates native enums by canonical item identity");
			auto NativeChanges = call("PollChanges", Json::object(), "test-token");
			Check(NativeChanges["Result"]["Records"].size() == 6 &&
				std::ranges::all_of(NativeChanges["Result"]["Records"], [](const Json &Record) {
					return Record["Operation"] == "PropertyUpdate";
				}) && NativeChanges["Result"]["Records"].back()["Value"] ==
					Json{{"Type", "EnumItem"}, {"Enum", "PartType"}, {"Value", "Ball"}},
				"native editor mutations reconcile only through canonical journal WireValues");
			auto UndoNativeEnum = call("Undo", Json::object(), "test-token");
			auto UndoNativeChanges = call("PollChanges", Json::object(), "test-token");
			auto RedoNativeEnum = call("Redo", Json::object(), "test-token");
			auto RedoNativeChanges = call("PollChanges", Json::object(), "test-token");
			Check(UndoNativeEnum["Ok"].get<bool>() && RedoNativeEnum["Ok"].get<bool>() &&
				UndoNativeChanges["Result"]["Records"].size() == 1 &&
				UndoNativeChanges["Result"]["Records"][0]["Value"]["Value"] == "Block" &&
				RedoNativeChanges["Result"]["Records"].size() == 1 &&
				RedoNativeChanges["Result"]["Records"][0]["Value"]["Value"] == "Ball",
				"Undo and Redo restore exact native enum identity through the authoritative journal");

			auto BeforeTransformSnapshot = call("GetSnapshot", Json::object(), "test-token");
			auto FindTransformTarget = [&](const Json &SnapshotResult) {
				return std::find_if(
					SnapshotResult["Result"]["Snapshot"]["Objects"].begin(),
					SnapshotResult["Result"]["Snapshot"]["Objects"].end(),
					[&](const Json &Object) { return Object["Id"] == (*extensionTarget)["Id"]; }
				);
			};
			auto BeforeTransformTarget = FindTransformTarget(BeforeTransformSnapshot);
			Check(BeforeTransformTarget != BeforeTransformSnapshot["Result"]["Snapshot"]["Objects"].end(),
				"Atomic transform target disappeared before the test");
			const auto BeforeCFrame = (*BeforeTransformTarget)["EditorProperties"]["CFrame"];
			const auto BeforeSize = (*BeforeTransformTarget)["EditorProperties"]["Size"];
			auto BeforeTransformState = call("GetProjectState", Json::object(), "test-token")["Result"];
			const auto TransformRevision = BeforeTransformState["AuthoritativeRevision"].get<std::uint64_t>();
			const Json AtomicCFrame{
				{"Type", "CFrame"},
				{"Value", {5.0, 2.0, -3.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0}},
			};
			const Json AtomicSize{{"Type", "Vector3"}, {"Value", {6.0, 3.0, 4.0}}};
			auto AtomicTransform = call("SetTransform", {
				{"Object", (*extensionTarget)["Id"]}, {"CFrame", AtomicCFrame}, {"Size", AtomicSize},
				{"ExpectedRevision", TransformRevision},
			}, "test-token");
			auto AtomicChanges = call("PollChanges", Json::object(), "test-token");
			auto AfterTransformState = call("GetProjectState", Json::object(), "test-token")["Result"];
			Check(AtomicTransform["Ok"].get<bool>() &&
				AfterTransformState["AuthoritativeRevision"] == TransformRevision + 1 &&
				AtomicChanges["Result"]["Records"].size() == 2 &&
				AtomicChanges["Result"]["Records"][0]["PropertyName"] == "CFrame" &&
				AtomicChanges["Result"]["Records"][1]["PropertyName"] == "Size",
				"SetTransform did not commit CFrame+Size as one revision with coherent ordered journal records");
			const ObjectId LiveWorkspaceId{
				(*WorkspaceObject)["Id"]["Slot"].get<std::uint32_t>(),
				(*WorkspaceObject)["Id"]["Generation"].get<std::uint32_t>(),
			};
			const ObjectId LiveTargetId{
				(*extensionTarget)["Id"]["Slot"].get<std::uint32_t>(),
				(*extensionTarget)["Id"]["Generation"].get<std::uint32_t>(),
			};
			auto LiveWorkspace = std::dynamic_pointer_cast<Workspace>(ObjectRegistry::Get().Lookup(LiveWorkspaceId));
			auto LiveTarget = std::dynamic_pointer_cast<BasePart>(ObjectRegistry::Get().Lookup(LiveTargetId));
			const auto AtomicColliderHit = LiveWorkspace ?
				LiveWorkspace->ResolveRaycast({-10.0f, 2.0f, -3.0f}, {30.0f, 0.0f, 0.0f}) : WorldRaycastResult{};
			Check(LiveWorkspace && LiveTarget && AtomicColliderHit.Succeeded() &&
				AtomicColliderHit.Instance == LiveTarget && std::abs(AtomicColliderHit.Distance - 13.5f) < 0.001f,
				"atomic SetTransform did not publish the combined CFrame+Size collider before raycast");
			auto UndoTransform = call("Undo", Json::object(), "test-token");
			auto UndoTransformChanges = call("PollChanges", Json::object(), "test-token");
			auto RedoTransform = call("Redo", Json::object(), "test-token");
			auto RedoTransformChanges = call("PollChanges", Json::object(), "test-token");
			auto FindPropertyRecord = [](const Json &Records, std::string_view Name) {
				return std::find_if(Records.begin(), Records.end(), [&](const Json &Record) {
					return Record["PropertyName"].get<std::string>() == Name;
				});
			};
			auto UndoCFrame = FindPropertyRecord(UndoTransformChanges["Result"]["Records"], "CFrame");
			auto UndoSize = FindPropertyRecord(UndoTransformChanges["Result"]["Records"], "Size");
			auto RedoCFrame = FindPropertyRecord(RedoTransformChanges["Result"]["Records"], "CFrame");
			auto RedoSize = FindPropertyRecord(RedoTransformChanges["Result"]["Records"], "Size");
			Check(UndoTransform["Ok"].get<bool>() && RedoTransform["Ok"].get<bool>() &&
				UndoTransformChanges["Result"]["Records"].size() == 2 &&
				UndoCFrame != UndoTransformChanges["Result"]["Records"].end() && (*UndoCFrame)["Value"] == BeforeCFrame &&
				UndoSize != UndoTransformChanges["Result"]["Records"].end() && (*UndoSize)["Value"] == BeforeSize &&
				RedoTransformChanges["Result"]["Records"].size() == 2 &&
				RedoCFrame != RedoTransformChanges["Result"]["Records"].end() && (*RedoCFrame)["Value"] == AtomicCFrame &&
				RedoSize != RedoTransformChanges["Result"]["Records"].end() && (*RedoSize)["Value"] == AtomicSize,
				"One transform Undo/Redo did not restore both CFrame and Size without a partial state");

			auto BeforeRejectedTransform = call("GetSnapshot", Json::object(), "test-token");
			auto RejectedTransformTarget = FindTransformTarget(BeforeRejectedTransform);
			const auto RejectedProperties = (*RejectedTransformTarget)["EditorProperties"];
			const auto RejectedRevision = call("GetProjectState", Json::object(), "test-token")
				["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
			auto InvalidTransform = call("SetTransform", {
				{"Object", (*extensionTarget)["Id"]},
				{"CFrame", Json{{"Type", "CFrame"},
					{"Value", {99.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0}}}},
				{"Size", Json{{"Type", "Vector3"}, {"Value", {-1.0, 3.0, 4.0}}}},
				{"ExpectedRevision", RejectedRevision},
			}, "test-token");
			auto AfterRejectedTransform = call("GetSnapshot", Json::object(), "test-token");
			auto AfterRejectedTransformTarget = FindTransformTarget(AfterRejectedTransform);
			Check(!InvalidTransform["Ok"].get<bool>() &&
				(*AfterRejectedTransformTarget)["EditorProperties"] == RejectedProperties &&
				call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"] == RejectedRevision &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
				"Rejected SetTransform partially applied CFrame, advanced revision, or emitted journal state");
			auto StaleTransform = call("SetTransform", {
				{"Object", (*extensionTarget)["Id"]}, {"Size", AtomicSize},
				{"ExpectedRevision", RejectedRevision - 1},
			}, "test-token");
			Check(!StaleTransform["Ok"].get<bool>() && StaleTransform["Error"]["Code"] == "Conflict",
				"SetTransform did not reject a stale drag revision before mutation");
			auto RestoreTransform = call("Undo", Json::object(), "test-token");
			auto RestoreTransformChanges = call("PollChanges", Json::object(), "test-token");
			Check(RestoreTransform["Ok"].get<bool>() &&
				RestoreTransformChanges["Result"]["Records"].size() == 2,
				"Atomic transform test did not restore the pre-test authoring state");
		}
		if (extensionTarget != objects.end() && WorkspaceObject != objects.end() &&
			WeldConstraintSchema != projectSchema["Result"]["Definitions"].end()) {
			auto CreatedWeld = call("CreateInstance", {
				{"ClassSchemaId", (*WeldConstraintSchema)["SchemaId"]},
				{"DefinitionVersion", (*WeldConstraintSchema)["DefinitionVersion"]},
				{"Parent", (*WorkspaceObject)["Id"]}, {"Name", "ReferenceAuthoringProof"},
			}, "test-token");
			Check(CreatedWeld["Ok"].get<bool>(), "EditorHost creates an object-reference authoring target");
			(void)call("PollChanges", Json::object(), "test-token");
			auto SetReference = [&](const Json &Value) {
				return call("SetProperty", {
					{"Object", CreatedWeld["Result"]["Object"]},
					{"ClassSchemaId", (*WeldConstraintSchema)["SchemaId"]},
					{"ClassDefinitionVersion", (*WeldConstraintSchema)["DefinitionVersion"]},
					{"DeclaringClassSchemaId", (*WeldConstraintSchema)["SchemaId"]},
					{"DeclaringDefinitionVersion", (*WeldConstraintSchema)["DefinitionVersion"]},
					{"Property", "Part0"}, {"Value", Value},
				}, "test-token");
			};
			auto CompatibleReference = SetReference(
				{{"Type", "ObjectReference"}, {"Value", (*extensionTarget)["Id"]}}
			);
			const auto CompatibleReferenceMessage =
				"EditorHost applies a compatible editable object reference: " + CompatibleReference.dump();
			Check(CompatibleReference["Ok"].get<bool>(),
				CompatibleReferenceMessage.c_str());
			auto ReferenceChanges = call("PollChanges", Json::object(), "test-token");
			Check(ReferenceChanges["Result"]["Records"].size() == 1 &&
				ReferenceChanges["Result"]["Records"][0]["Operation"] == "PropertyUpdate" &&
				ReferenceChanges["Result"]["Records"][0]["Value"]["Type"] == "ObjectReference" &&
				ReferenceChanges["Result"]["Records"][0]["Value"]["Value"] == (*extensionTarget)["Id"],
				"editable object reference reconciles through one typed journal mutation");
			Check(!SetReference({{"Type", "ObjectReference"}, {"Value", (*WorkspaceObject)["Id"]}})["Ok"].get<bool>() &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
				"editable object reference rejects an incompatible target without a journal record");
			auto ClearReference = SetReference({{"Type", "Null"}});
			const auto ClearReferenceMessage =
				"nullable object-reference authoring accepts a clear operation: " + ClearReference.dump();
			Check(ClearReference["Ok"].get<bool>(),
				ClearReferenceMessage.c_str());
			(void)call("PollChanges", Json::object(), "test-token");
			auto UndoReferenceClear = call("Undo", Json::object(), "test-token");
			auto UndoReferenceChanges = call("PollChanges", Json::object(), "test-token");
			auto RedoReferenceClear = call("Redo", Json::object(), "test-token");
			auto RedoReferenceChanges = call("PollChanges", Json::object(), "test-token");
			Check(UndoReferenceClear["Ok"].get<bool>() && RedoReferenceClear["Ok"].get<bool>() &&
				UndoReferenceChanges["Result"]["Records"].size() == 1 &&
				UndoReferenceChanges["Result"]["Records"][0]["Value"]["Type"] == "ObjectReference" &&
				RedoReferenceChanges["Result"]["Records"].size() == 1 &&
				RedoReferenceChanges["Result"]["Records"][0]["Value"]["Type"] == "Null",
				"Undo and Redo preserve typed nullable object-reference identity through the shared history");
		}
		Json StructuralDestinationId;
		Json StructuralDuplicateId;
		if (WorkspaceObject != objects.end() && DiscoveredCustomClass != projectSchema["Result"]["Definitions"].end()) {
			auto BeforeConflict = call("GetProjectState", Json::object(), "test-token");
			const auto ConflictRevision = BeforeConflict["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
			auto StaleCreate = call("CreateInstance", {
				{"ClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 1}, {"Parent", (*WorkspaceObject)["Id"]},
				{"Name", "MustNotExist"}, {"ExpectedRevision", ConflictRevision + 1},
			}, "test-token");
			Check(!StaleCreate["Ok"].get<bool>() && StaleCreate["Error"]["Code"] == "Conflict" &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty() &&
				call("GetProjectState", Json::object(), "test-token")["Result"] == BeforeConflict["Result"],
				"ExpectedRevision rejects a stale structural mutation without state or journal changes");

			auto Initialized = call("CreateInstance", {
				{"ClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 1}, {"Parent", (*WorkspaceObject)["Id"]},
				{"Name", "AtomicInitialized"}, {"ExpectedRevision", ConflictRevision},
				{"InitialProperties", Json::array({Json{
					{"DeclaringClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
					{"DeclaringDefinitionVersion", 1}, {"Property", "Score"},
					{"Value", {{"Type", "Int"}, {"Value", 314}}},
				}})},
			}, "test-token");
			auto InitializedChanges = call("PollChanges", Json::object(), "test-token");
			Check(Initialized["Ok"].get<bool>() &&
				Initialized["Result"]["AuthoritativeRevision"] == ConflictRevision + 1 &&
				std::ranges::any_of(InitializedChanges["Result"]["Records"], [&](const Json &Record) {
					return Record["Operation"] == "PropertyUpdate" &&
						Record["ObjectId"] == Initialized["Result"]["Object"] &&
						Record.value("DeclaringClassSchemaId", "") == (*DiscoveredCustomClass)["SchemaId"] &&
						Record["PropertyName"] == "Score" && Record["Value"]["Value"] == 314;
				}),
				"CreateInstance validates and commits initialized custom properties with one authoritative revision");

			auto BeforeRejectedInitialization = call("GetProjectState", Json::object(), "test-token");
			auto SnapshotBeforeRejectedInitialization = call("GetSnapshot", Json::object(), "test-token");
			auto RejectedInitialization = call("CreateInstance", {
				{"ClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 1}, {"Parent", (*WorkspaceObject)["Id"]},
				{"Name", "PartialObjectMustNotExist"},
				{"ExpectedRevision", BeforeRejectedInitialization["Result"]["AuthoritativeRevision"]},
				{"InitialProperties", Json::array({Json{
					{"DeclaringClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
					{"DeclaringDefinitionVersion", 1}, {"Property", "Score"},
					{"Value", {{"Type", "String"}, {"Value", "Wrong type"}}},
				}})},
			}, "test-token");
			auto SnapshotAfterRejectedInitialization = call("GetSnapshot", Json::object(), "test-token");
			Check(!RejectedInitialization["Ok"].get<bool>() &&
				SnapshotBeforeRejectedInitialization["Result"]["Snapshot"]["Objects"].size() ==
					SnapshotAfterRejectedInitialization["Result"]["Snapshot"]["Objects"].size() &&
				std::ranges::none_of(
					SnapshotAfterRejectedInitialization["Result"]["Snapshot"]["Objects"],
					[](const Json &Object) { return Object["Name"] == "PartialObjectMustNotExist"; }) &&
				call("GetProjectState", Json::object(), "test-token")["Result"] ==
					BeforeRejectedInitialization["Result"],
				"failed initialized creation exposes no partial object and advances no revision");

			auto BeforeCreate = call("GetProjectState", Json::object(), "test-token");
			auto Created = call("CreateInstance", {
				{"ClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 1}, {"Parent", (*WorkspaceObject)["Id"]}, {"Name", "StructuralSource"},
			}, "test-token");
			Check(Created["Ok"].get<bool>() &&
				Created["Result"]["AuthoritativeRevision"] ==
					BeforeCreate["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1,
				"CreateInstance allocates authoritative identity and advances one project revision");
			const auto CreatedId = Created["Result"]["Object"];
			auto CreateChanges = call("PollChanges", Json::object(), "test-token");
			Check(std::ranges::any_of(CreateChanges["Result"]["Records"], [&](const Json &Record) {
				return Record["Operation"] == "Create" && Record["ObjectId"] == CreatedId &&
					Record["ClassSchemaId"] == (*DiscoveredCustomClass)["SchemaId"];
			}), "CreateInstance publishes stable identity and exact custom schema through the journal");

			Check(call("SetAttribute", {
				{"Object", CreatedId}, {"Attribute", "Health"}, {"Value", {{"Type", "Int"}, {"Value", 42}}},
			}, "test-token")["Ok"].get<bool>(), "structural source accepts persistent attribute state");
			Check(call("AddTag", {{"Object", CreatedId}, {"Tag", "StructuralTag"}}, "test-token")["Ok"].get<bool>(),
				"structural source accepts persistent tag state");
			Check(call("SetCustomProperty", {
				{"Object", CreatedId}, {"DeclaringClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 1}, {"Property", "Score"},
				{"Value", {{"Type", "Int"}, {"Value", 77}}},
			}, "test-token")["Ok"].get<bool>(), "structural source accepts custom class state");
			(void)call("PollChanges", Json::object(), "test-token");
			auto Child = call("CreateInstance", {
				{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Folder").ToString()},
				{"DefinitionVersion", 1}, {"Parent", CreatedId}, {"Name", "StructuralChild"},
			}, "test-token");
			Check(Child["Ok"].get<bool>(), "CreateInstance supports an ordinary nested child");
			(void)call("PollChanges", Json::object(), "test-token");

			auto BeforeDuplicate = call("GetProjectState", Json::object(), "test-token");
			auto Duplicate = call("DuplicateInstance", {{"Object", CreatedId}}, "test-token");
			Check(Duplicate["Ok"].get<bool>() && Duplicate["Result"]["Object"] != CreatedId &&
				Duplicate["Result"]["AuthoritativeRevision"] ==
					BeforeDuplicate["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1,
				"DuplicateInstance clones a subtree with fresh root identity as one project revision");
			StructuralDuplicateId = Duplicate["Result"]["Object"];
			auto DuplicateChanges = call("PollChanges", Json::object(), "test-token");
			Check(std::ranges::count_if(DuplicateChanges["Result"]["Records"], [](const Json &Record) {
				return Record["Operation"] == "Create";
			}) == 2 && std::ranges::any_of(DuplicateChanges["Result"]["Records"], [&](const Json &Record) {
				return Record["ObjectId"] == StructuralDuplicateId && Record["Operation"] == "TagAdded";
			}) && std::ranges::any_of(DuplicateChanges["Result"]["Records"], [&](const Json &Record) {
				return Record["ObjectId"] == StructuralDuplicateId && Record["Operation"] == "AttributeUpdate";
			}) && std::ranges::any_of(DuplicateChanges["Result"]["Records"], [&](const Json &Record) {
				return Record["ObjectId"] == StructuralDuplicateId && Record["Operation"] == "PropertyUpdate" &&
					Record.value("DeclaringClassSchemaId", "") == (*DiscoveredCustomClass)["SchemaId"];
			}), "DuplicateInstance journals its subtree, attributes, tags, and custom state atomically");

			auto Destination = call("CreateInstance", {
				{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Folder").ToString()},
				{"DefinitionVersion", 1}, {"Parent", (*WorkspaceObject)["Id"]}, {"Name", "StructuralDestination"},
			}, "test-token");
			Check(Destination["Ok"].get<bool>(), "structural workflow creates a reparent destination");
			StructuralDestinationId = Destination["Result"]["Object"];
			(void)call("PollChanges", Json::object(), "test-token");
			auto BeforeReparent = call("GetProjectState", Json::object(), "test-token");
			Check(call("ReparentInstance", {
				{"Object", StructuralDuplicateId}, {"Parent", StructuralDestinationId},
			}, "test-token")["Ok"].get<bool>(), "ReparentInstance accepts a valid identity-based move");
			auto ReparentChanges = call("PollChanges", Json::object(), "test-token");
			Check(ReparentChanges["Result"]["Records"].size() == 1 &&
				ReparentChanges["Result"]["Records"][0]["Operation"] == "Reparent" &&
				ReparentChanges["Result"]["ProjectState"]["AuthoritativeRevision"] ==
					BeforeReparent["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1,
				"ReparentInstance journals one committed move and advances one revision");

			auto BeforeCycle = call("GetProjectState", Json::object(), "test-token");
			Check(!call("ReparentInstance", {
				{"Object", StructuralDestinationId}, {"Parent", StructuralDuplicateId},
			}, "test-token")["Ok"].get<bool>() &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty() &&
				call("GetProjectState", Json::object(), "test-token")["Result"] == BeforeCycle["Result"],
				"cycle rejection leaves hierarchy, revision, and journal unchanged");

			auto BeforeDelete = call("GetProjectState", Json::object(), "test-token");
			Check(call("DestroyInstance", {{"Object", CreatedId}}, "test-token")["Ok"].get<bool>(),
				"DestroyInstance recursively destroys the authoritative subtree");
			auto DeleteChanges = call("PollChanges", Json::object(), "test-token");
			Check(DeleteChanges["Result"]["ProjectState"]["AuthoritativeRevision"] ==
				BeforeDelete["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1 &&
				std::ranges::any_of(DeleteChanges["Result"]["Records"], [&](const Json &Record) {
					return Record["Operation"] == "Destroy" && Record["ObjectId"] == CreatedId;
				}), "recursive DestroyInstance is one logical revision with destruction records");

			const auto DeletedRevision = DeleteChanges["Result"]["ProjectState"]["AuthoritativeRevision"].get<std::uint64_t>();
			auto UndoDelete = call("Undo", Json::object(), "test-token");
			auto UndoDeleteChanges = call("PollChanges", Json::object(), "test-token");
			auto RestoredRoot = std::find_if(
				UndoDeleteChanges["Result"]["Records"].begin(), UndoDeleteChanges["Result"]["Records"].end(),
				[&](const Json &Record) {
					return Record["Operation"] == "Create" &&
						Record.value("ClassSchemaId", "") == (*DiscoveredCustomClass)["SchemaId"];
				}
			);
			Check(UndoDelete["Ok"].get<bool>() && UndoDelete["Result"]["ResultingRevision"] == DeletedRevision + 1 &&
				UndoDelete["Result"]["CanRedo"].get<bool>() &&
				RestoredRoot != UndoDeleteChanges["Result"]["Records"].end() && (*RestoredRoot)["ObjectId"] != CreatedId,
				"Undo Delete restores the semantic subtree with fresh authoritative identities and one revision");
			auto RedoDelete = call("Redo", Json::object(), "test-token");
			auto RedoDeleteChanges = call("PollChanges", Json::object(), "test-token");
			Check(RedoDelete["Ok"].get<bool>() && RedoDelete["Result"]["ResultingRevision"] == DeletedRevision + 2 &&
				std::ranges::any_of(RedoDeleteChanges["Result"]["Records"], [&](const Json &Record) {
					return Record["Operation"] == "Destroy" && Record["ObjectId"] == (*RestoredRoot)["ObjectId"];
				}), "Redo Delete destroys the currently restored generation rather than the stale historical identity");

			auto BeforeRejected = call("GetProjectState", Json::object(), "test-token");
			Check(!call("DestroyInstance", {{"Object", CreatedId}}, "test-token")["Ok"].get<bool>() &&
				!call("DuplicateInstance", {{"Object", CreatedId}}, "test-token")["Ok"].get<bool>() &&
				!call("ReparentInstance", {{"Object", CreatedId}, {"Parent", StructuralDestinationId}}, "test-token")["Ok"].get<bool>() &&
				!call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "Folder").ToString()},
					{"DefinitionVersion", 1}, {"Parent", CreatedId},
				}, "test-token")["Ok"].get<bool>() &&
				!call("DestroyInstance", {{"Object", (*WorkspaceObject)["Id"]}}, "test-token")["Ok"].get<bool>() &&
				!call("DuplicateInstance", {{"Object", (*WorkspaceObject)["Id"]}}, "test-token")["Ok"].get<bool>() &&
				!call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "DataModel").ToString()},
					{"DefinitionVersion", 1}, {"Parent", (*WorkspaceObject)["Id"]},
				}, "test-token")["Ok"].get<bool>() &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty() &&
				call("GetProjectState", Json::object(), "test-token")["Result"] == BeforeRejected["Result"],
				"stale and protected structural requests fail atomically without revision or journal changes");
		}
		if (editable != objects.end()) {
			if (!StructuralDestinationId.is_null()) {
				auto BeforeTransaction = call("GetProjectState", Json::object(), "test-token");
				auto OversizedLabel = call("BeginTransaction", {{"Label", std::string(129, 'x')}}, "test-token");
				auto SpoofedTransaction = call(
					"SetProperty",
					{
						{"Object", (*editable)["Id"]},
						{"Property", "Name"},
						{"Value", {{"Type", "String"}, {"Value", "Spoofed"}}},
						{"TransactionId", "18446744073709551615"},
					},
					"test-token"
				);
				Check(
					!OversizedLabel["Ok"].get<bool>() && OversizedLabel["Error"]["Code"] == "TransactionLimit" &&
						!SpoofedTransaction["Ok"].get<bool>() &&
						SpoofedTransaction["Error"]["Code"] == "TransactionNotFound" &&
						call("GetProjectState", Json::object(), "test-token")["Result"] == BeforeTransaction["Result"],
					"bounded labels and invented transaction identities fail without mutation authority"
				);
				auto BeganTransaction = call("BeginTransaction", {{"Label", "Protocol Group"}}, "test-token");
				auto UndoWhileOpen = call("Undo", Json::object(), "test-token");
				Check(
					BeganTransaction["Ok"].get<bool>() && BeganTransaction["Result"]["Status"] == "Open" &&
						!UndoWhileOpen["Ok"].get<bool>() && UndoWhileOpen["Error"]["Code"] == "TransactionOpen",
					"EditorHost issues an engine-owned explicit transaction identity"
				);
				const auto Transaction = BeganTransaction["Result"]["TransactionId"];
				auto SaveWhileOpen = call("SaveProject", Json::object(), "test-token");
				auto PlayWhileOpen = call("StartPlaySession", Json::object(), "test-token");
				Check(
					!SaveWhileOpen["Ok"].get<bool>() && SaveWhileOpen["Error"]["Code"] == "TransactionOpen" &&
					!PlayWhileOpen["Ok"].get<bool>() && PlayWhileOpen["Error"]["Code"] == "TransactionOpen",
					"Save and Play cannot observe an intermediate commit-only transaction state"
				);
				Check(
					call(
						"SetProperty",
						{
							{"Object", (*editable)["Id"]},
							{"Property", "Name"},
							{"Value", {{"Type", "String"}, {"Value", "GroupedThroughProtocol"}}},
							{"TransactionId", Transaction},
						},
						"test-token"
					)["Ok"]
							.get<bool>() &&
						call(
							"SetAttribute",
							{
								{"Object", (*editable)["Id"]},
								{"Attribute", "Grouped"},
								{"Value", {{"Type", "Int"}, {"Value", 9}}},
								{"TransactionId", Transaction},
							},
							"test-token"
						)["Ok"]
							.get<bool>() &&
						call(
							"ReparentInstance",
							{
								{"Object", (*editable)["Id"]},
								{"Parent", StructuralDestinationId},
								{"TransactionId", Transaction},
							},
							"test-token"
						)["Ok"]
							.get<bool>(),
					"EditorHost routes property, Attribute, and reparent requests into one explicit transaction"
				);
				Check(
					call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty() &&
						call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"] ==
							BeforeTransaction["Result"]["AuthoritativeRevision"],
					"open protocol transaction publishes neither journal records nor a project revision"
				);
				auto CommittedTransaction = call("CommitTransaction", {{"TransactionId", Transaction}}, "test-token");
				auto GroupedChanges = call("PollChanges", Json::object(), "test-token");
				Check(
					CommittedTransaction["Ok"].get<bool>() && CommittedTransaction["Result"]["ChangeCount"] == 3 &&
						CommittedTransaction["Result"]["ResultingRevision"] ==
							BeforeTransaction["Result"]["AuthoritativeRevision"].get<std::uint64_t>() + 1 &&
						GroupedChanges["Result"]["Records"].size() == 3,
					"CommitTransaction advances one revision and releases the grouped authoritative journal batch"
				);
				auto UndoGroup = call("Undo", Json::object(), "test-token");
				auto UndoGroupChanges = call("PollChanges", Json::object(), "test-token");
				auto RedoGroup = call("Redo", Json::object(), "test-token");
				auto RedoGroupChanges = call("PollChanges", Json::object(), "test-token");
				Check(UndoGroup["Ok"].get<bool>() && RedoGroup["Ok"].get<bool>() &&
					UndoGroupChanges["Result"]["Records"].size() == 3 &&
					RedoGroupChanges["Result"]["Records"].size() == 3 &&
					RedoGroup["Result"]["ResultingRevision"] ==
						CommittedTransaction["Result"]["ResultingRevision"].get<std::uint64_t>() + 2,
					"Undo and Redo execute a grouped property, Attribute, and reparent transaction as ordinary journal batches");
				Check(
					!call("CommitTransaction", {{"TransactionId", Transaction}}, "test-token")["Ok"].get<bool>(),
					"EditorHost rejects duplicate transaction commit"
				);
			}
			auto mutation = call("SetProperty", {
				{"Object", (*editable)["Id"]},
				{"Property", "Name"},
				{"Value", {{"Type", "String"}, {"Value", "EditedThroughProtocol"}}},
			}, "test-token");
			Check(mutation["Ok"].get<bool>(), "EditorHost applies a typed property mutation through the gateway");
			auto changes = call("PollChanges", Json::object(), "test-token");
			Check(
				changes["Ok"].get<bool>() && changes["Result"]["Records"].size() == 1 &&
					changes["Result"]["Records"][0]["Operation"] == "PropertyUpdate" &&
					changes["Result"]["ProjectState"]["Dirty"].get<bool>() &&
					changes["Result"]["ProjectState"]["AuthoritativeRevision"] >
						changes["Result"]["ProjectState"]["PersistedRevision"],
				"EditorHost publishes the committed mutation as one journal record"
			);
			auto UndoProperty = call("Undo", Json::object(), "test-token");
			(void)call("PollChanges", Json::object(), "test-token");
			Check(UndoProperty["Ok"].get<bool>() && UndoProperty["Result"]["CanRedo"].get<bool>(),
				"property Undo moves the authoritative cursor without decrementing project revision");
			Check(call("SetProperty", {
				{"Object", (*editable)["Id"]}, {"Property", "Name"},
				{"Value", {{"Type", "String"}, {"Value", "DivergentPropertyEdit"}}},
			}, "test-token")["Ok"].get<bool>(), "a divergent property edit commits after Undo");
			(void)call("PollChanges", Json::object(), "test-token");
			auto InvalidatedRedo = call("Redo", Json::object(), "test-token");
			Check(!InvalidatedRedo["Ok"].get<bool>() && InvalidatedRedo["Error"]["Code"] == "NothingToRedo" &&
				!call("GetProjectState", Json::object(), "test-token")["Result"]["History"]["CanRedo"].get<bool>(),
				"a new persistent transaction after Undo truncates the redo branch");
			auto attributeMutation = call("SetAttribute", {
				{"Object", (*editable)["Id"]},
				{"Attribute", "Health"},
				{"Value", {{"Type", "Double"}, {"Value", 100.0}}},
			}, "test-token");
			Check(attributeMutation["Ok"].get<bool>(), "EditorHost applies a bounded attribute mutation through the gateway");
			auto attributeChanges = call("PollChanges", Json::object(), "test-token");
			Check(
				attributeChanges["Ok"].get<bool>() && attributeChanges["Result"]["Records"].size() == 1 &&
					attributeChanges["Result"]["Records"][0]["Operation"] == "AttributeUpdate" &&
					attributeChanges["Result"]["Records"][0]["AttributeName"] == "Health",
				"EditorHost publishes one dedicated attribute journal record"
			);
			auto unsupportedAttribute = call("SetAttribute", {
				{"Object", (*editable)["Id"]},
				{"Attribute", "Reference"},
				{"Value", {{"Type", "ObjectReference"}, {"Value", (*editable)["Id"]}}},
			}, "test-token");
			Check(!unsupportedAttribute["Ok"].get<bool>(), "EditorHost rejects unsupported attribute WireValues");
			auto rejectedAttributeChanges = call("PollChanges", Json::object(), "test-token");
			Check(rejectedAttributeChanges["Ok"].get<bool>() && rejectedAttributeChanges["Result"]["Records"].empty(),
				"rejected EditorHost attribute mutation emits no journal record");
			auto addTag = call("AddTag", {{"Object", (*editable)["Id"]}, {"Tag", "Enemy"}}, "test-token");
			Check(addTag["Ok"].get<bool>(), "EditorHost applies tag addition through the mutation gateway");
			auto tagAdded = call("PollChanges", Json::object(), "test-token");
			Check(tagAdded["Ok"].get<bool>() && tagAdded["Result"]["Records"].size() == 1 &&
				tagAdded["Result"]["Records"][0]["Operation"] == "TagAdded" &&
				tagAdded["Result"]["Records"][0]["TagName"] == "Enemy",
				"EditorHost publishes one semantic TagAdded record");
			auto removeTag = call("RemoveTag", {{"Object", (*editable)["Id"]}, {"Tag", "Enemy"}}, "test-token");
			Check(removeTag["Ok"].get<bool>(), "EditorHost applies tag removal through the mutation gateway");
			auto tagRemoved = call("PollChanges", Json::object(), "test-token");
			Check(tagRemoved["Ok"].get<bool>() && tagRemoved["Result"]["Records"].size() == 1 &&
				tagRemoved["Result"]["Records"][0]["Operation"] == "TagRemoved",
				"EditorHost publishes one semantic TagRemoved record");
		}
		if (extensionTarget != objects.end() &&
			discoveredExtension != projectSchema["Result"]["Definitions"].end()) {
			auto extensionMutation = call("SetExtensionProperty", {
				{"Object", (*extensionTarget)["Id"]},
				{"ExtensionSchemaId", (*discoveredExtension)["SchemaId"]},
				{"DefinitionVersion", 1},
				{"Property", "Damage"},
				{"Value", {{"Type", "Int"}, {"Value", 12}}},
			}, "test-token");
			Check(extensionMutation["Ok"].get<bool>(),
				"EditorHost applies extension edits through the authoritative mutation gateway");
			auto extensionChanges = call("PollChanges", Json::object(), "test-token");
			Check(extensionChanges["Ok"].get<bool>() &&
				extensionChanges["Result"]["Records"].size() == 1 &&
				extensionChanges["Result"]["Records"][0]["Operation"] == "ExtensionPropertyUpdate" &&
				extensionChanges["Result"]["Records"][0]["ExtensionSchemaId"] ==
					(*discoveredExtension)["SchemaId"],
				"EditorHost publishes one identity- and version-bearing extension journal record");
			auto ExtensionDuplicate = call("DuplicateInstance", {{"Object", (*extensionTarget)["Id"]}}, "test-token");
			Check(ExtensionDuplicate["Ok"].get<bool>(),
				"DuplicateInstance accepts an Instance with extension state");
			auto ExtensionDuplicateId = ExtensionDuplicate["Result"]["Object"];
			auto ExtensionDuplicateChanges = call("PollChanges", Json::object(), "test-token");
			Check(std::ranges::any_of(ExtensionDuplicateChanges["Result"]["Records"], [&](const Json &Record) {
				return Record["ObjectId"] == ExtensionDuplicateId &&
					Record["Operation"] == "ExtensionPropertyUpdate" &&
					Record["ExtensionSchemaId"] == (*discoveredExtension)["SchemaId"];
			}), "DuplicateInstance independently clones persistent Class Extension overrides");
			Check(call("DestroyInstance", {{"Object", ExtensionDuplicateId}}, "test-token")["Ok"].get<bool>(),
				"extension duplicate cleanup uses authoritative DestroyInstance");
			(void)call("PollChanges", Json::object(), "test-token");
			auto wrongVersion = call("SetExtensionProperty", {
				{"Object", (*extensionTarget)["Id"]},
				{"ExtensionSchemaId", (*discoveredExtension)["SchemaId"]},
				{"DefinitionVersion", 2},
				{"Property", "Damage"},
				{"Value", {{"Type", "Int"}, {"Value", 13}}},
			}, "test-token");
			Check(!wrongVersion["Ok"].get<bool>(),
				"EditorHost rejects extension definition-version mismatch");
			auto OversizedExtensionVersion = call("SetExtensionProperty", {
				{"Object", (*extensionTarget)["Id"]},
				{"ExtensionSchemaId", (*discoveredExtension)["SchemaId"]},
				{"DefinitionVersion", std::uint64_t{4294967297}},
				{"Property", "Damage"},
				{"Value", {{"Type", "Int"}, {"Value", 13}}},
			}, "test-token");
			Check(!OversizedExtensionVersion["Ok"].get<bool>() &&
				OversizedExtensionVersion["Error"]["Code"] == "MalformedRequest",
				"EditorHost rejects extension definition versions outside uint32 before conversion");
			auto rejectedChanges = call("PollChanges", Json::object(), "test-token");
			Check(rejectedChanges["Ok"].get<bool>() && rejectedChanges["Result"]["Records"].empty(),
				"rejected extension edit emits no journal record");
		}
		if (CustomEditable != objects.end() && DiscoveredCustomClass != projectSchema["Result"]["Definitions"].end()) {
			auto CustomMutation = call("SetCustomProperty", {
				{"Object", (*CustomEditable)["Id"]},
				{"DeclaringClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 1}, {"Property", "Score"},
				{"Value", {{"Type", "Int"}, {"Value", 20}}},
			}, "test-token");
			Check(CustomMutation["Ok"].get<bool>(),
				"EditorHost routes custom property edits through authoritative schema-aware mutation");
			auto CustomChanges = call("PollChanges", Json::object(), "test-token");
			Check(CustomChanges["Ok"].get<bool>() && CustomChanges["Result"]["Records"].size() == 1 &&
				CustomChanges["Result"]["Records"][0]["Operation"] == "PropertyUpdate" &&
				CustomChanges["Result"]["Records"][0]["DeclaringClassSchemaId"] ==
					(*DiscoveredCustomClass)["SchemaId"],
				"EditorHost publishes a stable declaring-class identity on custom property journal updates");
			auto WrongCustomVersion = call("SetCustomProperty", {
				{"Object", (*CustomEditable)["Id"]},
				{"DeclaringClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", 2}, {"Property", "Score"},
				{"Value", {{"Type", "Int"}, {"Value", 21}}},
			}, "test-token");
			Check(!WrongCustomVersion["Ok"].get<bool>() &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
				"EditorHost rejects custom class version mismatch without journaling");
			auto OversizedCustomVersion = call("SetCustomProperty", {
				{"Object", (*CustomEditable)["Id"]},
				{"DeclaringClassSchemaId", (*DiscoveredCustomClass)["SchemaId"]},
				{"DefinitionVersion", std::uint64_t{4294967297}}, {"Property", "Score"},
				{"Value", {{"Type", "Int"}, {"Value", 21}}},
			}, "test-token");
			Check(!OversizedCustomVersion["Ok"].get<bool>() &&
				OversizedCustomVersion["Error"]["Code"] == "MalformedRequest" &&
				call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
				"EditorHost rejects custom definition versions outside uint32 without mutation or journaling");
		}

		auto Save = call("SaveProject", Json::object(), "test-token");
		Check(Save["Ok"].get<bool>() && !Save["Result"]["Dirty"].get<bool>() &&
			Save["Result"]["PersistedRevision"] == Save["Result"]["AuthoritativeRevision"],
			"Save records the exact persisted revision and leaves an unchanged project clean");
		const auto SavedRevision = Save["Result"]["PersistedRevision"].get<std::uint64_t>();
		Check(Save["Result"]["History"]["CanUndo"].get<bool>(),
			"Save preserves authoritative Undo history");
		auto UndoAfterSave = call("Undo", Json::object(), "test-token");
		auto UndoAfterSaveChanges = call("PollChanges", Json::object(), "test-token");
		Check(UndoAfterSave["Ok"].get<bool>() &&
			UndoAfterSaveChanges["Result"]["ProjectState"]["AuthoritativeRevision"] == SavedRevision + 1 &&
			UndoAfterSaveChanges["Result"]["ProjectState"]["PersistedRevision"] == SavedRevision &&
			UndoAfterSaveChanges["Result"]["ProjectState"]["Dirty"].get<bool>(),
			"Undo after Save advances monotonic revision, preserves PersistedRevision, and becomes dirty");
		auto RedoAfterSave = call("Redo", Json::object(), "test-token");
		auto RedoAfterSaveChanges = call("PollChanges", Json::object(), "test-token");
		Check(RedoAfterSave["Ok"].get<bool>() &&
			RedoAfterSaveChanges["Result"]["ProjectState"]["AuthoritativeRevision"] == SavedRevision + 2 &&
			RedoAfterSaveChanges["Result"]["ProjectState"]["PersistedRevision"] == SavedRevision &&
			RedoAfterSaveChanges["Result"]["ProjectState"]["Dirty"].get<bool>(),
			"Redo after Save independently advances revision without changing the persistence checkpoint");
		Save = call("SaveProject", Json::object(), "test-token");
		Check(Save["Ok"].get<bool>() && !Save["Result"]["Dirty"].get<bool>(),
			"Save after Undo/Redo persists the final authoritative state without clearing history");
		{
			std::ifstream SavedProject(temporaryRoot / ".gargantuan" / "project.instance.json", std::ios::binary);
			Json SavedDocument;
			SavedProject >> SavedDocument;
			Check(SavedDocument["Version"] == 5,
				"Save preserves the current project instance format version");
		}
		{
			DiskFilesystem ReopenFilesystem(temporaryRoot);
			auto ReopenProject = Project::fromExisting(&ReopenFilesystem);
			auto ReopenedWorld = ReopenProject.DeserializeGame();
			auto Destination = ReopenedWorld->FindFirstDescendant("StructuralDestination");
			auto SurvivingDuplicate = Destination ? Destination->FindFirstChild("StructuralSource", false) : nullptr;
			auto ReopenedPart = std::dynamic_pointer_cast<Part>(ReopenedWorld->FindFirstDescendant("PickTarget"));
			Check(Destination && SurvivingDuplicate &&
				SurvivingDuplicate->GetAttributeValue("Health", ScriptSecurityContext::CoreTrusted()) ==
					std::optional<WireValue>(std::int32_t{42}) &&
				ReopenedWorld->Tags.Has(ReopenedWorld->GetObjectId(), SurvivingDuplicate->GetObjectId(),
					"StructuralTag", ScriptSecurityContext::CoreTrusted()) &&
				SurvivingDuplicate->FindFirstChild("StructuralChild", false),
				"Save/reopen preserves duplicate subtree, reparent, state, and prior deletion");
			Check(ReopenedPart && ReopenedPart->GetAnchored(),
				"Save/reopen preserves authoritative native Bool edits");
			Check(ReopenedPart && std::abs(ReopenedPart->GetTransparency() - 0.25f) < 0.0001f,
				"Save/reopen preserves authoritative native Number edits");
			Check(ReopenedPart && ReopenedPart->GetSize() == glm::vec3(2.0f, 3.0f, 4.0f),
				"Save/reopen preserves authoritative native compound edits");
			Check(ReopenedPart && ReopenedPart->GetCFrame().FuzzyEq(CFrame(
				glm::vec3(0.0f),
				glm::mat3(
					glm::vec3(0.0f, -1.0f, 0.0f),
					glm::vec3(1.0f, 0.0f, 0.0f),
					glm::vec3(0.0f, 0.0f, 1.0f)
				)
			)), "Save/reopen preserves canonical CFrame rotation columns without transposition");
			Check(ReopenedPart && ReopenedPart->GetShape() == Enums::PartType::Ball,
				"Save/reopen preserves authoritative native enum edits");
			ReopenedWorld->Destroy();
		}
		const auto SaveAsRoot = temporaryRoot.parent_path() /
			(temporaryRoot.filename().string() + "-save-as");
		struct SaveAsCleanup {
			std::filesystem::path Root;
			~SaveAsCleanup() { std::filesystem::remove_all(Root); }
		} SaveAsCleanupState{SaveAsRoot};
		const auto ExpectedSaveAsRoot = std::filesystem::weakly_canonical(SaveAsRoot);
		const auto MatchingSaveAsRevision =
			call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
		if (editable != objects.end()) {
			const auto StaleSaveAsRoot = temporaryRoot.parent_path() /
				(temporaryRoot.filename().string() + "-stale-save-as");
			struct StaleSaveAsCleanup {
				std::filesystem::path Root;
				~StaleSaveAsCleanup() { std::filesystem::remove_all(Root); }
			} StaleSaveAsCleanupState{StaleSaveAsRoot};
			const auto StaleDocument = StaleSaveAsRoot / ".gargantuan" / "project.instance.json";
			std::filesystem::create_directories(StaleDocument.parent_path());
			{
				std::ofstream Sentinel(StaleDocument, std::ios::binary);
				Sentinel << "destination-must-remain-unchanged";
			}
			Check(call("SetProperty", {
				{"Object", (*editable)["Id"]}, {"Property", "Name"},
				{"Value", {{"Type", "String"}, {"Value", "ChangedBeforeStaleSaveAs"}}},
			}, "test-token")["Ok"].get<bool>(), "mutation after Save As revision observation succeeds");
			(void)call("PollChanges", Json::object(), "test-token");
			const auto StateBeforeStaleSaveAs = call("GetProjectState", Json::object(), "test-token");
			auto StaleSaveAs = call("SaveProjectAs", {
				{"Destination", StaleSaveAsRoot.string()}, {"ExpectedRevision", MatchingSaveAsRevision},
			}, "test-token");
			const auto StateAfterStaleSaveAs = call("GetProjectState", Json::object(), "test-token");
			std::ifstream Sentinel(StaleDocument, std::ios::binary);
			std::stringstream SentinelContents;
			SentinelContents << Sentinel.rdbuf();
			Check(!StaleSaveAs["Ok"].get<bool>() && StaleSaveAs["Error"]["Code"] == "Conflict" &&
				StateAfterStaleSaveAs["Result"] == StateBeforeStaleSaveAs["Result"] &&
				SentinelContents.str() == "destination-must-remain-unchanged",
				"stale Save As rejects before writing or adopting its destination");
		}
		const auto CurrentSaveAsRevision =
			call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
		auto SaveAs = call("SaveProjectAs", {
			{"Destination", SaveAsRoot.string()}, {"ExpectedRevision", CurrentSaveAsRevision},
		}, "test-token");
		Check(SaveAs["Ok"].get<bool>() &&
			SaveAs["Result"]["CurrentDestination"] == ExpectedSaveAsRoot.generic_string() &&
			std::filesystem::is_regular_file(SaveAsRoot / ".gargantuan" / "project.instance.json") &&
			std::filesystem::is_regular_file(SaveAsRoot / ".gargantuan" / "prerun.luau"),
			"Save As persists the existing project format and adopts the destination only after success");
		if (editable != objects.end()) {
			Check(call("SetProperty", {
				{"Object", (*editable)["Id"]}, {"Property", "Name"},
				{"Value", {{"Type", "String"}, {"Value", "DirtyAfterSaveAs"}}},
			}, "test-token")["Ok"].get<bool>(), "post-Save-As mutation succeeds");
			(void)call("PollChanges", Json::object(), "test-token");
		}
		auto StateBeforeFailedSaveAs = call("GetProjectState", Json::object(), "test-token");
		const auto InvalidSaveAsDestination = SaveAsRoot / "not-a-directory";
		{
			std::ofstream InvalidDestinationFile(InvalidSaveAsDestination);
			InvalidDestinationFile << "occupied";
		}
		auto FailedSaveAs = call("SaveProjectAs", {{"Destination", InvalidSaveAsDestination.string()}}, "test-token");
		auto StateAfterFailedSaveAs = call("GetProjectState", Json::object(), "test-token");
		Check(!FailedSaveAs["Ok"].get<bool>() && FailedSaveAs["Error"]["Code"] == "InvalidDestination" &&
			StateAfterFailedSaveAs["Result"]["CurrentDestination"] == ExpectedSaveAsRoot.generic_string() &&
			StateAfterFailedSaveAs["Result"] == StateBeforeFailedSaveAs["Result"] &&
			StateAfterFailedSaveAs["Result"]["Dirty"].get<bool>(),
			"failed Save As preserves the prior destination, persisted revision, and dirty state");
		if (editable != objects.end()) {
			auto BeforeRaceState = call("GetProjectState", Json::object(), "test-token");
			host.SetPersistenceCheckpointForTesting([&] {
				auto DuringSaveMutation = call("SetProperty", {
					{"Object", (*editable)["Id"]}, {"Property", "Name"},
					{"Value", {{"Type", "String"}, {"Value", "MutationDuringSave"}}},
				}, "test-token");
				Check(DuringSaveMutation["Ok"].get<bool>(),
					"deterministic mutation commits while the captured save is before replacement");
			});
			auto RacedSave = call("SaveProject", Json::object(), "test-token");
			host.SetPersistenceCheckpointForTesting({});
			const auto CapturedRevision = BeforeRaceState["Result"]["AuthoritativeRevision"].get<std::uint64_t>();
			Check(RacedSave["Ok"].get<bool>() && RacedSave["Result"]["PersistedRevision"] == CapturedRevision &&
				RacedSave["Result"]["AuthoritativeRevision"] == CapturedRevision + 1 &&
				RacedSave["Result"]["Dirty"].get<bool>(),
				"Save reports persisted revision N and remains dirty when a mutation commits at N+1");
			std::ifstream RacedFile(SaveAsRoot / ".gargantuan" / "project.instance.json", std::ios::binary);
			std::stringstream RacedContents;
			RacedContents << RacedFile.rdbuf();
			Check(RacedContents.str().find("MutationDuringSave") == std::string::npos,
				"raced Save file contains exactly the captured revision rather than later state");
			(void)call("PollChanges", Json::object(), "test-token");
		}

		auto captureBeforeConfiguration = call("CaptureViewport", Json::object(), "test-token");
		Check(
			!captureBeforeConfiguration["Ok"].get<bool>() &&
				captureBeforeConfiguration["Error"]["Code"] == "ViewportRequired",
			"viewport capture requires bounded configuration"
		);
		auto oversizedViewport = call("ConfigureViewport", {{"Width", 4096}, {"Height", 2160}}, "test-token");
		Check(
			!oversizedViewport["Ok"].get<bool>() && oversizedViewport["Error"]["Code"] == "ViewportTooLarge",
			"viewport configuration enforces dimension and pixel bounds"
		);
		auto configuredViewport = call("ConfigureViewport", {{"Width", 320}, {"Height", 200}}, "test-token");
		Check(
			configuredViewport["Ok"].get<bool>() && configuredViewport["Result"]["Format"] == "RGB8",
			"EditorHost negotiates a bounded RGB viewport surface"
		);
		Check(configuredViewport["Result"]["GraphicsQuality"].is_null(), "viewport graphics override starts absent");
		const auto BeforeGraphicsProject = call("GetProjectState", Json::object(), "test-token");
		const auto GraphicsViewport = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"GraphicsQuality", {{"RenderQuality", "Custom"}, {"BloomQuality", "Off"}, {"Antialiasing", "FXAA"}, {"ShadowQuality", "Off"}}}}, "test-token");
		Check(GraphicsViewport["Ok"].get<bool>() && GraphicsViewport["Result"]["Generation"] != configuredViewport["Result"]["Generation"] &&
			GraphicsViewport["Result"]["GraphicsQuality"]["Antialiasing"] == "FXAA" &&
			GraphicsViewport["Result"]["GraphicsQuality"]["ShadowQuality"] == "Off",
			"graphics capture is accepted lazily and refreshes the viewport generation");
		const auto GraphicsState = call("GetViewportPresentationState", Json::object(), "test-token");
		Check(GraphicsState["Result"]["GraphicsQuality"] == GraphicsViewport["Result"]["GraphicsQuality"] &&
			GraphicsState["Result"]["CaptureGraphics"].is_null() && GraphicsState["Result"]["GpuBackend"].is_null(),
			"headless configuration reports requested settings without claiming native capture application");
		for (const auto &Invalid : std::vector<Json>{
			{{"Antialiasing", "Temporal"}}, {{"ShadowQuality", "Ultra"}}, {{"RenderQuality", "Extreme"}}, {{"BloomQuality", "Unknown"}},
			{{"Antialiasing", true}}, {{"Antialiasing", std::string(17, 'A')}}, {{"RenderDistance", 256}}, {{"Fog", "Off"}},
			Json::array(), Json("FXAA")}) {
			const auto Rejected = call("ConfigureViewport", {{"Width", 640}, {"Height", 400}, {"GraphicsQuality", Invalid}}, "test-token");
			const auto Preserved = call("GetViewportPresentationState", Json::object(), "test-token");
			Check(!Rejected["Ok"].get<bool>() &&
				(Rejected["Error"]["Code"] == "InvalidGraphicsQuality" || Rejected["Error"]["Code"] == "MalformedRequest") &&
				Preserved["Result"]["GraphicsQuality"] == GraphicsState["Result"]["GraphicsQuality"] &&
				Preserved["Result"]["Generation"] == GraphicsState["Result"]["Generation"],
				"bad graphics values/types/unknown fields preserve accepted policy and viewport generation");
		}
		const auto MixedQuality = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"GraphicsQuality", nullptr}, {"EffectsQuality", Json::object()}}, "test-token");
		Check(!MixedQuality["Ok"].get<bool>() && MixedQuality["Error"]["Code"] == "MalformedRequest",
			"effects and graphics policy objects cannot be combined ambiguously");
		const auto OmittedGraphics = call("ConfigureViewport", {{"Width", 320}, {"Height", 200}}, "test-token");
		Check(OmittedGraphics["Result"]["GraphicsQuality"] == GraphicsViewport["Result"]["GraphicsQuality"] &&
			OmittedGraphics["Result"]["Generation"] == GraphicsViewport["Result"]["Generation"],
			"omitting graphics retains the override without invalidating the current generation");
		const auto PartialGraphics = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"GraphicsQuality", {{"ShadowQuality", "High"}}}}, "test-token");
		Check(PartialGraphics["Result"]["GraphicsQuality"]["ShadowQuality"] == "High" &&
			PartialGraphics["Result"]["GraphicsQuality"]["Antialiasing"] == "FXAA" &&
			PartialGraphics["Result"]["GraphicsQuality"]["BloomQuality"] == "Off",
			"partial graphics updates retain accepted AA and effect choices");
		const auto ClearedGraphics = call("ConfigureViewport", {{"Width", 320}, {"Height", 200}, {"GraphicsQuality", nullptr}}, "test-token");
		Check(ClearedGraphics["Result"]["GraphicsQuality"].is_null() &&
			ClearedGraphics["Result"]["Generation"] != PartialGraphics["Result"]["Generation"] &&
			call("GetProjectState", Json::object(), "test-token")["Result"] == BeforeGraphicsProject["Result"],
			"clearing graphics refreshes capture and never changes project authority, dirty state or saved settings");
		auto EffectsViewport = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"EffectsQuality", {{"RenderQuality", "Custom"}, {"BloomQuality", "Off"}, {"AmbientOcclusionQuality", "Ultra"}}}}, "test-token");
		Check(EffectsViewport["Ok"].get<bool>(), "viewport accepts local effect policy without initializing a GPU");
		auto InvalidEffectsViewport = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"EffectsQuality", {{"AmbientOcclusionQuality", "Arbitrary"}}}}, "test-token");
		Check(!InvalidEffectsViewport["Ok"].get<bool>() && InvalidEffectsViewport["Error"]["Code"] == "InvalidEffectQuality",
			"viewport rejects unknown quality values before replacing accepted policy");
		auto UnknownEffectsViewport = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"EffectsQuality", {{"AuthoritativeLighting", true}}}}, "test-token");
		Check(!UnknownEffectsViewport["Ok"].get<bool>() && UnknownEffectsViewport["Error"]["Code"] == "MalformedRequest",
			"viewport rejects unknown effect policy fields");
		const auto BeforeRejectedQuality = call("GetViewportPresentationState", Json::object(), "test-token");
		for (const auto *Field : {"EffectsQuality", "GraphicsQuality"}) {
			const auto Rejected = call("ConfigureViewport", {{"Width", 640}, {"Height", 400},
				{Field, {{"RenderQuality", false}, {"NotASetting", "High"}}}}, "test-token");
			Check(Rejected.at("Error").at("Code") == "MalformedRequest" &&
				Rejected.at("Error").at("Message").get<std::string>().starts_with("Unknown viewport"),
				"unknown quality keys fail before malformed values independently of input order");
		}
		Check(call("GetViewportPresentationState", Json::object(), "test-token").at("Result") ==
			BeforeRejectedQuality.at("Result"),
			"rejected quality patches leave dimensions, generations and accepted settings alone");
		const auto LegacyAa = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"EffectsQuality", {{"Antialiasing", "FXAA"}}}}, "test-token");
		Check(!LegacyAa["Ok"].get<bool>() && LegacyAa["Error"]["Code"] == "MalformedRequest",
			"EffectsQualityV1 retains its original closed seven-field contract");
		const auto InheritedGraphics = call("ConfigureViewport", {{"Width", 320}, {"Height", 200},
			{"GraphicsQuality", {{"Antialiasing", "FXAA"}}}}, "test-token");
		Check(InheritedGraphics["Result"]["GraphicsQuality"]["RenderQuality"] == "Custom" &&
			InheritedGraphics["Result"]["GraphicsQuality"]["BloomQuality"] == "Off" &&
			InheritedGraphics["Result"]["GraphicsQuality"]["AmbientOcclusionQuality"] == "Ultra",
			"first AA-only override inherits the retained effects policy rather than changing unrelated effects");
		(void)call("ConfigureViewport", {{"Width", 320}, {"Height", 200}, {"GraphicsQuality", nullptr}}, "test-token");
		(void)call("ConfigureViewport", {{"Width", 320}, {"Height", 200}, {"EffectsQuality", {{"RenderQuality", "High"},
			{"BloomQuality", "Authored"}, {"AmbientOcclusionQuality", "Authored"}}}}, "test-token");
		auto invalidCamera = call("SetViewportCamera", {
			{"Position", {0.0, 0.0, 10.0}}, {"Target", {0.0, 0.0, 10.0}}
		}, "test-token");
		Check(
			!invalidCamera["Ok"].get<bool>() && invalidCamera["Error"]["Code"] == "InvalidCamera",
			"viewport camera rejects coincident position and target"
		);
		auto camera = call("SetViewportCamera", {
			{"Position", {0.0, 0.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}}, {"FieldOfView", 70.0}
		}, "test-token");
		Check(camera["Ok"].get<bool>(), "EditorHost applies an absolute viewport camera command");
		auto cameraChanges = call("PollChanges", Json::object(), "test-token");
		Check(
			cameraChanges["Ok"].get<bool>() && cameraChanges["Result"]["Records"].empty(),
			"viewport camera session state does not enter the document journal"
		);
		auto picked = call("PickViewport", {{"X", 159.5}, {"Y", 99.5}}, "test-token");
		const auto PreviewOff = call("GetGuiPreview", Json::object(), "test-token");
		const auto BadPreview = call("SetGuiPreview", {{"Enabled", true}, {"Width", 100}}, "test-token");
		Check(PreviewOff["Ok"].get<bool>() && PreviewOff["Result"]["Enabled"] == false &&
			!BadPreview["Ok"].get<bool>() && BadPreview["Error"]["Code"] == "MalformedRequest",
			"GUI preview starts off and requires a complete design resolution");
		auto pickTarget = std::find_if(objects.begin(), objects.end(), [](const Json &object) {
			return object["Name"] == "PickTarget";
		});
		if (!picked["Ok"].get<bool>() || pickTarget == objects.end() ||
			picked["Result"]["Object"] != (*pickTarget)["Id"])
			std::cerr << "[Renderer:ViewportTest] Expected "
				<< (pickTarget == objects.end() ? Json(nullptr) : (*pickTarget)["Id"])
				<< ", received " << picked.dump() << '\n';
		Check(
			picked["Ok"].get<bool>() && pickTarget != objects.end() &&
				picked["Result"]["Object"] == (*pickTarget)["Id"],
			"viewport picking returns the selected Part ObjectId"
		);
		if (LatestFrameMailbox::IsSupported()) {
			auto LatestTransport = call("OpenViewportTransport", {
				{"Transport", "LatestFrameMailbox"}, {"Version", 2}, {"PixelFormat", "BGRA8"}
			}, "test-token");
			Check(
				LatestTransport["Ok"].get<bool>() &&
					LatestTransport["Result"]["SlotCount"] == LatestFrameMailboxLayout::SlotCount &&
					LatestTransport["Result"]["MappingBytes"] == LatestFrameMailboxLayout::MappingBytes,
				"EditorHost opens the bounded latest-frame viewport mailbox"
			);
			auto LargeViewport = call("ConfigureViewport", {{"Width", 1280}, {"Height", 720}}, "test-token");
			Check(
				LargeViewport["Ok"].get<bool>() && LargeViewport["Result"]["ViewportVersion"] == 2 &&
					LargeViewport["Result"]["Format"] == "BGRA8" && LargeViewport["Result"]["Generation"] > 0,
				"latest-frame viewport supports a normal 1280 by 720 editor surface"
			);
			const auto LargeGeneration = LargeViewport["Result"]["Generation"].get<std::uint64_t>();
			auto SameLargeViewport = call("ConfigureViewport", {{"Width", 1280}, {"Height", 720}}, "test-token");
			Check(
				SameLargeViewport["Ok"].get<bool>() &&
					SameLargeViewport["Result"]["Generation"].get<std::uint64_t>() == LargeGeneration,
				"an unchanged viewport size does not churn presentation generations"
			);
			auto SmallViewport = call("ConfigureViewport", {{"Width", 320}, {"Height", 200}}, "test-token");
			Check(
				SmallViewport["Ok"].get<bool>() &&
					SmallViewport["Result"]["Generation"].get<std::uint64_t>() != LargeGeneration,
				"viewport resize retires the prior generation"
			);
			auto CameraRevision = call("SetViewportCamera", {
				{"Position", {1.0, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
				{"FieldOfView", 70.0}, {"CameraRevision", 10}
			}, "test-token");
			auto StaleCamera = call("SetViewportCamera", {
				{"Position", {2.0, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
				{"FieldOfView", 70.0}, {"CameraRevision", 9}
			}, "test-token");
			Check(
				CameraRevision["Ok"].get<bool>() && CameraRevision["Result"]["CameraRevision"] == 10 &&
					!StaleCamera["Ok"].get<bool>() && StaleCamera["Error"]["Code"] == "StaleCamera",
				"coalesced camera state cannot be replaced by an older revision"
			);
			std::vector<std::uint8_t> TestPresentationPixels;
			RenderProjection TestViewportProjection;
			std::vector<RenderPublicationId> PlayApplied;
			std::vector<RenderPublicationId> PlayCaptured;
			RenderPublicationPtr LastCapturedPublication;
			std::size_t PlayFullPublications = 0;
			bool CheckPlayPublicationOrder = false;
			host.SetViewportCaptureForTesting([&](RenderPublicationPtr Publication) {
				if (!Publication) throw std::invalid_argument("test viewport capture requires a publication");
				LastCapturedPublication = Publication;
				if (CheckPlayPublicationOrder) {
					if (TestViewportProjection.GetLastPublicationId() != Publication->Id)
						throw std::logic_error("test capture missed one or more Play publications");
					PlayCaptured.push_back(Publication->Id);
				}
				const auto Width = Publication->Frame.ViewportWidth;
				const auto Height = Publication->Frame.ViewportHeight;
				TestPresentationPixels.assign(static_cast<std::size_t>(Width) * Height * 4, 0x7f);
				return EditorViewportCaptureView{
					.Width = Width,
					.Height = Height,
					.BgraPixels = std::span<const std::uint8_t>(TestPresentationPixels),
					.RenderSubmission = std::chrono::microseconds(7),
					.GpuReadbackWait = std::chrono::microseconds(11),
					.CpuExtraction = std::chrono::microseconds(5),
					.Total = std::chrono::microseconds(23),
				};
			}, [&](RenderPublicationPtr Publication) {
				if (!CheckPlayPublicationOrder) return;
				(void)TestViewportProjection.Apply(*Publication);
				PlayApplied.push_back(Publication->Id);
				PlayFullPublications += Publication->FullResync;
			});
			auto InvalidCadence = call("StartViewportPresentation", {{"FrameRateMode", "20"}}, "test-token");
			Check(
				!InvalidCadence["Ok"].get<bool>() && InvalidCadence["Error"]["Code"] == "InvalidFrameRateMode",
				"live viewport cadence rejects unsupported timer-style polling rates"
			);
			auto StartedPresentation = call("StartViewportPresentation", {{"FrameRateMode", "Adaptive"}}, "test-token");
			const auto StartedGeneration = StartedPresentation["Result"]["Generation"].get<std::uint64_t>();
			auto RepeatedStart = call("StartViewportPresentation", {{"FrameRateMode", "Adaptive"}}, "test-token");
			Check(
				RepeatedStart["Ok"].get<bool>() &&
					RepeatedStart["Result"]["Generation"].get<std::uint64_t>() == StartedGeneration,
				"starting an already-active presentation session is idempotent"
			);
			host.PumpViewportPresentationForTesting();
			auto FirstPresentationState = call("GetViewportPresentationState", Json::object(), "test-token");
			host.PumpViewportPresentationForTesting();
			auto SecondPresentationState = call("GetViewportPresentationState", Json::object(), "test-token");
			const auto &VisualDiagnostics=SecondPresentationState["Result"]["VisualDiagnostics"];
			Check(VisualDiagnostics["Version"]==1 && VisualDiagnostics["BoundedPreparation"].is_boolean() &&
				VisualDiagnostics["TerrainPublicationAvailable"].is_boolean() && VisualDiagnostics["TerrainPublicationComplete"].is_boolean() &&
				VisualDiagnostics["TerrainRequestedDraws"].is_number_unsigned() && VisualDiagnostics["TerrainChosenDraws"].is_number_unsigned() &&
				VisualDiagnostics["TerrainBlendPalettesReady"].is_number_unsigned() &&
				VisualDiagnostics["TerrainBlendDrawCalls"].is_number_unsigned(),
				"viewport presentation exposes bounded read-only visual diagnostics");
			if (!(StartedPresentation["Ok"].get<bool>() && FirstPresentationState["Result"]["LatestSequence"] > 0 &&
				SecondPresentationState["Result"]["LatestSequence"] > FirstPresentationState["Result"]["LatestSequence"] &&
				SecondPresentationState["Result"]["PresentationFailures"] == 0))
				std::cerr << "[Renderer:ViewportPresentationTest] first=" << FirstPresentationState.dump()
					<< " second=" << SecondPresentationState.dump() << '\n';
			Check(
				StartedPresentation["Ok"].get<bool>() && FirstPresentationState["Result"]["LatestSequence"] > 0 &&
					SecondPresentationState["Result"]["LatestSequence"] > FirstPresentationState["Result"]["LatestSequence"] &&
					SecondPresentationState["Result"]["PresentationFailures"] == 0,
				"latest-frame presentation replaces frames monotonically without a capture request"
			);
			bool InjectViewportFailure = true;
			const auto &Visible = FirstPresentationState["Result"];
			Json PresentedPick{{"X", 159.5}, {"Y", 99.5}, {"Mailbox", LatestTransport["Result"]["Name"]},
				{"FrameNumber", Visible["LatestSequence"]}, {"Generation", Visible["Generation"]},
				{"CameraRevision", Visible["CameraRevision"]}};
			Check(call("PickPresentedViewportV1", PresentedPick, "test-token")["Ok"] == true,
				"presented pick accepts a recent frame when world and camera are unchanged");
			for (const auto &Field : {"Mailbox", "FrameNumber", "Generation", "CameraRevision"}) {
				auto Stale = PresentedPick;
				if (std::string_view(Field) == "Mailbox") Stale[Field] = "retired-engine-mailbox";
				else Stale[Field] = std::numeric_limits<std::uint64_t>::max();
				Check(call("PickPresentedViewportV1", Stale, "test-token")["Error"]["Code"] == "StaleFrame",
					"presented pick rejects a foreign transport or superseded frame identity");
			}
			auto CameraCommand = [&](Json Position, Json Target) {
				return call("SetViewportCamera", {{"Position", Position}, {"Target", Target},
					{"FieldOfView", 70.0}, {"CameraRevision", 10}}, "test-token");
			};
			Check(CameraCommand({1,2,10}, {0,0,0})["Ok"] == true &&
				call("PickPresentedViewportV1", PresentedPick, "test-token")["Ok"] == true,
				"an identical camera retry retains the displayed frame");
			Check(CameraCommand({.5,.5,.05}, {.5,.5,-1})["Ok"] == true &&
				call("PickPresentedViewportV1", PresentedPick, "test-token")["Error"]["Code"] == "StaleFrame",
				"reusing a camera revision for a different ray retires the displayed frame");
			if (WorkspaceObject != objects.end()) {
				const auto Scope = snapshot["Result"]["Snapshot"]["Cursor"]["Scope"];
				const auto WorkspaceId = (*WorkspaceObject)["Id"];
				auto Create = [&](const char *Class, const Json &Parent) {
					auto Result = call("CreateInstance", {{"ClassSchemaId", SchemaId::FromNativeName("Engine", Class).ToString()},
						{"DefinitionVersion", 1}, {"Parent", Parent}}, "test-token");
					return Result.at("Result").at("Object");
				};
				const auto Room = Create("SpatialRegion", WorkspaceId);
				const auto Grid = Create("BlockGrid", Room);
				for (const int Z : {0, -3}) {
					const Json Cell = {0,0,Z};
					auto Read = call("ReadBlockGridCell", {{"Scope", Scope}, {"Object", Grid}, {"Cell", Cell}}, "test-token");
					auto Edit = call("EditBlockGridRegion", {{"Scope", Scope}, {"Object", Grid}, {"Cell", Cell},
						{"MaxExclusive", {1,1,Z+1}}, {"Definition", "Stone"}, {"Revision", Read.at("Result").at("Revision")}}, "test-token");
					Check(Edit["Ok"] == true, "the normal authoring path places the two regional fixture cells");
				}
				auto NewFrame = [&] {
					host.PumpViewportPresentationForTesting();
					auto State = call("GetViewportPresentationState", Json::object(), "test-token").at("Result");
					auto Params = PresentedPick;
					Params["FrameNumber"] = State["LatestSequence"];
					Params["Generation"] = State["Generation"];
					Params["CameraRevision"] = State["CameraRevision"];
					return Params;
				};
				auto Select = [&](const Json &Domain) {
					return call("SetEditorSpatialView", {{"Scope", Scope}, {"Object", Domain}}, "test-token").at("Ok") == true;
				};
				auto AuthoredRevision = [&] {
					return call("GetProjectState", Json::object(), "test-token").at("Result").at("AuthoritativeRevision");
				};
				const auto DefaultFrame = NewFrame();
				const auto Revision = AuthoredRevision();
				Check(Select(Room) && AuthoredRevision() == Revision &&
					call("PickPresentedViewportV1", DefaultFrame, "test-token")["Error"]["Code"] == "StaleFrame",
					"a spatial view switch rejects the previous frame at the same authored revision");
				const auto RegionalFrame = NewFrame();
				auto Hit = call("PickPresentedViewportV1", RegionalFrame, "test-token");
				Check(Hit["Ok"] == true && Hit["Result"]["Object"] == Grid && Hit["Result"]["Cell"] == Json::array({0,0,-3}) &&
					Hit["Result"]["LocalNormal"] == Json::array({0,0,1}),
					"the presented regional view skips its clipped cell and picks the deeper visible face");
				Check(Select(WorkspaceId) && call("PickPresentedViewportV1", RegionalFrame, "test-token")["Error"]["Code"] == "StaleFrame" &&
					call("PickPresentedViewportV1", DefaultFrame, "test-token")["Error"]["Code"] == "StaleFrame",
					"returning to Workspace cannot revive a receipt from either past view");
				auto Returned = call("PickPresentedViewportV1", NewFrame(), "test-token");
				Check(Returned["Ok"] == true && Returned["Result"]["Object"] != Grid, "Workspace picks exclude the coincident room grid");
				const auto SetGui = [&](bool Enabled) {
					return call("SetGuiPreview", {{"Enabled", Enabled}, {"Width", 320}, {"Height", 200}}, "test-token")["Ok"] == true;
				};
				const auto StaleScenePick = [&](const Json &Frame) {
					return call("PickPresentedViewportV1", Frame, "test-token")["Error"]["Code"] == "StaleFrame";
				};
				const auto BeforeGui = NewFrame();
				Check(SetGui(true), "GUI preview enters on the same edit mailbox");
				const auto GuiFrame = NewFrame();
				Check(call("PickPresentedViewportV1", GuiFrame, "test-token")["Error"]["Code"] == "GuiPreviewActive",
					"scene picking is unavailable while the GUI bitmap is displayed");
				Check(SetGui(false) && StaleScenePick(BeforeGui) && StaleScenePick(GuiFrame),
					"the former scene and GUI bitmaps cannot pick a 3D object after returning to the scene");
				const auto FreshScene = NewFrame();
				Check(SetGui(false) && call("PickPresentedViewportV1", FreshScene, "test-token")["Ok"] == true,
					"an idempotent preview setting retains the current scene receipt");

				bool SwitchedDuringCapture = false;
				host.SetViewportPresentationCheckpointForTesting([&](std::string_view Stage) {
					if (Stage == "BeforePublish" && !SwitchedDuringCapture) {
						SwitchedDuringCapture = true;
						Check(SetGui(true) && SetGui(false), "a local view changes after native scene capture");
					}
				});
				const auto Crossed = NewFrame();
				host.SetViewportPresentationCheckpointForTesting({});
				Check(SwitchedDuringCapture && StaleScenePick(Crossed) && StaleScenePick(FreshScene) &&
					call("PickPresentedViewportV1", NewFrame(), "test-token")["Ok"] == true,
					"publishing an in-flight captured bitmap cannot revive a retired receipt");
				Check(call("DestroyInstance", {{"Object", Room}}, "test-token")["Ok"] == true, "regional pick fixture retires");
			}
			(void)CameraCommand({1,2,10}, {0,0,0});
			host.SetViewportPresentationCheckpointForTesting([&](std::string_view Stage) {
				if (InjectViewportFailure && Stage == "BeforePublish") {
					InjectViewportFailure = false;
					throw std::runtime_error("injected viewport publish failure");
				}
			});
			host.PumpViewportPresentationForTesting();
			auto FailedPresentationState = call("GetViewportPresentationState", Json::object(), "test-token");
			host.SetViewportPresentationCheckpointForTesting({});
			host.PumpViewportPresentationForTesting();
			auto RecoveredPresentationState = call("GetViewportPresentationState", Json::object(), "test-token");
			Check(
				FailedPresentationState["Result"]["PresentationFailures"] == 1 &&
					FailedPresentationState["Result"]["LastFailure"] == "injected viewport publish failure" &&
					FailedPresentationState["Result"]["MostRecentFailure"] == "injected viewport publish failure" &&
					RecoveredPresentationState["Result"]["LatestSequence"] >
						FailedPresentationState["Result"]["LatestSequence"] &&
					RecoveredPresentationState["Result"]["LastFailure"].is_null() &&
					RecoveredPresentationState["Result"]["MostRecentFailure"] == "injected viewport publish failure",
				"a presentation-stage fault retires renderer state and the next frame recovers"
			);
			auto RecoveryState = RecoveredPresentationState;
			for (const std::string InjectedStage : {"BeforeCapture", "AfterCapture"}) {
				bool InjectStage = true;
				host.SetViewportPresentationCheckpointForTesting(
					[&](std::string_view Stage) {
						if (InjectStage && Stage == InjectedStage) {
							InjectStage = false;
							throw std::runtime_error("injected viewport " + InjectedStage + " failure");
						}
					}
				);
				host.PumpViewportPresentationForTesting();
				auto StageFailureState = call("GetViewportPresentationState", Json::object(), "test-token");
				host.SetViewportPresentationCheckpointForTesting({});
				host.PumpViewportPresentationForTesting();
				auto StageRecoveryState = call("GetViewportPresentationState", Json::object(), "test-token");
				Check(
					StageFailureState["Result"]["PresentationFailures"].get<std::uint64_t>() ==
						RecoveryState["Result"]["PresentationFailures"].get<std::uint64_t>() + 1 &&
						StageFailureState["Result"]["LastFailure"] ==
							"injected viewport " + InjectedStage + " failure" &&
						StageRecoveryState["Result"]["LatestSequence"] >
							StageFailureState["Result"]["LatestSequence"] &&
						StageRecoveryState["Result"]["LastFailure"].is_null(),
					"render/readback fault injection retires the broken viewport state and recovers"
				);
				RecoveryState = std::move(StageRecoveryState);
			}
			const auto FailuresBeforePlay = RecoveryState["Result"]["PresentationFailures"];
			auto PresentationPlay = call("StartPlaySession", Json::object(), "test-token");
			const auto PresentationPlayId = PresentationPlay["Result"]["PlaySessionId"];
			CheckPlayPublicationOrder = true;
			host.PumpViewportPresentationForTesting();
			Check(!PlayApplied.empty() && PlayFullPublications == 1 && PlayCaptured.size() == 1 &&
				PlayCaptured.back() == PlayApplied.back(),
				"first Play capture applies the full publication and all queued deltas");
			const auto AppliedBefore = PlayApplied.size();
			const auto CapturedBefore = PlayCaptured.size();
			const auto PriorPublication = PlayCaptured.empty() ? InvalidRenderPublicationId : PlayCaptured.back();
			host.PumpPlaySessionForTesting();
			// The presentation pump performs one additional Play step before drawing.
			host.PumpViewportPresentationForTesting();
			auto BatchedPlayPresentationState = call("GetViewportPresentationState", Json::object(), "test-token");
			Check(
				PresentationPlay["Ok"].get<bool>() &&
					BatchedPlayPresentationState["Result"]["Mode"] == "Play" &&
					BatchedPlayPresentationState["Result"]["PlaySessionId"] == PresentationPlayId &&
					BatchedPlayPresentationState["Result"]["PresentationFailures"] == FailuresBeforePlay &&
					BatchedPlayPresentationState["Result"]["LastFailure"].is_null() &&
					PlayApplied.size() == AppliedBefore + 2 && PlayFullPublications == 1 &&
					PlayCaptured.size() == CapturedBefore + 1 &&
					PlayApplied[AppliedBefore] == PriorPublication + 1 && PlayApplied.back() == PriorPublication + 2 &&
					PlayCaptured.back() == PlayApplied.back(),
				"two Play deltas apply in order before one newest-frame capture"
			);
			auto PresentationStop = call(
				"StopPlaySession", {{"PlaySessionId", PresentationPlayId}}, "test-token"
			);
			CheckPlayPublicationOrder = false;
			host.PumpViewportPresentationForTesting();
			auto EditAfterPlayPresentationState = call("GetViewportPresentationState", Json::object(), "test-token");
			Check(
				PresentationStop["Ok"].get<bool>() &&
					EditAfterPlayPresentationState["Result"]["Mode"] == "Edit" &&
					EditAfterPlayPresentationState["Result"]["PlaySessionId"].is_null() &&
					EditAfterPlayPresentationState["Result"]["PresentationFailures"] == FailuresBeforePlay,
				"Play to Edit retires the runtime generation without flashing a stale Play frame"
			);
			const auto PreviewSnapshot = call("GetSnapshot", Json::object(), "test-token");
			const auto &PreviewObjects = PreviewSnapshot["Result"]["Snapshot"]["Objects"];
			const auto Starter = std::ranges::find_if(PreviewObjects, [](const Json &Object) {
				return Object["Name"] == "StarterGui";
			});
			Check(Starter != PreviewObjects.end(), "editor projects expose the canonical StarterGui");
			if (Starter != PreviewObjects.end()) {
				const auto Screen = call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "ScreenGui").ToString()},
					{"DefinitionVersion", 1}, {"Parent", (*Starter)["Id"]}, {"Name", "AuthoringPreviewScreen"},
				}, "test-token");
				const auto Button = call("CreateInstance", {
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "TextButton").ToString()},
					{"DefinitionVersion", 1}, {"Parent", Screen["Result"]["Object"]}, {"Name", "AuthoringPreviewButton"},
					{"InitialProperties", Json::array({Json{
						{"DeclaringClassSchemaId", SchemaId::FromNativeName("Engine", "GuiObject").ToString()},
						{"DeclaringDefinitionVersion", 1}, {"Property", "Size"},
						{"Value", JsonCodec::EncodeWireValue(WireUDim2{{0, 50}, {0, 40}})},
					}})},
				}, "test-token");
				Check(Screen["Ok"].get<bool>() && Button["Ok"].get<bool>(), "Studio creates a GUI template with ordinary authoring commands");
				const auto Baseline = call("GetProjectState", Json::object(), "test-token");
				(void)call("PollChanges", Json::object(), "test-token");
				const auto Before = call("GetViewportPresentationState", Json::object(), "test-token");
				const auto Enabled = call("SetGuiPreview", {{"Enabled", true}, {"Width", 100}, {"Height", 200}}, "test-token");
				Check(Enabled["Ok"].get<bool>() && Enabled["Result"]["Enabled"] == true &&
					Enabled["Result"]["Generation"] == Before["Result"]["Generation"] &&
					Enabled["Result"]["X"] == 110 && Enabled["Result"]["DisplayWidth"] == 100,
					"portrait preview preserves the active transport and fits its design into a centered rectangle");
				host.PumpViewportPresentationForTesting();
				const auto Frame = call("GetViewportPresentationState", Json::object(), "test-token");
				Check(LastCapturedPublication && !LastCapturedPublication->GetUi().Batches.empty() &&
					Frame["Result"]["Mode"] == "Edit", "GUI authoring uses an ordinary edit frame with runtime UI batches");
				host.PumpViewportPresentationForTesting();
				const auto Pick = call("PickGuiPreview", {{"X", 120.0}, {"Y", 10.0},
					{"FrameNumber", Frame["Result"]["LatestSequence"]}, {"Generation", Frame["Result"]["Generation"]}},
					"test-token");
				Check(Pick["Ok"].get<bool>() && Pick["Result"]["Object"] == Button["Result"]["Object"] &&
					Pick["Result"]["Bounds"]["X"] == 110 && Pick["Result"]["Bounds"]["Width"] == 50 &&
					!Pick["Result"].contains("Layout"),
					"preview picking uses the previously displayed layout and authoring object identity");
				const Json LayoutRequest{{"Object", Button["Result"]["Object"]}, {"IncludeLayout", true},
					{"FrameNumber", Frame["Result"]["LatestSequence"]}, {"Generation", Frame["Result"]["Generation"]}};
				const auto Layout = call("PickGuiPreview", LayoutRequest, "test-token");
				Check(Layout["Ok"] == true && Layout["Result"]["Object"] == Button["Result"]["Object"] &&
					Layout["Result"]["Bounds"] == Pick["Result"]["Bounds"] && Layout["Result"]["Layout"]["Scale"] == 1 &&
					Layout["Result"]["Layout"]["AxisAligned"] == true && Layout["Result"]["Layout"]["Clipped"] == false &&
					Layout["Result"]["Layout"]["Revision"] == Baseline["Result"]["AuthoritativeRevision"] &&
					Layout["Result"]["Layout"]["LayoutPositionsX"] == false && Layout["Result"]["Layout"]["LayoutSizesY"] == false,
					"layout lookup uses the displayed authored revision, projection, scale and runtime restrictions");
				auto UnrelatedLayout = LayoutRequest;
				UnrelatedLayout["Object"] = (*Starter)["Id"];
				const auto UnrelatedResult = call("PickGuiPreview", UnrelatedLayout, "test-token");
				Check(UnrelatedResult["Ok"] == true && UnrelatedResult["Result"]["Object"].is_null() &&
					UnrelatedResult["Result"]["Revision"] == Baseline["Result"]["AuthoritativeRevision"],
					"objects outside committed layout are not exposed by layout lookup");
				const auto WrongGeneration = call("PickGuiPreview", {{"X", 120.0}, {"Y", 10.0},
					{"FrameNumber", Frame["Result"]["LatestSequence"]},
					{"Generation", Frame["Result"]["Generation"].get<std::uint64_t>() + 1}}, "test-token");
				Check(!WrongGeneration["Ok"].get<bool>() && WrongGeneration["Error"]["Code"] == "StaleFrame",
					"GUI preview rejects a frame from another viewport generation");
				const auto InvalidRoot = temporaryRoot / "invalid-open";
				const auto InvalidConfig = InvalidRoot / ".gargantuan";
				std::filesystem::create_directories(InvalidConfig);
				{
					std::ofstream InvalidDocument(InvalidConfig / "project.instance.json", std::ios::binary);
					InvalidDocument << "{\"Version\":5,";
				}
				const auto InvalidPreRun = InvalidConfig / "prerun.luau";
				std::filesystem::copy_file(temporaryRoot / ".gargantuan" / "prerun.luau", InvalidPreRun);
				const auto &Lifecycle = GetRuntimeSchemaLifecycle();
				const auto Registry = Lifecycle.GetActiveRegistry();
				const auto SchemaGeneration = Lifecycle.GetActiveGeneration();
				for (const bool MatchingSchema : {true, false}) {
					if (!MatchingSchema) std::filesystem::remove(InvalidPreRun);
					const auto FailedOpen = call("OpenProject", {{"Root", InvalidRoot.string()}}, "test-token");
					const auto CurrentPreview = call("GetGuiPreview", Json::object(), "test-token");
					const auto CurrentChanges = call("PollChanges", Json::object(), "test-token");
					const auto RetainedPick = call("PickGuiPreview", {{"X", 120.0}, {"Y", 10.0},
						{"FrameNumber", Frame["Result"]["LatestSequence"]}, {"Generation", Frame["Result"]["Generation"]}},
						"test-token");
					Check(!FailedOpen["Ok"].get<bool>() && FailedOpen["Error"]["Code"] == "RequestRejected" &&
						GetRuntimeSchemaLifecycle().GetActiveRegistry() == Registry &&
						GetRuntimeSchemaLifecycle().GetActiveGeneration() == SchemaGeneration &&
						call("GetProjectState", Json::object(), "test-token")["Result"] == Baseline["Result"] &&
						CurrentPreview["Result"] == Enabled["Result"] &&
						CurrentChanges["Ok"].get<bool>() && CurrentChanges["Result"]["Records"].empty() &&
						RetainedPick["Ok"].get<bool>() && RetainedPick["Result"] == Pick["Result"],
						MatchingSchema ? "malformed same-schema replacement preserves the document, cursor and captured preview"
							: "cross-schema JSON preflight preserves the document, cursor and captured preview");
				}
				for (int Repeat = 0; Repeat < 9; ++Repeat) host.PumpViewportPresentationForTesting();
				const auto AgedLayout = call("PickGuiPreview", LayoutRequest, "test-token");
				Check(AgedLayout["Ok"] == false && AgedLayout["Error"]["Code"] == "StaleFrame",
					"layout lookup refuses a retired frame even if the authored object and revision are unchanged");
				const auto Disabled = call("SetGuiPreview", {{"Enabled", false}}, "test-token");
				host.PumpViewportPresentationForTesting();
				Check(Disabled["Ok"].get<bool>() && Disabled["Result"]["Enabled"] == false &&
					LastCapturedPublication && LastCapturedPublication->GetUi().Batches.empty() &&
					call("GetProjectState", Json::object(), "test-token")["Result"] == Baseline["Result"] &&
					call("PollChanges", Json::object(), "test-token")["Result"]["Records"].empty(),
					"preview toggle and picking leave authored state, journal and history untouched");
				(void)call("SetGuiPreview", {{"Enabled", true}}, "test-token");
				host.PumpViewportPresentationForTesting();
				for (const char *Mode : {"X", "None"}) {
					const auto Changed = call("SetProperty", {{"Object", Button["Result"]["Object"]},
						{"Property", "AutomaticSize"}, {"ClassSchemaId", SchemaId::FromNativeName("Engine", "TextButton").ToString()},
						{"ClassDefinitionVersion", 1}, {"DeclaringClassSchemaId", SchemaId::FromNativeName("Engine", "GuiObject").ToString()},
						{"DeclaringDefinitionVersion", 1}, {"Value", JsonCodec::EncodeWireValue(WireEnumItem{"AutomaticSize", Mode})}}, "test-token");
					host.PumpViewportPresentationForTesting();
					const auto Presented = call("GetViewportPresentationState", Json::object(), "test-token");
					const auto LayoutMode = call("PickGuiPreview", {{"Object", Button["Result"]["Object"]}, {"IncludeLayout", true},
						{"FrameNumber", Presented["Result"]["LatestSequence"]}, {"Generation", Presented["Result"]["Generation"]}}, "test-token");
					Check(Changed["Ok"] == true && LayoutMode["Ok"] == true &&
						LayoutMode["Result"]["Layout"]["LayoutSizesX"] == (std::string_view(Mode) == "X") &&
						LayoutMode["Result"]["Layout"]["LayoutSizesY"] == false,
						"current mailbox frame follows an authored AutomaticSize write on a previously independent root");
				}
				const auto List = call("CreateInstance", {{"ClassSchemaId", SchemaId::FromNativeName("Engine", "UIListLayout").ToString()},
					{"DefinitionVersion", 1}, {"Parent", Screen["Result"]["Object"]}, {"Name", "AuthoringPreviewLayout"}}, "test-token");
				(void)call("SetGuiPreview", {{"Enabled", true}}, "test-token");
				host.PumpViewportPresentationForTesting();
				const auto FitFrame = call("GetViewportPresentationState", Json::object(), "test-token");
				const auto FitLayout = call("PickGuiPreview", {{"Object", Button["Result"]["Object"]}, {"IncludeLayout", true},
					{"FrameNumber", FitFrame["Result"]["LatestSequence"]}, {"Generation", FitFrame["Result"]["Generation"]}}, "test-token");
				Check(List["Ok"] == true && FitLayout["Ok"] == true && FitLayout["Result"]["Bounds"]["X"] == 0 &&
					FitLayout["Result"]["Layout"]["LayoutPositionsY"] == true &&
					FitLayout["Result"]["Layout"]["LayoutPositionsX"] == false,
					"fit mode reports the actual list-controlled axis from the current committed layout");
				(void)call("SetGuiPreview", {{"Enabled", false}}, "test-token");
				(void)call("DestroyInstance", {{"Object", Screen["Result"]["Object"]}}, "test-token");
			}
			auto StoppedPresentation = call("StopViewportPresentation", Json::object(), "test-token");
			auto RepeatedStop = call("StopViewportPresentation", Json::object(), "test-token");
			Check(
				StoppedPresentation["Ok"].get<bool>() &&
					StoppedPresentation["Result"]["Generation"].get<std::uint64_t>() != StartedGeneration &&
					RepeatedStop["Result"]["Generation"] == StoppedPresentation["Result"]["Generation"],
				"stopping presentation retires the active viewport generation exactly once"
			);
			host.SetViewportCaptureForTesting({});
			// Delayed optional images use their submission witnesses, never the
			// owner's newer camera/publication. The fake owns three completion slots.
			host.SetViewportEditImageLimitForTesting(3);
			struct QueuedViewportFrame {
				EditorViewportPresentationTicket Ticket;
				RenderPublicationPtr Publication;
			};
			std::array<std::optional<QueuedViewportFrame>, EditorViewportPresentationSlots> QueuedFrames;
			std::optional<QueuedViewportFrame> CompleteFrame;
			RenderProjection AsyncProjection;
			std::uint64_t AsyncSequence = 0, BusyFrames = 0, BusyFullFrames = 0, AsyncApplied = 0, AsyncCancelled = 0, AsyncRecoveries = 0;
			bool AsyncRequiresFull = false;
			std::vector<RenderPublicationId> AsyncAppliedIds;
			const auto ApplyAsync = [&](RenderPublicationPtr Publication) {
				if (AsyncProjection.GetLastPublicationId() != Publication->Id) {
					(void)AsyncProjection.Apply(*Publication);
					++AsyncApplied; AsyncAppliedIds.push_back(Publication->Id);
				}
			};
			host.SetViewportAsyncForTesting([&](RenderPublicationPtr Publication) -> std::optional<EditorViewportPresentationTicket> {
				ApplyAsync(Publication);
				for (std::uint32_t Slot = 0; Slot < QueuedFrames.size(); ++Slot) {
					if (QueuedFrames[Slot]) continue;
					if (AsyncRequiresFull && !Publication->FullResync) throw std::logic_error("test native projection requires full recovery");
					if (AsyncRequiresFull) ++AsyncRecoveries;
					AsyncRequiresFull = false;
					const EditorViewportPresentationTicket Ticket{++AsyncSequence, Slot};
					QueuedFrames[Slot] = QueuedViewportFrame{Ticket, std::move(Publication)};
					return Ticket;
				}
				++BusyFrames;
				if (Publication->FullResync) ++BusyFullFrames;
				AsyncRequiresFull = true;
				return std::nullopt;
			}, [&]() -> std::optional<EditorViewportPresentationFrame> {
				if (!CompleteFrame) return std::nullopt;
				const auto Frame = std::exchange(CompleteFrame, std::nullopt);
				if (QueuedFrames[Frame->Ticket.Slot] && QueuedFrames[Frame->Ticket.Slot]->Ticket.Sequence == Frame->Ticket.Sequence)
					QueuedFrames[Frame->Ticket.Slot].reset();
				const auto &Source = Frame->Publication->Frame;
				TestPresentationPixels.assign(static_cast<std::size_t>(Source.ViewportWidth) * Source.ViewportHeight * 4, 0x7f);
				return EditorViewportPresentationFrame{Frame->Ticket, {
					.Width = Source.ViewportWidth, .Height = Source.ViewportHeight, .BgraPixels = TestPresentationPixels}};
			}, [&] { ++AsyncCancelled; }, ApplyAsync, [&] {
				const auto Pending = static_cast<std::uint32_t>(std::ranges::count_if(QueuedFrames, [](const auto &Frame) { return bool(Frame); }));
				return EditorViewportPresentationReadiness{Pending < QueuedFrames.size(), AsyncRequiresFull, Pending};
			});
			const auto AsyncCamera = call("SetViewportCamera", {{"Position", {2.0, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
				{"FieldOfView", 70.0}, {"CameraRevision", 1000}}, "test-token");
			(void)call("StartViewportPresentation", {{"FrameRateMode", "Uncapped"}}, "test-token");
			const auto AsyncBefore = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
			for (int Index = 0; Index < 4; ++Index) host.PumpViewportPresentationForTesting();
			Check(BusyFrames == 0 && BusyFullFrames == 0 && AsyncApplied == 3 &&
				call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["ProducedFrames"] == AsyncBefore["ProducedFrames"],
				"a held Edit image defers extraction without breaking the native publication chain or waiting");
			const auto SubmittedCamera = AsyncCamera["Result"]["CameraRevision"];
			const auto Frozen = *QueuedFrames[2];
			(void)call("SetViewportCamera", {{"Position", {2.0, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
				{"FieldOfView", 70.0}, {"CameraRevision", 1001}}, "test-token");
			CompleteFrame = Frozen;
			host.PumpViewportPresentationForTesting();
			const auto Delayed = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
			Check(Delayed["ProducedFrames"].get<std::uint64_t>() == AsyncBefore["ProducedFrames"].get<std::uint64_t>() + 1 &&
				Delayed["SourceRevision"] == Frozen.Publication->Id && Delayed["CameraRevision"] == SubmittedCamera && AsyncRecoveries == 0 &&
				!QueuedFrames[2]->Publication->FullResync,
				"a delayed image publishes its exact capture-time camera and source, not the newest owner state");
			const auto CancelsBeforeMotion = AsyncCancelled;
			for (std::uint64_t Index = 0; Index < 12; ++Index) {
				CompleteFrame = *QueuedFrames[2];
				// Reuse the revision on alternate changed rays, then advance it.
				(void)call("SetViewportCamera", {{"Position", {3.0 + Index, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
					{"FieldOfView", 70.0}, {"CameraRevision", 1001 + Index / 2}}, "test-token");
				host.PumpViewportPresentationForTesting();
				const auto Motion = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
				Check(Motion["ProducedFrames"].get<std::uint64_t>() == Delayed["ProducedFrames"].get<std::uint64_t>() + Index + 1 &&
					call("PickPresentedViewportV1", {{"X", 1.0}, {"Y", 1.0}, {"Mailbox", LatestTransport["Result"]["Name"]},
						{"FrameNumber", Motion["LatestSequence"]}, {"Generation", Motion["Generation"]},
						{"CameraRevision", Motion["CameraRevision"]}}, "test-token")["Error"]["Code"] == "StaleFrame",
					"continuous camera motion delivers completed images while denying the retired ray's pick receipt");
			}
			Check(AsyncCancelled == CancelsBeforeMotion,
				"camera motion does not cancel pending images and starve presentation");
			const auto BeforeResize = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
			const auto OldSize = *QueuedFrames[2];
			(void)call("ConfigureViewport", {{"Width", 64}, {"Height", 32}}, "test-token");
			CompleteFrame = OldSize;
			host.PumpViewportPresentationForTesting();
			Check(call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["ProducedFrames"] == BeforeResize["ProducedFrames"],
				"a completed old-size image cannot cross the resize generation");
			const auto BeforeStop = *QueuedFrames[2];
			(void)call("StopViewportPresentation", Json::object(), "test-token");
			CompleteFrame = BeforeStop;
			host.PumpViewportPresentationForTesting();
			Check(call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["ProducedFrames"] == BeforeResize["ProducedFrames"] && AsyncCancelled >= 2,
				"stopped presentation retires delayed images without publishing them");
			QueuedFrames = {};
			(void)call("CloseViewportTransport", Json::object(), "test-token");
			(void)call("OpenViewportTransport", {{"Transport", "LatestFrameMailbox"}, {"Version", 2}, {"PixelFormat", "BGRA8"}}, "test-token");
			(void)call("StartViewportPresentation", {{"FrameRateMode", "Uncapped"}}, "test-token");
			CompleteFrame = Frozen;
			host.PumpViewportPresentationForTesting();
			Check(call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["LatestSequence"] == 0,
				"replacing the transport cannot reuse a retired completion receipt");
			if (Starter != PreviewObjects.end()) {
				const auto Screen = call("CreateInstance", {{"ClassSchemaId", SchemaId::FromNativeName("Engine", "ScreenGui").ToString()},
					{"DefinitionVersion", 1}, {"Parent", (*Starter)["Id"]}, {"Name", "DelayedPreviewScreen"}}, "test-token");
				const auto Button = call("CreateInstance", {{"ClassSchemaId", SchemaId::FromNativeName("Engine", "TextButton").ToString()},
					{"DefinitionVersion", 1}, {"Parent", Screen["Result"]["Object"]}, {"Name", "DelayedPreviewButton"},
					{"InitialProperties", Json::array({Json{{"DeclaringClassSchemaId", SchemaId::FromNativeName("Engine", "GuiObject").ToString()},
						{"DeclaringDefinitionVersion", 1}, {"Property", "Size"},
						{"Value", JsonCodec::EncodeWireValue(WireUDim2{{0, 50}, {0, 40}})}}})}}, "test-token");
				Check(Screen["Ok"] == true && Button["Ok"] == true, "delayed GUI fixture creates authored layout");
				(void)call("SetGuiPreview", {{"Enabled", true}, {"Width", 100}, {"Height", 200}}, "test-token");
				QueuedFrames = {};
				host.PumpViewportPresentationForTesting();
				const auto OldLayout = *QueuedFrames[0];
				const auto OldLayoutRevision = call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"];
				const auto ChangedSize = call("SetProperty", {{"Object", Button["Result"]["Object"]}, {"Property", "Size"},
					{"ClassSchemaId", SchemaId::FromNativeName("Engine", "TextButton").ToString()}, {"ClassDefinitionVersion", 1},
					{"DeclaringClassSchemaId", SchemaId::FromNativeName("Engine", "GuiObject").ToString()},
					{"DeclaringDefinitionVersion", 1}, {"Value", JsonCodec::EncodeWireValue(WireUDim2{{0, 20}, {0, 40}})}}, "test-token");
				Check(ChangedSize["Ok"] == true, "delayed GUI fixture applies an accepted size mutation");
				const auto NewLayoutRevision = call("GetProjectState", Json::object(), "test-token")["Result"]["AuthoritativeRevision"];
				host.PumpViewportPresentationForTesting();
				const auto NewLayout = *QueuedFrames[1];
				const auto LayoutReceipt = [&]() {
					const auto Frame = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
					const auto Pick = call("PickGuiPreview", {{"Object", Button["Result"]["Object"]}, {"IncludeLayout", true},
						{"FrameNumber", Frame["LatestSequence"]}, {"Generation", Frame["Generation"]}}, "test-token");
					Check(Pick["Ok"] == true, "delayed GUI layout receipt remains available for its displayed frame");
					return Pick["Result"];
				};
				CompleteFrame = OldLayout;
				host.PumpViewportPresentationForTesting();
				const auto OldReceipt = LayoutReceipt();
				const auto OldWidth = OldReceipt["Bounds"]["Width"].get<float>();
				CompleteFrame = NewLayout;
				host.PumpViewportPresentationForTesting();
				const auto NewReceipt = LayoutReceipt();
				const auto NewWidth = NewReceipt["Bounds"]["Width"].get<float>();
				const bool CorrectLayout = std::abs(OldWidth - 8.0f) < .001f && std::abs(NewWidth - 3.2f) < .001f &&
					OldReceipt["Revision"] == OldLayoutRevision && NewReceipt["Revision"] == NewLayoutRevision && NewLayoutRevision > OldLayoutRevision;
				if (!CorrectLayout) std::cerr << "[Renderer:DelayedGui] Mutation=" << ChangedSize.dump()
					<< " Old=" << OldReceipt.dump() << " New=" << NewReceipt.dump() << '\n';
				Check(CorrectLayout,
					"delayed GUI pixels retain their captured immutable layout instead of borrowing the latest one");
				(void)call("SetGuiPreview", {{"Enabled", false}}, "test-token");
				(void)call("DestroyInstance", {{"Object", Screen["Result"]["Object"]}}, "test-token");
			}
			const auto BeforeGuiEpoch = call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["LatestSequence"];
			(void)call("SetGuiPreview", {{"Enabled", true}}, "test-token");
			QueuedFrames = {};
			host.PumpViewportPresentationForTesting();
			const auto GuiCompletion = *QueuedFrames[0];
			(void)call("SetGuiPreview", {{"Enabled", false}}, "test-token");
			CompleteFrame = GuiCompletion;
			host.PumpViewportPresentationForTesting();
			Check(call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["LatestSequence"] == BeforeGuiEpoch,
				"a delayed GUI image cannot cross back into the scene picking epoch");
			QueuedFrames = {}; AsyncRequiresFull = false; AsyncProjection.Clear(); AsyncAppliedIds.clear();
			const auto AsyncPlay = call("StartPlaySession", Json::object(), "test-token");
			Check(AsyncPlay["Ok"] == true, "async backpressure fixture starts Play");
			for (int Index = 0; Index < 3; ++Index) host.PumpViewportPresentationForTesting();
			const auto AppliedAtFull = AsyncAppliedIds.size();
			const auto SubmittedAtFull = AsyncSequence;
			const auto PreviousId = AsyncAppliedIds.back();
			host.PumpPlaySessionForTesting(); host.PumpPlaySessionForTesting();
			host.PumpViewportPresentationForTesting();
			Check(AsyncAppliedIds.size() == AppliedAtFull + 3 && AsyncAppliedIds[AppliedAtFull] == PreviousId + 1 &&
				AsyncAppliedIds.back() == PreviousId + 3 && AsyncSequence == SubmittedAtFull && AsyncRequiresFull,
				"a full native ring consumes every ordered Play delta on CPU without submitting native work");
			const auto RecoveriesBeforePlay = AsyncRecoveries;
			CompleteFrame = *QueuedFrames[2];
			host.PumpViewportPresentationForTesting(); // drains CPU before requesting one fresh full source
			host.PumpViewportPresentationForTesting(); // next runtime step supplies that full publication
			Check(AsyncRecoveries == RecoveriesBeforePlay + 1 && AsyncSequence == SubmittedAtFull + 1 &&
				QueuedFrames[2]->Publication->FullResync && !AsyncRequiresFull,
				"Play resumes native presentation from one current full publication after capacity returns");
			QueuedFrames = {}; CompleteFrame.reset(); AsyncRequiresFull = true;
			(void)call("ConfigureViewport", {{"Width", 80}, {"Height", 40}}, "test-token");
			const auto RecoveriesBeforeResize = AsyncRecoveries;
			host.PumpViewportPresentationForTesting();
			Check(QueuedFrames[0] && QueuedFrames[0]->Publication->FullResync &&
				QueuedFrames[0]->Publication->Frame.ViewportWidth == 80 &&
				QueuedFrames[0]->Publication->Frame.ViewportHeight == 40 &&
				AsyncRecoveries == RecoveriesBeforeResize + 1,
				"Play resize admits its already queued full current-sized publication");
			CompleteFrame = *QueuedFrames[0];
			host.PumpViewportPresentationForTesting();
			Check(QueuedFrames[0] && !QueuedFrames[0]->Publication->FullResync &&
				AsyncRecoveries == RecoveriesBeforeResize + 1,
				"the step after Play resize remains incremental instead of rebuilding a redundant full scene");
			(void)call("StopPlaySession", {{"PlaySessionId", AsyncPlay["Result"]["PlaySessionId"]}}, "test-token");
			(void)call("StopViewportPresentation", Json::object(), "test-token");
			QueuedFrames = {}; CompleteFrame.reset(); AsyncRequiresFull = false; AsyncProjection.Clear();
			host.SetViewportEditImageLimitForTesting(1);
			(void)call("StartViewportPresentation", {{"FrameRateMode", "Uncapped"}}, "test-token");
			host.PumpViewportPresentationForTesting();
			const auto HeldEdit = *QueuedFrames[0];
			const auto HeldApplied = AsyncApplied;
			const auto HeldSequence = AsyncSequence;
			(void)call("SetViewportCamera", {{"Position", {7.0, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
				{"FieldOfView", 70.0}, {"CameraRevision", 3000}}, "test-token");
			host.PumpViewportPresentationForTesting();
			Check(AsyncApplied == HeldApplied && AsyncSequence == HeldSequence && !AsyncRequiresFull,
				"the single-image Edit profile coalesces a new camera without generating or losing a publication");
			CompleteFrame = HeldEdit;
			host.PumpViewportPresentationForTesting();
			Check(AsyncSequence == HeldSequence + 1 && QueuedFrames[0] &&
				QueuedFrames[0]->Publication->Id == HeldEdit.Publication->Id + 1 &&
				!QueuedFrames[0]->Publication->FullResync &&
				QueuedFrames[0]->Publication->Frame.Camera.Position == glm::vec3(7.0f, 2.0f, 10.0f),
				"completion admits the newest Edit camera against the retained native delta base");
			const auto BeforeReplay = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
			const auto Replacement = *QueuedFrames[0];
			CompleteFrame = HeldEdit;
			host.PumpViewportPresentationForTesting();
			Check(call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["ProducedFrames"] ==
				BeforeReplay["ProducedFrames"], "a replayed ticket cannot publish another slot occupant");
			CompleteFrame = Replacement;
			host.PumpViewportPresentationForTesting();
			const auto AfterReplay = call("GetViewportPresentationState", Json::object(), "test-token")["Result"];
			Check(AfterReplay["ProducedFrames"] == BeforeReplay["ProducedFrames"].get<std::uint64_t>() + 1 &&
				AfterReplay["CameraRevision"] == 3000, "a stale ticket cannot consume the replacement witness");
			(void)call("StopViewportPresentation", Json::object(), "test-token");
			host.SetViewportAsyncForTesting({}, {}, {});
			// Exercise the real owner loop, including its input reader and EOF.
			// The last admitted camera must be captured in its service turn rather
			// than waiting behind one more old-camera render or the next request.
			glm::vec3 LastQueuedCamera{-1.0f};
			host.SetViewportCaptureForTesting([&](RenderPublicationPtr Publication) {
				LastQueuedCamera = Publication->Frame.Camera.Position;
				const auto Width = Publication->Frame.ViewportWidth;
				const auto Height = Publication->Frame.ViewportHeight;
				TestPresentationPixels.assign(static_cast<std::size_t>(Width) * Height * 4, 0x7f);
				return EditorViewportCaptureView{.Width = Width, .Height = Height, .BgraPixels = TestPresentationPixels};
			});
			(void)call("StartViewportPresentation", {{"FrameRateMode", "Uncapped"}}, "test-token");
			const Json QueuedCamera{{"Version", EditorHostProtocolVersion}, {"RequestId", "queued-camera"},
				{"SessionToken", "test-token"}, {"Method", "SetViewportCamera"},
				{"Params", {{"Position", {9.0, 2.0, 10.0}}, {"Target", {0.0, 0.0, 0.0}},
					{"FieldOfView", 70.0}, {"CameraRevision", 10000}}}};
			std::istringstream QueuedInput(QueuedCamera.dump() + "\n");
			std::ostringstream QueuedOutput;
			Check(host.Run(QueuedInput, QueuedOutput) == 0 && LastQueuedCamera == glm::vec3(9.0f, 2.0f, 10.0f) &&
				call("GetViewportPresentationState", Json::object(), "test-token")["Result"]["CameraRevision"] == 10000,
				"the owner services a queued camera before recording its next image, including before EOF");
			(void)call("StopViewportPresentation", Json::object(), "test-token");
			host.SetViewportCaptureForTesting({});
			(void)call("CloseViewportTransport", Json::object(), "test-token");
		}

		auto Abandoned = call("BeginTransaction", {{"Label", "Replaced Session"}}, "test-token");
		const auto AbandonedId = Abandoned["Result"]["TransactionId"];
		auto ReplacedProject = call("OpenProject", {{"Root", SaveAsRoot.string()}}, "test-token");
		Check(
			Abandoned["Ok"].get<bool>() &&
				ReplacedProject["Ok"].get<bool>() &&
				!ReplacedProject["Result"]["ProjectState"]["History"]["CanUndo"].get<bool>() &&
				!ReplacedProject["Result"]["ProjectState"]["History"]["CanRedo"].get<bool>() &&
				!call("CommitTransaction", {{"TransactionId", AbandonedId}}, "test-token")["Ok"].get<bool>(),
			"project replacement clears history/cursor and old transaction identity cannot affect the new project"
		);

		auto malformed = Json::parse(host.HandleRequest(std::string(EditorHostMaximumRequestBytes + 1, 'x')));
		Check(!malformed["Ok"].get<bool>() && malformed["Error"]["Code"] == "MalformedRequest", "EditorHost rejects oversized direct requests before parsing");
	}

	void TestLuauExceptionBoundary() {
		lua_State *L = luaL_newstate();
		lua_pushcfunction(L, [](lua_State *state) {
			return gargantuan::InvokeNativeCallback(state, []() -> int { throw std::runtime_error("native failure"); });
		}, "throwing_native");
		int status = lua_pcall(L, 0, 0, 0);
		Check(status != LUA_OK, "native exception becomes a Luau error");
		Check(std::string(lua_tostring(L, -1)) == "native failure", "Luau error preserves native diagnostic");
		lua_pop(L, 1);
		lua_pushcfunction(L, [](lua_State *state) {
			return gargantuan::InvokeNativeCallback(state, [state]() -> int {
				luaL_error(state, "direct Luau error");
				return 0;
			});
		}, "direct_luau_error");
		status = lua_pcall(L, 0, 0, 0);
		Check(status != LUA_OK, "existing Luau errors pass through the native guard");
		Check(std::string(lua_tostring(L, -1)) == "direct Luau error", "native guard preserves Luau diagnostics");
		lua_close(L);
	}

	void TestScriptCoroutineRegistryRoot() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		auto ScriptValue = std::make_shared<Script>();
		ScriptValue->SetName("RegistryRootProbe");
		ScriptValue->SetSource("task.wait(60)");
		ScriptValue->SetParent(Game);
		{
			ScriptEngine Engine(Game);
			lua_pushinteger(Engine.L, 777);
			const auto IncomingTop = lua_gettop(Engine.L);
			Engine.RunBootstrapScript(ScriptValue);
			Check(ScriptValue->Status == ScriptStatus::Yielded && ScriptValue->Thread &&
				ScriptValue->ThreadReference != LUA_NOREF,
				"yielded Script retains a rooted coroutine");
			Check(lua_gettop(Engine.L) == IncomingTop && lua_tointeger(Engine.L, -1) == 777,
				"Script execution preserves the caller's main Luau stack");
			const auto Thread = ScriptValue->Thread;
			lua_settop(Engine.L, 0);
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			lua_getref(Engine.L, ScriptValue->ThreadReference);
			Check(lua_type(Engine.L, -1) == LUA_TTHREAD && lua_tothread(Engine.L, -1) == Thread,
				"yielded Script coroutine remains registry-rooted after main-stack reset and full GC");
			lua_pop(Engine.L, 1);
		}
		Check(ScriptValue->Thread == nullptr && ScriptValue->ThreadReference == LUA_NOREF,
			"ScriptEngine teardown releases the rooted coroutine before closing Luau");
		Game->Destroy();
	}

	void TestCompletedScriptRootRetirement() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		{
			ScriptEngine Engine(Game);
			auto Finished = std::make_shared<Script>();
			Finished->SetSource("return 42");
			Finished->SetParent(Game);
			Engine.RunBootstrapScript(Finished);
			Check(Finished->Status == ScriptStatus::Finished && Finished->Thread == nullptr &&
				Finished->ThreadReference == LUA_NOREF,
				"finished Script retires its own completed coroutine root");
			Finished->SetParent(std::nullopt);
			std::weak_ptr<Script> FinishedWeak = Finished;
			Finished.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(FinishedWeak.expired(),
				"unparented finished Script releases after external owners leave");

			auto Failed = std::make_shared<Script>();
			Failed->SetSource("error('retirement probe')");
			Failed->SetParent(Game);
			Engine.RunBootstrapScript(Failed);
			Check(Failed->Status == ScriptStatus::Error && Failed->Thread == nullptr &&
				Failed->ThreadReference == LUA_NOREF &&
				Failed->ErrorMessage.find("retirement probe") != std::string::npos,
				"errored Script retains its diagnostic but retires its coroutine root");
			Failed->SetParent(std::nullopt);
			std::weak_ptr<Script> FailedWeak = Failed;
			Failed.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(FailedWeak.expired(),
				"unparented errored Script releases after external owners leave");

			auto Waiting = std::make_shared<Script>();
			Waiting->SetSource("task.wait(0); return 7");
			Waiting->SetParent(Game);
			Engine.RunBootstrapScript(Waiting);
			Check(Waiting->Status == ScriptStatus::Yielded && Waiting->Thread &&
				Waiting->ThreadReference != LUA_NOREF,
				"task.wait keeps the original Script coroutine rooted while yielded");
			Waiting->SetParent(std::nullopt);
			std::weak_ptr<Script> WaitingWeak = Waiting;
			Waiting.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(!WaitingWeak.expired(), "yielded Script survives without an external owner");
			Engine.Threads.Step();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(WaitingWeak.expired(),
				"task.wait completion retires the original Script root after resume");

			auto WaitingError = std::make_shared<Script>();
			WaitingError->SetSource("task.wait(0); error('resumed retirement probe')");
			WaitingError->SetParent(Game);
			Engine.RunBootstrapScript(WaitingError);
			Check(WaitingError->Status == ScriptStatus::Yielded,
				"errored task.wait Script first yields");
			Engine.Threads.Step();
			Check(WaitingError->Status == ScriptStatus::Error && WaitingError->Thread == nullptr &&
				WaitingError->ThreadReference == LUA_NOREF &&
				WaitingError->ErrorMessage.find("resumed retirement probe") != std::string::npos,
				"task.wait error records its diagnostic and retires the original root");
			WaitingError->SetParent(std::nullopt);
			std::weak_ptr<Script> WaitingErrorWeak = WaitingError;
			WaitingError.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(WaitingErrorWeak.expired(),
				"resumed errored Script releases after external owners leave");

			lua_newtable(Engine.L);
			lua_setglobal(Engine.L, "RetirementCoroutineResults");
			auto BuiltinResumed = std::make_shared<Script>();
			BuiltinResumed->SetSource(R"(
				RetirementCoroutineResults.Target = coroutine.running()
				coroutine.yield()
				return 23
			)");
			BuiltinResumed->SetParent(Game);
			Engine.RunBootstrapScript(BuiltinResumed);
			Check(BuiltinResumed->Status == ScriptStatus::Yielded && BuiltinResumed->Thread,
				"builtin coroutine resume probe first yields its original Script thread");
			BuiltinResumed->SetParent(std::nullopt);
			std::weak_ptr<Script> BuiltinResumedWeak = BuiltinResumed;
			BuiltinResumed.reset();
			auto Resumer = std::make_shared<Script>();
			Resumer->SetSource(R"(
				local Ok, Value = coroutine.resume(RetirementCoroutineResults.Target)
				assert(Ok and Value == 23)
				RetirementCoroutineResults.Target = nil
			)");
			Resumer->SetParent(Game);
			Engine.RunBootstrapScript(Resumer);
			Check(Resumer->Status == ScriptStatus::Finished,
				"Luau builtin resumes the original Script thread to completion");
			Engine.Step();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(BuiltinResumedWeak.expired(),
				"bounded idle reconciliation retires a Script completed by Luau coroutine.resume");
			auto BuiltinClosed = std::make_shared<Script>();
			BuiltinClosed->SetSource(R"(
				RetirementCoroutineResults.Target = coroutine.running()
				coroutine.yield()
				error('closed coroutine should not continue')
			)");
			BuiltinClosed->SetParent(Game);
			Engine.RunBootstrapScript(BuiltinClosed);
			Check(BuiltinClosed->Status == ScriptStatus::Yielded && BuiltinClosed->Thread,
				"builtin coroutine close probe first yields its original Script thread");
			BuiltinClosed->SetParent(std::nullopt);
			std::weak_ptr<Script> BuiltinClosedWeak = BuiltinClosed;
			BuiltinClosed.reset();
			auto Closer = std::make_shared<Script>();
			Closer->SetSource(R"(
				assert(coroutine.close(RetirementCoroutineResults.Target))
				RetirementCoroutineResults.Target = nil
			)");
			Closer->SetParent(Game);
			Engine.RunBootstrapScript(Closer);
			Check(Closer->Status == ScriptStatus::Finished,
				"Luau builtin closes the suspended original Script thread");
			Engine.Step();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(BuiltinClosedWeak.expired(),
				"bounded idle reconciliation retires a Script closed by Luau coroutine.close");

			auto InitialNested = std::make_shared<Script>();
			InitialNested->SetSource(R"(
				local Self = script
				task.spawn(coroutine.running())
				RetirementCoroutineResults.InitialNested = script == Self
				task.wait(0)
				RetirementCoroutineResults.InitialAfterWait = script == Self
			)");
			InitialNested->SetParent(Game);
			Engine.RunBootstrapScript(InitialNested);
			Check(InitialNested->Status == ScriptStatus::Yielded && InitialNested->Thread &&
				InitialNested->ThreadReference != LUA_NOREF,
				"failed self-resume during initial Script Step keeps its mapped original root");
			Engine.Threads.Step();
			Check(InitialNested->Status == ScriptStatus::Finished && InitialNested->Thread == nullptr,
				"original Script completes normally after initial nested resume fails");

			auto ResumedNested = std::make_shared<Script>();
			ResumedNested->SetSource(R"(
				local Self = script
				task.wait(0)
				task.spawn(coroutine.running())
				RetirementCoroutineResults.ResumedNested = script == Self
				task.wait(0)
				RetirementCoroutineResults.ResumedAfterWait = script == Self
			)");
			ResumedNested->SetParent(Game);
			Engine.RunBootstrapScript(ResumedNested);
			Check(ResumedNested->Status == ScriptStatus::Yielded && ResumedNested->Thread,
				"later nested resume probe first yields");
			Engine.Threads.Step();
			Check(ResumedNested->Status == ScriptStatus::Yielded && ResumedNested->Thread &&
				ResumedNested->ThreadReference != LUA_NOREF,
				"failed self-resume during task continuation does not retire active Script");
			Engine.Threads.Step();
			Check(ResumedNested->Status == ScriptStatus::Finished && ResumedNested->Thread == nullptr,
				"later genuine task completion retires original Script after nested error");
			lua_getglobal(Engine.L, "RetirementCoroutineResults");
			for (const char *Field : {"InitialNested", "InitialAfterWait", "ResumedNested", "ResumedAfterWait"}) {
				lua_getfield(Engine.L, -1, Field);
				Check(lua_toboolean(Engine.L, -1),
					"failed nested resume preserves original Script identity through real completion");
				lua_pop(Engine.L, 1);
			}
			lua_pop(Engine.L, 1);

			auto DisabledWhileResuming = std::make_shared<Script>();
			DisabledWhileResuming->SetSource("task.wait(0); script.Enabled = false");
			DisabledWhileResuming->SetParent(Game);
			Engine.RunBootstrapScript(DisabledWhileResuming);
			Engine.Threads.Step();
			Check(DisabledWhileResuming->Status == ScriptStatus::Disabled &&
				DisabledWhileResuming->Thread == nullptr,
				"self-disable during task resume cleans up without restoring Finished state");
			DisabledWhileResuming->Destroy();

			auto DestroyedWhileResuming = std::make_shared<Script>();
			DestroyedWhileResuming->SetSource("task.wait(0); script:Destroy()");
			DestroyedWhileResuming->SetParent(Game);
			Engine.RunBootstrapScript(DestroyedWhileResuming);
			Engine.Threads.Step();
			Check(DestroyedWhileResuming->GetDestroyed() && DestroyedWhileResuming->Thread == nullptr &&
				DestroyedWhileResuming->ThreadReference == LUA_NOREF,
				"self-destroy during task resume retires original root without UAF");

			auto WaitEvent = std::make_shared<Signal<std::monostate>>();
			StackValue<std::shared_ptr<Signal<std::monostate>>>::Push(Engine.L, WaitEvent);
			lua_setglobal(Engine.L, "RetirementWaitSignal");
			auto SignalWaiter = std::make_shared<Script>();
			SignalWaiter->SetSource("RetirementWaitSignal:Wait(); return 1");
			SignalWaiter->SetParent(Game);
			Engine.RunBootstrapScript(SignalWaiter);
			Check(SignalWaiter->Status == ScriptStatus::Yielded && SignalWaiter->Thread,
				"signal waiter keeps its original Script root while waiting");
			SignalWaiter->SetParent(std::nullopt);
			std::weak_ptr<Script> SignalWaiterWeak = SignalWaiter;
			SignalWaiter.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			WaitEvent->Fire({});
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(SignalWaiterWeak.expired(),
				"signal Wait completion retires original Script root after callback");

			auto Event = std::make_shared<Signal<std::monostate>>();
			StackValue<std::shared_ptr<Signal<std::monostate>>>::Push(Engine.L, Event);
			lua_setglobal(Engine.L, "RetirementSignal");
			lua_newtable(Engine.L);
			lua_setglobal(Engine.L, "RetirementResults");
			auto Callback = std::make_shared<Script>();
			Callback->SetName("RetirementCallbacks");
			Callback->SetSource(R"(
				local Self = script
				RetirementResults.Connection = RetirementSignal:Connect(function()
					RetirementResults.Signal = script == Self
				end)
				task.defer(function()
					RetirementResults.Deferred = script == Self
				end)
			)");
			Callback->SetParent(Game);
			Engine.RunBootstrapScript(Callback);
			Check(Callback->Status == ScriptStatus::Finished && Callback->Thread == nullptr &&
				Callback->ThreadReference == LUA_NOREF,
				"callback Script retires its original coroutine before deferred work");
			Callback->SetParent(std::nullopt);
			std::weak_ptr<Script> CallbackWeak = Callback;
			Callback.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(!CallbackWeak.expired(),
				"independently rooted signal and deferred callbacks retain their Script");
			Event->Fire({});
			Engine.Threads.Step();
			lua_getglobal(Engine.L, "RetirementResults");
			for (const char *Field : {"Signal", "Deferred"}) {
				lua_getfield(Engine.L, -1, Field);
				Check(lua_toboolean(Engine.L, -1),
					"callback and deferred task keep their originating Script identity after coroutine GC");
				lua_pop(Engine.L, 1);
			}
			Event->DisconnectAll();
			lua_pushnil(Engine.L);
			lua_setfield(Engine.L, -2, "Connection");
			lua_pop(Engine.L, 1);
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			Check(CallbackWeak.expired(),
				"completed callback Script releases after independent roots retire");
		}
		Game->Destroy();
	}

	void TestScriptSandboxIdentity() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		{
			ScriptEngine Engine(Game);
			auto First = std::make_shared<Script>();
			First->SetName("FirstSandbox");
			First->SetSource(R"(
				task.defer(function()
					IdentityResults.FirstDeferred = script == FirstIdentity
					IdentityResults.FirstDeferredDynamic = getfenv(0).script == FirstIdentity
				end)
				task.wait(0)
				IdentityResults.FirstResumed = script == FirstIdentity
				IdentityResults.FirstResumedDynamic = getfenv(0).script == FirstIdentity
			)");
			First->SetParent(Game);
			auto Second = std::make_shared<Script>();
			Second->SetName("SecondSandbox");
			Second->SetSource(R"(
				task.defer(function()
					IdentityResults.SecondDeferred = script == SecondIdentity
					IdentityResults.SecondDeferredDynamic = getfenv(0).script == SecondIdentity
				end)
				task.wait(0)
				IdentityResults.SecondResumed = script == SecondIdentity
				IdentityResults.SecondResumedDynamic = getfenv(0).script == SecondIdentity
			)");
			Second->SetParent(Game);
			lua_pushstring(Engine.L, "main-script-sentinel");
			lua_setglobal(Engine.L, "script");
			StackValue<std::shared_ptr<Instance>>::Push(Engine.L, First);
			lua_setglobal(Engine.L, "FirstIdentity");
			StackValue<std::shared_ptr<Instance>>::Push(Engine.L, Second);
			lua_setglobal(Engine.L, "SecondIdentity");
			lua_newtable(Engine.L);
			lua_setglobal(Engine.L, "IdentityResults");

			const auto IncomingTop = lua_gettop(Engine.L);
			Engine.RunBootstrapScript(First);
			Engine.RunBootstrapScript(Second);
			Check(lua_gettop(Engine.L) == IncomingTop,
				"per-Script sandbox setup preserves the main VM stack height");
			Check(First->Status == ScriptStatus::Yielded && Second->Status == ScriptStatus::Yielded,
				"both Script coroutines yield before later task callbacks run");
			lua_getglobal(Engine.L, "script");
			Check(lua_type(Engine.L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(Engine.L, -1)) == "main-script-sentinel",
				"Script activation does not overwrite the main VM script global");
			lua_pop(Engine.L, 1);

			Engine.Threads.Step();
			lua_getglobal(Engine.L, "IdentityResults");
			for (const char *Field : {"FirstDeferred", "FirstDeferredDynamic", "FirstResumed",
				"FirstResumedDynamic", "SecondDeferred", "SecondDeferredDynamic", "SecondResumed",
				"SecondResumedDynamic"}) {
				lua_getfield(Engine.L, -1, Field);
				Check(lua_toboolean(Engine.L, -1),
					"deferred and resumed Script callbacks resolve their own Script identity");
				lua_pop(Engine.L, 1);
			}
			lua_pop(Engine.L, 1);
		}
		Game->Destroy();
	}

	void TestManagedScriptRetention() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		{
			ScriptEngine Engine(Game);
			auto Detached = std::make_shared<Script>();
			Engine.RunBootstrapScript(Detached);
			Check(!Detached->Id.IsValid() && Engine.ManagedScripts.size() == 1,
				"tracking a detached bootstrap Script does not publish ObjectId or duplicate ownership");
			Detached->SetParent(Game);
			Detached->SetEnabled(false);
			Detached->SetEnabled(true);
			Engine.RunBootstrapScript(Detached);
			Check(Engine.ManagedScripts.size() == 1,
				"adoption migrates detached Script tracking without another retained weak owner");
			Detached->Destroy();
			Detached.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);

			auto Reused = std::make_shared<Script>();
			Reused->SetSource("return 1");
			Reused->SetParent(Game);
			for (int Index = 0; Index < 1000; ++Index) {
				if (Index != 0) {
					Reused->SetEnabled(false);
					Reused->SetEnabled(true);
				}
				Engine.RunBootstrapScript(Reused);
			}
			Check(Reused->Status == ScriptStatus::Finished && Engine.ManagedScripts.size() == 1,
				"one Script restarted a thousand times has one tracked cleanup entry");
			Reused->Destroy();
			Reused.reset();
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);

			std::weak_ptr<Script> FirstTransient;
			for (int Index = 0; Index < 512; ++Index) {
				auto Transient = std::make_shared<Script>();
				Transient->SetSource("return 1");
				Transient->SetParent(Game);
				if (Index == 0) FirstTransient = Transient;
				Engine.RunBootstrapScript(Transient);
				Transient->Destroy();
				Transient.reset();
				if (Index % 16 == 15) lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			}
			Check(FirstTransient.expired() && Engine.ManagedScripts.size() <= 32,
				"incremental pruning bounds expired Script weak owners during transient churn");
			lua_gc(Engine.L, LUA_GCCOLLECT, 0);
			for (int Index = 0; Index < 8; ++Index) Engine.Step();
			Check(Engine.ManagedScripts.empty(),
				"idle VM steps prune expired Script owners without new registrations");

			auto Survivor = std::make_shared<Script>();
			Survivor->SetSource("return 1");
			Survivor->SetParent(Game);
			for (int Index = 0; Index < 32; ++Index) {
				if (Index != 0) {
					Survivor->SetEnabled(false);
					Survivor->SetEnabled(true);
				}
				Engine.RunBootstrapScript(Survivor);
			}
			Check(Engine.ManagedScripts.size() == 1 && Engine.ManagedScripts.front().second.lock() == Survivor,
				"incremental pruning removes expired owners and retains the live Script once");
		}
		Game->Destroy();
	}

	void TestScriptSelfCleanupDuringResume() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		{
			ScriptEngine Engine(Game);
			lua_pushcfunction(Engine.L, [](lua_State *L) {
				lua_gc(L, LUA_GCCOLLECT, 0);
				return 0;
			}, "ForceFullGc");
			lua_setglobal(Engine.L, "ForceFullGc");

			auto Run = [&](std::string_view Name, std::string_view Source) {
				auto Value = std::make_shared<Script>();
				Value->SetName(std::string(Name));
				Value->SetSource(std::string(Source));
				Value->SetParent(Game);
				const auto IncomingTop = lua_gettop(Engine.L);
				Engine.RunBootstrapScript(Value);
				Check(lua_gettop(Engine.L) == IncomingTop,
					"self-cleaning Script preserves the main Luau stack");
				Check(Value->Thread == nullptr && Value->ThreadReference == LUA_NOREF,
					"self-cleaning Script releases its coroutine only after resume");
				return Value;
			};

			auto Disabled = Run("SelfDisable", R"(
				script.Enabled = false
				ForceFullGc()
				error("after-disable")
			)");
			Check(Disabled->Status == ScriptStatus::Disabled && !Disabled->GetEnabled() &&
				Disabled->ErrorMessage.find("after-disable") != std::string::npos,
				"self-disable retains Disabled state and captures an error after forced GC");

			auto Restart = Run("SelfRestart", R"(
				script.Enabled = false
				script.Enabled = true
				ForceFullGc()
			)");
			Check(Restart->Status == ScriptStatus::Idle && Restart->GetEnabled(),
				"self-disable followed by enable preserves the requested Idle restart");

			auto Destroyed = Run("SelfDestroy", R"(
				script:Destroy()
				ForceFullGc()
				error("after-destroy")
			)");
			Check(Destroyed->GetDestroyed() && Destroyed->Status == ScriptStatus::Disabled &&
				Destroyed->ErrorMessage.find("after-destroy") != std::string::npos,
				"self-destroy retains destroyed state and captures an error after forced GC");
		}
		Game->Destroy();
	}

	void TestScriptQueueReentrantMutation() {
		using namespace gargantuan;
		auto Game = std::make_shared<DataModel>();
		{
			ScriptEngine Engine(Game);
			auto Unbind = Game->BindDescendants([&](const std::shared_ptr<Instance> &Value) {
				if (auto ScriptValue = std::dynamic_pointer_cast<Script>(Value))
					Engine.ScriptQueue.insert(ScriptValue);
			});
			auto Removed = Game->DescendantRemoved->Connect([&](const std::shared_ptr<Instance> &Value) {
				if (auto ScriptValue = std::dynamic_pointer_cast<Script>(Value))
					Engine.ScriptQueue.erase(ScriptValue);
			});
			auto First = std::make_shared<Script>();
			First->SetName("FirstQueued");
			First->SetSource("script.Name = 'UnexpectedEarlyRun'");
			First->SetParent(Game);
			auto Second = std::make_shared<Script>();
			Second->SetName("SecondQueued");
			Second->SetSource("script.Name = 'UnexpectedEarlyRun'");
			Second->SetParent(Game);
			auto Late = std::make_shared<Script>();
			Late->SetName("LateQueued");
			Late->SetSource("script.Name = 'LateRan'");
			Check(Engine.ScriptQueue.size() == 2,
				"descendant binding queues the two initial Scripts");
			const auto Driver = *Engine.ScriptQueue.begin();
			const auto Victim = Driver == First ? Second : First;
			StackValue<std::shared_ptr<Instance>>::Push(Engine.L, Victim);
			lua_setglobal(Engine.L, "VictimScript");
			StackValue<std::shared_ptr<Instance>>::Push(Engine.L, Late);
			lua_setglobal(Engine.L, "LateScript");
			Driver->SetSource(R"(
				VictimScript:Destroy()
				LateScript.Parent = game
				script:Destroy()
			)");

			Engine.Step();
			Check(Driver->GetDestroyed() && Victim->GetDestroyed() &&
				Victim->GetName() != "UnexpectedEarlyRun" &&
				Late->GetParent() == Game && Late->GetName() == "LateQueued" &&
				Engine.ScriptQueue.contains(Late),
				"self-destroy and removal skip queued victim while new Script waits until next Step");
			Engine.Step();
			Check(Late->Status == ScriptStatus::Finished && Late->GetName() == "LateRan" &&
				Engine.ScriptQueue.empty(),
				"newly parented Script runs once on the following Step");
			Removed->Disconnect();
			Unbind();
		}
		Game->Destroy();
	}

	void TestServerScriptDestroysEngineDataModel() {
		using namespace gargantuan;
		const auto StartHostFrame = [](Engine &Runtime, const std::shared_ptr<Script> &ScriptValue) {
			Runtime.ProcessService->Alive = true;
			Check(Runtime.ProcessService->Alive && Runtime.Script &&
				Runtime.Script->ScriptQueue.contains(ScriptValue),
				"host frame starts with ProcessService alive and server Script admitted");
		};
		for (const bool DirectScriptStep : {false, true}) {
			auto Game = std::make_shared<DataModel>();
			auto ScriptValue = std::make_shared<Script>();
			ScriptValue->SetName("DestroyGameDuringResume");
			ScriptValue->SetSource("game:Destroy(); error('after-game-destroy')");
			ScriptValue->SetParent(Game);
			HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
			Engine Runtime(Game, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
			if (DirectScriptStep) Runtime.Script->Step();
			else {
				StartHostFrame(Runtime, ScriptValue);
				Runtime.Step();
			}
			Check(Game->GetDestroyed() && ScriptValue->GetDestroyed() && Runtime.Script == nullptr,
				"ordinary server Script destruction retires the Engine after active Luau returns");
			Check(ScriptValue->Status == ScriptStatus::Disabled &&
				ScriptValue->ErrorMessage.find("after-game-destroy") != std::string::npos,
				"destroying game preserves the running Script error and disabled state");
			Runtime.Step();
		}
		{
			auto Game = std::make_shared<DataModel>();
			auto ScriptValue = std::make_shared<Script>();
			ScriptValue->SetName("DestroyGameFromSimulationSignal");
			ScriptValue->SetSource(R"(
				game:GetService('RunService').PreSimulation:Connect(function()
					game:Destroy()
					error('after-event-destroy')
				end)
			)");
			ScriptValue->SetParent(Game);
			HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
			Engine Runtime(Game, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
			StartHostFrame(Runtime, ScriptValue);
			Runtime.Step();
			Check(!Game->GetDestroyed() && ScriptValue->Status == ScriptStatus::Finished,
				"server Script registers a simulation callback before destruction");
			Runtime.Step();
			Check(Game->GetDestroyed() && Runtime.Script == nullptr,
				"simulation signal destroys game without closing the active Luau VM");
		}
		{
			auto Game = std::make_shared<DataModel>();
			auto ScriptValue = std::make_shared<Script>();
			ScriptValue->SetName("DestroyGameFromHostInput");
			ScriptValue->SetSource(R"(
				game:GetService('UserInputService').WindowFocused:Connect(function()
					game:Destroy()
				end)
			)");
			ScriptValue->SetParent(Game);
			HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
			Engine Runtime(Game, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
			StartHostFrame(Runtime, ScriptValue);
			Runtime.Step();
			Check(ScriptValue->Status == ScriptStatus::Finished && !Game->GetDestroyed(),
				"host input callback is installed before native event routing");
			(void)Runtime.ProcessEvent(FocusEvent{true});
			Check(Game->GetDestroyed() && Runtime.Script == nullptr,
				"host input callback destroys Engine before later event routing reads retired services");
			const auto AfterDestroy = Runtime.ProcessEvent(FocusEvent{true});
			Check(!AfterDestroy.Command && !AfterDestroy.Consumed,
				"destroyed Engine ignores subsequent host events");
		}
		{
			auto Game = std::make_shared<DataModel>();
			auto ScriptValue = std::make_shared<Script>();
			ScriptValue->SetName("DestroyGameFromDeferredBatch");
			ScriptValue->SetSource(R"(
				task.defer(function() game:Destroy() end)
				task.defer(function() print('deferred-after-destroy') end)
			)");
			ScriptValue->SetParent(Game);
			std::vector<std::string> Diagnostics;
			HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
			Engine Runtime(Game, &Renderer,
				[&](std::string, std::string Message) { Diagnostics.push_back(std::move(Message)); },
				EngineProviderConfiguration{.AudioEnabled = false});
			StartHostFrame(Runtime, ScriptValue);
			Runtime.Step();
			Check(ScriptValue->Status == ScriptStatus::Finished && !Game->GetDestroyed(),
				"deferred tasks are queued before direct scheduler stepping");
			std::weak_ptr<ScriptEngine> ScriptWeak = Runtime.Script;
			Runtime.Script->Threads.Step();
			Check(Game->GetDestroyed() && Runtime.Script == nullptr && ScriptWeak.expired() &&
				std::ranges::none_of(Diagnostics, [](const std::string &Message) {
					return Message.find("deferred-after-destroy") != std::string::npos;
				}),
				"direct scheduler step retains the VM and cancels the remaining deferred batch");
		}
		{
			auto Game = std::make_shared<DataModel>();
			auto WorkspaceValue = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
			Check(static_cast<bool>(WorkspaceValue), "physics motion fixture has a Workspace");
			WorkspaceValue->SetGravity(9.8f);
			auto Moving = std::make_shared<Part>();
			Moving->SetName("PhysicsExitPart");
			Moving->SetAnchored(true);
			Moving->SetCanCollide(false);
			Moving->SetCanTouch(false);
			Moving->SetCFrame(CFrame(0.0f, 5.0f, 0.0f));
			Moving->SetParent(WorkspaceValue);
			auto ScriptValue = std::make_shared<Script>();
			ScriptValue->SetName("DestroyGameFromPhysicsMotion");
			ScriptValue->SetSource(R"(
				local Part = game:GetService('Workspace'):FindFirstChild('PhysicsExitPart')
				Part:GetPropertyChangedSignal('CFrame'):Connect(function()
					Part.Name = 'PhysicsMotionCallbackRan'
					game:Destroy()
				end)
			)");
			ScriptValue->SetParent(Game);
			HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
			Engine Runtime(Game, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
			StartHostFrame(Runtime, ScriptValue);
			Runtime.Step();
			Check(ScriptValue->Status == ScriptStatus::Finished && !Game->GetDestroyed() &&
				WorldRootTestAccess::HasAcceptedAnchoredBody(*WorkspaceValue, *Moving),
				"physics motion callback is installed while the anchored body is live");
			std::weak_ptr<ScriptEngine> ScriptWeak = Runtime.Script;
			Moving->SetAnchored(false);
			WorkspaceValue->StepPhysics(1.0 / 60.0, std::nullopt);
			Check(Moving->GetName() == "PhysicsMotionCallbackRan" && Game->GetDestroyed() &&
				WorkspaceValue->GetDestroyed() && Moving->GetDestroyed() && Runtime.Script == nullptr &&
				ScriptWeak.expired() && WorldRootTestAccess::BodyCount(*WorkspaceValue) == 0,
				"real physics publication permits Lua to destroy game and retires the backend body after callback return");
			Runtime.Step();
			Check(Moving->GetName() == "PhysicsMotionCallbackRan" &&
				WorldRootTestAccess::BodyCount(*WorkspaceValue) == 0 && ScriptWeak.expired(),
				"destroyed Engine cannot resume physics callbacks or recreate bodies");
		}
		{
			auto Game = std::make_shared<DataModel>();
			auto WorkspaceValue = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
			auto Trigger = std::make_shared<Part>();
			Trigger->SetName("ExternalTrigger");
			Trigger->SetParent(WorkspaceValue);
			auto ScriptValue = std::make_shared<Script>();
			ScriptValue->SetName("DestroyGameFromPropertySignal");
			ScriptValue->SetSource(R"(
				local Part = game:GetService('Workspace'):FindFirstChild('ExternalTrigger')
				Part:GetPropertyChangedSignal('Name'):Connect(function()
					game:Destroy()
					error('after-external-setter-destroy')
				end)
			)");
			ScriptValue->SetParent(Game);
			HeadlessRenderer Renderer(Vector2(64.0f, 64.0f));
			Engine Runtime(Game, &Renderer, {}, EngineProviderConfiguration{.AudioEnabled = false});
			StartHostFrame(Runtime, ScriptValue);
			Runtime.Step();
			Check(ScriptValue->Status == ScriptStatus::Finished && !Game->GetDestroyed(),
				"property callback is installed before external Main mutation");
			std::weak_ptr<ScriptEngine> ScriptWeak = Runtime.Script;
			std::vector<SignalConnection::Pointer> Connections;
			for (const auto &WeakConnection : Runtime.Script->SignalConnections)
				if (auto Connection = WeakConnection.lock()) Connections.push_back(Connection);
			Check(!Connections.empty(), "Engine tracks the property callback for logical shutdown");
			bool DestroyingObservedLogicalStop = false;
			std::size_t TriggerDestroyingCalls = 0;
			auto Observer = Trigger->Destroying->Connect([&](std::monostate) {
				++TriggerDestroyingCalls;
				auto ActiveVm = ScriptWeak.lock();
				DestroyingObservedLogicalStop = ActiveVm && ActiveVm->IsStopping() &&
					std::ranges::all_of(Connections, [](const auto &Connection) { return !Connection->Connected; }) &&
					!ActiveVm->Threads.QueueDeferredTask(ActiveVm->L, {});
			});
			Trigger->SetName("ExternalTriggerChanged");
			Check(Game->GetDestroyed() && Runtime.Script == nullptr && ScriptWeak.expired() &&
				TriggerDestroyingCalls == 1 && DestroyingObservedLogicalStop,
				"external Main setter keeps the active Lua callback alive while logical stop disconnects it");
			Observer->Disconnect();
		}
	}

	void TestLuauEmbeddingCompatibility() {
		using namespace gargantuan;
		static_assert(LUA_VECTOR_DOUBLE == 0);
		static_assert(LUA_VECTOR_SIZE == 3);
		static_assert(std::is_same_v<LUA_VECTOR_TYPE, float>);

		auto game = std::make_shared<DataModel>();
		std::vector<std::pair<std::string, std::string>> RuntimeDiagnostics;
		ScriptEngine engine(game, [&](std::string Severity, std::string Message) {
			RuntimeDiagnostics.emplace_back(std::move(Severity), std::move(Message));
		});
		lua_State *L = engine.L;
		Check(engine.CompileOptions.vectorPrecision == 0,
			"Luau compiler vector precision matches the float-vector VM");

		auto Load = [&](lua_State *State, std::string_view Source, const char *Name) -> int {
			size_t BytecodeSize = 0;
			char *Bytecode = luau_compile(Source.data(), Source.size(), &engine.CompileOptions, &BytecodeSize);
			if (!Bytecode) return LUA_ERRSYNTAX;
			const auto Status = luau_load(State, Name, Bytecode, BytecodeSize, 0);
			std::free(Bytecode);
			return Status;
		};

		lua_settop(L, 0);
		const auto KeyScriptLoaded = Load(L, R"(
			local Root = Instance.new("Folder")
			local Child = Instance.new("Folder")
			local Seen = { [Child] = "inventory" }
			local FromEvent
			Root.ChildAdded:Connect(function(Added) FromEvent = Added end)
			Child.Name = "Item"
			Child.Parent = Root
			assert(Seen[FromEvent] == "inventory")
			assert(rawequal(Root:GetChildren()[1], Root:FindFirstChild("Item")))
			assert(Seen[Root.Item] == "inventory" and rawequal(Root.Item.Parent, Root))
			local Ancestors = Child:GetAncestors()
			assert(#Ancestors == 1 and Ancestors[1] == Root)
			assert(Child:IsDescendantOf(Root) and Root:IsAncestorOf(Child))
			assert(not Child:IsAncestorOf(Child) and not Root:IsDescendantOf(Child))
			Child:Destroy()
			assert(not pcall(function() return Child:GetAncestors() end))
			assert(not Root:IsAncestorOf(Child))
			local New = Instance.new("Folder")
			New.Name = "Item"
			New.Parent = Root
			assert(Seen[Root.Item] == nil and Seen[Child] == "inventory")
			Root:ClearAllChildren()
			assert(New.Destroyed and #Root:GetChildren() == 0)
			Root:Destroy()
		)", "instance-table-keys");
		const bool KeyScriptPassed = KeyScriptLoaded == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK;
		if (!KeyScriptPassed) std::cerr << "[Runtime:IdentityTest] " << lua_tostring(L, -1) << '\n';
		Check(KeyScriptPassed, "Instance keys agree across Luau construction, signals, properties and hierarchy");
		{
			auto Detached = std::make_shared<Folder>();
			std::weak_ptr<Instance> Lifetime = Detached;
			const auto Scope = game->GetObjectId();
			const auto BeforeExposure = ChangeJournal::Get().CreateCursor(Scope);
			{
				ExecutionDomainScope ReadOnly(ExecutionDomain::Worker);
				StackValue<std::shared_ptr<Folder>>::Push(L, Detached);
			}
			const void *FirstWrapper = lua_topointer(L, -1);
			{
				auto Different = std::make_shared<Folder>();
				Check(Load(L, "local A, B = ...; return A == B", "detached-instance-equality") == LUA_OK,
					"detached equality probe compiles");
				ExecutionDomainScope ReadOnly(ExecutionDomain::Worker);
				lua_pushvalue(L, -2);
				StackValue<std::shared_ptr<Folder>>::Push(L, Different);
				const int Status = lua_pcall(L, 2, 1, 0);
				Check(Status == LUA_OK && lua_isboolean(L, -1) && !lua_toboolean(L, -1) &&
					!Detached->Id.IsValid() && !Different->Id.IsValid(),
					"equality distinguishes detached objects without publishing either identity");
				lua_pop(L, 1);
			}
			{
				ScriptEngine OtherVm(std::make_shared<DataModel>(), {}, RuntimeMode::NetworkClient);
				StackValue<std::shared_ptr<Instance>>::Push(OtherVm.L, Detached);
				Check(lua_topointer(OtherVm.L, -1) != FirstWrapper && !Detached->Id.IsValid() &&
					ChangeJournal::Get().Read(BeforeExposure).Records.empty(),
					"first exposure in separate VMs needs no mutation authority, identity publication or journal commit");
			}
			{
				auto Adopted = std::make_shared<Folder>();
				StackValue<std::shared_ptr<Folder>>::Push(L, Adopted);
				const void *Wrapper = lua_topointer(L, -1);
				const auto BeforeAdoption = ChangeJournal::Get().CreateCursor(Scope);
				Adopted->SetParent(game);
				StackValue<std::shared_ptr<Instance>>::Push(L, Adopted);
				const auto Records = ChangeJournal::Get().Read(BeforeAdoption).Records;
				Check(Adopted->Id.IsValid() && ObjectRegistry::Get().Lookup(Adopted->Id) == Adopted &&
					lua_topointer(L, -1) == Wrapper && std::ranges::any_of(Records, [&](const auto &Record) {
						return Record.Object == Adopted->Id && std::holds_alternative<ObjectCreatedChange>(Record.Payload);
					}), "first adoption publishes the object while preserving its pre-adoption Luau key");
				lua_pop(L, 2);
				Adopted->Destroy();
			}
			const auto OldId = Detached->GetObjectId();
			Detached->Destroy();
			auto Replacement = std::make_shared<Folder>();
			const auto NewId = Replacement->GetObjectId();
			StackValue<std::shared_ptr<Folder>>::Push(L, Replacement);
			Check(NewId.Slot == OldId.Slot && NewId.Generation != OldId.Generation &&
				!lua_rawequal(L, -1, -2) && !ObjectRegistry::Get().Lookup(OldId),
				"slot reuse never aliases a retained destroyed wrapper");
			lua_pop(L, 2);
			Detached.reset();
			lua_gc(L, LUA_GCCOLLECT, 0);
			Check(Lifetime.expired(), "weak identity cache releases the native object after GC");
		}
		{
			using namespace gargantuan::runtime_detail;
			std::array<std::weak_ptr<Instance>, 1024> TransientObjects;
			lua_gc(L, LUA_GCCOLLECT, 0);
			const auto Before = lua_totalbytes(L, -1);
			auto Peak = Before;
			lua_gc(L, LUA_GCSTOP, 0);
			WorkSample Churn{};
			{
				WorkCapture Capture(&Churn);
				for (auto &Observed : TransientObjects) {
					auto Value = std::make_shared<Folder>();
					Observed = Value;
					StackValue<std::shared_ptr<Folder>>::Push(L, Value);
					StackValue<std::shared_ptr<Folder>>::Push(L, Value);
					lua_pop(L, 2);
					Peak = std::max(Peak, lua_totalbytes(L, -1));
				}
			}
			lua_gc(L, LUA_GCRESTART, 0);
			lua_gc(L, LUA_GCCOLLECT, 0);
			const auto After = lua_totalbytes(L, -1);
			const auto Expired = static_cast<std::size_t>(std::ranges::count_if(TransientObjects,
				[](const auto &Value) { return Value.expired(); }));
			const auto &Wraps = Churn[static_cast<std::size_t>(WorkPhase::InstanceWrap)];
			Check(Wraps.Calls == TransientObjects.size() * 2 && Wraps.Units == TransientObjects.size() &&
				Expired == TransientObjects.size(), "identity churn creates one wrapper per native object and collects each");
			std::cout << "[Runtime:InstanceGc] transient_objects=" << TransientObjects.size()
				<< " wrapper_misses=" << Wraps.Units << " expired_native=" << Expired
				<< " vm_before_bytes=" << Before << " vm_peak_bytes=" << Peak << " vm_after_bytes=" << After << '\n';
		}
		lua_settop(L, 0);
		Check(Load(L, R"(
			local Hostile = setmetatable({}, { __tostring = function() error("must not run") end })
			print("hello")
			print("value", 123, true, nil, game.Workspace, Vector3.new(1, 2, 3), Hostile)
			warn("warning", 456)
			print("unicode ✓\nsecond line")
			print(string.rep("x", 4096))
			print(string.char(255))
			local Many = {}
			for Index = 1, 70 do Many[Index] = Index end
			print(table.unpack(Many))
		)", "luau-runtime-diagnostics") == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK,
			"print and warn format supported values without invoking hostile __tostring code");
		const bool DiagnosticFormattingOk = RuntimeDiagnostics.size() == 7 && RuntimeDiagnostics[0] == std::pair(
			std::string("Information"), std::string("hello")) &&
			RuntimeDiagnostics[1].first == "Information" && RuntimeDiagnostics[1].second.find("value\t123\ttrue\tnil") == 0 &&
			RuntimeDiagnostics[1].second.find("Vector3(1, 2, 3)") != std::string::npos &&
			RuntimeDiagnostics[1].second.ends_with("<table>") &&
			RuntimeDiagnostics[2] == std::pair(std::string("Warning"), std::string("warning\t456"));
		if (!DiagnosticFormattingOk) for (const auto &[Severity, Message] : RuntimeDiagnostics)
			std::cerr << "DIAGNOSTIC " << Severity << " | " << Message << '\n';
		Check(DiagnosticFormattingOk,
			"runtime diagnostics preserve Luau category formatting and print/warn severity");
		Check(RuntimeDiagnostics[3].second == "unicode ✓\nsecond line" &&
			RuntimeDiagnostics[4].second.size() <= 2048 && RuntimeDiagnostics[4].second.ends_with("...<truncated>") &&
			RuntimeDiagnostics[5].second == "<invalid utf-8>" &&
			RuntimeDiagnostics[6].second.ends_with("<arguments truncated>"),
			"runtime diagnostics preserve multiline UTF-8 and bound or sanitize unsafe strings");

		engine.GameplayExecutionBudget = std::chrono::milliseconds(1);
		Check(Load(L, "task.defer(function() error(string.char(255)) end)", "task-diagnostic") == LUA_OK &&
			CallGameplay(L, 0, 0) == LUA_OK, "schedule a failed task with an invalid UTF-8 error");
		engine.Threads.Step();
		Check(RuntimeDiagnostics.back() == std::pair(std::string("Error"), std::string("[Runtime:Task] <invalid utf-8>")),
			"a deferred error remains printable and encodable by the EditorHost diagnostic channel");
		Check(Load(L, "local Sum=0 for I=1,100000000 do Sum+=I end return Sum", "finite-over-budget") ==
			LUA_OK && CallGameplay(L, 0, 1) == LUA_ERRRUN &&
			std::string_view(lua_tostring(L, -1)).find("[Runtime:ExecutionBudget]") != std::string_view::npos,
			"ordinary finite long-running code returns a contextual execution-budget error");
		Check(RuntimeDiagnostics.back().second.find("[Runtime:ExecutionBudget]") == 0 &&
			lua_callbacks(L)->interrupt == nullptr, "the VM restores its interrupt hook and reports the deadline");
		lua_settop(L, 0);
		const auto DiagnosticsBeforeProtectedCall = RuntimeDiagnostics.size();
		Check(Load(L, R"(
			return pcall(function()
				local Sum = 0
				for Index = 1, 100000000 do Sum += Index end
				return Sum
			end)
		)", "deadline-in-protected-call") == LUA_OK &&
			CallGameplay(L, 0, LUA_MULTRET) == LUA_ERRRUN &&
			RuntimeDiagnostics.size() == DiagnosticsBeforeProtectedCall + 1 &&
			lua_callbacks(L)->interrupt == nullptr,
			"expiry ends the outer gameplay entry even when a protected call catches the first error");
		lua_settop(L, 0);
		engine.GameplayExecutionBudget = std::chrono::milliseconds(250);
		Check(Load(L, "return 5", "after-budget") == LUA_OK && CallGameplay(L, 0, 1) == LUA_OK &&
			lua_tonumber(L, -1) == 5, "subsequent gameplay receives a fresh deadline");

		{
			using namespace gargantuan::runtime_detail;
			auto Item = std::make_shared<Folder>();
			constexpr int Iterations = 4096;
			StackValue<std::shared_ptr<Folder>>::Push(L, Item);
			const auto Wrap = [&] {
				const auto Start = std::chrono::steady_clock::now();
				for (int Index = 0; Index < Iterations; ++Index) {
					StackValue<std::shared_ptr<Folder>>::Push(L, Item);
					lua_pop(L, 1);
				}
				return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-Start).count();
			};
			const auto Plain = Wrap();
			WorkSample Sample{};
			std::int64_t Measured;
			{
				WorkCapture Capture(&Sample);
				Measured = Wrap();
			}
			const auto &Hits = Sample[static_cast<std::size_t>(WorkPhase::InstanceWrap)];
			Check(Hits.Calls == Iterations && Hits.Units == 0, "repeated pushes allocate no additional wrappers");
			std::cout << "[Runtime:InstanceWrap] calls=" << Hits.Calls << " cache_misses=" << Hits.Units
				<< " plain_ns=" << Plain << " captured_ns=" << Measured << '\n';
			lua_pop(L, 1);
			enum class DeadlineMode { Cooperative, EmptyHook, Deadline };
			const auto Cost = [&](const char *Source, double Expected, DeadlineMode Mode) {
				using namespace std::chrono_literals;
				engine.GameplayExecutionBudget = Mode == DeadlineMode::Deadline ? 250ms : 0ms;
				Check(Load(L, Source, "budget-cost") == LUA_OK, "budget workload compiles");
				if (Mode == DeadlineMode::EmptyHook) lua_callbacks(L)->interrupt = [](lua_State *, int) {};
				const auto Start = std::chrono::steady_clock::now();
				const auto Status = CallGameplay(L, 0, 1);
				const auto Elapsed = std::chrono::steady_clock::now()-Start;
				lua_callbacks(L)->interrupt = nullptr;
				Check(Status == LUA_OK && lua_tonumber(L, -1) == Expected, "budget measurements run identical work");
				lua_pop(L, 1);
				return std::chrono::duration_cast<std::chrono::nanoseconds>(Elapsed).count();
			};
			const auto Compare = [&](std::string_view Name, const char *Source, double Expected) {
				constexpr std::size_t Modes = 3;
				constexpr std::size_t Repeats = 15;
				std::array<std::array<std::int64_t, Repeats>, Modes> Samples{};
				for (std::size_t Repeat = 0; Repeat < Repeats; ++Repeat) {
					for (std::size_t Offset = 0; Offset < Modes; ++Offset) {
						const auto Mode = (Repeat + Offset) % Modes;
						Samples[Mode][Repeat] = Cost(Source, Expected, static_cast<DeadlineMode>(Mode));
					}
				}
				for (auto &Set : Samples) std::ranges::sort(Set);
				std::cout << "[Runtime:ExecutionBudget] workload=" << Name << " repeats=" << Repeats
					<< " cooperative_median_ns=" << Samples[0][Repeats / 2]
					<< " empty_hook_median_ns=" << Samples[1][Repeats / 2]
					<< " budgeted_median_ns=" << Samples[2][Repeats / 2] << '\n';
			};
			Compare("tight_loop", "local N=0 for I=1,100000 do N+=I end return N", 5000050000.0);
			Compare("instance_reads",
				"local W=game.Workspace local N=0 for I=1,10000 do N+=#W.Name end return N", 90000);
			Compare("native_calls",
				"local N=0 for I=1,10000 do if game:FindFirstChild('Workspace') then N+=1 end end return N", 10000);
			Compare("short_callback", "return #game.Workspace.Name", 9);
		}

		lua_settop(L, 0);
		Check(Load(L, "return Vector3.new(1, 0, 0):Cross(Vector3.new(0, 1, 0)), type(Vector3.zero)",
			"luau-compatibility") == LUA_OK, "Luau compiler bytecode loads into the matching VM");
		Check(lua_pcall(L, 0, 2, 0) == LUA_OK, "compiled Luau executes successfully");
		const auto *Vector = lua_tovector(L, -2);
		Check(Vector && Vector[0] == 0.0f && Vector[1] == 0.0f && Vector[2] == 1.0f,
			"native Vector3 values retain three float components");
		Check(std::string_view(lua_tostring(L, -1)) == "vector", "Vector3 retains Luau's native vector representation");

		lua_settop(L, 0);
		Check(Load(L, R"(
			local Value = 2 * Vector2.new(1, 2)
			local InvalidOk = pcall(function() return "wrong" * Vector2.new(1, 2) end)
			local OrderingOk = pcall(function() return Vector2.zero < Vector2.one end)
			return Value.X, Value.Y, Vector2.new(1, 2):Cross(Vector2.new(3, 4)),
				Vector2.new(1, 2):FuzzyEq(Vector2.new(1.00001, 1.99999), 0.0001),
				InvalidOk, OrderingOk, type(Value)
		)", "luau-vector2-safety") == LUA_OK && lua_pcall(L, 0, 7, 0) == LUA_OK,
			"Vector2 arithmetic executes through the real Luau userdata boundary");
		Check(lua_tonumber(L, -7) == 2.0 && lua_tonumber(L, -6) == 4.0 && lua_tonumber(L, -5) == -2.0,
			"Vector2 scalar-left multiplication and Cross return exact expected values");
		Check(lua_toboolean(L, -4) && !lua_toboolean(L, -3) && !lua_toboolean(L, -2) &&
			std::string_view(lua_tostring(L, -1)) == "userdata",
			"Vector2 FuzzyEq succeeds while invalid multiplication and ordering fail as Luau errors");

		auto Vector2AttributePart = std::make_shared<Folder>();
		Vector2AttributePart->SetParent(game);
		StackValue<std::shared_ptr<Folder>>::Push(L, Vector2AttributePart);
		lua_setglobal(L, "Vector2AttributePart");
		lua_settop(L, 0);
		Check(Load(L, R"(
			Vector2AttributePart:SetAttribute("Offset", Vector2.new(10, 20))
			local Value = Vector2AttributePart:GetAttribute("Offset")
			return Value.X, Value.Y
		)", "luau-vector2-attribute") == LUA_OK && lua_pcall(L, 0, 2, 0) == LUA_OK,
			"Luau stores and retrieves a Vector2 Attribute through MutationGateway");
		Check(lua_tonumber(L, -2) == 10.0 && lua_tonumber(L, -1) == 20.0 &&
			Vector2AttributePart->GetAttributeValue("Offset") == std::optional<WireValue>(WireVector2{10.0f, 20.0f}),
			"Luau Vector2 Attribute access retains exact component values");

		auto WorkspaceValue = std::dynamic_pointer_cast<Workspace>(game->GetService("Workspace"));
		lua_settop(L, 0);
		Check(Load(L, "print(game.Workspace, Enum.PartType.Block, Vector2.new(1, 2))", "luau-diagnostic-userdata") == LUA_OK &&
			lua_pcall(L, 0, 0, 0) == LUA_OK && RuntimeDiagnostics.back().second == "<Instance>\t<EnumItem>\t<Vector2>",
			"runtime diagnostics safely label Instance, EnumItem, and supported userdata values");
		auto KnownPart = std::make_shared<Part>();
		KnownPart->SetName("KnownPart");
		KnownPart->SetArchivable(true);
		KnownPart->SetSize({4.0f, 1.0f, 4.0f});
		KnownPart->SetColor(Color3(0.2f, 0.4f, 0.8f));
		KnownPart->SetParent(WorkspaceValue);
		Check(KnownPart->ApplyAttributeMutation("CloneHealth", WireValue(75), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success && game->Tags.Add(game->GetObjectId(), KnownPart->GetObjectId(), "CloneTag",
			ScriptSecurityContext::CoreTrusted()), "clone fixture carries Attribute and Tag state");
		lua_settop(L, 0);
		Check(Load(L, R"(
			local Workspace = game.Workspace
			assert(Workspace ~= nil, "game.Workspace is missing")
			local Missing = Workspace:FindFirstChild("DefinitelyMissing")
			assert(Missing == nil and not Missing)
			assert(Workspace:FindFirstChildOfClass("Folder") == nil)
			assert(Workspace:FindFirstChildWhichIsA("Folder") == nil)
			assert(Workspace:FindFirstDescendant("DefinitelyMissing") == nil)
			assert(Workspace:FindFirstDescendantOfClass("Folder") == nil)
			assert(Workspace:FindFirstDescendantWhichIsA("Folder") == nil)
			assert(Workspace:FindFirstAncestor("DefinitelyMissing") == nil)
			assert(Workspace:FindFirstAncestorOfClass("Folder") == nil)
			assert(Workspace:FindFirstAncestorWhichIsA("Folder") == nil)
			assert(Instance.new("Part").Parent == nil)
			assert(Instance.new("WeldConstraint").Part0 == nil)
			local Found = Workspace:FindFirstChild("KnownPart")
			assert(Found ~= nil and Found:IsA("Part"))
			Workspace.Name = "RenamedWorkspace"
			assert(game.Workspace:IsA("Workspace"))
		)", "luau-nullable-instance") == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK,
			"nullable Instance-returning Luau APIs push nil and valid lookups remain usable");

		lua_settop(L, 0);
		Check(Load(L, R"(
			local FolderValue = Instance.new("Folder")
			local PartValue = Instance.new("Part")
			PartValue.Name = "RuntimePart"
			PartValue.Size = Vector3.new(4, 1, 4)
			PartValue.CFrame = CFrame.new(0, 3, 0)
			PartValue.Anchored = true
			PartValue.Parent = FolderValue
			FolderValue.Parent = game.Workspace
			return PartValue, FolderValue
		)", "luau-runtime-adoption") == LUA_OK && lua_pcall(L, 0, 2, 0) == LUA_OK,
			"detached Luau Instance subtrees can be first-adopted into the runtime DataModel");
		Check(WorkspaceValue->FindFirstChildOfClass("Folder", false) != nullptr,
			"runtime first adoption publishes the detached subtree into Workspace");
		Check(WorldRootTestAccess::BodyCount(*WorkspaceValue) == 2,
			"first-adopted Part enters runtime physics alongside the known Part");
		auto AdoptedPart = StackValue<std::shared_ptr<Instance>>::From(L, -2);
		RenderExtractor RuntimeExtractor;
		auto RuntimeSnapshot = RuntimeExtractor.Extract(
			*WorkspaceValue, MakeRenderCameraInput(*WorkspaceValue->GetCurrentCamera()), 320, 200
		);
		Check(AdoptedPart && std::ranges::contains(RuntimeSnapshot->Items, AdoptedPart->GetObjectId(), &RenderItem::Object),
			"first-adopted Part enters runtime render extraction with stable identity");

		lua_settop(L, 0);
		const auto CloneLoadStatus = Load(L, R"(
			local Original = game.Workspace.KnownPart
			local Copy = Original:Clone()
			assert(Copy ~= Original and Copy.Parent == nil)
			assert(Copy.Name == Original.Name and Copy.Size == Original.Size)
			assert(Copy.Color.R == Original.Color.R and Copy.Color.G == Original.Color.G and Copy.Color.B == Original.Color.B)
			assert(Copy:GetAttribute("CloneHealth") == 75)
			Copy.Name = "RuntimeCopy"
			Copy.CFrame = CFrame.new(5, 3, 0)
			Copy.Parent = game.Workspace
			assert(game.Workspace:FindFirstChild("RuntimeCopy") == Copy)
			return Copy
		)", "luau-runtime-clone");
		const auto CloneCallStatus = CloneLoadStatus == LUA_OK ? lua_pcall(L, 0, 1, 0) : CloneLoadStatus;
		if (CloneCallStatus != LUA_OK) std::cerr << "CLONE ERROR: " << lua_tostring(L, -1) << '\n';
		Check(CloneCallStatus == LUA_OK,
			"Instance:Clone returns an independent detached Part that can be first-adopted");
		auto RuntimeCopy = CloneCallStatus == LUA_OK ? StackValue<std::shared_ptr<Instance>>::From(L, -1) : nullptr;
		Check(RuntimeCopy && RuntimeCopy != KnownPart && RuntimeCopy->GetObjectId() != KnownPart->GetObjectId() &&
			KnownPart->GetName() == "KnownPart" && RuntimeCopy->GetName() == "RuntimeCopy" &&
			RuntimeCopy->GetAttributeValue("CloneHealth") == WireValue(75) &&
			game->Tags.Has(game->GetObjectId(), RuntimeCopy->GetObjectId(), "CloneTag",
				ScriptSecurityContext::CoreTrusted()),
			"adopted clone identity and mutable state are independent from the source");
		auto CloneSnapshot = RuntimeExtractor.Extract(
			*WorkspaceValue, MakeRenderCameraInput(*WorkspaceValue->GetCurrentCamera()), 320, 200
		);
		Check(std::ranges::contains(CloneSnapshot->Items, RuntimeCopy->GetObjectId(), &RenderItem::Object) &&
			WorldRootTestAccess::BodyCount(*WorkspaceValue) == 3,
			"adopted Part clone receives independent render and physics resources");

		auto CloneFolder = std::make_shared<Folder>();
		auto ClonePartA = std::make_shared<Part>();
		auto ClonePartB = std::make_shared<Part>();
		auto CloneWeld = std::make_shared<WeldConstraint>();
		for (const auto &Node : std::vector<std::shared_ptr<Instance>>{CloneFolder, ClonePartA, ClonePartB, CloneWeld})
			Node->SetArchivable(true);
		CloneFolder->SetName("CloneFolder");
		ClonePartA->SetName("A");
		ClonePartB->SetName("B");
		CloneWeld->SetName("Weld");
		ClonePartA->SetParent(CloneFolder);
		ClonePartB->SetParent(CloneFolder);
		CloneWeld->SetPart0(ClonePartA);
		CloneWeld->SetPart1(ClonePartB);
		CloneWeld->SetParent(CloneFolder);
		CloneFolder->SetParent(WorkspaceValue);
		auto FolderCopy = CloneFolder->Clone();
		Check(FolderCopy && !FolderCopy->GetParent() && FolderCopy->GetChildren().size() == 3,
			"subtree Clone preserves descendants while leaving its root detached");
		FolderCopy->SetParent(WorkspaceValue);
		auto CopiedA = std::dynamic_pointer_cast<Part>(FolderCopy->FindFirstChild("A", false));
		auto CopiedB = std::dynamic_pointer_cast<Part>(FolderCopy->FindFirstChild("B", false));
		auto CopiedWeld = std::dynamic_pointer_cast<WeldConstraint>(FolderCopy->FindFirstChild("Weld", false));
		Check(CopiedA && CopiedB && CopiedWeld && CopiedWeld->GetPart0() == CopiedA && CopiedWeld->GetPart1() == CopiedB &&
			CopiedA != ClonePartA && CopiedB != ClonePartB,
			"subtree Clone remaps internal object references to fresh descendants");
		FolderCopy->Destroy();
		Check(CloneFolder->FindFirstChild("A", false) == ClonePartA,
			"destroying an adopted clone removes only the clone subtree");

		auto ScriptSource = std::make_shared<Script>();
		ScriptSource->SetArchivable(true);
		ScriptSource->SetName("CloneScript");
		ScriptSource->SetSource("return 21\n");
		ScriptSource->SetSource("return 42\n");
		int SourceDestroyCallbacks = 0;
		auto SourceConnection = ScriptSource->Destroying->Connect([&](std::monostate) { ++SourceDestroyCallbacks; });
		auto ScriptCopy = std::dynamic_pointer_cast<Script>(ScriptSource->Clone());
		Check(ScriptCopy && ScriptCopy->GetSource() == ScriptSource->GetSource() &&
			ScriptCopy->GetSourceVersion() > 0 && ScriptCopy->GetSourceVersion() != ScriptSource->GetSourceVersion() &&
			ScriptCopy->Thread == nullptr &&
			ScriptCopy->BytecodeCompileStatus == BytecodeCompileStatus::Uncompiled,
			"Script Clone preserves source while resetting source-version, execution, and bytecode state");
		ScriptCopy->Destroy();
		Check(SourceDestroyCallbacks == 0,
			"Clone creates fresh signals and does not copy source subscribers");
		SourceConnection->Disconnect();
		auto ModuleSource = std::make_shared<ModuleScript>();
		ModuleSource->SetArchivable(true);
		ModuleSource->SetSource("return { Value = 42 }\n");
		auto ModuleCopy = std::dynamic_pointer_cast<ModuleScript>(ModuleSource->Clone());
		Check(ModuleCopy && ModuleCopy->GetSource() == ModuleSource->GetSource() &&
			ModuleCopy->BytecodeCompileStatus == BytecodeCompileStatus::Uncompiled,
			"ModuleScript Clone preserves exact source without copying compiled runtime state");

		auto MeasurePart = std::make_shared<Part>();
		MeasurePart->SetArchivable(true);
		auto PartCloneStart = std::chrono::steady_clock::now();
		auto MeasuredPartCopy = MeasurePart->Clone();
		const auto PartCloneMilliseconds = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - PartCloneStart).count();
		auto MeasureTree = std::make_shared<Folder>();
		MeasureTree->SetArchivable(true);
		for (int Index = 1; Index < 100; ++Index) {
			auto Child = std::make_shared<Folder>();
			Child->SetArchivable(true);
			Child->SetParent(MeasureTree);
		}
		auto TreeCloneStart = std::chrono::steady_clock::now();
		auto MeasuredTreeCopy = MeasureTree->Clone();
		const auto TreeCloneMilliseconds = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - TreeCloneStart).count();
		Check(MeasuredPartCopy && MeasuredTreeCopy && MeasuredTreeCopy->GetDescendants().size() == 99,
			"representative one-Part and 100-object Clone measurements produce complete detached results");
		std::cout << "METRIC clone_part_ms " << PartCloneMilliseconds << '\n';
		std::cout << "METRIC clone_subtree_100_ms " << TreeCloneMilliseconds << '\n';

		lua_settop(L, 0);
		Check(Load(L, R"(
			local NonArchivable = Instance.new("Part")
			local ArchivableOk, ArchivableError = pcall(function() NonArchivable:Clone() end)
			local ProtectedOk, ProtectedError = pcall(function() game:Clone() end)
			local Stale = Instance.new("Part")
			Stale.Archivable = true
			Stale:Destroy()
			local StaleOk, StaleError = pcall(function() Stale:Clone() end)
			return ArchivableOk, ArchivableError, ProtectedOk, ProtectedError, StaleOk, StaleError
		)", "luau-clone-errors") == LUA_OK && lua_pcall(L, 0, 6, 0) == LUA_OK,
			"Clone denial paths remain ordinary bounded Luau errors");
		Check(!lua_toboolean(L, -6) && std::string_view(lua_tostring(L, -5)).find("Archivable") != std::string_view::npos &&
			!lua_toboolean(L, -4) && std::string_view(lua_tostring(L, -3)).find("protected") != std::string_view::npos &&
			!lua_toboolean(L, -2) && std::string_view(lua_tostring(L, -1)).find("destroyed") != std::string_view::npos,
			"Clone explains non-archivable, protected, and stale source failures");
		auto AtomicCloneSource = std::make_shared<Folder>();
		AtomicCloneSource->SetArchivable(true);
		auto NonArchivableDescendant = std::make_shared<Part>();
		NonArchivableDescendant->SetParent(AtomicCloneSource);
		CheckThrows<std::invalid_argument>([&] { (void)AtomicCloneSource->Clone(); },
			"Clone rejects a non-Archivable descendant before constructing a partial result");
		Check(AtomicCloneSource->GetChildren().size() == 1 &&
			AtomicCloneSource->GetChildren()[0] == NonArchivableDescendant,
			"failed subtree Clone leaves the complete source hierarchy unchanged");

		lua_settop(L, 0);
		Check(Load(L, R"(
			local WrongTypeOk, WrongTypeError = pcall(function()
				game.Workspace.KnownPart.Size = "bad"
			end)
			local PartValue = Instance.new("Part")
			PartValue.Parent = game.Workspace
			PartValue:Destroy()
			local StaleOk, StaleError = pcall(function() PartValue.Name = "AfterDestroy" end)
			local InvalidClassOk, InvalidClassError = pcall(function()
				Instance.new("DefinitelyNotAClass")
			end)
			local ProtectedClassOk, ProtectedClassError = pcall(function()
				Instance.new("Workspace")
			end)
			return WrongTypeOk, WrongTypeError, StaleOk, StaleError,
				InvalidClassOk, InvalidClassError, ProtectedClassOk, ProtectedClassError
		)", "luau-instance-errors") == LUA_OK && lua_pcall(L, 0, 8, 0) == LUA_OK,
			"Instance type, stale identity, and class-validation failures remain bounded Luau errors");
		Check(!lua_toboolean(L, -8) && std::string_view(lua_tostring(L, -7)).find("Size") != std::string_view::npos,
			"wrong property type identifies the property");
		Check(!lua_toboolean(L, -6) && std::string_view(lua_tostring(L, -5)).find("destroyed") != std::string_view::npos,
			"destroyed userdata reports stale lifetime rather than a contradictory type");
		Check(!lua_toboolean(L, -4) && std::string_view(lua_tostring(L, -3)).find("Unknown instance class") != std::string_view::npos,
			"Instance.new rejects unknown classes cleanly");
		Check(!lua_toboolean(L, -2) && std::string_view(lua_tostring(L, -1)).find("cannot be constructed") != std::string_view::npos,
			"Instance.new rejects protected service classes cleanly");

		lua_settop(L, 0);
		Check(Load(L, "local =", "luau-syntax-error") != LUA_OK, "Luau syntax errors fail during bytecode loading");
		lua_settop(L, 0);
		Check(Load(L, "error('runtime failure')", "luau-runtime-error") == LUA_OK,
			"valid runtime-error source compiles");
		Check(lua_pcall(L, 0, 0, 0) != LUA_OK, "Luau runtime errors remain protected-call failures");

		lua_settop(L, 0);
		Check(Load(L,
			"return coroutine.create(function() coroutine.yield('paused'); return 'done' end)",
			"luau-coroutine") == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK,
			"Luau coroutine source compiles and returns a thread");
		lua_State *Coroutine = lua_tothread(L, -1);
		Check(Coroutine && lua_resume(Coroutine, L, 0) == LUA_YIELD &&
			std::string_view(lua_tostring(Coroutine, -1)) == "paused", "Luau coroutine yields through the native API");
		lua_settop(Coroutine, 0);
		Check(lua_resume(Coroutine, L, 0) == LUA_OK && std::string_view(lua_tostring(Coroutine, -1)) == "done",
			"Luau coroutine resumes to completion");

		lua_settop(L, 0);
		lua_State *Sandboxed = lua_newthread(L);
		const int ThreadReference = lua_ref(L, -1);
		lua_pop(L, 1);
		luaL_sandboxthread(Sandboxed);
		Check(Load(Sandboxed, "return 42", "luau-sandbox-thread") == LUA_OK &&
			lua_resume(Sandboxed, L, 0) == LUA_OK && lua_tonumber(Sandboxed, -1) == 42,
			"sandboxed Luau threads execute compiled bytecode");
		Check(lua_unref(L, ThreadReference) == LUA_NOREF,
			"Luau 0.734 thread reference cleanup returns LUA_NOREF");

		lua_settop(L, 0);
		Check(Load(L, R"(
			LuauTaskResult = 0
			task.defer(function() LuauTaskResult += 1 end)
			task.delay(0, function() LuauTaskResult += 2 end)
			task.spawn(function() task.wait(0); LuauTaskResult += 4 end)
		)", "luau-task") == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK,
			"task scheduling source executes");
		engine.Threads.Step();
		engine.Threads.Step();
		lua_getglobal(L, "LuauTaskResult");
		Check(lua_tonumber(L, -1) == 7, "task.defer, task.delay, and task.wait resume correctly");

		lua_settop(L, 0);
		const auto CancellationLoad = Load(L, R"(
			UnexpectedTaskRuns = 0
			CancelOrder = ""
			CanceledTaskWeak = setmetatable({}, { __mode = "v" })
			local function Unexpected()
				UnexpectedTaskRuns += 1
			end

			local Delay = task.delay(0, Unexpected)
			assert(task.cancel(Delay) and not task.cancel(Delay))
			assert(task.cancel(task.defer(Unexpected)))
			local Waiting = task.spawn(function()
				task.wait(0)
				Unexpected()
			end)
			assert(task.cancel(Waiting))
			local Duplicate = coroutine.create(Unexpected)
			task.delay(0, Duplicate)
			task.defer(Duplicate)
			assert(task.cancel(Duplicate) and not task.cancel(Duplicate))
			local Retained = coroutine.create(function(Value) return Value end)
			do
				local Payload = {}
				CanceledTaskWeak[2] = Payload
				task.defer(Retained, Payload)
				assert(task.cancel(Retained))
			end
			local Resumed, Result = coroutine.resume(Retained, "manual")
			assert(Resumed and Result == "manual")
			local Rescheduled = coroutine.create(function(...)
				local First, Middle, Last = ...
				CancelRescheduledArgs = select("#", ...) == 3 and First == "second" and Middle == nil and Last == 23
			end)
			task.delay(0, Rescheduled, "canceled delay")
			task.defer(Rescheduled, "canceled defer")
			assert(task.cancel(Rescheduled))
			task.delay(0, Rescheduled, "second", nil, 23)
			do
				local FarFuture = task.delay(3600, Unexpected)
				CanceledTaskWeak[1] = FarFuture
				assert(task.cancel(FarFuture))
			end

			local Active = task.spawn(function()
				local Self = coroutine.running()
				task.defer(Self)
				CancelRejectRunning = not task.cancel(Self)
				task.spawn(function() CancelRejectAncestor = not task.cancel(Self) end)
				coroutine.yield()
				Unexpected()
			end)
			assert(task.cancel(Active))
			assert(not task.cancel(coroutine.create(Unexpected)))
			assert(not task.cancel(task.spawn(function() end)))
			assert(not pcall(task.cancel, Unexpected))
			assert(not pcall(task.delay, 0 / 0, Unexpected))
			assert(not pcall(task.wait, 0 / 0))

			local SignalValue = Signal.new()
			local SignalWait = task.spawn(function()
				CancelSignalStillResumed = SignalValue:Wait() == "signal result"
			end)
			assert(not task.cancel(SignalWait))
			task.defer(SignalWait, "canceled scheduler result")
			assert(task.cancel(SignalWait))
			SignalValue:Fire("signal result")

			local Later
			task.defer(function()
				assert(task.cancel(Later))
				CancelOrder ..= "first "
				task.defer(function() CancelOrder ..= "appended" end)
			end)
			Later = task.defer(Unexpected)
			task.defer(function() CancelOrder ..= "pending " end)
		)", "luau-task-cancellation");
		const auto CancellationRun = CancellationLoad == LUA_OK ? lua_pcall(L, 0, 0, 0) : CancellationLoad;
		if (CancellationRun != LUA_OK)
			std::cerr << "[Runtime:Task] " << (lua_tostring(L, -1) ? lua_tostring(L, -1) : "Unknown Luau error") << '\n';
		Check(CancellationRun == LUA_OK, "task.cancel validates pending ownership and leaves a signal-only wait intact");
		lua_settop(L, 0);
		lua_gc(L, LUA_GCCOLLECT, 0);
		lua_getglobal(L, "CanceledTaskWeak");
		if (lua_istable(L, -1)) {
			lua_rawgeti(L, -1, 1);
			Check(lua_isnil(L, -1), "cancellation releases the timed coroutine registry root before its deadline");
			lua_pop(L, 1);
			lua_rawgeti(L, -1, 2);
			Check(lua_isnil(L, -1), "cancellation releases references to queued arguments");
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		engine.Threads.Step();
		engine.Threads.Step();
		for (const char *Name : {"CancelRejectRunning", "CancelRejectAncestor", "CancelSignalStillResumed",
								"CancelRescheduledArgs"}) {
			lua_getglobal(L, Name);
			Check(lua_toboolean(L, -1), Name);
			lua_pop(L, 1);
		}
		lua_getglobal(L, "UnexpectedTaskRuns");
		Check(lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0,
			"canceled delay, wait, and deferred callbacks never resume automatically");
		lua_pop(L, 1);
		lua_getglobal(L, "CancelOrder");
		const char *CancelOrder = lua_tostring(L, -1);
		Check(CancelOrder && std::string_view(CancelOrder) == "first pending appended",
			"a deferred callback can cancel a later turn in its batch without reordering survivors");
		lua_pop(L, 1);

		auto *SharedTask = lua_newthread(L);
		const bool SharedTaskLoaded = Load(SharedTask, "", "luau-task-cancel-bound") == LUA_OK;
		std::size_t Added = 0;
		if (SharedTaskLoaded)
			while (Added < MaximumQueuedScriptTasks &&
				engine.Threads.QueueScheduledTask(SharedTask, ThreadEngine::ScheduledTask::Type::Delay, 3600, {}))
				++Added;
		Check(Added == MaximumQueuedScriptTasks && !engine.Threads.QueueDeferredTask(SharedTask, {}),
			"both task submission routes share the scheduler queue bound");
		Check(engine.Threads.CancelPendingTasks(L, SharedTask) && !engine.Threads.CancelPendingTasks(L, SharedTask) &&
				engine.Threads.QueueDeferredTask(SharedTask, {}) && engine.Threads.CancelPendingTasks(L, SharedTask),
			"cancellation retires all owned entries and immediately makes room for new tasks");
		lua_pop(L, 1);

		lua_settop(L, 0);
		lua_pushcfunction(L, [](lua_State *State) {
			lua_pushboolean(
				State,
				GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel)
			);
			return 1;
		}, "HasTaskMutationAuthority");
		lua_setglobal(L, "HasTaskMutationAuthority");
		{
			ScriptSecurityScope Scope({ScriptExecutionDomain::Client, {ScriptCapability::NetworkReceive}});
			Check(Load(L, R"(
				DeferredTaskCanMutate = nil
				DelayedTaskCanMutate = nil
				WaitTaskCanMutate = nil
				task.defer(function() DeferredTaskCanMutate = HasTaskMutationAuthority() end)
				task.delay(0, function() DelayedTaskCanMutate = HasTaskMutationAuthority() end)
				task.spawn(function()
					task.wait(0)
					WaitTaskCanMutate = HasTaskMutationAuthority()
				end)
			)", "luau-task-security") == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK,
				"restricted task scheduling source executes");
		}
		engine.Threads.Step();
		engine.Threads.Step();
		for (const char *Name : {"DeferredTaskCanMutate", "DelayedTaskCanMutate", "WaitTaskCanMutate"}) {
			lua_getglobal(L, Name);
			Check(!lua_toboolean(L, -1), "task continuation preserves its originating restricted capability context");
			lua_pop(L, 1);
		}

		lua_settop(L, 0);
		lua_pushcfunction(
			L,
			[](lua_State *State) {
				lua_pushboolean(
					State, GetCurrentScriptSecurityContext().HasCapability(ScriptCapability::MutateDataModel)
				);
				return 1;
			},
			"HasSignalMutationAuthority"
		);
		lua_setglobal(L, "HasSignalMutationAuthority");
		{
			ScriptSecurityScope Scope({ScriptExecutionDomain::Client, {ScriptCapability::NetworkReceive}});
			Check(
				Load(
					L,
					R"(
				SecuritySignal = Signal.new()
				SignalCallbackCanMutate = nil
				SecuritySignal:Connect(function()
					SignalCallbackCanMutate = HasSignalMutationAuthority()
				end)
			)",
					"luau-signal-security-connect"
				) == LUA_OK &&
					lua_pcall(L, 0, 0, 0) == LUA_OK,
				"restricted signal callback source connects"
			);
		}
		Check(
			Load(L, "SecuritySignal:Fire()", "luau-signal-security-fire") == LUA_OK && lua_pcall(L, 0, 0, 0) == LUA_OK,
			"restricted signal callback fires from a trusted native entry"
		);
		lua_getglobal(L, "SignalCallbackCanMutate");
		Check(!lua_toboolean(L, -1), "signal callback preserves its originating restricted capability context");
		lua_pop(L, 1);

		lua_settop(L, 0);
		const auto SignalLoadStatus = Load(L, R"(
			local SignalValue = Signal.new()
			local Result = 0
			local Connection = SignalValue:Connect(function(Value) Result += Value end)
			SignalValue:Fire(2)
			Connection:Disconnect()
			SignalValue:Fire(4)
			SignalValue:Once(function(Value) Result += Value end)
			SignalValue:Fire(8)
			SignalValue:Fire(16)
			SignalResult = Result
			Connection = nil
		)", "luau-signal");
		const auto SignalExecutionStatus = SignalLoadStatus == LUA_OK ? lua_pcall(L, 0, 0, 0) : SignalLoadStatus;
		if (SignalExecutionStatus != LUA_OK)
			std::cerr << "Luau Signal regression diagnostic: " <<
				(lua_tostring(L, -1) ? lua_tostring(L, -1) : "unknown Luau error") << '\n';
		Check(SignalExecutionStatus == LUA_OK,
			"Signal callbacks and userdata garbage collection execute without native failure");
		lua_gc(L, LUA_GCCOLLECT, 0);
		lua_getglobal(L, "SignalResult");
		Check(lua_tonumber(L, -1) == 10, "Signal Connect, Once, Fire, and Disconnect preserve callback semantics");
		lua_settop(L, 0);
	}

	void TestWorldCacheRetirement() {
		using namespace gargantuan;
		auto Survivor = std::make_shared<DataModel>();
		auto &Journal = ChangeJournal::Get();
		auto &Dirty = RenderDirtyAccumulator::Get();
		const auto SurvivorScope = Survivor->GetObjectId();
		const auto SurvivorCursor = Journal.CreateCursor(SurvivorScope);
		Survivor->SetName("SurvivingWorld");
		const auto SurvivorRecords = Journal.Read(SurvivorCursor).Records.size();
		const auto SurvivorDirty = Dirty.GetPendingObjectCount(SurvivorScope);
		Check(SurvivorRecords != 0 && SurvivorDirty != 0, "live world has journal and render state");
		ObjectId PreviousScope;
		for (std::size_t Cycle = 0; Cycle < 100; ++Cycle) {
			auto World = std::make_shared<DataModel>();
			const auto Scope = World->GetObjectId();
			Check(Scope != PreviousScope, "replacement world has a fresh generation-safe scope");
			const auto Cursor = Journal.CreateCursor(Scope);
			auto PartValue = std::make_shared<Part>();
			PartValue->SetParent(World->GetService("Workspace"));
			World->Destroy();
			Check(!Journal.Read(Cursor).Records.empty(), "Destroy preserves final records for live consumers");
			Check(Dirty.GetPendingObjectCount(Scope) != 0, "Destroy preserves pending render removal");
			World.reset();
			Check(Journal.Read(Cursor).Records.empty() && Journal.CreateCursor(Scope).NextSequence == 1,
				"last world owner releases the journal stream including its retained sequence state");
			Check(Dirty.GetPendingObjectCount(Scope) == 0, "last world owner releases headless render dirty state");
			Check(Journal.Read(SurvivorCursor).Records.size() == SurvivorRecords &&
				Dirty.GetPendingObjectCount(SurvivorScope) == SurvivorDirty,
				"retiring another world never clears the active world's consumers");
			PreviousScope = Scope;
		}
	}

	void TestPackagedRuntimeScriptCode() {
		using namespace gargantuan;
		constexpr std::string_view Source = R"(
-- synthetic source comment
local function HiddenDiagnosticFunction(Input)
	local HiddenDiagnosticVariable = Input + 1
	return HiddenDiagnosticVariable
end
return HiddenDiagnosticFunction(40)
)";
		const auto Stripped = CompileRuntimeScript(Source, RuntimeScriptDiagnostics::Stripped);
		const auto LineInfo = CompileRuntimeScript(Source, RuntimeScriptDiagnostics::LineInfo);
		const auto Full = CompileRuntimeScript(Source, RuntimeScriptDiagnostics::Full);
		Check(Stripped.Error.empty() && LineInfo.Error.empty() && Full.Error.empty() &&
			!Stripped.Bytecode.empty() && Stripped.Bytecode == CompileRuntimeScript(Source, RuntimeScriptDiagnostics::Stripped).Bytecode,
			"Pinned release compiler emits deterministic loadable bytecode");
		Check(Stripped.Bytecode.find("synthetic source comment") == std::string::npos &&
			Stripped.Bytecode.find("HiddenDiagnosticFunction") == std::string::npos &&
			LineInfo.Bytecode.find("HiddenDiagnosticFunction") != std::string::npos &&
			LineInfo.Bytecode.find("HiddenDiagnosticVariable") == std::string::npos &&
			Full.Bytecode.find("HiddenDiagnosticVariable") != std::string::npos,
			"Release diagnostic policies preserve the corresponding stock Luau metadata levels");
		const auto Invalid = CompileRuntimeScript("local =", RuntimeScriptDiagnostics::Stripped);
		const auto Oversized = CompileRuntimeScript(std::string(MaximumScriptSourceBytes + 1, 'x'), RuntimeScriptDiagnostics::Stripped);
		Check(Invalid.Bytecode.empty() && !Invalid.Error.empty() && Oversized.Bytecode.empty() && !Oversized.Error.empty(),
			"Syntax errors and over-limit source produce no distributable bytecode");

		const auto PublicId = ProjectId::New().ToString();
		CheckThrows<std::invalid_argument>([&] { (void)AdmitTrustedRuntimeScriptCode(Stripped.Bytecode, "wrong", PublicId); },
			"Trusted script adapter rejects incompatible compiler identity");
		CheckThrows<std::invalid_argument>([&] {
			(void)AdmitTrustedRuntimeScriptCode(std::string(2, '\0'), GetRuntimeScriptCompilerIdentity(), PublicId);
		}, "Trusted script adapter rejects an invalid bytecode header before VM load");

		auto World = std::make_shared<DataModel>();
		{
			ScriptEngine Engine(World);
			std::size_t DirectSize = 0;
			const std::unique_ptr<char, decltype(&std::free)> Direct(
				luau_compile(Source.data(), Source.size(), &Engine.CompileOptions, &DirectSize), std::free
			);
			Check(Direct && std::string_view(Direct.get(), DirectSize) == Stripped.Bytecode,
				"Package compiler matches ordinary Engine startup compiler with stripped diagnostics");
			auto Bind = [&](const std::shared_ptr<LuaSourceContainer> &ScriptValue, std::string_view Code) {
				auto Result = CompileRuntimeScript(Code, RuntimeScriptDiagnostics::Stripped);
				Check(Result.Error.empty() && !Result.Bytecode.empty(), "Fixture script compiled");
				ScriptValue->BindRuntimeScriptCode(AdmitTrustedRuntimeScriptCode(
					std::move(Result.Bytecode), GetRuntimeScriptCompilerIdentity(), ScriptValue->GetSourceId()
				));
			};
			auto OpenModule = std::make_shared<ModuleScript>();
			OpenModule->SetName("OpenRuntimeCode");
			OpenModule->SetSource("return { Value = 40 }");
			OpenModule->SetParent(World);
			auto CompiledModule = std::make_shared<ModuleScript>();
			CompiledModule->SetName("CompiledRuntimeCode");
			Bind(CompiledModule, "return { Value = require('./OpenRuntimeCode').Value + 1 }");
			CompiledModule->SetParent(World);
			auto CompiledScript = std::make_shared<Script>();
			CompiledScript->SetName("PrivateRuntimeScriptName");
			Bind(CompiledScript, R"(
local Loaded = require('./CompiledRuntimeCode')
assert(Loaded.Value == 41)
task.wait(0)
assert(script.Name == 'PrivateRuntimeScriptName' and Loaded == require('./CompiledRuntimeCode'))
Loaded.Cached = true
)");
			CompiledScript->SetParent(World);
			Check(CompiledScript->HasExecutableCode() && !CompiledScript->HasSource() &&
				CompiledScript->GetRuntimeScriptChunkName().find("PrivateRuntimeScriptName") == std::string::npos &&
				CompiledScript->GetScriptDiagnosticName() == "GScript/" + CompiledScript->GetSourceId(),
				"Compiled execution has opaque diagnostics and a separate live navigation identity");
			CheckThrows<std::invalid_argument>([&] { CompiledScript->SetSource("error('source fallback')"); },
				"Admitted compiled code cannot change to clear source through source mutation");
			CheckThrows<std::invalid_argument>([&] { CompiledScript->SetSourceVersion(2); },
				"Admitted compiled code cannot be served for a mismatched source version");
			{
				ScriptSecurityScope Denied(ScriptSecurityContext::ClientRuntime());
				const auto UntrustedTarget = std::make_shared<ModuleScript>();
				CheckThrows<std::invalid_argument>([&] { CompiledModule->CopyRuntimeScriptCodeTo(*UntrustedTarget); },
					"Compiled runtime code cannot be bound from a non-core execution domain");
			}
			auto ClonedCode = std::make_shared<ModuleScript>();
			CompiledModule->CopyRuntimeScriptCodeTo(*ClonedCode);
			ClonedCode->SetName("ClonedRuntimeCode");
			ClonedCode->SetParent(World);
			Check(ClonedCode->HasRuntimeScriptCode() && !ClonedCode->HasSource() &&
				ClonedCode->GetScriptDiagnosticName() == CompiledModule->GetScriptDiagnosticName() &&
				ClonedCode->GetRuntimeScriptChunkName() != CompiledModule->GetRuntimeScriptChunkName(),
				"Trusted clone inherits script code and diagnostic identity with unique live navigation identity");
			Engine.RunBootstrapScript(CompiledScript);
			Check(CompiledScript->Status == ScriptStatus::Yielded, "Compiled Script can require mixed modules and suspend");
			Engine.Threads.Step();
			Check(CompiledScript->Status == ScriptStatus::Finished, "Compiled Script preserves its context and module identity on resume");
			auto OpenScript = std::make_shared<Script>();
			OpenScript->SetName("OpenScript");
			OpenScript->SetRuntimeSourceDiagnostics(RuntimeScriptDiagnostics::LineInfo);
			OpenScript->SetSource(R"(
local Loaded = require('./CompiledRuntimeCode')
local Cloned = require('./ClonedRuntimeCode')
assert(Loaded.Value == Cloned.Value and Loaded.Cached and not Cloned.Cached and Loaded ~= Cloned)
assert(debug.info(1, 'l') > 0)
)");
			OpenScript->SetParent(World);
			Engine.RunBootstrapScript(OpenScript);
			Check(OpenScript->Status == ScriptStatus::Finished, "Open and compiled callers share module identity, while clones remain distinct");
			OpenScript->SetRuntimeSourceDiagnostics(RuntimeScriptDiagnostics::LineInfo);
			CheckThrows<std::invalid_argument>([&] { OpenScript->SetRuntimeSourceDiagnostics(RuntimeScriptDiagnostics::Stripped); },
				"Managed Open diagnostic policy is stable after activation and tolerates identical replay");
		}
		World->Destroy();
	}

	void TestPlayStepFailureBoundary() {
		using namespace gargantuan;
		auto Authoring = std::make_shared<DataModel>();
		Authoring->MarkPersistenceSubtreeArchivable();
		std::shared_ptr<Instance> Root = Authoring;
		const auto Before = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		for (const bool StandardException : {true, false}) {
			PlaySession Session({7002}, Before, InstanceSerialization::InstanceFormat::Json,
				std::filesystem::temp_directory_path(), 64, 64, 1);
			auto Runtime = Session.GetWorld();
			const auto RuntimeRoot = Runtime ? Runtime->GetService("Workspace") : nullptr;
			auto Run = Runtime ? std::dynamic_pointer_cast<RunService>(Runtime->GetService("RunService")) : nullptr;
			Check(Run && Session.GetState() == PlaySessionState::Running,
				"native step failure fixture starts a real isolated running session");
			if (!Run) continue;
			(void)Session.DrainDiagnostics();
			std::size_t Calls = 0;
			const auto Connection = Run->PreRender->Connect([&](float) {
				++Calls;
				if (StandardException) throw std::length_error(std::string(4096, 'x'));
				throw 7;
			});
			Session.Step();
			Check(Session.GetState() == PlaySessionState::Failed && Calls == 1 && Session.GetWorld() == Runtime,
				"a native step exception becomes a retained failed session instead of escaping the host pump");
			Session.Step();
			Check(Calls == 1, "a failed session cannot continue simulation or retry a partial native step");
			const auto Diagnostics = Session.DrainDiagnostics();
			Check(Diagnostics.size() == 1 && Diagnostics.front().Severity == "Error" &&
				Diagnostics.front().Category == "Runtime" &&
				Diagnostics.front().Message.starts_with("[Editor:PlaySession] Runtime step failed") &&
				Diagnostics.front().Message.size() <= PlaySession::MaximumDiagnosticBytes &&
				(!StandardException || Diagnostics.front().Message.size() == PlaySession::MaximumDiagnosticBytes),
				"native failure remains an explicit bounded error diagnostic, including unknown exceptions");
			Connection->Disconnect();
			Session.Stop();
			Check(Session.GetState() == PlaySessionState::Stopped && !Session.GetWorld() &&
				RuntimeRoot && RuntimeRoot->GetDestroyed(),
				"normal Stop retires the failed runtime without reader detachment or a forced process exit");
		}
		Check(InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root) == Before,
			"failed runtime steps and explicit retirement leave the authoring graph unchanged");
		Authoring->Destroy();
	}

	void TestPlayDiagnosticBounds() {
		using namespace gargantuan;
		auto World = std::make_shared<DataModel>();
		World->MarkPersistenceSubtreeArchivable();
		auto SpamScript = std::make_shared<Script>();
		SpamScript->SetArchivable(true);
		SpamScript->SetName("DiagnosticSpam");
		SpamScript->SetSource(R"(
			for Index = 1, 300 do print("spam", Index) end
			warn("warning after spam")
			error("error after spam")
		)");
		auto Workspace = World->GetService("Workspace");
		Workspace->SetArchivable(true);
		SpamScript->SetParent(Workspace);
		std::shared_ptr<Instance> Root = World;
		const auto BeforePlay = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		PlaySession Session(
			{7001}, BeforePlay, InstanceSerialization::InstanceFormat::Json,
			std::filesystem::temp_directory_path(), 64, 64, 1
		);
		auto RuntimeSpam = std::dynamic_pointer_cast<Script>(Session.GetWorld()->FindFirstChild("DiagnosticSpam", true));
		Check(RuntimeSpam && RuntimeSpam->GetEnabled() && RuntimeSpam->GetSource().find("warning after spam") != std::string::npos,
			"Play diagnostic fixture retains its enabled Script source");
		for (int Step = 0; Step < 4; ++Step) Session.Step();
		auto Diagnostics = Session.DrainDiagnostics();
		Check(Diagnostics.size() == PlaySession::MaximumDiagnostics &&
			std::ranges::is_sorted(Diagnostics, {}, &PlayDiagnostic::Sequence) &&
			Diagnostics.front().Sequence > 1,
			"runtime diagnostic spam evicts oldest records from the bounded Play queue without blocking");
		Check(std::ranges::any_of(Diagnostics, [](const PlayDiagnostic &Diagnostic) {
			return Diagnostic.Severity == "Warning" && Diagnostic.Message == "warning after spam";
		}) && std::ranges::any_of(Diagnostics, [](const PlayDiagnostic &Diagnostic) {
			return Diagnostic.Severity == "Error" && Diagnostic.Message.find("error after spam") != std::string::npos;
		}), "warning and runtime error diagnostics remain classified after bounded log pressure");
		Session.Stop();
		auto StopDiagnostics = Session.DrainDiagnostics();
		Check(StopDiagnostics.size() == 1 && StopDiagnostics[0].Category == "Runtime" &&
			StopDiagnostics[0].Message == "Play session stopped",
			"stopped Play session retains only its own final queued lifecycle diagnostic after a drain");
		const auto AfterPlay = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
		Check(AfterPlay == BeforePlay,
			"runtime diagnostics do not mutate authoring hierarchy or persistent state");
	}
}

namespace {
	void TestRuntimeWorkAccounting() {
		using namespace gargantuan::runtime_detail;
		WorkSample Sample{}, Isolated{};
		static std::uint64_t Allocations = 0, Bytes = 0;
		{
			WorkCapture Capture(&Sample, []() noexcept { return Allocations; }, []() noexcept { return Bytes; });
			{
				WorkScope Parent(WorkPhase::DesiredState);
				++Allocations; Bytes += 16;
				{
					WorkScope Child(WorkPhase::DependencyClosure);
					++Allocations; Bytes += 32;
					RecordWorkUnits(WorkPhase::DependencyClosure, 3);
					RecordWorkDisposition(WorkPhase::DependencyClosure, true, 2);
					RecordWorkDisposition(WorkPhase::DependencyClosure, false);
				}
			}
			const auto &Parent = Sample[static_cast<std::size_t>(WorkPhase::DesiredState)];
			const auto &Child = Sample[static_cast<std::size_t>(WorkPhase::DependencyClosure)];
			Check(Parent.ExclusiveNanoseconds + Child.ExclusiveNanoseconds == Parent.Nanoseconds &&
				Child.ExclusiveNanoseconds == Child.Nanoseconds,
				"exclusive diagnostics partition nested work without double counting");
			Check(Parent.Allocations == 2 && Parent.AllocatedBytes == 48 && Child.Allocations == 1 &&
				Child.AllocatedBytes == 32 && Child.Units == 3 && Child.Retained == 2 && Child.Rejected == 1,
				"work counters preserve inclusive allocation and candidate definitions");
			try {
				WorkScope Outer(WorkPhase::SessionStep);
				WorkCapture Nested(&Isolated);
				WorkScope Inner(WorkPhase::SessionStep);
				throw 7;
			} catch (int) {}
			Check(ActiveWorkSample == &Sample && ActiveWorkScope == nullptr &&
				Isolated[static_cast<std::size_t>(WorkPhase::SessionStep)].Calls == 1,
				"nested work capture and exception restore scope and capture ownership");
			{
				WorkCapture Disabled(nullptr);
				WorkScope NoWork(WorkPhase::ContentStep);
				RecordWorkUnits(WorkPhase::ContentStep);
			}
			Check(Sample[static_cast<std::size_t>(WorkPhase::ContentStep)].Calls == 0,
				"disabled work diagnostics record nothing");
			auto &Units = Sample[0].Units;
			Units = std::numeric_limits<std::uint64_t>::max() - 1;
			RecordWorkUnits(WorkPhase::ContentStep, 3);
			Check(Units == std::numeric_limits<std::uint64_t>::max(), "work counters saturate");
		}
		Check(!ActiveWorkSample && !ActiveWorkScope && !ActiveWorkAllocationReader && !ActiveWorkAllocationBytesReader,
			"completed capture retains no sample, scope or reader callback");
	}
}

int main(int ArgumentCount, char **Arguments) {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
	} catch (const std::exception &exception) {
		std::cerr << "Runtime schema bootstrap failed: " << exception.what() << '\n';
		return 1;
	}

	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--play-step-failure") {
		TestPlayStepFailureBoundary();
		if (Failures == 0) std::cout << "[Editor:PlaySession] Native step failure and explicit retirement passed\n";
		return Failures == 0 ? 0 : 1;
	}
	TestRuntimeWorkAccounting();
	TestTerrainWorkspaceOwnership();
	TestTerrainColliderQueryProjection();
	TestTerrainGatewayOutstandingEditLimit();
	TestTerrainRuntimeLuau();
	TestHierarchyAndDestruction();
	TestServiceProviderSemantics();
	TestObjectIdsAndChanges();
	TestObservedMutationSignals();
	TestWorldRootConstraintValidation();
	TestCheckedResolutionAndOwnedPaths();
	TestDiskFilesystemRecursiveHardening();
	TestJobSystem();
	TestSchemaMetadata();
	TestRuntimeSchemaRegistry();
	TestRuntimeSchemaLifecycle();
	TestCustomEnumPreRun();
	TestClassExtensionSchema();
	TestCustomClassSchema();
	TestRenderSnapshotExtraction();
	TestViewportPickClipPlanes();
	TestRenderBackendBoundary();
	TestScriptSecurityModel();
	TestMutationGateway();
	TestInstanceAttributes();
	TestAttributeLuauTypePreservation();
	TestInstanceTags();
	TestBoundedJournalCursor();
	TestJournalCursorRangeReference();
	TestPinnedJournalRead();
	TestWorldCacheRetirement();
	TestSnapshotBaseline();
	TestWireJournalAndLoopbackReplication();
	TestProtocolInputHardening();
	TestSharedFrameRing();
	TestClassExtensionRuntime();
	TestCustomClassRuntime();
	TestSerializationGoldenFixtures();
	TestSourceMountAndFileLink();
	TestProjectCreationJsonNames();
	TestAuthoritativeTransactions();
	TestProjectRevisionPersistence();
	TestEditorHostUnicodeProjectRoot();
	TestEditorRequestQueue();
	TestEditorHostProtocol();
	TestEditorHostPropertyBatch();
	TestLuauExceptionBoundary();
	TestScriptCoroutineRegistryRoot();
	TestCompletedScriptRootRetirement();
	TestScriptSandboxIdentity();
	TestManagedScriptRetention();
	TestScriptSelfCleanupDuringResume();
	TestScriptQueueReentrantMutation();
	TestServerScriptDestroysEngineDataModel();
	TestLuauEmbeddingCompatibility();
	TestPackagedRuntimeScriptCode();
	TestPlayStepFailureBoundary();
	TestPlayDiagnosticBounds();
	if (Failures == 0) std::cout << "All foundation tests passed\n";
	return Failures == 0 ? 0 : 1;
}
