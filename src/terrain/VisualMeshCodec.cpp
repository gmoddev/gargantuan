#include "terrain/VisualMeshCodec.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <new>

namespace gargantuan::terrain {
    namespace {
        constexpr std::uint32_t Magic=0x314d5647; // GVM1, process-private version.
        constexpr std::size_t HeaderBytes=49,ChecksumBytes=8;
        constexpr std::size_t ControlBytes=65536;
        constexpr std::size_t PackedObjectBytes=sizeof(PackedVisualMesh)+2*sizeof(void*);
        constexpr std::size_t DecodeBytes=sizeof(SurfaceMesh)+sizeof(SurfaceMaterialField)+4*sizeof(void*)+
            MaximumPackedVisualMeshVertices*sizeof(SurfaceVertex)+MaximumPackedVisualMeshIndices*sizeof(std::uint32_t)+
            MaximumPackedVisualMeshMaterials*2*sizeof(MaterialId)+256*sizeof(MaterialId)+ControlBytes;
        struct Denied {SurfaceStatus Status;};
        void CheckStop(std::stop_token Stop,std::size_t I=0){if(!(I&255u)&&Stop.stop_requested())throw Denied{SurfaceStatus::Canceled};}
        std::uint32_t Zig(std::uint32_t D){return (D<<1)^(0u-(D>>31));}
        std::uint32_t Unzig(std::uint32_t D){return (D>>1)^(0u-(D&1));}
        std::size_t VarBytes(std::uint32_t V){std::size_t N=1;while(V>=128){V>>=7;++N;}return N;}
        std::uint64_t Hash(std::span<const std::uint8_t> Bytes,std::stop_token Stop){
            std::uint64_t H=14695981039346656037ull;
            for(std::size_t I=0;I<Bytes.size();++I){CheckStop(Stop,I);H=(H^Bytes[I])*1099511628211ull;}return H;
        }
        class Writer {
            std::span<std::uint8_t> Bytes;std::size_t At{};
        public:
            explicit Writer(std::span<std::uint8_t> Value):Bytes(Value){}
            void Fixed(std::uint64_t V,unsigned Width){
                if(Width>Bytes.size()-At)throw Denied{SurfaceStatus::WorkLimit};
                for(unsigned I=0;I<Width;++I){Bytes[At++]=static_cast<std::uint8_t>(V);V>>=8;}
            }
            void Var(std::uint32_t V){while(V>=128){Fixed((V&127)|128,1);V>>=7;}Fixed(V,1);}
            std::size_t Position()const{return At;}
        };
        class Reader {
            std::span<const std::uint8_t> Bytes;std::size_t At{};
        public:
            explicit Reader(std::span<const std::uint8_t> Value):Bytes(Value){}
            std::uint64_t Fixed(unsigned Width){
                if(Width>Bytes.size()-At)throw Denied{SurfaceStatus::InvalidInput};
                std::uint64_t V{};for(unsigned I=0;I<Width;++I)V|=std::uint64_t(Bytes[At++])<<(I*8);return V;
            }
            std::uint32_t Var(){
                std::uint32_t V{};
                for(unsigned I=0;I<5;++I){const auto B=static_cast<std::uint8_t>(Fixed(1));
                    if(I==4&&(B&240))throw Denied{SurfaceStatus::InvalidInput};
                    V|=std::uint32_t(B&127)<<(I*7);
                    if(!(B&128)){if(I&&!(B&127))throw Denied{SurfaceStatus::InvalidInput};return V;}}
                throw Denied{SurfaceStatus::InvalidInput};
            }
            Reader Slice(std::size_t N){if(N>Bytes.size()-At)throw Denied{SurfaceStatus::InvalidInput};auto Out=Reader(Bytes.subspan(At,N));At+=N;return Out;}
            bool Finished()const{return At==Bytes.size();}
        };
        struct Stream {std::uint8_t Mode{};std::uint32_t Length{};};
        // Each lane independently chooses raw fixed-width storage, XOR deltas,
        // modular signed deltas, or categorical runs. Counting precedes writing:
        // there are no trial buffers, vector growth or decoded temporary arrays.
        template<class Get> std::size_t EncodedSize(std::size_t Count,unsigned Mode,Get Value,std::stop_token Stop){
            std::size_t Size{},I{};std::uint32_t Previous{};
            while(I<Count){CheckStop(Stop,I);const auto V=Value(I);
                if(Mode==2){std::size_t End=I+1;while(End<Count&&Value(End)==V){CheckStop(Stop,End);++End;}Size+=VarBytes(static_cast<std::uint32_t>(End-I))+VarBytes(V);I=End;}
                else{const auto D=Mode==1?(V^Previous):Zig(V-Previous);
                    Size+=VarBytes(D);if(!D){std::size_t End=I+1;while(End<Count&&Value(End)==Previous){CheckStop(Stop,End);++End;}Size+=VarBytes(static_cast<std::uint32_t>(End-I));I=End;}
                    else{Previous=V;++I;}}
            }return Size;
        }
        template<class Get> Stream Choose(std::size_t Count,unsigned Width,Get Value,std::stop_token Stop){
            Stream Best{0,static_cast<std::uint32_t>(Count*Width)};
            for(unsigned Mode=1;Mode<=3;++Mode){const auto Size=EncodedSize(Count,Mode,Value,Stop);if(Size<Best.Length)Best={static_cast<std::uint8_t>(Mode),static_cast<std::uint32_t>(Size)};}
            return Best;
        }
        template<class Get> void WriteStream(Writer&Out,Stream S,std::size_t Count,unsigned Width,Get Value,std::stop_token Stop){
            Out.Fixed(S.Mode,1);Out.Fixed(S.Length,4);const auto Start=Out.Position();
            std::size_t I{};std::uint32_t Previous{};
            while(I<Count){CheckStop(Stop,I);const auto V=Value(I);
                if(!S.Mode){Out.Fixed(V,Width);++I;}
                else if(S.Mode==2){std::size_t End=I+1;while(End<Count&&Value(End)==V){CheckStop(Stop,End);++End;}Out.Var(static_cast<std::uint32_t>(End-I));Out.Var(V);I=End;}
                else{const auto D=S.Mode==1?(V^Previous):Zig(V-Previous);Out.Var(D);
                    if(!D){std::size_t End=I+1;while(End<Count&&Value(End)==Previous){CheckStop(Stop,End);++End;}Out.Var(static_cast<std::uint32_t>(End-I));I=End;}
                    else{Previous=V;++I;}}
            }
            if(Out.Position()-Start!=S.Length)throw Denied{SurfaceStatus::InvalidInput};
        }
        template<class Put> void ReadStream(Reader&Input,std::size_t Count,unsigned Width,Put Value,std::stop_token Stop){
            const auto Mode=Input.Fixed(1),Length=Input.Fixed(4);
            if(Mode>3||Length>Count*Width||(!Mode&&Length!=Count*Width)||(Mode&&(!Count||Length>=Count*Width)))throw Denied{SurfaceStatus::InvalidInput};
            auto In=Input.Slice(static_cast<std::size_t>(Length));std::size_t I{};std::uint32_t Previous{};
            const auto PutValue=[&](std::uint32_t V){if(Width==1&&V>255)throw Denied{SurfaceStatus::InvalidInput};Value(I++,V);};
            while(I<Count){CheckStop(Stop,I);
                if(!Mode)PutValue(static_cast<std::uint32_t>(In.Fixed(Width)));
                else if(Mode==2){const auto Run=In.Var(),V=In.Var();if(!Run||Run>Count-I)throw Denied{SurfaceStatus::InvalidInput};
                    for(std::uint32_t J=0;J<Run;++J){CheckStop(Stop,J);PutValue(V);}}
                else{const auto D=In.Var();if(!D){const auto Run=In.Var();if(!Run||Run>Count-I)throw Denied{SurfaceStatus::InvalidInput};
                        for(std::uint32_t J=0;J<Run;++J){CheckStop(Stop,J);PutValue(Previous);}}
                    else{Previous=Mode==1?(Previous^D):(Previous+Unzig(D));PutValue(Previous);}}
            }
            if(!In.Finished())throw Denied{SurfaceStatus::InvalidInput};
        }
        std::uint32_t VertexLane(const SurfaceVertex&V,unsigned Lane){
            switch(Lane){
                case 0:return std::bit_cast<std::uint32_t>(V.Position.X);case 1:return std::bit_cast<std::uint32_t>(V.Position.Y);case 2:return std::bit_cast<std::uint32_t>(V.Position.Z);
                case 3:return std::bit_cast<std::uint32_t>(V.Normal.X);case 4:return std::bit_cast<std::uint32_t>(V.Normal.Y);case 5:return std::bit_cast<std::uint32_t>(V.Normal.Z);
                case 6:return V.Material;case 7:return V.MaterialSample;case 8:return V.EdgeStart;default:return V.EdgeAxis;
            }
        }
        void SetVertexLane(SurfaceVertex&V,unsigned Lane,std::uint32_t Bits){
            switch(Lane){
                case 0:V.Position.X=std::bit_cast<float>(Bits);break;case 1:V.Position.Y=std::bit_cast<float>(Bits);break;case 2:V.Position.Z=std::bit_cast<float>(Bits);break;
                case 3:V.Normal.X=std::bit_cast<float>(Bits);break;case 4:V.Normal.Y=std::bit_cast<float>(Bits);break;case 5:V.Normal.Z=std::bit_cast<float>(Bits);break;
                case 6:V.Material=Bits;break;case 7:V.MaterialSample=Bits;break;case 8:V.EdgeStart=static_cast<std::uint8_t>(Bits);break;default:V.EdgeAxis=static_cast<std::uint8_t>(Bits);break;
            }
        }
        void Validate(const SurfaceMesh&Mesh){
            if(Mesh.Vertices.size()>MaximumPackedVisualMeshVertices||Mesh.Indices.size()>MaximumPackedVisualMeshIndices||Mesh.Indices.size()%3||
                Mesh.MaterialField.size()>MaximumPackedVisualMeshMaterials)throw Denied{SurfaceStatus::WorkLimit};
            if(!std::isfinite(Mesh.Spacing)||Mesh.Spacing<=0||std::ranges::any_of(Mesh.Indices,[&](auto I){return I>=Mesh.Vertices.size();}))throw Denied{SurfaceStatus::InvalidInput};
            std::size_t Extent=1;for(const auto N:Mesh.MaterialExtent){if(N>35)throw Denied{SurfaceStatus::InvalidInput};Extent*=N;}
            if(!Mesh.MaterialField.empty()&&Mesh.MaterialField.size()!=Extent)throw Denied{SurfaceStatus::InvalidInput};
            if(Mesh.SharedMaterialField){const auto&F=*Mesh.SharedMaterialField;
                if(!F.IsValid()||F.Palette.size()>256||F.Indices.size()>MaximumPackedVisualMeshMaterials||F.Direct.size()>MaximumPackedVisualMeshMaterials||F.Size()!=Extent)throw Denied{SurfaceStatus::InvalidInput};}
        }
    }

