#include "terrain/VisualMeshCodec.hpp"
#include <algorithm>
#include <bit>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace gargantuan::terrain;
namespace {
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
    template<class T> T Take(std::expected<T,SurfaceStatus> Value){Require(bool(Value),"codec operation unexpectedly rejected");return std::move(*Value);}
    void Same(const SurfaceMesh&A,const SurfaceMesh&B){
        Require(A.MaterialMode==B.MaterialMode&&std::bit_cast<std::uint64_t>(A.Spacing)==std::bit_cast<std::uint64_t>(B.Spacing)&&A.MaterialExtent==B.MaterialExtent&&
            A.Indices==B.Indices&&A.MaterialField==B.MaterialField&&bool(A.SharedMaterialField)==bool(B.SharedMaterialField)&&A.Vertices.size()==B.Vertices.size(),"mesh envelope changed");
        for(std::size_t I=0;I<A.Vertices.size();++I){const auto&X=A.Vertices[I];const auto&Y=B.Vertices[I];
            const auto Bits=[](SurfacePoint P){return std::array{std::bit_cast<std::uint32_t>(P.X),std::bit_cast<std::uint32_t>(P.Y),std::bit_cast<std::uint32_t>(P.Z)};};
            Require(Bits(X.Position)==Bits(Y.Position)&&Bits(X.Normal)==Bits(Y.Normal)&&X.Material==Y.Material&&X.MaterialSample==Y.MaterialSample&&X.EdgeStart==Y.EdgeStart&&X.EdgeAxis==Y.EdgeAxis,"vertex field changed bitwise");}
        if(A.SharedMaterialField)Require(A.SharedMaterialField->Palette==B.SharedMaterialField->Palette&&A.SharedMaterialField->Indices==B.SharedMaterialField->Indices&&A.SharedMaterialField->Direct==B.SharedMaterialField->Direct,"shared halo representation changed");
    }
    SurfaceMesh Fixture(){
        SurfaceMesh M;M.Spacing=2;M.MaterialExtent={35,35,35};
        for(unsigned I=0;I<1000;++I){const float X=float(I%32),Z=float(I/32);M.Vertices.push_back({{X,8.25f,Z},{0,1,0},I<500?1u:0xffffffffu,I*43,static_cast<std::uint8_t>(I%32),static_cast<std::uint8_t>(I%4)});}
        for(unsigned I=0;I<990;I+=3)M.Indices.insert(M.Indices.end(),{I,I+1,I+2});
        auto F=std::make_shared<SurfaceMaterialField>();F->Palette={0,0xffffffffu,1,0xffffffffu};
        F->Indices.resize(35*35*35);for(unsigned I=0;I<F->Indices.size();++I)F->Indices[I]=static_cast<std::uint8_t>((I/(35*35))%4);
        M.SharedMaterialField=F;return M;
    }
    void Rewrite(PackedVisualMesh&Value,std::size_t Offset,std::uint64_t Bits,unsigned Width){for(unsigned I=0;I<Width;++I){Value.Bytes[Offset+I]=static_cast<std::uint8_t>(Bits);Bits>>=8;}}
    void Seal(PackedVisualMesh&Value){std::uint64_t H=14695981039346656037ull;for(std::size_t I=0;I<Value.Bytes.size()-8;++I)H=(H^Value.Bytes[I])*1099511628211ull;Rewrite(Value,Value.Bytes.size()-8,H,8);}
    std::size_t LaneAt(const PackedVisualMesh&Value,unsigned Lane){std::size_t At=49;
        for(unsigned I=0;I<Lane;++I){std::uint32_t Length{};for(unsigned B=0;B<4;++B)Length|=std::uint32_t(Value.Bytes.at(At+1+B))<<(B*8);At+=5+Length;}return At;}
    void RoundTrips(){
        auto M=Fixture();M.Vertices[0].Position.X=-0.f;M.Vertices[0].Normal.Z=std::bit_cast<float>(0x7fc12345u);M.Vertices[1].Normal.Z=std::bit_cast<float>(0xffc23456u);
        const auto Packed=Take(PackVisualMesh(M,MaximumPackedVisualMeshBytes+256));const auto Decoded=Take(UnpackVisualMesh(*Packed));Same(M,*Decoded);
        Require(Decoded->SharedMaterialField!=M.SharedMaterialField,"decode reused raw material halo pin");
        const auto Raw=M.Vertices.size()*sizeof(SurfaceVertex)+M.Indices.size()*4+M.SharedMaterialField->Indices.size()+M.SharedMaterialField->Palette.size()*4;
        Require(GetPackedVisualMeshBytes(*Packed)<Raw/2,"categorical layered halo and coherent mesh did not compress");
        Require(GetPackedVisualMeshDecodeWorkBytes(*Packed)<2*1024*1024&&GetPackedVisualMeshDecodeWorkBytes(*Packed)>Raw,"decoder work ceiling omitted output or unexpectedly exceeds owner reservation");
        const auto ExactBytes=GetPackedVisualMeshBytes(*Packed);Require(bool(PackVisualMesh(M,ExactBytes))&&!PackVisualMesh(M,ExactBytes-1),"packed actual-byte admission boundary changed");
        auto Weak=std::weak_ptr<const SurfaceMaterialField>(M.SharedMaterialField);M.SharedMaterialField.reset();Require(Weak.expired(),"packed cache retained decoded source halo");
        SurfaceMesh Empty;Same(Empty,*Take(UnpackVisualMesh(*Take(PackVisualMesh(Empty,MaximumPackedVisualMeshBytes)))));
        for(unsigned Mode=0;Mode<4;++Mode){auto F=Fixture();F.MaterialField.resize(35*35*35,0xffffffffu);
            if(Mode==0)F.SharedMaterialField.reset();
            else if(Mode==1){auto D=std::make_shared<SurfaceMaterialField>();D->Direct=F.MaterialField;F.SharedMaterialField=D;}
            else if(Mode==2)F.MaterialField.clear();
            else{F.MaterialExtent={0,0,0};F.MaterialField.clear();F.SharedMaterialField=std::make_shared<SurfaceMaterialField>();}
            Same(F,*Take(UnpackVisualMesh(*Take(PackVisualMesh(F,MaximumPackedVisualMeshBytes+256)))));}
        std::cout<<"[Terrain:VisualMeshCodec] layered fixture "<<Raw<<" -> "<<ExactBytes<<" bytes\n";
    }
    void HighEntropyAndBounds(){
        auto M=Fixture();M.Vertices.resize(MaximumPackedVisualMeshVertices);M.Indices.resize(MaximumPackedVisualMeshIndices);std::mt19937 Random(871904);
        const auto Bits=[&](){return std::bit_cast<float>(static_cast<std::uint32_t>(Random()));};
        for(auto&V:M.Vertices){V.Position={Bits(),Bits(),Bits()};V.Normal={Bits(),Bits(),Bits()};V.Material=static_cast<std::uint32_t>(Random());V.MaterialSample=static_cast<std::uint32_t>(Random());V.EdgeAxis=static_cast<std::uint8_t>(Random());V.EdgeStart=static_cast<std::uint8_t>(Random());}
        for(auto&I:M.Indices)I=Random()%M.Vertices.size();M.MaterialField.resize(MaximumPackedVisualMeshMaterials);for(auto&I:M.MaterialField)I=Random();
        auto F=std::make_shared<SurfaceMaterialField>();F->Direct.resize(MaximumPackedVisualMeshMaterials);for(auto&I:F->Direct)I=Random();M.SharedMaterialField=F;
        const auto P=Take(PackVisualMesh(M,MaximumPackedVisualMeshBytes+256));Require(P->Bytes.size()<=MaximumPackedVisualMeshBytes,"raw per-stream fallback exceeded maximum bytes");Same(M,*Take(UnpackVisualMesh(*P)));
        Require(M.Vertices.size()>8192&&M.Indices.size()>24576,"dense canonical regression must exceed the historical display limits");
        Require(MaximumVisualMeshCodecPackWorkBytes<3*1024*1024&&MaximumTransitionVisualMeshCodecPackWorkBytes<6*1024*1024&&GetPackedVisualMeshDecodeWorkBytes(*P)<2*1024*1024,"dense legacy/transition codec scratch lost its bounded envelope");
        std::cout<<"[Terrain:VisualMeshCodec] DenseVertices="<<M.Vertices.size()<<" DenseIndices="<<M.Indices.size()<<" ColdBytes="<<GetPackedVisualMeshBytes(*P)<<" DecodeCeiling="<<GetPackedVisualMeshDecodeWorkBytes(*P)<<'\n';
        auto Invalid=M;Invalid.Vertices.push_back({});Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"vertex count overflow accepted");
        Invalid=M;Invalid.Indices.push_back(0);Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"index count overflow accepted");
        Invalid=M;Invalid.Indices[0]=static_cast<std::uint32_t>(M.Vertices.size());Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"out of bounds index accepted");
        Invalid=M;Invalid.Spacing=0;Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"invalid spacing accepted");
        Invalid=M;Invalid.MaterialExtent={36,35,35};Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"unbounded material extent accepted");
        Invalid=M;Invalid.MaterialField.pop_back();Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"mismatched legacy halo accepted");
        auto BadField=std::make_shared<SurfaceMaterialField>();BadField->Palette={1};BadField->Indices.resize(MaximumPackedVisualMeshMaterials,1);Invalid=M;Invalid.SharedMaterialField=BadField;Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes+256),"bad categorical halo reference accepted");
    }
    void SurfaceLayers(){
        using gargantuan::TerrainMaterialFieldMode;
        auto M=Fixture();M.SharedMaterialField.reset();M.MaterialExtent={35,1,35};M.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersV1;
        M.MaterialField.resize(1225);for(std::size_t I=0;I<1225;++I)M.MaterialField[I]=I%3;
        const auto P=Take(PackVisualMesh(M,MaximumPackedVisualMeshBytes));Same(M,*Take(UnpackVisualMesh(*P)));
        Require(P->Bytes[3]=='2'&&P->Bytes[4]==2,"surface layers mode must have a distinct versioned cold envelope");
        auto Bad=*P;Bad.Bytes[4]=1;Seal(Bad);Require(!UnpackVisualMesh(Bad),"resealed surface-mode mismatch accepted");
        Bad=*P;Bad.Bytes[4]=255;Seal(Bad);Require(!UnpackVisualMesh(Bad),"resealed unknown surface mode accepted");
        Bad=*P;Rewrite(Bad,25,35,4);Seal(Bad);Require(!UnpackVisualMesh(Bad),"resealed bad surface extent accepted");
        auto Invalid=M;Invalid.MaterialExtent={35,35,1};Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes),"transposed surface shape accepted");
        Invalid=M;Invalid.MaterialMode=static_cast<TerrainMaterialFieldMode>(255);Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes),"unknown field mode accepted");
        Invalid=M;Invalid.MaterialField.clear();Require(!PackVisualMesh(Invalid,MaximumPackedVisualMeshBytes),"surface layers without a complete field accepted");
        Require(CompactSurfaceMaterialField(M)==SurfaceStatus::Success,"surface categorical compaction admitted");
        Same(M,*Take(UnpackVisualMesh(*Take(PackVisualMesh(M,MaximumPackedVisualMeshBytes)))));
        const auto V=Take(PackVisualMesh(Fixture(),MaximumPackedVisualMeshBytes));Require(V->Bytes[3]=='1',"ordinary volume cold format changed");
    }
    void MalformedAndCancellation(){
        const auto M=Fixture();const auto P=Take(PackVisualMesh(M,MaximumPackedVisualMeshBytes+256));
        for(std::size_t I=0;I<P->Bytes.size();++I){PackedVisualMesh Bad;Bad.Bytes.assign(P->Bytes.begin(),P->Bytes.begin()+I);Require(!UnpackVisualMesh(Bad),"truncated stream accepted");}
        for(const auto Offset:{0u,4u,8u,20u,32u,36u,37u,41u,45u,49u,50u}){auto Bad=*P;Rewrite(Bad,Offset,0xffffffffu,Offset==36||Offset==49?1:4);Seal(Bad);Require(!UnpackVisualMesh(Bad),"malformed envelope or lane accepted");}
        auto Bad=*P;Bad.Bytes[Bad.Bytes.size()/2]^=1;Require(!UnpackVisualMesh(Bad),"corrupt payload accepted");
        Bad=*P;Bad.Bytes.insert(Bad.Bytes.end()-8,0);Seal(Bad);Require(!UnpackVisualMesh(Bad),"trailing stream bytes accepted");
        auto Raw=Fixture();Raw.Vertices.resize(1);Raw.Indices={0,0,0};Raw.Vertices[0].Position.X=std::bit_cast<float>(0x12345678u);
        const auto R=Take(PackVisualMesh(Raw,MaximumPackedVisualMeshBytes+256));Bad=*R;
        // First lane has one high-entropy raw scalar. Recode as a claimed XOR
        // stream with five-byte overflow, recomputing integrity to exercise parser.
        Bad.Bytes[49]=1;Rewrite(Bad,50,3,4);Bad.Bytes[54]=0x80;Bad.Bytes[55]=0x80;Bad.Bytes[56]=0x80;Seal(Bad);Require(!UnpackVisualMesh(Bad),"unterminated varint accepted");
        Bad=*R;const auto Index=LaneAt(Bad,10);Require(Bad.Bytes[Index+1]==2,"zero-index malformed fixture changed framing");
        Bad.Bytes[Index]=2;Bad.Bytes[Index+5]=3;Bad.Bytes[Index+6]=1;Seal(Bad);Require(!UnpackVisualMesh(Bad),"resealed decoded out of range index accepted");
        auto Indexed=Raw;Indexed.MaterialExtent={3,1,1};auto Palette=std::make_shared<SurfaceMaterialField>();Palette->Palette={7};Palette->Indices={0,0,0};Indexed.SharedMaterialField=Palette;
        const auto IndexedPacked=Take(PackVisualMesh(Indexed,MaximumPackedVisualMeshBytes+256));Bad=*IndexedPacked;const auto Categorical=LaneAt(Bad,13);
        Require(Bad.Bytes[Categorical+1]==2,"categorical malformed fixture changed framing");Bad.Bytes[Categorical]=2;Bad.Bytes[Categorical+5]=3;Bad.Bytes[Categorical+6]=1;Seal(Bad);Require(!UnpackVisualMesh(Bad),"resealed decoded palette reference accepted");
        Bad=*R;Bad.Bytes[Index]=1;Bad.Bytes[Index+5]=0x80;Bad.Bytes[Index+6]=0;Seal(Bad);Require(!UnpackVisualMesh(Bad),"noncanonical overlong varint accepted");
        std::stop_source Stop;Stop.request_stop();const auto PackedCanceled=PackVisualMesh(M,MaximumPackedVisualMeshBytes+256,Stop.get_token());const auto DecodeCanceled=UnpackVisualMesh(*P,Stop.get_token());
        Require(!PackedCanceled&&PackedCanceled.error()==SurfaceStatus::Canceled&&!DecodeCanceled&&DecodeCanceled.error()==SurfaceStatus::Canceled,"cancellation did not fail atomically");
        Same(M,*Take(UnpackVisualMesh(*P)));
    }
    void SurfaceTransitions(){
        using gargantuan::TerrainMaterialFieldMode;
        auto M=Fixture();M.SharedMaterialField.reset();M.MaterialField.assign(1225,7);M.MaterialExtent={35,1,35};M.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;
        auto T=std::make_shared<SurfaceMaterialTransitions>();T->Layout.Widths={.25,0,0,0};
        auto F=std::make_shared<SurfaceMaterialField>();F->Direct.resize(35*35*35);for(std::size_t I=0;I<F->Size();++I)F->Direct[I]=I%2?7:2;
        T->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{-32,0,0},1},F});M.MaterialTransitions=T;
        const auto P=Take(PackVisualMesh(M,MaximumPackedTransitionVisualMeshBytes));const auto Warm=Take(UnpackVisualMesh(*P));
        Require(P->Bytes[3]=='5'&&AreSurfaceMaterialFieldsEqual(M,*Warm)&&GetSurfaceMaterialFieldBytes(*Warm)>4*35*35*35,
            "transition cold envelope lost exact mixed-ID view or owner accounting");
        Require(GetPackedVisualMeshDecodeWorkBytes(*P)>GetSurfaceMaterialFieldBytes(*Warm)&&GetPackedVisualMeshDecodeWorkBytes(*P)<4*1024*1024,"transition decode allocation ceiling incomplete");
        const auto Exact=GetPackedVisualMeshBytes(*P);Require(PackVisualMesh(M,Exact)&&!PackVisualMesh(M,Exact-1),"transition actual-byte envelope boundary");
        // Historical GVM4 has four width lanes. Remove only the new zero tail
        // and reseal its original framing; the decoder must not consume base
        // bytes as extra widths or silently reinterpret that version.
        auto Historical=*P;Historical.Bytes.erase(Historical.Bytes.begin()+41,Historical.Bytes.begin()+73);Historical.Bytes[3]='4';Seal(Historical);
        Require(AreSurfaceMaterialFieldsEqual(M,*Take(UnpackVisualMesh(Historical))),"historical four-width GVM4 lost compatibility");
        auto Bad=Historical;Bad.Bytes[8]=5;Seal(Bad);Require(!UnpackVisualMesh(Bad),"historical GVM4 accepted a fifth view");
        Bad=*P;Bad.Bytes[8]=9;Seal(Bad);Require(!UnpackVisualMesh(Bad),"too many transition views accepted");
        Bad=*P;Bad.Bytes[3]='4';Seal(Bad);Require(!UnpackVisualMesh(Bad),"eight-width bytes silently reinterpreted as historical GVM4");
        Bad=Historical;Bad.Bytes[3]='5';Seal(Bad);Require(!UnpackVisualMesh(Bad),"four-width bytes silently reinterpreted as GVM5");
        Bad=*P;Bad.Bytes[3]='3';Seal(Bad);Require(!UnpackVisualMesh(Bad),"obsolete unpublished side-layout envelope accepted");
        Bad=*P;Rewrite(Bad,9,0,8);Seal(Bad);Require(!UnpackVisualMesh(Bad),"zero region width accepted");
        Bad=*P;Bad.Bytes.insert(Bad.Bytes.end()-8,0);Seal(Bad);Require(!UnpackVisualMesh(Bad),"trailing transition bytes accepted");
        auto Changed=std::make_shared<SurfaceMaterialTransitions>(*T);Changed->Views[0].Chart.Origin[0]-=1;auto Different=M;Different.MaterialTransitions=Changed;
        Require(!AreSurfaceMaterialFieldsEqual(M,Different),"transition chart identity omitted from equality");
        std::stop_source Stop;Stop.request_stop();Require(!PackVisualMesh(M,MaximumPackedTransitionVisualMeshBytes,Stop.get_token())&&!UnpackVisualMesh(*P,Stop.get_token()),"transition cancellation ignored");
    }
}
int main()try{RoundTrips();HighEntropyAndBounds();MalformedAndCancellation();SurfaceLayers();SurfaceTransitions();std::cout<<"[Terrain:VisualMeshCodec] exact fields/material representations, bounded fallback and malformed/cancel controls passed\n";return 0;}
catch(const std::exception&E){std::cerr<<"[Terrain:VisualMeshCodec] "<<E.what()<<'\n';return 1;}
