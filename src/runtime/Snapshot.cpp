#include "gargantuan/runtime/Snapshot.hpp"
#include "AttributeCandidate.hpp"

#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/datatypes/Color3.hpp"
#include "gargantuan/datatypes/Enum.hpp"
#include "gargantuan/datatypes/UDim2.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/services/AudioMixService.hpp"
#include "serialization/JsonCodec.hpp"
#include "runtime/SnapshotValidation.hpp"
#include "RuntimeWorkDiagnostics.hpp"

#include <algorithm>
#include <any>
#include <chrono>
#include <stdexcept>
#include <set>
#include <unordered_set>

namespace gargantuan {
	namespace {
		using Json = JsonCodec::Json;

		Json EncodeId(WireObjectId id) {
			return JsonCodec::EncodeObjectId(id);
		}

		std::optional<WireObjectId> DecodeId(const Json &value) {
			return JsonCodec::DecodeObjectId(value);
		}

		std::optional<WireValue> EncodeNativeValue(const std::any &value) {
			return EncodeNativeWireValue(value);
		}

		std::optional<std::any> DecodeNativeValue(const WireValue &value) {
			return DecodeNativeWireValue(value);
		}

		Json EncodeValue(const WireValue &value) {
			return JsonCodec::EncodeWireValue(value);
		}

		std::optional<WireValue> DecodeValue(const Json &encoded) {
			return JsonCodec::DecodeWireValue(encoded);
		}

		bool HasOnlyFields(const Json &Value, std::initializer_list<std::string_view> Allowed) {
			if (!Value.is_object()) return false;
			for (const auto &[Name, Child] : Value.items()) {
				(void)Child;
				if (std::find(Allowed.begin(), Allowed.end(), Name) == Allowed.end()) return false;
			}
			return true;
		}

		void CollectObjects(
			const std::shared_ptr<Instance> &instance,
			std::vector<std::shared_ptr<Instance>> &objects,
			std::unordered_set<Instance *> &visited,
			SnapshotAudience Audience
		) {
			if (dynamic_cast<AudioMixService *>(instance.get())) return;
			if (Audience == SnapshotAudience::Structural && dynamic_cast<Terrain *>(instance.get())) return;
			if (!instance || !visited.insert(instance.get()).second) throw std::runtime_error("Snapshot hierarchy is invalid");
			instance->AssertIsAlive();
			objects.push_back(instance);
			for (const auto &child : instance->Children) CollectObjects(child, objects, visited, Audience);
		}

		struct ReplicaLoadPlan {
			std::vector<const InstanceClassDefinition *> Definitions;
			std::vector<std::pair<WireObjectId, std::uint32_t>> ChildCounts;
		};

		using runtime_detail::ReplicaValueEdits;

		struct SnapshotMaps {
			const decltype(SnapshotObject::Properties) &Properties;
			const decltype(SnapshotObject::Attributes) &Attributes;
		};

		SnapshotMaps ValuesAt(const SnapshotObject &Object, const ReplicaValueEdits &Edits, std::size_t Index) {
			const auto *Edit = Edits.Find(Index);
			return {
				Edit && Edit->Properties ? *Edit->Properties : Object.Properties,
				Edit && Edit->Attributes ? *Edit->Attributes : Object.Attributes
			};
		}

		void ValidateSnapshotAttributes(const decltype(SnapshotObject::Attributes) &Attributes) {
			for (const auto &[Name, Value] : Attributes) {
				(void)Name;
				ValidateProtocolWireValue(Value);
			}
			(void)ValidateAttributeCollection(Attributes);
		}

