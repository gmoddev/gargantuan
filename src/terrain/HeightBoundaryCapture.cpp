#include "terrain/HeightBoundaryCapture.hpp"
#include "terrain/VisualWorkMemory.hpp"
#include "terrain/ThroughputTrace.hpp"
#include <source_location>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace gargantuan::terrain {
    namespace {
        using Failure=HeightBoundaryCaptureFailure;
        struct Rejected{
            Failure Why;
#if defined(GARGANTUAN_WORK_TRACE)
            std::uint32_t Site{};
            explicit Rejected(Failure Value,std::source_location Location=std::source_location::current())
                :Why(Value),Site(Location.line()){}
#endif
        };
        using PointKey=std::array<std::uint32_t,3>;
        struct Point {HeightBoundaryPoint Value;std::array<PointKey,2>Neighbors{};unsigned Degree{};};
        bool Finite(WorldPoint P){return std::isfinite(P.X)&&std::isfinite(P.Y)&&std::isfinite(P.Z);}
        PointKey Identity(SurfacePoint P){return {std::bit_cast<std::uint32_t>(P.X),std::bit_cast<std::uint32_t>(P.Y),std::bit_cast<std::uint32_t>(P.Z)};}
        double Axis(SurfacePoint P,unsigned A){return A==0?P.X:A==1?P.Y:P.Z;}
    }
    std::expected<CapturedHeightBoundary,HeightBoundaryCaptureFailure>CaptureHeightBoundary(
        std::span<const HeightBoundaryResource>Resources,GridSpec Grid,ExteriorHeightKey Key,double YOrigin,unsigned Side,
        const HeightBoundaryCaptureOptions&O,std::stop_token Stop,const ExteriorHeightDefinition*Envelope,
        std::span<const HeightBoundaryPoint>CanonicalTopWitness)try{
        if(O.Diagnostic){O.Diagnostic->RejectedGraphCaptured=false;O.Diagnostic->TrianglesRead=0;O.Diagnostic->OcclusionChecks=0;}
        if(O.IncompleteLowerEndpoint)O.IncompleteLowerEndpoint->reset();
        const auto Reject=[&](Failure Why,std::source_location Location=std::source_location::current()){
#if defined(GARGANTUAN_WORK_TRACE)
            if(trace::Recording()&&(!O.Diagnostic||!O.Diagnostic->SuppressRejectSite))trace::Event("HeightBoundaryRejectSite",Location.line(),std::uint64_t(Why),
                Key.X,Side,Key.Z,(std::uint64_t(Key.Level)<<8)|unsigned(Envelope!=nullptr));
#else
            (void)Location;
#endif
            return std::unexpected(Why);
        };
        if(!Grid.IsValid()||!Key.IsValid()||Side>3||!std::isfinite(YOrigin)||std::abs(YOrigin)>4194304||double(float(YOrigin))!=YOrigin||
            Resources.size()>MaximumHeightMaterialFields||!O.MaximumPoints||O.MaximumPoints>MaximumHeightBoundaryPoints||
            !O.MaximumTriangles||O.MaximumTriangles>1048576||!O.MaximumOcclusionChecks||O.MaximumOcclusionChecks>1048576||
            O.MaximumWorkBytes>8*1024*1024||(Envelope&&!Envelope->IsValid(Grid))||
            (!CanonicalTopWitness.empty()&&(!Envelope||CanonicalTopWitness.size()>O.MaximumPoints)))return Reject(Failure::InvalidInput);
        if(Stop.stop_requested())return Reject(Failure::Canceled);
        if(Resources.empty())return Reject(Failure::NeedsVolume);
        if(Envelope&&(Key.X*Key.Span()<Envelope->MinX||Key.Z*Key.Span()<Envelope->MinZ||
            (Key.X+1)*Key.Span()>=Envelope->MaxXExclusive||(Key.Z+1)*Key.Span()>=Envelope->MaxZExclusive))return Reject(Failure::NeedsVolume);
        const auto Width=Key.Span()*Grid.GetSpacing();const unsigned NormalAxis=Side<2?0:2,ParameterAxis=Side<2?2:0;
        const std::array<double,3>Chart{Key.X*Width,YOrigin,Key.Z*Width};
        const auto Plane=Chart[NormalAxis]+((Side&1)?Width:0.);
        const auto Fixed=sizeof(CapturedHeightBoundary)+2*O.MaximumPoints*sizeof(HeightBoundaryPoint)+8192;
        VisualWorkMemory Memory(O.MaximumWorkBytes,Fixed);
        std::pmr::map<PointKey,Point>Points{&Memory};
        std::pmr::map<std::pair<PointKey,PointKey>,unsigned>Edges{&Memory};
        CapturedHeightBoundary Result;Result.Points.reserve(O.MaximumPoints);
        const auto Position=[&](const HeightBoundaryResource&R,const RenderVertex&V){
            const std::array<double,3>Origin{R.Origin.X,R.Origin.Y,R.Origin.Z};std::array<double,3>P;
            for(unsigned A=0;A<3;++A){P[A]=Origin[A]+double(V.Position[A]);if(!std::isfinite(P[A]))throw Rejected{Failure::InvalidInput};}
            return P;
        };
        const auto Capture=[&](const std::array<double,3>&World,const RenderVertex&V){
            HeightBoundaryPoint P;float*Coordinates[]{&P.Position.X,&P.Position.Y,&P.Position.Z};
            for(unsigned A=0;A<3;++A){const auto Local=World[A]-Chart[A];
                if(!std::isfinite(Local)||std::abs(Local)>8388608)throw Rejected{Failure::NeedsVolume};
                *Coordinates[A]=float(Local);
                if(double(*Coordinates[A])!=Local||
                    double(*Coordinates[A])+Chart[A]!=World[A])throw Rejected{Failure::NeedsVolume};
                if(*Coordinates[A]==0)*Coordinates[A]=0;}
            P.Normal={V.Normal.x,V.Normal.y,V.Normal.z};
            const auto Length=double(P.Normal.X)*P.Normal.X+double(P.Normal.Y)*P.Normal.Y+double(P.Normal.Z)*P.Normal.Z;
            if(!std::isfinite(Length)||Length<1e-12||Length>4)throw Rejected{Failure::NeedsVolume};
            const auto Id=Identity(P.Position);auto At=Points.find(Id);
            if(At==Points.end()){if(Points.size()==O.MaximumPoints)throw Rejected{Failure::WorkLimit};Points.emplace(Id,Point{P});}
            else if(At->second.Value.Normal!=P.Normal)throw Rejected{Failure::NeedsVolume};
            return Id;
        };
        for(const auto&R:Resources){
            if(Stop.stop_requested())return Reject(Failure::Canceled);
            if(bool(R.Mesh)==bool(R.Surface)||!Finite(R.Origin)||
                std::abs(R.Origin.X)>std::numeric_limits<float>::max()||std::abs(R.Origin.Y)>std::numeric_limits<float>::max()||std::abs(R.Origin.Z)>std::numeric_limits<float>::max()||
                double(float(R.Origin.X))!=R.Origin.X||double(float(R.Origin.Y))!=R.Origin.Y||double(float(R.Origin.Z))!=R.Origin.Z)
                return Reject(Failure::InvalidInput);
            if(R.Mesh&&(!R.Mesh->Mesh.IsValid()||!R.Mesh->Vertices||!R.Mesh->HasIndexData()))return Reject(Failure::InvalidInput);
            const auto IndexCount=R.Mesh?R.Mesh->GetIndexCount():R.Surface->Indices.size();
            const auto VertexCount=R.Mesh?R.Mesh->Vertices->size():R.Surface->Vertices.size();
            if(!IndexCount||IndexCount%3)return Reject(Failure::InvalidInput);
            for(std::size_t T=0;T<IndexCount;T+=3){
                if(Stop.stop_requested())return Reject(Failure::Canceled);
                if(Result.TrianglesRead==O.MaximumTriangles)return Reject(Failure::WorkLimit);++Result.TrianglesRead;
                if(O.Diagnostic)O.Diagnostic->TrianglesRead=Result.TrianglesRead;
                std::array<RenderVertex,3>V;std::array<std::array<double,3>,3>P;unsigned OnPlane{};
                for(unsigned J=0;J<3;++J){const auto I=R.Mesh?R.Mesh->GetIndex(T+J):R.Surface->Indices[T+J];if(I>=VertexCount)return Reject(Failure::InvalidInput);
                    if(R.Mesh)V[J]=R.Mesh->Vertices->at(I);
                    else{const auto&S=R.Surface->Vertices[I];V[J].Position={S.Position.X,S.Position.Y,S.Position.Z};V[J].Normal={S.Normal.X,S.Normal.Y,S.Normal.Z};}
                    P[J]=Position(R,V[J]);OnPlane+=P[J][NormalAxis]==Plane;}
                if(OnPlane==3)return Reject(Failure::NeedsVolume); // coplanar sheet is not a top chain
                for(unsigned J=0;J<3;++J){const auto Next=(J+1)%3;
                    if(P[J][NormalAxis]!=Plane||P[Next][NormalAxis]!=Plane)continue;
                    const auto A=P[J][ParameterAxis]-Chart[ParameterAxis],B=P[Next][ParameterAxis]-Chart[ParameterAxis];
                    if(std::max(A,B)<0||std::min(A,B)>Width)continue;
                    // Do not invent a new intersection in the actual neighbor
                    // segment. Owner must provide a matching endpoint cohort.
                    if(A<0||A>Width||B<0||B>Width)return Reject(Failure::NeedsVolume);
                    // Equal face parameter can be a nonzero vertical edge in
                    // a lower component. The selected top still must increase;
                    // lower edges need the original complete occlusion proof.
                    if(P[J]==P[Next])return Reject(Failure::NeedsVolume);
                    auto X=Capture(P[J],V[J]),Y=Capture(P[Next],V[Next]);if(Y<X)std::swap(X,Y);
                    if(X==Y)return Reject(Failure::NeedsVolume);
                    if(++Edges[{X,Y}]>2)return Reject(Failure::NeedsVolume);
                }
            }
        }
        for(const auto&[Edge,Count]:Edges)if(Count==1){
            const auto Connect=[&](PointKey A,PointKey B){auto&P=Points.at(A);if(P.Degree==2)throw Rejected{Failure::NeedsVolume};P.Neighbors[P.Degree++]=B;};
            Connect(Edge.first,Edge.second);Connect(Edge.second,Edge.first);
        }
        auto Start=Points.end();std::size_t Live{},Ends{};
        for(auto At=Points.begin();At!=Points.end();++At){const auto&P=At->second;if(!P.Degree)continue;++Live;
            if(P.Degree==1){++Ends;if(Axis(P.Value.Position,ParameterAxis)==0&&P.Value.Normal.Y>0&&
                (Start==Points.end()||P.Value.Position.Y>Start->second.Value.Position.Y))Start=At;}}
        if(Start==Points.end()||(!Envelope&&Ends!=2)){
#if defined(GARGANTUAN_WORK_TRACE)
            // One bounded, allocation-free rejected graph per process. These
            // are the already computed exact actual-input graph facts, not a
            // second extraction or an alternative acceptance path. The fixed
            // trace recorder owns all emitted bytes and reports any overflow.
            static std::atomic_flag Captured=ATOMIC_FLAG_INIT;
            if(O.Diagnostic&&trace::Recording()&&!Envelope&&!Key.Level&&!Captured.test_and_set(std::memory_order_relaxed)){
                O.Diagnostic->RejectedGraphCaptured=true;
                trace::Event("HeightBoundaryGraphHeader",Points.size(),Live,Key.X,Side,Key.Z,std::bit_cast<std::uint64_t>(YOrigin));
                trace::Event("HeightBoundaryGraphGrid",std::bit_cast<std::uint64_t>(Grid.GetSpacing()),std::bit_cast<std::uint64_t>(Width));
                trace::Event("HeightBoundaryGraphState",Start!=Points.end(),Ends,0,0,0,Resources.size());
                std::size_t Index{};
                for(const auto&[Id,P]:Points){
                    trace::Event("HeightBoundaryGraphPoint",Index,P.Degree,Id[0],Id[1],Id[2]);
                    trace::Event("HeightBoundaryGraphNormal",Index,0,std::bit_cast<std::uint32_t>(P.Value.Normal.X),
                        std::bit_cast<std::uint32_t>(P.Value.Normal.Y),std::bit_cast<std::uint32_t>(P.Value.Normal.Z));
                    for(unsigned N=0;N<P.Degree;++N)trace::Event("HeightBoundaryGraphLink",Index,N,P.Neighbors[N][0],P.Neighbors[N][1],P.Neighbors[N][2]);
                    ++Index;
                }
                for(std::size_t N=0;N<Resources.size();++N){const auto&R=Resources[N];
                    trace::Event("HeightBoundaryGraphResource",N,R.Mesh?R.Mesh->Vertices->size():R.Surface->Vertices.size(),
                        std::bit_cast<std::int64_t>(R.Origin.X),std::bit_cast<std::int64_t>(R.Origin.Y),std::bit_cast<std::int64_t>(R.Origin.Z),
                        R.Mesh?R.Mesh->GetIndexCount():R.Surface->Indices.size());}
            }
#endif
            return Reject(Failure::NeedsVolume);
        }
        std::pmr::set<PointKey>Visited{&Memory};
        auto Current=Start;std::optional<PointKey>Previous;
        for(;;){
            if(Stop.stop_requested())return Reject(Failure::Canceled);
            if(Result.Points.size()==Live)return Reject(Failure::NeedsVolume);
            const auto&P=Current->second;Result.Points.push_back(P.Value);
            if(P.Value.Normal.Y<=0)return Reject(Failure::NeedsVolume);
            if(Envelope&&(P.Value.Position.Y+YOrigin<Envelope->MinimumY||P.Value.Position.Y+YOrigin>Envelope->MaximumY))return Reject(Failure::NeedsVolume);
            Visited.insert(Current->first);
            std::optional<PointKey>Next;
            for(unsigned J=0;J<P.Degree;++J)if(!Previous||P.Neighbors[J]!=*Previous){if(Next)return Reject(Failure::NeedsVolume);Next=P.Neighbors[J];}
            if(!Next)break;
            const auto At=Points.find(*Next);if(At==Points.end()||Axis(At->second.Value.Position,ParameterAxis)<=Axis(P.Value.Position,ParameterAxis))return Reject(Failure::NeedsVolume);
            Previous=Current->first;Current=At;
        }
        if(Axis(Result.Points.back().Position,ParameterAxis)!=Width)return Reject(Failure::NeedsVolume);
        if(!CanonicalTopWitness.empty()){
            if(CanonicalTopWitness.size()!=Result.Points.size())return Reject(Failure::NeedsVolume);
            for(std::size_t N=0;N<Result.Points.size();++N){const auto&A=Result.Points[N];const auto&B=CanonicalTopWitness[N];
                const std::array<float,6>Actual{A.Position.X,A.Position.Y,A.Position.Z,A.Normal.X,A.Normal.Y,A.Normal.Z},
                    Expected{B.Position.X,B.Position.Y,B.Position.Z,B.Normal.X,B.Normal.Y,B.Normal.Z};
                for(unsigned Coordinate=0;Coordinate<Actual.size();++Coordinate)
                    if(std::bit_cast<std::uint32_t>(Actual[Coordinate])!=std::bit_cast<std::uint32_t>(Expected[Coordinate]))return Reject(Failure::NeedsVolume);
            }
        }
        if(Result.Points.size()!=Live){
            if(!Envelope)return Reject(Failure::NeedsVolume);
            const auto Tick=[&]{if(Stop.stop_requested())throw Rejected{Failure::Canceled};
                if(Result.OcclusionChecks==O.MaximumOcclusionChecks)throw Rejected{Failure::WorkLimit};++Result.OcclusionChecks;
                if(O.Diagnostic)O.Diagnostic->OcclusionChecks=Result.OcclusionChecks;};
            const auto Parameter=[&](const HeightBoundaryPoint&P,bool Rounded){return Rounded?
                double(float(Chart[ParameterAxis]+Axis(P.Position,ParameterAxis))):Axis(P.Position,ParameterAxis);};
            const auto Height=[&](const HeightBoundaryPoint&P,bool Rounded){return Rounded?
                double(float(YOrigin+P.Position.Y)):double(P.Position.Y);};
            for(std::size_t I=1;I<Result.Points.size();++I){Tick();
                if(Parameter(Result.Points[I],true)<=Parameter(Result.Points[I-1],true))return Reject(Failure::NeedsVolume);}
            const auto Below=[&](const HeightBoundaryPoint&A,const HeightBoundaryPoint&B,bool Rounded){
                const auto Ta=Parameter(A,Rounded),Tb=Parameter(B,Rounded),Ya=Height(A,Rounded),Yb=Height(B,Rounded);
                const auto Check=[&](double T,double LoopY){
                    Tick();const auto At=std::ranges::lower_bound(Result.Points,T,{},[&](const auto&P){return Parameter(P,Rounded);});
                    double TopY{};
                    if(At!=Result.Points.end()&&Parameter(*At,Rounded)==T)TopY=Height(*At,Rounded);
                    else{if(At==Result.Points.begin()||At==Result.Points.end())throw Rejected{Failure::NeedsVolume};
                        const auto&P=*(At-1);const auto Alpha=(T-Parameter(P,Rounded))/(Parameter(*At,Rounded)-Parameter(P,Rounded));
                        TopY=Height(P,Rounded)+(Height(*At,Rounded)-Height(P,Rounded))*Alpha;}
                    const auto Magnitude=1+std::abs(YOrigin)+Width+std::abs(TopY)+std::abs(LoopY);
                    // Actual chart positions are f32-exact. Keep a conservative
                    // world-addition/GPU f32 margin as well as f64 evaluation.
                    const auto Margin=512*std::numeric_limits<double>::epsilon()*Magnitude+
                        8*std::numeric_limits<float>::epsilon()*(1+std::abs(YOrigin)+std::abs(TopY)+std::abs(LoopY));
                    if(!(TopY-LoopY>Margin))throw Rejected{Failure::NeedsVolume};
                };
                Check(Ta,Ya);Check(Tb,Yb);
                if(Ta==Tb)return;
                for(const auto&P:Result.Points){Tick();const auto T=Parameter(P,Rounded);if(T<=std::min(Ta,Tb)||T>=std::max(Ta,Tb))continue;
                    Check(T,Ya+(Yb-Ya)*(T-Ta)/(Tb-Ta));}
            };
            // Open intersections first, then remaining closed cycles. This
            // keeps each graph visit bounded without an unaccounted component
            // vector or repeatedly rescanning the entire graph per component.
            for(unsigned Pass=0;Pass<2;++Pass)for(auto At=Points.begin();At!=Points.end();++At)if(At->second.Degree&&!Visited.contains(At->first)&&
                (Pass||At->second.Degree==1)){
                const bool Open=At->second.Degree==1;
                const auto OnBoundary=[&](const Point&P){const auto T=Axis(P.Value.Position,ParameterAxis);return T==0||T==Width;};
                if(Open&&!OnBoundary(At->second)){
                    if(O.IncompleteLowerEndpoint)*O.IncompleteLowerEndpoint=At->second.Value.Position;
                    return Reject(Failure::NeedsVolume);
                }
                auto CurrentLoop=At;std::optional<PointKey>Prior;
                for(;;){
                    Tick();if(!CurrentLoop->second.Degree||Visited.contains(CurrentLoop->first))return Reject(Failure::NeedsVolume);
                    Visited.insert(CurrentLoop->first);
                    const auto&P=CurrentLoop->second;std::optional<PointKey>Next;
                    for(unsigned J=0;J<P.Degree;++J)if(!Prior||P.Neighbors[J]!=*Prior){if(Next&&Prior)return Reject(Failure::NeedsVolume);if(!Next)Next=P.Neighbors[J];}
                    if(!Next){if(!Open||CurrentLoop==At||P.Degree!=1||!OnBoundary(P)){
                        if(O.IncompleteLowerEndpoint&&Open&&CurrentLoop!=At&&P.Degree==1&&!OnBoundary(P))
                            *O.IncompleteLowerEndpoint=P.Value.Position;
                        return Reject(Failure::NeedsVolume);
                    }break;}
                    const auto NextAt=Points.find(*Next);if(NextAt==Points.end())return Reject(Failure::NeedsVolume);
                    Below(P.Value,NextAt->second.Value,false);Below(P.Value,NextAt->second.Value,true);++Result.OccludedEdges;
                    if(*Next==At->first){if(Open)return Reject(Failure::NeedsVolume);break;}
                    Prior=CurrentLoop->first;CurrentLoop=NextAt;
                }
                ++Result.OccludedComponents;Result.OccludedOpenComponents+=Open;
            }
            if(Visited.size()!=Live)return Reject(Failure::NeedsVolume);
        }
        std::vector<HeightBoundaryPoint>(Result.Points.begin(),Result.Points.end()).swap(Result.Points);
        Result.WorkBytes=Memory.GetPeak();return Result;
    }catch(const Rejected&E){
#if defined(GARGANTUAN_WORK_TRACE)
        if(trace::Recording()&&(!O.Diagnostic||!O.Diagnostic->SuppressRejectSite))trace::Event("HeightBoundaryRejectSite",E.Site,std::uint64_t(E.Why),
            Key.X,Side,Key.Z,(std::uint64_t(Key.Level)<<8)|unsigned(Envelope!=nullptr));
#endif
        return std::unexpected(E.Why);
    }
     catch(const VisualWorkLimit&){return std::unexpected(Failure::WorkLimit);}
     catch(const std::bad_alloc&){return std::unexpected(Failure::AllocationFailure);}
}
