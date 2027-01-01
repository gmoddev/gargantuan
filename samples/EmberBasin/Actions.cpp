// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "Materials.hpp"
#include "blockgrid/PixelGrid.hpp"
#include "gargantuan/physics/PhysicsQueryTypes.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "terrain/TerrainMutation.hpp"

#include <cmath>

namespace basin {
	namespace {
		RaycastParams TerrainAndBlocks() {
			RaycastParams Q;
			Q.IncludeTerrain = Q.IncludeBlockGrids = true;
			return Q;
		}
		bool Vacant(Workspace &Space, Vec Center, Vec Size) {
			const auto Hit = Space.ResolveOverlap(
				{PhysicsQueryShapeKind::Box, CFrame(Center.x, Center.y, Center.z), Size}, TerrainAndBlocks()
			);
			return Hit.Succeeded() && !Hit.Truncated && !Hit.TerrainInstance && Hit.Parts.empty() &&
				   Hit.BlockGrids.empty() && Hit.GridCells.empty();
		}
		blockgrid::Write One(Cell C, unsigned short Material) {
			return {{C, {C.X + 1, C.Y + 1, C.Z + 1}}, {Material, 0}};
		}
	}

	Vec Player::Aim() const {
		return {std::sin(Yaw) * std::cos(Pitch), std::sin(Pitch), -std::cos(Yaw) * std::cos(Pitch)};
	}

	void World::Say(std::string Text) {
		Message = std::move(Text);
		MessageSeconds = 2.4f;
	}

	WorldRaycastResult World::Hit(Vec From, Vec Delta) const {
		return Space->ResolveRaycast(From, Delta, TerrainAndBlocks());
	}

	bool World::Edit(int Id, std::vector<blockgrid::Write> Writes) {
		const auto &Owner = Owners.at(Id);
		const auto &Field = Owner->GetField();
		const auto Patch = blockgrid::CapturePatch(Field, Writes);
		if (Patch->Cells.empty()) return false;
		std::size_t Count = State.Blocks.size();
		for (auto &Change : Patch->Cells) {
			const auto [X, Y, Z] = Change.Position;
			if (!State.Blocks.contains({Id, X, Y, Z})) ++Count;
			if (X < -1024 || Z < -1024 || X >= 1024 || Z >= 1024 || Y < -32 || Y >= 96) return false;
		}
		if (Count > MaxRecords) {
			Say("SAVE LIMIT REACHED");
			return false;
		}
		auto Request = std::make_shared<blockgrid::EditRequest>();
		Request->ExpectedRevision = Owner->GetBlockRevision();
		Request->Writes = std::move(Writes);
		auto Result = MutationGateway{}.Apply(
			SubmitBlockGridEditCommand{Owner->GetObjectId(), Game->GetObjectId(), Request},
			ScriptSecurityContext::ServerRuntime()
		);
		if (!Result.Succeeded()) {
			Say("EDIT REFUSED");
			return false;
		}
		Require(Owner->GetBlockRevision() != *Request->ExpectedRevision, "edit without revision");
		for (const auto &Change : Patch->Cells) {
			Require(Owner->GetField().Get(Change.Position) == Change.After, "grid edit verification");
			const auto [X, Y, Z] = Change.Position;
			State.Blocks[{Id, X, Y, Z}] = Change.After.Definition;
		}
		Work.Cells += int(Patch->Cells.size());
		return true;
	}

	void World::UpdateSign(int Stage) {
		blockgrid::PixelGrid View({0, 0, 0}, {12, 8}, blockgrid::PixelPlane::XY);
		const auto Width = std::clamp(Stage, 0, 10);
		std::vector<blockgrid::Write> Writes{{View.Bounds({1, 1}, {11, 2}), {blockgrid::Stone, 0}}};
		if (Width) Writes.push_back({View.Bounds({1, 1}, {1 + Width, 2}), {blockgrid::Brick, 0}});
		(void)Edit(Signal, std::move(Writes));
	}