		void ValidateSnapshotForLoad(
			const Snapshot &SnapshotValue, ReplicaLoadPlan *Plan = nullptr, const ReplicaValueEdits &Edits = {}
		) {
			if (!Edits.Slots.empty() && Edits.Slots.size() != SnapshotValue.Objects.size())
				throw std::invalid_argument("Replica value edits do not match the snapshot layout");
			if (SnapshotValue.Version != SnapshotFormatVersion || !SnapshotValue.Cursor.Scope.IsValid() ||
				SnapshotValue.Cursor.NextSequence == 0 || SnapshotValue.Objects.empty() ||
				SnapshotValue.Objects.size() > MaximumSnapshotObjects)
				throw std::invalid_argument("Snapshot envelope is invalid or oversized");

			enum class VisitState : std::uint8_t { Unvisited, Visiting, Finished };
			struct ValidationNode {
				const SnapshotObject *Object;
				VisitState State = VisitState::Unvisited;
				std::uint32_t Children = 0;
			};
			std::unordered_map<WireObjectId, ValidationNode> Objects;
			Objects.reserve(SnapshotValue.Objects.size());
			if (Plan) Plan->Definitions.reserve(SnapshotValue.Objects.size());
			std::size_t RootCount = 0;
			for (const auto &Object : SnapshotValue.Objects) {
				if (!Object.Id.IsValid() || !Objects.emplace(Object.Id, ValidationNode{&Object}).second)
					throw std::invalid_argument("Snapshot contains an invalid or duplicate ObjectId");
				if (!Object.Parent) ++RootCount;
			}
			if (RootCount != 1)
				throw std::invalid_argument("Snapshot must contain exactly one root");

			const auto &Schema = GetActiveRuntimeSchemaRegistry();
			for (std::size_t Index = 0; Index < SnapshotValue.Objects.size(); ++Index) {
				const auto &Object = SnapshotValue.Objects[Index];
				const auto [Properties, Attributes] = ValuesAt(Object, Edits, Index);
				ValidateProtocolString(Object.ClassName, MaximumProtocolIdentifierBytes, "Snapshot class name");
				ValidateProtocolString(Object.Name, MaximumProtocolStringBytes, "Snapshot object name");
				auto *Definition = InstanceClassRegistry::GetDefinitionBySchemaId(Object.ClassSchemaId);
				const auto ExpectedName = Definition && Definition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? Definition->CanonicalName : Definition ? Definition->ClassName : std::string{};
				if (!Definition || Definition->DefinitionVersion != Object.ClassDefinitionVersion ||
					!InstanceClassRegistry::IsConstructible(*Definition) || Object.ClassName != ExpectedName)
					throw std::invalid_argument("Snapshot class identity/version is incompatible");
				if (Plan) Plan->Definitions.push_back(Definition);
				if (Object.Parent) {
					const auto Parent = Objects.find(*Object.Parent);
					if (Parent == Objects.end())
						throw std::invalid_argument("Snapshot parent is outside the receiving scope");
					if (Plan) ++Parent->second.Children;
				}
				if (Properties.size() > MaximumSnapshotPropertiesPerObject)
					throw std::invalid_argument("Snapshot property count exceeds its limit");

				for (const auto &[Name, Value] : Properties) {
					ValidateProtocolString(Name, MaximumProtocolIdentifierBytes, "Snapshot property name");
					ValidateProtocolWireValue(Value);
					auto PropertyPosition = Definition->AllProperties.find(Name);
					auto *Property = PropertyPosition == Definition->AllProperties.end() ? nullptr : PropertyPosition->second;
					if (!Property || Property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated ||
						!Property->Write)
						throw std::invalid_argument("Snapshot contains an unknown or non-replicated property");
					if (std::holds_alternative<std::monostate>(Value) ||
						std::holds_alternative<WireObjectReference>(Value)) {
						if (!Property->WriteObjectReference)
							throw std::invalid_argument("Snapshot uses a reference for a value property");
						if (const auto *Reference = std::get_if<WireObjectReference>(&Value);
							Reference && !Objects.contains(Reference->Object))
							throw std::invalid_argument("Snapshot reference is outside the receiving scope");
					} else if (const auto *EnumValue = std::get_if<WireEnumItem>(&Value)) {
						if (!Property->WriteEnumValue || Property->ReflectedTypedef != "Enum." + EnumValue->EnumType)
							throw std::invalid_argument("Snapshot enum does not match its reflected property");
						auto EnumType = Enums::GetEnums().find(EnumValue->EnumType);
						if (EnumType == Enums::GetEnums().end() || !EnumType->second->FromName(EnumValue->Item))
							throw std::invalid_argument("Snapshot enum identity is unknown");
					} else {
						auto Native = DecodeNativeValue(Value);
						if (!Native || !Property->IsValueValid(*Native))
							throw std::invalid_argument("Snapshot property value is invalid");
					}
				}

				ValidateSnapshotAttributes(Attributes);
				if (Object.Extensions.size() > MaximumCustomExtensionDefinitions)
					throw std::invalid_argument("Snapshot extension state exceeds its definition limit");
				std::size_t ExtensionCount = 0;
				std::size_t ExtensionBytes = 0;
				std::optional<SchemaId> PreviousExtension;
				for (const auto &State : Object.Extensions) {
					auto *Extension = Schema.FindExtensionById(State.ExtensionSchemaId);
					if (!Extension || Extension->DefinitionVersion != State.DefinitionVersion ||
						(PreviousExtension && !(*PreviousExtension < State.ExtensionSchemaId)) ||
						!Schema.IsExtensionApplicableToClass(State.ExtensionSchemaId, Definition->Id) ||
						State.Properties.empty() || State.Properties.size() > MaximumExtensionProperties)
						throw std::invalid_argument("Snapshot extension state is incompatible");
					PreviousExtension = State.ExtensionSchemaId;
					for (const auto &[Name, Value] : State.Properties) {
						ValidateProtocolWireValue(Value);
						auto *Property = Schema.FindExtensionProperty(State.ExtensionSchemaId, Name);
						if (!Property || Value == Property->DefaultValue)
							throw std::invalid_argument("Snapshot extension property state is non-canonical");
						++ExtensionCount;
						ExtensionBytes += sizeof(SchemaId) + sizeof(State.DefinitionVersion) + Name.size() +
							ValidateSchemaExtensionPropertyValue(Property->Type, Value);
						if (ExtensionCount > MaximumExtensionOverridesPerInstance ||
							ExtensionBytes > MaximumExtensionOverrideBytesPerInstance)
							throw std::invalid_argument("Snapshot extension state exceeds its sparse-state limit");
					}
				}

				if (Object.CustomProperties.size() > MaximumCustomClassInheritanceDepth)
					throw std::invalid_argument("Snapshot custom property state exceeds its owner limit");
				std::size_t CustomCount = 0;
				std::size_t CustomBytes = 0;
				std::optional<SchemaId> PreviousOwner;
				for (const auto &State : Object.CustomProperties) {
					auto *Owner = Schema.FindClassById(State.DeclaringClassSchemaId);
					if (!Owner || Owner->ConstructionKind != SchemaClassConstructionKind::CustomData ||
						Owner->DefinitionVersion != State.DefinitionVersion ||
						(PreviousOwner && !(*PreviousOwner < State.DeclaringClassSchemaId)) ||
						!Schema.IsClassDerivedFrom(Definition->Id, State.DeclaringClassSchemaId) ||
						State.Properties.empty() || State.Properties.size() > MaximumCustomClassProperties)
						throw std::invalid_argument("Snapshot custom property state is incompatible");
					PreviousOwner = State.DeclaringClassSchemaId;
					for (const auto &[Name, Value] : State.Properties) {
						ValidateProtocolWireValue(Value);
						auto *Property = Schema.FindCustomClassProperty(State.DeclaringClassSchemaId, Name);
						if (!Property || Value == Property->DefaultValue)
							throw std::invalid_argument("Snapshot custom property state is non-canonical");
						++CustomCount;
						CustomBytes += sizeof(SchemaId) + sizeof(State.DefinitionVersion) + Name.size() +
							ValidateSchemaExtensionPropertyValue(Property->Type, Value);
						if (CustomCount > MaximumCustomPropertyOverridesPerInstance ||
							CustomBytes > MaximumCustomPropertyOverrideBytesPerInstance)
							throw std::invalid_argument("Snapshot custom property state exceeds its sparse-state limit");
					}
				}

				if (Object.Tags.size() > MaximumTagsPerInstance)
					throw std::invalid_argument("Snapshot tag state exceeds its limit");
				std::set<std::string> Tags;
				for (const auto &Tag : Object.Tags) {
					ValidateTagName(Tag);
					if (!Tags.insert(Tag).second) throw std::invalid_argument("Snapshot contains duplicate tags");
				}
			}

			// Parent existence is established above. Reuse the existing identity
			// index and path scratch for the complete, non-recursive cycle check.
			std::vector<ValidationNode *> Path;
			for (auto &[Id, Start] : Objects) {
				if (Plan && Start.Children > 1) Plan->ChildCounts.emplace_back(Id, Start.Children);
				if (Start.State == VisitState::Finished) continue;
				Path.clear();
				auto *Current = &Start;
				while (true) {
					if (Current->State == VisitState::Visiting)
						throw std::invalid_argument("Snapshot hierarchy contains a cycle");
					if (Current->State == VisitState::Finished) break;
					Current->State = VisitState::Visiting;
					Path.push_back(Current);
					if (!Current->Object->Parent) break;
					Current = &Objects.at(*Current->Object->Parent);
				}
				for (auto *Visited : Path) Visited->State = VisitState::Finished;
			}
		}
	}

