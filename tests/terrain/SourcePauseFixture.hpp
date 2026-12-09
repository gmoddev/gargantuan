#pragma once

// Include after Fixture/VisualPolicy/VisualCamera in SourceResidencyTests.cpp.
// No private clock override, lifetime extension or synthetic success receipt.
void SourcePauseClaims() {
    const SpatialResidencyAudience Issuer{{12,1},4};
    // Use the existing legacy owner's deterministic clock to cross the real
    // native30s policy without sleeping. Ordinary expiration must still fail;
    // only the explicit pause revocation gets a new generation.
    for(bool Suspend:{false,true}){
        Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,Suspend?"pause-time-revoked":"pause-time-ordinary"))));
        Until([&]{F.Step();return F.Durable->IsInitialized();});
        auto Now=std::make_shared<std::atomic<std::int64_t>>(1);
        SourceVisualResidency Visual(F.Source,F.Durable,F.Storage,*F.Runtime,
            [Issuer](auto Value){return Value==Issuer;},{},{},[Now]{return SourceVisualResidency::Clock::time_point{}+std::chrono::seconds(Now->load());});
        auto Policy=VisualPolicy();Policy.MaximumDistance=128;Require(!Policy.HierarchicalTerrain,"pause clock fixture must use legacy owner");
        const auto Camera=VisualCamera();Require(F.Runtime->ConfigureVisuals(&Policy,1),"pause clock visual policy");
        Visual.Update(Camera,640,360,&Policy,1);Visual.Step(false);
        const auto Old=Visual.TakeRequest(Issuer);Require(bool(Old),"pause clock requires actual external claim");
        const auto Failures=Visual.GetInfo().Failures;
        if(Suspend)Visual.SuspendSourceGeneration();
        Now->store(36);Visual.Step(false);
        Require(Visual.GetInfo().Failures==Failures+(Suspend?0:1),"pause revoked claim expired or ordinary deadline failure was hidden");
        Require(Visual.Complete(Old->Token,Issuer,{})=="Stale"&&!Visual.FailRequest(Old->Token,Issuer),"deadline or pause revived old token authority");
        if(Suspend){const auto Fresh=Visual.TakeRequest(Issuer);Require(Fresh&&Fresh->Token!=Old->Token,"post35s claim did not receive fresh authority");}
    }
    {
        Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"pause-physical"))));
        F.Areas={Area({0,0,0})};
        Until([&]{F.Step();return F.Durable->IsInitialized();});
        const auto A=F.Residency->TakeRequest(Issuer),B=F.Residency->TakeRequest(Issuer);
        Require(A&&B&&!A->Visual&&!B->Visual,"pause control requires actual physical claims");
        const auto Side=A->SamplesPerAxis;std::vector<std::uint8_t>Data(Side*Side*Side*6);
        Require(F.Residency->Complete(A->Token,Issuer,Data).empty(),"pause accepted native decode input");
        const auto Before=F.Residency->GetPhysicalInfo();
        Require(Before.Jobs==1&&Before.Generating==1,"pause separates native Loading from external Generating");
        const auto Revision=F.Storage.GetRevision();
        F.Residency->SuspendSourceGeneration();
        const auto Held=F.Residency->GetPhysicalInfo();
        Require(Held.Jobs==Before.Jobs&&Held.Loading==Before.Loading&&Held.Generating==0&&
            Held.Failures==Before.Failures&&Held.Canceled==Before.Canceled+1&&F.Storage.GetRevision()==Revision,
            "pause canceled accepted work, created a failure or granted physical publication");
        Require(F.Residency->Complete(B->Token,Issuer,Data)=="Stale"&&!F.Residency->FailRequest(B->Token,Issuer),
            "pre-pause physical token can still publish/fail a replacement");
        F.Step();
        const auto Fresh=F.Residency->TakeRequest(Issuer);
        Require(Fresh&&Fresh->Token!=B->Token,"post-pause physical claim lacks a fresh generation");
        const auto Active=F.Residency->GetPhysicalInfo();
        Require(F.Residency->FailRequest(Fresh->Token,Issuer)&&F.Residency->GetPhysicalInfo().Failures==Active.Failures+1,
            "pause handling weakened genuine current-producer failure accounting");
        F.Areas.clear();Until([&]{F.Step();const auto I=F.Residency->GetPhysicalInfo();return !I.Jobs&&!I.Retiring;});
    }
    for(bool Hierarchical:{false,true}){
        Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,Hierarchical?"pause-hierarchy":"pause-legacy"))));
        auto Policy=VisualPolicy();Policy.MaximumDistance=128;Policy.HierarchicalTerrain=Hierarchical;
        const auto Camera=VisualCamera();Require(F.Runtime->ConfigureVisuals(&Policy,1),"pause visual policy admitted");
        std::optional<SourceGenerationRequest>Old;
        Until([&]{F.Step();F.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Old=F.TakeRequest(Issuer);return bool(Old);});
        // Legacy TakeRequest predates the Visual discriminator and returns its
        // default false. Prove the actual owner instead of treating that old
        // transport metadata as evidence of a physical claim.
        Require(F.Residency->GetPhysicalInfo().Generating==0&&F.Residency->GetInfo().Visual.Targets>0&&Old->Visual==Hierarchical,
            "pause visual control lacks its actual visual owner or used an unexpected request mode");
        const auto Before=F.Residency->GetInfo().Visual;
        F.Residency->SuspendSourceGeneration();
        const auto Held=F.Residency->GetInfo().Visual;
        Require(Held.Failures==Before.Failures&&Held.Stale>Before.Stale&&Held.Jobs==Before.Jobs&&Held.CoveredTiles==Before.CoveredTiles,
            "pause revoked current draws, native jobs or recorded expected cancellation as failure");
        const std::vector<std::uint8_t>Empty;
        Require(F.Residency->Complete(Old->Token,Issuer,Empty)=="Stale"&&!F.Residency->FailRequest(Old->Token,Issuer),
            "pre-pause visual token regained authority");
        std::optional<SourceGenerationRequest>Fresh;
        Until([&]{F.Step();F.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Fresh=F.TakeRequest(Issuer);return bool(Fresh);});
        Require(Fresh->Token!=Old->Token&&!F.TakeRequest({{12,1},5}),"pause revived generation or weakened issuer scope");
        const auto Failures=F.Residency->GetInfo().Visual.Failures;
        Require(F.Residency->FailRequest(Fresh->Token,Issuer)&&F.Residency->GetInfo().Visual.Failures==Failures+1,
            "current visual failure lost its explicit failure outcome");
        F.Residency->SuspendSourceGeneration();
    }
    std::cout<<"[Terrain:SourcePause] PASS fresh physical/legacy/hierarchy generations, stale/issuer rejection, native-owned decode retained, genuine failure accounting unchanged\n";
}
