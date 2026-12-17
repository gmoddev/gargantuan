// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Included beside the existing real source-residency Fixture. No Terrain owner changes.
void SourceTerrainResourceEconomics(const std::filesystem::path& Output) {
    namespace Probe=gargantuan::terrain::test::materialprobe;
    BootstrapSourceTestSchema();
    constexpr ProjectId Project{{4,1,4,9}};
    const auto Dataset=GetTerrainDatasetId(Project);
    Archive Files;Field Author;
    for(std::int64_t Leaf=0;Leaf<3;++Leaf) {
        std::vector<SampleWrite> Writes;
        for(std::int64_t Z=0;Z<32;++Z)for(std::int64_t Y=0;Y<32;++Y)for(std::int64_t X=0;X<32;++X) {
            const auto Distance=std::sqrt(double((X-16)*(X-16)+(Y-16)*(Y-16)+(Z-16)*(Z-16)))-11.7;
            const auto Density=std::int16_t(std::clamp(std::llround(Distance*1200),-32767LL,32767LL));
            Writes.push_back({{Leaf*32+X,Y,Z},{Density,Density<0?1u:0u}});
        }
        const std::array Keys{ChunkKey{Leaf,0,0}};
        Take(Author.Commit(Take(Field::Prepare(Take(Author.Capture(Keys)),Writes))));
    }
    const auto Captured=Take(CaptureTerrain(Author,Project,Dataset));Files.Add(Captured);
    const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Captured.ManifestDigest}),Project,Dataset));
    const auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored),Manifest,Files.Reader()));
    Probe::Video Video;
    SDLRenderer Renderer(Vector2(Probe::Width,Probe::Height),SDLRendererOptions{.Offscreen=true,.DebugDevice=false});
    const auto Device=Renderer.GetDeviceInfo();
    std::cout<<"[Renderer:SourceTerrainEconomics] Adapter="<<Device.AdapterName<<" Backend="<<Renderer.GetDriverName()
        <<" DriverVersion="<<Device.DriverVersion<<" Synchronization=BoundedPair\n";
    Fixture Test(Source);
    std::filesystem::create_directories(Output);
    std::ofstream Csv(Output/"Frames.csv");
    Csv<<"Phase,Frame,Settled,Quiet,StepMs,DrawAndPairWaitMs,TotalMs,UploadedBytes,StagingBytes,VertexBytes,IndexBytes,SourcePreparedBytes,ResidentPages,Ready,Retiring,MeshCreates,MeshRemoves\n";
    std::shared_ptr<const RenderState> Previous;
    RenderPublicationId Id{};std::size_t DrawnFrames{},EditCount{};EditTicket BurstTicket{};
    auto Configuration=Probe::Frame(false);
    std::vector<RenderPublicationPtr> Replay;
    struct PhaseEnd {std::string Name;std::size_t Publication;RenderFrameState Frame;std::shared_ptr<const RenderState> State;};
    std::vector<PhaseEnd> EndStates;
    auto Empty=Probe::Publish(Configuration,++Id);Renderer.Draw(Empty);Renderer.WaitForIdle();Replay.push_back(Empty);
    const auto PrimitiveOnly=Renderer.GetMeshInventory();
    // The paired completion bound matches the campaign's direct frame sweeps.
    const auto Phase=[&](const char* Name,std::int64_t Leaf,bool Edit,bool Retire) {
        Test.Areas=Retire?std::vector<SpatialDestinationBounds>{}:std::vector{Area({Leaf,0,0})};
        if(Edit) {
            const SampleBox Bounds{{Leaf*32+12,26,14},{Leaf*32+20,27,15}};
            Require(Test.Residency->TrackEdit(Bounds),"source render burst tracking denied");
            std::vector<SampleWrite> Writes;
            for(std::int64_t X=Bounds.Min.X;X<Bounds.MaxExclusive.X;++X)Writes.push_back({{X,26,14},{-900,1}});
            BurstTicket=Take(Test.Runtime->Submit(Writes,Source->GetRevision()));
            EditCount=Writes.size();
            Require(BurstTicket!=0,"source render edit ticket missing");
        }
        auto& Camera=Configuration.Camera;
        Camera.Position={float(Leaf*32+27),47,59};const glm::vec3 Target{float(Leaf*32+16),16,16};
        Camera.LookDirection=glm::normalize(Target-Camera.Position);
        Camera.RightDirection=glm::normalize(glm::cross(Camera.LookDirection,glm::vec3(0,1,0)));
        Camera.UpDirection=glm::cross(Camera.RightDirection,Camera.LookDirection);
        Camera.ViewMatrix=glm::lookAtRH(Camera.Position,Target,Camera.UpDirection);
        Camera.ViewProjectionMatrix=Camera.ProjectionMatrix*Camera.ViewMatrix;
        const auto Deadline=Probe::Clock::now()+20s;
        unsigned Stable{},Frames{};std::size_t Creates{},Removes{};
        // A phase ends after20 consecutive settled warmup frames plus120
        // consecutive quiet frames. Any loss of settlement resets the window.
        for(;Stable<140;++Frames) {
            Require(Frames<2400 && Probe::Clock::now()<Deadline,"source render phase deadline");
            const auto Before=Renderer.GetMetrics();const auto Start=Probe::Clock::now();
            Test.Step();const auto State=Test.Runtime->CaptureRender();
            const auto Info=Test.Residency->GetInfo();
            const bool Settled=!Info.Requested&&!Info.Jobs&&!Info.Loading&&!Info.Admitting&&!Info.Generating&&!Info.Retiring&&!Test.Runtime->NeedsPoll()&&
                (Retire?(Info.Ready==0&&Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0):Test.Residency->Covers(Area({Leaf,0,0})))&&
                (!Edit||(Test.Receipts.contains(BurstTicket)&&Test.Receipts.at(BurstTicket).Status==EditStatus::Committed&&Test.Receipts.at(BurstTicket).ContentRevision==2));
            Stable=Settled?Stable+1:0;
            auto Publication=Probe::Publish(Configuration,++Id);
            AppendTerrainRenderState(*Publication,Previous,State);
            const auto DrawStart=Probe::Clock::now();
            Renderer.Draw(Publication);if(++DrawnFrames%2==0)Renderer.WaitForIdle();
            const auto End=Probe::Clock::now();Previous=State;
            const auto Metrics=Renderer.GetMetrics();const auto Meshes=Renderer.GetMeshInventory();
            Creates+=Publication->MeshCreates.size();Removes+=Publication->MeshRemoves.size();
            if(Stable>20)Require(Metrics.UploadedBytes==Before.UploadedBytes,"settled source frame repeated a GPU upload");
            const auto Ms=[](auto Duration){return std::chrono::duration<double,std::milli>(Duration).count();};
            Csv<<Name<<','<<Frames<<','<<Settled<<','<<(Stable>20)<<','<<Ms(DrawStart-Start)<<','<<Ms(End-DrawStart)<<','<<Ms(End-Start)<<','
                <<Metrics.UploadedBytes-Before.UploadedBytes<<','<<Meshes.LogicalStagingBytes<<','<<Meshes.LogicalVertexBufferBytes<<','
                <<Meshes.LogicalIndexBufferBytes<<','<<Info.PreparedBytes<<','<<Test.Storage.GetStats().MaterializedPages<<','
                <<Info.Ready<<','<<Info.Retiring<<','<<Publication->MeshCreates.size()<<','<<Publication->MeshRemoves.size()<<'\n';
            Replay.push_back(std::move(Publication));
            Require(!Info.Failures&&!Info.Failed,"source render phase reported source failure");
            std::this_thread::yield();
        }
        Renderer.WaitForIdle();
        if(Edit)Require(Creates>0&&Removes>0,"source edit burst produced no actual mesh replacement");
        Require(Retire?(!Previous||Previous->Chunks.empty()):(Previous&&!Previous->Chunks.empty()),"source render phase lacks expected actual geometry");
        if(!Retire)Require(Previous->Draws&&!Previous->Draws->empty()&&Renderer.GetMetrics().DrawCalls>0,"source phase has no native Terrain draws");
        EndStates.push_back({Name,Replay.size()-1,Configuration,Previous});
        std::cout<<"[Renderer:SourceTerrainEconomics] Phase="<<Name<<" Frames="<<Frames<<" SourceRevision="<<Source->GetRevision()
            <<" SourceReads="<<Files.Reads<<" StagingBytes="<<Renderer.GetMeshInventory().LogicalStagingBytes<<'\n';
    };
    Phase("Initial",0,false,false);Phase("Move1",1,false,false);Phase("Move2",2,false,false);
    Phase("EditBurst",2,true,false);Phase("Return",0,false,false);Phase("Retire",0,false,true);
    Require(EditCount==8&&Source->GetRevision()==2,"source render burst did not commit exactly one logical edit");
    const auto Retired=Renderer.GetMeshInventory();
    Require(Retired.LocalMeshes==PrimitiveOnly.LocalMeshes&&Retired.LogicalVertexBufferBytes==PrimitiveOnly.LogicalVertexBufferBytes&&
        Retired.LogicalIndexBufferBytes==PrimitiveOnly.LogicalIndexBufferBytes&&Retired.LogicalStagingBytes==PrimitiveOnly.LogicalStagingBytes,
        "source render retirement did not return to the primitive-only baseline");
    Require(Csv.good(),"source render CSV write failed");
    // Replay exact incremental publications only after all timed intervals. This
    // retains bounded CPU mesh inputs but introduces no competing GPU view while
    // measuring. It qualifies incremental viewport pixels, not runtime readback.
    EditorViewportRenderer Incremental(Probe::Width,Probe::Height);
    std::size_t EndIndex{};std::vector<std::uint8_t> InitialPixels;
    for(std::size_t Index=0;Index<Replay.size();++Index) {
        Incremental.ApplyPublication(Replay[Index]);
        if(EndIndex==EndStates.size()||Index!=EndStates[EndIndex].Publication)continue;
        const auto& End=EndStates[EndIndex++];
        const auto Image=Incremental.Capture(Replay[Index]);
        if(End.Name=="Initial")InitialPixels=Image.RgbPixels;
        if(End.Name=="Retire")Require(Image.RgbPixels!=InitialPixels,"source geometry and empty phase produced identical pixels");
        auto Full=Probe::Publish(End.Frame,1);AppendTerrainRenderState(*Full,{},End.State);
        EditorViewportRenderer Reconstructed(Probe::Width,Probe::Height);const auto Reference=Reconstructed.Capture(Full);
        Require(Image.RgbPixels==Reference.RgbPixels,"incremental source viewport differs from reconstructed current native state");
        std::ofstream Pixels(Output/(End.Name+".ppm"),std::ios::binary);
        Pixels<<"P6\n"<<Image.Width<<' '<<Image.Height<<"\n255\n";
        Pixels.write(reinterpret_cast<const char*>(Image.RgbPixels.data()),std::streamsize(Image.RgbPixels.size()));
        Require(Pixels.good(),"source render phase readback write failed");
    }
    std::cout<<"[Renderer:SourceTerrainEconomics] PASS Frames="<<DrawnFrames<<" EditedSamples="<<EditCount
        <<" PeakPrepared="<<Test.PeakPrepared<<" PeakPages="<<Test.PeakPages<<" QuietWarmup=20 QuietSamplesPerPhase=120 PhysicalResidencyMeasured=0\n";
}
