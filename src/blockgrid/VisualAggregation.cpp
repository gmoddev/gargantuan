#include "gargantuan/blockgrid/VisualAggregation.hpp"
#include "gargantuan/blockgrid/Assets.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <tuple>

namespace gargantuan::blockgrid {
    namespace {
        constexpr std::size_t MaximumInputs=65536,MaximumMembers=128,MaximumFragments=256;
        struct Box {glm::dvec3 Minimum,Maximum;};
        struct Proxy {std::uint32_t At;VisualFeature Feature;};
        struct Node {glm::vec3 Minimum,Maximum;std::uint32_t First{},Count{},Left{},Right{};};
        constexpr std::size_t ScratchBytes(std::size_t Count){
            return Count*(sizeof(VisualFeature)+2*sizeof(std::uint32_t)+2*sizeof(std::uint8_t))+
                (Count/2)*sizeof(Proxy)+(Count/2+1)*sizeof(Node)+2*MaximumFragments*sizeof(Box)+65536;
        }
        static_assert(ScratchBytes(32768)<=6*1024*1024,"Logical aggregation exceeds its production scratch reservation");
        bool Finite(glm::vec3 V){return !glm::any(glm::isnan(V))&&!glm::any(glm::isinf(V));}
        bool Valid(glm::vec3 A,glm::vec3 B){return Finite(A)&&Finite(B)&&glm::all(glm::lessThan(A,B))&&glm::all(glm::lessThanEqual(glm::abs(A),glm::vec3(CoordinateLimit)))&&glm::all(glm::lessThanEqual(glm::abs(B),glm::vec3(CoordinateLimit)));}
        bool Overlap(const Box &A,const Box &B){return glm::all(glm::lessThan(A.Minimum,B.Maximum))&&glm::all(glm::greaterThan(A.Maximum,B.Minimum));}
        auto Canonical(const VisualFeature &F){return std::tuple{F.Value.Definition,F.Value.Orientation,F.Minimum.x,F.Minimum.y,F.Minimum.z,F.Maximum.x,F.Maximum.y,F.Maximum.z};}
        bool Eligible(const Field &Definitions,const VisualFeature &F){
            const auto &D=Definitions.GetDefinition(F.Value.Definition);
            if(F.Clipped||D.Geometry!=Shape::Cube)return false;
            if(!D.Assets)return true;const auto &V=D.Assets->Resolved;
            if(!V||V->VisualMesh)return false;
            if(!V->FullyOpaque&&!std::ranges::all_of(V->FullPixelCoverage,[](bool Covered){return Covered;}))return false;
            const auto Solid=[](const RenderMaterialState &M){return M.OpacityMode!=RenderOpacityMode::Transparent;};
            if(V->Material&&!Solid(*V->Material))return false;
            for(const auto &M:V->FaceMaterials)if(M&&!Solid(*M))return false;
            return true;
        }
        bool Subtract(Box Rest,const Box &Cut,std::vector<Box> &Out){
            const auto Push=[&](Box Piece){if(Out.size()==MaximumFragments)return false;Out.push_back(Piece);return true;};
            if(!Overlap(Rest,Cut))return Push(Rest);
            for(unsigned A=0;A<3;++A){
                if(Rest.Minimum[A]<Cut.Minimum[A]){auto P=Rest;P.Maximum[A]=Cut.Minimum[A];if(!Push(P))return false;Rest.Minimum[A]=Cut.Minimum[A];}
                if(Rest.Maximum[A]>Cut.Maximum[A]){auto P=Rest;P.Minimum[A]=Cut.Maximum[A];if(!Push(P))return false;Rest.Maximum[A]=Cut.Maximum[A];}
            }
            return true;
        }
    }
    std::size_t GetVisualAggregationScratchBytes(std::size_t InputCount)noexcept{
        return InputCount<=MaximumInputs?ScratchBytes(InputCount):std::numeric_limits<std::size_t>::max();
    }
    std::expected<VisualAggregationResult,std::string> AggregateVisualFeatures(const Field &Definitions,
        std::span<const VisualFeature> Input,std::span<const VisualProtectedBox> Protected,
        const VisualAggregationOptions &Options,std::stop_token Stop){
        if(Input.size()>MaximumInputs||Protected.size()>MaximumInputs||!std::isfinite(Options.MaximumError)||Options.MaximumError<0||Options.MaximumError>128||
            !std::isfinite(Options.GroupingSpan)||Options.GroupingSpan<.5||Options.GroupingSpan>4096||Options.MaximumOutput>MaximumInputs||!Options.MaximumOutput||
            !Options.MaximumWork||Options.MaximumWork>8'000'000)return std::unexpected("AggregationOptions");
        for(const auto &F:Input)if(!Valid(F.Minimum,F.Maximum)||F.Value.Definition==Air||!ValidBlock(F.Value)||
            (F.Value.Definition>Brick&&F.Value.Definition-Brick>Definitions.GetDefinitionCount()))return std::unexpected("AggregationInput");
        for(const auto &B:Protected)if(!Valid(B.Minimum,B.Maximum))return std::unexpected("AggregationProtection");
        if(Stop.stop_requested())return std::unexpected("Canceled");
        try {
            VisualAggregationResult Result;Result.Features.reserve(Input.size());
            std::vector<std::uint32_t> Order;Order.reserve(Input.size());std::vector<std::uint8_t> Eligibility(Input.size());
            for(std::uint32_t I=0;I<Input.size();++I)if((Eligibility[I]=Eligible(Definitions,Input[I])))Order.push_back(I);
            const auto Key=[&](std::uint32_t I){const auto &F=Input[I];
                const auto Cell=glm::floor((glm::dvec3(F.Minimum)+glm::dvec3(F.Maximum))*(.5/Options.GroupingSpan));
                return std::tuple{F.Value.Definition,F.Value.Orientation,std::int64_t(Cell.x),std::int64_t(Cell.y),std::int64_t(Cell.z)};};
            std::ranges::sort(Order,[&](auto A,auto B){return Key(A)!=Key(B)?Key(A)<Key(B):Canonical(Input[A])<Canonical(Input[B]);});
            std::vector<std::uint8_t> Removed(Input.size());
            std::vector<Proxy> Proxies;Proxies.reserve(Input.size()/2);
            const auto Spend=[&](std::size_t Work){if(Work>Options.MaximumWork-Result.Work){Result.WorkLimited=true;return false;}Result.Work+=Work;return true;};
            // Eight-reference leaves keep this immutable query index below
            // N/2 reserved nodes, rather than allocating a node per primitive.
            // Foreign material/orientation pieces are barriers even when they
            // are themselves eligible cubes (not merely transparent shapes).
            std::vector<std::uint32_t> Obstacles(Input.size());std::iota(Obstacles.begin(),Obstacles.end(),0);
            std::vector<Node> Tree;Tree.reserve(Input.size()/2+1);
            const auto Build=[&](auto &&Self,std::uint32_t First,std::uint32_t Count)->std::uint32_t {
                const auto At=static_cast<std::uint32_t>(Tree.size());Tree.push_back({Input[Obstacles[First]].Minimum,Input[Obstacles[First]].Maximum,First,Count});
                for(std::size_t I=First;I<std::size_t(First)+Count;++I){Tree[At].Minimum=glm::min(Tree[At].Minimum,Input[Obstacles[I]].Minimum);Tree[At].Maximum=glm::max(Tree[At].Maximum,Input[Obstacles[I]].Maximum);}
                if(Count>8){const auto Extent=Tree[At].Maximum-Tree[At].Minimum;unsigned Axis=0;if(Extent.y>Extent.x)Axis=1;if(Extent.z>Extent[Axis])Axis=2;
                    auto Range=std::span(Obstacles).subspan(First,Count);const auto Half=Count/2;
                    std::nth_element(Range.begin(),Range.begin()+Half,Range.end(),[&](auto A,auto B){const auto CA=double(Input[A].Minimum[Axis])+Input[A].Maximum[Axis],CB=double(Input[B].Minimum[Axis])+Input[B].Maximum[Axis];return CA!=CB?CA<CB:Canonical(Input[A])<Canonical(Input[B]);});
                    const auto Left=Self(Self,First,Half),Right=Self(Self,First+Half,Count-Half);Tree[At].Left=Left;Tree[At].Right=Right;Tree[At].Count=0;
                }return At;
            };
            if(!Input.empty())Build(Build,0,static_cast<std::uint32_t>(Input.size()));
            const auto Foreign=[&](auto &&Self,std::uint32_t At,const Box &Hull,Block Value)->bool {
                if(!Spend(1))return true;const auto &N=Tree[At];
                if(!Overlap(Hull,{glm::dvec3(N.Minimum),glm::dvec3(N.Maximum)}))return false;
                if(!N.Count)return Self(Self,N.Left,Hull,Value)||Self(Self,N.Right,Hull,Value);
                for(std::size_t I=N.First;I<std::size_t(N.First)+N.Count;++I){if(!Spend(1))return true;const auto Id=Obstacles[I];
                    if((!Eligibility[Id]||Input[Id].Value!=Value)&&Overlap(Hull,{glm::dvec3(Input[Id].Minimum),glm::dvec3(Input[Id].Maximum)}))return true;}
                return false;
            };
            std::vector<Box> Remaining,Next;Remaining.reserve(MaximumFragments);Next.reserve(MaximumFragments);
            const auto Certified=[&](std::span<const std::uint32_t> Members,const Box &Hull,double Error){
                // Each expanded reference box is a subset of the Euclidean
                // Error-neighborhood (Linf radius Error/sqrt3). Subtracting their
                // complete union from the hull is a sound whole-volume proof,
                // including different aspect ratios and disconnected sources.
                const double Infinity=std::numeric_limits<double>::infinity();
                const double Radius=Error?std::nextafter(Error/std::nextafter(std::sqrt(3.0),Infinity),0.0):0.0;
                // Cheap, rigorous single-reference certificate first. Distance
                // to one convex box is bounded by the farthest hull corner;
                // the independent axis extrema select that corner exactly.
                for(auto I:Members){
                    if(!Spend(1))return false;
                    const auto Delta=glm::max(glm::max(glm::dvec3(Input[I].Minimum)-Hull.Minimum,Hull.Maximum-glm::dvec3(Input[I].Maximum)),glm::dvec3(0));
                    if(Delta==glm::dvec3(0))return true;
                    if(Error){double Squared{};for(unsigned A=0;A<3;++A){
                            const auto Term=std::nextafter(Delta[A]*Delta[A],Infinity);
                            Squared=std::nextafter(Squared+Term,Infinity);
                        }
                        if(Squared<=std::nextafter(Error*Error,0.0))return true;
                    }
                }
                std::array<std::uint32_t,MaximumMembers> Ranked{};std::copy(Members.begin(),Members.end(),Ranked.begin());
                auto References=std::span(Ranked).first(Members.size());
                const auto Volume=[&](auto I){const auto D=glm::dvec3(Input[I].Maximum)-glm::dvec3(Input[I].Minimum);return D.x*D.y*D.z;};
                std::ranges::sort(References,[&](auto A,auto B){return Volume(A)!=Volume(B)?Volume(A)>Volume(B):Canonical(Input[A])<Canonical(Input[B]);});
                Remaining.clear();Remaining.push_back(Hull);
                for(auto I:References){
                    if(Stop.stop_requested()||!Spend(Remaining.size()))return false;
                    Box Expanded{glm::dvec3(Input[I].Minimum),glm::dvec3(Input[I].Maximum)};
                    if(Radius)for(unsigned A=0;A<3;++A){
                        // Inward rounding also bounds the final coordinate
                        // arithmetic when the source lies far from the origin.
                        Expanded.Minimum[A]=std::nextafter(Expanded.Minimum[A]-Radius,Expanded.Minimum[A]);
                        Expanded.Maximum[A]=std::nextafter(Expanded.Maximum[A]+Radius,Expanded.Maximum[A]);
                    }
                    Next.clear();for(const auto &P:Remaining)if(!Subtract(P,Expanded,Next))return false;
                    Remaining.swap(Next);if(Remaining.empty())return true;
                }return false;
            };
            const auto Visit=[&](auto &&Self,std::span<std::uint32_t> Members)->void {
                if(Members.size()<2||Stop.stop_requested()||Result.WorkLimited)return;
                Box Hull{glm::dvec3(Input[Members.front()].Minimum),glm::dvec3(Input[Members.front()].Maximum)};
                glm::dvec3 CenterMin(std::numeric_limits<double>::max()),CenterMax(-std::numeric_limits<double>::max());
                for(auto I:Members){Hull.Minimum=glm::min(Hull.Minimum,glm::dvec3(Input[I].Minimum));Hull.Maximum=glm::max(Hull.Maximum,glm::dvec3(Input[I].Maximum));
                    const auto Center=(glm::dvec3(Input[I].Minimum)+glm::dvec3(Input[I].Maximum))*.5;CenterMin=glm::min(CenterMin,Center);CenterMax=glm::max(CenterMax,Center);}
                bool ProtectedGroup=false;
                for(const auto &B:Protected){if(!Spend(1))return;if(Overlap(Hull,{glm::dvec3(B.Minimum),glm::dvec3(B.Maximum)})){ProtectedGroup=true;break;}}
                if(ProtectedGroup)++Result.ProtectedGroups;
                const double Error=ProtectedGroup?0:Options.MaximumError;
                const bool Exact=Certified(Members,Hull,0);
                const bool Blocked=!Exact&&!Result.WorkLimited&&Foreign(Foreign,0,Hull,Input[Members.front()].Value);
                if(Exact||(!Blocked&&!Result.WorkLimited&&Error>0&&Certified(Members,Hull,Error))){
                    const auto First=*std::ranges::min_element(Members);auto Feature=Input[First];
                    Feature.Minimum=glm::vec3(Hull.Minimum);Feature.Maximum=glm::vec3(Hull.Maximum);
                    Proxies.push_back({First,Feature});for(auto I:Members)Removed[I]=true;
                    ++Result.MergedGroups;if(Exact)++Result.ExactGroups;else Result.MaximumErrorBound=std::max(Result.MaximumErrorBound,Error);
                    return;
                }
                if(Result.WorkLimited)return;
                const auto Spread=CenterMax-CenterMin;unsigned Axis=0;if(Spread.y>Spread.x)Axis=1;if(Spread.z>Spread[Axis])Axis=2;
                std::ranges::sort(Members,[&](auto A,auto B){const auto CA=double(Input[A].Minimum[Axis])+Input[A].Maximum[Axis],CB=double(Input[B].Minimum[Axis])+Input[B].Maximum[Axis];
                    return CA!=CB?CA<CB:Canonical(Input[A])<Canonical(Input[B]);});
                const auto Half=Members.size()/2;Self(Self,Members.first(Half));Self(Self,Members.subspan(Half));
            };
            for(std::size_t At=0;At<Order.size();){
                auto End=At+1;while(End<Order.size()&&End-At<MaximumMembers&&Key(Order[End])==Key(Order[At]))++End;
                Visit(Visit,std::span(Order).subspan(At,End-At));At=End;
            }
            if(Stop.stop_requested())return std::unexpected("Canceled");
            std::ranges::sort(Proxies,{},&Proxy::At);std::size_t ProxyAt{};
            for(std::size_t I=0;I<Input.size();++I){if(ProxyAt<Proxies.size()&&Proxies[ProxyAt].At==I)Result.Features.push_back(Proxies[ProxyAt++].Feature);
                if(!Removed[I])Result.Features.push_back(Input[I]);}
            if(Result.Features.size()>Options.MaximumOutput)return std::unexpected("AggregationOutputLimit");
            return Result;
        }catch(const std::bad_alloc&){return std::unexpected("AllocationFailure");}
    }
}
