// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "editor/EditorTerrainAuthoring.hpp"

#include "editor/EditorAuthoring.hpp"
#include "editor/EditorHostSchedule.hpp"
#include "gargantuan/Log.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/runtime/RuntimeMode.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "terrain/TerrainMutation.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <expected>
#include <utility>

namespace gargantuan::editor_detail {
	std::shared_ptr<const terrain::TerrainMaterialPalette> GetEditorTerrainPalette(
		const std::shared_ptr<DataModel> &Document) {
		const auto ExistingSpace = Document->FindService("Workspace");
		const auto ExistingAssets = Document->FindService("AssetService");
		const auto Space = ExistingSpace ? std::dynamic_pointer_cast<Workspace>(*ExistingSpace) : nullptr;
		const auto Assets = ExistingAssets ? std::dynamic_pointer_cast<AssetService>(*ExistingAssets) : nullptr;
		if (!Space || !Assets) return {};
		auto Palette = terrain::ResolveTerrainMaterialBindings(*Space, *Assets);
		if (!Palette) {
			const auto Status = terrain::GetEditStatusName(Palette.error());
			LOG_WARN(App, "[Terrain:Material] Using built-in edit tint because the project palette could not be resolved: %.*s",
				static_cast<int>(Status.size()), Status.data());
			return {};
		}
		return std::move(*Palette);
	}

	bool GetEditorTerrainMaterialBlending(const WorldRoot &Owner) {
		if (const auto Policy = Owner.GetVisualPolicy()) return Policy->Enabled && Policy->MaterialBlending;
		if (const auto Setting = Owner.GetAttributeValue("TerrainMaterialBlending"))
			if (const auto Enabled = std::get_if<bool>(&*Setting)) return *Enabled;
		return false;
	}

}

namespace gargantuan {
	using editor_detail::DecodeCanonicalDecimal;
	using editor_detail::DecodeVector3;
	using editor_detail::EditorAuthoring;
	using editor_detail::EditorCommand;
	using editor_detail::GetEditorTerrainPalette;
	using editor_detail::Json;
	using editor_detail::MutationStatusName;
	using JsonCodec::HasOnlyFields;

	void EditorHost::PumpTerrainAuthoring() {
		if (!TerrainAuthoring || !TerrainAuthoring->Pending || !World) return;
		auto &Pending = *TerrainAuthoring->Pending;
		const auto Space = Pending.Space.lock();
		const auto Owner = Space ? Space->GetOwnedTerrain() : nullptr;
		if (!Owner || SpatialRegion::FindAttachedWorld(*Space) != World) {
			if (Owner) (void)Space->CancelTerrainEdit(*Owner, Pending.Ticket);
			TerrainAuthoring.reset();
			return;
		}
		Space->PollTerrainWork();
		const auto Receipt = Space->GetTerrainTicket(Pending.Ticket);
		if (Receipt && Receipt->Status == "Pending") return;
		const auto &Field = Owner->GetField();
		const auto Revision = Field.GetRevision();
		if (Revision != Pending.StartingRevision) {
			World->AdvanceAuthoritativeRevision();
			if (Receipt && Receipt->Revision) {
				if (Pending.Patch) {
					auto &Patch = *Pending.Patch;
					std::size_t Changed = 0;
					for (const auto Original : Patch.Before) {
						const auto Value = Field.Read(Original.Point);
						if (!Value || *Value == Original.Value) continue;
						Patch.Before[Changed] = Original;
						Patch.After[Changed++] = {Original.Point, *Value};
					}
					Patch.Before.resize(Changed);
					Patch.After.resize(Changed);
					Patch.AtRevision = Revision;
					if (Changed) TerrainAuthoring->History = std::move(Patch);
					else TerrainAuthoring->History.reset();
				} else if (TerrainAuthoring->History) {
					TerrainAuthoring->History->AtRevision = Revision;
					TerrainAuthoring->History->Undone = Pending.Operation == TerrainAuthoringState::Action::Undo;
				}
				if (dynamic_cast<Workspace *>(Space.get())) DefaultViewportTerrain = Space->GetTerrainRenderState();
				Schedule->RequestViewport(std::chrono::steady_clock::now());
			} else {
				// A provider violation after the field commit still makes the scene dirty.
				TerrainAuthoring->History.reset();
			}
		}
		TerrainAuthoring->Pending.reset();
	}