	bool World::Carve(Vec Center, float Radius) {
		if (Carving || !(Radius > 0 && Radius <= 4)) return false;
		const auto Owner = Space->GetOwnedTerrain();
		const auto &Field = Owner->GetField();
		Pending Op{Field.GetRevision(), {}, Clock::now()};
		constexpr int Limit = Tile + 1;
		for (int Z = int(std::floor(Center.z - Radius)); Z <= Center.z + Radius; ++Z)
			for (int X = int(std::floor(Center.x - Radius)); X <= Center.x + Radius; ++X)
				for (int Y = int(std::floor(Center.y - Radius)); Y <= Center.y + Radius; ++Y) {
					if (std::abs(X) > Limit || std::abs(Z) > Limit || Y < -15 || Y > 15) continue;
					if (glm::distance(Vec(X, Y, Z), Center) > Radius) continue;
					const terrain::SamplePoint P{X, Y, Z};
					if (Field.Read(P).value().Density < 0) Op.Samples.push_back({P, {2000, 0}});
				}
		if (Op.Samples.empty() || State.Density.size() + Op.Samples.size() > MaxRecords) return false;
		auto Edit = std::make_shared<terrain::TerrainMutation>();
		Edit->ExpectedRevision = Op.Version;
		Edit->Request = Op.Samples;
		const auto Result = MutationGateway{}.Apply(
			SubmitTerrainEditCommand{Owner->GetObjectId(), Game->GetObjectId(), Edit},
			ScriptSecurityContext::ServerRuntime()
		);
		if (!Result.Succeeded() || !Result.TerrainTicket) return false;
		Work.Submitted = int(Op.Samples.size());
		Carving = std::move(Op);
		return true;
	}

	void World::FinishCarve() {
		if (!Carving) return;
		auto &Op = *Carving;
		const auto &Field = Space->GetOwnedTerrain()->GetField();
		if (Field.GetRevision() == Op.Version) {
			Require(Ms(Clock::now() - Op.Start) < 10000, "terrain edit did not commit");
			return;
		}
		// This sample allows only one terrain writer and one outstanding request.
		for (const auto &Sample : Op.Samples) {
			Require(Field.Read(Sample.Point).value() == Sample.Value, "terrain changed unexpectedly");
			State.Density[Sample.Point] = Sample.Value;
		}
		Work.Committed = int(Op.Samples.size());
		CommitMs.push_back(Ms(Clock::now() - Op.Start));
		if (CommitMs.size() > 256) CommitMs.erase(CommitMs.begin());
		Carving.reset();
		if (Message == "EXCAVATING") Say("GROUND CLEARED");
		State.Actor.Stock = std::min(999, State.Actor.Stock + 1);
	}

	bool World::UseWorld(Tool Action, const WorldFrame &Frame, glm::dvec3 Eye, Vec Direction) {
		if (Space->GetWorldFrame() != Frame) return false;
		const auto Local = Frame.Origin.ToLocal(Eye);
		if (!Local || !WorldOrigin::ContainsLocal(*Local + glm::dvec3(Direction) * 7.0)) return false;
		// Use rechecks readiness, reach, the live target and edit admission.
		// Neither the sector key nor a caller-supplied cell selects the target.
		return UseTool(Action, Vec(*Local), Direction, &Frame, Eye);
	}

	bool World::Use(Tool Action, Vec Eye, Vec Direction) {
		return UseTool(Action, Eye, Direction, nullptr, {});
	}