	void ValidateSnapshotSemantic(const Snapshot &SnapshotValue) {
		ValidateSnapshotForLoad(SnapshotValue);
	}

	std::shared_ptr<Instance> SnapshotLoadResult::Resolve(WireObjectId id) const {
		auto found = Objects.find(id);
		return found == Objects.end() || !found->second || found->second->GetDestroyed() ? nullptr : found->second;
	}

	SnapshotObject CaptureSnapshotObject(const std::shared_ptr<Instance> &Object) {
		return runtime_detail::CaptureSessionObject(Object, std::nullopt);
	}

	SnapshotObject runtime_detail::CaptureSessionObject(
		const std::shared_ptr<Instance> &Object, std::optional<WorldOrigin> Origin) {
		AssertAuthoritativeMutation("CaptureSnapshotObject");
		if (!Object || Object->GetDestroyed() || Object->IsDestroying())
			throw std::runtime_error("Snapshot object must be live");
		auto DataModelValue = Object->GetDataModel();
		if (!DataModelValue || Object->GetReplicationScopeId() != DataModelValue->GetObjectId())
			throw std::runtime_error("Snapshot object must belong to one DataModel scope");
		if (DataModelValue->GetWorldOrigin() != Origin)
			throw std::invalid_argument("[World:Snapshot] Object requires a matching session reference");
		auto *Definition = InstanceClassRegistry::GetDefinition(Object.get());
		if (!Definition) throw std::runtime_error("Snapshot object has no class definition");
		SnapshotObject Result{
			.Id = WireObjectId::FromObjectId(Object->GetObjectId()),
			.ClassSchemaId = Definition->Id,
			.ClassDefinitionVersion = Definition->DefinitionVersion,
			.ClassName = Definition->ConstructionKind == SchemaClassConstructionKind::CustomData
							 ? Definition->CanonicalName
							 : Definition->ClassName,
			.Name = Object->GetName(),
		};
		if (auto Parent = Object->GetParent()) {
			if ((*Parent)->GetDataModel() != DataModelValue)
				throw std::runtime_error("Snapshot object has an external parent");
			Result.Parent = WireObjectId::FromObjectId((*Parent)->GetObjectId());
		}
		for (const auto &[Name, Property] : Definition->AllProperties) {
			if (Property->CustomSchemaPropertyType || Name == "Name" ||
				Property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated || !Property->Read ||
				!Property->Write)
				continue;
			if (Property->ReadObjectReference) {
				auto Referenced = Property->ReadObjectReference(Object.get());
				if (!Referenced)
					Result.Properties.emplace(Name, std::monostate{});
				else {
					if (Referenced->GetDestroyed() || Referenced->IsDestroying() ||
						Referenced->GetDataModel() != DataModelValue)
						throw std::runtime_error("Snapshot property references a stale or external object");
					Result.Properties.emplace(
						Name, WireObjectReference{WireObjectId::FromObjectId(Referenced->GetObjectId())}
					);
				}
			} else if (Property->ReadEnumValue) {
				auto [EnumName, EnumValue] = Property->ReadEnumValue(Object.get());
				auto EnumType = Enums::GetEnums().find(EnumName);
				if (EnumType == Enums::GetEnums().end())
					throw std::runtime_error("Snapshot enum type is not registered");
				auto Item = EnumType->second->FromValue(EnumValue);
				if (!Item) throw std::runtime_error("Snapshot enum value is not registered");
				Result.Properties.emplace(Name, WireEnumItem{EnumName, std::string(Item->Name)});
			} else {
				auto Encoded = EncodeNativeValue(Property->Read(Object.get()));
				if (!Encoded) throw std::runtime_error("Snapshot property has no wire encoding: " + Name);
				Result.Properties.emplace(Name, std::move(*Encoded));
			}
		}
		Result.Attributes = Object->GetAttributeValues(ScriptSecurityContext::CoreTrusted());
		(void)ValidateAttributeCollection(Result.Attributes);
		for (const auto &[ExtensionId, Properties] :
			 Object->GetExtensionPropertyOverrides(ScriptSecurityContext::CoreTrusted())) {
			auto *Extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(ExtensionId);
			if (!Extension) throw std::runtime_error("Snapshot extension definition is missing");
			Result.Extensions.push_back({ExtensionId, Extension->DefinitionVersion, Properties});
		}
		for (const auto &[DeclaringClassId, Properties] :
			 Object->GetCustomClassPropertyOverrides(ScriptSecurityContext::CoreTrusted())) {
			auto *DeclaringClass = GetActiveRuntimeSchemaRegistry().FindClassById(DeclaringClassId);
			if (!DeclaringClass) throw std::runtime_error("Snapshot custom class definition is missing");
			Result.CustomProperties.push_back({
				DeclaringClassId,
				DeclaringClass->DefinitionVersion,
				Properties,
			});
		}
		Result.Tags = DataModelValue->Tags.GetTags(
			DataModelValue->GetObjectId(), Object->GetObjectId(), ScriptSecurityContext::CoreTrusted()
		);
		return Result;
	}

