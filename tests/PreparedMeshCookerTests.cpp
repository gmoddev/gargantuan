#include "gargantuan/assets/PreparedMeshCooker.hpp"
#include <bit>
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace gargantuan;
namespace {
	void Require(bool Value,const char *Message) {if (!Value) throw std::runtime_error(Message);}
	ImportedMesh Grid(unsigned Size,bool Split=false) {
		auto Vertices=std::make_shared<std::vector<RenderVertex>>();
		auto Indices=std::make_shared<std::vector<std::uint32_t>>();
		for (unsigned Y=0;Y<=Size;++Y) for (unsigned X=0;X<=Size;++X)
			Vertices->push_back({.Position={float(X)/Size,float(Y)/Size,0},.Normal={0,0,1},.TextureCoordinate={float(X)/Size,float(Y)/Size}});
		for (unsigned Y=0;Y<Size;++Y) for (unsigned X=0;X<Size;++X) {
			const auto A=Y*(Size+1)+X;for(auto Index:{A,A+1,A+Size+2,A,A+Size+2,A+Size+1}) Indices->push_back(Index);
		}
		auto Ranges=std::make_shared<std::vector<ImportedMeshPrimitive>>();
		if (Split) {const auto Half=std::uint32_t(Indices->size()/2);Ranges->push_back({0,Half,AssetId{1,1}});Ranges->push_back({Half,Half,AssetId{1,2}});}
		else Ranges->push_back({0,std::uint32_t(Indices->size()),std::nullopt});
		ImportedMesh Mesh;Mesh.Vertices=Vertices;Mesh.Indices=Indices;Mesh.Primitives=Ranges;Mesh.SubmeshCount=std::uint32_t(Ranges->size());Mesh.Bounds={{0,0,0},{1,1,0}};return Mesh;
	}
	std::uint32_t Get(const std::vector<std::uint8_t> &Bytes,std::size_t At) {
		std::uint32_t Value=0;for (int I=0;I<4;++I) Value|=std::uint32_t(Bytes.at(At+I))<<(8*I);return Value;
	}
	void Put(std::vector<std::uint8_t> &Bytes,std::size_t At,std::uint32_t Value) {for(int I=0;I<4;++I) Bytes.at(At+I)=std::uint8_t(Value>>(8*I));}
}
int main() {
	try {
		const std::uint8_t Seed[]{1,2,3};const auto Content=AssetContentId::Hash(Seed);
		for (const bool Split:{false,true}) {
			const auto Source=Grid(32,Split);auto Cooked=CookPreparedMesh(Source,Content);
			Require(bool(Cooked),Cooked?"":Cooked.error().c_str());
			Require(!(*Cooked)->Levels.empty() && (*Cooked)->Levels.size()<=2,"level bound");
			for (const auto &Level:(*Cooked)->Levels) {
				Require(Level.Mesh.Indices->size()<Source.Indices->size(),"no triangle reduction");
				for (std::size_t I=0;I<Level.SourceVertices->size();++I) {
					const auto &Fine=Source.Vertices->at(Level.SourceVertices->at(I));const auto &Reduced=Level.Mesh.Vertices->at(I);
					for (int A=0;A<3;++A) Require(std::bit_cast<std::uint32_t>(Fine.Position[A])==std::bit_cast<std::uint32_t>(Reduced.Position[A]) &&
						std::bit_cast<std::uint32_t>(Fine.Normal[A])==std::bit_cast<std::uint32_t>(Reduced.Normal[A]),"position/normal modified");
					Require(Fine.Tangent==Reduced.Tangent && Fine.TextureCoordinate==Reduced.TextureCoordinate,"tangent/UV modified");
				}
			}
			auto Encoded=EncodePreparedMesh(**Cooked);Require(bool(Encoded),"encode failed");
			const auto Id=AssetContentId::Hash(**Encoded);
			auto Decoded=DecodePreparedMesh(**Encoded,Id,Source,Content,16*1024*1024);Require(bool(Decoded),Decoded?"":Decoded.error().c_str());
			auto Reencoded=EncodePreparedMesh(**Decoded);Require(Reencoded && **Reencoded==**Encoded,"lossless source-bound roundtrip failed");
			auto Again=CookPreparedMesh(Source,Content);auto Repeated=Again?EncodePreparedMesh(**Again):std::unexpected(std::string("cook"));
			Require(Repeated && **Repeated==**Encoded,"cook determinism failed");
			Require(!DecodePreparedMesh(**Encoded,Id,Source,AssetContentId::Hash(std::span(Seed,2)),16*1024*1024),"wrong source admitted");
			Require(!DecodePreparedMesh(**Encoded,Id,Source,Content,GetPreparedMeshBytes(**Decoded)-1),"one-byte-short output bound admitted");
			for (const auto Count:{std::size_t(0),std::size_t(79),(*Encoded)->size()-1})
				Require(!DecodePreparedMesh(std::span(**Encoded).first(Count),Id,Source,Content,16*1024*1024),"truncated integrity admitted");
			for (int Mutation=0;Mutation<4;++Mutation) {
				auto Bad=**Encoded;
				if (Mutation==0) Put(Bad,76,3);
				if (Mutation==1) Put(Bad,84,MaximumPreparedMeshVertices+1);
				if (Mutation==2) Put(Bad,96,Get(Bad,100));
				if (Mutation==3) Put(Bad,96+std::size_t(Get(Bad,84))*4,std::numeric_limits<std::uint32_t>::max());
				Require(!DecodePreparedMesh(Bad,AssetContentId::Hash(Bad),Source,Content,16*1024*1024),"malformed prepared layout admitted");
			}
			std::cout<<"[Assets:MeshLOD] sourceTriangles="<<Source.Indices->size()/3<<" levels="<<(*Cooked)->Levels.size()
				<<" firstTriangles="<<(*Cooked)->Levels.front().Mesh.Indices->size()/3<<" artifactBytes="<<(*Encoded)->size()
				<<" retainedCapacityBytes="<<GetPreparedMeshBytes(**Cooked)<<" split="<<Split<<'\n';
		}
		const auto Small=Grid(4);auto Cooked=CookPreparedMesh(Small,Content);Require(bool(Cooked),"small cook failed");
		auto Encoded=EncodePreparedMesh(**Cooked);Require(bool(Encoded),"small encode failed");
		for (std::size_t Size=0;Size<(*Encoded)->size();++Size) {
			const auto Prefix=std::span(**Encoded).first(Size);
			Require(!DecodePreparedMesh(Prefix,AssetContentId::Hash(Prefix),Small,Content,16*1024*1024),"truncated framing admitted");
		}
		AssetCancellationToken Cancelled;Cancelled.Cancel();Require(!CookPreparedMesh(Grid(4),Content,Cancelled),"cancelled cook admitted");
		auto Skinned=Grid(4);Skinned.SkinInfluences=std::make_shared<const std::vector<ImportedSkinInfluence>>();
		Require(!CookPreparedMesh(Skinned,Content),"skinned source admitted");
		std::cout<<"[Assets:MeshLOD] exact attributes/material partitions, deterministic recipe, all small truncated prefixes, malformed counts, source binding, cancellation and skin denial passed\n";
		return 0;
	} catch(const std::exception &Error) {std::cerr<<"[Assets:MeshLOD] "<<Error.what()<<'\n';return 1;}
}
