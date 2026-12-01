// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdint>

namespace gargantuan {
    // One owner resets this at each renderer Draw opportunity. Optional material
    // derivatives and distant meshes share it; mandatory UI/base/near semantic
    // resources do not silently become partial publications.
    struct SDLVisualUploadBudget final {
        static constexpr std::uint64_t MaximumBytes = 2ull * 1024 * 1024;
        static constexpr std::uint32_t MaximumResources = 2;
        static constexpr std::uint32_t MaximumMipPixels = 32768;
        bool Enabled = false;
        std::uint64_t Bytes = MaximumBytes;
        std::uint32_t Resources = MaximumResources;
        std::uint32_t MipPixels = MaximumMipPixels;

        void Reset(bool Active) noexcept {
            Enabled = Active; Bytes = MaximumBytes; Resources = MaximumResources; MipPixels = MaximumMipPixels;
        }
        [[nodiscard]] bool Claim(std::uint64_t ByteCount, std::uint32_t ResourceCount = 0,
            std::uint32_t PixelCount = 0) noexcept {
            if (!Enabled) return true;
            if (ByteCount > Bytes || ResourceCount > Resources || PixelCount > MipPixels) return false;
            Bytes -= ByteCount; Resources -= ResourceCount; MipPixels -= PixelCount;
            return true;
        }
    };
}