    std::size_t GetPackedVisualMeshBytes(const PackedVisualMesh&Source){return PackedObjectBytes+Source.Bytes.capacity();}
    std::size_t GetPackedVisualMeshDecodeWorkBytes(const PackedVisualMesh&){return DecodeBytes;}

    std::expected<std::shared_ptr<const PackedVisualMesh>,SurfaceStatus> PackVisualMesh(const SurfaceMesh&Source,std::size_t ByteLimit,std::stop_token Stop){
        try{
            CheckStop(Stop);Validate(Source);
            const SurfaceMaterialField Empty;const auto&Shared=Source.SharedMaterialField?*Source.SharedMaterialField:Empty;
            std::array<Stream,15> Streams;std::size_t Total=HeaderBytes+ChecksumBytes;
            for(unsigned Lane=0;Lane<10;++Lane)Streams[Lane]=Choose(Source.Vertices.size(),Lane<8?4:1,[&](auto I){return VertexLane(Source.Vertices[I],Lane);},Stop);
            Streams[10]=Choose(Source.Indices.size(),4,[&](auto I){return Source.Indices[I];},Stop);
            Streams[11]=Choose(Source.MaterialField.size(),4,[&](auto I){return Source.MaterialField[I];},Stop);
            Streams[12]=Choose(Shared.Palette.size(),4,[&](auto I){return Shared.Palette[I];},Stop);
            Streams[13]=Choose(Shared.Indices.size(),1,[&](auto I){return std::uint32_t(Shared.Indices[I]);},Stop);
            Streams[14]=Choose(Shared.Direct.size(),4,[&](auto I){return Shared.Direct[I];},Stop);
            for(const auto S:Streams)Total+=5+S.Length;
            if(Total>MaximumPackedVisualMeshBytes||ByteLimit<PackedObjectBytes||Total>ByteLimit-PackedObjectBytes)throw Denied{SurfaceStatus::WorkLimit};
            auto Packed=std::make_shared<PackedVisualMesh>();Packed->Bytes.resize(Total);
            if(GetPackedVisualMeshBytes(*Packed)>ByteLimit)throw Denied{SurfaceStatus::WorkLimit};
            Writer Out(Packed->Bytes);Out.Fixed(Magic,4);Out.Fixed(Source.Vertices.size(),4);Out.Fixed(Source.Indices.size(),4);Out.Fixed(std::bit_cast<std::uint64_t>(Source.Spacing),8);
            for(const auto N:Source.MaterialExtent)Out.Fixed(N,4);
            Out.Fixed(Source.MaterialField.size(),4);Out.Fixed(bool(Source.SharedMaterialField),1);Out.Fixed(Shared.Palette.size(),4);Out.Fixed(Shared.Indices.size(),4);Out.Fixed(Shared.Direct.size(),4);
            for(unsigned Lane=0;Lane<10;++Lane)WriteStream(Out,Streams[Lane],Source.Vertices.size(),Lane<8?4:1,[&](auto I){return VertexLane(Source.Vertices[I],Lane);},Stop);
            WriteStream(Out,Streams[10],Source.Indices.size(),4,[&](auto I){return Source.Indices[I];},Stop);
            WriteStream(Out,Streams[11],Source.MaterialField.size(),4,[&](auto I){return Source.MaterialField[I];},Stop);
            WriteStream(Out,Streams[12],Shared.Palette.size(),4,[&](auto I){return Shared.Palette[I];},Stop);
            WriteStream(Out,Streams[13],Shared.Indices.size(),1,[&](auto I){return std::uint32_t(Shared.Indices[I]);},Stop);
            WriteStream(Out,Streams[14],Shared.Direct.size(),4,[&](auto I){return Shared.Direct[I];},Stop);
            Out.Fixed(Hash(std::span<const std::uint8_t>(Packed->Bytes).first(Total-ChecksumBytes),Stop),8);
            if(Out.Position()!=Total)throw Denied{SurfaceStatus::InvalidInput};
            CheckStop(Stop);return std::shared_ptr<const PackedVisualMesh>(std::move(Packed));
        }catch(const Denied&E){return std::unexpected(E.Status);}catch(const std::bad_alloc&){return std::unexpected(SurfaceStatus::AllocationFailure);}
    }