	namespace {
		constexpr std::size_t MaximumTerrainBrushSamples = 4096;

		// A small albedo preview, independent of the current scene lighting. Only
		// read images referenced by the active resolved terrain palette.
		Json TerrainCards(const std::shared_ptr<DataModel> &World, const Json &Ids) {
			const auto Palette = GetEditorTerrainPalette(World);
			const auto Service = World->FindService("AssetService");
			const auto Assets = Service ? std::dynamic_pointer_cast<AssetService>(*Service) : nullptr;
			Json Result = Json::array();
			for (const auto &Number : Ids) {
				const auto Id = *JsonCodec::DecodeUnsigned32(Number);
				const auto Slot = Palette ? Palette->Find(Id) : std::uint8_t{};
				const auto &Tint = Slot ? Palette->GetTint(Slot) :
					terrain::TerrainSwatches[Id < terrain::TerrainSwatches.size() ? Id : 0];
				Json Card{{"Id", Id}, {"Bound", Slot != 0}, {"Tint", {Tint[0], Tint[1], Tint[2]}}};
				const auto Image = Slot ? Palette->GetBaseColorImage(Slot) : std::nullopt;
				if (Image && Assets) {
					const auto Record = Assets->GetAsset(AssetReference::FromAssetId(*Image).Value);
					const auto Source = Record && Record->Asset ? std::get_if<ImportedImage>(Record->Asset.get()) : nullptr;
					if (Source && Source->Pixels && Source->Width && Source->Height &&
						Source->Width <= 65536 && Source->Height <= 65536 &&
						Source->Pixels->size() == std::size_t{4} * Source->Width * Source->Height) {
						const auto Factor = Palette->GetMaterial(Slot).BaseColorFactor;
						constexpr auto Hex = "0123456789abcdef";
						std::string Rgb;
						Rgb.reserve(48 * 32 * 6);
						for (unsigned Y = 0; Y < 32; ++Y) for (unsigned X = 0; X < 48; ++X) {
							const auto U = (2 * X + 1) * Source->Width / 96;
							const auto V = (2 * Y + 1) * Source->Height / 64;
							const auto Offset = 4 * (std::size_t{V} * Source->Width + U);
							for (int C = 0; C < 3; ++C) {
								const auto Encoded = (*Source->Pixels)[Offset + C] / 255.f;
								const auto Linear = Encoded <= .04045f ? Encoded / 12.92f : std::pow((Encoded + .055f) / 1.055f, 2.4f);
								const auto Value = std::clamp(Linear * Factor[C], 0.f, 1.f);
								const auto Srgb = Value <= .0031308f ? Value * 12.92f : 1.055f * std::pow(Value, 1.f / 2.4f) - .055f;
								const auto Byte = static_cast<unsigned>(std::lround(Srgb * 255.f));
								Rgb += Hex[Byte >> 4]; Rgb += Hex[Byte & 15];
							}
						}
						Card["Rgb48x32"] = std::move(Rgb);
					}
				}
				Result.push_back(std::move(Card));
			}
			return Result;
		}

		struct EditorTerrainBrush {
			terrain::EditRequest Edit;
			terrain::SampleBox Bounds;
		};

		std::optional<std::size_t> CountTerrainBrushSamples(terrain::SampleBox Bounds) {
			std::size_t Count = 1;
			for (const auto Size : {Bounds.MaxExclusive.X - Bounds.Min.X, Bounds.MaxExclusive.Y - Bounds.Min.Y,
				Bounds.MaxExclusive.Z - Bounds.Min.Z}) {
				if (Size <= 0 || static_cast<std::uint64_t>(Size) > MaximumTerrainBrushSamples / Count)
					return std::nullopt;
				Count *= static_cast<std::size_t>(Size);
			}
			return Count;
		}

