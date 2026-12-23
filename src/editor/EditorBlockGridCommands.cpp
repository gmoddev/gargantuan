// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorBlockGridCommands.hpp"
#include "editor/BlockGridClipboardPreview.hpp"
#include "editor/EditorAuthoring.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/DataModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace gargantuan::editor_detail {
	namespace {
		std::optional<blockgrid::Cell> DecodeGridCell(const Json &Value, bool Endpoint = false) {
			if (!Value.is_array() || Value.size() != 3) return std::nullopt;
			std::array<int, 3> Coordinates{};
			for (unsigned I = 0; I < 3; ++I) {
				if (!Value[I].is_number_integer()) return std::nullopt;
				const auto Coordinate = Value[I].get<double>();
				if (Coordinate < -blockgrid::CoordinateLimit ||
					Coordinate > blockgrid::CoordinateLimit - (Endpoint ? 0 : 1))
					return std::nullopt;
				Coordinates[I] = static_cast<int>(Coordinate);
			}
			return blockgrid::Cell{Coordinates[0], Coordinates[1], Coordinates[2]};
		}

		MutationResult Submit(
			const EditorAuthoring &Authoring,
			const BlockGrid &Grid,
			const std::shared_ptr<blockgrid::EditRequest> &Request
		) {
			return Authoring.Gateway.Apply(
				SubmitBlockGridEditCommand{Grid.GetObjectId(), Authoring.World->GetObjectId(), Request},
				Authoring.Authority()
			);
		}

		std::string DefineBlock(const EditorAuthoring &Authoring, const std::shared_ptr<BlockGrid> &Grid) {
			const auto &World = Authoring.World;
			const auto &Command = Authoring.Command;
			const auto &Params = Command.Params;
			if (Command.ConflictsWith(*World))
				return Command.Fail("RevisionConflict", "The project changed before the definition edit");
			if (!HasOnlyFields(
					Params,
					{"Scope",
					 "Object",
					 "Definition",
					 "Shape",
					 "Color",
					 "Material",
					 "Mesh",
					 "Collision",
					 "TopMaterial",
					 "BottomMaterial",
					 "SideMaterial",
					 "FaceMaterials",
					 "FaceUV",
					 "Revision",
					 "ExpectedRevision",
					 "TransactionId"}
				) ||
				!Params.contains("Definition") || !Params["Definition"].is_string() || !Params.contains("Revision") ||
				!Params["Revision"].is_string() || !Params.contains("Shape") || !Params["Shape"].is_string() ||
				!Params.contains("Color") || !Params["Color"].is_array() || Params["Color"].size() != 3)
				return Command.Fail(
					"MalformedRequest", "Provide a project definition key, primitive shape, RGB color and grid revision"
				);
			static constexpr std::array<std::string_view, 5> Shapes{"Cube", "Slab", "Wedge", "Stairs", "Mesh"};
			const auto Found = std::ranges::find(Shapes, Params["Shape"].get_ref<const std::string &>());
			if (Found == Shapes.end()) return Command.Fail("InvalidGridRequest", "Unknown block shape");
			blockgrid::Definition Spec;
			Spec.Key = Params["Definition"].get<std::string>();
			Spec.Geometry = static_cast<blockgrid::Shape>(Found - Shapes.begin());
			auto Assets = std::make_shared<blockgrid::AssetBinding>();
			const auto ParseRole = [](const Json &Value) -> std::optional<std::string> {
				if (!Value.is_string()) return std::nullopt;
				std::string_view Text = Value.get_ref<const std::string &>();
				if (Text.starts_with("asset://")) Text.remove_prefix(8);
				const auto Id = AssetId::Parse(Text);
				return Id ? std::optional(Id->ToString()) : std::nullopt;
			};
			for (const auto &[Name, Slot] : std::array{
					 std::pair{"Material", &Assets->Material},
					 std::pair{"Mesh", &Assets->Mesh},
					 std::pair{"Collision", &Assets->Collision}
				 }) {
				if (!Params.contains(Name)) continue;
				const auto &Value = Params[Name];
				const auto Ref = ParseRole(Value);
				if (!Ref)
					return Command.Fail(
						"InvalidGridRequest", "Choose a project catalog asset for " + std::string(Name)
					);
				*Slot = *Ref;
			}
			constexpr std::array<std::string_view, 6> FaceNames{"Right", "Left", "Top", "Bottom", "Back", "Front"};
			for (const auto Name : {"TopMaterial", "BottomMaterial", "SideMaterial"}) {
				if (!Params.contains(Name)) continue;
				const auto Ref = ParseRole(Params[Name]);
				if (!Ref)
					return Command.Fail(
						"InvalidGridRequest", "Choose a project catalog material for " + std::string(Name)
					);
				for (unsigned Face = 0; Face < 6; ++Face)
					if ((Face == 2 && Name == std::string_view("TopMaterial")) ||
						(Face == 3 && Name == std::string_view("BottomMaterial")) ||
						(Face != 2 && Face != 3 && Name == std::string_view("SideMaterial")))
						Assets->FaceMaterials[Face] = *Ref;
			}
			for (const auto Name : {"FaceMaterials", "FaceUV"}) {
				if (!Params.contains(Name)) continue;
				const auto &Faces = Params[Name];
				if (!Faces.is_object() || !HasOnlyFields(Faces, {"Right", "Left", "Top", "Bottom", "Back", "Front"}))
					return Command.Fail("MalformedRequest", "Face settings require at most six named local faces");
				for (const auto &[FaceName, Value] : Faces.items()) {
					const auto Face = static_cast<unsigned>(
						std::ranges::find(FaceNames, std::string_view(FaceName)) - FaceNames.begin()
					);
					if (Name == std::string_view("FaceMaterials")) {
						const auto Ref = ParseRole(Value);
						if (!Ref)
							return Command.Fail(
								"InvalidGridRequest", "Choose a project catalog material for " + FaceName
							);
						Assets->FaceMaterials[Face] = *Ref;
					} else {
						if (!Value.is_object() || !HasOnlyFields(Value, {"QuarterTurns", "Scale"}))
							return Command.Fail("MalformedRequest", "Unknown face UV field");
						if (Value.contains("QuarterTurns")) {
							const auto &Turns = Value["QuarterTurns"];
							if (!Turns.is_number() || !std::isfinite(Turns.get<double>()) || Turns.get<double>() < 0 ||
								Turns.get<double>() > 3 || std::trunc(Turns.get<double>()) != Turns.get<double>())
								return Command.Fail(
									"InvalidGridRequest", "Face QuarterTurns must be an integer from 0 through 3"
								);
							Assets->FaceUV[Face].QuarterTurns = static_cast<std::uint8_t>(Turns.get<double>());
						}
						if (Value.contains("Scale")) {
							const auto &Scale = Value["Scale"];
							if (!Scale.is_number() || !std::isfinite(Scale.get<double>()) ||
								Scale.get<double>() < 1.0 / 16 || Scale.get<double>() > 16)
								return Command.Fail(
									"InvalidGridRequest", "Face Scale must be finite from 1/16 through 16"
								);
							Assets->FaceUV[Face].Scale = static_cast<float>(Scale.get<double>());
						}
					}
				}
			}
			if (!Assets->Mesh.empty() || !Assets->Material.empty() || !Assets->Collision.empty() ||
				Assets->HasFaceOverrides())
				Spec.Assets = Assets;
			if (Spec.Geometry == blockgrid::Shape::Mesh) Spec.CanCollide = !Assets->Collision.empty();
			for (unsigned Index = 0; Index < 3; ++Index) {
				const auto &Channel = Params["Color"][Index];
				if (!Channel.is_number_unsigned() || Channel.get<std::uint64_t>() > 255)
					return Command.Fail("InvalidGridRequest", "RGB channels must be integers from 0 through 255");
				Spec.Color[Index] = Channel.get<unsigned>() / 255.0f;
			}
			auto Request = std::make_shared<blockgrid::EditRequest>();
			Request->ExpectedRevision = Params["Revision"].get<std::string>();
			Request->Binding = blockgrid::BindingEdit{std::move(Spec), false};
			const auto Result = Submit(Authoring, *Grid, Request);
			if (!Result.Succeeded()) return Command.Fail(MutationStatusName(Result.Status), Result.Message);
			return Command.Reply({{"Revision", Grid->GetBlockRevision()}});
		}

		std::string ClipboardCommand(
			const EditorAuthoring &Authoring,
			const std::shared_ptr<BlockGrid> &Grid,
			blockgrid::Cell Cell,
			std::unique_ptr<GridClipboardState> &Clipboard
		) {
			const auto &World = Authoring.World;
			const auto &Command = Authoring.Command;
			const auto &Params = Command.Params;
			const auto Method = Command.Method;
			const bool Paste = Method == "PasteBlockGridRegion";
			try {
				if (Method == "CopyBlockGridRegion") {
					if (!HasOnlyFields(Params, {"Scope", "Object", "Cell", "MaxExclusive"}) ||
						!Params.contains("MaxExclusive"))
						return Command.Fail("MalformedRequest", "Copy requires a half-open source region");
					const auto End = DecodeGridCell(Params["MaxExclusive"], true);
					if (!End) return Command.Fail("InvalidGridRequest", "Invalid source end");
					auto Captured = GridClipboard::Capture(Grid->GetField(), {Cell, *End});
					if (!Clipboard) Clipboard = std::make_unique<GridClipboardState>();
					if (Clipboard->Serial == std::numeric_limits<std::uint64_t>::max())
						return Command.Fail("Limit", "Clipboard handles exhausted");
					Clipboard->Scope = World->GetObjectId();
					Clipboard->Captured = std::move(Captured);
					Clipboard->Shown.reset();
					return Command.Reply(
						{{"Clipboard", std::to_string(++Clipboard->Serial)},
						 {"Cells", Clipboard->Captured->Cells.size()}}
					);
				}
				if (!HasOnlyFields(
						Params,
						{"Scope",
						 "Object",
						 "Cell",
						 "QuarterTurns",
						 "Clipboard",
						 "Revision",
						 "ExpectedRevision",
						 "TransactionId"}
					) ||
					!Params.contains("Clipboard") || !Params["Clipboard"].is_string() ||
					!Params.contains("QuarterTurns") || !Params["QuarterTurns"].is_number_unsigned() ||
					Params["QuarterTurns"].get<std::uint64_t>() > 3)
					return Command.Fail(
						"MalformedRequest", "Provide the copied region and a quarter-turn from 0 through 3"
					);
				if (!Clipboard || !Clipboard->Captured || Clipboard->Scope != World->GetObjectId() ||
					Params["Clipboard"] != std::to_string(Clipboard->Serial))
					return Command.Fail("StaleClipboard", "Copy a region in the current project");
				const unsigned Turns = Params["QuarterTurns"].get<unsigned>();
				auto &Shown = Clipboard->Shown;
				if (Paste && (Command.ConflictsWith(*World) || !Shown || Shown->Target != Grid->GetObjectId() ||
							  Shown->Min != Cell || Shown->Turns != Turns || !Params.contains("Revision") ||
							  Params["Revision"] != Shown->Revision || Shown->Revision != Grid->GetBlockRevision() ||
							  Shown->Configuration != Grid->GetConfigurationRevision()))
					return Command.Fail("RevisionConflict", "Preview the current destination before pasting");
				if (!Grid->EnsureAssetBindings())
					return Command.Fail("InvalidGridRequest", "A destination definition asset is unavailable");
				auto Request = Clipboard->Captured->Plan(*Grid, Cell, Turns);
				if (Paste) {
					const auto Result = Submit(Authoring, *Grid, Request);
					if (!Result.Succeeded()) return Command.Fail(MutationStatusName(Result.Status), Result.Message);
					Shown.reset();
					return Command.Reply({{"Revision", Grid->GetBlockRevision()}});
				}
				auto Preview = DescribePaste(*Grid, *Request);
				Shown = GridClipboardState::Preview{
					Grid->GetObjectId(), Cell, Turns, Grid->GetBlockRevision(), Grid->GetConfigurationRevision()
				};
				Preview["Revision"] = Shown->Revision;
				return Command.Reply(std::move(Preview));
			} catch (const std::exception &Error) {
				return Command.Fail("InvalidGridRequest", Error.what());
			}
		}
	}

	std::string
	HandleBlockGridCommand(const EditorAuthoring &Authoring, std::unique_ptr<GridClipboardState> &Clipboard) {
		const auto &World = Authoring.World;
		const auto &Command = Authoring.Command;
		const auto &Params = Command.Params;
		const auto Method = Command.Method;
		const bool Define = Method == "DefineBlockGridBlock";
		const bool Palette = Method == "ReadBlockGridPalette";
		const bool Paste = Method == "PasteBlockGridRegion";
		const bool Edit = Method == "EditBlockGridRegion" || Paste || Define;
		if (Command.Security.Domain != ScriptExecutionDomain::Studio ||
			!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel) ||
			(Edit && !Command.Security.HasCapability(ScriptCapability::MutateDataModel)))
			return Command.Fail("Unauthorized", "BlockGrid authoring requires Studio capabilities");
		if (!Params.contains("Scope") || !Params.contains("Object") ||
			(!Define && !Palette && !Params.contains("Cell")))
			return Command.Fail("MalformedRequest", "A scoped grid identity and integer Cell are required");
		const auto Scope = JsonCodec::DecodeObjectId(Params["Scope"]);
		const auto Id = JsonCodec::DecodeObjectId(Params["Object"]);
		if (!Id || !Scope || Scope->ToObjectId() != World->GetObjectId())
			return Command.Fail("InvalidGridRequest", "The scope, grid identity or cell is invalid");
		auto Grid = std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(Id->ToObjectId()));
		if (!Grid || Grid->GetDataModel() != World || Grid->IsDestroying() || Grid->GetDestroyed())
			return Command.Fail("StaleObject", "The selected BlockGrid is unavailable in this project");
		if (Palette) {
			if (!HasOnlyFields(Params, {"Scope", "Object"}))
				return Command.Fail("MalformedRequest", "Unknown palette field");
			Json Keys = Json::array();
			const auto &Field = Grid->GetField();
			for (std::uint16_t Index = blockgrid::Stone; Index <= blockgrid::Brick + Field.GetDefinitionCount();
				 ++Index)
				Keys.push_back(Field.GetDefinition(Index).Key);
			return Command.Reply({{"Revision", Grid->GetBlockRevision()}, {"Definitions", std::move(Keys)}});
		}
		if (Define) return DefineBlock(Authoring, Grid);
		const auto Cell = DecodeGridCell(Params["Cell"]);
		if (!Cell) return Command.Fail("InvalidGridRequest", "Expected integer grid coordinates");
		if (Method == "CopyBlockGridRegion" || Method == "PreviewBlockGridPaste" || Paste)
			return ClipboardCommand(Authoring, Grid, *Cell, Clipboard);

		if (Edit) {
			if (Command.ConflictsWith(*World))
				return Command.Fail("RevisionConflict", "The project changed before the grid edit");
			if (!HasOnlyFields(
					Params,
					{"Scope",
					 "Object",
					 "Cell",
					 "MaxExclusive",
					 "Definition",
					 "Orientation",
					 "Revision",
					 "TransactionId",
					 "ExpectedRevision"}
				) ||
				!Params.contains("MaxExclusive") || !Params.contains("Definition") ||
				!Params["Definition"].is_string() || !Params.contains("Revision") || !Params["Revision"].is_string())
				return Command.Fail("MalformedRequest", "Grid edits require MaxExclusive, Definition and Revision");
			const auto Max = DecodeGridCell(Params["MaxExclusive"], true);
			const auto &Name = Params["Definition"].get_ref<const std::string &>();
			auto Definition = Name == "Air" ? std::optional(blockgrid::Air) : Grid->GetField().FindDefinitionId(Name);
			if (!Max || (!Definition && !Name.starts_with("material:")))
				return Command.Fail("InvalidGridRequest", "Invalid grid extent or block definition");
			int Rotation = 0;
			if (auto It = Params.find("Orientation"); It != Params.end()) {
				if (!It->is_number_integer() || It->get<double>() < 0 || It->get<double>() >= 24)
					return Command.Fail("InvalidGridRequest", "Orientation must be an integer from 0 through 23");
				Rotation = It->get<int>();
			}
			auto Request = std::make_shared<blockgrid::EditRequest>();
			Request->ExpectedRevision = Params["Revision"].get<std::string>();
			if (!Definition) {
				try {
					Request->Materials.push_back(Grid->ResolveMaterialAlias(Name));
				} catch (const std::exception &Error) {
					return Command.Fail("InvalidGridRequest", Error.what());
				}
				Definition = static_cast<std::uint16_t>(blockgrid::Brick + 1 + Grid->GetField().GetDefinitionCount());
			}
			Request->Writes.push_back({{*Cell, *Max}, {*Definition, static_cast<std::uint8_t>(Rotation)}});
			const auto Result = Submit(Authoring, *Grid, Request);
			if (!Result.Succeeded()) return Command.Fail(MutationStatusName(Result.Status), Result.Message);
		} else if (!HasOnlyFields(Params, {"Scope", "Object", "Cell"}))
			return Command.Fail("MalformedRequest", "Unknown cell read field");
		const auto Value = Grid->GetField().Get(*Cell);
		return Command.Reply(
			{{"Revision", Grid->GetBlockRevision()},
			 {"Definition",
			  Value.Definition == blockgrid::Air ? "Air" : Grid->GetField().GetDefinition(Value.Definition).Key},
			 {"Orientation", Value.Orientation}}
		);
	}
}
