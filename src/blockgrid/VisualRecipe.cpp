#include "gargantuan/blockgrid/VisualRecipe.hpp"
#include "gargantuan/blockgrid/Assets.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace gargantuan::blockgrid {
    std::expected<std::vector<VisualFeature>,std::string> PrepareAuthoredVisual(const Field &Snapshot,
        VisualTileKey Key,std::stop_token Stop,std::size_t MaximumParts){
        std::vector<VisualFeature> Out;bool Canceled{},Exceeded{};
        const auto Minimum=Key.Minimum(1),Maximum=Minimum+glm::dvec3(Key.Span());
        Snapshot.ForEachLeaf([&](Cell Origin,const Leaf &Page){
            if(Canceled||Exceeded)return;if(Stop.stop_requested()){Canceled=true;return;}
            const glm::vec3 Base{Origin.X,Origin.Y,Origin.Z};
            if(glm::any(glm::greaterThanEqual(glm::dvec3(Base),Maximum))||glm::any(glm::lessThanEqual(glm::dvec3(Base+glm::vec3(8)),Minimum)))return;
            std::array<bool,LeafVolume> Used{};
            const auto At=[](unsigned X,unsigned Y,unsigned Z){return Z*64+Y*8+X;};
            for(unsigned Z=0;Z<8;++Z)for(unsigned Y=0;Y<8;++Y)for(unsigned X=0;X<8;++X){
                if(Used[At(X,Y,Z)])continue;const auto Value=Page.Get(X,Y,Z);if(Value.Definition==Air)continue;
                const auto &D=Snapshot.GetDefinition(Value.Definition);
                const bool Merge=D.Geometry==Shape::Cube&&(!D.Assets||!D.Assets->Resolved||!D.Assets->Resolved->VisualMesh);
                unsigned EX=X+1,EY=Y+1,EZ=Z+1;
                const auto Matches=[&](unsigned PX,unsigned PY,unsigned PZ){return !Used[At(PX,PY,PZ)]&&Page.Get(PX,PY,PZ)==Value;};
                if(Merge){while(EX<8&&Matches(EX,Y,Z))++EX;
                    while(EY<8){bool Same=true;for(auto PX=X;PX<EX;++PX)Same&=Matches(PX,EY,Z);if(!Same)break;++EY;}
                    while(EZ<8){bool Same=true;for(auto PY=Y;PY<EY;++PY)for(auto PX=X;PX<EX;++PX)Same&=Matches(PX,PY,EZ);if(!Same)break;++EZ;}}
                for(auto PZ=Z;PZ<EZ;++PZ)for(auto PY=Y;PY<EY;++PY)for(auto PX=X;PX<EX;++PX)Used[At(PX,PY,PZ)]=true;
                if(Out.size()>=MaximumParts){Exceeded=true;return;}
                Out.push_back({Base+glm::vec3(X,Y,Z),Base+glm::vec3(EX,EY,EZ),Value});
            }
        });
        if(Canceled||Stop.stop_requested())return std::unexpected("Canceled");
        if(Exceeded)return std::unexpected("AuthoredPartLimit");return Out;
    }
    namespace {
        bool Overlap(const VisualFeature &A,const VisualFeature &B){return glm::all(glm::lessThan(A.Minimum,B.Maximum))&&glm::all(glm::greaterThan(A.Maximum,B.Minimum));}
        bool Cube(const Field &F,Block B){const auto &D=F.GetDefinition(B.Definition);return D.Geometry==Shape::Cube&&(!D.Assets||!D.Assets->Resolved||!D.Assets->Resolved->VisualMesh);}
        bool Covers(const Field &F,Block B){
            if(B.Definition==Air)return true;if(!Cube(F,B))return false;const auto &D=F.GetDefinition(B.Definition);
            return !D.Assets||(D.Assets->Resolved&&(D.Assets->Resolved->FullyOpaque||std::ranges::all_of(D.Assets->Resolved->FullPixelCoverage,[](bool V){return V;})));
        }
        void Subtract(VisualFeature Rest,const VisualFeature &B,std::vector<VisualFeature> &Out){
            if(!Overlap(Rest,B)){Out.push_back(Rest);return;}
            for(unsigned Axis=0;Axis<3;++Axis){
                if(Rest.Minimum[Axis]<B.Minimum[Axis]){auto P=Rest;P.Maximum[Axis]=B.Minimum[Axis];Out.push_back(P);Rest.Minimum[Axis]=B.Minimum[Axis];}
                if(Rest.Maximum[Axis]>B.Maximum[Axis]){auto P=Rest;P.Minimum[Axis]=B.Maximum[Axis];Out.push_back(P);Rest.Maximum[Axis]=B.Maximum[Axis];}
            }
        }
        struct Slot {VisualFeature Feature;bool Alive{true};};
    }
    std::expected<std::vector<VisualFeature>,std::string> PrepareVisualRecipe(const Field &Definitions,
        const VisualSourceTile &Tile,std::stop_token Stop,std::size_t Budget){
        if(Budget<1024*1024||Budget>8*1024*1024)return std::unexpected("PreparationBudget");
        if(Stop.stop_requested())return std::unexpected("Canceled");
        constexpr unsigned Side=16, BucketCount=Side*Side*Side;
        const auto MaximumParts=std::min<std::size_t>(65536,Budget/384),MaximumSlots=2*MaximumParts,MaximumLinks=8*MaximumParts;
        const auto TileMin=glm::vec3(Tile.Key.Minimum(1)),TileMax=TileMin+glm::vec3(Tile.Key.Span());
        auto Buckets=std::make_unique<std::array<std::vector<std::uint32_t>,BucketCount>>();
        std::vector<Slot> Slots;Slots.reserve(MaximumSlots);
        std::vector<std::uint32_t> Seen;Seen.reserve(MaximumSlots);
        std::vector<std::uint32_t> Candidates;Candidates.reserve(MaximumSlots);
        std::size_t Alive{},Links{};std::uint32_t Query{};
        const auto Bins=[&](const VisualFeature &F){
            const auto Minimum=glm::clamp(glm::ivec3(glm::floor((F.Minimum-TileMin)/float(Tile.Key.Span())*float(Side))),glm::ivec3(0),glm::ivec3(Side-1));
            const auto Maximum=glm::clamp(glm::ivec3(glm::ceil((F.Maximum-TileMin)/float(Tile.Key.Span())*float(Side)))-glm::ivec3(1),glm::ivec3(0),glm::ivec3(Side-1));
            return std::pair{Minimum,Maximum};
        };
        const auto Index=[&](std::uint32_t Id){
            const auto [Min,Max]=Bins(Slots[Id].Feature);const auto N=std::size_t(Max.x-Min.x+1)*(Max.y-Min.y+1)*(Max.z-Min.z+1);
            if(N>MaximumLinks-std::min(Links,MaximumLinks))return false;
            for(auto Z=Min.z;Z<=Max.z;++Z)for(auto Y=Min.y;Y<=Max.y;++Y)for(auto X=Min.x;X<=Max.x;++X)(*Buckets)[Z*Side*Side+Y*Side+X].push_back(Id);
            Links+=N;return true;
        };
        const auto Compact=[&](){
            std::erase_if(Slots,[](const auto &S){return !S.Alive;});Seen.assign(Slots.size(),0);Query=0;
            // Reclaim historical bucket capacities as well as logical links;
            // repeated moved recipes must not retain a per-bucket high-water sum.
            for(auto &B:*Buckets)std::vector<std::uint32_t>().swap(B);Links=0;
            for(std::uint32_t I=0;I<Slots.size();++I)if(!Index(I))return false;return true;
        };
        const auto Add=[&](VisualFeature Feature){
            if(Cube(Definitions,Feature.Value)){Feature.Minimum=glm::max(Feature.Minimum,TileMin);Feature.Maximum=glm::min(Feature.Maximum,TileMax);}
            if(glm::any(glm::greaterThanEqual(Feature.Minimum,Feature.Maximum)))return true;
            if(Alive>=MaximumParts||Slots.size()>=MaximumSlots)return false;
            Slots.push_back({Feature});Seen.push_back(0);++Alive;return Index(static_cast<std::uint32_t>(Slots.size()-1));
        };
        std::vector<VisualFeature> Split;Split.reserve(6);
        for(const auto &Batch:Tile.Batches)for(const auto &Feature:Batch->Features){
            if(Stop.stop_requested())return std::unexpected("Canceled");
            if(Slots.size()+32>MaximumSlots||Links+BucketCount>MaximumLinks)if(!Compact())return std::unexpected("PreparationIndexLimit");
            if(Covers(Definitions,Feature.Value)){
                Candidates.clear();if(++Query==0){std::fill(Seen.begin(),Seen.end(),0);Query=1;}
                const auto [Min,Max]=Bins(Feature);
                for(auto Z=Min.z;Z<=Max.z;++Z)for(auto Y=Min.y;Y<=Max.y;++Y)for(auto X=Min.x;X<=Max.x;++X)
                    for(const auto Id:(*Buckets)[Z*Side*Side+Y*Side+X])if(Slots[Id].Alive&&Seen[Id]!=Query){Seen[Id]=Query;if(Overlap(Slots[Id].Feature,Feature))Candidates.push_back(Id);}
                for(const auto Id:Candidates){
                    if(Stop.stop_requested())return std::unexpected("Canceled");
                    auto Prior=Slots[Id].Feature;
                    if(!Cube(Definitions,Prior.Value)&&!Prior.Clipped){Prior.Clipped=true;Prior.GeometryMinimum=Prior.Minimum;Prior.GeometryMaximum=Prior.Maximum;}
                    Slots[Id].Alive=false;--Alive;Split.clear();Subtract(Prior,Feature,Split);
                    for(const auto &P:Split)if(!Add(P))return std::unexpected("PreparationPieceLimit");
                }
            }
            if(Feature.Value.Definition!=Air&&!Add(Feature))return std::unexpected("PreparationPieceLimit");
        }
        std::vector<VisualFeature> Output;Output.reserve(Alive);
        for(const auto &S:Slots)if(S.Alive)Output.push_back(S.Feature);return Output;
    }
}
