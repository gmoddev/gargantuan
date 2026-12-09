// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/render/RenderProjection.hpp"
#include <algorithm>
#include <cmath>
#include <exception>
#include <vector>

namespace gargantuan {
	// Caller-owned bounded scratch, reused across lights and frames. Camera
	// candidates never participate in this independent light-space query.
	struct SDLShadowVisibilityQuery {
		RenderVisibilityQuery Footprint, NonpositiveW;
		std::vector<RenderVisibilityCandidate> Candidates, Posed, MergeScratch;
		std::uint64_t NodesVisited{}, QueryNanoseconds{}, Queries{};
		[[nodiscard]] std::uint64_t CapacityBytes() const {
			return (Footprint.Candidates.capacity() + NonpositiveW.Candidates.capacity() + Candidates.capacity() +
				Posed.capacity() + MergeScratch.capacity()) *
				sizeof(RenderVisibilityCandidate);
		}
	};

	[[nodiscard]] inline bool QuerySDLShadowVisibility(const RenderProjection &Projection,
		const glm::mat4 &ShadowMatrix, std::uint32_t Resolution, glm::vec3 Origin,
		SDLShadowVisibilityQuery &Query, RenderVisibilityMode Mode = RenderVisibilityMode::Automatic) try {
		Query.Candidates.clear(); Query.Posed.clear(); Query.MergeScratch.clear();
		Query.NodesVisited = Query.QueryNanoseconds = Query.Queries = 0;
		for (int C=0; C<4; ++C) for (int R=0; R<4; ++R)
			if (!std::isfinite(ShadowMatrix[C][R])) return false;
		// Beyond the trusted world-coordinate range, the retained oracle's
		// double(ModelTranslation)-Origin can lose a small translation before
		// light-row cancellation. Algebraically equivalent world planes can then
		// disagree, so preserve the existing relative-origin linear predicate.
		for (int Axis=0; Axis<3; ++Axis)
			if (!std::isfinite(Origin[Axis]) || std::abs(Origin[Axis])>1e6f) return false;
		const auto Rows = glm::transpose(glm::dmat4(ShadowMatrix));
		const auto Guard = 4.0 / std::max(Resolution, 1u);
		RenderBroadClipPlanes Planes{Rows[0] + (1+Guard)*Rows[3], -Rows[0] + (1+Guard)*Rows[3],
			Rows[1] + (1+Guard)*Rows[3], -Rows[1] + (1+Guard)*Rows[3], glm::dvec4(0), glm::dvec4(0)};
		const auto WorldPlane = [&](glm::dvec4 P) {
			P.w -= glm::dot(glm::dvec3(P), glm::dvec3(Origin));
			return P;
		};
		for (auto &Plane : Planes) Plane = WorldPlane(Plane);
		if (!Projection.QueryVisibility(Planes, Query.Footprint, Mode)) return false;
		Query.NodesVisited = Query.Footprint.Statistics.NodesVisited;
		Query.QueryNanoseconds = Query.Footprint.Statistics.QueryNanoseconds + Query.Footprint.Statistics.BuildNanoseconds;
		Query.Queries = 1;
		const auto Population=Projection.GetSize();
		const auto Merge=[&](const auto &A,const auto &B,auto &Output) {
			Output.clear(); Output.reserve(std::min(Population,A.size()+B.size()));
			std::size_t I=0,J=0;
			while (I<A.size() || J<B.size()) {
				if (J==B.size() || (I<A.size() && A[I].Ordinal<B[J].Ordinal)) Output.push_back(A[I++]);
				else if (I==A.size() || B[J].Ordinal<A[I].Ordinal) Output.push_back(B[J++]);
				else {
					if (A[I].Traversal.Object!=B[J].Traversal.Object) return false;
					Output.push_back(A[I++]); ++J;
				}
			}
			return Output.size()<=Population;
		};
		const bool ConstantW = Rows[3].x == 0 && Rows[3].y == 0 && Rows[3].z == 0;
		if (ConstantW && Rows[3].w > 0) {
			Query.Candidates.assign(Query.Footprint.Candidates.begin(), Query.Footprint.Candidates.end());
		} else {
			if (ConstantW) return false;
			// The existing caster oracle retains any bound crossing/behind W=0.
			// Keep the union of that conservative half-space and the light footprint.
			// A perspective cone query alone would incorrectly remove those candidates.
			RenderBroadClipPlanes Behind{};
			Behind[0] = -WorldPlane(Rows[3]);
			if (!Projection.QueryVisibility(Behind, Query.NonpositiveW, Mode)) return false;
			Query.NodesVisited += Query.NonpositiveW.Statistics.NodesVisited;
			Query.QueryNanoseconds += Query.NonpositiveW.Statistics.QueryNanoseconds + Query.NonpositiveW.Statistics.BuildNanoseconds;
			++Query.Queries;
			if (!Merge(Query.Footprint.Candidates,Query.NonpositiveW.Candidates,Query.Candidates)) {
				Query.Candidates.clear(); return false;
			}
		}
		// The retained shadow oracle treats every pose as unknown, including CPU
		// fallback rigs whose posed boxes remain useful for the camera index.
		// Resolve just P pose identities; do not scan all N ordinary objects.
		Query.Posed.reserve(std::min(Population,Projection.GetAnimationPoses().size()));
		for (const auto &[Object,Pose]:Projection.GetAnimationPoses()) {
			(void)Pose;
			const auto Candidate=Projection.GetIndexedVisibilityCandidate(Object);
			if (!Candidate) { Query.Candidates.clear(); return false; }
			Query.Posed.push_back(*Candidate);
		}
		if (!Query.Posed.empty()) {
			std::ranges::sort(Query.Posed,{},&RenderVisibilityCandidate::Ordinal);
			Query.MergeScratch.swap(Query.Candidates);
			if (!Merge(Query.MergeScratch,Query.Posed,Query.Candidates)) { Query.Candidates.clear(); return false; }
		}
		return true;
	} catch (const std::exception &) {
		Query.Candidates.clear(); return false;
	}
}
