// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderPublication.hpp"

namespace gargantuan {
    // Camera contribution only. Do not change the projected object's lifetime,
    // query/collision identity or its independently authored CastShadow policy.
    inline bool HasCameraContribution(const RenderItem &Item) noexcept {
        return Item.Color.a > 0.0f;
    }
    inline bool HasCameraContribution(const RenderMaterialState &Material) noexcept {
        // Opaque/masked material alpha has its own shader semantics. Part-level
        // transparency is checked separately, including masked cutoff zero.
        return Material.OpacityMode != RenderOpacityMode::Transparent || Material.BaseColorFactor.a > 0.0f;
    }
}
