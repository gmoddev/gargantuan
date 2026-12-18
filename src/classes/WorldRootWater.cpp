// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/scripting/StackValue.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace gargantuan {
	namespace {
		water::Frame Capture(Instance *Object) {
			auto *World = dynamic_cast<WorldRoot *>(Object);
			if (!World) throw std::invalid_argument("[Water:Query] Expected WorldRoot");
			return World->CaptureWaterFrame();
		}

		glm::vec3 ReadPoint(lua_State *L, int Index) {
			const auto Position = CheckStackValue<glm::vec3>(L, Index);
			if (!water::ValidPoint(Position))
				throw std::invalid_argument("[Water:Query] Expected a finite world position within one million units");
			return Position;
		}

		const char *Status(const water::Frame &State, bool Covered, water::Issue Failure) {
			if (State.Failure != water::Issue::None || Failure != water::Issue::None) return "Unavailable";
			return Covered ? "Ready" : "Dry";
		}

		void SetString(lua_State *L, const char *Name, const char *Value) {
			lua_pushstring(L, Value);
			lua_setfield(L, -2, Name);
		}

		void SetNumber(lua_State *L, const char *Name, double Value) {
			lua_pushnumber(L, Value);
			lua_setfield(L, -2, Name);
		}

		void SetVector(lua_State *L, const char *Name, glm::vec3 Value) {
			StackValue<glm::vec3>::Push(L, Value);
			lua_setfield(L, -2, Name);
		}

		void SetHeader(lua_State *L, const water::Frame &State, bool Covered, water::Issue Failure = water::Issue::None) {
			if (State.Failure != water::Issue::None) Failure = State.Failure;
			SetString(L, "Status", Status(State, Covered, Failure));
			if (Failure != water::Issue::None) SetString(L, "Reason", water::Describe(Failure));
			SetString(L, "WorldEpoch", std::to_string(State.WorldEpoch).c_str());
			SetString(L, "WaterRevision", std::to_string(State.Revision).c_str());
			SetNumber(L, "Step", static_cast<double>(State.Step));
			SetNumber(L, "SimulationTime", State.SimulationTime);
			SetString(L, "TimeKind", "Simulation");
		}

		void PushSample(lua_State *L, const water::Frame &State, glm::vec3 Position) {
			const auto Point = water::Evaluate(State, Position);
			lua_createtable(L, 0, Point.InInfluence ? (Point.HasBed ? 23 : 20) : 7);
			SetHeader(L, State, Point.InInfluence, Point.Failure);
			if (Point.InInfluence) {
				const auto &Body = State.Bodies[Point.Index];
				const bool Waves = Body.ModeCount != 0;
				SetString(L, "BodyId", State.LegacyFlat ? "LegacyFlat" : std::to_string(Body.Id).c_str());
				SetString(L, "BodyKind", State.LegacyFlat ? "LegacyFlat" : Waves ? "Waves" : "Still");
				SetString(L, "BodyRevision", std::to_string(Body.Revision).c_str());
				SetNumber(L, "BaseHeight", Body.Center.y);
				SetNumber(L, "SurfaceHeight", Point.Height);
				SetNumber(L, "SurfaceVerticalRate", Point.VerticalRate);
				SetNumber(L, "SignedImmersion", Point.Height - Position.y);
				lua_pushboolean(L, Point.Height > Position.y && (!Point.HasBed || Position.y > Point.BedHeight));
				lua_setfield(L, -2, "IsSubmerged");
				SetVector(L, "SurfaceNormal", Point.Normal);
				SetVector(L, "CurrentVelocity", Body.Current);
				SetVector(L, "FluidVelocity", Point.Velocity);
				SetNumber(L, "Density", Body.Density);
				SetString(L, "BedStatus", Point.HasBed ? "Known" : "Unbounded");
				if (Point.HasBed) {
					SetNumber(L, "BedHeight", Point.BedHeight);
					SetNumber(L, "BaseDepth", std::max(0.0f, Body.Center.y - Point.BedHeight));
					SetNumber(L, "ColumnDepth", Point.Height - Point.BedHeight);
				}
			}
			lua_setreadonly(L, -1, true);
		}
	}

	int WorldRoot::GetWaterHeight(lua_State *L, Instance *Object) {
		const auto State = Capture(Object);
		const auto Point = water::Evaluate(State, ReadPoint(L, 2));
		if (Point.InInfluence) lua_pushnumber(L, Point.Height);
		else lua_pushnil(L);
		lua_pushstring(L, Status(State, Point.InInfluence, Point.Failure));
		return 2;
	}

	int WorldRoot::SampleWater(lua_State *L, Instance *Object) {
		const auto State = Capture(Object);
		PushSample(L, State, ReadPoint(L, 2));
		return 1;
	}

	int WorldRoot::SampleWaterBatch(lua_State *L, Instance *Object) {
		const auto State = Capture(Object);
		if (!lua_istable(L, 2) || lua_getmetatable(L, 2))
			throw std::invalid_argument("[Water:Query] Expected a plain positions array");
		std::array<glm::vec3, water::MaximumQueryPoints> Positions;
		std::size_t Count = 0, Last = 0;
		// Read each raw key exactly once. An array length alone misses holes,
		// extra keys and sparse tables. Validate before publishing any results.
		lua_pushnil(L);
		while (lua_next(L, 2)) {
			const double Key = lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : 0.0;
			if (!(Key >= 1 && Key <= water::MaximumQueryPoints && std::floor(Key) == Key))
				throw std::invalid_argument("[Water:Query] Expected integer indices from 1 through 128");
			const auto Index = static_cast<std::size_t>(Key);
			if (Index > Last) Last = Index;
			Positions[Index - 1] = ReadPoint(L, -1);
			++Count;
			lua_pop(L, 1);
		}
		if (Count == 0 || Count != Last)
			throw std::invalid_argument("[Water:Query] Expected 1 through 128 positions without holes");

		lua_createtable(L, 0, 8);
		SetHeader(L, State, true);
		lua_createtable(L, static_cast<int>(Count), 0);
		for (std::size_t I = 0; I < Count; ++I) {
			PushSample(L, State, Positions[I]);
			lua_rawseti(L, -2, static_cast<int>(I + 1));
		}
		lua_setreadonly(L, -1, true);
		lua_setfield(L, -2, "Samples");
		lua_setreadonly(L, -1, true);
		return 1;
	}
}
