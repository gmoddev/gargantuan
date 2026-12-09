#include "gargantuan/assets/PreparedMeshCooker.hpp"
#include <meshoptimizer.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <mutex>
#include <new>

namespace gargantuan {
namespace {
	struct Scratch {std::size_t Live{},Peak{};};
	thread_local Scratch *CurrentScratch=nullptr;
	struct alignas(std::max_align_t) Allocation {Scratch *Owner;std::size_t Bytes;};
	void *MESHOPTIMIZER_ALLOC_CALLCONV Allocate(std::size_t Bytes) {
		if (!CurrentScratch || Bytes>PreparedMeshScratchBytes-CurrentScratch->Live) throw std::bad_alloc();
		auto *Header=static_cast<Allocation *>(std::malloc(sizeof(Allocation)+Bytes));
		if (!Header) throw std::bad_alloc();
		Header->Owner=CurrentScratch; Header->Bytes=Bytes;
		CurrentScratch->Live+=Bytes; CurrentScratch->Peak=std::max(CurrentScratch->Peak,CurrentScratch->Live);
		return Header+1;
	}
	void MESHOPTIMIZER_ALLOC_CALLCONV Deallocate(void *Pointer) {
		if (!Pointer) return;
		auto *Header=static_cast<Allocation *>(Pointer)-1;
		Header->Owner->Live-=Header->Bytes; std::free(Header);
	}
	bool Finite(const RenderVertex &Value) {
		for (int I=0;I<3;++I) if (!std::isfinite(Value.Position[I]) || !std::isfinite(Value.Normal[I])) return false;
		for (int I=0;I<4;++I) if (!std::isfinite(Value.Tangent[I])) return false;
		return std::isfinite(Value.TextureCoordinate.x) && std::isfinite(Value.TextureCoordinate.y);
	}
}
	std::size_t GetPreparedMeshBytes(const AssetPreparedMesh &Value) {
		std::size_t Bytes=sizeof(Value)+Value.Levels.capacity()*sizeof(AssetPreparedMeshLevel);
		for (const auto &Level:Value.Levels) {
			if (Level.Mesh.Vertices) Bytes+=Level.Mesh.Vertices->capacity()*sizeof(RenderVertex);
			if (Level.Mesh.Indices) Bytes+=Level.Mesh.Indices->capacity()*sizeof(std::uint32_t);
			if (Level.Mesh.Primitives) Bytes+=Level.Mesh.Primitives->capacity()*sizeof(ImportedMeshPrimitive);
			if (Level.SourceVertices) Bytes+=Level.SourceVertices->capacity()*sizeof(std::uint32_t);
		}
		return Bytes;
	}
	std::size_t GetPreparedMeshWorkBytes(const ImportedMesh &Value) {
		if (!Value.Vertices || !Value.Indices || Value.Vertices->size()>MaximumPreparedMeshVertices ||
			Value.Indices->size()>MaximumPreparedMeshIndices) return std::numeric_limits<std::size_t>::max();
		// Both outputs, compaction/attribute/index scratch, encoded output and
		// bounded upstream scratch. Canonical input pin is charged separately.
		return PreparedMeshScratchBytes+65536+Value.Vertices->size()*(4*sizeof(RenderVertex)+64)+
			Value.Indices->size()*32+(Value.Primitives?Value.Primitives->size():1)*256;
	}
	std::expected<std::shared_ptr<const AssetPreparedMesh>,std::string> CookPreparedMesh(
		const ImportedMesh &Source,const AssetContentId &Content,const AssetCancellationToken &Cancellation) {
		try {
			if (!Content.IsValid() || !Source.Vertices || !Source.Indices || Source.Skeleton || Source.SkinInfluences ||
				Source.Vertices->empty() || Source.Indices->empty() || Source.Indices->size()%3 ||
				Source.Vertices->size()>MaximumPreparedMeshVertices || Source.Indices->size()>MaximumPreparedMeshIndices)
				return std::unexpected("[Assets:MeshLOD] source is outside static preparation bounds");
			if (Cancellation.IsCancelled()) return std::unexpected("[Assets:MeshLOD] cancelled");
			for (const auto &Vertex:*Source.Vertices) if (!Finite(Vertex)) return std::unexpected("[Assets:MeshLOD] nonfinite source");
			for (auto Index:*Source.Indices) if (Index>=Source.Vertices->size()) return std::unexpected("[Assets:MeshLOD] source index range");
			const std::vector<ImportedMeshPrimitive> Implicit{{0,std::uint32_t(Source.Indices->size()),std::nullopt}};
			const auto &Primitives=Source.Primitives?*Source.Primitives:Implicit;
			std::size_t End=0;
			if (Primitives.empty() || Primitives.size()>AssetLimits::MaximumMeshSubmeshes) return std::unexpected("[Assets:MeshLOD] primitive bound");
			for (const auto &Primitive:Primitives) {
				if (Primitive.FirstIndex!=End || !Primitive.IndexCount || Primitive.IndexCount%3 ||
					Primitive.IndexCount>Source.Indices->size()-End) return std::unexpected("[Assets:MeshLOD] incomplete primitive partition");
				End+=Primitive.IndexCount;
			}
			if (End!=Source.Indices->size()) return std::unexpected("[Assets:MeshLOD] incomplete source coverage");
			static std::once_flag AllocatorOnce;
			std::call_once(AllocatorOnce,[]{meshopt_setAllocator(Allocate,Deallocate);});
			Scratch ScratchState;
			struct Scope {Scratch *Previous;~Scope(){CurrentScratch=Previous;}} Restore{CurrentScratch};
			CurrentScratch=&ScratchState;
			const float Scale=meshopt_simplifyScale(&Source.Vertices->front().Position.x,Source.Vertices->size(),sizeof(RenderVertex));
			if (!std::isfinite(Scale) || Scale<=0) return std::unexpected("[Assets:MeshLOD] degenerate source extent");
			std::vector<float> Attributes;
			Attributes.reserve(Source.Vertices->size()*9);
			for (const auto &Vertex:*Source.Vertices) {
				for (int I=0;I<3;++I) Attributes.push_back(Vertex.Normal[I]);
				for (int I=0;I<4;++I) Attributes.push_back(Vertex.Tangent[I]);
				Attributes.push_back(Vertex.TextureCoordinate.x);Attributes.push_back(Vertex.TextureCoordinate.y);
			}
			constexpr float Weights[9]{.5f,.5f,.5f,.1f,.1f,.1f,.1f,1,1};
			auto Result=std::make_shared<AssetPreparedMesh>();Result->SourceContent=Content;
			Result->Levels.reserve(2);
			const auto Deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
			std::size_t Previous=Source.Indices->size();float PreviousError=0;
			for (unsigned LevelIndex=0;LevelIndex<2;++LevelIndex) {
				std::vector<std::uint32_t> OriginalIndices;
				OriginalIndices.reserve(Source.Indices->size());
				auto Ranges=std::make_shared<std::vector<ImportedMeshPrimitive>>();Ranges->reserve(Primitives.size());
				float Error=0;
				for (const auto &Primitive:Primitives) {
					if (Cancellation.IsCancelled() || std::chrono::steady_clock::now()>Deadline)
						return std::unexpected("[Assets:MeshLOD] cancelled or preparation deadline");
					std::vector<std::uint32_t> Reduced(Primitive.IndexCount);
					float PrimitiveError=0;
					const auto Target=std::max<std::size_t>(3,(Primitive.IndexCount>>(LevelIndex+1))/3*3);
					const auto Count=meshopt_simplifyWithAttributes(Reduced.data(),Source.Indices->data()+Primitive.FirstIndex,
						Primitive.IndexCount,&Source.Vertices->front().Position.x,Source.Vertices->size(),sizeof(RenderVertex),
						Attributes.data(),9*sizeof(float),Weights,9,nullptr,Target,LevelIndex?.015f:.005f,
						meshopt_SimplifyLockBorder,&PrimitiveError);
					if (!Count || Count%3 || Count>Primitive.IndexCount || !std::isfinite(PrimitiveError))
						return std::unexpected("[Assets:MeshLOD] simplifier did not preserve a complete primitive");
					Ranges->push_back({std::uint32_t(OriginalIndices.size()),std::uint32_t(Count),Primitive.Material});
					OriginalIndices.insert(OriginalIndices.end(),Reduced.begin(),Reduced.begin()+Count);
					Error=std::max(Error,PrimitiveError*Scale);
				}
				if (OriginalIndices.size()>=Previous || OriginalIndices.size()>Source.Indices->size()*9/10) break;
				std::vector<std::uint32_t> Remap(Source.Vertices->size(),std::numeric_limits<std::uint32_t>::max());
				std::size_t Unique=0;for (auto Index:OriginalIndices) {
					if (Index>=Remap.size()) return std::unexpected("[Assets:MeshLOD] invalid simplified source index");
					if (Remap[Index]==std::numeric_limits<std::uint32_t>::max()) Remap[Index]=std::uint32_t(Unique++);
				}
				auto Vertices=std::make_shared<std::vector<RenderVertex>>();Vertices->reserve(Unique);
				auto Mapping=std::make_shared<std::vector<std::uint32_t>>();Mapping->reserve(Unique);
				auto Indices=std::make_shared<std::vector<std::uint32_t>>();Indices->reserve(OriginalIndices.size());
				std::fill(Remap.begin(),Remap.end(),std::numeric_limits<std::uint32_t>::max());
				RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
				for (auto Index:OriginalIndices) {
					if (Remap[Index]==std::numeric_limits<std::uint32_t>::max()) {
						Remap[Index]=std::uint32_t(Vertices->size());Mapping->push_back(Index);Vertices->push_back(Source.Vertices->at(Index));
						Bounds.Minimum=glm::min(Bounds.Minimum,Vertices->back().Position);Bounds.Maximum=glm::max(Bounds.Maximum,Vertices->back().Position);
					}
					Indices->push_back(Remap[Index]);
				}
				AssetPreparedMeshLevel Level;Level.Mesh.Vertices=Vertices;Level.Mesh.Indices=Indices;Level.Mesh.Bounds=Bounds;
				Level.Mesh.SubmeshCount=std::uint32_t(Ranges->size());Level.Mesh.Primitives=Ranges;Level.SourceVertices=Mapping;
				Level.EstimatedLocalError=std::max(Error,PreviousError);PreviousError=Level.EstimatedLocalError;Previous=Indices->size();
				Result->Levels.push_back(std::move(Level));
			}
			if (Cancellation.IsCancelled() || Result->Levels.empty()) return std::unexpected("[Assets:MeshLOD] cancelled or no useful reduction");
			return Result;
		} catch (const std::exception &Failure) {return std::unexpected(std::string("[Assets:MeshLOD] bounded cook fallback: ")+Failure.what());}
	}
}
