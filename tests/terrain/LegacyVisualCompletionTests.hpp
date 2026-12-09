// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

// Included after the existing source Fixture and VisualPolicy helpers. This
// exercises the actual legacy owner; only its private clock is deterministic.
void LegacyVisualOwnerCompletionDeadlines() {
    struct ClockState {
        std::atomic<std::int64_t> Seconds{1};
        std::atomic<bool> RejectCopies{};
    };
    struct OwnedClock {
        std::shared_ptr<ClockState> State;
        explicit OwnedClock(std::shared_ptr<ClockState> Value):State(std::move(Value)){}
        OwnedClock(const OwnedClock &Other):State(Other.State){if(State->RejectCopies.load())throw std::bad_alloc{};}
        OwnedClock(OwnedClock &&)=default;
        SourceVisualResidency::Clock::time_point operator()()const noexcept {
            return SourceVisualResidency::Clock::time_point{}+std::chrono::seconds(State->Seconds.load());
        }
    };
    struct WorkerGate {
        std::atomic<unsigned> Started{}, Released{};
    };
    for(unsigned Mode=0;Mode<5;++Mode){
        constexpr ProjectId Project{{4,7,4,3}};
        Archive Files;Field Author;const SamplePoint Point{130,2,2};const auto Key=GetChunkKey(Point);
        Take(Author.Commit(Change(Author,Point,{-1024,7})));
        const auto Dataset=GetTerrainDatasetId(Project);
        const auto Capture=Take(CaptureTerrain(Author,Project,Dataset));Files.Add(Capture);
        const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,Dataset));
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"legacy-completion-"+std::to_string(Mode)),Manifest,Files.Reader())));
        Until([&]{Test.Step();return Test.Durable->IsInitialized();});
        auto Camera=VisualCamera();auto Policy=VisualPolicy();Require(!Policy.HierarchicalTerrain,"legacy deadline fixture selected hierarchy");
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"legacy deadline visual policy admitted");
        auto Time=std::make_shared<ClockState>();
        auto Gate=std::make_shared<WorkerGate>();
        // This guard releases both workers before Fixture destroys its runtime,
        // including assertion/reader/allocation failure paths.
        struct ReleaseGate{std::shared_ptr<WorkerGate> Gate;~ReleaseGate(){Gate->Released.store(2);}}Release{Gate};
        for(unsigned I=0;I<2;++I)Test.Runtime->QueueSourceRead([Gate]{
            const auto Index=Gate->Started.fetch_add(1);
            while(Gate->Released.load()<=Index)std::this_thread::sleep_for(1ms);
        });
        Until([&]{return Gate->Started.load()==2;});
        SourceVisualResidency Visual(Test.Source,Test.Durable,Test.Storage,*Test.Runtime,
            [](SpatialResidencyAudience){return true;},{},{},OwnedClock(Time));
        const auto IdleBytes=Visual.GetInfo().Bytes;
        Visual.Update(Camera,640,360,&Policy,1);
        Require(Visual.GetInfo().Targets>0,"legacy deadline fixture has no actual target");
        const auto Flush=[&]{
            auto Done=std::make_shared<std::atomic<bool>>(false);
            Test.Runtime->QueueSourceRead([Done]{Done->store(true);});
            Until([&]{return Done->load();});
        };
        if(Mode==3)Time->RejectCopies.store(true);
        Visual.Step(false);
        Require(Visual.GetInfo().Jobs==1&&Visual.GetInfo().Bytes>0,"legacy work lost ownership before collection");
        Time->RejectCopies.store(false);
        if(Mode==1||Mode==4)Time->Seconds.store(32); // actual native work deadline is31
        if(Mode==4){
            Visual.Step(false);
            Require(Visual.GetInfo().Jobs==1&&Visual.GetInfo().Bytes>0,
                "pending expiry released its captured reservation before worker drain");
        }
        Gate->Released.store(1); // Keep the other worker held: FIFO marker proves completion.
        Flush();
        if(Mode==2){
            auto Disabled=Policy;Disabled.Enabled=false;
            Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"legacy cancellation policy admitted");
            Visual.Update(Camera,640,360,&Disabled,2);
            Require(Visual.GetInfo().Jobs==1&&Visual.GetInfo().Bytes>0,"explicit cancellation dropped completed work before collection");
            Visual.Step(false);
            Require(Visual.GetInfo().Jobs==0&&Visual.GetInfo().Bytes==IdleBytes&&Visual.GetInfo().Stale>0,
                "timely completion bypassed independent cancellation or did not drain");
        }else if(Mode==1||Mode==3||Mode==4){
            Visual.Step(false);
            Require(Visual.GetInfo().Jobs==0&&Visual.GetInfo().Failures>0&&Visual.GetInfo().Ready==0,
                "late/pending/rejected work gained readiness or left a nonterminal owner");
            Require(!Test.Runtime->CaptureRender()||Test.Runtime->CaptureRender()->Chunks.empty(),
                "failed legacy work published geometry");
            Require(Visual.RetryFailures()==1,"failed legacy decode lacks bounded explicit recovery");
        }
        if(Mode!=2){
            const auto Failures=Visual.GetInfo().Failures,Stale=Visual.GetInfo().Stale;
            unsigned CompletedOpportunities{};
            // Includes real source decode and real surface extraction. Every
            // successful worker finishes at its current clock, then Main waits
            //65 synthetic seconds before collecting through actual Step.
            for(;CompletedOpportunities<128;++CompletedOpportunities){
                const auto Render=Test.Runtime->CaptureRender();
                if(Render&&Render->Chunks.contains(Key))break;
                if(!Visual.GetInfo().Jobs)Visual.Step(false);
                Require(Visual.GetInfo().Jobs==1,"legacy source/mesh pipeline lost actionable work");
                Flush();Time->Seconds.fetch_add(65);Visual.Step(false);
                Require(Visual.GetInfo().Failures==Failures&&Visual.GetInfo().Stale==Stale,
                    "timely legacy completion expired solely because Main collection paused");
            }
            const auto Render=Test.Runtime->CaptureRender();
            Require(CompletedOpportunities>=2&&CompletedOpportunities<128&&Render&&Render->Chunks.contains(Key)&&Visual.GetInfo().Ready>0,
                "legacy delayed collection did not publish an actual nonempty extracted source surface");
            auto Disabled=Policy;Disabled.Enabled=false;
            Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"legacy post-success retirement admitted");
            Visual.Update(Camera,640,360,&Disabled,2);Flush();Visual.Step(false);
            Require(Visual.GetInfo().Jobs==0&&Visual.GetInfo().Bytes==IdleBytes,"legacy retirement retained completed work reservation");
        }
        Require(Test.Storage.GetStats().MaterializedPages==0&&Test.Physics.GetCollisionResidency().ActiveConsumers==0&&
            !Test.Residency->Covers(Area(Key)),"legacy visual completion changed physical readiness");
    }
    std::cout<<"[Terrain:LegacyCompletion] actual decode/mesh delayed collection, late/pending/cancel/rejected submission, recovery/drain/no-authority PASS\n";
}
