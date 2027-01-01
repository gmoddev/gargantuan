// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "PeerView.hpp"
#include "Presentation.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

#include <SDL3/SDL.h>

namespace basin {
	Scene::Scene(int Width, int Height, Save Initial, std::optional<WorldOrigin> Reference)
		: Map(std::move(Initial), Reference), Screen(Width, Height),
		  Host(Map.Game, &Screen, nullptr, {.AudioEnabled = false, .DeferStartup = true}),
		  Lens(Map.Space->GetCurrentCamera()) {
		Host.ProcessService->Alive = true;
		Lens->SetCameraType(Enums::CameraType::Scriptable);
		Lens->SetFieldOfView(65);
		if (Map.State.Blocks.empty() && Map.State.Density.empty()) Map.CheckScene();
	}

	RenderPublicationPtr Scene::Step(const Keyframe &Frame) {
		const auto Project = [this](Vec Point) {
			const auto &Reference = Map.Game->GetWorldOrigin();
			if (!Reference) return Point;
			const auto Absolute = Reference->ToWorld(glm::dvec3(Point));
			Require(Absolute.has_value(), "camera outside qualified reference");
			const Vec Local(Reference->ToLocal(*Absolute).value());
			Require(glm::length(Local - Point) <= .000001f, "camera conversion drift");
			return Local;
		};
		Lens->SetCFrame(CFrame::lookAt(Project(Frame.Eye), Project(Frame.Target), {0, 1, 0}));
		Map.Light(Frame.Eye, Frame.Hour);
		Host.Step();
		Map.FinishCarve();
		auto Packet = std::move(Screen.Packet);
		Require(bool(Packet), "no publication");
		if (Map.Game->GetWorldOrigin())
			Require(Packet->Frame.Coordinates && Packet->Frame.Coordinates == Map.Space->GetWorldFrame(),
				"publication lost coordinate reference");
		for (const auto &D : Packet->Diagnostics)
			std::cerr << "[Basin:Publication] " << int(D.Issue) << " " << D.Message << '\n';
		Require(Packet->Diagnostics.empty(), "incomplete publication");
		if (Packet->TerrainDraws) TerrainPages = int(Packet->TerrainDraws->size());
		if (Packet->BlockGridDraws) GridPages = int(Packet->BlockGridDraws->size());
		return Overlay(Map, Packet, Screen.Width, Screen.Height, Frame.Phase, Frame.Eye, Frame.Hour);
	}

	void Play(bool Resume, bool Auto) {
		const fs::path Path = "EmberBasin.sav";
		Require(Resume || !fs::exists(Path), "save exists, use --continue or move EmberBasin.sav first");
		Scene Game(1280, 720, Resume ? Save::Read(Path) : Save{});
		auto &W = Game.Map;
		SDLRenderer Renderer({1280, 720}, {.DebugDevice = false});
		std::optional<calibration::GridSession> Session;
		if (Auto) {
			calibration::Controls Settings;
			Settings.Limits.Automatic = true;
			Session.emplace(Settings, Renderer, Game.Host.RenderPublishing);
		}
		int Count = 0;
		SDL_Window **Windows = SDL_GetWindows(&Count);
		SDL_Window *Window = Windows && Count == 1 ? Windows[0] : nullptr;
		SDL_free(Windows);
		Require(
			Window && SDL_SetWindowTitle(Window, "Ember Basin") && SDL_SetWindowRelativeMouseMode(Window, true),
			"mouse capture or game window unavailable"
		);
		bool Quit = false, SaveGame = false;
		auto Previous = Clock::now();
		while (!Quit) {
			auto Keys = Controls(Quit, SaveGame);
			if (Quit) break;
			if (!(SDL_GetWindowFlags(Window) & SDL_WINDOW_INPUT_FOCUS)) {
				SDL_Delay(50);
				Previous = Clock::now();
				continue;
			}
			int Width{}, Height{};
			Require(SDL_GetWindowSizeInPixels(Window, &Width, &Height), "window extent unavailable");
			if (Width <= 0 || Height <= 0) {
				SDL_Delay(50);
				continue;
			}
			if (Renderer.GetViewportSize() != std::pair{unsigned(Width), unsigned(Height)})
				Renderer.Resize(Width, Height);
			Game.Screen.Resize(Width, Height);
			const auto Start = Clock::now();
			if (Session) (void)Session->Advance(Renderer, Game.Host.RenderPublishing, Start, Start - Previous);
			W.Work = {};
			auto &P = W.State.Actor;
			W.Stream(P.Eye, 1);
			W.Walk(Keys, std::clamp(float(Ms(Start - Previous) / 1000), 0.f, .04f));
			Previous = Start;
			const auto Area = P.Eye.y < 0											? "WEST GALLERIES"
							  : std::max(std::abs(P.Eye.x), std::abs(P.Eye.z)) > 64 ? "PINE RIDGE"
																					: "COPPER CROSSING";
			Renderer.Draw(Game.Step({P.Eye, P.Eye + P.Aim(), P.Hour, Area}));
			if (SaveGame && !W.Carving) {
				W.State.Write(Path);
				W.Say("GAME SAVED");
				SaveGame = false;
			}
		}
		if (Session) Session->Finish();
	}
}

