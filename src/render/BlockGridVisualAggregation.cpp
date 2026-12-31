// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "BlockGridVisualAggregation.hpp"
#include "gargantuan/blockgrid/Assets.hpp"

#include <cmath>

namespace gargantuan {
	namespace {
		bool FaceCoveredBy(const blockgrid::Field &Field,blockgrid::Block Block,unsigned Face) {
			if (Block.Definition<=blockgrid::Brick) return Block.Definition!=blockgrid::Air;
			const auto &Definition=Field.GetDefinition(Block.Definition);
			if (Definition.Assets) {
				const auto &View=Definition.Assets->Resolved;
				if (!View || View->VisualMesh || !View->FullyOpaque) return false;
			}
			return (blockgrid::GetGeometry(Definition.Geometry,Block.Orientation).FullFaces & (1u<<(Face^1)))!=0;
		}
	}
	bool BlockGridFaceCovered(const blockgrid::Field &Field, blockgrid::Cell Position, unsigned Face) {
		if (Face >= 6) return false;
		std::array<std::int32_t,3> Neighbor{Position.X,Position.Y,Position.Z};
		Neighbor[Face/2] += (Face&1) ? -1 : 1;
		const blockgrid::Cell Adjacent{Neighbor[0],Neighbor[1],Neighbor[2]};
		if (!blockgrid::ValidCell(Adjacent)) return false;
		return FaceCoveredBy(Field,Field.Get(Adjacent),Face);
	}

	bool BlockGridFaceAggregatable(const blockgrid::Field &Field, blockgrid::Block Value, unsigned Face) {
		if (Value.Definition==blockgrid::Air || Face>=6) return false;
		const auto &Definition=Field.GetDefinition(Value.Definition);
		if (Definition.Geometry!=blockgrid::Shape::Cube) return false;
		if (!Definition.Assets) return true;
		const auto &View=Definition.Assets->Resolved;
		if (!View || View->VisualMesh || !View->FullyOpaque) return false;
		unsigned LocalFace=0;
		while (LocalFace<6 && blockgrid::RotateFace(LocalFace,Value.Orientation)!=Face) ++LocalFace;
		if (LocalFace==6) return false;
		const auto Material=View->FaceMaterials[LocalFace].value_or(View->Material.value_or(RenderMaterialState{}));
		if (Material.OpacityMode!=RenderOpacityMode::Opaque) return false;
		// The shader's world-space projection is independent of cell-local UV resets.
		if (Material.WorldTextureScale>0.f) return true;
		const std::array<bool,5> Active{bool(Material.BaseColorTexture),bool(Material.NormalTexture),
			bool(Material.MetallicRoughnessTexture),bool(Material.EmissiveTexture),bool(Material.OcclusionTexture)};
		const float Scale=Definition.Assets->FaceUV[LocalFace].Scale;
		for (unsigned Slot=0;Slot<Active.size();++Slot) if (Active[Slot]) {
			// Keep the proof exact and bounded: per-cell translations are signed
			// multiples of Scale after the proper cube/quarter-turn rotations.
			if (!std::isfinite(Scale) || Scale<1.f || Scale>64.f || std::floor(Scale)!=Scale) return false;
			const auto Periodic=[&](RenderTextureWrap Wrap) {
				return Wrap==RenderTextureWrap::Repeat ||
					(Wrap==RenderTextureWrap::MirroredRepeat && std::fmod(Scale,2.f)==0.f);
			};
			if (!Periodic(Material.TextureSamplers[Slot].WrapU) || !Periodic(Material.TextureSamplers[Slot].WrapV)) return false;
		}
		return true;
	}

	namespace {
		constexpr unsigned Size = BlockGridVisualPageSize;

		bool ValidPage(blockgrid::Cell Page) {
			return !(Page.X % int(Size) || Page.Y % int(Size) || Page.Z % int(Size))
				&& blockgrid::ValidCell(Page) && blockgrid::ValidCell(
					{Page.X + int(Size) - 1, Page.Y + int(Size) - 1, Page.Z + int(Size) - 1});
		}

