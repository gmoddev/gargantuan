// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorMutationCommands.hpp"

#include "editor/EditorSchemaDiscovery.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/editor/EditorHost.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "runtime/PreparedPropertyCommit.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>
#include <vector>

namespace gargantuan::editor_detail {
	namespace {
		// Reserve and encode everything fallible before Apply. Fixed-width JSON
		// number slots use trailing whitespace, so completing a committed response
		// needs neither allocation nor a JSON tree (including its allocating cleanup).
		struct PropertyBatchResponse {
			std::string Encoded;
			std::array<std::size_t, 5> Offsets{};
			explicit PropertyBatchResponse(const Json &RequestId) {
				Encoded = "{\"Version\":1,\"RequestId\":" + RequestId.dump() + ",\"Ok\":true,\"Result\":{";
				constexpr std::array Names{"StartingRevision", "ResultingRevision", "ChangedWriteCount",
					"TransactionId", "NotificationFailures"};
				for (std::size_t Index = 0; Index < Names.size(); ++Index) {
					if (Index != 0) Encoded += ',';
					Encoded += '"';
					Encoded += Names[Index];
					Encoded += "\":";
					Offsets[Index] = Encoded.size();
					Encoded.append(22, ' '); // uint64 plus optional string quotes
				}
				Encoded += "}}";
			}
			void Complete(const PreparedPropertyResult &Result) noexcept {
				const std::array<std::uint64_t, 5> Values{Result.StartingRevision, Result.ResultingRevision,
					Result.ChangedWrites, Result.HistoryId.Value, Result.NotificationFailures};
				for (std::size_t Index = 0; Index < Values.size(); ++Index) {
					auto *Slot = Encoded.data() + Offsets[Index];
					if (Index == 3 && Values[Index] == 0) {
						std::copy_n("null", 4, Slot);
						continue;
					}
					if (Index == 3) *Slot++ = '"';
					const auto Converted = std::to_chars(Slot, Slot + 20, Values[Index]);
					if (Index == 3) *Converted.ptr = '"';
				}
			}
		};
	}

