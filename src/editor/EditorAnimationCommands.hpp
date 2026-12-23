// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace gargantuan {
	class AnimationPreview;
	class DataModel;
	class EditorViewportRenderer;
	class SharedFrameRing;

	namespace editor_detail {
		struct EditorCommand;

		struct AnimationPreviewJob final {
			std::uint64_t Id = 0;
			std::unique_ptr<AnimationPreview> Scene;
			std::unique_ptr<EditorViewportRenderer> Renderer;
			std::unique_ptr<SharedFrameRing> Ring;
			std::chrono::steady_clock::time_point LastStep = std::chrono::steady_clock::now();

			~AnimationPreviewJob();
		};

		[[nodiscard]] bool IsAnimationCommand(std::string_view Method);
		[[nodiscard]] std::string HandleAnimationCommand(
			const EditorCommand &Command, DataModel *World, bool HasSnapshot,
			std::unique_ptr<AnimationPreviewJob> &Active, std::uint64_t &NextId
		);
	}
}