	bool World::UseTool(Tool Action, Vec Eye, Vec Direction, const WorldFrame *Frame, glm::dvec3 Absolute) {
		auto &P = State.Actor;
		const auto Refuse = [&](const char *Why) {
			Say(Why);
			return false;
		};
		if (!Ready(Eye) || !(glm::length(Direction) > .999f && glm::length(Direction) < 1.001f)) return false;
		if (Action == Tool::Ignite) {
			if (glm::distance(Eye, Vec(.5f, 1.5f, 5)) > 6.5f) return Refuse("RETURN TO THE KILN");
			if (P.Cores < 3 || P.Stock < 3) return Refuse("NEED 3 ORE AND 3 STOCK");
			P.Cores -= 3;
			P.Stock -= 3;
			P.Fires = std::min(P.Fires + 1, 999);
			P.Blasts = std::min(9, P.Blasts + 2);
			P.Warmth = 100;
			UpdateSign(10);
			Say("BEACON LIT  +2 CHARGES");
			return true;
		}
		const auto Aim = Frame ? Space->ResolveWorldRaycast(*Frame, Absolute, Direction * 7.f, TerrainAndBlocks())
							   : Hit(Eye, Direction * 7.f);
		if (!Aim.Succeeded() || !Aim.HasHit()) return Refuse("OUT OF REACH");
		const bool Blast = Action == Tool::Blast;
		if (Blast && !P.Blasts) return Refuse("NO CHARGES");
		int Id = 0;
		Cell Target;
		if (Aim.GridInstance && Aim.Cell) {
			for (const auto &[Key, Owner] : Owners)
				if (Owner == Aim.GridInstance) Id = Key;
			Target = {Aim.Cell->x, Aim.Cell->y, Aim.Cell->z};
		} else if (Aim.TerrainInstance) {
			if (Action == Tool::Place) {
				Id = Construction;
				const auto V = glm::floor(Aim.Position + .17f * Aim.Normal);
				Target = {int(V.x), int(V.y), int(V.z)};
			} else {
				if (!Carve(Aim.Position - .45f * Aim.Normal, Blast ? 3.6f : 1.35f)) return Refuse("SEAM BUSY OR EMPTY");
				if (Blast) --P.Blasts;
				Say("EXCAVATING");
				return true;
			}
		}
		if (!Id) return Refuse("NO EDITABLE CELL");
		const auto &Owner = Owners.at(Id);
		const auto Material = Owner->GetField().Get(Target).Definition;
		const auto Unit = Owner->GetCellSize();
		if (Action == Tool::Place) {
			if (!P.Stock || Id == Signal) return Refuse("NO BUILD HERE");
			if (Aim.GridInstance) {
				const auto D = glm::ivec3(glm::round(Aim.Normal));
				if (std::abs(D.x) + std::abs(D.y) + std::abs(D.z) != 1) return false;
				Target = {Target.X + D.x, Target.Y + D.y, Target.Z + D.z};
			}
			if (Owner->GetField().Get(Target).Definition) return Refuse("OCCUPIED");
			const auto Center = Owner->GetCFrame().PointToWorldSpace((Vec(Target.X, Target.Y, Target.Z) + .5f) * Unit);
			const auto Gap = glm::abs(Center - Eye + Vec(0, .78f, 0));
			if (Id >= Ground) {
				const int Sector = (Id - Ground) % (Count * Count);
				const int X = Sector % Count - 16, Z = Sector / Count - 16;
				if (Center.x < X * Tile || Center.x >= (X + 1) * Tile || Center.z < Z * Tile ||
					Center.z >= (Z + 1) * Tile)
					return Refuse("BUILD ON THE OTHER BANK");
			}
			if (!Ready(Center) ||
				(Gap.x < Unit * .5f + .33f && Gap.z < Unit * .5f + .33f && Gap.y < Unit * .5f + .88f) ||
				!Vacant(*Space, Center, Vec(Unit * .88f)))
				return Refuse("BLOCKED");
			if (!Edit(Id, {One(Target, Cedar)})) return false;
			--P.Stock;
			Say("PLACED TIMBER");
			return true;
		}
		if (!Material) return false;
		std::vector<blockgrid::Write> Cuts;
		const auto [X, Y, Z] = Target;
		if (Blast) {
			const int R = std::clamp(int(2.7f / Unit), 1, 5);
			for (int I = -R; I <= R; ++I)
				for (int J = -R; J <= R; ++J) {
					const int Width = R * R - I * I - J * J;
					if (Width < 0) continue;
					const int H = int(std::sqrt(Width));
					Cuts.push_back({{{X - H, Y + I, Z + J}, {X + H + 1, Y + I + 1, Z + J + 1}}, {}});
				}
		} else if (Id == Grove && Material == Cedar) {
			Cuts.push_back({{{0, 0, 0}, {12, 18, 12}}, {}});
		} else if (Id >= Forest && Material == Bark) {
			Cuts.push_back({{{X - 3, Y - 9, Z - 3}, {X + 4, Y + 17, Z + 4}}, {}});
		} else
			Cuts.push_back(One(Target, Air));
		if (!Edit(Id, std::move(Cuts))) return false;
		if (Blast) {
			--P.Blasts;
			Say("CHARGE FIRED");
		} else {
			P.Stock = std::min(999, P.Stock + 1);
			const bool Ore = Material == Gold || Material == Copper || Material == Quartz;
			if (Ore) P.Cores = std::min(999, P.Cores + 1);
			Say(Ore ? "ORE RECLAIMED" : "SALVAGED");
		}
		if (Id != Signal) UpdateSign(P.Fires ? 10 : std::min(9, P.Cores * 3));
		return true;
	}

