// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "MixedGridPeers.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <SDL3/SDL.h>
#include <filesystem>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::gridtest;
	namespace Fs = std::filesystem;

	struct Scratch {
		Fs::path Path = Fs::temp_directory_path() / ("mixed-" + ProjectId::New().ToString());
		Scratch() { Check(Fs::create_directory(Path), "missing scratch directory"); }
		~Scratch() { std::error_code Ignored; Fs::remove_all(Path, Ignored); }
	};

	std::shared_ptr<BlockGrid> Find(const std::shared_ptr<DataModel> &Game, const char *Name) {
		auto Grid = std::dynamic_pointer_cast<BlockGrid>(Game->GetService("Workspace")->FindFirstChild(Name, false));
		Check(Grid != nullptr, "lost grid owner");
		return Grid;
	}

	void TestMixed() {
		Scratch Temporary;
		DiskFilesystem Files(Temporary.Path);
		auto Scene = Project::fromInit(&Files, "Mixed");
		auto Game = Scene.DeserializeGame();
		Game->InitializeLoadedProjectRevision();
		Run(Game, ReadFixture(GARGANTUAN_MIXED_FIXTURES "MixedGrid.luau"), "=MixedGrid");
		const auto Quarry = Find(Game, "Quarry"), Sign = Find(Game, "Sign");
		const std::vector Owners{Quarry, Sign};
		Game->MarkPersistenceSubtreeArchivable();
		const auto Snapshot = Scene.CaptureGame(Game, Game->GetAuthoritativeRevision());
		Scene.PersistGameAtomically(Snapshot);
		auto Loaded = Project::fromExisting(&Files).DeserializeGame();
		for (const auto &Original : Owners) {
			const auto Copy = Find(Loaded, Original == Sign ? "Sign" : "Quarry");
			Check(Copy->GetObjectId() != Original->GetObjectId() &&
				  blockgrid::Encode(Copy->GetField()) == blockgrid::Encode(Original->GetField()),
				  "save/reload changed field or reused identity");
		}
		Run(Loaded, R"(
			local V, P = Vector3.new, Vector2.new
			local Rock = game.Workspace:FindFirstChild("Quarry")
			local Layer = PixelGrid.new(game.Workspace:FindFirstChild("Sign"), V(-10,-1,2), P(20,5))
			assert(Rock:GetValue(V(0,0,-4), "reserve") == 37 and Rock:GetValue(V(-8,1,-2), "wear") == 9)
			assert(not Layer:GetPixel(P(2,2)) and Layer:GetValue(P(15,4), "wear") == 41)
		)", "=MixedReopened");
		Loaded->Destroy();

		auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		RenderPublisher Publisher;
		RenderProjection Front;
		const auto Publish = [&](float X) {
			const auto Camera = MakeLookAtRenderCameraInput({X, 3, 18}, {0, 1, 0}, {0, 1, 0}, 70);
			const auto Packet = Publisher.Publish(*Space, Camera, 640, 360);
			Check(Packet && Packet->VisualAttachmentsComplete, "incomplete mixed publication");
			(void)Front.Apply(*Packet);
			for (const auto &Grid : Owners)
				Check(Front.GetObjects().at(Grid->GetObjectId()).Visible, "missing mixed draw");
			return Packet->MeshCreates.size();
		};
		Check(Publish(-3) >= 2, "initial mixed draw closure");

		network::ReplicationCoordinator Coordinator(Game);
		GridRecipient Fast(Coordinator, {1, 1}, 1, Owners);
		GridRecipient Slow(Coordinator, {2, 1}, 2, Owners);
		Fast.Inspect(R"(
			local Rock = game.Workspace:FindFirstChild("Quarry")
			local Face = PixelGrid.new(Rock, Vector3.new(-10,-1,-2), Vector2.new(20,5))
			assert(not Face:IsRegionAvailable())
			assert(not pcall(function() Face:Raycast(Vector3.new(0,1,5), Vector3.new(0,0,-10)) end))
		)");
		Fast.Drain();
		// Hold a real partial transfer while both sources change.
		for (int I = 0; I < 12 && !Slow.Fragments; ++I) Slow.Step(64);
		Check(Slow.Fragments && !Slow.Installs && !Slow.Current(0) && !Slow.Current(1), "expected partial delivery");
		Run(Game, R"(
			local V, P = Vector3.new, Vector2.new
			local Sign = PixelGrid.new(game.Workspace:FindFirstChild("Sign"), V(-10,-1,2), P(20,5))
			local Rock = game.Workspace:FindFirstChild("Quarry")
			Sign:DrawLine(P(0,0), P(19,0), "Stone")
			Rock:RemoveBlock(V(-8,1,-2))
		)", "=MixedRefresh");
		Check(!Fast.Current(0) && !Fast.Current(1), "old mixed receipt survived");
		Check(Publish(3) >= 2, "missing refreshed meshes");
		Fast.Drain();
		Slow.Drain();
		const auto CheckView = R"(
			local V, P = Vector3.new, Vector2.new
			local Rock = game.Workspace:FindFirstChild("Quarry")
			local Sign = PixelGrid.new(game.Workspace:FindFirstChild("Sign"), V(-10,-1,2), P(20,5))
			assert(not Rock:GetBlock(V(-8,1,-2)) and Sign:GetValue(P(15,4), "wear") == 41)
			assert(Sign:GetPixel(P(18,0)).Definition == "Stone")
			assert(not pcall(function() Rock:GetValue(V(0,0,-4), "reserve") end))
			assert(not pcall(function() Sign:RemovePixel(P(18,0)) end))
			assert(not pcall(function() Sign:BreakPixel(P(18,0), Sign:GetRevision()) end))
			assert(not pcall(function() Rock:PlaceBlock(V(-8,1,-2), "Stone", Rock:GetRevision()) end))
			assert(not pcall(function() Rock:ReplaceBlock(V(0,0,-4), "Brick", Rock:GetRevision()) end))
			assert(not pcall(function() Sign:ReplaceRegion(P(0,0), P(2,1), "Stone", nil, Sign:GetRevision()) end))
		)";
		Fast.Inspect(CheckView);
		Slow.Inspect(CheckView);
		Slow.Retire();
		Check(Coordinator.RemovePeer({2, 1}), "retire old generation");
		GridRecipient Returning(Coordinator, {2, 2}, 3, Owners);
		Returning.Drain();
		Returning.Inspect(CheckView);
		Fast.Verify();
		Fast.Retire();
		Returning.Retire();
		std::cout << "[MixedGrid:Peers] fast=" << Fast.Bytes << " slow=" << Slow.Bytes
				  << " reconnect=" << Returning.Bytes << " bytes\n";
	}
}

int main() try {
	Check(SDL_Init(0), SDL_GetError());
	struct VideoLifetime { ~VideoLifetime() { SDL_Quit(); } } Video;
	gargantuan::BootstrapNativeRuntimeSchema();
	TestMixed();
	Run(std::make_shared<gargantuan::DataModel>(), ReadFixture(GARGANTUAN_MIXED_FIXTURES "GridManipulation.luau"),
		"=GridManipulation");
	const auto Module = ReadFixture(GARGANTUAN_GRID_WORKSHOP "Mining.luau");
	const auto Races = ReadFixture(GARGANTUAN_MIXED_FIXTURES "MiningCompetition.luau");
	Run(std::make_shared<gargantuan::DataModel>(), "local Mining = (function()\n" + Module + "\nend)()\n" + Races,
		"=MiningCompetition");
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[MixedGrid:Error] " << Error.what() << '\n';
	return 1;
}
