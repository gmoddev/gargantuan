// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/SourceResidency.hpp"
#include "terrain/SourceVisualResidency.hpp"
#include "terrain/PhysicsStage.hpp"
#include "terrain/ScenePersistence.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "terrain/VisualCoverage.hpp"
#include "terrain/VisualEdgeReconstruction.hpp"
#include "terrain/VisualPayloadAccounting.hpp"
#include "terrain/VisualPhysicalCollar.hpp"
#include "terrain/VisualFaceCertificate.hpp"
#include "terrain/VisualMeshStorage.hpp"
#include "terrain/VisualOverrideFence.hpp"
#include "terrain/SourceVisualReduction.hpp"
#include "terrain/SourceVisualCapacity.hpp"
#include "terrain/VisualMemoryPolicy.hpp"
#include "terrain/SourceVisualWork.hpp"
#include "terrain/VisualPublicationCover.hpp"
#include "terrain/VisualPublicationBackpressure.hpp"
#include "terrain/transitions/TransitionCell.hpp"
#include "terrain/transitions/VisualTileFaces.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>

using namespace gargantuan;
using namespace gargantuan::terrain;
using namespace std::chrono_literals;
#ifndef GARGANTUAN_SOURCE_TEST_WAIT_SECONDS
#define GARGANTUAN_SOURCE_TEST_WAIT_SECONDS 20
#endif
namespace {
    void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
    template<class T, class E> T Take(std::expected<T, E> Value) {
        Require(Value.has_value(), "source operation unexpectedly rejected"); return std::move(*Value);
    }
    template<class F> void Until(F Done) {
        const auto Deadline = PersistenceClock::now() + std::chrono::seconds{GARGANTUAN_SOURCE_TEST_WAIT_SECONDS};
        while (!Done()) {
            Require(PersistenceClock::now() < Deadline, "source acceptance deadline");
            std::this_thread::sleep_for(1ms);
        }
    }
    RegionSourceDefinition Definition(RegionSourceKind Kind = RegionSourceKind::Procedural, std::string Slot = "terrain") {
        return {Kind, {}, std::move(Slot), "source-v1", "271828", "{}", GetDefaultTerrainMaterialContract().ToString()};
    }
    class AuditProvider final : public IPersistenceProvider {
    public:
        std::shared_ptr<IPersistenceProvider> Inner = MakeMemoryPersistenceProvider();
        std::atomic<PersistenceStatus> NextRoot{PersistenceStatus::Ok};
        std::atomic_bool HoldRoots{};
        std::atomic_bool LoseRootAcknowledgement{};
        std::atomic_size_t RootWrites{}, Deleted{}, LargestValue{};
        std::mutex Mutex;
        std::set<std::string> Live;
        PersistenceCapabilities Capabilities() const noexcept override { return Inner->Capabilities(); }
        PersistenceResult Execute(const PersistenceRequest &Request, std::stop_token Stop) override {
            if (Request.Operation == PersistenceOperation::Put && Request.Key.starts_with("root/")) {
                ++RootWrites;
                while (HoldRoots && !Stop.stop_requested() && PersistenceClock::now() < Request.Deadline)
                    std::this_thread::sleep_for(1ms);
                const auto Status = NextRoot.exchange(PersistenceStatus::Ok);
                if (Status != PersistenceStatus::Ok) return {.Status = Status};
            }
            auto Result = Inner->Execute(Request, Stop);
            if (Result.Status == PersistenceStatus::Ok) {
                std::lock_guard Lock(Mutex);
                if (Request.Operation == PersistenceOperation::Put) {
                    Live.insert(Request.Key);
                    if (const auto *Data = std::get_if<PersistenceBytes>(&Request.Payload)) {
                        LargestValue = std::max(LargestValue.load(), Data->size());
                    }
                } else if (Request.Operation == PersistenceOperation::Delete) { Live.erase(Request.Key); ++Deleted; }
            }
            if (Request.Operation == PersistenceOperation::Put && Request.Key.starts_with("root/") &&
                Result.Status == PersistenceStatus::Ok && LoseRootAcknowledgement.exchange(false))
                return {.Status = PersistenceStatus::UnknownOutcome};
            return Result;
        }
        std::size_t Records() { std::lock_guard Lock(Mutex); return Live.size(); }
    };
    struct Archive {
        std::map<TerrainArtifactId, std::shared_ptr<const std::vector<std::uint8_t>>> Files;
        std::atomic_size_t Reads{};
        void Add(const TerrainCapture &Capture) { for (const auto &Artifact : Capture.Artifacts) Files[Artifact.Id] = Artifact.Bytes; }
        TerrainArtifactReader Reader() {
            return [this](const TerrainArtifactId &Id, std::size_t Maximum)
                -> std::expected<std::vector<std::uint8_t>, TerrainPersistenceError> {
                ++Reads; const auto At = Files.find(Id);
                if (At == Files.end()) return std::unexpected(TerrainPersistenceError::MissingArtifact);
                if (At->second->size() > Maximum) return std::unexpected(TerrainPersistenceError::LimitExceeded);
                return *At->second;
            };
        }
    };
    PreparedEdit Change(Field &Storage, SamplePoint Point, Sample Value) {
        const std::array Writes{SampleWrite{Point, Value}};
        return Take(Field::Prepare(Take(Storage.Capture(std::array{GetChunkKey(Point)})), Writes));
    }
    SpatialDestinationBounds Area(ChunkKey Key) {
        const glm::vec3 Center(Key.X * 32 + 2, Key.Y * 32 + 2, Key.Z * 32 + 2);
        return {Center - glm::vec3(.25f), Center + glm::vec3(.25f)};
    }
    struct Fixture {
        Field Storage;
        PhysicsWorld Physics{PhysicsWorldConfig{}};
        std::unique_ptr<TerrainRuntime> Runtime{Take(TerrainRuntime::Start(Storage, {37, 1}, Physics, true))};
        std::shared_ptr<AuditProvider> Provider;
        std::shared_ptr<PersistenceRuntime> Persistence;
        std::shared_ptr<RegionSource> Source;
        std::shared_ptr<SourceDurability> Durable;
        std::unique_ptr<SourceResidency> Residency;
        std::vector<SpatialDestinationBounds> Areas;
        std::map<EditTicket, EditReceipt> Receipts;
        std::size_t PeakPrepared{}, PeakPages{};
        bool IssuerAlive{true};
        Fixture(std::shared_ptr<RegionSource> Input, std::shared_ptr<AuditProvider> Backend = std::make_shared<AuditProvider>())
            : Provider(std::move(Backend)), Persistence(std::make_shared<PersistenceRuntime>(Provider, std::weak_ptr<DataModel>{})),
              Source(std::move(Input)), Durable(SourceDurability::Start(Source, Persistence)) {
            Require(bool(Durable), "source durable owner admitted"); Durable->Activate();
            Runtime->BindLogicalSource(Source);
            Residency = std::make_unique<SourceResidency>(Source, Durable, Storage, *Runtime,
                [this](SpatialResidencyAudience Issuer) { return IssuerAlive&&Issuer == SpatialResidencyAudience{{12, 1}, 4}; });
            Persistence->TrackSessionWrites();
        }
        ~Fixture() { Residency.reset(); Runtime.reset(); Persistence->Shutdown(); }
        void Step() {
            Persistence->Pump(); Require(Residency->SetDemand(Areas), "bounded demand accepted"); Residency->Step();
            for (const auto &Receipt : Runtime->Poll()) if (!Residency->Consume(Receipt)) Receipts[Receipt.Ticket] = Receipt;
            PeakPrepared = std::max(PeakPrepared, Residency->GetInfo().PreparedBytes);
            PeakPages = std::max(PeakPages, Storage.GetStats().MaterializedPages);
            Require(PeakPrepared <= SourceResidency::MaximumPreparedBytes, "source preparation reservation stays bounded");
        }
        void Ready(ChunkKey Key) {
            try { Until([&] { Step(); return Residency->Covers(Area(Key)) && Residency->GetInfo().Retiring == 0; }); }
            catch (...) {
                const auto Info = Residency->GetInfo();
                std::cerr << "[Terrain:SourceDeadline] Key=" << Key.X << ',' << Key.Y << ',' << Key.Z
                    << " Persistence=" << GetPersistenceStatusName(Durable->GetFailure()) << " Initialized=" << Durable->IsInitialized()
                    << " Requested=" << Info.Requested << " Loading=" << Info.Loading << " Admitting=" << Info.Admitting
                    << " Ready=" << Info.Ready << " Retiring=" << Info.Retiring << " Failed=" << Info.Failed
                    << " Admission=" << static_cast<int>(Info.LastAdmissionFailure) << '\n';
                throw;
            }
        }
        EditReceipt Edit(SamplePoint Point, Sample Value) {
            Require(Residency->TrackEdit({Point, {Point.X + 1, Point.Y + 1, Point.Z + 1}}), "semantic edit tracking reserved");
            const auto Ticket = Take(Runtime->Submit(std::vector{SampleWrite{Point, Value}}, Source->GetRevision()));
            Until([&] { Step(); return Receipts.contains(Ticket); });
            auto Receipt = Receipts.at(Ticket); Require(Receipt.Status == EditStatus::Committed, "semantic source edit committed");
            return Receipt;
        }
        void Flush() {
            Until([&] { Step(); const auto Status = Persistence->PollWriteDrain();
                Require(Status == PersistenceStatus::Ok || Status == PersistenceStatus::Pending, "durable source drain failed");
                return Status == PersistenceStatus::Ok; });
        }
        void Empty() {
            Areas.clear(); Until([&] { Step(); return Residency->GetInfo().Retiring == 0 && Residency->GetInfo().Ready == 0 &&
                Storage.GetStats().MaterializedPages == 0 && !Runtime->NeedsPoll(); });
            Require(Runtime->GetPhysicsStage().GetBodyCount() == 0, "retirement releases native collision");
        }
    };
    RenderCameraInput VisualCamera() {
        RenderCameraInput Camera;
        Camera.Position={0,16,16}; Camera.LookDirection={1,0,0}; Camera.UpDirection={0,1,0};
        Camera.VerticalFieldOfView=70; Camera.NearPlane=.1f; Camera.FarPlane=256;
        return Camera;
    }
    WorldVisualPolicy VisualPolicy() {
        WorldVisualPolicy Value; Value.Enabled=true; Value.TerrainLod=true;
        Value.MaximumDistance=256; Value.DetailedDistance=32; Value.LodEnterDistance=64; Value.LodExitDistance=32;
        return Value;
    }
    void AuthoredIndependentVisualResidency() {
        constexpr ProjectId Project{{4,7,4,2}};
        Archive Files; Field Author; const SamplePoint Point{130,2,2}; const ChunkKey Key=GetChunkKey(Point);
        Take(Author.Commit(Change(Author,Point,{-1024,7})));
        const auto Dataset=GetTerrainDatasetId(Project);
        const auto Capture=Take(CaptureTerrain(Author,Project,Dataset)); Files.Add(Capture);
        auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,Dataset));
        auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"visual-authored"),Manifest,Files.Reader()));
        Fixture Test(Source); auto Camera=VisualCamera(); auto Policy=VisualPolicy();
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"empty initialized runtime accepts visual policy");
        Until([&]{Test.Step(); Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1); return Test.Residency->GetInfo().Visual.Ready>0;});
        const auto Info=Test.Residency->GetInfo().Visual;
        Require(Info.Configured && Info.Available && Info.Targets<=16 && Info.Leaves<=128 && Info.Bytes<=64*1024*1024,
            "authored distant directory uses bounded native visual resources");
        Require(Test.Runtime->CaptureRender()->Chunks.contains(Key) && Test.Storage.GetStats().MaterializedPages==0 &&
            Test.Physics.GetCollisionResidency().ActiveConsumers==0 && !Test.Residency->Covers(Area(Key)),
            "visual publication neither materializes Field nor grants collision coverage");
        const auto Logical=Source->GetRevision(); const auto RootWrites=Test.Provider->RootWrites.load();
        auto Disabled=Policy; Disabled.Enabled=false;
        Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"disable prepares optional visual retirement");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Disabled,2); Test.Step();
        const auto Empty=Test.Runtime->CaptureRender();
        Require((!Empty || Empty->Chunks.empty()) && Test.Residency->GetInfo().Visual.Targets==0 &&
            Source->GetRevision()==Logical && Test.Provider->RootWrites==RootWrites,
            "visual retirement changes neither logical content nor persistence");
        Require(Test.Runtime->ConfigureVisuals(&Policy,3),"re-enable visual source");
        Until([&]{Test.Step(); Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,3); return Test.Residency->GetInfo().Visual.Ready>0;});
        Require(Test.Runtime->CaptureRender()->Chunks.contains(Key) && Test.Storage.GetStats().MaterializedPages==0,
            "retired authored visual returns without physical admission");
        const auto Publications=Test.Residency->GetInfo().Visual.Publications;
        Test.Runtime->ClearDistantVisuals();
        Require(Test.Residency->GetInfo().Visual.Ready==0 &&
            (!Test.Runtime->CaptureRender() || !Test.Runtime->CaptureRender()->Chunks.contains(Key)),
            "native visual eviction immediately invalidates actual Ready inventory");
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,3);
            return Test.Residency->GetInfo().Visual.Ready>0;});
        Require(Test.Runtime->CaptureRender()->Chunks.contains(Key) && Test.Residency->GetInfo().Visual.Publications>Publications,
            "unchanged targets republish after native priority eviction without a source or policy reset");
        auto InvalidCamera=Camera; InvalidCamera.Position.x=1e30f;
        Test.Residency->UpdateVisualDemand(InvalidCamera,640,360,&Policy,3); Test.Step();
        Require(Test.Residency->GetInfo().Visual.Targets==0 &&
            (!Test.Runtime->CaptureRender() || Test.Runtime->CaptureRender()->Chunks.empty()),
            "out-of-range finite camera retires demand before integral lattice conversion");
        Camera.FarPlane=64; Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,3); Test.Step();
        Require(!Test.Runtime->CaptureRender() || !Test.Runtime->CaptureRender()->Chunks.contains(Key),
            "copied player camera ceiling retires distant demand");
        auto Small=Policy; Small.PreparedGeometryBudget=1024*1024;
        Require(Test.Runtime->ConfigureVisuals(&Small,4),"small explicit preparation policy accepted");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Small,4);
        Require(Test.Residency->GetInfo().Visual.PreparationUnsupported,"unsupported optional preparation partition is explicit");
    }
    void FinePreviewDoesNotAssumePhysicalRadius() {
        constexpr ProjectId Project{{7,4,2,1}};Archive Files;Field Author;
        const SamplePoint Point{34,2,2};const auto Key=GetChunkKey(Point);
        Take(Author.Commit(Change(Author,Point,{-1024,7})));
        const auto Dataset=GetTerrainDatasetId(Project);const auto Capture=Take(CaptureTerrain(Author,Project,Dataset));Files.Add(Capture);
        auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,Dataset));
        auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"fine-preview-gap"),Manifest,Files.Reader()));
        Fixture Test(Source);auto Camera=VisualCamera();auto Policy=VisualPolicy();Policy.DetailedDistance=96;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"fine preview gap policy admitted");
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            const auto Render=Test.Runtime->CaptureRender();return Render && Render->Chunks.contains(Key);});
        Require(Test.Storage.GetStats().MaterializedPages==0 && !Test.Residency->Covers(Area(Key)) &&
            Test.Physics.GetCollisionResidency().ActiveConsumers==0,
            "preview inside detailed distance remains visual-only and never invents physical coverage");
    }
    void SurfaceFrontierFindsGroundOutsideCameraRays() {
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"visual-surface-frontier"))));
        auto Policy=VisualPolicy();
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"surface frontier policy admitted");
        // A trusted native materialization supplies a small known surface. It is
        // deliberately not a source edit or an additional physical demand.
        const auto Ticket=Take(Test.Runtime->SubmitMaterialization(std::vector{SampleWrite{{16,1,16},{-1024,1}}}));
        Until([&]{Test.Step();return Test.Receipts.contains(Ticket);});
        Require(Test.Receipts.at(Ticket).Status==EditStatus::Committed,"frontier seed surface published");
        const auto Pages=Test.Storage.GetStats().MaterializedPages;
        auto Camera=VisualCamera();Camera.Position={0,80,16};Camera.LookDirection={1,0,0};Camera.VerticalFieldOfView=1;
        const SpatialResidencyAudience Issuer{{12,1},4};std::size_t Requests=0;
        const auto Deadline=PersistenceClock::now()+6s;
        while(PersistenceClock::now()<Deadline && Test.Residency->GetInfo().Visual.Ready==0) {
            Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(const auto Request=Test.Residency->TakeRequest(Issuer)) {
                ++Requests;std::vector<std::uint8_t> Data(32*32*32*6);std::size_t At=0;
                for(auto Z=Request->Bounds.Min.Z;Z<Request->Bounds.MaxExclusive.Z;++Z)
                for(auto Y=Request->Bounds.Min.Y;Y<Request->Bounds.MaxExclusive.Y;++Y)
                for(auto X=Request->Bounds.Min.X;X<Request->Bounds.MaxExclusive.X;++X) {
                    const auto D=static_cast<std::int16_t>(std::clamp<std::int64_t>(Y*256-128,-1024,1024));
                    const auto Bits=static_cast<std::uint16_t>(D);Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;At+=6;
                }
                Require(Test.Residency->Complete(Request->Token,Issuer,Data).empty(),"frontier source token accepted");
            }
            std::this_thread::sleep_for(1ms);
        }
        const auto Info=Test.Residency->GetInfo().Visual;
        std::cout<<"[Terrain:SurfaceFrontier] requests="<<Requests<<" ready="<<Info.Ready<<" targets="<<Info.Targets<<" leaves="<<Info.Leaves<<'\n';
        Require(Info.Ready>0,"known surface frontier must discover nearby ground missed by level camera rays");
        Require(Info.Targets<=16 && Info.Leaves<=128 && Info.Jobs<=1,"frontier uses existing bounded visual owner");
        Require(Test.Storage.GetStats().MaterializedPages==Pages && Test.Source->GetRevision()==1,
            "surface discovery grants no additional physical pages or source edits");
    }
    void HierarchicalVisualSource() {
        {
            auto Mesh=std::make_shared<SurfaceMesh>();Mesh->Vertices.reserve(16);Mesh->Indices.reserve(48);Mesh->MaterialField.reserve(35*35*35);
            auto Faces=std::make_shared<VisualTileFaces>();
            const auto Geometry=sizeof(SurfaceMesh)+Mesh->Vertices.capacity()*sizeof(SurfaceVertex)+Mesh->Indices.capacity()*sizeof(std::uint32_t)+Mesh->MaterialField.capacity()*sizeof(MaterialId);
            std::weak_ptr<const SurfaceMesh> MeshLifetime=Mesh;std::weak_ptr<const VisualTileFaces> FaceLifetime=Faces;
            std::vector<VisualTileSurface> Signatures{{{0,0,0,1},Mesh,Faces},{{0,0,0,1},Mesh,Faces}};
            Mesh.reset();Faces.reset(); // originating coarse record retired
            VisualPayloadAccounting Charge;
            for(const auto&N:Signatures)Charge.Retain(N);
            Require(!MeshLifetime.expired()&&!FaceLifetime.expired(),"neighbor signatures retain retired coarse payloads");
            Require(Charge.GeometryBytes==Geometry&&Charge.PayloadBytes==sizeof(VisualTileFaces)&&Charge.GetFaceBytes()==sizeof(VisualTileFaces),"retired signature meshes/material fields/faces charged exactly once");
            const auto Input=Signatures.front();Signatures.clear();
            VisualPayloadAccounting WorkerCharge;WorkerCharge.Retain(Input);WorkerCharge.Retain(Input);
            Require(WorkerCharge.Bytes()==Geometry+sizeof(VisualTileFaces),"queued immutable input remains charged after tile/signature retirement");
            auto Compact=std::make_shared<SurfaceMesh>(*Input.Mesh);
            Compact->MaterialField.assign(35*35*35,1);
            Compact->MaterialExtent={35,35,35};
            Require(CompactSurfaceMaterialField(*Compact)==SurfaceStatus::Success&&Compact->SharedMaterialField,"hierarchy material fixture compacts losslessly");
            auto Copy=std::make_shared<SurfaceMesh>(*Compact);
            VisualPayloadAccounting SharedCharge;SharedCharge.Retain(Compact);SharedCharge.Retain(Copy);
            const auto LocalBytes=[](const auto&M){return sizeof(SurfaceMesh)+M.Vertices.capacity()*sizeof(SurfaceVertex)+M.Indices.capacity()*sizeof(std::uint32_t)+M.MaterialField.capacity()*sizeof(MaterialId);};
            Require(SharedCharge.GeometryBytes==LocalBytes(*Compact)+LocalBytes(*Copy)+GetSharedSurfaceMaterialFieldBytes(*Compact->SharedMaterialField),"clipped and base mesh charge shared immutable material allocation exactly once");
            const auto Cold=PackVisualMesh(*Compact,MaximumPackedVisualMeshBytes);
            Require(bool(Cold),"immutable hierarchy cache packs exact material halo");
            VisualPayloadAccounting ColdCharge;ColdCharge.Retain(*Cold);ColdCharge.Retain(*Cold);
            Require(ColdCharge.GeometryBytes==GetPackedVisualMeshBytes(**Cold)&&ColdCharge.PayloadBytes==0,"tile and queued neighbor cold pins charge exact unique packed allocation once");
            const auto Warm=UnpackVisualMesh(**Cold);Require(Warm&&AreSurfaceMaterialFieldsEqual(*Compact,**Warm),"cold cache reproduces exact halo values");
            ColdCharge.Retain(*Warm);const auto Both=ColdCharge.GeometryBytes;ColdCharge.Retain(*Warm);
            Require(ColdCharge.GeometryBytes==Both&&Both>GetPackedVisualMeshBytes(**Cold),"decoded and cold source allocations are separately charged without alias credit");
        }
        {
            const auto Make=[](VisualTileKey Key,int Shape){
                std::vector<Sample> Halo(35*35*35);std::size_t At{};
                for(int Z=-1;Z<=33;++Z)for(int Y=-1;Y<=33;++Y)for(int X=-1;X<=33;++X){
                    const auto WY=(Key.Y*32+Y)*Key.Stride(),WZ=(Key.Z*32+Z)*Key.Stride();
                    const double D=Shape==2?.16-std::pow(double(WY)-1,2)-std::pow(double(WZ)-1,2):double(WY)-9.25-(Shape==1?.01*WZ*WZ:0);
                    const auto Q=std::int16_t(std::clamp(std::floor(D*256/Key.Stride()),-32767.,32767.));Halo[At++]={Q,Q<0?1u:0u};
                }
                auto Mesh=std::make_shared<SurfaceMesh>();
                Require(ExtractSurface({Halo,32,32,32,1.},{32768,8192,24576},*Mesh)==SurfaceStatus::Success,"transition fixture canonical extraction");
                for(auto&V:Mesh->Vertices){V.Position.X*=Key.Stride();V.Position.Y*=Key.Stride();V.Position.Z*=Key.Stride();}Mesh->Spacing=Key.Stride();
                return VisualTileSurface{Key,Mesh,CaptureVisualTileFaces(Halo)};
            };
            for(int Shape=0;Shape<2;++Shape){const auto Fine=Make({1,0,0,0},Shape),Coarse=Make({1,0,0,1},Shape);SurfaceMesh Patch;
                Require(BuildVisualTransitionFace(Fine,1,Coarse,{32768,8192,24576},Patch)==SurfaceStatus::Success,"actualMC33 plane/curved2:1face stitches with validated boundary");
                const auto Previous=Patch;SurfaceMesh Bounded;
                Require(BuildVisualTransitionFace(Fine,1,Coarse,{32768,8192,24576},Bounded,{},2*1024*1024)==SurfaceStatus::Success&&
                    Bounded.Vertices==Patch.Vertices&&Bounded.Indices==Patch.Indices&&AreSurfaceMaterialFieldsEqual(Bounded,Patch),"bounded transition maps and scratch retain exact accepted patch");
                Require(BuildVisualTransitionFace(Fine,1,Coarse,{32768,8192,24576},Patch,{},1)==SurfaceStatus::WorkLimit&&
                    Patch.Vertices==Previous.Vertices&&Patch.Indices==Previous.Indices,"transition scratch denial preserves previous exact output");}
            const auto Fine=Make({1,0,0,0},2),Coarse=Make({1,0,0,1},2);SurfaceMesh Patch;
            Require(BuildVisualTransitionFace(Fine,1,Coarse,{32768,8192,24576},Patch)==SurfaceStatus::Degenerate,"thin cave loss requires refinement instead of a transition cap");
            const std::array<VisualTileKey,3> Roots{{{0,0,0,1},{1,0,0,1},{3,0,0,1}}};
            const std::set<VisualTileKey>Published(Roots.begin(),Roots.end());
            const auto Select=[&](VisualTileKey K,std::set<VisualTileKey>&Wanted){
                if(K==Roots[1])Wanted.insert(K);else{const auto Children=K.Children();Wanted.insert(Children.begin(),Children.end());}return true;
            };
            VisualPublicationCover Cover;Cover.Build(Roots,Published,Select);
            Require(Cover.Wanted.contains(Fine.Key)&&Cover.Wanted.contains(Coarse.Key),"cohort fixture did not select the actual rejected thin-cave pair");
            Require(Cover.Block(Roots,Fine.Key),"rejected transition did not block its changing root");Cover.Build(Roots,Published,Select);
            Require(Cover.Retained==std::set<VisualTileKey>{Roots[0]}&&Cover.Wanted.contains(Roots[0])&&Cover.Wanted.contains(Roots[1])&&
                !Cover.Wanted.contains(Fine.Key),"a rejected pair was retried or mixed into a partial root replacement");
            for(const auto&K:Roots[2].Children())Require(Cover.Wanted.contains(K),"an independent ready root was blocked behind a rejected transition");
            for(const auto&R:Roots){std::int64_t Volume{};for(const auto&K:Cover.Wanted)if(R.Contains(K))Volume+=K.Span()*K.Span()*K.Span();
                Require(Volume==R.Span()*R.Span()*R.Span(),"retained or independent root reported incomplete child volume as complete");}
            const std::set<VisualTileKey>Spanning{{0,0,0,2},Roots[2]};VisualPublicationCover Coupled;
            Coupled.Block(Roots,Fine.Key);Coupled.Build(Roots,Spanning,Select);
            Require(Coupled.Blocked.contains(Roots[0])&&Coupled.Blocked.contains(Roots[1])&&Coupled.Wanted.contains({0,0,0,2})&&!Coupled.Wanted.contains(Roots[1]),
                "retained old tile spanning new roots overlapped a separately changing root");
            VisualPublicationCover Pending;Pending.Build(Roots,Published,[&](auto K,auto&Wanted){return K==Roots[0]?false:Select(K,Wanted);});
            Require(Pending.Retained.contains(Roots[0])&&!Pending.Wanted.contains(Fine.Key)&&Pending.Wanted.contains(Roots[2].Children()[0]),
                "missing mandatory children either became ready or blocked independent root progress");
            const std::array<VisualTileKey,1>Required{{{0,0,0,0}}};
            Require(GetSourceVisualRequestTier(Required[0],Required,false)<GetSourceVisualRequestTier({1,0,0,0},Required,false,true)&&
                GetSourceVisualRequestTier({1,0,0,0},Required,false,true)<GetSourceVisualRequestTier({0,0,0,3},Required,true),
                "transition-refinement children were starved behind unrelated coarse proofs or ahead of canonical physical collar");
            Require(GetSourceVisualRequestTier(Required[0],Required,false)<GetSourceVisualRequestTier({1,0,0,0},Required,false,false,true)&&
                GetSourceVisualRequestTier({1,0,0,0},Required,false,false,true)<GetSourceVisualRequestTier({4,0,0,0},Required,false,true),
                "complete required-root volume was starved behind far refinement or placed ahead of exact canonical requests");
        }
        {
            constexpr std::array<unsigned,9> Bits{0,1,2,5,8,7,6,3,4};
            for(unsigned Case=0;Case<512;++Case){
                TransitionCellInput Input;
                for(unsigned I=0;I<9;++I){Input.Positions[I]={float(I%3),float(I/3),0};Input.Normals[I]={0,0,1};Input.Samples[I]=AirSample;}
                for(unsigned I=0;I<9;++I)Input.Samples[Bits[I]]=(Case&(1u<<I))?Sample{-1024,1}:Sample{1024,0};
                SurfaceMesh Patch;
                Require(BuildTransitionCell(Input,{1,12,36},Patch)==SurfaceStatus::Success,"all512transition lookup cases produce bounded native geometry");
                Require(Patch.Vertices.size()<=12&&Patch.Indices.size()<=36,"transition cell keeps fixed output limits");
                for(auto Index:Patch.Indices)Require(Index<Patch.Vertices.size(),"transition cell indices reference admitted vertices");
                if(Case==256){double Area{};for(std::size_t I=0;I<Patch.Indices.size();I+=3){
                    const auto&A=Patch.Vertices[Patch.Indices[I]].Position;const auto&B=Patch.Vertices[Patch.Indices[I+1]].Position;const auto&C=Patch.Vertices[Patch.Indices[I+2]].Position;
                    Area+=(B.X-A.X)*(C.Y-A.Y)-(B.Y-A.Y)*(C.X-A.X);}
                    Require(Area>0,"transition fine-solid center faces outward from fine tile");}
            }
        }
        {
            SurfaceMesh Coarse;Coarse.Spacing=1.;
            Coarse.Vertices={{{0,.5f,0},{0,1,0},1,0,0,1},{{1,.5f,0},{0,1,0},1,0,0,1},{{0,.5f,1},{0,1,0},1,0,0,1}};
            Coarse.Indices={0,2,1};SurfaceMesh Refined;
            const auto Reader=[](SamplePoint P)->std::optional<Sample>{const auto D=std::int16_t(std::clamp<std::int64_t>(P.Y*256-1408,-1024,1024));return Sample{D,D<0?1u:0u};};
            Require(ReconstructVisualEdges(Coarse,{0,0,0,4},{},Reader,Refined)==SurfaceStatus::Success,"authored saturated coarse edge reconstructs canonical crossing");
            for(const auto&V:Refined.Vertices)Require(std::abs(V.Position.Y*16-5.5)<1e-6,"authored silhouette does not stick to coarse clamped midpoint");
            std::stop_source Stop;Stop.request_stop();const auto Old=Refined;
            Require(ReconstructVisualEdges(Coarse,{0,0,0,4},{},Reader,Refined,Stop.get_token())==SurfaceStatus::Canceled&&Refined.Vertices==Old.Vertices,"coarse reconstruction cancellation preserves committed output");
        }
        {
            SurfaceMesh Plane;Plane.Spacing=1.;
            Plane.Vertices={{{0,0,0},{0,1,0},1},{{4,0,0},{0,1,0},1},{{4,0,4},{0,1,0},1},{{0,0,4},{0,1,0},1}};
            Plane.Indices={0,2,1,0,3,2};
            const VisualCoverageBox Box{{1,-1,1},{3,1,3}};SurfaceMesh Cut;
            Require(SubtractVisualCoverage(Plane,std::span(&Box,1),{32768,8192,24576},Cut)==SurfaceStatus::Success,"coarse exact-coverage subtraction succeeds");
            double Area{};for(std::size_t I=0;I<Cut.Indices.size();I+=3){
                const auto&A=Cut.Vertices[Cut.Indices[I]].Position;const auto&B=Cut.Vertices[Cut.Indices[I+1]].Position;const auto&C=Cut.Vertices[Cut.Indices[I+2]].Position;
                Area+=std::abs((B.X-A.X)*(C.Z-A.Z)-(B.Z-A.Z)*(C.X-A.X))*.5;
                const auto X=(A.X+B.X+C.X)/3,Z=(A.Z+B.Z+C.Z)/3;
                Require(!(X>1&&X<3&&Z>1&&Z<3),"coarse triangles do not cover exact fine box interior");
            }
            Require(std::abs(Area-12.)<1e-5,"coverage subtraction preserves exterior area and winding");
            const auto Before=Cut;
            SurfaceMesh Bounded;bool Changed=false;
            Require(SubtractVisualCoverage(Plane,std::span(&Box,1),{32768,8192,24576},Bounded,{},&Changed,2*1024*1024)==SurfaceStatus::Success&&Changed&&
                Bounded.Vertices==Cut.Vertices&&Bounded.Indices==Cut.Indices&&AreSurfaceMaterialFieldsEqual(Bounded,Cut),"bounded polygon/map scratch preserves exact accepted coverage subtraction");
            Changed=false;Require(SubtractVisualCoverage(Plane,std::span(&Box,1),{32768,8192,24576},Cut,{},&Changed,1)==SurfaceStatus::WorkLimit&&!Changed&&
                Cut.Vertices==Before.Vertices&&Cut.Indices==Before.Indices,"coverage scratch limit preserves prior output and change flag");
            Require(SubtractVisualCoverage(Plane,std::span(&Box,1),{1,1,1},Cut)==SurfaceStatus::InvalidInput&&Cut.Vertices==Before.Vertices&&Cut.Indices==Before.Indices,"coverage denial preserves old result");
        }
        for(const auto Distance:{256.,512.,1024.})for(const auto X:{-121.,0.,145.}){
            const auto Plan=VisualTilePlan::Build({X,23.,-73.},Distance,1.);
            Require(Plan.has_value()&&Plan->Leaves.size()<=192&&!Plan->Roots.empty(),"bounded complete hierarchy plan");
            for(std::size_t I=0;I<Plan->Leaves.size();++I){
                const auto&K=Plan->Leaves[I];Require(K.IsValid(),"hierarchy key validated");
                Require(std::ranges::count_if(Plan->Roots,[&](const auto&R){return R.Contains(K);})==1,"leaf belongs to one complete root");
                for(std::size_t J=I+1;J<Plan->Leaves.size();++J)
                    {Require(!K.Contains(Plan->Leaves[J])&&!Plan->Leaves[J].Contains(K),"refinement leaves do not overlap");
                    if(K.Touches(Plan->Leaves[J]))Require(std::abs(int(K.Level)-int(Plan->Leaves[J].Level))<=1,"hierarchy has balanced2:1 adjacent leaves");}
            }
            const auto Again=VisualTilePlan::Build({X,23.,-73.},Distance,1.);
            Require(Again->Leaves==Plan->Leaves,"negative-coordinate hierarchy is deterministic");
        }
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"hierarchical-visual"))));
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"hierarchical policy admitted");
        const auto Camera=VisualCamera();const SpatialResidencyAudience Issuer{{12,1},4};
        std::size_t Requests{};std::string First;
        const auto Pump=[&]{
            Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(const auto Request=Test.Residency->TakeRequest(Issuer)){
                ++Requests;if(First.empty())First=Request->Token;
                Require(Request->Visual&&Request->SamplesPerAxis==35&&Request->Stride==(1u<<Request->Level),"explicit visual halo request metadata");
                std::vector<std::uint8_t> Data(35*35*35*6);std::size_t At{};
                for(std::size_t Z=0;Z<35;++Z)for(std::size_t Y=0;Y<35;++Y)for(std::size_t X=0;X<35;++X){
                    const auto WorldY=Request->Bounds.Min.Y+std::int64_t(Y)*Request->Stride;
                    const auto D=std::int16_t(std::clamp<std::int64_t>(WorldY*256-128,-32767,32767));
                    const auto Bits=std::bit_cast<std::uint16_t>(D);Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;At+=6;
                }
                Require(Test.Residency->Complete(Request->Token,{{13,1},4},Data)=="Stale","wrong hierarchy issuer rejected");
                Require(Test.Residency->Complete(Request->Token,Issuer,std::span(Data).first(16))=="Invalid","wrong halo byte length rejected");
                Require(Test.Residency->Complete(Request->Token,Issuer,Data).empty(),"hierarchy callback accepted");
            }
            return Test.Residency->GetInfo().Visual.Ready>0;
        };
        Until(Pump);
        Until([&]{Pump();const auto I=Test.Residency->GetInfo().Visual;return I.CoverageRoots&&I.CoverageRoots==I.CoveredRoots;});
        Until([&]{Pump();const auto R=Test.Runtime->CaptureRender();if(!R||R->VisualTiles.empty())return false;
            const auto Level=R->VisualTiles.begin()->first.Level;return std::ranges::any_of(R->VisualTiles,[&](const auto&V){return V.first.Level!=Level;});});
        Require(Requests>0&&Test.Runtime->CaptureRender()&&!Test.Runtime->CaptureRender()->VisualTiles.empty(),"level-keyed native visual meshes published");
        Require(Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0&&Test.Source->GetRevision()==1,"hierarchy owns no physical or logical source mutation");
        Require(Test.Residency->GetInfo().Visual.Targets<=256&&Test.Residency->GetInfo().Visual.Jobs<=1,"hierarchy inventories bounded");
        auto Disabled=Policy;Disabled.Enabled=false;
        Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"hierarchy disable admitted");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Disabled,2);Test.Step();
        Require(Test.Residency->Complete(First,Issuer,{})=="Stale","retired hierarchy request stays stale");
        const auto Retired=Test.Runtime->CaptureRender();
        Require(!Retired||Retired->VisualTiles.empty(),"hierarchy retirement releases visual publication");
    }
    void EmptyVisualTargetsDoNotStarveSurfaces() {
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"visual-empty-targets"))));
        auto Camera=VisualCamera();Camera.Position={0,80,0};Camera.LookDirection=glm::normalize(glm::vec3(1,-.4f,0));
        auto Policy=VisualPolicy();Policy.DetailedDistance=96;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"empty-target fixture policy");
        const SpatialResidencyAudience Issuer{{12,1},4};std::size_t Requests=0;
        const auto Deadline=PersistenceClock::now()+8s;
        while(PersistenceClock::now()<Deadline && Test.Residency->GetInfo().Visual.Ready<4) {
            Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(const auto Request=Test.Residency->TakeRequest(Issuer)) {
                ++Requests;std::vector<std::uint8_t> Data(32*32*32*6);std::size_t At=0;
                for(auto Z=Request->Bounds.Min.Z;Z<Request->Bounds.MaxExclusive.Z;++Z)
                for(auto Y=Request->Bounds.Min.Y;Y<Request->Bounds.MaxExclusive.Y;++Y)
                for(auto X=Request->Bounds.Min.X;X<Request->Bounds.MaxExclusive.X;++X) {
                    const auto D=static_cast<std::int16_t>(std::clamp<std::int64_t>(Y*256-128,-1024,1024));
                    const auto Bits=static_cast<std::uint16_t>(D);Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;At+=6;
                }
                Require(Test.Residency->Complete(Request->Token,Issuer,Data).empty(),"plane visual result accepted");
            }
            std::this_thread::sleep_for(1ms);
        }
        const auto Info=Test.Residency->GetInfo().Visual;
        std::cout<<"[Terrain:EmptyVisualTargets] requests="<<Requests<<" targets="<<Info.Targets<<" ready="<<Info.Ready<<" bytes="<<Info.Bytes<<'\n';
        Require(Info.Ready>=4,"completed empty visual chunks must not starve available nonempty surface targets");
        Require(Info.EmptyTargets>0 && Info.EmptyTargets<=512 && Info.Targets<=16 && Info.Leaves<=128,
            "empty-target cache is bounded without raising target/halo budgets");
        Require(Info.EffectiveDistance==256,"effective visual distance remains separately observed");
        Require(Test.Storage.GetStats().MaterializedPages==0 && Test.Source->GetRevision()==1,
            "empty-target exploration never grants authoritative Field coverage or edits");
        auto Disabled=Policy;Disabled.Enabled=false;
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Disabled,2);Test.Step();
        Require(Test.Residency->GetInfo().Visual.EmptyTargets==0,"disabled source view retires derived empty knowledge");
    }
    void AuthoredHierarchicalFeature() {
        constexpr ProjectId Project{{4,7,4,3}};
        Archive Files;Field Author;const SamplePoint Point{130,2,2};
        Take(Author.Commit(Change(Author,Point,{-1024,7})));
        const auto Dataset=GetTerrainDatasetId(Project);const auto Capture=Take(CaptureTerrain(Author,Project,Dataset));Files.Add(Capture);
        auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,Dataset));
        auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"hierarchy-authored-feature"),Manifest,Files.Reader()));
        Fixture Test(Source);auto Camera=VisualCamera();auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"authored hierarchy policy admitted");
        Until([&]{Test.Step();const auto Before=Test.Residency->GetInfo().Visual;
            Require(Before.Ready||!Before.CoverageRoots||Before.CoveredRoots<Before.CoverageRoots,"sparse authored pending refinement was reported as complete empty coverage");
            Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);return Test.Residency->GetInfo().Visual.Ready>0;});
        const auto Render=Test.Runtime->CaptureRender();Require(Render&&!Render->VisualTiles.empty(),"authored feature between initial coarse sample points is found by refinement");
        Require(Test.Storage.GetStats().MaterializedPages==0&&Test.Source->GetRevision()==1,"authored hierarchy feature discovery is visual-only");
        Require(!Test.Residency->TakeRequest({{12,1},4}),"authored hierarchy does not delegate trusted baseline generation to Luau");
    }
    void CanonicalVisualOverrides() {
        for(const bool Clear:{false,true}){
            auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,Clear?"visual-canonical-clear":"visual-canonical-present")));
            Field EditField;
            if(Clear)Take(EditField.Commit(Change(EditField,{2,2,2},{-1024,1})));
            auto Edit=Change(EditField,{2,2,2},Clear?AirSample:Sample{-1024,1});
            Require(Source->Install(Take(Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),"canonical visual override installed");
            Require(Source->ReadOverride({0,0,0}).has_value()&&bool(Source->ReadOverride({0,0,0})->Bytes)!=Clear,"explicit clear fixture did not encode canonical air");
            Fixture Test(Source);auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;const auto Camera=VisualCamera();const SpatialResidencyAudience Issuer{{12,1},4};
            Require(Test.Runtime->ConfigureVisuals(&Policy,1),"canonical override policy admitted");
            std::size_t CanonicalRequests{};
            Until([&]{
                Test.Step();const auto Before=Test.Residency->GetInfo().Visual;
                Require(Before.Ready||!Before.CoverageRoots||Before.CoveredRoots<Before.CoverageRoots,"unresolved canonical override was reported as complete empty coverage");
                Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
                if(const auto R=Test.Residency->TakeRequest(Issuer)){
                    const auto Span=32*std::int64_t(R->Stride);const VisualTileKey K{(R->Bounds.Min.X+R->Stride)/Span,(R->Bounds.Min.Y+R->Stride)/Span,(R->Bounds.Min.Z+R->Stride)/Span,R->Level};
                    Require(!R->Level||!VisualReadsOverride(K,{0,0,0}),"coarse callback would mix procedural scalar units with canonical override density");
                    CanonicalRequests+=R->Level==0;
                    const auto Value=Clear?Sample{-1024,1}:AirSample;const auto Bits=std::bit_cast<std::uint16_t>(Value.Density);
                    std::vector<std::uint8_t> Data(35*35*35*6);for(std::size_t At=0;At<Data.size();At+=6){Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=Value.Material;}
                    Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"canonical override source callback admitted");
                }
                const auto I=Test.Residency->GetInfo().Visual;return I.Ready>0&&I.CoverageRoots&&I.CoveredRoots==I.CoverageRoots;
            });
            const auto I=Test.Residency->GetInfo().Visual;
            Require(CanonicalRequests>0&&I.Targets<=256&&I.ProofTerminals<=512&&Test.Storage.GetStats().MaterializedPages==0,"canonical override refinement escaped bounded visual ownership");
        }
    }
    void RegionalVisualOverrideFences() {
        const auto Bytes=std::make_shared<const std::vector<std::uint8_t>>(std::vector<std::uint8_t>{1,2,3});
        const auto Digest=AssetContentId::Hash(*Bytes);
        SourceRegionMap Overrides;
        for(const auto K:std::array<ChunkKey,4>{{{-1,0,0},{0,0,0},{9,0,0},{100,0,0}}})Overrides.emplace(K,SourceRegion{K,Bytes,Digest});
        const std::array<VisualTileKey,1> Local{{{0,0,0,0}}};
        const auto Before=CaptureVisualOverrides(Overrides),Closure=CaptureVisualOverrideClosure(Before,Local);
        Require(Closure.size()==2&&VisualReadsOverride(Local[0],{-1,0,0})&&VisualReadsOverride(Local[0],{1,0,0})&&!VisualReadsOverride(Local[0],{2,0,0}),"regional closure includes exact normal halo and signed chunk boundaries");
        auto Changed=Overrides;Changed.at({100,0,0}).Digest=AssetContentId::Hash(std::vector<std::uint8_t>{4});
        const auto Remote=CaptureVisualOverrides(Changed);
        Require(ChangedVisualOverrides(Before,Remote)==std::vector<ChunkKey>{{100,0,0}}&&CaptureVisualOverrideClosure(Remote,Local)==Closure,"remote digest change preserves local immutable work");
        Changed.at({0,0,0}).Bytes.reset();const auto Clear=CaptureVisualOverrides(Changed);
        Require(CaptureVisualOverrideClosure(Clear,Local)!=Closure,"explicit durable clear invalidates affected immutable input");
        Changed.erase({0,0,0});Require(CaptureVisualOverrideClosure(CaptureVisualOverrides(Changed),Local)!=CaptureVisualOverrideClosure(Clear,Local),"override absence is distinct from explicit clear");
        const std::array<VisualTileKey,2> Transition{{Local[0],{1,0,0,3}}};
        auto Neighbor=Overrides;Neighbor.at({9,0,0}).Bytes.reset();
        Require(CaptureVisualOverrideClosure(CaptureVisualOverrides(Neighbor),Transition)!=CaptureVisualOverrideClosure(Before,Transition),"coarse transition neighbor belongs to regional admission fence");
        auto Pins=CaptureVisualOverridePins(Overrides,Local[0]);
        Require(Pins->size()==2&&GetVisualOverridePinBytes(*Pins)>=Bytes->capacity()+2*sizeof(SourceRegionMap::value_type),"queued snapshot retains and charges only intersecting descriptors and unique immutable compressed bytes");
        const auto Retained=GetVisualOverridePinBytes(*Pins);Overrides.clear();
        Require(Pins->at({0,0,0}).Bytes==Bytes&&GetVisualOverridePinBytes(*Pins)==Retained,"cancel/drain snapshot retains immutable content after source replacement");
    }
    void RegionalHierarchicalEdits() {
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"hierarchy-regional-edits"))));
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;const auto Camera=VisualCamera();const SpatialResidencyAudience Issuer{{12,1},4};
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"regional hierarchy policy admitted");
        const auto Data=[](const SourceGenerationRequest&R){std::vector<std::uint8_t> Result(35*35*35*6);std::size_t At{};
            for(std::size_t Z=0;Z<35;++Z)for(std::size_t Y=0;Y<35;++Y)for(std::size_t X=0;X<35;++X,At+=6){
                const auto WY=R.Bounds.Min.Y+std::int64_t(Y)*R.Stride;const auto D=std::int16_t(std::clamp(std::floor((double(WY)-14.25)*256/R.Stride),-1024.,1024.));
                const auto Bits=std::bit_cast<std::uint16_t>(D);Result[At]=Bits&255;Result[At+1]=Bits>>8;Result[At+2]=D<0?1:0;
            }return Result;};
        const auto Pump=[&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);if(const auto R=Test.Residency->TakeRequest(Issuer))Require(Test.Residency->Complete(R->Token,Issuer,Data(*R)).empty(),"regional source generation accepted");};
        Until([&]{Pump();const auto I=Test.Residency->GetInfo().Visual;return I.CoverageRoots&&I.CoveredRoots==I.CoverageRoots;});
        std::optional<SourceGenerationRequest> Pending;
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Pending=Test.Residency->TakeRequest(Issuer);return bool(Pending);});
        const auto Before=Test.Runtime->CaptureRender();Require(Before&&!Before->VisualTiles.empty(),"regional regression has real published horizon");
        Field Remote;auto RemoteEdit=Change(Remote,{100000,2,100000},{-1024,1});
        Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(RemoteEdit.GetPreview(),RemoteEdit.GetChanges()))),"independent remote durable override installed");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
        const auto Retained=Test.Runtime->CaptureRender();
        for(const auto&[K,V]:Before->VisualTiles){const auto At=Retained->VisualTiles.find(K);Require(At!=Retained->VisualTiles.end()&&At->second.Resource.Mesh==V.Resource.Mesh,"remote edit discarded unrelated converted horizon resource");}
        Require(Test.Residency->Complete(Pending->Token,Issuer,Data(*Pending)).empty(),"unrelated source revision invalidated live regional generator token");
        Until([&]{Pump();return Test.Residency->GetInfo().Visual.Jobs==0;});
        auto Next=Test.Runtime->CaptureRender();Require(Next&&!Next->VisualTiles.empty(),"regional horizon retained after queued work admission");
        const auto ProofBefore=Test.Residency->GetInfo().Visual.ProofTerminals;
        Require(ProofBefore>0,"regional fixture retained completed empty representations");
        Field Cavity;auto CavityEdit=Change(Cavity,{-480,-480,-480},{-1024,1});
        Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(CavityEdit.GetPreview(),CavityEdit.GetChanges()))),"empty proof input override installed");
        Test.Step();const auto ProofAfter=Test.Residency->GetInfo().Visual;
        Require(ProofAfter.ProofTerminals<ProofBefore&&ProofAfter.CoveredRoots<ProofAfter.CoverageRoots,"changed override kept a stale empty terminal or falsely complete root");
        const auto ProofWithdrawn=Test.Runtime->CaptureRender();
        for(const auto&[K,V]:Next->VisualTiles){const auto At=ProofWithdrawn->VisualTiles.find(K);Require(At!=ProofWithdrawn->VisualTiles.end()&&At->second.Resource.Mesh==V.Resource.Mesh,"empty-proof invalidation discarded unrelated nonempty horizon");}
        Until([&]{Pump();const auto I=Test.Residency->GetInfo().Visual;return I.CoverageRoots&&I.CoveredRoots==I.CoverageRoots;});
        Next=Test.Runtime->CaptureRender();
        const auto Chosen=Next->VisualTiles.begin()->first;
        // Only canonical source content is edited; source binding/lifetime and
        // distant renderer identities remain unchanged outside its read closure.
        Field Local;auto LocalEdit=Change(Local,{Chosen.X*Chosen.Span()+2,Chosen.Y*Chosen.Span()+2,Chosen.Z*Chosen.Span()+2},{-1024,1});
        Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(LocalEdit.GetPreview(),LocalEdit.GetChanges()))),"local durable override installed");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);const auto Invalidated=Test.Runtime->CaptureRender();
        Require(!Invalidated->VisualTiles.contains(Chosen),"affected tile survived regional override invalidation");
        std::size_t Unrelated{};const ChunkKey Edited=LocalEdit.GetChanges().front().Key;
        for(const auto&[K,V]:Next->VisualTiles)if(!VisualReadsOverride(K,Edited)){
            const auto At=Invalidated->VisualTiles.find(K);if(At!=Invalidated->VisualTiles.end()&&At->second.Resource.Mesh==V.Resource.Mesh)++Unrelated;
        }
        Require(Unrelated>0,"local edit restarted the entire distant horizon");
        Fixture Queued(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"hierarchy-regional-queued"))));
        Require(Queued.Runtime->ConfigureVisuals(&Policy,1),"queued regional policy admitted");
        std::optional<SourceGenerationRequest> Request;
        Until([&]{Queued.Step();Queued.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Request=Queued.Residency->TakeRequest(Issuer);return bool(Request);});
        Require(Queued.Residency->Complete(Request->Token,Issuer,Data(*Request)).empty(),"regional source work queued");
        Field Replacement;const SamplePoint Point{Request->Bounds.Min.X+Request->Stride,Request->Bounds.Min.Y+Request->Stride,Request->Bounds.Min.Z+Request->Stride};
        auto ReplacementEdit=Change(Replacement,Point,{-1024,1});
        Require(Queued.Source->Install(Take(Queued.Source->PrepareOverrides(ReplacementEdit.GetPreview(),ReplacementEdit.GetChanges()))),"queued work input override changed");
        Queued.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
        Require(Queued.Residency->Complete(Request->Token,Issuer,Data(*Request))=="Stale","affected old generation remained callable after regional edit");
        Until([&]{Queued.Step();return Queued.Residency->GetInfo().Visual.Jobs==0;});
        Require(Queued.Residency->GetInfo().Visual.Stale>0&&Queued.Residency->GetInfo().Visual.Ready==0,"queued stale regional result entered visual publication");
    }
    void HierarchicalPublicationBackpressure(){
        for(const auto Status:{EditStatus::RenderBytesExceeded,EditStatus::RenderChunksExceeded,EditStatus::ResidentGeometryBytesExceeded,EditStatus::CohortGeometryBytesExceeded})
            Require(IsVisualPublicationCapacityDenial(Status),"deterministic visual capacity denial was not eligible for backpressure");
        for(const auto Status:{EditStatus::Unavailable,EditStatus::LimitExceeded,EditStatus::Stale,EditStatus::Canceled,EditStatus::PreparationFailed,EditStatus::InvalidInput})
            Require(!IsVisualPublicationCapacityDenial(Status),"transient permit allocation or stale-input failure became permanent backpressure");
        constexpr std::size_t MiB=1024u*1024u;
        {
            // Exhaust the shared process ledger using other owners, without
            // changing this source's policy, inputs or local capacity revision.
            auto Triangle=std::make_shared<SurfaceMesh>();Triangle->Vertices={{{0,0,0},{0,1,0},1},{{1,0,0},{0,1,0},1},{{0,0,1},{0,1,0},1}};Triangle->Indices={0,2,1};
            const std::array<VisualTilePublicationCandidate,1>Change{VisualTilePublicationCandidate{{0,0,0,0},Triangle}};
            std::vector<std::unique_ptr<RenderStage>>Owners;std::vector<std::shared_ptr<PublicationPreparation>>Permits;
            for(unsigned I=0;I<4;++I){Owners.push_back(std::make_unique<RenderStage>(ObjectId{900+I,1}));
                auto P=Owners.back()->ReserveVisualTiles({},Change,std::min(RenderStage::MaximumBytes,60*MiB),0,4*MiB);
                Require(P&&*P,"other owner reserves bounded shared visual preparation ledger");Permits.push_back(*P);}
            Fixture Shared(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"shared-publication-ledger"))));
            const SpatialResidencyAudience Audience{{12,1},4};auto View=VisualCamera();View.FarPlane=32;
            auto Envelope=VisualPolicy();Envelope.HierarchicalTerrain=true;Envelope.ResidentGeometryBudget=64*MiB;
            Envelope.TerrainResidentGeometryBudget=40*MiB;Envelope.PreparedGeometryBudget=16*MiB;Envelope.TerrainPreparedGeometryBudget=8*MiB;
            Require(Shared.Runtime->ConfigureVisuals(&Envelope,1),"shared ledger source envelope admitted");
            std::size_t Requests{};
            const auto Pump=[&](bool Produce){Shared.Step();Shared.Residency->UpdateVisualDemand(View,640,360,&Envelope,1);
                if(Produce)if(const auto R=Shared.Residency->TakeRequest(Audience)){
                    ++Requests;const auto Side=R->SamplesPerAxis;std::vector<std::uint8_t>Data(Side*Side*Side*6);
                    for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                        const auto WY=R->Bounds.Min.Y+std::int64_t(Y)*R->Stride;const auto D=std::int16_t(std::clamp(std::floor((double(WY)-14.25)*256/R->Stride),-1024.,1024.));
                        const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=((Z*Side+Y)*Side+X)*6;
                        Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;
                    }Require(Shared.Residency->Complete(R->Token,Audience,Data).empty(),"shared ledger source callback accepted");
                }};
            Until([&]{Pump(true);const auto I=Shared.Residency->GetInfo().Visual;return Requests>=8&&I.Jobs==0;});
            const auto Capacity=Shared.Runtime->GetVisualCapacityRevision();
            for(unsigned I=0;I<16;++I)Pump(false);
            const auto Blocked=Shared.Residency->GetInfo().Visual;
            Require(Blocked.Ready==0&&Blocked.PublicationJobs==0&&Blocked.PublicationDenials==0&&Blocked.PublicationSuppressed==0&&Blocked.Failures==0,
                "shared process permit exhaustion was remembered as a permanent local denial");
            Permits.front().reset();
            Require(Shared.Runtime->GetVisualCapacityRevision()==Capacity,"other-owner permit release changed local source capacity revision");
            Until([&]{Pump(false);const auto I=Shared.Residency->GetInfo().Visual;return I.Ready>0&&I.PublicationJobs==0;});
            Require(Shared.Residency->GetInfo().Visual.PublicationDenials==0&&Shared.Residency->GetInfo().Visual.Failures==0,
                "unchanged source did not recover naturally after another owner's preparation permit released");
        }
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"publication-backpressure"))));
        const SpatialResidencyAudience Issuer{{12,1},4};
        auto Camera=VisualCamera();Camera.FarPlane=32;
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;Policy.ResidentGeometryBudget=4*MiB;
        Policy.TerrainResidentGeometryBudget=2*MiB;Policy.PreparedGeometryBudget=16*MiB;Policy.TerrainPreparedGeometryBudget=8*MiB;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"small but supported visual capacity profile admitted");
        std::size_t Requests{};bool FillingSeed=true;
        const auto Pump=[&](bool Produce,std::uint64_t Revision=1){
            Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,Revision);
            const auto Current=Test.Residency->GetInfo().Visual;
            const bool SeedComplete=FillingSeed&&Current.Ready>0&&Current.CoverageRoots>0&&Current.CoveredRoots==Current.CoverageRoots;
            if(Produce&&!SeedComplete&&(Revision!=1||Current.PublicationDenials==0))if(const auto R=Test.Residency->TakeRequest(Issuer)){
                ++Requests;const auto Side=R->SamplesPerAxis;std::vector<std::uint8_t>Data(Side*Side*Side*6);
                for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                    const auto WX=R->Bounds.Min.X+std::int64_t(X)*R->Stride,WY=R->Bounds.Min.Y+std::int64_t(Y)*R->Stride,WZ=R->Bounds.Min.Z+std::int64_t(Z)*R->Stride;
                    const auto LocalX=(WX%32+32)%32,LocalZ=(WZ%32+32)%32;
                    // One coherent canonical function: coarse even-X samples
                    // are flat. Fine corrugation stays inside the cell so all
                    // boundary values and normals still join the coarse plane.
                    const auto Height=WX%2!=0&&LocalX>=2&&LocalX<=29&&LocalZ>=2&&LocalZ<=29?21.25:14.25;
                    const auto D=std::int16_t(std::clamp(std::floor((double(WY)-Height)*256/R->Stride),-1024.,1024.));
                    const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=((Z*Side+Y)*Side+X)*6;
                    Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;
                }
                Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"backpressure exact source callback accepted");
            }
        };
        Until([&]{Pump(true);const auto I=Test.Residency->GetInfo().Visual;return I.Ready>0&&I.CoverageRoots>0&&I.CoveredRoots==I.CoverageRoots&&I.Jobs==0;});
        Require(Test.Residency->GetInfo().Visual.Failures==0,"coarse backpressure seed failed before establishing actual old cover");
        FillingSeed=false;
        // A real physical contour makes the dense canonical collar mandatory.
        // It is inside one root, away from the unrelated old coarse roots.
        Test.Areas={Area({1,0,1})};Require(Test.Residency->SetDemand(Test.Areas),"physical demand makes exact dense collar mandatory");
        try{Until([&]{Pump(Test.Residency->GetInfo().Visual.PublicationDenials==0);return Test.Residency->GetInfo().Visual.PublicationSuppressed>0;});}
        catch(...){const auto I=Test.Residency->GetInfo().Visual;std::cerr<<"[Terrain:PublicationBackpressure] Requests="<<Requests<<" Denials="<<I.PublicationDenials<<" Suppressed="<<I.PublicationSuppressed<<" Failures="<<I.Failures<<" Ready="<<I.Ready<<" Jobs="<<I.Jobs<<" Bytes="<<I.Bytes<<'\n';throw;}
        const auto Before=Test.Residency->GetInfo().Visual;const auto Render=Test.Runtime->CaptureRender();
        if(!(Before.PublicationDenials>0&&Before.Failures==0&&Before.PublicationJobs==0&&Render&&!Render->VisualTiles.empty()))
            std::cerr<<"[Terrain:PublicationBackpressure] Requests="<<Requests<<" Denials="<<Before.PublicationDenials<<" Suppressed="<<Before.PublicationSuppressed
                <<" Failures="<<Before.Failures<<" PublicationJobs="<<Before.PublicationJobs<<" Jobs="<<Before.Jobs<<" Ready="<<Before.Ready
                <<" VisualDraws="<<(Render?Render->VisualTiles.size():0)<<" VerifiedFine="<<Test.Residency->GetInfo().VerifiedFineChunks<<'\n';
        Require(Before.PublicationDenials>0&&Before.Failures==0&&Before.PublicationJobs==0&&Render&&!Render->VisualTiles.empty(),
            "capacity denial either failed source work, kept a preparation permit or discarded old actual cover");
        for(unsigned I=0;I<32;++I){Pump(false);const auto Current=Test.Residency->GetInfo().Visual;
            Require(Current.PublicationJobs==0&&Current.PublicationDenials==Before.PublicationDenials&&Current.Failures==Before.Failures,
                "unchanged denied candidate scheduled another publication worker or changed source failure authority");}
        Require(Test.Residency->GetInfo().Visual.PublicationSuppressed>Before.PublicationSuppressed&&Test.Runtime->CaptureRender()==Render,
            "backpressure did not preserve old converted snapshot while suppressing repeated preparation");
        Field Remote;auto Edit=Change(Remote,{100000,2,100000},{-1024,1});
        Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),"unrelated source revision installed during backpressure");
        for(unsigned I=0;I<16;++I)Pump(false);
        const auto Unrelated=Test.Residency->GetInfo().Visual;
        Require(Unrelated.PublicationDenials==Before.PublicationDenials&&Unrelated.PublicationSuppressed>Before.PublicationSuppressed&&
            Test.Runtime->CaptureRender()==Render,"unrelated source edit reset exact publication backpressure or old cover");
        Policy.ResidentGeometryBudget=64*MiB;Policy.TerrainResidentGeometryBudget=40*MiB;
        Require(Test.Runtime->ConfigureVisuals(&Policy,2),"larger explicit visual envelope admitted");
        Until([&]{Pump(true,2);const auto I=Test.Residency->GetInfo().Visual;return I.Publications>Before.Publications&&I.Ready>0&&I.PublicationJobs==0;});
        Require(Test.Residency->GetInfo().Visual.Failures==Before.Failures,"reopening after relevant envelope change cleared or invented source failures");
    }
    void DenseAuthoredVisualReadBudget(){
        constexpr std::size_t MiB=1024u*1024u,Page=32u*32u*32u;
        Require(GetSourceVisualPayloadBudget(16*MiB,4*MiB)==64*MiB&&GetSourceVisualPayloadBudget(24*MiB,4*MiB)==64*MiB&&
            GetSourceVisualPayloadBudget(40*MiB,8*MiB)==64*MiB&&GetSourceVisualPayloadBudget(40*MiB,24*MiB)==64*MiB&&
            GetSourceVisualPayloadBudget(80*MiB,16*MiB)==96*MiB&&GetSourceVisualPayloadBudget(80*MiB,24*MiB)==104*MiB&&
            GetSourceVisualPayloadBudget(127*MiB,31*MiB)==128*MiB,"source retained payload follows explicit selected reservations within fixed64/128MiB bounds");
        Require(GetSourceVisualPayloadBudget(SIZE_MAX,SIZE_MAX)==128*MiB&&GetSourceVisualPayloadBudget(1,SIZE_MAX)==128*MiB&&
            FitsSourceVisualPayload(88*MiB,8*MiB,96*MiB)&&!FitsSourceVisualPayload(88*MiB+1,8*MiB,96*MiB)&&
            !FitsSourceVisualPayload(SIZE_MAX,1,96*MiB)&&!FitsSourceVisualPayload(1,SIZE_MAX,96*MiB),"source payload limit addition and reservation subtraction cannot overflow");
        Require(!FitsSourceVisualPayload(58'940'697,8*MiB,64*MiB)&&FitsSourceVisualPayload(58'940'697,8*MiB,96*MiB)&&
            GetSourceVisualWorkBudget(16*MiB)==8*MiB,"captured convergence payload is admitted by calibrated retained budget without raising worker scratch");
        Require(GetSourceVisualWorkBudget(3*MiB)==0&&GetSourceVisualWorkBudget(4*MiB)==4*MiB&&GetSourceVisualWorkBudget(7*MiB)==4*MiB&&
            GetSourceVisualWorkBudget(8*MiB)==8*MiB&&GetSourceVisualWorkBudget(32*MiB)==8*MiB,"source worker allowance is bounded by explicit selected reservation");
        const auto Geometry=2*(sizeof(SurfaceMesh)+MaximumPackedVisualMeshVertices*sizeof(SurfaceVertex)+MaximumPackedVisualMeshIndices*sizeof(std::uint32_t))+35u*35u*35u*sizeof(MaterialId);
        const auto DenseLive=Geometry+35u*35u*35u*sizeof(Sample)+sizeof(VisualTileFaces)+MaximumVisualAuthoredSampleCacheBytes;
        const auto DensePeak=GetVisualAuthoredReadWorkBytes(DenseLive,Page*sizeof(Sample),MaximumChunkArtifactBytes);
        const auto SparsePeak=GetVisualAuthoredReadWorkBytes(35u*35u*35u*sizeof(Sample)+sizeof(VisualTileFaces)+MaximumVisualAuthoredSampleCacheBytes+16384,Page*sizeof(Sample),MaximumChunkArtifactBytes);
        Require(DensePeak>4*MiB&&DensePeak<=8*MiB&&SparsePeak<4*MiB,"dense reconstruction read overlap requires captured8MiB while sparse legacy fits4MiB");
        Require(GetVisualAuthoredReadWorkBytes(0,0,MaximumChunkArtifactBytes+1)==std::numeric_limits<std::size_t>::max(),"oversized encoded read cannot bypass work preflight");
        Archive Files;Field Author;std::vector<SampleWrite>Writes;Writes.reserve(Page);
        for(int Z=0;Z<32;++Z)for(int Y=0;Y<32;++Y)for(int X=0;X<32;++X){const auto H=X%2?14.25:9.25;
            const auto D=std::int16_t(std::clamp(std::floor((Y-H)*256),-1024.,1024.));Writes.push_back({{X,Y,Z},{D,D<0?1u:0u}});}
        Take(Author.Commit(Take(Field::Prepare(Take(Author.Capture(std::array{ChunkKey{}})),Writes))));
        constexpr ProjectId Project{{1,9,6,4}};const auto Dataset=GetTerrainDatasetId(Project);
        const auto Capture=Take(CaptureTerrain(Author,Project,Dataset));Files.Add(Capture);
        const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,Dataset));
        auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"dense-read-budget"),Manifest,Files.Reader()));
        const auto Reads=Files.Reads.load();std::vector<Sample>Output{AirSample};
        const auto Read=[&](std::size_t Budget)->SurfaceStatus{
            if(GetVisualAuthoredReadWorkBytes(DenseLive,Page*sizeof(Sample),MaximumChunkArtifactBytes)>Budget)return SurfaceStatus::WorkLimit;
            auto Encoded=Source->ReadAuthored({});if(!Encoded||!Encoded->Bytes)return SurfaceStatus::InvalidInput;
            auto Decoded=DecodeChunk(*Encoded->Bytes,{},{});if(!Decoded)return SurfaceStatus::InvalidInput;
            std::vector<Sample>Next(Page,AirSample);for(const auto&W:Decoded->Writes)Next[std::size_t(W.Point.X+32*(W.Point.Y+32*W.Point.Z))]=W.Value;
            Output=std::move(Next);return SurfaceStatus::Success;
        };
        Require(Read(4*MiB)==SurfaceStatus::WorkLimit&&Files.Reads.load()==Reads&&Output==std::vector<Sample>{AirSample},"dense denied read invokes no reader decode or output allocation");
        Require(Read(8*MiB)==SurfaceStatus::Success&&Files.Reads.load()>Reads&&Output.size()==Page,"selected8MiB admits verified exact authored decode");
        for(std::size_t I=0;I<Page;++I)Require(Output[I]==Writes[I].Value,"bounded authored read changed canonical density or material contents");
        Fixture Held(Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"retired-work-budget"),TerrainManifest{Project,{4,5},{},{}})));
        struct Blockers{std::atomic<unsigned>Started{};std::atomic<bool>Release{};~Blockers(){Release.store(true);}};
        auto Gate=std::make_shared<Blockers>();struct Release{std::shared_ptr<Blockers>G;~Release(){G->Release.store(true);}}Cleanup{Gate};
        for(unsigned I=0;I<2;++I)Held.Runtime->QueueSourceRead([Gate]{Gate->Started.fetch_add(1);while(!Gate->Release.load())std::this_thread::sleep_for(1ms);});
        Until([&]{return Gate->Started.load()==2;});
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;Policy.ResidentGeometryBudget=128*MiB;Policy.PreparedGeometryBudget=32*MiB;
        Policy.TerrainResidentGeometryBudget=80*MiB;Policy.TerrainPreparedGeometryBudget=16*MiB;
        auto Camera=VisualCamera();Require(Held.Runtime->ConfigureVisuals(&Policy,1),"queued8MiB source policy admitted");
        Until([&]{Held.Step();Held.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);return Held.Residency->GetInfo().Visual.Jobs>0;});
        Require(Held.Residency->GetInfo().Visual.Bytes>=8*MiB,"queued source job did not capture selected8MiB work reservation");
        auto Disabled=Policy;Disabled.Enabled=false;Disabled.ResidentGeometryBudget=64*MiB;Disabled.TerrainResidentGeometryBudget=40*MiB;
        Disabled.PreparedGeometryBudget=8*MiB;Disabled.TerrainPreparedGeometryBudget=4*MiB;
        Require(GetSourceVisualPayloadBudget(Policy.GetTerrainResidentGeometryBudget(),Policy.GetTerrainPreparedGeometryBudget())==96*MiB&&
            GetSourceVisualPayloadBudget(Disabled.GetTerrainResidentGeometryBudget(),Disabled.GetTerrainPreparedGeometryBudget())==64*MiB,"live policy fixture lowers retained allowance without changing already captured job ownership");
        Require(Held.Runtime->ConfigureVisuals(&Disabled,2),"replacement4MiB policy admitted");Held.Residency->UpdateVisualDemand(Camera,640,360,&Disabled,2);
        Require(Held.Residency->GetInfo().Visual.Jobs==1&&Held.Residency->GetInfo().Visual.Bytes>=8*MiB,"policy reset undercharged canceled queued work using the replacement reservation");
        Gate->Release.store(true);Until([&]{Held.Step();return Held.Residency->GetInfo().Visual.Jobs==0;});
        Require(Held.Residency->GetInfo().Visual.Bytes<8*MiB,"retired worker allowance remained charged after owned drain");
        Fixture Retry(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"payload-profile-retry"))));
        const SpatialResidencyAudience Issuer{{12,1},4};std::optional<SourceGenerationRequest>Request;
        Require(Retry.Runtime->ConfigureVisuals(&Policy,1),"profile retry source configured");
        const auto Poll=[&]{Retry.Step();Retry.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);};
        Until([&]{Poll();Request=Retry.Residency->TakeRequest(Issuer);return Request.has_value();});
        const auto OldToken=Request->Token;Require(Retry.Residency->FailRequest(OldToken,Issuer),"producer failure remains explicit under larger payload profile");
        const auto Failed=Retry.Residency->GetInfo().Visual.Failures;
        Require(Failed>0&&Retry.Residency->RetryFailures()==1,"existing source retry contract did not reopen the failed generation");
        Until([&]{Poll();Request=Retry.Residency->TakeRequest(Issuer);return Request.has_value();});
        Require(Request->Token!=OldToken,"controlled retry reused stale source authority");
        std::vector<std::uint8_t>Air(Request->SamplesPerAxis*Request->SamplesPerAxis*Request->SamplesPerAxis*6);
        Require(Retry.Residency->Complete(Request->Token,Issuer,Air).empty(),"retried source result admitted under profiled payload envelope");
        Until([&]{Poll();const auto I=Retry.Residency->GetInfo().Visual;return I.CoveredTiles>0&&I.Jobs==0;});
        Require(Retry.Residency->GetInfo().Visual.Failures==Failed,"successful retry hid the earlier source failure");
        auto Reduced=Disabled;Reduced.Enabled=true;
        Require(Retry.Runtime->ConfigureVisuals(&Reduced,2),"lower live payload profile admitted");Retry.Residency->UpdateVisualDemand(Camera,640,360,&Reduced,2);
        Require(Retry.Residency->GetInfo().Visual.Failures==Failed&&Retry.Residency->Complete(Request->Token,Issuer,Air)=="Stale",
            "live profile change cleared failure history or accepted retired source generation");
    }
    void QueuedHierarchyPublicationFences(){
        struct Gate{std::atomic<bool>Started{},Released{},Finished{};};
        struct ReleaseGates{std::vector<std::shared_ptr<Gate>>All;~ReleaseGates(){for(const auto&G:All)G->Released.store(true);}};
        const SpatialResidencyAudience Issuer{{12,1},4};
        for(unsigned Mode=0;Mode<4;++Mode){
            Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"queued-publication-"+std::to_string(Mode)))));
            const auto Wait=[&](std::string_view Phase,auto Done){try{Until(Done);}catch(...){const auto I=Test.Residency->GetInfo();
                std::cerr<<"[Terrain:PublicationFixture] Mode="<<Mode<<" Phase="<<Phase<<" Jobs="<<I.Visual.Jobs<<" PublicationJobs="<<I.Visual.PublicationJobs
                    <<" Ready="<<I.Visual.Ready<<" Roots="<<I.Visual.CoveredRoots<<'/'<<I.Visual.CoverageRoots<<" Failures="<<I.Visual.Failures<<'\n';throw;}};
            ReleaseGates Gates;auto Camera=VisualCamera();Camera.FarPlane=64;
            auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;Policy.MaximumDistance=128;
            Policy.ResidentGeometryBudget=64*1024*1024;Policy.PreparedGeometryBudget=16*1024*1024;
            Policy.TerrainResidentGeometryBudget=40*1024*1024;Policy.TerrainPreparedGeometryBudget=8*1024*1024;
            Require(Test.Runtime->ConfigureVisuals(&Policy,1),"queued publication policy admitted");
            if(Mode==3)Test.Areas={Area({0,0,0})};
            const auto Data=[](const SourceGenerationRequest&R){const auto Side=R.SamplesPerAxis;std::vector<std::uint8_t> Bytes(Side*Side*Side*6);
                for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                    const auto WY=R.Bounds.Min.Y+std::int64_t(Y)*R.Stride;const auto D=std::int16_t(std::clamp(std::floor((double(WY)-14.25)*256/R.Stride),-1024.,1024.));
                    const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=((Z*Side+Y)*Side+X)*6;
                    Bytes[At]=Bits&255;Bytes[At+1]=Bits>>8;Bytes[At+2]=D<0?1:0;
                }return Bytes;};
            std::optional<SourceGenerationRequest>Last;bool RequiredRequested=false,RequiredVolumeRequested=false;
            const auto Pump=[&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
                if(const auto R=Test.Residency->TakeRequest(Issuer)){
                    if(Mode==3&&R->Visual&&!RequiredRequested){
                        const auto Fine=Test.Runtime->CapturePhysicalRender();const auto Collar=Fine?CaptureVisualPhysicalCollar(*Fine,{}):std::nullopt;
                        const VisualTileKey K{(R->Bounds.Min.X+R->Stride)/(32*R->Stride),(R->Bounds.Min.Y+R->Stride)/(32*R->Stride),(R->Bounds.Min.Z+R->Stride)/(32*R->Stride),R->Level};
                        Require(R->Level==0&&Collar&&std::ranges::find(*Collar,K)!=Collar->end(),"canonical required contour request was starved behind unrelated coarse root or sibling proofs");RequiredRequested=true;
                    }
                    if(Mode==3&&R->Visual&&!RequiredVolumeRequested){
                        const auto Fine=Test.Runtime->CapturePhysicalRender();const auto Collar=Fine?CaptureVisualPhysicalCollar(*Fine,{}):std::nullopt;
                        VisualTileKey K{(R->Bounds.Min.X+R->Stride)/(32*R->Stride),(R->Bounds.Min.Y+R->Stride)/(32*R->Stride),(R->Bounds.Min.Z+R->Stride)/(32*R->Stride),R->Level};
                        if(Collar&&(R->Level!=0||std::ranges::find(*Collar,K)==Collar->end())){
                            // Required roots use the tight64m root span here.
                            const auto Half=[](std::int64_t V){return V/2-(V%2<0);};
                            while(K.Level<1)K={Half(K.X),Half(K.Y),Half(K.Z),std::uint8_t(K.Level+1)};
                            Require(std::ranges::any_of(*Collar,[&](auto F){return K.Contains(F);}),"unrelated root work preempted completion of the ready canonical collar's root volume");RequiredVolumeRequested=true;
                        }
                    }
                    Last=*R;Require(Test.Residency->Complete(R->Token,Issuer,Data(*R)).empty(),"queued publication source callback accepted");}};
            Wait("initial-cover",[&]{Pump();const auto R=Test.Runtime->CaptureRender();return R&&!R->VisualTiles.empty()&&(Mode!=3||Test.Residency->GetInfo().VerifiedFineChunks>0);});
            const auto Hold=[&]{auto G=std::make_shared<Gate>();Gates.All.push_back(G);Test.Runtime->QueueSourceRead([G]{G->Started.store(true);while(!G->Released.load())std::this_thread::sleep_for(1ms);G->Finished.store(true);});return G;};
            std::shared_ptr<Gate>First,Second;
            if(Mode!=3){First=Hold();Wait("first-worker-barrier",[&]{return First->Started.load();});
                Second=Hold();Wait("second-worker-barrier",[&]{return Second->Started.load();});
                Wait("queued-publication",[&]{
                    Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
                    // Observe every iteration. Source callbacks are correctly
                    // unavailable once a publication has been queued.
                    if(Test.Residency->GetInfo().Visual.PublicationJobs)return true;
                    if(const auto R=Test.Residency->TakeRequest(Issuer)){
                        Last=*R;Require(Test.Residency->Complete(R->Token,Issuer,Data(*R)).empty(),"queued fence input accepted before worker barrier");
                    }
                    if(Test.Residency->GetInfo().Visual.Jobs){
                        // A source or seam job is ahead of this barrier in the
                        // existing FIFO. Run it, then stop the worker again
                        // before Main can enqueue its publication preparation.
                        auto Next=Hold();Second->Released.store(true);
                        Wait("advance-source-barrier",[&]{return Next->Started.load();});Second=std::move(Next);
                    }
                    return false;
                });
                Require(First->Started.load()&&Second->Started.load()&&!First->Released.load()&&!Second->Released.load(),"publication was not queued behind both owned worker barriers");
            }else Wait("physical-publication",[&]{Pump();return Test.Residency->GetInfo().Visual.PublicationJobs>0;});
            const auto Before=Test.Runtime->CaptureRender();const auto Info=Test.Residency->GetInfo().Visual;
            Require(Last&&Before&&Info.PublicationJobs==1&&Info.PublicationReservedBytes>0&&Info.PublicationPreparedBytes<=Info.PublicationReservedBytes,"publication diagnostics distinguish bounded owned preparation");
            Require(!Test.Residency->TakeRequest(Issuer),"source callbacks continue while publication owns pending worker reservation");
            if(Mode<2){
                const SamplePoint Point=Mode==0?SamplePoint{100000,2,100000}:SamplePoint{Last->Bounds.Min.X+17*Last->Stride,Last->Bounds.Min.Y+17*Last->Stride,Last->Bounds.Min.Z+17*Last->Stride};
                Field EditField;auto Edit=Change(EditField,Point,{-1024,1});
                Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),"queued publication override mutation installed");
                Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
                const auto Held=Test.Runtime->CaptureRender();
                for(const auto&[K,V]:Before->VisualTiles)if(!VisualReadsOverride(K,GetChunkKey(Point))){const auto At=Held->VisualTiles.find(K);Require(At!=Held->VisualTiles.end()&&At->second.Resource.Mesh==V.Resource.Mesh,"queued regional mutation discarded unrelated actual cover");}
            }else if(Mode==2){
                Require(Test.Runtime->ConfigureVisuals(&Policy,2),"queued policy lifetime change admitted");
                Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,2);
            }else{
                const auto PhysicalBefore=Test.Runtime->CapturePhysicalRender();
                Require(PhysicalBefore&&!PhysicalBefore->Chunks.empty(),"physical fence fixture has no verified presentation to withdraw");
                Test.Areas.clear();Require(Test.Residency->SetDemand(Test.Areas),"queued publication physical demand withdrawal admitted");
                const auto Withdrawn=Test.Runtime->CapturePhysicalRender();
                Require(Withdrawn&&Withdrawn->Chunks.empty()&&Withdrawn!=PhysicalBefore,"physical demand withdrawal retained the old verified presentation identity");
                // Before recomputing demand, the old collar cannot describe
                // the actual physical snapshot. The refreshed logical source
                // may validly operate without any physical presentation.
                const auto Invalidated=Test.Residency->GetInfo().Visual;
                Require(!Invalidated.Available&&Invalidated.CoveredRoots==0,"physical withdrawal reported the old collar as current cover");
                Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            }
            if(Mode!=3){Require(Test.Residency->GetInfo().Visual.PublicationJobs==1&&!Test.Residency->TakeRequest(Issuer),"cancellation dropped still-queued input pins or reopened source work before drain");
                Second->Released.store(true);First->Released.store(true);}
            const auto Stale=Info.Stale,Publications=Info.Publications;
            Wait("publication-drain",[&]{Test.Step();return Test.Residency->GetInfo().Visual.PublicationJobs==0;});
            const auto After=Test.Residency->GetInfo().Visual;
            if(Mode==0)Require(After.Publications>Publications&&After.Stale==Stale,"unrelated source revision invalidated immutable publication inputs");
            else Require(After.Stale>Stale,"affected override policy or physical snapshot admitted a stale prepared cohort");
            if(Mode==3)Require(RequiredRequested&&RequiredVolumeRequested,"physical collar fixture did not inspect canonical and complete-root request order");
            Require(After.PublicationPreparedBytes==0&&After.PublicationReservedBytes==0,"completed or canceled publication retained its reservation diagnostics");
        }
    }
    void HighVisualPlanCapacity(){
        constexpr std::size_t MiB=1024u*1024u;const auto High=GetSourceVisualCapacity(80*MiB),Balanced=GetSourceVisualCapacity(40*MiB);
        Require(High==SourceVisualCapacity{768,1024,2048}&&GetSourceVisualCapacity(79*MiB)==Balanced,"high profile keeps explicit finite logical planning bounds");
        // Exact canonical collar from CompletionViews256-19. Unknown immutable
        // faces must conservatively balance; no invented air certificates fit it.
        const std::array<VisualTileKey,28> Required{{{-8,0,-7,0},{-8,0,-6,0},{-8,0,-5,0},{-8,0,-4,0},{-8,0,-3,0},{-7,-1,-5,0},{-7,-1,-4,0},{-7,-1,-3,0},{-7,0,-7,0},{-7,0,-3,0},{-6,-1,-7,0},{-6,-1,-6,0},{-6,-1,-5,0},{-6,-1,-4,0},{-6,0,-7,0},{-6,0,-3,0},{-5,-1,-6,0},{-5,-1,-4,0},{-5,-1,-3,0},{-5,0,-7,0},{-5,0,-3,0},{-4,-1,-6,0},{-4,-1,-4,0},{-4,0,-7,0},{-4,0,-6,0},{-4,0,-5,0},{-4,0,-4,0},{-4,0,-3,0}}};
        const std::array<VisualTileKey,1> Rejected{{{-1,-1,-1,1}}};
        const auto Build=[&](double Distance,SourceVisualCapacity C,std::span<const VisualTileKey>Forced){return VisualTilePlan::Build({-190,17,-154},Distance,1.,C.Leaves,Forced,Required,[](auto,auto){return true;},[](auto){return false;},0,C.Records,C.Certificates);};
        const auto Before=Build(256,Balanced,{});Require(Before&&!Before->RequiredComplete&&Before->CapacityLimited,"measured320-leaf profile must reproduce unknown-face canonical collar denial");
        for(const auto Distance:{256.,512.,1024.}){
            const auto Plan=Build(Distance,High,Rejected);
            Require(Plan&&Plan->RequiredComplete&&Plan->RefinementComplete&&Plan->Leaves.size()<=High.Leaves,"high bounded profile does not fit measured canonical collar and exact rejected refinement");
            Require(std::ranges::all_of(Required,[&](auto K){return std::ranges::find(Plan->Leaves,K)!=Plan->Leaves.end();})&&
                std::ranges::none_of(Plan->Leaves,[&](auto K){return K.Contains(Rejected[0]);}),"known rejected coarse fallback became a complete canonical or refinement proof");
            std::int64_t RootVolume{},LeafVolume{};std::set<VisualTileKey>Records;
            for(const auto&R:Plan->Roots)RootVolume+=R.Span()*R.Span()*R.Span();
            for(auto K:Plan->Leaves){LeafVolume+=K.Span()*K.Span()*K.Span();Records.insert(K);
                const auto Half=[](std::int64_t V){return V/2-(V%2<0);};while(K.Level<Plan->Roots.front().Level){K={Half(K.X),Half(K.Y),Half(K.Z),std::uint8_t(K.Level+1)};Records.insert(K);}}
            Require(RootVolume==LeafVolume&&Records.size()<=High.Records&&MaximumRenderTerrainChunks==512&&SourceVisualResidency::MaximumBytes==MinimumSourceVisualPayloadBytes&&
                GetSourceVisualPayloadBudget(80*MiB,16*MiB)==96*MiB&&MaximumSourceVisualPayloadBytes==128*MiB,
                "high logical plan omitted root volume or violated renderer and profiled source limits");
        }
        const auto Limited=VisualTilePlan::Build({0,0,0},32,1.,8,Rejected,{},[](auto,auto){return true;},[](auto){return false;},0,256,512);
        Require(Limited&&Limited->RequiredComplete&&!Limited->RefinementComplete&&Limited->CapacityLimited,
            "denied forced split was incorrectly certified complete merely because no canonical collar was missing");
        const bool Rehydrated=PreserveVisualRefinement(true,false);
        Require(Rehydrated&&PreserveVisualRefinement(false,true)&&!PreserveVisualRefinement(false,false),"same-source cache rehydration erased known exact refinement need");
    }
    void HierarchicalPhysicalCollar(std::string_view ResourceProfile="Legacy") {
        {
            constexpr std::size_t MiB=1024u*1024u;
            auto Profile=VisualPolicy();Profile.HierarchicalTerrain=true;
            Require(GetCombinedTerrainRenderLimit(nullptr)==32*MiB&&GetCombinedTerrainRenderLimit(&Profile)==32*MiB,"legacy converted Terrain ceiling remains explicit32MiB");
            Profile.TerrainResidentGeometryBudget=24*MiB;
            Require(GetCombinedTerrainRenderLimit(&Profile)==56*MiB,"explicit Compact reserves unchangedfine32 plus optional24");
            Profile.ResidentGeometryBudget=64*MiB;Profile.TerrainResidentGeometryBudget=40*MiB;
            Require(GetCombinedTerrainRenderLimit(&Profile)==72*MiB,"explicit Balanced converted ceiling preserves fine guarantee");
            Profile.ResidentGeometryBudget=128*MiB;Profile.TerrainResidentGeometryBudget=80*MiB;
            Require(GetCombinedTerrainRenderLimit(&Profile)==112*MiB,"explicit High converted ceiling stays bounded");
            Profile.TerrainResidentGeometryBudget=127*MiB;
            Require(GetCombinedTerrainRenderLimit(&Profile)==128*MiB,"converted ceiling clamps at its separate native maximum");
            Profile.ResidentGeometryBudget=192*MiB;Profile.TerrainResidentGeometryBudget=160*MiB;
            Require(Profile.IsValid()&&Profile.GetBlockGridResidentGeometryBudget()==32*MiB&&
                GetCombinedTerrainRenderLimit(&Profile)==128*MiB&&
                GetSourceVisualPayloadBudget(Profile.GetTerrainResidentGeometryBudget(),16*MiB)==128*MiB,
                "calibrated High keeps converted/source ceilings independent and guarantees32MiB scenery");
            Profile.ResidentGeometryBudget=128*MiB;Profile.TerrainResidentGeometryBudget=128*MiB;
            Require(GetCombinedTerrainRenderLimit(&Profile)==32*MiB,"invalid profiles cannot enlarge private converted allowance");
        }
        {
            Fixture Overflow(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"coarse-extraction-overflow"))));
            const SpatialResidencyAudience Issuer{{12,1},4};auto Camera=VisualCamera();Camera.FarPlane=32;
            auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;Policy.MaximumDistance=64;
            Require(Overflow.Runtime->ConfigureVisuals(&Policy,1),"coarse overflow fixture policy");
            std::optional<VisualTileKey> Complex;bool FinerRequest=false;
            Until([&]{
                Overflow.Step();Overflow.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
                if(const auto R=Overflow.Residency->TakeRequest(Issuer)){
                    const VisualTileKey K{(R->Bounds.Min.X+R->Stride)/(32*R->Stride),(R->Bounds.Min.Y+R->Stride)/(32*R->Stride),(R->Bounds.Min.Z+R->Stride)/(32*R->Stride),R->Level};
                    if(Complex&&K.Level<Complex->Level&&Complex->Contains(K)){FinerRequest=true;return true;}
                    const bool Stress=!Complex&&R->Visual&&R->Level>0;if(Stress)Complex=K;
                    const auto Side=R->SamplesPerAxis;std::vector<std::uint8_t> Data(Side*Side*Side*6);
                    for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                        const auto WY=R->Bounds.Min.Y+std::int64_t(Y)*R->Stride;
                        const auto D=Stress?std::int16_t(((X+Y+Z)&1)?-128:128):std::int16_t(std::clamp(std::int64_t(WY*256-64),std::int64_t(-1024),std::int64_t(1024)));
                        const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=((Z*Side+Y)*Side+X)*6;
                        Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;
                    }
                    Require(Overflow.Residency->Complete(R->Token,Issuer,Data).empty(),"coarse overflow fixture packed callback accepted");
                }
                return false;
            });
            const auto I=Overflow.Residency->GetInfo().Visual;const auto Render=Overflow.Runtime->CaptureRender();
            Require(Complex&&FinerRequest&&I.Failures==0&&Overflow.Storage.GetStats().MaterializedPages==0&&
                (!Render||!Render->VisualTiles.contains(*Complex))&&I.CoveredRoots<I.CoverageRoots,"coarse extraction quota refines exact children without empty proof failure or canonical page mutation");
        }
        {
            constexpr std::size_t MiB=1024u*1024u;
            const auto Legacy=GetSourceVisualCapacity(16*MiB),Compact=GetSourceVisualCapacity(24*MiB),Balanced=GetSourceVisualCapacity(40*MiB),High=GetSourceVisualCapacity(80*MiB);
            Require(Legacy==SourceVisualCapacity{192,256,512}&&Compact==SourceVisualCapacity{256,384,768}&&Balanced==SourceVisualCapacity{320,512,1024},"calibrated hierarchy profiles retain finite explicit planning bounds");
            Require(GetSourceVisualCapacity(23*MiB)==Legacy&&GetSourceVisualCapacity(39*MiB)==Compact&&GetSourceVisualCapacity(79*MiB)==Balanced&&GetSourceVisualCapacity(127*MiB)==High,"hierarchy numerical capacity tiers remain bounded across reservation range");
            std::vector<VisualTileKey> Required;
            for(int X=-2;X<=2;++X)for(int Z=-2;Z<=2;++Z)Required.push_back({X,0,Z,0});
            const auto Build=[&](SourceVisualCapacity C){return VisualTilePlan::Build({8,24,8},256,1.,C.Leaves,{},Required,[](auto,auto){return true;},[](auto K){return K.Y!=0;},0,C.Records,C.Certificates);};
            const auto Old=Build(Legacy),New=Build(Compact),Larger=Build(Balanced);
            Require(Old&&New&&Larger&&New->Leaves.size()<=Compact.Leaves&&New->EmptyLeaves.size()<=Compact.Certificates&&Larger->Leaves.size()<=Balanced.Leaves,"profiled hierarchy planner preserves explicit leaf/proof bounds");
            bool CalibrationExercised=false;
            for(int Radius=3;Radius<=8&&!CalibrationExercised;++Radius){
                Required.clear();for(int X=-Radius;X<=Radius;++X)for(int Z=-Radius;Z<=Radius;++Z)Required.push_back({X,0,Z,0});
                const auto SurfacePlan=[&](SourceVisualCapacity C){return VisualTilePlan::Build({8,24,8},256,1.,C.Leaves,{},Required,[](auto A,auto B){return A.Y==0&&B.Y==0;},[](auto K){return K.Y!=0;},0,C.Records,C.Certificates);};
                const auto Before=SurfacePlan(Legacy),After=SurfacePlan(Compact);
                if(Before&&After&&!Before->RequiredComplete&&After->RequiredComplete){
                    CalibrationExercised=true;std::int64_t FullVolume{},LeafVolume{};
                    for(const auto&K:After->Roots)FullVolume+=K.Span()*K.Span()*K.Span();
                    for(const auto&K:After->Leaves)LeafVolume+=K.Span()*K.Span()*K.Span();
                    for(const auto&K:After->EmptyLeaves)LeafVolume+=K.Span()*K.Span()*K.Span();
                    Require(LeafVolume==FullVolume&&After->Leaves.size()<=Compact.Leaves&&
                        std::ranges::all_of(Required,[&](auto K){return std::ranges::find(After->Leaves,K)!=After->Leaves.end();}),"calibrated mandatory collar gains complete canonical leaves without losing requested root volume");
                }
            }
            Require(CalibrationExercised,"profile fixture must distinguish historical collar denial from calibrated complete cover");
            Require(!VisualTilePlan::Build({8,24,8},256,1.,192,{},{},{},{},0,1025,512)&&!VisualTilePlan::Build({8,24,8},256,1.,192,{},{},{},{},0,256,2049),"planner rejects unbounded record and proof requests");
            Require(RefineVisualExtractionWorkLimit(1,SurfaceStatus::WorkLimit)&&RefineVisualExtractionWorkLimit(6,SurfaceStatus::WorkLimit)&&
                !RefineVisualExtractionWorkLimit(0,SurfaceStatus::WorkLimit)&&!RefineVisualExtractionWorkLimit(1,SurfaceStatus::InvalidInput)&&!RefineVisualExtractionWorkLimit(1,SurfaceStatus::Canceled),"only exact coarser extraction complexity overflow requests a finer complete cohort");
            const std::array Canonical{VisualTileKey{0,0,1,0}};
            Require(GetSourceVisualRequestTier(Canonical[0],Canonical,false)<GetSourceVisualRequestTier({0,0,0,3},Canonical,true)&&
                GetSourceVisualRequestTier({0,0,0,3},Canonical,true)<GetSourceVisualRequestTier({2,0,1,0},Canonical,false),"required canonical requests precede coarse priority siblings without prioritizing unrelated fine tiles");
        }
        {
            std::vector<Sample> Halo;Halo.reserve(35*35*35);
            for(int Z=-1;Z<=33;++Z)for(int Y=-1;Y<=33;++Y)for(int X=-1;X<=33;++X){
                const auto Height=(X%2?14.25:9.25);const auto D=static_cast<std::int16_t>(std::clamp(std::floor((Y-Height)*256),-1024.,1024.));
                Halo.push_back({D,D<0?1u:0u});}
            SurfaceMesh Reference,Dense,Legacy;
            Require(ExtractSurface({Halo,32,32,32,1.,true},{},Reference)==SurfaceStatus::Success,"dense canonical corrugation reference extraction");
            Require(ExtractSurface({Halo,32,32,32,1.,true},{32768,8192,24576},Legacy)==SurfaceStatus::WorkLimit,"dense canonical terrain exceeds historical per-mesh index quota");
            Require(ExtractSurface({Halo,32,32,32,1.,true},{32768,MaximumPackedVisualMeshVertices,MaximumPackedVisualMeshIndices},Dense)==SurfaceStatus::Success&&
                Dense.Vertices==Reference.Vertices&&Dense.Indices==Reference.Indices&&AreSurfaceMaterialFieldsEqual(Dense,Reference)&&Dense.Spacing==Reference.Spacing,
                "calibrated canonical envelope preserves every exact vertex metadata field index and material halo");
            Require(!RefineVisualExtractionWorkLimit(0,SurfaceStatus::Success),"canonical dense tile uses exact level0 output without a coarse fallback");
        }
        {
            const std::array Required{VisualTileKey{1,0,1,0},VisualTileKey{-2,0,-2,0}};
            Require(IsUnpublishedCollarAncestor({0,0,0,2},false,false,Required)&&IsUnpublishedCollarAncestor({-1,0,-1,2},false,false,Required),"unpublished forbidden collar parents need no child-completion payload retention");
            Require(!IsUnpublishedCollarAncestor({0,0,0,2},true,false,Required)&&!IsUnpublishedCollarAncestor({0,0,0,2},false,true,Required)&&
                !IsUnpublishedCollarAncestor({1,0,1,0},false,false,Required)&&!IsUnpublishedCollarAncestor({4,0,4,2},false,false,Required),"planned leaf published cover canonical tile and unrelated ancestor retain their payload policies");
            const VisualTileKey Parent{4,0,4,2};const auto Children=Parent.Children();std::set<VisualTileKey> Planned(Children.begin(),Children.end()),Proof;
            const auto HasChild=[&](auto K){return Planned.contains(K)||Proof.contains(K);};
            Require(IsUnpublishedPlannedAncestor(Parent,false,false,HasChild),"complete eight-child planned volume permits retirement of unused parent fallback");
            Planned.erase(Children.front());Require(!IsUnpublishedPlannedAncestor(Parent,false,false,HasChild),"incomplete planned child set cannot retire optional fallback");
            Proof.insert(Children.front());Require(IsUnpublishedPlannedAncestor(Parent,false,false,HasChild),"certified planned zero-surface child retains complete cohort volume");
            Require(!IsUnpublishedPlannedAncestor(Parent,false,true,HasChild)&&!IsUnpublishedPlannedAncestor(Parent,true,false,HasChild)&&
                !IsUnpublishedPlannedAncestor({0,0,0,0},false,false,HasChild),"published parent planned leaf and canonical surface cannot retire through early fallback policy");
        }
        {
            std::vector<Sample> Halo;Halo.reserve(35*35*35);
            for(int Z=-1;Z<=33;++Z)for(int Y=-1;Y<=33;++Y)for(int X=-1;X<=33;++X){
                const auto D=static_cast<std::int16_t>(std::clamp(std::floor((Y-(8.101+.03*X+.05*Z))*256),-1024.,1024.));
                Halo.push_back({D,D<0?(X<16?1u:2u):0u});}
            SurfaceMesh Source;Require(ExtractSurface({Halo,32,32,32,1.,true},{32768,8192,24576},Source)==SurfaceStatus::Success&&
                CompactSurfaceMaterialField(Source)==SurfaceStatus::Success,"bounded source reduction canonical fixture");
            const auto Exact=Source;
            for(const auto Stride:{2u,4u,16u,64u}){SurfaceMesh Reduced;VisualDensityMetrics Metrics;
                if(!ReduceSourceVisual(Source,Stride,4*1024*1024,Reduced,Metrics))continue;
                Require(Metrics.Collapses&&Metrics.MaximumDisplacement*Stride<=MaximumSourceVisualReductionErrorMetres&&
                    GetSourceVisualReductionWorkBytes(Source)<=4*1024*1024,"source reducer cumulative world error and full worker scratch bound");
                Require(Reduced.SharedMaterialField==Source.SharedMaterialField&&AreSurfaceMaterialFieldsEqual(Source,Reduced)&&Source.Spacing==Reduced.Spacing,"source reduction retains every exact material halo identity and transform");
                for(const auto&V:Source.Vertices){const auto&P=V.Position;if(P.X<=Source.Spacing||P.Y<=Source.Spacing||P.Z<=Source.Spacing||P.X>=31*Source.Spacing||P.Y>=31*Source.Spacing||P.Z>=31*Source.Spacing)
                    Require(std::ranges::find(Reduced.Vertices,V)!=Reduced.Vertices.end(),"source reduction changed an exact boundary collar vertex");}
            }
            Require(Source.Vertices==Exact.Vertices&&Source.Indices==Exact.Indices&&AreSurfaceMaterialFieldsEqual(Source,Exact),"source reduction retains immutable sampled source");
            // A known manifold sub-cell grid has legal short contractions;
            // quantized terrain is allowed exact fallback at every stride.
            SurfaceMesh Grid;Grid.SharedMaterialField=Source.SharedMaterialField;Grid.MaterialExtent=Source.MaterialExtent;
            for(unsigned Z=0;Z<=16;++Z)for(unsigned X=0;X<=16;++X)Grid.Vertices.push_back({{8.f+X/16.f,8.7f,8.f+Z/16.f},{0,1,0},1});
            for(unsigned Z=0;Z<16;++Z)for(unsigned X=0;X<16;++X){const auto A=Z*17+X;Grid.Indices.insert(Grid.Indices.end(),{A,A+17,A+1,A+1,A+17,A+18});}
            SurfaceMesh GridReduced;VisualDensityMetrics GridMetrics;
            Require(ReduceSourceVisual(Grid,2,4*1024*1024,GridReduced,GridMetrics)&&GridMetrics.Collapses&&GridMetrics.MaximumDisplacement*2<=.25&&
                AreSurfaceMaterialFieldsEqual(Grid,GridReduced),"known short-edge manifold grid contracts within cumulative world cap and preserves exact halo");
            auto UpperFallback=Grid;const auto UpperBefore=UpperFallback;VisualDensityMetrics UpperMetrics{42};
            Require(!ReduceSourceVisual(Grid,64,4*1024*1024,UpperFallback,UpperMetrics)&&UpperFallback.Vertices==UpperBefore.Vertices&&UpperFallback.Indices==UpperBefore.Indices&&UpperMetrics.Collapses==42,
                "upper stride with no legal edge retains exact geometry instead of expanding world error allowance");
            auto Previous=Source;VisualDensityMetrics Metrics{42};const auto PreviousMetrics=Metrics;
            Require(!ReduceSourceVisual(Source,1,4*1024*1024,Previous,Metrics)&&!ReduceSourceVisual(Source,2,1,Previous,Metrics)&&
                Previous.Vertices==Source.Vertices&&Previous.Indices==Source.Indices&&Metrics.Collapses==PreviousMetrics.Collapses,"level0 and insufficient scratch retain exact fallback");
            std::stop_source Stop;Stop.request_stop();Require(!ReduceSourceVisual(Source,2,4*1024*1024,Previous,Metrics,Stop.get_token())&&Previous.Vertices==Source.Vertices,"canceled reduction retains exact fallback");
        }
        {
            auto Mesh=std::make_shared<SurfaceMesh>();Mesh->Vertices={{{32,10,32}},{{31,10,32}},{{32,10,31}}};Mesh->Indices={0,1,2};
            RenderState Fine;Fine.Chunks.emplace(ChunkKey{},RenderChunk{.Source=Mesh});
            const auto Contact=CaptureVisualPhysicalCollar(Fine,{});
            Require(Contact&&Contact->size()==3&&std::ranges::find(*Contact,VisualTileKey{1,0,1,0})!=Contact->end(),"actual physical surface corner requires canonical diagonal contact");
            Mesh->Vertices={{{1,10,1}},{{2,10,1}},{{1,10,2}}};
            const auto Interior=CaptureVisualPhysicalCollar(Fine,{});
            Require(Interior&&Interior->empty(),"interior surface was expanded into uniform volume neighbor demand");
        }
        {
            SurfaceMesh Mesh;Mesh.Vertices.reserve(8192);Mesh.Indices.reserve(24576);
            Mesh.Vertices={{{0,0,0},{0,1,0},1},{{1,0,0},{0,1,0},1},{{0,0,1},{0,1,0},1}};Mesh.Indices={0,2,1};
            const auto Before=Mesh;const auto Bytes=Mesh.Vertices.capacity()*sizeof(SurfaceVertex)+Mesh.Indices.capacity()*sizeof(std::uint32_t);
            CompactVisualMeshStorage(Mesh);
            Require(Mesh.Vertices==Before.Vertices&&Mesh.Indices==Before.Indices&&Mesh.Spacing==Before.Spacing&&AreSurfaceMaterialFieldsEqual(Mesh,Before),"derived growth-slack compaction preserves exact surface and material semantics");
            Require(Mesh.Vertices.capacity()*sizeof(SurfaceVertex)+Mesh.Indices.capacity()*sizeof(std::uint32_t)<Bytes,"derived immutable admission retains no unnecessary vector growth allocation");
        }
        {
            VisualTileFaces Air,FarContour,Solid;
            for(auto&Face:Air.Faces)Face.Samples.fill(AirSample);
            FarContour=Air;Solid=Air;for(auto&Face:Solid.Faces)Face.Samples.fill(Sample{-1024,1});
            FarContour.Faces[0].Samples[32+33*32]={-1024,1};
            const VisualTileKey Fine{7,0,0,0},Coarse{1,0,0,3};
            Require(HasNoVisualBoundary(Fine,VisualFaceCertificate(Air),Coarse,VisualFaceCertificate(FarContour)),"exact uniform contact patch permits only irrelevant balance exemption");
            auto Thin=Air;Thin.Faces[1].Samples[16+33*16]={-1024,1};
            Require(!HasNoVisualBoundary(Fine,VisualFaceCertificate(Thin),Coarse,VisualFaceCertificate(Air)),"thin fine face component keeps conservative balancing");
            Require(!HasNoVisualBoundary(Fine,VisualFaceCertificate(Air),Coarse,VisualFaceCertificate(Solid)),"disagreeing uniform phases never bypass balancing");
            auto Outside=Air;Outside.Faces[0].Samples[5+33*2]={-1024,1};
            Require(HasNoVisualBoundary(Fine,VisualFaceCertificate(Air),Coarse,VisualFaceCertificate(Outside)),"aligned contact does not inherit a contour from the next coarse cell");
            Outside.Faces[0].Samples[4+33*2]={-1024,1};
            Require(!HasNoVisualBoundary(Fine,VisualFaceCertificate(Air),Coarse,VisualFaceCertificate(Outside)),"closed contact includes its exact boundary lattice vertices");
        }
        {
            std::vector<VisualTileKey> Required;
            for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z)for(const auto D:std::array<std::array<int,2>,4>{{{1,0},{-1,0},{0,1},{0,-1}}})
                if(std::abs(X+D[0])>1||std::abs(Z+D[1])>1)Required.push_back({X+D[0],0,Z+D[1],0});
            std::map<VisualTileKey,VisualFaceCertificate> Certificates;
            const auto Certificate=[&](VisualTileKey K)->const VisualFaceCertificate&{
                if(const auto At=Certificates.find(K);At!=Certificates.end())return At->second;
                VisualTileFaces Faces;
                for(unsigned F=0;F<6;++F)for(int V=0;V<33;++V)for(int U=0;U<33;++U){
                    std::array<std::int64_t,3> P{K.X*K.Span(),K.Y*K.Span(),K.Z*K.Span()};
                    P[F/2]+=(F&1)?K.Span():0;P[VisualFaceU(F)]+=U*K.Stride();P[VisualFaceV(F)]+=V*K.Stride();
                    const auto Height=14.25+2.5*std::sin(double(P[0])*.2)+2*std::cos(double(P[2])*.18);
                    Faces.Faces[F].Samples[U+33*V]=P[1]<Height?Sample{-1024,1}:AirSample;
                }
                return Certificates.emplace(K,VisualFaceCertificate(Faces)).first->second;
            };
            const auto Plan=VisualTilePlan::Build({8,24,8},256,1.,192,{},Required,[&](auto A,auto B){return !HasNoVisualBoundary(A,Certificate(A),B,Certificate(B));});
            Require(Plan&&Plan->Roots.size()==27&&Plan->Leaves.size()<=192&&Plan->RequiredComplete,"complete tighter view roots fit the actual3x3canonical collar without raising the leaf bound");
            for(const auto&K:Required)Require(std::ranges::find(Plan->Leaves,K)!=Plan->Leaves.end(),"tighter roots retained every required canonical collar tile");
            for(const auto P:std::array<glm::dvec3,2>{{{-248,-232,-248},{264,280,264}}})
                Require(std::ranges::any_of(Plan->Roots,[&](const auto&K){const auto Low=K.Minimum(1.);return glm::all(glm::greaterThanEqual(P,Low))&&glm::all(glm::lessThan(P,Low+glm::dvec3(K.Span())));}),"tighter roots cover requested view extrema rather than shortening distance");
            auto ActualRequired=Required;for(const auto X:{-2,2})for(const auto Z:{-2,2})ActualRequired.push_back({X,0,Z,0});
            for(const auto Distance:{256.,512.,1024.}){
                // This fixture's entire height range lies strictly in(0,32).
                // Every other Y tile has a uniform sampled volume and native
                // extraction therefore produces no triangle, in either phase.
                const auto Compressed=VisualTilePlan::Build({8,24,8},Distance,1.,192,{},ActualRequired,[&](auto A,auto B){return !HasNoVisualBoundary(A,Certificate(A),B,Certificate(B));},[](auto K){return K.Y!=0;});
                Require(Compressed&&Compressed->RequiredComplete&&Compressed->Leaves.size()<=192&&Compressed->EmptyLeaves.size()<=512,"bounded certified zero-surface cover fits256/512/1024canonical collars");
                std::set<VisualTileKey> Records;
                const auto Path=[&](VisualTileKey K,bool Payload){if(Payload)Records.insert(K);while(K.Level<Compressed->Roots.front().Level){K={std::int64_t(std::floor(double(K.X)/2)),std::int64_t(std::floor(double(K.Y)/2)),std::int64_t(std::floor(double(K.Z)/2)),std::uint8_t(K.Level+1)};Records.insert(K);}};
                std::int64_t Covered{};for(const auto&K:Compressed->Leaves){Path(K,true);Covered+=K.Span()*K.Span()*K.Span();}
                for(const auto&K:Compressed->EmptyLeaves){Path(K,false);Covered+=K.Span()*K.Span()*K.Span();Require(K.Y!=0,"surface-bearing tile became an empty proof");}
                std::int64_t Requested{};for(const auto&K:Compressed->Roots)Requested+=K.Span()*K.Span()*K.Span();
                Require(Records.size()<=256&&Covered==Requested,"compressed cohorts retain complete root volume under256live records");
                const auto Minimum=VisualTilePlan::Build({8,24,8},Distance,1.,192,{},ActualRequired,[&](auto A,auto B){return !HasNoVisualBoundary(A,Certificate(A),B,Certificate(B));},[](auto K){return K.Y!=0;},0);
                const auto Refined=VisualTilePlan::Build({8,24,8},Distance,1.,192,{},ActualRequired,[&](auto A,auto B){return !HasNoVisualBoundary(A,Certificate(A),B,Certificate(B));},[](auto K){return K.Y!=0;},1);
                Require(Minimum&&Refined&&Minimum->RequiredComplete&&Refined->RequiredComplete&&Minimum->Leaves.size()<=Refined->Leaves.size()&&Refined->Leaves.size()<=Minimum->Leaves.size()+7,"mandatory complete collar precedes one bounded optional refinement cohort");
            }
        }
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"hierarchy-collar"))));
        const SpatialResidencyAudience Issuer{{12,1},4};
        auto Camera=VisualCamera();Camera.Position={8,24,8};Camera.FarPlane=256;
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;Policy.MaximumDistance=1024;
        if(ResourceProfile=="Compact")Policy.TerrainResidentGeometryBudget=24*1024*1024;
        else if(ResourceProfile=="Balanced"){
            Policy.ResidentGeometryBudget=64*1024*1024;Policy.PreparedGeometryBudget=16*1024*1024;
            Policy.TerrainResidentGeometryBudget=40*1024*1024;Policy.TerrainPreparedGeometryBudget=8*1024*1024;
        }else Require(ResourceProfile=="Legacy","unknown collar resource profile");
        Require(Policy.IsValid(),"collar resource profile must satisfy bounded policy validation");
        std::cout<<"[Terrain:VisualCollarProfile] Name="<<ResourceProfile<<" Resident="<<Policy.ResidentGeometryBudget
            <<" TerrainResident="<<Policy.GetTerrainResidentGeometryBudget()<<" BlockGridResident="<<Policy.GetBlockGridResidentGeometryBudget()
            <<" Prepared="<<Policy.PreparedGeometryBudget<<" TerrainPrepared="<<Policy.GetTerrainPreparedGeometryBudget()<<'\n';
        Test.Areas={SpatialDestinationBounds{{-16,2,-16},{48,3,48}}};
        const auto Pump=[&]{
            Test.Step();
            Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(const auto R=Test.Residency->TakeRequest(Issuer)){
                const auto Side=R->SamplesPerAxis;std::vector<std::uint8_t> Data(Side*Side*Side*6);
                for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                    const auto WX=R->Bounds.Min.X+std::int64_t(X)*R->Stride,WY=R->Bounds.Min.Y+std::int64_t(Y)*R->Stride,WZ=R->Bounds.Min.Z+std::int64_t(Z)*R->Stride;
                    const auto Height=14.25+2.5*std::sin(double(WX)*.2)+2*std::cos(double(WZ)*.18);
                    const auto D=std::int16_t(std::clamp(std::floor((double(WY)-Height)*256/R->Stride),-1024.,1024.));
                    const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=((Z*Side+Y)*Side+X)*6;
                    Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;
                }
                Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"physical/collar packed source accepted");
            }
        };
        const auto Ready=[&]{
            Pump();const auto Fine=Test.Runtime->CapturePhysicalRender();const auto Render=Test.Runtime->CaptureRender();
            if(!Fine||!Render||Fine->Chunks.empty())return false;
            const auto Collar=CaptureVisualPhysicalCollar(*Fine,{});
            const auto Info=Test.Residency->GetInfo().Visual;
            return Info.CoverageRoots&&Info.CoverageRoots==Info.CoveredRoots&&!Info.CollarUnavailable&&Info.CollarTargets&&Info.CollarTargets==Info.CollarReady&&Collar&&!Collar->empty()&&std::ranges::all_of(*Collar,[&](const auto&K){return Render->VisualTiles.contains(K);});
        };
        // Compare actual mesh boundary segments, not just nonoverlap or volume
        // counters. A coarse sampled contour fails this exact canonical match.
        const auto Verify=[&]{
            const auto Fine=Test.Runtime->CapturePhysicalRender(),Render=Test.Runtime->CaptureRender();
            Require(Fine&&Render,"collar retains actual native mesh publications");
            using P=std::array<std::int64_t,3>;using Edge=std::pair<P,P>;
            const auto Axis=[](SurfacePoint V,unsigned A){return A==0?V.X:A==1?V.Y:V.Z;};
            const auto Edges=[&](const RenderMeshCreate&M,ChunkKey K,unsigned A,double Plane){
                Require(M.Vertices&&M.HasIndexData()&&M.GetIndexCount()%3==0,"actual converted contour resources are complete");
                std::map<Edge,unsigned> Counts;
                for(std::size_t I=0;I<M.GetIndexCount();I+=3)for(unsigned E=0;E<3;++E){
                    const auto VertexP=M.Vertices->at(M.GetIndex(I+E)).Position,VertexQ=M.Vertices->at(M.GetIndex(I+(E+1)%3)).Position;
                    const SurfacePoint U{VertexP.x,VertexP.y,VertexP.z},V{VertexQ.x,VertexQ.y,VertexQ.z};
                    const std::array<double,3> Origin{double(K.X*32),double(K.Y*32),double(K.Z*32)};
                    if(std::abs(Axis(U,A)+Origin[A]-Plane)>1e-5||std::abs(Axis(V,A)+Origin[A]-Plane)>1e-5)continue;
                    P X{},Y{};for(unsigned D=0;D<3;++D){X[D]=std::llround((Axis(U,D)+Origin[D])*100000);Y[D]=std::llround((Axis(V,D)+Origin[D])*100000);}
                    if(X==Y)continue;if(Y<X)std::swap(X,Y);++Counts[{X,Y}];
                }
                std::set<Edge> Result;for(const auto&[K,N]:Counts)if(N&1)Result.insert(K);return Result;
            };
            std::size_t Boundaries{};
            for(const auto&[K,V]:Fine->Chunks){
                for(unsigned Face=0;Face<6;++Face){auto N=K;auto&A=Face/2==0?N.X:Face/2==1?N.Y:N.Z;A+=(Face&1)?1:-1;if(Fine->Chunks.contains(N))continue;
                    const std::array<double,3> Origin{double(K.X*32),double(K.Y*32),double(K.Z*32)};const auto Plane=Origin[Face/2]+((Face&1)?32:0);
                    const auto Actual=Edges(V.Resource,K,Face/2,Plane);if(Actual.empty())continue;
                    const auto At=Render->VisualTiles.find({N.X,N.Y,N.Z,0});Require(At!=Render->VisualTiles.end(),"exposed physical contour has canonical neighboring draw");
                    const auto Adjacent=Edges(At->second.Resource,N,Face/2,Plane);
                    if(Actual!=Adjacent){
                        std::cerr<<"[Terrain:VisualCollarMismatch] Physical="<<K.X<<','<<K.Y<<','<<K.Z<<" Face="<<Face<<" Neighbor="<<N.X<<','<<N.Y<<','<<N.Z<<" Actual="<<Actual.size()<<" Adjacent="<<Adjacent.size()<<'\n';
                        std::size_t Printed{};const auto Show=[&](const char*Kind,const Edge&E){if(Printed++==8)return;std::cerr<<"[Terrain:VisualCollarEdge] "<<Kind<<' '<<E.first[0]<<','<<E.first[1]<<','<<E.first[2]<<" -> "<<E.second[0]<<','<<E.second[1]<<','<<E.second[2]<<'\n';};
                        for(const auto&E:Actual)if(!Adjacent.contains(E)&&Printed<8)Show("Missing",E);
                        for(const auto&E:Adjacent)if(!Actual.contains(E)&&Printed<8)Show("Extra",E);
                    }
                    Require(Actual==Adjacent,"actual converted physical/visual collar has zero unmatched contour edges");++Boundaries;
                }
            }
            Require(Boundaries>0,"collar regression examined actual exposed fine surfaces");
        };
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"physical collar policy admitted");
        try{Until(Ready);}catch(...){const auto Source=Test.Residency->GetInfo();const auto I=Source.Visual;const auto Fine=Test.Runtime->CapturePhysicalRender();
            std::cerr<<"[Terrain:VisualCollar] Targets="<<I.Targets<<" Ready="<<I.Ready<<" Jobs="<<I.Jobs<<" Bytes="<<I.Bytes<<" Failures="<<I.Failures<<" Unavailable="<<I.CollarUnavailable<<" Roots="<<I.CoveredRoots<<'/'<<I.CoverageRoots<<" Collar="<<I.CollarReady<<'/'<<I.CollarTargets
                <<" Physical="<<Source.Requested<<','<<Source.Generating<<','<<Source.Loading<<','<<Source.Admitting<<','<<Source.Ready<<','<<Source.Failed
                <<" Admission="<<static_cast<int>(Source.LastAdmissionFailure)<<" Pages="<<Test.Storage.GetStats().MaterializedPages<<" FineChunks="<<(Fine?Fine->Chunks.size():0)<<'\n';throw;}
        Verify();
        const auto Full=Test.Residency->GetInfo();
        Require(std::ranges::all_of(Test.Runtime->CaptureRender()->VisualTiles,[](const auto&V){return V.second.Source.expired();}),"hierarchy cold publication retains no decoded CPU mesh owners");
        Require(Full.Ready==75&&Full.VerifiedFineChunks==9&&Full.SupportFineChunks>0,"actual3x3interior must distinguish75support leaves from9verified fine surface chunks");
        Require(Full.RetainedFineRenderBytes>=Test.Runtime->CapturePhysicalRender()->AdmissionBytes&&Full.FinePresentationMaskBytes>0,"unpublished physical support resources lost their admission charge");
        Require(Test.Runtime->CaptureRetainedPhysicalRender()->Chunks.size()>Test.Runtime->CapturePhysicalRender()->Chunks.size(),"support-only artificial boundary geometry was still presented as verified fine");
        for(const auto Distance:{512.f,1024.f}){
            Camera.FarPlane=Distance;
            try{Until(Ready);}catch(...){const auto I=Test.Residency->GetInfo().Visual;std::cerr<<"[Terrain:VisualCollar] Distance="<<Distance<<" Targets="<<I.Targets<<" Proofs="<<I.ProofTerminals<<" Jobs="<<I.Jobs<<" Failures="<<I.Failures<<" Unavailable="<<I.CollarUnavailable<<" Roots="<<I.CoveredRoots<<'/'<<I.CoverageRoots<<" Collar="<<I.CollarReady<<'/'<<I.CollarTargets<<'\n';throw;}
            Verify();const auto I=Test.Residency->GetInfo().Visual;
            const auto Capacity=GetSourceVisualCapacity(Policy.GetTerrainResidentGeometryBudget());
            Require(I.Targets<=Capacity.Records&&I.ProofTerminals>0&&I.ProofTerminals<=Capacity.Certificates&&I.ProofBytes>0&&I.ProofBytes<I.Bytes,"native large-distance selected-profile cover is bounded and charged");
            Require(I.EffectiveDistance==Distance,"canonical collar was obtained by reducing the requested distance");
        }
        const auto Before=Test.Runtime->CapturePhysicalRender();
        Test.Areas={SpatialDestinationBounds{{16,2,-16},{80,3,48}}};Camera.Position={40,24,8};
        Require(Test.Residency->SetDemand(Test.Areas),"moved source demand admitted");
        const auto Withdrawn=Test.Runtime->CapturePhysicalRender();
        Require(!Withdrawn||!Withdrawn->Chunks.contains({-1,0,0}),"retiring halo support kept a stale verified visual mask");
        const auto Interim=Test.Residency->GetInfo().Visual;
        Require(!Interim.Available&&Interim.CoveredRoots<Interim.CoverageRoots,"source reported complete visual cover after actual fine withdrawal but before hierarchy demand refresh");
        Until([&]{return Ready()&&Test.Runtime->CapturePhysicalRender()!=Before&&Test.Residency->GetInfo().Retiring==0;});Verify();
        bool WorkerDenied=false;{ExecutionDomainScope Worker(ExecutionDomain::Worker);
            try{Test.Runtime->SetSourceVisualCoverage({});}catch(const std::logic_error&){WorkerDenied=true;}}
        Require(WorkerDenied,"worker changed authoritative source presentation coverage");
        Test.Empty();
        const auto Empty=Test.Runtime->CapturePhysicalRender();Require(!Empty||Empty->Chunks.empty(),"retired source support retained verified fine presentation");
        Test.Residency.reset();const auto Retired=Test.Runtime->CaptureRender();
        Require(!Retired||(Retired->Chunks.empty()&&Retired->VisualTiles.empty()),"retired source owner retained fine or derived presentation");
        std::vector<VisualTileKey> Required;
        for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z)for(const auto D:std::array<std::array<int,2>,4>{{{1,0},{-1,0},{0,1},{0,-1}}})
            if(std::abs(X+D[0])>1||std::abs(Z+D[1])>1)Required.push_back({X+D[0],0,Z+D[1],0});
        const auto Denied=VisualTilePlan::Build({0,64,0},256,1.,192,{},Required);
        Require(Denied&&Denied->CapacityLimited&&!Denied->RequiredComplete&&Denied->Leaves.size()<=192,"mandatory collar has explicit bounded denial instead of an unmatched coarse cut");
    }
    void HierarchicalIssuerRetirement() {
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"hierarchy-issuer"))));
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;const auto Camera=VisualCamera();const SpatialResidencyAudience Issuer{{12,1},4};
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"issuer hierarchy policy admitted");
        std::optional<SourceGenerationRequest> Request;
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Request=Test.Residency->TakeRequest(Issuer);return bool(Request);});
        std::vector<std::uint8_t> Data(35*35*35*6);
        Require(Test.Residency->Complete(Request->Token,Issuer,Data).empty(),"current issuer result queued");
        Test.IssuerAlive=false;
        Until([&]{Test.Step();return Test.Residency->GetInfo().Visual.Jobs==0;});
        const auto Info=Test.Residency->GetInfo().Visual;
        Require(Info.Failures>0&&Info.Stale>0&&Info.CoveredTiles==0,"retired issuer cannot admit queued hierarchy data or leave Loading stuck");
        Test.IssuerAlive=true;
        Require(Test.Residency->RetryFailures()>0,"explicit current-owner retry recovers failed hierarchy record");
        Require(Test.Residency->Complete(Request->Token,Issuer,Data)=="Stale","retry cannot revive retired hierarchy token");
    }
    void ProceduralVisualTokensAndCancellation() {
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"visual-procedural"))));
        auto Camera=VisualCamera(); auto Policy=VisualPolicy(); Policy.MaximumDistance=128;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"procedural visual policy accepted");
        const SpatialResidencyAudience Issuer{{12,1},4}; std::optional<SourceGenerationRequest> Claimed;
        Until([&]{Test.Step(); Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1); Claimed=Test.Residency->TakeRequest(Issuer); return Claimed.has_value();});
        Require(!Test.Residency->TakeRequest({{12,1},5}),"visual tokens retain issuing run authorization");
        const std::vector<std::uint8_t> Dummy(32*32*32*6);
        const auto VisualToken=Claimed->Token;
        Test.Areas={Area({100,0,0})};
        Require(Test.Residency->SetDemand(Test.Areas),"physical demand arrives while sole producer holds visual request");
        Require(Test.Residency->Complete(VisualToken,Issuer,Dummy)=="Stale",
            "physical preemption invalidates visual completion immediately instead of producer-blocking Busy");
        const auto Physical=Test.Residency->TakeRequest(Issuer);
        Require(Physical && Physical->Token!=VisualToken && Physical->Bounds.Min.X>=99*32 && Physical->Bounds.Min.X<=101*32,
            "same producer can immediately take required physical source work without visual deadline expiry");
        Require(Test.Residency->FailRequest(Physical->Token,Issuer),"physical request retains normal issuer ownership");
        Test.Areas.clear();
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            Claimed=Test.Residency->TakeRequest(Issuer);return Claimed.has_value();});
        Require(Claimed->Token!=VisualToken && Test.Residency->Complete(VisualToken,Issuer,Dummy)=="Stale",
            "visual retry after physical withdrawal uses a fresh generation and rejects previous result");
        auto Disabled=Policy; Disabled.Enabled=false;
        Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"pending procedural visual may be disabled");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Disabled,2);
        Require(Test.Residency->Complete(Claimed->Token,Issuer,Dummy)=="Stale" && !Test.Residency->FailRequest(Claimed->Token,Issuer),
            "withdrawn visual token cannot publish or fail replacement work");
        Require(Test.Runtime->ConfigureVisuals(&Policy,3),"procedural visual retry policy accepted");
        Until([&]{
            Test.Step(); Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,3);
            if(const auto Request=Test.Residency->TakeRequest(Issuer)) {
                std::vector<std::uint8_t> Packed; Packed.reserve(32*32*32*6);
                for(auto Z=Request->Bounds.Min.Z; Z<Request->Bounds.MaxExclusive.Z; ++Z)
                    for(auto Y=Request->Bounds.Min.Y; Y<Request->Bounds.MaxExclusive.Y; ++Y)
                        for(auto X=Request->Bounds.Min.X; X<Request->Bounds.MaxExclusive.X; ++X) {
                            static_cast<void>(X); static_cast<void>(Z);
                            const auto Density=static_cast<std::int16_t>(std::clamp<std::int64_t>((Y-12)*1024,-32767,32767));
                            const auto D=std::bit_cast<std::uint16_t>(Density); const MaterialId M=Density<0?7:0;
                            Packed.push_back(static_cast<std::uint8_t>(D)); Packed.push_back(static_cast<std::uint8_t>(D>>8));
                            for(unsigned B=0; B<4; ++B) Packed.push_back(static_cast<std::uint8_t>(M>>(8*B)));
                        }
                Require(Test.Residency->Complete(Request->Token,Issuer,Packed).empty(),"procedural visual output uses existing source token admission");
            }
            return Test.Residency->GetInfo().Visual.Ready>0;
        });
        Require(Test.Storage.GetStats().MaterializedPages==0 && Test.Physics.GetCollisionResidency().ActiveConsumers==0,
            "procedural visual extraction remains independent from authoritative physical source");
    }
    void AuthoredTravelSaveReopen() {
        constexpr ProjectId Project{{4, 1, 4, 2}};
        const auto Dataset = GetTerrainDatasetId(Project);
        Archive Files; Field Author;
        for (int Index = 0; Index < 513; ++Index)
            Take(Author.Commit(Change(Author, {Index * 128 + 2, 2, 2}, {-1024, static_cast<MaterialId>(Index + 1)})));
        const auto Capture = Take(CaptureTerrain(Author, Project, Dataset)); Files.Add(Capture);
        auto Manifest = Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest, Capture.ManifestDigest}), Project, Dataset));
        auto Source = Take(RegionSource::Create(Definition(RegionSourceKind::Authored), Manifest, Files.Reader()));
        auto Provider = std::make_shared<AuditProvider>();
        Revision SavedRevision{}; AssetContentId SnapshotId;
        {
            Fixture F(Source, Provider); F.Areas = {Area({0, 0, 0})}; F.Ready({0, 0, 0});
            Require(Files.Reads == 1 && F.Storage.GetStats().MaterializedPages == 1,
                "513 authored landmarks load only the requested leaf");
            F.Areas = {Area({0, 0, 0}), Area({1028, 0, 0})}; F.Ready({1028, 0, 0});
            Require(F.Storage.Read({32898, 2, 2})->Material == 258, "second unique landmark materialized");
            F.Areas.erase(F.Areas.begin()); F.Ready({1028, 0, 0});
            Require(!F.Storage.IsMaterialized({0, 0, 0}).value() && F.Storage.IsMaterialized({1028, 0, 0}).value(),
                "releasing one overlapping owner retains the other");
            Require(Source->GetRevision() == 1, "materialization and eviction preserve logical revision");
            const auto Receipt = F.Edit({32898, 2, 2}, {-2048, 77}); SavedRevision = Source->GetRevision();
            Require(Receipt.ContentRevision == SavedRevision, "semantic receipt reports content revision independently"); F.Flush();
            // Filling a verified authored-air leaf must be tracked and retired.
            const auto Air = Area({1029, 0, 0}); Require(F.Residency->Covers(Air), "verified authored absence is known air");
            F.Areas.push_back(Air); F.Edit({32930, 2, 2}, {-1500, 91}); F.Flush();
            F.Empty(); Require(Source->GetOverrides().size() == 2, "eviction preserves complete logical overrides");
            const auto Snapshot = Take(Source->Capture(Project, Dataset)); Files.Add(Snapshot); SnapshotId = Snapshot.ManifestDigest;
            Require(Snapshot.Artifacts.size() > 513, "snapshot includes every nonresident authored landmark");
            std::cout << "[Terrain:SourceAcceptance] AuthoredLeaves=513 PeakResidentPages=" << F.PeakPages
                << " PeakPreparedReservation=" << F.PeakPrepared << " LogicalRevision=" << Source->GetRevision() << '\n';
        }
        const auto Before = Files.Reads.load();
        auto State = LoadSceneTerrainState(Project, SnapshotId, BudgetDocumentTerrainReads(Files.Reader()));
        Require(State.Resident->GetStats().MaterializedPages == 0 && Files.Reads - Before <= 4,
            "reopen admits metadata and bounded overrides without full authored Field materialization");
        Fixture Reopened(State.Source, Provider);
        Reopened.Durable->Step(); // Queue the cold durable root read, without stepping source residency.
        Require(!Reopened.Durable->IsInitialized() && Reopened.Storage.GetStats().MaterializedPages == 0,
            "saved-source blend preflight runs while durable metadata is still cold");
        auto ReopenVisuals = VisualPolicy(); ReopenVisuals.MaterialBlending = true;
        Require(Reopened.Runtime->CanConfigureMaterialBlending(true) && Reopened.Runtime->ConfigureVisuals(&ReopenVisuals, 1),
            "verified saved logical source bound to empty initialized runtime accepts initial blending before first geometry");
        Reopened.Areas = {Area({2048, 0, 0})}; Reopened.Ready({2048, 0, 0});
        const auto Published = Reopened.Runtime->CaptureRender();
        ReopenVisuals.MaterialBlending = false;
        Require(!Reopened.Runtime->CanConfigureMaterialBlending(false) && !Reopened.Runtime->ConfigureVisuals(&ReopenVisuals, 2) &&
            Reopened.Runtime->CaptureRender() == Published,
            "saved-source initial mode remains immutable once geometry is published");
        Require(Reopened.Storage.Read({65538, 2, 2})->Material == 513, "reopen begins at a different distant unique landmark");
        Reopened.Areas = {Area({1028, 0, 0})}; Reopened.Ready({1028, 0, 0});
        Require(Reopened.Storage.Read({32898, 2, 2})->Material == 77, "nonresident authored modification survives durable reopen");
        Reopened.Areas = {Area({1029, 0, 0})}; Reopened.Ready({1029, 0, 0});
        Require(Reopened.Storage.Read({32930, 2, 2})->Material == 91, "filled authored-air region survives reopen");
        Reopened.Empty();
        std::cout << "[Terrain:SourceAcceptance] AuthoredReopenPassed\n";
    }
    void PacketRefillsAtPublication() {
        constexpr ProjectId Project{{8, 6, 7, 5}};
        Archive Files; Field Author;
        Take(Author.Commit(Change(Author, {2, 2, 2}, {-1024, 5})));
        Take(Author.Commit(Change(Author, {18, 18, 18}, {-1024, 7})));
        const auto Capture = Take(CaptureTerrain(Author, Project, GetTerrainDatasetId(Project))); Files.Add(Capture);
        const auto Manifest = Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,
            Capture.ManifestDigest}), Project, GetTerrainDatasetId(Project)));
        auto Source = Take(RegionSource::Create(Definition(RegionSourceKind::Authored), Manifest, Files.Reader()));
        Fixture F(Source); F.Areas = {Area({0, 0, 0})};
        Until([&] { F.Step(); return F.Runtime->GetEditResourceInfo().PendingEdits != 0; });
        // Exercise the capacity fallback state transition with an explicit
        // simulated limit receipt. First cancel/drain the real bulk job so
        // this policy test cannot invent a commit or leave work unaccounted.
        Require(F.Runtime->Cancel(1), "first bulk transaction canceled for fallback-policy fixture");
        std::optional<EditReceipt> Canceled;
        Until([&] { for (const auto &R : F.Runtime->Poll()) Canceled = R; return Canceled.has_value(); });
        Require(Canceled->Status == EditStatus::Canceled && F.Storage.GetRevision() == 0,
            "canceled bulk fixture changed no physical content");
        Canceled->Status = EditStatus::CohortGeometryBytesExceeded;
        Require(F.Residency->Consume(*Canceled), "capacity receipt selects compatibility packets");
        Require(F.Runtime->GetEditResourceInfo().PendingEdits == 1, "fallback starts one bounded packet");
        bool Received{};
        Until([&] {
            // No source Step: the next bounded packet must already be queued
            // when a receipt is consumed at the normal Main publication point.
            for (const auto &Receipt : F.Runtime->Poll()) Received |= F.Residency->Consume(Receipt);
            return Received;
        });
        Require(F.Runtime->GetEditResourceInfo().PendingEdits == 1 && F.Residency->GetInfo().Admitting == 1,
            "receipt refills exactly one pending packet without another frame");
        Require(!F.Residency->Covers(Area({0, 0, 0})), "partial packet publication does not open coverage");
        F.Ready({0, 0, 0}); F.Empty();
    }
    void BoundedSourceLeafAdmission() {
        Fixture F(Take(RegionSource::Create(Definition())));
        std::vector<SampleWrite> Writes;
        for (int Z = 0; Z < 32; ++Z) for (int Y = 0; Y < 32; ++Y) for (int X = 0; X < 32; ++X) {
            const auto D = static_cast<std::int16_t>(Y * 256 - 3821);
            Writes.push_back({{X, Y, Z}, {D, D < 0 ? 1u : 0u}});
        }
        Require(F.Runtime->Submit(Writes).error() == EditStatus::AffectedChunksExceeded,
            "ordinary semantic edits retain the eight-chunk footprint limit");
        Require(F.Runtime->SubmitSourceMaterialization({1, 0, 0}, Writes).error() == EditStatus::InvalidInput,
            "bulk source admission cannot address a different leaf");
        const auto Ticket = Take(F.Runtime->SubmitSourceMaterialization({0, 0, 0}, Writes));
        Require(F.Runtime->GetEditResourceInfo().PendingEdits == 1 && F.Storage.GetRevision() == 0,
            "one full source leaf remains unpublished until preparation succeeds");
        std::optional<EditReceipt> Receipt;
        Until([&] { for (const auto &R : F.Runtime->Poll()) if (R.Ticket == Ticket) Receipt = R; return Receipt.has_value(); });
        Require(Receipt->Status == EditStatus::Committed && F.Source->GetRevision() == 1 &&
            F.Source->GetOverrides().empty() && F.Runtime->GetPhysicsStage().GetBodyCount() > 0,
            "bulk source publication is coupled to collision and does not fabricate semantic overrides");
        for (const auto &Write : Writes) Require(F.Storage.Read(Write.Point).value() == Write.Value,
            "bulk source admission retains every exact density and material");
        Require(F.Runtime->GetEditResourceInfo().ActiveChunks <= EditCoordinator::MaximumSourceCohortChunks,
            "single-leaf derived admission stays inside the explicit 27-key footprint");
    }

    void ProceduralFailureStalenessAndReversal() {
        Fixture F(Take(RegionSource::Create(Definition())));
        const SpatialResidencyAudience Issuer{{12, 1}, 4};
        F.Areas = {Area({0, 0, 0})};
        Until([&] { F.Step(); return F.Durable->IsInitialized(); });
        auto First = F.Residency->TakeRequest(Issuer); Require(bool(First), "Main procedural request becomes available");
        Require(!F.Residency->Covers(Area({0, 0, 0})), "unresolved generated source is not authoritative air");
        Require(F.Residency->Complete(First->Token, {{12, 1}, 5}, {}).size() > 0, "foreign execution cannot submit result");
        Require(F.Residency->FailRequest(First->Token, Issuer), "generation failure is explicit");
        Require(F.Residency->GetInfo().Failed == 1 && !F.Residency->Covers(Area({0, 0, 0})), "failure does not open coverage");
        Require(F.Residency->RetryFailures() == 1, "explicit retry creates fresh activity");
        F.Step(); auto Retried = F.Residency->TakeRequest(Issuer); Require(Retried && Retried->Token != First->Token, "retry token differs");
        Require(F.Residency->Complete(First->Token, Issuer, {}).size() > 0, "stale generation result is rejected");
        F.Areas = {Area({20, 0, 0})}; F.Step(); F.Areas = {Area({0, 0, 0})}; F.Step();
        Require(!F.Residency->Complete(Retried->Token, Issuer, {}).empty(), "withdrawal and re-demand do not resurrect old token");
        Until([&] {
            F.Step();
            while (const auto Request = F.Residency->TakeRequest(Issuer)) {
                const auto Box = Request->Bounds;
                const auto Count = (Box.MaxExclusive.X - Box.Min.X) * (Box.MaxExclusive.Y - Box.Min.Y) * (Box.MaxExclusive.Z - Box.Min.Z);
                std::vector<std::uint8_t> Data(static_cast<std::size_t>(Count) * 6);
                for (std::size_t I = 0; I < Data.size(); I += 6) { Data[I] = 0xff; Data[I + 1] = 0x7f; }
                const auto Error = F.Residency->Complete(Request->Token, Issuer, Data);
                Require(Error.empty(), "bounded explicit canonical-air result accepted");
            }
            return F.Residency->Covers(Area({0, 0, 0}));
        });
        Require(F.Storage.GetStats().MaterializedPages == 0 && F.Source->GetRevision() == 1,
            "resolved canonical air needs no Field pages and is not an edit"); F.Empty();
    }
    void DurableGcAndFailure() {
        Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Authored),
            TerrainManifest{ProjectId{{3}}, {4, 5}, {}, {}})));
        F.Areas = {Area({0, 0, 0})}; F.Ready({0, 0, 0});
        for (int I = 1; I <= 20; ++I) { F.Edit({2, 2, 2}, {-1024, static_cast<MaterialId>(I)}); F.Flush(); }
        Require(F.Provider->Records() == 2 && F.Provider->Deleted >= 19 && F.Provider->LargestValue <= PersistenceMaxValueBytes,
            "post-CAS obsolete leaf reclamation keeps repeated current-root records bounded");
        F.Provider->NextRoot = PersistenceStatus::Denied; F.Edit({2, 2, 2}, {-1024, 98}); F.Areas.clear();
        Until([&] { F.Step(); return F.Durable->GetFailure() == PersistenceStatus::Denied; });
        Require(F.Durable->IsDirty() && F.Storage.GetStats().MaterializedPages == 1 &&
            F.Persistence->PollWriteDrain() == PersistenceStatus::Denied,
            "durable denial retains dirty native contents and prevents successful leave");
        Require(!SourceDurability::Start(F.Source, F.Persistence), "duplicate world-global source slot is denied");
    }
    void MultipartAndUncertainReopen() {
        Field Dense;
        auto Source = Take(RegionSource::Create(Definition()));
        for (int Tile = 0; Tile < 8; ++Tile) {
            std::vector<SampleWrite> Writes;
            const int X0 = (Tile & 1) * 16, Y0 = ((Tile >> 1) & 1) * 16, Z0 = ((Tile >> 2) & 1) * 16;
            for (int Z = Z0; Z < Z0 + 16; ++Z) for (int Y = Y0; Y < Y0 + 16; ++Y) for (int X = X0; X < X0 + 16; ++X) {
                const int Index = X + 32 * (Y + 32 * Z);
                Writes.push_back({{X, Y, Z}, {static_cast<std::int16_t>(-1 - Index % 32000), static_cast<MaterialId>(Index + 1)}});
            }
            auto Edit = Take(Field::Prepare(Take(Dense.Capture(std::array{ChunkKey{0, 0, 0}})), Writes));
            if (Tile == 7) Require(Source->Install(Take(Source->PrepareOverrides(Edit.GetPreview(), Edit.GetChanges()))),
                "large immutable override reserves before Field commit");
            Take(Dense.Commit(std::move(Edit)));
        }
        Require(Source->GetOverrideBytes() > PersistenceMaxValueBytes, "fixture exercises multipart immutable leaves");
        auto Provider = std::make_shared<AuditProvider>();
        {
            auto Runtime = std::make_shared<PersistenceRuntime>(Provider, std::weak_ptr<DataModel>{});
            Runtime->TrackSessionWrites(); auto Durable = SourceDurability::Start(Source, Runtime); Require(bool(Durable), "multipart source admitted");
            Durable->Activate(); Provider->LoseRootAcknowledgement = true;
            Until([&] { Runtime->Pump(); Durable->Step(); return Durable->GetFailure() == PersistenceStatus::UnknownOutcome; });
            Require(Durable->GetDurableRevision() == 0 && Durable->IsDirty() && Runtime->PollWriteDrain() == PersistenceStatus::UnknownOutcome,
                "lost root acknowledgement never reports saved or permits successful leave");
            Runtime->Shutdown();
        }
        auto Reopened = Take(RegionSource::Create(Definition()));
        auto Runtime = std::make_shared<PersistenceRuntime>(Provider, std::weak_ptr<DataModel>{});
        auto Durable = SourceDurability::Start(Reopened, Runtime); Durable->Activate();
        Until([&] { Runtime->Pump(); Durable->Step(); return Durable->IsInitialized(); });
        Require(Reopened->GetRevision() == Source->GetRevision() &&
            Reopened->ReadOverride({0, 0, 0})->Digest == Source->ReadOverride({0, 0, 0})->Digest &&
            Durable->GetDurableRevision() == Reopened->GetRevision() && Provider->LargestValue <= PersistenceMaxValueBytes,
            "fresh world reconstructs the actually committed root and exact multipart content");
        Runtime->Shutdown();
    }
    void RetiredWriterProgressAndReplacement() {
        auto Provider = std::make_shared<AuditProvider>();
        auto Runtime = std::make_shared<PersistenceRuntime>(Provider, std::weak_ptr<DataModel>{});
        auto Source = Take(RegionSource::Create(Definition())); Field Storage;
        auto Edit = Change(Storage, {2, 2, 2}, {-1024, 7});
        Require(Source->Install(Take(Source->PrepareOverrides(Edit.GetPreview(), Edit.GetChanges()))), "retired writer owns committed content");
        auto Owner = SourceDurability::Start(Source, Runtime); Owner->Activate(); Owner.reset();
        auto Replacement = Take(RegionSource::Create(Definition())); std::shared_ptr<SourceDurability> Next;
        Until([&] { Runtime->Pump(); Next = SourceDurability::Start(Replacement, Runtime); return bool(Next); });
        Next->Activate(); Until([&] { Runtime->Pump(); return Next->IsInitialized(); });
        Require(Replacement->GetRevision() == 2 && Replacement->ReadOverride({0, 0, 0})->Digest == Source->ReadOverride({0, 0, 0})->Digest,
            "abandoned dirty writer progresses during gameplay before same-slot replacement");
        Next.reset();
        for (int Index = 0; Index < 80; ++Index) {
            auto NewSource = Take(RegionSource::Create(Definition()));
            auto Candidate = SourceDurability::Start(NewSource, Runtime);
            Require(bool(Candidate), "clean retired writers do not consume lifetime registry capacity");
            Candidate->Activate(); Until([&] { Runtime->Pump(); return Candidate->IsInitialized(); });
        }
        Runtime->Shutdown();
    }
}
int main(int Argc,char **Argv) try {
    if(Argc==2 && std::string_view(Argv[1])=="--visual-plan-capacity") {HighVisualPlanCapacity();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-backpressure") {HierarchicalPublicationBackpressure();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-read-budget") {DenseAuthoredVisualReadBudget();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-publication") {QueuedHierarchyPublicationFences();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-canonical-overrides") {CanonicalVisualOverrides();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-overrides") {RegionalVisualOverrideFences();RegionalHierarchicalEdits();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-collar") {HierarchicalPhysicalCollar();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-collar-compact") {HierarchicalPhysicalCollar("Compact");return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-collar-balanced") {HierarchicalPhysicalCollar("Balanced");return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-hierarchy") {HierarchicalVisualSource();AuthoredHierarchicalFeature();HierarchicalIssuerRetirement();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-frontier-repro") {SurfaceFrontierFindsGroundOutsideCameraRays();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-empty-repro") {EmptyVisualTargetsDoNotStarveSurfaces();return 0;}
    AuthoredIndependentVisualResidency(); ProceduralVisualTokensAndCancellation();
    FinePreviewDoesNotAssumePhysicalRadius();
    SurfaceFrontierFindsGroundOutsideCameraRays();
    HierarchicalVisualSource();
    AuthoredHierarchicalFeature();
    HierarchicalIssuerRetirement();
    RegionalVisualOverrideFences();RegionalHierarchicalEdits();
    CanonicalVisualOverrides();
    DenseAuthoredVisualReadBudget();
    HierarchicalPublicationBackpressure();
    HighVisualPlanCapacity();
    QueuedHierarchyPublicationFences();
    // The complete workload uses the calibrated explicit partition. The legacy
    // allocation remains separately reproducible through --visual-collar.
    HierarchicalPhysicalCollar("Compact");
    EmptyVisualTargetsDoNotStarveSurfaces();
    AuthoredTravelSaveReopen(); BoundedSourceLeafAdmission(); PacketRefillsAtPublication(); ProceduralFailureStalenessAndReversal(); DurableGcAndFailure(); MultipartAndUncertainReopen();
    RetiredWriterProgressAndReplacement();
    std::cout << "[Terrain:SourceResidencyTests] Passed\n"; return 0;
} catch (const std::exception &Error) { std::cerr << "[Terrain:SourceResidencyTests] " << Error.what() << '\n'; return 1; }
