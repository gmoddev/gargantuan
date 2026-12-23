// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorSchemaDiscovery.hpp"

#include "editor/EditorCommand.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "runtime/PreparedPropertyCommit.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace gargantuan::editor_detail {
	bool AtomicBatchWritable(const InstanceProperty &Property, const ScriptSecurityContext &Security) {
		return PreparedPropertyCommit::SupportsProperty(Property) &&
			Security.HasCapability(ScriptCapability::MutateDataModel) &&
			Property.Read && Property.Write && Property.CanRead(Security) && Property.CanWrite(Security) &&
			static_cast<int>(Enums::Permission::None) >= static_cast<int>(Property.ReadPermission) &&
			static_cast<int>(Enums::Permission::None) >= static_cast<int>(Property.WritePermission);
	}

	namespace {
		Json EncodeDomains(const ScriptDomainSet &domains) {
			Json result = Json::array();
			for (const auto domain : {
				ScriptExecutionDomain::Core,
				ScriptExecutionDomain::PreRun,
				ScriptExecutionDomain::Studio,
				ScriptExecutionDomain::Server,
				ScriptExecutionDomain::Client,
			}) {
				if (domains.Contains(domain)) result.push_back(GetScriptExecutionDomainName(domain));
			}
			return result;
		}

		std::string_view GetEditorDataTypeName(InstanceProperty::DataType Type) {
			switch (Type) {
				case InstanceProperty::DataType::Unsupported: return "Unsupported";
				case InstanceProperty::DataType::Bool: return "Bool";
				case InstanceProperty::DataType::Integer: return "Integer";
				case InstanceProperty::DataType::Number: return "Number";
				case InstanceProperty::DataType::String: return "String";
				case InstanceProperty::DataType::Vector2: return "Vector2";
				case InstanceProperty::DataType::Vector3: return "Vector3";
				case InstanceProperty::DataType::Color3: return "Color3";
				case InstanceProperty::DataType::UDim: return "UDim";
				case InstanceProperty::DataType::UDim2: return "UDim2";
				case InstanceProperty::DataType::CFrame: return "CFrame";
				case InstanceProperty::DataType::NativeEnum: return "NativeEnum";
				case InstanceProperty::DataType::SchemaEnum: return "SchemaEnum";
				case InstanceProperty::DataType::ObjectReference: return "ObjectReference";
			}
			return "Unsupported";
		}

		Json EncodeNativePropertyMetadata(
			const SchemaClassDefinition &Owner,
			const InstanceProperty &Property,
			const ScriptSecurityContext &Security
		) {
			const auto Permission = static_cast<int>(Enums::Permission::None);
			const bool Readable = Property.Read && Property.CanRead(Security) &&
				Permission >= static_cast<int>(Property.ReadPermission);
			const bool Writable = Property.Write && Property.CanWrite(Security) &&
				Property.WritePermission != Enums::Permission::Never &&
				Permission >= static_cast<int>(Property.WritePermission);
			const bool Supported = Property.SemanticType != InstanceProperty::DataType::Unsupported;
			Json Encoded{
				{"Name", Property.Name},
				{"CanonicalName", Owner.CanonicalName + "." + Property.Name},
				{"Type", Property.ReflectedTypedef},
				{"DataType", GetEditorDataTypeName(Property.SemanticType)},
				{"WireType", Property.WireType},
				{"Readable", Readable},
				{"Writable", Writable},
				{"Editable", Supported && Property.Editable && Readable && Writable},
				{"AtomicBatchWritable", AtomicBatchWritable(Property, Security)},
				{"Tweenable", Property.Tweenable && Readable && Writable},
				{"TweenGroup", Property.TweenGroup.empty() ? Property.Name : Property.TweenGroup},
				{"Category", Property.Category},
				{"NumericRange", nullptr},
				{"EditorHint", Property.EditorHint ? Json(*Property.EditorHint) : Json(nullptr)},
				{"CompoundType", Property.CompoundType ? Json(*Property.CompoundType) : Json(nullptr)},
				{"EnumKind", nullptr},
				{"EnumType", nullptr},
				{"EnumSchemaId", Property.EnumSchemaId ? Json(Property.EnumSchemaId->ToString()) : Json(nullptr)},
				{"EnumDefinitionVersion", Property.EnumDefinitionVersion == 0 ? Json(nullptr) : Json(Property.EnumDefinitionVersion)},
				{"EnumItems", Json::array()},
				{"ObjectReferenceClassSchemaId", Property.ObjectReferenceClassSchemaId
					? Json(Property.ObjectReferenceClassSchemaId->ToString()) : Json(nullptr)},
				{"Nullable", Property.Nullable},
				{"Persistence", Property.PersistencePolicy == InstanceProperty::Persistence::Saved ? "Saved" : "Transient"},
				{"Replication", Property.ReplicationPolicy == InstanceProperty::Replication::FutureReplicated ? "Replicated" : "None"},
				{"Authority", Property.WriteAuthority == InstanceProperty::Authority::Main ? "Main" : "Any"},
				{"HasValidator", static_cast<bool>(Property.Validate) || Property.Range.has_value()},
				{"ReadDomains", EncodeDomains(Property.ReadDomains)},
				{"WriteDomains", EncodeDomains(Property.WriteDomains)},
				{"RequiredReadCapability", GetScriptCapabilityName(Property.RequiredReadCapability)},
				{"RequiredWriteCapability", GetScriptCapabilityName(Property.RequiredWriteCapability)},
			};
			if (Property.Range) Encoded["NumericRange"] = {
				{"Minimum", Property.Range->Minimum ? Json(*Property.Range->Minimum) : Json(nullptr)},
				{"Maximum", Property.Range->Maximum ? Json(*Property.Range->Maximum) : Json(nullptr)},
			};
			if (Property.SemanticType == InstanceProperty::DataType::NativeEnum && Property.NativeEnumType) {
				Encoded["EnumKind"] = "Native";
				Encoded["EnumType"] = *Property.NativeEnumType;
				if (auto Type = Enums::GetEnums().find(*Property.NativeEnumType); Type != Enums::GetEnums().end()) {
					std::vector<EnumItem> Items = Type->second->Items;
					std::ranges::sort(Items, {}, [](const EnumItem &Item) { return Item.Name; });
					for (const auto &Item : Items)
						Encoded["EnumItems"].push_back({{"Name", Item.Name}, {"Value", Item.Value}});
				}
			} else if (Property.SemanticType == InstanceProperty::DataType::SchemaEnum) {
				Encoded["EnumKind"] = "Schema";
			}
			if (auto Default = EncodePropertyDefault(Property, Property.Unmodified))
				Encoded["Default"] = JsonCodec::EncodeWireValue(*Default);
			return Encoded;
		}

		Json EncodeSchemaScalarPropertyMetadata(
			std::string_view Name,
			std::string_view CanonicalName,
			SchemaExtensionPropertyType Type,
			const WireValue &Default,
			bool Editable
		) {
			const auto DataType = Type == SchemaExtensionPropertyType::Boolean ? "Bool" :
				Type == SchemaExtensionPropertyType::Integer ? "Integer" :
				Type == SchemaExtensionPropertyType::Number ? "Number" : "String";
			const auto WireType = Type == SchemaExtensionPropertyType::Boolean ? "Bool" :
				Type == SchemaExtensionPropertyType::Integer ? "Int" :
				Type == SchemaExtensionPropertyType::Number ? "Double" : "String";
			return {
				{"Name", Name}, {"CanonicalName", CanonicalName},
				{"Type", GetSchemaExtensionPropertyTypeName(Type)},
				{"DataType", DataType}, {"WireType", WireType},
				{"Default", JsonCodec::EncodeWireValue(Default)},
				{"Readable", true}, {"Writable", true}, {"Editable", Editable},
				{"AtomicBatchWritable", false},
				{"Category", "Data"}, {"NumericRange", nullptr}, {"EditorHint", nullptr},
				{"CompoundType", nullptr}, {"EnumKind", nullptr}, {"EnumType", nullptr},
				{"EnumSchemaId", nullptr}, {"EnumDefinitionVersion", nullptr}, {"EnumItems", Json::array()},
				{"ObjectReferenceClassSchemaId", nullptr}, {"Nullable", false},
				{"Persistence", "Saved"}, {"Replication", "Replicated"}, {"Authority", "Main"},
				{"HasValidator", true},
				{"ReadDomains", Json::array({"Core", "PreRun", "Studio", "Server", "Client"})},
				{"WriteDomains", Json::array({"Core", "PreRun", "Studio", "Server", "Client"})},
				{"RequiredReadCapability", "ReadDataModel"},
				{"RequiredWriteCapability", "MutateDataModel"},
			};
		}

		bool IsEditorConstructible(const SchemaClassDefinition &Definition, const DataModel *World) {
			return InstanceClassRegistry::IsConstructible(Definition) && Definition.EditorVisible &&
				Definition.ClassName != "DataModel" && (!World || !World->IsProtectedServiceClass(Definition.Id));
		}

		std::vector<std::string> SortedPropertyNames(const auto &Properties) {
			std::vector<std::string> Names;
			Names.reserve(Properties.size());
			for (const auto &Entry : Properties) Names.push_back(Entry.first);
			std::ranges::sort(Names);
			return Names;
		}

		// The compatibility projection includes inherited properties. Definitions use declared properties.
		Json EncodeClasses(const ScriptSecurityContext &StudioSecurity, const DataModel *World) {
			auto classNames = InstanceClassRegistry::GetClassNames();
			std::ranges::sort(classNames);
			Json classes = Json::array();
			for (const auto &className : classNames) {
				auto *definition = InstanceClassRegistry::GetDefinitionByName(className);
				if (!definition) continue;
				Json properties = Json::array();
				for (const auto &name : SortedPropertyNames(definition->AllProperties)) {
					const auto *property = definition->AllProperties.at(name);
					Json encoded{
						{"Name", name},
						{"Type", property->ReflectedTypedef},
						{"Readable", static_cast<bool>(property->Read)},
						{"Writable", static_cast<bool>(property->Write)},
						{"Editable", property->Editable},
						{"AtomicBatchWritable", AtomicBatchWritable(*property, StudioSecurity)},
						{"Tweenable", property->Tweenable && property->CanRead(StudioSecurity) && property->CanWrite(StudioSecurity)},
						{"TweenGroup", property->TweenGroup.empty() ? property->Name : property->TweenGroup},
						{"Persistence", property->PersistencePolicy == InstanceProperty::Persistence::Saved ? "Saved" : "Transient"},
						{"Replication", property->ReplicationPolicy == InstanceProperty::Replication::FutureReplicated ? "Replicated" : "None"},
						{"Authority", property->WriteAuthority == InstanceProperty::Authority::Main ? "Main" : "Any"},
						{"HasValidator", static_cast<bool>(property->Validate) || property->Range.has_value()},
						{"ReadDomains", EncodeDomains(property->ReadDomains)},
						{"WriteDomains", EncodeDomains(property->WriteDomains)},
						{"RequiredReadCapability", GetScriptCapabilityName(property->RequiredReadCapability)},
						{"RequiredWriteCapability", GetScriptCapabilityName(property->RequiredWriteCapability)},
					};
					if (auto defaultValue = EncodeNativeWireValue(property->Unmodified))
						encoded["Default"] = JsonCodec::EncodeWireValue(*defaultValue);
					properties.push_back(std::move(encoded));
				}
				classes.push_back({
					{"Name", definition->ConstructionKind == SchemaClassConstructionKind::CustomData
						? definition->CanonicalName : definition->ClassName},
					{"Description", definition->Description},
					{"Superclass", definition->Superclass ? Json(*definition->Superclass) : Json(nullptr)},
					{"Constructible", IsEditorConstructible(*definition, World)},
					{"Properties", std::move(properties)},
				});
			}
			return classes;
		}

		Json EncodeDefinitions(
			const ScriptSecurityContext &StudioSecurity, const DataModel *World, std::uint32_t DiscoveryVersion
		) {
			Json definitions = Json::array();
			for (const auto *entry : GetActiveRuntimeSchemaRegistry().EnumerateDefinitions()) {
				const auto kind = GetSchemaDefinitionKind(*entry);
				Json encoded{
					{"SchemaId", GetSchemaDefinitionId(*entry).ToString()},
					{"Kind", kind == SchemaDefinitionKind::Class ? "Class" :
						kind == SchemaDefinitionKind::Enum ? "Enum" : "Extension"},
					{"Namespace", GetSchemaDefinitionNamespace(*entry)},
					{"Name", GetSchemaDefinitionName(*entry)},
					{"CanonicalName", GetSchemaDefinitionCanonicalName(*entry)},
					{"DefinitionVersion", GetSchemaDefinitionVersion(*entry)},
					{"Provenance", GetSchemaProvenanceName(GetSchemaDefinitionProvenance(*entry))},
				};
				if (const auto *classDefinition = std::get_if<SchemaClassDefinition>(entry)) {
					encoded["BaseSchemaId"] = classDefinition->BaseSchemaId
						? Json(classDefinition->BaseSchemaId->ToString()) : Json(nullptr);
					encoded["ConstructionKind"] = classDefinition->ConstructionKind == SchemaClassConstructionKind::Native
						? "Native" : "CustomData";
					encoded["CustomSubclassPolicy"] = classDefinition->ProjectSubclassPolicy == CustomSubclassPolicy::DataOnly
						? "DataOnly" : "Forbidden";
					encoded["NativeHostClassSchemaId"] = classDefinition->ConstructionKind == SchemaClassConstructionKind::CustomData
						? Json(classDefinition->NativeHostClassId.ToString()) : Json(nullptr);
					encoded["Constructible"] = IsEditorConstructible(*classDefinition, World);
					Json properties = Json::array();
					if (classDefinition->ConstructionKind == SchemaClassConstructionKind::Native) {
						for (const auto &Name : SortedPropertyNames(classDefinition->Properties))
							properties.push_back(EncodeNativePropertyMetadata(
								*classDefinition, classDefinition->Properties.at(Name), StudioSecurity
							));
					} else {
						for (const auto &property : classDefinition->DeclaredCustomProperties)
							properties.push_back(EncodeSchemaScalarPropertyMetadata(
								property.Name, property.CanonicalName, property.Type,
								property.DefaultValue, property.Editable
							));
					}
					encoded["Properties"] = std::move(properties);
					if (DiscoveryVersion >= 7 && !classDefinition->DefaultOverrides.empty()) {
						Json Overrides = Json::array();
						for (const auto &Override : classDefinition->DefaultOverrides) {
							const auto &Property = *classDefinition->AllProperties.at(Override.Property);
							const auto *Declaring = GetActiveRuntimeSchemaRegistry().FindClassById(Override.DeclaringClassSchemaId);
							Overrides.push_back({
								{"DeclaringClassSchemaId", Override.DeclaringClassSchemaId.ToString()},
								{"DeclaringDefinitionVersion", Override.DeclaringDefinitionVersion},
								{"Property", Override.Property},
								{"CanonicalName", Declaring->CanonicalName + "." + Override.Property},
								{"Default", JsonCodec::EncodeWireValue(*EncodePropertyDefault(Property, Override.Value))}});
						}
						encoded["DefaultOverrides"] = std::move(Overrides);
					}
				} else if (const auto *enumDefinition = std::get_if<SchemaEnumDefinition>(entry)) {
					Json items = Json::array();
					for (const auto &item : enumDefinition->Items)
						items.push_back({{"Name", item.Name}, {"Value", item.Value}});
					encoded["Items"] = std::move(items);
				} else if (const auto *extension = std::get_if<SchemaExtensionDefinition>(entry)) {
					encoded["TargetClassSchemaId"] = extension->TargetClassId.ToString();
					Json properties = Json::array();
					for (const auto &property : extension->Properties)
						properties.push_back(EncodeSchemaScalarPropertyMetadata(
							property.Name, property.CanonicalName, property.Type,
							property.DefaultValue, property.Editable
						));
					encoded["Properties"] = std::move(properties);
				}
				definitions.push_back(std::move(encoded));
			}
			return definitions;
		}
	}

	std::string GetEditorSchema(const EditorCommand &Command, const DataModel *World) {
		const auto &Params = Command.Params;
		if (!HasOnlyFields(Params, {"SchemaDiscoveryVersion"}))
			return Command.Fail("MalformedRequest", "Invalid GetSchema fields");
		const auto Version = Params.contains("SchemaDiscoveryVersion")
			? JsonCodec::DecodeUnsigned32(Params["SchemaDiscoveryVersion"]) : std::optional<std::uint32_t>(6);
		if (!Version || (*Version != 6 && *Version != 7))
			return Command.Fail("UnsupportedCapabilityVersion", "Supported schema discovery versions are 6 and 7");
		if (!Command.Security.HasCapability(ScriptCapability::ReadDataModel))
			return Command.Fail("Unauthorized", "Schema access requires ReadDataModel");

		auto Classes = EncodeClasses(Command.Security, World);
		auto Definitions = EncodeDefinitions(Command.Security, World, *Version);
		Json NativeEnums = Json::object();
		if (*Version >= 7) {
			for (const auto &[Name, Type] : Enums::GetEnums()) {
				auto &Items = NativeEnums[std::string(Name)] = Json::array();
				for (const auto &Item : Type->Items)
					Items.push_back({{"Name", Item.Name}, {"Value", Item.Value}});
			}
		}
		Json Result = Json::object();
		Result["SchemaDiscoveryVersion"] = *Version;
		Result["NativeEnums"] = std::move(NativeEnums);
		Result["RegistryGeneration"] = GetRuntimeSchemaLifecycle().GetActiveGeneration();
		Result["Definitions"] = std::move(Definitions);
		Result["Classes"] = std::move(Classes);
		return Command.Reply(std::move(Result));
	}
}