		std::optional<terrain::WorldPoint> DecodeTerrainWorldPoint(const Json &Value) {
			if (!Value.is_array() || Value.size() != 3) return std::nullopt;
			std::array<double, 3> Point;
			for (std::size_t Axis = 0; Axis < Point.size(); ++Axis) {
				if (!Value[Axis].is_number()) return std::nullopt;
				Point[Axis] = Value[Axis].get<double>();
				if (!std::isfinite(Point[Axis])) return std::nullopt;
			}
			return terrain::WorldPoint{Point[0], Point[1], Point[2]};
		}

		std::optional<terrain::SamplePoint> DecodeTerrainSamplePoint(const Json &Value) {
			if (!Value.is_array() || Value.size() != 3) return std::nullopt;
			std::array<std::int64_t, 3> Point;
			constexpr auto Bound = terrain::MaximumSampleCoordinate + 1;
			for (std::size_t Axis = 0; Axis < Point.size(); ++Axis) {
				if (!Value[Axis].is_number_integer()) return std::nullopt;
				const auto Component = Value[Axis].get<double>();
				if (Component < -Bound || Component > Bound) return std::nullopt;
				Point[Axis] = Value[Axis].get<std::int64_t>();
			}
			return terrain::SamplePoint{Point[0], Point[1], Point[2]};
		}

