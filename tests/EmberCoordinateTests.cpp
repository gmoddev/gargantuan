// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "samples/EmberBasin/Basin.hpp"
#include "gargantuan/classes/Camera.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>

namespace {
	using namespace basin;
	using namespace std::chrono_literals;

	struct Trail {
		std::vector<std::vector<Site>> Residents;
		std::vector<std::pair<int, std::map<Address, std::uint16_t>>> Edits;
		std::vector<std::uint8_t> Bytes;
	};

	Trail Run(const fs::path &File, std::optional<WorldOrigin> Origin) {
		Trail Result;
		World Map({}, Origin);
		HeadlessRenderer View(Vector2(960, 540));
		Engine Runtime(Map.Game, &View, nullptr, {.AudioEnabled = false, .DeferStartup = true});
		Runtime.ProcessService->Alive = true;
		auto Time = Clock::time_point(1s);
		Runtime.SetDevelopmentClock([&] { return Time; });
		const auto Lens = Map.Space->GetCurrentCamera();
		Lens->SetCameraType(Enums::CameraType::Scriptable);
		Lens->SetFieldOfView(65);
		const auto Frame = Map.Space->GetWorldFrame();
		Require(bool(Frame) == bool(Origin), "missing frame");
		auto Project = [&](Vec Offset) {
			if (!Origin) return Offset;
			const glm::dvec3 Position = Origin->Position() + glm::dvec3(Offset);
			const Vec Local(*Origin->ToLocal(Position));
			Require(glm::length(Local - Offset) < .000001f, "camera changed");
			return Local;
		};
		int Installed = 0, Retired = 0, Written = 0, Samples = 0;
		for (int Tick = -194; Tick < Duration; ++Tick) {
			Map.Work = {};
			const auto Key = Route(std::max(0, Tick));
			const auto Eye = Project(Key.Eye);
			if (Tick >= -192) Map.Stream(Eye, 1);
			if (Tick == 720) {
				const auto Hit = Map.Hit({.25f, 1.68f, 9.5f}, {0, 0, -7});
				Require(Hit.GridInstance == Map.Owners.at(Forge) && Hit.Cell == glm::ivec3(2, 3, 3), "first mining target");
				if (Frame) {
					auto Wrong = *Frame;
					++Wrong.Activation;
					Require(!Map.UseWorld(Tool::Mine, Wrong, Origin->Position() + glm::dvec3(.25, 1.68, 9.5), {0, 0, -1}),
						"stale action accepted");
					Require(Map.State.Blocks.empty(), "rejection edited map");
				}
			}
			if (Tick >= 0) Require(Map.Replay(Tick), "tool request rejected");
			Lens->SetCFrame(CFrame::lookAt(Eye, Project(Key.Target), {0, 1, 0}));
			Map.Light(Eye, Key.Hour);
			Runtime.Step();
			Map.FinishCarve();
			auto Packet = View.TakeLastPublication();
			Require(Packet && Packet->Frame.Coordinates == Frame && Packet->VisualAttachmentsComplete &&
				Packet->Diagnostics.empty(), "incoherent publication");
			Time += 8333333ns;
			if (Tick < 0) continue;

			Require(Map.Work.Installed <= 1 && Map.Work.Retired <= 1 && Map.Active.size() <= 25 &&
				Map.Ready(Key.Eye), "coverage or admission");
			Result.Residents.emplace_back(Map.Active.begin(), Map.Active.end());
			if (Map.Work.Cells) Result.Edits.emplace_back(Tick, Map.State.Blocks);
			Written += Map.Work.Cells;
			Samples += Map.Work.Committed;
			Installed += Map.Work.Installed;
			Retired += Map.Work.Retired;
		}
		Require(!Map.Carving && Installed == 89 && Retired == 89, "sector or outstanding work");
		Require(Written == 959 && Samples == 98 && Map.State.Blocks.size() == 633 && Map.State.Density.size() == 98,
			"incorrect edit inventory");
		Map.State.Write(File);
		const auto Read = Save::Read(File);
		Require(Read.Blocks == Map.State.Blocks && Read.Density == Map.State.Density && Read.Actor == Map.State.Actor,
			"save reopen");
		Runtime.Destroy();
		Map.Game->Destroy();

		std::ifstream Input(File, std::ios::binary);
		Result.Bytes.assign(std::istreambuf_iterator<char>(Input), std::istreambuf_iterator<char>());
		Require(!Result.Bytes.empty() && !Input.bad(), "missing save");
		std::cout << "[Basin:Coordinates] origin=" << (Origin ? std::to_string(Origin->X) : "compact")
				  << " transitions=" << Installed << " edits=" << Written << " samples=" << Samples
				  << " save=" << AssetContentId::Hash(Result.Bytes).ToString() << '\n';
		return Result;
	}
}

int main() try {
	gargantuan::BootstrapNativeRuntimeSchema();
	const auto Root = fs::temp_directory_path() / ("EmberCoordinates" + std::to_string(std::random_device{}()));
	Require(fs::create_directory(Root), "temporary directory");
	const auto File = Root / "Route.sav";
	const auto Reference = Run(File, std::nullopt);
	for (const int Offset : {0, 10000000, -10000000}) {
		const auto Actual = Run(File, WorldOrigin{Offset, Offset, Offset});
		Require(Actual.Residents == Reference.Residents, "sector membership diverged");
		Require(Actual.Edits == Reference.Edits, "per-tick edits diverged");
		Require(Actual.Bytes == Reference.Bytes, "save bytes diverged");
	}
	fs::remove(File);
	fs::remove(Root);
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Basin:Coordinates] " << Error.what() << '\n';
	return 1;
}
