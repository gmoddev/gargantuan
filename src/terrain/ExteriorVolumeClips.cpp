#include "terrain/ExteriorVolumeClips.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace gargantuan::terrain {
    namespace {
        using Failure=ExteriorVolumeClipFailure;
        struct Denied{};
        struct Rectangle{unsigned X0{},X1{},Z0{},Z1{};};
        double Axis(SurfacePoint P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;}
        struct Point{double U{},V{};};
        // Triangle/rectangle intersection in the coplanar face chart. A convex
        // triangle clipped by four halfplanes has at most seven vertices.
        // Fixed stack scratch dies before the allocation-owning cutter runs.
        bool HasCoplanarArea(const std::array<SurfacePoint,3>&Triangle,unsigned A,const VisualCoverageBox&Box){
            const auto U=(A+1)%3,V=(A+2)%3;
            std::array<Point,8>Polygon{},Next{};std::size_t Count=3;
            for(unsigned I=0;I<3;++I)Polygon[I]={Axis(Triangle[I],U),Axis(Triangle[I],V)};
            for(unsigned Face=0;Face<4&&Count;++Face){
                const bool AlongV=Face>=2,Maximum=Face&1;
                const auto B=Axis(Maximum?Box.Maximum:Box.Minimum,AlongV?V:U);
                const auto Coordinate=[&](Point P){return AlongV?P.V:P.U;};
                std::size_t Size{};bool Overflow{};
                const auto Append=[&](Point P){
                    if(Size&&Next[Size-1].U==P.U&&Next[Size-1].V==P.V)return;
                    if(Size==Next.size()){Overflow=true;return;}Next[Size++]=P;
                };
                for(std::size_t I=0;I<Count;++I){
                    const auto P=Polygon[I],Q=Polygon[(I+1)%Count];
                    const auto D=Coordinate(P)-B,E=Coordinate(Q)-B;
                    const bool In=Maximum?D<=0:D>=0,NextIn=Maximum?E<=0:E>=0;
                    if(In)Append(P);
                    if(In!=NextIn){const auto T=D/(D-E);Append({P.U+(Q.U-P.U)*T,P.V+(Q.V-P.V)*T});}
                }
                if(Overflow)return true; // conservative NeedsVolume, never unchecked scratch
                if(Size>1&&Next[0].U==Next[Size-1].U&&Next[0].V==Next[Size-1].V)--Size;
                Polygon=Next;Count=Size;
            }
            for(std::size_t I=1;I+1<Count;++I)
                if((Polygon[I].U-Polygon[0].U)*(Polygon[I+1].V-Polygon[0].V)-
                    (Polygon[I].V-Polygon[0].V)*(Polygon[I+1].U-Polygon[0].U)!=0)return true;
            return false;
        }
    }
    std::size_t GetExteriorVolumeClipWorkBytes(std::size_t Boxes)noexcept{
        return !Boxes||Boxes>512?SIZE_MAX:2*Boxes*sizeof(VisualCoverageBox)+65536;
    }
    std::expected<std::vector<VisualCoverageBox>,Failure>BuildExteriorVolumeClips(VisualTileKey K,GridSpec Grid,
        std::span<const SampleBox>Domains,std::size_t Work,std::size_t MaximumBoxes,std::stop_token Stop)try{
        const auto Needed=GetExteriorVolumeClipWorkBytes(MaximumBoxes);
        if(!K.IsValid()||K.Kind!=VisualTileKind::Volume||!Grid.IsValid()||Domains.size()>1024||Needed==SIZE_MAX)return std::unexpected(Failure::InvalidInput);
        if(Work<Needed)return std::unexpected(Failure::WorkLimit);
        if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
        for(const auto&D:Domains)if(!IsValid(D.Min)||D.Min.X%32||D.Min.Z%32||D.MaxExclusive.X!=D.Min.X+32||D.MaxExclusive.Z!=D.Min.Z+32||
            D.MaxExclusive.Y<=D.Min.Y||D.MaxExclusive.Y>MaximumSampleCoordinate+1||
            D.Min.Y!=Domains.front().Min.Y||D.MaxExclusive.Y!=Domains.front().MaxExclusive.Y)return std::unexpected(Failure::InvalidInput);
        std::vector<VisualCoverageBox>Result;Result.reserve(MaximumBoxes);
        const auto N=K.Span();const auto Cells=unsigned(K.Stride());const auto Spacing=Grid.GetSpacing();
        const auto OriginX=K.X*N,OriginY=K.Y*N,OriginZ=K.Z*N;
        const auto Add=[&](double X0,double Y0,double Z0,double X1,double Y1,double Z1){
            if(Result.size()==MaximumBoxes)throw Denied{};
            // Every bound is a lattice difference inside this volume tile:
            // <=4096world metres, represented exactly as a binary f32 value.
            Result.push_back({{float(X0*Spacing),float(Y0*Spacing),float(Z0*Spacing)},
                {float(X1*Spacing),float(Y1*Spacing),float(Z1*Spacing)}});
        };
        if(Domains.empty()){Add(0,0,0,N,N,N);return Result;}
        const auto LowY=std::max(OriginY,Domains.front().Min.Y),HighY=std::min(OriginY+N,Domains.front().MaxExclusive.Y);
        if(LowY>=HighY){Add(0,0,0,N,N,N);return Result;}
        if(LowY>OriginY)Add(0,0,0,N,LowY-OriginY,N);
        if(HighY<OriginY+N)Add(0,HighY-OriginY,0,N,N,N);
        std::array<bool,64*64>Covered{};
        for(const auto&D:Domains){
            if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
            if(D.Min.X<OriginX||D.Min.X>=OriginX+N||D.Min.Z<OriginZ||D.Min.Z>=OriginZ+N)continue;
            const auto X=unsigned((D.Min.X-OriginX)/32),Z=unsigned((D.Min.Z-OriginZ)/32);Covered[X+64*Z]=true;
        }
        std::array<Rectangle,64>Previous{},Next{};unsigned PreviousCount{};
        const auto Emit=[&](const Rectangle&R){Add(R.X0*32,LowY-OriginY,R.Z0*32,R.X1*32,HighY-OriginY,R.Z1*32);};
        for(unsigned Z=0;Z<Cells;++Z){
            if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
            unsigned Count{};std::array<bool,64>Reused{};
            for(unsigned X=0;X<Cells;){
                if(Covered[X+64*Z]){++X;continue;}const auto Start=X;while(X<Cells&&!Covered[X+64*Z])++X;
                Rectangle R{Start,X,Z,Z+1};
                for(unsigned I=0;I<PreviousCount;++I)if(Previous[I].X0==Start&&Previous[I].X1==X){R=Previous[I];R.Z1=Z+1;Reused[I]=true;break;}
                Next[Count++]=R;
            }
            for(unsigned I=0;I<PreviousCount;++I)if(!Reused[I])Emit(Previous[I]);
            Previous=Next;PreviousCount=Count;
        }
        for(unsigned I=0;I<PreviousCount;++I)Emit(Previous[I]);
        if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
        std::vector<VisualCoverageBox>(Result.begin(),Result.end()).swap(Result);return Result;
    }catch(const Denied&){return std::unexpected(Failure::WorkLimit);}
     catch(const std::bad_alloc&){return std::unexpected(Failure::AllocationFailure);}

    std::expected<bool,Failure>SubtractExteriorVolumeCoverage(const SurfaceMesh&Source,
        std::span<const VisualCoverageBox>Coverage,const SurfaceLimits&Limits,SurfaceMesh&Output,
        std::stop_token Stop,std::size_t MaximumWorkBytes){
        if(Coverage.size()>512||Source.Indices.size()%3||Source.Indices.size()>Limits.MaxIndices||
            Source.Vertices.size()>Limits.MaxVertices)return std::unexpected(Failure::InvalidInput);
        for(const auto&Box:Coverage)for(unsigned A=0;A<3;++A)
            if(!std::isfinite(Axis(Box.Minimum,A))||!std::isfinite(Axis(Box.Maximum,A))||
                Axis(Box.Minimum,A)>=Axis(Box.Maximum,A))return std::unexpected(Failure::InvalidInput);
        if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
        // Includes both fixed polygons, triangle, scalar/frame scratch. This is
        // sequential with the cutter's own larger accounted work reservation.
        if(MaximumWorkBytes<1024)return std::unexpected(Failure::WorkLimit);
        for(std::size_t T=0;T<Source.Indices.size();T+=3){
            if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
            std::array<SurfacePoint,3>Triangle;
            for(unsigned I=0;I<3;++I){
                if(Source.Indices[T+I]>=Source.Vertices.size())return std::unexpected(Failure::InvalidInput);
                Triangle[I]=Source.Vertices[Source.Indices[T+I]].Position;
                for(unsigned A=0;A<3;++A)if(!std::isfinite(Axis(Triangle[I],A)))return std::unexpected(Failure::InvalidInput);
            }
            for(const auto&Box:Coverage){
                if(Stop.stop_requested())return std::unexpected(Failure::Canceled);
                for(unsigned A=0;A<3;++A)for(const auto B:{Axis(Box.Minimum,A),Axis(Box.Maximum,A)})
                    if(Axis(Triangle[0],A)==B&&Axis(Triangle[1],A)==B&&Axis(Triangle[2],A)==B&&
                        HasCoplanarArea(Triangle,A,Box))return std::unexpected(Failure::NeedsVolume);
            }
        }
        bool Changed{};
        switch(SubtractVisualCoverage(Source,Coverage,Limits,Output,Stop,&Changed,MaximumWorkBytes)){
            case SurfaceStatus::Success:return Changed;
            case SurfaceStatus::InvalidInput:return std::unexpected(Failure::InvalidInput);
            case SurfaceStatus::WorkLimit:return std::unexpected(Failure::WorkLimit);
            case SurfaceStatus::Canceled:return std::unexpected(Failure::Canceled);
            case SurfaceStatus::AllocationFailure:return std::unexpected(Failure::AllocationFailure);
            default:return std::unexpected(Failure::NeedsVolume);
        }
    }
}