		std::expected<EditorTerrainBrush, std::string_view> DecodeTerrainBrush(const Json &Value, terrain::GridSpec Grid) {
			using namespace terrain;
			if (!Value.is_object() || !Value.contains("Shape") || !Value["Shape"].is_string())
				return std::unexpected("Terrain brush needs a Shape");
			const auto &Shape = Value["Shape"].get_ref<const std::string &>();
			if (Shape == "Samples") {
				if (!HasOnlyFields(Value, {"Shape", "Min", "MaxExclusive", "Values"}) || Value.size() != 4 ||
					!Value["Values"].is_array())
					return std::unexpected("Samples requires Min, MaxExclusive and Values");
				const auto Min = DecodeTerrainSamplePoint(Value["Min"]);
				const auto Max = DecodeTerrainSamplePoint(Value["MaxExclusive"]);
				if (!Min || !Max) return std::unexpected("Samples requires integer lattice bounds");
				const SampleBox Bounds{*Min, *Max};
				const auto Count = CountTerrainBrushSamples(Bounds);
				if (!Count || Value["Values"].size() != *Count)
					return std::unexpected("Samples requires exactly one value per lattice point, at most 4096");
				if (auto Keys = GetRegionChunks(Bounds, 0); !Keys)
					return std::unexpected(GetFieldErrorText(Keys.error()));
				std::vector<SampleWrite> Writes;
				Writes.reserve(*Count);
				std::size_t Index = 0;
				for (auto Z = Min->Z; Z < Max->Z; ++Z)
					for (auto Y = Min->Y; Y < Max->Y; ++Y)
						for (auto X = Min->X; X < Max->X; ++X) {
							const auto &Entry = Value["Values"][Index++];
							if (!Entry.is_array() || Entry.size() != 2 || !Entry[0].is_number_integer())
								return std::unexpected("Each sample must be [signed density, unsigned material]");
							const auto Density = Entry[0].get<double>();
							const auto Material = JsonCodec::DecodeUnsigned32(Entry[1]);
							if (Density < -SaturatedDensity || Density > SaturatedDensity || !Material)
								return std::unexpected("Sample density or material is outside its range");
							const Sample SampleValue{static_cast<std::int16_t>(Density), *Material};
							if (!IsValid(SampleValue)) return std::unexpected("Only solid samples have a nonzero material");
							Writes.push_back({{X, Y, Z}, SampleValue});
						}
				return EditorTerrainBrush{std::move(Writes), Bounds};
			}
			if (Shape == "Smooth") {
				if (!HasOnlyFields(Value, {"Shape", "Min", "MaxExclusive", "Strength"}) || Value.size() != 4)
					return std::unexpected("Smooth requires Min, MaxExclusive and Strength");
				const auto Min = DecodeTerrainSamplePoint(Value["Min"]);
				const auto Max = DecodeTerrainSamplePoint(Value["MaxExclusive"]);
				const auto Strength = JsonCodec::DecodeUnsigned32(Value["Strength"]);
				if (!Min || !Max || !Strength || *Strength == 0 || *Strength > 255)
					return std::unexpected("Smooth requires integer lattice bounds and strength from 1 to 255");
				const SampleBox Bounds{*Min, *Max};
				if (auto Keys = GetRegionChunks(Bounds, 1); !Keys)
					return std::unexpected(GetFieldErrorText(Keys.error()));
				return EditorTerrainBrush{SmoothEdit{Bounds, static_cast<std::uint8_t>(*Strength)}, Bounds};
			}
			const bool Sphere = Shape == "Sphere";
			if ((!Sphere && Shape != "Box") ||
				!HasOnlyFields(Value, {"Shape", "Mode", "Center", Sphere ? "Radius" : "HalfExtent", "Material"}) ||
				!Value.contains("Mode") || !Value["Mode"].is_string() || !Value.contains("Center"))
				return std::unexpected("Sphere and Box require Mode, Center and their size");
			const auto &ModeValue = Value["Mode"].get_ref<const std::string &>();
			const auto Mode = ModeValue == "Add" ? std::optional(BrushMode::Add) :
				ModeValue == "Subtract" ? std::optional(BrushMode::Subtract) :
				ModeValue == "Paint" ? std::optional(BrushMode::Paint) : std::nullopt;
			if (!Mode) return std::unexpected("Terrain brush Mode must be Add, Subtract or Paint");
			MaterialId Material = 0;
			if (*Mode == BrushMode::Subtract) {
				if (Value.contains("Material")) return std::unexpected("Subtract clears material from excavated samples");
			} else {
				const auto Id = Value.contains("Material") ? JsonCodec::DecodeUnsigned32(Value["Material"]) : std::nullopt;
				if (!Id || *Id == 0) return std::unexpected("Add and Paint require a nonzero material ID");
				Material = *Id;
			}
			const auto Center = DecodeTerrainWorldPoint(Value["Center"]);
			if (!Center) return std::unexpected("Terrain brush Center must contain three finite world coordinates");
			if (Sphere) {
				if (!Value.contains("Radius") || !Value["Radius"].is_number())
					return std::unexpected("Sphere requires Radius in world units");
				const SphereBrush Brush{*Center, Value["Radius"].get<double>(), *Mode, Material};
				const auto Bounds = GetBrushBounds(Grid, Brush);
				if (!Bounds) return std::unexpected(GetFieldErrorText(Bounds.error()));
				return EditorTerrainBrush{Brush, *Bounds};
			}
			const auto HalfExtent = Value.contains("HalfExtent") ? DecodeTerrainWorldPoint(Value["HalfExtent"]) : std::nullopt;
			if (!HalfExtent) return std::unexpected("Box requires three finite HalfExtent components in world units");
			const BoxBrush Brush{*Center, *HalfExtent, *Mode, Material};
			const auto Bounds = GetBrushBounds(Grid, Brush);
			if (!Bounds) return std::unexpected(GetFieldErrorText(Bounds.error()));
			return EditorTerrainBrush{Brush, *Bounds};
		}

	}

	// Bound to one validated scope for this call. Status and cancellation may
	// target a retained space even when the selected edit view has changed.
	struct EditorHost::TerrainAuthoringState::TerrainTarget final {
		const EditorAuthoring &Authoring;
		std::unique_ptr<TerrainAuthoringState> &TerrainAuthoring;
		const TerrainView &View;
		const std::shared_ptr<WorldRoot> &Space;
		const std::shared_ptr<Terrain> &Owner;
		ObjectId Scope;