	static Snapshot CaptureSnapshotWithPolicy(const std::shared_ptr<Instance> &root,
		SnapshotAudience Audience, std::optional<WorldOrigin> Origin) {
		AssertAuthoritativeMutation("CaptureSnapshot");
		const auto dataModel = std::dynamic_pointer_cast<DataModel>(root);
		if (!dataModel) throw std::runtime_error("Snapshot root must be a DataModel");
		if (dataModel->GetWorldOrigin() != Origin)
			throw std::invalid_argument("[World:Snapshot] A precision scene requires a matching session reference");
		std::vector<std::shared_ptr<Instance>> instances;
		std::unordered_set<Instance *> visited;
		CollectObjects(root, instances, visited, Audience);

		std::unordered_map<Instance *, WireObjectId> ids;
		for (const auto &instance : instances)
			ids.emplace(instance.get(), WireObjectId::FromObjectId(instance->GetObjectId()));

		Snapshot snapshot;
		for (const auto &instance : instances) {
			auto *definition = InstanceClassRegistry::GetDefinition(instance.get());
			if (!definition) throw std::runtime_error("Snapshot object has no class definition");
			SnapshotObject object{
				.Id = ids.at(instance.get()),
				.ClassSchemaId = definition->Id,
				.ClassDefinitionVersion = definition->DefinitionVersion,
				.ClassName = definition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? definition->CanonicalName : definition->ClassName,
				.Name = instance->GetName(),
			};
			if (auto parent = instance->GetParent()) {
				auto parentId = ids.find(parent->get());
				if (parentId == ids.end()) throw std::runtime_error("Snapshot contains an external parent");
				object.Parent = parentId->second;
			}

			for (const auto &[name, property] : definition->AllProperties) {
				if (property->CustomSchemaPropertyType) continue;
				if (name == "Name") continue;
				if (property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated ||
					!property->Read || !property->Write)
					continue;
				if (property->ReadObjectReference) {
					auto referenced = property->ReadObjectReference(instance.get());
					if (!referenced) object.Properties.emplace(name, std::monostate{});
					else {
						if (referenced->GetDestroyed()) throw std::runtime_error("Snapshot property references a destroyed object");
						auto referencedId = ids.find(referenced.get());
						if (referencedId == ids.end()) throw std::runtime_error("Snapshot property references an external object");
						object.Properties.emplace(name, WireObjectReference{referencedId->second});
					}
				} else if (property->ReadEnumValue) {
					auto [enumName, enumValue] = property->ReadEnumValue(instance.get());
					auto enumType = Enums::GetEnums().find(enumName);
					if (enumType == Enums::GetEnums().end()) throw std::runtime_error("Snapshot enum type is not registered");
					auto item = enumType->second->FromValue(enumValue);
					if (!item) throw std::runtime_error("Snapshot enum value is not registered");
					object.Properties.emplace(name, WireEnumItem{enumName, std::string(item->Name)});
				} else {
					auto encoded = EncodeNativeValue(property->Read(instance.get()));
					if (!encoded) throw std::runtime_error("Snapshot property has no wire encoding: " + name);
					object.Properties.emplace(name, std::move(*encoded));
				}
			}
			object.Attributes = instance->GetAttributeValues(ScriptSecurityContext::CoreTrusted());
			(void)ValidateAttributeCollection(object.Attributes);
			for (const auto &[extensionId, properties] : instance->GetExtensionPropertyOverrides(
				ScriptSecurityContext::CoreTrusted()
			)) {
				auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(extensionId);
				if (!extension) throw std::runtime_error("Snapshot extension definition is missing");
				object.Extensions.push_back({extensionId, extension->DefinitionVersion, properties});
			}
			for (const auto &[declaringClassId, properties] : instance->GetCustomClassPropertyOverrides(
				ScriptSecurityContext::CoreTrusted()
			)) {
				auto *declaringClass = GetActiveRuntimeSchemaRegistry().FindClassById(declaringClassId);
				if (!declaringClass) throw std::runtime_error("Snapshot custom class definition is missing");
				object.CustomProperties.push_back({declaringClassId, declaringClass->DefinitionVersion, properties});
			}
			object.Tags = dataModel->Tags.GetTags(dataModel->GetObjectId(), instance->GetObjectId(), ScriptSecurityContext::CoreTrusted());
			snapshot.Objects.push_back(std::move(object));
		}
		const auto scope = root->GetReplicationScopeId();
		if (!scope.IsValid() || scope != root->GetObjectId())
			throw std::runtime_error("Snapshot root must be the DataModel that owns the replication scope");
		snapshot.Cursor = ChangeJournal::Get().CreateCursor(scope);
		return snapshot;
	}

	Snapshot CaptureSnapshot(const std::shared_ptr<Instance> &Root, SnapshotAudience Audience) {
		return CaptureSnapshotWithPolicy(Root, Audience, std::nullopt);
	}

	Snapshot runtime_detail::CaptureSessionSnapshot(
		const std::shared_ptr<Instance> &Root, std::optional<WorldOrigin> Origin) {
		return CaptureSnapshotWithPolicy(Root, SnapshotAudience::Structural, Origin);
	}

	std::string SerializeSnapshot(const Snapshot &snapshot) {
		Json document;
		document["Version"] = snapshot.Version;
		document["Cursor"] = Json{
			{"Scope", EncodeId(WireObjectId::FromObjectId(snapshot.Cursor.Scope))},
			{"NextSequence", snapshot.Cursor.NextSequence},
		};
		document["Objects"] = Json::array();
		for (const auto &object : snapshot.Objects) {
			Json encoded;
			encoded["Id"] = EncodeId(object.Id);
			encoded["ClassSchemaId"] = object.ClassSchemaId.ToString();
			encoded["ClassDefinitionVersion"] = object.ClassDefinitionVersion;
			encoded["ClassName"] = object.ClassName;
			encoded["Name"] = object.Name;
			encoded["Parent"] = object.Parent ? EncodeId(*object.Parent) : Json(nullptr);
			encoded["Properties"] = Json::object();
			for (const auto &[name, value] : object.Properties) encoded["Properties"][name] = EncodeValue(value);
			encoded["Attributes"] = Json::object();
			for (const auto &[name, value] : object.Attributes) encoded["Attributes"][name] = EncodeValue(value);
			encoded["Extensions"] = Json::array();
			for (const auto &extension : object.Extensions) {
				Json extensionValue{
					{"ExtensionSchemaId", extension.ExtensionSchemaId.ToString()},
					{"DefinitionVersion", extension.DefinitionVersion},
					{"Properties", Json::object()},
				};
				for (const auto &[name, value] : extension.Properties)
					extensionValue["Properties"][name] = EncodeValue(value);
				encoded["Extensions"].push_back(std::move(extensionValue));
			}
			encoded["CustomProperties"] = Json::array();
			for (const auto &state : object.CustomProperties) {
				Json encodedState{
					{"DeclaringClassSchemaId", state.DeclaringClassSchemaId.ToString()},
					{"DefinitionVersion", state.DefinitionVersion},
					{"Properties", Json::object()},
				};
				for (const auto &[name, value] : state.Properties)
					encodedState["Properties"][name] = EncodeValue(value);
				encoded["CustomProperties"].push_back(std::move(encodedState));
			}
			encoded["Tags"] = object.Tags;
			document["Objects"].push_back(std::move(encoded));
		}
		auto Encoded = JsonCodec::Encode(document, "Snapshot");
		if (!Encoded) throw std::runtime_error(Encoded.error().Format());
		return std::move(*Encoded);
	}

