// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "../src/terrain/ScenePersistence.hpp"
#include "gargantuan/assets/CoordinateScene.hpp"
#include "gargantuan/blockgrid/Persistence.hpp"
#include "gargantuan/blockgrid/Picking.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/blockgrid/Field.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/runtime/Snapshot.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <expected>
#include <vector>
#include <sstream>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
	using namespace gargantuan;
	using D = glm::dvec3;
	using V = glm::vec3;

	void Require(bool Satisfied, const std::string &Message) {
		if (!Satisfied) throw std::runtime_error(Message);
	}

	void Denied(auto Action, const std::string &Message) {
		try {
			Action();
		} catch (const std::logic_error &) {
			return;
		}
		throw std::runtime_error(Message);
	}

	struct Scene {
		std::shared_ptr<DataModel> Game = std::make_shared<DataModel>();
		std::shared_ptr<Workspace> Space;
		explicit Scene(std::optional<WorldOrigin> Origin) {
			if (Origin) Game->InitializeWorldOrigin(*Origin);
			Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
			Require(Space->GetWorldFrame().has_value() == Origin.has_value(), "coordinate policy");
		}

		~Scene() { Game->Destroy(); }

		auto Add(V Place, V Size, bool Anchored) {
			auto Body = std::make_shared<Part>();
			Body->SetAnchored(Anchored);
			Body->SetSize(Size);
			Body->SetCFrame(CFrame(Place));
			Body->SetParent(Space);
			return Body;
		}

		auto CharacterAt(V Place) {
			auto Actor = std::make_shared<KinematicCharacter>();
			Actor->SetName("Visitor");
			Actor->SetPosition(Place);
			Actor->SetParent(Space);
			return Actor;
		}
	};

	void FirstAdoption() {
		const WorldOrigin At{10000000, -1000000, 0};
		Scene Matching(At), Wrong(WorldOrigin{At.X - 1, At.Y, At.Z}), Legacy(std::nullopt);
		auto Container = std::make_shared<Folder>();
		auto Actor = std::make_shared<KinematicCharacter>();
		Actor->SetParent(Container);
		const D Local(1024.0000002, 3, 4);
		const CFrame Pose{V(Local)};
		Denied([&] { Actor->ApplyRuntimeTransform(Pose, Local); }, "detached position lacks reference");
		Actor->ApplyRuntimeTransform(Pose, Local, At);
		for (const auto &Target : {Wrong.Space, Legacy.Space}) {
			const auto Count = Target->GetDescendants().size();
			Denied([&] { Container->SetParent(Target); }, "mismatched subtree adopted");
			Require(!Container->GetParent().value_or(nullptr) && !Container->GetDataModel() &&
				!Actor->GetDataModel() && Actor->GetPreciseLocalPosition() == Local &&
				Count == Target->GetDescendants().size(), "failed adoption mutated graph");
		}
		Container->SetParent(Matching.Space);
		Require(Actor->ReadWorldPosition() == At.ToWorld(Local), "matched adoption rounded position");
		Denied([&] { Actor->ApplyRuntimeTransform(Pose, Local, WorldOrigin{}); }, "wrong live reference");
		Denied([&] { Actor->ApplyRuntimeTransform(CFrame(3000, 0, 0)); }, "unbounded runtime projection");
		Require(Actor->ReadWorldPosition() == At.ToWorld(Local), "rejected runtime write changed position");

		auto Wide = std::make_shared<KinematicCharacter>();
		Wide->SetPosition({100000, 4, 1});
		Denied([&] { Wide->SetParent(Matching.Space); }, "unbounded detached position");
		Wide->SetParent(Legacy.Space);
		Require(Wide->GetPosition() == V(100000, 4, 1), "legacy placement changed");
		Denied([&] { Wide->ApplyRuntimeTransform(Pose, Local); }, "legacy actor accepted explicit precision");
	}

	void Bounds() {
		Scene Legacy(std::nullopt);
		Denied([&] { Legacy.Game->InitializeWorldOrigin({}); }, "bound after service creation");
		auto Game = std::make_shared<DataModel>();
		for (const auto X : {std::numeric_limits<int>::min(), -16777217, 16777217, std::numeric_limits<int>::max()})
			Denied([&] { Game->InitializeWorldOrigin({X, 0, 0}); }, "invalid origin");
		Require(!Game->GetWorldOrigin(), "denied origin committed");
		Game->InitializeWorldOrigin({});
		Denied([&] { Game->InitializeWorldOrigin({1, 0, 0}); }, "rebound frame");
		Game->Destroy();

		const auto Inf = std::numeric_limits<double>::infinity();
		for (const auto Bad : {Inf, -Inf, std::numeric_limits<double>::quiet_NaN()}) {
			Require(!WorldOrigin::Near(D(Bad)) && !WorldOrigin{}.ToLocal(D(0, Bad, 0)) &&
				!WorldOrigin{}.ToWorld(D(0, 0, Bad)), "nonfinite position");
		}
		for (int Index : {-78125, -2, -1, 0, 1, 78125}) {
			const auto Tie = Index * 128.0 + 64;
			const auto Lower = WorldOrigin::Near(D(std::nextafter(Tie, -Inf)));
			const auto Upper = WorldOrigin::Near(D(std::nextafter(Tie, Inf)));
			Require(Lower && Upper && Lower->X == Index * 128 && Upper->X == Index * 128 + 128 &&
				WorldOrigin::Near(D(Tie)) == Upper, "reference boundary");
			Require(Lower->ToLocal(D(Tie)) == D(64) && Upper->ToLocal(D(Tie)) == D(-64), "same absolute position");
		}
		const WorldOrigin Edge{-10000000, 10000000, 10000000};
		Require(Edge.ToWorld(D(2048)) && !Edge.ToWorld(D(std::nextafter(2048., Inf))), "local limit");
		Require(!WorldOrigin::Near(D(16777217)), "unrepresentable reference");

		// A continuous trajectory of absolute inputs. This exercises reference
		// selection for new captures, never live solver relocation.
		for (int Sign : {-1, 1}) {
			for (int I = 0; I <= 156250; ++I) {
				const auto Point = D(Sign * (128.0 * I - 10000000.0)) + D(-.001, .001, 63.999);
				const auto Frame = WorldOrigin::Near(Point);
				Require(Frame.has_value(), "reference missing");
				const auto Local = Frame->ToLocal(Point);
				Require(Local && glm::length(*Frame->ToWorld(D(V(*Local))) - Point) < .00001, "relative error");
			}
		}
	}

	void LocalMotionRotation(std::optional<WorldOrigin> Origin) {
		Scene Map(Origin);
		auto Actor = Map.CharacterAt({0, 3, 0});
		const glm::mat3 Facing{V(0, 0, -1), V(0, 1, 0), V(1, 0, 0)};
		Actor->SetCFrame(CFrame(Actor->GetPosition(), Facing));
		for (const float Yaw : {0.f, -0.f}) {
			const auto Before = Actor->GetCFrame();
			const auto Move = Actor->AdmitMotion(*Map.Space, {
				.Translation = {.125f, 0, 0}, .YawRadians = Yaw,
				.Source = CharacterMotionSource::Animation, .LocalSpace = true,
			});
			Require(Move.Succeeded() && Move.AppliedYawRadians == 0.f && Actor->GetCFrame().Rotation == Facing &&
				Actor->GetPosition() == Before.Position + V(0, 0, -.125f), "zero yaw changed local motion");
		}
		const auto Turn = Actor->AdmitMotion(*Map.Space, {.YawRadians = .25f});
		const auto After = Actor->GetCFrame();
		Require(Turn.Succeeded() && Turn.AppliedYawRadians == .25f && After.Rotation != Facing,
			"turn without translation was dropped");
		const auto DeniedTurn = Actor->AdmitMotion(*Map.Space, {.YawRadians = std::numeric_limits<float>::quiet_NaN()});
		Require(!DeniedTurn.Succeeded() && Actor->GetCFrame().Rotation == After.Rotation &&
			Actor->GetPosition() == After.Position, "invalid yaw changed pose");
		if (Origin)
			Require(Actor->ReadWorldPosition() == Origin->ToWorld(D(0, 3, -.25)), "turn changed precise translation");
	}

	void Motion(WorldOrigin Origin) {
		Scene Map(Origin);
		auto Actor = Map.CharacterAt({1023.75f, 3, -128.25f});
		// Establish the project (including AssetService used by physics)
		// before attributing subsequent revisions and records to movement.
		Map.Game->InitializeLoadedProjectRevision();
		const auto Initial = *Actor->ReadWorldPosition();
		const auto Revision = Map.Game->GetAuthoritativeRevision();
		const auto Scope = Map.Game->GetObjectId();
		const auto Start = ChangeJournal::Get().CreateCursor(Scope);
		for (int Sign : {1, -1}) {
			for (int I = 0; I < 1000; ++I) {
				const V Step = V(.001f, 0.f, .001f) * float(Sign);
				const auto Before = *Actor->ReadWorldPosition();
				const auto Result = Actor->AdmitMotion(*Map.Space, {.Translation = Step});
				const auto Now = *Actor->ReadWorldPosition();
				Require(Result.Succeeded() && (Now.x - Before.x) * Sign > 0 &&
					glm::length(Now - Before - D(Step)) < .00000001, "lost or reversed movement");
				Require(Actor->GetPosition() == V(*Origin.ToLocal(Now)), "projection drift");
			}
			const auto Offset = Sign == 1 ? D(1, 0, 1) : D(0);
			Require(glm::length(*Actor->ReadWorldPosition() - Initial - Offset) < .000001, "motion drift");
		}
		Require(Start.NextSequence == ChangeJournal::Get().CreateCursor(Scope).NextSequence, "motion appended structural records");
		Require(Revision != 0 && Revision == Map.Game->GetAuthoritativeRevision(), "motion dirtied document");

		Actor->SetPosition({2048, 3, 0});
		const auto Limit = Actor->ReadWorldPosition();
		Require(!Actor->AdmitMotion(*Map.Space, {.Translation = {.001f, 0, 0}}).Succeeded() &&
			Limit == Actor->ReadWorldPosition(), "motion escaped frame");
		Denied([&] { Actor->SetPosition({100000, 0, 0}); }, "absolute float used as local");
		Require(Actor->ReadWorldPosition() == Limit, "rejected pose applied");
		Actor->SetPosition({0, 3, 0});
		Map.Add({3, 3, 0}, {1, 12, 12}, true);
		const auto Blocked = Actor->AdmitMotion(*Map.Space, {.Translation = {5, 0, 0}});
		const auto Here = *Actor->ReadWorldPosition() - Origin.Position();
		Require(Blocked.Succeeded() && Blocked.Collided && Here.x >= 0.0 && Here.x < 2.5 &&
			std::abs(Here.x - Blocked.AppliedTranslation.x) < .00001, "controller crossed wall");
		Actor->ApplyRuntimePresentationOffset(CFrame(1, 2, 3));
		Require(*Actor->ReadWorldPosition() == Origin.Position() + Here, "presentation escaped into authority");
	}

	void GridSeams(WorldOrigin Origin) {
		for (const int Base : {-1024, 0, 1024}) for (const bool Merged : {false, true}) {
			Scene Map(Origin);
			const auto Frame = *Map.Space->GetWorldFrame();
			const double Seam = Origin.X + Base;
			std::array<std::shared_ptr<BlockGrid>, 2> Grids;
			const auto Cell = [&](int I) { return Merged ? 7 + I : (I ? 0 : 63); };
			for (int I = 0; I < 2; ++I) {
				auto Grid = Grids[I] = Merged && I ? Grids[0] : std::make_shared<BlockGrid>();
				if (!Merged || !I) {
					Grid->SetCFrame(CFrame(static_cast<float>(Base - (Merged ? 8 : (I ? 0 : 64))), 0, 0));
					Grid->SetParent(Map.Space);
				}
				auto Edit = std::make_shared<blockgrid::EditRequest>();
				Edit->Writes.push_back({blockgrid::SingleCell({Cell(I), 0, 0}), {blockgrid::Stone, 0}});
				Require(MutationGateway{}.Apply(
					SubmitBlockGridEditCommand{Grid->GetObjectId(), Map.Game->GetObjectId(), Edit},
					ScriptSecurityContext::CoreTrusted()).Succeeded(), "seam setup");
			}
			RaycastParams Params;
			Params.IncludeBlockGrids = true;
			const auto Pick = [&](double X) {
				return Map.Space->ResolveWorldRaycast(Frame, {X, Origin.Y + 3.5, Origin.Z + .5}, {0, -6, 0}, Params);
			};
			for (const double X : {Seam - .001, Seam + .001, Seam - .00001, Seam + .00001, Seam,
				std::nextafter(Seam, Seam - 1), std::nextafter(Seam, Seam + 1)}) {
				const int I = X >= Seam;
				const auto Hit = Pick(X);
				Require(Hit.Succeeded() && Hit.GridInstance == Grids[I] && Hit.Cell &&
					*Hit.Cell == glm::ivec3(Cell(I), 0, 0) && Hit.Normal == V(0, 1, 0),
					"cell lookup rounded across a half-open boundary");
			}
			const auto Blocker = Map.Add({static_cast<float>(Base), 2, .5f}, {2, .25f, 1}, true);
			Require(Pick(Seam).Instance == Blocker, "grid bypassed closer blocker");
			Params.FilterDescendantsInstances.Values.emplace_back(Grids[1]);
			Params.FilterType = Enums::RaycastFilterType::Include;
			Require(Pick(Seam).GridInstance == Grids[1], "include ignored");
			Params.FilterType = Enums::RaycastFilterType::Exclude;
			Params.FilterDescendantsInstances.Values.emplace_back(Blocker);
			Require(!Pick(Seam).HasHit(), "excluded provider leaked");
			Params.FilterDescendantsInstances.Values.clear();
			Params.CollisionMask = 0;
			Require(!Pick(Seam).HasHit(), "collision mask ignored");
		}
	}

	void SparseOwners() {
		using namespace blockgrid;
		Field Grid;
		std::array<blockgrid::Write, 8> Writes;
		for (int I = 0; I < 8; ++I) Writes[I] = {SingleCell({-8 - I * 8, 0, -8}), {Stone, 0}};
		Require(Grid.Apply(Writes), "sparse field setup");
		WorldRayBudget Budget;
		const unsigned Initial = Budget.Visits;
		ReplicaCoverage Whole;
		Whole.Whole = true;
		Require(!CastWorldSegment(Grid, {1, 3, -7.5}, {-.5, -6, .5}, Budget, &Whole) &&
			Budget.Visits == Initial, "proved miss consumed visits");
		ReplicaCoverage Partial;
		Partial.Origins.push_back({0, 0, -8});
		bool Missing = false;
		try {
			(void)CastWorldSegment(Grid, {1, 3, -7.5}, {-.5, -6, .5}, Budget, &Partial);
		} catch (const std::runtime_error &Error) {
			Missing = std::string(Error.what()).find("outside installed replica coverage") != std::string::npos;
		}
		Require(Missing && Budget.Visits < Initial, "missing replica page treated as air");
		const auto Last = CastWorldSegment(Grid, {-10, .5, -7.5}, {2, 0, 0}, Budget, nullptr);
		Require(Last && Last->Position == Cell{-8, 0, -8} && Last->Fraction == 1, "closed leaf endpoint");
		Budget.Visits = 1;
		Denied([&] { (void)CastWorldSegment(Grid, {-10, .5, -7.5}, {2, 0, 0}, Budget, &Whole); },
			"overlapping sparse grid bypassed visit budget");

		const WorldOrigin Origin{10000000, -10000000, 10000000};
		Scene Map(Origin);
		std::shared_ptr<BlockGrid> Target;
		for (int I = -64; I < 64; ++I) {
			auto Owner = std::make_shared<BlockGrid>();
			Owner->SetCFrame(CFrame(float(I * 8), 0, 0));
			Owner->SetParent(Map.Space);
			auto Edit = std::make_shared<EditRequest>();
			Edit->Writes.push_back({SingleCell({0, 0, 0}), {Stone, 0}});
			Require(MutationGateway{}.Apply(SubmitBlockGridEditCommand{
				Owner->GetObjectId(), Map.Game->GetObjectId(), Edit}, ScriptSecurityContext::CoreTrusted()).Succeeded(),
				"sparse owner setup");
			if (I == 0) Target = Owner;
		}
		RaycastParams Params;
		Params.IncludeBlockGrids = true;
		const auto Hit = Map.Space->ResolveWorldRaycast(*Map.Space->GetWorldFrame(),
			Origin.Position() + D(.5, 513, .5), V(0, -513, 0), Params);
		Require(Hit.Succeeded() && Hit.GridInstance == Target && Hit.Cell == glm::ivec3(0),
			"unrelated owners exhausted the world ray");
	}

	void BlockerOrder(WorldOrigin Origin, float Unit) {
		Scene Map(Origin);
		const auto Frame = *Map.Space->GetWorldFrame();
		RaycastParams Both;
		Both.IncludeBlockGrids = true;
		const auto Grid = std::make_shared<BlockGrid>();
		Grid->SetCellSize(Unit);
		Grid->SetCFrame(CFrame(0, -1024, 0));
		Grid->SetParent(Map.Space);
		auto Edit = std::make_shared<blockgrid::EditRequest>();
		Edit->Writes.push_back({blockgrid::SingleCell({0, 0, 0}), {blockgrid::Stone, 0}});
		Require(MutationGateway{}.Apply(SubmitBlockGridEditCommand{
			Grid->GetObjectId(), Map.Game->GetObjectId(), Edit}, ScriptSecurityContext::CoreTrusted()).Succeeded(),
			"blocker grid");
		if (Unit == .5f) {
			// Entry into the occupied cell is visit 4,096. Starting one
			// millimetre farther back needs an additional empty cell.
			const auto Cast = [&](double Height) {
				return Map.Space->ResolveWorldRaycast(Frame, Origin.Position() + D(.25, Height, .25),
					V(0, -2049, 0), Both);
			};
			const auto Last = Cast(1024.);
			const auto Over = Cast(1024.001);
			Require(Last.Succeeded() && Last.GridInstance == Grid && Last.Cell == glm::ivec3(0),
				"last permitted grid cell skipped");
			Require(Over.Status == PhysicsOperationStatus::ResourceLimit && !Over.HasHit(),
				"over-budget cast returned a partial result");
			return;
		}
		const auto Obstacle = Map.Add({.5f, -1023.5f, .5f}, V(1), true);
		auto GridOnly = Both;
		GridOnly.FilterDescendantsInstances.Values = {Obstacle};
		// The same geometric face may be assigned a slightly greater
		// distance by the native float ray. Check a real gap on both sides.
		for (float Shift : {-.001f, 0.f, .001f}) {
			Obstacle->SetCFrame(CFrame(.5f, -1023.5f + Shift, .5f));
			for (double Travel : {.125, 1.901, 128.007, 1023.375, 3048.}) {
				for (double Slope : {0., .125, .25}) {
					const D Start = Origin.Position() + D(.5 - Slope * Travel, Travel - 1023., .5);
					const V Direction(float((Travel + .75) * Slope), float(-Travel - .75), 0);
					const auto Hit = Map.Space->ResolveWorldRaycast(Frame, Start, Direction, Both);
					Require(Hit.Succeeded() && (Shift < 0 ? Hit.GridInstance == Grid && Hit.Cell == glm::ivec3(0)
						: Hit.Instance == Obstacle && !Hit.GridInstance), "physical blocker and grid out of order");
					const auto Open = Map.Space->ResolveWorldRaycast(Frame, Start, Direction, GridOnly);
					Require(Open.Succeeded() && Open.GridInstance == Grid && Open.Cell == glm::ivec3(0),
						"filtered physical body blocked mining");
				}
			}
		}
	}

	void Mining(WorldOrigin Origin) {
		Scene Map(Origin);
		auto Other = std::make_shared<SpatialRegion>();
		Other->SetParent(Map.Space);
		std::array<std::shared_ptr<BlockGrid>, 4> Grids;
		const auto Cell = [](int I) { return blockgrid::Cell{I % 2 ? 0 : 63, 0, 0}; };
		const auto Initial = [](int I) { return I < 2 ? blockgrid::Stone : blockgrid::Brick; };
		const auto Write = [&](int I, std::uint16_t Value) {
			auto Edit = std::make_shared<blockgrid::EditRequest>();
			Edit->Writes.push_back({blockgrid::SingleCell(Cell(I)), {Value, 0}});
			const auto Result = MutationGateway{}.Apply(
				SubmitBlockGridEditCommand{Grids[I]->GetObjectId(), Map.Game->GetObjectId(), Edit},
				ScriptSecurityContext::CoreTrusted());
			Require(Result.Succeeded(), "mine/restore");
		};
		for (int I = 0; I < 4; ++I) {
			auto Grid = Grids[I] = std::make_shared<BlockGrid>();
			Grid->SetCFrame(CFrame(I % 2 ? 0.f : -64.f, 0, 0));
			if (I < 2) Grid->SetParent(Map.Space);
			else Grid->SetParent(Other);
			Write(I, Initial(I));
		}
		for (int Region : {0, 1}) {
			WorldRoot &World = Region ? static_cast<WorldRoot &>(*Other) : *Map.Space;
			const auto Receipt = *World.GetWorldFrame();
			RaycastParams Params;
			Params.IncludeBlockGrids = true;
			for (double X : {-.5, .5, -.05, .05, -.001, .001, -.0001, .0001}) {
				const int Expected = 2 * Region + (X > 0);
				const auto Eye = Origin.Position() + D(X, 3.5, .5);
				const auto Pick = [&] { return World.ResolveWorldRaycast(Receipt, Eye, {0, -6, 0}, Params); };
				const auto Hit = Pick();
				Require(Hit.Succeeded() && Hit.GridInstance == Grids[Expected] && Hit.Cell &&
					*Hit.Cell == glm::ivec3(Cell(Expected).X, 0, 0), "wrong mining owner");
				Write(Expected, blockgrid::Air);
				Require(!Pick().HasHit(), "edited cell remained occupied");
				for (int J = 0; J < 4; ++J)
					Require(Grids[J]->GetField().Get(Cell(J)).Definition ==
						(J == Expected ? blockgrid::Air : Initial(J)), "mutation leaked");
				Write(Expected, Initial(Expected));
			}
		}
		const auto Stale = *Other->GetWorldFrame();
		const auto Ray = [&](WorldRoot &World, WorldFrame Frame) {
			return World.ResolveWorldRaycast(Frame, Origin.Position(), {0, -4, 0});
		};
		Require(!Ray(*Map.Space, Stale).Succeeded(), "cross-domain receipt");
		Other->SetParent(std::nullopt);
		Require(!Other->GetWorldFrame() && !Ray(*Other, Stale).Succeeded(), "detached world");
		Other->SetParent(Map.Space);
		Require(!Ray(*Other, Stale).Succeeded() && Other->GetWorldFrame() != Stale, "stale activation");
	}

	void InputsAndContacts(WorldOrigin Origin) {
		Scene Map(Origin);
		Map.Space->SetGravity(9.8125f);
		const auto Ground = Map.Add({0, -.375f, 0}, {16, 1, 16}, true);
		auto Body = Map.Add({.1875f, 2.4375f, .1875f}, {.75f, .625f, .75f}, false);
		auto Pillar = Map.Add({4.015625f, 2, 0}, {1, 2, 1}, true);
		const auto Frame = *Map.Space->GetWorldFrame();
		for (int I = 0; I < 360; ++I) Map.Space->StepPhysics(1. / 60., std::nullopt);
		Require(std::abs(Body->GetPosition().y - .4375f) <= .002f && glm::length(Body->GetLinearVelocity()) < .001f,
			"lost resting contact");
		const auto Ray = [&](double Z) {
			return Map.Space->ResolveWorldRaycast(Frame, Origin.Position() + D(0, 2, Z), {8, 0, 0});
		};
		Require(Ray(.499).Instance == Pillar && !Ray(.501).HasHit(), "grazing ray");
		Require(!Ray(2049).Succeeded() && !Ray(std::numeric_limits<double>::quiet_NaN()).Succeeded(),
			"invalid ray");
		const auto Actor = Map.CharacterAt({768, 4, 0});
		constexpr std::string_view FullName = "GetWorldPositionIgnoredSuffix";
		Require(Actor->FindMethod(FullName.substr(0, 16)) && !Actor->FindMethod(FullName),
			"borrowed method name must respect the explicit length");
		std::string Error;
		ScriptEngine Vm(Map.Game, [&](std::string Level, std::string Text) {
			if (Level == "Error") Error += Text;
		});
		auto Source = std::make_shared<Script>();
		Source->SetName("Coordinates");
		Source->SetSource(R"luau(
			local Scene = game.Workspace
			local Actor = assert(Scene:FindFirstChild("Visitor"))
			local X, Y, Z = Scene:ToWorldPosition(Vector3.new(0, 0, 0))
			local Q = Scene:ToLocalPosition(X + .001, Y - .001, Z + .001)
			assert(math.abs(Q.X - .001) < .000001 and math.abs(Q.Y + .001) < .000001)
			assert(not pcall(function() Scene:ToLocalPosition(X + 2049, Y, Z) end))
			assert(not pcall(function() Scene:ToLocalPosition(X, 0/0, Z) end))
			assert(not pcall(function() Scene:ToLocalPosition("1", Y, Z) end))
			local R = Scene:RaycastWorld(X, Y + 2, Z + .499, Vector3.new(8, 0, 0))
			assert(R and math.abs(R.Position.X - 3.515625) < .001)
			assert(not Scene:RaycastWorld(X, Y + 2, Z + .501, Vector3.new(8, 0, 0)))
			local Events = 0
			local C = Actor:GetPropertyChangedSignal("Position"):Connect(function() Events += 1 end)
			local Step = Vector3.new(.001, 0, 0)
			for I = 1, 1000 do
				Actor:Move(Step)
				local Current = Actor:GetWorldPosition()
				assert(math.abs(Current - (X + 768 + I * .001)) < .000001)
			end
			assert(Events == 1000 and C.Connected)
			C:Disconnect()
		)luau");
		Source->SetParent(Map.Space);
		Vm.RunBootstrapScript(Source);
		Require(Error.empty() && Source->Status == ScriptStatus::Finished, "Luau: " + Error);
		Require(std::abs(Actor->ReadWorldPosition()->x - Origin.X - 769.) < .000001, "script travel");
	}

	void SaveAndRestore(WorldOrigin Origin) {
		using namespace InstanceSerialization;
		Scene Map(Origin);
		const auto District = std::make_shared<SpatialRegion>();
		District->SetName("Far region");
		District->SetParent(Map.Space);
		auto Actor = Map.CharacterAt({1024, 3, -512});
		const auto Root = std::make_shared<Part>();
		Root->SetName("Visitor root");
		Root->SetAnchored(true);
		Root->SetParent(Actor);
		Root->SetSpatialRegion(District);
		Actor->SetRootPart(Root);
		const D Local{1024.00100000002, 3.00000001, -511.999999999997};
		Actor->ApplyRuntimeTransform(CFrame(V(Local)), Local);
		Actor->ApplyRuntimePresentationOffset(CFrame(1.f, 2.f, -3.f));
		Map.Game->MarkPersistenceSubtreeArchivable();
		const auto Bytes = SerializeCoordinateScene(Map.Game);
		std::istringstream Input(Bytes);
		auto Loaded = DeserializeCoordinateScene(Input);
		Require(Loaded.Ok && Loaded.FormatVersion == CoordinateSceneVersion,
			Loaded.Errors.empty() ? "load failed" : Loaded.Errors.front());
		auto Game = std::dynamic_pointer_cast<DataModel>(Loaded.Instance);
		Require(Game && Game->GetWorldOrigin() == Origin, "reference lost in save");
		const auto Other = std::dynamic_pointer_cast<SpatialRegion>(Game->FindFirstDescendant("Far region"));
		const auto Replica = std::dynamic_pointer_cast<KinematicCharacter>(Game->FindFirstDescendant("Visitor"));
		Require(Other && Other != District && Replica && Replica != Actor && Replica->GetRootPart() &&
			WorldRoot::GetEffectiveWorld(**Replica->GetRootPart()) == Other, "domain identity or local references lost");
		Require(Replica->GetPreciseLocalPosition() == Local && Replica->ReadWorldPosition() == Actor->ReadWorldPosition(),
			"low bits or presentation offset entered save");
		Game->MarkPersistenceSubtreeArchivable();
		Require(Bytes == SerializeCoordinateScene(Game), "noncanonical second write");
		Game->Destroy();

		std::shared_ptr<Instance> RootNode = Map.Game;
		Denied([&] { (void)Serialize(InstanceFormat::Json, RootNode); }, "lossy format write");
		Denied([&] { (void)SerializeClone(Actor); }, "lossy actor clone");
		Denied([&] { (void)CaptureSnapshot(RootNode); }, "snapshot lost reference");
		Denied([&] { (void)CaptureSnapshot(RootNode, SnapshotAudience::Editor); }, "unsupported editor snapshot");
		Denied([&] { (void)CaptureSnapshotObject(Actor); }, "object snapshot lost translation");
		std::istringstream Downgrade(Bytes);
		Require(!Deserialize(InstanceFormat::Json, Downgrade).Ok, "implicit coordinate opt-in");
		auto Reject = [](const std::string &Payload) {
			std::istringstream Source(Payload);
			const auto Result = DeserializeCoordinateScene(Source);
			Require(!Result.Ok && !Result.Instance && Result.DocumentNodes.empty() && !Result.Errors.empty(),
				"invalid document exposed a partial scene");
		};
		const auto Document = nlohmann::ordered_json::parse(Bytes);
		Reject(Bytes.substr(0, Bytes.size() - 1));
		const auto Duplicate = [&](const char *Name, const char *Field) {
			auto Payload = Document.dump();
			const auto At = Payload.find(Name);
			Require(At != std::string::npos, "duplicate field test setup");
			Reject(Payload.insert(At, Field));
		};
		Duplicate(R"("WorldCoordinates":)", R"("WorldCoordinates":{},)");
		Duplicate(R"("Origin":)", R"("Orig\u0069n":[0,0,0],)");
		Duplicate(R"("LocalPosition64":)", R"("LocalPosition64":false,)");
		for (int Case = 0; Case < 11; ++Case) {
			auto Invalid = Document;
			auto &Info = Invalid.at("WorldCoordinates");
			auto &Children = Invalid.at("Children");
			auto Space = std::find_if(Children.begin(), Children.end(), [](const auto &Node) {
				return Node.at("ClassName") == "Workspace";
			});
			Require(Space != Children.end(), "no serialized workspace");
			auto &Items = Space->at("Children");
			auto Node = std::find_if(Items.begin(), Items.end(), [](const auto &Entry) {
				return Entry.at("Name") == "Visitor";
			});
			Require(Node != Items.end(), "no serialized actor");
			switch (Case) {
				case 0: Invalid["Version"] = 5; break;
				case 1: Info["MetresPerUnit"] = 2; break;
				case 2: Info["Origin"][2] = 16777217; break;
				case 3: Info["Origin"][0] = -0.5; break;
				case 4: Info["BaseVersion"] = 9; break;
				case 5: Node->erase("LocalPosition64"); break;
				case 6: (*Node)["LocalPosition64"] = std::string(48, 'f'); break;
				case 7: (*Node)["LocalPosition64"] = std::string(48, '0'); break;
				case 8: (*Node)["LocalPosition64"] = std::string(47, '0'); break;
				case 9: (*Node)["NodeId"] = Invalid.at("NodeId"); break;
				case 10: (*Node)["WorldCoordinates"] = Info; break;
			}
			Reject(Invalid.dump());
		}
		Require(Actor->GetPreciseLocalPosition() == Local && SerializeCoordinateScene(Map.Game) == Bytes,
			"failed load changed source");

		Scene Legacy(std::nullopt);
		Legacy.CharacterAt({100000.125f, -3, 2});
		Legacy.Game->MarkPersistenceSubtreeArchivable();
		RootNode = Legacy.Game;
		const auto Original = Serialize(InstanceFormat::Json, RootNode);
		Require(nlohmann::ordered_json::parse(Original).at("Version") == 5, "compact writer changed");
		Reject(Original);
		std::istringstream Stream(Original);
		auto Restored = Deserialize(InstanceFormat::Json, Stream);
		Require(Restored.Ok && !Restored.Instance->GetDataModel()->GetWorldOrigin(), "compact reader changed");
		Restored.Instance->Destroy();
	}

	void SceneDependencies(WorldOrigin Origin) {
		using namespace InstanceSerialization;
		const auto Field = [](double Height, terrain::MaterialId Material) {
			auto Result = std::make_unique<terrain::Field>();
			const terrain::SphereBrush Brush{{8, Height, 8}, 2.7, terrain::BrushMode::Add, Material};
			const auto Bounds = terrain::GetBrushBounds(Result->GetGrid(), Brush).value();
			const auto Keys = terrain::GetRegionChunks(Bounds).value();
			auto Edit = terrain::Field::Prepare(Result->Capture(Keys).value(), Brush).value();
			(void)Result->Commit(std::move(Edit)).value();
			return Result;
		};
		Scene Map(Origin);
		auto Room = std::make_shared<SpatialRegion>();
		Room->SetName("Upper");
		Room->SetParent(Map.Space);
		Map.Space->RestoreTerrainField(Field(6., 3));
		Room->RestoreTerrainField(Field(12., 5));

		// 180 dense leaves cross the separate native segment threshold.
		std::vector<blockgrid::Write> Walls;
		for (int X = -48; X < 48; X += 8) {
			for (int Z = -56; Z <= 56; Z += 8) {
				Walls.push_back({{{X, 16, Z}, {X + 5, 24, Z + 2}}, {blockgrid::Stone, 0}});
			}
		}
		blockgrid::Field Cells;
		Require(Cells.Apply(Walls) && Cells.GetOccupiedCount() == 14400, "native cell fixture");
		auto Grid = std::make_shared<BlockGrid>();
		Grid->SetName("Interior cells");
		Grid->RestoreField(std::move(Cells));
		Grid->SetParent(Room);
		(void)Map.Game->Tags.Add(Map.Game->GetObjectId(), Grid->GetObjectId(), "InteriorCells", ScriptSecurityContext::CoreTrusted());
		const auto Actor = Map.CharacterAt({0, 0, 0});
		const D Local(1024.0000001, 3.00000001, .25);
		Actor->ApplyRuntimeTransform(CFrame(V(Local)), Local);

		const auto Project = ProjectId::New();
		Map.Game->MarkPersistenceSubtreeArchivable();
		const auto Main = terrain::CaptureSceneTerrain(*Map.Game, Project).value();
		const auto Rooms = terrain::CaptureDocumentTerrain(Map.Game, Project, Main.ClosureBytes);
		const auto Domains = terrain::GetDomainTerrainBindings(Rooms);
		Require(Rooms.size() == 1 && Domains.size() == 1, "missing terrain binding");
		const auto &Upper = Rooms.begin()->second;
		blockgrid::SegmentCapture Segments;
		const auto Bytes = SerializeCoordinateScene(Map.Game, Main.ManifestDigest, Domains, &Segments);
		Require(Segments.Parts.size() == 2, "grid fixture must exercise native segments");
		const auto Required = InspectCoordinateScene(Bytes);
		Require(Required && Required->Origin == Origin && Required->Terrain == Main.ManifestDigest &&
			Required->Domains == Domains && Required->Grids.LogicalBytes == Segments.LogicalBytes &&
			!InspectCoordinateScene(Bytes.substr(0, Bytes.size() / 2)) && !InspectTerrainManifest(Bytes),
			"scene dependency discovery");
		const auto Supplied = blockgrid::ReadSegments(Required->Grids, [&](const AssetContentId &Id, std::size_t Limit) {
			const auto &Part = Segments.Parts.at(Id);
			Require(Part.Bytes && Part.Bytes->size() <= Limit, "invalid segment budget");
			return Part;
		});
		Require(Supplied == Segments.Parts, "incomplete grid dependency discovery");
		const auto Open = [&](const blockgrid::SegmentMap *Parts, int Omit, ProjectId Identity) {
			auto Read = terrain::BudgetDocumentTerrainReads([&](const terrain::TerrainArtifactId &Id, std::size_t Limit)
				-> std::expected<std::vector<std::uint8_t>, terrain::TerrainPersistenceError> {
				if (Omit != 1 && terrain::FindTerrainArtifact(Main.Artifacts, Id))
					return terrain::ReadCapturedTerrainArtifact(Main.Artifacts, Id, Limit);
				if (Omit != 2 && terrain::FindTerrainArtifact(Upper.Artifacts, Id))
					return terrain::ReadCapturedTerrainArtifact(Upper.Artifacts, Id, Limit);
				return std::unexpected(terrain::TerrainPersistenceError::MissingArtifact);
			});
			std::istringstream Input(Bytes);
			return DeserializeCoordinateScene(Input, terrain::GetSceneTerrainAdmission(Identity, Read),
				terrain::GetDomainTerrainAdmission(Identity, Read), Parts);
		};
		const auto Rejected = [](const auto &Result) {
			Require(!Result.Ok && !Result.Instance && !Result.Errors.empty() && Result.DocumentNodes.empty() &&
				Result.PendingReferences.empty() && Result.PendingTags.empty() && !Result.GridSegments,
				"incomplete load exposed scene data");
		};
		Rejected(Open(nullptr, 0, Project));
		auto Damaged = Segments.Parts;
		Damaged.erase(Damaged.begin());
		Rejected(Open(&Damaged, 0, Project));
		Damaged = Segments.Parts;
		auto Copy = std::make_shared<blockgrid::SegmentData>(*Damaged.begin()->second.Bytes);
		Copy->at(0) ^= 1;
		Damaged.begin()->second.Bytes = Copy;
		Rejected(Open(&Damaged, 0, Project));
		Rejected(Open(&Segments.Parts, 1, Project));
		Rejected(Open(&Segments.Parts, 2, Project));
		Rejected(Open(&Segments.Parts, 0, ProjectId::New()));
		auto Loaded = Open(&Supplied, 0, Project);
		Require(Loaded.Ok && Loaded.FormatVersion == CoordinateSceneVersion && Loaded.PendingTags.empty(),
			Loaded.Errors.empty() ? "complete scene rejected" : Loaded.Errors.front());
		const auto Game = std::dynamic_pointer_cast<DataModel>(Loaded.Instance);
		Require(Game && Game->GetWorldOrigin() == Origin, "dependent scene lost origin");
		const auto Other = std::dynamic_pointer_cast<SpatialRegion>(Game->FindFirstDescendant("Upper"));
		const auto Replica = std::dynamic_pointer_cast<BlockGrid>(Game->FindFirstDescendant("Interior cells"));
		const auto Visitor = std::dynamic_pointer_cast<KinematicCharacter>(Game->FindFirstDescendant("Visitor"));
		Require(Visitor && Visitor->GetPreciseLocalPosition() == Local && Other && Replica &&
			WorldRoot::GetEffectiveWorld(*Replica) == Other &&
			Game->Tags.Has(Game->GetObjectId(), Replica->GetObjectId(), "InteriorCells", ScriptSecurityContext::CoreTrusted()) &&
			blockgrid::Encode(Replica->GetField()) == blockgrid::Encode(Grid->GetField()), "missing cells or translation");
		Game->MarkPersistenceSubtreeArchivable();
		const auto Again = terrain::CaptureSceneTerrain(*Game, Project).value();
		const auto Owners = terrain::CaptureDocumentTerrain(Game, Project, Again.ClosureBytes);
		blockgrid::SegmentCapture NewParts;
		Require(Again.ManifestDigest == Main.ManifestDigest && terrain::GetDomainTerrainBindings(Owners) == Domains &&
			SerializeCoordinateScene(Game, Again.ManifestDigest, Domains, &NewParts) == Bytes &&
			NewParts.Parts == Segments.Parts, "grid, terrain or document identity changed after reopening");
		Game->Destroy();
	}

	void ReadersAndTransfer() {
		const WorldOrigin Origin{10000000, -10000000, 100000};
		Scene Map(Origin);
		auto A = std::make_shared<SpatialRegion>();
		auto B = std::make_shared<SpatialRegion>();
		A->SetParent(Map.Space);
		B->SetParent(Map.Space);
		const auto Frame = *A->GetWorldFrame();
		auto Member = Map.Add({0, 2, 0}, {1, 1, 1}, false);
		Member->SetSpatialRegion(A);
		const auto Key = Member->GetObjectId();
		const auto Camera = MakeLookAtRenderCameraInput({0, 1, 10}, {0, 2, 0}, {0, 1, 0}, 60);
		RenderPublisher First, Paused;
		RenderProjection View, Old;
		auto Held = First.Publish(*A, Camera, 1920, 1080);
		(void)View.Apply(*Held);
		(void)Old.Apply(*Paused.Publish(*A, Camera, 1920, 1080));
		Require(View.GetObjects().contains(Key) && View.GetFrame().Coordinates == Frame, "initial view");
		Map.Space->SetCurrentSpatialRegion(B);
		Require(WorldRoot::GetEffectiveWorld(*Member) == A, "view moved physical participant");
		Member->SetCFrame(CFrame(.001f, 2, 0));
		auto Delta = First.Publish(*A, Camera, 1920, 1080);
		Require(!Delta->FullResync && Delta->Frame.Coordinates == Frame, "steady reader rebuilt");
		auto Mixed = *Delta;
		Mixed.Frame.Coordinates = B->GetWorldFrame();
		Denied([&] { (void)View.Apply(Mixed); }, "wrong-view delta");
		Require(View.GetLastPublicationId() == Held->Id, "rejected delta advanced reader");
		(void)View.Apply(*Delta);

		const auto Move = [&](const auto &Source, const auto &Destination, double X) {
			const auto Receipt = Destination->PrepareSpatialDestination({V(-4), V(4)});
			Require(Receipt.has_value(), "destination denied");
			const auto Target = Origin.Position() + D(X, 2, 0);
			SpatialMovementRequest Request{Key, Source->GetObjectId(), Source->GetSpatialActivation(),
				Member->GetCFrame(), CFrame(V(*Origin.ToLocal(Target)))};
			auto Invalid = Request;
			++Invalid.SourceActivation;
			Require(!Destination->CommitSpatialTransfer(Member, Invalid, *Receipt).Succeeded(), "stale transfer");
			Require(Destination->CommitSpatialTransfer(Member, Request, *Receipt).Succeeded(), "transfer failed");
			Require(Member->GetObjectId() == Key && WorldRoot::GetEffectiveWorld(*Member) == Destination &&
				glm::length(*Origin.ToWorld(D(Member->GetPosition())) - Target) < .000001, "transfer drift");
		};
		Move(A, B, -.001);
		auto Switch = First.Publish(*B, Camera, 1920, 1080);
		Require(Switch->FullResync && Switch->Frame.Coordinates == B->GetWorldFrame(), "domain not re-established");
		(void)View.Apply(*Switch);
		(void)Old.Apply(*Paused.Publish(*A, Camera, 1920, 1080));
		Require(View.GetObjects().contains(Key) && !Old.GetObjects().contains(Key), "paused reader retained departed part");
		Move(B, A, .001);
		(void)Old.Apply(*Paused.Publish(*A, Camera, 1920, 1080));
		Require(Old.GetObjects().contains(Key) && Held->Frame.Coordinates == Frame, "return or held view");
	}
}