		const EditorCommand &Command = Authoring.Command;
		const Json &Params = Command.Params;
		const std::shared_ptr<DataModel> &World = Authoring.World;
		const terrain::Field &Field = Owner->GetField();
		terrain::Revision Revision = Field.GetRevision();

		bool IsBusy() const {
			return TerrainAuthoring && TerrainAuthoring->Pending.has_value();
		}

		bool HasHistory() const {
			return TerrainAuthoring && TerrainAuthoring->History && TerrainAuthoring->History->Terrain == Owner->GetObjectId() &&
				TerrainAuthoring->History->AtRevision == Revision;
		}

		Json State() const {
			const bool HasUndo = HasHistory() && !TerrainAuthoring->History->Undone;
			const bool HasRedo = HasHistory() && TerrainAuthoring->History->Undone;
			return Json{
				{"Scope", JsonCodec::EncodeObjectId(WireObjectId::FromObjectId(Scope))},
				{"TerrainRevision", std::to_string(Revision)},
				{"SampleSpacing", Field.GetGrid().GetSpacing()},
				{"MaximumBrushSamples", MaximumTerrainBrushSamples},
				{"EditingAvailable", !View.Playing && !View.Previewing &&
					Command.Security.HasCapability(ScriptCapability::MutateDataModel)},
				{"Busy", IsBusy()},
				{"CanUndo", !IsBusy() && !View.Playing && HasUndo},
				{"CanRedo", !IsBusy() && !View.Playing && HasRedo},
				{"ProjectState", View.ReadProjectState()},
			};
		}

		std::string TicketState(bool Cancel) const {
			const auto Ticket = Params.contains("Ticket") ? DecodeCanonicalDecimal(Params["Ticket"]) : std::nullopt;
			if (!Ticket || !HasOnlyFields(Params, {"Scope", "Ticket"}))
				return Command.Fail("MalformedRequest", "A canonical nonzero terrain ticket is required");
			if (Cancel) {
				if (!IsBusy() || TerrainAuthoring->Pending->Space.lock() != Space || TerrainAuthoring->Pending->Ticket != *Ticket)
					return Command.Fail("TerrainEditUnavailable", "The terrain edit is no longer pending");
				const auto Result = Authoring.Gateway.Apply(CancelTerrainEditCommand{Owner->GetObjectId(), World->GetObjectId(), *Ticket},
					Authoring.Authority());
				if (!Result.Succeeded()) return Command.Fail(MutationStatusName(Result.Status), Result.Message);
			}
			const auto Receipt = Space->GetTerrainTicket(*Ticket);
			if (!Receipt) return Command.Fail("TerrainEditUnavailable", "The terrain ticket is unavailable in this scope");
			auto Result = State();
			Result["Ticket"] = std::to_string(*Ticket);
			Result["Status"] = Cancel ? std::string_view("CancelRequested") : Receipt->Status;
			Result["Diagnostic"] = Receipt->Diagnostic;
			Result["CommittedTerrainRevision"] = Receipt->Revision ?
				Json(std::to_string(*Receipt->Revision)) : Json(nullptr);
			return Command.Reply(std::move(Result));
		}

