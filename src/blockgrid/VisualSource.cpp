#include "gargantuan/blockgrid/VisualSource.hpp"
#include "gargantuan/blockgrid/VisualRecipe.hpp"
#include "gargantuan/blockgrid/VisualAggregation.hpp"
#include <atomic>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <glm/geometric.hpp>

namespace gargantuan::blockgrid {
    double VisualVariantAllowance(VisualTileKey Key,const VisualVariantView &View,double ErrorPixels){
        const auto Finite=[](glm::dvec3 V){return !glm::any(glm::isnan(V))&&!glm::any(glm::isinf(V));};
        if(!Key.IsValid()||!View.Width||!View.Height||View.Width>65536||View.Height>65536||!Finite(View.Position)||!Finite(View.Forward)||!Finite(View.Up)||
            !std::isfinite(View.VerticalFieldOfView)||View.VerticalFieldOfView<=0||View.VerticalFieldOfView>=179||!std::isfinite(ErrorPixels)||ErrorPixels<=0||ErrorPixels>16)return 0;
        const auto ForwardLength=glm::length(View.Forward);if(ForwardLength<.0001)return 0;const auto Forward=View.Forward/ForwardLength;
        if(glm::length(glm::cross(Forward,View.Up))<.0001)return 0;
        const auto Tangent=std::tan(View.VerticalFieldOfView*3.14159265358979323846/360),Horizontal=Tangent*double(View.Width)/View.Height;
        const auto Focal=double(View.Height)/(2*Tangent);
        const auto Minimum=Key.Minimum(1),Maximum=Minimum+glm::dvec3(Key.Span());
        const auto Delta=glm::max(glm::max(Minimum-View.Position,View.Position-Maximum),glm::dvec3(0));
        const auto Distance=std::nextafter(glm::length(Delta),0.);
        const auto Cosine=std::nextafter(1/std::sqrt(1+Tangent*Tangent+Horizontal*Horizontal),0.);
        // Any visible proxy point p has depth >=c*|p|, |p|>=d. Its original
        // reference q is within E and both points lie in the convex tile.
        // Perspective displacement <=F*E/[c*(c*d-E)]. Solving for E yields
        // this view-direction-independent bound; turns cannot retract tiers.
        const auto Allowance=ErrorPixels*Cosine*Cosine*Distance/(Focal+ErrorPixels*Cosine);
        return std::isfinite(Allowance)?std::nextafter(std::min(128.,Allowance),0.):0;
    }
    std::optional<VisualSourcePlan> BuildVisualSourcePlan(glm::dvec3 Position,double Distance,
        const std::optional<std::array<std::int32_t,2>> &VerticalBounds){
        if(!VerticalBounds){const auto Base=VisualTilePlan::Build(Position,Distance,1,128);if(!Base)return {};VisualSourcePlan Plan;static_cast<VisualTilePlan &>(Plan)=*Base;Plan.RequiredLeaves=Plan.Leaves;return Plan;}
        if(!std::isfinite(Distance)||Distance<32||Distance>4096||glm::any(glm::isnan(Position))||glm::any(glm::isinf(Position)))return {};
        const auto [MinimumY,MaximumY]=*VerticalBounds;if(MinimumY>=MaximumY||MinimumY<-CoordinateLimit||MaximumY>CoordinateLimit)return {};
        VisualSourcePlan Plan;std::uint8_t Level=2;glm::dvec3 Low{},High{};
        for(;;){const double Span=32.0*(1LL<<Level);
            Low=glm::floor((Position-glm::dvec3(Distance))/Span);High=glm::floor((Position+glm::dvec3(Distance))/Span);
            Low.y=std::max(Low.y,std::floor(double(MinimumY)/Span));High.y=std::min(High.y,std::ceil(double(MaximumY)/Span)-1);
            if(Low.y>High.y)return Plan;
            const auto Count=(High.x-Low.x+1)*(High.y-Low.y+1)*(High.z-Low.z+1);
            if(Count<=VisualSource::MaximumTiles)break;
            if(Level==VisualTileKey::MaximumLevel)return {};Plan.CapacityLimited=true;++Level;
        }
        const auto RequiredLow=Low,RequiredHigh=High;
        // One complete tile ring gives stable keys and preparation lead time;
        // omit the ring if the already-complete requested volume fills capacity.
        if((High.x-Low.x+3)*(High.y-Low.y+1)*(High.z-Low.z+3)<=VisualSource::MaximumTiles){Low.x-=1;Low.z-=1;High.x+=1;High.z+=1;}
        for(auto Z=Low.z;Z<=High.z;++Z)for(auto Y=Low.y;Y<=High.y;++Y)for(auto X=Low.x;X<=High.x;++X){
            VisualTileKey Key{std::int64_t(X),std::int64_t(Y),std::int64_t(Z),Level};if(!Key.IsValid())return {};Plan.Roots.push_back(Key);}
        const double Span=32.0*(1LL<<Level);
        const auto Score=[&](VisualTileKey K){const auto Delta=glm::max(glm::abs(Position-(K.Minimum(1)+glm::dvec3(Span*.5)))-glm::dvec3(Span*.5),glm::dvec3(0));return glm::dot(Delta,Delta);};
        std::ranges::sort(Plan.Roots,[&](auto A,auto B){const auto SA=Score(A),SB=Score(B);return SA==SB?A<B:SA<SB;});
        Plan.Leaves=Plan.Roots;
        for(const auto K:Plan.Roots)if(K.X>=RequiredLow.x&&K.X<=RequiredHigh.x&&K.Y>=RequiredLow.y&&K.Y<=RequiredHigh.y&&K.Z>=RequiredLow.z&&K.Z<=RequiredHigh.z)Plan.RequiredLeaves.push_back(K);
        return Plan;
    }
    namespace {
        std::atomic_uint64_t NextEpoch{1};
        std::atomic_size_t PreparationJobs{},PreparationBytes{},PreparationLeases{};
        constexpr std::size_t WorkBytes=8*1024*1024,MaximumWorkBytes=2*WorkBytes;
        constexpr std::size_t MaximumSourceRequests=2;
        constexpr unsigned VariantTiers=11;
        std::optional<std::uint64_t> AllocateIdentity(std::uint64_t Count=1){auto Current=NextEpoch.load();
            while(Count&&Current<=std::numeric_limits<std::uint64_t>::max()-Count)if(NextEpoch.compare_exchange_weak(Current,Current+Count))return Current;
            return {};
        }
        unsigned TierIndex(double Error){unsigned Index=0;for(double Tier=.125;Tier<Error&&Index<VariantTiers;++Index)Tier*=2;return Index;}
        std::uint16_t ValidTiers(std::uint16_t Admitted,double Allowance){std::uint16_t Result{};double Tier=.125;
            for(unsigned I=0;I<VariantTiers;++I,Tier*=2)if((Admitted&(1u<<I))&&Tier<=Allowance)Result|=std::uint16_t(1u<<I);return Result;}
    }
    struct VisualSource::Work {
        std::stop_source Stop;
        std::atomic_bool Ready{};
        std::optional<std::expected<std::vector<VisualFeature>,std::string>> Output;
        Field Definitions;
        std::shared_ptr<const Field> Authored;
        VisualSourceTile Input;
        std::size_t Reservation{},RequiredReservation{};
        bool Lease{};
        bool Aggregation{};
        bool CoalesceAuthored{};
        std::size_t AuthoredRawFeatures{};
        double Error{};
        std::atomic_bool Running{};
        bool Reserve(std::size_t Scratch){
            std::size_t InputBytes=sizeof(Work)+Definitions.GetSnapshotBytes()+Input.Batches.capacity()*sizeof(Input.Batches.front());
            if(Authored)InputBytes+=Authored->GetSnapshotBytes();
            if(Input.Recipe)InputBytes+=sizeof(*Input.Recipe)+Input.Recipe->capacity()*sizeof(VisualFeature);
            if(Input.Protected)InputBytes+=sizeof(*Input.Protected)+Input.Protected->capacity()*sizeof(VisualProtectedBox);
            for(const auto &Batch:Input.Batches)InputBytes+=sizeof(VisualSourceResult)+Batch->Features.capacity()*sizeof(VisualFeature)+Batch->Token.capacity();
            RequiredReservation=InputBytes+Scratch;if(RequiredReservation>MaximumWorkBytes)return false;
            auto Leases=PreparationLeases.load();do{if(Leases>=2)return false;}while(!PreparationLeases.compare_exchange_weak(Leases,Leases+1));Lease=true;
            auto Used=PreparationBytes.load();
            do{if(Used>MaximumWorkBytes-RequiredReservation)return false;}while(!PreparationBytes.compare_exchange_weak(Used,Used+RequiredReservation));
            Reservation=RequiredReservation;return true;
        }
        void Run(){
            try{
                if(Aggregation){
                    auto Result=AggregateVisualFeatures(Definitions,*Input.Recipe,Input.Protected?std::span<const VisualProtectedBox>(*Input.Protected):std::span<const VisualProtectedBox>{},
                        VisualAggregationOptions{Error,32,32768,2'000'000},Stop.get_token());
                    if(Result)Output=std::move(Result->Features);else Output=std::unexpected(Result.error());
                }else if(Authored){
                    auto Exact=PrepareAuthoredVisual(*Authored,Input.Key,Stop.get_token());
                    if(Exact){AuthoredRawFeatures=Exact->size();
                        if(CoalesceAuthored&&Exact->size()>1){
                            auto Reduced=AggregateVisualFeatures(Authored->CaptureDefinitions(),*Exact,{},VisualAggregationOptions{0,32,32768,2'000'000},Stop.get_token());
                            if(Reduced){Exact=std::move(Reduced->Features);
                                // Raw extraction has been released. Optional
                                // compaction cannot turn valid exact output
                                // into a source failure under allocation pressure.
                                try{Exact->shrink_to_fit();}catch(const std::bad_alloc&){}
                            }
                            else if(Reduced.error()=="Canceled")Exact=std::unexpected("Canceled");
                            // Optional exact-union work cannot reject a raw
                            // snapshot previously admitted by this source.
                        }
                    }Output=std::move(Exact);
                }else Output=PrepareVisualRecipe(Definitions,Input,Stop.get_token(),WorkBytes);
            }
            catch(const std::exception &){Output=std::unexpected("PreparationFailed");}
            if(Running.exchange(false))--PreparationJobs;Ready.store(true,std::memory_order_release);
        }
        ~Work(){if(Running.exchange(false))--PreparationJobs;if(Reservation)PreparationBytes-=Reservation;if(Lease)--PreparationLeases;}
    };
    VisualSource::VisualSource(VisualSourceConfiguration Value):Configuration(std::move(Value)) {
        if((Configuration.Kind!="Authored"&&Configuration.Kind!="Procedural")||Configuration.Version.empty()||
            Configuration.Version.size()>64||Configuration.Seed.size()>128||Configuration.Configuration.size()>4096)
            throw std::invalid_argument("[BlockGrid:VisualSource] Invalid source configuration");
        if(Configuration.VerticalBounds){const auto [Min,Max]=*Configuration.VerticalBounds;if(Min>=Max||Min<-CoordinateLimit||Max>CoordinateLimit)throw std::invalid_argument("[BlockGrid:VisualSource] Invalid source vertical bounds");}
        const auto Id=AllocateIdentity();if(!Id)throw std::overflow_error("[BlockGrid:VisualSource] Source lifetime exhausted");Epoch=*Id;
    }
    VisualSource::~VisualSource(){for(auto &[Key,R]:Records){if(R.Preparation)R.Preparation->Stop.request_stop();if(R.VariantWork)R.VariantWork->Stop.request_stop();}}
    void VisualSource::SetPaused(bool Value){Paused=Value;if(Value)for(auto &[Key,R]:Records){if(R.Preparation)R.Preparation->Stop.request_stop();if(R.VariantWork)R.VariantWork->Stop.request_stop();}}
    void VisualSource::SetAuthored(std::shared_ptr<const Field> Value){
        if(Configuration.Kind!="Authored"||!Value)throw std::invalid_argument("[BlockGrid:VisualSource] Authored snapshot required");
        const auto Charge=Value->GetSnapshotBytes();if(Charge>MaximumBytes/2)throw std::length_error("[BlockGrid:VisualSource] Authored snapshot exceeds budget");
        auto Definitions=Value->CaptureDefinitions();Invalidate();Authored=std::move(Value);AuthoredDefinitions=std::move(Definitions);AuthoredBytes=Charge;Bytes=Charge;
    }
    void VisualSource::Invalidate() {
        if(Revision==std::numeric_limits<std::uint64_t>::max())throw std::overflow_error("[BlockGrid:VisualSource] Revision exhausted");
        for(auto &[Key,R]:Records){if(R.Preparation)R.Preparation->Stop.request_stop();if(R.VariantWork)R.VariantWork->Stop.request_stop();}
        Records.clear();Required.clear();Leaves.clear();Roots.clear();CoverageLeaves.clear();RequiredSourceKeys.clear();DisplayRoots.clear();Bytes=AuthoredBytes;
        ++Revision;
    }
    void VisualSource::InvalidateRegion(Region Bounds){
        const glm::dvec3 Minimum(Bounds.Min.X,Bounds.Min.Y,Bounds.Min.Z),Maximum(Bounds.MaxExclusive.X,Bounds.MaxExclusive.Y,Bounds.MaxExclusive.Z);
        if(glm::any(glm::greaterThanEqual(Minimum,Maximum))||glm::any(glm::lessThan(Minimum,glm::dvec3(-CoordinateLimit)))||
            glm::any(glm::greaterThan(Maximum,glm::dvec3(CoordinateLimit))))throw std::invalid_argument("[BlockGrid:VisualSource] Invalid regional invalidation bounds");
        // The existing demanded-record bound limits this operation to256 tests.
        // Intersecting ancestors also retire, preventing a stale coarse parent
        // from covering an edited child. Other records retain exact identities,
        // callback tokens, native work and optional derived variants.
        std::array<std::pair<VisualTileKey,bool>,MaximumTiles> Affected{};std::size_t Count{};
        for(const auto &[Key,R]:Records){const auto Low=Key.Minimum(1),High=Low+glm::dvec3(Key.Span());
            if(glm::any(glm::greaterThanEqual(Low,Maximum))||glm::any(glm::lessThanEqual(High,Minimum)))continue;
            bool Preserve=R.PreserveRefinedChildren;
            if(!Preserve&&!Leaves.contains(Key)&&Key.Level){
                std::vector<std::shared_ptr<const VisualSourceTile>> Proof;bool Complete=true;
                for(auto Child:Key.Children())if(!Select(Child,Proof)){Complete=false;break;}
                Preserve=Complete;
            }
            Affected[Count++]={Key,Preserve};
        }
        // Classify the previous cohort before resetting any member. An edited
        // complete fine cohort keeps its unrelated children, while ordinary
        // initial refinement continues requiring all eight or a ready parent.
        for(std::size_t I=0;I<Count;++I){const auto [Key,Preserve]=Affected[I];auto &R=Records.at(Key);
            if(R.State==Life::Requested&&R.Batches.empty()&&!R.Tile&&!R.Preparation&&!R.VariantWork&&R.PreserveRefinedChildren==Preserve)continue;
            if(R.Preparation)R.Preparation->Stop.request_stop();if(R.VariantWork)R.VariantWork->Stop.request_stop();
            Bytes-=R.Bytes;R=Record{};R.PreserveRefinedChildren=Preserve;++Retirements;
        }
    }
    void VisualSource::Expire(Clock::time_point Now) {
        for(auto &[Key,R]:Records)if(R.State==Life::Generating&&Now>=R.Deadline){R.State=Life::Requested;R.Token.clear();++Stale;}
    }
    void VisualSource::Collect(){
        for(auto &[Key,R]:Records)if(Configuration.Kind=="Procedural"&&CurrentIssuer&&R.Issuer.Owner.IsValid()&&
            (R.State==Life::Preparing||R.State==Life::Generating||(R.State==Life::Requested&&!R.Batches.empty()))&&!CurrentIssuer(R.Issuer)){
            if(R.Preparation)R.Preparation->Stop.request_stop();
            Bytes-=R.Bytes;R.Bytes=0;R.Batches.clear();R.Preparation.reset();R.Token.clear();R.State=Life::Requested;
            LastFailure="IssuerRetired";++Stale;
        }
        for(auto &[Key,R]:Records)if(R.State==Life::Preparing&&R.Preparation&&R.Preparation->Ready.load(std::memory_order_acquire)){
            const auto Work=R.Preparation;
            if(!Work->Output||!Work->Output->has_value()){
                const auto Failure=Work->Output?Work->Output->error():"PreparationFailed";
                if(Failure=="Canceled"){
                    // A final complete recipe already belongs to this native
                    // record. Resume that immutable work after physical demand;
                    // never ask Lua for a fictitious continuation batch.
                    if(Paused)continue;
                    Work->Stop=std::stop_source{};Work->Ready.store(false,std::memory_order_release);Work->Output.reset();
                    Work->Running=true;++PreparationJobs;
                    if(QueueWork){if(!QueueWork([Work]{Work->Run();})){
                        if(Work->Running.exchange(false))--PreparationJobs;
                        Work->Output=std::unexpected("Canceled");Work->Ready.store(true,std::memory_order_release);
                    }}else Work->Run();
                    ++Stale;continue;
                }
                LastFailure=Failure;
                Bytes-=R.Bytes;R.Bytes=0;R.Batches.clear();R.Preparation.reset();R.State=Life::Failed;continue;
            }
            auto Recipe=std::make_shared<const std::vector<VisualFeature>>(std::move(**Work->Output));
            auto Protected=std::make_shared<std::vector<VisualProtectedBox>>();bool Allowed=Configuration.Kind=="Procedural";
            for(const auto &Batch:R.Batches)for(const auto &Feature:Batch->Features)if(Feature.Value.Definition==Air){
                if(Protected->size()==16384){Allowed=false;break;}
                Protected->push_back({Feature.Minimum,Feature.Maximum});
            }
            if(!Allowed)std::vector<VisualProtectedBox>().swap(*Protected);
            const auto Charge=sizeof(VisualSourceTile)+Recipe->capacity()*sizeof(VisualFeature)+sizeof(std::vector<VisualProtectedBox>)+Protected->capacity()*sizeof(VisualProtectedBox);
            if(Charge>MaximumBytes-std::min(Bytes-R.Bytes,MaximumBytes)){LastFailure="SourceBytesExceeded";R.State=Life::Failed;Bytes-=R.Bytes;R.Bytes=0;R.Batches.clear();R.Preparation.reset();continue;}
            const auto Identity=AllocateIdentity();if(!Identity){LastFailure="IdentityExhausted";Bytes-=R.Bytes;R.Bytes=0;R.Batches.clear();R.Preparation.reset();R.State=Life::Failed;continue;}
            auto Tile=std::make_shared<const VisualSourceTile>(VisualSourceTile{Key,Revision,*Identity,{},Recipe,Charge,Protected,Allowed,Work->AuthoredRawFeatures});
            Bytes=Bytes-R.Bytes+Charge;R.Bytes=Charge;R.Tile=std::move(Tile);R.Batches.clear();R.Preparation.reset();R.State=Life::Ready;++Admissions;
        }
    }
    void VisualSource::SetDemand(const VisualTilePlan *Plan,std::uint64_t NewContext,Clock::time_point Now,std::optional<std::span<const VisualTileKey>> Coverage) {
        if(Context!=NewContext){Invalidate();Context=NewContext;}
        Expire(Now);
        Collect();
        if(!Plan){for(auto &[Key,R]:Records){if(R.Preparation)R.Preparation->Stop.request_stop();if(R.VariantWork)R.VariantWork->Stop.request_stop();}Retirements+=Records.size();Records.clear();Required.clear();Leaves.clear();Roots.clear();CoverageLeaves.clear();RequiredSourceKeys.clear();DisplayRoots.clear();Bytes=AuthoredBytes;return;}
        std::set<VisualTileKey> Wanted(Plan->Roots.begin(),Plan->Roots.end());
        std::set<VisualTileKey> NewLeaves(Plan->Leaves.begin(),Plan->Leaves.end());
        std::set<VisualTileKey> NewCoverage=Coverage?std::set<VisualTileKey>(Coverage->begin(),Coverage->end()):NewLeaves;
        if(std::ranges::any_of(NewCoverage,[&](auto K){return !NewLeaves.contains(K);}))throw std::invalid_argument("[BlockGrid:VisualSource] Coverage must be demanded leaves");
        std::set<VisualTileKey> SourceKeys,Display;
        for(auto Key:NewCoverage){SourceKeys.insert(Key);while(std::ranges::find(Plan->Roots,Key)==Plan->Roots.end()){
                if(Key.Level==VisualTileKey::MaximumLevel)throw std::invalid_argument("[BlockGrid:VisualSource] Coverage has no demanded root");
                const auto Floor=[](auto N){return N/2-(N%2<0);};Key={Floor(Key.X),Floor(Key.Y),Floor(Key.Z),std::uint8_t(Key.Level+1)};SourceKeys.insert(Key);
            }Display.insert(Key);}
        for(auto Leaf:Plan->Leaves){
            Wanted.insert(Leaf);
            while(std::ranges::none_of(Plan->Roots,[&](auto Root){return Root==Leaf;})){
                if(Leaf.Level==VisualTileKey::MaximumLevel)throw std::invalid_argument("[BlockGrid:VisualSource] Invalid tile plan");
                const auto Floor=[](auto N){return N/2-(N%2<0);};
                Leaf={Floor(Leaf.X),Floor(Leaf.Y),Floor(Leaf.Z),std::uint8_t(Leaf.Level+1)};Wanted.insert(Leaf);
            }
        }
        if(Wanted.size()>MaximumTiles)throw std::length_error("[BlockGrid:VisualSource] Tile demand exceeds owner bound");
        for(auto It=Records.begin();It!=Records.end();)if(!Wanted.contains(It->first)){
            if(It->second.Preparation)It->second.Preparation->Stop.request_stop();if(It->second.VariantWork)It->second.VariantWork->Stop.request_stop();Bytes-=It->second.Bytes;
            ++Retirements;It=Records.erase(It);
        }else ++It;
        for(auto Key:Wanted)Records.try_emplace(Key);
        Required=std::move(Wanted);Leaves=std::move(NewLeaves);Roots=Plan->Roots;CoverageLeaves=std::move(NewCoverage);RequiredSourceKeys=std::move(SourceKeys);
        DisplayRoots.clear();for(auto K:Roots)if(Display.contains(K))DisplayRoots.push_back(K);CapacityLimited=Plan->CapacityLimited;
        for(auto Key:Leaves)Records.at(Key).PreserveRefinedChildren=false;
        for(auto &[Key,R]:Records)if(!RequiredSourceKeys.contains(Key)){
            // The ring retains exact CPU source recipes, never stale optional
            // render variants or preparation reservations after demand moves.
            if(R.VariantWork)R.VariantWork->Stop.request_stop();R.VariantWork.reset();
            if(R.Variant){Bytes-=R.Variant->Bytes;R.Bytes-=R.Variant->Bytes;R.Variant.reset();++Admissions;}
            const auto Prior=R.VariantResidents.capacity()*sizeof(VisualProtectedBox);Bytes-=Prior;R.Bytes-=Prior;
            std::vector<VisualProtectedBox>().swap(R.VariantResidents);R.RequestedError=0;R.VariantAttempted=false;
            R.VariantFamily=0;R.AdmittedTiers=R.ValidTiers=0;R.CurrentAllowance=0;
        }
        PrepareAuthored();
    }
    void VisualSource::PrepareAuthored(){
        if(Paused||!Authored)return;
        const bool RequiredPending=std::ranges::any_of(Records,[&](const auto &P){return P.second.State==Life::Requested&&!P.second.PreserveRefinedChildren&&RequiredSourceKeys.contains(P.first);});
        auto Best=Records.end();for(auto It=Records.begin();It!=Records.end();++It)if(It->second.State==Life::Requested&&!It->second.PreserveRefinedChildren&&
            (!RequiredPending||RequiredSourceKeys.contains(It->first))&&
            (Best==Records.end()||It->first.Level>Best->first.Level))Best=It;
        for(const auto Key:Roots){const auto It=Records.find(Key);if((!RequiredPending||RequiredSourceKeys.contains(Key))&&It!=Records.end()&&It->second.State==Life::Requested&&!It->second.PreserveRefinedChildren){Best=It;break;}}
        if(Best==Records.end())return;
        auto Work=std::make_shared<VisualSource::Work>();
        Work->Authored=Authored;Work->Input.Key=Best->first;
        Work->CoalesceAuthored=true;
        if(!Work->Reserve(2*1024*1024+GetVisualAggregationScratchBytes(32768))){
            // Preserve the prior admission footprint under global pressure:
            // raw exact extraction remains a supported, charged fallback.
            Work.reset();Work=std::make_shared<VisualSource::Work>();Work->Authored=Authored;Work->Input.Key=Best->first;
            if(!Work->Reserve(2*1024*1024)){
                if(Work->RequiredReservation>MaximumWorkBytes){LastFailure="PreparationInputExceeded";Best->second.State=Life::Failed;}
                return;
            }
        }
        Work->Running=true;++PreparationJobs;
        const auto Compute=[Work](){Work->Run();};
        if(QueueWork){if(!QueueWork(Compute))return;}else Compute();
        Best->second.State=Life::Preparing;Best->second.Preparation=std::move(Work);Collect();
    }
    void VisualSource::UpdateVariants(const Field &Definitions,const VisualVariantView &View,double ErrorPixels,std::span<const Region> Residents){
        if(Residents.size()>128)return;
        bool Started=false;
        for(auto &[Key,R]:Records){
            if(!RequiredSourceKeys.contains(Key)||!R.Tile||!R.Tile->Recipe)continue;
            const auto Minimum=Key.Minimum(1),Maximum=Minimum+glm::dvec3(Key.Span());
            const auto Allowance=VisualVariantAllowance(Key,View,ErrorPixels);
            double Tier=0;
            if(ErrorPixels>0&&R.Tile->AggregationAllowed&&R.Tile->Recipe->size()>1&&R.Tile->Recipe->size()<=32768){
                Tier=.125;while(Tier*2<=Allowance&&Tier<128)Tier*=2;if(Tier>Allowance)Tier=0;
            }
            // Coarsening needs75% headroom, refinement starts at50% headroom.
            // The gap prevents repeated coarsen/refine jobs at a fixed pose.
            while(Tier>R.RequestedError&&Allowance<Tier*1.75)Tier=Tier>.125?Tier*.5:0;
            if(R.Variant&&R.VariantError<=Allowance&&Allowance<R.VariantError*1.5&&Tier>=R.VariantError)Tier=R.VariantError>.125?R.VariantError*.5:0;
            std::vector<VisualProtectedBox> Clips;
            if(Tier||R.VariantFamily)for(const auto &B:Residents){const glm::dvec3 Low(B.Min.X,B.Min.Y,B.Min.Z),High(B.MaxExclusive.X,B.MaxExclusive.Y,B.MaxExclusive.Z);
                if(glm::all(glm::lessThan(Low,Maximum))&&glm::all(glm::greaterThan(High,Minimum)))Clips.push_back({glm::vec3(Low),glm::vec3(High)});}
            const auto Less=[](const VisualProtectedBox &A,const VisualProtectedBox &B){return std::tie(A.Minimum.x,A.Minimum.y,A.Minimum.z,A.Maximum.x,A.Maximum.y,A.Maximum.z)<std::tie(B.Minimum.x,B.Minimum.y,B.Minimum.z,B.Maximum.x,B.Maximum.y,B.Maximum.z);};
            std::ranges::sort(Clips,Less);
            const bool ProtectionChanged=Clips!=R.VariantResidents;
            if(Tier!=R.RequestedError||ProtectionChanged){
                if(R.VariantWork)R.VariantWork->Stop.request_stop();R.VariantWork.reset();
                if(R.Variant&&(ProtectionChanged||!Tier||R.VariantError>Allowance)){Bytes-=R.Variant->Bytes;R.Bytes-=R.Variant->Bytes;R.Variant.reset();++Admissions;}
                if(ProtectionChanged){R.VariantFamily=0;R.AdmittedTiers=R.ValidTiers=0;++Admissions;}
                const auto Prior=R.VariantResidents.capacity()*sizeof(VisualProtectedBox);Bytes-=Prior;R.Bytes-=Prior;
                const auto Charge=Clips.capacity()*sizeof(VisualProtectedBox);
                if(Charge>MaximumBytes-std::min(Bytes,MaximumBytes)){std::vector<VisualProtectedBox>().swap(Clips);Tier=0;}
                R.VariantResidents=std::move(Clips);const auto Kept=R.VariantResidents.capacity()*sizeof(VisualProtectedBox);Bytes+=Kept;R.Bytes+=Kept;
                R.RequestedError=Tier;R.VariantAttempted=false;
            }
            R.CurrentAllowance=Allowance;const auto Valid=ValidTiers(R.AdmittedTiers,Allowance);
            if(Valid!=R.ValidTiers){R.ValidTiers=Valid;++Admissions;}
            if(R.VariantWork&&R.VariantWork->Ready.load(std::memory_order_acquire)){
                const auto Work=std::move(R.VariantWork);
                if(Work->Output&&Work->Output->has_value()){
                    auto Recipe=std::make_shared<const std::vector<VisualFeature>>(std::move(**Work->Output));
                    const auto Charge=sizeof(VisualSourceTile)+Recipe->capacity()*sizeof(VisualFeature);
                    // An unhelpful proxy never duplicates the exact source.
                    const auto PriorCharge=R.Variant?R.Variant->Bytes:0;
                    if(Recipe->size()<R.Tile->Recipe->size()&&Charge<=MaximumBytes-std::min(Bytes-PriorCharge,MaximumBytes)){
                        if(!R.VariantFamily)if(const auto Identity=AllocateIdentity(VariantTiers))R.VariantFamily=*Identity;
                        const auto Index=TierIndex(Work->Error);
                        if(R.VariantFamily&&Index<VariantTiers){
                            auto Tile=std::make_shared<VisualSourceTile>(*R.Tile);Tile->Identity=R.VariantFamily+Index;Tile->Recipe=std::move(Recipe);Tile->Bytes=Charge;
                            Bytes-=PriorCharge;R.Bytes-=PriorCharge;R.AdmittedTiers|=std::uint16_t(1u<<Index);R.ValidTiers=ValidTiers(R.AdmittedTiers,Allowance);
                            R.Variant=std::move(Tile);R.VariantError=Work->Error;Bytes+=Charge;R.Bytes+=Charge;++Admissions;
                        }
                    }
                }else if(Work->Output&&Work->Output->error()=="Canceled")R.VariantAttempted=false;
                else LastFailure=Work->Output?Work->Output->error():"VariantPreparationFailed";
            }
            if(Paused||Started||!Tier||(R.Variant&&R.VariantError==Tier)||R.VariantWork||R.VariantAttempted)continue;
            // All scratch/output work is covered by the existing globally
            // bounded retained-input/scratch leases and same Terrain queue.
            auto Work=std::make_shared<VisualSource::Work>();
            Work->Aggregation=true;Work->Error=Tier;Work->Input=*R.Tile;
            auto Protected=std::make_shared<std::vector<VisualProtectedBox>>();
            if(R.Tile->Protected)*Protected=*R.Tile->Protected;
            Protected->insert(Protected->end(),R.VariantResidents.begin(),R.VariantResidents.end());Work->Input.Protected=std::move(Protected);
            Work->Definitions=Definitions.CaptureDefinitions();
            if(!Work->Reserve(GetVisualAggregationScratchBytes(Work->Input.Recipe->size()))){
                if(Work->RequiredReservation>MaximumWorkBytes){LastFailure="VariantInputExceeded";R.VariantAttempted=true;}
                continue;
            }
            Work->Running=true;++PreparationJobs;
            const auto Compute=[Work]{Work->Run();};if(QueueWork){if(!QueueWork(Compute))continue;}else Compute();
            R.VariantWork=std::move(Work);R.VariantAttempted=true;Started=true;
        }
    }
    std::optional<VisualSourceRequest> VisualSource::Take(SpatialResidencyAudience Issuer,Clock::time_point Now) {
        Expire(Now);Collect();
        if(Paused||Configuration.Kind=="Authored")return {};
        if(!Issuer.Owner.IsValid()||!Issuer.Epoch||(CurrentIssuer&&!CurrentIssuer(Issuer)))return {};
        // Independent tiles may overlap creator I/O and recipe slices. Tokens
        // remain attached to distinct records; completion/expiry/issuer checks
        // and the shared retained/preparation ledgers are unchanged.
        if(std::ranges::count_if(Records,[](const auto &P){return P.second.State==Life::Generating;})>=MaximumSourceRequests)return {};
        const bool RequiredPending=std::ranges::any_of(Records,[&](const auto &P){return P.second.State==Life::Requested&&!P.second.PreserveRefinedChildren&&RequiredSourceKeys.contains(P.first);});
        auto Best=Records.end();
        for(auto It=Records.begin();It!=Records.end();++It)if(It->second.State==Life::Requested&&!It->second.PreserveRefinedChildren&&
            (!RequiredPending||RequiredSourceKeys.contains(It->first))&&
            (Best==Records.end()||It->first.Level>Best->first.Level))Best=It;
        for(const auto Key:Roots){const auto It=Records.find(Key);if((!RequiredPending||RequiredSourceKeys.contains(Key))&&It!=Records.end()&&It->second.State==Life::Requested&&!It->second.PreserveRefinedChildren){Best=It;break;}}
        if(Best==Records.end())return {};
        if(Sequence==std::numeric_limits<std::uint64_t>::max())return {};
        auto &R=Best->second;R.Token="BGV"+std::to_string(Epoch)+"-"+std::to_string(Revision)+"-"+std::to_string(++Sequence);
        R.State=Life::Generating;R.Issuer=Issuer;R.Deadline=Now+std::chrono::seconds(10);
        return VisualSourceRequest{R.Token,Best->first,Configuration,R.Batches.size()};
    }
    std::string VisualSource::Complete(std::shared_ptr<const VisualSourceResult> Value,SpatialResidencyAudience Issuer,const Field &Definitions,Clock::time_point Now) {
        if(!Value)return "MissingResult";
        if(CurrentIssuer&&!CurrentIssuer(Issuer))return "Stale";
        const auto &Result=*Value;
        Expire(Now);Collect();
        auto Found=std::ranges::find_if(Records,[&](const auto &P){return P.second.State==Life::Generating&&P.second.Token==Result.Token&&P.second.Issuer==Issuer;});
        if(Found==Records.end()){++Stale;return "Stale";}
        auto &R=Found->second;
        if(Result.Failed){Bytes-=R.Bytes;R.Bytes=0;R.Batches.clear();R.State=Life::Failed;R.Token.clear();return {};}
        if(Result.Features.size()>MaximumFeatures)return "FeatureLimit";
        if(Result.More&&Result.Features.empty())return "EmptyContinuation";
        if(R.Batches.size()>=256)return "BatchLimit";
        const auto Minimum=Found->first.Minimum(1),Maximum=Minimum+glm::dvec3(Found->first.Span());
        for(const auto &F:Result.Features){
            if(!Definitions.IsValid(F.Value))return "DefinitionUnavailable";
            for(unsigned Axis=0;Axis<3;++Axis)if(!std::isfinite(F.Minimum[Axis])||!std::isfinite(F.Maximum[Axis])||
                F.Minimum[Axis]<-CoordinateLimit||F.Maximum[Axis]>CoordinateLimit||F.Minimum[Axis]>=F.Maximum[Axis]||
                F.Minimum[Axis]>=Maximum[Axis]||F.Maximum[Axis]<=Minimum[Axis])return "InvalidFeatureBounds";
        }
        const auto Charge=sizeof(VisualSourceResult)+sizeof(VisualSourceTile)+Result.Features.capacity()*sizeof(VisualFeature)+Result.Token.capacity();
        if(Charge>MaximumBytes-std::min(Bytes,MaximumBytes))return "SourceBytesExceeded";
        auto Batches=R.Batches;Batches.push_back(std::move(Value));
        if(!Result.More){
            if(Paused)return "Busy";
            auto Work=std::make_shared<VisualSource::Work>();
            Work->Definitions=Definitions.CaptureDefinitions();Work->Input={Found->first,Revision,0,Batches,{},R.Bytes+Charge};
            if(!Work->Reserve(WorkBytes))return Work->RequiredReservation>MaximumWorkBytes?"PreparationInputExceeded":"Busy";
            Work->Running=true;++PreparationJobs;
            const auto Compute=[Work](){Work->Run();};
            if(QueueWork){if(!QueueWork(Compute))return "Busy";}else Compute();
            R.Batches=std::move(Batches);R.Bytes+=Charge;Bytes+=Charge;R.Token.clear();R.State=Life::Preparing;R.Preparation=std::move(Work);Collect();return {};
        }
        R.Batches=std::move(Batches);R.Bytes+=Charge;Bytes+=Charge;R.Token.clear();
        if(Result.More){R.State=Life::Requested;return {};}
        return {};
    }
    bool VisualSource::Select(VisualTileKey Key,std::vector<std::shared_ptr<const VisualSourceTile>> &Out)const {
        const auto Start=Out.size();
        if(!Leaves.contains(Key)&&Key.Level){
            bool All=true;
            for(auto Child:Key.Children())All=Select(Child,Out)&&All;
            if(All)return true;
            if(const auto Found=Records.find(Key);Found!=Records.end()&&Found->second.PreserveRefinedChildren)return false;
            Out.resize(Start);
        }
        const auto Found=Records.find(Key);
        if(Found==Records.end()||!Found->second.Tile)return false;
        const auto &R=Found->second;
        // During proactive refinement, exact CPU content already exists. It
        // starts GPU preparation immediately while the finer derived job runs;
        // the prior admitted tier remains certifiable only within its bound.
        Out.push_back(R.Variant&&R.VariantError<=R.RequestedError?R.Variant:R.Tile);return true;
    }
    std::vector<std::shared_ptr<const VisualSourceTile>> VisualSource::Capture()const {
        std::vector<std::shared_ptr<const VisualSourceTile>> Out;
        for(auto Key:DisplayRoots)(void)Select(Key,Out);return Out;
    }
    bool VisualSource::Owns(VisualTileKey Key,std::uint64_t Identity)const{
        const auto Found=Records.find(Key);if(!RequiredSourceKeys.contains(Key)||Found==Records.end()||!Found->second.Tile)return false;
        const auto &R=Found->second;if(R.Tile->Identity==Identity)return true;
        if(!R.VariantFamily||Identity<R.VariantFamily||Identity-R.VariantFamily>=VariantTiers)return false;
        return (R.ValidTiers&(1u<<unsigned(Identity-R.VariantFamily)))!=0;
    }
    VisualSourceInfo VisualSource::GetInfo()const {
        VisualSourceInfo Info;Info.Revision=Revision;Info.Lifetime=Epoch;Info.Bytes=Bytes;Info.Admissions=Admissions;Info.Retirements=Retirements;Info.Stale=Stale;Info.CapacityLimited=CapacityLimited;
        for(const auto &[Key,R]:Records)switch(R.State){case Life::Requested:++Info.Requested;break;case Life::Generating:++Info.Generating;break;case Life::Preparing:++Info.Preparing;Info.PreparationBytes+=R.Preparation?R.Preparation->Reservation:0;break;case Life::Ready:++Info.Ready;break;case Life::Failed:++Info.Failed;break;}
        Info.GlobalPreparationJobs=PreparationJobs.load();
        Info.GlobalPreparationBytes=PreparationBytes.load();
        Info.RequiredTiles=CoverageLeaves.size();Info.OptionalTiles=Records.size()-RequiredSourceKeys.size();
        for(auto Key:CoverageLeaves){for(;;){const auto It=Records.find(Key);if(It!=Records.end()&&It->second.Tile){++Info.RequiredReady;break;}
                if(Key.Level==VisualTileKey::MaximumLevel)break;const auto Floor=[](auto N){return N/2-(N%2<0);};Key={Floor(Key.X),Floor(Key.Y),Floor(Key.Z),std::uint8_t(Key.Level+1)};}}
        Info.RequiredPending=Info.RequiredTiles-Info.RequiredReady;
        for(const auto &[Key,R]:Records){
            if(R.RequestedError>0&&!R.VariantAttempted&&!R.VariantWork)++Info.VariantPending;
            if(R.VariantWork){++Info.VariantPreparing;Info.PreparationBytes+=R.VariantWork->Reservation;}
            if(R.Variant){++Info.VariantReady;Info.VariantBytes+=R.Variant->Bytes;}
            if(RequiredSourceKeys.contains(Key)&&R.Tile&&R.Tile->Recipe){Info.ExactFeatures+=R.Tile->Recipe->size();Info.DisplayFeatures+=(R.Variant&&R.VariantError<=R.RequestedError?R.Variant:R.Tile)->Recipe->size();}
            if(Configuration.Kind=="Authored"&&RequiredSourceKeys.contains(Key)&&R.Tile&&R.Tile->Recipe){Info.AuthoredRawFeatures+=R.Tile->AuthoredRawFeatures;Info.AuthoredExactFeatures+=R.Tile->Recipe->size();}
        }
        Info.LastFailure=LastFailure;
        Info.Visible=Capture().size();return Info;
    }
}
