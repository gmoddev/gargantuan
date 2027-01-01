// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/Engine.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/PointLight.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <vector>

namespace basin {
	using namespace gargantuan;
	using Vec = glm::vec3;
	using Grid = std::shared_ptr<BlockGrid>;
	using Clock = std::chrono::steady_clock;
	using Cell = blockgrid::Cell;
	namespace fs = std::filesystem;
	inline void Require(bool Value, std::string_view Reason) {
		if (!Value) throw std::runtime_error(std::string(Reason));
	}
	inline double Ms(Clock::duration Span) {
		return std::chrono::duration<double, std::milli>(Span).count();
	}

	constexpr unsigned Seed = 491731;
	constexpr int Edge = 1000, Tile = 64, Count = 32, Radius = 2;
	constexpr int Houses = 8, MaxRecords = 32768;
	constexpr int Village = 1, Forge = 2, Signal = 3, Grove = 4, Construction = 5, DistrictWood = 6;
	constexpr int Ground = 100, Forest = Ground + Count * Count;
	constexpr int District(int X, int Z) {
		return X + 16 + (Z + 16) * Count;
	}
	inline bool Center(int X, int Z) {
		return (X == -1 || X == 0) && (Z == -1 || Z == 0);
	}
	struct Site {
		int X, Z;
		auto operator<=>(const Site &) const = default;
	};
	struct Tree {
		int X, Z, Height;
		unsigned Type;
	};
	struct Address {
		int Layer, X, Y, Z;
		auto operator<=>(const Address &) const = default;
		Cell Local() const {
			return {X, Y, Z};
		}
	};
	struct Player {
		Vec Eye{.5f, 1.68f, 9.5f};
		float Yaw{}, Pitch{}, SpeedY{}, Warmth = 100, Hour = 9;
		int Stock = 6, Cores{}, Fires{}, Blasts = 4;
		Vec Aim() const;
		bool operator==(const Player &) const = default;
	};
	struct Save {
		unsigned WorldSeed = Seed;
		Player Actor;
		// Stable recipe coordinates only. No ObjectIds survive a map reload.
		std::map<Address, std::uint16_t> Blocks;
		std::map<terrain::SamplePoint, terrain::Sample> Density;
		void Write(const fs::path &Path) const;
		static Save Read(const fs::path &Path);
	};
	enum class Tool { Mine, Place, Blast, Ignite };
	struct Changes {
		int Cells{}, Trees{}, Installed{}, Retired{}, Submitted{}, Committed{};
		std::size_t Bytes{};
	};
	struct Keyframe {
		Vec Eye, Target;
		float Hour{};
		std::string_view Phase;
	};
	Keyframe Route(int Tick);
	constexpr int Duration = 2400;
	struct Input {
		float Forward{}, Right{}, Turn{}, Tilt{};
		bool Jump{}, Sprint{}, Respawn{};
		std::optional<Tool> Action;
	};
	struct World {
		explicit World(Save Initial = {}, std::optional<WorldOrigin> Origin = {});
		Save State;
		std::shared_ptr<DataModel> Game;
		std::shared_ptr<Workspace> Space;
		std::map<int, Grid> Owners;
		std::map<int, std::vector<Tree>> Trees;
		std::set<Site> Active;
		std::optional<Site> Anchor;
		std::array<std::shared_ptr<PointLight>, 7> Lights;
		Changes Work;
		std::string Message = "SALVAGE 3 ORE AND LIGHT THE KILN";
		float MessageSeconds = 6;
		int TreeCount{};
		struct Pending {
			std::uint64_t Version;
			std::vector<terrain::SampleWrite> Samples;
			Clock::time_point Start;
		};
		std::optional<Pending> Carving;
		std::vector<double> CommitMs;

		void Mount(int Id, blockgrid::Field Value, Vec Origin, float Unit);
		void RestoreDensity();
		void Decorate();
		void Populate();
		void OpenDistrict();
		void Enter(Site S);
		bool Stream(Vec Eye, unsigned MaxLoads);
		bool Ready(Vec Eye) const;
		void Light(Vec Eye, float Hour);
		void FinishCarve();
		void UpdateSign(int Stage);
		void Say(std::string Text);
		void Walk(Input Keys, float Dt);
		bool Use(Tool Action, Vec Eye, Vec Direction);
		bool UseWorld(Tool Action, const WorldFrame &Frame, glm::dvec3 Eye, Vec Direction);
	  private:
		bool UseTool(Tool Action, Vec Eye, Vec Direction, const WorldFrame *Frame, glm::dvec3 Absolute);
	  public:
		bool Edit(int Id, std::vector<blockgrid::Write> Writes);
		bool Carve(Vec Center, float Radius);
		bool Replay(int Tick);
		WorldRaycastResult Hit(Vec From, Vec Delta) const;
		void CheckScene() const;
	};
	Input Controls(bool &Quit, bool &SaveGame);
	RenderPublicationPtr Overlay(
		const World &W, RenderPublicationPtr Packet, int Width, int Height, std::string_view Zone, Vec Eye, float Hour
	);
	void Verify(const fs::path &File);
	struct PeerView;
	void FourPlayers(PeerView *Observer = nullptr);
}
