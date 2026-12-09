#include "terrain/SourceVisualQuery.hpp"
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>
using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    void Require(bool V,const char*M){if(!V)throw std::runtime_error(M);}
    using Keys=std::set<VisualTileKey>;
    VisualTileKey Make(std::int64_t X,std::int64_t Z,unsigned L,RegionalSelectionIdentity I){
        return {X,std::int64_t(std::floor(I.MinimumY/((std::int64_t(32)<<L)*I.Spacing))),Z,std::uint8_t(L),VisualTileKind::ExteriorHeight};
    }
    void Finish(RegionalVisualSelection&S,const Keys&Values,RegionalSelectionIdentity I,std::size_t Quota){
        std::size_t Turns{};
        while(!S.Current(I)&&S.GetPhase()!=RegionalVisualSelection::Phase::Unsupported){
            Require(S.Advance(Values,I,Quota)<=Quota,"cursor exceeded serviced operation quota");
            Require(++Turns<200000,"finite owned adjacency did not finish");}
    }
    void Compare(const Keys&Values,RegionalSelectionIdentity I,std::size_t Quota){
        auto S=std::make_unique<RegionalVisualSelection>();S->Reset(I);
        Require(!S->Advance(Values,I,0)&&S->Size()==0,"zero quota copied metadata");
        Finish(*S,Values,I,Quota);Require(S->Current(I)&&S->Size()==Values.size(),"valid snapshot rejected");
        auto Reference=std::make_unique<SourceVisualQuery>();auto Imported=std::make_unique<SourceVisualQuery>();
        std::map<VisualTileKey,unsigned>Tiles;for(auto K:Values)Tiles.emplace(K,0);
        // Actual owner also has non-height and retained-only records.
        Tiles.emplace(VisualTileKey{70,0,70,0},0);Tiles.emplace(Make(90,90,0,I),0);
        Reference->Capture(Tiles);Imported->Capture(Tiles);
        Reference->CaptureHeightContacts(Values,[&](auto X,auto Z,auto L){return Make(X,Z,L,I);});
        Require(Reference->HeightContactsMatch(*S,I),"sliced rows differ from original same-Step indexed oracle");
        Require(Imported->CaptureOwnedHeightContacts(*S,I),"actual same-Step query refused owned rows");
        for(auto K:Values){
            std::vector<VisualTileKey>Actual,Expected;
            const auto Complete=Imported->AllHeightNeighbors(K,[&](auto V){Actual.push_back(V);return true;});
            for(auto V:Values)if(K!=V&&SourceVisualHeightTouches(K,V))Expected.push_back(V);
            if(S->GetRow(std::size_t(std::distance(Values.begin(),Values.find(K)))).Complete)
                Require(Complete&&*Complete&&Actual==Expected,"complete row omitted/changed a closed contact or ordering");
            else Require(!Complete,"overflow row became a truncated positive proof");
        }
        const auto Before=Imported->Count;auto Stale=I;++Stale.Membership;
        auto Denied=std::make_unique<SourceVisualQuery>();Denied->Capture(Tiles);
        Require(!Denied->CaptureOwnedHeightContacts(*S,Stale)&&!Denied->HeightContactsCaptured&&Denied->Count==Before,
            "stale membership imported or partially installed adjacency");
    }
    void Lifetime(){
        RegionalSelectionIdentity I{1,1,1,1,-64};Keys Values;
        for(int X=-3;X<4;++X)for(int Z=-3;Z<4;++Z)Values.insert(Make(X,Z,0,I));
        auto S=std::make_unique<RegionalVisualSelection>();
        while(S->GetPhase()==RegionalVisualSelection::Phase::Empty||S->GetPhase()==RegionalVisualSelection::Phase::Acquire)S->Advance(Values,I,1);
        const auto Old=Values;Values.clear(); // no iterator/span remains in S
        Finish(*S,Values,I,3);Require(S->Current(I)&&S->Size()==Old.size(),"owned math borrowed the pruned source map");
        auto New=I;New.Membership+=2;Values=Old; // erase/reinsert ABA, same keys
        Require(!S->Current(New),"same-key ABA kept an old admission identity");
        Require(S->Advance(Values,New,1)==1&&S->Size()==1&&!S->Current(New),"fresh membership did not restart bounded acquisition");
        Finish(*S,Values,New,7);Require(S->Current(New),"fresh owned snapshot did not recover");
    }
    void Bounds(){
        RegionalSelectionIdentity I{1,1,1,1,0};Keys Values;
        for(int X=0;X<64;++X)for(int Z=0;Z<32;++Z)Values.insert(Make(X,Z,0,I));
        auto S=std::make_unique<RegionalVisualSelection>();Finish(*S,Values,I,7);Require(S->Current(I),"exact2048 bound rejected");
        Values.insert(Make(64,0,0,I));++I.Membership;Finish(*S,Values,I,3);
        Require(S->GetPhase()==RegionalVisualSelection::Phase::Unsupported,"oversized snapshot truncated to supported keys");
        Values={VisualTileKey{0,0,0,0}};++I.Membership;Finish(*S,Values,I,7);
        Require(S->GetPhase()==RegionalVisualSelection::Phase::Unsupported,"non-height chart admitted");
        I.Spacing=0;S->Reset(I);Require(S->GetPhase()==RegionalVisualSelection::Phase::Unsupported,"invalid chart admitted");
    }
}
int main()try{
    for(const auto Spacing:{.5,1.,2.})for(const auto Minimum:{-64.,-31.5,0.,64.}){
        RegionalSelectionIdentity I{7,11,19,Spacing,Minimum};Keys Values;
        for(int X=-3;X<=3;++X)for(int Z=-3;Z<=3;++Z)Values.insert(Make(X,Z,0,I));
        Values.insert(Make(-2,-1,1,I));Values.insert(Make(1,0,2,I));Values.insert(Make(-1,-1,3,I));
        for(const auto Quota:{std::size_t(1),std::size_t(3),std::size_t(7),SIZE_MAX})Compare(Values,I,Quota);
    }
    Lifetime();Bounds();
    std::cout<<"[Terrain:RegionalSelection] owned snapshot/prune/ABA/quota1,3,7/original query/contact/order/bounds PASS\n";return 0;
}catch(const std::exception&E){std::cerr<<"[Terrain:RegionalSelection] "<<E.what()<<'\n';return 1;}
