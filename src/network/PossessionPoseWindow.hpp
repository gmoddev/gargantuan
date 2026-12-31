#pragma once

#include "gargantuan/network/GameplayPose.hpp"

#include <array>
#include <cstdint>
#include <map>

namespace gargantuan::network::detail {
	// The owner has a reserved slot whenever eligible. On a stable saturated
	// view, replace at most one third of the other streams per sample period.
	class PossessionPoseWindow final {
	  public:
		static constexpr std::uint64_t Interval = 3;
		static constexpr std::size_t Step = (MaximumGameplayPoseReplicas - 1) / 3;
		static_assert(Step > 0);

		struct Selection {
			std::array<ObjectId, MaximumGameplayPoseReplicas> Desired{};
			std::size_t Count = 0, Visited = 0;
		};

		template<class Pose, class Eligible, class AllowTurn>
		Selection Select(const std::map<ObjectId, Pose> &Active, ObjectId Owned, std::uint64_t Tick,
			std::uint32_t Slot, Eligible CanPresent, AllowTurn CanRotate) {
			Selection Result;
			if (Owned.IsValid() && Active.contains(Owned) && CanPresent(Owned))
				Result.Desired[Result.Count++] = Owned;
			const auto Room = Result.Desired.size() - Result.Count;
			const bool Due = First.IsValid() && Tick > Changed && Tick - Changed >= (Initial ? 2 : 1) * Interval &&
				Tick % Interval == Slot % Interval;
			// Walk from a full identity, including its generation. A removed cursor
			// resumes at its successor. Inspect each candidate at most once.
			std::array<ObjectId, MaximumGameplayPoseReplicas + Step> Candidates;
			std::size_t Available = 0;
			// Before any rotation, initial inputs can still be arriving across
			// separate polls. Recompute the ordinary ordered prefix so an earlier
			// identity does not wait for a full lap merely because it arrived late.
			auto Next = Initial ? Active.begin() : Active.lower_bound(First);
			while (Result.Visited < Active.size() && Available < Room + (Due ? Step : 1)) {
				if (Next == Active.end()) Next = Active.begin();
				const auto Object = (Next++)->first;
				++Result.Visited;
				if (Object != Owned && CanPresent(Object)) Candidates[Available++] = Object;
			}
			std::size_t Start = 0;
			if (Available <= Room) {
				First = {};
				Initial = true;
			} else {
				if (!First.IsValid()) Changed = Tick;
				if (Due && CanRotate()) {
					Start = Step;
					Changed = Tick;
					Initial = false;
				}
				First = Candidates[Start];
			}
			for (std::size_t I = 0; I < Room && I < Available; ++I) {
				if (Start == Available) Start = 0;
				Result.Desired[Result.Count++] = Candidates[Start++];
			}
			return Result;
		}

	  private:
		ObjectId First;
		std::uint64_t Changed = 0;
		bool Initial = true;
	};
}