	SnapshotParseResult DeserializeSnapshot(std::string_view serialized) {
		SnapshotParseResult result;
		auto Parsed = JsonCodec::Parse(serialized, MaximumProtocolDocumentBytes, "Snapshot");
		if (!Parsed) {
			result.Errors.push_back(Parsed.error().Format());
			return result;
		}
		auto document = std::move(*Parsed);
		try {
			if (!HasOnlyFields(document, {"Version", "Cursor", "Objects"}) || document.size() != 3 ||
				document.value("Version", 0u) != SnapshotFormatVersion ||
				!document.contains("Cursor") || !document["Cursor"].is_object() ||
				!HasOnlyFields(document["Cursor"], {"Scope", "NextSequence"}) ||
				document["Cursor"].size() != 2 ||
				!document["Cursor"].contains("Scope") || !document["Cursor"].contains("NextSequence") ||
				!document["Cursor"]["NextSequence"].is_number_unsigned() ||
				!document.contains("Objects") || !document["Objects"].is_array()) {
				result.Errors.push_back("Invalid or unsupported snapshot envelope");
				return result;
			}
			if (document["Objects"].empty() || document["Objects"].size() > MaximumSnapshotObjects)
				throw std::invalid_argument("Snapshot object count is outside its supported range");

			Snapshot snapshot;
			auto cursorScope = DecodeId(document["Cursor"]["Scope"]);
			if (!cursorScope) {
				result.Errors.push_back("Invalid snapshot cursor scope");
				return result;
			}
			snapshot.Cursor.Scope = cursorScope->ToObjectId();
			snapshot.Cursor.NextSequence = document["Cursor"]["NextSequence"].get<std::uint64_t>();
			if (!snapshot.Cursor.Scope.IsValid() || snapshot.Cursor.NextSequence == 0) {
				result.Errors.push_back("Invalid zero snapshot cursor");
				return result;
			}

			for (const auto &encoded : document["Objects"]) {
				if (!HasOnlyFields(encoded, {
						"Id", "ClassSchemaId", "ClassDefinitionVersion", "ClassName", "Name", "Parent",
						"Properties", "Attributes", "Extensions", "CustomProperties", "Tags"
					}) || encoded.size() != 11 || !encoded.contains("Id") || !encoded.contains("ClassSchemaId") ||
					!encoded["ClassSchemaId"].is_string() || !encoded.contains("ClassDefinitionVersion") ||
					!encoded["ClassDefinitionVersion"].is_number_unsigned() || !encoded.contains("ClassName") ||
					!encoded["ClassName"].is_string() || !encoded.contains("Name") || !encoded["Name"].is_string() ||
					!encoded.contains("Parent") || !encoded.contains("Properties") || !encoded["Properties"].is_object() ||
					!encoded.contains("Attributes") || !encoded["Attributes"].is_object() ||
					!encoded.contains("Extensions") || !encoded["Extensions"].is_array() ||
					!encoded.contains("CustomProperties") || !encoded["CustomProperties"].is_array() ||
					!encoded.contains("Tags") || !encoded["Tags"].is_array()) {
					result.Errors.push_back("Invalid snapshot object");
					return result;
				}
				ValidateProtocolString(
					encoded["ClassName"].get_ref<const std::string &>(), MaximumProtocolIdentifierBytes, "Snapshot class name"
				);
				ValidateProtocolString(
					encoded["Name"].get_ref<const std::string &>(), MaximumProtocolStringBytes, "Snapshot object name"
				);
				if (encoded["Properties"].size() > MaximumSnapshotPropertiesPerObject)
					throw std::invalid_argument("Snapshot property count exceeds its limit");

				auto id = DecodeId(encoded["Id"]);
				if (!id) {
					result.Errors.push_back("Invalid snapshot ObjectId");
					return result;
				}
				auto classId = SchemaId::Parse(encoded["ClassSchemaId"].get<std::string>());
				auto decodedClassVersion = JsonCodec::DecodeUnsigned32(encoded["ClassDefinitionVersion"]);
				const auto classVersion = decodedClassVersion.value_or(0);
				auto *classDefinition = classId ? GetActiveRuntimeSchemaRegistry().FindClassById(*classId) : nullptr;
				if (!classDefinition || classVersion == 0 || classDefinition->DefinitionVersion != classVersion)
					throw std::invalid_argument("Snapshot class identity/version is missing or incompatible");
				const auto expectedClassName = classDefinition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? classDefinition->CanonicalName : classDefinition->ClassName;
				if (encoded["ClassName"].get<std::string>() != expectedClassName)
					throw std::invalid_argument("Snapshot class display identity is inconsistent");

				SnapshotObject object{
					.Id = *id,
					.ClassSchemaId = *classId,
					.ClassDefinitionVersion = classVersion,
					.ClassName = encoded["ClassName"].get<std::string>(),
					.Name = encoded["Name"].get<std::string>()
				};
				if (!encoded["Parent"].is_null()) {
					auto parent = DecodeId(encoded["Parent"]);
					if (!parent) {
						result.Errors.push_back("Invalid snapshot parent ObjectId");
						return result;
					}
					object.Parent = *parent;
				}

				for (const auto &[name, encodedValue] : encoded["Properties"].items()) {
					ValidateProtocolString(name, MaximumProtocolIdentifierBytes, "Snapshot property name");
					auto value = DecodeValue(encodedValue);
					if (!value) {
						result.Errors.push_back("Invalid wire value for property " + name);
						return result;
					}
					object.Properties.emplace(name, std::move(*value));
				}
				if (encoded["Attributes"].size() > MaximumAttributesPerInstance)
					throw std::invalid_argument("Snapshot attribute count exceeds its limit");
				for (const auto &[name, encodedValue] : encoded["Attributes"].items()) {
					auto value = DecodeValue(encodedValue);
					if (!value) {
						result.Errors.push_back("Invalid wire value for attribute " + name);
						return result;
					}
					object.Attributes.emplace(name, std::move(*value));
				}
				(void)ValidateAttributeCollection(object.Attributes);
				if (encoded["Extensions"].size() > MaximumCustomExtensionDefinitions)
					throw std::invalid_argument("Snapshot exceeds its extension definition state limit");
				std::optional<SchemaId> previousExtensionId;
				std::size_t ExtensionOverrideCount = 0;
				std::size_t ExtensionOverrideBytes = 0;
				for (const auto &encodedExtension : encoded["Extensions"]) {
					if (!HasOnlyFields(encodedExtension, {"ExtensionSchemaId", "DefinitionVersion", "Properties"}) ||
						encodedExtension.size() != 3 || !encodedExtension.contains("ExtensionSchemaId") ||
						!encodedExtension["ExtensionSchemaId"].is_string() ||
						!encodedExtension.contains("DefinitionVersion") ||
						!encodedExtension["DefinitionVersion"].is_number_unsigned() ||
						!encodedExtension.contains("Properties") || !encodedExtension["Properties"].is_object())
						throw std::invalid_argument("Snapshot extension state is malformed");
					auto extensionId = SchemaId::Parse(encodedExtension["ExtensionSchemaId"].get<std::string>());
					if (!extensionId || (previousExtensionId && !(*previousExtensionId < *extensionId)))
						throw std::invalid_argument("Snapshot extension identities are invalid or unordered");
					previousExtensionId = *extensionId;
					auto *extension = GetActiveRuntimeSchemaRegistry().FindExtensionById(*extensionId);
					auto decodedVersion = JsonCodec::DecodeUnsigned32(encodedExtension["DefinitionVersion"]);
					const auto version = decodedVersion.value_or(0);
					if (!extension || extension->DefinitionVersion != version)
						throw std::invalid_argument("Snapshot extension version is missing or incompatible");
					if (!GetActiveRuntimeSchemaRegistry().IsExtensionApplicableToClass(*extensionId, classDefinition->Id))
						throw std::invalid_argument("Snapshot extension does not apply to its object class");
					SnapshotExtensionState state{*extensionId, version, {}};
					if (encodedExtension["Properties"].empty() ||
						encodedExtension["Properties"].size() > MaximumExtensionProperties)
						throw std::invalid_argument("Snapshot extension property state is empty or oversized");
					for (const auto &[name, encodedValue] : encodedExtension["Properties"].items()) {
						auto *property = GetActiveRuntimeSchemaRegistry().FindExtensionProperty(*extensionId, name);
						auto value = DecodeValue(encodedValue);
						if (!property || !value) throw std::invalid_argument("Snapshot extension property is malformed or unknown");
						++ExtensionOverrideCount;
						ExtensionOverrideBytes += sizeof(SchemaId) + sizeof(extension->DefinitionVersion) + name.size() +
							ValidateSchemaExtensionPropertyValue(property->Type, *value);
						if (ExtensionOverrideCount > MaximumExtensionOverridesPerInstance ||
							ExtensionOverrideBytes > MaximumExtensionOverrideBytesPerInstance)
							throw std::invalid_argument("Snapshot exceeds its per-Instance extension override limits");
						if (*value == property->DefaultValue)
							throw std::invalid_argument("Snapshot redundantly stores an extension default");
						state.Properties.emplace(name, std::move(*value));
					}
					if (state.Properties.empty()) throw std::invalid_argument("Snapshot extension state has no overrides");
					object.Extensions.push_back(std::move(state));
				}
				if (encoded["CustomProperties"].size() > MaximumCustomClassInheritanceDepth)
					throw std::invalid_argument("Snapshot exceeds its custom property declaring-class state limit");
				std::optional<SchemaId> previousDeclaringClassId;
				std::size_t CustomOverrideCount = 0;
				std::size_t CustomOverrideBytes = 0;
				for (const auto &encodedState : encoded["CustomProperties"]) {
					if (!HasOnlyFields(encodedState, {"DeclaringClassSchemaId", "DefinitionVersion", "Properties"}) ||
						encodedState.size() != 3 || !encodedState.contains("DeclaringClassSchemaId") ||
						!encodedState["DeclaringClassSchemaId"].is_string() ||
						!encodedState.contains("DefinitionVersion") || !encodedState["DefinitionVersion"].is_number_unsigned() ||
						!encodedState.contains("Properties") || !encodedState["Properties"].is_object())
						throw std::invalid_argument("Snapshot custom property state is malformed");
					auto declaringId = SchemaId::Parse(encodedState["DeclaringClassSchemaId"].get<std::string>());
					if (!declaringId || (previousDeclaringClassId && !(*previousDeclaringClassId < *declaringId)))
						throw std::invalid_argument("Snapshot custom property declaring identities are invalid or unordered");
					previousDeclaringClassId = *declaringId;
					auto *declaringClass = GetActiveRuntimeSchemaRegistry().FindClassById(*declaringId);
					auto decodedVersion = JsonCodec::DecodeUnsigned32(encodedState["DefinitionVersion"]);
					const auto version = decodedVersion.value_or(0);
					if (!declaringClass || declaringClass->ConstructionKind != SchemaClassConstructionKind::CustomData ||
						declaringClass->DefinitionVersion != version ||
						!GetActiveRuntimeSchemaRegistry().IsClassDerivedFrom(classDefinition->Id, *declaringId))
						throw std::invalid_argument("Snapshot custom property owner/version is incompatible");
					if (encodedState["Properties"].empty() ||
						encodedState["Properties"].size() > MaximumCustomClassProperties)
						throw std::invalid_argument("Snapshot custom property state is empty or oversized");
					SnapshotCustomClassState state{*declaringId, version, {}};
					for (const auto &[name, encodedValue] : encodedState["Properties"].items()) {
						auto *property = GetActiveRuntimeSchemaRegistry().FindCustomClassProperty(*declaringId, name);
						auto value = DecodeValue(encodedValue);
						if (!property || !value) throw std::invalid_argument("Snapshot custom property is malformed or unknown");
						++CustomOverrideCount;
						CustomOverrideBytes += sizeof(SchemaId) + sizeof(version) + name.size() +
							ValidateSchemaExtensionPropertyValue(property->Type, *value);
						if (CustomOverrideCount > MaximumCustomPropertyOverridesPerInstance ||
							CustomOverrideBytes > MaximumCustomPropertyOverrideBytesPerInstance)
							throw std::invalid_argument("Snapshot exceeds its custom property override limits");
						if (*value == property->DefaultValue)
							throw std::invalid_argument("Snapshot redundantly stores a custom property default");
						state.Properties.emplace(name, std::move(*value));
					}
					object.CustomProperties.push_back(std::move(state));
				}
				std::set<std::string> uniqueTags;
				if (encoded["Tags"].size() > MaximumTagsPerInstance)
					throw std::invalid_argument("Snapshot tag count exceeds its limit");
				for (const auto &tag : encoded["Tags"]) {
					if (!tag.is_string()) throw std::invalid_argument("Snapshot tag is not a string");
					auto name = tag.get<std::string>();
					ValidateTagName(name);
					if (!uniqueTags.insert(name).second) throw std::invalid_argument("Snapshot contains duplicate tags");
					if (uniqueTags.size() > MaximumTagsPerInstance) throw std::invalid_argument("Snapshot exceeds the per-Instance tag limit");
				}
				object.Tags.assign(uniqueTags.begin(), uniqueTags.end());
				snapshot.Objects.push_back(std::move(object));
			}
			result.Value = std::move(snapshot);
		} catch (const std::exception &error) {
			result.Errors.push_back(std::string("Invalid snapshot value: ") + error.what());
		}
		return result;
	}