int main() try {
	BootstrapNativeRuntimeSchema();
	Bounds();
	FirstAdoption();
	SparseOwners();
	LocalMotionRotation(std::nullopt);
	for (const int Base : {0, 10000, -10000, 100000, -100000, 1000000, -1000000, 10000000, -10000000}) {
		const WorldOrigin Origin{Base, -Base, Base};
		LocalMotionRotation(Origin);
		Motion(Origin);
		GridSeams(Origin);
		// Match the signed axis, plane and diagonal routes in the mining study.
		for (const WorldOrigin Reference : std::array{
			WorldOrigin{Base, 0, 0}, WorldOrigin{0, Base, 0}, WorldOrigin{0, 0, Base},
			WorldOrigin{Base, Base, 0}, WorldOrigin{Base, 0, Base}, WorldOrigin{0, Base, Base},
			WorldOrigin{Base, Base, Base}, Origin}) Mining(Reference);
		BlockerOrder(Origin, 1.f);
		BlockerOrder(Origin, .5f);
		InputsAndContacts(Origin);
		SaveAndRestore(Origin);
	}
	for (int Shift = 0; Shift <= 24; ++Shift) {
		Mining(WorldOrigin{1 << Shift, 0, 0});
		Mining(WorldOrigin{-(1 << Shift), 0, 0});
	}
	for (int X : {0, 10000000, -10000000}) SceneDependencies({X, -X, X});
	ReadersAndTransfer();
	std::cout << "[World:Coordinates] 9 reference positions, movement, mining, Luau, contacts and reader isolation passed\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[World:Coordinates] " << Error.what() << '\n';
	return 1;
}