	void World::Walk(Input Keys, float Dt) {
		auto &P = State.Actor;
		MessageSeconds -= Dt;
		P.Hour = std::fmod(P.Hour + .065f * Dt, 24.f);
		const bool Cold = P.Hour > 18 || P.Hour < 6 || P.Eye.y < 0;
		const bool Hearth = P.Fires && glm::distance(P.Eye, Vec(.5f, 1.5f, 5)) < 7;
		P.Warmth = std::clamp(P.Warmth + Dt * (Hearth ? 12.f : Cold ? -1.2f : .26f), 0.f, 100.f);
		if (Keys.Respawn || P.Eye.y < -24 || !P.Warmth) {
			P.Eye = Player{}.Eye;
			P.SpeedY = P.Yaw = P.Pitch = 0;
			P.Stock = std::max(P.Stock / 2, 3);
			P.Warmth = 100;
			Say("BACK AT CAMP");
		}
		P.Yaw = std::remainder(P.Yaw + Keys.Turn, 6.2831853f);
		P.Pitch = std::clamp(P.Pitch + Keys.Tilt, -1.48f, 1.48f);
		if (!Ready(P.Eye)) return;
		const Vec Forward(std::sin(P.Yaw), 0, -std::cos(P.Yaw));
		const Vec Move = Forward * Keys.Forward + Vec(-Forward.z, 0, Forward.x) * Keys.Right;
		const Vec Step = Dt * (Keys.Sprint ? 9.f : 4.5f) * Move / std::max(1.f, glm::length(Move));
		auto Clear = [&](Vec Position) {
			return Ready(Position) && Vacant(*Space, Position - Vec(0, .77f, 0), {.48f, 1.64f, .48f});
		};
		for (const Vec Delta : {Vec(Step.x, 0, 0), Vec(0, 0, Step.z)}) {
			if (Delta.x == 0 && Delta.z == 0) continue;
			if (Clear(P.Eye + Delta))
				P.Eye += Delta;
			else if (!P.SpeedY && Clear(P.Eye + Delta + Vec(0, .51f, 0)))
				P.Eye += Delta + Vec(0, .51f, 0);
		}
		const auto Floor = Hit(P.Eye, {0, -2.12f, 0});
		if (Floor.Succeeded() && Floor.HasHit() && P.SpeedY <= 0 && Floor.Distance <= 1.81f - P.SpeedY * Dt) {
			P.Eye.y = Floor.Position.y + 1.68f;
			P.SpeedY = Keys.Jump ? 9.7f : 0.f;
		} else
			P.SpeedY = std::max(-25.f, P.SpeedY - 18.f * Dt);
		if (P.SpeedY > 0 && !Clear(P.Eye + Vec(0, P.SpeedY * Dt, 0))) P.SpeedY = 0;
		P.Eye.y += P.SpeedY * Dt;
		if (Keys.Action) Use(*Keys.Action, P.Eye, P.Aim());
	}
}
