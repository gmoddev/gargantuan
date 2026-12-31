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

	void TestSupplementalRefresh() {
		auto Game = std::make_shared<DataModel>();
		Run(Game, R"(
			local G = Instance.new("BlockGrid")
			G.Name = "Sign"
			G.Parent = game.Workspace
			G:SetBlock(Vector3.zero, "Stone")
			G:Fill(Vector3.new(128,0,0), Vector3.new(136,8,1), "Stone")
			G:DefineChannel("wear", {Kind = "UInt8", Default = 0, Audience = "RelevantPeers"})
		)", "=ColdInstall");
		const auto Grid = Find(Game, "Sign");
		network::ReplicationCoordinator Coordinator(Game);
		GridRecipient Peer(Coordinator, {1, 1}, 31, {Grid});
		network::GridInterest Interest;
		Interest.ControlledMotion = SpatialDestinationBounds{{-2,-2,-2}, {2,2,2}};
		Interest.Count = 1;
		Interest.Centers[0] = glm::vec3(130, 2, .5f);
		const auto Step = [&] { Peer.Step(1024, nullptr, Interest); };
		for (int I = 0; I < 14; ++I) Step();
		Check(Peer.Installs == 2 && Peer.Retaining == 1, "missing clearance and camera baseline");
		const auto CheckDraw = R"(
			local G = game.Workspace.Sign
			assert(G:GetBlock(Vector3.zero).Definition == "Stone")
			assert(G:GetBlock(Vector3.new(128,0,0)))
		)";
		Peer.Inspect(CheckDraw);
		// No prior movement challenge has asked the server to hash the footprint.
		const auto Paint = [&](int Value) {
			Run(Game, "local Layer = PixelGrid.new(game.Workspace.Sign, Vector3.new(128,0,0), Vector2.new(8,8))\n"
				"Layer:SetValue(Vector2.new(0,0), 'wear', " +
				std::to_string(Value) + ")", "=Supplement");
		};
		Paint(1);
		Step();
		Paint(2);
		for (int I = 0; I < 12; ++I) {
			Step();
			Check(!Peer.Cancellations, "supplemental edits retired an unchanged controller");
			Peer.Inspect(CheckDraw);
		}
		Check(Peer.Installs == 4 && Peer.Retaining == 3, "latest public state never followed the snapshot");
		Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 2)");

		// Changing the controller footprint while the next view is in flight
		// still requires cancellation, even for public channel data alone.
		Paint(3);
		Step();
		Run(Game, "local Edit = game.Workspace.Sign:BeginEdit() Edit:SetValue(Vector3.zero, 'wear', 7) Edit:Commit()", "=LocalChange");
		Step();
		Check(Peer.Cancellations == 1, "changed clearance did not cancel");
		Peer.Inspect("assert(not game.Workspace.Sign:IsRegionAvailable(Vector3.zero, Vector3.one))");
		for (int I = 0; I < 14; ++I) Step();
		Peer.Inspect(R"(
			local G = game.Workspace.Sign
			assert(G:GetValue(Vector3.zero, "wear") == 7 and G:GetValue(Vector3.new(128,0,0), "wear") == 3)
		)");
		// First clear the occupied controller rectangle. Once only focus pages
		// remain, moving through air must not withdraw unchanged camera data.
		Interest.ControlledMotion = SpatialDestinationBounds{{22,2,2}, {23,3,3}};
		for (int I = 0; I < 14; ++I) Step();
		const auto BeforeMove = Peer.Installs;
		const auto BeforeRetained = Peer.Retaining;
		Interest.ControlledMotion = SpatialDestinationBounds{{32,2,2}, {33,3,3}};
		for (int I = 0; I < 8; ++I) {
			Step();
			Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 3)");
		}
		Check(Peer.Installs == BeforeMove + 1 && Peer.Retaining == BeforeRetained,
			"moving the rectangle must install the new footprint without retaining the old one");
		Peer.Inspect(R"(
			local G = game.Workspace.Sign
			assert(G:IsRegionAvailable(Vector3.new(32,2,2), Vector3.new(33,3,3)))
			assert(not G:IsRegionAvailable(Vector3.new(22,2,2), Vector3.new(23,3,3)))
		)");
		Paint(4);
		Step();
		Paint(5);
		for (int I = 0; I < 10; ++I) Step();
		Check(Peer.Cancellations == 1, "the new footprint lost its comparison digest");
		Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 5)");
		// The moving clearance is not ready until acknowledged. A board edit
		// during the offer cannot invalidate those unchanged air pages.
		Interest.ControlledMotion = SpatialDestinationBounds{{41,2,2}, {42,3,3}};
		Step();
		Paint(6);
		Step();
		Check(Peer.Cancellations == 1, "a board edit canceled the moving air window");
		for (int I = 0; I < 10; ++I) Step();
		Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 6)");
		// The last camera fragment is on the wire. The actor crosses a page
		// exactly one server step before its installation reply arrives.
		const auto AwaitCamera = [&](int Wear) {
			Paint(Wear);
			const auto Before = Peer.Fragments;
			Step();
			Step();
			Check(Peer.Fragments == Before + 1, "expected one completed camera literal");
			Peer.HoldConfirmation = true;
		};
		AwaitCamera(7);
		Check(Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "old clearance missing");
		Interest.ControlledMotion = SpatialDestinationBounds{{49,2,2}, {50,3,3}};
		Step();
		Check(Peer.Cancellations == 1, "retired fully queued camera just before confirmation");
		Check(!Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "old confirmation proved a new landing");
		Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 7)");
		Peer.HoldConfirmation = false;
		for (int I = 0; I < 8; ++I) {
			Step();
			Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 7)");
		}
		Check(Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "new footprint never confirmed");
		// Cross another air page at the exact instant a public camera value
		// changes. Give the peer enough credit for one complete delta.
		const auto BeforeJoint = Peer.Installs;
		const auto BeforeFragments = Peer.Fragments;
		const auto BeforeReads = Peer.BudgetReads;
		Paint(11);
		Interest.ControlledMotion = SpatialDestinationBounds{{89,2,2}, {90,3,3}};
		for (int I = 0; I < 8; ++I) {
			Step();
			Peer.Inspect(R"(
				local Wear = game.Workspace.Sign:GetValue(Vector3.new(128,0,0), "wear")
				assert(Wear == 7 or Wear == 11)
			)");
		}
		Check(Peer.BudgetReads == BeforeReads + 1 && Peer.Installs == BeforeJoint + 1 && Peer.Fragments == BeforeFragments + 1 &&
			Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "small joint update needed a second transfer");
		Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 11)");
		// If the literal cannot fit the connection budget, land first.
		const auto BeforeLimited = Peer.Installs;
		Paint(12);
		Interest.ControlledMotion = SpatialDestinationBounds{{97,2,2}, {98,3,3}};
		Peer.Forecast = 96;
		Step();
		Peer.Forecast.reset();
		for (int I = 0; I < 2; ++I) Peer.Step(96, nullptr, Interest);
		Check(Peer.Installs == BeforeLimited + 1 && Peer.AdmitsEmpty(0, *Interest.ControlledMotion),
			"camera traffic delayed the small-budget landing");
		Peer.Inspect("assert(not game.Workspace.Sign:IsRegionAvailable(Vector3.new(128,0,0), Vector3.new(129,1,1)))");
		for (int I = 0; I < 16; ++I) Peer.Step(96, nullptr, Interest);
		Check(Peer.Installs == BeforeLimited + 2 && Peer.BudgetReads == BeforeReads + 2,
			"missing follow-up camera transfer or redundant budget reads");
		Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0), 'wear') == 12)");
		Interest.ControlledMotion = SpatialDestinationBounds{{56,2,2}, {57,3,3}};
		Step();
		Run(Game, "game.Workspace.Sign:SetBlock(Vector3.new(56,2,2), 'Stone')", "=ObstructLanding");
		Step();
		Check(Peer.Cancellations == 2, "a newly occupied cell did not revoke the moving air window");
		for (int I = 0; I < 12; ++I) Step();
		Peer.Inspect("assert(game.Workspace.Sign:GetBlock(Vector3.new(56,2,2)).Definition == 'Stone')");
		// A slow receiver cannot hold up a new footprint indefinitely.
		Interest.ControlledMotion = SpatialDestinationBounds{{73,2,2}, {74,3,3}};
		for (int I = 0; I < 10; ++I) Step();
		AwaitCamera(8);
		Interest.ControlledMotion = SpatialDestinationBounds{{81,2,2}, {82,3,3}};
		Step();
		Check(Peer.Cancellations == 2, "missing confirmation interval");
		Step();
		Check(Peer.Cancellations == 3 && !Peer.AdmitsEmpty(0, *Interest.ControlledMotion),
			"unconfirmed camera stalled or authorized a landing");
		Peer.HoldConfirmation = false;
		for (int I = 0; I < 10; ++I) Step();
		Check(Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "delayed receiver never recovered");
		// A changed destination or removed focus still cancels immediately.
		AwaitCamera(9);
		Interest.ControlledMotion = SpatialDestinationBounds{{56,2,2}, {57,3,3}};
		Step();
		Check(Peer.Cancellations == 4, "postponed an occupied destination");
		Peer.HoldConfirmation = false;
		for (int I = 0; I < 10; ++I) Step();
		AwaitCamera(10);
		// A revoked focus excludes the board even when the controller moves again.
		Interest.ControlledMotion = SpatialDestinationBounds{{64,2,2}, {65,3,3}};
		Interest.Count = 0;
		Step();
		Check(Peer.Cancellations == 5, "postponed a revoked focus");
		Peer.HoldConfirmation = false;
		for (int I = 0; I < 10; ++I) Step();
		Peer.Inspect(R"(
			local G = game.Workspace.Sign
			assert(G:IsRegionAvailable(Vector3.new(64,2,2), Vector3.new(65,3,3)))
			assert(not G:IsRegionAvailable(Vector3.new(128,0,0), Vector3.new(129,1,1)))
		)");
		Peer.Retire();
	}

	void TestCrossingFragment() {
		// Keep the old and next controller rectangles well outside the camera.
		// A wear update changes the last page without changing the manifest.
		enum class Case { Complete, Stale, Revoked, Occupied, Deferred, Partial, Refused, Slow };
		for (const auto Scenario : {Case::Complete, Case::Stale, Case::Revoked, Case::Occupied,
								   Case::Deferred, Case::Partial, Case::Refused, Case::Slow}) {
			auto Game = std::make_shared<DataModel>();
			Run(Game, R"(
				local G = Instance.new("BlockGrid")
				G.Name = "Sign"
				G.Parent = game.Workspace
				G:Fill(Vector3.new(128,0,0), Vector3.new(136,8,1), "Stone")
				G:DefineChannel("wear", {Kind = "UInt8", Default = 0, Audience = "RelevantPeers"})
				PixelGrid.new(G, Vector3.new(128,0,0), Vector2.new(8,8)):SetValue(Vector2.zero, "wear", 1)
			)", "=Crossing");
			const auto Grid = Find(Game, "Sign");
			network::ReplicationCoordinator Coordinator(Game);
			GridRecipient Peer(Coordinator, {1, 1}, 53, {Grid});
			network::GridInterest Interest;
			Interest.Count = 1;
			Interest.Centers[0] = glm::vec3(130, 2, .5f);
			Interest.ControlledMotion = SpatialDestinationBounds{{9,2,2}, {10,3,3}};
			const auto Step = [&](std::size_t Credit = 1024) { Peer.Step(Credit, nullptr, Interest); };
			for (int I = 0; I < 12; ++I) Step();
			Peer.Verify();
			const auto Write = [&](int Wear) {
				Run(Game, "local G = game.Workspace.Sign PixelGrid.new(G,Vector3.new(128,0,0),Vector2.new(8,8))"
					":SetValue(Vector2.zero,'wear'," + std::to_string(Wear) + ")", "=Chip");
			};
			Write(2);
			if (Scenario == Case::Partial)
				Run(Game, "local G = game.Workspace.Sign PixelGrid.new(G,Vector3.new(128,0,0),Vector2.new(8,8))"
					":SetValue(Vector2.new(7,7),'wear',2)", "=SecondChip");
			const auto Offers = Peer.Retaining;
			const auto Sent = Peer.Fragments;
			Step();
			Check(Peer.Retaining == Offers + 1 && Peer.Fragments == Sent, "missing outstanding camera edit");
			Interest.ControlledMotion = SpatialDestinationBounds{{17,2,2}, {18,3,3}};
			if (Scenario == Case::Revoked) Interest.Count = 0;
			if (Scenario == Case::Stale) Write(3);
			if (Scenario == Case::Occupied)
				Run(Game, "game.Workspace.Sign:SetBlock(Vector3.new(17,2,2),'Stone')", "=Occupied");
			Peer.HoldFragment = Scenario == Case::Refused;
			Step(Scenario == Case::Deferred ? 0 : Scenario == Case::Partial ? 1 : 1024);
			Check(!Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "camera pages proved a different landing");
			if (Scenario == Case::Refused) {
				Check(Peer.Refusals == 1 && !Peer.Cancellations && Peer.Fragments == Sent, "refused send advanced");
				Peer.HoldFragment = false;
				Step();
			}
			if (Scenario == Case::Complete || Scenario == Case::Slow) {
				Check(!Peer.Cancellations && Peer.Fragments == Sent + 1, "discarded an authorized last fragment");
				Peer.HoldConfirmation = true;
				Step();
				Check(!Peer.Cancellations && !Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "skipped confirmation");
				Peer.Inspect("assert(game.Workspace.Sign:GetValue(Vector3.new(128,0,0),'wear') == 2)");
				if (Scenario == Case::Slow) {
					Step();
					Check(Peer.Cancellations == 1, "waited a second pass for a camera reply");
				}
				Peer.HoldConfirmation = false;
			} else {
				Check(Peer.Cancellations == 1 && Peer.Fragments == Sent, "continued an ineligible camera fragment");
			}
			for (int I = 0; I < 16; ++I) Step();
			if (Scenario == Case::Revoked)
				Peer.Inspect("assert(not game.Workspace.Sign:IsRegionAvailable(Vector3.new(128,0,0),Vector3.new(129,1,1)))");
			else Peer.Verify();
			if (Scenario == Case::Complete) Check(!Peer.Cancellations, "recovered through unnecessary withdrawal");
			if (Scenario != Case::Occupied)
				Check(Peer.AdmitsEmpty(0, *Interest.ControlledMotion), "new air rectangle never installed");
			Peer.Retire();
		}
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
			local Wide = PixelGrid.tiled(game.Workspace.Sign, V(-40010,-1,2), P(80000,5), P(32,5))
			assert(Wide:GetValue(P(40015,4), "wear") == 41)
			assert(Wide:GetTile(P(1250,0)):GetValue(P(15,4), "wear") == 41)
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
	TestSupplementalRefresh();
	TestCrossingFragment();
	Run(std::make_shared<gargantuan::DataModel>(), ReadFixture(GARGANTUAN_MIXED_FIXTURES "PixelTiles.luau"),
		"=PixelTiles");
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
