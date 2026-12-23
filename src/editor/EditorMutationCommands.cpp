// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorMutationCommands.hpp"

#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/LuaSourceContainer.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/WireCodec.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace gargantuan::editor_detail {
	ObjectEdit GetObjectEdit(std::string_view Method) {
		if (Method == "SetProperty") return ObjectEdit::Property;
		if (Method == "SetPropertyBatch") return ObjectEdit::PropertyBatch;
		if (Method == "SetTransform") return ObjectEdit::Transform;
		if (Method == "SetAttribute") return ObjectEdit::Attribute;
		if (Method == "SetScriptSource") return ObjectEdit::ScriptSource;
		if (Method == "SetExtensionProperty") return ObjectEdit::Extension;
		if (Method == "SetCustomProperty") return ObjectEdit::Custom;
		if (Method == "AddTag" || Method == "RemoveTag") return ObjectEdit::Tag;
		if (Method == "CreateInstance" || Method == "DestroyInstance" ||
			Method == "DuplicateInstance" || Method == "ReparentInstance") return ObjectEdit::Structure;
		return ObjectEdit::None;
	}

	namespace {
		struct ObjectWriter final {
			ObjectEdit Edit;
			const EditorAuthoring &Authoring;
			const EditorCommand &Command = Authoring.Command;
			const Json &Params = Command.Params;
			const std::shared_ptr<DataModel> &World = Authoring.World;

			[[nodiscard]] std::shared_ptr<Instance> InProject(WireObjectId Id) const {
				auto Target = ObjectRegistry::Get().Lookup(Id.ToObjectId());
				if (!Target || Target->GetReplicationScopeId() != World->GetObjectId()) return {};
				return Target;
			}

			[[nodiscard]] std::string Reply(MutationResult Mutation) const {
				if (!Mutation.Succeeded())
					return Command.Fail(MutationStatusName(Mutation.Status), std::move(Mutation.Message));
				Json Result{{"Status", MutationStatusName(Mutation.Status)}, {"Message", std::move(Mutation.Message)}};
				if (Edit == ObjectEdit::Structure)
					Result["AuthoritativeRevision"] = World->GetAuthoritativeRevision();
				if (Mutation.Object)
					Result["Object"] = JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(*Mutation.Object));
				return Command.Reply(std::move(Result));
			}

			[[nodiscard]] std::string ScriptSource() const;
			[[nodiscard]] std::string Transform() const;
			[[nodiscard]] std::string NativeProperty() const;
			[[nodiscard]] std::string Attribute() const;
			[[nodiscard]] std::string ReflectedProperty() const;
			[[nodiscard]] std::string Create() const;
			[[nodiscard]] std::string Structure() const;
			[[nodiscard]] std::string Tag() const;
		};

		std::string ObjectWriter::ScriptSource() const {
			if (!HasOnlyFields(Params, {"Object", "ExpectedSourceVersion", "ExpectedRevision", "Source", "TransactionId"}) ||
				!Params.contains("Object") || !Params.contains("ExpectedSourceVersion") ||
				!Params["ExpectedSourceVersion"].is_number_unsigned() ||
				!Params.contains("Source") || !Params["Source"].is_string())
				return Command.Fail("MalformedRequest", "SetScriptSource fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			const auto EncodedVersion = Params["ExpectedSourceVersion"].get<std::uint64_t>();
			const auto &Source = Params["Source"].get_ref<const std::string &>();
			if (!Object || EncodedVersion == 0 || EncodedVersion > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
				return Command.Fail("MalformedRequest", "ObjectId or expected source version is invalid");
			try {
				ValidateProtocolString(Source, MaximumScriptSourceBytes, "Script source");
			} catch (const std::invalid_argument &Error) {
				return Command.Fail("InvalidSource", Error.what());
			}
			auto Target = InProject(*Object);
			if (!Target)
				return Command.Fail("StaleObject", "Script identity is not live in the open project");
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict", "The authoritative project revision changed before script mutation");
			auto ScriptValue = std::dynamic_pointer_cast<LuaSourceContainer>(Target);
			if (!ScriptValue)
				return Command.Fail("NotScript", "Object is not a supported script");
			auto Mutation = Authoring.Gateway.Apply(UpdateScriptSourceCommand{
				Object->ToObjectId(), static_cast<int>(EncodedVersion), Source
			}, Authoring.Authority());
			if (!Mutation.Succeeded())
				return Command.Fail(MutationStatusName(Mutation.Status), std::move(Mutation.Message));
			return Command.Reply({
				{"Status", MutationStatusName(Mutation.Status)},
				{"Object", JsonCodec::EncodeObjectId(*Object)},
				{"SourceVersion", ScriptValue->GetSourceVersion()},
				{"AuthoritativeRevision", World->GetAuthoritativeRevision()},
			});
		}

		std::string ObjectWriter::Transform() const {
			if (!HasOnlyFields(Params, {"Object", "CFrame", "Size", "TransactionId", "ExpectedRevision"}) ||
				!Params.contains("Object") ||
				(!Params.contains("CFrame") && !Params.contains("Size")))
				return Command.Fail("MalformedRequest", "SetTransform fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			if (!Object)
				return Command.Fail("MalformedRequest", "SetTransform Object is invalid");
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict", "The authoritative project revision changed before transform mutation");
			auto Target = InProject(*Object);
			if (!Target)
				return Command.Fail("StaleObject", "Object is not live in the open project");
			if (!std::dynamic_pointer_cast<BasePart>(Target))
				return Command.Fail("InvalidClass", "SetTransform requires a BasePart target");
			std::vector<WirePropertyMutation> Properties;
			Properties.reserve(Params.contains("CFrame") && Params.contains("Size") ? 2 : 1);
			if (Params.contains("CFrame")) {
				auto Value = JsonCodec::DecodeWireValue(Params["CFrame"]);
				if (!Value || !std::holds_alternative<WireCFrame>(*Value))
					return Command.Fail("MalformedRequest", "SetTransform CFrame is invalid");
				Properties.push_back({"CFrame", std::move(*Value)});
			}
			if (Params.contains("Size")) {
				auto Value = JsonCodec::DecodeWireValue(Params["Size"]);
				if (!Value || !std::holds_alternative<WireVector3>(*Value))
					return Command.Fail("MalformedRequest", "SetTransform Size is invalid");
				const auto &Size = std::get<WireVector3>(*Value);
				if (!std::isfinite(Size.X) || !std::isfinite(Size.Y) || !std::isfinite(Size.Z) ||
					Size.X < 0.01f || Size.Y < 0.01f || Size.Z < 0.01f)
					return Command.Fail("ValidationFailed", "SetTransform Size must be finite and at least 0.01 on every axis");
				Properties.push_back({"Size", std::move(*Value)});
			}
			return Reply(Authoring.Gateway.Apply(UpdateWirePropertiesCommand{
				Object->ToObjectId(), std::move(Properties)
			}, Authoring.Authority()));
		}

		std::string ObjectWriter::NativeProperty() const {
			if (!HasOnlyFields(Params, {
					"Object", "ClassSchemaId", "ClassDefinitionVersion", "DeclaringClassSchemaId",
					"DeclaringDefinitionVersion", "Property", "Value", "TransactionId", "ExpectedRevision"
				}) ||
				!Params.contains("Object") || !Params.contains("Property") ||
				!Params["Property"].is_string() || Params["Property"].get_ref<const std::string &>().empty() ||
				Params["Property"].get_ref<const std::string &>().size() > 256 || !Params.contains("Value"))
				return Command.Fail("MalformedRequest", "SetProperty fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			auto Value = JsonCodec::DecodeWireValue(Params["Value"]);
			if (!Object || !Value)
				return Command.Fail("MalformedRequest", "SetProperty Object or WireValue is invalid");
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict", "The authoritative project revision changed before property mutation");
			auto Target = InProject(*Object);
			if (!Target)
				return Command.Fail("StaleObject", "Object is not live in the open project");
			const auto &PropertyName = Params["Property"].get_ref<const std::string &>();
			if (PropertyName == "Source" && std::dynamic_pointer_cast<LuaSourceContainer>(Target))
				return Command.Fail("Unauthorized", "Script source requires the dedicated source-authoring operation");
			const bool SemanticRequest = Params.contains("ClassSchemaId") ||
				Params.contains("ClassDefinitionVersion") || Params.contains("DeclaringClassSchemaId") ||
				Params.contains("DeclaringDefinitionVersion");
			if (!SemanticRequest && PropertyName != "Name")
				return Command.Fail("StaleSchema", "Native property editing requires exact class and declaring-schema identity");
			if (SemanticRequest) {
				if (!Params.contains("ClassSchemaId") || !Params.contains("ClassDefinitionVersion") ||
					!Params.contains("DeclaringClassSchemaId") || !Params.contains("DeclaringDefinitionVersion") ||
					!Params["ClassSchemaId"].is_string() || !Params["DeclaringClassSchemaId"].is_string())
					return Command.Fail("MalformedRequest", "SetProperty semantic identity fields are incomplete");
				auto ClassId = SchemaId::Parse(Params["ClassSchemaId"].get_ref<const std::string &>());
				auto DeclaringId = SchemaId::Parse(Params["DeclaringClassSchemaId"].get_ref<const std::string &>());
				auto ClassVersion = JsonCodec::DecodeUnsigned32(Params["ClassDefinitionVersion"]);
				auto DeclaringVersion = JsonCodec::DecodeUnsigned32(Params["DeclaringDefinitionVersion"]);
				auto *TargetClass = InstanceClassRegistry::GetDefinition(Target.get());
				auto *Property = Target->FindProperty(PropertyName);
				if (!ClassId || !DeclaringId || !ClassVersion || !DeclaringVersion ||
					*ClassVersion == 0 || *DeclaringVersion == 0 || !TargetClass || !Property ||
					TargetClass->Id != *ClassId || TargetClass->DefinitionVersion != *ClassVersion ||
					Property->DeclaringSchemaId != *DeclaringId ||
					Property->DeclaringDefinitionVersion != *DeclaringVersion)
					return Command.Fail("StaleSchema", "SetProperty schema identity or version is incompatible");
			}
			return Reply(Authoring.Gateway.Apply(UpdateWirePropertyCommand{
				Object->ToObjectId(), PropertyName, std::move(*Value)
			}, Authoring.Authority()));
		}

		std::string ObjectWriter::Attribute() const {
			if (!HasOnlyFields(Params, {"Object", "Attribute", "Value", "TransactionId", "ExpectedRevision"}) ||
				!Params.contains("Object") || !Params.contains("Attribute") ||
				!Params["Attribute"].is_string() || !Params.contains("Value"))
				return Command.Fail("MalformedRequest", "SetAttribute fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			auto Value = JsonCodec::DecodeWireValue(Params["Value"]);
			if (!Object || !Value)
				return Command.Fail("MalformedRequest", "SetAttribute Object or WireValue is invalid");
			auto Target = InProject(*Object);
			if (!Target)
				return Command.Fail("StaleObject", "Object is not live in the open project");
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict",
					"The authoritative project revision changed before attribute mutation");
			std::optional<WireValue> AttributeValue = std::move(*Value);
			if (std::holds_alternative<std::monostate>(*AttributeValue)) AttributeValue.reset();
			return Reply(Authoring.Gateway.Apply(UpdateAttributeCommand{
				Object->ToObjectId(), Params["Attribute"].get<std::string>(), std::move(AttributeValue)
			}, Authoring.Authority()));
		}

		std::string ObjectWriter::ReflectedProperty() const {
			const bool Custom = Edit == ObjectEdit::Custom;
			const char *IdField = Custom ? "DeclaringClassSchemaId" : "ExtensionSchemaId";
			if (!HasOnlyFields(Params, {
					"Object", IdField, "DefinitionVersion", "Property", "Value", "TransactionId", "ExpectedRevision"
				}) || !Params.contains("Object") || !Params.contains(IdField) ||
				!Params[IdField].is_string() || !Params.contains("DefinitionVersion") ||
				!Params["DefinitionVersion"].is_number_unsigned() || !Params.contains("Property") ||
				!Params["Property"].is_string() || !Params.contains("Value"))
				return Command.Fail("MalformedRequest", std::string(Command.Method) + " fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			const auto &EncodedId = Params[IdField].get_ref<const std::string &>();
			auto Id = SchemaId::Parse(EncodedId);
			auto Value = JsonCodec::DecodeWireValue(Params["Value"]);
			if (!Object || !Id || Id->ToString() != EncodedId || !Value)
				return Command.Fail("MalformedRequest", std::string(Command.Method) + " identity or value is invalid");
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict", Custom ?
					"The authoritative project revision changed before custom property mutation" :
					"The authoritative project revision changed before extension mutation");
			auto Target = InProject(*Object);
			if (!Target) return Command.Fail("StaleObject", "Object is not live in the open project");
			auto Version = JsonCodec::DecodeUnsigned32(Params["DefinitionVersion"]);
			if (!Version || *Version == 0)
				return Command.Fail("MalformedRequest", "DefinitionVersion is outside the supported range");

			const auto &Schema = GetActiveRuntimeSchemaRegistry();
			const auto &Name = Params["Property"].get_ref<const std::string &>();
			SchemaExtensionPropertyType Type;
			if (Custom) {
				const auto *Declaring = Schema.FindClassById(*Id);
				const auto *Property = Schema.FindCustomClassProperty(*Id, Name);
				const auto *TargetClass = InstanceClassRegistry::GetDefinition(Target.get());
				if (!Declaring || Declaring->ConstructionKind != SchemaClassConstructionKind::CustomData ||
					Declaring->DefinitionVersion != *Version || !Property || !Property->Editable || !TargetClass ||
					!Schema.IsClassDerivedFrom(TargetClass->Id, *Id))
					return Command.Fail("InvalidProperty", "Custom property identity is missing, incompatible, or not editable");
				Type = Property->Type;
			} else {
				const auto *Extension = Schema.FindExtensionById(*Id);
				const auto *Property = Schema.FindExtensionProperty(*Id, Name);
				if (!Extension || Extension->DefinitionVersion != *Version || !Property || !Property->Editable)
					return Command.Fail("InvalidProperty", "Extension property identity is missing, incompatible, or not editable");
				Type = Property->Type;
			}
			try {
				(void)ValidateSchemaExtensionPropertyValue(Type, *Value);
			} catch (const std::exception &Error) {
				return Command.Fail("ValidationFailed", Error.what());
			}
			if (!Custom)
				return Reply(Authoring.Gateway.Apply(UpdateExtensionPropertyCommand{
					Object->ToObjectId(), *Id, *Version, Name, std::move(*Value)
				}, Authoring.Authority()));
			auto Native = DecodeNativeWireValue(*Value);
			if (!Native)
				return Command.Fail("UnsupportedValue", "Custom property has no native mutation representation");
			return Reply(Authoring.Gateway.Apply(UpdatePropertyCommand{
				Object->ToObjectId(), Name, std::move(*Native)
			}, Authoring.Authority()));
		}

		std::string ObjectWriter::Create() const {
			if (!HasOnlyFields(Params, {"ClassSchemaId", "DefinitionVersion", "Parent", "Name",
					"InitialProperties", "InitialSource", "TransactionId", "ExpectedRevision"}) ||
				!Params.contains("ClassSchemaId") || !Params["ClassSchemaId"].is_string() ||
				!Params.contains("DefinitionVersion") || !Params["DefinitionVersion"].is_number_unsigned() ||
				!Params.contains("Parent") || (Params.contains("Name") && !Params["Name"].is_string()))
				return Command.Fail("MalformedRequest", "CreateInstance fields are invalid");
			const auto &EncodedId = Params["ClassSchemaId"].get_ref<const std::string &>();
			auto ClassId = SchemaId::Parse(EncodedId);
			auto Version = JsonCodec::DecodeUnsigned32(Params["DefinitionVersion"]);
			auto Parent = JsonCodec::DecodeObjectId(Params["Parent"]);
			if (!ClassId || ClassId->ToString() != EncodedId || !Version || *Version == 0 || !Parent)
				return Command.Fail("MalformedRequest", "CreateInstance identity is invalid");
			std::optional<std::string> Name;
			if (Params.contains("Name")) Name = Params["Name"].get<std::string>();
			std::optional<std::string> InitialSource;
			if (Params.contains("InitialSource")) {
				if (!Params["InitialSource"].is_string())
					return Command.Fail("MalformedRequest", "CreateInstance InitialSource must be a string");
				InitialSource = Params["InitialSource"].get<std::string>();
				try {
					ValidateProtocolString(*InitialSource, MaximumScriptSourceBytes, "Initial script source");
				} catch (const std::invalid_argument &Error) {
					return Command.Fail("InvalidSource", Error.what());
				}
			}
			std::vector<InitialPropertyMutation> InitialProperties;
			if (Params.contains("InitialProperties")) {
				if (!Params["InitialProperties"].is_array() ||
					Params["InitialProperties"].size() > MaximumCreateInitialProperties)
					return Command.Fail("ResourceLimit", "Create initial-property count exceeds its bound");
				InitialProperties.reserve(Params["InitialProperties"].size());
				for (const auto &Initial : Params["InitialProperties"]) {
					if (!Initial.is_object() || !HasOnlyFields(Initial, {
							"DeclaringClassSchemaId", "DeclaringDefinitionVersion", "Property", "Value"
						}) || !Initial.contains("DeclaringClassSchemaId") ||
						!Initial["DeclaringClassSchemaId"].is_string() ||
						!Initial.contains("DeclaringDefinitionVersion") ||
						!Initial.contains("Property") || !Initial["Property"].is_string() ||
						Initial["Property"].get_ref<const std::string &>().empty() ||
						Initial["Property"].get_ref<const std::string &>().size() > 256 ||
						!Initial.contains("Value"))
						return Command.Fail("MalformedRequest", "Create initial property is malformed");
					const auto &EncodedDeclaring = Initial["DeclaringClassSchemaId"].get_ref<const std::string &>();
					auto Declaring = SchemaId::Parse(EncodedDeclaring);
					auto DeclaringVersion = JsonCodec::DecodeUnsigned32(Initial["DeclaringDefinitionVersion"]);
					auto Value = JsonCodec::DecodeWireValue(Initial["Value"]);
					if (!Declaring || Declaring->ToString() != EncodedDeclaring || !DeclaringVersion ||
						*DeclaringVersion == 0 || !Value)
						return Command.Fail("MalformedRequest", "Create initial property identity or value is invalid");
					InitialProperties.push_back({
						*Declaring,
						*DeclaringVersion,
						Initial["Property"].get<std::string>(),
						std::move(*Value),
					});
				}
			}
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict", "The authoritative project revision changed before create");
			return Reply(Authoring.Gateway.Apply(CreateObjectCommand{
				*ClassId, *Version, Parent->ToObjectId(), std::move(Name), std::move(InitialProperties),
				std::move(InitialSource)
			}, Authoring.Authority()));
		}

		std::string ObjectWriter::Structure() const {
			if (Command.Method == "CreateInstance") return Create();
			const bool Reparent = Command.Method == "ReparentInstance";
			const bool ValidFields = Reparent
				? HasOnlyFields(Params, {"Object", "Parent", "TransactionId", "ExpectedRevision"})
				: HasOnlyFields(Params, {"Object", "TransactionId", "ExpectedRevision"});
			if (!ValidFields || !Params.contains("Object") || (Reparent && !Params.contains("Parent")))
				return Command.Fail("MalformedRequest", "Structural identity fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			auto Parent = Reparent ? JsonCodec::DecodeObjectId(Params["Parent"]) : std::optional<WireObjectId>{};
			if (!Object || (Reparent && !Parent))
				return Command.Fail("MalformedRequest", "Structural ObjectId is invalid");
			if (Command.ConflictsWith(*World))
				return Command.Fail("Conflict", "The authoritative project revision changed before structural mutation");
			if (Command.Method == "DestroyInstance")
				return Reply(Authoring.Gateway.Apply(DestroyObjectCommand{Object->ToObjectId()}, Authoring.Authority()));
			if (Command.Method == "DuplicateInstance")
				return Reply(Authoring.Gateway.Apply(DuplicateObjectCommand{Object->ToObjectId()}, Authoring.Authority()));
			return Reply(Authoring.Gateway.Apply(ReparentObjectCommand{
				Object->ToObjectId(), Parent->ToObjectId()
			}, Authoring.Authority()));
		}

		std::string ObjectWriter::Tag() const {
			if (!HasOnlyFields(Params, {"Object", "Tag", "TransactionId"}) || !Params.contains("Object") ||
				!Params.contains("Tag") || !Params["Tag"].is_string())
				return Command.Fail("MalformedRequest", "Tag mutation fields are invalid");
			auto Object = JsonCodec::DecodeObjectId(Params["Object"]);
			if (!Object)
				return Command.Fail("MalformedRequest", "Tag mutation Object is invalid");
			auto Target = InProject(*Object);
			if (!Target)
				return Command.Fail("StaleObject", "Object is not live in the open project");
			const auto &Name = Params["Tag"].get_ref<const std::string &>();
			if (Command.Method == "AddTag")
				return Reply(Authoring.Gateway.Apply(AddTagCommand{
					Object->ToObjectId(), Name, World->GetObjectId()
				}, Authoring.Authority()));
			return Reply(Authoring.Gateway.Apply(RemoveTagCommand{
				Object->ToObjectId(), Name, World->GetObjectId()
			}, Authoring.Authority()));
		}
	}

	std::string HandleObjectEdit(ObjectEdit Edit, const EditorAuthoring &Authoring, bool HasSnapshot) {
		const auto &Command = Authoring.Command;
		// Script authoring also requires EditorCommands, checked before the
		// project gate. Preserve the method-specific protocol diagnostics.
		if (!Command.Security.HasCapability(ScriptCapability::MutateDataModel)) {
			if (Edit == ObjectEdit::Structure)
				return Command.Fail("Unauthorized", "Structural editing requires MutateDataModel");
			if (Edit == ObjectEdit::Tag)
				return Command.Fail("Unauthorized", "Tag mutation requires MutateDataModel");
			return Command.Fail("Unauthorized", std::string(Command.Method) + " requires MutateDataModel");
		}
		if (!HasSnapshot) return Command.Fail("SnapshotRequired", "GetSnapshot must establish a cursor");
		const ObjectWriter Writer{Edit, Authoring};
		switch (Edit) {
			case ObjectEdit::ScriptSource: return Writer.ScriptSource();
			case ObjectEdit::Property: return Writer.NativeProperty();
			case ObjectEdit::Transform: return Writer.Transform();
			case ObjectEdit::Attribute: return Writer.Attribute();
			case ObjectEdit::Extension:
			case ObjectEdit::Custom: return Writer.ReflectedProperty();
			case ObjectEdit::Structure: return Writer.Structure();
			case ObjectEdit::Tag: return Writer.Tag();
			case ObjectEdit::PropertyBatch:
			case ObjectEdit::None: break;
		}
		return Command.Fail("UnknownMethod", "EditorHost method is not supported");
	}
}
