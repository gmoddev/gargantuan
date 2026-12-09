// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

// Include INSIDE SourceResidencyTests.cpp's anonymous namespace, after Fixture,
// VisualCamera/Policy and the existing mixed helpers. No acceptance seam is
// replaced. Trace reads happen only after this function's Fixture has died.

double RegionalConvergenceHeight(std::int64_t X, std::int64_t Z) {
    const auto Tent=[](double V){return std::max(0.,1.-std::abs(V)/8.);};
    return 16.+.125*Tent(double(X)-64.)*Tent(double(Z)+111.);
}

std::vector<std::uint8_t> RegionalConvergenceBytes(const SourceGenerationRequest& Request,
    const ExteriorHeightDefinition& Descriptor) {
    if(Request.Exterior){
        const auto K=Request.Exterior->Key;
        ExteriorHeightPayload Payload;
        // The ideal height is 1/64-Lipschitz in each coordinate. A triangle's
        // convex interpolation differs by <= Step/32 and by <= total range1/8.
        // Add one canonical level0 density quantum and a roundoff margin.
        // Coarse MC33 geometry is still admitted only by the original exact
        // native/GPU comparisons, not by this ideal-height error declaration.
        Payload.MaximumError=std::min(.125,double(K.Stride())/32.)+1./256.+0x1p-30;
        Require(Payload.MaximumError<=GetExteriorHeightError(Descriptor,{},K.Level),
            "convergence source understated or exceeded its declared interpolation error");
        Payload.Cells.fill(1);
        for(int Z=-1;Z<=33;++Z)for(int X=-1;X<=33;++X){
            const auto Height=RegionalConvergenceHeight(K.X*K.Span()+X*K.Stride(),K.Z*K.Span()+Z*K.Stride());
            Require(Height>=16&&Height<=16.125&&Height>=Descriptor.MinimumY&&Height<=Descriptor.MaximumY,
                "convergence height source escaped its proved envelope");
            Payload.Nodes[std::size_t(X+1+35*(Z+1))]={Height,1};
        }
        // This immutable recipe includes the closed-cave island from the FIRST
        // request. Later physical demand changes only demand, never the source.
        if(K.Contains({0,0,0})||K.Contains({3,-4,0}))Payload.Cells[0]=0;
        return Take(EncodeExteriorHeight(*Request.Exterior,Payload));
    }
    const auto Side=Request.SamplesPerAxis;
    Require(Side&&Side<=35,"convergence source received an unsupported numerical sample shape");
    std::vector<std::uint8_t> Bytes(std::size_t(Side)*Side*Side*6);
    for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
        const SamplePoint P{Request.Bounds.Min.X+std::int64_t(X)*Request.Stride,
            Request.Bounds.Min.Y+std::int64_t(Y)*Request.Stride,Request.Bounds.Min.Z+std::int64_t(Z)*Request.Stride};
        auto S=gargantuan::terrain::tests::GetExteriorMixedBakedSample(P);
        if(S.Density!=AirSample.Density){
            auto D=std::max(double(P.Y)-RegionalConvergenceHeight(P.X,P.Z),-16.25-double(P.Y));
            D=std::max(D,8.-std::hypot(double(P.X)-96.,double(P.Y),double(P.Z)+112.));
            S.Density=std::int16_t(std::clamp(std::floor(D*256./Request.Stride),-1024.,1024.));
            S.Material=S.Density<0?1:0;
        }
        const auto At=((Z*Side+Y)*Side+X)*6;
        const auto Bits=std::bit_cast<std::uint16_t>(S.Density);
        Bytes[At]=std::uint8_t(Bits);Bytes[At+1]=std::uint8_t(Bits>>8);
        for(unsigned B=0;B<4;++B)Bytes[At+2+B]=std::uint8_t(S.Material>>(8*B));
    }
    return Bytes;
}

struct RegionalConvergenceDelta {
    std::uint64_t Begin{},End{};
    std::map<VisualTileKey,RenderMeshIdentity> Before,After;
};

std::uint64_t RegionalConvergenceOrdinaryNumerical(unsigned Variant) {
    // Independent actual finite 35^3 numerical body; no residency permit or
    // output is installed. Competes on the existing native source worker pool.
    std::uint64_t Digest=1469598103934665603ull;
    for(int Z=0;Z<35;++Z)for(int Y=0;Y<35;++Y)for(int X=0;X<35;++X){
        const auto Wx=56+X+int(Variant),Wy=-16+Y,Wz=-128+Z;
        auto D=std::max(double(Wy)-RegionalConvergenceHeight(Wx,Wz),-16.25-double(Wy));
        D=std::max(D,8.-std::hypot(double(Wx)-96.,double(Wy),double(Wz)+112.));
        const auto Density=std::int16_t(std::clamp(std::floor(D*256.),-1024.,1024.));
        Digest^=std::bit_cast<std::uint16_t>(Density);Digest*=1099511628211ull;
        Digest^=Density<0?1:0;Digest*=1099511628211ull;
    }
    return Digest;
}

void RegionalConvergenceExactInterfaces(Fixture& Test,const ExteriorHeightDefinition& Descriptor) {
    const auto Render=Test.Runtime->CaptureRender(),Fine=Test.Runtime->CapturePhysicalRender();
    Require(Render&&Fine&&!Render->Chunks.empty()&&Test.Runtime->GetPhysicsStage().GetBodyCount(),
        "convergence lacks actual physical render/collision");
    std::size_t Heights{},Volumes{},Transitions{},Interfaces{};bool TargetBridgeContact{};
    for(const auto&[K,C]:Render->VisualTiles){
        Require(C.Resource.Mesh.IsValid(),"convergence published an invalid renderer identity");
        if(K.Kind!=VisualTileKind::ExteriorHeight){++Volumes;continue;}
        ++Heights;Require(C.Resource.TerrainBlend&&
            (C.Resource.TerrainBlend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersV1||
             C.Resource.TerrainBlend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1),
            "convergence height lost typed material presentation");
        Transitions+=C.Resource.TerrainBlend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1;
        if(K.Level)continue;
        const auto Origin=K.Minimum(1);const ExteriorHeightKey HeightKey{K.X,K.Z,K.Level};
        for(unsigned Side=0;Side<4;++Side){
            std::vector<HeightBoundaryResource> Canonical;bool HasBridge{};
            const auto Add=[&](VisualTileKey V,const RenderChunk& R){
                if(V.Level||V.Kind!=VisualTileKind::Volume||!R.Resource.GetIndexCount())return;
                const auto A=V.Minimum(1);const auto Axis=Side/2;
                const auto Plane=(Axis==0?Origin.x:Origin.z)+((Side&1)?32:0);
                const auto Near=Axis==0?A.x:A.z,Along=Axis==0?A.z:A.x,Low=Axis==0?Origin.z:Origin.x;
                if((Plane==Near||Plane==Near+32)&&std::min(Along+32,Low+32)>std::max(Along,Low)){
                    Canonical.push_back({&R.Resource,{A.x,A.y,A.z},{}});
                    HasBridge|=V==VisualTileKey{2,0,-4,0};
                }
            };
            for(const auto&[V,R]:Render->VisualTiles)Add(V,R);
            for(const auto&[V,R]:Fine->Chunks)Add({V.X,V.Y,V.Z,0},R);
            if(Canonical.empty())continue;
            const HeightBoundaryResource Actual{&C.Resource,{Origin.x,Origin.y,Origin.z},{}};
            const auto Height=Take(CaptureHeightBoundary(std::span(&Actual,1),{},HeightKey,Origin.y,Side));
            const auto Volume=Take(CaptureHeightBoundary(Canonical,{},HeightKey,Origin.y,Side,{}, {},&Descriptor));
            Require(Height.Points.size()==Volume.Points.size(),"convergence canonical contact point count differs");
            for(std::size_t N=0;N<Height.Points.size();++N)
                Require(Height.Points[N].Position==Volume.Points[N].Position&&Height.Points[N].Normal==Volume.Points[N].Normal,
                    "convergence actual canonical position/normal differs");
            ++Interfaces;
            if(K==ExteriorRenderKey({1,-4,0},Descriptor,{})&&Side==1&&HasBridge){
                Require(!Height.Points.empty(),"convergence target/bridge parity did not contain an actual contour");
                TargetBridgeContact=true;trace::Event("TestConvergenceExactBridge",Height.Points.size(),Side,K.X,K.Y,K.Z);
            }
        }
    }
    Require(Heights&&Volumes&&Transitions&&Interfaces&&TargetBridgeContact,
        "convergence lacks its exact target-to-canonical-bridge contour/material interfaces");
}