	bool runtime_detail::ReplicaCharacterProjection::TryWrite(
		Instance &Target, std::string_view Property, const std::shared_ptr<Instance> &Value
	) {
		if (Property != "Character") return false;
		auto *Owner = dynamic_cast<Player *>(&Target);
		if (!Owner) return false;
		if (GetCurrentScriptSecurityContext().Domain != ScriptExecutionDomain::Core)
			throw std::runtime_error("Replica Character assignment requires native authority");
		auto Actor = std::dynamic_pointer_cast<Character>(Value);
		if (Value && !Actor) throw std::invalid_argument("Replica Character reference has the wrong class");
		// A relevance publication and the preceding owner's soft-reference
		// release can use separate GRPL frames. Hard ownership remains unique.
		Owner->SetCharacterRelationship(std::move(Actor), Player::CharacterWriteSource::Replica);
		return true;
	}

	static SnapshotLoadResult LoadSnapshotWithPolicy(
		const Snapshot &snapshot, SnapshotLoadProfile *Profile, bool ReplicaProjection, const ReplicaValueEdits &Edits = {},
		std::optional<WorldOrigin> Origin = {}
	) {
		AssertAuthoritativeMutation("LoadSnapshot");
		using ProfileClock = std::chrono::steady_clock;
		auto PhaseStarted = Profile ? ProfileClock::now() : ProfileClock::time_point{};
		auto FinishPhase = [&](std::uint64_t SnapshotLoadProfile::*Field, runtime_detail::WorkPhase Phase) {
			if (!Profile) return;
			const auto Now = ProfileClock::now();
			const auto Elapsed = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(Now - PhaseStarted).count());
			Profile->*Field += Elapsed;
			runtime_detail::RecordReportedWork(Phase, Elapsed);
			PhaseStarted = Now;
		};
		SnapshotLoadResult result;
		ReplicaLoadPlan Plan;
		try {
			ValidateSnapshotForLoad(snapshot, ReplicaProjection ? &Plan : nullptr, Edits);
		} catch (const std::exception &Error) {
			result.Errors.push_back(Error.what());
			return result;
		}
		FinishPhase(&SnapshotLoadProfile::ValidationNanoseconds, runtime_detail::WorkPhase::SnapshotValidation);
		const auto rootObject = std::find_if(
			snapshot.Objects.begin(),
			snapshot.Objects.end(),
			[](const SnapshotObject &object) { return !object.Parent.has_value(); }
		);
		if (rootObject == snapshot.Objects.end() || rootObject->Id.ToObjectId() != snapshot.Cursor.Scope) {
			result.Errors.push_back("Snapshot root does not match its replication scope");
			return result;
		}

