// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Included after the existing real source-residency Fixture/helpers. This is
// a cold matched-source owner, never restoration of Actual108's lost state.
void GroundworkConvergenceFixture(const std::filesystem::path& SnapshotRoot,bool ObserveSettling=false,bool WarmTravel=false) {
#if defined(GARGANTUAN_WORK_TRACE)
    Require(trace::Recording(),"Groundwork convergence requires immediate bounded work tracing");
    const auto Mode=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
    const auto CohortTrace=std::getenv("GARGANTUAN_TERRAIN_CONVERGENCE_TRACE");
    Require(Mode&&std::string_view(Mode)=="Enabled"&&(!CohortTrace||std::string_view(CohortTrace)!="1"),
        "Groundwork convergence requires Enabled with full cohort-member dumps OFF");
    auto& Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire);
    // Verify/compile the ten immutable actual modules BEFORE constructing any
    // Compute pool or starting the stationary demand clock.
    const auto*NumericalValue=std::getenv("GARGANTUAN_GROUNDWORK_NUMERICAL_SOURCE");
    const auto Numerical=NumericalValue?std::string_view(NumericalValue):std::string_view("Frozen");
    Require(Numerical=="Frozen"||Numerical=="Production"||Numerical=="Optimized","unsupported exact numerical source profile");
    auto Program=gargantuan::terrain::test::BuildActualConvergenceProgram(SnapshotRoot,Numerical!="Frozen",Numerical=="Optimized");
    const auto ProgramIdentity=Program.Identity;
    SourceResidencyInfo FinalState{};gargantuan::terrain::test::GroundworkConvergenceProducerStats ProducerStats;
    bool Passed{},Drained{},CriterionRecorded{},LateSettled{};std::exception_ptr Failure;std::size_t Iterations{},FullInfoQueries{},HeightDraws{},VolumeDraws{};
    double StationarySeconds{};
    {
        BootstrapSourceTestSchema();AssetService Assets;constexpr AssetId NeutralMaterial{91,7};
        const auto Artifact=Take(EncodeAssetArtifact(ImportedMaterial{},AssetKind::Material));
        const auto Digest=AssetContentId::Hash(*Artifact).ToString();AssetRuntimeSnapshot Snapshot;
        Snapshot.CatalogJson="{\"Format\":\"GargantuanRuntimeAssets\",\"Version\":1,\"Assets\":[{\"AssetId\":\""+NeutralMaterial.ToString()+
            "\",\"Reference\":\""+AssetReference::FromAssetId(NeutralMaterial).Value+"\",\"Kind\":\"Material\",\"Name\":\"Groundwork geometry fixture\",\"ContentId\":\""+Digest+
            "\",\"ContentRevision\":1,\"State\":\"Ready\",\"Dependencies\":[]}]}";
        Snapshot.Artifacts.push_back({"assets/artifacts/"+Digest+".gasset",Artifact});Assets.LoadRuntimeAssetSnapshot(Snapshot);
        std::array<TerrainMaterialBinding,8> Bindings;
        for(std::size_t N=0;N<Bindings.size();++N)Bindings[N]={MaterialId(N+1),NeutralMaterial};
        const auto Palette=Take(TerrainMaterialPalette::Resolve(Assets,Bindings));
        // Neutral appearance is an explicit test material contract. Numerical
        // material IDs1..8 (including subsurface mineral) remain intact;
        // historical binding equality is NOT claimed.
        RegionSourceDefinition Definition{RegionSourceKind::Procedural,{},"GroundworkTerrain",
            "GWI1-GlobalGeography1-32mRegions-1mSamples","871904","Y=-16:64;SixByteSamplesV1",Palette->GetContract().ToString()};
        const auto Source=Take(RegionSource::Create(Definition));
        const ExteriorHeightDefinition Descriptor{ExteriorHeightProvider::Procedural,"GWI1-ExteriorSurfaceLayers2",
            -32768,-32768,32768,32768,1,48,44,1.04,0,1,{}};
        Take(Source->ConfigureExteriorHeight(Descriptor));Fixture Test(Source,std::make_shared<AuditProvider>(),Palette);
        constexpr std::size_t MiB=1024u*1024u;
        WorldVisualPolicy Policy;Policy.Enabled=Policy.TerrainLod=Policy.BlockGridLod=Policy.MaterialBlending=Policy.HierarchicalTerrain=true;
        const auto*DistanceValue=std::getenv("GARGANTUAN_GROUNDWORK_DISTANCE");
        const auto RequestedDistance=DistanceValue?std::string_view(DistanceValue):std::string_view("512");
        Require(RequestedDistance=="512"||RequestedDistance=="1024","unsupported explicit Groundwork visual distance");
        const double Distance=RequestedDistance=="1024"?1024:512;
        Policy.SurfaceView=TerrainSurfaceView::HybridExterior;Policy.MaximumDistance=Distance;
        Policy.DetailedDistance=96;Policy.LodEnterDistance=128;Policy.LodExitDistance=96;
        Policy.TerrainSurfaceErrorPixels=Policy.BlockGridLodErrorPixels=4;
        const auto*ResourceValue=std::getenv("GARGANTUAN_GROUNDWORK_TERRAIN_MIB");
        const auto Resource=ResourceValue?std::string_view(ResourceValue):std::string_view("256");
        Require(Resource=="256"||Resource=="384"||Resource=="448"||Resource=="640"||Resource=="768","unsupported explicit Groundwork native resource profile");
        const std::size_t TerrainMiB=Resource=="768"?768:Resource=="640"?640:Resource=="448"?448:Resource=="384"?384:256;
        Policy.ResidentGeometryBudget=(TerrainMiB+64)*MiB;Policy.TerrainResidentGeometryBudget=TerrainMiB*MiB;
        Policy.PreparedGeometryBudget=136*MiB;Policy.TerrainPreparedGeometryBudget=128*MiB;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"Groundwork actual visual policy denied");
        RenderCameraInput Camera;
        Camera.Position={37.4601f,87.0653f,-2146.66f};
        const auto*PoseValue=std::getenv("GARGANTUAN_GROUNDWORK_POSE");
        const bool Journey203=PoseValue&&std::string_view(PoseValue)=="Journey203";
        const bool Journey204=PoseValue&&std::string_view(PoseValue)=="Journey204";
        const bool Journey206=PoseValue&&std::string_view(PoseValue)=="Journey206";
        const bool Ground209=PoseValue&&std::string_view(PoseValue)=="Ground209";
        if(Journey203)Camera.Position={37.1426f,87.7102f,-2141.48f};
        // Ordinary gameplay places its camera1.5m above the observed actor.
        // This remains a cold snapshot, not a reconstruction of travel history.
        if(Journey204)Camera.Position={36.7678f,88.4895f,-2141.06f};
        if(Journey206)Camera.Position={38.0309f,87.64f,-2144.87f};
        if(Ground209)Camera.Position={-101.201f,30.5132f,-96.6828f};
        const auto Pi=std::acos(-1.),Yaw=-3.74001*Pi/180,Pitch=(Ground209?-20:-59.95)*Pi/180;
        Camera.LookDirection={float(-std::sin(Yaw)*std::cos(Pitch)),float(std::sin(Pitch)),float(-std::cos(Yaw)*std::cos(Pitch))};
        Camera.UpDirection={0,1,0};Camera.VerticalFieldOfView=75;Camera.NearPlane=.1f;Camera.FarPlane=Distance;
        // Actual108 actor cell(1,2,-68): the saved script's two Interactive
        // windows. No analytic tiny Areas substitute. Automatic controller,
        // swept-motion and expired prefetch holders are outside this subset arm.
        Test.Areas={{{32,64,-2176},{63.99f,95.99f,-2144.01f}},{{0,0,-2208},{95.99f,31.99f,-2112.01f}}};
        if(Journey203||Journey204)Test.Areas={{{32,64,-2144},{63.99f,95.99f,-2112.01f}},{{0,0,-2176},{95.99f,31.99f,-2080.01f}}};
        if(Ground209)Test.Areas={{{-128,0,-128},{-96.01f,31.99f,-96.01f}},{{-160,0,-160},{-64.01f,31.99f,-64.01f}}};
        const SpatialResidencyAudience Issuer{{12,1},4};
        const auto PipelineDepth=GetSourceVisualClaimLimit();
        gargantuan::terrain::test::GroundworkConvergenceProducer Producer(*Test.Residency,std::move(Program),Issuer,PipelineDepth);
        const auto MainStep=[&](const WorldVisualPolicy* Active,std::uint64_t Revision){
            trace::Scope MainTrace("TestGroundworkMainStep",Iterations,Revision);
            Test.Persistence->Pump();Require(Test.Residency->SetDemand(Test.Areas),"Groundwork script-window demand denied");
            Test.Residency->Step();
            for(const auto& Receipt:Test.Runtime->Poll())if(!Test.Residency->Consume(Receipt))Test.Receipts[Receipt.Ticket]=Receipt;
            Test.Residency->UpdateVisualDemand(Camera,960,640,Active,Revision);
        };
        const auto Complete=[&](const SourceResidencyInfo& I){const auto& V=I.Visual;
            return V.Exterior&&V.ExteriorAvailable&&V.Available&&V.CoverageRoots&&V.CoverageRoots==V.CoveredRoots&&
                V.ExteriorTargets&&V.ExteriorTargets==V.ExteriorReady&&V.ExteriorInterfaces&&V.ExteriorInterfaces==V.ExteriorInterfacesReady&&
                V.ExteriorFallbackDomains&&V.ExteriorFallbackDomains==V.ExteriorFallbackDomainsReady&&V.CollarTargets&&V.CollarTargets==V.CollarReady&&
                !V.CollarUnavailable&&!V.CapacityLimited&&!V.PreparationUnsupported&&!V.Failures&&!I.Failed&&!I.Failures&&
                !I.DemandBudgetExceeded&&!I.Jobs&&!V.Jobs&&!Producer.CurrentSlots()&&
                std::ranges::all_of(Test.Areas,[&](const auto& A){return Test.Residency->Covers(A);});
        };
        constexpr std::array<VisualTileKey,7> Watched{{{3,0,-16,2,VisualTileKind::ExteriorHeight},
            {8,0,-32,1,VisualTileKind::ExteriorHeight},{6,0,-32,1,VisualTileKind::ExteriorHeight},
            {6,0,-31,1,VisualTileKind::ExteriorHeight},{7,0,-32,1,VisualTileKind::ExteriorHeight},
            {7,0,-31,1,VisualTileKind::ExteriorHeight},{2,0,-16,2,VisualTileKind::ExteriorHeight}}};
        std::array<RenderMeshIdentity,Watched.size()> LastDraws{};
        const auto Print=[&](const char* Phase,const SourceResidencyInfo& I){const auto& V=I.Visual;const auto& S=Producer.GetStats();
            std::cerr<<"[Terrain:GroundworkConvergence] Phase="<<Phase<<" Seconds="<<StationarySeconds<<" Iterations="<<Iterations<<" FullInfoQueries="<<FullInfoQueries
                <<" Required="<<I.Required<<" Requested="<<I.Requested<<" Generating="<<I.Generating<<" Loading="<<I.Loading
                <<" Admitting="<<I.Admitting<<" PhysicalReady="<<I.Ready<<" Retiring="<<I.Retiring<<" Failed="<<I.Failed<<" Failures="<<I.Failures
                <<" PreparedBytes="<<I.PreparedBytes<<" Jobs="<<I.Jobs<<" DemandBudgetExceeded="<<I.DemandBudgetExceeded
                <<" LastAdmission="<<int(I.LastAdmissionFailure)<<" VerifiedFine="<<I.VerifiedFineChunks<<" SupportFine="<<I.SupportFineChunks
                <<" VisualTargets="<<V.Targets<<" Leaves="<<V.Leaves<<" VisualReady="<<V.Ready<<" Empty="<<V.EmptyTargets
                <<" Roots="<<V.CoveredRoots<<'/'<<V.CoverageRoots<<" Height="<<V.ExteriorReady<<'/'<<V.ExteriorTargets
                <<" Interfaces="<<V.ExteriorInterfacesReady<<'/'<<V.ExteriorInterfaces<<" Domains="<<V.ExteriorFallbackDomainsReady<<'/'<<V.ExteriorFallbackDomains
                <<" Collar="<<V.CollarReady<<'/'<<V.CollarTargets<<" Cuts="<<V.ExteriorVolumeCutsCurrent<<'/'<<V.ExteriorVolumeCutTargets
                <<" Available="<<V.Available<<" ExteriorAvailable="<<V.ExteriorAvailable<<" Capacity="<<V.CapacityLimited
                <<" Unsupported="<<V.PreparationUnsupported<<" CollarUnavailable="<<V.CollarUnavailable<<" VisualFailures="<<V.Failures
                <<" VisualJobs="<<V.Jobs<<" VisualBytes="<<V.Bytes<<" PublicationJobs="<<V.PublicationJobs
                <<" PublicationDenials="<<V.PublicationDenials<<" Continuations="<<V.ExteriorContinuationTargets
                <<" NativeClaims="<<S.NativeClaims<<" Numerical="<<S.NumericalSubmissions<<" Completed="<<S.Completed<<" Stale="<<S.Stale
                <<" Busy="<<S.Busy<<" Retries="<<S.Retries<<" Air="<<S.AirClaims<<" Slots="<<Producer.CurrentSlots()
                <<" FieldPages="<<Test.Storage.GetStats().MaterializedPages<<" PhysicsBodies="<<Test.Runtime->GetPhysicsStage().GetBodyCount()<<'\n';
            // Seven IDs at the 1Hz/phase report boundary; no renderer resources
            // survive this call. These are coalesced observations, NOT proof
            // that only one atomic publication occurred between samples.
            const auto Render=Test.Runtime->CaptureRender();
            for(std::size_t N=0;N<Watched.size();++N){RenderMeshIdentity Next;
                if(Render)if(const auto At=Render->VisualTiles.find(Watched[N]);At!=Render->VisualTiles.end())Next=At->second.Resource.Mesh;
                if(Next!=LastDraws[N]){const auto& K=Watched[N];
                    std::cerr<<"[Terrain:GroundworkDrawObservation] Seconds="<<StationarySeconds<<" Kind="<<int(K.Kind)<<" Level="<<int(K.Level)
                        <<" Key="<<K.X<<','<<K.Y<<','<<K.Z<<" Before="<<LastDraws[N].Slot<<':'<<LastDraws[N].Generation<<':'<<int(LastDraws[N].Domain)
                        <<" After="<<Next.Slot<<':'<<Next.Generation<<':'<<int(Next.Domain)<<" Coalesced=1\n";
                    LastDraws[N]=Next;}
            }
        };
        std::cout<<"[Terrain:GroundworkConvergenceScope] ColdStationary="<<!WarmTravel<<" WarmScriptWindowTravel="<<WarmTravel<<" CriterionSeconds=60 CadenceMilliseconds=16"
            <<" ObservationSeconds="<<(ObserveSettling?180:60)<<" DiagnosticTail="<<ObserveSettling
            <<" ScriptWindowsOnly=1 AutomaticControllerAndSceneryAbsent=1 NeutralMaterialContract=1 VisualDistance="<<Distance<<" TerrainMiB="<<TerrainMiB
            <<" PipelineDepth="<<PipelineDepth<<" Pose="<<(Journey206?"Journey206EyeApproximation":Journey204?"Journey204EyeColdApproximation":Journey203?"Journey203ActorColdApproximation":"Actual108CameraCold")<<" Program="<<ProgramIdentity<<'\n';
        const auto WarmPrefix=[&]{if(!WarmTravel)return;
            // Separate actual-source warm stress arm. The original cold arm and
            // sixty-second terminal oracle are unchanged. There is no actor,
            // automatic/swept demand, scenery or restoration of historical state.
            const auto FinalCamera=Camera;const auto FinalAreas=Test.Areas;
            const auto SetPose=[&](glm::vec3 Actor){
                Camera.Position=Actor+glm::vec3(0,1.5f,0);
                const glm::ivec3 Cell(glm::floor(Actor/32.f));const auto X=Cell.x*32.f,Z=Cell.z*32.f,Y=Cell.y*32.f;
                Test.Areas={{{X,Y,Z},{X+31.99f,Y+31.99f,Z+31.99f}},{{X-32,0,Z-32},{X+63.99f,31.99f,Z+63.99f}}};
            };
            const auto PrefixStart=std::chrono::steady_clock::now();std::size_t PrefixSteps{};
            const auto Service=[&]{const auto Turn=std::chrono::steady_clock::now();++PrefixSteps;
                MainStep(&Policy,1);Producer.Step();std::this_thread::sleep_until(Turn+16ms);};
            SetPose({-101.326f,29.0916f,-97.9458f});
            const auto GroundPitch=-20*Pi/180;
            Camera.LookDirection={float(-std::sin(Yaw)*std::cos(GroundPitch)),float(std::sin(GroundPitch)),float(-std::cos(Yaw)*std::cos(GroundPitch))};
            const auto GroundDeadline=std::chrono::steady_clock::now()+60s;bool GroundReady{};
            auto NextGroundInfo=std::chrono::steady_clock::now();
            while(std::chrono::steady_clock::now()<GroundDeadline){Service();
                if(std::chrono::steady_clock::now()>=NextGroundInfo){++FullInfoQueries;
                    if(Complete(Test.Residency->GetInfo())){GroundReady=true;break;}
                    NextGroundInfo=std::chrono::steady_clock::now()+1s;}}
            Require(GroundReady,"warm native prefix failed its original complete-ground60s prerequisite");
            Camera.LookDirection=FinalCamera.LookDirection;
            const glm::vec3 Origin{-95.1357f,86.14f,-107.771f};
            const glm::vec3 Destination=FinalCamera.Position-glm::vec3(0,1.5f,0);
            const auto Metres=glm::length(glm::vec2(Destination.x-Origin.x,Destination.z-Origin.z));
            const auto Waypoints=std::size_t(std::ceil(Metres/8.f));const auto TravelDeadline=std::chrono::steady_clock::now()+300s;
            trace::Event("TestGroundworkWarmTravelStart",Waypoints,std::llround(Metres*1000));
            for(std::size_t N=0;N<=Waypoints;++N){
                SetPose(glm::mix(Origin,Destination,float(N)/float(Waypoints)));
                bool Covered{};
                while(std::chrono::steady_clock::now()<TravelDeadline){Service();
                    if(std::ranges::all_of(Test.Areas,[&](const auto&A){return Test.Residency->Covers(A);})){Covered=true;break;}}
                Require(Covered,"warm native script-window route exceeded its bounded300s traversal deadline");
            }
            Camera=FinalCamera;Test.Areas=FinalAreas;
            std::cout<<"[Terrain:GroundworkWarmPrefix] Metres="<<Metres<<" Waypoints="<<Waypoints<<" Steps="<<PrefixSteps
                <<" Seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-PrefixStart).count()
                <<" ScriptWindowsOnly=1 HistoricalReplay=0\n";
            trace::Event("TestGroundworkWarmTravelEnd",Waypoints,PrefixSteps);
        };
        const auto*DiagnosticValue=std::getenv("GARGANTUAN_GROUNDWORK_DIAGNOSTIC_SECONDS");
        Require(!DiagnosticValue||std::string_view(DiagnosticValue)=="180"||std::string_view(DiagnosticValue)=="300","invalid diagnostic observation bound");
        const auto DiagnosticLimit=DiagnosticValue&&std::string_view(DiagnosticValue)=="300"?300s:180s;
        auto Start=std::chrono::steady_clock::now(),Deadline=Start+(ObserveSettling?DiagnosticLimit:60s);auto NextReport=Start;
        try{
            WarmPrefix();Start=std::chrono::steady_clock::now();Deadline=Start+(ObserveSettling?DiagnosticLimit:60s);NextReport=Start;
            trace::Event("TestGroundworkStationaryStart",std::llround(Policy.MaximumDistance),Producer.GetStats().Workers,1,2,(Journey203||Journey204)?-67:-68);
            while(std::chrono::steady_clock::now()<Deadline){const auto Turn=std::chrono::steady_clock::now();++Iterations;
                MainStep(&Policy,1);Producer.Step();
                const auto Physical=Test.Residency->GetPhysicalInfo();
                Require(Physical.PreparedBytes<=SourceResidency::MaximumPreparedBytes,"Groundwork physical preparation exceeded its original reservation");
                StationarySeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-Start).count();
                const bool CriterionDue=ObserveSettling&&!CriterionRecorded&&StationarySeconds>=60;
                if(std::chrono::steady_clock::now()>=NextReport||CriterionDue){
                    // Full optional coverage validation is consequential work,
                    // not a cheap polling flag. Observe at1Hz; continue native
                    // service/producer and the cheap physical bound every turn.
                    FinalState=Test.Residency->GetInfo();++FullInfoQueries;
                    StationarySeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-Start).count();
                    Print("Service",FinalState);NextReport=std::chrono::steady_clock::now()+1s;
                    if(StationarySeconds<=60&&Complete(FinalState)){Passed=true;break;}
                    if(CriterionDue){
                        CriterionRecorded=true;Print("CriterionDeadlineFAIL",FinalState);
                        trace::Event("TestGroundworkCriterionDeadlineFailed",Iterations,FullInfoQueries,0,0,0,std::uint64_t(StationarySeconds*1000000));
                    }
                    if(ObserveSettling&&StationarySeconds>60&&Complete(FinalState)){
                        LateSettled=true;trace::Event("TestGroundworkLateSettledUnqualified",Iterations,FullInfoQueries,0,0,0,std::uint64_t(StationarySeconds*1000000));break;
                    }
                }
                std::this_thread::sleep_until(Turn+16ms); // cadence, never a readiness/order proof
            }
            if(!Passed){
                FinalState=Test.Residency->GetInfo();++FullInfoQueries;
                StationarySeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-Start).count();
                // A result first observed after60s never upgrades the original
                // criterion, even if the final diagnostic finds full cover.
                if(StationarySeconds<=60&&Complete(FinalState))Passed=true;
            }
            Print(Passed?"Complete":LateSettled?"LateCompleteUnqualified":"Deadline",FinalState);
            if(Passed||LateSettled){
                const auto Render=Test.Runtime->CaptureRender(),Fine=Test.Runtime->CapturePhysicalRender();
                Require(Render&&Fine&&!Fine->Chunks.empty()&&Test.Runtime->GetPhysicsStage().GetBodyCount(),"Groundwork complete cover lacks actual physical mesh/collision");
                for(const auto&[K,C]:Render->VisualTiles){Require(C.Resource.Mesh.IsValid(),"Groundwork publisher contains invalid draw identity");
                    if(K.Kind==VisualTileKind::ExteriorHeight){++HeightDraws;Require(bool(C.Resource.TerrainBlend),"Groundwork height lost typed material presentation");}
                    else ++VolumeDraws;}
                Require(HeightDraws&&VolumeDraws,"Groundwork complete cover lacks actual mixed geometry");
            }
        }catch(...){Failure=std::current_exception();Print("Exception",FinalState);}
        // Freeze the criterion verdict BEFORE cleanup. No cleanup completion
        // or extra source work can turn the failed 60-second arm into PASS.
        if(Failure)Passed=false;
        trace::Event("TestGroundworkStationaryVerdict",Passed,Iterations,0,0,0,std::uint64_t(StationarySeconds*1000000));
        Producer.Close();ProducerStats=Producer.GetStats();Require(!Producer.CurrentSlots()&&ProducerStats.Drained,"Groundwork Compute owner failed to close");
        Test.Residency->UpdateVisualDemand(Camera,960,640,nullptr,2);Test.Areas.clear();
        const auto CleanupDeadline=std::chrono::steady_clock::now()+30s;
        while(std::chrono::steady_clock::now()<CleanupDeadline){const auto Turn=std::chrono::steady_clock::now();
            MainStep(nullptr,2);const auto I=Test.Residency->GetInfo();
            if(!I.Ready&&!I.Retiring&&!I.Jobs&&!I.Visual.Jobs&&!I.PreparedBytes&&
                !Test.Storage.GetStats().MaterializedPages&&!Test.Runtime->NeedsPoll()&&!Test.Runtime->HasVisualPreparation()){
                Drained=true;break;}
            std::this_thread::sleep_until(Turn+16ms);
        }
        Require(Drained&&!Test.Runtime->GetPhysicsStage().GetBodyCount(),"Groundwork cancellation/physical/preparation owner did not drain");
    } // all source/runtime/Compute/persistence writers joined before trace inspection
    const auto Last=Trace.Used.load(std::memory_order_acquire);
    Require(Last<=Trace.Records.size(),"Groundwork trace overflow prevents typed owner evidence");
    std::size_t Queued{},Committed{},OldParentPlans{},TargetPlans{},ChildPlans{},WesternFalse{};
    std::vector<const trace::Entry*> PlanQueues;
    std::set<std::uint64_t> WesternVersions,ChildVersions;
    for(auto N=First;N<Last;++N){const auto& E=Trace.Records[N];Require(E.Name,"Groundwork trace has unfinished writer");const auto Name=std::string_view(E.Name);
        Queued+=Name=="SourceHierarchyPublicationQueued";Committed+=Name=="SourceHierarchyPublicationCommitted";
        if(Name=="SourceExteriorPlanQueued")PlanQueues.push_back(&E);
    }
    for(auto N=First;N<Last;++N){const auto& E=Trace.Records[N];if(std::string_view(E.Name)!="SourceExteriorInterfacePlanned")continue;
        const auto At=std::ranges::find_if(PlanQueues,[&](auto Q){return Q->Id==E.Id&&Q->Related==E.Related&&
            Q->X==E.X&&Q->Y==E.Y&&Q->Z==E.Z&&Q->Start<=E.Start;});
        if(At==PlanQueues.end())continue;const auto Level=(*At)->Units;
        if(Level==2&&E.X==3&&E.Y==0&&E.Z==-16)++OldParentPlans;
        if(Level==1&&E.X==8&&E.Y==0&&E.Z==-32)++TargetPlans;
        if(Level==1&&E.Y==0&&E.X>=6&&E.X<=7&&E.Z>=-32&&E.Z<=-31){++ChildPlans;ChildVersions.insert(E.Related);}
        if(Level==2&&E.X==2&&E.Y==0&&E.Z==-16)WesternVersions.insert(E.Related);
    }
    for(auto N=First;N<Last;++N){const auto& E=Trace.Records[N];if(std::string_view(E.Name)=="SourceExteriorRetainedPair"&&!E.Units&&
        ChildVersions.contains(E.Id)&&WesternVersions.contains(E.Related)&&E.X==2&&E.Y==0&&E.Z==-16)++WesternFalse;}
    std::cout<<"[Terrain:GroundworkConvergenceEvidence] QueuedCohorts="<<Queued<<" CommittedCohorts="<<Committed
        <<" OldParentPlanObservations="<<OldParentPlans<<" TargetPlanObservations="<<TargetPlans<<" FourChildPlanObservations="<<ChildPlans
        <<" WesternNegativeObservations="<<WesternFalse<<" Heights="<<HeightDraws<<" Volumes="<<VolumeDraws
        <<" Workers="<<ProducerStats.Workers<<" Claims="<<ProducerStats.NativeClaims<<" Completed="<<ProducerStats.Completed<<" MaxSlots="<<ProducerStats.MaxSlots
        <<" PeakCopiedBytes="<<ProducerStats.PeakCopiedBytes<<" PeakVmBytes="<<ProducerStats.PeakVmBytes
        <<" ComputeSeconds="<<ProducerStats.ComputeSeconds<<" QueueSeconds="<<ProducerStats.QueueSeconds
        <<" ReadyFullSeconds="<<ProducerStats.ReadyFullSeconds<<" ReadyFullIntervals="<<ProducerStats.ReadyFullIntervals<<" ReadySlotSeconds="<<ProducerStats.ReadySlotSeconds
        <<" Drained="<<Drained<<" ComputeDrained="<<ProducerStats.Drained
        <<" LateSettled="<<LateSettled<<" OriginalCriterionPassed="<<Passed
        <<" HistoricalReplay=0 GeometryChainObservationsAreNotQualification=1\n";
    if(Failure)std::rethrow_exception(Failure);
    Require(Passed,"real-GWI1 stationary cover did not converge within original 60-second criterion");
    Require(Committed,"Groundwork complete result lacks original native publication observations");
    std::cout<<"[Terrain:GroundworkConvergence] "<<(WarmTravel?"WarmScriptWindowSource":"ColdMatchedSource")
        <<" PASS Seconds="<<StationarySeconds<<"; managed gameplay remains unqualified\n";
#else
    static_cast<void>(SnapshotRoot);static_cast<void>(ObserveSettling);static_cast<void>(WarmTravel);throw std::runtime_error("Groundwork convergence requires optional work tracing");
#endif
}
