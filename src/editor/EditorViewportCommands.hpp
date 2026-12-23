// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include "editor/EditorCommand.hpp"
#include "gargantuan/editor/EditorHost.hpp"

namespace gargantuan {
	// One synchronous request. The host owns the camera, renderer and frame history.
	struct EditorHost::ViewportCommands final {
		EditorHost &Host;
		const editor_detail::EditorCommand &Command;
		const JsonCodec::Json &Params = Command.Params;
		std::shared_ptr<Workspace> Space{};

		[[nodiscard]] std::optional<std::string> TryHandle();
		[[nodiscard]] std::optional<std::string> CheckPresentedFrame(
			const JsonCodec::Json &Identity, const WorldRoot &ViewWorld
		) const;

	  private:
		[[nodiscard]] JsonCodec::Json GraphicsQuality() const;
		[[nodiscard]] JsonCodec::Json CaptureGraphics() const;
		[[nodiscard]] std::string SpatialDomain() const;
		[[nodiscard]] std::string Configure() const;
		[[nodiscard]] std::string SetCamera() const;
		[[nodiscard]] std::string Capture() const;
		[[nodiscard]] std::string Pick() const;
		[[nodiscard]] std::string Gui() const;
		[[nodiscard]] std::string PickGui() const;
		[[nodiscard]] std::string Open() const;
		[[nodiscard]] std::string Close() const;
		[[nodiscard]] std::string Start() const;
		[[nodiscard]] std::string Stop() const;
		[[nodiscard]] std::string State() const;
	};
}
