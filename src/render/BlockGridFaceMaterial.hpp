#pragma once
#include "gargantuan/blockgrid/Assets.hpp"
#include "gargantuan/blockgrid/Field.hpp"

namespace gargantuan {
	inline RenderMaterialState BlockGridCubeFaceMaterial(const blockgrid::Field &Field,blockgrid::Cell Cell,
		unsigned Face,RenderMaterialState Material) {
		if (!Material.DoubleSided || Face>=6) return Material;
		const auto Current=Field.Get(Cell);
		const auto &Own=Field.GetDefinition(Current.Definition);
		// An opaque current cube suppresses the opposing face; there is then no
		// replacement front to justify removing this authored back.
		if (!Own.Assets || !Own.Assets->Resolved || Own.Assets->Resolved->FullyOpaque) return Material;
		std::array<std::int32_t,3> Position{Cell.X,Cell.Y,Cell.Z};
		Position[Face/2]+=(Face&1)?-1:1;
		const blockgrid::Cell Neighbor{Position[0],Position[1],Position[2]};
		if (!blockgrid::ValidCell(Neighbor)) return Material;
		const auto Block=Field.Get(Neighbor);
		if (Block.Definition==blockgrid::Air) return Material;
		const auto &Definition=Field.GetDefinition(Block.Definition);
		if (Definition.Geometry!=blockgrid::Shape::Cube || !Definition.Assets ||
			!Definition.Assets->Resolved || Definition.Assets->Resolved->VisualMesh) return Material;
		unsigned LocalFace=0;
		while (LocalFace<6 && blockgrid::RotateFace(LocalFace,Block.Orientation)!=(Face^1)) ++LocalFace;
		// Both fronts retain their authored UV/material. Only a redundant back
		// behind the neighbor's guaranteed fully covered front is withdrawn.
		if (LocalFace<6 && Definition.Assets->Resolved->FullPixelCoverage[LocalFace]) Material.DoubleSided=false;
		return Material;
	}
}