    std::expected<std::shared_ptr<const SurfaceMesh>,SurfaceStatus> UnpackVisualMesh(const PackedVisualMesh&Source,std::stop_token Stop){
        try{
            CheckStop(Stop);
            if(Source.Bytes.size()<HeaderBytes+15*5+ChecksumBytes||Source.Bytes.size()>MaximumPackedVisualMeshBytes)throw Denied{SurfaceStatus::InvalidInput};
            const auto Payload=std::span<const std::uint8_t>(Source.Bytes).first(Source.Bytes.size()-ChecksumBytes);Reader Check(std::span<const std::uint8_t>(Source.Bytes).last(ChecksumBytes));
            if(Hash(Payload,Stop)!=Check.Fixed(8))throw Denied{SurfaceStatus::InvalidInput};
            Reader In(Payload);if(In.Fixed(4)!=Magic)throw Denied{SurfaceStatus::InvalidInput};
            const auto Vertices=In.Fixed(4),Indices=In.Fixed(4);const auto Spacing=std::bit_cast<double>(In.Fixed(8));
            if(Vertices>MaximumPackedVisualMeshVertices||Indices>MaximumPackedVisualMeshIndices||Indices%3||!std::isfinite(Spacing)||Spacing<=0)throw Denied{SurfaceStatus::InvalidInput};
            std::array<std::uint32_t,3> Extents;std::size_t Extent=1;
            for(auto&N:Extents){N=static_cast<std::uint32_t>(In.Fixed(4));if(N>35)throw Denied{SurfaceStatus::InvalidInput};Extent*=N;}
            const auto Legacy=In.Fixed(4),HasShared=In.Fixed(1),Palette=In.Fixed(4),Indexed=In.Fixed(4),Direct=In.Fixed(4);
            if(Legacy>MaximumPackedVisualMeshMaterials||HasShared>1||Palette>256||Indexed>MaximumPackedVisualMeshMaterials||Direct>MaximumPackedVisualMeshMaterials||
                (Legacy&&Legacy!=Extent)||(!HasShared&&(Palette||Indexed||Direct))||(HasShared&&((Direct&&(Palette||Indexed))||(!Direct&&(bool(Palette)!=bool(Indexed)))||(Direct?Direct:Indexed)!=Extent)))throw Denied{SurfaceStatus::InvalidInput};
            auto Mesh=std::make_shared<SurfaceMesh>();Mesh->Spacing=Spacing;Mesh->MaterialExtent=Extents;Mesh->Vertices.resize(static_cast<std::size_t>(Vertices));Mesh->Indices.resize(static_cast<std::size_t>(Indices));Mesh->MaterialField.resize(static_cast<std::size_t>(Legacy));
            auto Shared=HasShared?std::make_shared<SurfaceMaterialField>():nullptr;
            if(Shared){Shared->Palette.resize(static_cast<std::size_t>(Palette));Shared->Indices.resize(static_cast<std::size_t>(Indexed));Shared->Direct.resize(static_cast<std::size_t>(Direct));}
            for(unsigned Lane=0;Lane<10;++Lane)ReadStream(In,Vertices,Lane<8?4:1,[&](auto I,auto V){SetVertexLane(Mesh->Vertices[I],Lane,V);},Stop);
            ReadStream(In,Indices,4,[&](auto I,auto V){if(V>=Vertices)throw Denied{SurfaceStatus::InvalidInput};Mesh->Indices[I]=V;},Stop);
            ReadStream(In,Legacy,4,[&](auto I,auto V){Mesh->MaterialField[I]=V;},Stop);
            ReadStream(In,Palette,4,[&](auto I,auto V){Shared->Palette[I]=V;},Stop);
            ReadStream(In,Indexed,1,[&](auto I,auto V){if(V>=Palette)throw Denied{SurfaceStatus::InvalidInput};Shared->Indices[I]=static_cast<std::uint8_t>(V);},Stop);
            ReadStream(In,Direct,4,[&](auto I,auto V){Shared->Direct[I]=V;},Stop);
            if(!In.Finished())throw Denied{SurfaceStatus::InvalidInput};
            Mesh->SharedMaterialField=std::move(Shared);Validate(*Mesh);CheckStop(Stop);return std::shared_ptr<const SurfaceMesh>(std::move(Mesh));
        }catch(const Denied&E){return std::unexpected(E.Status);}catch(const std::bad_alloc&){return std::unexpected(SurfaceStatus::AllocationFailure);}
    }
}
