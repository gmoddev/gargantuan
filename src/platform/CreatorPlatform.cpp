// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/platform/CreatorPlatform.hpp"
#include "serialization/JsonCodec.hpp"
#include <algorithm>
#include <charconv>
#include <set>
#include <tuple>

namespace gargantuan {
	namespace {
		class NonePlatform final : public ICreatorPlatformProvider {
		  public:
			explicit NonePlatform(std::string Error) : Error(std::move(Error)) {}
			CreatorPlatformCapabilities GetCapabilities() const override { CreatorPlatformCapabilities Value; Value.Error = Error; return Value; }
			std::shared_ptr<PlatformOperation> Submit(PlatformAction, const PlatformRequest &) override {
				auto Op = std::make_shared<PlatformOperation>();
				Op->Result = PlatformResult{Error, "The optional platform provider is unavailable."};
				return Op;
			}
			void Pump() override {}
			void Stop() override {}
		  private:
			std::string Error;
		};
		bool Token(std::string_view Value) {
			return !Value.empty() && Value.size() <= 64 && std::ranges::all_of(Value, [](unsigned char C) {
				return (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9') || C == '_' || C == '-' || C == '.';
			});
		}
	}
	std::shared_ptr<ICreatorPlatformProvider> MakeNoneCreatorPlatform(std::string Error) { return std::make_shared<NonePlatform>(std::move(Error)); }
	bool IsPlatformNumericId(std::string_view Value) {
		if (Value.empty() || Value.size() > 20 || Value.front() == '0') return false;
		std::uint64_t Id = 0;
		const auto Parsed = std::from_chars(Value.data(), Value.data() + Value.size(), Id);
		return Parsed.ec == std::errc{} && Parsed.ptr == Value.data() + Value.size() && Id != 0;
	}
	std::optional<PlatformStructure> ParsePlatformStructure(std::string_view Bytes, std::string_view ProjectId, std::string_view ContentId) {
		if (Bytes.empty() || Bytes.size() > 1'048'576 || !IsPlatformNumericId(ContentId)) return {};
		const auto Json = JsonCodec::Parse(Bytes, 1'048'576, "platform structure");
		if (!Json || !Json->is_object() || Json->size() != 5 || !Json->contains("Format") || !(*Json)["Format"].is_string() || (*Json)["Format"] != "GargantuanStructure" ||
			!Json->contains("ProjectId") || !(*Json)["ProjectId"].is_string() || (*Json)["ProjectId"].get_ref<const std::string &>() != ProjectId || !Json->contains("Version") || (*Json)["Version"] != 1 ||
			!Json->contains("SchemaVersion") || (*Json)["SchemaVersion"] != 1 || !Json->contains("Cells")) return {};
		const auto &Cells = (*Json)["Cells"];
		if (!Cells.is_array() || Cells.empty() || Cells.size() > 4096) return {};
		PlatformStructure Result;
		Result.ContentId = ContentId; Result.ProjectId = ProjectId;
		Result.Cells.reserve(Cells.size());
		std::set<std::tuple<int, int, int>> Positions;
		for (const auto &Cell : Cells) {
			if (!Cell.is_object() || Cell.size() != 5 || !Cell.contains("Block") || !Cell["Block"].is_string() ||
				!Token(Cell["Block"].get_ref<const std::string &>())) return {};
			StructureCell Value;
			const auto Read = [&](const char *Key, int Minimum, int Maximum, int &Output) {
				if (!Cell.contains(Key) || !Cell[Key].is_number_integer()) return false;
				if (Cell[Key].is_number_unsigned() && Cell[Key].get<std::uint64_t>() > static_cast<unsigned>(Maximum)) return false;
				const auto Number = Cell[Key].get<std::int64_t>();
				if (Number < Minimum || Number > Maximum) return false;
				Output = static_cast<int>(Number); return true;
			};
			int Rotation = 0;
			if (!Read("X", -4096, 4096, Value.X) || !Read("Y", -4096, 4096, Value.Y) || !Read("Z", -4096, 4096, Value.Z) ||
				!Read("Rotation", 0, 3, Rotation) || !Positions.emplace(Value.X, Value.Y, Value.Z).second) return {};
			Value.Rotation = static_cast<unsigned>(Rotation); Value.Block = Cell["Block"].get<std::string>();
			Result.Cells.push_back(std::move(Value));
		}
		return Result;
	}
}
