#include "gargantuan/assets/PreparedMeshCooker.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace gargantuan {
namespace {
	constexpr std::array<std::uint8_t,8> Magic{'G','A','R','G','L','O','D','1'};
	AssetContentId Recipe() {
		constexpr std::string_view Text="MeshLOD1|9e1f07b159d3cb777f1c67ed31fc11fd117986f4|LockBorder|normal=.5|tangent=.1|uv=1|ratio=.5,.25|error=.005,.015|source-vertex-subset";
		return AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Text.data()),Text.size()));
	}
	void Put(std::vector<std::uint8_t> &Bytes,std::uint32_t Value) {for (int I=0;I<4;++I) Bytes.push_back(std::uint8_t(Value>>(8*I)));}
	struct Reader {
		std::span<const std::uint8_t> Bytes;std::size_t Position{};
		std::uint32_t Get() {
			if (Position>Bytes.size() || Bytes.size()-Position<4) throw std::invalid_argument("truncated geometry artifact");
			std::uint32_t Value=0;for (int I=0;I<4;++I) Value|=std::uint32_t(Bytes[Position++])<<(8*I);return Value;
		}
	};
}
	std::expected<std::shared_ptr<const std::vector<std::uint8_t>>,std::string> EncodePreparedMesh(const AssetPreparedMesh &Value) {
		try {
			if (Value.RecipeVersion!=1 || !Value.SourceContent.IsValid() || Value.Levels.empty() || Value.Levels.size()>2)
				return std::unexpected("[Assets:MeshLOD] invalid prepared bundle");
			auto Bytes=std::make_shared<std::vector<std::uint8_t>>();Bytes->insert(Bytes->end(),Magic.begin(),Magic.end());
			Bytes->insert(Bytes->end(),Value.SourceContent.Bytes.begin(),Value.SourceContent.Bytes.end());
			const auto Key=Recipe();Bytes->insert(Bytes->end(),Key.Bytes.begin(),Key.Bytes.end());
			Put(*Bytes,1);Put(*Bytes,std::uint32_t(Value.Levels.size()));
			for (const auto &Level:Value.Levels) {
				if (!Level.SourceVertices || !Level.Mesh.Indices || !Level.Mesh.Primitives || Level.SourceVertices->empty() ||
					Level.SourceVertices->size()>MaximumPreparedMeshVertices || Level.Mesh.Indices->empty() ||
					Level.Mesh.Indices->size()>MaximumPreparedMeshIndices || Level.Mesh.Primitives->size()>AssetLimits::MaximumMeshSubmeshes ||
					!std::isfinite(Level.EstimatedLocalError) || Level.EstimatedLocalError<0)
					return std::unexpected("[Assets:MeshLOD] invalid prepared level");
				Put(*Bytes,std::bit_cast<std::uint32_t>(Level.EstimatedLocalError));
				Put(*Bytes,std::uint32_t(Level.SourceVertices->size()));Put(*Bytes,std::uint32_t(Level.Mesh.Indices->size()));
				Put(*Bytes,std::uint32_t(Level.Mesh.Primitives->size()));
				for (auto Index:*Level.SourceVertices) Put(*Bytes,Index);
				for (auto Index:*Level.Mesh.Indices) Put(*Bytes,Index);
				for (const auto &Primitive:*Level.Mesh.Primitives) {Put(*Bytes,Primitive.FirstIndex);Put(*Bytes,Primitive.IndexCount);}
			}
			if (Bytes->size()>16*1024*1024) return std::unexpected("[Assets:MeshLOD] artifact bound");
			return Bytes;
		} catch (const std::exception &Failure) {return std::unexpected(std::string("[Assets:MeshLOD] encode fallback: ")+Failure.what());}
	}
	std::expected<std::shared_ptr<const AssetPreparedMesh>,std::string> DecodePreparedMesh(
		std::span<const std::uint8_t> Bytes,const AssetContentId &EncodedContent,const ImportedMesh &Source,
		const AssetContentId &SourceContent,std::size_t MaximumBytes) {
		try {
			if (Bytes.size()<80 || Bytes.size()>16*1024*1024 || AssetContentId::Hash(Bytes)!=EncodedContent ||
				!std::ranges::equal(Bytes.first(8),Magic) || !std::ranges::equal(Bytes.subspan(8,32),SourceContent.Bytes) ||
				!std::ranges::equal(Bytes.subspan(40,32),Recipe().Bytes) || !Source.Vertices || !Source.Indices ||
				Source.Vertices->empty() || Source.Vertices->size()>MaximumPreparedMeshVertices || Source.Skeleton || Source.SkinInfluences ||
				Source.Indices->empty() || Source.Indices->size()>MaximumPreparedMeshIndices)
				return std::unexpected("[Assets:MeshLOD] artifact integrity/source/recipe mismatch");
			Reader Input{Bytes,72};if (Input.Get()!=1) return std::unexpected("[Assets:MeshLOD] unsupported recipe version");
			const auto Count=Input.Get();if (!Count || Count>2) return std::unexpected("[Assets:MeshLOD] level bound");
			const std::vector<ImportedMeshPrimitive> Implicit{{0,std::uint32_t(Source.Indices->size()),std::nullopt}};
			const auto &FineRanges=Source.Primitives?*Source.Primitives:Implicit;
			auto Result=std::make_shared<AssetPreparedMesh>();Result->SourceContent=SourceContent;Result->Levels.reserve(Count);
			std::size_t Required=sizeof(AssetPreparedMesh)+Count*sizeof(AssetPreparedMeshLevel),Previous=Source.Indices->size();
			float PreviousError=0;
			for (unsigned I=0;I<Count;++I) {
				const float Error=std::bit_cast<float>(Input.Get());
				const auto VertexCount=Input.Get(),IndexCount=Input.Get(),PrimitiveCount=Input.Get();
				if (!std::isfinite(Error) || Error<PreviousError || !VertexCount || VertexCount>Source.Vertices->size() ||
					!IndexCount || IndexCount%3 || IndexCount>=Previous || IndexCount>Source.Indices->size()*9/10 ||
					PrimitiveCount!=FineRanges.size() || !PrimitiveCount || PrimitiveCount>AssetLimits::MaximumMeshSubmeshes)
					return std::unexpected("[Assets:MeshLOD] malformed level counts/error");
				const auto Payload=std::size_t(VertexCount)*(sizeof(RenderVertex)+sizeof(std::uint32_t))+
					std::size_t(IndexCount)*sizeof(std::uint32_t)+std::size_t(PrimitiveCount)*sizeof(ImportedMeshPrimitive);
				if (Required>MaximumBytes || Payload>MaximumBytes-Required) return std::unexpected("[Assets:MeshLOD] decoded allowance");
				Required+=Payload;
				const auto RemainingWords=std::size_t(VertexCount)+IndexCount+std::size_t(PrimitiveCount)*2;
				if (Input.Position>Bytes.size() || RemainingWords>(Bytes.size()-Input.Position)/4)
					return std::unexpected("[Assets:MeshLOD] truncated level payload");
				auto Mapping=std::make_shared<std::vector<std::uint32_t>>();Mapping->reserve(VertexCount);
				auto Vertices=std::make_shared<std::vector<RenderVertex>>();Vertices->reserve(VertexCount);
				std::vector<bool> Seen(Source.Vertices->size());
				RenderBounds Bounds{glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
				for (unsigned V=0;V<VertexCount;++V) {
					const auto Index=Input.Get();if (Index>=Source.Vertices->size() || Seen[Index]) return std::unexpected("[Assets:MeshLOD] invalid source vertex mapping");
					Seen[Index]=true;Mapping->push_back(Index);Vertices->push_back(Source.Vertices->at(Index));
					Bounds.Minimum=glm::min(Bounds.Minimum,Vertices->back().Position);Bounds.Maximum=glm::max(Bounds.Maximum,Vertices->back().Position);
				}
				auto Indices=std::make_shared<std::vector<std::uint32_t>>();Indices->reserve(IndexCount);
				std::vector<bool> Referenced(VertexCount);
				for (unsigned J=0;J<IndexCount;++J) {const auto Index=Input.Get();
					if (Index>=VertexCount) return std::unexpected("[Assets:MeshLOD] derived index range");
					Referenced[Index]=true;Indices->push_back(Index);}
				if (std::ranges::any_of(Referenced,[](bool Value){return !Value;})) return std::unexpected("[Assets:MeshLOD] unreferenced derived vertex");
				auto Ranges=std::make_shared<std::vector<ImportedMeshPrimitive>>();Ranges->reserve(PrimitiveCount);
				std::vector<std::uint32_t> Membership(Source.Vertices->size());std::size_t End=0;
				for (unsigned P=0;P<PrimitiveCount;++P) {
					const auto First=Input.Get(),Number=Input.Get();
					if (First!=End || !Number || Number%3 || Number>IndexCount-End) return std::unexpected("[Assets:MeshLOD] primitive partition");
					const auto &Fine=FineRanges[P];
					if (Fine.FirstIndex>Source.Indices->size() || Fine.IndexCount>Source.Indices->size()-Fine.FirstIndex)
						return std::unexpected("[Assets:MeshLOD] source primitive range");
					for (std::size_t J=Fine.FirstIndex;J<std::size_t(Fine.FirstIndex)+Fine.IndexCount;++J) {
						const auto Index=Source.Indices->at(J);if (Index>=Membership.size()) return std::unexpected("[Assets:MeshLOD] source index range");Membership[Index]=P+1;
					}
					for (std::size_t J=First;J<std::size_t(First)+Number;++J)
						if (Membership[Mapping->at(Indices->at(J))]!=P+1) return std::unexpected("[Assets:MeshLOD] cross-material source vertex");
					Ranges->push_back({First,Number,Fine.Material});End+=Number;
				}
				if (End!=IndexCount) return std::unexpected("[Assets:MeshLOD] incomplete derived coverage");
				AssetPreparedMeshLevel Level;Level.Mesh.Vertices=Vertices;Level.Mesh.Indices=Indices;Level.Mesh.Bounds=Bounds;
				Level.Mesh.SubmeshCount=PrimitiveCount;Level.Mesh.Primitives=Ranges;Level.SourceVertices=Mapping;Level.EstimatedLocalError=Error;
				Result->Levels.push_back(std::move(Level));Previous=IndexCount;PreviousError=Error;
			}
			if (Input.Position!=Bytes.size() || GetPreparedMeshBytes(*Result)>MaximumBytes) return std::unexpected("[Assets:MeshLOD] trailing bytes or actual capacity allowance");
			return Result;
		} catch (const std::exception &Failure) {return std::unexpected(std::string("[Assets:MeshLOD] decode fallback: ")+Failure.what());}
	}
}