	std::string HandlePropertyBatch(
		const EditorCommand &Command, DataModel *World, bool HasSnapshot, std::uint64_t TeamAuthor, Json &Message
	) {
		const auto &Params = Command.Params;
		if (!Command.Security.HasCapability(ScriptCapability::MutateDataModel))
			return Command.Fail("Unauthorized", "SetPropertyBatch requires MutateDataModel");
		if (!World) return Command.Fail("ProjectRequired", "OpenProject must succeed first");
		if (!HasOnlyFields(Params, {"PropertyBatchVersion", "Scope", "ExpectedRevision", "Writes"}) ||
			!Params.contains("PropertyBatchVersion") || !Params.contains("Scope") ||
			!Command.ExpectedRevision || !Params.contains("Writes") || !Params["Writes"].is_array())
			return Command.Fail("MalformedRequest", "SetPropertyBatch requires version, scope, revision, and writes");
		const auto Version = JsonCodec::DecodeUnsigned32(Params["PropertyBatchVersion"]);
		if (!Version || *Version != EditorHostPropertyBatchVersion)
			return Command.Fail("UnsupportedCapabilityVersion", "PropertyBatchVersion is not supported");
		const auto Scope = JsonCodec::DecodeObjectId(Params["Scope"]);
		if (!Scope) return Command.Fail("MalformedRequest", "Scope must be a canonical ObjectId");
		if (Scope->ToObjectId() != World->GetObjectId())
			return Command.Fail("StaleProject", "Scope does not identify the current project instance");
		if (!HasSnapshot) return Command.Fail("SnapshotRequired", "GetSnapshot must establish a cursor");
		if (Command.ConflictsWith(*World)) return Command.Fail("Conflict", "The authoritative project revision changed");
		if (World->Transactions.GetOpenCount() != 0)
			return Command.Fail("TransactionOpen", "Commit the open authoring transaction before a property batch");
		const auto &EncodedWrites = Params["Writes"];
		if (EncodedWrites.empty()) return Command.Fail("MalformedRequest", "Writes must not be empty");
		if (EncodedWrites.size() > MaximumPreparedPropertyWrites)
			return Command.Fail("ResourceLimit", "Writes exceeds the 256-write limit");
		std::vector<PreparedPropertyWrite> Writes;
		Writes.reserve(EncodedWrites.size());
		for (const auto &Encoded : EncodedWrites) {
			if (!HasOnlyFields(Encoded, {"Object", "DeclaringClassSchemaId", "DeclaringDefinitionVersion", "Property", "Value"}) ||
				!Encoded.contains("Object") || !Encoded.contains("DeclaringClassSchemaId") ||
				!Encoded["DeclaringClassSchemaId"].is_string() || !Encoded.contains("DeclaringDefinitionVersion") ||
				!Encoded.contains("Property") || !Encoded["Property"].is_string() || !Encoded.contains("Value"))
				return Command.Fail("MalformedRequest", "A batch write has invalid fields");
			const auto &Name = Encoded["Property"].get_ref<const std::string &>();
			const auto &SchemaText = Encoded["DeclaringClassSchemaId"].get_ref<const std::string &>();
			if (Name.empty() || Name.size() > MaximumProtocolIdentifierBytes || SchemaText.size() != 32)
				return Command.Fail("MalformedRequest", "A property or schema identifier has invalid length");
			const auto Object = JsonCodec::DecodeObjectId(Encoded["Object"]);
			const auto Schema = SchemaId::Parse(SchemaText);
			const auto DefinitionVersion = JsonCodec::DecodeUnsigned32(Encoded["DeclaringDefinitionVersion"]);
			if (!Object || !Schema || !DefinitionVersion || *DefinitionVersion == 0)
				return Command.Fail("MalformedRequest", "A batch write has invalid identity or version");
			for (const auto &Previous : Writes)
				if (Previous.Object == Object->ToObjectId() && Previous.PropertyName == Name)
					return Command.Fail("DuplicateWrite", "An object/property pair occurs more than once");
			auto Target = ObjectRegistry::Get().Lookup(Object->ToObjectId());
			if (!Target || Target->GetDestroyed() || Target->IsDestroying() ||
				Target->GetReplicationScopeId() != World->GetObjectId())
				return Command.Fail("StaleObject", "Object is not live in the current project instance");
			const auto *Property = Target->FindProperty(Name);
			if (!Property || Property->DeclaringSchemaId != *Schema ||
				Property->DeclaringDefinitionVersion != *DefinitionVersion)
				return Command.Fail("StaleSchema", "Property identity or declaring schema version is incompatible");
			if (!Property->Write || Property->WritePermission == Enums::Permission::Never)
				return Command.Fail("ReadOnly", "Property is read-only");
			if (!PreparedPropertyCommit::SupportsProperty(*Property))
				return Command.Fail("UnsupportedProperty", "Property does not support prepared atomic writes");
			if (!AtomicBatchWritable(*Property, Command.Security))
				return Command.Fail("Unauthorized", "Property access is not permitted");
			auto Value = JsonCodec::DecodeWireValue(Encoded["Value"]);
			if (!Value) return Command.Fail("ValidationFailed", "WireValue is invalid");
			Writes.push_back({Object->ToObjectId(), *Schema, *DefinitionVersion, Name, std::move(*Value)});
		}
		PropertyBatchResponse Response(Command.RequestId);
		// Release the parsed tree while failures still precede mutation. No
		// references into Params or EncodedWrites are used after this point.
		Message = nullptr;
		const auto Result = PreparedPropertyCommit::Apply(*World, *Command.ExpectedRevision, Writes, Command.Security, TeamAuthor);
		if (Result.Status != MutationStatus::Success) {
			const auto *Code = Result.Status == MutationStatus::Conflict ? "Conflict" :
				Result.Status == MutationStatus::InvalidProperty ? "StaleSchema" : MutationStatusName(Result.Status);
			return Command.Fail(Code, "Prepared property batch was rejected without mutation");
		}
		Response.Complete(Result);
		return std::move(Response.Encoded);
	}
}