		// Same revision pair, half-open bounds and sample order as a Samples submission.
		std::string ReadRegion() const {
			if (!Command.ExpectedRevision || !Params.contains("Min") || !Params.contains("MaxExclusive") ||
				!HasOnlyFields(Params, {"Scope", "ExpectedRevision", "ExpectedTerrainRevision", "Min", "MaxExclusive"}))
				return Command.Fail("MalformedRequest", "Terrain region requires revisions and lattice bounds");
			if (!View.HasSnapshot || View.Playing || View.Previewing || IsBusy() ||
				Authoring.Transaction || World->Transactions.GetOpenCount() != 0)
				return Command.Fail("TerrainUnavailable", "Read terrain from an idle edit view");
			const auto Min = DecodeTerrainSamplePoint(Params["Min"]);
			const auto Max = DecodeTerrainSamplePoint(Params["MaxExclusive"]);
			const auto Count = Min && Max ? CountTerrainBrushSamples({*Min, *Max}) : std::nullopt;
			if (!Count || !terrain::GetRegionChunks({*Min, *Max}, 0))
				return Command.Fail("TerrainBrushLimit", "Choose a valid region of up to 4096 samples");
			auto Result = State();
			Json Values = Json::array();
			Values.get_ref<Json::array_t &>().reserve(*Count);
			for (auto Z = Min->Z; Z < Max->Z; ++Z)
				for (auto Y = Min->Y; Y < Max->Y; ++Y)
					for (auto X = Min->X; X < Max->X; ++X) {
						const auto Value = Field.Read({X, Y, Z});
						if (!Value) return Command.Fail("TerrainUnavailable", "Region is unavailable");
						Values.push_back(Json::array({Value->Density, Value->Material}));
					}
			Result["Values"] = std::move(Values);
			return Command.Reply(std::move(Result));
		}

		std::optional<std::string> Initialize() const {
			try {
				if (!Space->HasTerrainRuntime())
					Space->InitializeTerrainRuntime(RuntimeMode::Offline, false, false, GetEditorTerrainPalette(World));
				if (Space->HasTerrainRuntime()) return std::nullopt;
				return "Terrain collision is unavailable";
			} catch (const std::exception &Error) {
				return Error.what();
			}
		}

		std::string Raycast() const {
			if (!HasOnlyFields(Params, {"Scope", "ExpectedTerrainRevision", "Origin", "Direction", "DisplayedFrame"}) ||
				!Params.contains("Origin") || !Params.contains("Direction"))
				return Command.Fail("MalformedRequest", "Terrain raycast needs Origin and Direction");
			if (View.Playing || View.Previewing)
				return Command.Fail("ViewportUnavailable", "Terrain surface targeting requires the edit viewport");
			if (Params.contains("DisplayedFrame")) {
				const auto &Frame = Params["DisplayedFrame"];
				if (!Frame.is_object() || !HasOnlyFields(Frame, {"Mailbox", "FrameNumber", "Generation", "CameraRevision"}))
					return Command.Fail("MalformedRequest", "Invalid displayed terrain frame");
				if (auto Rejected = View.CheckPresentedFrame(Frame, *Space)) return *Rejected;
			}
			const auto Origin = DecodeVector3(Params["Origin"]);
			const auto Direction = DecodeVector3(Params["Direction"]);
			const auto Distance = Direction ? glm::length(*Direction) : 0.f;
			if (!Origin || !Direction || Distance <= 0 || Distance > 8192.f)
				return Command.Fail("MalformedRequest", "Terrain raycast requires a finite displacement of at most 8192 world units");
			if (Field.GetStats().MaterializedPages == 0) return Command.Reply({{"Hit", nullptr}});
			if (auto Denial = Initialize()) return Command.Fail("TerrainUnavailable", std::move(*Denial));
			RaycastParams Filter;
			Filter.FilterType = Enums::RaycastFilterType::Include;
			Filter.FilterDescendantsInstances.Values.emplace_back(Owner);
			Filter.IncludeTerrain = true;
			const auto Hit = Space->ResolveRaycast(*Origin, *Direction, Filter);
			if (!Hit.Succeeded()) return Command.Fail("TerrainQueryFailed", Hit.Message);
			if (!Hit.TerrainInstance) return Command.Reply({{"Hit", nullptr}});
			return Command.Reply({{"Hit", {
				{"Position", {Hit.Position.x, Hit.Position.y, Hit.Position.z}},
				{"Normal", {Hit.Normal.x, Hit.Normal.y, Hit.Normal.z}},
				{"Distance", Hit.Distance},
			}}});
		}

