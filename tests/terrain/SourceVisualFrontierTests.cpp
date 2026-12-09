#include "terrain/SourceVisualFrontier.hpp"
#include "SourceVisualFrontierReference.hpp"
#include <iostream>
#include <map>
#include <stdexcept>

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
    VisualTileKey Height(std::int64_t X,std::int64_t Z,unsigned Level=0,std::int64_t Y=0){
        return {X,Y,Z,std::uint8_t(Level),VisualTileKind::ExteriorHeight};
    }
    struct Fixture {
        std::set<VisualTileKey>Heights,Volumes,Published,Keep,Same,NoDraw,BadRequired;
        std::map<VisualTileKey,std::set<VisualTileKey>>Required;
        std::set<std::pair<VisualTileKey,VisualTileKey>>Denied,Users;
        std::vector<SampleBox>Domains;
        auto Facts()const{
            return SourceVisualFrontierFacts{
                [&](auto K){return Keep.contains(K);},[&](auto K){return Same.contains(K);},
                [&](auto K){return NoDraw.contains(K);},
                [&](auto K,const auto&Add){if(BadRequired.contains(K))return false;
                    if(const auto At=Required.find(K);At!=Required.end())for(auto V:At->second)Add(V);return true;},
                [&](auto K,auto O){return std::abs(int(K.Level)-int(O.Level))>1||Denied.contains({K,O});}
            };
        }
        struct Result { VisualPublicationCover Cover;std::vector<ExteriorHeightKey>Domains;SourceVisualFrontierWork Work;bool Accepted{}; };
        std::pair<Result,Result> Compare(VisualTileKey Seed,bool Indexed=true)const{
            const std::vector<VisualTileKey>H(Heights.begin(),Heights.end()),V(Volumes.begin(),Volumes.end()),P(Published.begin(),Published.end());
            const std::vector<std::pair<VisualTileKey,VisualTileKey>>Edges(Users.begin(),Users.end());
            const SourceVisualFrontierInput Input{H,V,P,Domains,Edges};
            SourceVisualQueryDomains Index;Index.Capture(Domains);
            Result Actual,Reference;
            Actual.Accepted=BuildSourceVisualFrontierSupport(Input,Seed,Actual.Cover,&Actual.Domains,Facts(),Indexed?&Index:nullptr,&Actual.Work);
            Reference.Accepted=test::ReferenceFrontierSupport(Input,Seed,Reference.Cover,&Reference.Domains,Facts(),&Reference.Work);
            Require(Actual.Accepted==Reference.Accepted&&Actual.Cover.Wanted==Reference.Cover.Wanted&&
                Actual.Cover.Retained==Reference.Cover.Retained&&Actual.Cover.Blocked==Reference.Cover.Blocked&&Actual.Domains==Reference.Domains,
                "indexed frontier differs from frozen ordered scan");
            Require(Actual.Work.NewVisits<=Heights.size()+Volumes.size(),"worklist processed an immutable new resource twice");
            if(Actual.Accepted)ComparePairs(Actual.Cover);
            return {Actual,Reference};
        }
        static void ComparePairs(const VisualPublicationCover&Cover){
            const std::vector<VisualTileKey>Keys(Cover.Wanted.begin(),Cover.Wanted.end());
            SourceVisualFootprintIndex Index(Keys);
            std::vector<std::size_t>Scratch;Scratch.reserve(Keys.size());
            std::vector<std::pair<VisualTileKey,VisualTileKey>>Actual,Reference;
            const auto Needed=[&](auto A,auto B){
                if(A==B||A.Kind!=B.Kind||(Cover.Retained.contains(A)&&Cover.Retained.contains(B)))return false;
                return A.Kind==VisualTileKind::ExteriorHeight?SourceVisualHeightTouches(A,B):
                    std::abs(int(A.Level)-int(B.Level))>1&&A.Touches(B);
            };
            for(auto A:Keys){
                for(auto B:Keys)if(Needed(A,B))Reference.emplace_back(A,B);
                Require(Index.VisitOrdered(A,Scratch,[&](auto B){return Needed(A,B);},
                    [&](auto B){Actual.emplace_back(A,B);return true;}),"complete ordered candidate visitor rejected");
            }
            Require(Actual==Reference,"pair candidates changed full-key order/corners or omitted actual volume parent");
            // Full sequence equality proves all first-action identities;
            // exercise early return at the first, middle and last pair too.
            for(const auto Stop:std::array<std::size_t,3>{0,Reference.size()/2,Reference.empty()?0:Reference.size()-1}){
                if(Reference.empty())continue;
                std::optional<std::pair<VisualTileKey,VisualTileKey>>First;
                for(auto A:Keys)if(!Index.VisitOrdered(A,Scratch,[&](auto B){return Needed(A,B);},[&](auto B){
                    if(std::pair{A,B}==Reference[Stop]){First=std::pair{A,B};return false;}return true;
                }))break;
                Require(First==Reference[Stop],"first unresolved pair action changed");
            }
        }
    };
    void ExplicitContracts(){
        Fixture F;
        const auto A=Height(-1,0),B=Height(-2,0),Old=Height(-1,0,2);
        const VisualTileKey Lower{-1,-1,0,2},Upper{-1,0,0,2};
        F.Heights={A,B};F.Volumes={Lower,Upper};F.Published={Old};F.Keep={Old};
        F.Domains={{{-32,-128,0},{0,128,32}},{{-64,-128,0},{-32,128,32}}};
        F.Required[A].insert(Lower);F.Users.insert({Lower,Old});
        const auto [Shared,Scan]=F.Compare(A);
        Require(Shared.Domains.size()==2&&Shared.Cover.Wanted.contains(Lower)&&Shared.Cover.Wanted.contains(Upper),
            "shared nonempty cut did not close all vertical/domain support");
        F.NoDraw={Lower,Upper};F.Users.clear();
        F.Compare(A);F.Compare(B);F.Compare({-1,0,0,0});
        F.Same=F.Keep;F.Published.insert(Lower);F.Keep.insert(Lower);F.Same.insert(Lower);
        F.Compare(A);F.Compare(A,false);
        F.BadRequired.insert(A);
        Require(!F.Compare(A).first.Accepted,"missing required cut was treated as numerical air");
        F.BadRequired.clear();
        F.Denied.insert({B,Old});F.Compare(B);
        F.Keep.erase(Old);F.Compare(A); // retired/invalid actual old proof
        F.Required[A].insert(Upper);F.Compare(A); // formerly absent input
        F.Same.clear();F.Compare(A); // changed immutable presentation role
        F.Compare(Height(999,999));F.Compare({999,0,999,0});
        Fixture EmptySupport;
        EmptySupport.Heights={A};EmptySupport.Volumes={Lower,Upper};EmptySupport.Domains=F.Domains;
        EmptySupport.Required[A].insert(Lower);EmptySupport.NoDraw.insert(Lower);
        Require(EmptySupport.Compare(A).first.Domains.empty(),"undrawn numerical input forced drawn domains");
        EmptySupport.NoDraw.clear();
        Require(EmptySupport.Compare(A).first.Domains.size()==2,"nonempty shared input omitted another domain");
        Fixture Unchanged;
        Unchanged.Volumes={Lower};Unchanged.Published={Lower};Unchanged.Keep={Lower};Unchanged.Same={Lower};
        Unchanged.NoDraw={Lower};Unchanged.Domains=F.Domains;
        const auto Stable=Unchanged.Compare({-1,0,0,0}).first;
        Require(Stable.Domains.size()==1&&Stable.Cover.Retained.contains(Lower),
            "unchanged retained volume membership expanded another domain eagerly");
        // Full-Y volume contacts, Y-independent height corners and a greater
        // than one level gap survive the candidate acceleration.
        VisualPublicationCover PairCover;
        PairCover.Wanted={Height(-1,-1),Height(0,0),Height(-1,0,4),Height(0,0,0,17),
            {-1,-1,-1,0},{0,0,0,3},{0,30,0,0},{0,-1,0,2}};
        PairCover.Retained={Height(0,0),{0,0,0,3}};
        Fixture::ComparePairs(PairCover);
        Require(GetSourceVisualFrontierWorkBytes(SIZE_MAX,1,1,0,0)==SIZE_MAX&&
            GetSourceVisualFrontierWorkBytes(1,1,1,SIZE_MAX,0)==SIZE_MAX&&
            GetSourceVisualFrontierWorkBytes(1,1,1,0,SIZE_MAX)==SIZE_MAX,"scratch arithmetic wrapped");
        const auto Small=GetSourceVisualFrontierWorkBytes(0,1,1,0,0);
        Require(GetSourceVisualFrontierWorkBytes(0,1,1,0,1024)-Small==
            1024*(2*sizeof(ExteriorHeightKey)+8*sizeof(void*)),
            "many selected domains behind few coarse resources escaped coexistence accounting");
    }
    void RetainedDecisionRoles(){
        const auto Target=Height(0,0),A=Height(1,0),B=Height(1,1),Absent=Height(0,1);
        VisualPublicationCover Cover;Cover.Wanted={Target,A,B};Cover.Retained={A};
        std::vector<VisualTileKey>Keys{A,B};
        std::map<VisualTileKey,std::shared_ptr<const int>>Plans{{A,std::make_shared<const int>(1)},{B,std::make_shared<const int>(2)}};
        const std::vector Pins{Plans.at(A),Plans.at(B)};
        const auto OtherRole=std::make_shared<const int>(2);
        std::map<VisualTileKey,bool>Live{{Target,true},{A,true},{B,true}};
        std::map<VisualTileKey,unsigned>Reads;
        SourceVisualQuery Query;Query.Capture(Live);
        const auto Check=[&](SourceVisualQuery*Decision){
            return CheckSourceVisualFrontierProofRoles(Target,Cover,Keys,Pins,
                [&](auto K,bool Retained){return Retained&&K==B?OtherRole:Plans.at(K);},[&](auto K,bool Retained,const auto&){
                    const auto Evaluate=[&]{++Reads[K];return Live.at(K);};
                    return Decision?Decision->Check(K,Retained?SourceVisualQueryFact::FrontierRetainedHeight:SourceVisualQueryFact::Plan,Evaluate):Evaluate();
                });
        };
        Require(Check(&Query)&&Reads[A]==1&&Reads[B]==1&&Check(&Query)&&Reads[A]==1&&Reads[B]==1,
            "same-call retained/new role predicates were not shared");
        Require(Check(nullptr)&&Reads[A]==2&&Reads[B]==2,"fresh collection reused a dispatch role memo");
        const auto CheckFresh=[&]{SourceVisualQuery Fresh;Fresh.Capture(Live);return Check(&Fresh);};
        Require(CheckFresh(),"new collection memo failed unchanged exact roles");
        Live[A]=false;
        Require(!Check(nullptr)&&!CheckFresh(),"fresh retained-role collection accepted changed backing availability");Live[A]=true;
        const auto Original=Plans.at(A);Plans[A]=std::make_shared<const int>(*Original);
        Require(!Check(nullptr)&&!CheckFresh(),"equal-value replacement peer reused a captured pointer identity");Plans[A]=Original;
        Cover.Wanted.insert(Absent);Plans[Absent]=std::make_shared<const int>(3);Live[Absent]=true;
        Require(!Check(nullptr)&&!CheckFresh(),"formerly absent touching peer escaped exact membership check");Cover.Wanted.erase(Absent);
        Cover.Wanted.erase(B);Require(!Check(nullptr)&&!CheckFresh(),"removed peer escaped exact count check");Cover.Wanted.insert(B);
        Cover.Retained.insert(B);Require(!Check(nullptr)&&!CheckFresh(),"changed New/Retained role borrowed a different Plan");Cover.Retained.erase(B);
        std::swap(Keys[0],Keys[1]);Require(!Check(nullptr)&&!CheckFresh(),"changed peer ordering passed");std::swap(Keys[0],Keys[1]);
        Cover.Retained.insert(Target);Require(!Check(nullptr)&&!CheckFresh(),"proof target became retained without invalidating dispatch");Cover.Retained.erase(Target);
        Require(Check(nullptr)&&CheckFresh(),"restored exact peer closure failed its fresh check");
        const auto Base=GetSourceVisualProofDecisionBytes(0,0,128,sizeof(SourceVisualQuery));
        Require(Base==128+sizeof(SourceVisualQuery)&&GetSourceVisualProofDecisionBytes(2,2,128,sizeof(SourceVisualQuery))>Base&&
            GetSourceVisualProofDecisionBytes(SIZE_MAX,0,0,0)==SIZE_MAX&&
            GetSourceVisualProofDecisionBytes(0,SIZE_MAX,0,0)==SIZE_MAX&&
            GetSourceVisualProofDecisionBytes(0,0,SIZE_MAX,1)==SIZE_MAX,
            "coexisting query/cover/peer preflight omitted storage or wrapped");
    }
    void CurrentPeerCohort(){
        const auto Target=Height(0,0),A=Height(-1,0),B=Height(1,0),Corner=Height(1,1),Far=Height(8,8);
        std::set<VisualTileKey>Desired{Target,A,B,Far};
        const auto Pa=std::make_shared<const unsigned>(17),Pb=std::make_shared<const unsigned>(23);
        std::map<VisualTileKey,std::shared_ptr<const unsigned>>Plans{{A,Pa},{B,Pb}};
        std::vector<VisualTileKey>Keys{A,B};
        std::vector<std::shared_ptr<const unsigned>>Pins{Pa,Pb};
        bool InputsCurrent=true;
        const auto Check=[&]{return CheckSourceVisualCurrentPeerCohort(Target,Desired,Keys,Pins,
            [&](auto K,const auto&P){return InputsCurrent&&Plans.at(K)==P;});};
        Require(Check(),"exact current peer cohort failed");
        Desired.insert(Corner);Require(!Check(),"inserted touching corner borrowed negative membership");Desired.erase(Corner);
        Desired.erase(B);Require(!Check(),"removed current peer retained an old certificate");Desired.insert(B);
        Desired.erase(Target);Require(!Check(),"retired target retained current-peer proof");Desired.insert(Target);
        Plans[B]=std::make_shared<const unsigned>(23);Require(!Check(),"equal-valued replacement Plan borrowed pointer identity");Plans[B]=Pb;
        InputsCurrent=false;Require(!Check(),"changed source/physical inputs borrowed an immutable peer pin");InputsCurrent=true;
        std::swap(Keys[0],Keys[1]);Require(!Check(),"unordered current peer cohort passed");std::swap(Keys[0],Keys[1]);
        Pins.pop_back();Require(!Check(),"truncated current peer pins passed");Pins.push_back(Pb);
        Desired.erase(Far);Require(Check(),"unrelated membership changed the closed-contact cohort");
        std::set<VisualTileKey>Empty{Target};std::vector<VisualTileKey>NoKeys;
        std::vector<std::shared_ptr<const unsigned>>NoPins;
        Require(!CheckSourceVisualCurrentPeerCohort(Target,Empty,NoKeys,NoPins,[](auto,const auto&){return true;}),
            "empty peer cohort manufactured a certificate refresh");
    }
    void RandomParity(){
        std::uint64_t State=0x8ad32ff9a671c20dULL;
        const auto Next=[&](){State=State*6364136223846793005ULL+1442695040888963407ULL;return unsigned(State>>32);};
        for(unsigned Case=0;Case<256;++Case){
            Fixture F;
            for(unsigned N=0;N<20;++N){
                const auto H=Height(int(Next()%17)-8,int(Next()%17)-8,Next()%5,int(Next()%3)-1);
                F.Heights.insert(H);
                F.Volumes.insert({int(Next()%13)-6,int(Next()%9)-4,int(Next()%13)-6,std::uint8_t(Next()%5)});
                if(Next()%2)F.Published.insert(H);
                F.Published.insert(Height(int(Next()%9)-4,int(Next()%9)-4,Next()%5));
            }
            for(unsigned N=0;N<8;++N){const auto X=int(Next()%11)-5,Z=int(Next()%11)-5;
                const SampleBox D{{X*32,-128,Z*32},{(X+1)*32,160,(Z+1)*32}};
                if(std::ranges::none_of(F.Domains,[&](const auto&O){return O.Min==D.Min;}))F.Domains.push_back(D);
            }
            for(auto V:F.Volumes){if(Next()%2)F.NoDraw.insert(V);if(Next()%3==0)F.Published.insert(V);}
            for(auto P:F.Published){if(Next()%5)F.Keep.insert(P);if(Next()%2)F.Same.insert(P);}
            for(auto H:F.Heights)for(auto V:F.Volumes)if(Next()%25==0)F.Required[H].insert(V);
            for(auto P:F.Published)if(P.Kind==VisualTileKind::ExteriorHeight)
                for(auto V:F.Volumes)if(Next()%25==0)F.Users.insert({V,P});
            for(auto H:F.Heights)for(auto P:F.Published)if(Next()%31==0)F.Denied.insert({H,P});
            unsigned Seeds{};for(auto H:F.Heights){F.Compare(H,Case%2);if(++Seeds==3)break;}
            if(!F.Domains.empty()){const auto&D=F.Domains.front();F.Compare({D.Min.X/32,0,D.Min.Z/32,0});}
        }
    }
    void ChainedCost(){
        Fixture F;constexpr std::int64_t Count=96;
        for(std::int64_t N=0;N<Count;++N){
            const auto H=Height(4*N,3),Old=Height(N,0,2);
            const VisualTileKey V{4*N-1,0,4,0};
            F.Heights.insert(H);F.Volumes.insert(V);F.Published.insert(Old);F.Keep.insert(Old);
            F.Required[H].insert(V);
            F.Domains.push_back({{(4*N-1)*32,0,128},{4*N*32,32,160}});
            if(N)F.Users.insert({V,Height(N-1,0,2)});
        }
        const auto [Actual,Reference]=F.Compare(Height(4*(Count-1),3));
        Require(Actual.Accepted&&Actual.Cover.Wanted.size()==2*Count&&Actual.Domains.size()==Count,
            "adversarial dependency chain was truncated");
        Require(Reference.Work.OldVisits>Actual.Work.OldVisits*8&&Reference.Work.NewVisits>Actual.Work.NewVisits*8,
            "worklist still rescans the growing old/new graph");
        std::cout<<"[Terrain:FrontierWorklist] Chain="<<Count<<" New="<<Actual.Work.NewVisits
            <<" ScanNew="<<Reference.Work.NewVisits<<" Old="<<Actual.Work.OldVisits
            <<" ScanOld="<<Reference.Work.OldVisits<<" Domains="<<Actual.Work.DomainCandidates
            <<" ScanDomains="<<Reference.Work.DomainCandidates<<'\n';
    }
}
int main()try{
    ExplicitContracts();RetainedDecisionRoles();CurrentPeerCohort();RandomParity();ChainedCost();
    std::cout<<"[Terrain:FrontierWorklist] Ordered support/domain/role/action parity passed\n";return 0;
}catch(const std::exception&Error){
    std::cerr<<"[Terrain:FrontierWorklist] "<<Error.what()<<'\n';return 1;
}
