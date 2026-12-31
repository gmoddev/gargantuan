// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/terrain/ChunkCodec.hpp"

namespace gargantuan::terrain::artifact_detail {
    // Applies the full GTCH checks without producing Field writes. A successful
    // false result means canonical air, distinct from a rejected artifact.
    [[nodiscard]] std::expected<bool, ChunkCodecError> ValidateChunkContents(
        std::span<const std::uint8_t> Bytes, ChunkKey Key, GridSpec Grid, std::stop_token Stop = {});
}
