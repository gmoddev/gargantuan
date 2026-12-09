// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/terrain/Types.hpp"
#include "gargantuan/runtime/TerrainMaterialField.hpp"

#include <cstdint>
#include <array>
#include <span>
#include <stop_token>
#include <memory>
#include <vector>

namespace gargantuan::terrain {
	struct SurfacePoint {
		float X{}, Y{}, Z{};
		bool operator==(const SurfacePoint &) const = default;
	};

	struct SurfaceVertex {
		SurfacePoint Position;
		SurfacePoint Normal;
		MaterialId Material{};
		// Index into the halo sample span. Geometry can survive a material-only revision.
		std::uint32_t MaterialSample{};
		// For a lattice-edge crossing, the local integer start along the varying axis.
		std::uint8_t EdgeStart{};
		std::uint8_t EdgeAxis{3};
		bool operator==(const SurfaceVertex &) const = default;
	};

	struct SurfaceInput {
		// X-fast order over [-1, Cells + 1] in each axis, including a central-difference halo.
		std::span<const Sample> Samples;
		std::uint32_t CellsX{}, CellsY{}, CellsZ{};
		double Spacing{1.0};
		bool CaptureMaterials{};
	};

	struct SurfaceMaterialField {
		// Immutable derived representation. Palette indices include exact air IDs;
		// larger identity sets use Direct without truncation.
		std::vector<MaterialId> Palette;
		std::vector<std::uint8_t> Indices;
		std::vector<MaterialId> Direct;
		[[nodiscard]] std::size_t Size()const{return Direct.empty()?Indices.size():Direct.size();}
		[[nodiscard]] MaterialId Get(std::size_t Index)const{return Direct.empty()?Palette[Indices[Index]]:Direct[Index];}
		[[nodiscard]] bool IsValid()const{
			if(!Direct.empty())return Palette.empty()&&Indices.empty();
			if(Palette.size()>256||Indices.empty()!=Palette.empty())return false;
			for(const auto Index:Indices)if(Index>=Palette.size())return false;
			return true;
		}
	};
	[[nodiscard]] inline std::size_t GetSharedSurfaceMaterialFieldBytes(const SurfaceMaterialField &Field){
		return sizeof(Field)+Field.Palette.capacity()*sizeof(MaterialId)+Field.Indices.capacity()+Field.Direct.capacity()*sizeof(MaterialId);
	}
	struct SurfaceMaterialTransitionView {
		TerrainMaterialFieldView Chart;
		std::shared_ptr<const SurfaceMaterialField> Field;
	};
	struct SurfaceMaterialTransitions {
		TerrainMaterialTransitionLayout Layout;
		std::vector<SurfaceMaterialTransitionView> Views;
	};
	[[nodiscard]] inline bool IsSurfaceMaterialTransitionsValid(const SurfaceMaterialTransitions&Value,double Spacing){
		if(!IsTerrainMaterialTransitionLayoutValid(Value.Layout,Value.Views.size(),Spacing))return false;
		for(std::size_t I=0;I<Value.Views.size();++I){const auto&View=Value.Views[I];
            if(!View.Field||!View.Field->IsValid()||!IsTerrainMaterialViewValid(View.Chart,View.Field->Size())||!IsTerrainMaterialRegionWidthValid(Value.Layout.Widths[I],View.Chart)||
				(I&&!TerrainMaterialViewBefore(Value.Views[I-1].Chart,View.Chart)))return false;}
		return true;
	}
	[[nodiscard]] inline std::size_t GetSurfaceMaterialTransitionBytes(const SurfaceMaterialTransitions&Value){
		std::size_t Bytes=sizeof(Value)+Value.Views.capacity()*sizeof(SurfaceMaterialTransitionView);
		for(std::size_t I=0;I<Value.Views.size();++I){bool Seen=false;
			for(std::size_t J=0;J<I;++J)Seen|=Value.Views[I].Field==Value.Views[J].Field;
			if(!Seen&&Value.Views[I].Field)Bytes+=GetSharedSurfaceMaterialFieldBytes(*Value.Views[I].Field);
		}return Bytes;
	}
	struct SurfaceMesh {
		std::vector<SurfaceVertex> Vertices;
		std::vector<std::uint32_t> Indices;
		double Spacing{1.0};
		// Optional immutable visual-only halo, X-fast over [-1, Cells+1].
		// Air is material zero. Density, collision and durable samples are unchanged.
		std::vector<MaterialId> MaterialField;
		std::array<std::uint32_t, 3> MaterialExtent{};
		std::shared_ptr<const SurfaceMaterialField> SharedMaterialField;
		TerrainMaterialFieldMode MaterialMode{TerrainMaterialFieldMode::VolumeV1};
		std::shared_ptr<const SurfaceMaterialTransitions> MaterialTransitions;
	};
	[[nodiscard]] inline std::size_t GetSurfaceMaterialFieldSize(const SurfaceMesh &Mesh){return Mesh.SharedMaterialField?Mesh.SharedMaterialField->Size():Mesh.MaterialField.size();}
	[[nodiscard]] inline MaterialId GetSurfaceMaterial(const SurfaceMesh &Mesh,std::size_t Index){return Mesh.SharedMaterialField?Mesh.SharedMaterialField->Get(Index):Mesh.MaterialField[Index];}
	[[nodiscard]] inline std::size_t GetSurfaceMaterialFieldBytes(const SurfaceMesh &Mesh){return Mesh.MaterialField.capacity()*sizeof(MaterialId)+(Mesh.SharedMaterialField?GetSharedSurfaceMaterialFieldBytes(*Mesh.SharedMaterialField):0)+(Mesh.MaterialTransitions?GetSurfaceMaterialTransitionBytes(*Mesh.MaterialTransitions):0);}
	[[nodiscard]] inline bool AreSurfaceMaterialFieldsEqual(const SurfaceMesh &A,const SurfaceMesh &B){
		if(bool(A.MaterialTransitions)!=bool(B.MaterialTransitions))return false;
		if(A.MaterialTransitions!=B.MaterialTransitions&&A.MaterialTransitions){const auto&X=*A.MaterialTransitions;const auto&Y=*B.MaterialTransitions;
			if(X.Layout!=Y.Layout||X.Views.size()!=Y.Views.size())return false;
			for(std::size_t I=0;I<X.Views.size();++I){const auto&U=X.Views[I];const auto&V=Y.Views[I];
				if(U.Chart!=V.Chart||bool(U.Field)!=bool(V.Field))return false;
				if(U.Field!=V.Field&&U.Field){if(!U.Field->IsValid()||!V.Field->IsValid()||U.Field->Size()!=V.Field->Size())return false;
					for(std::size_t J=0;J<U.Field->Size();++J)if(U.Field->Get(J)!=V.Field->Get(J))return false;}
			}
		}
		if(A.MaterialMode!=B.MaterialMode||A.MaterialExtent!=B.MaterialExtent||GetSurfaceMaterialFieldSize(A)!=GetSurfaceMaterialFieldSize(B))return false;
		if(A.SharedMaterialField==B.SharedMaterialField&&A.MaterialField==B.MaterialField)return true;
		for(std::size_t I=0;I<GetSurfaceMaterialFieldSize(A);++I)if(GetSurfaceMaterial(A,I)!=GetSurfaceMaterial(B,I))return false;
		return true;
	}