		// The immutable replica input already passed identity, class and
		// version checks. Reuse those frozen definitions within this load.
		if (ReplicaProjection) result.Objects.reserve(snapshot.Objects.size());
		for (std::size_t Index = 0; Index < snapshot.Objects.size(); ++Index) {
			const auto &object = snapshot.Objects[Index];
			const InstanceClassDefinition *Definition = nullptr;
			if (ReplicaProjection) Definition = Plan.Definitions[Index];
			else {
				if (!object.Id.IsValid() || result.Objects.contains(object.Id)) {
					result.Errors.push_back("Invalid or duplicate snapshot ObjectId");
					return result;
				}
				Definition = InstanceClassRegistry::GetDefinitionBySchemaId(object.ClassSchemaId);
				if (!Definition || Definition->DefinitionVersion != object.ClassDefinitionVersion ||
					!InstanceClassRegistry::IsConstructible(*Definition)) {
					result.Errors.push_back("Unknown or non-constructible snapshot class: " + object.ClassName);
					return result;
				}
				const auto ExpectedName = Definition->ConstructionKind == SchemaClassConstructionKind::CustomData
					? Definition->CanonicalName : Definition->ClassName;
				if (object.ClassName != ExpectedName) {
					result.Errors.push_back("Snapshot class identity is inconsistent: " + object.ClassName);
					return result;
				}
			}
			auto instance = InstanceClassRegistry::Construct(*Definition);
			if (Origin && !object.Parent) {
				const auto Realm = std::dynamic_pointer_cast<DataModel>(instance);
				if (!Realm || !Origin->IsValid()) {
					result.Errors.push_back("A coordinate replica requires a valid DataModel reference");
					return result;
				}
				Realm->InitializeWorldOrigin(*Origin);
			}
			if (instance->ApplyPropertyMutation("Name", object.Name, Enums::Permission::Engine) != MutationStatus::Success) {
				result.Errors.push_back("Snapshot object name was rejected");
				return result;
			}
			result.Objects.emplace(object.Id, std::move(instance));
		}

