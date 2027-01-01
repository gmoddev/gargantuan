#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/assets/GasInstanceSerialization.hpp"
#include "CoordinateSceneCodec.hpp"
#include "gargantuan/classes/Character.hpp"
#include "assets/PreparedInstanceSerialization.hpp"
#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/runtime/SpatialDomainMember.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/LuaSourceContainer.hpp"
#include "gargantuan/classes/Sound.hpp"
#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/datatypes/Color3.hpp"
#include "gargantuan/datatypes/Enum.hpp"
#include "gargantuan/datatypes/UDim.hpp"
#include "gargantuan/datatypes/UDim2.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/TagIndex.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/services/AudioMixService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/classes/PlayerGui.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "serialization/JsonCodec.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <istream>
#include <memory>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace gargantuan::InstanceSerialization {
	using json = JsonCodec::Json;

	namespace Internal {
		std::size_t JsonRetainedBytes(const json &Value) {
			std::size_t Bytes = 0;
			if (Value.is_object()) {
				const auto &Object = Value.get_ref<const json::object_t &>();
				Bytes += sizeof(Object) + Object.capacity() * sizeof(json::object_t::value_type);
				for (const auto &[Key, Child] : Object)
					Bytes += Key.capacity() + 1 + JsonRetainedBytes(Child);
			} else if (Value.is_array()) {
				const auto &Array = Value.get_ref<const json::array_t &>();
				Bytes += sizeof(Array) + Array.capacity() * sizeof(json);
				for (const auto &Child : Array) Bytes += JsonRetainedBytes(Child);
			} else if (Value.is_string()) {
				const auto &String = Value.get_ref<const json::string_t &>();
				Bytes += sizeof(String) + String.capacity() + 1;
			}
			return Bytes;
		}

		struct PreparedInstanceDocument final {
			explicit PreparedInstanceDocument(json Value,
				std::shared_ptr<const RuntimeSchemaRegistry> Schema = {}) : Contents(std::move(Value)),
				SchemaSnapshot(std::move(Schema)),
				RetainedBytes(sizeof(PreparedInstanceDocument) + 2 * sizeof(void *) + JsonRetainedBytes(Contents)) {}
			json Contents;
			std::shared_ptr<const RuntimeSchemaRegistry> SchemaSnapshot;
			std::size_t RetainedBytes;
		};
	}

	// Serialization

	using Serializable =
		std::variant<bool, CFrame, Color3, double, EnumItem, float, glm::vec3, int, std::string_view, UDim, UDim2, Vector2>;

	namespace {
		using DocumentNodeIds = std::unordered_map<const Instance *, std::uint32_t>;
		constexpr char BlockCellsKey[] = "NativeBlockCellsV1";
		// Existing v5 worlds encode the default spatial domain by omission.
		bool IsOptionalSpatialMembership(std::string_view Name, const InstanceProperty &Property) {
			return Name == "SpatialRegion" && Property.Nullable &&
				Property.ObjectReferenceClassSchemaId == SchemaId::FromNativeName("Engine", "SpatialRegion");
		}

		json ProjectCellBytes(std::span<const std::uint8_t> Bytes) {
			if (Bytes.empty() || Bytes.size() > Gas::MaximumBinaryBytes)
				throw std::length_error("[BlockGrid:Save] Cell payload exceeds the native GAS record limit");
			constexpr char Digits[] = "0123456789abcdef";
			constexpr std::size_t ChunkBytes = MaximumProtocolStringBytes / 2;
			auto Result = json::array();
			for (std::size_t Offset = 0; Offset < Bytes.size(); Offset += ChunkBytes) {
				const auto Chunk = Bytes.subspan(Offset, std::min(ChunkBytes, Bytes.size() - Offset));
				std::string Text(Chunk.size() * 2, '0');
				for (std::size_t I = 0; I < Chunk.size(); ++I) {
					Text[2*I] = Digits[Chunk[I] >> 4];
					Text[2*I+1] = Digits[Chunk[I] & 15];
				}
				Result.push_back(std::move(Text));
			}
			return Result;
		}

		blockgrid::SegmentData ReadCellBytes(const json &Chunks) {
			if (!Chunks.is_array() || Chunks.empty() ||
				Chunks.size() > (Gas::MaximumBinaryBytes * 2 + MaximumProtocolStringBytes - 1) / MaximumProtocolStringBytes)
				throw std::invalid_argument("[BlockGrid:Load] Invalid cell payload length");
			const auto Nibble = [](char Digit) -> unsigned {
				if (Digit >= '0' && Digit <= '9') return Digit - '0';
				if (Digit >= 'a' && Digit <= 'f') return Digit - 'a' + 10;
				throw std::invalid_argument("[BlockGrid:Load] Invalid cell payload encoding");
			};
			std::vector<std::uint8_t> Bytes;
			for (const auto &Chunk : Chunks) {
				if (!Chunk.is_string()) throw std::invalid_argument("[BlockGrid:Load] Expected cell bytes");
				const auto &Text = Chunk.get_ref<const std::string &>();
				if (Text.empty() || Text.size() % 2 || Text.size() > MaximumProtocolStringBytes ||
					(&Chunk != &Chunks.back() && Text.size() != MaximumProtocolStringBytes) ||
					Text.size() / 2 > Gas::MaximumBinaryBytes - Bytes.size())
					throw std::invalid_argument("[BlockGrid:Load] Invalid cell byte count");
				for (std::size_t I = 0; I < Text.size(); I += 2)
					Bytes.push_back(static_cast<std::uint8_t>((Nibble(Text[I]) << 4) | Nibble(Text[I+1])));
			}
			return Bytes;
		}
		blockgrid::SegmentManifest ReadGridManifest(const json& Chunks) {
			constexpr std::size_t MaximumBytes=41+32*((blockgrid::MaximumEncodedBytes+blockgrid::SegmentBytes-1)/blockgrid::SegmentBytes);
			if (!Chunks.is_array() || Chunks.size()!=1 || !Chunks.front().is_string() ||
				Chunks.front().get_ref<const std::string&>().size()>2*MaximumBytes)
				throw std::invalid_argument("[BlockGrid:Load] Invalid cell manifest length");
			return blockgrid::DecodeSegmentManifest(ReadCellBytes(Chunks));
		}
		blockgrid::SegmentRequirements CollectGridSegments(const json& Root) {
			blockgrid::SegmentRequirements Result;
			std::vector<const json*> Pending{&Root};
			std::size_t Seen{};
			while (!Pending.empty()) {
				const auto* Node=Pending.back();Pending.pop_back();
				if (++Seen>MaximumPersistenceObjects || !Node->is_object()) throw std::invalid_argument("[BlockGrid:Load] Invalid document hierarchy");
				const auto Manifest=Node->find(blockgrid::SegmentKey);
				if (Manifest!=Node->end()) {
					if (Node->value("ClassName",std::string{})!="BlockGrid" || Node->contains(BlockCellsKey))
						throw std::invalid_argument("[BlockGrid:Load] Conflicting or misplaced native cell manifest");
					Result.Add(ReadGridManifest(*Manifest));
				}
				const auto Children=Node->find("Children");
				if (Children!=Node->end()) {
					if (!Children->is_array() || Children->size()>MaximumPersistenceObjects-Seen-Pending.size())
						throw std::length_error("[BlockGrid:Load] Invalid document child count");
					for (const auto& Child:*Children) Pending.push_back(&Child);
				}
			}
			return Result;
		}

		template <class Visit>
		void CollectDocumentNodes(std::span<const std::shared_ptr<Instance>> Roots, DocumentNodeIds &Ids,
			Visit VisitNode, bool IncludesTerrain = false, const terrain::DomainTerrainBindings *Domains = nullptr,
			bool GatheringDomains = false) {
			if (Roots.size() > MaximumPersistenceObjects)
				throw std::length_error("Instance persistence hierarchy exceeds its object limit");
			if (Domains && (Domains->size() > terrain::MaximumDomainTerrainBindings ||
				(!Domains->empty() && (Domains->begin()->first == 0 || Domains->rbegin()->first > MaximumPersistenceObjects))))
				throw std::invalid_argument("Invalid domain terrain owner table");
			struct PendingNode {
				std::shared_ptr<Instance> Object;
				std::size_t Depth;
				std::uint32_t Parent;
			};
			std::vector<PendingNode> Pending;
			for (auto Root = Roots.rbegin(); Root != Roots.rend(); ++Root) {
				if (auto *Model = dynamic_cast<DataModel *>(Root->get())) {
					const auto Space = std::dynamic_pointer_cast<Workspace>(
						Model->FindFirstChildOfClass("Workspace", false));
					const auto TerrainValue = Space ? Space->GetTerrain() : nullptr;
					if (TerrainValue && !IncludesTerrain &&
						(TerrainValue->GetRegionSource() || TerrainValue->GetField().GetRevision() != 0 ||
							TerrainValue->GetField().GetGrid() != terrain::GridSpec{}))
						throw std::runtime_error("[Terrain:Persistence] An edited scene requires its terrain manifest");
				}
				if (dynamic_cast<AudioMixService *>(Root->get()))
					throw std::invalid_argument("AudioMixService is a runtime-only service and cannot be a document root");
				if (dynamic_cast<PlayerGui *>(Root->get()))
					throw std::invalid_argument("PlayerGui is a runtime-only container and cannot be a document root");
				if (dynamic_cast<Terrain *>(Root->get()))
					throw std::invalid_argument("Terrain is a protected world projection and cannot be a document root");
				Pending.push_back({*Root, 1, 0});
			}
			while (!Pending.empty()) {
				auto [Node, Depth, Parent] = std::move(Pending.back());
				Pending.pop_back();
				if (!Node || Depth > MaximumProtocolJsonDepth || Ids.size() >= MaximumPersistenceObjects)
					throw std::length_error("Instance persistence hierarchy exceeds its depth or object limit");
				const auto Id = static_cast<std::uint32_t>(Ids.size() + 1);
				if (const auto *Member = dynamic_cast<const SpatialDomainMember *>(Node.get());
					Member && Member->HasAssignedRegion() && !Member->GetAssignedRegion())
					throw std::invalid_argument("[Spatial:Persistence] Clear or replace the destroyed domain assignment before saving");
				if (!GatheringDomains) {
					auto *Region = dynamic_cast<SpatialRegion *>(Node.get());
					const auto Owner = Region ? Region->GetTerrain() : nullptr;
					const bool Edited = Owner && (Owner->GetRegionSource() || Owner->GetField().GetRevision() || Owner->GetField().GetGrid() != terrain::GridSpec{});
					const auto Bound = Domains && Domains->contains(Id);
					if (Edited != Bound || (Bound && !Domains->at(Id).IsValid()))
						throw std::invalid_argument("[Terrain:Persistence] Domain terrain requires its matching place binding");
				}
				if (!Ids.emplace(Node.get(), Id).second)
					throw std::invalid_argument("Instance persistence hierarchy repeats an object");
				VisitNode(*Node, Parent);
				// A non-Archivable node is included, while its descendants remain outside the document.
				if (Node->GetArchivable()) {
					for (auto Child = Node->Children.rbegin(); Child != Node->Children.rend(); ++Child) {
						if (dynamic_cast<AudioMixService *>(Child->get()) || dynamic_cast<PlayerGui *>(Child->get()) ||
							dynamic_cast<Terrain *>(Child->get())) continue;
						if (Pending.size() >= MaximumPersistenceObjects - Ids.size())
							throw std::length_error("Instance persistence hierarchy exceeds its object limit");
						Pending.push_back({*Child, Depth + 1, Id});
					}
				}
			}
			if (Domains && !Domains->empty() && Domains->rbegin()->first > Ids.size())
				throw std::invalid_argument("Domain terrain owner is outside the document");
			if (!GatheringDomains && Roots.size() == 1 && dynamic_cast<DataModel *>(Roots.front().get())) {
				const auto *World = static_cast<DataModel *>(Roots.front().get());
				if (!World->GetSpatialRegions().empty())
					for (const auto &[Node, Id] : Ids) {
						const auto *Member = dynamic_cast<const SpatialDomainMember *>(Node);
						const auto Target = Member ? Member->GetAssignedRegion() : std::nullopt;
						if (Target && !Ids.contains(Target->get()))
							throw std::invalid_argument("[Spatial:Persistence] An assigned domain is outside the saved hierarchy");
					}
			}
		}

		bool IsNativeSavedProperty(std::string_view Name, const InstanceProperty &Property) {
			return Name != "Parent" && !Property.CustomSchemaPropertyType &&
				Property.PersistencePolicy == InstanceProperty::Persistence::Saved &&
				Property.Read && Property.Write;
		}

		template <class Visit>
		void VisitSavedProperties(const InstanceClassDefinition &Class, const Visit &VisitProperty) {
			for (const auto &[Name, Property] : Class.Properties)
				if (IsNativeSavedProperty(Name, Property)) VisitProperty(Name, Property);
			if (Class.BaseSchemaId) {
				const auto *Base = InstanceClassRegistry::GetDefinitionBySchemaId(*Class.BaseSchemaId);
				if (!Base) throw std::runtime_error("Published class has no registered base SchemaId");
				VisitSavedProperties(*Base, VisitProperty);
			}
		}

		WireEnumItem ReadSavedEnum(Instance &Node, const InstanceProperty &Property) {
			const auto [TypeName, Value] = Property.ReadEnumValue(&Node);
			const auto Type = Enums::GetEnums().find(TypeName);
			const auto Item = Type == Enums::GetEnums().end()
				? std::optional<EnumItem>{} : Type->second->FromValue(Value);
			if (!Item) throw std::runtime_error("Persisted native enum property has an unknown canonical value");
			return {std::string(TypeName), std::string(Item->Name)};
		}

		void CollectSourceId(Instance &Node, std::unordered_set<std::string> &Seen) {
			if (auto *Script = dynamic_cast<LuaSourceContainer *>(&Node))
				if (!ProjectId::Parse(Script->GetSourceId()) || !Seen.insert(Script->GetSourceId()).second)
					throw std::invalid_argument("Persisted Script SourceId is invalid or duplicated");
		}
	}

	namespace Json {
		// NOTE: InstanceFormat is based off Rojo's model format with a few exceptions:
		// - All properties are assumed to be explicit for forward compatibility
		// - Serializables are not restricted to just instances, ie. it can also be used
		//   for configuration files
		// - Because of this, removed Enum's explicit format to implement a new EnumItem
		//   explicit format that also specifies the EnumType
		// - Int32 and Int64 are merged into Int as those are irrelevant to Gargantuan

		struct SerializationState {
			bool Cloning{};
			bool Coordinates{};
			bool HasGridSegments{};
			blockgrid::SegmentCapture* GridSegments{};
			std::unordered_map<std::shared_ptr<Instance>, json> InstanceMap;
			DocumentNodeIds NodeIds;
			std::unordered_set<std::string> SourceIds;
		};

		using SerializedPair = std::pair<const char *, json>;
		std::optional<SerializedPair> TrySerializeValue(std::any unknown) {
			if (!unknown.has_value()) return std::nullopt;

			if (auto *value = std::any_cast<bool>(&unknown)) {
				return SerializedPair{"Bool", *value};
			} else if (auto *value = std::any_cast<CFrame>(&unknown)) {
				glm::vec3 position = value->Position;
				glm::mat3 rotation = value->Rotation;
				std::vector<float> components{
					position.x,
					position.y,
					position.z,
					rotation[0][0],
					rotation[0][1],
					rotation[0][2],
					rotation[1][0],
					rotation[1][1],
					rotation[1][2],
					rotation[2][0],
					rotation[2][1],
					rotation[2][2]
				};
				return SerializedPair{"CFrame", components};
			} else if (auto *value = std::any_cast<Color3>(&unknown)) {
				return SerializedPair{"Color3", {value->R, value->G, value->B}};
			} else if (auto *value = std::any_cast<double>(&unknown)) {
				return SerializedPair{"Double", *value};
			} else if (auto *value = std::any_cast<EnumItem>(&unknown)) {
				return SerializedPair{"EnumItem", {value->EnumType->Name, value->Name}};
			} else if (auto *value = std::any_cast<float>(&unknown)) {
				return SerializedPair{"Float", *value};
			} else if (auto *value = std::any_cast<glm::vec3>(&unknown)) {
				return SerializedPair{"Vector3", {value->x, value->y, value->z}};
			} else if (auto *value = std::any_cast<int>(&unknown)) {
				return SerializedPair{"Int", *value};
			} else if (auto *value = std::any_cast<std::string>(&unknown)) {
				return SerializedPair{"String", *value};
			} else if (auto *value = std::any_cast<std::string_view>(&unknown)) {
				return SerializedPair{"String", std::string(value->data(), value->size())};
			} else if (auto *value = std::any_cast<UDim>(&unknown)) {
				return SerializedPair{"UDim", {value->Scale, value->Offset}};
			} else if (auto *value = std::any_cast<UDim2>(&unknown)) {
				return SerializedPair{"UDim2", {value->X.Scale, value->X.Offset, value->Y.Scale, value->Y.Offset}};
			} else if (auto *value = std::any_cast<Vector2>(&unknown)) {
				return SerializedPair{"Vector2", {value->GetX(), value->GetY()}};
			} else {
				return std::nullopt;
			}
		}

		void
		SerializeProperties(
			const InstanceClassDefinition *definition,
			std::shared_ptr<Instance> instance,
			const SerializationState &state,
			json &properties
		) {
			VisitSavedProperties(*definition, [&](const std::string &key, const InstanceProperty &property) {
				if (key == "ApplicationEntry") {
					if (const auto *World = dynamic_cast<DataModel *>(instance.get()); World && World->GetApplicationEntry().empty()) return;
				}
				if (property.ReadEnumValue) {
					const auto Enum = ReadSavedEnum(*instance, property);
					properties[key] = json::object({SerializedPair{"EnumItem", {Enum.EnumType, Enum.Item}}});
					return;
				}
				if (property.ReadObjectReference) {
					auto Referenced = property.ReadObjectReference(instance.get());
					if (!Referenced && IsOptionalSpatialMembership(key, property)) return;
					if (!Referenced) properties[key] = json::object({{"InstanceReference", nullptr}});
					else if (auto Found = state.NodeIds.find(Referenced.get()); Found != state.NodeIds.end())
						properties[key] = json::object({{"InstanceReference", Found->second}});
					else if (property.Nullable) properties[key] = json::object({{"InstanceReference", nullptr}});
					else throw std::invalid_argument("Non-nullable persisted reference leaves the serialized document");
					return;
				}

				auto value = property.Read(instance.get());
				if (auto serialized = TrySerializeValue(value); serialized.has_value()) {
					properties[key] = json::object({serialized.value()});
				}
			});
		}

		json SerializeInstance(std::shared_ptr<Instance> instance, SerializationState &state) {
			if (state.InstanceMap.contains(instance)) {
				return state.InstanceMap.at(instance);
			}
			CollectSourceId(*instance, state.SourceIds);

			std::vector<json> children;
			children.reserve(instance->Children.size());
			for (auto &child : instance->Children) {
				if (state.NodeIds.contains(child.get())) children.emplace_back(SerializeInstance(child, state));
			}

			auto *definition = InstanceClassRegistry::GetDefinition(instance.get());
			auto properties = json::object();
			SerializeProperties(definition, instance, state, properties);

			json serialized;
			serialized["Name"] = instance->GetName();
			serialized["ClassName"] = definition->ConstructionKind == SchemaClassConstructionKind::CustomData
				? definition->CanonicalName : definition->ClassName;
			serialized["ClassSchemaId"] = definition->Id.ToString();
			serialized["ClassDefinitionVersion"] = definition->DefinitionVersion;
			serialized["NodeId"] = state.NodeIds.at(instance.get());
			serialized["Properties"] = properties;
			if (const auto *Actor = dynamic_cast<const Character *>(instance.get())) {
				const auto Point = Actor->GetPreciseLocalPosition();
				if (state.Coordinates) {
					if (!properties.contains("CFrame") || glm::vec3(Point) != Actor->GetPosition())
						throw std::invalid_argument("[World:Save] Inconsistent actor translation");
					serialized[CoordinateCodec::Translation] = CoordinateCodec::Encode(Point);
				} else if (Point != glm::dvec3(Actor->GetPosition())) {
					throw std::invalid_argument("[World:Save] A precise actor cannot be written in a compact format");
				}
			}
			if (auto Grid = dynamic_cast<const BlockGrid *>(instance.get())) {
				auto Bytes=blockgrid::Encode(Grid->GetField(),state.Cloning?blockgrid::DataProfile::Clone:blockgrid::DataProfile::Authored);
				if (state.GridSegments && Bytes.size()>blockgrid::SegmentBytes) {
					serialized[blockgrid::SegmentKey]=ProjectCellBytes(state.GridSegments->Store(Bytes));state.HasGridSegments=true;
				} else serialized[BlockCellsKey]=ProjectCellBytes(Bytes);
			}
			serialized["Attributes"] = json::object();
			for (const auto &[name, value] : instance->GetAttributeValues(ScriptSecurityContext::CoreTrusted()))
				serialized["Attributes"][name] = JsonCodec::EncodeWireValue(value);
			serialized["Extensions"] = json::array();
			for (const auto &[extensionId, properties] : instance->GetExtensionPropertyOverrides(
				ScriptSecurityContext::CoreTrusted()
			)) {
				auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(extensionId);
				if (!extension) throw std::runtime_error("Serialized extension definition is missing");
				json encoded{
					{"ExtensionSchemaId", extensionId.ToString()},
					{"DefinitionVersion", extension->DefinitionVersion},
					{"Properties", json::object()},
				};
				for (const auto &[name, value] : properties)
					encoded["Properties"][name] = JsonCodec::EncodeWireValue(value);
				serialized["Extensions"].push_back(std::move(encoded));
			}
			serialized["CustomProperties"] = json::array();
			for (const auto &[declaringClassId, properties] : instance->GetCustomClassPropertyOverrides(
				ScriptSecurityContext::CoreTrusted()
			)) {
				auto *declaringClass = GetActiveRuntimeSchemaRegistry().FindClassById(declaringClassId);
				if (!declaringClass) throw std::runtime_error("Serialized custom class definition is missing");
				json encoded{
					{"DeclaringClassSchemaId", declaringClassId.ToString()},
					{"DefinitionVersion", declaringClass->DefinitionVersion},
					{"Properties", json::object()},
				};
				for (const auto &[name, value] : properties)
					encoded["Properties"][name] = JsonCodec::EncodeWireValue(value);
				serialized["CustomProperties"].push_back(std::move(encoded));
			}
			serialized["Tags"] = json::array();
			if (auto dataModel = instance->GetDataModel())
				for (const auto &tag : dataModel->Tags.GetTags(dataModel->GetObjectId(), instance->GetObjectId(), ScriptSecurityContext::CoreTrusted()))
					serialized["Tags"].push_back(tag);
			else for (const auto &tag : instance->GetDetachedTagsForAdoption()) serialized["Tags"].push_back(tag);
			serialized["Children"] = children;

			state.InstanceMap.emplace(instance, serialized);
			return serialized;
		}
	}

	void VisitDocumentRegions(const std::shared_ptr<DataModel> &Root, const std::function<void(SpatialRegion &, std::uint32_t)> &Visit) {
		if (Root->GetSpatialRegions().empty()) return;
		const std::shared_ptr<Instance> Base = Root;
		DocumentNodeIds Ids;
		CollectDocumentNodes(std::span(&Base, 1), Ids, [&](Instance &Owner, std::uint32_t) {
			if (auto Region = dynamic_cast<SpatialRegion *>(&Owner)) Visit(*Region, Ids.at(&Owner));
		}, true, nullptr, true);
	}

	static std::string SerializeTree(InstanceFormat format, std::shared_ptr<Instance> &instance,
		std::optional<AssetContentId> TerrainManifest, const terrain::DomainTerrainBindings &Domains, bool Cloning,
		blockgrid::SegmentCapture* GridSegments, bool Coordinates = false) {
		const auto World = instance ? instance->GetDataModel() : nullptr;
		const auto Origin = World ? World->GetWorldOrigin() : std::nullopt;
		if (Coordinates && (!Origin || instance.get() != World.get() || Cloning))
			throw std::invalid_argument("[World:Save] Coordinate scenes require a complete precision DataModel");
		// A detached local template may be cloned only when every projected
		// position is exact. A clone must never strip the world's reference.
		if (!Coordinates && Origin && (!Cloning || instance.get() == World.get()))
			throw std::invalid_argument("[World:Save] Use the coordinate scene writer");
		switch (format) {
		case InstanceFormat::Json: {
			if (TerrainManifest && (!TerrainManifest->IsValid() || !dynamic_cast<DataModel *>(instance.get())))
				throw std::invalid_argument("[Terrain:Persistence] The manifest requires a DataModel scene root");
			Json::SerializationState state;
			state.Cloning = Cloning;
			state.Coordinates = Coordinates;
			state.GridSegments=GridSegments;
			CollectDocumentNodes(std::span(&instance, 1), state.NodeIds, [](Instance &, std::uint32_t) {},
				TerrainManifest.has_value(), &Domains, Cloning);
			auto serialized = Json::SerializeInstance(instance, state);
			serialized["Version"] = TerrainManifest ? TerrainSceneVersion : 5;
			if (!Domains.empty()) {
				if (!dynamic_cast<DataModel *>(instance.get()) || Domains.size() > terrain::MaximumDomainTerrainBindings)
					throw std::invalid_argument("[Terrain:Persistence] Invalid domain terrain table");
				serialized["Version"] = DomainTerrainSceneVersion;
				auto Entries = json::array();
				for (const auto &[Node, Digest] : Domains) Entries.push_back({Node, Digest.ToString()});
				serialized["DomainTerrain"] = std::move(Entries);
			}
			if (TerrainManifest) serialized["TerrainManifest"] = TerrainManifest->ToString();
			if (state.HasGridSegments) {
				serialized["GridBaseVersion"]=serialized["Version"];serialized["Version"]=SegmentedGridSceneVersion;
			}
			if (Coordinates) {
				CoordinateCodec::Wrap(serialized, *Origin);
				JsonCodec::ValidateTree(serialized);
			}
			auto Encoded = JsonCodec::Encode(serialized, "Instance persistence");
			if (!Encoded) throw std::runtime_error(Encoded.error().Format());
			if (Coordinates && Encoded->size() > MaximumProtocolDocumentBytes)
				throw std::length_error("[World:Save] Coordinate scene exceeds the document limit");
			return std::move(*Encoded);
		}
		default: {
			return "";
		}
		}
	};

	std::string Serialize(InstanceFormat Format, std::shared_ptr<Instance> &Root, std::optional<AssetContentId> Manifest,
		const terrain::DomainTerrainBindings &Domains,blockgrid::SegmentCapture* GridSegments) {
		return SerializeTree(Format, Root, Manifest, Domains, false,GridSegments);
	}

	std::string SerializeCoordinateScene(const std::shared_ptr<DataModel> &World,
		std::optional<AssetContentId> TerrainManifest, const terrain::DomainTerrainBindings &Domains,
		blockgrid::SegmentCapture *GridSegments) {
		AssertAuthoritativeMutation("SerializeCoordinateScene");
		std::shared_ptr<Instance> Root = World;
		return SerializeTree(InstanceFormat::Json, Root, TerrainManifest, Domains, false, GridSegments, true);
	}

	std::string SerializeClone(std::shared_ptr<Instance> Root,blockgrid::SegmentCapture* GridSegments) {
		return SerializeTree(InstanceFormat::Json, Root, {}, {}, true,GridSegments);
	}

	std::string SerializeEmptyProject(InstanceFormat Format, std::string_view ProjectName) {
		if (Format != InstanceFormat::Json)
			throw std::runtime_error("Binary instance formats are not yet implemented");
		json Placeholder{
			{"Version", 0},
			{"Name", ProjectName},
			{"ClassName", "DataModel"},
			{"Properties", json::object()},
			{"Children", json::array()},
		};
		auto Encoded = JsonCodec::Encode(Placeholder, "Empty project");
		if (!Encoded) throw std::runtime_error(Encoded.error().Format());
		return std::move(*Encoded);
	}

	namespace {
		struct GasCaptureBudget {
			blockgrid::SegmentCapture Grids;
			std::size_t ValueCount = 0;
			std::size_t TextBytes = 0;

			void AddText(std::string_view Text) {
				if (Text.size() > Gas::MaximumDocumentBytes - TextBytes)
					throw std::length_error("GAS document exceeds its byte limit");
				TextBytes += Text.size();
			}

			void AddValue(std::string_view Name, const Gas::Value &Value) {
				if (++ValueCount > Gas::MaximumValues)
					throw std::length_error("GAS document exceeds its value-count limit");
				AddText(Name);
				if (const auto *Binary = std::get_if<Gas::Binary>(&Value)) {
					if (Binary->size() > Gas::MaximumBinaryBytes || Binary->size() > Gas::MaximumDocumentBytes - TextBytes)
						throw std::length_error("[BlockGrid:Save] Native binary record exceeds document budget");
					TextBytes += Binary->size();
				}
				const auto *Wire = std::get_if<WireValue>(&Value);
				if (!Wire) return;
				if (const auto *Text = std::get_if<std::string>(Wire)) AddText(*Text);
				if (const auto *Enum = std::get_if<WireEnumItem>(Wire)) {
					AddText(Enum->EnumType);
					AddText(Enum->Item);
				}
			}
		};

		Gas::Properties CaptureGasProperties(const std::map<std::string, WireValue> &Values,
			GasCaptureBudget &Budget) {
			Gas::Properties Result;
			for (const auto &[Name, Value] : Values) {
				const auto Entry = Result.emplace_hint(Result.end(), Name, Value);
				Budget.AddValue(Name, Entry->second);
			}
			return Result;
		}

		Gas::Value CaptureGasProperty(Instance &Node, const std::string &Name,
			const InstanceProperty &Property, const DocumentNodeIds &Ids) {
			if (Property.ReadEnumValue) return WireValue(ReadSavedEnum(Node, Property));
			if (Property.ReadObjectReference) {
				const auto Target = Property.ReadObjectReference(&Node);
				if (!Target && Property.Nullable) return Gas::LocalReference{};
				if (Target) {
					const auto Found = Ids.find(Target.get());
					if (Found != Ids.end()) return Gas::LocalReference{Found->second};
				}
				throw std::invalid_argument("GAS reference is unresolved or leaves the selected graph: " + Name);
			}
			auto Encoded = EncodeNativeWireValue(Property.Read(&Node));
			if (!Encoded || std::holds_alternative<WireSchemaEnumValue>(*Encoded))
				throw std::invalid_argument("GAS has no persistence adapter for native property " + Name);
			return std::move(*Encoded);
		}

		Gas::Node CaptureGasNode(Instance &Object, std::uint32_t Parent, const DocumentNodeIds &Ids,
			GasCaptureBudget &Budget) {
			if (Object.GetDestroyed() || Object.IsDestroying())
				throw std::invalid_argument("GAS graph contains a destroyed Instance");
			const auto *Definition = InstanceClassRegistry::GetDefinition(&Object);
			if (!Definition || !InstanceClassRegistry::IsConstructible(*Definition))
				throw std::invalid_argument("GAS graph contains an unavailable class");
			Gas::Node Node;
			Node.Parent = Parent;
			Node.Class = Definition->Id;
			Node.DefinitionVersion = Definition->DefinitionVersion;
			Node.Name = Object.GetName();
			Budget.AddText(Node.Name);
			if (auto Grid = dynamic_cast<const BlockGrid *>(&Object)) {
				auto Bytes=blockgrid::Encode(Grid->GetField());
				const bool Segmented=Bytes.size()>blockgrid::SegmentBytes;
				auto Entry=Node.SavedProperties.emplace(Segmented?blockgrid::SegmentKey:BlockCellsKey,
					Segmented?Budget.Grids.Store(Bytes):std::move(Bytes)).first;
				Budget.AddValue(Entry->first, Entry->second);
			}
			VisitSavedProperties(*Definition, [&](const std::string &Name, const InstanceProperty &Property) {
				if (Name == "ApplicationEntry") {
					if (const auto *World = dynamic_cast<DataModel *>(&Object); World && World->GetApplicationEntry().empty()) return;
				}
				if (IsOptionalSpatialMembership(Name, Property) && !Property.ReadObjectReference(&Object)) return;
				auto Value = CaptureGasProperty(Object, Name, Property, Ids);
				Budget.AddValue(Name, Value);
				Node.SavedProperties.insert_or_assign(Name, std::move(Value));
			});
			const auto Security = ScriptSecurityContext::CoreTrusted();
			const auto &Schema = GetActiveRuntimeSchemaRegistry();
			Node.Attributes = CaptureGasProperties(Object.GetAttributeValues(Security), Budget);
			for (const auto &[Id, Properties] : Object.GetExtensionPropertyOverrides(Security)) {
				const auto *Extension = Schema.FindExtensionById(Id);
				if (!Extension) throw std::invalid_argument("GAS extension definition is missing");
				Node.Extensions.push_back({Id, Extension->DefinitionVersion, CaptureGasProperties(Properties, Budget)});
			}
			for (const auto &[Id, Properties] : Object.GetCustomClassPropertyOverrides(Security)) {
				const auto *DeclaringClass = Schema.FindClassById(Id);
				if (!DeclaringClass) throw std::invalid_argument("GAS custom property class is missing");
				Node.CustomProperties.push_back({Id, DeclaringClass->DefinitionVersion,
					CaptureGasProperties(Properties, Budget)});
			}
			if (auto World = Object.GetDataModel())
				Node.Tags = World->Tags.GetTags(World->GetObjectId(), Object.GetObjectId(), Security);
			else Node.Tags = Object.GetDetachedTagsForAdoption();
			for (const auto &Tag : Node.Tags) Budget.AddText(Tag);
			return Node;
		}
	}

	SerializationResult<Gas::Document> CaptureGasDocument(
		std::span<const std::shared_ptr<Instance>> Roots, Gas::DocumentKind Kind,
		std::optional<Gas::PlaceMetadata> Place, std::vector<Gas::Dependency> Dependencies) {
		try {
			AssertAuthoritativeMutation("CaptureGasDocument");
			RequireFrozenRuntimeSchema("CaptureGasDocument");
			for (const auto &Root : Roots) {
				const auto Owner = Root ? Root->GetDataModel() : nullptr;
				if (Owner && Owner->GetWorldOrigin())
					throw std::invalid_argument("[World:Save] GAS does not carry a world reference");
			}
			Gas::Document Result{.Kind = Kind, .Dependencies = std::move(Dependencies), .Place = std::move(Place)};
			DocumentNodeIds Ids;
			std::vector<std::pair<Instance *, std::uint32_t>> Ordered;
			CollectDocumentNodes(Roots, Ids, [&](Instance &Object, std::uint32_t Parent) {
				Ordered.emplace_back(&Object, Parent);
			}, Kind == Gas::DocumentKind::Place && Result.Place && Result.Place->TerrainManifest.has_value(),
				Result.Place ? &Result.Place->Domains : nullptr);
			Result.Nodes.reserve(Ordered.size());
			GasCaptureBudget Budget;
			std::unordered_set<std::string> SourceIds;
			for (const auto &[Object, Parent] : Ordered) {
				if (const auto *Actor = dynamic_cast<const Character *>(Object);
					Actor && Actor->GetPreciseLocalPosition() != glm::dvec3(Actor->GetPosition()))
					throw std::invalid_argument("[World:Save] GAS cannot preserve actor translation");
				CollectSourceId(*Object, SourceIds);
				Result.Nodes.push_back(CaptureGasNode(*Object, Parent, Ids, Budget));
			}
			Result.GridSegments=std::move(Budget.Grids.Parts);
			if (auto Validated = Gas::Encode(Result); !Validated) return std::unexpected(Validated.error());
			return Result;
		} catch (const std::length_error &Error) {
			return SerializationFailure(SerializationErrorCode::LimitExceeded, Error.what(), "GAS graph capture");
		} catch (const std::bad_alloc &) {
			return SerializationFailure(SerializationErrorCode::InternalFailure, "Allocation failed", "GAS graph capture");
		} catch (const std::exception &Error) {
			return SerializationFailure(SerializationErrorCode::InvalidValue, Error.what(), "GAS graph capture");
		}
	}

	// Deserialization
	// FIXME: Current path refers to the parent when it really should refer to
	// the current child
	namespace {
		std::optional<std::string> ReadBoundedDocument(std::istream &Input) {
			std::string Result;
			std::array<char, 4096> Buffer{};
			while (Input) {
				Input.read(Buffer.data(), static_cast<std::streamsize>(Buffer.size()));
				const auto Count = static_cast<std::size_t>(Input.gcount());
				if (Count > MaximumProtocolDocumentBytes - Result.size()) return std::nullopt;
				Result.append(Buffer.data(), Count);
			}
			return Result;
		}
	}

	std::string DeserializationState::FormatCurrentPath() {
		std::ostringstream stream;
		int segmentCount = CurrentPath.size();
		for (int idx = 0; idx < segmentCount; idx++) {
			auto segment = CurrentPath[idx];
			stream << segment;
			if (idx < segmentCount - 1) stream << " -> ";
		}
		return stream.str();
	}

	std::optional<std::any> TryDeserializeProperty(const json &unknown, DeserializationState &state) {
		auto DecodeFloat = [](const json &Value) -> std::optional<float> {
			if (!Value.is_number()) return std::nullopt;
			const auto Decoded = Value.get<double>();
			if (!std::isfinite(Decoded) || Decoded < -std::numeric_limits<float>::max() ||
				Decoded > std::numeric_limits<float>::max()) return std::nullopt;
			return static_cast<float>(Decoded);
		};
		auto DecodeInt = [](const json &Value) -> std::optional<int> {
			if (Value.is_number_unsigned()) {
				const auto Decoded = Value.get<std::uint64_t>();
				if (Decoded > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) return std::nullopt;
				return static_cast<int>(Decoded);
			}
			if (!Value.is_number_integer()) return std::nullopt;
			const auto Decoded = Value.get<std::int64_t>();
			if (Decoded < std::numeric_limits<int>::min() || Decoded > std::numeric_limits<int>::max()) return std::nullopt;
			return static_cast<int>(Decoded);
		};
		if (unknown.size() == 0) return state.ReturnError("Missing explicit property to infer from");
		if (unknown.size() > 1) return state.ReturnError("Got too many possible property types");

		if (unknown.contains("Bool")) {
			auto value = unknown["Bool"];
			if (!value.is_boolean()) return state.ReturnError("Expected a boolean");
			return value.get<bool>();
		} else if (unknown.contains("CFrame")) {
			auto value = unknown["CFrame"];
			if (!value.is_array() || value.size() != 12) {
				return state.ReturnError("Expected CFrame to be an array of 12 components");
			};

			auto x = value[0];
			if (!x.is_number()) return state.ReturnError("Expected X component to be a float");

			auto y = value[1];
			if (!y.is_number()) return state.ReturnError("Expected Y component to be a float");

			auto z = value[2];
			if (!z.is_number()) return state.ReturnError("Expected Z component to be a float");

			auto r00 = value[3];
			if (!r00.is_number()) return state.ReturnError("Expected R00 component to be a float");

			auto r01 = value[4];
			if (!r01.is_number()) return state.ReturnError("Expected R01 component to be a float");

			auto r02 = value[5];
			if (!r02.is_number()) return state.ReturnError("Expected R02 component to be a float");

			auto r10 = value[6];
			if (!r10.is_number()) return state.ReturnError("Expected R10 component to be a float");

			auto r11 = value[7];
			if (!r11.is_number()) return state.ReturnError("Expected R11 component to be a float");

			auto r12 = value[8];
			if (!r12.is_number()) return state.ReturnError("Expected R12 component to be a float");

			auto r20 = value[9];
			if (!r20.is_number()) return state.ReturnError("Expected R20 component to be a float");

			auto r21 = value[10];
			if (!r21.is_number()) return state.ReturnError("Expected R21 component to be a float");

			auto r22 = value[11];
			if (!r22.is_number()) return state.ReturnError("Expected R22 component to be a float");

			auto X = DecodeFloat(x); auto Y = DecodeFloat(y); auto Z = DecodeFloat(z);
			auto R00 = DecodeFloat(r00); auto R01 = DecodeFloat(r01); auto R02 = DecodeFloat(r02);
			auto R10 = DecodeFloat(r10); auto R11 = DecodeFloat(r11); auto R12 = DecodeFloat(r12);
			auto R20 = DecodeFloat(r20); auto R21 = DecodeFloat(r21); auto R22 = DecodeFloat(r22);
			if (!X || !Y || !Z || !R00 || !R01 || !R02 || !R10 || !R11 || !R12 || !R20 || !R21 || !R22)
				return state.ReturnError("CFrame contains a non-finite or out-of-range component");
			return CFrame(
				glm::vec3(*X, *Y, *Z),
				glm::mat3(
					glm::vec3(*R00, *R01, *R02),
					glm::vec3(*R10, *R11, *R12),
					glm::vec3(*R20, *R21, *R22)
				)
			);
		} else if (unknown.contains("Color3")) {
			auto value = unknown["Color3"];
			if (!value.is_array() || value.size() != 3) {
				return state.ReturnError("Expected Color3 to be an array of RGB components");
			};

			auto r = value[0];
			if (!r.is_number()) return state.ReturnError("Expected red component to be a float");

			auto g = value[1];
			if (!g.is_number()) return state.ReturnError("Expected green component to be a float");

			auto b = value[2];
			if (!b.is_number()) return state.ReturnError("Expected blue component to be a float");

			auto R = DecodeFloat(r); auto G = DecodeFloat(g); auto B = DecodeFloat(b);
			if (!R || !G || !B) return state.ReturnError("Color3 contains a non-finite or out-of-range component");
			return Color3(*R, *G, *B);
		} else if (unknown.contains("Double")) {
			auto value = unknown["Double"];
			if (!value.is_number()) return state.ReturnError("Expected double");
			const auto Decoded = value.get<double>();
			if (!std::isfinite(Decoded)) return state.ReturnError("Expected a finite double");
			return Decoded;
		} else if (unknown.contains("EnumItem")) {
			auto value = unknown["EnumItem"];
			if (!value.is_array() || value.size() != 2) return state.ReturnError("Expected EnumItem to be an array of 2 strings");

			auto enumType = value[0];
			if (!enumType.is_string()) return state.ReturnError("Expected EnumType to be a string");

			auto enumName = value[1];
			if (!enumName.is_string()) return state.ReturnError("Expected EnumName to be a string");
			try {
				ValidateProtocolString(
					enumType.get_ref<const std::string &>(), MaximumProtocolIdentifierBytes, "Persisted enum type"
				);
				ValidateProtocolString(
					enumName.get_ref<const std::string &>(), MaximumProtocolIdentifierBytes, "Persisted enum item"
				);
			} catch (const std::exception &Error) {
				return state.ReturnError("Invalid persisted enum identity: {}", Error.what());
			}

			auto enumTypeString = enumType.get<std::string>();
			auto &enums = Enums::GetEnums();
			if (!enums.contains(enumTypeString)) return state.ReturnError("Unknown EnumType {}", enumTypeString);

			auto enumNameString = enumName.get<std::string>();
			for (auto &item : enums.at(enumTypeString)->Items) {
				if (item.Name == enumNameString) {
					return item;
				}
			}

			return state.ReturnError("Unknown EnumItem named {} of Enum {}", enumNameString, enumTypeString);
		} else if (unknown.contains("Float")) {
			auto value = unknown["Float"];
			if (!value.is_number()) return state.ReturnError("Expected float");
			auto Decoded = DecodeFloat(value);
			if (!Decoded) return state.ReturnError("Expected a finite in-range float");
			return *Decoded;
		} else if (unknown.contains("Vector3")) {
			auto value = unknown["Vector3"];
			if (!value.is_array() || value.size() != 3) return state.ReturnError("Expected Vector3 to be an array of 3 components");

			auto x = value[0];
			if (!x.is_number()) return state.ReturnError("Expected X component to be a float");

			auto y = value[1];
			if (!y.is_number()) return state.ReturnError("Expected Y component to be a float");

			auto z = value[2];
			if (!z.is_number()) return state.ReturnError("Expected Z component to be a float");

			auto X = DecodeFloat(x); auto Y = DecodeFloat(y); auto Z = DecodeFloat(z);
			if (!X || !Y || !Z) return state.ReturnError("Vector3 contains a non-finite or out-of-range component");
			return glm::vec3(*X, *Y, *Z);
		} else if (unknown.contains("Int")) {
			auto value = unknown["Int"];
			auto Decoded = DecodeInt(value);
			if (!Decoded) return state.ReturnError("Expected a signed 32-bit int");
			return *Decoded;
		} else if (unknown.contains("String")) {
			auto value = unknown["String"];
			if (!value.is_string()) return state.ReturnError("Expected string");
			const auto &Decoded = value.get_ref<const std::string &>();
			try { ValidateProtocolString(Decoded, MaximumProtocolStringBytes, "Persisted string"); }
			catch (const std::exception &Error) { return state.ReturnError("Invalid persisted string: {}", Error.what()); }
			return Decoded;
		} else if (unknown.contains("UDim")) {
			auto value = unknown["UDim"];
			if (!value.is_array() || value.size() != 2) return state.ReturnError("Expected UDim to be an array of 2 components");

			auto scale = value[0];
			if (!scale.is_number()) return state.ReturnError("Expected Scale component to be a float");

			auto offset = value[1];
			if (!offset.is_number_integer()) return state.ReturnError("Expected Offset component to be an integer");

			auto Scale = DecodeFloat(scale); auto Offset = DecodeInt(offset);
			if (!Scale || !Offset) return state.ReturnError("UDim contains a non-finite or out-of-range component");
			return UDim(*Scale, *Offset);
		} else if (unknown.contains("UDim2")) {
			auto value = unknown["UDim2"];
			if (!value.is_array() || value.size() != 4)
				return state.ReturnError("Expected UDim2 to be an array of 4 components");

			auto XScale = DecodeFloat(value[0]);
			auto XOffset = DecodeInt(value[1]);
			auto YScale = DecodeFloat(value[2]);
			auto YOffset = DecodeInt(value[3]);
			if (!XScale || !XOffset || !YScale || !YOffset)
				return state.ReturnError("UDim2 contains a non-finite or out-of-range component");
			return UDim2(*XScale, *XOffset, *YScale, *YOffset);
		} else if (unknown.contains("Vector2")) {
			auto value = unknown["Vector2"];
			if (!value.is_array() || value.size() != 2) return state.ReturnError("Expected Vector2 to be an array of 2 components");

			auto x = value[0];
			if (!x.is_number()) return state.ReturnError("Expected X component to be a float");

			auto y = value[1];
			if (!y.is_number()) return state.ReturnError("Expected Y component to be a float");

			auto X = DecodeFloat(x); auto Y = DecodeFloat(y);
			if (!X || !Y) return state.ReturnError("Vector2 contains a non-finite or out-of-range component");
			return Vector2(*X, *Y);
		}

		return state.ReturnError("Unsupported property value: %s", unknown.dump());
	};

	std::optional<std::shared_ptr<Instance>> TryDeserializeInstance(
		const json &contents,
		DeserializationState &state,
		bool requireAttributes,
		bool requireTags,
		bool requireExtensions,
		bool requireClassIdentity,
		bool requireCustomProperties,
		const WorldOrigin *Origin = nullptr
	) {
		if (state.CurrentPath.size() > MaximumProtocolJsonDepth)
			return state.ReturnError("Instance hierarchy exceeds its depth limit at {}", state.FormatCurrentPath());
		if (state.ObjectsDecoded == MaximumPersistenceObjects)
			return state.ReturnError("Instance document exceeds its object-count limit");
		++state.ObjectsDecoded;
		if (!contents.is_object())
			return state.ReturnError("Instance {} is not an object", state.FormatCurrentPath());
		if (!contents.contains("Name") || !contents["Name"].is_string()) {
			state.PushError("Child under {}has an invalid Name field", state.FormatCurrentPath());
			return std::nullopt;
		}
		const auto &name = contents["Name"];
		try { ValidateProtocolString(name.get_ref<const std::string &>(), MaximumProtocolStringBytes, "Instance name"); }
		catch (const std::exception &Error) { return state.ReturnError("Invalid Instance name: {}", Error.what()); }

		state.CurrentPath.push_back(name.get<std::string>());

		if (!contents.contains("Properties") || !contents["Properties"].is_object()) {
			state.PushError("Instance {} has an invalid Properties field", state.FormatCurrentPath());
			return std::nullopt;
		}
		const auto &properties = contents["Properties"];
		if (properties.size() > MaximumSnapshotPropertiesPerObject)
			return state.ReturnError("Instance {} exceeds its property-count limit", state.FormatCurrentPath());
		if (requireAttributes && (!contents.contains("Attributes") || !contents["Attributes"].is_object())) {
			state.PushError("Instance {} has an invalid Attributes field", state.FormatCurrentPath());
			return std::nullopt;
		}
		const auto attributes = contents.contains("Attributes") ? contents["Attributes"] : json::object();
		if (!attributes.is_object()) {
			state.PushError("Instance {} has an invalid Attributes field", state.FormatCurrentPath());
			return std::nullopt;
		}
		if (requireTags && (!contents.contains("Tags") || !contents["Tags"].is_array())) {
			state.PushError("Instance {} has an invalid Tags field", state.FormatCurrentPath());
			return std::nullopt;
		}
		auto tags = contents.contains("Tags") ? contents["Tags"] : json::array();
		if (!tags.is_array()) {
			state.PushError("Instance {} has an invalid Tags field", state.FormatCurrentPath());
			return std::nullopt;
		}
		if (requireExtensions && (!contents.contains("Extensions") || !contents["Extensions"].is_array())) {
			state.PushError("Instance {} has an invalid Extensions field", state.FormatCurrentPath());
			return std::nullopt;
		}
		auto extensions = contents.contains("Extensions") ? contents["Extensions"] : json::array();
		if (!extensions.is_array()) {
			state.PushError("Instance {} has an invalid Extensions field", state.FormatCurrentPath());
			return std::nullopt;
		}
		if (requireCustomProperties && (!contents.contains("CustomProperties") ||
			!contents["CustomProperties"].is_array())) {
			state.PushError("Instance {} has an invalid CustomProperties field", state.FormatCurrentPath());
			return std::nullopt;
		}
		auto customProperties = contents.contains("CustomProperties") ? contents["CustomProperties"] : json::array();
		if (!customProperties.is_array()) {
			state.PushError("Instance {} has an invalid CustomProperties field", state.FormatCurrentPath());
			return std::nullopt;
		}

		if (!contents.contains("Children") || !contents["Children"].is_array()) {
			state.PushError("Instance {} has an invalid Children field", state.FormatCurrentPath());
			return std::nullopt;
		}
		const auto &children = contents["Children"];
		if (children.size() > MaximumPersistenceObjects)
			return state.ReturnError("Instance {} exceeds its child-count limit", state.FormatCurrentPath());

		auto maybeClassName = contents["ClassName"];
		if (!maybeClassName.is_string()) {
			state.PushError("Instance {} has an invalid ClassName field", state.FormatCurrentPath());
			return std::nullopt;
		}

		auto className = maybeClassName.get<std::string>();
		try { ValidateProtocolString(className, MaximumProtocolIdentifierBytes, "Persisted class name"); }
		catch (const std::exception &Error) { return state.ReturnError("Invalid class name: {}", Error.what()); }
		const InstanceClassDefinition *definition = nullptr;
		if (requireClassIdentity) {
			if (!contents.contains("ClassSchemaId") || !contents["ClassSchemaId"].is_string() ||
				!contents.contains("ClassDefinitionVersion") || !contents["ClassDefinitionVersion"].is_number_unsigned()) {
				state.PushError("Instance {} has invalid stable class identity fields", state.FormatCurrentPath());
				return std::nullopt;
			}
			auto classId = SchemaId::Parse(contents["ClassSchemaId"].get<std::string>());
			auto decodedVersion = JsonCodec::DecodeUnsigned32(contents["ClassDefinitionVersion"]);
			const auto version = decodedVersion.value_or(0);
			definition = classId ? InstanceClassRegistry::GetDefinitionBySchemaId(*classId) : nullptr;
			const auto expectedName = definition && definition->ConstructionKind == SchemaClassConstructionKind::CustomData
				? definition->CanonicalName : definition ? definition->ClassName : std::string{};
			if (!definition || version == 0 || definition->DefinitionVersion != version || className != expectedName) {
				state.PushError("Instance {} has missing or incompatible class identity/version", state.FormatCurrentPath());
				return std::nullopt;
			}
		} else {
			definition = InstanceClassRegistry::GetDefinitionByName(className);
			if (definition && definition->ConstructionKind != SchemaClassConstructionKind::Native) definition = nullptr;
		}
		if (!definition) {
			state.PushError("Instance {} has unknown ClassName '{}'", state.FormatCurrentPath(), className);
			return std::nullopt;
		} else if (!InstanceClassRegistry::IsConstructible(*definition)) {
			state.PushError("Cannot deserialize instance {} of class {}", state.FormatCurrentPath(), className);
			return std::nullopt;
		}
		if (definition->Id == SchemaId::FromNativeName("Engine", "PlayerGui"))
			return state.ReturnError("PlayerGui is a runtime-only container");
		std::optional<std::uint32_t> DocumentId;
		if (state.FormatVersion >= 5) {
			if (!contents.contains("NodeId") || !contents["NodeId"].is_number_unsigned())
				return state.ReturnError("Instance {} has no unsigned document-local NodeId", state.FormatCurrentPath());
			DocumentId = JsonCodec::DecodeUnsigned32(contents["NodeId"]);
			if (!DocumentId || *DocumentId == 0 || *DocumentId > MaximumPersistenceObjects ||
				state.DocumentNodes.contains(*DocumentId))
				return state.ReturnError("Instance {} has duplicate or out-of-range NodeId", state.FormatCurrentPath());
		}

		auto instance = InstanceClassRegistry::Construct(*definition);
		if (DocumentId) state.DocumentNodes.emplace(*DocumentId, instance);
		if (Origin && state.ObjectsDecoded == 1) {
			auto *Realm = dynamic_cast<DataModel *>(instance.get());
			if (!Realm) return state.ReturnError("Coordinate scene must be rooted at a DataModel");
			Realm->InitializeWorldOrigin(*Origin);
		} else if (contents.contains(CoordinateCodec::Header)) {
			return state.ReturnError("Misplaced coordinate scene header");
		}
		auto *Actor = Origin ? dynamic_cast<Character *>(instance.get()) : nullptr;
		std::optional<glm::dvec3> Translation;
		if (Actor) {
			if (!contents.contains(CoordinateCodec::Translation) || !properties.contains("CFrame"))
				return state.ReturnError("Missing actor translation");
			Translation = CoordinateCodec::Decode(contents.at(CoordinateCodec::Translation));
			if (!Translation) return state.ReturnError("Invalid actor translation");
		} else if (contents.contains(CoordinateCodec::Translation)) {
			return state.ReturnError("Unexpected actor translation");
		}
		if (instance->ApplyPropertyMutation("Name", name.get<std::string>(), Enums::Permission::Engine) !=
			MutationStatus::Success) {
			instance->Destroy();
			return state.ReturnError("Failed to apply Name for {}", state.FormatCurrentPath());
		}
		constexpr auto MinimumRollOff = "RollOffMinDistance";
		constexpr auto MaximumRollOff = "RollOffMaxDistance";
		static constexpr auto SoundClassId = SchemaId::FromNativeName("Engine", "Sound");
		const bool HasSoundRollOffPair = definition->Id == SoundClassId &&
			properties.contains(MinimumRollOff) && properties.contains(MaximumRollOff);
		if (HasSoundRollOffPair) {
			const auto Minimum = TryDeserializeProperty(properties.at(MinimumRollOff), state);
			const auto Maximum = TryDeserializeProperty(properties.at(MaximumRollOff), state);
			const auto *MinimumValue = Minimum ? std::any_cast<float>(&*Minimum) : nullptr;
			const auto *MaximumValue = Maximum ? std::any_cast<float>(&*Maximum) : nullptr;
			if (!MinimumValue || !MaximumValue || *MinimumValue >= *MaximumValue) {
				instance->Destroy();
				return state.ReturnError("Invalid Sound rolloff distance pair in {}", state.FormatCurrentPath());
			}
			// The ordinary setters require min < max throughout the update. Choose
			// the first write from the new range and the freshly constructed Sound.
			const auto &SoundValue = static_cast<const Sound &>(*instance);
			const bool MaximumFirst = *MinimumValue >= SoundValue.GetRollOffMaxDistance();
			const auto Apply = [&](std::string_view Key, const std::any &Value) {
				return instance->ApplyPropertyMutation(Key, Value, Enums::Permission::Engine) == MutationStatus::Success;
			};
			try {
				const bool Applied = MaximumFirst ? Apply(MaximumRollOff, *Maximum) && Apply(MinimumRollOff, *Minimum)
					: Apply(MinimumRollOff, *Minimum) && Apply(MaximumRollOff, *Maximum);
				if (!Applied) throw std::invalid_argument("Sound rolloff property mutation rejected");
			} catch (const std::exception &Error) {
				instance->Destroy();
				return state.ReturnError("Failed to set Sound rolloff distances in {}: {}", state.FormatCurrentPath(), Error.what());
			}
		}
		for (auto &[key, property] : definition->AllProperties) {
			if (property->CustomSchemaPropertyType) continue;
			if (HasSoundRollOffPair && (key == MinimumRollOff || key == MaximumRollOff)) continue;
			if (state.FormatVersion >= 5 && key != "Parent" &&
				property->PersistencePolicy == InstanceProperty::Persistence::Saved &&
				property->SemanticType == InstanceProperty::DataType::ObjectReference &&
				property->ReadObjectReference && property->WriteObjectReference && !properties.contains(key) &&
				!IsOptionalSpatialMembership(key, *property)) {
				instance->Destroy();
				return state.ReturnError("Reference property '{}' is missing in {}", key, state.FormatCurrentPath());
			}
			if (key == "Parent" || !properties.contains(key) ||
				property->PersistencePolicy != InstanceProperty::Persistence::Saved || !property->Write)
				continue;

			auto value = properties[key];
			if (!value.is_object()) {
				state.PushError("Invalid value of property '{}' in {}", key, state.FormatCurrentPath());
				instance->Destroy();
				return std::nullopt;
			}
			if (state.FormatVersion >= 5 && property->SemanticType == InstanceProperty::DataType::ObjectReference) {
				if (!property->ReadObjectReference || !property->WriteObjectReference ||
					value.size() != 1 || !value.contains("InstanceReference")) {
					instance->Destroy();
					return state.ReturnError("Invalid reference property '{}' in {}", key, state.FormatCurrentPath());
				}
				std::optional<std::uint32_t> TargetId;
				const auto &EncodedReference = value["InstanceReference"];
				if (!EncodedReference.is_null()) {
					if (!EncodedReference.is_number_unsigned()) {
						instance->Destroy();
						return state.ReturnError("Reference property '{}' has no unsigned target ID", key);
					}
					TargetId = JsonCodec::DecodeUnsigned32(EncodedReference);
					if (!TargetId || *TargetId == 0 || *TargetId > MaximumPersistenceObjects) {
						instance->Destroy();
						return state.ReturnError("Reference property '{}' has an out-of-range target ID", key);
					}
				}
				if (state.PendingReferences.size() == MaximumPersistenceObjects * 16) {
					instance->Destroy();
					return state.ReturnError("Instance document exceeds its reference-count limit");
				}
				state.PendingReferences.push_back({instance, key, TargetId});
				continue;
			}

			auto maybeDeserialized = TryDeserializeProperty(value, state);
			if (!maybeDeserialized.has_value()) {
				state.PushError("Failed to deserialize value of property '{}' in {}", key, state.FormatCurrentPath());
				instance->Destroy();
				return std::nullopt;
			}

			auto deserialized = maybeDeserialized.value();

			try {
				if (key == "SourceId" && !state.PreserveSourceIds &&
					std::dynamic_pointer_cast<LuaSourceContainer>(instance)) {
					const auto *Identity = std::any_cast<std::string>(&deserialized);
					if (!Identity || !ProjectId::Parse(*Identity)) throw std::invalid_argument("Cloned Script SourceId is invalid");
					continue;
				}
				if (auto *EnumValue = std::any_cast<EnumItem>(&deserialized)) {
					if (!EnumValue->EnumType || instance->ApplyPropertyWireMutation(
							key,
							WireEnumItem{std::string(EnumValue->EnumType->Name), std::string(EnumValue->Name)},
							Enums::Permission::Engine,
							ScriptSecurityContext::CoreTrusted()
						) != MutationStatus::Success) {
						instance->Destroy();
						return state.ReturnError("Validation failed for enum property '{}' in {}", key, state.FormatCurrentPath());
					}
					continue;
				}
				if (!property->IsValueValid(deserialized)) {
					instance->Destroy();
					return state.ReturnError("Validation failed for property '{}' in {}", key, state.FormatCurrentPath());
				}
				// Materialization is a native validation boundary, like the enum path
				// above. It must not inherit the gameplay caller's property domain.
				const auto status = instance->ApplyPropertyMutation(key, deserialized, Enums::Permission::Engine,
					ScriptSecurityContext::CoreTrusted());
				if (status != MutationStatus::Success) throw std::runtime_error("Serialized property mutation rejected");
				if (Actor && key == "CFrame") {
					// Use the admitted value. The legacy authoring setter may have
					// suppressed a small movement near its default transform.
					const auto &Pose = std::any_cast<const CFrame &>(deserialized);
					if (glm::vec3(*Translation) != Pose.Position)
						throw std::invalid_argument("Actor translation does not match its projection");
					Actor->ApplyRuntimeTransform(Pose, Translation, *Origin);
				}
			} catch (const std::bad_any_cast &e) {
				instance->Destroy();
				return state.ReturnError(
					"Type mismatch on property '{}' in {}, expected {}, got approximately {}",
					key,
					state.FormatCurrentPath(),
					property->ReflectedTypedef,
					typeid(deserialized).name()
				);
			} catch (const std::exception &e) {
				instance->Destroy();
				return state.ReturnError(
					"Failed to set value of property '{}' in {}: {}", key, state.FormatCurrentPath(), e.what()
				);
			} catch (...) {
				instance->Destroy();
				return state.ReturnError("Unknown error setting property '{}' in {}", key, state.FormatCurrentPath());
			}
		}
		const auto InlineCells=contents.find(BlockCellsKey), SegmentedCells=contents.find(blockgrid::SegmentKey);
		if (InlineCells!=contents.end() || SegmentedCells!=contents.end()) {
			try {
				auto *Grid = dynamic_cast<BlockGrid *>(instance.get());
				if (!Grid) throw std::invalid_argument("Unexpected native cell record on another class");
				if (SegmentedCells!=contents.end()) {
					if (!state.GridSegments || InlineCells!=contents.end()) throw std::invalid_argument("Missing or conflicting native cell segments");
					const auto Manifest=ReadGridManifest(*SegmentedCells);
					Grid->RestoreField(blockgrid::Decode(blockgrid::JoinSegments(Manifest,*state.GridSegments)));
				} else Grid->RestoreField(blockgrid::Decode(ReadCellBytes(*InlineCells)));
			} catch (const std::exception &Error) {
				instance->Destroy();
				return state.ReturnError("Invalid BlockGrid data in {}: {}", state.FormatCurrentPath(), Error.what());
			}
		}
		if (auto Script = std::dynamic_pointer_cast<LuaSourceContainer>(instance)) {
			if (!state.SourceIds.insert(Script->GetSourceId()).second) {
				instance->Destroy();
				return state.ReturnError("Duplicate Script SourceId in {}", state.FormatCurrentPath());
			}
		}
		try {
			std::map<std::string, WireValue> decodedAttributes;
			for (const auto &[key, encoded] : attributes.items()) {
				auto value = JsonCodec::DecodeWireValue(encoded);
				if (!value) throw std::invalid_argument("Malformed attribute WireValue");
				ValidateAttributeName(key);
				(void)ValidateAttributeValue(*value);
				decodedAttributes.emplace(key, std::move(*value));
			}
			(void)ValidateAttributeCollection(decodedAttributes);
			for (const auto &[key, value] : decodedAttributes) {
				if (instance->ApplyAttributeMutation(key, value, ScriptSecurityContext::CoreTrusted()) !=
					MutationStatus::Success)
					throw std::runtime_error("Serialized attribute mutation rejected");
			}
		} catch (const std::exception &error) {
			instance->Destroy();
			return state.ReturnError("Failed to deserialize attributes in {}: {}", state.FormatCurrentPath(), error.what());
		}
		try {
			if (customProperties.size() > MaximumCustomClassInheritanceDepth)
				throw std::invalid_argument("Instance exceeds its custom property declaring-class state limit");
			std::optional<SchemaId> previousDeclaringClassId;
			for (const auto &encodedState : customProperties) {
				if (!encodedState.is_object() || !encodedState.contains("DeclaringClassSchemaId") ||
					!encodedState["DeclaringClassSchemaId"].is_string() ||
					!encodedState.contains("DefinitionVersion") || !encodedState["DefinitionVersion"].is_number_unsigned() ||
					!encodedState.contains("Properties") || !encodedState["Properties"].is_object())
					throw std::invalid_argument("Malformed custom property state");
				auto declaringId = SchemaId::Parse(encodedState["DeclaringClassSchemaId"].get<std::string>());
				if (!declaringId || (previousDeclaringClassId && !(*previousDeclaringClassId < *declaringId)))
					throw std::invalid_argument("Invalid, duplicate, or unordered custom declaring class SchemaId");
				previousDeclaringClassId = *declaringId;
				auto decodedVersion = JsonCodec::DecodeUnsigned32(encodedState["DefinitionVersion"]);
				if (!decodedVersion || *decodedVersion == 0)
					throw std::invalid_argument("Invalid custom property declaring class version");
				const auto version = *decodedVersion;
				auto *declaringClass = GetActiveRuntimeSchemaRegistry().FindClassById(*declaringId);
				if (!declaringClass || declaringClass->ConstructionKind != SchemaClassConstructionKind::CustomData ||
					declaringClass->DefinitionVersion != version ||
					!GetActiveRuntimeSchemaRegistry().IsClassDerivedFrom(definition->Id, *declaringId))
					throw std::invalid_argument("Missing or incompatible custom property declaring class version");
				const auto &encodedProperties = encodedState["Properties"];
				if (encodedProperties.empty() || encodedProperties.size() > MaximumCustomClassProperties)
					throw std::invalid_argument("Custom property state is empty or oversized");
				for (const auto &[propertyName, encodedValue] : encodedProperties.items()) {
					auto *property = GetActiveRuntimeSchemaRegistry().FindCustomClassProperty(*declaringId, propertyName);
					auto value = JsonCodec::DecodeWireValue(encodedValue);
					if (!property || !value) throw std::invalid_argument("Unknown or malformed custom property");
					(void)ValidateSchemaExtensionPropertyValue(property->Type, *value);
					if (*value == property->DefaultValue)
						throw std::invalid_argument("Persisted custom property state redundantly stores its default");
					if (instance->ApplyCustomClassPropertyMutation(
						*declaringId, version, propertyName, std::move(*value), ScriptSecurityContext::CoreTrusted()
					) != MutationStatus::Success)
						throw std::runtime_error("Serialized custom property mutation rejected");
				}
			}
		} catch (const std::exception &error) {
			instance->Destroy();
			return state.ReturnError(
				"Failed to deserialize custom property state in {}: {}", state.FormatCurrentPath(), error.what()
			);
		}
		try {
			if (extensions.size() > MaximumCustomExtensionDefinitions)
				throw std::invalid_argument("Instance exceeds its extension definition state limit");
			std::optional<SchemaId> previousExtensionId;
			for (const auto &encodedExtension : extensions) {
				if (!encodedExtension.is_object() || !encodedExtension.contains("ExtensionSchemaId") ||
					!encodedExtension["ExtensionSchemaId"].is_string() ||
					!encodedExtension.contains("DefinitionVersion") ||
					!encodedExtension["DefinitionVersion"].is_number_unsigned() ||
					!encodedExtension.contains("Properties") || !encodedExtension["Properties"].is_object())
					throw std::invalid_argument("Malformed extension state");
				const auto encodedId = encodedExtension["ExtensionSchemaId"].get<std::string>();
				auto extensionId = SchemaId::Parse(encodedId);
				if (!extensionId || extensionId->ToString() != encodedId ||
					(previousExtensionId && !(*previousExtensionId < *extensionId)))
					throw std::invalid_argument("Invalid, duplicate, or unordered extension SchemaId");
				previousExtensionId = *extensionId;
				auto decodedVersion = JsonCodec::DecodeUnsigned32(encodedExtension["DefinitionVersion"]);
				if (!decodedVersion || *decodedVersion == 0)
					throw std::invalid_argument("Invalid extension definition version");
				const auto version = *decodedVersion;
				auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(*extensionId);
				if (!extension || extension->DefinitionVersion != version)
					throw std::invalid_argument("Missing or incompatible extension definition version");
				const auto &encodedProperties = encodedExtension["Properties"];
				if (encodedProperties.empty() || encodedProperties.size() > MaximumExtensionProperties)
					throw std::invalid_argument("Extension property state is empty or oversized");
				for (const auto &[propertyName, encodedValue] : encodedProperties.items()) {
					auto *property = GetActiveRuntimeSchemaRegistry().FindExtensionProperty(*extensionId, propertyName);
					auto value = JsonCodec::DecodeWireValue(encodedValue);
					if (!property || !value) throw std::invalid_argument("Unknown or malformed extension property");
					(void)ValidateSchemaExtensionPropertyValue(property->Type, *value);
					if (*value == property->DefaultValue)
						throw std::invalid_argument("Persisted extension state redundantly stores its default");
					if (instance->ApplyExtensionPropertyMutation(
						*extensionId, version, propertyName, std::move(*value), ScriptSecurityContext::CoreTrusted()
					) != MutationStatus::Success)
						throw std::runtime_error("Serialized extension property mutation rejected");
				}
			}
		} catch (const std::exception &error) {
			instance->Destroy();
			return state.ReturnError(
				"Failed to deserialize extension state in {}: {}", state.FormatCurrentPath(), error.what()
			);
		}
		try {
			std::set<std::string> decodedTags;
			for (const auto &encoded : tags) {
				if (!encoded.is_string()) throw std::invalid_argument("Tag is not a string");
				auto tag = encoded.get<std::string>();
				ValidateTagName(tag);
				if (!decodedTags.insert(std::move(tag)).second) throw std::invalid_argument("Duplicate tag membership");
				if (decodedTags.size() > MaximumTagsPerInstance) throw std::invalid_argument("Instance exceeds its tag count limit");
			}
			state.PendingTags.emplace(instance, std::vector<std::string>(decodedTags.begin(), decodedTags.end()));
		} catch (const std::exception &error) {
			instance->Destroy();
			return state.ReturnError("Failed to deserialize tags in {}: {}", state.FormatCurrentPath(), error.what());
		}

		for (auto &child : children) {
			auto maybeChild = TryDeserializeInstance(
				child, state, requireAttributes, requireTags, requireExtensions, requireClassIdentity, requireCustomProperties, Origin
			);
			if (maybeChild.has_value()) {
				try {
					maybeChild.value()->SetParent(instance);
				} catch (const std::exception &Error) {
					maybeChild.value()->Destroy();
					instance->Destroy();
					return state.ReturnError("Failed to parent child in {}: {}", state.FormatCurrentPath(), Error.what());
				}
			} else {
				state.PushError("Failed to deserialize child in {}", state.FormatCurrentPath());
				instance->Destroy();
				return std::nullopt;
			}
		}

		state.CurrentPath.pop_back();

		return instance;
	}

	namespace {
		std::expected<std::optional<AssetContentId>, std::string> GetTerrainManifest(const json &Contents) {
			if (Contents["Version"] == DomainTerrainSceneVersion && !Contents.contains("TerrainManifest"))
				return std::optional<AssetContentId>{};
			const bool TerrainVersion = Contents["Version"] == TerrainSceneVersion || Contents["Version"] == DomainTerrainSceneVersion;
			if (!TerrainVersion) {
				if (Contents.contains("TerrainManifest"))
					return std::unexpected("Terrain manifest requires the terrain scene version");
				return std::optional<AssetContentId>{};
			}
			if (!Contents.contains("ClassName") || Contents["ClassName"] != "DataModel" ||
				!Contents.contains("TerrainManifest") || !Contents["TerrainManifest"].is_string())
				return std::unexpected("Terrain scene is missing its DataModel or terrain manifest");
			const auto &Encoded = Contents["TerrainManifest"].get_ref<const std::string &>();
			const auto Digest = AssetContentId::Parse(Encoded);
			if (!Digest || !Digest->IsValid() || Digest->ToString() != Encoded)
				return std::unexpected("Terrain scene manifest digest is invalid");
			return Digest;
		}

		std::expected<terrain::DomainTerrainBindings, std::string> DecodeDomainBindings(const json &Contents) {
			terrain::DomainTerrainBindings Result;
			const auto Entries = Contents.find("DomainTerrain");
			if (Contents["Version"] != DomainTerrainSceneVersion) {
				if (Entries != Contents.end()) return std::unexpected("Domain terrain requires scene version 7");
				return Result;
			}
			if (!Contents.contains("ClassName") || Contents["ClassName"] != "DataModel" || Entries == Contents.end() || !Entries->is_array() ||
				Entries->empty() || Entries->size() > terrain::MaximumDomainTerrainBindings)
				return std::unexpected("Invalid domain terrain binding table");
			std::uint32_t Previous = 0;
			for (const auto &Entry : *Entries) {
				if (!Entry.is_array() || Entry.size() != 2 || !Entry[0].is_number_unsigned() || !Entry[1].is_string())
					return std::unexpected("Invalid domain terrain binding");
				const auto Node = JsonCodec::DecodeUnsigned32(Entry[0]);
				const auto &Encoded = Entry[1].get_ref<const std::string &>();
				const auto Digest = AssetContentId::Parse(Encoded);
				if (!Node || *Node <= Previous || *Node > MaximumPersistenceObjects || !Digest || !Digest->IsValid() ||
					Digest->ToString() != Encoded) return std::unexpected("Invalid domain terrain identity or digest");
				Result.emplace(*Node, *Digest);
				Previous = *Node;
			}
			return Result;
		}

		std::expected<json, std::string> PrepareJson(std::string_view Encoded,
			blockgrid::SegmentRequirements *Grids = nullptr, std::optional<WorldOrigin> *Coordinates = nullptr) {
			if (Encoded.empty()) return std::unexpected("Instance document byte length is invalid");
			auto Parsed = JsonCodec::Parse(Encoded, MaximumProtocolDocumentBytes, "Instance persistence",
				Coordinates ? JsonCodec::ObjectKeys::Unique : JsonCodec::ObjectKeys::Default);
			if (!Parsed) return std::unexpected("Failed to parse JSON: " + Parsed.error().Format());
			if (!Parsed->is_object()) return std::unexpected("Expected a JSON object");
			if (Coordinates) {
				*Coordinates = CoordinateCodec::Unwrap(*Parsed);
				if (!*Coordinates) return std::unexpected("Invalid coordinate scene header");
			} else if (Parsed->contains(CoordinateCodec::Header)) {
				return std::unexpected("Coordinate scene requires an explicit coordinate reader");
			}
			if (Parsed->contains("Version") && (*Parsed)["Version"]==SegmentedGridSceneVersion) {
				if (!Parsed->contains("GridBaseVersion") || !(*Parsed)["GridBaseVersion"].is_number_integer() ||
					(*Parsed)["GridBaseVersion"]<5 || (*Parsed)["GridBaseVersion"]>DomainTerrainSceneVersion)
					return std::unexpected("Invalid segmented scene profile");
				const auto Underlying=(*Parsed)["GridBaseVersion"].get<int>();
				try {
					auto Found=CollectGridSegments(*Parsed);
					if (Found.Parts.empty()) return std::unexpected("Missing native grid manifest");
					if (Grids) *Grids=std::move(Found);
				}
				catch (const std::exception& E) { return std::unexpected(std::string(E.what())); }
				(*Parsed)["Version"]=Underlying;
			} else {
				if (Parsed->contains("GridBaseVersion")) return std::unexpected("Invalid native grid scene header");
				if (Grids) {
					try {
						*Grids=CollectGridSegments(*Parsed);
						if (!Grids->Parts.empty()) return std::unexpected("A segmented grid requires scene version 8");
					} catch (const std::exception& E) { return std::unexpected(std::string(E.what())); }
				}
			}
			if (!Parsed->contains("Version") || !(*Parsed)["Version"].is_number_integer() ||
				((*Parsed)["Version"] != 0 && (*Parsed)["Version"] != 1 && (*Parsed)["Version"] != 2 &&
					(*Parsed)["Version"] != 3 && (*Parsed)["Version"] != 4 && (*Parsed)["Version"] != 5 &&
					(*Parsed)["Version"] != TerrainSceneVersion && (*Parsed)["Version"] != DomainTerrainSceneVersion))
				return std::unexpected("Unsupported instance format version");
			if (auto Manifest = GetTerrainManifest(*Parsed); !Manifest) return std::unexpected(std::move(Manifest.error()));
			if (auto Domains = DecodeDomainBindings(*Parsed); !Domains) return std::unexpected(std::move(Domains.error()));
			return std::move(*Parsed);
		}

		DeserializationState MaterializeJsonRoots(std::span<const json> Documents, int Version,
			bool ApplyPendingTags, bool PreserveSourceIds, std::vector<std::shared_ptr<Instance>> &Roots,
			const terrain::DomainTerrainBindings &Domains = {}, const DomainTerrainAdmission &AdmitDomains = {},
			const blockgrid::SegmentMap* GridSegments=nullptr, const WorldOrigin *Origin = nullptr) {
			DeserializationState state;
			state.PreserveSourceIds = PreserveSourceIds;
			state.GridSegments=GridSegments;
			state.FormatVersion = static_cast<std::uint32_t>(Version);
			auto Rollback = [&] {
				// Failed child attachment can leave constructed nodes outside any root.
				for (const auto &[_, Node] : state.DocumentNodes)
					if (Node && !Node->GetDestroyed()) Node->Destroy();
				for (const auto &[Node, _] : state.PendingTags)
					if (Node && !Node->GetDestroyed()) Node->Destroy();
				state.PendingTags.clear();
				state.PendingReferences.clear();
				state.DocumentNodes.clear();
				Roots.clear();
			};
			try {
				Roots.reserve(Documents.size());
				for (const auto &Contents : Documents) {
					auto Root = TryDeserializeInstance(
						Contents, state, Version >= 1, Version >= 2, Version >= 3, Version >= 4, Version >= 4, Origin);
					if (!Root) {
						Rollback();
						return state;
					}
					Roots.push_back(std::move(*Root));
				}
			} catch (const std::exception &Error) {
				state.PushError("Failed to validate instance document: {}", Error.what());
				Rollback();
				return state;
			}
			try {
				for (const auto &Pending : state.PendingReferences) {
					WireValue Value = std::monostate{};
					if (Pending.TargetId) {
						auto Found = state.DocumentNodes.find(*Pending.TargetId);
						if (Found == state.DocumentNodes.end())
							throw std::invalid_argument("Persisted reference target is absent from this document");
						Value = WireObjectReference{WireObjectId::FromObjectId(Found->second->GetObjectId())};
					}
					if (Pending.Owner->ValidatePropertyWireMutation(
						Pending.Property, Value, Enums::Permission::Engine,
						ScriptSecurityContext::CoreTrusted()) != MutationStatus::Success)
						throw std::invalid_argument("Persisted reference target has an invalid type or scope");
				}
				for (const auto &Pending : state.PendingReferences) {
					WireValue Value = std::monostate{};
					if (Pending.TargetId)
						Value = WireObjectReference{WireObjectId::FromObjectId(
							state.DocumentNodes.at(*Pending.TargetId)->GetObjectId())};
					if (Pending.Owner->ApplyPropertyWireMutation(
						Pending.Property, Value, Enums::Permission::Engine,
						ScriptSecurityContext::CoreTrusted()) != MutationStatus::Success)
						throw std::invalid_argument("Persisted reference mutation was rejected");
				}
				for (const auto &[instance, tags] : state.PendingTags) {
					if (!ApplyPendingTags) {
						instance->SetDetachedTagsForAdoption(tags);
						continue;
					}
					auto dataModel = instance->GetDataModel();
					if (!dataModel && !tags.empty()) throw std::runtime_error("Tagged Instance is not owned by a DataModel");
					if (dataModel) for (const auto &tag : tags)
						(void)dataModel->Tags.Add(dataModel->GetObjectId(), instance->GetObjectId(), tag, ScriptSecurityContext::CoreTrusted());
				}
				for (const auto &[Id, Digest] : Domains) {
					const auto It = state.DocumentNodes.find(Id);
					auto *Region = It != state.DocumentNodes.end() ? dynamic_cast<SpatialRegion *>(It->second.get()) : nullptr;
					if (!AdmitDomains || !Region) throw std::invalid_argument("Domain terrain has no authenticated spatial owner");
					AdmitDomains(*Region, Id, Digest);
				}
				state.Ok = true;
			} catch (const std::exception &error) {
				state.PushError("Failed to resolve references or rebuild tag index: {}", error.what());
			}
			if (!state.Ok) Rollback();
			else {
				state.PendingReferences.clear();
				state.DocumentNodes.clear();
			}

			return state;
		}

		DeserializationState MaterializeJson(const json &Contents, bool ApplyPendingTags, bool PreserveSourceIds = true,
			const DomainTerrainAdmission &AdmitDomains = {}, const blockgrid::SegmentMap *GridSegments = nullptr,
			const WorldOrigin *Origin = nullptr) {
			std::vector<std::shared_ptr<Instance>> Roots;
			auto State = MaterializeJsonRoots(std::span(&Contents, 1), Contents["Version"].get<int>(),
				ApplyPendingTags, PreserveSourceIds, Roots, DecodeDomainBindings(Contents).value(), AdmitDomains, GridSegments, Origin);
			if (State.Ok) State.Instance = std::move(Roots.front());
			return State;
		}

		DeserializationState DeserializeImpl(InstanceFormat format, std::istream &input, bool ApplyPendingTags,
			bool PreserveSourceIds = true, const TerrainSceneAdmission &AdmitTerrain = {}, const DomainTerrainAdmission &AdmitDomains = {},
			const blockgrid::SegmentMap* GridSegments=nullptr, bool Coordinates = false) {
			DeserializationState state;
			if (!input.good()) {
				state.PushError("Bad stream from instance contents");
				return state;
			}
			if (format != InstanceFormat::Json) {
				state.PushError("Binary instance format is not yet implemented");
				return state;
			}
			auto Encoded = ReadBoundedDocument(input);
			if (!Encoded) {
				state.PushError("Instance document byte length is invalid");
				return state;
			}
			blockgrid::SegmentRequirements RequiredGrids;
			std::optional<WorldOrigin> Origin;
			auto Prepared = PrepareJson(*Encoded, &RequiredGrids, Coordinates ? &Origin : nullptr);
			if (!Prepared) {
				state.Errors.push_back(std::move(Prepared.error()));
				return state;
			}
			const auto Manifest = GetTerrainManifest(*Prepared).value();
			if ((*Prepared)["Version"] == DomainTerrainSceneVersion && (!AdmitDomains || !ApplyPendingTags)) {
				state.PushError("Domain terrain requires authenticated place admission");
				return state;
			}
			if (Manifest && (!AdmitTerrain || !ApplyPendingTags)) {
				state.PushError("Terrain scene requires authenticated terrain artifact admission");
				return state;
			}
			try {
				if (Prepared->contains("GridBaseVersion") || (GridSegments && !GridSegments->empty())) {
					if (!GridSegments || !Prepared->contains("GridBaseVersion")) throw std::invalid_argument("Missing or unreferenced native cell closure");
					blockgrid::VerifySegments(RequiredGrids,*GridSegments);
				}
			} catch (const std::exception& E) { state.PushError("Invalid native grid closure: {}",E.what());return state; }
			auto Result = MaterializeJson(*Prepared, ApplyPendingTags, PreserveSourceIds, AdmitDomains, GridSegments,
				Origin ? &*Origin : nullptr);
			if (Origin) {
				Result.FormatVersion = CoordinateSceneVersion;
				// This reader always applies tags during materialization. Do not
				// keep node references after admission or a late terrain failure.
				Result.PendingTags.clear();
			}
			Result.GridSegments=nullptr;
			if (Result.Ok && Manifest) {
				try {
					auto *World = dynamic_cast<DataModel *>(Result.Instance.get());
					if (!World) throw std::invalid_argument("Terrain scene root must be a DataModel");
					AdmitTerrain(*World, *Manifest);
				} catch (const std::exception &Error) {
					Result.Instance->Destroy();
					Result.Instance.reset();
					Result.Ok = false;
					Result.PushError("Terrain scene admission failed: {}", Error.what());
				}
			}
			return Result;
		}

		json ProjectGasNativeProperty(const Gas::Value &Value, const InstanceProperty &Property) {
			if (const auto *Reference = std::get_if<Gas::LocalReference>(&Value)) {
				if (Property.SemanticType != InstanceProperty::DataType::ObjectReference ||
					(!Property.Nullable && Reference->Target == 0))
					throw std::invalid_argument("GAS reference has an incompatible reflected property type");
				return json::object({{"InstanceReference", Reference->Target == 0
					? json(nullptr) : json(Reference->Target)}});
			}
			const auto *Wire = std::get_if<WireValue>(&Value);
			if (!Wire || std::holds_alternative<std::monostate>(*Wire) ||
				std::holds_alternative<WireSchemaEnumValue>(*Wire) ||
				Property.SemanticType == InstanceProperty::DataType::ObjectReference)
				throw std::invalid_argument("GAS native property value has no persistence adapter");
			if (const auto *Enum = std::get_if<WireEnumItem>(Wire))
				return json::object({{"EnumItem", {Enum->EnumType, Enum->Item}}});
			auto Encoded = JsonCodec::EncodeWireValue(*Wire);
			const auto Type = Encoded["Type"].get<std::string>();
			return json::object({{Type, std::move(Encoded["Value"])}});
		}

		json ProjectGasWireProperties(const Gas::Properties &Properties) {
			auto Result = json::object();
			for (const auto &[Name, Value] : Properties) {
				const auto *Wire = std::get_if<WireValue>(&Value);
				if (!Wire) throw std::invalid_argument("GAS grouped property or attribute has an unsupported value");
				Result[Name] = JsonCodec::EncodeWireValue(*Wire);
			}
			return Result;
		}

		json ProjectGasGroups(const std::vector<Gas::PropertyGroup> &Groups, std::string_view IdentityField) {
			std::map<SchemaId, const Gas::PropertyGroup *> Ordered;
			for (const auto &Group : Groups) Ordered.emplace(Group.Owner, &Group);
			auto Result = json::array();
			for (const auto &[Id, Group] : Ordered) {
				Result.push_back({
					{std::string(IdentityField), Id.ToString()},
					{"DefinitionVersion", Group->DefinitionVersion},
					{"Properties", ProjectGasWireProperties(Group->Values)},
				});
			}
			return Result;
		}

		json ProjectGasNode(const Gas::Node &Node, std::uint32_t Id,
			std::unordered_set<std::string> &SourceIds) {
			const auto *Definition = InstanceClassRegistry::GetDefinitionBySchemaId(Node.Class);
			if (!Definition || Definition->DefinitionVersion != Node.DefinitionVersion ||
				!InstanceClassRegistry::IsConstructible(*Definition))
				throw std::invalid_argument("GAS Instance class or definition version is unavailable");
			auto Properties = json::object();
			std::optional<json> Cells;
			for (const auto &[Name, Value] : Node.SavedProperties) {
				if (Name == BlockCellsKey || Name==blockgrid::SegmentKey) {
					const auto *Bytes = std::get_if<Gas::Binary>(&Value);
					if (Node.Class != SchemaId::FromNativeName("Engine", "BlockGrid") || !Bytes)
						throw std::invalid_argument("GAS native cell record has invalid owner or type");
					Cells = ProjectCellBytes(*Bytes);
					continue;
				}
				const auto Property = Definition->AllProperties.find(Name);
				if (Property == Definition->AllProperties.end() || !IsNativeSavedProperty(Name, *Property->second))
					throw std::invalid_argument("GAS property is unknown or no longer saved: " + Name);
				Properties[Name] = ProjectGasNativeProperty(Value, *Property->second);
			}
			constexpr auto ScriptBase = SchemaId::FromNativeName("Engine", "LuaSourceContainer");
			if (GetActiveRuntimeSchemaRegistry().IsClassDerivedFrom(Node.Class, ScriptBase)) {
				const auto SourceId = Node.SavedProperties.find("SourceId");
				const auto *Wire = SourceId == Node.SavedProperties.end()
					? nullptr : std::get_if<WireValue>(&SourceId->second);
				const auto *Text = Wire ? std::get_if<std::string>(Wire) : nullptr;
				if (!Text || !ProjectId::Parse(*Text) || !SourceIds.insert(*Text).second)
					throw std::invalid_argument("GAS Script SourceId is missing, invalid or duplicated");
			}
			auto EncodedNode = json{
				{"Name", Node.Name},
				{"ClassName", Definition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? Definition->CanonicalName : Definition->ClassName},
				{"ClassSchemaId", Node.Class.ToString()},
				{"ClassDefinitionVersion", Node.DefinitionVersion},
				{"NodeId", Id},
				{"Properties", std::move(Properties)},
				{"Attributes", ProjectGasWireProperties(Node.Attributes)},
				{"Extensions", ProjectGasGroups(Node.Extensions, "ExtensionSchemaId")},
				{"CustomProperties", ProjectGasGroups(Node.CustomProperties, "DeclaringClassSchemaId")},
				{"Tags", Node.Tags},
				{"Children", json::array()},
			};
			if (Cells) EncodedNode[Node.SavedProperties.contains(blockgrid::SegmentKey)?blockgrid::SegmentKey:BlockCellsKey] = std::move(*Cells);
			return EncodedNode;
		}

		std::vector<json> ProjectGasForest(const Gas::Document &Document) {
			// GAS and the JSON project format share this private hydration path.
			// The projection contains no file I/O, JSON text, or executable state.
			std::vector<json> Roots;
			std::vector<std::pair<std::uint32_t, json>> Ancestors;
			std::unordered_set<std::string> SourceIds;
			auto CompleteNode = [&] {
				auto Node = std::move(Ancestors.back().second);
				Ancestors.pop_back();
				if (Ancestors.empty()) Roots.push_back(std::move(Node));
				else Ancestors.back().second["Children"].push_back(std::move(Node));
			};
			std::uint32_t Id = 0;
			for (const auto &Node : Document.Nodes) {
				while (!Ancestors.empty() && Ancestors.back().first != Node.Parent) CompleteNode();
				++Id;
				Ancestors.emplace_back(Id, ProjectGasNode(Node, Id, SourceIds));
			}
			while (!Ancestors.empty()) CompleteNode();
			return Roots;
		}
	}

	GasMaterializationResult MaterializeGasDocument(const Gas::Document &Document, bool PreserveSourceIds,
		const TerrainSceneAdmission &AdmitTerrain, const DomainTerrainAdmission &AdmitDomains) {
		GasMaterializationResult Result;
		try {
			AssertAuthoritativeMutation("MaterializeGasDocument");
			RequireFrozenRuntimeSchema("MaterializeGasDocument");
			// Native callers can assemble DTOs without decoding a file first.
			if (auto Validated = Gas::Encode(Document); !Validated) return {{}, {Validated.error().Format()}};
			const auto Manifest = Document.Place ? Document.Place->TerrainManifest : std::nullopt;
			if (Document.Place && !Document.Place->Domains.empty() && !AdmitDomains)
				return {{}, {"GAS domain terrain requires authenticated place admission"}};
			if (Manifest && !AdmitTerrain)
				return {{}, {"GAS terrain place requires authenticated terrain artifact admission"}};
			const auto Projected = ProjectGasForest(Document);
			auto State = MaterializeJsonRoots(Projected, 5, Document.Kind == Gas::DocumentKind::Place,
				PreserveSourceIds, Result.Roots, Document.Place ? Document.Place->Domains : terrain::DomainTerrainBindings{}, AdmitDomains,
				&Document.GridSegments);
			if (State.Ok && Manifest) {
				auto *World = Result.Roots.size() == 1 ? dynamic_cast<DataModel *>(Result.Roots.front().get()) : nullptr;
				if (!World) throw std::invalid_argument("GAS terrain place requires one DataModel root");
				AdmitTerrain(*World, *Manifest);
			}
			for (const auto &Root : Result.Roots) Root->MarkPersistenceSubtreeArchivable();
			Result.Errors = std::move(State.Errors);
			return Result;
		} catch (const std::exception &Error) {
			for (const auto &Root : Result.Roots) if (Root) Root->Destroy();
			return {{}, {std::string("GAS materialization failed: ") + Error.what()}};
		}
	}

	Internal::PreparedInstanceDocumentResult Internal::PrepareDetachedJson(
		std::span<const std::uint8_t> Bytes, std::size_t ExpectedObjects,
		std::shared_ptr<const RuntimeSchemaRegistry> SchemaSnapshot) {
		auto Prepared = PrepareJson(std::string_view(reinterpret_cast<const char *>(Bytes.data()), Bytes.size()));
		if (!Prepared) return std::unexpected(std::move(Prepared.error()));
		if ((*Prepared)["Version"] == TerrainSceneVersion || (*Prepared)["Version"] == DomainTerrainSceneVersion)
			return std::unexpected("Detached Instance content cannot own terrain");
		if ((*Prepared)["Version"] == 5) {
			struct NodeInfo {
				const InstanceClassDefinition *Class = nullptr;
				std::uint32_t Scope = 0;
			};
			struct ReferenceInfo {
				std::uint32_t Owner = 0;
				std::uint32_t Target = 0;
				const InstanceProperty *Property = nullptr;
			};
			struct PendingNode {
				const json *Value = nullptr;
				std::size_t Depth = 0;
				std::uint32_t Scope = 0;
			};
			const auto DataModelId = SchemaId::FromNativeName("Engine", "DataModel");
			std::unordered_map<std::uint32_t, NodeInfo> NodeIds;
			std::vector<ReferenceInfo> References;
			std::vector<PendingNode> Pending{{&*Prepared, 1, 0}};
			while (!Pending.empty()) {
				const auto [Node, Depth, ParentScope] = Pending.back();
				Pending.pop_back();
				if (!Node->is_object() || Depth > MaximumProtocolJsonDepth ||
					NodeIds.size() == MaximumPersistenceObjects || !Node->contains("NodeId") ||
					!(*Node)["NodeId"].is_number_unsigned())
					return std::unexpected("Version 5 content has a malformed or oversized Instance hierarchy");
				const auto Id = JsonCodec::DecodeUnsigned32((*Node)["NodeId"]);
				if (!Id || *Id == 0 || *Id > MaximumPersistenceObjects || NodeIds.contains(*Id))
					return std::unexpected("Version 5 content has a duplicate or out-of-range NodeId");
				if (!Node->contains("ClassName") || !(*Node)["ClassName"].is_string() ||
					!Node->contains("ClassSchemaId") || !(*Node)["ClassSchemaId"].is_string() ||
					!Node->contains("ClassDefinitionVersion") ||
					!(*Node)["ClassDefinitionVersion"].is_number_unsigned())
					return std::unexpected("Version 5 content has incomplete reflected class identity");
				const auto ClassId = SchemaId::Parse((*Node)["ClassSchemaId"].get_ref<const std::string &>());
				const auto ClassVersion = JsonCodec::DecodeUnsigned32((*Node)["ClassDefinitionVersion"]);
				const auto *Class = SchemaSnapshot && ClassId ? SchemaSnapshot->FindClassById(*ClassId) : nullptr;
				const auto ExpectedName = Class && Class->ConstructionKind == SchemaClassConstructionKind::CustomData
					? Class->CanonicalName : Class ? Class->ClassName : std::string{};
				if (!ClassId || !ClassVersion || *ClassVersion == 0 ||
					(SchemaSnapshot && (!Class || Class->DefinitionVersion != *ClassVersion ||
						(*Node)["ClassName"] != ExpectedName || !SchemaSnapshot->IsClassConstructible(*Class))))
					return std::unexpected("Version 5 content has incompatible reflected class identity");
				const bool IsDataModel = Class && SchemaSnapshot->IsClassDerivedFrom(Class->Id, DataModelId);
				if (IsDataModel && Depth != 1)
					return std::unexpected("Version 5 content cannot parent a DataModel inside another Instance");
				const auto Scope = IsDataModel ? *Id : ParentScope;
				NodeIds.emplace(*Id, NodeInfo{Class, Scope});
				if (!Node->contains("Properties") || !(*Node)["Properties"].is_object() ||
					!Node->contains("Children") || !(*Node)["Children"].is_array())
					return std::unexpected("Version 5 content has malformed Properties or Children");
				const auto &Properties = (*Node)["Properties"];
				if (Properties.size() > MaximumSnapshotPropertiesPerObject)
					return std::unexpected("Version 5 content exceeds its property-count bound");
				if (Class) for (const auto &[Name, Property] : Class->AllProperties)
					if (Name != "Parent" && Property->PersistencePolicy == InstanceProperty::Persistence::Saved &&
						Property->SemanticType == InstanceProperty::DataType::ObjectReference &&
						Property->ReadObjectReference && Property->WriteObjectReference &&
						(Properties.contains(Name) || !IsOptionalSpatialMembership(Name, *Property)) &&
						(!Properties.contains(Name) || !Properties[Name].is_object() ||
							Properties[Name].size() != 1 || !Properties[Name].contains("InstanceReference")))
						return std::unexpected("Version 5 content omits or mistypes a saved InstanceReference property");
				for (const auto &[PropertyName, EncodedProperty] : Properties.items()) {
					if (!EncodedProperty.is_object() || !EncodedProperty.contains("InstanceReference")) continue;
					if (EncodedProperty.size() != 1)
						return std::unexpected("Version 5 content has a malformed InstanceReference property");
					const InstanceProperty *ReflectedProperty = nullptr;
					if (Class) {
						const auto FoundProperty = Class->AllProperties.find(PropertyName);
						if (FoundProperty != Class->AllProperties.end()) ReflectedProperty = FoundProperty->second;
					}
					if (SchemaSnapshot && (!ReflectedProperty ||
						ReflectedProperty->PersistencePolicy != InstanceProperty::Persistence::Saved ||
						ReflectedProperty->SemanticType != InstanceProperty::DataType::ObjectReference ||
						!ReflectedProperty->ObjectReferenceClassSchemaId || !ReflectedProperty->WriteObjectReference))
						return std::unexpected("Version 5 content encodes a non-reference property as InstanceReference");
					const auto &Reference = EncodedProperty["InstanceReference"];
					if (Reference.is_null()) {
						if (ReflectedProperty && !ReflectedProperty->Nullable)
							return std::unexpected("Version 5 content has a null non-nullable reference");
						continue;
					}
					if (!Reference.is_number_unsigned() || References.size() == MaximumPersistenceObjects * 16)
						return std::unexpected("Version 5 content has a malformed or excessive InstanceReference");
					const auto Target = JsonCodec::DecodeUnsigned32(Reference);
					if (!Target || *Target == 0 || *Target > MaximumPersistenceObjects)
						return std::unexpected("Version 5 content has an out-of-range InstanceReference");
					References.push_back({*Id, *Target, ReflectedProperty});
				}
				const auto &Children = (*Node)["Children"];
				if (Children.size() > MaximumPersistenceObjects - NodeIds.size() -
					std::min(Pending.size(), MaximumPersistenceObjects - NodeIds.size()))
					return std::unexpected("Version 5 content exceeds its object-count bound");
				for (const auto &Child : Children) Pending.push_back({&Child, Depth + 1, Scope});
			}
			for (const auto &Reference : References) {
				const auto Target = NodeIds.find(Reference.Target);
				if (Target == NodeIds.end())
					return std::unexpected("Version 5 InstanceReference target is absent from its document");
				if (SchemaSnapshot && (NodeIds.at(Reference.Owner).Scope != Target->second.Scope ||
					!SchemaSnapshot->IsClassDerivedFrom(Target->second.Class->Id,
						*Reference.Property->ObjectReferenceClassSchemaId)))
					return std::unexpected("Version 5 InstanceReference target has an invalid scope or class");
			}
			if (ExpectedObjects != 0 && NodeIds.size() != ExpectedObjects)
				return std::unexpected("Content document differs from its declared object count");
			return std::make_shared<const PreparedInstanceDocument>(std::move(*Prepared), std::move(SchemaSnapshot));
		}
		if (ExpectedObjects != 0) {
			std::size_t Count = 0;
			auto CountObjects = [&](auto &&Self, const json &Object) -> bool {
				if (!Object.is_object() || ++Count > ExpectedObjects) return false;
				const auto Children = Object.find("Children");
				if (Children == Object.end()) return true;
				if (!Children->is_array()) return false;
				for (const auto &Child : *Children) if (!Self(Self, Child)) return false;
				return true;
			};
			if (!CountObjects(CountObjects, *Prepared) || Count != ExpectedObjects)
				return std::unexpected("Content document differs from its declared object count");
		}
		return std::make_shared<const PreparedInstanceDocument>(std::move(*Prepared), std::move(SchemaSnapshot));
	}

	std::size_t Internal::GetPreparedDocumentRetainedBytes(const PreparedInstanceDocumentPtr &Prepared) {
		return Prepared ? Prepared->RetainedBytes : 0;
	}

	DeserializationState Internal::MaterializeDetachedJson(const PreparedInstanceDocumentPtr &Prepared) {
		if (!Prepared) {
			DeserializationState State;
			State.PushError("Prepared Instance document is absent");
			return State;
		}
		if (Prepared->SchemaSnapshot) {
			DeserializationState State;
			try {
				if (GetRuntimeSchemaLifecycle().GetActiveRegistry() != Prepared->SchemaSnapshot) {
					State.PushError("Prepared Instance document belongs to an inactive schema generation");
					return State;
				}
			} catch (const std::exception &Error) {
				State.PushError("Prepared Instance document has no active schema generation: {}", Error.what());
				return State;
			}
		}
		return MaterializeJson(Prepared->Contents, false);
	}

	std::expected<std::optional<AssetContentId>, std::string> InspectTerrainManifest(std::string_view Json,
		terrain::DomainTerrainBindings *Domains,blockgrid::SegmentRequirements* Grids) {
		auto Parsed = PrepareJson(Json,Grids);
		if (!Parsed) return std::unexpected(std::move(Parsed.error()));
		if (Domains) *Domains = DecodeDomainBindings(*Parsed).value();
		return GetTerrainManifest(*Parsed);
	}

	DeserializationState Deserialize(InstanceFormat format, std::istream &input,
		const TerrainSceneAdmission &AdmitTerrain, const DomainTerrainAdmission &AdmitDomains,const blockgrid::SegmentMap* GridSegments) {
		return DeserializeImpl(format, input, true, true, AdmitTerrain, AdmitDomains,GridSegments);
	}
	std::expected<CoordinateSceneRequirements, std::string> InspectCoordinateScene(std::string_view Text) {
		CoordinateSceneRequirements Required;
		std::optional<WorldOrigin> Origin;
		auto Parsed = PrepareJson(Text, &Required.Grids, &Origin);
		if (!Parsed) return std::unexpected(std::move(Parsed.error()));
		// PrepareJson checks the precise header and both terrain tables.
		Required.Origin = Origin.value();
		Required.Terrain = GetTerrainManifest(*Parsed).value();
		Required.Domains = DecodeDomainBindings(*Parsed).value();
		return Required;
	}

	DeserializationState DeserializeCoordinateScene(std::istream &Input, const TerrainSceneAdmission &AdmitTerrain,
		const DomainTerrainAdmission &AdmitDomains, const blockgrid::SegmentMap *GridSegments) {
		AssertAuthoritativeMutation("DeserializeCoordinateScene");
		return DeserializeImpl(InstanceFormat::Json, Input, true, true, AdmitTerrain, AdmitDomains, GridSegments, true);
	}

	blockgrid::SegmentRequirements InspectGridSegments(std::string_view Text) {
		blockgrid::SegmentRequirements Result;
		const auto Parsed=PrepareJson(Text,&Result);
		if (!Parsed) throw std::invalid_argument(Parsed.error());
		return Result;
	}

	DeserializationState DeserializeDetached(InstanceFormat format, std::istream &input) {
		return DeserializeImpl(format, input, false);
	}
	DeserializationState DeserializeClone(InstanceFormat Format, std::istream &Input,const blockgrid::SegmentMap* GridSegments) {
		return DeserializeImpl(Format, Input, false, false,{},{},GridSegments);
	}
}