		std::string Submit(terrain::Revision RequestedRevision) const {
			using Action = TerrainAuthoringState::Action;
			using namespace terrain;
			if (!View.HasSnapshot) return Command.Fail("SnapshotRequired", "GetSnapshot must establish a cursor");
			if (Authoring.Transaction || World->Transactions.GetOpenCount() != 0)
				return Command.Fail("TransactionOpen", "Close the object transaction before editing terrain");
			if (View.Previewing)
				return Command.Fail("ViewportUnavailable", "Close the active preview before editing terrain");
			World->EnsureAuthoritativeRevisionAvailable();
			TerrainAuthoringState::Work Pending{.Space = Space, .StartingRevision = Revision};
			EditRequest Edit;
			if (Command.Method == "SubmitTerrainBrush") {
				if (!HasOnlyFields(Params, {"Scope", "ExpectedTerrainRevision", "ExpectedRevision", "Brush"}) ||
					!Params.contains("Brush"))
					return Command.Fail("MalformedRequest", "SubmitTerrainBrush needs a Brush");
				auto Input = DecodeTerrainBrush(Params["Brush"], Field.GetGrid());
				if (!Input) return Command.Fail("InvalidTerrainBrush", std::string(Input.error()));
				const auto Count = CountTerrainBrushSamples(Input->Bounds);
				if (!Count) return Command.Fail("TerrainBrushLimit", "Use a smaller brush or region covering at most 4096 lattice samples");
				Pending.Patch.emplace();
				Pending.Patch->Terrain = Owner->GetObjectId();
				Pending.Patch->Before.reserve(*Count);
				Pending.Patch->After.resize(*Count);
				const auto [Min, Max] = Input->Bounds;
				for (auto Z = Min.Z; Z < Max.Z; ++Z)
					for (auto Y = Min.Y; Y < Max.Y; ++Y)
						for (auto X = Min.X; X < Max.X; ++X) {
							const SamplePoint Point{X, Y, Z};
							Pending.Patch->Before.push_back({Point, Field.Read(Point).value()});
						}
				Edit = std::move(Input->Edit);
			} else {
				if (!HasOnlyFields(Params, {"Scope", "ExpectedTerrainRevision", "ExpectedRevision"}))
					return Command.Fail("MalformedRequest", "Terrain history accepts the scope and expected revisions");
				const bool Undo = Command.Method == "UndoTerrainEdit";
				if (!HasHistory() || TerrainAuthoring->History->Undone == Undo)
					return Command.Fail(Undo ? "NothingToUndo" : "NothingToRedo", "No terrain brush is available at this revision");
				const auto &History = *TerrainAuthoring->History;
				Pending.Operation = Undo ? Action::Undo : Action::Redo;
				Edit = Undo ? History.Before : History.After;
			}
			if (auto Denial = Initialize()) return Command.Fail("TerrainUnavailable", std::move(*Denial));
			if (!TerrainAuthoring) TerrainAuthoring = std::make_unique<TerrainAuthoringState>();
			const auto Result = Authoring.Gateway.Apply(SubmitTerrainEditCommand{Owner->GetObjectId(), World->GetObjectId(),
				std::make_shared<const TerrainMutation>(TerrainMutation{std::move(Edit), RequestedRevision})},
				Authoring.Authority());
			if (!Result.Succeeded() || !Result.TerrainTicket)
				return Command.Fail(MutationStatusName(Result.Status), Result.Message);
			Pending.Ticket = *Result.TerrainTicket;
			TerrainAuthoring->Pending.emplace(std::move(Pending));
			return Command.Reply({{"Ticket", std::to_string(*Result.TerrainTicket)}, {"Status", "Pending"}});
		}
	};

