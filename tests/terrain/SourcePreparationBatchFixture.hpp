#pragma once
// Included in the existing native fixture namespace; no production test hooks.
void SourcePreparationWorkerBounds(){
    const auto*Value=std::getenv("GARGANTUAN_TERRAIN_NATIVE_WORKERS");
    const unsigned Workers=Value&&std::string_view(Value)=="4"?4u:2u;
    struct Gate{std::atomic<unsigned>Started{},Finished{};std::atomic<bool>Released{};};std::weak_ptr<Gate>Lifetime;
    {
        Fixture Test(Take(RegionSource::Create(Definition())));auto G=std::make_shared<Gate>();Lifetime=G;
        struct Release{std::shared_ptr<Gate>G;~Release(){G->Released.store(true);}}ReleaseOnError{G};
        for(unsigned N=0;N<Workers+1;++N)Test.Runtime->QueueSourceRead([G]{
            ++G->Started;while(!G->Released.load())std::this_thread::sleep_for(1ms);++G->Finished;});
        Until([&]{return G->Started.load()>=Workers;});std::this_thread::sleep_for(25ms);
        Require(G->Started.load()==Workers&&!G->Finished.load(),"Terrain preparation did not hold its exact selected worker bound");
        G->Released.store(true);Until([&]{return G->Finished.load()==Workers+1;});
        Require(!Test.Storage.GetStats().MaterializedPages&&!Test.Runtime->GetPhysicsStage().GetBodyCount(),
            "worker concurrency alone admitted authoritative terrain or collision");
    }
    Require(Lifetime.expired(),"Terrain preparation callbacks survived runtime drain/destruction");
    std::cout<<"[Terrain:PreparationWorkers] Selected="<<Workers<<" exact active bound/queued tail/runtime drain/no canonical admission PASS\n";
}
void SourceVisualClaimBounds(){
    const auto Claims=GetSourceVisualClaimLimit();
    Require(Claims==8||Claims==16,"extended-claim control requires explicit startup policy");
    SourceVisualCompletionHandoff<unsigned> Default,Extended(Claims),Legacy(8),Invalid(Claims+1);
    for(unsigned N=1;N<=Claims;++N){Require(Extended.Observe(N),"bounded handoff rejected an admitted claim");
        Require(Legacy.Observe(N)==(N<=8),"explicit eight-claim handoff changed");
        Require(Default.Observe(N)==(N<=4),"default handoff numerical limit changed");}
    Require(!Extended.Observe(Claims+1)&&Extended.Size()==Claims&&!Invalid.Observe(1),"handoff exceeded or accepted an invalid policy");
    auto Now=std::chrono::steady_clock::now();
    for(unsigned N=1;N<=Claims;++N){Require(Extended.Get()&&*Extended.Get()==N,"extended handoff reordered oldest waiting claims");
        Require(Extended.Offer([](auto){return true;},Now)==decltype(Extended)::Opportunity::Grace,"handoff skipped existing bounded grace");
        Now+=decltype(Extended)::RetryGrace;
        Require(Extended.Offer([](auto){return true;},Now)==decltype(Extended)::Opportunity::Due,"extended handoff never offered an old claim");
        Extended.Remove(N);}
    Require(!Extended.Size(),"extended handoff failed to drain");
    Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"eight-source-claims"))));
    const SpatialResidencyAudience Issuer{{12,1},4};
    auto Hierarchy=std::make_unique<SourceVisualHierarchy>(Test.Source,Test.Durable,Test.Storage,*Test.Runtime,
        [&](auto Audience){return Test.IssuerAlive&&Audience==Issuer;});
    auto Camera=VisualCamera();Camera.FarPlane=64;auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
    // A1536m half-extent centered in the middle of a maximum-level cell
    // crosses3x3x3 real roots.4096m exceeds the planner's27-root geometry
    // envelope, so it cannot supply a valid positive admission stimulus.
    if(Claims==16){Camera.Position={1024,1024,1024};Camera.FarPlane=1536;Policy.MaximumDistance=1536;}
    Require(Test.Runtime->ConfigureVisuals(&Policy,1),"claim visual policy denied");
    Until([&]{Test.Step();return Test.Durable->IsInitialized();});
    Hierarchy->Update(Camera,&Policy,1);Hierarchy->Step(false);
    std::vector<SourceGenerationRequest>Requests(Claims);
    for(auto&R:Requests){const auto Next=Hierarchy->TakeRequest(Issuer);Require(bool(Next),"selected claim policy did not admit its bounded native tokens");R=*Next;}
    Require(!Hierarchy->TakeRequest(Issuer),"native source exceeded the selected concurrent claim bound");
    for(const auto&R:Requests)Require(Hierarchy->Complete(R.Token,{{12,1},5},{})=="Stale"&&Hierarchy->Complete(R.Token,Issuer,{})=="Invalid",
        "extended claims weakened issuer or packet validation");
    Hierarchy->Update(Camera,nullptr,2);Hierarchy->Step(false);
    for(const auto&R:Requests)Require(Hierarchy->Complete(R.Token,Issuer,{})=="Stale","withdrawn eight-claim token survived its original lifetime");
    Require(!Hierarchy->GetInfo().Jobs&&!Test.Storage.GetStats().MaterializedPages&&!Test.Runtime->GetPhysicsStage().GetBodyCount(),
        "metadata-only source claims admitted canonical or physical resources");
    std::cout<<"[Terrain:SourceClaims] Selected="<<Claims<<" default4/legacy8/optional16/FIFO/issuer/packet/withdrawal/drain PASS\n";
}
void SourcePreparationBatches(bool Wide=false,bool Sixteen=false){
    Require(std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION")&&
        std::string_view(std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION"))=="Enabled","batch fixture requires Enabled startup mode");
    constexpr std::size_t MiB=1024u*1024u;const SpatialResidencyAudience Issuer{{12,1},4};
    const std::size_t Owners=Sixteen?16u:Wide?8u:4u;
    Require(!Sixteen||Wide,"sixteen-owner control requires the extended profile");
    if(Wide)Require(GetSourceVisualPreparationWidth()==Owners&&GetSourceVisualClaimLimit()==Owners,"wide control requires its explicit selected policy");
    Require(GetSourceVisualPreparationLimit(384*MiB,128*MiB,8)==8&&
        GetSourceVisualPreparationLimit(383*MiB,128*MiB,8)==4&&GetSourceVisualPreparationLimit(384*MiB,127*MiB,8)==4&&
        GetSourceVisualPreparationLimit(640*MiB,128*MiB,4)==4,"native preparation tier changed lower/default limits");
    Require(GetSourceVisualPreparationLimit(768*MiB,128*MiB,16)==16&&
        GetSourceVisualPreparationLimit(767*MiB,128*MiB,16)==8&&GetSourceVisualPreparationLimit(768*MiB,127*MiB,16)==4&&
        GetSourceVisualPreparationBudget(768*MiB,128*MiB,16)==256*MiB&&
        GetSourceVisualPreparationBudget(768*MiB,128*MiB,8)==128*MiB&&
        GetSourceVisualPreparationBudget(767*MiB,128*MiB,16)==128*MiB,
        "selected source CPU coexistence changed smaller profiles or its bounded allowance");
    Require(GetSourceVisualPlanDiscoveryWindow(4,true)==16&&GetSourceVisualPlanDiscoveryWindow(4,false)==16&&
        GetSourceVisualPlanDiscoveryWindow(8,false)==32&&GetSourceVisualPlanDiscoveryWindow(8,true)==128,
        "bounded Plan discovery changed default/lower profiles or its selected maximum");
    Require(GetSourceVisualPublicationDelay("")==64ms&&GetSourceVisualPublicationDelay("64")==64ms&&
        GetSourceVisualPublicationDelay("256")==256ms&&GetSourceVisualPublicationDelay("-1")==64ms&&
        GetSourceVisualPublicationDelay("4096")==64ms,
        "publication coalescing delay changed its default or escaped its explicit bound");
    struct Gate{std::atomic<unsigned>Started{},Finished{};std::atomic<bool>Released{};};
    struct Release{std::shared_ptr<Gate>Value;~Release(){Value->Released.store(true);}};
    for(unsigned Mode=0;Mode<8;++Mode){
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"source-preparation-batch-"+std::to_string(Mode)))));
        auto GateValue=std::make_shared<Gate>();Release Cleanup{GateValue};
        auto MiddleGate=std::make_shared<Gate>();Release MiddleCleanup{MiddleGate};
        auto Hierarchy=std::make_unique<SourceVisualHierarchy>(Test.Source,Test.Durable,Test.Storage,*Test.Runtime,
            [&](auto Audience){return Test.IssuerAlive&&Audience==Issuer;});
        auto Camera=VisualCamera();Camera.FarPlane=64;auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
        if(Sixteen){Camera.Position={1024,1024,1024};Camera.FarPlane=1536;Policy.MaximumDistance=1536;}
        Policy.ResidentGeometryBudget=(Sixteen?832:Wide?448:320)*MiB;Policy.TerrainResidentGeometryBudget=(Sixteen?768:Wide?384:256)*MiB;
        Policy.PreparedGeometryBudget=136*MiB;Policy.TerrainPreparedGeometryBudget=Mode==4?4*MiB:128*MiB;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"batch visual policy denied");
        Until([&]{Test.Step();return Test.Durable->IsInitialized();});
        Hierarchy->Update(Camera,&Policy,1);Hierarchy->Step(false);
        // This coarse fixture has eight real root requests. The legacy arm
        // keeps its independent fifth pending token/Busy assertion. The wide
        // arm fills every root and checks one-use refusal plus exact8x charge;
        // actual large-world demand supplies additional valid Busy tokens.
        std::vector<SourceGenerationRequest>Requests(Wide?Owners:Owners+1);
        const auto First=Hierarchy->TakeRequest(Issuer);Require(bool(First),"batch initial request missing");Requests[0]=*First;
        for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([GateValue]{
            GateValue->Started.fetch_add(1);while(!GateValue->Released.load())std::this_thread::sleep_for(1ms);GateValue->Finished.fetch_add(1);});
        Until([&]{return GateValue->Started.load()==2;});
        std::vector<std::uint8_t> Air(35*35*35*6);
        for(std::size_t N=0;N<Air.size();N+=6){Air[N]=255;Air[N+1]=127;}
        Require(Hierarchy->Complete(First->Token,Issuer,Air).empty(),"batch initial preparation rejected");
        if(Mode==7)for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([MiddleGate]{
            MiddleGate->Started.fetch_add(1);while(!MiddleGate->Released.load())std::this_thread::sleep_for(1ms);MiddleGate->Finished.fetch_add(1);});
        for(unsigned N=1;N<Requests.size();++N){const auto Next=Hierarchy->TakeRequest(Issuer);
            Require(bool(Next),"batch four external numerical claims missing");Requests[N]=*Next;}
        std::optional<SourceGenerationRequest>Extra;
        // The first token already became native Loading, so the27-root
        // sixteen-owner stimulus can issue one additional external token.
        if(Sixteen){Extra=Hierarchy->TakeRequest(Issuer);Require(bool(Extra),"sixteen-owner stimulus lacks its independent Busy token");}
        Require(!Hierarchy->TakeRequest(Issuer),"batch exceeds its selected external generating-token bound");
        const auto Before=Hierarchy->GetInfo();
        Require(Hierarchy->Complete(Requests[1].Token,{{12,1},5},Air)=="Stale"&&
            Hierarchy->Complete(Requests[1].Token,Issuer,{})=="Invalid"&&Hierarchy->GetInfo().Bytes==Before.Bytes,
            "invalid/foreign batch completion retains payload or mutates reservation");
        if(Mode==4){
            Require(Hierarchy->Complete(Requests[1].Token,Issuer,Air)=="Busy"&&Hierarchy->GetInfo().Jobs==1&&
                Hierarchy->GetInfo().Bytes==Before.Bytes&&!Hierarchy->GetInfo().CapacityLimited,
                "low preparation allowance must defer overlap without changing baseline admission or faulting capacity");
        }else{
            for(unsigned N=1;N<Owners;++N){Require(Hierarchy->Complete(Requests[N].Token,Issuer,Air).empty(),"bounded sibling preparation rejected");
                Require(Hierarchy->Complete(Requests[N].Token,Issuer,Air)=="Stale","batch token is not one-use");}
            const auto Held=Hierarchy->GetInfo();
            Require(Held.Jobs==Owners&&Held.Bytes>=Owners*GetSourceVisualWorkBudget(Policy.GetTerrainPreparedGeometryBudget()),
                "batch job ownership or retained reservation undercounted");
            if(Extra)Require(Hierarchy->Complete(Extra->Token,Issuer,Air)=="Busy"&&Hierarchy->GetInfo().Bytes==Held.Bytes,
                "seventeenth preparation bypassed its owner/reservation bound");
            Require(Hierarchy->Complete(Requests[Wide?0:Owners].Token,Issuer,Air)==(Wide?"Stale":"Busy")&&Hierarchy->GetInfo().Bytes==Held.Bytes,
                "batch refilled beyond four or retained denied fifth packet");
            Hierarchy->Step(false);Require(Hierarchy->GetInfo().Jobs==Owners,"blocked batch partially retired before worker drain");
        }
        if(Mode==7){
            // FIFO existing source workers run the first actual preparation,
            // then both stop at these unrelated gates before sibling work.
            // This proves an actual Done first member with unfinished siblings;
            // no private Work flag or scheduler hook is altered by the test.
            GateValue->Released.store(true);Until([&]{return MiddleGate->Started.load()==2;});
            trace::Event("TestSourcePreparationBatchPartialDone",First->Level,Owners,0,0,0,Mode);
            Hierarchy->Step(false);
            const auto Partial=Hierarchy->GetInfo();
            Require(Partial.Jobs==Owners&&Partial.Bytes>=Owners*16*MiB&&Hierarchy->Complete(Requests[Wide?0:Owners].Token,Issuer,Air)==(Wide?"Stale":"Busy"),
                "partially completed batch released ownership/reservation or refilled before sibling drain");
            if(Extra)Require(Hierarchy->Complete(Extra->Token,Issuer,Air)=="Busy","partial sixteen-owner batch admitted a refill");
        }
        if(Mode==1){auto Disabled=Policy;Disabled.Enabled=false;Disabled.TerrainPreparedGeometryBudget=4*MiB;
            Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"batch disabled policy denied");Hierarchy->Update(Camera,&Disabled,2);
            Require(Hierarchy->GetInfo().Jobs==Owners&&Hierarchy->GetInfo().Bytes>=Owners*16*MiB,"reset discarded canceled batch reservations before actual drain");}
        if(Mode==2)Test.IssuerAlive=false;
        if(Mode==3)Hierarchy.reset();
        if(Mode==5||Mode==6){
            const auto& R=Requests[2];const SamplePoint Point=Mode==5?
                SamplePoint{R.Bounds.Min.X+16*R.Stride,R.Bounds.Min.Y+16*R.Stride,R.Bounds.Min.Z+16*R.Stride}:SamplePoint{Sixteen?8192:4096,0,Sixteen?8192:4096};
            if(Mode==6)for(const auto&Request:Requests)Require(
                Point.X<Request.Bounds.Min.X||Point.X>=Request.Bounds.MaxExclusive.X||
                Point.Y<Request.Bounds.Min.Y||Point.Y>=Request.Bounds.MaxExclusive.Y||
                Point.Z<Request.Bounds.Min.Z||Point.Z>=Request.Bounds.MaxExclusive.Z,
                "unrelated override stimulus touches a captured source halo");
            Field Edits;const auto Edit=Change(Edits,Point,{-1024,1});
            Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),"batch override revision denied");
            Require(Hierarchy->Complete(Requests.back().Token,Issuer,{})!="","batch override refresh unexpectedly admitted empty packet");
        }
        GateValue->Released.store(true);
        MiddleGate->Released.store(true);
        if(Mode==3){Until([&]{Test.Step();return GateValue->Finished.load()==2;});}
        else{
            Until([&]{Test.Step();Hierarchy->Step(false);return Hierarchy->GetInfo().Jobs==0;});
            const auto Drained=Hierarchy->GetInfo();
            std::cout<<"[Terrain:SourcePreparationDrained] Mode="<<Mode<<" Bytes="<<Drained.Bytes
                <<" Workspace="<<sizeof(VisualAccountingScratch)<<" Jobs="<<Drained.Jobs
                <<" Stale="<<Drained.Stale<<" Capacity="<<Drained.CapacityLimited<<'\n';
            // Preserve the original2MiB allowance for the non-workspace graph;
            // the optional workspace's complete sizeof is separately charged.
            const auto AdditionalFaces=Sixteen?(Owners-8)*sizeof(VisualTileFaces):0;
            Require(Drained.Bytes<2*MiB+sizeof(VisualAccountingScratch)+AdditionalFaces,"batch retained work allowance after drain");
            if(Mode==0||Mode==4||Mode==6||Mode==7)Require(!Drained.Failures,"unchanged source batch gained a preparation failure");
            // Ready counts published nonempty render draws, not successful
            // cache installations. These exact-air packets have no draw.
            if(Mode==0||Mode==6||Mode==7)Require(!Drained.Stale&&!Drained.CapacityLimited,
                "unchanged batch acquired stale-result or capacity failure during original admission");
        }
        Require(Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0,
            "optional batch preparation admitted authoritative Field or collision");
    }
    std::cout<<"[Terrain:SourcePreparationBatch] Owners="<<Owners<<" issuer/packet; partial-Done no-refill/accounting; low allowance; reset; override; destruction; drain PASS\n";
}