	struct SurfaceLimits {
		std::uint32_t MaxCells{32 * 32 * 32};
		std::uint32_t MaxVertices{262144};
		std::uint32_t MaxIndices{32 * 32 * 32 * 12 * 3};
	};

	enum class SurfaceStatus : std::uint8_t {
		Success,
		InvalidInput,
		WorkLimit,
		Canceled,
		AllocationFailure,
		Degenerate,
	};
	// Derived visual meshes only. Canonical extraction remains mutable/unchanged.
	// Success releases duplicate legacy storage; failure preserves the source.
	[[nodiscard]] SurfaceStatus CompactSurfaceMaterialField(SurfaceMesh &Mesh);

	// Owns cells with minima in [0, Cells). All outputs are in chunk-local world units.
	// Success replaces Output, including with an empty mesh. Failure preserves Output.
	[[nodiscard]] SurfaceStatus ExtractSurface(const SurfaceInput &Input, const SurfaceLimits &Limits,
		SurfaceMesh &Output, std::stop_token Stop = {});

	// The caller supplies a paint-only snapshot with the same halo extent and geometry revision.
	// Invalid material sample references leave the existing bindings unchanged.
	[[nodiscard]] SurfaceStatus RefreshSurfaceMaterials(std::span<const Sample> Samples, SurfaceMesh &Mesh);

	struct CollisionSurfacePolicy {
		// Every chunk must use the same inset at one authored spacing to preserve shared edges.
		float MinimumEdgeFraction{1.0f / 64.0f};
		float MinimumAreaSquared{1.0e-10f};
	};

	struct CollisionSurfaceMesh {
		std::vector<SurfacePoint> Positions;
		std::vector<std::uint32_t> Indices;
		std::vector<MaterialId> TriangleMaterials;
		float MaximumDisplacement{};
	};

	// Repositions lattice-edge crossings inside their source edges with a bounded displacement.
	// Keeps all faces and shared boundary edges. Reversals or provider-sized slivers fail atomically.
	[[nodiscard]] SurfaceStatus BuildCollisionSurface(const SurfaceMesh &Source,
		const CollisionSurfacePolicy &Policy, CollisionSurfaceMesh &Output, std::stop_token Stop = {});
}
