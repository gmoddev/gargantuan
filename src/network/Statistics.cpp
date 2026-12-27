#include "gargantuan/network/Statistics.hpp"

#include <cmath>

namespace gargantuan::network {
	bool NetworkStatistics::IsValid() const {
		if (EstimatedSendRateBytesPerSecond == 0) return false;
		if (EstimatedRoundTripTime && EstimatedRoundTripTime->count() < 0) return false;
		return !MessageLossRatio ||
			(std::isfinite(*MessageLossRatio) && *MessageLossRatio >= 0.0 && *MessageLossRatio <= 1.0);
	}
}
