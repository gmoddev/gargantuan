// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/runtime/PlayerSettings.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"

namespace gargantuan {
	[[nodiscard]] inline PlayerVisualDistanceState ResolvePlayerVisualDistance(double Requested,double AuthoredFar,
		const WorldVisualPolicy *Policy) {
		PlayerVisualDistanceState Result;
		if (!IsValidPlayerVisualDistance(Requested) || !std::isfinite(AuthoredFar) || AuthoredFar<=0) return Result;
		Result.VisualDistanceAvailable=true;
		Result.VisualDistanceMode=PlayerVisualDistanceMode::CameraOnly;
		Result.EffectiveRenderDistance=Requested>0?std::min(AuthoredFar,Requested):AuthoredFar;
		if (Policy && Policy->Enabled) {
			Result.RenderDistanceMaximum=Policy->MaximumDistance;
			Result.EffectiveRenderDistance=std::min(Result.EffectiveRenderDistance,Policy->MaximumDistance);
			if (Policy->TerrainLod) Result.VisualDistanceMode=PlayerVisualDistanceMode::NativeVisualDemand;
		}
		return Result;
	}
	[[nodiscard]] inline RenderCameraInput MakePlayerVisualDemandCamera(const RenderCameraInput &Authored,
		const PlayerVisualDistanceState &State) {
		auto Result=Authored;
		if (State.VisualDistanceAvailable) {
			auto Far=static_cast<float>(State.EffectiveRenderDistance);
			if (static_cast<double>(Far)>State.EffectiveRenderDistance) Far=std::nextafter(Far,0.f);
			Result.FarPlane=std::min(Result.FarPlane,Far);
		}
		return Result;
	}
}