		// A one-cell-thick layer needs just two planar sweeps and its edge
		// strips. The same masks handle all six directions of a volume. In
		// either case the outer samples include cells owned by adjacent pages.
		bool Merge(const blockgrid::Field &Field, blockgrid::Cell Minimum, std::array<unsigned, 3> Extent,
			std::span<const blockgrid::Block> Cells, std::size_t MaximumRectangles,
			std::vector<BlockGridFaceRectangle> &Rectangles) {
			std::array<blockgrid::Block, Size * Size> Mask{};
			const std::array<std::int32_t, 3> Origin{Minimum.X, Minimum.Y, Minimum.Z};
			const auto Index = [&](const std::array<int, 3> &Local) {
				return ((Local[2] + 1) * (Extent[1] + 2) + (Local[1] + 1)) * (Extent[0] + 2) + (Local[0] + 1);
			};
			for (unsigned Face=0;Face<6;++Face) {
				const auto Axis=Face/2, U=(Axis+1)%3, V=(Axis+2)%3;
				blockgrid::Block LastValue{}; bool LastEligible=false;
				for (unsigned Slice=0;Slice<Extent[Axis];++Slice) {
					for (unsigned Y=0;Y<Extent[V];++Y) for (unsigned X=0;X<Extent[U];++X) {
						std::array<int,3> Local{}; Local[Axis]=int(Slice); Local[U]=int(X); Local[V]=int(Y);
						const auto Value=Cells[Index(Local)];
						if (Value!=LastValue) { LastValue=Value; LastEligible=BlockGridFaceAggregatable(Field,Value,Face); }
						Local[Axis]+=(Face&1)?-1:1;
						Mask[Y*Size+X]=LastEligible && !FaceCoveredBy(Field,Cells[Index(Local)],Face)
							? Value : blockgrid::Block{};
					}
					for (unsigned Y=0;Y<Extent[V];++Y) for (unsigned X=0;X<Extent[U];++X) {
						const auto Value=Mask[Y*Size+X];
						if (Value.Definition==blockgrid::Air) continue;
						unsigned Width=1, Height=1;
						while (X+Width<Extent[U] && Mask[Y*Size+X+Width]==Value) ++Width;
						while (Y+Height<Extent[V]) {
							bool Equal=true;
							for (unsigned I=0;I<Width;++I) Equal &= Mask[(Y+Height)*Size+X+I]==Value;
							if (!Equal) break;
							++Height;
						}
						if (Rectangles.size()>=MaximumRectangles) { Rectangles.clear(); return false; }
						auto Position=Origin; Position[Axis]+=int(Slice); Position[U]+=int(X); Position[V]+=int(Y);
						Rectangles.push_back({{Position[0],Position[1],Position[2]},Value,Face,Width,Height});
						for (unsigned J=0;J<Height;++J) for (unsigned I=0;I<Width;++I) Mask[(Y+J)*Size+X+I]={};
					}
				}
			}
			return true;
		}
	}

	bool BuildBlockGridFaceRectangles(const blockgrid::Field &Field, blockgrid::Cell Page,
		std::size_t MaximumRectangles, std::vector<BlockGridFaceRectangle> &Rectangles,
		std::optional<blockgrid::Region> Occupied) {
		Rectangles.clear();
		if (!ValidPage(Page)) return false;
		const blockgrid::Cell End{Page.X + int(Size), Page.Y + int(Size), Page.Z + int(Size)};
		const auto [First, Last] = Occupied.value_or(blockgrid::Region{Page, End});
		if (First.X < Page.X || First.Y < Page.Y || First.Z < Page.Z ||
			Last.X > End.X || Last.Y > End.Y || Last.Z > End.Z ||
			First.X >= Last.X || First.Y >= Last.Y || First.Z >= Last.Z) return false;
		const std::array<unsigned, 3> Extent{unsigned(Last.X - First.X), unsigned(Last.Y - First.Y), unsigned(Last.Z - First.Z)};
		std::vector<blockgrid::Block> Halo((Extent[0] + 2) * (Extent[1] + 2) * (Extent[2] + 2));
		std::size_t At = 0;
		for (int Z = First.Z - 1; Z <= Last.Z; ++Z)
			for (int Y = First.Y - 1; Y <= Last.Y; ++Y)
				for (int X = First.X - 1; X <= Last.X; ++X) {
					const blockgrid::Cell Cell{X, Y, Z};
					if (blockgrid::ValidCell(Cell)) Halo[At] = Field.Get(Cell);
					++At;
				}
		return Merge(Field, First, Extent, Halo, MaximumRectangles, Rectangles);
	}

	bool BuildLogicalBlockGridFaceRectangles(const blockgrid::Field &Field, blockgrid::Cell Page,
		std::span<const blockgrid::Block> Cells, std::size_t MaximumRectangles,
		std::vector<BlockGridFaceRectangle> &Rectangles) {
		Rectangles.clear();
		constexpr int Side = int(Size) + 2;
		if (!ValidPage(Page) || Cells.size() != Side * Side * Side) return false;
		for (const auto Value : Cells) if (!blockgrid::ValidBlock(Value) ||
			(Value.Definition > blockgrid::Brick && Value.Definition - blockgrid::Brick > Field.GetDefinitionCount())) return false;
		return Merge(Field, Page, {Size, Size, Size}, Cells, MaximumRectangles, Rectangles);
	}
}
