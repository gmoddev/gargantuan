// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/render/RenderProjection.hpp"
#include <cmath>
#include <limits>
#include <algorithm>

namespace gargantuan {
	// Owned by one render view; its caller bounds and retires the per-page entries.
	// Full object generation, fine mesh generation and view lifetime prevent reuse.
	struct RenderGeometrySelectionState {
		ObjectId Object;
		std::optional<RenderMeshIdentity> FineMesh;
		std::uint64_t ViewLifetime{};
		std::shared_ptr<const std::vector<RenderGeometryVariant>> Variants;
		int Selected{-1};
	};

	// Ready must check immutable GPU identity AND topology/vertex revisions. A
	// missing upload always returns null (fine), never an unready distant mesh.
	struct RenderGeometryDistanceOnly {
		bool operator()(const RenderGeometryVariant &Variant, bool) const { return !Variant.UsesProjectedError; }
	};

	// Conservative projection of an ASSUMED local geometric error envelope. The
	// simplifier's input error remains an estimate, not a Hausdorff certificate.
	// Bound W and near-plane Z over all corners plus that error envelope; never
	// use a center-only Jacobian to admit a near-plane or denominator crossing.
	[[nodiscard]] inline std::optional<double> EstimateRenderGeometryErrorPixels(const RenderBounds &Bounds,
		const glm::mat4 &ModelViewProjection, std::uint32_t Width, std::uint32_t Height, float LocalError) {
		if (!Width || !Height || !std::isfinite(LocalError) || LocalError<0) return std::nullopt;
		const glm::dmat4 Matrix(ModelViewProjection);
		for (int Column=0;Column<4;++Column) for (int Row=0;Row<4;++Row)
			if (!std::isfinite(Matrix[Column][Row])) return std::nullopt;
		double MinimumW=std::numeric_limits<double>::infinity(),MinimumZ=MinimumW,MaximumX=0,MaximumY=0;
		for (int Corner=0;Corner<8;++Corner) {
			const auto Clip=Matrix*glm::dvec4(Corner&1?Bounds.Maximum.x:Bounds.Minimum.x,
				Corner&2?Bounds.Maximum.y:Bounds.Minimum.y,Corner&4?Bounds.Maximum.z:Bounds.Minimum.z,1);
			for (int Axis=0;Axis<4;++Axis) if (!std::isfinite(Clip[Axis])) return std::nullopt;
			MinimumW=std::min(MinimumW,Clip.w); MinimumZ=std::min(MinimumZ,Clip.z);
			MaximumX=std::max(MaximumX,std::abs(Clip.x)); MaximumY=std::max(MaximumY,std::abs(Clip.y));
		}
		const auto Envelope=[&](int Row) {
			return double(LocalError)*glm::length(glm::dvec3(Matrix[0][Row],Matrix[1][Row],Matrix[2][Row]));
		};
		const double WError=Envelope(3),Denominator=MinimumW-WError;
		if (!std::isfinite(Denominator) || Denominator<=0 || MinimumZ<=Envelope(2)) return std::nullopt;
		const double X=double(Width)*.5*(Envelope(0)+MaximumX*(WError/MinimumW))/Denominator;
		const double Y=double(Height)*.5*(Envelope(1)+MaximumY*(WError/MinimumW))/Denominator;
		const double Error=std::hypot(X,Y);
		return std::isfinite(Error) && Error>=0 ? std::optional(Error) : std::nullopt;
	}

	template<class ReadyPredicate, class ErrorPredicate=RenderGeometryDistanceOnly>
	[[nodiscard]] const RenderGeometryVariant *SelectRenderGeometryVariant(const RenderProjectedObject &Object,
		std::uint64_t ViewLifetime, float Distance, bool Enabled, ReadyPredicate &&Ready,
		RenderGeometrySelectionState &State, ErrorPredicate ErrorAccepts={}) {
		if (State.Object!=Object.Item.Object || State.FineMesh!=Object.Mesh || State.ViewLifetime!=ViewLifetime ||
			State.Variants!=Object.GeometryVariants) {
			State={Object.Item.Object,Object.Mesh,ViewLifetime,Object.GeometryVariants,-1};
		}
		if (!Enabled || !ViewLifetime || !std::isfinite(Distance) || Distance<0 || !State.Variants) {
			State.Selected=-1; return nullptr;
		}
		const auto &Variants=*State.Variants;
		int Selected=-1;
		for (std::size_t I=0;I<Variants.size();++I)
			if ((Distance>=Variants[I].EnterDistance ||
				(State.Selected==static_cast<int>(I) && Distance>=Variants[I].ExitDistance)) &&
				ErrorAccepts(Variants[I],State.Selected==static_cast<int>(I))) Selected=static_cast<int>(I);
		if (Selected<0 || !Ready(Variants[Selected])) { State.Selected=-1; return nullptr; }
		State.Selected=Selected;
		return &Variants[Selected];
	}
}
