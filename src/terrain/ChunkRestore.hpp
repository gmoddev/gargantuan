// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/terrain/Field.hpp"

#include <array>
#include <stop_token>

namespace gargantuan::terrain {
    enum class ChunkCodecError;

    namespace field_detail {
        // A detached, previously absent chunk. Only the canonical decoder can
        // create this sink. Its partial page never escapes a rejected input.
        class ChunkRestore {
        public:
            [[nodiscard]] static std::expected<PreparedEdit, ChunkCodecError> Decode(
                std::span<const std::uint8_t> Bytes, ChunkKey Key, Snapshot Base, std::stop_token Stop);
            void Add(std::size_t Index, const std::array<Sample, BrickSide * BrickSide * BrickSide> &Samples);

        private:
            explicit ChunkRestore(BrickStorageMode Mode) : Storage(Mode) {}
            [[nodiscard]] PreparedEdit Finish(Snapshot Base);

            BrickStorageMode Storage;
            std::shared_ptr<Page> Data;
        };
    }
}