void RegionalConvergenceFixture(bool HeightBatch=false,bool Wide=false,bool Sixteen=false) {
    const std::size_t OwnerLimit=Sixteen?16u:Wide?8u:4u;
#if defined(GARGANTUAN_WORK_TRACE)
    Require(trace::Recording(),"convergence requires an immediate bounded work trace");
    const auto Mode=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
    const auto TransactionTrace=std::getenv("GARGANTUAN_TERRAIN_CONVERGENCE_TRACE");
    Require(Mode&&std::string_view(Mode)=="Enabled"&&TransactionTrace&&std::string_view(TransactionTrace)=="1",
        "convergence requires Enabled and diagnostic transaction stamps");
    auto& Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
    // StimulusV2 moves the coupled shape/input one chunk toward the initially
    // refined neighborhood. The retained negative peer can then remain the
    // same selected key; no causal/publication assertion below is relaxed.
    constexpr ExteriorHeightKey TargetHeight{1,-4,0};
    constexpr VisualTileKey PhysicalInput{3,0,-4,0},Bridge{2,0,-4,0},FineSupport{3,-1,-4,0};
    VisualTileKey Target;
    std::uint64_t HoldAt{},PhysicalAdded{},PhysicalWitnessAt{},FarInsertedAt{},OldComplete{},ReleaseAt{},StableAt{},ChainComplete{};
    RenderMeshIdentity PhysicalMesh,OldLowerMesh;
    std::size_t PumpIterations{},OrdinaryClaims{},HeldOrdinaryClaims{},OrdinarySubmitted{},OrdinaryCompleted{},MaximumPlanJobs{};
    std::map<VisualTileKey,RenderMeshIdentity> OldDraws,ChainDraws;
    std::vector<RegionalConvergenceDelta> Deltas;
    {
        BootstrapSourceTestSchema();AssetService Assets;constexpr AssetId MaterialAsset{91,4};
        const auto Artifact=Take(EncodeAssetArtifact(ImportedMaterial{},AssetKind::Material));
        const auto Digest=AssetContentId::Hash(*Artifact).ToString();AssetRuntimeSnapshot Snapshot;
        Snapshot.CatalogJson="{\"Format\":\"GargantuanRuntimeAssets\",\"Version\":1,\"Assets\":[{\"AssetId\":\""+MaterialAsset.ToString()+
            "\",\"Reference\":\""+AssetReference::FromAssetId(MaterialAsset).Value+"\",\"Kind\":\"Material\",\"Name\":\"Convergence\",\"ContentId\":\""+Digest+
            "\",\"ContentRevision\":1,\"State\":\"Ready\",\"Dependencies\":[]}]}";
        Snapshot.Artifacts.push_back({"assets/artifacts/"+Digest+".gasset",Artifact});Assets.LoadRuntimeAssetSnapshot(Snapshot);
        const auto Palette=Take(TerrainMaterialPalette::Resolve(Assets,std::array{TerrainMaterialBinding{1,MaterialAsset},TerrainMaterialBinding{2,MaterialAsset}}));
        auto Def=Definition(RegionSourceKind::Procedural,"regional-convergence");Def.MaterialContract=Palette->GetContract().ToString();
        const auto Source=Take(RegionSource::Create(Def));
        const ExteriorHeightDefinition Descriptor{ExteriorHeightProvider::Procedural,"convergence-height-v2-stable-peer",-608,-608,608,608,1,48,.25,.125,0,1,{}};
        Take(Source->ConfigureExteriorHeight(Descriptor));Fixture Test(Source,std::make_shared<AuditProvider>(),Palette);
        Target=ExteriorRenderKey(TargetHeight,Descriptor,{});
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=Policy.MaterialBlending=true;Policy.SurfaceView=TerrainSurfaceView::HybridExterior;
        constexpr std::size_t MiB=1024u*1024u;
        Policy.ResidentGeometryBudget=192*MiB;Policy.TerrainResidentGeometryBudget=160*MiB;
        Policy.PreparedGeometryBudget=32*MiB;Policy.TerrainPreparedGeometryBudget=16*MiB;
        if(HeightBatch){
            Require(std::getenv("GARGANTUAN_TERRAIN_PLAN_BATCH")&&
                std::string_view(std::getenv("GARGANTUAN_TERRAIN_PLAN_BATCH"))=="Enabled","height batch control requires explicit opt-in");
            Policy.PreparedGeometryBudget=136*MiB;Policy.TerrainPreparedGeometryBudget=128*MiB;
        }
        if(Wide){Require(HeightBatch&&GetSourceVisualPreparationWidth()==OwnerLimit,"wide chain requires its explicit bounded owner mode");
            Policy.ResidentGeometryBudget=(Sixteen?832:448)*MiB;Policy.TerrainResidentGeometryBudget=(Sixteen?768:384)*MiB;}
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"convergence original mixed policy denied");
        for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z)Test.Areas.push_back(Area({X,0,Z}));
        auto Camera=VisualCamera();Camera.Position.x=-128;Camera.Position.y=80;
        const SpatialResidencyAudience Issuer{{12,1},4};
        std::optional<SourceGenerationRequest> Held;std::vector<std::uint8_t> HeldBytes;
        bool ArmHold{},Released{};
        struct OrdinaryWork {std::atomic_bool Done{};std::uint64_t Digest{};};
        auto Ordinary=std::make_shared<OrdinaryWork>();bool OrdinaryPending{},OfferOrdinary{};
        const std::array ExpectedOrdinary{RegionalConvergenceOrdinaryNumerical(0),RegionalConvergenceOrdinaryNumerical(1)};
        const auto Complete=[&]{const auto I=Test.Residency->GetInfo().Visual;
            if(HeightBatch){MaximumPlanJobs=std::max(MaximumPlanJobs,I.ExteriorPlanBuildJobs);
                Require(I.ExteriorPlanBuildJobs<=OwnerLimit&&I.Jobs>=I.ExteriorPlanBuildJobs&&
                    I.Bytes>=I.ExteriorPlanBuildJobs*GetSourceVisualWorkBudget(Policy.GetTerrainPreparedGeometryBudget()),
                    "height batch owner count or full retained allowance is incorrect");}
            return I.Exterior&&I.ExteriorAvailable&&I.Available&&I.CoverageRoots&&I.CoverageRoots==I.CoveredRoots&&
                I.ExteriorTargets&&I.ExteriorTargets==I.ExteriorReady&&I.ExteriorInterfaces&&I.ExteriorInterfaces==I.ExteriorInterfacesReady&&
                I.ExteriorFallbackDomains&&I.ExteriorFallbackDomains==I.ExteriorFallbackDomainsReady&&I.CollarTargets&&I.CollarTargets==I.CollarReady;};
        const auto CopyIdentities=[](const auto& Render){std::map<VisualTileKey,RenderMeshIdentity> Result;
            if(Render){Require(Render->VisualTiles.size()<=1024,"convergence renderer identity bound exceeded");
                for(const auto&[K,C]:Render->VisualTiles)Result.emplace(K,C.Resource.Mesh);}return Result;};
        const auto Pump=[&]{
            Require(++PumpIterations<=30000,"convergence exceeded its outer Pump-iteration safety ceiling");
            const auto Begin=trace::Now();const auto Before=CopyIdentities(Test.Runtime->CaptureRender());
            if(OrdinaryPending&&Ordinary->Done.load(std::memory_order_acquire)){
                Require(Ordinary->Digest==ExpectedOrdinary[OrdinarySubmitted&1],"ordinary finite numerical work digest differs");
                OrdinaryPending=false;++OrdinaryCompleted;
                trace::Event("TestConvergenceOrdinaryCollected",OrdinaryCompleted,PumpIterations);
            }
            if(OfferOrdinary&&!OrdinaryPending){
                Require(OrdinarySubmitted<30000,"ordinary convergence work exceeded its finite operation bound");
                const auto Sequence=++OrdinarySubmitted;Ordinary->Done.store(false,std::memory_order_relaxed);
                trace::Event("TestConvergenceOrdinarySubmitted",Sequence,PumpIterations);
                Test.Runtime->QueueSourceRead([Ordinary,Sequence]{
                    trace::Scope WorkTrace("TestConvergenceOrdinaryNumerical",Sequence,35*35*35);
                    Ordinary->Digest=RegionalConvergenceOrdinaryNumerical(unsigned(Sequence&1));
                    Ordinary->Done.store(true,std::memory_order_release);
                });
                OrdinaryPending=true;
            }
            Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(!FarInsertedAt){
                const auto Before=Test.Residency->GetInfo().Visual;
                if(Before.ExteriorContinuationTargets&&!Before.ExteriorPlanBuildJobs){
                    // Exactly the real unrelated-revision seam from the
                    // boundary control, now inside this SAME owner and scene.
                    Field Remote;auto Edit=Change(Remote,{4096,0,4096},{-1024,1});
                    Require(Source->GetRevision()==1&&Source->Install(Take(Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),
                        "convergence unrelated continuation override insertion rejected");
                    Require(Source->GetRevision()==2,"convergence far insertion did not advance the original source revision");
                    FarInsertedAt=trace::Now();OfferOrdinary=true;
                    trace::Event("TestConvergenceUnrelatedInserted",2,Before.ExteriorContinuationTargets,128,0,128);
                    Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
                    Require(Test.Residency->GetInfo().Visual.ExteriorContinuationTargets,
                        "convergence unrelated revision erased existing continuation intent");
                }
            }
            if(const auto Request=Test.TakeRequest(Issuer)){
                auto Bytes=RegionalConvergenceBytes(*Request,Descriptor);
                if(ArmHold&&!Held&&!Released&&!Request->Visual&&!Request->Exterior&&!Request->Level&&Request->Stride==1&&
                    Request->SamplesPerAxis==32&&Request->Bounds.Min==SamplePoint{96,0,-128}){
                    Held=*Request;HeldBytes=std::move(Bytes);HoldAt=trace::Now();
                    trace::Event("TestConvergenceCanonicalHeld",1,PumpIterations,PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z,HeldBytes.size());
                }else{
                    const auto Result=Test.Residency->Complete(Request->Token,Issuer,Bytes);
                    Require(Result.empty(),"ordinary convergence source completion was not accepted");
                    ++OrdinaryClaims;if(Held)++HeldOrdinaryClaims;
                }
            }
            if(Released&&!PhysicalWitnessAt){
                const auto Fine=Test.Runtime->CapturePhysicalRender();
                if(Fine)if(const auto At=Fine->Chunks.find({PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z});At!=Fine->Chunks.end()){
                    const auto Collar=CaptureVisualPhysicalCollar(*Fine,{});
                    if(Collar&&std::ranges::find(*Collar,FineSupport)!=Collar->end()&&std::ranges::find(*Collar,Bridge)!=Collar->end()){
                        PhysicalMesh=At->second.Resource.Mesh;Require(PhysicalMesh.IsValid(),"new physical canonical mesh is invalid");
                        PhysicalWitnessAt=trace::Now();trace::Event("TestConvergencePhysicalCollar",1,Collar->size(),
                            FineSupport.X,FineSupport.Y,FineSupport.Z);
                        trace::Event("TestConvergencePhysicalBridge",1,Collar->size(),Bridge.X,Bridge.Y,Bridge.Z);
                    }
                }
            }
            const auto After=CopyIdentities(Test.Runtime->CaptureRender());const auto End=trace::Now();
            if(ArmHold&&Before!=After){
                Require(Deltas.size()<512,"convergence renderer observation bound exceeded");
                // Copy IDs only: a transitive retained neighbor need not touch
                // Target directly. Never retain historical renderer resources.
                Deltas.push_back({Begin,End,Before,After});
            }
            const auto I=Test.Residency->GetInfo().Visual;
            Require(!I.Failures&&!I.CapacityLimited,"convergence source failed or exhausted unchanged limits");
        };
        Until([&]{Pump();return Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
        OldDraws=CopyIdentities(Test.Runtime->CaptureRender());
        Require(FarInsertedAt&&Source->GetRevision()==2&&!OldDraws.empty()&&OldDraws.contains(FineSupport),
            "initial complete view lacks the same-owner unrelated revision or actually published lower support");
        OldLowerMesh=OldDraws.at(FineSupport);
        {
            const auto OldFine=Test.Runtime->CapturePhysicalRender();
            Require(OldFine&&!OldFine->Chunks.contains({PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z}),
                "initial physical owner already contained the proposed missing canonical input");
        }
        OldComplete=trace::Now();trace::Event("TestConvergenceOldComplete",OldDraws.size(),PumpIterations);
        ArmHold=true;Test.Areas.push_back(Area({PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z}));
        PhysicalAdded=trace::Now();trace::Event("TestConvergencePhysicalDemand",1,PumpIterations,PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z);
        Until([&]{Pump();return bool(Held);});
        Require(!Test.Residency->Covers(Area({PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z})),
            "missing canonical numerical input granted physical coverage");
        // A finite membership excursion remains a stressor, not a claim that
        // global desired metadata is irrelevant to the target. The token must
        // survive it normally; no generation/deadline is renewed.
        const auto OriginalZ=Camera.Position.z;
        Camera.Position.z=OriginalZ+32;trace::Event("TestConvergenceMembershipExcursion",1,PumpIterations);
        for(unsigned N=0;N<32;++N){Pump();Require(!Test.Residency->Covers(Area({PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z})),"held canonical input became physically covered during excursion");}
        Camera.Position.z=OriginalZ;trace::Event("TestConvergenceMembershipExcursion",2,PumpIterations);
        for(unsigned N=0;N<32;++N){Pump();Require(!Test.Residency->Covers(Area({PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z})),"held canonical input became physically covered before release");}
        Require(HeldOrdinaryClaims,"held phase did not serve any real ordinary source work");
        Until([&]{Pump();const auto Result=Test.Residency->Complete(Held->Token,Issuer,HeldBytes);
            Require(Result.empty()||Result=="Busy","finite membership excursion invalidated the held canonical claim");
            if(!Result.empty())return false;
            ReleaseAt=trace::Now();trace::Event("TestConvergenceCanonicalReleased",1,PumpIterations,PhysicalInput.X,PhysicalInput.Y,PhysicalInput.Z);
            Held.reset();HeldBytes.clear();Released=true;return true;});
        StableAt=trace::Now();trace::Event("TestConvergenceDemandFrozen",1,PumpIterations);
        OfferOrdinary=true;
        Until([&]{Pump();return PhysicalWitnessAt&&Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
        ChainDraws=CopyIdentities(Test.Runtime->CaptureRender());
        ChainComplete=trace::Now();trace::Event("TestConvergenceComplete",1,PumpIterations,Target.X,Target.Y,Target.Z);
        OfferOrdinary=false;Until([&]{Pump();return !OrdinaryPending;});
        Require(OrdinarySubmitted&&OrdinarySubmitted==OrdinaryCompleted,"finite ordinary numerical owner did not drain");
        Require(ChainDraws.contains(Target)&&ChainDraws.contains(Bridge)&&ChainDraws.contains(FineSupport),
            "convergence omitted the actual exterior height, canonical bridge or lower fine branch");
        RegionalConvergenceExactInterfaces(Test,Descriptor);
        const SamplePoint Paint{0,15,0};const auto Original=Take(Test.Storage.Read(Paint));
        Require(Original.Density<0&&Original.Material==1,"convergence paint is not a resident baseline solid");
        Test.Edit(Paint,{Original.Density,2});
        Require(Source->GetDensityRelation(GetChunkKey(Paint))==SourceDensityRelation::Unchanged&&Source->GetRevision()==3,
            "convergence paint changed density provenance or failed authoritative revision");
        Until([&]{Pump();return Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
        Require(Take(Test.Storage.Read(Paint)).Material==2,"convergence paint failed durable material recovery");Test.Flush();
        Policy.SurfaceView=TerrainSurfaceView::Volume;Require(Test.Runtime->ConfigureVisuals(&Policy,2),"convergence mode retirement denied");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,2);Test.Step();
        const auto Retired=Test.Runtime->CaptureRender();
        Require(!Test.Residency->GetInfo().Visual.Exterior&&(!Retired||std::ranges::none_of(Retired->VisualTiles,
            [](const auto& V){return V.first.Kind==VisualTileKind::ExteriorHeight;})),"convergence height resources survived mode retirement");
        Policy.Enabled=false;
        Require(!Test.Runtime->ConfigureVisuals(&Policy,3),"live convergence scene allowed material capture reset");
        // Withdraw visual demand first, keeping the live material contract
        // until physical/collision and stopped optional preparation drain.
        Test.Residency->UpdateVisualDemand(Camera,640,360,nullptr,3);Test.Empty();
        Until([&]{Test.Step();return !Test.Residency->GetInfo().Visual.Jobs&&!Test.Runtime->HasVisualPreparation();});
        Require(Test.Runtime->ConfigureVisuals(&Policy,3),"drained convergence shutdown policy denied");
    } // Runtime/source/persistence workers joined; only now inspect raw entries.
    const auto Last=Trace.Used.load(std::memory_order_acquire);
    Require(Last<=Trace.Records.size(),"convergence trace overflow invalidates causal proof");
    Require(FarInsertedAt&&FarInsertedAt<OldComplete&&OldComplete<PhysicalAdded&&PhysicalAdded<HoldAt&&HoldAt<ReleaseAt&&
        ReleaseAt<=StableAt&&ReleaseAt<PhysicalWitnessAt&&PhysicalWitnessAt<ChainComplete&&PhysicalMesh.IsValid(),
        "convergence phase barriers are absent or unordered");
    // Root-owned diagnostic transaction schema is consumed below. No event
    // grants readiness or substitutes for the actual Before/After snapshots.
    struct Member {std::uint64_t Generation{},Version{},Flags{};bool PlanSeen{};};
    struct Cohort {
        std::uint64_t Queued{},Committed{},Epoch{},WantedCount{},StampCount{},ChangeCount{};
        std::map<VisualTileKey,Member> Members;std::map<VisualTileKey,std::uint64_t> Changes;
    };
    std::map<std::uint64_t,Cohort> Cohorts;
    struct BoundPlanSpan {const trace::Entry* Span{};const trace::Entry* Version{};};
    std::vector<BoundPlanSpan> PlanWorkers,CommonLayouts;
    std::map<std::uint64_t,const trace::Entry*> LatestPlanVersions;
    std::vector<const trace::Entry*> ProofScopes,ProofDecisions,FalsePairs,PairErrors,PositivePairs,ProofInstalls,ProofQueues,
        RetainedInstalls,PlanQueues,PlanInstalls,BuildInstalls,SourceResults,OrdinaryNumerical,
        Dispatches,Completions,Admitted,Ready,LocalVolumes,LocalVolumeGenerations,VolumePrepares,
        Claims,SupportTargets,SupportRefines,ContinuationOpportunities,ContinuationResults;
    unsigned OrdinaryTurns{},Excursions{},CompetingNumerical{};
    const auto Key=[](const trace::Entry& E){return VisualTileKey{E.X,E.Y,E.Z,std::uint8_t(E.Units&255),VisualTileKind((E.Units>>8)&255)};};
    for(auto N=First;N<Last;++N){const auto& E=Trace.Records[N];Require(E.Name,"unfinished convergence trace entry");
        const auto Name=std::string_view(E.Name);
        if(Name=="SourceConvergenceCohortQueued"){Require(Cohorts.size()<512,"convergence diagnostic cohort bound exceeded");
            auto& C=Cohorts[E.Id];Require(!C.Queued,"duplicate convergence cohort number");
            C.Queued=E.Start;C.Epoch=E.Related;C.WantedCount=E.Units;C.StampCount=std::uint64_t(E.Z);C.ChangeCount=std::uint64_t(E.Y);}
        if(Name=="SourceConvergenceCohortMember"){
            auto& C=Cohorts.at(E.Id);Require(C.Members.emplace(Key(E),Member{E.Related,0,E.Units}).second,"duplicate cohort member");}
        if(Name=="SourceConvergenceCohortPlan"){
            auto& C=Cohorts.at(E.Id);const auto At=C.Members.find(Key(E));
            Require(At!=C.Members.end()&&!At->second.PlanSeen,"cohort Plan lacks its exact preceding member or is duplicated");
            At->second.Version=E.Related;At->second.PlanSeen=true;
        }
        if(Name=="SourceConvergenceCohortChange")Require(Cohorts.at(E.Id).Changes.emplace(Key(E),E.Units).second,"duplicate cohort change");
        if(Name=="SourceConvergenceCohortCommitted"){
            auto& C=Cohorts.at(E.Id);Require(C.Epoch==E.Related&&C.Queued&&C.Queued<E.Start&&
                C.WantedCount==C.Members.size()&&C.StampCount==C.Members.size()&&C.ChangeCount==C.Changes.size()&&
                std::ranges::all_of(C.Members,[](const auto& V){return V.second.PlanSeen;}),
                "cohort commit epoch, original membership or change counts differ");C.Committed=E.Start;}
        if(Name=="SourceExteriorRetainedProof")ProofScopes.push_back(&E);
        if(Name=="SourceExteriorRetainedProofDecision")ProofDecisions.push_back(&E);
        // Record order on a joined worker disambiguates adjacent/tied clocks.
        // CommonLayout.Related is the PEER version, never the own version.
        if(Name=="SourceExteriorPlanVersion")LatestPlanVersions[E.Thread]=&E;
        if(Name=="SourceExteriorInterfacePlan")PlanWorkers.push_back({&E,LatestPlanVersions[E.Thread]});
        if(Name=="SourceExteriorCommonLayout")CommonLayouts.push_back({&E,LatestPlanVersions[E.Thread]});
        if(Name=="SourceExteriorRetainedPair"&&E.Units==0)FalsePairs.push_back(&E);
        if(Name=="SourceExteriorRetainedPairFailure")PairErrors.push_back(&E);
        if(Name=="SourceExteriorRetainedPair"&&E.Units==1)PositivePairs.push_back(&E);
        if(Name=="SourceConvergenceCertificateInstalled")ProofInstalls.push_back(&E);
        if(Name=="SourceExteriorRetainedProofQueued")ProofQueues.push_back(&E);
        if(Name=="SourceExteriorRetainedProofInstalled")RetainedInstalls.push_back(&E);
        if(Name=="SourceExteriorPlanQueued")PlanQueues.push_back(&E);
        if(Name=="SourceExteriorInterfacePlanned")PlanInstalls.push_back(&E);
        if(Name=="SourceExteriorInterfaceBuilt")BuildInstalls.push_back(&E);
        if(Name=="SourceHierarchySourceResult")SourceResults.push_back(&E);
        if(Name=="SourceDispatch")Dispatches.push_back(&E);
        if(Name=="SourceCompletion")Completions.push_back(&E);
        if(Name=="SourceResultAdmitted")Admitted.push_back(&E);
        if(Name=="SourceReady")Ready.push_back(&E);
        if(Name=="SourceConvergenceLocalVolume")LocalVolumes.push_back(&E);
        if(Name=="SourceConvergenceLocalVolumeGeneration")LocalVolumeGenerations.push_back(&E);
        if(Name=="SourceHierarchyPrepare")VolumePrepares.push_back(&E);
        if(Name=="SourceHierarchyGenerationClaim")Claims.push_back(&E);
        if(Name=="SourceExteriorBoundarySupportTarget")SupportTargets.push_back(&E);
        if(Name=="SourceExteriorBoundarySupportRefine")SupportRefines.push_back(&E);
        if(Name=="SourceExteriorBoundaryRecoveryOpportunity")ContinuationOpportunities.push_back(&E);
        if(Name=="SourceExteriorBoundaryRecoveryResult")ContinuationResults.push_back(&E);
        if(Name=="SourceExteriorRootPlanOrdinary"&&E.Start>=ReleaseAt&&E.Start<ChainComplete)++OrdinaryTurns;
        if(Name=="TestConvergenceMembershipExcursion")++Excursions;
        if(Name=="TestConvergenceOrdinaryNumerical"){
            OrdinaryNumerical.push_back(&E);
            if(E.Start>=ReleaseAt&&E.Start+E.Elapsed<ChainComplete)++CompetingNumerical;
        }
    }
    Require(Excursions==2&&OrdinaryTurns&&CompetingNumerical,"convergence omitted bounded membership churn or real competing ordinary numerical work");
    Require(std::ranges::any_of(OrdinaryNumerical,[&](auto W){return FarInsertedAt<=W->Start&&W->Start+W->Elapsed<OldComplete;}),
        "same-owner unrelated continuation phase lacked actual competing ordinary numerical work");
    const Cohort* Old{};
    for(const auto&[Id,C]:Cohorts)if(C.Committed&&C.Committed<OldComplete&&(!Old||Old->Committed<C.Committed))Old=&C;
    Require(Old&&Old->Members.contains(FineSupport)&&OldLowerMesh.IsValid(),"old complete cover lacks exact original lower support provenance");
    const auto OldLowerGeneration=Old->Members.at(FineSupport).Generation;
    const auto HasLowerKey=[&](const trace::Entry* E){return E->X==FineSupport.X&&E->Y==FineSupport.Y&&E->Z==FineSupport.Z;};
    bool UnrelatedContinuationProven{};
    for(const auto* T:SupportTargets)if(T->Thread==Main&&T->X==Bridge.X&&T->Y==Bridge.Y&&T->Z==Bridge.Z&&!T->Units&&T->Start<FarInsertedAt){
        const auto R=std::ranges::find_if(SupportRefines,[&](auto E){return E->Thread==Main&&E->Id==T->Id&&E<T&&
            E->Start<FarInsertedAt&&E->Units&&Key(*E).Contains(FineSupport);});
        if(R==SupportRefines.end())continue;
        const auto OldTarget=std::ranges::find_if(Old->Members,[&](const auto& V){return V.first.Kind==VisualTileKind::ExteriorHeight&&
            V.first.X==Bridge.X&&V.first.Z==Bridge.Z&&!V.first.Level&&V.second.Generation==T->Id;});
        if(OldTarget==Old->Members.end())continue;
        const bool AcceptedLower=std::ranges::any_of(Claims,[&](auto E){return E->Id==OldLowerGeneration&&HasLowerKey(E)&&
            !(E->Related>>32)&&!(E->Units&255)&&(*R)->Start<E->Start&&E->Start<OldComplete;})&&
            std::ranges::any_of(SourceResults,[&](auto E){return E->Id==OldLowerGeneration&&HasLowerKey(E)&&(*R)->Start<E->Start&&E->Start<OldComplete;});
        if(!AcceptedLower)continue;
        for(const auto* Result:ContinuationResults)if(Result->Id==T->Id&&(Result->Units&1)&&Result->Related&&
            FarInsertedAt<Result->Start&&Result->Start<OldComplete&&OldTarget->second.Version==Result->Related){
            const bool Queued=std::ranges::any_of(PlanQueues,[&](auto Q){return Q->Id==T->Id&&Q->Related==Result->Related&&
                FarInsertedAt<Q->Start&&Q->Start<=Result->Start&&std::ranges::any_of(ContinuationOpportunities,[&](auto E){
                    return E->Id==T->Id&&FarInsertedAt<E->Start&&E->Start<=Q->Start;});});
            const bool Installed=std::ranges::any_of(PlanInstalls,[&](auto E){return E->Id==T->Id&&E->Related==Result->Related&&
                Result->Start<E->Start&&E->Start<OldComplete;});
            UnrelatedContinuationProven|=Queued&&Installed;
        }
    }
    Require(UnrelatedContinuationProven,"same owner did not preserve and install the exact continuation generation/version across its unrelated revision");
    const auto IsPhysicalInput=[&](const trace::Entry* E){return E->X==PhysicalInput.X&&E->Y==PhysicalInput.Y&&E->Z==PhysicalInput.Z;};
    const trace::Entry* HeldDispatch{};
    for(const auto* D:Dispatches)if(IsPhysicalInput(D)&&PhysicalAdded<D->Start&&D->Start<HoldAt&&
        (!HeldDispatch||HeldDispatch->Start<D->Start))HeldDispatch=D;
    Require(HeldDispatch,"held canonical request has no exact physical SourceDispatch");
    const trace::Entry* PhysicalReady{};
    for(const auto* E:Ready)if(E->Id==HeldDispatch->Id&&IsPhysicalInput(E)&&ReleaseAt<E->Start&&E->Start<PhysicalWitnessAt&&
        (!PhysicalReady||E->Start<PhysicalReady->Start))PhysicalReady=E;
    Require(std::ranges::any_of(Completions,[&](auto C){return C->Id==HeldDispatch->Id&&IsPhysicalInput(C)&&
        HoldAt<C->Start&&C->Start+C->Elapsed<=ReleaseAt&&C->Units==32*32*32*6;})&&
        std::ranges::any_of(Admitted,[&](auto E){return E->Id==HeldDispatch->Id&&IsPhysicalInput(E)&&ReleaseAt<E->Start&&E->Start<PhysicalWitnessAt;})&&
        PhysicalReady,
        "held canonical claim did not join accepted native completion/admission/readiness before actual physical mesh");
    const Cohort* Final{};
    for(const auto&[Id,C]:Cohorts)if(C.Committed&&C.Committed<ChainComplete&&(!Final||Final->Committed<C.Committed))Final=&C;
    Require(Final&&Final->Committed>PhysicalWitnessAt&&Final->Members.contains(Target)&&Final->Members.contains(Bridge)&&
        Final->Members.contains(FineSupport),"final complete cover did not join both typed physical-collar branches");
    const auto& FinalLower=Final->Members.at(FineSupport);
    Require(FinalLower.Generation==OldLowerGeneration,"final lower resource borrowed a newly claimed generation as initial support reuse");
    const bool LowerNumerical=UnrelatedContinuationProven;
    const bool LowerRetained=OldLowerMesh==ChainDraws.at(FineSupport);
    const bool LowerPrepared=std::ranges::any_of(VolumePrepares,[&](auto E){return E->Id==FinalLower.Generation&&HasLowerKey(E)&&
        E->Start>PhysicalAdded&&E->Start+E->Elapsed<Final->Committed;});
    const bool LowerPublished=std::ranges::any_of(Cohorts,[&](const auto& V){const auto& C=V.second;const auto At=C.Members.find(FineSupport);
        if(!C.Committed||C.Committed<=PhysicalAdded||C.Committed>Final->Committed||At==C.Members.end()||At->second.Generation!=FinalLower.Generation||
            !C.Changes.contains(FineSupport)||!(C.Changes.at(FineSupport)&(3ull<<16)))return false;
        return std::ranges::any_of(Deltas,[&](const auto& D){return D.Begin<=C.Committed&&C.Committed<=D.End&&D.After.contains(FineSupport)&&
            D.After.at(FineSupport)==ChainDraws.at(FineSupport)&&(!D.Before.contains(FineSupport)||D.Before.at(FineSupport)!=D.After.at(FineSupport))&&
            std::ranges::count_if(Cohorts,[&](const auto& V){return V.second.Committed&&D.Begin<=V.second.Committed&&V.second.Committed<=D.End;})==1;});});
    const bool LowerCurrent=LowerRetained||(LowerPrepared&&LowerPublished);
    // Proof workers are not nested. A preceding scope end between a row
    // and this scope fences adjacent jobs even if their clocks tie.
    const auto InsideProof=[&](const trace::Entry* P,const trace::Entry* W){return P->Thread==W->Thread&&P<W&&
        W->Start<=P->Start&&P->Start<=W->Start+W->Elapsed&&
        std::ranges::none_of(ProofScopes,[&](auto Previous){return Previous->Thread==W->Thread&&P<Previous&&Previous<W;});};
    bool Proven{};std::uint64_t ProvenCohort{},ProvenVersion{},ProvenGeneration{};
    std::array<std::size_t,7> EvidenceCounts{};
    for(const auto&[Id,C]:Cohorts){
        if(!C.Committed||C.Committed<PhysicalWitnessAt||C.Committed>ChainComplete)continue;
        const auto T=C.Members.find(Target),B=C.Members.find(Bridge);
        if(T==C.Members.end()||B==C.Members.end()||!T->second.Generation||!T->second.Version||
            Final->Members.at(Target).Generation!=T->second.Generation||Final->Members.at(Target).Version!=T->second.Version||
            Final->Members.at(Bridge).Generation!=B->second.Generation)continue;
        ++EvidenceCounts[0];
        if(!std::ranges::any_of(OrdinaryNumerical,[&](auto W){return W->Elapsed&&W->Start>=ReleaseAt&&W->Start+W->Elapsed<C.Committed;}))continue;
        const auto FinalVersion=T->second.Version,TargetGeneration=T->second.Generation;
        const bool NewBridgeInput=std::ranges::any_of(Claims,[&](auto E){return E->Id==B->second.Generation&&E->X==Bridge.X&&E->Y==Bridge.Y&&
            E->Z==Bridge.Z&&!(E->Related>>32)&&!(E->Units&255)&&PhysicalAdded<E->Start&&E->Start<C.Queued&&
            std::ranges::any_of(SourceResults,[&](auto S){return S->Id==E->Id&&S->X==Bridge.X&&S->Y==Bridge.Y&&S->Z==Bridge.Z&&E->Start<S->Start&&S->Start<C.Queued;});});
        if(!NewBridgeInput)continue;
        // H2 owns the installed canonical V3 input. Fine4 does not directly
        // feed H2: it independently requires V3 AND Lower4 through its actual
        // contour collar. The exact converted H2/V3 seam is checked above.
        const bool CapturedBridge=std::ranges::any_of(LocalVolumes,[&](auto P){return P->Id==TargetGeneration&&P->Related==FinalVersion&&
            Key(*P)==Bridge&&PhysicalReady->Start<P->Start&&P->Start<C.Queued&&
            std::ranges::any_of(LocalVolumeGenerations,[&](auto G){return G->Id==B->second.Generation&&G->Related==FinalVersion&&
                Key(*G)==Bridge&&P->Start<=G->Start&&G->Start<C.Queued;});});
        if(!CapturedBridge)continue;
        ++EvidenceCounts[1];
        // Test-only posthoc graph. Count before filtering; overflow fails,
        // never truncates a potentially essential contact. No runtime graph.
        struct CertificateNode {VisualTileKey Key;Member Value;BoundPlanSpan Worker;
            const trace::Entry* Installed{};bool Fresh{};};
        std::array<CertificateNode,64> Nodes{};std::array<std::uint64_t,64> Edges{};std::size_t NodeCount{};
        const auto Matches=[](const trace::Entry* E,const CertificateNode& N){return E->Id==N.Value.Generation&&
            E->Related==N.Value.Version&&E->X==N.Key.X&&E->Y==N.Key.Y&&E->Z==N.Key.Z;};
        for(const auto&[K,Flags]:C.Changes){
            const auto M=C.Members.find(K);
            if(K.Kind!=VisualTileKind::ExteriorHeight||M==C.Members.end()||(M->second.Flags&(1ull<<16)))continue;
            Require(NodeCount<Nodes.size(),"convergence changed height certificate graph exceeds 64 nodes");
            auto& N=Nodes[NodeCount++];N.Key=K;N.Value=M->second;
            const auto FinalMember=Final->Members.find(K);
            if(!(N.Value.Flags&(1ull<<18))||!N.Value.Version||!ChainDraws.contains(K)||FinalMember==Final->Members.end()||
                FinalMember->second.Generation!=N.Value.Generation||FinalMember->second.Version!=N.Value.Version)continue;
            for(const auto* E:PlanInstalls)if(Matches(E,N)&&PhysicalReady->Start<E->Start&&E->Start<C.Queued){
                Require(!N.Installed,"ambiguous installed own Plan version in certificate graph");N.Installed=E;}
            if(!N.Installed)continue;
            for(const auto& W:PlanWorkers)if(W.Version&&Matches(W.Version,N)&&W.Span->Id==N.Value.Generation&&
                W.Span->Thread==W.Version->Thread&&W.Version<W.Span&&PhysicalReady->Start<W.Span->Start&&
                W.Span->Start+W.Span->Elapsed<N.Installed->Start){
                Require(!N.Worker.Span,"ambiguous full Plan worker for certificate graph");N.Worker=W;}
            N.Fresh=N.Worker.Span&&std::ranges::any_of(PlanQueues,[&](auto Q){return Matches(Q,N)&&
                PhysicalReady->Start<Q->Start&&Q->Start<N.Installed->Start;})&&
                std::ranges::any_of(BuildInstalls,[&](auto E){return Matches(E,N)&&N.Installed->Start<=E->Start&&E->Start<C.Queued;});
        }
        const auto NodeAt=[&](const VisualTileKey& K){for(std::size_t N=0;N<NodeCount;++N)if(Nodes[N].Key==K)return N;return NodeCount;};
        // A queue is logged after submission. Bind the latest queue before
        // its collector to its enclosing Main decision, not worker>=queue.
        const auto InstalledProof=[&](const trace::Entry* W,const CertificateNode& N){
            if(!Matches(W,N))return false;
            for(const auto* I:RetainedInstalls)if(Matches(I,N)&&W->Start+W->Elapsed<I->Start&&I->Start<C.Queued){
                const trace::Entry* Q{};
                for(const auto* E:ProofQueues)if(Matches(E,N)&&E<I&&(!Q||Q<E))Q=E;
                if(!Q||Q->Start<=PhysicalReady->Start)continue;
                if(std::ranges::any_of(ProofDecisions,[&](auto D){return Matches(D,N)&&D->Thread==Q->Thread&&
                    D->Start<=Q->Start&&Q->Start<=D->Start+D->Elapsed&&D->Start<=W->Start;}))return true;
            }return false;
        };
        const auto AddEdge=[&](std::size_t A,std::size_t B){if(A==B||!Nodes[A].Fresh||!Nodes[B].Fresh||
            !SourceVisualHeightTouches(Nodes[A].Key,Nodes[B].Key))return;
            Edges[A]|=1ull<<B;Edges[B]|=1ull<<A;};
        for(std::size_t A=0;A<NodeCount;++A)if(Nodes[A].Fresh){const auto& N=Nodes[A];
            // Inference from ORIGINAL control flow: any false/error layout
            // exits before this exact version can successfully install. This
            // is refreshed compatibility, not an avoided rebuild/flags31 claim.
            for(const auto& L:CommonLayouts)if(L.Version==N.Worker.Version&&L.Span->Thread==N.Worker.Span->Thread&&
                N.Worker.Version<L.Span&&L.Span<N.Worker.Span&&L.Span->Id==N.Value.Generation&&
                N.Worker.Span->Start<=L.Span->Start&&L.Span->Start+L.Span->Elapsed<=N.Worker.Span->Start+N.Worker.Span->Elapsed)
                for(std::size_t Bn=0;Bn<NodeCount;++Bn)if(Nodes[Bn].Value.Version==L.Span->Related&&
                    Nodes[Bn].Key.X==L.Span->X&&Nodes[Bn].Key.Y==L.Span->Y&&Nodes[Bn].Key.Z==L.Span->Z)AddEdge(A,Bn);
            for(const auto* W:ProofScopes)if(InstalledProof(W,N))
                for(const auto* P:PositivePairs)if(P->Id==N.Value.Version&&InsideProof(P,W))
                    for(std::size_t Bn=0;Bn<NodeCount;++Bn)if(Nodes[Bn].Value.Version==P->Related&&
                        Nodes[Bn].Key.X==P->X&&Nodes[Bn].Key.Y==P->Y&&Nodes[Bn].Key.Z==P->Z)AddEdge(A,Bn);
        }
        const auto TargetNode=NodeAt(Target);std::uint64_t Reached{};
        if(TargetNode<NodeCount&&Nodes[TargetNode].Fresh)Reached=1ull<<TargetNode;
        for(std::size_t Round=0;Round<NodeCount;++Round){auto Next=Reached;
            for(std::size_t N=0;N<NodeCount;++N)if(Reached&(1ull<<N))Next|=Edges[N];
            if(Next==Reached)break;Reached=Next;}
        const bool FreshProof=TargetNode<NodeCount&&Edges[TargetNode];
        const bool FreshPlan=TargetNode<NodeCount&&Nodes[TargetNode].Fresh;
        const bool FreshBuild=FreshPlan;
        EvidenceCounts[2]+=FreshProof;EvidenceCounts[3]+=FreshPlan;
        EvidenceCounts[4]+=FreshBuild;EvidenceCounts[5]+=LowerNumerical&&LowerCurrent;
        if(!FreshProof||!FreshPlan||!FreshBuild||!LowerNumerical||!LowerCurrent)continue;
        for(const auto* F:FalsePairs){
            if(F->Start<ReleaseAt||F->Start>C.Queued)continue;
            const auto Worker=std::ranges::find_if(ProofScopes,[&](auto W){return W->Related==F->Id&&
                InsideProof(F,W);});
            if(Worker==ProofScopes.end())continue;
            std::size_t NegativeOwner=NodeCount;
            for(std::size_t N=0;N<NodeCount;++N)if((Reached&(1ull<<N))&&Matches(*Worker,Nodes[N]))NegativeOwner=N;
            if(NegativeOwner==NodeCount||!InstalledProof(*Worker,Nodes[NegativeOwner]))continue;
            if(std::ranges::any_of(PairErrors,[&](auto E){return E->Id==F->Id&&E->Related==F->Related&&E->X==F->X&&E->Y==F->Y&&E->Z==F->Z&&
                InsideProof(E,*Worker);}))continue;
            for(const auto&[OldKey,OldMesh]:OldDraws){
                if(OldKey.Kind!=VisualTileKind::ExteriorHeight||OldKey.X!=F->X||OldKey.Y!=F->Y||OldKey.Z!=F->Z)continue;
                const auto NewPeer=NodeAt(OldKey);
                if(NewPeer==NodeCount||!(Reached&(1ull<<NewPeer))||!(Edges[NegativeOwner]&(1ull<<NewPeer))||
                    Nodes[NewPeer].Value.Version==F->Related||!SourceVisualHeightTouches(Nodes[NegativeOwner].Key,OldKey))continue;
                const Cohort* LastOld{};
                for(const auto&[OldId,Old]:Cohorts)if(Old.Committed&&Old.Committed<OldComplete&&Old.Members.contains(OldKey)&&
                    (!LastOld||LastOld->Committed<Old.Committed))LastOld=&Old;
                if(!LastOld||LastOld->Members.at(OldKey).Version!=F->Related||!C.Changes.contains(OldKey)||!C.Changes.contains(Target))continue;
                for(const auto& D:Deltas){
                    if(!(D.Begin<=C.Committed&&C.Committed<=D.End)||!D.After.contains(Target)||!D.After.contains(Bridge)||
                        D.After.at(Target)!=ChainDraws.at(Target)||D.After.at(Bridge)!=ChainDraws.at(Bridge))continue;
                    if(std::ranges::count_if(Cohorts,[&](const auto& V){return V.second.Committed&&D.Begin<=V.second.Committed&&V.second.Committed<=D.End;})!=1)continue;
                    const auto Before=D.Before.find(OldKey),After=D.After.find(OldKey);
                    if(Before==D.Before.end()||Before->second!=OldMesh||(After!=D.After.end()&&After->second==OldMesh))continue;
                    if(After==D.After.end()||!ChainDraws.contains(OldKey)||ChainDraws.at(OldKey)!=After->second||
                        !C.Members.contains(OldKey)||!Final->Members.contains(OldKey)||
                        C.Members.at(OldKey).Generation!=Final->Members.at(OldKey).Generation||
                        C.Members.at(OldKey).Version!=Final->Members.at(OldKey).Version)continue;
                    if(D.Before.contains(Target)&&D.Before.at(Target)==D.After.at(Target))continue;
                    ++EvidenceCounts[6];
                    Proven=true;ProvenCohort=Id;ProvenVersion=FinalVersion;ProvenGeneration=TargetGeneration;
                }
            }
        }
    }
    std::cerr<<"[Terrain:RegionalConvergenceEvidence] UnrelatedContinuation="<<UnrelatedContinuationProven
        <<" InitialLowerGeneration="<<OldLowerGeneration<<" RetainedLowerMesh="<<LowerRetained
        <<" TargetBridgeCohorts="<<EvidenceCounts[0]
        <<" CapturedBridge="<<EvidenceCounts[1]<<" FreshCertificate="<<EvidenceCounts[2]
        <<" FreshPlan="<<EvidenceCounts[3]<<" FreshBuild="<<EvidenceCounts[4]
        <<" LowerBranch="<<EvidenceCounts[5]<<" AtomicReplacements="<<EvidenceCounts[6]<<'\n';
    Require(Proven,"complete coverage did not prove the typed canonical/collar/bridge/false-peer/certificate DAG and current final AND-join");
    if(HeightBatch){
        std::size_t Overlaps{},PartialDone{},CutOverlaps{},CutPartialDone{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];
            if(std::string_view(E.Name)=="SourceExteriorPlanOverlap"){++Overlaps;Require(E.Units>=2&&E.Units<=OwnerLimit,"height batch exceeds selected bounded owners");}
            if(std::string_view(E.Name)=="SourceExteriorPlanBatchWaiting"){
                Require(E.Id<=OwnerLimit&&E.Related<=E.Id&&E.Units==E.Id*16u*1024u*1024u,"waiting height batch lost a full reservation");
                PartialDone+=E.Related>0&&E.Related<E.Id;
            }
            if(std::string_view(E.Name)=="SourceExteriorCutOverlap"){
                ++CutOverlaps;Require(E.Related>=2&&E.Related<=OwnerLimit&&E.Units==16u*1024u*1024u,"derived cut exceeded selected owner/work bound");
            }
            if(std::string_view(E.Name)=="SourceExteriorCutBatchWaiting"){
                Require(E.Id>=2&&E.Id<=OwnerLimit&&E.Related<=E.Id&&E.Units==E.Id*16u*1024u*1024u,"derived cut batch released retained reservations");
                CutPartialDone+=E.Related>0&&E.Related<E.Id;
            }
        }
        Require(Overlaps&&MaximumPlanJobs>1&&PartialDone,"height batch control did not execute overlap and retained partial completion");
        if(Wide)Require(MaximumPlanJobs>4,"wide chain did not actually exercise more than four Plan owners");
        const auto*CollectionMode=std::getenv("GARGANTUAN_TERRAIN_COLLECTION_LIMIT");
        const auto*AdmissionMode=std::getenv("GARGANTUAN_TERRAIN_PLAN_ADMISSION_LIMIT");
        const auto AdmissionLimit=GetSourceVisualPlanAdmissionLimit(AdmissionMode?std::string_view(AdmissionMode):std::string_view{});
        std::size_t AdmissionWindows{},FilledWindows{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];if(std::string_view(E.Name)!="SourceExteriorPlanAdmissionWindow")continue;
            Require(E.Id==AdmissionLimit&&E.Related<=AdmissionLimit&&E.Related<=std::uint64_t(E.X)&&E.X>0&&E.Units<=256,
                "Plan admission window exceeded selected capacity or discovery bounds");
            ++AdmissionWindows;FilledWindows+=E.Related==AdmissionLimit;
        }
        Require(AdmissionWindows,"no actual Plan admission window was exercised");
        if(Wide&&AdmissionLimit==4)Require(FilledWindows,"four-admission profile never filled its selected actual window");
        std::cout<<"[Terrain:PlanAdmissionService] Limit="<<AdmissionLimit<<" Windows="<<AdmissionWindows<<" Filled="<<FilledWindows<<" PASS\n";
        const auto CollectionLimit=GetSourceVisualCollectionLimit(CollectionMode?std::string_view(CollectionMode):std::string_view{});
        std::vector<const trace::Entry*>CollectionEvents;
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
            if(Name=="SourceExteriorCollectionWave"||Name=="SourceExteriorPlanQueued")CollectionEvents.push_back(&E);}
        std::ranges::sort(CollectionEvents,{},[](const auto*E){return E->Start;});
        bool Draining{};std::size_t DeferredWaves{};
        for(const auto*E:CollectionEvents){
            if(std::string_view(E->Name)=="SourceExteriorCollectionWave"){
                Require(E->Id==CollectionLimit&&E->Related&&E->Related<=CollectionLimit&&E->X>=0&&E->X<=16,
                    "typed collection exceeded its bounded owner service or lost retained ownership");
                Draining=E->X>0;DeferredWaves+=Draining;
            }else Require(!Draining,"a new Plan was admitted before the retained typed collection wave drained");
        }
        if(Wide&&CollectionLimit==4)Require(DeferredWaves,"collection control did not exercise retained terminal owners across Steps");
        std::cout<<"[Terrain:CollectionService] Limit="<<CollectionLimit<<" DeferredWaves="<<DeferredWaves<<" NoPrematurePlanRefill=PASS\n";
        std::cout<<"[Terrain:ExteriorPlanBatch] Overlaps="<<Overlaps<<" MaximumOwners="<<MaximumPlanJobs<<" PartialDoneWaits="<<PartialDone<<" OriginalConnectedChain=PASS\n";
        const auto*CutMode=std::getenv("GARGANTUAN_TERRAIN_CUT_BATCH");
        if(CutMode&&std::string_view(CutMode)=="Enabled"){
            Require(CutOverlaps,"enabled derived-cut control did not execute actual co-service");
            std::cout<<"[Terrain:ExteriorCutBatch] Overlaps="<<CutOverlaps<<" PartialDoneWaits="<<CutPartialDone<<" BoundsAndOriginalConnectedChain=PASS\n";
        }
    }
    Require(Last<Trace.Records.size(),"convergence lacks bounded space for its final causal marker");
    trace::Event("TestConvergenceChainProved",ProvenCohort,ProvenGeneration,Target.X,Target.Y,Target.Z,ProvenVersion);
    std::cout<<"[Terrain:RegionalConvergence] SameOwnerChain=1 PumpIterations="<<PumpIterations
        <<" OrdinaryClaims="<<OrdinaryClaims<<" HeldOrdinaryClaims="<<HeldOrdinaryClaims
        <<" OrdinaryNumerical="<<OrdinaryCompleted<<'/'<<OrdinarySubmitted
        <<" same-owner unrelated continuation and original exact interfaces/collision/paint/retirement scenario PASS; unrelated collector immunity/general primitive fairness remain UNQUALIFIED\n";
#else
    throw std::runtime_error("regional convergence requires optional work tracing");
#endif
}
