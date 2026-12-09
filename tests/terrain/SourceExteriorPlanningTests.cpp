#include "terrain/SourceExteriorPlanning.hpp"
#include "terrain/SourceHeightLeafLookup.hpp"
#include "terrain/ExteriorVolumePlan.hpp"
#include "terrain/ExteriorHeightRootCover.hpp"
#include "terrain/SourceVisualQuery.hpp"
#include "terrain/SourceVisualFrontier.hpp"
#include "terrain/SourceVisualGenerationFairness.hpp"
#include "terrain/SourceVisualRefinementService.hpp"
#include "terrain/SourceVisualWork.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include <iostream>
#include <map>
#include <stdexcept>
#include <tuple>

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
    void HeightLeafLookup(){
        std::vector<ExteriorHeightLeaf>Leaves;
        for(unsigned L=0;L<=6;++L)for(int X=-8;X<=8;++X)for(int Z=-7;Z<=7;++Z)
            Leaves.push_back({{X,Z,std::uint8_t(L)},(X+Z+int(L))%3==0});
        std::ranges::sort(Leaves,{},&ExteriorHeightLeaf::Key);std::size_t Cases{};
        const auto Check=[&]{const SourceHeightLeafLookup Lookup(Leaves);
            for(unsigned L=0;L<=6;++L)for(int X=-25;X<=25;++X)for(int Z=-23;Z<=23;++Z){
                const ExteriorHeightKey K{X,Z,std::uint8_t(L)};
                const bool Original=std::ranges::any_of(Leaves,[&](const auto&V){return !V.VolumeFallback&&V.Key.Level&&V.Key.Contains(K);});
                Require(Lookup.CoarseContains(K)==Original,"height ancestor lookup changed the complete coarse predicate");++Cases;
            }
            for(const auto K:std::array<ExteriorHeightKey,4>{{{INT64_MAX,0,0},{0,INT64_MIN,0},{0,0,7},{4194303,-4194304,0}}})
                Require(Lookup.CoarseContains(K)==std::ranges::any_of(Leaves,[&](const auto&V){return !V.VolumeFallback&&V.Key.Level&&V.Key.Contains(K);}),"height lookup lost invalid/domain fallback");
        };
        Check();std::ranges::reverse(Leaves);Check();
        std::ranges::sort(Leaves,{},&ExteriorHeightLeaf::Key);Leaves.insert(Leaves.begin(),Leaves.front());Check();
        Leaves.push_back({{INT64_MAX,0,0},false});Check();Leaves.clear();Check();
        std::cout<<"[Terrain:HeightLeafLookup] Full-scan parity cases="<<Cases<<" signed/coarse/fallback/empty controls PASS\n";
    }
    void FootprintParity(){
        std::vector<VisualTileKey>Keys;
        for(unsigned L=0;L<=6;++L)for(int X=-4;X<=4;++X)for(int Z=-3;Z<=3;++Z)for(const auto Y:{-8,0,9})
            for(const auto Kind:{VisualTileKind::Volume,VisualTileKind::ExteriorHeight})Keys.push_back({X,Y,Z,std::uint8_t(L),Kind});
        std::ranges::sort(Keys);SourceVisualFootprintIndex Index(Keys);std::size_t Cases{};
        const auto Check=[&](const auto&Values,const auto&Lookup){
            for(unsigned L=0;L<=6;++L)for(int X=-7;X<=7;++X)for(int Z=-5;Z<=5;++Z){
                const VisualTileKey K{X,-1,Z,std::uint8_t(L)};std::vector<std::size_t>Actual,Expected;
                const auto Touch=[&](auto O){const auto A=K.Span(),B=O.Span();
                    return K.X*A<=(O.X+1)*B&&O.X*B<=(K.X+1)*A&&K.Z*A<=(O.Z+1)*B&&O.Z*B<=(K.Z+1)*A;};
                Lookup.VisitCandidates(K,[&](auto N){if(Touch(Values[N]))Actual.push_back(N);});
                for(std::size_t N=0;N<Values.size();++N)if(Touch(Values[N]))Expected.push_back(N);
                std::ranges::sort(Actual);Require(Actual==Expected,"per-level footprint index omitted/duplicated an exact XZ/Y-independent contact");
                std::vector<VisualTileKey>Ordered;
                Require(Lookup.VisitOrdered(K,Actual,Touch,[&](auto O){Ordered.push_back(O);return true;}),"ordered footprint enumeration refused");
                std::vector<VisualTileKey>Original;for(auto N:Expected)Original.push_back(Values[N]);
                Require(Ordered==Original,"footprint lookup changed original first-action order");++Cases;
            }
        };
        Check(Keys,Index);std::ranges::reverse(Keys);SourceVisualFootprintIndex Unordered(Keys);Check(Keys,Unordered);
        // A fresh index must see replacement membership and absent entries.
        Keys.clear();Keys.push_back({4194303,-9,-4194304,0});SourceVisualFootprintIndex Changed(Keys);std::size_t Hits{};
        Changed.VisitCandidates(Keys.front(),[&](auto N){Hits+=N==0;});Require(Hits==1,"global-bound footprint lost its changed membership");
        std::cout<<"[Terrain:SourceExteriorPlanning] Exact footprint/order cases="<<Cases<<'\n';
    }
    void TopBandHints(){
        std::set<ExteriorHeightKey>Islands;
        ExteriorHeightPlan Height;
        for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z){const ExteriorHeightKey K{X,Z,0};Islands.insert(K);Height.Roots.push_back(K);Height.Leaves.push_back({K,true});}
        const auto Hints=BuildSourceExteriorTopBandHints(Islands,GridSpec{},1,48,3072);
        Require(Hints&&Hints->size()==16,"top-band hint did not retain both canonical surface slabs at the eight boundary columns");
        Require(std::ranges::none_of(*Hints,[](auto K){return K.X==0&&K.Z==0;})&&
            std::ranges::all_of(*Hints,[](auto K){return !K.Level&&(K.Y==0||K.Y==1);}),"hint refined a nonboundary column or invented other Y demand");
        Require(BuildSourceExteriorTopBandHints(Islands,GridSpec{},-65,-1,3072)->size()==24&&
            BuildSourceExteriorTopBandHints(Islands,GridSpec{-1},.5,24,3072)==Hints,"hint lost signed-floor or half-spacing semantics");
        Require(!BuildSourceExteriorTopBandHints(Islands,GridSpec{},1,48,15)&&
            !BuildSourceExteriorTopBandHints(Islands,GridSpec{},-1024,1056,16)&&
            !BuildSourceExteriorTopBandHints(Islands,GridSpec{},1,std::numeric_limits<double>::infinity(),3072),"hint silently truncated, exceeded bounds or accepted unknown extent");
        const std::vector<VisualTileKey>Original{{0,-8,0,0}};auto Required=Original;Required.insert(Required.end(),Hints->begin(),Hints->end());
        const auto Before=BuildExteriorVolumePlan(Height,{}, {1,2,1},512,Original,{},2048,3072,GetExteriorVolumePlanWorkBytes(2048,3072));
        const auto After=BuildExteriorVolumePlan(Height,{}, {1,2,1},512,Required,{},2048,3072,GetExteriorVolumePlanWorkBytes(2048,3072));
        Require(Before&&After&&After->RequiredComplete&&IsExteriorVolumePartition(*Before)&&IsExteriorVolumePartition(*After)&&
            Before->Roots==After->Roots&&std::ranges::equal(Before->Domains,After->Domains,[](const auto&A,const auto&B){return A.Min==B.Min&&A.MaxExclusive==B.MaxExclusive;}),
            "top demand lost complete original all-Y volumetric domains");
        for(const auto K:Required)Require(std::ranges::find(After->Leaves,K)!=After->Leaves.end(),"top demand lost an original or additional canonical leaf");
        Require(std::ranges::any_of(After->Leaves,[](auto K){return K.Level&&K.Y<0;}),"top demand unnecessarily refined all deep Y support");
        std::cout<<"[Terrain:TopBandHints] original all-Y partition/roots and required leaves preserved; bounded surface-only refinement hints PASS\n";
    }
    void PreparationProfiles(){
        constexpr std::size_t MiB=1024u*1024u;
        Require(GetSourceVisualPlanAdmissionLimit("4")==4&&GetSourceVisualPlanAdmissionLimit("8")==8&&
            GetSourceVisualPlanAdmissionLimit({})==16&&GetSourceVisualPlanAdmissionLimit("0")==16&&
            GetSourceVisualPlanAdmissionLimit("-1")==16&&GetSourceVisualPlanAdmissionLimit("8192")==16,
            "Plan admission profile weakened the bounded default or accepted an arbitrary limit");
        Require(GetSourceVisualCollectionLimit("4")==4&&GetSourceVisualCollectionLimit("8")==8&&
            GetSourceVisualCollectionLimit({})==16&&GetSourceVisualCollectionLimit("0")==16&&
            GetSourceVisualCollectionLimit("-1")==16&&GetSourceVisualCollectionLimit("9999999999")==16,
            "collection profile changed the original bound or accepted an unbounded limit");
        Require(GetSourceVisualPlanProbeLimit("4")==4&&GetSourceVisualPlanProbeLimit("8")==8&&
            GetSourceVisualPlanProbeLimit({})==128&&GetSourceVisualPlanProbeLimit("0")==128&&
            GetSourceVisualPlanProbeLimit("-1")==128&&GetSourceVisualPlanProbeLimit("9999999999")==128,
            "Plan probe profile weakened the original default or admitted an unbounded quota");
        const std::array<std::pair<std::size_t,std::size_t>,9>Cases{{{0,0},{3*MiB,0},{4*MiB,4*MiB},{7*MiB,4*MiB},
            {8*MiB,8*MiB},{32*MiB,8*MiB},{64*MiB,8*MiB},{128*MiB,16*MiB},{256*MiB,16*MiB}}};
        for(const auto&[Prepared,Expected]:Cases)Require(GetSourceVisualWorkBudget(Prepared)==Expected,
            "selected preparation profile changed low allowances or failed bounded high coexistence");
        Require(GetSourceVisualWorkBudget(SIZE_MAX)==16*MiB&&GetSourceVisualPayloadBudget(SIZE_MAX,SIZE_MAX)==1024*MiB&&
            GetSourceVisualPayloadBudget(16*MiB,4*MiB)==64*MiB&&GetSourceVisualPayloadBudget(80*MiB,16*MiB)==96*MiB&&
            GetSourceVisualPayloadBudget(256*MiB,128*MiB)==384*MiB&&GetSourceVisualPayloadBudget(384*MiB-1,128*MiB)==512*MiB-1&&
            GetSourceVisualPayloadBudget(16*MiB,SIZE_MAX)==512*MiB&&GetSourceVisualPayloadBudget(384*MiB,128*MiB)==1024*MiB&&
            GetSourceVisualPayloadBudget(512*MiB,128*MiB)==1024*MiB,
            "CPU source envelope overflowed or changed lower selected profiles");
        constexpr std::size_t Actual86MaximumPackCoexistence=8'623'129;
        Require(!FitsSourceVisualPayload(0,Actual86MaximumPackCoexistence,GetSourceVisualWorkBudget(32*MiB))&&
            FitsSourceVisualPayload(0,Actual86MaximumPackCoexistence,GetSourceVisualWorkBudget(128*MiB)),
            "recorded exact pack coexistence denial remains below calibrated High allowance");
        const auto High=GetSourceVisualWorkBudget(128*MiB),Payload=GetSourceVisualPayloadBudget(256*MiB,128*MiB);
        Require(FitsSourceVisualPayload(Payload-High,High,Payload)&&!FitsSourceVisualPayload(Payload-High+1,High,Payload)&&
            !FitsSourceVisualPayload(SIZE_MAX,High,Payload)&&!FitsSourceVisualPayload(1,SIZE_MAX,Payload),
            "larger CPU envelope weakened exact reservation/overflow denial");
        const auto Exterior=GetSourceVisualPayloadBudget(384*MiB,128*MiB);
        constexpr std::size_t ObservedRetained=520140182,ObservedWork=16777216;
        Require(!FitsSourceVisualPayload(ObservedRetained,ObservedWork,512*MiB)&&FitsSourceVisualPayload(ObservedRetained,ObservedWork,Exterior)&&
            FitsSourceVisualPayload(Exterior-ObservedWork,ObservedWork,Exterior)&&!FitsSourceVisualPayload(Exterior-ObservedWork+1,ObservedWork,Exterior),
            "selected exterior CPU tier lost recorded coexistence or exact maximum/+1 denial");
        std::cout<<"[Terrain:PreparationProfiles] legacy4/8 High16/max16 CPUlegacy64..512 exterior1024 exact recorded-byte/overflow controls PASS\n";
        WorldVisualPolicy Profile;Profile.ResidentGeometryBudget=704*MiB;Profile.TerrainResidentGeometryBudget=640*MiB;
        Profile.PreparedGeometryBudget=136*MiB;Profile.TerrainPreparedGeometryBudget=128*MiB;
        Require(Profile.IsValid()&&Profile.GetBlockGridResidentGeometryBudget()==64*MiB&&Profile.GetBlockGridPreparedGeometryBudget()==8*MiB&&
            FitsSourceVisualPayload(346826428,256*MiB,Profile.GetTerrainResidentGeometryBudget())&&
            !FitsSourceVisualPayload(346826428,256*MiB,448*MiB),"recorded source/converted coexistence or protected scenery profile changed");
        auto Maximum=Profile;Maximum.ResidentGeometryBudget=WorldVisualPolicy::MaximumResidentGeometryBudget;
        Require(Maximum.IsValid(),"maximum bounded world resident allowance rejected");
        ++Maximum.ResidentGeometryBudget;Require(!Maximum.IsValid(),"world maximum plus one escaped validation");
        Maximum.ResidentGeometryBudget=SIZE_MAX;Require(!Maximum.IsValid(),"oversized world allowance overflowed validation");
    }
    void RefinementSiblingService(){
        struct Tile{bool RefinementService{};std::uint64_t Generation{};bool operator==(const Tile&)const=default;};
        using Tiles=std::map<VisualTileKey,Tile>;
        const VisualTileKey Parent{1,0,-19,2},First{2,0,-38,1},Sibling{3,0,-38,1},Unrelated{8,0,-80,0};
        Tiles Current{{Parent,{true,5962}}},Added;std::set<VisualTileKey>Forced{Parent},Needed;
        for(const auto K:Parent.Children()){Needed.insert(K);Added.emplace(K,Tile{});}
        const auto Geometry=Needed;const auto BeforeParent=Current;
        // Failed structural admission must not run the commit-only inheritance.
        const auto Denied=GetSourceExteriorTileKeys(Current,Needed,std::set<VisualTileKey>{},VisualTileKind::Volume,1);
        Require(!Denied&&Current==BeforeParent&&std::ranges::none_of(Added,[](const auto&V){return V.second.RefinementService;}),
            "denied candidate installed scheduling provenance before admission");
        Require(InheritSourceVisualRefinementService(Needed,Current,Added,Forced)==8&&Needed==Geometry&&Current.size()==1&&Added.size()==8,
            "inheritance changed geometry/record demand or lost a negative-coordinate sibling");
        std::erase_if(Current,[&](const auto&V){return !Needed.contains(V.first);});Current.merge(Added);
        Require(!Current.contains(Parent)&&Current.at(Sibling).RefinementService,"pruned parent lost desired sibling service role");
        // First child's refinement narrows the geometric antichain, exactly the
        // observed Actual82 transition. The untouched sibling stays desired.
        Forced.erase(Parent);Forced.insert(First);Needed.erase(First);
        for(const auto K:First.Children()){Needed.insert(K);Added.emplace(K,Tile{});}
        const auto Narrowed=Forced;const auto NextGeometry=Needed;
        InheritSourceVisualRefinementService(Needed,Current,Added,Forced);
        std::erase_if(Current,[&](const auto&V){return !Needed.contains(V.first);});Current.merge(Added);
        Require(Forced==Narrowed&&Needed==NextGeometry&&Current.at(Sibling).RefinementService,
            "child narrowing expanded geometric demand or demoted its outstanding sibling");
        SourceVisualGenerationSelection Original,Corrected;
        Original.Consider(Sibling,4,100);Original.Consider(Unrelated,2,1);
        Corrected.Consider(Sibling,Current.at(Sibling).RefinementService?2:4,100);Corrected.Consider(Unrelated,2,1);
        Require(Original.Choose(0,true)->Key==Unrelated&&Corrected.Choose(0,true)->Key==Sibling,
            "current necessary sibling did not recover its original refinement service tier");
        const VisualTileKey Critical{9,0,-80,0};Corrected.Consider(Critical,0,1000);
        Require(Corrected.Choose(3,true)->Key==Critical,"service role overrode protected canonical precedence");
        // Departed published rows can remain allocated but cannot carry history
        // into a new demand; source reset likewise clears all current flags.
        const auto Departed=Sibling;Needed.erase(Departed);InheritSourceVisualRefinementService(Needed,Current,Added,Forced);
        Require(!Current.at(Departed).RefinementService,"obsolete retained row preserved historical priority");
        for(auto&[K,T]:Current)T.RefinementService=false;Forced.clear();
        Require(!HasSourceVisualRefinementService(Sibling,Current,Forced),"source revision retained stale service ancestry");
        // Refine can target an absent parent: current forced ancestry must seed
        // its first admitted children without a historical parent cache.
        Current.clear();Added.emplace(Sibling,Tile{});Forced.insert(Parent);Needed={Sibling};
        Require(InheritSourceVisualRefinementService(Needed,Current,Added,Forced)==1&&Added.at(Sibling).RefinementService,
            "absent accepted parent lost first-install service provenance");
        // Full live-record ceiling: provenance uses existing charged rows only,
        // with no new cache or per-cohort allocation when metadata is full.
        Current.clear();Added.clear();Needed.clear();Forced.clear();
        for(std::int64_t X=0;X<2304;++X){const VisualTileKey K{X,0,0,0};Current.emplace(K,Tile{true});Needed.insert(K);}
        InheritSourceVisualRefinementService(Needed,Current,Added,Forced);
        Require(Current.size()==2304&&Added.empty()&&Needed.size()==2304,"service inheritance escaped existing live-row bound");
        const auto Full=Current;auto TooMany=Needed;TooMany.insert({-1,0,0,0});
        Require(!GetSourceExteriorTileKeys(Current,TooMany,Needed,VisualTileKind::Volume,2304)&&Current==Full,
            "service metadata bypassed full live-record admission");
        Require(GetSourceExteriorTileWorkBytes(2304,1024,sizeof(Tile),2048)>
            GetSourceExteriorTileWorkBytes(2304,1024,sizeof(std::uint64_t),2048),"Tile-local staging failed to charge service-bearing row size");
    }
    void GenerationFairness(){
        using Selection=SourceVisualGenerationSelection;
        {
            const VisualTileKey CoarseHeight{2,0,-18,2,VisualTileKind::ExteriorHeight},RequiredVolume{1,0,-18,0},Canonical{2,0,-18,0};
            Selection Legacy,Protected;Protected.RequiredVolumeFirst=true;
            for(auto*S:{&Legacy,&Protected}){S->Consider(CoarseHeight,1,0,true);S->Consider(RequiredVolume,1,10000);}
            Require(Legacy.Choose(3,true,true)->Key==CoarseHeight,"original unequal-level protected-role regression no longer reproduces");
            Require(Protected.Choose(3,true,true)->Key==RequiredVolume,"required volume lost precedence to coarse height or root urgency");
            Protected.Consider(Canonical,0,20000);
            Require(Protected.Choose(3,true,true)->Key==Canonical,"required-volume policy bypassed canonical tier0");
            const SourceVisualGenerationCandidate H{CoarseHeight,1,0},V{RequiredVolume,1,10000};
            Require(BeforeSourceVisualGeneration(V,H,true)&&!BeforeSourceVisualGeneration(H,V,true),"protected comparator is not asymmetric");
            for(unsigned L=0;L<=6;++L){auto A=CoarseHeight,B=CoarseHeight;A.Level=std::uint8_t(L);B.Level=std::uint8_t(6-L);
                const SourceVisualGenerationCandidate X{A,1,17},Y{B,1,23};
                Require(BeforeSourceVisualGeneration(X,Y,true)==BeforeSourceVisualGeneration(X,Y,false),"protected policy changed ordering within height role");
            }
            Require(AdvanceSourceVisualGenerationDebt(3,V,Selection::RequiredVolume|Selection::Height|Selection::NoncriticalVolume,true)==3,
                "required-volume service erased owed optional volume debt");
            std::cout<<"[Terrain:RequiredVolume] original coarse-height preemption/opt-in precedence/canonical/within-role/debt PASS\n";
        }
        const VisualTileKey Height{0,0,0,0,VisualTileKind::ExteriorHeight},Volume{1,0,0,2},Other{2,0,0,2};
        Selection Waiting;Waiting.Consider(Height,1,100);Waiting.Consider(Volume,2,1);Waiting.Consider(Other,2,0);
        const VisualTileKey Blocker{-16,0,-96,0,VisualTileKind::ExteriorHeight};
        Selection RootWaiting;RootWaiting.Consider(Height,1,0);RootWaiting.Consider(Blocker,1,1000,true);
        RootWaiting.Consider(Volume,2,0);
        Require(RootWaiting.Choose(0,true,true)->Key==Blocker&&RootWaiting.Choose(0,true,false)->Key==Height&&
            RootWaiting.Choose(0,false,true)->Key==Height,"root request ordering lost bounded ordinary/disabled selection");
        Require(RootWaiting.Choose(3,true,true)->Key==Volume,"root urgency bypassed owed volume service");
        Selection RootProtected=RootWaiting;const VisualTileKey ProtectedFine{7,0,0,0};RootProtected.Consider(ProtectedFine,0,1);
        Require(RootProtected.Choose(0,true,true)->Key==ProtectedFine,"root urgency bypassed canonical input");
        Selection RootRequired=RootWaiting;RootRequired.Consider(ProtectedFine,1,10000);
        Require(RootRequired.Choose(0,true,true)->Key==Height,"root urgency changed required-volume coexistence ordering");
        Selection NotHeight;NotHeight.Consider(Volume,2,0,true);
        Require(!NotHeight.Root&&NotHeight.Choose(0,true,true)->Key==Volume,"non-height acquired pure-root urgency");
        Require(Waiting.Choose(0,true)->Key==Height&&Waiting.Choose(3,false)->Key==Height&&
            Waiting.Choose(3,true)->Key==Other,"fairness changed original priority or same-role distance ordering");
        auto Debt=std::uint8_t{};
        const auto Issue=[&](const Selection&S){const auto Chosen=S.Choose(Debt,true);Require(bool(Chosen),"missing selected claim");
            Debt=AdvanceSourceVisualGenerationDebt(Debt,*Chosen,S.Roles,true);return Chosen->Key;};
        Require(Issue(Waiting)==Height&&Issue(Waiting)==Height&&Debt==2,"successful height claims did not accrue bounded debt");
        Selection Protected;const VisualTileKey Canonical{3,0,0,0};Protected.Consider(Canonical,0,0);Protected.Consider(Height,1,0);Protected.Consider(Volume,2,0);
        Require(Issue(Protected)==Canonical&&Debt==2,"protected canonical service erased debt");
        Require(Issue(Waiting)==Height&&Debt==3&&Issue(Waiting)==Other&&Debt==0,"waiting volume was not serviced after three actual height issues");
        // A protected coarse override must remain the original drain barrier
        // while existing computation prevents canonical refinement.
        Selection Drain;Require(KeepSourceVisualGenerationCandidate(1,false,true,true),"protected override was filtered");
        Drain.Consider(Volume,1,100);Drain.Consider(Height,1,0);Drain.Consider(Other,2,0);Debt=3;
        Require(Drain.Choose(Debt,true)->Key==Volume&&Issue(Drain)==Volume&&Debt==3,
            "protected coarse volume lost original LOD precedence or erased accumulated debt");
        Require(!KeepSourceVisualGenerationCandidate(2,false,true,true)&&KeepSourceVisualGenerationCandidate(2,true,true,true)&&
            KeepSourceVisualGenerationCandidate(2,false,false,true)&&KeepSourceVisualGenerationCandidate(2,false,true,false),
            "noncritical override filter changed actionable/canonical eligibility");
        Selection Actionable;Actionable.Consider(Height,1,0);
        if(KeepSourceVisualGenerationCandidate(2,false,true,true))Actionable.Consider(Volume,2,0);
        Actionable.Consider(Other,4,20);
        Require(Actionable.Choose(Debt,true)->Key==Other,"blocked noncritical override became a fairness head-of-line");
        // Lookup, failed capture/budget/refinement and absent work issue nothing.
        // The transition is called only after the owner constructs a claim.
        for(unsigned N=0;N<100;++N){(void)Waiting.Choose(Debt,true);(void)Selection{}.Choose(Debt,true);}
        Require(Debt==3,"pure/failed lookups changed debt");
        Selection HeightOnly;HeightOnly.Consider(Height,1,0);Require(Issue(HeightOnly)==Height&&Debt==3,
            "height without an eligible waiting volume changed debt");
        Require(AdvanceSourceVisualGenerationDebt(Debt,{Volume,2,0},Waiting.Roles,false)==3,
            "disabled/native selection reset procedural debt");
        Selection ProtectedHeight;const VisualTileKey FineRequired{4,0,0,0};
        ProtectedHeight.Consider(Height,1,0);ProtectedHeight.Consider(FineRequired,1,20);ProtectedHeight.Consider(Volume,2,0);
        for(unsigned N=0;N<100;++N)Require(Issue(ProtectedHeight)==Height&&Debt==3,"protected service failed debt saturation");
        // Independent tuple oracle checks legacy ordering with fairness disabled,
        // including equal-score key ties and larger LOD before distance.
        std::vector<SourceVisualGenerationCandidate>Candidates{{Other,4,0},{Height,1,100},{Volume,2,1},{Canonical,0,20},
            {{-1,0,0,2},2,1},{{0,0,0,3},2,100}};
        for(std::size_t Begin=0;Begin<Candidates.size();++Begin){Selection S;
            auto Best=Candidates[Begin];
            for(std::size_t N=Begin;N<Candidates.size();++N){const auto&C=Candidates[N];S.Consider(C.Key,C.Tier,C.Score);
                const auto Rank=[](const auto&V){return std::tuple{V.Tier,-int(V.Key.Level),V.Score,V.Key};};if(Rank(C)<Rank(Best))Best=C;}
            Require(S.Choose(3,false)->Key==Best.Key,"legacy selector diverged from independent ordering oracle");}
    }
    ExteriorHeightPlan HeightNodeUnits(){
        const ExteriorHeightDefinition Definition{ExteriorHeightProvider::Procedural,"planning-units",-8192,-8192,8192,8192,0,48,44,1.04,0,1,{}};
        std::vector<ExteriorHeightKey>Required;
        for(std::int64_t X=0;X<32;++X)for(std::int64_t Z=0;Z<32;++Z)
            if(X<16||Z<16)Required.push_back({X,Z,0});
        Require(Required.size()==768,"pure fixture lost its three required quadrants");
        constexpr std::size_t Leaves=1008,ReducedRecords=1021;
        const auto Planning=GetSourceExteriorPlanningCapacity(160u*1024u*1024u);
        const auto Shared=GetSourceExteriorCapacity(160u*1024u*1024u);
        Require(Planning.Records==1536&&Planning.Leaves==1024&&Shared.Records==2304&&Shared.Leaves==1536,
            "planning units correction raised the existing numeric ceilings");
        const auto Reduced=BuildExteriorHeightPlan(Definition,{}, {512,0,512},512,Required,Leaves,ReducedRecords,
            GetExteriorHeightPlanWorkBytes(Leaves,ReducedRecords));
        Require(Reduced&&!Reduced->RequiredComplete&&Reduced->CapacityLimited,
            "cumulative1021-node allowance did not reproduce the incomplete candidate");
        auto Complete=BuildExteriorHeightPlan(Definition,{}, {512,0,512},512,Required,Leaves,Planning.Records,
            GetExteriorHeightPlanWorkBytes(Leaves,Planning.Records));
        Require(Complete&&Complete->RequiredComplete&&!Complete->CapacityLimited&&Complete->Roots.size()==4&&
            Complete->Leaves.size()<=832&&Complete->Records<=1108&&Complete->Records>ReducedRecords,
            "own bounded pure-tree allowance failed the unchanged leaf demand");
        Require(Complete->Records==Complete->Roots.size()+4*((Complete->Leaves.size()-Complete->Roots.size())/3),
            "pure tree records were confused with actual output leaf count");
        for(const auto&K:Required)Require(std::ranges::any_of(Complete->Leaves,[&](const auto&L){return L.Key==K&&L.VolumeFallback;}),
            "complete tree omitted an exact required fallback column");
        for(const auto&A:Complete->Leaves)for(const auto&B:Complete->Leaves){
            const auto S=A.Key.Span(),T=B.Key.Span();
            const bool Contact=A.Key.X*S<=(B.Key.X+1)*T&&B.Key.X*T<=(A.Key.X+1)*S&&
                A.Key.Z*S<=(B.Key.Z+1)*T&&B.Key.Z*T<=(A.Key.Z+1)*S;
            if(Contact)Require(std::abs(int(A.Key.Level)-int(B.Key.Level))<=1,"pure correction lost closed-contact2:1 balance");
        }
        // Symmetric pure volume builder keeps its own existing node bound;
        // height tree node count is neither a volume scratch share nor air.
        const auto Volume=BuildExteriorVolumePlan(*Complete,{}, {512,0,512},512,{}, {},Planning.Leaves,Planning.Records,
            GetExteriorVolumePlanWorkBytes(Planning.Leaves,Planning.Records));
        Require(Volume&&Volume->RequiredComplete&&IsExteriorVolumePartition(*Volume)&&
            Volume->Records<=Planning.Records&&Volume->Leaves.size()<=Planning.Leaves,
            "independent bounded volume tree lost complete source domains");
        Require(Volume->Domains.size()==Required.size(),"volume planner discarded required columns as absent space");
        std::cout<<"[Terrain:ExteriorPlanning] HeightLeaves="<<Complete->Leaves.size()<<" HeightTree="<<Complete->Records
            <<" ReducedLeaves="<<Reduced->Leaves.size()<<" VolumeLeaves="<<Volume->Leaves.size()<<" VolumeTree="<<Volume->Records<<'\n';
        return std::move(*Complete);
    }
    void TileUnion(const ExteriorHeightPlan&Plan){
        std::map<VisualTileKey,unsigned>Current;
        for(std::int64_t X=0;X<1283;++X)Current.emplace(VisualTileKey{X,0,-8,0},unsigned(X));
        std::set<VisualTileKey>Desired;
        // Use every pure output footprint to make the union test conservative;
        // the real owner creates height Tiles only for non-fallback leaves.
        for(const auto&L:Plan.Leaves)Desired.insert({L.Key.X,0,L.Key.Z,L.Key.Level,VisualTileKind::ExteriorHeight});
        std::set<VisualTileKey>Published;
        unsigned Seen{};for(const auto&K:Desired){if(++Seen>620)break;Current.emplace(K,Seen);Published.insert(K);}
        const auto Before=Current;
        const auto Union=GetSourceExteriorTileKeys(Current,Desired,Published,VisualTileKind::ExteriorHeight,2304);
        Require(Union&&Union->size()==1283+Desired.size()&&Union->size()<=2115&&Current==Before,
            "exact live union retained cumulative tree nodes or mutated ownership during preflight");
        for(const auto&K:Published)Require(Union->contains(K),"old published height disappeared from admitted union");
        auto Extra=Current;auto MorePublished=Published;
        for(std::int64_t X=0;X<401;++X){const VisualTileKey K{X,0,-16,0,VisualTileKind::ExteriorHeight};Extra.emplace(K,0);MorePublished.insert(K);}
        Require(Extra.size()==2304,"denial fixture began beyond the existing live record limit");
        const auto Denied=GetSourceExteriorTileKeys(Extra,Desired,MorePublished,VisualTileKind::ExteriorHeight,2304);
        Require(!Denied&&MorePublished.size()>Published.size()&&Current==Before,"overfull old-published union was credited as free capacity");
        auto Obsolete=Current;
        const VisualTileKey DeadHeight{-5,0,-5,0,VisualTileKind::ExteriorHeight};Obsolete.emplace(DeadHeight,7);
        const auto Pruned=GetSourceExteriorTileKeys(Obsolete,Desired,Published,VisualTileKind::ExteriorHeight,2304);
        Require(Pruned&&!Pruned->contains(DeadHeight)&&Obsolete.contains(DeadHeight),"preflight destroyed an obsolete row instead of describing later safe pruning");
        auto MissingCertificate=Published;MissingCertificate.insert({-7,0,-7,0});
        const auto Certificate=GetSourceExteriorTileKeys(Current,Desired,MissingCertificate,VisualTileKind::ExteriorHeight,2304);
        Require(Certificate&&*Certificate==*Union,"empty published certificate invented a Tile row");
        const std::set<VisualTileKey>NextVolumes{{-3,-1,-3,0},{-3,0,-3,0}};
        auto VolumeVisible=Published;const auto OldVolume=Current.begin()->first;VolumeVisible.insert(OldVolume);
        const auto VolumeUnion=GetSourceExteriorTileKeys(Current,NextVolumes,VolumeVisible,VisualTileKind::Volume,2304);
        Require(VolumeUnion&&VolumeUnion->contains(OldVolume)&&VolumeUnion->size()==Published.size()+3,
            "symmetric volume union lost actual retained height or volume rows");
        for(const auto&K:Published)Require(VolumeUnion->contains(K),"volume replacement pruned another representation");
        const std::set<VisualTileKey>WrongKind{{0,0,0,0}};
        Require(!GetSourceExteriorTileKeys(Current,WrongKind,Published,VisualTileKind::ExteriorHeight,2304),"wrong-kind candidate entered a height transaction");
    }
    void Shared256Profile(){
        constexpr std::size_t MiB=1024u*1024u;
        const auto Old=GetSourceExteriorCapacity(256*MiB-1),High=GetSourceExteriorCapacity(256*MiB),Pure=GetSourceExteriorPlanningCapacity(256*MiB);
        Require(Old==SourceVisualCapacity{1536,2304,2048}&&High==SourceVisualCapacity{2048,2304,2048}&&
            GetSourceExteriorCapacity(384*MiB-1)==High&&Pure==SourceVisualCapacity{1024,1536,2048}&&
            High.Records<SourceVisualQuery::MaximumRecords,"256MiB profile changed pure/live/certificate limits or exceeded the absolute query bound");
        // Valid nine-root height geometry: uniform level1 leaves, then75 whole
        // four-child replacements. No arbitrary padding or incomplete cover.
        ExteriorHeightPlan Height;std::set<ExteriorHeightKey>Leaves;
        for(std::int64_t X=-1;X<=1;++X)for(std::int64_t Z=-1;Z<=1;++Z){const ExteriorHeightKey K{X,Z,4};Height.Roots.push_back(K);Leaves.insert(K);}
        Height.Records=Leaves.size();
        for(unsigned Level=4;Level>1;--Level){const auto Parents=Leaves;Leaves.clear();
            for(const auto K:Parents){for(const auto C:K.Children())Leaves.insert(C);Height.Records+=4;}}
        const auto Split=[&](ExteriorHeightKey K){Require(Leaves.erase(K)==1,"synthetic height split lost its original parent");
            for(const auto C:K.Children())Leaves.insert(C);Height.Records+=4;};
        for(std::int64_t X=0;X<8;++X)for(std::int64_t Z=0;Z<8;++Z)Split({X,Z,1});
        for(std::int64_t Z=0;Z<11;++Z)Split({8,Z,1});
        std::size_t Fallback{};
        for(const auto K:Leaves){const bool Volume=!K.Level&&K.X>=0&&K.X<13&&K.Z>=0&&K.Z<14&&(K.X!=12||K.Z!=13);
            Height.Leaves.push_back({K,Volume});Fallback+=Volume;}
        Require(Height.Leaves.size()==801&&Fallback==181&&Height.Leaves.size()-Fallback==620&&Height.Records==1065,
            "shared profile fixture lost801/181/620 height partition units");
        auto Geometry=Height.Leaves;for(auto&L:Geometry)L.VolumeFallback=false;
        for(const auto R:Height.Roots)Require(HasExteriorHeightRootCover(R,Geometry),"synthetic height geometry has a hole/overlap");
        for(const auto&A:Height.Leaves)for(const auto&B:Height.Leaves)Require(std::abs(int(A.Key.Level)-int(B.Key.Level))<=1,
            "synthetic height fixture escaped uniform closed-contact2:1 bounds");
        std::vector<VisualTileKey>Required,Earlier;
        for(std::int64_t X=0;X<8;++X)for(std::int64_t Y=0;Y<8;++Y)for(std::int64_t Z=0;Z<8;++Z){const VisualTileKey K{X,Y,Z,0};Required.push_back(K);if(Y<6)Earlier.push_back(K);}
        const auto OldLeaves=std::min(Pure.Leaves,Old.Leaves-Height.Leaves.size()),NewLeaves=std::min(Pure.Leaves,High.Leaves-Height.Leaves.size());
        Require(OldLeaves==735&&NewLeaves==1024,"owner shared-leaf partition lost the observed allowance");
        const auto Build=[&](std::span<const VisualTileKey>Demand,std::size_t Limit){return BuildExteriorVolumePlan(Height,{}, {1,80,1},512,Demand,{},Limit,Pure.Records,GetExteriorVolumePlanWorkBytes(Limit,Pure.Records));};
        const auto Denied=Build(Required,OldLeaves),Complete=Build(Required,NewLeaves),Previous=Build(Earlier,OldLeaves);
        Require(Denied&&!Denied->RequiredComplete&&Denied->CapacityLimited&&Denied->Records<Pure.Records&&IsExteriorVolumePartition(*Denied),
            "unchanged demand did not reproduce leaf-limited incomplete volume geometry");
        Require(Complete&&Complete->RequiredComplete&&!Complete->CapacityLimited&&IsExteriorVolumePartition(*Complete)&&
            Complete->Leaves.size()>OldLeaves&&Complete->Leaves.size()<=Pure.Leaves&&Complete->Records<=Pure.Records&&
            std::ranges::equal(Complete->Domains,Denied->Domains,[](const auto&A,const auto&B){return A.Min==B.Min&&A.MaxExclusive==B.MaxExclusive;})&&
            Complete->Roots==Denied->Roots,
            "new shared profile changed geometry or failed the same pure-node-bounded demand");
        for(const auto K:Required)Require(std::ranges::find(Complete->Leaves,K)!=Complete->Leaves.end(),"complete candidate omitted required canonical detail");
        Require(Previous&&Previous->RequiredComplete&&IsExteriorVolumePartition(*Previous),"prior published volume fixture is not complete");
        std::map<VisualTileKey,unsigned>Current;std::set<VisualTileKey>Published;
        for(const auto&L:Height.Leaves)if(!L.VolumeFallback){const VisualTileKey K{L.Key.X,0,L.Key.Z,L.Key.Level,VisualTileKind::ExteriorHeight};Current.emplace(K,0);Published.insert(K);}
        for(const auto K:Previous->Leaves){Current.emplace(K,0);Published.insert(K);}
        const std::set<VisualTileKey>Needed(Complete->Leaves.begin(),Complete->Leaves.end());
        const auto Union=GetSourceExteriorTileKeys(Current,Needed,Published,VisualTileKind::Volume,High.Records);
        Require(Union&&Union->size()<=2304&&Height.Leaves.size()+Complete->Leaves.size()>Old.Leaves&&
            Height.Leaves.size()+Complete->Leaves.size()<=High.Leaves,"new complete plan escaped actual retained/live or shared leaf admission");
        for(const auto K:Published)Require(Union->contains(K),"new profile pruned a previously complete published cohort");
        Require(GetSourceExteriorTileWorkBytes(High.Records,NewLeaves,1024,High.Leaves)>
            GetSourceExteriorTileWorkBytes(Old.Records,NewLeaves,1024,Old.Leaves),"new combined refinement staging was not charged");
        std::cout<<"[Terrain:Exterior256] OldVolume="<<Denied->Leaves.size()<<" NewVolume="<<Complete->Leaves.size()
            <<" PureNodes="<<Complete->Records<<" RetainedLive="<<Union->size()<<'\n';
    }
    void RefinementBounds(){
        std::set<ExteriorHeightKey>Targets;bool Changed{};
        for(std::int64_t X=0;X<1024;++X)Require(AddSourceExteriorRefinement(Targets,{X,0,1},1024,Changed),"valid per-kind refinement rejected");
        const auto Accepted=Targets;Changed=false;
        Require(!AddSourceExteriorRefinement(Targets,{1024,0,1},1024,Changed)&&Targets==Accepted&&!Changed,
            "unsupported additional refinement truncated features or changed an accepted declaration");
        Require(AddSourceExteriorRefinement(Targets,{1023,0,1},1024,Changed)&&Targets==Accepted&&!Changed,
            "existing feature at the exact bound was rejected or duplicated");
        Require(!AddSourceExteriorRefinement(Targets,{1024,0,1},2049,Changed)&&Targets==Accepted&&
            GetSourceExteriorRefinementWorkBytes(2048)!=SIZE_MAX&&GetSourceExteriorRefinementWorkBytes(2049)==SIZE_MAX,
            "height refinement escaped its calibrated independent input bound");
        auto Current=Accepted;Current.erase({1022,0,1});Current.erase({1023,0,1});const auto Before=Current;
        {
            std::set<ExteriorHeightKey>Staged;
            Require(StageSourceExteriorRefinement(Current,Staged,{1022,0,1},1024)&&
                StageSourceExteriorRefinement(Current,Staged,{1023,0,1},1024)&&
                !StageSourceExteriorRefinement(Current,Staged,{1024,0,1},1024)&&Current==Before,
                "unsupported ring partially installed its detached accepted prefix");
        }
        Require(Current==Before,"discarded refinement staging mutated the live declaration");
        std::set<ExteriorHeightKey>Staged;
        Require(StageSourceExteriorRefinement(Current,Staged,{1022,0,1},1024)&&
            StageSourceExteriorRefinement(Current,Staged,{1023,0,1},1024)&&Current==Before,
            "supported ring did not remain detached before commit");
        Current.merge(Staged);Require(Staged.empty()&&Current==Accepted,"allocation-free complete staged merge lost accepted demand");
    }
    void Bounds(){
        constexpr std::size_t MiB=1024u*1024u;
        Require(GetSourceExteriorHeightPlanningCapacity(384*MiB)==SourceVisualCapacity{2048,3072,2048}&&
            GetSourceExteriorPlanningCapacity(384*MiB)==SourceVisualCapacity{2048,3072,2048}&&
            GetSourceExteriorCapacity(384*MiB)==SourceVisualCapacity{4096,4096,2048}&&
            GetSourceVisualCapacity(384*MiB)==SourceVisualCapacity{1024,1536,2048},
            "high exterior tier changed generic volume allowance or omitted bounded mixed metadata");
        for(const auto MiB:std::array<std::size_t,6>{16,24,40,80,128,160}){
            const auto Pure=GetSourceExteriorPlanningCapacity(MiB*1024*1024),Original=GetSourceVisualCapacity(MiB*1024*1024);
            Require(Pure==Original,"a smaller profile's pure tree limit was raised");
        }
        Require(GetSourceExteriorTileWorkBytes(SIZE_MAX,1,1,1)==SIZE_MAX&&
            GetSourceExteriorTileWorkBytes(1,SIZE_MAX,1,1)==SIZE_MAX&&
            GetSourceExteriorTileWorkBytes(1,1,SIZE_MAX,1)==SIZE_MAX&&
            GetSourceExteriorTileWorkBytes(1,1,1,SIZE_MAX)==SIZE_MAX,"structural staging charge overflowed");
        Require(GetSourceExteriorTileWorkBytes(2304,1008,1024,1536)>GetSourceExteriorTileWorkBytes(2304,1007,1024,1536),
            "new Tile staging was not independently charged");
    }
}
int main()try{
    HeightLeafLookup();FootprintParity();TopBandHints();PreparationProfiles();RefinementSiblingService();GenerationFairness();const auto Plan=HeightNodeUnits();TileUnion(Plan);Shared256Profile();RefinementBounds();Bounds();
    std::cout<<"[Terrain:ExteriorPlanning] Pure-tree/live-union admission controls passed\n";return 0;
}catch(const std::exception&Error){std::cerr<<"[Terrain:ExteriorPlanning] "<<Error.what()<<'\n';return 1;}