	std::string EditorHost::TerrainAuthoringState::Handle(
		const editor_detail::EditorAuthoring &Authoring, std::unique_ptr<TerrainAuthoringState> &TerrainAuthoring,
		const TerrainView &View
	) {
		const auto &World = Authoring.World;
		const auto &Command = Authoring.Command;
		const auto &Params = Command.Params;
		const bool GetState = Command.Method == "GetTerrainAuthoringState";
		const bool GetStatus = Command.Method == "GetTerrainEditStatus";
		const bool Cancel = Command.Method == "CancelTerrainEdit";
		const bool Query = Command.Method == "RaycastTerrainSurface";
		if (Command.Security.Domain != ScriptExecutionDomain::Studio ||
			!Command.Security.HasCapability(ScriptCapability::EditorCommands) ||
			!Command.Security.HasCapability(ScriptCapability::ReadDataModel) ||
			(Query && !Command.Security.HasCapability(ScriptCapability::ViewportControl)) ||
			(!GetState && !GetStatus && !Query && !Command.Security.HasCapability(ScriptCapability::MutateDataModel)))
			return Command.Fail("Unauthorized", "Terrain authoring requires trusted Studio capabilities");
		const auto Default = std::dynamic_pointer_cast<Workspace>(World->FindFirstChildOfClass("Workspace", false));
		if (!Default || !View.HasProject) return Command.Fail("TerrainUnavailable", "The project has no available terrain");
		const auto Domain = Default->GetCurrentSpatialRegion();
		std::shared_ptr<WorldRoot> Space = Domain ? std::static_pointer_cast<WorldRoot>(*Domain) : Default;
		const auto Realm = World->GetObjectId();
		auto Scope = Domain ? Space->GetObjectId() : Realm;
		if (GetState && Params.contains("PreviewMaterials")) {
			const auto &Ids = Params["PreviewMaterials"];
			if (Params.size() != 1 || !Ids.is_array() || Ids.empty() || Ids.size() > 5)
				return Command.Fail("MalformedRequest", "Choose one to five terrain material IDs");
			for (const auto &Number : Ids) {
				const auto Id = JsonCodec::DecodeUnsigned32(Number);
				if (!Id || !*Id) return Command.Fail("MalformedRequest", "Invalid terrain material ID");
			}
			return Command.Reply({{"Materials", TerrainCards(World, Ids)}});
		}
		if (!GetState || !Params.empty()) {
			const auto Requested = Params.contains("Scope") ?
				JsonCodec::DecodeObjectId(Params["Scope"]) : std::nullopt;
			if (!Requested) return Command.Fail("MalformedRequest", "Terrain requests need a valid Scope");
			if (Requested->ToObjectId() != Scope) {
				if (!GetStatus && !Cancel) return Command.Fail("StaleTerrainScope", "The selected terrain scope changed");
				Scope = Requested->ToObjectId();
				Space = Scope == Realm ? std::static_pointer_cast<WorldRoot>(Default) :
					std::dynamic_pointer_cast<SpatialRegion>(ObjectRegistry::Get().Lookup(Scope));
				if (!Space || SpatialRegion::FindAttachedWorld(*Space) != World)
					return Command.Fail("StaleTerrainScope", "The ticket's terrain scope has retired");
			}
		}
		const auto Owner = Space->GetOwnedTerrain();
		if (!Owner) return Command.Fail("TerrainUnavailable", "The selected terrain is unavailable");
		if (GetState || GetStatus) View.Pump();

		const TerrainTarget Target{Authoring, TerrainAuthoring, View, Space, Owner, Scope};
		if (GetState && Params.empty()) return Command.Reply(Target.State());
		if (GetStatus || Cancel) return Target.TicketState(Cancel);

		const auto RequestedRevision = Params.contains("ExpectedTerrainRevision") ?
			DecodeCanonicalDecimal(Params["ExpectedTerrainRevision"], true) : std::nullopt;
		if (!RequestedRevision) return Command.Fail("MalformedRequest", "A canonical expected terrain revision is required");
		if (*RequestedRevision != Target.Revision || Command.ConflictsWith(*World))
			return Command.Fail("Conflict", "The project or terrain revision changed");
		if (GetState) return Target.ReadRegion();
		if (Query) return Target.Raycast();
		return Target.Submit(*RequestedRevision);
	}
}