int main(int Count, char **Args) try {
	using namespace basin;
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	BootstrapNativeRuntimeSchema();
	const std::string_view Mode = Count >= 2 ? Args[1] : "";
	if (Mode == "--peers" && Count == 2) {
		FourPlayers();
		return 0;
	}
	if (Mode == "--verify" && Count == 2) {
		Verify("Verify.sav");
		return 0;
	}
	const bool Playing = Mode == "--play" || Mode == "--continue";
	std::optional<WorldOrigin> Reference;
	if (Count >= 7 && std::string_view(Args[Count - 2]) == "--reference") {
		Require(Mode == "--benchmark" || Mode == "--uncapped" || Mode == "--probe" || Mode == "--capture",
			"references are for solo validation only");
		const std::string_view Value(Args[Count - 1]);
		Require(Value == "0" || Value == "10000000" || Value == "-10000000", "unknown reference");
		const int Offset = Value == "0" ? 0 : Value == "10000000" ? 10000000 : -10000000;
		Reference = WorldOrigin{Offset, Offset, Offset};
		Count -= 2;
		std::cout << "[Basin:Coordinates] reference=" << Offset << std::endl;
	}
	const bool Attended = Count == 6 && std::string_view(Args[5]) == "--attended";
	Require(
		Playing ? (Count == 2 || (Count == 3 && std::string_view(Args[2]) == "auto"))
				: ((Mode == "--benchmark" || Mode == "--uncapped" || Mode == "--capture" || Mode == "--probe" ||
					Mode == "--coop") &&
				   Count == 5 + int(Attended)),
		"use --play [auto], --continue [auto], --verify, --peers or the monitored runner"
	);
	const bool Desktop = !Playing && std::string_view(Args[2]) == "Amd";
	const gridbench::Guard Safety(Desktop, Attended);
	Require(SDL_SetHintWithPriority(SDL_HINT_GPU_DRIVER, "vulkan", SDL_HINT_OVERRIDE), "Vulkan selection");
	if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
	struct Lifetime {
		~Lifetime() {
			SDL_Quit();
		}
	} Video;
	if (Playing) {
		Play(Mode == "--continue", Count == 3);
		return 0;
	}
	Require(Desktop || std::string_view(Args[2]) == "Nvidia", "an explicit physical adapter is required");
	const auto Width = std::stoi(Args[3]);
	Require(
		Width == 1920 || Width == 2560 || Width == 3840 || (Mode == "--probe" && Width == 640), "unsupported width"
	);
	const bool Auto = std::string_view(Args[4]) == "auto";
	Require(
		(Auto && (Mode == "--benchmark" || Mode == "--uncapped")) || std::string_view(Args[4]) == "fixed", "bad mode"
	);
	if (Mode == "--coop") {
		PeerView Observer(Safety, Width);
		FourPlayers(&Observer);
	} else if (Mode == "--capture")
		Stills(Safety, Width, Reference);
	else
		Measure(Safety, Width, Auto, Mode == "--probe", Mode == "--uncapped", Reference);
	return 0;
} catch (const gridbench::Stop &) {
	std::cerr << "[Basin:Stop] Resource or activity guard\n";
	return 77;
} catch (const std::exception &E) {
	std::cerr << "[Basin:Failure] " << E.what() << '\n';
	return 1;
}