		FinishPhase(&SnapshotLoadProfile::ConstructionNanoseconds, runtime_detail::WorkPhase::SnapshotConstruction);
		std::size_t rootCount = 0;
		try {
			// SetParent reserves one slot before adoption. For a wide replica
			// that would reallocate the same vector once per sibling. Reserve
			// once from validated edges and keep all ordered adoptions intact.
			for (const auto &[Id, Count] : Plan.ChildCounts) {
				auto &Children = result.Objects.at(Id)->Children;
				Children.reserve(Children.size() + Count);
			}
			for (const auto &object : snapshot.Objects) {
				auto instance = result.Resolve(object.Id);
				if (!object.Parent) {
					result.Root = instance;
					++rootCount;
					continue;
				}
				auto parent = result.Resolve(*object.Parent);
				if (!parent) throw std::runtime_error("Snapshot parent is stale or missing");
				instance->SetParent(parent);
			}
			if (rootCount != 1) throw std::runtime_error("Snapshot must contain exactly one root");
			auto dataModel = std::dynamic_pointer_cast<DataModel>(result.Root);
			if (!dataModel) throw std::runtime_error("Snapshot root is not a DataModel");
			FinishPhase(&SnapshotLoadProfile::ParentingNanoseconds, runtime_detail::WorkPhase::SnapshotParenting);

			for (std::size_t Index = 0; Index < snapshot.Objects.size(); ++Index) {
				const auto &object = snapshot.Objects[Index];
				auto instance = result.Resolve(object.Id);
				const auto [Properties, Attributes] = ValuesAt(object, Edits, Index);
				// Static validation checked every replicated field against this
				// exact frozen class. The ordinary mutation gateway still resolves
				// and applies every scalar. References and enums need descriptors.
				const bool SameClass = ReplicaProjection && !Properties.empty() &&
					InstanceClassRegistry::GetDefinition(instance.get()) == Plan.Definitions[Index];
				for (const auto &[name, value] : Properties) {
					const bool Reference = std::holds_alternative<std::monostate>(value) ||
						std::holds_alternative<WireObjectReference>(value);
					const auto *WireEnum = std::get_if<WireEnumItem>(&value);
					const InstanceProperty *Property = nullptr;
					if (!SameClass || Reference || WireEnum) {
						Property = instance->FindProperty(name);
						if (!Property || !Property->Write ||
							Property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated)
							throw std::runtime_error("Snapshot contains an unknown or non-replicated property");
					}
					if (Reference) {
						if (!Property->WriteObjectReference) throw std::runtime_error("Wire reference used for a value property");
						std::shared_ptr<Instance> referenced;
						if (auto *reference = std::get_if<WireObjectReference>(&value)) {
							referenced = result.Resolve(reference->Object);
							if (!referenced) throw std::runtime_error("Snapshot reference is stale or missing");
						}
						if (!ReplicaProjection ||
							!runtime_detail::ReplicaCharacterProjection::TryWrite(*instance, name, referenced))
							Property->WriteObjectReference(instance.get(), referenced);
					} else if (WireEnum) {
						if (!Property->WriteEnumValue || Property->ReflectedTypedef != "Enum." + WireEnum->EnumType)
							throw std::runtime_error("Wire enum does not match the reflected property type");
						auto enumType = Enums::GetEnums().find(WireEnum->EnumType);
						if (enumType == Enums::GetEnums().end()) throw std::runtime_error("Wire enum type is unknown");
						auto item = enumType->second->FromName(WireEnum->Item);
						if (!item) throw std::runtime_error("Wire enum item is unknown");
						Property->WriteEnumValue(instance.get(), item->Value);
					} else {
						auto native = DecodeNativeValue(value);
						if (!native || instance->ApplyPropertyMutation(name, *native, Enums::Permission::Engine) !=
							MutationStatus::Success)
							throw std::runtime_error("Snapshot property value was rejected");
					}
				}
				for (const auto &[name, value] : Attributes) {
					if (instance->ApplyAttributeMutation(name, value, ScriptSecurityContext::CoreTrusted()) !=
						MutationStatus::Success)
						throw std::runtime_error("Snapshot attribute value was rejected");
				}
				for (const auto &extension : object.Extensions) {
					for (const auto &[name, value] : extension.Properties) {
						if (instance->ApplyExtensionPropertyMutation(
							extension.ExtensionSchemaId,
							extension.DefinitionVersion,
							name,
							value,
							ScriptSecurityContext::CoreTrusted()
						) != MutationStatus::Success)
							throw std::runtime_error("Snapshot extension property value was rejected");
					}
				}
				for (const auto &state : object.CustomProperties) {
					for (const auto &[name, value] : state.Properties) {
						if (instance->ApplyCustomClassPropertyMutation(
							state.DeclaringClassSchemaId,
							state.DefinitionVersion,
							name,
							value,
							ScriptSecurityContext::CoreTrusted()
						) != MutationStatus::Success)
							throw std::runtime_error("Snapshot custom property value was rejected");
					}
				}
				for (const auto &tag : object.Tags)
					(void)dataModel->Tags.Add(dataModel->GetObjectId(), instance->GetObjectId(), tag, ScriptSecurityContext::CoreTrusted());
			}
			FinishPhase(&SnapshotLoadProfile::PropertiesNanoseconds, runtime_detail::WorkPhase::SnapshotProperties);
		} catch (const std::exception &error) {
			result.Errors.push_back(error.what());
			result.Root.reset();
			result.Objects.clear();
		}
		return result;
	}

	bool runtime_detail::PreflightReplicaAttributes(
		const Snapshot &Committed, const ReplicaValueEdits &Edits, SnapshotLoadProfile &Profile
	) {
		if (Edits.Changes.empty() || Edits.Slots.size() != Committed.Objects.size()) return false;
		// These native classes have no Attribute-dependent property writers,
		// hierarchy rules, reference resolution or service initialization. The
		// staged maps cannot alter any other input to the committed preflight.
		// Extend this list only after reviewing those dependencies.
		for (const auto &Edit : Edits.Changes) {
			if (Edit.Properties || !Edit.Attributes || Edit.Offset >= Committed.Objects.size() ||
				Edits.Find(Edit.Offset) != &Edit) return false;
			const auto &Object = Committed.Objects[Edit.Offset];
			if ((Object.ClassName != "Folder" && Object.ClassName != "Part" && Object.ClassName != "RemoteEvent") ||
				!Object.Extensions.empty() || !Object.CustomProperties.empty()) return false;
		}
		AssertAuthoritativeMutation("PreflightReplicaAttributes");
		using Clock = std::chrono::steady_clock;
		auto Started = Clock::now();
		for (const auto &Edit : Edits.Changes) ValidateSnapshotAttributes(*Edit.Attributes);
		const auto Validated = Clock::now();
		const auto Check = std::chrono::duration_cast<std::chrono::nanoseconds>(Validated - Started).count();
		Profile.ValidationNanoseconds += Check;
		RecordReportedWork(WorkPhase::SnapshotValidation, Check);

		// Check native construction and the same target gate as the live
		// setter. Starting from an empty map, inserting unique keys in map
		// order increases the count and byte charge monotonically. The
		// complete validation above has therefore checked every prefix.
		const auto Trusted = ScriptSecurityContext::CoreTrusted();
		for (const auto &Edit : Edits.Changes) {
			const auto &Object = Committed.Objects[Edit.Offset];
			const auto *Definition = InstanceClassRegistry::GetDefinitionBySchemaId(Object.ClassSchemaId);
			if (!Definition || Definition->ConstructionKind != SchemaClassConstructionKind::Native ||
				Definition->ClassName != Object.ClassName || Definition->DefinitionVersion != Object.ClassDefinitionVersion ||
				!InstanceClassRegistry::IsConstructible(*Definition)) return false;
			auto Target = InstanceClassRegistry::Construct(*Definition);
			if (!Target) throw std::invalid_argument("Replica Attribute target construction failed");
			if (Target->GetDataModel() || !Target->GetAttributeValues(Trusted).empty()) return false;
			if (!Edit.Attributes->empty() && AttributeCandidate::CheckWrite(*Target, Trusted) != MutationStatus::Success)
				throw std::invalid_argument("Snapshot attribute target was rejected");
		}
		const auto Apply = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Validated).count();
		Profile.PropertiesNanoseconds += Apply;
		RecordReportedWork(WorkPhase::SnapshotProperties, Apply);
		return true;
	}

	SnapshotLoadResult LoadSnapshot(const Snapshot &Value, SnapshotLoadProfile *Profile) {
		return LoadSnapshotWithPolicy(Value, Profile, false);
	}

	SnapshotLoadResult runtime_detail::LoadReplicaSnapshot(
		const Snapshot &Value, SnapshotLoadProfile *Profile, const ReplicaValueEdits &Edits, std::optional<WorldOrigin> Origin
	) {
		return LoadSnapshotWithPolicy(Value, Profile, true, Edits, Origin);
	}
}
