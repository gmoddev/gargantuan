#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace gargantuan::network {
	struct NetworkStatistics {
		std::optional<std::uint64_t> BytesSent;
		std::optional<std::uint64_t> BytesReceived;
		std::optional<std::uint64_t> MessagesSent;
		std::optional<std::uint64_t> MessagesDelivered;
		std::optional<std::uint64_t> MessagesReceived;
		std::optional<std::uint64_t> DroppedUnreliableMessages;
		std::optional<std::uint64_t> DuplicatedUnreliableMessages;
		std::optional<std::size_t> QueuedReliableBytes;
		std::optional<std::chrono::microseconds> EstimatedRoundTripTime;
		std::optional<double> MessageLossRatio;
		// Positive transport estimate. This is neither an application grant nor measured goodput.
		std::optional<std::uint32_t> EstimatedSendRateBytesPerSecond;

		[[nodiscard]] bool IsValid() const;
	};
}
