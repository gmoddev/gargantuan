#include "gargantuan/blockgrid/VisualAggregation.hpp"
#include "gargantuan/blockgrid/Assets.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <tuple>
using namespace gargantuan;
using namespace gargantuan::blockgrid;
namespace {
    void Require(bool V,const char *M){if(!V)throw std::runtime_error(M);}
    VisualFeature Part(glm::vec3 Min,glm::vec3 Max,Block Value={Stone,0}){return {Min,Max,Value};}
    auto Key(const VisualFeature &F){return std::tuple{F.Value.Definition,F.Value.Orientation,F.Minimum.x,F.Minimum.y,F.Minimum.z,F.Maximum.x,F.Maximum.y,F.Maximum.z};}
    void Run(){
        Require(GetVisualAggregationScratchBytes(32768)<=6*1024*1024,"production input cap exceeds its module scratch reservation");
        Require(GetVisualAggregationScratchBytes(32768)>GetVisualAggregationScratchBytes(16384),"scratch charge must include scalable output and query indices");
        Require(GetVisualAggregationScratchBytes(65537)==std::numeric_limits<std::size_t>::max(),"unsupported input count obtained a finite reservation");
        Field Definitions;VisualAggregationOptions Options{.MaximumError=.25,.GroupingSpan=256};
        std::vector<VisualFeature> Pair{Part({0,0,0},{1,1,1}),Part({1.2f,0,0},{2.2f,1,1})};
        auto Merged=AggregateVisualFeatures(Definitions,Pair,{},Options);
        Require(Merged&&Merged->Features.size()==1&&Merged->MergedGroups==1&&Merged->MaximumErrorBound==.25,"small exact material gap did not obtain certified conservative proxy");
        Require(Merged->Features.front().Minimum==Pair.front().Minimum&&Merged->Features.front().Maximum==Pair.back().Maximum,"proxy must contain every original feature bound");
        // Dense point control is additional evidence; the implementation's proof
        // covers the complete continuous hull, not just these samples.
        for(unsigned X=0;X<=110;++X)for(unsigned Y=0;Y<=10;++Y)for(unsigned Z=0;Z<=10;++Z){
            const glm::dvec3 P(2.2*X/110.,Y/10.,Z/10.);double Distance=1e9;
            for(const auto &F:Pair){const auto Delta=glm::max(glm::max(glm::dvec3(F.Minimum)-P,P-glm::dvec3(F.Maximum)),glm::dvec3(0));Distance=std::min(Distance,glm::length(Delta));}
            Require(Distance<=Options.MaximumError,"certified outward error exceeded creator allowance");
        }
        const VisualProtectedBox Clear{{1,0,0},{1.2f,1,1}};
        const auto Protected=AggregateVisualFeatures(Definitions,Pair,std::span(&Clear,1),Options);
        Require(Protected&&Protected->Features==Pair&&Protected->ProtectedGroups>0,"coarse proxy filled a protected clear/resident opening");
        auto ExactPair=Pair;ExactPair[1].Minimum.x=1;
        const auto Exact=AggregateVisualFeatures(Definitions,ExactPair,std::span(&Clear,1),{.MaximumError=0,.GroupingSpan=256});
        Require(Exact&&Exact->Features.size()==1&&Exact->ExactGroups==1&&Exact->MaximumErrorBound==0,"a historical clear must not delete later exact fills or block safe zero-error union");
        std::vector<VisualFeature> Aspect{Part({0,0,0},{100,1,1}),Part({0,0,0},{1,100,1})};
        const auto Long=AggregateVisualFeatures(Definitions,Aspect,{},Options);
        Require(Long&&Long->Features==Aspect,"different-aspect-ratio boxes passed an unsound centre/corner-only distance test");
        auto Negative=Pair;for(auto &F:Negative){F.Minimum-=glm::vec3(64);F.Maximum-=glm::vec3(64);}
        auto Reversed=Negative;std::ranges::reverse(Reversed);
        const auto A=AggregateVisualFeatures(Definitions,Negative,{},Options),B=AggregateVisualFeatures(Definitions,Reversed,{},Options);
        Require(A&&B&&A->Features==B->Features&&A->Features.size()==1,"negative lattice or reversed input changed certified proxy geometry");
        auto Different=Pair;Different.back().Value.Definition=Brick;
        Require(AggregateVisualFeatures(Definitions,Different,{},Options)->Features==Different,"different material identities were merged");
        Different=Pair;Different.back().Value.Orientation=1;
        Require(AggregateVisualFeatures(Definitions,Different,{},Options)->Features==Different,"different material orientations were merged");
        auto WoodBlocked=Pair;WoodBlocked.push_back(Part({1.01f,0,0},{1.19f,1,1},{Brick,0}));
        Require(AggregateVisualFeatures(Definitions,WoodBlocked,{},Options)->Features==WoodBlocked,
            "expanded canopy must not cover previously exposed eligible foreign material");
        auto OrientationBlocked=Pair;OrientationBlocked.push_back(Part({1.01f,0,0},{1.19f,1,1},{Stone,1}));
        Require(AggregateVisualFeatures(Definitions,OrientationBlocked,{},Options)->Features==OrientationBlocked,
            "expanded canopy must not cover another eligible material orientation/UV phase");
        auto Binding=std::make_shared<AssetBinding>();Binding->Material=std::string(32,'1');Binding->Pins.push_back({Binding->Material,std::string(64,'2'),static_cast<std::uint8_t>(AssetKind::Material)});
        auto View=std::make_shared<ResolvedBlockAssets>();RenderMaterialState Mask;Mask.OpacityMode=RenderOpacityMode::Masked;Mask.DoubleSided=true;
        View->Material=Mask;View->FullyOpaque=false;Binding->Resolved=View;
        Definition Leaf;Leaf.Key="project:leaf";Leaf.Assets=Binding;Require(Definitions.Define(Leaf),"mask fixture definition");
        auto Leaves=Pair;for(auto &F:Leaves)F.Value.Definition=Definitions.GetDefinitionId(Leaf.Key);
        Require(AggregateVisualFeatures(Definitions,Leaves,{},Options)->Features==Leaves,"genuine alpha-cutout faces must retain exact shapes");
        View->FullPixelCoverage.fill(true);
        Require(AggregateVisualFeatures(Definitions,Leaves,{},Options)->Features.size()==1,"fully covered MASK cubes lost aggregation eligibility");
        auto Clipped=Pair;Clipped.back().Clipped=true;
        Require(AggregateVisualFeatures(Definitions,Clipped,{},Options)->Features==Clipped,"clipped native geometry was replaced by a box");
        bool ReplacePartial=false;
        for(auto Kind:{Shape::Slab,Shape::Wedge,Shape::Stairs}){
            Definition D;D.Key="project:partial";D.Geometry=Kind;Require(Definitions.Define(D,ReplacePartial),"partial shape fixture");ReplacePartial=true;
            auto Partial=Pair;for(auto &F:Partial)F.Value.Definition=Definitions.GetDefinitionId(D.Key);
            Require(AggregateVisualFeatures(Definitions,Partial,{},Options)->Features==Partial,"native partial shape must retain its exact geometry chart");
        }
        const auto Limited=AggregateVisualFeatures(Definitions,Pair,{}, {.MaximumError=.25,.GroupingSpan=256,.MaximumWork=1});
        Require(Limited&&Limited->WorkLimited&&Limited->Features==Pair,"work exhaustion must retain exact source features");
        Require(AggregateVisualFeatures(Definitions,Pair,{}, {.MaximumError=.25,.GroupingSpan=256,.MaximumOutput=1})->Features.size()==1,"coarsening must be allowed to fit a smaller output budget");
        Require(!AggregateVisualFeatures(Definitions,Different,{}, {.MaximumError=.25,.GroupingSpan=256,.MaximumOutput=1}),"output denial silently removed features");
        std::stop_source Stop;Stop.request_stop();Require(!AggregateVisualFeatures(Definitions,Pair,{},Options,Stop.get_token()),"canceled aggregation published partial proxies");
        std::cout<<"[BlockGrid:LogicalAggregation] whole-hull error, exact/protected, material/orientation, masks, negative/order and bounded fallback passed\n";
    }
}
int main()try{Run();return 0;}catch(const std::exception &E){std::cerr<<"[BlockGrid:LogicalAggregation] "<<E.what()<<'\n';return 1;}
