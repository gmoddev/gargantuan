// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/scripting/ExecutionBudget.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <luacode.h>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace gargantuan::gridtest {
	inline void Check(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	inline std::string ReadFixture(const char *Path) {
		std::ifstream Input(Path, std::ios::binary);
		Check(Input.good(), "missing Luau fixture");
		return {std::istreambuf_iterator<char>(Input), {}};
	}

	inline void Run(const std::shared_ptr<DataModel> &World, std::string_view Source, const char *Name,
			 RuntimeMode Mode = RuntimeMode::Offline) {
		ScriptEngine Engine(World, [](std::string, std::string Message) { std::cout << Message << '\n'; }, Mode);
		ScriptSecurityScope Scope(Mode == RuntimeMode::NetworkClient ? ScriptSecurityContext::ClientRuntime()
																   : ScriptSecurityContext::ServerRuntime());
		std::size_t Size = 0;
		auto *Bytes = luau_compile(Source.data(), Source.size(), &Engine.CompileOptions, &Size);
		Check(Bytes != nullptr, "Luau compilation failed");
		const int Loaded = luau_load(Engine.L, Name, Bytes, Size, 0);
		std::free(Bytes);
		if (Loaded != LUA_OK || CallGameplay(Engine.L, 0, 0) != LUA_OK) {
			const auto *Message = lua_tostring(Engine.L, -1);
			throw std::runtime_error(std::string(Name) + " " + (Message ? Message : "Luau execution failed"));
		}
	}
}
