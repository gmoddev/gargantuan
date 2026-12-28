// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/Engine.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Edge {
	using namespace gargantuan;
	using namespace std::chrono_literals;
	using Clock = std::chrono::steady_clock;

	void Check(bool Condition, std::string Message);
	std::string Read(std::string_view File);
	std::string Section(std::string_view Source, std::string_view Label);
	void AddModule(const std::shared_ptr<DataModel> &World, std::string Name, std::string Source);
	void ConfigureWorld(const std::shared_ptr<DataModel> &World);

	struct Probe {
		std::string Id;
		int Number;
		std::string Source;
		std::string Support;
		Clock::time_point Now = Clock::time_point{} + 100s;
		Clock::time_point Deadline = Clock::now() + 35s;
		int Steps = 0;
		int Finishes = 0;
		std::vector<std::string> Actions;
		std::vector<std::string> Observations;
		std::vector<std::string> Problems;
		std::vector<std::string> Specials;
		explicit Probe(const std::string &Id);
		void Attach(Engine &Runtime, std::string Role = {});
		void Receive(const std::string &Role, const std::string &Level, const std::string &Message);
		void Verify() const;
		void Tick();
		std::shared_ptr<Script> Start(
			Engine &Runtime,
			const std::string &Text,
			Enums::RunContext Context = Enums::RunContext::Server,
			bool Wrap = true
		);
		void Await(const std::function<void()> &Advance, int Count);
	};

	void Local(Probe &Case);
	void Peers(Probe &Case);
} // namespace Edge
