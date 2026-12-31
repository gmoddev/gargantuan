// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <fstream>

namespace gargantuan {
	struct EditorViewportRendererTestAccess {
		static auto Metrics(const EditorViewportRenderer &View) { return View.GetMetricsForTesting(); }
	};
}

namespace gridbench {
	// Readback stays outside the timed workload. Replay the same immutable
	// publications with fine-only selection in an independent viewport.
	inline void Visual(Scene &World, int Width, int Height, const Guard &Safety, bool Lod) {
		EditorViewportRenderer Candidate(Width, Height), Reference(Width, Height);
		const auto FineOnly = [](const RenderPublicationPtr &Packet) {
			auto Fine = std::make_shared<RenderPublication>(*Packet);
			if (Packet->BlockGridDraws) {
				auto Draws = std::make_shared<std::vector<RenderObjectCreate>>(*Packet->BlockGridDraws);
				for (auto &Draw : *Draws)
					Draw.GeometryVariants.reset();
				Fine->BlockGridDraws = Draws;
			}
			return Fine;
		};
		// Warm the shadow map before introducing more owners. Admission must
		// refresh existing depth even if the new pages retire no meshes.
		if (World.Columns > 1) {
			for (int Panel = 0; Panel < World.Columns * World.Columns; ++Panel) {
				if (Panel == World.CenterPanel) continue;
				Safety.Poll();
				World.Build(true, Panel);
				World.Build(false, Panel);
				const auto Packet = World.Publish(Width, Height, 0, 0, 1.1f);
				const auto Image = Candidate.Capture(Packet);
				Safety.Poll();
				const auto Control = Reference.Capture(FineOnly(Packet));
				Check(
					Matches(Candidate.GetGpuAdapter(), Safety.Desktop) &&
						Matches(Reference.GetGpuAdapter(), Safety.Desktop),
					"wrong panel preparation adapter"
				);
				Check(
					Image.RgbPixels.size() == std::size_t(Width) * Height * 3 && Image.RgbPixels == Control.RgbPixels,
					"staged panel captures differ"
				);
			}
			const auto Builds = EditorViewportRendererTestAccess::Metrics(Candidate).ShadowMapBuilds;
			Check(Builds > 1, "new panels kept the initial shadow map");
			std::cout << "[Grid:Readback] panels=" << World.Columns * World.Columns << " shadowBuilds=" << Builds
					  << std::endl;
		}
		const auto Compare = [&](const char *Step, bool Distant) {
			Safety.Poll();
			auto Packet = World.Publish(Width, Height, 0, 0, Distant ? 3.25f : 1.1f);
			const auto Before = EditorViewportRendererTestAccess::Metrics(Candidate);
			auto Image = Candidate.Capture(Packet);
			const auto After = EditorViewportRendererTestAccess::Metrics(Candidate);
			Safety.Poll();
			const auto Control = Reference.Capture(FineOnly(Packet));
			Check(
				EditorViewportRendererTestAccess::Metrics(Reference).GeometryVariantDrawCalls == 0,
				"fine-only viewport selected a camera variant"
			);
			Check(Matches(Candidate.GetGpuAdapter(), Safety.Desktop) && Matches(Reference.GetGpuAdapter(), Safety.Desktop),
				"incorrect viewport adapter");
			const auto Variants = After.GeometryVariantDrawCalls - Before.GeometryVariantDrawCalls;
			Check(Image.RgbPixels.size() == std::size_t(Width) * Height * 3
				&& Image.RgbPixels.size() == Control.RgbPixels.size(), "wrong viewport dimensions");
			std::size_t Different = 0;
			int Worst = 0;
			for (std::size_t I = 0; I < Image.RgbPixels.size(); ++I) {
				int Delta = std::abs(int(Image.RgbPixels[I]) - int(Control.RgbPixels[I]));
				Different += Delta > 0;
				Worst = std::max(Worst, Delta);
			}
			std::cout << "[Grid:Readback] adapter=" << Candidate.GetGpuAdapter() << " frame=" << Step
				<< " variants=" << Variants << " differentChannels=" << Different << " maxDelta=" << Worst << std::endl;
			Check(Distant && Lod ? Variants > 0 : Variants == 0, "wrong visual distance tier");
			Check(!Different, "fine-only and LOD captures differ");
			std::ofstream ImageFile(std::string(Step) + ".ppm", std::ios::binary);
			ImageFile << "P6\n" << Width << " " << Height << "\n255\n";
			ImageFile.write(reinterpret_cast<const char *>(Image.RgbPixels.data()), Image.RgbPixels.size());
			Check(ImageFile.good(), "image save failed");
			return std::move(Image.RgbPixels);
		};
		const int Center = World.Side / 2;
		const auto Near = Compare("Near", false);
		const auto Far = Compare("Far", true);
		World.Edit(*World.Board, true, true, Center, Center);
		const auto Cut = Compare("PixelCut", true);
		Check(Cut != Far, "board change invisible");
		World.Edit(*World.Quarry, false, true, Center, Center);
		Check(Compare("BothCut", true) != Cut, "quarry change invisible");
		if (World.Side == 64) Check(Compare("Junction", false) != Near, "missing near junction");
		World.Edit(*World.Quarry, false, false, Center, Center);
		World.Edit(*World.Board, true, false, Center, Center);
		Check(Compare("Replaced", true) == Far, "far restoration mismatch");
		Check(Compare("Returned", false) == Near, "near restoration mismatch");
		if (World.Side == 64) {
			Check(World.Burst(0, "inside") == -128, "missing interior mining");
			Check(Compare("Interior", false) != Near, "missing near interior");
			Check(Compare("InteriorFar", true) != Far, "missing far interior");
			Check(World.Burst(8, "inside") == 128, "missing interior placement");
			Check(Compare("Placed", false) == Near, "interior near restoration mismatch");
			Check(Compare("PlacedFar", true) == Far, "interior far restoration mismatch");
		}
	}
}
