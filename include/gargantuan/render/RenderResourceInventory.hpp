// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <array>
#include <cstdint>

namespace gargantuan {
// Read-only local-owner snapshot. Format slots follow RenderPreparedTextureStorage.
// Payload estimates and retained staging capacity are not physical GPU residency.
struct RenderPreparedTextureInventory {
    std::array<std::uint64_t,8> ReadyCounts{},ReadyBytes{},CurrentReadyCounts{},CurrentReadyBytes{};
    std::uint64_t BaseTextureCount=0,BaseTextureLogicalBytes=0;
    std::uint64_t PreparingTextureCount=0,PreparingTextureLogicalBytes=0;
    std::uint64_t PreparedSourceHoldLogicalBytes=0,MaterialViewLedgerLogicalBytes=0;
    std::uint64_t BaseUploadStagingCapacityBytes=0,MaterialUploadRetainedCapacityBytes=0;
};
}
