#pragma once

#include "gargantuan/population/PopulationRuntime.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace gargantuan::population {

	enum class ZoneShape : std::uint8_t { Box, Sphere };
	struct ZoneDefinition {
		std::uint64_t Id = 0;
		ZoneShape Shape = ZoneShape::Box;
		LogicalPosition Center;
		// Box half extents, or sphere radius in X. All sizes must be finite/positive.
		LogicalPosition Extents{1, 1, 1};
		bool operator==(const ZoneDefinition &) const = default;
	};

	struct ZoneMembership {
		std::uint64_t Revision = 0;
		std::uint64_t Bits = 0;
	};

	struct ZoneChanges {
		Status Code = Status::Ok;
		std::vector<std::uint64_t> Entered;
		std::vector<std::uint64_t> Left;
		ZoneMembership Current;
	};

	// Small, explicitly bounded logical-zone set in one ordinary default space.
	// Does not own population records, Instances, physical pose, or simulation partitions.
	class GameplayZones final {
	  public:
		static constexpr std::uint32_t MaximumZones = 64;
		[[nodiscard]] Status Put(const ZoneDefinition &Definition, std::uint64_t ExpectedRevision);
		[[nodiscard]] Status Remove(std::uint64_t Id, std::uint64_t ExpectedRevision);
		[[nodiscard]] std::vector<ZoneDefinition> GetDefinitions() const;
		[[nodiscard]] ZoneMembership GetMembership(LogicalPosition Position) const;
		[[nodiscard]] std::vector<std::uint64_t> GetIds(ZoneMembership Membership) const;
		// Different zone revisions need an explicit query resync, never invented crossing events.
		[[nodiscard]] ZoneChanges Compare(ZoneMembership Previous, LogicalPosition Position) const;
		[[nodiscard]] std::uint64_t GetRevision() const { return Revision; }
		[[nodiscard]] bool Contains(std::uint64_t Id, LogicalPosition Position) const;
		[[nodiscard]] static bool IsValid(LogicalPosition Position);
	  private:
		std::array<ZoneDefinition, MaximumZones> Definitions{};
		std::uint64_t Revision = 1;
	};
}
