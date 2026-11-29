// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/platform/CreatorPlatform.hpp"
#include "gargantuan/runtime/CreatorPlatformRuntime.hpp"
#include "platform/PlatformStructureFile.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
	void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
}
int main() {
	using namespace gargantuan;
	const std::string Project = "1234567890abcdef1234567890abcdef";
	const std::string Valid = R"({"Format":"GargantuanStructure","Version":1,"ProjectId":"1234567890abcdef1234567890abcdef","SchemaVersion":1,"Cells":[{"X":0,"Y":-1,"Z":4096,"Block":"Wall.Wood","Rotation":3}]})";
	const auto Root = std::filesystem::temp_directory_path() / ("GargantuanPlatform-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	try {
		const auto Content = ParsePlatformStructure(Valid, Project, "1234");
		Require(Content && Content->Cells.size() == 1 && Content->Cells.front().Block == "Wall.Wood", "valid neutral data structure rejected");
		Require(!ParsePlatformStructure(Valid, "another-game", "1234"), "foreign project data accepted");
		Require(!ParsePlatformStructure(Valid, Project, "../secret"), "invalid provider identity accepted");
		const auto Reject = [&](const std::string &Before, const std::string &After) {
			auto Bad = Valid; const auto At = Bad.find(Before); Require(At != std::string::npos, "invalid test replacement"); Bad.replace(At, Before.size(), After);
			Require(!ParsePlatformStructure(Bad, Project, "1234"), "malformed or executable structure field accepted");
		};
		Reject("\"Version\":1", "\"Version\":2"); Reject("\"SchemaVersion\":1", "\"SchemaVersion\":2");
		Reject("\"X\":0", "\"X\":18446744073709551615"); Reject("\"X\":0", "\"X\":0.5");
		Reject("\"Z\":4096", "\"Z\":4097"); Reject("\"Rotation\":3", "\"Rotation\":4");
		Reject("Wall.Wood", "../../private"); Reject("\"Format\":\"GargantuanStructure\"", "\"Format\":42");
		Reject("\"Rotation\":3", "\"Rotation\":3,\"Script\":\"print(1)\"");
		auto Duplicate = Valid;
		const auto CellStart = Valid.find('[') + 1;
		Duplicate.insert(Duplicate.rfind(']'), "," + Valid.substr(CellStart, Valid.rfind(']') - CellStart));
		Require(!ParsePlatformStructure(Duplicate, Project, "1234"), "duplicate cells accepted");
		Require(!ParsePlatformStructure(std::string(1'048'577, ' '), Project, "1234"), "oversize structure accepted");
		auto None = MakeNoneCreatorPlatform();
		Require(!None->GetCapabilities().Available && None->Submit(PlatformAction::FindLobbies, {})->Result->Code == "Unavailable", "offline provider must fail explicitly");
		struct CountingProvider final : ICreatorPlatformProvider {
			unsigned Calls = 0;
			CreatorPlatformCapabilities GetCapabilities() const override { return {}; }
			std::shared_ptr<PlatformOperation> Submit(PlatformAction, const PlatformRequest &) override { ++Calls; return std::make_shared<PlatformOperation>(); }
			void Pump() override {} void Stop() override {}
		};
		auto Counting = std::make_shared<CountingProvider>();
		CreatorPlatformRuntime Runtime(Counting); Runtime.Stop();
		Require(Runtime.Submit(PlatformAction::FindLobbies)->Result->Code == "Retired" && Counting->Calls == 0,
			"stopped runtime must deny new work even if a custom provider would admit it");
		std::filesystem::create_directories(Root);
		{ std::ofstream File(Root / "structure.gwstructure.json", std::ios::binary); File << Valid; }
		Require(platform_detail::ReadStructureFile(Root) == Valid, "rooted immutable file copy failed");
		std::filesystem::rename(Root / "structure.gwstructure.json", Root / "original.json");
		std::filesystem::create_hard_link(Root / "original.json", Root / "structure.gwstructure.json");
		Require(!platform_detail::ReadStructureFile(Root), "hard-linked content must be denied");
		std::filesystem::remove(Root / "structure.gwstructure.json");
		std::filesystem::create_directories(Root / "structure.gwstructure.json");
		Require(!platform_detail::ReadStructureFile(Root), "directory masquerading as content accepted");
		std::filesystem::remove_all(Root);
		std::cout << "[Platform:Tests] bounded structure parsing and rooted content admission passed\n"; return 0;
	} catch (const std::exception &Error) { std::cerr << "[Platform:Tests] " << Error.what() << '\n'; return 1; }
}
