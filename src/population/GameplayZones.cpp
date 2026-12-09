#include "gargantuan/population/GameplayZones.hpp"
#include <cmath>
#include <limits>

namespace gargantuan::population {
	namespace {
		bool Inside(const ZoneDefinition &Zone, LogicalPosition Point) {
			const auto X = Point.X - Zone.Center.X;
			const auto Y = Point.Y - Zone.Center.Y;
			const auto Z = Point.Z - Zone.Center.Z;
			if (Zone.Shape == ZoneShape::Sphere) {
				// hypot avoids intermediate squared-radius overflow.
				const auto Radius = Zone.Extents.X;
				return std::hypot(X, Y, Z) <= Radius;
			}
			return std::abs(X) <= Zone.Extents.X && std::abs(Y) <= Zone.Extents.Y &&
				std::abs(Z) <= Zone.Extents.Z;
		}
	}

	bool GameplayZones::IsValid(LogicalPosition Position) {
		return std::isfinite(Position.X) && std::isfinite(Position.Y) && std::isfinite(Position.Z);
	}

	Status GameplayZones::Put(const ZoneDefinition &Definition, std::uint64_t ExpectedRevision) {
		if (ExpectedRevision != Revision) return Status::RevisionConflict;
		if (Definition.Id == 0 || !IsValid(Definition.Center) || !IsValid(Definition.Extents) ||
			Definition.Extents.X <= 0 || Definition.Extents.Y <= 0 || Definition.Extents.Z <= 0 ||
			(Definition.Shape != ZoneShape::Box && Definition.Shape != ZoneShape::Sphere)) return Status::InvalidArgument;
		ZoneDefinition *Free = nullptr;
		for (auto &Zone : Definitions) {
			if (Zone.Id == Definition.Id) {
				if (Zone == Definition) return Status::Ok;
				if (Revision == std::numeric_limits<std::uint64_t>::max()) return Status::RevisionExhausted;
				Zone = Definition;
				++Revision;
				return Status::Ok;
			}
			if (Zone.Id == 0 && !Free) Free = &Zone;
		}
		if (!Free) return Status::Capacity;
		if (Revision == std::numeric_limits<std::uint64_t>::max()) return Status::RevisionExhausted;
		*Free = Definition;
		++Revision;
		return Status::Ok;
	}

	Status GameplayZones::Remove(std::uint64_t Id, std::uint64_t ExpectedRevision) {
		if (ExpectedRevision != Revision) return Status::RevisionConflict;
		if (Id == 0) return Status::InvalidArgument;
		for (auto &Zone : Definitions) if (Zone.Id == Id) {
			if (Revision == std::numeric_limits<std::uint64_t>::max()) return Status::RevisionExhausted;
			Zone = {};
			++Revision;
			return Status::Ok;
		}
		return Status::NotFound;
	}

	std::vector<ZoneDefinition> GameplayZones::GetDefinitions() const {
		std::vector<ZoneDefinition> Result;
		for (const auto &Zone : Definitions) if (Zone.Id) Result.push_back(Zone);
		return Result;
	}

	ZoneMembership GameplayZones::GetMembership(LogicalPosition Position) const {
		ZoneMembership Result{Revision, 0};
		if (!IsValid(Position)) return Result;
		for (std::size_t Index = 0; Index < Definitions.size(); ++Index)
			if (Definitions[Index].Id && Inside(Definitions[Index], Position)) Result.Bits |= std::uint64_t{1} << Index;
		return Result;
	}

	std::vector<std::uint64_t> GameplayZones::GetIds(ZoneMembership Membership) const {
		std::vector<std::uint64_t> Result;
		if (Membership.Revision != Revision) return Result;
		for (std::size_t Index = 0; Index < Definitions.size(); ++Index)
			if ((Membership.Bits & (std::uint64_t{1} << Index)) && Definitions[Index].Id)
				Result.push_back(Definitions[Index].Id);
		return Result;
	}

	ZoneChanges GameplayZones::Compare(ZoneMembership Previous, LogicalPosition Position) const {
		ZoneChanges Result;
		if (!IsValid(Position)) { Result.Code = Status::InvalidArgument; return Result; }
		Result.Current = GetMembership(Position);
		if (Previous.Revision != Revision) { Result.Code = Status::CursorStale; return Result; }
		Result.Entered = GetIds({Revision, Result.Current.Bits & ~Previous.Bits});
		Result.Left = GetIds({Revision, Previous.Bits & ~Result.Current.Bits});
		return Result;
	}

	bool GameplayZones::Contains(std::uint64_t Id, LogicalPosition Position) const {
		if (!Id || !IsValid(Position)) return false;
		for (const auto &Zone : Definitions) if (Zone.Id == Id) return Inside(Zone, Position);
		return false;
	}
}
