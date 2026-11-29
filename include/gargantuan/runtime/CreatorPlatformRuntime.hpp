// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/platform/CreatorPlatform.hpp"
struct lua_State;
namespace gargantuan {
	class ApplicationPresentation;
	class Instance;
	class CreatorPlatformRuntime final {
	  public:
		explicit CreatorPlatformRuntime(std::shared_ptr<ICreatorPlatformProvider> Provider = {});
		~CreatorPlatformRuntime();
		void Pump(ApplicationPresentation &App);
		void Stop();
		[[nodiscard]] CreatorPlatformCapabilities GetCapabilities() const;
		[[nodiscard]] std::shared_ptr<PlatformOperation> Submit(PlatformAction Action, const PlatformRequest &Options = {});
		static int GetCapabilities(lua_State *L, Instance *Receiver);
		static int Request(lua_State *L, Instance *Receiver, PlatformAction Action, bool SessionPage = false);
	  private:
		struct State;
		std::unique_ptr<State> Runtime;
	};
}
