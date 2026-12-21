// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/SourceResidency.hpp"
#include "terrain/SourceVisualResidency.hpp"
#include "terrain/SourceVisualHierarchy.hpp"
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_timer.h>
#include "terrain/PhysicsStage.hpp"
#include "terrain/ScenePersistence.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/persistence/LocalPersistenceProvider.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include "gargantuan/runtime/VisualTile.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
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
#include "terrain/VisualGroundProbe.hpp"
#include "terrain/GroundProbeLog.hpp"
#include "terrain/SourceVisualQuery.hpp"
#include "terrain/ExteriorVolumePlan.hpp"
#include "terrain/ExteriorHeightRootCover.hpp"
#include "terrain/ExteriorQuality.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "terrain/SourceExteriorInputs.hpp"
#include "terrain/SourceHeightChangeCandidates.hpp"
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include "terrain/SourceExteriorObserver.hpp"
#include "terrain/VisualAuthoredHalo.hpp"
#include "terrain/HeightBoundaryCapture.hpp"
#include "terrain/VisualPublicationCover.hpp"
#include "terrain/VisualPublicationNeighbors.hpp"
#include "terrain/VisualPublicationBackpressure.hpp"
#include "terrain/transitions/TransitionCell.hpp"
#include "terrain/transitions/VisualTileFaces.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "assets/AssetImporter.hpp"
#include "VisualTilePlanReference.hpp"
#include "ExteriorMixedBakedFixture.hpp"
#include "GroundworkConvergenceCodec.hpp"
#include "GroundworkConvergenceProgram.hpp"
#include "GroundworkConvergenceProducer.hpp"
#include "TerrainMaterialProbe.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <iterator>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <mutex>
#include <set>
#include <source_location>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <stop_token>

using namespace gargantuan;
using namespace gargantuan::terrain;
using namespace std::chrono_literals;
#ifndef GARGANTUAN_SOURCE_TEST_WAIT_SECONDS
#define GARGANTUAN_SOURCE_TEST_WAIT_SECONDS 20
#endif
namespace {
    void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
    void StreamingServiceDenied(){
        Field Storage;PhysicsWorld Physics{PhysicsWorldConfig{}};
        const auto Attempt=TerrainRuntime::Start(Storage,{37,1},Physics,true);
        Require(!Attempt&&Attempt.error()==EditStatus::Unavailable,"unsupported or ambiguous service profile did not return Unavailable");
        Require(!Storage.GetStats().MaterializedPages&&!Physics.GetCollisionResidency().ActiveConsumers,"denied profile retained field or collision demand");
        std::cout<<"[Terrain:Startup] Unavailable=PASS NoFieldOrCollisionDemand=PASS\n";
    }
    void LegacyStartupValidation(){
        const std::array<const char*,6>Names{
            "GARGANTUAN_TERRAIN_SERVICE_POLICY","GARGANTUAN_TERRAIN_NUMERICAL_OVERLAP",
            "GARGANTUAN_TERRAIN_PHYSICAL_PLAN_OVERLAP","GARGANTUAN_TERRAIN_PHYSICAL_PLAN_ADMISSION",
            "GARGANTUAN_TERRAIN_PHYSICAL_PLAN_BUILD","GARGANTUAN_TERRAIN_PHYSICAL_BASELINE_INTAKE"};
        struct ModeLifetime{
            const std::array<const char*,6>&Names;
            std::array<std::optional<std::string>,6>Previous;
            bool RestoreNeeded{true};
            static int Write(const char*Name,const char*Value)noexcept{
#if defined(_WIN32)
                return _putenv_s(Name,Value?Value:"");
#else
                return Value?setenv(Name,Value,1):unsetenv(Name);
#endif
            }
            explicit ModeLifetime(const std::array<const char*,6>&Names):Names(Names){
                for(std::size_t I=0;I<Names.size();++I)if(const auto*Value=std::getenv(Names[I]))Previous[I]=Value;
            }
            void Restore(){
                for(std::size_t I=0;I<Names.size();++I)
                    Require(Write(Names[I],Previous[I]?Previous[I]->c_str():nullptr)==0,"startup control could not restore environment");
                RestoreNeeded=false;
            }
            ~ModeLifetime(){if(RestoreNeeded)for(std::size_t I=0;I<Names.size();++I)(void)Write(Names[I],Previous[I]?Previous[I]->c_str():nullptr);}
        }Mode{Names};
        const auto Set=[&](std::size_t I,const char*Value){Require(ModeLifetime::Write(Names[I],Value)==0,"startup control could not set environment");};
        const auto Clear=[&]{for(std::size_t I=0;I<Names.size();++I)Set(I,nullptr);};
        unsigned Accepted{},Denied{};
        const auto Accept=[&]{
            Field Storage;PhysicsWorld Physics{PhysicsWorldConfig{}};
            auto Attempt=TerrainRuntime::Start(Storage,{37,1},Physics,true);
            Require(Attempt.has_value()&&bool(*Attempt),"supported Legacy startup was denied");
            Require(!Storage.GetStats().MaterializedPages&&!Physics.GetCollisionResidency().ActiveConsumers,"empty Legacy startup retained field or collision demand");
            Attempt->reset();
            Require(!Storage.GetStats().MaterializedPages&&!Physics.GetCollisionResidency().ActiveConsumers,"empty Legacy shutdown retained field or collision demand");
            ++Accepted;
        };
        const auto Deny=[&]{StreamingServiceDenied();++Denied;}; // Any thrown startup exception fails this control.
        Clear();Accept(); // Completely unset controls.
        Set(0,"Legacy");Accept();
        for(std::size_t I=1;I<Names.size();++I)Set(I,"Disabled");
        Accept(); // Explicit Legacy plus every removed flag explicitly Disabled.
        Set(0,nullptr);Accept(); // Unset policy plus explicit Disabled flags.
        for(const auto*Policy:{"Progressive","Unknown"}){Clear();Set(0,Policy);Deny();}
        for(std::size_t I=1;I<Names.size();++I)for(const auto*Value:{"Enabled","Unknown"}){
            Clear();Set(0,"Legacy");Set(I,Value);Deny();
        }
        Mode.Restore();
        Require(Accepted==4&&Denied==12,"startup control matrix lost a case");
        std::cout<<"[Terrain:Startup] LegacyMatrix Accepted=4 Denied=12 FreshFieldPerCase=PASS NoThrowingDenial=PASS EnvironmentRestore=PASS\n";
    }
    void BootstrapSourceTestSchema(){
        static const bool Ready=[] {BootstrapNativeRuntimeSchema();return true;}();
        static_cast<void>(Ready);
    }
    template<class T, class E> T Take(std::expected<T, E> Value) {
        Require(Value.has_value(), "source operation unexpectedly rejected"); return std::move(*Value);
    }
    template<class F> void Until(F Done, std::source_location Site = std::source_location::current()) {
        const auto Deadline = PersistenceClock::now() + std::chrono::seconds{GARGANTUAN_SOURCE_TEST_WAIT_SECONDS};
        while (!Done()) {
            if (PersistenceClock::now() >= Deadline)
                throw std::runtime_error("source acceptance deadline at line " + std::to_string(Site.line()) +
                    " in " + Site.function_name());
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
        Fixture(std::shared_ptr<RegionSource> Input, std::shared_ptr<AuditProvider> Backend = std::make_shared<AuditProvider>(),
            std::shared_ptr<const TerrainMaterialPalette>Palette={}, std::size_t RegionLimit=0)
            : Provider(std::move(Backend)), Persistence(std::make_shared<PersistenceRuntime>(Provider, std::weak_ptr<DataModel>{})),
              Source(std::move(Input)), Durable(SourceDurability::Start(Source, Persistence)) {
            if(Palette)Runtime=Take(TerrainRuntime::Start(Storage,{37,1},Physics,true,false,false,std::move(Palette),true));
            Require(bool(Durable), "source durable owner admitted"); Durable->Activate();
            Runtime->BindLogicalSource(Source);
            Residency = std::make_unique<SourceResidency>(Source, Durable, Storage, *Runtime,
                [this](SpatialResidencyAudience Issuer) { return IssuerAlive&&Issuer == SpatialResidencyAudience{{12, 1}, 4}; }, RegionLimit);
            Persistence->TrackSessionWrites();
        }
        ~Fixture() { Residency.reset(); Runtime.reset(); Persistence->Shutdown(); }
        // Existing contour/authority fixtures use a synchronous producer.
        // Explicit overlap controls below call Residency->TakeRequest directly.
        std::optional<SourceGenerationRequest> TakeRequest(SpatialResidencyAudience Issuer) {
            const auto Info=Residency->GetInfo();
            // This historical producer owns no Busy buffer. Keep its original
            // synchronous intake; overlap controls use Residency directly and
            // explicitly exercise retained Busy packets and physical preemption.
            if(Info.VisualNumericalIntakeAllowed&&(Info.Loading||Info.Admitting||Info.Jobs||Info.Retiring))return {};
            if(Info.Visual.Hierarchical&&Info.Visual.Jobs&&!Info.Requested)return {};
            return Residency->TakeRequest(Issuer);
        }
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
    void SourcePhysicalRegionProfiles(){
        const SpatialResidencyAudience Issuer{{12,1},4};
        const std::vector<SpatialDestinationBounds> Spawn{
            {{-160,1,-128},{-65,2,-33}},{{-126,33,-126},{-125,34,-65}}};
        const SpatialDestinationBounds Remote{{30,19,-2147},{33,22,-2144}};
        for(const auto Limit:{SourceResidency::MaximumRegions,SourceResidency::MaximumRegionLimit}){
            Fixture F(Take(RegionSource::Create(Definition())),std::make_shared<AuditProvider>(),{},Limit);
            Until([&]{F.Persistence->Pump();return F.Durable->IsInitialized();});
            Require(F.Residency->GetPhysicalInfo().MaximumRegions==Limit&&F.Residency->GetInfo().MaximumRegions==Limit,
                "source diagnostics did not report selected physical capacity");
            F.Areas=Spawn;Require(F.Residency->SetDemand(F.Areas)&&F.Residency->GetPhysicalInfo().Required==87,
                "retained reopen spawn demand must contain87 addresses");
            F.Areas.push_back(Remote);const bool Accepted=F.Residency->SetDemand(F.Areas);
            Require(Accepted==(Limit==256),"135-region collision demand did not follow its selected profile");
            Require(!F.Residency->Covers(Remote),"unproduced remote content became collision-ready");
            if(!Accepted){
                Require(F.Residency->GetPhysicalInfo().DemandBudgetExceeded&&F.Residency->GetPhysicalInfo().Required==87,
                    "default capacity denial mutated accepted demand");
                F.Areas=Spawn;
            }else{
                Require(F.Residency->GetPhysicalInfo().Required==135,"exact remote boundary union changed");
                // Explicit oversized demand must retain the previously accepted state.
                auto Oversized=F.Areas;Oversized.push_back({{4096,0,4096},{4319,1,4319}});
                Require(!F.Residency->SetDemand(Oversized)&&F.Residency->GetPhysicalInfo().DemandBudgetExceeded&&
                    F.Residency->GetPhysicalInfo().Required==135,"256-region hard bound was bypassed");
            }
            unsigned Produced{};
            Until([&]{F.Step();while(const auto R=F.Residency->TakeRequest(Issuer)){
                Require(!R->Visual,"physical-only fixture produced optional visual work");
                std::vector<std::uint8_t> Bytes(32*32*32*6);
                for(std::size_t I=0;I<Bytes.size();I+=6){Bytes[I]=255;Bytes[I+1]=127;}
                const SamplePoint Point{31,20,-2146};
                if(GetChunkKey(Point)==GetChunkKey(R->Bounds.Min)){
                    const auto Offset=6*static_cast<std::size_t>((Point.X-R->Bounds.Min.X)+32*((Point.Y-R->Bounds.Min.Y)+32*(Point.Z-R->Bounds.Min.Z)));
                    Bytes[Offset]=0;Bytes[Offset+1]=252;Bytes[Offset+2]=1;
                }
                Require(F.Residency->Complete(R->Token,Issuer,Bytes).empty(),"bounded physical result rejected");++Produced;
            }
            const auto Info=F.Residency->GetPhysicalInfo();
            Require(Info.Jobs<=2&&Info.PreparedBytes<=SourceResidency::MaximumPreparedBytes,
                "region profile widened decoder or prepared allowances");
            return !Info.Requested&&!Info.Generating&&!Info.Loading&&!Info.Admitting&&
                F.Residency->Covers(F.Areas.front())&&(Limit==128||F.Residency->Covers(Remote));});
            Require(Produced==(Limit==128?87u:135u),"region fixture skipped required source work");
            if(Limit==256)Require(Take(F.Storage.Read({31,20,-2146}))==Sample{-1024,1}&&
                F.Runtime->GetPhysicsStage().GetBodyCount()>0,"remote readiness omitted actual Field/collision materialization");
            F.Empty();Require(F.Residency->GetPhysicalInfo().Jobs==0,"physical region withdrawal did not drain");
            Fixture Air(Take(RegionSource::Create(Definition(RegionSourceKind::Authored),TerrainManifest{ProjectId{{3}},{4,5},{},{}})),
                std::make_shared<AuditProvider>(),{},Limit);
            for(std::size_t I=0;I<Limit;++I){const auto X=static_cast<std::int64_t>(I)*32;
                Require(Air.Residency->TrackEdit({{X,2,2},{X+1,3,3}}),"canonical-air edit tracking rejected selected capacity");}
            const auto X=static_cast<std::int64_t>(Limit)*32;
            Require(!Air.Residency->TrackEdit({{X,2,2},{X+1,3,3}}),"edit tracking exceeded selected region cap");
            Air.Empty();
        }
        std::cout<<"[Terrain:PhysicalRegionProfile] Default128Denies135 Expanded256Admits135 OversizedDenied ReadinessAndDrain=PASS\n";
    }
    void SourceObserverRegionalEditFence(){
        BootstrapSourceTestSchema();
        const SamplePoint Near{2,2,2};
        for(unsigned Mode=0;Mode<3;++Mode){
            const SamplePoint Ready{Mode==2?-62:-30,2,2},KnownAir{Mode==2?66:34,2,2};
            Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"observer-edit-fence-"+std::to_string(Mode)),
                TerrainManifest{ProjectId{{3}}, {4,5}, {}, {}})));
            Until([&]{F.Persistence->Pump();return F.Durable->IsInitialized();});
            Take(F.Source->ConfigureExteriorHeight({ExteriorHeightProvider::Procedural,"observer-edit-column-v1",-8192,-8192,8192,8192,-16,64,.25,.125,0,6,{}}));
            Require(F.Residency->TrackEdit({Ready,{Ready.X+1,Ready.Y+1,Ready.Z+1}}),"current canonical-air Ready record not reserved");
            const auto Observer=[&]{return ProveSourceExteriorObserver(*F.Source,{Ready.X+.25,2.5,2.5},
                [&](auto Point){return F.Residency->ReadVerifiedSample(Point);});};
            const auto Readable=[&]{return F.Residency->ReadVerifiedSample(Ready)==std::optional(AirSample)&&
                F.Residency->ReadVerifiedSample(KnownAir)==std::optional(AirSample)&&Observer().Status==ExteriorObserverStatus::Exterior;};
            Require(Readable(),"current Ready/authoritative-air inputs unavailable before held edit");
            {ExecutionDomainScope Worker(ExecutionDomain::Worker);
                Require(!F.Residency->ReadVerifiedSample(Ready),"Worker borrowed Main pending-edit absence");}
            Require(!F.Residency->ReadVerifiedSample({MaximumSampleCoordinate+1,0,0}),"invalid sample became verified");
            const auto FieldBefore=F.Storage.GetRevision(),SourceBefore=F.Source->GetRevision();
            const auto Submit=[&](SamplePoint Point){
                std::vector Writes{SampleWrite{Point,{-1024,1}}};
                if(Mode==0){
                    Require(F.Residency->TrackEdit({Point,{Point.X+1,Point.Y+1,Point.Z+1}}),"ordinary semantic tracking denied");
                    return Take(F.Runtime->Submit(std::move(Writes),F.Source->GetRevision()));
                }
                if(Mode==1)return Take(F.Runtime->SubmitMaterialization(std::move(Writes)));
                const auto Key=GetChunkKey(Point);Writes.clear();Writes.reserve(32*32*32);
                for(int Z=0;Z<32;++Z)for(int Y=0;Y<32;++Y)for(int X=0;X<32;++X)
                    Writes.push_back({{Key.X*32+X,Key.Y*32+Y,Key.Z*32+Z},{-1024,1}});
                return Take(F.Runtime->SubmitSourceMaterialization(Key,std::move(Writes)));
            };
            struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
            struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
            for(unsigned N=0;N<2;++N)F.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
            Until([&]{return G->Started.load()==2;});
            std::array<EditTicket,EditCoordinator::MaximumOutstanding>Tickets{};
            for(unsigned N=0;N<3;++N){
                Tickets[N]=Submit({322+320*std::int64_t(N),2,2});
                Require(F.Runtime->GetEditResourceInfo().PendingEdits==N+1&&Readable(),
                    "unrelated real pending edit refused current observer samples");
            }
            Tickets.back()=Submit(Near);
            // Both samples are outside raw writes, in the actual captured
            // outer halo: chunks±1 for one-point edits, ±2 for the full leaf.
            Require(F.Runtime->GetEditResourceInfo().PendingEdits==4&&!F.Residency->ReadVerifiedSample(Ready)&&
                !F.Residency->ReadVerifiedSample(KnownAir),"pending full dependency closure did not fence Ready/known-air samples");
            const auto Refused=Observer();Require(Refused.Status==ExteriorObserverStatus::Unknown&&Refused.SamplesRead==1,
                "intersecting native job did not refuse the actual observer's first verified read");
            Require(F.Runtime->Cancel(Tickets.back()),"actual intersecting pending edit cancellation denied");
            Require(F.Runtime->Poll().empty()&&F.Runtime->GetEditResourceInfo().PendingEdits==4&&
                !F.Residency->ReadVerifiedSample(Ready)&&!F.Residency->ReadVerifiedSample(KnownAir),
                "canceled-undrained edit dropped its observer fence");
            for(unsigned N=0;N<3;++N)Require(F.Runtime->Cancel(Tickets[N]),"unrelated cancellation denied");
            G->Release.store(true);
            std::map<EditTicket,EditReceipt>Receipts;
            Until([&]{for(const auto&R:F.Runtime->Poll())Receipts[R.Ticket]=R;return Receipts.size()==Tickets.size();});
            for(const auto Ticket:Tickets)Require(Receipts.at(Ticket).Status==EditStatus::Canceled,"canceled held edit published");
            Require(Readable()&&F.Storage.GetRevision()==FieldBefore&&F.Source->GetRevision()==SourceBefore,
                "canceled drain changed authority or failed regional observer recovery");

            const auto Prepared=Submit(Near);
            Until([&]{return F.Runtime->GetEditResourceInfo().PreparedEdits==1;});
            Require(!F.Residency->ReadVerifiedSample(Ready)&&!F.Residency->ReadVerifiedSample(KnownAir),
                "finished-but-uncollected edit lost its observer dependency fence");
            Require(F.Runtime->Cancel(Prepared)&&!F.Residency->ReadVerifiedSample(Ready),"prepared cancellation prematurely released observer fence");
            Until([&]{for(const auto&R:F.Runtime->Poll())Receipts[R.Ticket]=R;return Receipts.contains(Prepared);});
            Require(Receipts.at(Prepared).Status==EditStatus::Canceled&&Readable()&&F.Storage.GetRevision()==FieldBefore,
                "prepared canceled drain did not restore unchanged current reads");
            if(Mode==0){
                const auto Committed=Submit(Near);
                Require(!F.Residency->ReadVerifiedSample(Near),"pending semantic write was readable before commit");
                Until([&]{for(const auto&R:F.Runtime->Poll())Receipts[R.Ticket]=R;return Receipts.contains(Committed);});
                Require(Receipts.at(Committed).Status==EditStatus::Committed&&F.Storage.GetRevision()>FieldBefore&&
                    F.Source->GetRevision()>SourceBefore&&F.Residency->ReadVerifiedSample(Near)==std::optional(Sample{-1024,1})&&Readable(),
                    "relevant commit failed current Field/source-overlay read recovery");
            }
        }
        Fixture Unknown(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"observer-edit-procedural-unknown"))));
        Until([&]{Unknown.Persistence->Pump();return Unknown.Durable->IsInitialized();});
        Require(!Unknown.Residency->ReadVerifiedSample({-30,2,2}),"regional edit absence invented procedural canonical air");
        std::cout<<"[Terrain:ObserverEditFence] real semantic/materialization/source-leaf pending, four-job halo fence, cancel/drain/prepared recovery and unknown/Worker controls PASS\n";
    }
    void PhysicalHeightDemandEnvelope(){
        BootstrapSourceTestSchema();
        Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"height-demand-known-air"),
            TerrainManifest{ProjectId{{3}}, {4,5}, {}, {}})));
        Require(F.Residency->HasPhysicalHeightContact({20,20,0}),"fresh owner falsely proves empty physical demand");
        const std::array First{Area({0,0,0})};Require(F.Residency->SetDemand(First),"known-air physical demand denied");
        const auto I=F.Residency->GetPhysicalInfo();
        Require(I.Required>0&&!I.Requested&&!I.Generating&&!I.Loading&&!I.Admitting&&!I.Ready&&!I.Retiring&&!I.Failed,
            "known-air stimulus unexpectedly has region records");
        Require(F.Residency->HasPhysicalHeightContact({0,0,0})&&F.Residency->HasPhysicalHeightContact({2,0,0})&&
            !F.Residency->HasPhysicalHeightContact({20,20,0}),"complete known-air/core-edge physical demand missing");
        const std::array Second{Area({-10,0,3})};Require(F.Residency->SetDemand(Second),"replacement physical demand denied");
        Require(!F.Residency->HasPhysicalHeightContact({0,0,0})&&F.Residency->HasPhysicalHeightContact({-10,3,0}),
            "demand replacement reused old absence/contact");
        auto Bad=First;Bad[0].Minimum.x=std::numeric_limits<float>::quiet_NaN();
        Require(!F.Residency->SetDemand(Bad)&&F.Residency->HasPhysicalHeightContact({20,20,0}),"invalid demand retained an absence proof");
        Require(F.Residency->SetDemand({})&&!F.Residency->HasPhysicalHeightContact({0,0,0}),"valid empty demand not distinguished from unknown");
        {ExecutionDomainScope Worker(ExecutionDomain::Worker);
            Require(F.Residency->HasPhysicalHeightContact({20,20,0}),"Worker used Main demand absence");}
        SourcePhysicalDemandEnvelope E;Require(E.Contacts({0,0,0}),"default metadata is not unknown");
        E.Begin();E.Include({-1,0,-1});E.Include({1,0,1});
        Require(E.Contacts({0,0,0}),"envelope gap incorrectly proves no contact");E.Reset();Require(E.Contacts({20,20,0}),"reset reused absence");
    }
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
#include "LegacyVisualCompletionTests.hpp"
    void ExteriorHeightOwnerAcquisition(bool Publication=false,bool Mixed=false,bool Exit=false,unsigned ImmediateProbe=0){
        BootstrapSourceTestSchema();AssetService Assets;constexpr AssetId MaterialAsset{91,4};
        const auto Artifact=Take(EncodeAssetArtifact(ImportedMaterial{},AssetKind::Material));
        const auto Digest=AssetContentId::Hash(*Artifact).ToString();AssetRuntimeSnapshot Snapshot;
        Snapshot.CatalogJson="{\"Format\":\"GargantuanRuntimeAssets\",\"Version\":1,\"Assets\":[{\"AssetId\":\""+MaterialAsset.ToString()+
            "\",\"Reference\":\""+AssetReference::FromAssetId(MaterialAsset).Value+"\",\"Kind\":\"Material\",\"Name\":\"Height test\",\"ContentId\":\""+Digest+
            "\",\"ContentRevision\":1,\"State\":\"Ready\",\"Dependencies\":[]}]}";
        Snapshot.Artifacts.push_back({"assets/artifacts/"+Digest+".gasset",Artifact});Assets.LoadRuntimeAssetSnapshot(Snapshot);
        const auto Palette=Take(TerrainMaterialPalette::Resolve(Assets,std::array{TerrainMaterialBinding{1,MaterialAsset}}));
        auto Def=Definition(RegionSourceKind::Procedural,"exterior-owner-acquisition");Def.MaterialContract=Palette->GetContract().ToString();
        auto Source=Take(RegionSource::Create(Def));
        ExteriorHeightDefinition Height{ExteriorHeightProvider::Procedural,"height-test-v1",-8192,-8192,8192,8192,0,48,.25,.125,0,1,{}};
        Take(Source->ConfigureExteriorHeight(Height));Fixture Test(Source,std::make_shared<AuditProvider>(),Palette);
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=Policy.MaterialBlending=true;Policy.SurfaceView=TerrainSurfaceView::HybridExterior;
        if(Mixed){constexpr std::size_t MiB=1024u*1024u;Policy.ResidentGeometryBudget=192*MiB;Policy.TerrainResidentGeometryBudget=160*MiB;
            Policy.PreparedGeometryBudget=32*MiB;Policy.TerrainPreparedGeometryBudget=16*MiB;}
        if(ImmediateProbe==3){constexpr std::size_t MiB=1024u*1024u;
            Policy.ResidentGeometryBudget=320*MiB;Policy.TerrainResidentGeometryBudget=256*MiB;
            Policy.PreparedGeometryBudget=136*MiB;Policy.TerrainPreparedGeometryBudget=128*MiB;
            Require(GetSourceVisualClaimLimit()==8&&std::getenv("GARGANTUAN_TERRAIN_MIXED_PREPARATION")&&
                std::string_view(std::getenv("GARGANTUAN_TERRAIN_MIXED_PREPARATION"))=="Enabled","height batch requires explicit opt-in/eight claims");}
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"height acquisition policy unsupported");
        auto Camera=VisualCamera();Camera.Position.y=80;if(ImmediateProbe==3)Camera.Position.x=16;
        const SpatialResidencyAudience Issuer{{12,1},4};std::uint64_t PolicyRevision=1;
        const auto Pump=[&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);};
        Until([&]{Pump();return Test.Residency->GetInfo().Visual.ExteriorTargets>=(ImmediateProbe?4u:2u);});
        if(ImmediateProbe){
            const bool HeightBatch=ImmediateProbe==3;const std::size_t Owners=HeightBatch?4u:1u;
            std::vector<SourceGenerationRequest>Requests(HeightBatch?8u:4u);
            for(auto&R:Requests){const auto Next=Test.Residency->TakeRequest(Issuer);Require(Next&&Next->Exterior,"immediate height control lacked four actual claims");R=*Next;}
            struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
            struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
            for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
            Until([&]{return G->Started.load()==2;});
            ExteriorHeightPayload P;P.MaximumError=.01;P.Cells.fill(1);for(auto&N:P.Nodes)N={16,1};
            const auto First=Take(EncodeExteriorHeight(*Requests[0].Exterior,P));
            Require(Test.Residency->Complete(Requests[0].Token,{{13,1},4},First)=="Stale"&&
                Test.Residency->Complete(Requests[0].Token,Issuer,std::span(First).first(8))=="Invalid",
                "immediate preparation weakened issuer or frame-size validation");
            trace::Event("TestImmediateHeightBurstStart",ImmediateProbe);
            const auto Before=Test.Residency->GetInfo().Visual;std::size_t Accepted{},Busy{},Synchronous{};
            for(std::size_t N=0;N<Requests.size();++N){
                auto Data=Take(EncodeExteriorHeight(*Requests[N].Exterior,P));const bool Malformed=ImmediateProbe==2&&N<2;
                if(Malformed)std::ranges::fill(Data,0);
                const auto Result=Test.Residency->Complete(Requests[N].Token,Issuer,Data);
                const auto Current=Test.Residency->GetInfo().Visual;
                if(Result=="Busy"){Require(Current.Jobs==Owners,"height backpressure lost its actual asynchronous owners");++Busy;continue;}
                Require(Result.empty(),"valid-sized height completion changed its accepted/failed token semantics");++Accepted;
                Require(Test.Residency->Complete(Requests[N].Token,Issuer,Data)=="Stale"&&!Test.Residency->FailRequest(Requests[N].Token,Issuer),
                    "immediate/queued height token reused or counted a second failure");
                if(!Current.Jobs){++Synchronous;
                    if(Malformed)Require(Current.Failures==Before.Failures+Synchronous&&!Current.ExteriorPrepared,
                        "malformed immediate completion did not fail exactly once without an eligible cache");
                    else Require(Current.ExteriorPrepared>Before.ExteriorPrepared&&!Current.ExteriorAvailable,
                        "immediate height omitted PackedBase cache or granted premature coverage");
                }
                if(!N)Require(!Current.Jobs&&(Malformed?Current.Failures==Before.Failures+1:Current.ExteriorPrepared==Before.ExteriorPrepared+1),
                    "first supplied height did not finish complete cache/failure admission while both workers were held");
            }
            trace::Event("TestImmediateHeightBurstEnd",ImmediateProbe,Accepted,0,0,0,Synchronous);
            const auto Held=Test.Residency->GetInfo().Visual;
            const auto WorkBudget=GetSourceVisualWorkBudget(Policy.GetTerrainPreparedGeometryBudget());
            Require(Synchronous>=1&&Synchronous<=2&&Accepted>=Owners+1&&Accepted<=Owners+2&&Busy&&Held.Jobs==Owners&&WorkBudget&&Held.Bytes>=Owners*WorkBudget&&
                !Held.ExteriorAvailable&&!Held.CoveredRoots&&Test.Storage.GetStats().MaterializedPages==0&&
                Test.Runtime->GetPhysicsStage().GetBodyCount()==0&&Source->GetRevision()==1,
                "immediate burst cap/fallback ownership or canonical authority changed");
            Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
            Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"immediate fallback retirement policy denied");
            Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
            const auto Canceled=Test.Residency->GetInfo().Visual;
            Require(Canceled.Jobs==Owners&&Canceled.Bytes>=Owners*WorkBudget&&!Canceled.ExteriorAvailable,"immediate fallback pins released before drain");
            for(const auto&R:Requests)Require(Test.Residency->Complete(R.Token,Issuer,First)=="Stale","retired height completion remained live");
            G->Release.store(true);Until([&]{Pump();return !Test.Residency->GetInfo().Visual.Jobs;});
            const auto Drained=Test.Residency->GetInfo().Visual;
            Require(Drained.Stale>Held.Stale&&Drained.Failures==Held.Failures&&Drained.Bytes<Held.Bytes&&Source->GetRevision()==1,
                "queued height fallback accepted stale data, leaked reservation or added a cancellation failure");
            std::cout<<"[Terrain:ImmediateHeight] Mode="<<ImmediateProbe<<" Synchronous="<<Synchronous<<" Accepted="<<Accepted
                <<" held workers/cache/failed-token/burst/fallback/retirement PASS\n";return;
        }
        if(Mixed){
            ExteriorHeightPayload Payload;Payload.MaximumError=.01;Payload.Cells.fill(1);for(auto&N:Payload.Nodes)N={16,1};
            struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Released{};};auto G=std::make_shared<Gate>();
            struct Release{std::shared_ptr<Gate>G;~Release(){G->Released.store(true);}}ReleaseWork{G};
            std::size_t VolumeRequests{},CanonicalTopRequests{},CoarseBelowRequests{},SecondVolumeRequests{};bool Claimed{},SecondIsland{},Exited{};
            const auto VolumeData=[](const SourceGenerationRequest&R){const auto Side=R.SamplesPerAxis;std::vector<std::uint8_t>Data(Side*Side*Side*6);
                for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                    const auto WY=R.Bounds.Min.Y+std::int64_t(Y)*R.Stride;
                    const auto D=std::int16_t(std::clamp(std::max(double(WY)-16,-176.25-double(WY))*256/R.Stride,-1024.,1024.));
                    const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=((Z*Side+Y)*Side+X)*6;
                    Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;}return Data;};
            // One unsupported XZ patch, without inventing empty underground
            // volume. The only volume dispatches must be its requested-Y
            // enclosure; adjacent height resources remain independently cached.
            const auto Produce=[&]{Claimed=false;Pump();if(const auto R=Test.TakeRequest(Issuer)){Claimed=true;
                std::vector<std::uint8_t>Data;
                if(R->Exterior){auto P=Payload;if(R->Exterior->Key.Contains({0,0,0})||(SecondIsland&&R->Exterior->Key.Contains({8,0,0})))P.Cells[0]=0;Data=Take(EncodeExteriorHeight(*R->Exterior,P));}
                else{const auto OriginX=R->Bounds.Min.X+std::int64_t(R->Stride);
                    Require(R->Visual&&(OriginX==0||(SecondIsland&&OriginX==256))&&R->Bounds.Min.Z==-std::int64_t(R->Stride),
                        "mixed fallback dispatched unrelated XZ volume instead of its restricted domain");
                    SecondVolumeRequests+=OriginX==256;
                    CanonicalTopRequests+=R->Level==0&&R->Bounds.Min.Y==-1;
                    CoarseBelowRequests+=R->Level>0&&R->Bounds.Min.Y+33*std::int64_t(R->Stride)<=0;
                    ++VolumeRequests;Data=VolumeData(*R);}
                if(Exit&&!R->Exterior){
                    for(unsigned I=0;I<2;++I)Test.Runtime->QueueSourceRead([G]{G->Started.fetch_add(1);while(!G->Released.load())std::this_thread::sleep_for(1ms);});
                    Until([&]{return G->Started.load()==2;});
                    Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"held domain source input denied");
                    Camera.Position.y=16; // no verified samples: observer leaves exterior, SAME policy epoch
                    Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                    const auto Draining=Test.Residency->GetInfo().Visual;
                    Require(Draining.Jobs==1&&Draining.Bytes>=8u*1024u*1024u&&Draining.ExteriorTargets==0&&
                        Test.Residency->Complete(R->Token,Issuer,Data)=="Stale","observer exit dropped queued domain pins or retained its revoked token");
                    G->Released.store(true);
                    Until([&]{Pump();return Test.Residency->GetInfo().Visual.Jobs==0;});
                    std::optional<SourceGenerationRequest>Again;std::size_t Attempts{};
                    Until([&]{Pump();if(const auto Next=Test.TakeRequest(Issuer)){
                        Require(++Attempts<=64&&!Next->Exterior,"legacy recovery exceeded bounded valid source scheduling");
                        if(Next->Stride==R->Stride&&Next->Bounds.Min==R->Bounds.Min){Again=*Next;return true;}
                        if(Attempts==1)std::cout<<"[Terrain:ExteriorExit] Old="<<R->Bounds.Min.X<<','<<R->Bounds.Min.Y<<','<<R->Bounds.Min.Z<<'/'<<R->Stride
                            <<" First="<<Next->Bounds.Min.X<<','<<Next->Bounds.Min.Y<<','<<Next->Bounds.Min.Z<<'/'<<Next->Stride<<'\n';
                        const auto Valid=VolumeData(*Next);Require(Test.Residency->Complete(Next->Token,Issuer,Valid).empty(),"legitimate legacy predecessor callback denied");}
                        return false;});
                    Require(Again&&Again->Token!=R->Token,"observer exit left the same retained legacy key permanently Loading");
                    Require(!Test.Residency->GetInfo().Visual.Failures&&Test.Storage.GetStats().MaterializedPages==0&&Source->GetRevision()==1,
                        "canceled domain work became source failure or changed canonical authority");
                    Exited=true;return;
                }
                Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"mixed domain numerical callback denied");
            }};
            if(Exit){Until([&]{Produce();return Exited;});std::cout<<"[Terrain:ExteriorHeightOwner] held domain observer exit/drain/legacy retry PASS\n";return;}
            Until([&]{Produce();const auto I=Test.Residency->GetInfo().Visual;return !Claimed&&CanonicalTopRequests&&CoarseBelowRequests&&I.ExteriorPrepared==I.ExteriorTargets&&
                I.ExteriorVolumeCutTargets&&I.ExteriorVolumeCutsCurrent==I.ExteriorVolumeCutTargets&&!I.Jobs;});
            const auto Initial=Test.Residency->GetInfo().Visual;
            const auto BeforeMove=VolumeRequests;
            Require(VolumeRequests<17&&Initial.ExteriorFallbackDomains==1&&Initial.ExteriorFallbackDomainsReady==1&&Initial.ExteriorAvailable&&!Initial.Failures&&
                Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0&&Source->GetRevision()==1,
                "actual mixed domain partition is incomplete or changed canonical authority/collision readiness");
            Camera.Position.y=81;for(unsigned I=0;I<8;++I)Produce();
            Require(VolumeRequests==BeforeMove,"subcell eye motion regenerated a stable complete fallback Y enclosure");
            Camera.Position.y=112;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
            const auto MovedCuts=Test.Residency->GetInfo().Visual;
            Require(MovedCuts.ExteriorVolumeCutsCurrent<MovedCuts.ExteriorVolumeCutTargets,"Y-domain movement retained current-cut readiness for obsolete nonempty output");
            Until([&]{Produce();const auto I=Test.Residency->GetInfo().Visual;return !Claimed&&!I.Jobs&&I.ExteriorVolumeCutTargets&&I.ExteriorVolumeCutsCurrent==I.ExteriorVolumeCutTargets;});
            Require(Test.Residency->GetInfo().Visual.ExteriorFallbackDomains==1&&!Test.Residency->GetInfo().Visual.Failures,
                "fallback Y movement lost domains or reused stale cut geometry");
            // New unsupported XZ island, with exactly the same eyeY/collar.
            // Height-only discovery does not increment volumetric ForcedEpoch;
            // the new domain must still replace its old cached input identity.
            SecondIsland=true;Camera.Position.x=1;
            Until([&]{Produce();const auto I=Test.Residency->GetInfo().Visual;return SecondVolumeRequests&&I.ExteriorFallbackDomains==2;});
            Require(!Test.Residency->GetInfo().Visual.Failures,"second fallback island failed instead of replacing domain inputs");
            Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
            Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"mixed domain policy retirement denied");Pump();
            Require(Test.Residency->GetInfo().Visual.ExteriorFallbackDomains==0,"retired domain forest remained selected");
            std::cout<<"[Terrain:ExteriorHeightOwner] actual mixed restricted domains/canonical interfaces/cache/Y movement PASS; acquisition-only scope superseded\n";return;
        }
        if(Publication){
            ExteriorHeightPayload Payload;Payload.MaximumError=.01;Payload.Cells.fill(1);for(auto&N:Payload.Nodes)N={16,1};
            std::size_t Requests{};bool HoldLast=true;
            // Explicit synchronous producer adapter: these controls exercise
            // owner admission/retirement, not external computation overlap.
            const auto Produce=[&]{Pump();const auto Info=Test.Residency->GetInfo().Visual;
                if(HoldLast&&Info.ExteriorPrepared+1>=Info.ExteriorTargets)return;
                if(const auto Request=Test.TakeRequest(Issuer)){
                Require(bool(Request->Exterior),"eligible complete height cohort dispatched a volumetric Y slab");
                const auto Data=Take(EncodeExteriorHeight(*Request->Exterior,Payload));
                Require(Test.Residency->Complete(Request->Token,Issuer,Data).empty(),"height publication input denied");++Requests;}};
            const auto Complete=[&]{const auto I=Test.Residency->GetInfo().Visual;return I.Exterior&&I.ExteriorAvailable&&I.CoverageRoots&&
                I.CoveredRoots==I.CoverageRoots&&I.ExteriorTargets==I.ExteriorReady&&I.ExteriorInterfaces&&I.ExteriorInterfaces==I.ExteriorInterfacesReady;};
            Until([&]{Produce();const auto I=Test.Residency->GetInfo().Visual;return I.ExteriorPrepared+1==I.ExteriorTargets&&!I.Jobs;});
            struct Gate{std::atomic<bool>Started{},Released{};};
            struct Release{std::array<std::shared_ptr<Gate>,2>Gates;~Release(){for(const auto&G:Gates)if(G)G->Released.store(true);}}Held;
            const auto Hold=[&](unsigned I){auto G=std::make_shared<Gate>();Held.Gates[I]=G;Test.Runtime->QueueSourceRead([G]{
                G->Started.store(true);while(!G->Released.load())std::this_thread::sleep_for(1ms);});return G;};
            const auto FirstGate=Hold(0);Until([&]{return FirstGate->Started.load();});
            HoldLast=false;Produce(); // final base runs on the second existing worker
            const auto SecondGate=Hold(1);Until([&]{return SecondGate->Started.load();});
            // Both gates now own workers. Collect the completed base and queue
            // its immutable publication behind them; repeated Steps cannot
            // replace/drop that sole permit or admit any draw prematurely.
            Until([&]{Pump();return Test.Residency->GetInfo().Visual.PublicationJobs==1;});
            const auto Pending=Test.Residency->GetInfo().Visual;const auto Before=Test.Runtime->CaptureRender();
            for(unsigned I=0;I<8;++I){Pump();const auto Current=Test.Residency->GetInfo().Visual;
                Require(Current.PublicationJobs==1&&Current.PublicationReservedBytes==Pending.PublicationReservedBytes&&
                    Current.Publications==Pending.Publications&&Current.Failures==Pending.Failures&&Test.Runtime->CaptureRender()==Before,
                    "repeated exterior Steps replaced pending publication or changed actual coverage");}
            for(const auto&G:Held.Gates)G->Released.store(true);
            Until([&]{Produce();return Complete();});
            const auto Initial=Test.Residency->GetInfo().Visual;const auto Draw=Test.Runtime->CaptureRender();
            Require(Draw&&Draw->VisualTiles.size()==Initial.ExteriorReady&&Initial.ExteriorFallbackDomains==0&&
                Initial.ExteriorFallbackDomainsReady==0&&!Initial.Failures&&Requests==Initial.ExteriorTargets,
                "height cover did not represent exact admitted partition");
            for(const auto&[K,V]:Draw->VisualTiles)Require(K.Kind==VisualTileKind::ExteriorHeight&&V.Resource.Mesh.IsValid(),"admitted height cover has absent/wrong-kind render resource");
            Require(Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0&&Source->GetRevision()==1,
                "height publication granted canonical or collision authority");
            // Within the same32m eye cell, the requested rectangle extends
            // beyond its former aligned root edge. Keep the actual old cohort
            // while fetching the additional desired XZ roots; do not report it
            // as complete for the new rectangle.
            Camera.Position.x=1;Camera.Position.z=1;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
            const auto Moving=Test.Residency->GetInfo().Visual;
            Require(!Moving.ExteriorAvailable&&Moving.ExteriorTargets>Initial.ExteriorTargets&&
                Test.Runtime->CaptureRender()->VisualTiles.size()==Draw->VisualTiles.size(),"in-cell motion reused incomplete height extent or discarded valid old cover");
            Until([&]{Produce();return Complete();});
            // Shrinking back to the cached root rectangle queues a real
            // replacement while valid old draws remain. Change projection
            // with that permit still blocked: invalid old proxies must leave
            // immediately, while canceled input pins remain until actual drain.
            const auto ThirdGate=Hold(0),FourthGate=Hold(1);
            Until([&]{return ThirdGate->Started.load()&&FourthGate->Started.load();});
            Camera.Position.x=0;Camera.Position.z=32;Pump();Test.Residency->Step(); // change eye cell; resulting2x3root rectangle is fully cached
            Require(Test.Residency->GetInfo().Visual.PublicationJobs==1,"cached extent replacement did not own a pending permit");
            const auto BeforeQuality=Test.Runtime->CaptureRender()->VisualTiles.size();
            Test.Residency->UpdateVisualDemand(Camera,32768,32768,&Policy,PolicyRevision);Test.Residency->Step();
            const auto Quality=Test.Residency->GetInfo().Visual;const auto QualityDraw=Test.Runtime->CaptureRender();
            Require(Quality.PublicationJobs==1&&!Quality.ExteriorAvailable&&(!QualityDraw||QualityDraw->VisualTiles.size()<BeforeQuality),
                "camera/error change retained an actual over-bound exterior proxy");
            ThirdGate->Released.store(true);FourthGate->Released.store(true);
            Until([&]{Test.Residency->Step();return Test.Residency->GetInfo().Visual.PublicationJobs==0;});
            Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
            Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"height publication retirement policy denied");Pump();
            const auto Retired=Test.Residency->GetInfo().Visual;const auto Remaining=Test.Runtime->CaptureRender();
            Require(!Retired.Exterior&&!Retired.ExteriorAvailable&&(!Remaining||std::ranges::none_of(Remaining->VisualTiles,[](const auto&V){return V.first.Kind==VisualTileKind::ExteriorHeight;})),
                "retired height cover escaped policy/renderer lifetime fence");
            std::cout<<"[Terrain:ExteriorHeightOwner] actual same-level exterior cohort/movement/retirement PASS; mixed volume cover remains gated\n";return;
        }
        const auto First=Test.Residency->TakeRequest(Issuer),Second=Test.Residency->TakeRequest(Issuer);
        Require(First&&Second&&First->Exterior&&Second->Exterior&&First->Token!=Second->Token,"height did not share the bounded source token domain");
        Require(First->Exterior->CanonicalBinding==Source->GetBinding()&&First->Exterior->VisualBinding==Source->GetExteriorHeightBinding()&&
            First->SamplesPerAxis==35&&First->Stride==(1u<<First->Level),"height transport lost native binding/layout");
        ExteriorHeightPayload P;P.MaximumError=.01;P.Cells.fill(1);for(auto&N:P.Nodes)N={16,1};
        const auto Bytes=Take(EncodeExteriorHeight(*First->Exterior,P));
        Require(Test.Residency->Complete(First->Token,{{13,1},4},Bytes)=="Stale","height issuer boundary bypassed");
        Require(Test.Residency->Complete(First->Token,Issuer,std::span(Bytes).first(8))=="Invalid","height framing accepted a volume/short buffer");
        Require(Test.Residency->Complete(First->Token,Issuer,Bytes).empty(),"height numerical payload not accepted by shared preparation slot");
        Require(!Test.Residency->GetInfo().Visual.Jobs&&Test.Residency->GetInfo().Visual.ExteriorPrepared==1,
            "idle supplied height did not synchronously prepare its complete native cache");
        Until([&]{Pump();return Test.Residency->GetInfo().Visual.ExteriorPrepared==1&&!Test.Residency->GetInfo().Visual.Jobs;});
        const auto Ready=Test.Residency->GetInfo().Visual;
        Require(!Ready.Exterior&&!Ready.ExteriorReady&&!Ready.CoveredRoots&&!Ready.Failures&&
            Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0&&Source->GetRevision()==1,
            "unconstrained height base granted cover, authority, physical pages or failure");
        Require(Test.Residency->Complete(First->Token,Issuer,Bytes)=="Stale","completed height token was reusable");
        P.Cells[0]=0;const auto Unsupported=Take(EncodeExteriorHeight(*Second->Exterior,P));
        Require(Test.Residency->Complete(Second->Token,Issuer,Unsupported).empty(),"unsupported height cell became a source failure instead of refinement");
        Until([&]{Pump();return Test.Residency->GetInfo().Visual.ExteriorTargets>Ready.ExteriorTargets;});
        Require(!Test.Residency->GetInfo().Visual.Failures&&!Test.Residency->GetInfo().Visual.Exterior,"unsupported coarse height was certified as empty or failed canonical source");
        const auto Closing=Test.Residency->TakeRequest(Issuer);Require(bool(Closing),"replacement height cohort absent");
        Policy.SurfaceView=TerrainSurfaceView::Volume;PolicyRevision=2;Require(Test.Runtime->ConfigureVisuals(&Policy,2),"height retirement policy denied");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,2);Pump();
        Require(Test.Residency->Complete(Closing->Token,Issuer,Unsupported)=="Stale","retired exterior token escaped epoch fence");
        std::cout<<"[Terrain:ExteriorHeightOwner] acquisition/preparation/refinement/retirement PASS; mixed cover still gated\n";
    }
    struct ExteriorAvailabilityObservation {
        unsigned Kind{};std::uint64_t Begin{},End{};SourceVisualInfo Info;
    };
    SourceVisualInfo ObserveExteriorAvailability(Fixture&Test,std::vector<ExteriorAvailabilityObservation>*Observed,unsigned Kind=0){
#if defined(GARGANTUAN_WORK_TRACE)
        const auto Begin=Observed?trace::Now():0;
#endif
        const auto Info=Test.Residency->GetInfo().Visual;
#if defined(GARGANTUAN_WORK_TRACE)
        const auto End=Observed?trace::Now():0;
        if(Observed){
            if(!Kind&&Info.ExteriorAvailable)Kind=1;
            const bool Capture=Kind==2||Kind==1||
                (Info.Exterior&&Info.ExteriorTargets&&Info.ExteriorReady<Info.ExteriorTargets);
            if(Capture&&std::ranges::none_of(*Observed,[&](const auto&O){return O.Kind==Kind;}))
                Observed->push_back({Kind,Begin,End,Info});
        }
#endif
        return Info;
    }
    void ExteriorHeightMixedPublication(bool Baked,bool ExitOnly=false,
        std::map<std::uint64_t,std::pair<double,ExteriorHeightKey>>*ObservedOrder=nullptr,bool HoldUnrelatedVolume=false,unsigned BatchControl=0,
        std::vector<ExteriorAvailabilityObservation>*ObservedAvailability=nullptr,bool HoldUnrelatedHeight=false,bool RequireHeightAddition=false,bool RequireRootClosure=false,bool CoherentReplacement=true,bool RequireMixedPartial=false,bool RequireCompositeCancellation=false,bool HeightReentryControl=false,bool BaseOverrideControl=false,bool PendingHoldControl=false,bool HighProfile=false,bool RegionalReadControl=false,unsigned DemandRetirementControl=0,bool BoundarySupportControl=false,bool BoundaryUnrelatedControl=false){
        BootstrapSourceTestSchema();AssetService Assets;constexpr AssetId MaterialAsset{91,4};
        const auto Artifact=Take(EncodeAssetArtifact(ImportedMaterial{},AssetKind::Material));
        const auto Digest=AssetContentId::Hash(*Artifact).ToString();AssetRuntimeSnapshot Snapshot;
        Snapshot.CatalogJson="{\"Format\":\"GargantuanRuntimeAssets\",\"Version\":1,\"Assets\":[{\"AssetId\":\""+MaterialAsset.ToString()+
            "\",\"Reference\":\""+AssetReference::FromAssetId(MaterialAsset).Value+"\",\"Kind\":\"Material\",\"Name\":\"Mixed test\",\"ContentId\":\""+Digest+
            "\",\"ContentRevision\":1,\"State\":\"Ready\",\"Dependencies\":[]}]}";
        Snapshot.Artifacts.push_back({"assets/artifacts/"+Digest+".gasset",Artifact});Assets.LoadRuntimeAssetSnapshot(Snapshot);
        const auto Palette=Take(TerrainMaterialPalette::Resolve(Assets,std::array{TerrainMaterialBinding{1,MaterialAsset},TerrainMaterialBinding{2,MaterialAsset}}));
        std::optional<gargantuan::terrain::tests::ExteriorMixedBakedFixture>Archive;
        std::shared_ptr<RegionSource>Source;ExteriorHeightDefinition Descriptor;
        if(Baked){Archive=gargantuan::terrain::tests::GetExteriorMixedBakedFixture(Palette->GetContract().ToString(),"actual-mixed-baked");
            Source=Archive->Source;Descriptor=Archive->Descriptor;}
        else{auto Def=Definition(RegionSourceKind::Procedural,"actual-mixed-procedural");Def.MaterialContract=Palette->GetContract().ToString();
            Source=Take(RegionSource::Create(Def));Descriptor={ExteriorHeightProvider::Procedural,"mixed-height-v2",-608,-608,608,608,0,48,.25,.125,0,1,{}};
            if(BoundarySupportControl)Descriptor.MinimumY=1;
            Take(Source->ConfigureExteriorHeight(Descriptor));}
        Fixture Test(Source,std::make_shared<AuditProvider>(),Palette);
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=Policy.MaterialBlending=true;Policy.SurfaceView=TerrainSurfaceView::HybridExterior;
        constexpr std::size_t MiB=1024u*1024u;Policy.ResidentGeometryBudget=192*MiB;Policy.TerrainResidentGeometryBudget=160*MiB;
        Policy.PreparedGeometryBudget=32*MiB;Policy.TerrainPreparedGeometryBudget=16*MiB;
        if(HighProfile){Policy.ResidentGeometryBudget=320*MiB;Policy.PreparedGeometryBudget=136*MiB;
            Policy.TerrainResidentGeometryBudget=256*MiB;Policy.TerrainPreparedGeometryBudget=128*MiB;
            Require(GetSourceExteriorCapacity(Policy.TerrainResidentGeometryBudget)==SourceVisualCapacity{2048,2304,2048},
                "high-profile owner fixture did not select the bounded combined-leaf tier");}
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"actual mixed policy unsupported");
        for(int X=-1;X<=1;++X)for(int Z=-1;Z<=1;++Z)Test.Areas.push_back(Area({X,0,Z}));
        auto Camera=VisualCamera();Camera.Position.y=PendingHoldControl?32:80;const SpatialResidencyAudience Issuer{{12,1},4};std::uint64_t PolicyRevision=1;
        // Keep the ORIGINAL actually rendered fallback at (4,-4). The height
        // plan uses ceil(Max/Span)-1: cameraX=-256 at distance256 makes the
        // new root extent end atX=0, so this128m island becomes off demand.
        // Native61's test-only X12 declaration was outside the initial roots
        // and never produced an old volume; its failure remains retained.
        constexpr int RetirementIslandX=4;
        std::size_t HeightRequests{},VolumeRequests{},CoarseBelow{},EmptyVolumeRequests{};bool Exited{};
        std::optional<SourceGenerationRequest>Held;std::vector<std::uint8_t>HeldData;
        std::size_t Quiet{};bool Released{},BatchHeld{},BatchRetired{},BatchArmed{},HeightAdded{},RetainedAdditionChecked{};
        std::map<VisualTileKey,RenderMeshIdentity>AddedDraws;
        std::map<ExteriorHeightKey,std::pair<std::uint64_t,double>>Certificates;
        std::map<ExteriorHeightKey,std::pair<std::string,std::uint64_t>>OriginalHeightClaims;bool ReentryPhase{};
        const auto VolumeData=[BoundarySupportControl](const SourceGenerationRequest&R){
            const auto Side=R.SamplesPerAxis;std::vector<std::uint8_t>Data(Side*Side*Side*6);
            for(std::size_t Z=0;Z<Side;++Z)for(std::size_t Y=0;Y<Side;++Y)for(std::size_t X=0;X<Side;++X){
                const SamplePoint P{R.Bounds.Min.X+std::int64_t(X)*R.Stride,R.Bounds.Min.Y+std::int64_t(Y)*R.Stride,R.Bounds.Min.Z+std::int64_t(Z)*R.Stride};
                auto S=gargantuan::terrain::tests::GetExteriorMixedBakedSample(P);
                if(S.Density!=AirSample.Density){auto D=std::max(double(P.Y)-16,-16.25-double(P.Y));
                    // A genuinely closed cave crosses the canonical Y0 cut
                    // at the existing far island's west face. The top stays16.
                    if(BoundarySupportControl)D=std::max(D,8-std::hypot(double(P.X)-128,double(P.Y),double(P.Z)+112));
                    S.Density=std::int16_t(std::clamp(std::floor(D*256/R.Stride),-1024.,1024.));S.Material=S.Density<0?1:0;}
                const auto At=((Z*Side+Y)*Side+X)*6;const auto Bits=std::bit_cast<std::uint16_t>(S.Density);Data[At]=Bits&255;Data[At+1]=Bits>>8;
                for(unsigned B=0;B<4;++B)Data[At+2+B]=std::uint8_t(S.Material>>(8*B));}
            return Data;
        };
        bool BoundaryUnrelatedInserted{};
        const auto Pump=[&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);bool Requested{};
            if(BoundaryUnrelatedControl&&!BoundaryUnrelatedInserted){
                const auto Before=Test.Residency->GetInfo().Visual;
                if(Before.ExteriorContinuationTargets&&!Before.ExteriorPlanBuildJobs){
                    // Both X and Z are outside the complete finite source and
                    // every desired root/halo, not merely a different Y in a
                    // relevant all-Y column. This changes real override membership.
                    Field Remote;auto Edit=Change(Remote,{4096,0,4096},{-1024,1});
                    Require(Source->GetRevision()==1&&Source->Install(Take(Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),
                        "unrelated continuation override insertion rejected");
                    BoundaryUnrelatedInserted=true;
                    trace::Event("TestBoundaryUnrelatedInserted",Source->GetRevision(),Before.ExteriorContinuationTargets,128,0,128);
                    Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                    Require(Test.Residency->GetInfo().Visual.ExteriorContinuationTargets,
                        "unrelated override erased outstanding continuation service intent");
                }
            }
            if(const auto R=Test.TakeRequest(Issuer)){
                Requested=true;
                Require(!Baked,"baked source escaped native archive path into procedural callback");std::vector<std::uint8_t>Data;
                if(R->Exterior){++HeightRequests;ExteriorHeightPayload P;
                    if(HeightReentryControl){const auto Key=R->Exterior->Key;
                        if(!ReentryPhase)OriginalHeightClaims.insert_or_assign(Key,std::pair{R->Token,R->Exterior->Generation});
                        else if(const auto Old=OriginalHeightClaims.find(Key);Old!=OriginalHeightClaims.end()&&Old->second.second!=R->Exterior->Generation){
                            Require(Test.Residency->Complete(Old->second.first,Issuer,{})=="Stale"&&!Test.Residency->FailRequest(Old->second.first,Issuer),
                                "retired height reentry revived an old source claim");
                            trace::Event("TestHeightReentryClaim",R->Exterior->Generation,Old->second.second,Key.X,0,Key.Z,Key.Level);
                        }}
                    P.MaximumError=ObservedOrder?GetExteriorHeightError(Descriptor,Source->GetDefinition().Grid,R->Exterior->Key.Level):.01;
                    // The ordering fixture's actual surface is the same exact
                    // flat16 plane. Vary valid conservative bounds by key so
                    // the canonical Level0 class itself exercises error-first.
                    if(ObservedOrder&&((R->Exterior->Key.X+R->Exterior->Key.Z)%2))P.MaximumError*=.5;
                    if(ObservedOrder)Certificates.insert_or_assign(R->Exterior->Key,std::pair{R->Exterior->Generation,P.MaximumError});
                    P.Cells.fill(1);for(auto&N:P.Nodes)N={16,1};
                    // Match the baked fixture's independent far fallback:
                    // outside physical top/bottom collars, inside demand.
                    if(R->Exterior->Key.Contains({0,0,0})||R->Exterior->Key.Contains({RetirementIslandX,-4,0}))P.Cells[0]=0;Data=Take(EncodeExteriorHeight(*R->Exterior,P));}
                else{++VolumeRequests;CoarseBelow+=R->Visual&&R->Level>0&&R->Bounds.Min.Y+33*std::int64_t(R->Stride)<=0;
                    EmptyVolumeRequests+=R->Visual&&R->Bounds.Min.Y>16;
                    Data=VolumeData(*R);}
                // Hold the first canonical +X collar input, before height
                // payloads finish. Far negative-X targets are disjoint. The
                // old far-island coarse request arrived after72 ready Plans.
                if(HoldUnrelatedVolume&&!Held&&!Released&&R->Visual&&!R->Exterior&&!R->Level&&
                    R->Stride==1&&R->SamplesPerAxis==35&&R->Bounds.Min==SamplePoint{63,-1,-1}){
                    Held=*R;HeldData=std::move(Data);trace::Event("TestExteriorUnrelatedHeld",R->Level);return;}
                if(HoldUnrelatedHeight&&!Held&&!Released&&R->Exterior&&
                    (RegionalReadControl?R->Exterior->Key==ExteriorHeightKey{-3,0,0}:(BatchControl==6|| (RequireRootClosure?R->Exterior->Key==ExteriorHeightKey{-2,2,2}:
                        (R->Exterior->Key.X+1)*R->Exterior->Key.Span()<=-96&&
                        ((!RequireHeightAddition&&BatchControl!=6)||CoherentReplacement||R->Exterior->Key.Z<0)&&
                        !R->Exterior->Key.Contains({0,0,0})&&!R->Exterior->Key.Contains({4,-4,0}))))){
                    Held=*R;HeldData=std::move(Data);const auto K=R->Exterior->Key;
                    trace::Event("TestExteriorHeightHeld",R->Exterior->Generation,K.Level,K.X,0,K.Z);return;}
                if(ExitOnly&&R->Visual&&!R->Exterior&&!R->Level){
                    const auto Fine=Test.Runtime->CapturePhysicalRender();const auto Collar=Fine?CaptureVisualPhysicalCollar(*Fine,{}):std::nullopt;
                    const VisualTileKey Key{(R->Bounds.Min.X+1)/32,(R->Bounds.Min.Y+1)/32,(R->Bounds.Min.Z+1)/32,0};
                    if(Collar&&std::ranges::find(*Collar,Key)!=Collar->end()){
                        // Hold a REQUIRED canonical record, rather than an
                        // arbitrary coarse domain key which legacy may erase.
                        // Both workers are idle before this synchronous claim.
                        struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
                        struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
                        for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
                        Until([&]{return G->Started.load()==2;});
                        Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"required canonical domain job did not queue behind held workers");
                        Camera.Position.y=16;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                        const auto Draining=Test.Residency->GetInfo().Visual;
                        Require(Draining.Jobs==1&&!Draining.ExteriorTargets&&Draining.Bytes>=8*MiB&&
                            Test.Residency->Complete(R->Token,Issuer,Data)=="Stale","same-record observer exit dropped ownership or left the domain token live");
                        const auto StillFine=Test.Runtime->CapturePhysicalRender();const auto StillCollar=StillFine?CaptureVisualPhysicalCollar(*StillFine,{}):std::nullopt;
                        Require(StillCollar&&std::ranges::find(*StillCollar,Key)!=StillCollar->end()&&!Draining.CollarUnavailable,
                            "held exit stimulus did not retain the exact canonical key in the complete legacy required plan");
                        G->Release.store(true);
                        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);return !Test.Residency->GetInfo().Visual.Jobs;});
                        std::size_t Attempts{};
                        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                            if(const auto Next=Test.TakeRequest(Issuer)){
                                Require(++Attempts<=64&&Next->Visual&&!Next->Exterior,"required legacy recovery escaped bounded canonical source scheduling");
                                const auto Valid=VolumeData(*Next);
                                if(Next->Stride==R->Stride&&Next->Bounds.Min==R->Bounds.Min){
                                    Require(Next->Token!=R->Token&&Test.Residency->Complete(Next->Token,Issuer,Valid).empty(),"retained required record failed fresh-generation recovery");
                                    Exited=true;return true;}
                                Require(Test.Residency->Complete(Next->Token,Issuer,Valid).empty(),"valid required legacy predecessor denied");}
                            return false;});
                        Require(!Test.Residency->GetInfo().Visual.Failures&&Source->GetRevision()==1&&Test.Storage.GetStats().MaterializedPages>0,
                            "required-record cancellation changed canonical authority or source failure state");
                        return;
                    }
                }
                Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"actual mixed source callback denied");
            }
            if(Held){const auto I=Test.Residency->GetInfo().Visual;
                if(RequireRootClosure){
                    const auto Drawn=Test.Runtime->CaptureRender();std::vector<ExteriorHeightLeaf>Actual;
                    const ExteriorHeightKey Root{0,1,3};
                    if(Drawn)for(const auto&[K,C]:Drawn->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight&&Root.Contains({K.X,K.Z,K.Level})){
                        Require(C.Resource.Mesh.IsValid(),"prospective root omitted actual immutable geometry");Actual.push_back({{K.X,K.Z,K.Level},false});}
                    if(HasExteriorHeightRootCover(Root,Actual)){
                        Require(I.Exterior&&!I.ExteriorAvailable&&I.CoveredRoots<I.CoverageRoots&&!I.Failures&&!I.CapacityLimited&&Source->GetRevision()==1,
                            "prospective root granted full coverage, faulted or changed canonical authority");
                        const auto Result=Test.Residency->Complete(Held->Token,Issuer,HeldData);
                        Require(Result.empty()||Result=="Busy","prospective root lost its current second-ring source hold");
                        if(Result.empty()){
                            const auto K=Held->Exterior->Key;
                            trace::Event("TestExteriorRootAdmitted",0,Root.Level,Root.X,0,Root.Z,Actual.size());
                            trace::Event("TestExteriorHeightRelease",Held->Exterior->Generation,K.Level,K.X,0,K.Z);
                            Held.reset();HeldData.clear();Released=true;
                        }
                        return;
                    }
                }
                const auto Drawn=(I.ExteriorReady||RequireHeightAddition)?Test.Runtime->CaptureRender():nullptr;
                if(I.ExteriorReady||(RequireHeightAddition&&Drawn&&std::ranges::any_of(Drawn->VisualTiles,[](const auto&V){
                    return V.first.Kind==VisualTileKind::ExteriorHeight&&V.second.Resource.Mesh.IsValid();}))){
                    Require(I.Exterior&&!I.ExteriorAvailable&&I.CoveredRoots<I.CoverageRoots&&Drawn&&
                        std::ranges::any_of(Drawn->VisualTiles,[](const auto&V){return V.first.Kind==VisualTileKind::ExteriorHeight&&V.second.Resource.Mesh.IsValid();})&&Source->GetRevision()==1,
                        "partial height addition granted complete coverage or omitted actual immutable draws");HeightAdded=true;
                    const auto Before=AddedDraws.size();
                    std::size_t Stable{};
                    for(const auto&[K,Identity]:AddedDraws){const auto At=Drawn->VisualTiles.find(K);
                        if(At!=Drawn->VisualTiles.end()&&At->second.Resource.Mesh==Identity){++Stable;continue;}
                        Require(CoherentReplacement,"additive publication replaced an already retained draw");
                        const ExteriorHeightKey Old{K.X,K.Z,K.Level};std::vector<ExteriorHeightLeaf>Replacement;
                        for(const auto&[N,C]:Drawn->VisualTiles)if(N.Kind==VisualTileKind::ExteriorHeight){const ExteriorHeightKey New{N.X,N.Z,N.Level};
                            Require(C.Resource.Mesh.IsValid(),"coherent replacement omitted actual immutable geometry");
                            if(Old.Contains(New))Replacement.push_back({New,false});
                            else if(New.Contains(Old))Replacement.push_back({Old,false});}
                        Require(HasExteriorHeightRootCover(Old,Replacement),"coherent partial replacement left a hole or overlap in old actual support");
                        trace::Event("TestExteriorCoherentReplacement",K.Level,Replacement.size(),K.X,K.Y,K.Z);
                    }
                    if(CoherentReplacement)AddedDraws.clear();
                    for(const auto&[K,C]:Drawn->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight)AddedDraws.try_emplace(K,C.Resource.Mesh);
                    RetainedAdditionChecked|=Before&&AddedDraws.size()>Before&&Stable;}
                const bool MixedVisible=Drawn&&std::ranges::any_of(Drawn->VisualTiles,[](const auto&V){return V.first.Kind==VisualTileKind::Volume&&V.second.Resource.Mesh.IsValid();});
                if(RequireHeightAddition&&RetainedAdditionChecked&&(!RequireMixedPartial||MixedVisible)){
                    // The actual second addition and unchanged first draw are
                    // the hold's acceptance fact. Waiting for unrelated whole-
                    // world quiet adds no proof and can exceed the product's
                    // unchanged source-token lifetime under instrumentation.
                    Require(I.ExteriorTargets&&!I.ExteriorAvailable&&I.ExteriorReady<I.ExteriorTargets&&!I.Failures&&!I.CapacityLimited,
                        "proved partial additions granted full coverage or faulted while source input was held");
                    const auto Result=Test.Residency->Complete(Held->Token,Issuer,HeldData);
                    Require(Result.empty()||Result=="Busy","proved additive hold expired or lost its current source token");
                    if(Result.empty()){
                        if(HoldUnrelatedHeight){const auto K=Held->Exterior->Key;trace::Event("TestExteriorHeightRelease",Held->Exterior->Generation,K.Level,K.X,0,K.Z);}
                        else trace::Event("TestExteriorUnrelatedRelease",0);
                        Held.reset();HeldData.clear();Released=true;
                    }
                    return; // Busy uses the existing bounded completion handoff; never renew the token
                }
                // More than two complete cursor revolutions with no other
                // request or active job. No live trace entries are inspected.
                Quiet=Requested||I.Jobs?0:Quiet+1;
                if(!RequireRootClosure&&Quiet>=2*I.ExteriorTargets+16){
                    if(RegionalReadControl)trace::Event("TestExteriorRegionalQuiet",Quiet,I.ExteriorTargets);
                    Require(I.ExteriorTargets&&!I.ExteriorAvailable&&I.ExteriorReady<I.ExteriorTargets&&!I.Failures&&!I.CapacityLimited,
                        "unknown far volume granted readiness or faulted instead of waiting");
                    if(HoldUnrelatedHeight){const auto K=Held->Exterior->Key;
                        trace::Event("TestExteriorHeightRelease",Held->Exterior->Generation,K.Level,K.X,0,K.Z);}
                    else trace::Event("TestExteriorUnrelatedRelease",0);
                    Require(Test.Residency->Complete(Held->Token,Issuer,HeldData).empty(),"held unrelated volume lost its current token");
                    Held.reset();HeldData.clear();Released=true;
                }
            }};
        const auto Complete=[&]{const auto I=ObserveExteriorAvailability(Test,ObservedAvailability);
            return I.Exterior&&I.ExteriorAvailable&&I.Available&&I.CoverageRoots&&I.CoverageRoots==I.CoveredRoots&&
                I.ExteriorTargets&&I.ExteriorTargets==I.ExteriorReady&&I.ExteriorInterfaces&&I.ExteriorInterfaces==I.ExteriorInterfacesReady&&
                I.ExteriorFallbackDomains&&I.ExteriorFallbackDomains==I.ExteriorFallbackDomainsReady&&I.CollarTargets&&I.CollarTargets==I.CollarReady;};
        try{Until([&]{if(BatchControl!=6||BatchHeld||!Held)Pump();
            const auto ActiveInfo=Test.Residency->GetInfo().Visual;
            const auto BuildCount=ActiveInfo.ExteriorBuildBatchCount;
            if(BatchControl&&(BatchControl==6?bool(Held&&Held->Exterior):BatchControl>=3?
                bool(ActiveInfo.ExteriorPlanBuildJobs)||(!RequireCompositeCancellation&&BuildCount==1):BuildCount>=2))BatchArmed=true;
            if(BatchControl&&!BatchHeld&&BatchArmed&&(ActiveInfo.Jobs||BatchControl==6)){
                // Drain the current job behind TWO ordinary worker gates,
                // without collecting it. Collection may queue either a Plan
                // or a Build. After observing a real Build, keep trying within
                // the original deadline until a real subsequent Build is held;
                // Plan/Build alternation must not determine this fixture's result.
                struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
                struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
                for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
                Until([&]{return G->Started.load()==2;});
                // Additive publication must be dispatched AFTER both gates
                // start; an ungated Pump could queue the very Pending which
                // waiting for these gates would otherwise drain and miss.
                trace::Event("TestExteriorPlannedGateStarted",BatchControl);
                if(BatchControl==6)Pump();else Test.Step();
                const auto HeldBatch=Test.Residency->GetInfo().Visual;
                const bool Composite=BatchControl>=3&&BatchControl<=5&&HeldBatch.ExteriorPlanBuildJobs==1;
                if(BatchControl==6){
                    if(!HeldBatch.PublicationJobs)return false;
                    const auto BeforeAddition=Test.Runtime->CaptureRender();
                    Require(HeldBatch.Jobs==1&&HeldBatch.PublicationJobs==1&&HeldBatch.PublicationReservedBytes&&!HeldBatch.Exterior&&
                        !HeldBatch.ExteriorAvailable&&Held&&Held->Exterior&&BeforeAddition&&BeforeAddition->VisualTiles.empty(),
                        "actual additive Pending was not queued behind both native gates");
                    BatchHeld=true;trace::Event("TestExteriorAdditionHeld",HeldBatch.PublicationReservedBytes);
                    Camera.Position.y=16;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                    const auto Canceled=Test.Residency->GetInfo().Visual;
                    Require(Canceled.Jobs==1&&Canceled.PublicationJobs==1&&Canceled.PublicationReservedBytes==HeldBatch.PublicationReservedBytes&&
                        !Canceled.ExteriorTargets&&!Canceled.ExteriorAvailable,"canceled additive Pending lost its live reservation or kept coverage");
                    Require(Test.Residency->Complete(Held->Token,Issuer,HeldData)=="Stale","observer exit left held source token current");
                    Held.reset();HeldData.clear();Released=true;G->Release.store(true);
                    Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);return !Test.Residency->GetInfo().Visual.Jobs;});
                    const auto Drained=Test.Residency->GetInfo().Visual;const auto Visible=Test.Runtime->CaptureRender();
                    Require(!Drained.PublicationJobs&&!Drained.PublicationReservedBytes&&!Drained.Failures&&Drained.Stale>HeldBatch.Stale&&
                        Visible&&Visible->VisualTiles.empty()&&Source->GetRevision()==1,"canceled additive result installed, leaked or changed source authority");
                    Camera.Position.y=80;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                    trace::Event("TestExteriorAdditionDrained",Drained.Stale);return false;
                }
                if(RequireCompositeCancellation&&!Composite)return false;
                if(!Composite&&!(BatchControl>=3?HeldBatch.ExteriorBuildBatchCount==1:HeldBatch.ExteriorBuildBatchCount>=2))return false;
                Require(HeldBatch.Jobs==1&&(Composite?HeldBatch.ExteriorBuildBatchCount==0:
                    BatchControl>=3?HeldBatch.ExteriorBuildBatchCount==1:HeldBatch.ExteriorBuildBatchCount>=2)&&HeldBatch.ExteriorBuildBatchCount<=4&&
                    HeldBatch.Bytes>=8*MiB&&!HeldBatch.ExteriorAvailable,"actual bounded Build batch did not queue behind held native workers");
                BatchHeld=true;trace::Event("TestExteriorBatchHeld",HeldBatch.ExteriorBuildBatchCount);
                if(Composite)trace::Event("TestExteriorPlannedHeld",0,0,0,0,0,BatchControl);
                if(BatchControl==5){
                    // Fail a real owner demand validation while immutable CPU
                    // work is queued. Unknown must revoke the no-contact proof;
                    // it cannot install that result or fabricate an empty input.
                    auto Bad=Test.Areas;Bad.front().Minimum.x=std::numeric_limits<float>::quiet_NaN();
                    Require(!Test.Residency->SetDemand(Bad)&&Test.Residency->HasPhysicalHeightContact({20,20,0})&&
                        Test.Residency->GetInfo().Visual.Jobs==1&&Test.Residency->GetInfo().Visual.ExteriorPlanBuildJobs==unsigned(Composite)&&Test.Residency->GetInfo().Visual.Bytes>=8*MiB,
                        "unknown physical metadata released local worker pins or kept absence proof");
                    if(Composite)trace::Event("TestExteriorPlannedRevoked",0);
                    G->Release.store(true);
                    Until([&]{Test.Persistence->Pump();Test.Residency->Step();
                        for(const auto&R:Test.Runtime->Poll())if(!Test.Residency->Consume(R))Test.Receipts[R.Ticket]=R;
                        return !Test.Residency->GetInfo().Visual.Jobs;});
                    const auto Rejected=Test.Residency->GetInfo().Visual;
                    Require(Rejected.Stale>HeldBatch.Stale&&!Rejected.Failures&&!Rejected.ExteriorReady&&!Rejected.ExteriorAvailable&&Held,
                        "unknown physical demand accepted local Build or changed authority/failure state");
                    Require(Test.Residency->SetDemand(Test.Areas),"valid physical demand recovery denied");
                }else{
                if(BatchControl==1||BatchControl==3)Camera.Position.y=16;
                else{Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
                    Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"held Build batch mode retirement denied");}
                Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                const auto Canceled=Test.Residency->GetInfo().Visual;
                Require(Canceled.Jobs==1&&Canceled.ExteriorBuildBatchCount==HeldBatch.ExteriorBuildBatchCount&&
                    Canceled.ExteriorPlanBuildJobs==HeldBatch.ExteriorPlanBuildJobs&&
                    Canceled.Bytes>=8*MiB&&!Canceled.ExteriorTargets&&!Canceled.ExteriorAvailable,
                    "observer/mode cancellation released queued batch pins/work or retained exterior readiness");
                if(BatchControl>=3){Require(Held&&Held->Exterior&&
                    Test.Residency->Complete(Held->Token,Issuer,HeldData)=="Stale","canceled local Build retained unrelated generation token");
                    Held.reset();HeldData.clear();Released=true;}
                if(Composite)trace::Event("TestExteriorPlannedRevoked",0);
                G->Release.store(true);trace::Event("TestExteriorBatchRelease",BatchControl);
                Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                    return !Test.Residency->GetInfo().Visual.Jobs;});
                Require(!Test.Residency->GetInfo().Visual.ExteriorBuildBatchCount&&!Test.Residency->GetInfo().Visual.Failures&&
                    Source->GetRevision()==1,"canceled Build batch leaked ownership or changed source authority");
                if(BatchControl==1||BatchControl==3){Camera.Position.y=80;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);}
                else BatchRetired=true;
                }
                if(Composite){
                    Require(!Test.Residency->GetInfo().Visual.Jobs&&!Test.Residency->GetInfo().Visual.ExteriorPlanBuildJobs,"combined work pins survived actual native drain");
                    trace::Event("TestExteriorPlannedDrained",0);
                }
            }
            return BatchRetired||(ExitOnly?Exited:Complete());});}catch(...){const auto I=Test.Residency->GetInfo().Visual;
            std::cerr<<"[Terrain:ExteriorMixed] Baked="<<Baked<<" Height="<<I.ExteriorReady<<'/'<<I.ExteriorTargets<<" Domains="<<I.ExteriorFallbackDomainsReady<<'/'<<I.ExteriorFallbackDomains
                <<" Interfaces="<<I.ExteriorInterfacesReady<<'/'<<I.ExteriorInterfaces<<" Roots="<<I.CoveredRoots<<'/'<<I.CoverageRoots<<" Collar="<<I.CollarReady<<'/'<<I.CollarTargets
                <<" Jobs="<<I.Jobs<<" Failures="<<I.Failures<<" Capacity="<<I.CapacityLimited<<" Requests="<<HeightRequests<<','<<VolumeRequests<<'\n';throw;}
        if(ExitOnly){std::cout<<"[Terrain:ExteriorMixed] held required canonical record observer-exit/drain/legacy recovery PASS\n";return;}
        if(BatchControl)Require(BatchHeld,"Build batch lifecycle control never held a real multi-target job");
        if(BatchRetired){std::cout<<"[Terrain:ExteriorBatch] actual held multi-target mode-retirement/drain PASS\n";return;}
        if(HoldUnrelatedVolume)Require(Released&&!Held&&EmptyVolumeRequests,"early-plan fixture lacks its delayed volume or complete empty source inputs");
        if(HoldUnrelatedHeight)Require(Released&&!Held,"height read-envelope fixture never held/released an actual height result");
        if(RequireHeightAddition)Require(HeightAdded&&RetainedAdditionChecked,"independent additions did not publish and preserve actual retained draws while source result remained held");
        if(PendingHoldControl){
            Require(!Baked&&Complete(),"pending hold lacks complete actual mixed presentation");
            Until([&]{Pump();return Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
            for(unsigned Phase=0;Phase<3;++Phase){
                std::optional<SourceGenerationRequest>Claim;std::vector<std::uint8_t>Malformed;
                if(Phase==1){
                    for(const auto X:{32.f,64.f}){Camera.Position.x=X;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                        Claim=Test.TakeRequest(Issuer);if(Claim)break;}
                    Require(Claim&&Claim->Visual,"pending token control failed to obtain an actual fresh visual claim");
                    if(Claim->Exterior){ExteriorHeightPayload P;P.MaximumError=.01;P.Cells.fill(1);for(auto&N:P.Nodes)N={16,1};
                        if(Claim->Exterior->Key.Contains({0,0,0})||Claim->Exterior->Key.Contains({4,-4,0}))P.Cells[0]=0;
                        Malformed=Take(EncodeExteriorHeight(*Claim->Exterior,P));Malformed[0]^=1;
                    }else{Malformed=VolumeData(*Claim);Malformed[0]=1;Malformed[1]=0;Malformed[2]=1;Malformed[3]=Malformed[4]=Malformed[5]=0;}
                }
                const auto Before=Test.Runtime->CaptureRender();const auto Initial=Test.Residency->GetInfo().Visual;
                Require(Before&&!Before->VisualTiles.empty(),"pending hold lacks retained actual draw identities");
                const auto FieldBefore=Test.Storage.GetRevision(),SourceBefore=Source->GetRevision();
                struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
                struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
                for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
                Until([&]{return G->Started.load()==2;});
                const SamplePoint Point{std::int64_t(Camera.Position.x)+2,34,18};
                Require(Test.Residency->TrackEdit({Point,{Point.X+1,Point.Y+1,Point.Z+1}}),"held semantic column tracking denied");
                const auto Ticket=Take(Test.Runtime->Submit(std::vector{SampleWrite{Point,{-1024,1}}},Source->GetRevision()));
                trace::Event("TestExteriorPendingBegin",Phase,Ticket);
                for(unsigned N=0;N<4;++N){
                    Test.Residency->Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
                    const auto Info=Test.Residency->GetInfo().Visual;
                    Require(!Info.Available&&!Info.ExteriorAvailable&&!Info.CoveredRoots&&!Info.CoveredTiles&&!Info.ExteriorReady&&!Info.Jobs&&
                        Info.ExteriorTargets==Initial.ExteriorTargets&&Info.Targets==Initial.Targets&&Info.Failures==Initial.Failures,
                        "held verified Unknown gained currentness, expanded family or failed source work");
                    Require(ProveSourceExteriorObserver(*Source,{Camera.Position.x,Camera.Position.y,Camera.Position.z},
                        [&](auto P){return Test.Residency->ReadVerifiedSample(P);}).Status==ExteriorObserverStatus::Unknown,
                        "real pending control did not exercise a verified observer refusal");
                    Require(!Test.TakeRequest(Issuer),"pending presentation hold issued a new claim");
                    if(Phase==0){const auto Held=Test.Runtime->CaptureRender();Require(Held&&Held->VisualTiles.size()==Before->VisualTiles.size(),"proved held cohort lost draws");
                        for(const auto&[K,V]:Before->VisualTiles){const auto At=Held->VisualTiles.find(K);Require(At!=Held->VisualTiles.end()&&
                            At->second.Resource.Mesh==V.Resource.Mesh&&At->second.Resource.TopologyRevision==V.Resource.TopologyRevision&&
                            At->second.Resource.VertexRevision==V.Resource.VertexRevision,"hold replaced an actual retained draw identity");}}
                    if(Claim){Require(Test.Residency->Complete(Claim->Token,{{13,1},4},Malformed)=="Stale"&&
                        Test.Residency->Complete(Claim->Token,Issuer,{})=="Invalid"&&Test.Residency->Complete(Claim->Token,Issuer,Malformed)=="Busy",
                        "hold consumed a valid token or changed original issuer/length validation");}
                    Require(Test.Runtime->Poll().empty()&&Test.Storage.GetRevision()==FieldBefore&&Source->GetRevision()==SourceBefore,
                        "held semantic job committed before real drain");
                }
                if(Phase<2)Require(Test.Runtime->Cancel(Ticket),"pending hold cancellation denied");
                G->Release.store(true);std::optional<EditReceipt>Receipt;
                Until([&]{for(const auto&R:Test.Runtime->Poll())if(R.Ticket==Ticket)Receipt=R;return bool(Receipt);});
                if(Phase<2){
                    Require(Receipt->Status==EditStatus::Canceled,"canceled hold edit committed");
                    Test.Residency->Step(); // real drain resumes on the SAME camera without Update
                    if(Phase==0)Require(Complete(),"headless cancel/drain did not restore verified currentness");
                    if(Claim){Until([&]{const auto Status=Test.Residency->Complete(Claim->Token,Issuer,Malformed);
                            Require(Status.empty()||Status=="Busy","held token was lost before normal malformed processing");
                            if(Status=="Busy"){Test.Residency->Step();for(const auto&R:Test.Runtime->Poll())static_cast<void>(Test.Residency->Consume(R));}return Status.empty();});
                        Until([&]{Test.Residency->Step();return Test.Residency->GetInfo().Visual.Failures>Initial.Failures;});
                        Require(Test.Residency->GetInfo().Visual.Failures==Initial.Failures+1,"malformed control hid an additional unrelated failure");
                        Require(Test.Residency->RetryFailures()>0,"original malformed failure did not permit explicit fresh retry");}
                    Until([&]{Pump();return Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
                }else{
                    Require(Receipt->Status==EditStatus::Committed&&Source->GetRevision()>SourceBefore&&Test.Storage.GetRevision()>FieldBefore,
                        "real edited-column semantic commit did not install");
                    Require(!Test.TakeRequest(Issuer),"headless genuine observer exit issued a claim"); // observe transition BEFORE Step
                    Test.Residency->Step();const auto Info=Test.Residency->GetInfo().Visual;
                    Require(!Info.ExteriorAvailable&&!Info.ExteriorTargets,"claim refresh consumed genuine committed-column exit");
                    const auto Draw=Test.Runtime->CaptureRender();Require(!Draw||std::ranges::none_of(Draw->VisualTiles,[](const auto&V){return V.first.Kind==VisualTileKind::ExteriorHeight;}),
                        "real committed column edit retained invalid exterior height drawing");
                    Camera.Position.x=0;Camera.Position.y=80;Until([&]{Pump();return Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
                }
                trace::Event("TestExteriorPendingEnd",Phase,Ticket);
            }
            std::cout<<"[Terrain:ExteriorPendingHold] real pending/old draw identity/no currentness/cancel+headless drain/Busy token/malformed retry/committed column exit/full recovery PASS\n";return;
        }
        if(BaseOverrideControl){
            Require(!Baked&&Complete()&&Source->GetRevision()==1,"Base override control lacks complete unmodified scene");
            const auto Before=Test.Runtime->CaptureRender();Require(Before&&!Before->VisualTiles.empty(),"Base override control lacks actual draws");
            struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
            struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
            for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
            Until([&]{return G->Started.load()==2;});
            trace::Event("TestCanonicalBaseOverrideBegin",Source->GetRevision());
            // Outside the observer and resident 3D tile, but inside the -X
            // canonical source halo COLUMN. No desired refresh occurs before
            // the current prepared-input proof is observed.
            Field Remote;auto Edit=Change(Remote,{-33,3200,16},{-1024,1});
            Require(Source->Install(Take(Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),"far-Y source override rejected");
            const auto Info=Test.Residency->GetInfo().Visual;
            Require(Source->GetRevision()==2&&!Info.ExteriorAvailable,"far-Y edit retained prepared Base eligibility");
            const auto Held=Test.Runtime->CaptureRender();Require(bool(Held),"far-Y edit lost render snapshot");
            for(const auto&[K,V]:Before->VisualTiles){const auto At=Held->VisualTiles.find(K);
                Require(At!=Held->VisualTiles.end()&&At->second.Resource.Mesh==V.Resource.Mesh,"gated proof read changed actual renderer identity");}
            trace::Event("TestCanonicalBaseOverrideEnd",Source->GetRevision());
            // Separately observe any actual published-input validation reached
            // by normal updates. Its absence is NOT a published-fence pass.
            for(unsigned N=0;N<4;++N){Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);}
            return;
        }
        if(HeightReentryControl){
            const auto Before=Test.Runtime->CaptureRender();Require(Before&&Complete(),"reentry fixture lacks its complete actual mixed initial scene");
            trace::Event("TestHeightReentryStart",0);ReentryPhase=true;
            struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
            struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
            for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
            Until([&]{return G->Started.load()==2;});
            // Change camera demand, not source, policy, physical authority or
            // world quality. Actual replacement cannot commit behind gates.
            Camera.FarPlane=64;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);Test.Step();
            const auto Held=Test.Runtime->CaptureRender();std::size_t Retained{};
            if(Held)for(const auto&[K,C]:Before->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight){const auto At=Held->VisualTiles.find(K);
                if(At==Held->VisualTiles.end()||At->second.Resource.Mesh!=C.Resource.Mesh)continue;
                const auto Old=OriginalHeightClaims.find({K.X,K.Z,K.Level});Require(Old!=OriginalHeightClaims.end(),"actual old height lacks its original source claim");
                trace::Event("TestHeightReentryRetained",Old->second.second,K.Level,K.X,K.Y,K.Z);++Retained;
            }
            Require(Retained&&Source->GetRevision()==1,"demand shrink lost all actual old height identities or changed source authority");
            Camera.FarPlane=256;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
            G->Release.store(true);Until([&]{Pump();return Complete()&&!Test.Residency->GetInfo().Visual.Jobs;});
            Require(!Test.Residency->GetInfo().Visual.Failures&&Source->GetRevision()==1,"height reentry faulted or changed authoritative source");
            trace::Event("TestHeightReentryEnd",Retained);
        }
        const auto I=Test.Residency->GetInfo();const auto Render=Test.Runtime->CaptureRender();std::size_t HeightDraws{},VolumeDraws{},Transitions{};
        Require(Render&&!Render->Chunks.empty(),"actual mixed cohort omitted physical fine presentation");
        for(const auto&[K,C]:Render->VisualTiles){Require(C.Resource.Mesh.IsValid(),"mixed actual resource absent");
            if(K.Kind==VisualTileKind::ExteriorHeight){++HeightDraws;Require(C.Resource.TerrainBlend&&
                (C.Resource.TerrainBlend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersV1||C.Resource.TerrainBlend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1),
                "actual mixed height resource lost typed material mode");Transitions+=C.Resource.TerrainBlend->MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1;}
            else ++VolumeDraws;}
        Require(HeightDraws&&VolumeDraws&&Transitions&&!I.Visual.Failures&&Test.Storage.GetStats().MaterializedPages>0&&Test.Runtime->GetPhysicsStage().GetBodyCount()>0&&Source->GetRevision()==1+std::uint64_t(BoundaryUnrelatedInserted),
            "mixed actual cover lacks height/volume/material interfaces or changed canonical authority");
        if(BoundarySupportControl){
            Require(Render->VisualTiles.contains(ExteriorRenderKey({3,-4,0},Descriptor,{})),
                "closed lower cave converted the recoverable adjacent height patch into a volume island");
            trace::Event("TestExteriorBoundarySupportRecovered",HeightDraws,VolumeDraws,3,0,-4);
        }
        // Compare the ACTUAL converted height edge with actual canonical
        // volume resources, not its prepared helper arrays or uncut bases.
        // Only canonical level0 can borrow the closed-envelope declaration;
        // the coarse lower siblings retain their independent helper witness.
        std::size_t ExactInterfaces{},ActualCoarseBelow{};
        for(const auto&[K,C]:Render->VisualTiles)if(K.Kind==VisualTileKind::Volume&&K.Level&&
            K.Minimum(1).y+double(C.Resource.Bounds.Maximum.y)<Descriptor.MinimumY)++ActualCoarseBelow;
        const auto Fine=Test.Runtime->CapturePhysicalRender();
        for(const auto&[K,C]:Render->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight&&K.Level==0){
            const auto O=K.Minimum(1);const ExteriorHeightKey HeightKey{K.X,K.Z,K.Level};
            for(unsigned Side=0;Side<4;++Side){
                std::vector<HeightBoundaryResource>Canonical;
                const auto Add=[&](VisualTileKey V,const RenderChunk&Resource){
                    if(V.Level||V.Kind!=VisualTileKind::Volume||!Resource.Resource.GetIndexCount())return;
                    const auto A=V.Minimum(1);const auto Axis=Side/2;const auto Plane=(Axis==0?O.x:O.z)+((Side&1)?32:0);
                    const auto Near=Axis==0?A.x:A.z;const auto T=Axis==0?A.z:A.x,Low=Axis==0?O.z:O.x;
                    if((Plane==Near||Plane==Near+32)&&std::min(T+32,Low+32)>std::max(T,Low))
                        Canonical.push_back({&Resource.Resource,{A.x,A.y,A.z},{}});
                };
                for(const auto&[V,R]:Render->VisualTiles)Add(V,R);
                if(Fine)for(const auto&[V,R]:Fine->Chunks)Add({V.X,V.Y,V.Z,0},R);
                if(Canonical.empty())continue;
                const HeightBoundaryResource Actual{&C.Resource,{O.x,O.y,O.z},{}};
                const auto Height=Take(CaptureHeightBoundary(std::span(&Actual,1),{},HeightKey,O.y,Side));
                const auto Volume=Take(CaptureHeightBoundary(Canonical,{},HeightKey,O.y,Side,{}, {},&Descriptor));
                Require(Height.Points.size()==Volume.Points.size(),"actual converted mixed boundary has missing/extra contour breakpoints");
                for(std::size_t N=0;N<Height.Points.size();++N)Require(Height.Points[N].Position==Volume.Points[N].Position&&
                    Height.Points[N].Normal==Volume.Points[N].Normal,"actual converted mixed contour/normal differs from canonical volume");
                ++ExactInterfaces;
            }
        }
        if(!ExactInterfaces||!ActualCoarseBelow){
            std::cerr<<"[Terrain:ExteriorMixed] ExactInterfaces="<<ExactInterfaces<<" CoarseBelow="<<ActualCoarseBelow<<" MinY="<<Descriptor.MinimumY<<'\n';
            for(const auto&[K,C]:Render->VisualTiles)if(K.Kind==VisualTileKind::Volume){
                const auto O=K.Minimum(1);double High=-std::numeric_limits<double>::infinity(),GpuHigh=High;
                for(std::size_t N=0;N<C.Resource.GetIndexCount();++N){const auto At=C.Resource.GetIndex(N);
                    Require(C.Resource.Vertices&&At<C.Resource.Vertices->size(),"actual mixed diagnostic index out of range");
                    const auto Y=C.Resource.Vertices->at(At).Position.y;High=std::max(High,O.y+double(Y));GpuHigh=std::max(GpuHigh,double(float(float(O.y)+Y)));}
                std::cerr<<"[Terrain:ExteriorMixedVolume] Key="<<K.X<<','<<K.Y<<','<<K.Z<<'/'<<unsigned(K.Level)<<" OriginY="<<O.y
                    <<" BoundsHigh="<<O.y+double(C.Resource.Bounds.Maximum.y)<<" IndexedHigh="<<High<<" GpuIndexedHigh="<<GpuHigh
                    <<" Vertices="<<(C.Resource.Vertices?C.Resource.Vertices->size():0)<<" Indices="<<C.Resource.GetIndexCount()<<'\n';
            }
        }
        Require(ExactInterfaces&&ActualCoarseBelow,"mixed actual cover lacks exact canonical contact or retained independently lower coarse geometry");
        if(Baked)Require(Archive->Reads->Heights.load()>0&&Archive->Reads->Canonical.load()>0&&!HeightRequests&&!VolumeRequests,"baked actual publication did not use both typed native readers");
        else Require(HeightRequests&&VolumeRequests&&CoarseBelow,"procedural actual publication discarded coarse vertical siblings or skipped source dispatch");
        if(DemandRetirementControl){
#if defined(GARGANTUAN_WORK_TRACE)
            Require(!Baked&&trace::Recording(),"demand retirement owner requires original procedural mixed source and bounded trace");
            auto&Trace=trace::Owner();const auto PhaseBegin=Trace.Used.load(std::memory_order_acquire);
            const auto Revision=Source->GetRevision(),FieldRevision=Test.Storage.GetRevision();
            std::map<VisualTileKey,RenderMeshIdentity>OldVolumes;
            const VisualTileKey Island{RetirementIslandX,0,-4,0};
            for(const auto&[K,C]:Render->VisualTiles)if(K.Kind==VisualTileKind::Volume&&K.Contains(Island)&&C.Resource.GetIndexCount())
                OldVolumes.emplace(K,C.Resource.Mesh);
            Require(!OldVolumes.empty(),"retirement stimulus never published an actual old fallback volume");
            Camera.Position.x=-256;Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
            bool Proven{};std::size_t AtomicHeights{},AtomicVolumes{};
            Until([&]{
                const auto IterationBegin=Trace.Used.load(std::memory_order_acquire);
                const auto Before=Test.Runtime->CaptureRender();Pump();const auto After=Test.Runtime->CaptureRender();
                const auto IterationEnd=Trace.Used.load(std::memory_order_acquire);
                bool OldRemoved{};
                if(Before&&After)for(const auto&[K,Mesh]:OldVolumes)if(Before->VisualTiles.contains(K)&&!After->VisualTiles.contains(K)){
                    Require(Before->VisualTiles.at(K).Resource.Mesh==Mesh,"retirement did not remove the original immutable fallback identity");
                    OldRemoved=true;++AtomicVolumes;
                }
                if(!OldRemoved)return false;
                for(const auto&[K,C]:After->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight&&!Before->VisualTiles.contains(K))++AtomicHeights;
                Require(AtomicHeights,"old off-demand volume retired without a new height-root delta in the same actual After snapshot");
                // The two ordinary worker gates start after ALL earlier jobs
                // are terminal. Only then read the now-frozen trace prefix;
                // no live writer or private owner supplies the stimulus.
                struct Gate{std::atomic<unsigned>Started{};std::atomic<bool>Release{};};auto G=std::make_shared<Gate>();
                struct Release{std::shared_ptr<Gate>G;~Release(){G->Release.store(true);}}ReleaseWork{G};
                for(unsigned N=0;N<2;++N)Test.Runtime->QueueSourceRead([G]{++G->Started;while(!G->Release.load())std::this_thread::sleep_for(1ms);});
                Until([&]{return G->Started.load()==2;});
                const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"retirement owner dropped required evidence");
                std::size_t Queued{},Committed{},Roots{},LastMatchingQueue=SIZE_MAX,FirstCommit=SIZE_MAX;
                for(auto N=PhaseBegin;N<End;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
                    if(Name=="SourceExteriorDemandRetirementQueued"&&std::ranges::any_of(OldVolumes,[&](const auto&V){
                        return V.first.X==E.X&&V.first.Y==E.Y&&V.first.Z==E.Z;})){++Queued;if(FirstCommit==SIZE_MAX)LastMatchingQueue=N;}
                    if(N>=IterationBegin&&N<IterationEnd){
                        if(Name=="SourceHierarchyPublicationCommitted"&&E.Related==1){++Committed;FirstCommit=std::min(FirstCommit,N);}
                        Roots+=Name=="SourceExteriorHeightRootAdded"||Name=="SourceExteriorHeightRootReplaced";}
                }
                Require(Queued&&Committed==1&&Roots==1&&LastMatchingQueue<FirstCommit,
                    "actual draw removal lacked one causally queued/root/renderer transaction in the same observed After interval");
                trace::Event("TestExteriorDemandRetirementAtomic",AtomicVolumes,AtomicHeights);Proven=true;return true;
            });
            Require(Proven&&Source->GetRevision()==Revision&&Test.Storage.GetRevision()==FieldRevision&&!Test.Residency->GetInfo().Visual.Failures,
                "retirement owner failed its real stimulus or changed source/field authority");
            Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
            Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"retirement owner cleanup mode denied");
            Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);
            Until([&]{Test.Step();return !Test.Residency->GetInfo().Visual.Jobs;});
            std::cout<<"[Terrain:ExteriorDemandRetirement] OldVolumes="<<OldVolumes.size()<<" AtomicRemoved="<<AtomicVolumes
                <<" NewHeights="<<AtomicHeights<<" original root guards/deadlines PASS\n";return;
#else
            throw std::runtime_error("retirement owner requires bounded work trace");
#endif
        }
        if(ObservedOrder){
            for(const auto&[K,C]:Render->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight){const ExteriorHeightKey H{K.X,K.Z,K.Level};
                const auto At=Certificates.find(H);Require(At!=Certificates.end(),"actual ordered height has no accepted creator certificate");
                ObservedOrder->emplace(At->second.first,std::pair{At->second.second,H});}
            Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
            Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"ordered mixed retirement denied");
            Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);Test.Residency->Step();
            const auto Remaining=Test.Runtime->CaptureRender();Require(!Test.Residency->GetInfo().Visual.Exterior&&
                (!Remaining||std::ranges::none_of(Remaining->VisualTiles,[](const auto&V){return V.first.Kind==VisualTileKind::ExteriorHeight;})),
                "ordered mixed cohort survived mode retirement");return;
        }
        // The admitted coarse cut differs from its retained canonical Base,
        // and publication retires that optional CPU derivative. Losing the
        // actual draw must restore from Base even if the cut signature did not
        // change. No creator callback or archive reacquisition is necessary.
        const auto BeforeWithdrawal=Test.Residency->GetInfo().Visual;
        const auto Callbacks=std::pair{HeightRequests,VolumeRequests};const auto Revision=Source->GetRevision();
        const auto ArchiveReads=Baked?std::pair{Archive->Reads->Heights.load(),Archive->Reads->Canonical.load()}:std::pair<std::size_t,std::size_t>{};
        for(unsigned N=0;N<4;++N)Pump();
        Require(Complete()&&!Test.Residency->GetInfo().Visual.Jobs&&Test.Residency->GetInfo().Visual.Publications==BeforeWithdrawal.Publications,
            "exact current retired draw was needlessly re-prepared or republished");
        Test.Runtime->ClearDistantVisuals();
        const auto Missing=Test.Runtime->CaptureRender();
        const auto MissingInfo=ObserveExteriorAvailability(Test,ObservedAvailability,2);
        Require((!Missing||Missing->VisualTiles.empty())&&!MissingInfo.ExteriorAvailable,
            "withdrawn actual mixed presentation remained falsely available");
        Until([&]{Pump();return Complete();});
        const auto Restored=Test.Residency->GetInfo().Visual;
        Require(std::pair{HeightRequests,VolumeRequests}==Callbacks&&Source->GetRevision()==Revision&&Restored.Failures==BeforeWithdrawal.Failures&&
            Restored.ExteriorTargets==BeforeWithdrawal.ExteriorTargets&&Restored.ExteriorFallbackDomains==BeforeWithdrawal.ExteriorFallbackDomains&&
            Restored.ExteriorInterfaces==BeforeWithdrawal.ExteriorInterfaces&&Restored.CollarTargets==BeforeWithdrawal.CollarTargets,
            "same-input mixed withdrawal reissued source work, changed authority/partition or failed recovery");
        if(Baked)Require(ArchiveReads==std::pair{Archive->Reads->Heights.load(),Archive->Reads->Canonical.load()},
            "retained baked Base recovery reread archive source artifacts");
        const auto RestoredRender=Test.Runtime->CaptureRender();Require(bool(RestoredRender),"recovered mixed cohort has no actual renderer snapshot");
        if(!Baked){
            // Material-only edits preserve the observer's exact baseline-density
            // fact, while the edited field and affected interfaces must refresh.
            // Disjoint already-admitted height resources must stay reusable.
            std::map<VisualTileKey,RenderMeshIdentity>FarHeights;
            for(const auto&[K,C]:RestoredRender->VisualTiles)if(K.Kind==VisualTileKind::ExteriorHeight&&
                !ExteriorReadsOverride({K.X,K.Z,K.Level},{0,0,0}))FarHeights.emplace(K,C.Resource.Mesh);
            Require(!FarHeights.empty(),"regional paint control has no disjoint actual height witness");
            const SamplePoint Paint{0,15,0};const auto Original=Take(Test.Storage.Read(Paint));
            Require(Original.Density<0&&Original.Material==1,"paint control is not an actually resident baseline solid sample");
            Test.Edit(Paint,{Original.Density,2});
            Require(Source->GetDensityRelation(GetChunkKey(Paint))==SourceDensityRelation::Unchanged&&Source->GetRevision()==2+std::uint64_t(BoundaryUnrelatedInserted),
                "material-only paint discarded verified baseline density or failed source revision");
            Until([&]{Pump();return Complete();});
            const auto Painted=Test.Runtime->CaptureRender();std::size_t Reused{};
            for(const auto&[K,Mesh]:FarHeights)if(const auto At=Painted->VisualTiles.find(K);At!=Painted->VisualTiles.end())Reused+=At->second.Resource.Mesh==Mesh;
            Require(Reused&&Take(Test.Storage.Read(Paint)).Material==2&&!Test.Residency->GetInfo().Visual.Failures,
                "paint globally revoked exterior reuse, lost exact material or failed mixed recovery");
            Test.Flush();
        }
        Policy.SurfaceView=TerrainSurfaceView::Volume;++PolicyRevision;
        Require(Test.Runtime->ConfigureVisuals(&Policy,PolicyRevision),"actual mixed retirement denied");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,PolicyRevision);Test.Residency->Step();
        const auto Remaining=Test.Runtime->CaptureRender();Require(!Test.Residency->GetInfo().Visual.Exterior&&
            (!Remaining||std::ranges::none_of(Remaining->VisualTiles,[](const auto&V){return V.first.Kind==VisualTileKind::ExteriorHeight;})),"mixed resources survived mode retirement");
        std::cout<<"[Terrain:ExteriorMixed] Baked="<<Baked<<" Height="<<HeightDraws<<" Volume="<<VolumeDraws<<" Transitions="<<Transitions<<" Domains="<<I.Visual.ExteriorFallbackDomains
            <<" ExactInterfaces="<<ExactInterfaces<<" CoarseBelow="<<ActualCoarseBelow<<" PASS\n";
    }
    void ExteriorDemandRetirementControl(){
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,false,false,false,false,false,1);
    }
    void ExteriorBoundarySupportRecovery(bool Unrelated=false){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"boundary support owner requires bounded immediate trace");
        const auto Mode=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
        Require(Mode&&std::string_view(Mode)=="Enabled","boundary support owner requires explicit Enabled startup");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,false,false,false,false,false,0,true,Unrelated);
        const auto Last=Trace.Used.load(std::memory_order_acquire);Require(Last<=Trace.Records.size(),"boundary support trace overflow");
        unsigned Refinements{},Recovered{},ContinuationAttempts{},ContinuationQueued{},ContinuationInstalled{};
        std::optional<std::uint64_t>TargetGeneration,QueuedVersion;std::uint64_t UnrelatedAt{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"unfinished support trace record");
            if(E.Thread!=Main)continue;
            if(std::string_view(E.Name)=="TestBoundaryUnrelatedInserted"){Require(!UnrelatedAt,"unrelated continuation insertion repeated");UnrelatedAt=E.Start;}
            if(std::string_view(E.Name)=="SourceExteriorBoundaryRecoveryScan")
                Require(E.Id<=64&&E.Related==64,"continuation exceeded its bounded discovery allowance");
            if(std::string_view(E.Name)=="SourceExteriorBoundarySupportRefine"){Require(E.Units>0,"support attempted to refine a canonical leaf");++Refinements;}
            if(std::string_view(E.Name)=="SourceExteriorBoundarySupportTarget"&&E.X==3&&E.Y==0&&E.Z==-4&&E.Units==0)TargetGeneration=E.Id;
            if(TargetGeneration&&E.Id==*TargetGeneration){
                if(std::string_view(E.Name)=="SourceExteriorBoundaryRecoveryOpportunity"&&(!Unrelated||UnrelatedAt&&E.Start>UnrelatedAt))++ContinuationAttempts;
                if(std::string_view(E.Name)=="SourceExteriorBoundaryRecoveryResult"&&(E.Units&1)&&(!Unrelated||UnrelatedAt&&E.Start>UnrelatedAt)){
                    Require(E.Related!=0,"continuation reported a target queue without its Plan version");QueuedVersion=E.Related;++ContinuationQueued;
                }
                if(std::string_view(E.Name)=="SourceExteriorInterfacePlanned"&&QueuedVersion==E.Related)++ContinuationInstalled;
            }
            if(std::string_view(E.Name)=="TestExteriorBoundarySupportRecovered")++Recovered;
        }
        Require(Refinements&&Recovered==1,"closed cave owner did not actually refine support and recover exact height output");
        Require(!Unrelated||UnrelatedAt,"unrelated continuation override stimulus did not execute");
        Require(ContinuationAttempts&&ContinuationQueued&&ContinuationInstalled,
            "marked support target never used actual continuation dispatch and current Plan installation");
        std::cout<<"[Terrain:BoundarySupport] Refinements="<<Refinements<<" Continuation="<<ContinuationAttempts<<'/'<<ContinuationQueued<<'/'<<ContinuationInstalled
            <<" mixed exact interfaces/paint/query/retirement and recovered height PASS\n";
#else
        throw std::runtime_error("boundary support owner requires work trace build");
#endif
    }
    void ExteriorCurrentPeerCertificates(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"current peer owner requires bounded immediate trace");
        const auto Mode=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
        Require(Mode&&std::string_view(Mode)=="Enabled","current peer owner requires Enabled startup");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        ExteriorHeightMixedPublication(false);
        const auto Last=Trace.Used.load(std::memory_order_acquire);Require(Last<=Trace.Records.size(),"current peer owner trace overflow");
        std::set<std::pair<std::uint64_t,std::uint64_t>>Queued;unsigned Installed{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"unfinished current peer trace");if(E.Thread!=Main)continue;
            if(std::string_view(E.Name)=="SourceExteriorCurrentPeerProofQueued"){
                Require(E.Units>0,"empty current-peer proof queued");Queued.emplace(E.Id,E.Related);
            }
            if(std::string_view(E.Name)=="SourceExteriorCurrentPeerProofInstalled"){
                Require(Queued.contains({E.Id,E.Related})&&E.Units==31,
                    "certificate refresh changed exact Plan/Local/mesh/packed/Built identity or had no actual queue");++Installed;
            }
        }
        Require(!Queued.empty()&&Installed,"actual mixed owner did not execute current-peer certificate refresh");
        std::cout<<"[Terrain:CurrentPeerCertificates] Queued="<<Queued.size()<<" Installed="<<Installed
            <<" unchanged Plan/Local/mesh/Built and original mixed material/paint/query/retirement PASS\n";
#else
        throw std::runtime_error("current peer owner requires work trace build");
#endif
    }
    #include "NumericMembershipIndexFixture.hpp"
    #include "RegionalConvergenceFixture.hpp"
    #include "VisualGroundProbeFixture.hpp"
    #include "GroundworkConvergenceFixture.hpp"
    #include "SourcePreparationBatchFixture.hpp"

    void RegionalNumericWaitControl(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"numeric wait owner control requires immediate bounded trace");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"numeric wait owner dropped evidence");
        struct Waiting{std::uint64_t Missing{};std::size_t Polls{};};
        std::map<std::uint64_t,Waiting>Waits;std::map<std::uint64_t,std::size_t>Ready;
        std::size_t Armed{},Quiet{},ReadyWake{},ReplacementWake{},Resumed{},Mismatch{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
            if(Name=="SourceRegionalNumericWait"){Ready.erase(E.Id);Waits.insert_or_assign(E.Id,Waiting{E.Related});++Armed;}
            if(Name=="SourceRegionalNumericWaiting"){const auto W=Waits.find(E.Id);
                Require(W!=Waits.end()&&W->second.Missing==E.Related,"unchanged wait lost its exact blocker generation");++W->second.Polls;++Quiet;}
            if(Name=="SourceRegionalNumericWake"){const auto W=Waits.find(E.Id);
                Require(W!=Waits.end(),"wake lacks a real armed owner");
                Ready.erase(E.Id);
                if(E.Related==1){++ReadyWake;Ready.insert_or_assign(E.Id,W->second.Polls);}
                if(E.Related==2){++ReplacementWake;Ready.insert_or_assign(E.Id,W->second.Polls);}Waits.erase(W);}
            Mismatch+=Name=="SourceRegionalReadMismatch";
            if(Name=="SourceExteriorPlanQueued"){
                Require(!Waits.contains(E.Id),"sleeping target queued preparation before causal wake");
                if(const auto R=Ready.find(E.Id);R!=Ready.end()){Resumed+=R->second>0;Ready.erase(R);}}
        }
        Require(Armed&&Quiet&&(ReadyWake||ReplacementWake)&&Resumed&&!Mismatch,"ordinary complete mixed owner never exercised real wait/quiet/causal wake/original Plan resume or read parity changed");
        std::cout<<"[Terrain:RegionalNumericWait] Armed="<<Armed<<" Quiet="<<Quiet<<" ReadyWake="<<ReadyWake<<" ReplacementWake="<<ReplacementWake<<" PlanResumed="<<Resumed<<" original full lifecycle PASS\n";
#else
        throw std::runtime_error("numeric wait owner control requires work trace");
#endif
    }
    void RegionalOwnedSelectionControl(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"owned selection control requires immediate bounded trace");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"owned selection control dropped trace");
        std::size_t Ready{},Compared{},Imported{},Slices{},Units{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
            if(Name=="SourceRegionalSelectionReady")++Ready;
            if(Name=="SourceRegionalSelectionParity"){Require(E.Related==1,"owned height contact rows differ from original query");++Compared;}
            if(Name=="SourceRegionalSelectionImported")++Imported;
            if(Name=="SourceRegionalSelectionUnits"){Require(E.Related<=512&&E.Units==512,"live source selection exceeded its unit allowance");++Slices;Units+=E.Related;}
        }
        Require(Ready&&Compared&&Imported&&Slices&&Units,"startup Enabled path never completed/compared/imported an actual owned selection");
        std::cout<<"[Terrain:RegionalSelectionOwner] Ready="<<Ready<<" Compared="<<Compared<<" Imported="<<Imported
            <<" Slices="<<Slices<<" Units="<<Units<<" original complete mixed lifecycle PASS\n";
#else
        throw std::runtime_error("owned selection control requires work trace");
#endif
    }
    void RegionalReadMetadataControls(){
        std::set<VisualTileKey>Keys{{-2,0,-3,0,VisualTileKind::ExteriorHeight},{0,0,0,1,VisualTileKind::ExteriorHeight}};
        const auto Captured=std::make_shared<const std::vector<VisualTileKey>>(Keys.begin(),Keys.end());
        Require(SourceExteriorHeightMetadataCurrent(Captured,Keys),"regional metadata rejected identical complete key/chart order");
        struct Row{VisualTileKey Key;double YOrigin;std::uint64_t Generation{1};std::shared_ptr<const unsigned>Payload{std::make_shared<const unsigned>(7)};};std::vector<Row>Rows;
        for(const auto&K:Keys)Rows.push_back({K,K.Minimum(1).y});
        auto Unread=Rows.front();Unread.Payload.reset();Unread.Generation=0;
        Require(!SourceExteriorHeightRowRequiresMembership(Unread,true,true,true,[](auto){return false;}),
            "unread sealed row retained an unrelated membership dependency");
        for(unsigned Deny=0;Deny<5;++Deny){const auto&R=Deny==4?Rows.front():Unread;
            Require(SourceExteriorHeightRowRequiresMembership(R,Deny!=0,Deny!=1,Deny!=2,[&](auto){return Deny==3;}),
                "unsealed/anchored/targetless/required/positive row lost exact membership validation");}
        // First12 distinct reason17/G0 failures from the real Journey238 trace
        // 70400b72...afb91d. Target/peer levels bind to its queued version IDs.
        const std::array<std::array<std::int64_t,8>,12>CapturedPairs{{
            {2,0,-13,3,-3,0,-19,2},{3,0,-12,3,-5,0,-20,2},{0,0,-22,2,-5,0,-20,2},
            {4,0,-12,3,-5,0,-21,2},{4,0,-12,3,-5,0,-22,2},{4,0,-13,3,-6,0,-21,2},
            {5,0,-20,2,-6,0,-21,2},{7,0,-16,3,-6,0,-21,2},{5,0,-13,3,-5,0,-25,2},
            {6,0,-20,2,-5,0,-26,2},{-1,0,-23,2,-5,0,-26,2},{-1,0,-21,2,-5,0,-26,2}}};
        const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"GWI1-ExteriorSurfaceLayers2",-8388608,-8388608,8388608,8388608,1,48,44,1.04,0,1,{}};
        for(const auto&C:CapturedPairs){const VisualTileKey Target{C[0],C[1],C[2],std::uint8_t(C[3]),VisualTileKind::ExteriorHeight};
            Row Ghost{{C[4],C[5],C[6],std::uint8_t(C[7]),VisualTileKind::ExteriorHeight},0,0,{}};
            Ghost.YOrigin=Ghost.Key.Minimum(1).y;
            const auto Read=[&](auto K){return ExteriorHeightReadPotential(D,GridSpec{},{Target.X,Target.Z,Target.Level},Target.Minimum(1).y,{K.X,K.Z,K.Level});};
            Require(!Read(Ghost.Key)&&!SourceExteriorHeightRowRequiresMembership(Ghost,true,true,true,Read),
                "captured unread ghost row still invalidates unrelated current height work");
            Ghost.Key=Target;Ghost.YOrigin=Target.Minimum(1).y;
            Require(Read(Ghost.Key)&&SourceExteriorHeightRowRequiresMembership(Ghost,true,true,true,Read),
                "a newly required null row evaded the original missing-input membership fence");
        }
        Require(SourceExteriorHeightRowsBound(Rows,Captured,GridSpec{}),"complete native rows did not bind exact metadata");
        auto BadRows=Rows;BadRows.front().YOrigin+=1;
        Require(!SourceExteriorHeightRowsBound(BadRows,Captured,GridSpec{}),"wrong immutable row chart was sealed");
        BadRows=Rows;BadRows.front().Key.Level=7;
        Require(!SourceExteriorHeightRowsBound(BadRows,Captured,GridSpec{}),"invalid row key was sealed");
        BadRows=Rows;std::ranges::reverse(BadRows);
        Require(!SourceExteriorHeightRowsBound(BadRows,Captured,GridSpec{}),"reordered rows acquired complete binding");
        BadRows=Rows;BadRows.pop_back();
        Require(!SourceExteriorHeightRowsBound(BadRows,Captured,GridSpec{})&&
            SourceExteriorHeightRowsBound(BadRows,Captured,GridSpec{},true),"localized subset changed complete capture semantics");
        BadRows.front().Key.X+=1;
        Require(!SourceExteriorHeightRowsBound(BadRows,Captured,GridSpec{},true),"nonmember localized row acquired a binding");
        const auto All=[](auto){return true;};
        Require(SourceExteriorHeightPositiveReadsRetained(Rows,Rows,All),"unchanged positive read set lost its membership binding");
        BadRows=Rows;BadRows.pop_back();
        Require(!SourceExteriorHeightPositiveReadsRetained(Rows,BadRows,All)&&
            SourceExteriorHeightPositiveReadsRetained(Rows,BadRows,[&](auto K){return K==Rows.front().Key;}),
            "localized closure omitted a required positive or retained an unrelated obligation");
        BadRows=Rows;++BadRows.front().Generation;
        Require(!SourceExteriorHeightPositiveReadsRetained(Rows,BadRows,All),"changed positive generation acquired closure retention");
        BadRows=Rows;BadRows.front().Payload.reset();
        Require(!SourceExteriorHeightPositiveReadsRetained(Rows,BadRows,All),"lost positive payload acquired closure retention");
        BadRows=Rows;++BadRows.front().YOrigin;
        Require(!SourceExteriorHeightPositiveReadsRetained(Rows,BadRows,All),"changed positive Y chart acquired closure retention");
        auto Changed=Keys;Changed.erase(Changed.begin());Changed.insert({-1,0,-3,0,VisualTileKind::ExteriorHeight});
        Require(!SourceExteriorHeightMetadataCurrent(Captured,Changed),"same-count negative metadata insertion was accepted");
        Changed=Keys;Changed.erase(Changed.begin());Require(!SourceExteriorHeightMetadataCurrent(Captured,Changed),"metadata removal was ignored");
        Changed=Keys;Changed.erase(Changed.begin());Changed.insert({-2,1,-3,0,VisualTileKind::ExteriorHeight});
        Require(!SourceExteriorHeightMetadataCurrent(Captured,Changed),"height YOrigin chart change was ignored");
        Changed=Keys;Changed.erase(Changed.begin());Changed.insert({-1,0,-2,1,VisualTileKind::ExteriorHeight});
        Require(!SourceExteriorHeightMetadataCurrent(Captured,Changed),"same-count LOD metadata replacement was ignored");
        auto Before=std::make_shared<RenderState>(),After=std::make_shared<RenderState>();
        Before->Chunks.emplace(ChunkKey{0,0,0},RenderChunk{});After->Chunks.emplace(ChunkKey{0,0,0},RenderChunk{});
        const std::weak_ptr<const RenderState>Weak=Before;
        for(unsigned N=0;N<64;++N)Require(SourceExteriorPhysicalReadCurrent(Weak,true,Before),"unchanged physical snapshot spuriously wakes missing-read latch");
        Require(!SourceExteriorPhysicalReadCurrent(Weak,true,After),"same-key changed physical snapshot failed to wake read discovery");
        Before.reset();Require(!SourceExteriorPhysicalReadCurrent(Weak,true,{}),"expired prior physical state matched new absence");
        Require(SourceExteriorPhysicalReadCurrent({},false,{}),"original physical absence was not stable");
    }
    void ExteriorRegionalHeightReads(){
#if defined(GARGANTUAN_WORK_TRACE)
        RegionalReadMetadataControls();Require(trace::Recording(),"regional owner control requires immediate bounded work trace");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,true,false,false,true,false,false,false,false,false,true,true);
        const auto Last=Trace.Used.load(std::memory_order_acquire);Require(Last<=Trace.Records.size(),"regional owner trace dropped records");
        std::uint64_t Hold{},Release{},Quiet{},HeldGeneration{};std::size_t HoldOrder{},ReleaseOrder{},QuietOrder{};ExteriorHeightKey HeldKey{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete joined regional trace");if(E.Thread!=Main)continue;
            const auto Name=std::string_view(E.Name);
            if(Name=="TestExteriorHeightHeld"&&!Hold){Hold=E.Start;HoldOrder=N+1;HeldGeneration=E.Id;HeldKey={E.X,E.Z,std::uint8_t(E.Related)};}
            if(Name=="TestExteriorHeightRelease"&&E.Id==HeldGeneration){Release=E.Start;ReleaseOrder=N+1;}
            if(Name=="TestExteriorRegionalQuiet"){Quiet=E.Start;QuietOrder=N+1;}}
        Require(Hold&&Hold<Quiet&&Quiet<=Release&&HoldOrder<QuietOrder&&QuietOrder<ReleaseOrder,
            "regional owner lacked real held input and quiescent latch interval");
        std::set<std::uint64_t>Blocked;std::vector<std::pair<std::uint64_t,std::uint64_t>>Anchored;
        std::uint64_t LastQueue=Hold;std::size_t QuietPolls{},BuiltEarly{},Resumed{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];if(E.Thread!=Main)continue;const auto Name=std::string_view(E.Name);
            if(Name=="SourceExteriorPlanQueued"&&E.Start>Hold&&E.Start<Quiet)LastQueue=std::max(LastQueue,E.Start);
            if(Name=="SourceExteriorRegionalMissingRead"&&E.Start>Hold&&E.Start<Release&&E.X==HeldKey.X&&E.Z==HeldKey.Z&&E.Related==HeldKey.Level)Blocked.insert(E.Id);
            if(Name=="SourceExteriorRegionalPlan"&&E.Start>Hold&&E.Start<Release&&(E.Units&255))Anchored.emplace_back(E.Id,E.Related);}
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];if(E.Thread!=Main)continue;const auto Name=std::string_view(E.Name);
            QuietPolls+=Name=="SourceHierarchyPollPreparation"&&E.Start>LastQueue&&E.Start<Quiet;
            if(Name=="SourceExteriorInterfaceBuilt"&&E.Start>Hold&&E.Start<Release&&std::ranges::find(Anchored,std::pair{E.Id,E.Related})!=Anchored.end())++BuiltEarly;
            if(Name=="SourceExteriorRegionalWaitWake"&&E.Start>Release&&Blocked.contains(E.Id)&&(E.Related&4))++Resumed;}
        Require(!Blocked.empty()&&BuiltEarly&&QuietPolls>=16&&Resumed,
            "regional owner lacks actual anchored early build, required-missing no-spin latch or causal release/resume");
        std::cout<<"[Terrain:RegionalHeightRead] AnchoredEarlyBuild="<<BuiltEarly<<" RequiredWaitTargets="<<Blocked.size()<<" QuietPolls="<<QuietPolls<<" MissingReadyResume="<<Resumed<<" PASS\n";
#else
        throw std::runtime_error("regional owner control requires optional work trace build");
#endif
    }
    void ExteriorGenerationFairness(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"generation fairness owner witness requires immediate bounded work trace");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,false,false,false,true);
        // The original full mixed owner has retired/joined before trace reads.
        const auto Last=Trace.Used.load(std::memory_order_acquire);
        Require(Last<=Trace.Records.size(),"generation fairness owner trace dropped records");
        unsigned Debt{},Heights{},Volumes{},RequiredVolumes{},Interleaved{},Inherited{},FastCharges{},AccountingFallbacks{},AccountingOwners{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete joined generation trace");
            if(E.Thread==Main&&std::string_view(E.Name)=="SourceHierarchyRefinementServiceInherited")Inherited+=E.Id;
            if(E.Thread==Main&&std::string_view(E.Name)=="SourceHierarchyPayloadCharge"&&E.Id==2)++FastCharges;
            if(E.Thread==Main&&std::string_view(E.Name)=="SourceHierarchyAccountingFallback")++AccountingFallbacks;
            if(E.Thread==Main&&std::string_view(E.Name)=="SourceHierarchyAccountingWorkspace"&&E.Related==1)++AccountingOwners;
            if(E.Thread!=Main||std::string_view(E.Name)!="SourceHierarchyGenerationClaim")continue;
            const auto Kind=E.Related>>32,Tier=E.Related&0xffffffffu,Roles=(E.Units>>8)&255,Before=(E.Units>>16)&255,After=(E.Units>>24)&255;
            Require(E.Id&&Before==Debt&&Before<=3&&After<=3&&Roles&&!(E.Units>>32),"invalid successful claim generation/role/debt encoding");
            const bool Height=Kind==std::uint64_t(VisualTileKind::ExteriorHeight),Protected=bool(Roles&3),Waiting=bool(Roles&8);
            Require(Height||Kind==std::uint64_t(VisualTileKind::Volume),"unknown successful claim kind");
            unsigned Expected=Debt;
            if(Height){++Heights;Require(Tier==1&&(Roles&4),"height claim lost original tier/role");
                const auto*Preference=std::getenv("GARGANTUAN_TERRAIN_REQUIRED_VOLUME_FIRST");
                if(Preference&&std::string_view(Preference)=="Enabled")Require(!(Roles&2),"height claim preempted an actionable required-volume candidate");
                Require(!(Before==3&&Waiting&&!Protected),"successful height starved an actionable noncritical volume");
                if(Waiting)Expected=std::min(3u,Debt+1);
            }else{++Volumes;RequiredVolumes+=Tier==1;Require(Tier<=4,"volume claim has invalid original tier");
                if(Tier>1){Require(Waiting,"noncritical volume issue lacks eligible role");Expected=0;
                    if(Before==3&&(Roles&4)&&!Protected)++Interleaved;}
            }
            Require(After==Expected,"successful owner claim debt transition disagrees with independent recurrence");Debt=After;
        }
        Require(Heights&&Volumes&&Interleaved&&Inherited,"actual high mixed owner did not exercise fair role interleaving and inherited service");
        // This small owner currently exercises canonical0/noncritical2/4,
        // not required-volume1. Report that coverage explicitly. The opt-in
        // unequal-level order has pure controls and needs positive real-game
        // required-volume issuance before adoption; do not claim it here.
        std::cout<<"[Terrain:RequiredVolume] Issued="<<RequiredVolumes<<" coverage distinct from unequal-level actual-game acceptance\n";
        Require(AccountingOwners&&FastCharges>AccountingFallbacks,"actual high mixed owner did not exercise successful bounded flat accounting");
        std::cout<<"[Terrain:GenerationFairness] Height="<<Heights<<" Volume="<<Volumes<<" OwedInterleaving="<<Interleaved<<" InheritedService="<<Inherited<<" PASS\n";
        std::cout<<"[Terrain:AccountingOwner] Workspace="<<AccountingOwners<<" FastAttempts="<<FastCharges<<" ExactFallbacks="<<AccountingFallbacks<<" PASS\n";
#else
        throw std::runtime_error("generation fairness owner witness requires optional work trace build");
#endif
    }
    void ExteriorRootGeneration(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"root generation owner witness requires immediate bounded work trace");
        struct ModeLifetime{
            std::optional<std::string>Previous;bool RestoreNeeded{true};
            static int Write(const char*Value){
#if defined(_WIN32)
                return _putenv_s("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION",Value?Value:"");
#else
                return Value?setenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION",Value,1):unsetenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION");
#endif
            }
            ModeLifetime(){
                if(const auto*Value=std::getenv("GARGANTUAN_TERRAIN_REGIONAL_EXECUTION"))Previous=Value;
                Require(Write("Enabled")==0,"root generation owner could not enable startup mode");
            }
            void Restore(){Require(Write(Previous?Previous->c_str():nullptr)==0,"root generation owner could not restore startup mode");RestoreNeeded=false;}
            ~ModeLifetime(){if(RestoreNeeded)(void)Write(Previous?Previous->c_str():nullptr);}
        }Mode;
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        // Preserve every original mixed, generation-debt, inheritance and
        // accounting assertion; only startup mode and post-join evidence differ.
        ExteriorGenerationFairness();
        Mode.Restore();
        const auto Last=Trace.Used.load(std::memory_order_acquire);
        Require(Last<=Trace.Records.size(),"root generation owner trace dropped records");
        std::optional<trace::Entry>RootClaim;bool RootTurn=true;
        std::size_t Claims{},UrgencyTurns{},OrdinaryTurns{},Nominees{},Overrides{},Protected{},OwedVolumes{},Resets{},Mismatches{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete joined root generation trace");
            if(E.Thread!=Main)continue;const auto Name=std::string_view(E.Name);
            if(Name=="SourceHierarchyRootGenerationReset"){
                Require(!RootClaim,"owner reset interrupted a successful claim witness");RootTurn=true;++Resets;
            }
            if(Name=="SourceRegionalReadMismatch")++Mismatches;
            if(Name=="SourceHierarchyRootGenerationClaim"){
                Require(!RootClaim&&E.Id&&E.Related<=7&&E.Units<=VisualTileKey::MaximumLevel,"invalid root generation successful claim encoding");
                Require(bool(E.Related&1)==RootTurn,"successful root/ordinary claim turns did not alternate within the owner lifetime");
                RootTurn=!RootTurn;RootClaim=E;
                if(E.Related&1)++UrgencyTurns;else ++OrdinaryTurns;
                Nominees+=bool(E.Related&2);Overrides+=bool(E.Related&4);
            }
            if(Name!="SourceHierarchyGenerationClaim")continue;
            Require(RootClaim&&RootClaim->Id==E.Id&&RootClaim->X==E.X&&RootClaim->Y==E.Y&&RootClaim->Z==E.Z&&
                RootClaim->Units==(E.Units&255),"root witness did not match the actual successfully issued claim");
            const auto Kind=E.Related>>32,Tier=E.Related&0xffffffffu,Roles=(E.Units>>8)&255,Before=(E.Units>>16)&255;
            const bool Height=Kind==std::uint64_t(VisualTileKind::ExteriorHeight),Changed=bool(RootClaim->Related&4),Nominee=bool(RootClaim->Related&2);
            if(Nominee)Require(Height&&Tier==1,"root nominee replaced a non-height role");
            if(Changed)Require((RootClaim->Related&1)&&Nominee&&Height&&Tier==1&&!(Roles&3)&&!(Before==3&&(Roles&8)),
                "root urgency bypassed an ordinary turn, protected role or owed volume service");
            if(Roles&3){++Protected;Require(!Changed,"root urgency changed protected source service");}
            if(!Height&&Tier>1&&Before==3&&(Roles&4)&&!(Roles&3)){++OwedVolumes;Require(!Changed,"root urgency replaced owed volume service");}
            ++Claims;RootClaim.reset();
        }
        Require(!RootClaim&&Claims&&UrgencyTurns&&OrdinaryTurns&&Nominees&&Overrides&&OwedVolumes&&!Mismatches,
            "original owner did not exercise a real root-order override, successful alternation and owed volume service, or read parity changed");
        std::cout<<"[Terrain:RootGeneration] Claims="<<Claims<<" UrgencyTurns="<<UrgencyTurns<<" OrdinaryTurns="<<OrdinaryTurns
            <<" Nominees="<<Nominees<<" OrderOverrides="<<Overrides<<" ProtectedClaims="<<Protected<<" OwedVolumes="<<OwedVolumes
            <<" OwnerResets="<<Resets<<" original full lifecycle PASS\n";
#else
        throw std::runtime_error("root generation owner witness requires optional work trace build");
#endif
    }
    void ExteriorRegionalReadShadow(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"regional read shadow requires immediate bounded trace");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire);
        // Start with REGIONAL_EXECUTION=Shadow, or Enabled plus the explicit
        // REGIONAL_SHADOW=Enabled diagnostic. Ordinary Enabled retains the
        // same authoritative currentness path without the duplicate inventory.
        // No test hook fabricates a capture, result or currentness decision.
        ExteriorHeightMixedPublication(false);
        const auto Last=Trace.Used.load(std::memory_order_acquire);Require(Last<=Trace.Records.size(),"regional shadow trace dropped evidence");
        std::size_t Captures{},Compared{},Positive{},Negative{},Mismatch{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
            Captures+=Name=="SourceRegionalReadInventory";
            if(Name=="SourceRegionalReadCompared"){++Compared;Positive+=E.Units==3;Negative+=E.Units==0;}
            Mismatch+=Name=="SourceRegionalReadMismatch";}
        Require(Captures&&Compared&&Positive&&!Mismatch,"actual no-anchor shadow never compared or disagreed with authoritative currentness");
        std::cout<<"[Terrain:RegionalReads] Captured="<<Captures<<" Compared="<<Compared<<" Positive="<<Positive<<" Negative="<<Negative<<" Mismatch="<<Mismatch<<" actual owner PASS\n";
#else
        throw std::runtime_error("regional read owner witness requires work trace build");
#endif
    }
    void ExteriorAvailabilityQueries(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"availability query control requires the existing immediate bounded trace");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        std::vector<ExteriorAvailabilityObservation>Observed;Observed.reserve(3);
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,&Observed);
        // The real mixed fixture retires and joins all owners before returning.
        // Never inspect trace entries while a worker can still be writing them.
        const auto Last=Trace.Used.load(std::memory_order_acquire);
        Require(Last<=Trace.Records.size()&&Observed.size()==3,"availability control lost trace or real partial/complete/withdrawn observations");
        std::array<std::size_t,3>Selections{},Getters{};std::array<SourceVisualInfo,3>Info;
        for(const auto&O:Observed){Require(O.Kind<3&&O.End>O.Begin,"invalid availability observation interval");Info[O.Kind]=O.Info;
            for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"joined availability trace contains incomplete entry");
                if(E.Thread!=Main||E.Start<O.Begin||E.Start+E.Elapsed>O.End)continue;
                Selections[O.Kind]+=std::string_view(E.Name)=="SourceExteriorSelectMixed";
                Getters[O.Kind]+=std::string_view(E.Name)=="SourceHierarchyGetInfo";
            }}
        Require(Getters==std::array<std::size_t,3>{1,1,1}&&Selections==std::array<std::size_t,3>{0,1,0},
            "partial/withdrawn exact query selected a future cover or complete query bypassed its positive selector gate");
        const auto&P=Info[0];const auto&C=Info[1];const auto&W=Info[2];
        Require(P.Exterior&&P.ExteriorTargets&&P.ExteriorReady<P.ExteriorTargets&&!P.ExteriorAvailable&&
            C.ExteriorAvailable&&C.ExteriorReady==C.ExteriorTargets&&C.ExteriorInterfaces&&C.ExteriorInterfacesReady==C.ExteriorInterfaces&&
            C.ExteriorFallbackDomains&&C.ExteriorFallbackDomainsReady==C.ExteriorFallbackDomains&&C.CoveredRoots==C.CoverageRoots,
            "query short circuit changed exact partial or complete mixed coverage facts");
        Require(!W.ExteriorAvailable&&W.ExteriorReady<W.ExteriorTargets&&W.ExteriorTargets==C.ExteriorTargets&&
            W.ExteriorInterfaces==C.ExteriorInterfaces&&W.ExteriorFallbackDomains==C.ExteriorFallbackDomains&&
            W.Publications==C.Publications&&W.Failures==C.Failures,
            "actual withdrawal changed target/history counters or returned stale-good availability");
        std::cout<<"[Terrain:ExteriorAvailabilityQuery] actual partial/complete/withdrawn selector counts0/1/0, exact mixed recovery/paint/retirement PASS\n";
#else
        throw std::runtime_error("availability query observation requires the existing optional work-trace build");
#endif
    }
    void ExteriorSameStepQueries(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"same-Step query control requires the existing immediate bounded trace");
        auto&Trace=trace::Owner();const auto First=Trace.Used.load(std::memory_order_acquire),Main=trace::ThreadId();
        // Actual mixed publication, withdrawal, same-input restoration, paint,
        // disjoint reuse and mode retirement; includes exact partial/complete/
        // withdrawn GetInfo0/1/0 positive-selector assertions.
        ExteriorAvailabilityQueries();
        const auto Last=Trace.Used.load(std::memory_order_acquire);
        Require(Last<=Trace.Records.size(),"same-Step query control lost trace records");
        std::vector<std::pair<std::uint64_t,std::uint64_t>>Preparation,Publication;
        std::vector<std::uint64_t>Commits;
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];Require(E.Name,"joined same-Step trace contains incomplete entry");
            if(E.Thread!=Main)continue;
            const std::string_view Name(E.Name);
            if(Name=="SourceHierarchyPollPreparation")Preparation.emplace_back(E.Start,E.Start+E.Elapsed);
            if(Name=="SourceHierarchyPollPublication")Publication.emplace_back(E.Start,E.Start+E.Elapsed);
            if(Name=="SourceHierarchyPublicationCommitted")Commits.push_back(E.Start);
        }
        std::ranges::sort(Preparation);std::ranges::sort(Publication);
        std::size_t Reused{},AfterCommit{},Fresh{};
        for(auto N=First;N<Last;++N){const auto&E=Trace.Records[N];
            if(E.Thread!=Main||std::string_view(E.Name)!="SourceExteriorSelectMixed")continue;
            if(E.Units==0){++Fresh;continue;}
            Require(E.Units==1&&E.Related>0,"same-Step selection has no captured current query keys");
            const auto P=std::ranges::find_if(Publication,[&](const auto&V){return V.first<=E.Start&&E.Start+E.Elapsed<=V.second;});
            Require(P!=Publication.end(),"same-Step memo escaped publication into collector or public observation");
            const auto Before=std::ranges::upper_bound(Preparation,P->first,{},[](const auto&V){return V.second;});
            Require(Before!=Preparation.begin(),"reused selection has no preceding completed preparation");
            const auto A=*std::prev(Before);
            Require(A.second<=P->first,"reused selection overlaps its preparation decision");
            AfterCommit+=std::ranges::any_of(Commits,[&](auto At){return A.first<=At&&At<=A.second;});
            ++Reused;
        }
        Require(Reused&&AfterCommit&&Fresh,"actual mixed control missed same-Step post-commit reuse or fresh independent queries");
        std::cout<<"[Terrain:ExteriorSameStepQuery] Reused="<<Reused<<" AfterCommit="<<AfterCommit<<" Fresh="<<Fresh
            <<" actual mixed/withdrawal/paint/retirement PASS\n";
#else
        throw std::runtime_error("same-Step query observation requires the existing optional work-trace build");
#endif
    }
    void ExteriorHeightBuildBatchBudget(){
        auto Mesh=std::make_shared<SurfaceMesh>();Mesh->MaterialMode=TerrainMaterialFieldMode::SurfaceLayersTransitionV1;
        Mesh->MaterialExtent={35,1,35};Mesh->MaterialField.assign(35u*35u,1);
        Mesh->Vertices={{{0,16,0},{0,1,0},1,36},{{0,16,32},{0,1,0},1,36},{{32,16,0},{0,1,0},1,36}};
        Mesh->Indices={0,1,2};auto Transitions=std::make_shared<SurfaceMaterialTransitions>();
        for(std::size_t N=0;N<MaximumTerrainMaterialTransitionViews;++N){
            auto Field=std::make_shared<SurfaceMaterialField>();Field->Palette={1};Field->Indices.assign(35u*35u*35u,0);
            Transitions->Views.push_back({{TerrainMaterialFieldMode::VolumeV1,{35,35,35},{double(N)*32,0,0},1},Field});
            Transitions->Layout.Widths[N]=.25;
        }
        Mesh->MaterialTransitions=Transitions;
        Require(IsSurfaceMaterialTransitionsValid(*Transitions,1),"late-child budget control has invalid finite material fields");
        const auto Packed=Take(PackVisualMesh(*Mesh,MaximumPackedTransitionVisualMeshBytes));
        const auto PackedAgain=Take(PackVisualMesh(*Mesh,MaximumPackedTransitionVisualMeshBytes));
        Require(Packed!=PackedAgain&&Packed->Bytes==PackedAgain->Bytes,"batch control lacks independent exact immutable packed outputs");
        const auto Decoded=Take(UnpackVisualMesh(*Packed));
        Require(Decoded->Vertices==Mesh->Vertices&&Decoded->Indices==Mesh->Indices&&AreSurfaceMaterialFieldsEqual(*Decoded,*Mesh),
            "batch scratch control changed geometry or material identities");
        VisualPayloadAccounting Live;Live.Retain(std::shared_ptr<const SurfaceMesh>(Mesh));
        const auto Required=Live.Bytes()+65536+GetVisualMeshCodecPackWorkBytes(*Mesh);
        SourceVisualBuildBatchBudget Budget{StandardSourceVisualWorkBytes};
        Require(Required<=Budget.Remaining(),"eight-view child does not fit the unchanged fresh source-work reservation");
        const auto First=GetPackedVisualMeshBytes(*Packed),Second=GetPackedVisualMeshBytes(*PackedAgain);
        Require(Budget.Retain(First)&&Budget.Retain(Second)&&Budget.Retained==First+Second&&
            Required>Budget.Remaining(),"real retained packed outputs did not require a later child to defer its scratch");
        const auto Before=Budget.Remaining();Require(!Budget.Retain(Before+1)&&Budget.Remaining()==Before,
            "rejected batch output changed its byte reservation");
        SourceVisualBuildBatchBudget Fresh{StandardSourceVisualWorkBytes};
        Require(Required<=Fresh.Remaining(),"deferred child cannot retry the same exact work under a fresh unchanged reservation");
        SourceVisualBuildBatchBudget Corrupt{1,2};Require(!Corrupt.Remaining()&&!Corrupt.Retain(0),"batch subtraction wrapped on an invalid retained count");
        // One common completion witness is deliberately conservative: an early
        // child cannot authorize admission of a batch finishing at/after its
        // deadline. Delayed Main collection of a timely batch remains valid.
        using Clock=SourceVisualWorkCompletion::Clock;const auto Zero=Clock::time_point{},Deadline=Zero+30s;
        SourceVisualWorkCompletion Timely,Late;Timely.Finish(Deadline-1ns);Late.Finish(Deadline);
        Require(!Timely.Expired(Deadline,Zero+65s)&&Late.Expired(Deadline,Zero+65s),"batch common deadline used collection age or admitted a late tail");
        std::cout<<"[Terrain:ExteriorBatchBudget] Packed="<<First<<'+'<<Second<<" NextWork="<<Required<<" Remaining="<<Before
            <<" Fresh="<<Fresh.Remaining()<<" exact-output/defer/overflow/common-deadline PASS\n";
    }
    void ExteriorHeightBuildBatches(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"batch controls require the existing immediate bounded work trace");
        ExteriorHeightBuildBatchBudget();auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false,false,nullptr,false,1); // queued observer exit, then complete exact recovery/paint/retire
        ExteriorHeightMixedPublication(false,false,nullptr,false,2); // queued explicit mode retirement/drain
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"batch trace dropped required evidence");
        std::size_t Multi{},Held{},Collected{},FourCollected{},BuiltSinceCollection{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"joined batch trace contains an incomplete record");
            const auto Name=std::string_view(E.Name);
            if(Name=="SourceExteriorBuildBatch"){Require(E.Related>=1&&E.Related<=4&&E.Units<=StandardSourceVisualWorkBytes,"actual batch widened child count or source work reservation");Multi+=E.Related>1;}
            if(Name=="SourceExteriorInterfaceBuilt")++BuiltSinceCollection;
            if(Name=="SourceExteriorBuildCollect"){Require(E.Related>=1&&E.Related<=4&&BuiltSinceCollection<=E.Related,"Main batch collection exceeded its captured child count");
                FourCollected+=BuiltSinceCollection==4;BuiltSinceCollection=0;++Collected;}
            Held+=Name=="TestExteriorBatchHeld";
        }
        Require(Multi&&Collected&&FourCollected&&Held==2&&!BuiltSinceCollection,"actual batch controls lacked four accepted children, bounded collections or both held lifecycle cases");
        std::cout<<"[Terrain:ExteriorBatch] actual multi-target jobs="<<Multi<<" collections="<<Collected<<" four-child-collections="<<FourCollected<<" observer-recovery/mode-retirement PASS\n";
#else
        throw std::runtime_error("actual Build batch observation requires the existing optional work-trace build");
#endif
    }
    void ExteriorHeightBuildOrdering(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"build-order control requires existing GARGANTUAN_TERRAIN_TRACE_FILE with immediate bounded recording");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        std::map<std::uint64_t,std::pair<double,ExteriorHeightKey>>Expected;
        // The fixture joins its native owners on return. No recorder entries
        // are read while those workers can still be appending them.
        ExteriorHeightMixedPublication(false,false,&Expected);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size()&&!Expected.empty(),"build-order trace dropped required evidence");
        for(auto N=Begin;N<End;++N)Require(Trace.Records[N].Name,"incomplete joined build-order record");
        std::optional<std::pair<double,ExteriorHeightKey>>Previous;std::size_t PreviousRecord{};
        std::size_t StableComparisons{},ErrorComparisons{},EligibilityChanges{};std::set<std::uint64_t>Seen;
        std::set<std::pair<std::uint64_t,std::uint64_t>>Versions,Local;std::set<double>Errors;std::size_t FullBuilds{};
        for(auto N=Begin;N<End;++N)if(std::string_view(Trace.Records[N].Name)=="SourceExteriorLocalBuildQueued")
            Local.emplace(Trace.Records[N].Id,Trace.Records[N].Related);
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"joined order trace contains an incomplete record");if(std::string_view(E.Name)!="SourceExteriorInterfaceBuilt")continue;
            const auto At=Expected.find(E.Id);if(At==Expected.end())continue;
            Require(Versions.emplace(E.Id,E.Related).second,"ordered fixed-input cohort rebuilt the same immutable Plan version");
            Seen.insert(E.Id);Errors.insert(At->second.first);
            // Eligibility changes when numerical/Plan/cohort inputs change.
            // Preserve ordering across every unchanged interval (including
            // within a batch), rather than comparing different ready sets.
            if(Local.contains({E.Id,E.Related}))continue;
            const bool EligibilityChanged=Previous&&std::ranges::any_of(std::span(Trace.Records).subspan(PreviousRecord+1,N-PreviousRecord-1),[&](const auto&V){
                const std::string_view Name(V.Name);
                if(Name=="SourceExteriorInterfacePlanned"){
                    const auto Peer=Expected.find(V.Id);if(Peer==Expected.end())return false;
                    const auto&A=At->second.second;const auto&B=Peer->second.second;
                    return SourceVisualHeightTouches({A.X,0,A.Z,A.Level},{B.X,0,B.Z,B.Level});
                }
                return Name=="SourceExteriorInterfaceFallback"||
                    Name=="SourceExteriorTopCandidateRefine"||Name=="SourceExteriorCoplanarExpansion"||
                    Name=="SourceHierarchyTransitionRefinement"||Name=="SourceHierarchyRegionalInvalidation"||
                    Name=="SourceHierarchyPublicationCommitted";
            });
            if(Previous&&!EligibilityChanged){
                Require(Previous->first>=At->second.first&&(Previous->first!=At->second.first||Previous->second<At->second.second),
                    "actual eligible native build order deferred a higher-error candidate or changed equal-error key order");
                ++StableComparisons;ErrorComparisons+=Previous->first!=At->second.first;
            }
            EligibilityChanges+=EligibilityChanged;Previous=At->second;PreviousRecord=N;++FullBuilds;
        }
        Require(Errors.size()>1&&FullBuilds&&ErrorComparisons&&StableComparisons>ErrorComparisons&&Seen.size()==Expected.size(),"actual order control lacked mixed errors, stable error/key comparisons or complete accepted Build observation");
        std::cout<<"[Terrain:ExteriorOrder] actual complete mixed cohort "<<Seen.size()<<" targets/"<<Versions.size()<<" immutable Builds; "
            <<StableComparisons<<" stable comparisons ("<<ErrorComparisons<<" different errors)/"<<EligibilityChanges<<" changed windows; error-first/stable-equal-key/retirement PASS\n";
#else
        throw std::runtime_error("actual build-order observation requires the existing optional work-trace build");
#endif
    }
    void ExteriorHeightEarlyPlanning(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"early-plan control requires existing immediate bounded work trace");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        // Same numerical inputs, actual exact interfaces, source/collision,
        // disjoint edit reuse, withdrawal recovery and retirement assertions
        // as the ordinary complete fixture; only one source result is delayed.
        ExteriorHeightMixedPublication(false,false,nullptr,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);
        Require(End<=Trace.Records.size(),"early-plan trace dropped required evidence");
        std::uint64_t Held{},Released{},FirstPlan{};std::size_t Planned{},Built{},Rejected{},Published{},EmptyNeighborBuilds{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"joined early-plan trace has an incomplete record");
            if(std::string_view(E.Name)=="TestExteriorUnrelatedHeld")Held=E.Start;
            if(std::string_view(E.Name)=="TestExteriorUnrelatedRelease")Released=E.Start;
            if(std::string_view(E.Name)=="SourceExteriorInterfacePlan"&&(!FirstPlan||E.Start<FirstPlan))FirstPlan=E.Start;}
        Require(Held&&Released>Held,"early-plan control lacks the bounded held interval");
        Require(FirstPlan>Held,"the unrelated hold did not precede the first actual interface Plan");
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];
            EmptyNeighborBuilds+=E.Start>Released&&std::string_view(E.Name)=="SourceExteriorHeightMesh"&&E.X==-3&&E.Y==0&&E.Z==-3&&E.Related==0;
            if(E.Start<=Held||E.Start>=Released)continue;
            Planned+=std::string_view(E.Name)=="SourceExteriorInterfacePlanned";
            Built+=std::string_view(E.Name)=="SourceExteriorHeightMesh";
            Published+=std::string_view(E.Name)=="SourceHierarchyPublicationCommitted"&&!E.Related;
            Rejected+=std::string_view(E.Name)=="SourceExteriorInterfaceFallback";}
        Require(Planned&&!Rejected&&!Published,"unrelated acquisition blocked every Plan, rejected unknown input, or published an incomplete mixed cohort");
        Require(EmptyNeighborBuilds,"the formerly looping empty-neighbor target never progressed to an actual mesh build");
        std::cout<<"[Terrain:ExteriorEarlyPlan] "<<Planned<<" plans/"<<Built<<" CPU builds while unrelated input unknown; zero early complete publication; exact final mixed/lifecycle PASS\n";
#else
        throw std::runtime_error("actual early-plan observation requires the existing optional work-trace build");
#endif
    }
#if defined(GARGANTUAN_WORK_TRACE)
    struct ExteriorPlannedBuildObservation{
        const trace::Entry*Version{},*Build{},*Mesh{},*Planned{},*Built{},*Installed{};
    };
    std::vector<ExteriorPlannedBuildObservation>ExteriorPlannedBuildObservations(std::size_t Begin,std::size_t End){
        auto&Trace=trace::Owner();std::vector<ExteriorPlannedBuildObservation>Result;auto CaseBegin=Begin;
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete coalesced trace record");const auto Name=std::string_view(E.Name);
            if(Name=="TestExteriorFrontierCase")CaseBegin=N;
            if(Name!="SourceExteriorPlannedBuildInstalled")continue;
            ExteriorPlannedBuildObservation O;O.Installed=&E;
            const auto Same=[&](const auto&V){return V.Id==E.Id&&V.X==E.X&&V.Y==E.Y&&V.Z==E.Z;};
            for(auto M=CaseBegin;M<N;++M){const auto&V=Trace.Records[M];const auto Kind=std::string_view(V.Name);if(!Same(V))continue;
                if(Kind=="SourceExteriorPlannedBuild"&&V.Related==E.Related&&V.Start+V.Elapsed<=E.Start)O.Build=&V;
                if(Kind=="SourceExteriorPlanVersion"&&V.Related==E.Related)O.Version=&V;
                if(Kind=="SourceExteriorInterfacePlanned"&&V.Related==E.Related)O.Planned=&V;
                if(Kind=="SourceExteriorInterfaceBuilt"&&V.Related==E.Related)O.Built=&V;
            }
            Require(O.Build&&O.Version&&O.Planned&&O.Built&&O.Version->Start<=O.Build->Start&&
                O.Build->Start+O.Build->Elapsed<=O.Planned->Start&&O.Planned->Start<=O.Built->Start&&O.Built->Start<=E.Start,
                "coalesced output lacks exact worker Plan/build to Main Plan/build acceptance order");
            bool Planned{};
            for(auto M=CaseBegin;M<N;++M){const auto&V=Trace.Records[M];if(!Same(V))continue;const auto Kind=std::string_view(V.Name);
                if(Kind=="SourceExteriorInterfacePlan"&&V.Start<=O.Version->Start&&
                    O.Version->Start<=V.Start+V.Elapsed&&V.Start+V.Elapsed<=O.Build->Start)Planned=true;
                if(Kind=="SourceExteriorHeightMesh"&&V.Start>=O.Build->Start&&
                    V.Start+V.Elapsed<=O.Build->Start+O.Build->Elapsed)O.Mesh=&V;
            }
            Require(Planned&&O.Mesh&&O.Mesh->Related==O.Version->Units,
                "coalesced accepted version lacks its actual target Plan and completed mesh");
            Result.push_back(O);
        }
        return Result;
    }
#endif
    void ExteriorHeightReadPlanning(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"height read-envelope control requires immediate bounded work trace");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"height read-envelope trace dropped evidence");
        std::uint64_t Held{},Released{},Generation{};ExteriorHeightKey Key;
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];
            if(std::string_view(E.Name)=="TestExteriorHeightHeld"){Held=E.Start;Generation=E.Id;Key={E.X,E.Z,std::uint8_t(E.Related)};}
            if(std::string_view(E.Name)=="TestExteriorHeightRelease"){Require(E.Id==Generation,"held generation changed");Released=E.Start;}}
        Require(Held&&Released>Held,"height read-envelope control lacks held generation interval");
        std::size_t Plans{},Builds{},Accepted{},Rejects{},Published{};
        const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"mixed-height-v2",-608,-608,608,608,0,48,.25,.125,0,1,{}};
        const auto Coalesced=ExteriorPlannedBuildObservations(Begin,End);
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];if(E.Start<=Held||E.Start>=Released)continue;
            const auto Name=std::string_view(E.Name);
            Published+=Name=="SourceHierarchyPublicationCommitted"&&!E.Related;
            Rejects+=Name=="SourceExteriorInterfaceFallback";
            if(Name=="SourceExteriorHeightMesh"||Name=="SourceExteriorInterfaceBuilt"){
                if(Name=="SourceExteriorHeightMesh"){
                    const trace::Entry*Attempt{};
                    for(auto M=Begin;M<End;++M){const auto&V=Trace.Records[M];if(std::string_view(V.Name)=="SourceExteriorPlannedBuild"&&
                        V.Id==E.Id&&V.X==E.X&&V.Y==E.Y&&V.Z==E.Z&&V.Start<=E.Start&&E.Start+E.Elapsed<=V.Start+V.Elapsed)Attempt=&V;}
                    if(Attempt){
                        const trace::Entry*Version{};
                        for(auto M=Begin;M<End;++M){const auto&V=Trace.Records[M];if(std::string_view(V.Name)=="SourceExteriorPlanVersion"&&
                            V.Id==E.Id&&V.Related==Attempt->Related&&V.X==E.X&&V.Y==E.Y&&V.Z==E.Z&&V.Start<=Attempt->Start)Version=&V;}
                        Require(Version&&Version->Units==E.Related&&Version->Start>Held&&Attempt->Start>Held&&!ExteriorHeightReadPotential(D,{},
                            {E.X,E.Z,std::uint8_t(E.Related)},0,Key),"coalesced CPU attempt consumed a held required numerical peer");
                        ++Builds;continue;
                    }
                }
                const auto Combined=std::ranges::find_if(Coalesced,[&](const auto&O){return O.Mesh==&E||O.Built==&E;});
                if(Combined!=Coalesced.end()){
                    Require(Combined->Version->Start>Held&&!ExteriorHeightReadPotential(D,{},
                        {E.X,E.Z,std::uint8_t(Combined->Version->Units)},0,Key),
                        "coalesced CPU work consumed its held required numerical peer");
                    if(Name=="SourceExteriorInterfaceBuilt")++Accepted;else ++Builds;
                    continue;
                }
                const trace::Entry*Queue{};
                for(auto M=Begin;M<End;++M){const auto&V=Trace.Records[M];
                    if(std::string_view(V.Name)=="SourceExteriorLocalBuildQueued"&&V.Id==E.Id&&V.X==E.X&&V.Y==E.Y&&V.Z==E.Z&&
                        V.Start>Held&&V.Start<E.Start&&(!Queue||V.Start>Queue->Start))Queue=&V;}
                const bool Provisional=Queue&&std::any_of(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){return
                    std::string_view(V.Name)=="SourceExteriorFrontierProvisionalBuild"&&V.Id==E.Id&&V.Related==Queue->Related&&
                    V.X==E.X&&V.Y==E.Y&&V.Z==E.Z&&V.Start>=Queue->Start&&V.Start<E.Start;});
                Require(Queue&&(Provisional?Queue->Units==0:Queue->Units>0),"early Build lacks its actual owned singleton or pinned touching-peer scope");
                const auto Plan=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                    return std::string_view(V.Name)=="SourceExteriorInterfacePlanned"&&V.Id==E.Id&&V.X==E.X&&V.Y==E.Y&&V.Z==E.Z&&
                        V.Related==Queue->Related&&V.Start<Queue->Start;});
                Require(Plan!=Trace.Records.begin()+End,"local Build does not match actual accepted immutable Plan version");
                const auto Start=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                    return std::string_view(V.Name)=="SourceExteriorInterfacePlan"&&V.Id==E.Id&&V.Start<Plan->Start;});
                Require(Start!=Trace.Records.begin()+End&&!ExteriorHeightReadPotential(D,{}, {E.X,E.Z,std::uint8_t(Start->Related)},0,Key),
                    "early Build consumed the held required numerical peer");
                if(Name=="SourceExteriorInterfaceBuilt"){Require(E.Related==Queue->Related,"local Build installed against a different Plan version");++Accepted;}
                else ++Builds;
            }
            if(std::string_view(E.Name)!="SourceExteriorInterfacePlanned")continue;
            const auto At=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                return std::string_view(V.Name)=="SourceExteriorInterfacePlan"&&V.Id==E.Id&&V.Start>=Held&&V.Start<=E.Start;});
            if(At==Trace.Records.begin()+End)continue; // pre-hold work is not an early-intake witness
            Require(!ExteriorHeightReadPotential(D,{}, {E.X,E.Z,std::uint8_t(At->Related)},0,Key),"held numerical peer was required by completed Plan");++Plans;
        }
        Require(Plans&&Builds&&Accepted&&!Rejects&&!Published,"local closure did not overlap actual CPU Builds, rejected unknown input, or published an incomplete cohort");
        std::cout<<"[Terrain:ExteriorHeightReads] "<<Plans<<" Plans/"<<Builds<<" CPU Builds/"<<Accepted<<" exact-version installs during held unrelated height; zero early complete publication/fallback; complete mixed lifecycle retained\n";
#else
        throw std::runtime_error("height read-envelope controls require optional work tracing");
#endif
    }
    void ExteriorPlannedCancellationControls(bool ObserverOnly=false){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"combined cancellation controls require immediate bounded tracing");
        auto&Trace=trace::Owner();
        for(unsigned Control=3;Control<=(ObserverOnly?3u:5u);++Control){
            const auto Begin=Trace.Used.load(std::memory_order_acquire);
            ExteriorHeightMixedPublication(false,false,nullptr,false,Control,nullptr,true,false,false,true,false,true);
            const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"combined cancellation dropped evidence");
            const trace::Entry*Gate{},*Held{},*Revoked{},*Drained{},*Queued{};
            for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete combined cancellation record");const auto Name=std::string_view(E.Name);
                if(Name=="TestExteriorPlannedHeld"){Require(!Held&&E.Units==Control,"wrong/duplicate combined cancellation stimulus");Held=&E;}
                if(Name=="TestExteriorPlannedGateStarted"&&!Held)Gate=&E;
                if(Name=="TestExteriorPlannedRevoked")Revoked=&E;
                if(Name=="TestExteriorPlannedDrained")Drained=&E;
            }
            Require(Gate&&Held&&Revoked&&Drained&&Gate->Start<Held->Start&&Held->Start<Revoked->Start&&Revoked->Start<Drained->Start,
                "combined work lacks actual worker gates and revoke/drain sequence");
            if(Control<5){
                const auto Clear=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&E){return
                    std::string_view(E.Name)=="SourceExteriorClear"&&Held->Start<E.Start&&E.Start<Revoked->Start&&
                    (E.Units&(std::uint64_t(1)<<(8+5)));}); // original Active owner was still present BEFORE mutation
                Require(Clear!=Trace.Records.begin()+End,"observer/mode cancellation lacked a pre-mutation Clear diagnostic");
                if(Control==3)Require((Clear->Units&(std::uint64_t(1)<<(8+7)))&&
                    (Clear->Units&255)!=unsigned(ExteriorObserverStatus::Exterior),"observer exit logged stale/default exterior status");
                if(Control==4)Require(Clear->Id==18&&!(Clear->Units&(std::uint64_t(1)<<(8+7))),
                    "policy reset fabricated a fresh observer proof");
            }
            for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];if(std::string_view(E.Name)=="SourceExteriorPlanQueued"&&
                E.Start>Gate->Start&&E.Start<Held->Start){Require(!Queued,"held step queued multiple combined owners");Queued=&E;}}
            Require(Queued,"combined cancellation did not hold a real queued Plan/build owner");
            for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
                if(E.Id!=Queued->Id||E.Related!=Queued->Related)continue;
                if(E.Start>=Held->Start&&E.Start<=Drained->Start)Require(Name!="SourceExteriorInterfacePlanned"&&
                    Name!="SourceExteriorPlannedBuildInstalled"&&Name!="SourceExteriorInterfaceBuilt",
                    "revoked combined worker installed its stale Plan or derivative");
            }
        }
        std::cout<<"[Terrain:PlannedBuildCancel] exact queued combined owner/revoke/pins/stale denial/drain/recovery PASS\n";
#else
        throw std::runtime_error("combined cancellation controls require bounded work tracing");
#endif
    }
    void ExteriorCanonicalBaseOverride(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"Base override control requires immediate bounded tracing");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,false,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"Base override evidence dropped");
        auto Start=End,Finish=End;std::size_t Prepared{},Published{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"Base override trace incomplete");const auto Name=std::string_view(E.Name);
            if(Name=="TestCanonicalBaseOverrideBegin")Start=N;if(Name=="TestCanonicalBaseOverrideEnd")Finish=N;}
        Require(Start<Finish&&Finish<End,"Base override phase absent");
        for(auto N=Start;N<End;++N){const auto&E=Trace.Records[N];if(std::string_view(E.Name)!="SourceExteriorBaseOverrideInvalidated")continue;
            const ChunkKey Override{-2,100,0};Require(ExteriorReadsOverride({E.X,E.Z,0},Override)&&
                !VisualReadsOverride({E.X,E.Y,E.Z,0},Override),"Base override control did not isolate whole-column from 3D closure");
            Prepared+=E.Id==0&&N<Finish;Published+=E.Id==1;
        }
        Require(Prepared,"far-Y read did not exercise actual prepared Base absence guard");
        std::cout<<"[Terrain:CanonicalBaseOverride] Prepared="<<Prepared<<" PublishedObserved="<<Published<<" actual full-scene/gated draw identity/far-Y prepared invalidation PASS\n";
#else
        throw std::runtime_error("Base override control requires work tracing");
#endif
    }
    void ExteriorRetiredHeightReentry(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"retired height reentry requires immediate bounded tracing");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"height reentry dropped evidence");
        Require(std::all_of(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[](const auto&V){return V.Name!=nullptr;}),"height reentry has an incomplete trace record");
        auto Start=End,Finish=End;for(auto N=Begin;N<End;++N){const auto Name=std::string_view(Trace.Records[N].Name);
            if(Name=="TestHeightReentryStart")Start=N;if(Name=="TestHeightReentryEnd")Finish=N;}
        Require(Start<Finish&&Finish<End,"height reentry lacks its bounded native phase");std::size_t Proven{};
        for(auto N=Start;N<Finish;++N){const auto&E=Trace.Records[N];if(std::string_view(E.Name)!="SourceExteriorHeightReentry")continue;
            const auto Same=[&](const auto&V){return V.X==E.X&&V.Y==E.Y&&V.Z==E.Z;};
            if(!std::any_of(Trace.Records.begin()+Start,Trace.Records.begin()+N,[&](const auto&V){return
                std::string_view(V.Name)=="TestHeightReentryRetained"&&Same(V)&&V.Id==E.Id&&V.Related==E.Units;}))continue;
            Require(E.Related!=E.Id&&std::any_of(Trace.Records.begin()+N,Trace.Records.begin()+Finish,[&](const auto&V){return
                std::string_view(V.Name)=="TestHeightReentryClaim"&&Same(V)&&V.Id==E.Related&&V.Related==E.Id;}),"retired old draw lacks fresh claim and stale-token denial");
            Require(std::any_of(Trace.Records.begin()+N,Trace.Records.begin()+Finish,[&](const auto&V){return
                std::string_view(V.Name)=="SourceHierarchyCompletionAccepted"&&Same(V)&&V.Id==E.Related&&V.Units==ExteriorHeightFrameBytes;}),"height reentry lacks accepted full source frame");
            Require(std::any_of(Trace.Records.begin()+N,Trace.Records.begin()+Finish,[&](const auto&V){return
                std::string_view(V.Name)=="SourceExteriorPrepare"&&Same(V)&&V.Id==E.Related&&V.Elapsed>0;}),"height reentry skipped full native cache preparation");
            bool Built=false;for(auto M=N;M<Finish;++M){const auto&P=Trace.Records[M];if(std::string_view(P.Name)!="SourceExteriorInterfacePlanned"||!Same(P)||P.Id!=E.Related)continue;
                Built|=std::any_of(Trace.Records.begin()+M,Trace.Records.begin()+Finish,[&](const auto&V){return
                    std::string_view(V.Name)=="SourceExteriorInterfaceBuilt"&&Same(V)&&V.Id==P.Id&&V.Related==P.Related;});}
            Require(Built,"restored height did not reach an exact accepted Plan/build");++Proven;
        }
        Require(Proven,"demand cycle never retired and restored an actual old height cache");
        std::cout<<"[Terrain:HeightReentry] Proven="<<Proven<<" old draw/fresh claim/stale token/full cache/exact PlanBuild/full mixed recovery PASS\n";
#else
        throw std::runtime_error("retired height reentry requires optional work tracing");
#endif
    }
    void ExteriorPairDecisionObservations(std::size_t Begin,std::size_t End){
#if defined(GARGANTUAN_WORK_TRACE)
        auto&Trace=trace::Owner();Require(End<=Trace.Records.size(),"retained pair decision trace overflow");
        const auto*Memo=std::getenv("GARGANTUAN_TERRAIN_RETAINED_PROOF_QUERY");
        const bool CollectionMemo=Memo&&std::string_view(Memo)=="Enabled";
        std::size_t Dispatches{},Installed{},AllowedPairs{};auto CaseBegin=Begin;
        for(auto N=Begin;N<End;++N){const auto&D=Trace.Records[N];Require(D.Name,"retained pair decision trace incomplete");
            if(std::string_view(D.Name)=="TestExteriorFrontierCase"){CaseBegin=N;continue;}
            if(std::string_view(D.Name)!="SourceExteriorRetainedProofDecision"||D.Units!=1)continue;
            auto CaseEnd=End;for(auto M=N+1;M<End;++M)if(std::string_view(Trace.Records[M].Name)=="TestExteriorFrontierCase"){CaseEnd=M;break;}
            const auto Same=[&](const trace::Entry&E){return E.Id==D.Id&&E.Related==D.Related&&E.X==D.X&&E.Y==D.Y&&E.Z==D.Z;};
            const auto Inside=[&](const trace::Entry&E){return E.Thread==D.Thread&&D.Start<=E.Start&&E.Start<=D.Start+D.Elapsed;};
            const trace::Entry*Queued{},*Released{};std::size_t Supports{},Borrowed{},FreshInside{};
            for(auto M=CaseBegin;M<CaseEnd;++M){const auto&E=Trace.Records[M];Require(E.Name,"retained pair decision record incomplete");if(!Inside(E))continue;
                const auto Name=std::string_view(E.Name);
                if(Name=="SourceExteriorFrontierWorklist")++Supports;
                if(!Same(E))continue;
                if(Name=="SourceExteriorRetainedProofQueued"&&E.Units==1)Queued=&E;
                if(Name=="SourceExteriorRetainedDecisionReleased"&&E.Units==1)Released=&E;
                if(Name=="SourceExteriorRetainedRoleDecision"){Borrowed+=E.Units==1;FreshInside+=E.Units==0;}
            }
            if(!Queued)continue; // denied preparation is not positive execution
            Require(Supports==1&&Borrowed==1&&!FreshInside&&Released&&Released->Start<Queued->Start,
                "actual frontier Pair dispatch rebuilt support, lacked borrowed roles, or retained its query through queue");
            ++Dispatches;
            auto AttemptEnd=std::numeric_limits<std::uint64_t>::max();
            for(auto M=N+1;M<CaseEnd;++M){const auto&E=Trace.Records[M];if(
                std::string_view(E.Name)=="SourceExteriorRetainedProofDecision"&&Same(E)&&E.Thread==D.Thread&&E.Start>D.Start)
                AttemptEnd=std::min(AttemptEnd,E.Start);}
            const trace::Entry*Worker{};
            for(auto M=CaseBegin;M<CaseEnd;++M){const auto&E=Trace.Records[M];
                if(std::string_view(E.Name)=="SourceExteriorRetainedProof"&&Same(E)&&E.Thread!=D.Thread&&
                    E.Start>=D.Start&&E.Start<AttemptEnd&&(!Worker||E.Start<Worker->Start))Worker=&E;
            }
            Require(Worker,"actual retained pair queue never reached its native worker");
            const trace::Entry*Accept{};
            for(auto M=CaseBegin;M<CaseEnd;++M){const auto&E=Trace.Records[M];
                if(std::string_view(E.Name)=="SourceExteriorRetainedProofInstalled"&&Same(E)&&E.Thread==D.Thread&&
                    E.Start>=Worker->Start+Worker->Elapsed&&E.Start<AttemptEnd&&(!Accept||E.Start<Accept->Start))Accept=&E;
            }
            if(!Accept)continue; // stale/canceled work must not be credited
            const trace::Entry*Fresh{},*Collection{};
            if(CollectionMemo)for(auto M=CaseBegin;M<CaseEnd;++M){const auto&E=Trace.Records[M];
                if(std::string_view(E.Name)=="SourceExteriorRetainedCollectionDecision"&&Same(E)&&E.Thread==D.Thread&&E.Units==1&&
                    Worker->Start+Worker->Elapsed<=E.Start&&E.Start+E.Elapsed<=Accept->Start)Collection=&E;
            }
            for(auto M=CaseBegin;M<CaseEnd;++M){const auto&E=Trace.Records[M];
                if(std::string_view(E.Name)=="SourceExteriorRetainedRoleDecision"&&Same(E)&&E.Thread==D.Thread&&E.Units==unsigned(CollectionMemo)&&
                    Worker->Start+Worker->Elapsed<=E.Start&&E.Start+E.Elapsed<=Accept->Start&&
                    (!CollectionMemo||(Collection&&Collection->Start<=E.Start&&E.Start+E.Elapsed<=Collection->Start+Collection->Elapsed)))Fresh=&E;
                if(std::string_view(E.Name)=="SourceExteriorRetainedPair"&&E.Thread==Worker->Thread&&E.Units==1&&
                    Worker->Start<=E.Start&&E.Start<=Worker->Start+Worker->Elapsed)++AllowedPairs;
            }
            Require(Fresh&&(!CollectionMemo||Collection),"accepted retained Pair reused dispatch roles instead of a new collection decision");++Installed;
        }
        Require(Dispatches&&Installed&&AllowedPairs,"strong fixture did not exercise an actual borrowed frontier Pair and fresh native acceptance");
        std::cout<<"[Terrain:RetainedPairDecision] Dispatches="<<Dispatches<<" Installed="<<Installed
            <<" CompatiblePairs="<<AllowedPairs<<" support-once/borrowed-dispatch/fresh-collection PASS\n";
#else
        (void)Begin;(void)End;throw std::runtime_error("retained pair observation requires bounded work tracing");
#endif
    }
    void ExteriorCoherentFrontiers(bool RequireCoalesced=false){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"coherent frontier controls require immediate bounded tracing");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        // The existing renderer observations require a second actual addition
        // with unchanged retained IDs while an unrelated numeric input is held.
        // Their original full mixed contour/material/edit/retirement gates run
        // after release. The separate queued-publication case checks real
        // reservation ownership, observer cancellation, stale denial and drain.
        trace::Event("TestExteriorFrontierCase",1);
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,true,true,false,true);
        trace::Event("TestExteriorFrontierCase",2);
        ExteriorHeightMixedPublication(false,false,nullptr,true,0,nullptr,false,true,false,true,true);
        trace::Event("TestExteriorFrontierCase",3);
        ExteriorHeightMixedPublication(true);
        trace::Event("TestExteriorFrontierCase",4);
        ExteriorHeightMixedPublication(false,false,nullptr,false,6,nullptr,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);
        Require(End<=Trace.Records.size(),"coherent frontier trace dropped evidence");
        const auto Coalesced=ExteriorPlannedBuildObservations(Begin,End);
        std::size_t Partial{},Mixed{},Provisional{},Installed{},Held{},Drained{},OwnInstalls{};std::uint64_t Hold{},Release{},VolumeHold{},VolumeRelease{};
        std::optional<ExteriorHeightKey>HeldHeight;std::uint64_t HeldGeneration{};auto FirstCaseEnd=End;
        auto CaseBegin=Begin;
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete coherent frontier trace");const auto Name=std::string_view(E.Name);
            if(Name=="TestExteriorFrontierCase"){CaseBegin=N;if(E.Id==2)FirstCaseEnd=N;}
            if(Name=="TestExteriorHeightHeld"&&!Hold){Hold=E.Start;HeldGeneration=E.Id;HeldHeight=ExteriorHeightKey{E.X,E.Z,std::uint8_t(E.Related)};}
            if(Name=="TestExteriorHeightRelease"&&!Release)Release=E.Start;
            if(Name=="TestExteriorUnrelatedHeld"&&!VolumeHold)VolumeHold=E.Start;
            if(Name=="TestExteriorUnrelatedRelease"&&!VolumeRelease)VolumeRelease=E.Start;
            if(Name=="SourceHierarchyPublicationCommitted"&&E.Related==2)++Partial;
            Mixed+=Name=="SourceExteriorFrontierShape"&&E.Id&&E.Related;
            Provisional+=Name=="SourceExteriorFrontierProvisionalBuild";
            if(Name=="SourceExteriorFrontierBuildInstalled"){
                auto Dispatch=Trace.Records.begin()+N;
                for(auto M=CaseBegin;M<N;++M){const auto&D=Trace.Records[M];if(
                    std::string_view(D.Name)=="SourceExteriorFrontierProvisionalBuild"&&D.Id==E.Id&&D.Related==E.Related&&
                    D.X==E.X&&D.Y==E.Y&&D.Z==E.Z&&D.Start<E.Start)Dispatch=Trace.Records.begin()+M;}
                Require(Dispatch!=Trace.Records.begin()+N,"provisional install lacks exact owned worker dispatch");
                Require(std::any_of(Trace.Records.begin()+CaseBegin,Trace.Records.begin()+N,[&](const auto&M){return
                    std::string_view(M.Name)=="SourceExteriorHeightMesh"&&M.Id==E.Id&&M.X==E.X&&M.Y==E.Y&&M.Z==E.Z&&
                    M.Start>=Dispatch->Start&&M.Start+M.Elapsed<=E.Start;}),"provisional install precedes actual exact target mesh completion");
                Require(std::any_of(Trace.Records.begin()+CaseBegin,Dispatch,[&](const auto&P){return
                    std::string_view(P.Name)=="SourceExteriorInterfacePlanned"&&P.Id==E.Id&&P.Related==E.Related&&
                    P.X==E.X&&P.Y==E.Y&&P.Z==E.Z;}),"provisional install lacks exact accepted Plan version in its own fixture lifetime");
                auto Queue=Dispatch;
                for(auto At=Trace.Records.begin()+CaseBegin;At!=Dispatch;++At)if(
                    std::string_view(At->Name)=="SourceExteriorLocalBuildQueued"&&At->Id==E.Id&&At->Related==E.Related&&
                    At->X==E.X&&At->Y==E.Y&&At->Z==E.Z)Queue=At;
                Require(Queue!=Dispatch,"provisional install lacks its latest exact owned queue");
                auto OwnBegin=Trace.Records.begin()+CaseBegin;
                for(auto At=OwnBegin;At!=Queue;++At)if(std::string_view(At->Name)=="SourceExteriorLocalBuildQueued"||
                    std::string_view(At->Name)=="SourceExteriorBuildBatch")OwnBegin=At+1;
                const auto Own=std::find_if(OwnBegin,Queue,[&](const auto&P){return
                    std::string_view(P.Name)=="SourceExteriorSeedReadyBuild"&&P.Id==E.Id&&P.Related==E.Related&&
                    P.X==E.X&&P.Y==E.Y&&P.Z==E.Z;});
                if(Own!=Queue&&Hold&&!Release&&Own->Start>Hold&&(Own->Units&256)){
                    const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"mixed-height-v2",-608,-608,608,608,0,48,.25,.125,0,1,{}};
                    Require(HeldHeight&&!ExteriorHeightReadPotential(D,{},
                        {Own->X,Own->Z,std::uint8_t(Own->Units&255)},0,*HeldHeight),
                        "own-input preparation accepted a target whose numerical height envelope was held");
                    ++OwnInstalls;
                }
                ++Installed;
            }
            Held+=Name=="TestExteriorAdditionHeld";Drained+=Name=="TestExteriorAdditionDrained";
        }
        Require(Hold&&Release>Hold&&VolumeHold&&VolumeRelease>VolumeHold&&Partial&&Mixed&&
            ((Provisional&&Installed)||!Coalesced.empty())&&Held==1&&Drained==1,
            "coherent mixed frontier lacks actual mixed publication/provisional work/queued cancellation witnesses");
        const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"mixed-height-v2",-608,-608,608,608,0,48,.25,.125,0,1,{}};
        std::size_t CombinedEarly{};
        for(const auto&O:Coalesced)if(O.Version->Start>Hold&&O.Installed->Start<Release){
            Require(!ExteriorHeightReadPotential(D,{},
                {O.Version->X,O.Version->Z,std::uint8_t(O.Version->Units)},0,*HeldHeight),
                "coalesced accepted Plan/build consumed its held required numerical peer");++CombinedEarly;
        }
        Require(OwnInstalls||CombinedEarly,"own-input preparation did not install before unrelated held source release");
        if(RequireCoalesced)Require(CombinedEarly,"coalesced preparation lacks exact early native execution");
        std::set<std::uint64_t>RequiredGenerations;
        for(auto N=Begin;N<FirstCaseEnd;++N){const auto&E=Trace.Records[N];
            if(std::string_view(E.Name)!="SourceExteriorPrepare"||E.Id==HeldGeneration||E.Start+E.Elapsed>=Release)continue;
            const ExteriorHeightKey K{E.X,E.Z,std::uint8_t(E.Related)};
            if(ExteriorHeightCoreContact(K,*HeldHeight)&&ExteriorHeightReadPotential(D,{},K,0,*HeldHeight))RequiredGenerations.insert(E.Id);
        }
        Require(!RequiredGenerations.empty(),"held own-input denial lacked a different actually decoded target");
        for(auto N=Begin;N<FirstCaseEnd;++N){const auto&E=Trace.Records[N];if(E.Start<=Hold||E.Start>=Release||!RequiredGenerations.contains(E.Id))continue;
            const auto Name=std::string_view(E.Name);
            Require(Name!="SourceExteriorSeedReadyBuild"&&Name!="SourceExteriorFrontierProvisionalBuild"&&
                Name!="SourceExteriorPlannedBuild"&&Name!="SourceExteriorHeightMesh"&&Name!="SourceExteriorInterfaceBuilt",
                "decoded target consumed its held required numerical input during own preparation");
        }
        Require(std::any_of(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&E){return
            std::string_view(E.Name)=="SourceHierarchyPublicationCommitted"&&E.Related==2&&E.Start>Hold&&E.Start<Release;}),
            "coherent frontier did not publish while unrelated numerical work was held");
        Require(std::any_of(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&E){return
            std::string_view(E.Name)=="SourceExteriorFrontierPresentedShape"&&E.Id&&E.Related&&E.Start>VolumeHold&&E.Start<VolumeRelease;}),
            "mixed height+volume frontier did not publish while unrelated volume input remained held");
        ExteriorPairDecisionObservations(Begin,End);
        std::cout<<"[Terrain:ExteriorFrontier] Partial="<<Partial<<" Mixed="<<Mixed<<" Provisional="<<Provisional
            <<" Installed="<<Installed<<" OwnInstalls="<<OwnInstalls<<" Coalesced="<<Coalesced.size()<<" CombinedEarly="<<CombinedEarly
            <<" actual retained draws/required input denial/exact mixed interfaces/full recovery/cancellation drain PASS\n";
#else
        throw std::runtime_error("coherent frontier controls require optional work tracing");
#endif
    }
    void ExteriorRootPlanService(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"root Plan service requires immediate bounded tracing");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        // Original required-input hold, actual root admission, exact mixed
        // contour/material/paint/query and retirement checks remain intact.
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,true,false,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);
        Require(End<=Trace.Records.size(),"root Plan service dropped owner evidence");
        std::size_t Turns{},Opportunities{},Ordinary{},Queued{},Installed{},Failed{},Cohorts{};
        bool Owed=true;std::uint64_t Epoch{},Held{},Released{},Admitted{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete joined root Plan trace");
            const auto Name=std::string_view(E.Name);
            if(Name=="TestExteriorHeightHeld")Held=E.Start;
            if(Name=="TestExteriorHeightRelease")Released=E.Start;
            if(Name=="TestExteriorRootAdmitted")Admitted=E.Start;
            if(Name=="SourceExteriorClear"){Owed=true;continue;}
            if(Name=="SourceExteriorRootPlanOrdinary"){++Ordinary;Owed=true;continue;}
            if(Name=="SourceExteriorRootPreparationTurn"){
                if(E.Related!=Epoch){Epoch=E.Related;Owed=true;}
                Require(Owed,"root preparation bypassed ordinary work opportunity");Owed=false;++Turns;continue;}
            if(Name=="SourceExteriorRootFrontierOpportunity"){
                Require(!Owed&&E.Related==Epoch,"frontier service lacks its shared current priority turn");++Cohorts;continue;}
            if(Name!="SourceExteriorRootPlanOpportunity")continue;
            Require(!Owed&&E.Related==Epoch,"root Plan service lacks its current priority turn");++Opportunities;
            const auto Result=std::find_if(Trace.Records.begin()+N+1,Trace.Records.begin()+End,[&](const auto&R){return
                std::string_view(R.Name)=="SourceExteriorRootPlanResult"&&R.Id==E.Id&&R.X==E.X&&R.Y==E.Y&&R.Z==E.Z;});
            Require(Result!=Trace.Records.begin()+End,"root Plan opportunity lacks bounded terminal result");
            if(!(Result->Units&1)){++Failed;continue;}
            ++Queued;Require(Result->Related,"root Plan queue lost exact version");
            Require(std::any_of(Trace.Records.begin()+N,Result,[&](const auto&Q){return
                std::string_view(Q.Name)=="SourceExteriorPlanQueued"&&Q.Id==E.Id&&Q.Related==Result->Related&&
                Q.X==E.X&&Q.Y==E.Y&&Q.Z==E.Z;}),"root Plan result was not queued by original owner");
            Installed+=std::any_of(Result,Trace.Records.begin()+End,[&](const auto&I){return
                std::string_view(I.Name)=="SourceExteriorInterfacePlanned"&&I.Id==E.Id&&I.Related==Result->Related&&
                I.X==E.X&&I.Y==E.Y&&I.Z==E.Z&&I.Start>Result->Start;});
        }
        Require(Turns&&Opportunities&&Ordinary&&Queued&&Installed,"root service never queued and installed an actual original Plan");
        Require(Held&&Admitted>Held&&Released>=Admitted,"root service lost actual root admission while second-ring input held");
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];if(E.Start<=Held||E.Start>=Released)continue;
            const auto Name=std::string_view(E.Name);
            Require(!(Name=="SourceHierarchyPublicationCommitted"&&!E.Related),"root service published incomplete full mixed cover");
            Require(!((Name=="SourceExteriorHeightRootAdded"||Name=="SourceExteriorHeightRootReplaced")&&E.X==-1&&E.Z==1&&E.Related==3),
                "root service published root lacking held required numerical input");}
        std::cout<<"[Terrain:RootPlanService] Turns="<<Turns<<" Opportunities="<<Opportunities<<" Ordinary="<<Ordinary
            <<" Queued="<<Queued<<" Installed="<<Installed<<" Unqueued="<<Failed<<" Cohorts="<<Cohorts<<" original held-input/exact mixed owner PASS\n";
#else
        throw std::runtime_error("root Plan service requires optional work tracing");
#endif
    }
    void ExteriorHeightRootScopedBuild(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"prospective root control requires immediate bounded tracing");
        const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"mixed-height-v2",-608,-608,608,608,0,48,.25,.125,0,1,{}};
        const ExteriorHeightKey Target{0,2,2},Outside{-1,2,2},HeldKey{-2,2,2},Root{0,1,3},BlockedRoot{-1,1,3};
        Require(!ExteriorHeightReadPotential(D,{},Target,0,HeldKey)&&ExteriorHeightReadPotential(D,{},Outside,0,HeldKey)&&
            Root.Contains(Target)&&!Root.Contains(Outside)&&BlockedRoot.Contains(HeldKey),
            "prospective root fixture is not a disjoint target/required second-ring peer stimulus");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        // Release only after actual immutable draws exactly cover the target
        // root. The unmodified complete mixed/paint/query/retirement assertions
        // then run; no live trace reading or extended product lifetime.
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,true,false,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"prospective root trace dropped evidence");
        for(auto N=Begin;N<End;++N)Require(Trace.Records[N].Name,"incomplete joined prospective root trace");
        std::uint64_t Held{},Released{},PeerGeneration{},TargetGeneration{},PlanVersion{},Admitted{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
            if(Name=="TestExteriorHeightHeld"){Require(E.X==HeldKey.X&&E.Z==HeldKey.Z&&E.Related==HeldKey.Level,"wrong second-ring source held");Held=E.Start;}
            if(Name=="TestExteriorHeightRelease")Released=E.Start;
            if(Name=="TestExteriorRootAdmitted"){Require(E.X==Root.X&&E.Z==Root.Z&&E.Related==Root.Level&&E.Units,"wrong actual target root admitted");Admitted=E.Start;}
        }
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];
            if(std::string_view(E.Name)=="SourceExteriorPrepare"&&E.X==Outside.X&&E.Z==Outside.Z&&E.Related==Outside.Level&&
                E.Start+E.Elapsed<Admitted)PeerGeneration=E.Id;
        }
        Require(Held&&Released>Held&&Admitted>Held&&Admitted<=Released&&PeerGeneration,"missing bounded second-ring/actual-root witness");
        std::size_t Installs{},Partial{},Premature{},PeerPlans{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];const auto Name=std::string_view(E.Name);
            PeerPlans+=Name=="SourceExteriorInterfacePlanned"&&E.Id==PeerGeneration&&E.Start<Released;
            if(E.Start<=Held||E.Start>=Released)continue;
            Premature+=Name=="SourceHierarchyPublicationCommitted"&&!E.Related;
            Require(!((Name=="SourceExteriorHeightRootAdded"||Name=="SourceExteriorHeightRootReplaced")&&
                E.X==BlockedRoot.X&&E.Z==BlockedRoot.Z&&E.Related==BlockedRoot.Level),
                "root with a held required numerical input published before that input existed");
            Partial+=(Name=="SourceExteriorHeightRootAdded"||Name=="SourceExteriorHeightRootReplaced")&&
                E.X==Root.X&&E.Z==Root.Z&&E.Related==Root.Level;
            if(Name!="SourceExteriorRootBuildScope"||E.X!=Root.X||E.Z!=Root.Z||E.Related!=Root.Level)continue;
            const trace::Entry*Dispatch{};
            for(auto M=Begin;M<End;++M){const auto&V=Trace.Records[M];
                if(std::string_view(V.Name)=="SourceExteriorReadyBuildPhase"&&(V.Units&8)&&V.Id==E.Id&&
                    V.X==Target.X&&V.Z==Target.Z&&V.Start<=E.Start&&(!Dispatch||V.Start>Dispatch->Start))Dispatch=&V;
            }
            if(!Dispatch)continue; // this root job may be another target
            const auto Installed=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                return std::string_view(V.Name)=="SourceExteriorInterfaceBuilt"&&V.Id==E.Id&&V.Related==E.Units&&
                    V.X==Target.X&&V.Z==Target.Z&&V.Start>E.Start&&V.Start<Admitted;});
            if(Installed==Trace.Records.begin()+End)continue;
            if(std::any_of(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                return std::string_view(V.Name)=="SourceExteriorReadyBuildPhase"&&V.Start>Dispatch->Start&&V.Start<Installed->Start;
            }))continue; // a later attempt cannot complete this primary
            const auto Mesh=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                return std::string_view(V.Name)=="SourceExteriorHeightMesh"&&V.Id==E.Id&&V.X==Target.X&&V.Z==Target.Z&&
                    V.Related==Target.Level&&V.Start>=E.Start&&V.Start+V.Elapsed<=Installed->Start;});
            Require(Mesh!=Trace.Records.begin()+End,"prospective root install omitted exact target CPU mesh");
            const auto Planned=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                return std::string_view(V.Name)=="SourceExteriorInterfacePlanned"&&V.Id==E.Id&&V.Related==E.Units&&
                    V.X==Target.X&&V.Z==Target.Z&&V.Start<Dispatch->Start;});
            const auto Queued=std::find_if(Trace.Records.begin()+Begin,Trace.Records.begin()+End,[&](const auto&V){
                return std::string_view(V.Name)=="SourceExteriorLocalBuildQueued"&&V.Id==E.Id&&V.Related==E.Units&&
                    V.X==Target.X&&V.Z==Target.Z&&V.Start>=Dispatch->Start&&V.Start<=E.Start;});
            Require(Planned!=Trace.Records.begin()+End&&Queued!=Trace.Records.begin()+End,"prospective root lost exact owned Plan/queue witness");
            TargetGeneration=E.Id;PlanVersion=E.Units;++Installs;
        }
        Require(Installs&&Partial&&!Premature&&!PeerPlans,"root closure did not progress past an unplanned outside peer or weakened full/input coverage");
        std::cout<<"[Terrain:ExteriorRootBuild] TargetGeneration="<<TargetGeneration<<" Plan="<<PlanVersion
            <<" actual root admitted while required second-ring input held and outside peer unplanned; required-input root denied; full mixed lifecycle PASS\n";
#else
        throw std::runtime_error("prospective root control requires optional work tracing");
#endif
    }
    void ExteriorHeightAdditivePublication(){
        for(std::uint8_t Level=0;Level<=6;++Level){const ExteriorHeightKey Root{-1,-1,Level};
            std::vector<ExteriorHeightLeaf>Leaves{{Root,false}};
            Require(HasExteriorHeightRootCover(Root,Leaves),"single exact negative root did not cover its2D support");
            Leaves.push_back(Leaves.front());Require(!HasExteriorHeightRootCover(Root,Leaves),"overlapping height leaves created a structural cover");
            Leaves.pop_back();Leaves.front().VolumeFallback=true;Require(!HasExteriorHeightRootCover(Root,Leaves),"volume fallback was admitted as height-only support");
            if(Level){Leaves.clear();for(const auto&K:Root.Children())Leaves.push_back({K,false});
                Require(HasExteriorHeightRootCover(Root,Leaves),"dyadic children lost exact2D root coverage");
                Leaves.pop_back();Require(!HasExteriorHeightRootCover(Root,Leaves),"missing quadrant certified root coverage");}
        }
        Require(!HasExteriorHeightRootCover({0,0,255},{})&&!HasExteriorHeightRootCover({0,0,0},{}),"invalid/empty height root certified coverage");
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"additive publication requires immediate bounded work tracing");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        // Both holds must survive an ACTUAL partial renderer publication, then
        // complete under the original full contour/material/edit/retire gates.
        ExteriorHeightMixedPublication(false,false,nullptr,true,0,nullptr,false,true);
        ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,true,true);
        ExteriorHeightMixedPublication(false,false,nullptr,false,6,nullptr,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"additive publication dropped required trace evidence");
        std::size_t RootCommits{},Partial{},Held{},Drained{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete joined height-addition trace");
            const auto Name=std::string_view(E.Name);
            if(Name=="SourceExteriorHeightRootAdded"||Name=="SourceExteriorHeightRootReplaced"){Require(E.Related<=6&&E.Units&&E.Units<=1024,"invalid actual regional root witness");++RootCommits;}
            Partial+=std::string_view(E.Name)=="SourceHierarchyPublicationCommitted"&&E.Related==1;
            Held+=std::string_view(E.Name)=="TestExteriorAdditionHeld";Drained+=std::string_view(E.Name)=="TestExteriorAdditionDrained";
        }
        Require(RootCommits>=4&&RootCommits==Partial&&Held==1&&Drained==1,"held-source variants lacked retained regional root commits or queued cancellation/drain");
        std::cout<<"[Terrain:HeightAddition] "<<RootCommits<<" actual pure-height root additions/replacements; unrelated height/volume tokens survive; complete mixed recovery/paint/retirement PASS\n";
#else
        throw std::runtime_error("additive publication requires optional work tracing");
#endif
    }
    void ExteriorHeightAdditionCancellation(){
#if defined(GARGANTUAN_WORK_TRACE)
        Require(trace::Recording(),"additive cancellation requires immediate bounded work tracing");
        auto&Trace=trace::Owner();const auto Begin=Trace.Used.load(std::memory_order_acquire);
        ExteriorHeightMixedPublication(false,false,nullptr,false,6,nullptr,true);
        const auto End=Trace.Used.load(std::memory_order_acquire);Require(End<=Trace.Records.size(),"additive cancellation trace dropped evidence");
        std::size_t Held{},Drained{};
        for(auto N=Begin;N<End;++N){const auto&E=Trace.Records[N];Require(E.Name,"incomplete joined cancellation trace");
            Held+=std::string_view(E.Name)=="TestExteriorAdditionHeld";Drained+=std::string_view(E.Name)=="TestExteriorAdditionDrained";}
        Require(Held==1&&Drained==1,"initial additive Pending was not held and drained exactly once");
        std::cout<<"[Terrain:HeightAdditionCancel] actual initial queued publication/cancel/reservation/stale/drain/full recovery PASS\n";
#else
        throw std::runtime_error("additive cancellation requires optional work tracing");
#endif
    }
    void CheckPublicationNeighborParity(const std::set<VisualTileKey>&Wanted) {
        for(const auto&K:Wanted)for(unsigned Face=0;Face<6;++Face){
            std::vector<VisualTileKey> Brute,Indexed;
            const std::array Low{K.X*K.Span(),K.Y*K.Span(),K.Z*K.Span()};
            for(const auto&Other:Wanted){
                if(Other.Level!=K.Level+1)continue;
                const std::array Next{Other.X*Other.Span(),Other.Y*Other.Span(),Other.Z*Other.Span()};const auto Axis=Face/2;
                if(Face&1?Low[Axis]+K.Span()!=Next[Axis]:Low[Axis]!=Next[Axis]+Other.Span())continue;
                bool Covers=true;for(const auto A:{VisualFaceU(Face),VisualFaceV(Face)})Covers&=Next[A]<=Low[A]&&Next[A]+Other.Span()>=Low[A]+K.Span();
                if(Covers)Brute.push_back(Other);
            }
            if(const auto Other=GetVisualCoveringCoarseNeighbor(K,Face);Other&&Wanted.contains(*Other))Indexed.push_back(*Other);
            Require(Brute==Indexed&&Brute.size()<=1,"dyadic face lookup preserves complete ordered coarse-neighbor relationship");
        }
    }
    void VisualPublicationNeighborParity() {
        Require(!GetVisualCoveringCoarseNeighbor({0,0,0,0},6)&&
            !GetVisualCoveringCoarseNeighbor({0,0,0,VisualTileKey::MaximumLevel},0)&&
            !GetVisualCoveringCoarseNeighbor({INT64_MAX,0,0,0},0),"invalid/max-level visual neighbor has no unchecked coordinate arithmetic");
        for(const auto Fine:std::array<VisualTileKey,4>{{{3,0,0,0},{3,3,0,0},{3,3,3,0},{-5,-5,-5,0}}}){
            const VisualTileKey Coarse=Fine.X<0?VisualTileKey{-1,-1,-1,2}:VisualTileKey{1,Fine.Y==3?1:0,Fine.Z==3?1:0,2};
            Require(Fine.Touches(Coarse)&&std::abs(int(Fine.Level)-int(Coarse.Level))>1,
                "large-gap balance retains positive/negative face, edge and corner contacts");
        }
        for(std::uint8_t Level=0;Level<VisualTileKey::MaximumLevel;++Level){
            std::set<VisualTileKey> Wanted;
            for(int X=-3;X<=3;++X)for(int Y=-3;Y<=3;++Y)for(int Z=-3;Z<=3;++Z){
                Wanted.insert({X,Y,Z,Level});Wanted.insert({X,Y,Z,std::uint8_t(Level+1)});
            }
            CheckPublicationNeighborParity(Wanted);
            const auto Limit=VisualTileKey::CoordinateLimit/(32*(1LL<<Level))+1;
            std::set<VisualTileKey> Boundary;
            for(const auto X:{-Limit,-Limit+1,Limit-2,Limit-1})for(const auto Y:{-Limit,Limit-1})for(const auto Z:{-Limit,Limit-1}){
                const VisualTileKey K{X,Y,Z,Level};Boundary.insert(K);
                const auto Half=[](std::int64_t V){return std::int64_t(std::floor(double(V)/2));};
                for(int DX=-1;DX<=1;++DX)for(int DY=-1;DY<=1;++DY)for(int DZ=-1;DZ<=1;++DZ){
                    const VisualTileKey Other{Half(X)+DX,Half(Y)+DY,Half(Z)+DZ,std::uint8_t(Level+1)};
                    if(Other.IsValid())Boundary.insert(Other);
                }
            }
            CheckPublicationNeighborParity(Boundary);
            for(const auto&A:Boundary)for(const auto&B:Boundary)
                Require((A.Touches(B)&&std::abs(int(A.Level)-int(B.Level))>1)==
                    (std::abs(int(A.Level)-int(B.Level))>1&&A.Touches(B)),"balance pair filter preserves face/edge/corner and signed-coordinate relationships");
        }
    }
    void SourceVisualCompletionDeadlines(){
        using Clock=SourceVisualWorkCompletion::Clock;
        const auto Zero=Clock::time_point{},Deadline=Zero+30s,Collected=Zero+65s;
        SourceVisualWorkCompletion Pending;
        Require(!Pending.Expired(Deadline,Zero+29s)&&Pending.Expired(Deadline,Deadline),"pending source deadline changed");
        Require(!Pending.CanWaitForPhysical(true,true,false,Deadline,Zero+1s),"pending work entered terminal physical hold");
        struct Owner:SourceVisualWorkCompletion{std::stop_source Stop;std::shared_ptr<const std::vector<std::uint8_t>>Input;unsigned Value{};};
        auto Input=std::make_shared<const std::vector<std::uint8_t>>(257250,7);std::weak_ptr<const std::vector<std::uint8_t>>Weak=Input;
        auto Timely=std::make_shared<Owner>();Timely->Input=Input;
        std::jthread Worker([Timely,Zero]{Timely->Value=73;Timely->Finish(Zero+1s);});
        Until([&]{return Timely->Done.load(std::memory_order_acquire);});
        Require(Timely->Value==73&&!Timely->Expired(Deadline,Collected),"completed-in-time source result expired only because Main collection paused");
        Require(Timely->CanWaitForPhysical(true,true,false,Deadline,Zero+2s)&&
            !Timely->CanWaitForPhysical(false,true,false,Deadline,Zero+2s)&&
            !Timely->CanWaitForPhysical(true,false,false,Deadline,Zero+2s)&&
            !Timely->CanWaitForPhysical(true,true,true,Deadline,Zero+2s)&&
            !Timely->CanWaitForPhysical(true,true,false,Deadline,Deadline)&&
            !Timely->CanWaitForPhysical(true,true,false,Deadline,Collected),
            "terminal physical hold extended its deadline or suppressed ready/stale/canceled collection");
        Worker.join();Input.reset();
        Require(!Weak.expired()&&!Timely->Stop.stop_requested(),"completed source lost retained input or acquired cancellation before collection");
        Timely->Stop.request_stop();
        Require(Timely->Stop.stop_requested()&&!Timely->Expired(Deadline,Collected),"completion witness erased independent cancellation or changed its timestamp");
        Timely->Input.reset();Timely.reset();Require(Weak.expired(),"Main collection did not release completed source input");
        for(const auto FinishAt:{Deadline,Deadline+1s}){
            Owner Late;Require(!Late.Expired(Deadline,Deadline-1ns),"pending result expired before its deadline");Late.Finish(FinishAt);
            Require(!Late.CanWaitForPhysical(true,true,false,Deadline,Deadline-1ns),"late worker entered a physical hold");
            Require(Late.Done.load(std::memory_order_acquire)&&Late.Expired(Deadline,Collected),"completed late source work gained admission while Main was paused");
        }
        // Submission rejection uses the same terminal witness without granting
        // success, clearing cancellation or dropping the already-owned pins.
        Owner Rejected;Rejected.Stop.request_stop();Rejected.Finish(Zero+2s);
        Require(Rejected.Done.load(std::memory_order_acquire)&&Rejected.Stop.stop_requested(),"rejected source completion cleared cancellation");
        std::cout<<"[Terrain:SourceDeadline] timely delayed collection/late completion/pending boundary/cancellation/pins/acquire-release PASS; synthetic clock\n";
    }
    void SourceVisualSubmissionRejection(){
        JobSystem Stopped{1,JobSystem::StartPolicy::OnFirstSubmission};Stopped.Shutdown(false);
        for(const bool Allocation:{false,true}){
            struct Owner:SourceVisualWorkCompletion{std::stop_source Stop;bool Failed{};std::shared_ptr<const std::vector<std::uint8_t>>Input;};
            auto Input=std::make_shared<const std::vector<std::uint8_t>>(257250,7);std::weak_ptr<const std::vector<std::uint8_t>>Weak=Input;
            auto Active=std::make_shared<Owner>();Active->Input=Input;unsigned Rejections{};bool Executed=false;
            const auto Accepted=SubmitSourceVisualWork([&]{
                // Capture allocation and actual stopped native submission are
                // both inside the same private fence used by Prepare.
                if(Allocation)throw std::bad_alloc{};
                Stopped.Submit([&]{Executed=true;});
            },[&]() noexcept{++Rejections;Active->Stop.request_stop();Active->Failed=true;Active->Finish();});
            Input.reset();
            Require(!Accepted&&!Executed&&Rejections==1&&Active->Done.load(std::memory_order_acquire)&&Active->Stop.stop_requested()&&Active->Failed,
                "rejected native/capture submission left owned source work nonterminal or ran unpublished work");
            Require(!Weak.expired(),"submission rejection released immutable input before Main collection");
            auto Collected=std::move(Active);Collected->Input.reset();Collected.reset();
            Require(Weak.expired()&&!Active,"Main collection did not release rejected work input ownership");
        }
        bool Published=false,Rejected=false;
        Require(SubmitSourceVisualWork([&]{Published=true;},[&]() noexcept{Rejected=true;})&&Published&&!Rejected,
            "successful source submission was marked rejected");
    }
    void VisualPreparationFutureCoverProgress(){
        const std::array<VisualTileKey,2> Roots{{{0,0,0,1},{1,0,0,1}}};
        const VisualTileKey A{1,0,0,0},B{2,0,0,0};
        using Signature=std::vector<std::pair<unsigned,VisualTileKey>>;
        const auto Neighbors=[](VisualTileKey K,const auto&Wanted){Signature Out;
            for(unsigned F=0;F<6;++F)if(const auto C=GetVisualCoveringCoarseNeighbor(K,F);C&&Wanted.contains(*C))Out.emplace_back(F,*C);
            return Out;
        };
        const auto Select=[](VisualTileKey K,std::set<VisualTileKey>&Wanted){const auto Children=K.Children();Wanted.insert(Children.begin(),Children.end());return true;};
        std::set<VisualTileKey> Published(Roots.begin(),Roots.end());
        const Signature OldA{{1,Roots[1]}},OldB{{0,Roots[0]}};
        std::map<VisualTileKey,Signature> Prepared;
        for(const auto&R:Roots)for(const auto&K:R.Children())Prepared.emplace(K,Signature{});
        Prepared[A]=OldA;Prepared[B]=OldB;
        std::size_t Prepares{},Commits{};
        const auto CloseActual=[&](VisualPublicationCover&Actual,const auto&Old,const auto&Ready){
            for(std::size_t I=0;I<=Roots.size();++I){bool Changed=false;
                for(const auto&K:Actual.Wanted)if(!Actual.Retained.contains(K)&&Ready.contains(K)&&Ready.at(K)!=Neighbors(K,Actual.Wanted))
                    Changed=Actual.Block(Roots,K)||Changed;
                if(!Changed)return;Actual.Build(Roots,Old,Select);
            }
            Require(false,"temporary preparation holds did not reach actual whole-root closure");
        };
        for(unsigned Tick=0;Tick<4&&Commits==0;++Tick){
            VisualPublicationCover Future;Future.Build(Roots,Published,Select);
            std::vector<VisualTileKey> Missing;
            for(const auto&K:Future.Wanted)if(Prepared.at(K)!=Neighbors(K,Future.Wanted))Missing.push_back(K);
            // Capture before actual rollback: this exact future goal is stable
            // while either adjacent new cohort is merely unprepared.
            std::optional<VisualTileKey> Next;if(!Missing.empty())Next=Missing.front();
            const auto Goal=Next?Neighbors(*Next,Future.Wanted):Signature{};
            auto Actual=Future;Actual.HoldUnprepared(Roots,Published,Missing,Select);CloseActual(Actual,Published,Prepared);
            if(Actual.Wanted!=Published){Require(Missing.empty(),"one changing root published against the other root's old incompatible neighbor");
                Published=Actual.Wanted;++Commits;}
            if(Next){Require(Prepared.at(*Next)!=Goal,"already-current future signature was prepared again");Prepared[*Next]=Goal;++Prepares;}
        }
        Require(Prepares==2&&Commits==1&&Published.size()==16&&!Published.contains(Roots[0])&&!Published.contains(Roots[1]),
            "adjacent changing roots did not both publish after exactly one preparation per new signature");
        Require(Prepared.at(A).empty()&&Prepared.at(B).empty(),"new-cohort signatures were overwritten using old retained neighbors");
        // Negative control: the final retained cover alone cannot supply these
        // future signatures. It would regard both OLD preparations as current.
        const std::set<VisualTileKey> Old(Roots.begin(),Roots.end());
        VisualPublicationCover Future;Future.Build(Roots,Old,Select);auto Held=Future;
        const std::array Missing{A,B};Held.HoldUnprepared(Roots,Old,Missing,Select);
        Require(Neighbors(A,Held.Wanted)==OldA&&Neighbors(B,Held.Wanted)==OldB&&
            Neighbors(A,Future.Wanted).empty()&&Neighbors(B,Future.Wanted).empty(),
            "adversarial fixture does not distinguish old retained and future target signatures");
        // A genuinely unavailable neighboring root is a hard target constraint,
        // unlike a temporary preparation hold. Once it becomes available, a
        // fresh target changes the neighbor goal instead of retaining old holds.
        VisualPublicationCover Blocked;Blocked.Build(Roots,Old,[&](auto K,auto&Wanted){return K==Roots[1]?false:Select(K,Wanted);});
        Require(Neighbors(A,Blocked.Wanted)==OldA&&Blocked.Retained.contains(Roots[1]),"missing source root was treated as ready future geometry");
        VisualPublicationCover Available;Available.Build(Roots,Old,Select);
        Require(Available.Blocked.empty()&&Neighbors(A,Available.Wanted).empty(),"temporary/hard holds survived into a new source-ready target");
    }
    void VisualPublishedVariantReuse(){
        const std::array<VisualTileKey,2> Roots{{{0,0,0,1},{1,0,0,1}}};
        const VisualTileKey Fine{1,0,0,0};
        using Signature=std::vector<std::pair<unsigned,VisualTileKey>>;
        const Signature OldGoal{{1,Roots[1]}},FutureGoal{};
        const VisualPublishedContent Current{3,4562,7};
        Require(Current.Current(Current,true),"exact publication provenance rejected");
        for(const auto Stale:std::array{VisualPublishedContent{},VisualPublishedContent{4,4562,7},VisualPublishedContent{3,4563,7},VisualPublishedContent{3,4562,8}})
            Require(!Stale.Current(Current,true),"retained publication crossed a source lifetime, generation or revision fence");
        Require(!Current.Current(Current,false),"matching neighbor goal bypassed stale fine-cut/collar provenance");
        auto OldResource=std::make_shared<const unsigned>(1),FutureResource=std::make_shared<const unsigned>(2);
        auto Prepared=FutureResource;Signature PreparedGoal=FutureGoal,PublishedGoal=OldGoal;
        std::set<VisualTileKey> Published{Roots[1]};for(auto K:Roots[0].Children())Published.insert(K);
        bool NeighborReady=false;
        const auto Select=[&](auto Root,auto&Wanted){if(Root==Roots[1]&&!NeighborReady)return false;
            for(auto K:Root.Children())Wanted.insert(K);return true;};
        const auto Goal=[&](const auto&Cover){return Cover.Wanted.contains(Roots[1])?OldGoal:FutureGoal;};
        const auto Reuse=[&](auto&Cover,VisualPublishedContent Provenance,bool PhysicalCurrent){
            Cover.RetainPublished(Published,[&](auto K){return K==Fine&&Provenance.Current(Current,PhysicalCurrent)&&PublishedGoal==Goal(Cover);});
        };
        std::size_t ReversePrepares{},Commits{};
        for(unsigned Tick=0;Tick<32;++Tick){
            // Another root can alternate its SOURCE-ready fallback, unlike the
            // missing-preparation-only two-root control above. The published
            // resource already supplies OldGoal; rebuilding it would overwrite
            // the single prepared FutureGoal variant on every reversal.
            NeighborReady=Tick%2;
            VisualPublicationCover Future;Future.Build(Roots,Published,Select);Reuse(Future,Current,true);
            if(!Future.Retained.contains(Fine)&&PreparedGoal!=Goal(Future)){++ReversePrepares;PreparedGoal=Goal(Future);}
            auto Cover=Future;
            if(NeighborReady){const std::array Missing{Roots[1].Children().front()};Cover.HoldUnprepared(Roots,Published,Missing,Select);Reuse(Cover,Current,true);}
            Require(Cover.Retained.contains(Fine)&&Prepared==FutureResource&&PreparedGoal==FutureGoal,
                "old current cover destroyed the prepared future variant or scheduled reverse preparation");
            auto PendingRetained=Cover.Retained;
            VisualPublicationCover Collected;Collected.Blocked=Cover.Blocked;Collected.Build(Roots,Published,Select);Reuse(Collected,Current,true);
            Require(Collected.Retained==PendingRetained,"pending collection disagrees with identical current-resource reuse");
            VisualPublicationCover Edited;Edited.Blocked=Cover.Blocked;Edited.Build(Roots,Published,Select);Reuse(Edited,{3,4562,8},true);
            Require(!Edited.Retained.contains(Fine)&&Edited.Retained!=PendingRetained,"stale source revision survived rebuilt pending reuse classification");
        }
        NeighborReady=true;
        VisualPublicationCover Complete;Complete.Build(Roots,Published,Select);Reuse(Complete,Current,true);
        Require(!Complete.Retained.contains(Fine)&&PreparedGoal==Goal(Complete),"future cover could not consume its already-prepared exact variant");
        Published=Complete.Wanted;OldResource=Prepared;++Commits;
        Require(ReversePrepares==0&&Commits==1&&OldResource==FutureResource&&Published.size()==16,
            "source-ready neighboring cohort did not publish without discarding existing future work");
        auto Missing=Complete;Missing.Wanted.insert({8,0,0,0});Missing.RetainPublished(Published,[](auto){return true;});
        Require(!Missing.Retained.contains({8,0,0,0}),"reuse created an unpublished renderer resource");
    }
    void AuthoredIndependentVisualResidency(bool HighPreparation=false) {
        constexpr ProjectId Project{{4,7,4,2}};
        Archive Files; Field Author; const SamplePoint Point{130,2,2}; const ChunkKey Key=GetChunkKey(Point);
        Take(Author.Commit(Change(Author,Point,{-1024,7})));
        const auto Dataset=GetTerrainDatasetId(Project);
        const auto Capture=Take(CaptureTerrain(Author,Project,Dataset)); Files.Add(Capture);
        auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,Dataset));
        auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"visual-authored"),Manifest,Files.Reader()));
        Fixture Test(Source); auto Camera=VisualCamera(); auto Policy=VisualPolicy();
        if(HighPreparation){constexpr std::size_t MiB=1024u*1024u;
            Policy.ResidentGeometryBudget=320*MiB;Policy.TerrainResidentGeometryBudget=256*MiB;
            Policy.PreparedGeometryBudget=136*MiB;Policy.TerrainPreparedGeometryBudget=128*MiB;
            Require(!Policy.HierarchicalTerrain&&SourceVisualResidency::MaximumWorkBytes==32*MiB&&
                SourceVisualResidency::MaximumBytes==64*MiB,"high-policy preview changed its distinct legacy work/owner bounds");}
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"empty initialized runtime accepts visual policy");
        bool PreviewWorkHeld{};
        Until([&]{Test.Step(); Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);const auto Current=Test.Residency->GetInfo().Visual;
            if(HighPreparation){Require(Current.Bytes<=SourceVisualResidency::MaximumBytes,"high policy wrapped the legacy preview work subtraction or exceeded its owner");
                PreviewWorkHeld|=Current.Jobs&&Current.Bytes>=SourceVisualResidency::MaximumWorkBytes;}
            return Current.Ready>0;});
        Require(!HighPreparation||PreviewWorkHeld,"high-policy preview control never observed its actual bounded native work reservation");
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
        auto Small=Policy; Small.PreparedGeometryBudget=1024*1024;Small.TerrainPreparedGeometryBudget=0;
        Require(Test.Runtime->ConfigureVisuals(&Small,4),"small explicit preparation policy accepted");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Small,4);
        Require(Test.Residency->GetInfo().Visual.PreparationUnsupported,"unsupported optional preparation partition is explicit");
        if(HighPreparation)std::cout<<"[Terrain:PreviewPreparation] actual High136/Terrain128 policy preserves preview32/owner64, publication/retire/revisit/eviction/no-authority PASS\n";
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
        // Establish the known surface through the actual source owner. Raw
        // trusted materialization alone is deliberately hidden until its
        // complete source support has been verified (e6cf731f53).
        const SpatialResidencyAudience Issuer{{12,1},4};
        const auto Respond=[&](const SourceGenerationRequest&Request){
            std::vector<std::uint8_t> Data(32*32*32*6);std::size_t At=0;
            for(auto Z=Request.Bounds.Min.Z;Z<Request.Bounds.MaxExclusive.Z;++Z)
            for(auto Y=Request.Bounds.Min.Y;Y<Request.Bounds.MaxExclusive.Y;++Y)
            for(auto X=Request.Bounds.Min.X;X<Request.Bounds.MaxExclusive.X;++X){
                const auto D=static_cast<std::int16_t>(std::clamp<std::int64_t>(Y*256-128,-1024,1024));
                const auto Bits=static_cast<std::uint16_t>(D);Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;At+=6;
            }
            Require(Test.Residency->Complete(Request.Token,Issuer,Data).empty(),"frontier flat source token accepted");
        };
        Test.Areas={Area({0,0,0})};
        Until([&]{Test.Step();if(const auto Request=Test.TakeRequest(Issuer))Respond(*Request);
            const auto Fine=Test.Runtime->CapturePhysicalRender();
            const auto Info=Test.Residency->GetInfo();
            return Test.Residency->Covers(Test.Areas.front())&&Fine&&Fine->Chunks.contains({0,0,0})&&
                Info.Ready==Info.Required&&!Info.Requested&&!Info.Generating&&!Info.Loading&&!Info.Admitting&&!Info.Retiring&&!Info.Jobs;});
        Require(Test.Runtime->CapturePhysicalRender()&&!Test.Runtime->CapturePhysicalRender()->Chunks.empty(),"frontier seed has verified visible source support");
        const auto Physical=Test.Residency->GetInfo();
        const auto Pages=Test.Storage.GetStats().MaterializedPages;
        auto Camera=VisualCamera();Camera.Position={0,80,16};Camera.LookDirection={1,0,0};Camera.VerticalFieldOfView=1;
        std::size_t Requests=0;
        const auto Deadline=PersistenceClock::now()+6s;
        while(PersistenceClock::now()<Deadline && Test.Residency->GetInfo().Visual.Ready==0) {
            Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(const auto Request=Test.TakeRequest(Issuer)) {
                const auto Current=Test.Residency->GetInfo();
                Require(Current.Required==Physical.Required&&Current.Ready==Physical.Ready&&Current.Admissions==Physical.Admissions&&
                    !Current.Requested&&!Current.Generating&&!Current.Loading&&!Current.Admitting&&!Current.Retiring&&!Current.Failed&&!Current.Jobs,
                    "fixed ready physical demand changed during visual-only frontier discovery");
                ++Requests;Respond(*Request);
            }
            std::this_thread::sleep_for(1ms);
        }
        const auto Info=Test.Residency->GetInfo().Visual;
        std::cout<<"[Terrain:SurfaceFrontier] requests="<<Requests<<" ready="<<Info.Ready<<" targets="<<Info.Targets<<" leaves="<<Info.Leaves<<'\n';
        Require(Info.Ready>0,"known surface frontier must cross hidden physical support to discover ground missed by level camera rays");
        Require(Info.Targets<=16 && Info.Leaves<=128 && Info.Jobs<=1,"frontier uses existing bounded visual owner");
        Require(Test.Storage.GetStats().MaterializedPages==Pages && Test.Source->GetRevision()==1,
            "surface discovery grants no additional physical pages or source edits");
    }
    void HierarchicalPresentedCount(){
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"verified-presented-count"))));
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
        constexpr std::size_t MiB=1024u*1024u;
        Policy.ResidentGeometryBudget=64*MiB;Policy.TerrainResidentGeometryBudget=40*MiB;
        Policy.PreparedGeometryBudget=16*MiB;Policy.TerrainPreparedGeometryBudget=8*MiB;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"presented count policy denied");
        const SpatialResidencyAudience Issuer{{12,1},4};Test.Areas={Area({0,0,0})};
        Until([&]{Test.Step();if(const auto R=Test.TakeRequest(Issuer)){
            std::vector<std::uint8_t>Data(32*32*32*6);std::size_t At{};
            for(auto Z=R->Bounds.Min.Z;Z<R->Bounds.MaxExclusive.Z;++Z)
            for(auto Y=R->Bounds.Min.Y;Y<R->Bounds.MaxExclusive.Y;++Y)
            for(auto X=R->Bounds.Min.X;X<R->Bounds.MaxExclusive.X;++X){
                const auto D=static_cast<std::int16_t>(std::clamp<std::int64_t>(Y*256-128,-1024,1024));
                const auto Bits=static_cast<std::uint16_t>(D);Data[At]=Bits&255;Data[At+1]=Bits>>8;Data[At+2]=D<0?1:0;At+=6;
            }
            Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"presented count physical source denied");
        }const auto I=Test.Residency->GetPhysicalInfo();const auto Fine=Test.Runtime->CapturePhysicalRender();
            return Test.Residency->Covers(Test.Areas.front())&&Fine&&!Fine->Chunks.empty()&&I.Ready==I.Required&&
                !I.Requested&&!I.Generating&&!I.Loading&&!I.Admitting&&!I.Retiring&&!I.Jobs&&!Test.Runtime->NeedsPoll();});
        const auto Raw=Test.Runtime->CaptureRetainedPhysicalRender(),Fine=Test.Runtime->CapturePhysicalRender();
        Require(Raw&&Fine&&!Fine->Chunks.empty()&&Raw->Chunks.size()>Fine->Chunks.size(),
            "actual verified source fixture must retain hidden physical support");
        std::vector<ChunkKey>Verified;for(const auto&[K,C]:Fine->Chunks)Verified.push_back(K);
        const auto RawBytes=Raw->AdmissionBytes+Raw->VisualVariantBytes;
        const auto Bodies=Test.Runtime->GetPhysicsStage().GetBodyCount();const auto Pages=Test.Storage.GetStats().MaterializedPages;
        const auto Revision=Test.Source->GetRevision();
        auto Triangle=std::make_shared<SurfaceMesh>();
        Triangle->Vertices={{{0,0,0},{0,1,0},1},{{1,0,0},{0,1,0},1},{{0,0,1},{0,1,0},1}};Triangle->Indices={0,2,1};
        const auto SourceBytes=sizeof(SurfaceMesh)+Triangle->Vertices.capacity()*sizeof(SurfaceVertex)+Triangle->Indices.capacity()*sizeof(std::uint32_t);
        const auto Changes=[&](std::size_t Count){std::vector<VisualTilePublicationCandidate>Result;Result.reserve(Count);
            for(std::size_t N=0;N<Count;++N)Result.push_back({{100+std::int64_t(N),0,0,0},Triangle});return Result;};
        const auto Exact=Changes(MaximumRenderTerrainChunks-Fine->Chunks.size());
        Require(Exact.size()+Raw->Chunks.size()>MaximumRenderTerrainChunks,"hidden-support count control does not cross old conservative bound");
        {
            auto P=Take(Test.Runtime->ReserveVisualTilePreparation(Exact,SourceBytes));Require(bool(P),"verified exact count reservation denied");
            Require(P->Prepare({})==EditStatus::Committed,"verified exact count detached conversion denied");
            Require(Test.Runtime->PublishPreparedVisualTiles(Exact,SourceBytes,P)==EditStatus::Committed,"verified exact count admission denied");
        }
        const auto Combined=Test.Runtime->CaptureRender();
        Require(Combined&&Combined->VisualTiles.size()==Exact.size()&&Combined->Chunks.size()==Fine->Chunks.size()&&
            Combined->Draws&&Combined->Draws->size()==MaximumRenderTerrainChunks,"actual combined presentation did not preserve calibrated draw cap");
        Require(Test.Runtime->CaptureRetainedPhysicalRender()==Raw&&Raw->AdmissionBytes+Raw->VisualVariantBytes==RawBytes&&
            Test.Runtime->GetPhysicsStage().GetBodyCount()==Bodies&&Test.Storage.GetStats().MaterializedPages==Pages&&Test.Source->GetRevision()==Revision,
            "optional count admission changed retained raw bytes, canonical pages, collision or source authority");
        Test.Runtime->ClearDistantVisuals();
        const auto Over=Changes(Exact.size()+1);
        {
            auto P=Take(Test.Runtime->ReserveVisualTilePreparation(Over,SourceBytes));
            Require(P->Prepare({})==EditStatus::RenderChunksExceeded,"one-over actual draw count escaped detached rejection");
        }
        Require(Test.Runtime->PublishVisualTiles(Over,SourceBytes)==EditStatus::RenderChunksExceeded,
            "one-over actual draw count escaped synchronous rejection");
        Require(Test.Runtime->CaptureRender()->VisualTiles.empty(),"denied draw count installed partial optional output");
        {
            auto P=Take(Test.Runtime->ReserveVisualTilePreparation(Exact,SourceBytes));Require(P->Prepare({})==EditStatus::Committed,"stale count preparation denied");
            // Hiding and restoring ONLY the source-owner-verified keys grants
            // no new physical visibility or authority. Do not expose raw halo.
            Test.Runtime->SetSourceVisualCoverage({});
            Require(Test.Runtime->PublishPreparedVisualTiles(Exact,SourceBytes,P)==EditStatus::Stale,
                "changed verified physical count admitted stale detached output");
        }
        const auto Full=Changes(MaximumRenderTerrainChunks);
        Require(Test.Runtime->PublishVisualTiles(Full,SourceBytes)==EditStatus::Committed,"empty verified mask did not permit bounded optional draws");
        Require(Test.Runtime->CaptureRender()->VisualTiles.size()==MaximumRenderTerrainChunks,"full optional control omitted actual draws");
        Test.Runtime->SetSourceVisualCoverage(Verified);
        const auto Priority=Test.Runtime->CaptureRender();
        Require(Priority&&Priority->Chunks.size()==Verified.size()&&Priority->VisualTiles.empty()&&
            Test.Runtime->CaptureRetainedPhysicalRender()==Raw,"new verified fine visibility did not withhold oversized optional presentation");
        Test.Runtime->ClearDistantVisuals();
        Require(Test.Runtime->PublishVisualTiles(Exact,SourceBytes)==EditStatus::Committed,"synchronous exact count differs from detached admission");
        const auto Original=Take(Test.Storage.Read({0,0,0}));
        Test.Edit({0,0,0},{std::int16_t(Original.Density-1),Original.Material});
        const auto Edited=Test.Runtime->CaptureRender();
        Require(Edited&&!Edited->Chunks.empty()&&Edited->VisualTiles.empty()&&
            Test.Source->GetRevision()==Revision+1&&Test.Runtime->GetPhysicsStage().GetBodyCount()>0,
            "critical physical edit did not evict optional inventory and preserve authoritative admission");
        std::cout<<"[Terrain:PresentedCount] Raw="<<Raw->Chunks.size()<<" Fine="<<Fine->Chunks.size()<<" Optional="<<Exact.size()
            <<" exact-display-cap/one-over/stale-filter/fine-priority PASS\n";
    }
    void VisualTransitionPreflight(){
        unsigned DisappearingCases{};
        for(unsigned Mask=0;Mask<512;++Mask){
            const auto Solid=[&](unsigned I){return bool(Mask&(1u<<I));};
            const bool Expected=Solid(0)==Solid(2)&&Solid(0)==Solid(6)&&Solid(0)==Solid(8)&&Mask!=0&&Mask!=511;
            Require(HasDisappearingVisualTransitionComponent(Solid)==Expected,"all512fine sign patterns preserve the old disappearing-component predicate");
            DisappearingCases+=Expected;
            VisualTileFaces Faces;const unsigned Face=Mask%6;
            for(auto&F:Faces.Faces)F.Samples.fill(Sample{1024,0});
            for(unsigned I=0;I<9;++I)Faces.Faces[Face].Samples[14+I%3+33*(14+I/3)]=Solid(I)?Sample{-1024,1}:Sample{1024,0};
            bool WholeFace=false;
            for(unsigned V=0;V<32;V+=2)for(unsigned U=0;U<32;U+=2){
                const auto Negative=[&](unsigned I){return Faces.Faces[Face].Samples[U+I%3+33*(V+I/3)].Density<0;};
                const bool Corner=Negative(0);bool Different=false;for(unsigned I=0;I<9;++I)Different|=Negative(I)!=Corner;
                WholeFace|=Negative(2)==Corner&&Negative(6)==Corner&&Negative(8)==Corner&&Different;
            }
            const VisualFaceCertificate Certificate(Faces);
            Require(Certificate.Disappearing[Face]==WholeFace,"cached face predicate differs from independent full-face reference scan");
            for(unsigned F=0;F<6;++F)if(F!=Face)Require(!Certificate.Disappearing[F],"one face component contaminated another face certificate");
        }
        Require(DisappearingCases==62,"disappearing-component truth table changed");
        for(unsigned Face=0;Face<6;++Face)for(const unsigned Offset:{0u,14u,30u})for(const bool Complement:{false,true}){
            VisualTileFaces Faces;for(auto&F:Faces.Faces)F.Samples.fill(Complement?Sample{-1024,1}:Sample{1024,0});
            Faces.Faces[Face].Samples[Offset+1+33*(Offset+1)]=Complement?Sample{1024,0}:Sample{-1024,1};
            const VisualFaceCertificate Certificate(Faces);Require(Certificate.Disappearing[Face],"tile corner/edge/interior disappearing component escaped cached preflight");
            for(const auto Fine:std::array<VisualTileKey,2>{{{1,1,1,0},{-1,-1,-1,0}}}){
                if(const auto Coarse=GetVisualCoveringCoarseNeighbor(Fine,Face)){
                    Require(RequiresVisualTransitionRefinement(Fine,Face,Certificate,*Coarse),"negative-coordinate dyadic face lost exact preflight");
                    auto Wrong=*Coarse;++Wrong.X;
                    Require(!RequiresVisualTransitionRefinement(Fine,Face,Certificate,Wrong)&&
                        !RequiresVisualTransitionRefinement(Fine,6,Certificate,*Coarse)&&
                        !RequiresVisualTransitionRefinement(*Coarse,Face,Certificate,Fine),"wrong neighbor, invalid face or reversed level bypassed selected-adjacency checks");
                }
            }
            Require(!RequiresVisualTransitionRefinement({1,1,1,0},1,Certificate,{1,1,0,1})&&
                !RequiresVisualTransitionRefinement({1,1,1,0},1,Certificate,{1,1,1,1}),"edge or corner contact masqueraded as a covering coarse face");
        }
        const auto Make=[](VisualTileKey Key,SamplePoint Origin,bool Cave){
            std::vector<Sample>Halo(35*35*35);std::size_t At{};
            for(int Z=-1;Z<=33;++Z)for(int Y=-1;Y<=33;++Y)for(int X=-1;X<=33;++X){
                const double WY=(Key.Y*32+Y)*Key.Stride(),WZ=(Key.Z*32+Z)*Key.Stride();
                double D=WY-Origin.Y-9.25;
                if(Cave)D=std::max(D,.16-std::pow(WY-Origin.Y-1,2)-std::pow(WZ-Origin.Z-1,2));
                const auto Q=std::int16_t(std::clamp(std::floor(D*256/Key.Stride()),-32767.,32767.));Halo[At++]={Q,Q<0?1u:0u};
            }
            auto Mesh=std::make_shared<SurfaceMesh>();Require(ExtractSurface({Halo,32,32,32,1.,true},{32768,8192,24576},*Mesh)==SurfaceStatus::Success,"preflight oracle canonical extraction");
            for(auto&V:Mesh->Vertices){V.Position.X*=Key.Stride();V.Position.Y*=Key.Stride();V.Position.Z*=Key.Stride();}Mesh->Spacing=Key.Stride();
            return VisualTileSurface{Key,Mesh,CaptureVisualTileFaces(Halo)};
        };
        for(const auto FineKey:std::array<VisualTileKey,2>{{{1,0,0,0},{-1,-2,-2,0}}})for(const bool Cave:{false,true}){
            const auto CoarseKey=*GetVisualCoveringCoarseNeighbor(FineKey,1);const SamplePoint Origin{FineKey.X*32,FineKey.Y*32,FineKey.Z*32};
            const auto Fine=Make(FineKey,Origin,Cave),Coarse=Make(CoarseKey,Origin,Cave);const VisualFaceCertificate Certificate(*Fine.Faces);
            Require(RequiresVisualTransitionRefinement(FineKey,1,Certificate,CoarseKey)==Cave,"actual MC33 plane/cave preflight eligibility changed");
            SurfaceMesh Patch;const auto Status=BuildVisualTransitionFace(Fine,1,Coarse,{32768,8192,24576},Patch);
            Require(Status==(Cave?SurfaceStatus::Degenerate:SurfaceStatus::Success),"cached rejection no longer agrees with full transition geometry oracle");
            if(!Cave)Require(AreSurfaceMaterialFieldsEqual(*Fine.Mesh,Patch),"unaffected accepted transition lost exact categorical material halo");
            const auto Before=Patch;std::stop_source Stop;Stop.request_stop();
            Require(BuildVisualTransitionFace(Fine,1,Coarse,{32768,8192,24576},Patch,Stop.get_token())==SurfaceStatus::Canceled&&
                Patch.Vertices==Before.Vertices&&Patch.Indices==Before.Indices&&AreSurfaceMaterialFieldsEqual(Patch,Before),"cancellation replaced an exact existing transition");
        }
        Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"transition-preflight"))));
        auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;Policy.MaximumDistance=64;
        Require(Test.Runtime->ConfigureVisuals(&Policy,1),"preflight scheduler policy admitted");
        auto Camera=VisualCamera();Camera.FarPlane=64;const SpatialResidencyAudience Issuer{{12,1},4};
        std::string LastToken;std::size_t Requests{};
        Until([&]{const auto Before=Test.Residency->GetInfo().Visual.TransitionPreflights;Test.Step();
            const auto After=Test.Residency->GetInfo().Visual.TransitionPreflights;
            Require(After-Before<=8&&Test.Residency->GetInfo().Visual.Jobs<=1,"preflight exceeded per-step refinement/native job bounds");
            Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            if(const auto R=Test.TakeRequest(Issuer)){
                Require(++Requests<=512,"preflight scheduler did not discover a bounded exact rejected adjacency");LastToken=R->Token;
                std::vector<std::uint8_t>Data(35*35*35*6);std::size_t At{};
                for(int Z=0;Z<35;++Z)for(int Y=0;Y<35;++Y)for(int X=0;X<35;++X){
                    const double WY=R->Bounds.Min.Y+Y*R->Stride,WZ=R->Bounds.Min.Z+Z*R->Stride;
                    const double D=std::max(WY-9.25,.16-std::pow(WY-1,2)-std::pow(WZ-1,2));
                    const auto Q=std::bit_cast<std::uint16_t>(std::int16_t(std::clamp(std::floor(D*256/R->Stride),-32767.,32767.)));
                    Data[At]=Q&255;Data[At+1]=Q>>8;Data[At+2]=std::bit_cast<std::int16_t>(Q)<0?1:0;At+=6;
                }
                Require(Test.Residency->Complete(R->Token,Issuer,Data).empty(),"preflight scheduler exact source callback admitted");
            }
            return Test.Residency->GetInfo().Visual.TransitionPreflights>0;
        });
        const auto Count=Test.Residency->GetInfo().Visual.TransitionPreflights;
        Require(Test.Source->GetRevision()==1&&Test.Storage.GetStats().MaterializedPages==0&&Test.Runtime->GetPhysicsStage().GetBodyCount()==0,
            "early transition rejection mutated source, density or collision authority");
        Test.Areas={Area({0,0,0})};for(unsigned I=0;I<8;++I){Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);}
        Require(Test.Residency->GetInfo().Visual.TransitionPreflights==Count,"new physical work did not preempt optional preflight");
        auto Disabled=Policy;Disabled.Enabled=false;Require(Test.Runtime->ConfigureVisuals(&Disabled,2),"preflight cancellation policy admitted");
        Test.Residency->UpdateVisualDemand(Camera,640,360,&Disabled,2);Test.Areas.clear();
        Until([&]{Test.Step();return Test.Residency->GetInfo().Visual.Jobs==0;});
        Require(Test.Residency->Complete(LastToken,Issuer,{})=="Stale","retired preflight source epoch accepted an old completion");
        Require(Test.Runtime->ConfigureVisuals(&Policy,3),"fresh preflight source epoch admitted");
        Camera.Position.x+=1024;
        for(unsigned I=0;I<8;++I){Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,3);}
        Require(Test.Residency->GetInfo().Visual.TransitionPreflights==Count,"retired face certificates forced a new neighbor epoch before fresh source admission");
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
            CheckPublicationNeighborParity(Cover.Wanted);
            Require(Cover.Wanted.contains(Fine.Key)&&Cover.Wanted.contains(Coarse.Key),"cohort fixture did not select the actual rejected thin-cave pair");
            Require(Cover.Block(Roots,Fine.Key),"rejected transition did not block its changing root");Cover.Build(Roots,Published,Select);
            CheckPublicationNeighborParity(Cover.Wanted);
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
            if(const auto Request=Test.TakeRequest(Issuer)){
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
            if(const auto Request=Test.TakeRequest(Issuer)) {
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
        Require(!Test.TakeRequest({{12,1},4}),"authored hierarchy does not delegate trusted baseline generation to Luau");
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
                if(const auto R=Test.TakeRequest(Issuer)){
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
        const auto Pump=[&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);if(const auto R=Test.TakeRequest(Issuer))Require(Test.Residency->Complete(R->Token,Issuer,Data(*R)).empty(),"regional source generation accepted");};
        Until([&]{Pump();const auto I=Test.Residency->GetInfo().Visual;return I.CoverageRoots&&I.CoveredRoots==I.CoverageRoots;});
        std::optional<SourceGenerationRequest> Pending;
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Pending=Test.TakeRequest(Issuer);return bool(Pending);});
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
        Until([&]{Queued.Step();Queued.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Request=Queued.TakeRequest(Issuer);return bool(Request);});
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
                if(Produce)if(const auto R=Shared.TakeRequest(Audience)){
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
            if(Produce&&!SeedComplete&&(Revision!=1||Current.PublicationDenials==0))if(const auto R=Test.TakeRequest(Issuer)){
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
    void ExteriorQualityRejectionPreflight(){
        std::size_t Rejections{},Outside{};
        for(const auto YOrigin:std::array{0.,1048576.}){
            ExteriorHeightPayload Payload;Payload.MaximumError=.01;Payload.Cells.fill(1);
            for(int Z=-1;Z<=33;++Z)for(int X=-1;X<=33;++X)
                Payload.Nodes[std::size_t(X+1+35*(Z+1))]={YOrigin+16+.003*X+.002*Z,1};
            const auto Interior=Take(GetExteriorInteriorBounds(Payload,{}, {},YOrigin));
            SurfaceMesh Neighbor;Neighbor.MaterialMode=TerrainMaterialFieldMode::SurfaceLayersV1;
            Neighbor.MaterialExtent={35,1,35};Neighbor.MaterialField.assign(35*35,1);
            const HeightMaterialSource Field{&Neighbor,{-32,0,0},true,{}};
            std::vector<HeightBoundaryPoint>Boundary;
            for(int Z=0;Z<=32;++Z)Boundary.push_back({{0,float(16+.002*Z+.125),float(Z)},{0,1,0}});
            HeightSurfaceInput Input{Payload,{}, {},YOrigin,{}};
            Input.Boundaries[0]={HeightBoundaryKind::HeightNeighbor,Boundary,std::span(&Field,1)};
            HeightSurfaceOptions Options;Options.MaximumVisualError=4194304;
            const auto Built=Take(BuildHeightSurface(Input,Options));
            RenderBounds Full{glm::vec3(std::numeric_limits<float>::infinity()),glm::vec3(-std::numeric_limits<float>::infinity())};
            std::set<std::array<float,3>>Referenced;
            for(auto Index:Built.Mesh.Indices){const auto&P=Built.Mesh.Vertices.at(Index).Position;
                Referenced.insert({P.X,P.Y,P.Z});const glm::vec3 V(P.X,P.Y,P.Z);Full.Minimum=glm::min(Full.Minimum,V);Full.Maximum=glm::max(Full.Maximum,V);}
            for(int Z=1;Z<=31;++Z)for(int X=1;X<=31;++X)Require(Referenced.contains({float(X),float(Payload.Nodes[std::size_t(X+1+35*(Z+1))].Height-YOrigin),float(Z)}),
                "claimed guaranteed interior control is not actually referenced by the constrained builder");
            Require(glm::all(glm::lessThanEqual(Full.Minimum,Interior.Minimum))&&glm::all(glm::greaterThanEqual(Full.Maximum,Interior.Maximum))&&
                Built.Metrics.TotalError>=Payload.MaximumError,"preflight containment/error monotonic premise is false");
            for(const double WorldX:std::array{0.,1048320.})for(const auto Eye:std::array<glm::dvec3,4>{{{-128,80,16},{16,16,16},{64,16,16},{8,17,8}}})
                for(const double Fov:std::array{1.,70.,179.})for(const double Near:std::array{.1,1.,10.})for(bool Tilted:std::array{false,true}){
                    const glm::dvec3 Origin(WorldX,YOrigin,0);ExteriorQualityView View{Origin+Eye,{1,0,0},{0,0,1},{0,1,0},640,360,Fov,Near,4};
                    if(Tilted){View.Forward=glm::normalize(glm::dvec3(1,.25,.3));View.Right=glm::normalize(glm::cross(View.Forward,glm::dvec3(0,1,0)));
                        View.Up=glm::cross(View.Right,View.Forward);}
                    const bool Optimistic=IsExteriorQualityAllowed(View,Origin,Interior,Payload.MaximumError,false);
                    const bool Actual=IsExteriorQualityAllowed(View,Origin,Full,Built.Metrics.TotalError);
                    Require(Optimistic||!Actual,"optimistic quality rejection discarded an accepted actual constrained mesh");
                    Rejections+=!Optimistic;Outside+=Eye.x==64&&Optimistic;
                }
            const glm::dvec3 Origin(0,YOrigin,0);ExteriorQualityView View{Origin+glm::dvec3(-128,80,16),{1,0,0},{0,0,1},{0,1,0},640,360,70,.1,4};
            Require(IsExteriorQualityAllowed(View,Origin,Interior,Payload.MaximumError,false),"far in-view valid interior rejected");
            View.Position=Origin+glm::dvec3(16,16,16);
            Require(!IsExteriorQualityAllowed(View,Origin,Interior,Payload.MaximumError,false),"near-plane over-bound interior was not rejected after camera change");
            View.Position=Origin+glm::dvec3(64,16,16);
            Require(IsExteriorQualityAllowed(View,Origin,Interior,Payload.MaximumError,false),"out-of-view interior was treated as guaranteed in-view failure");
        }
        std::stop_source Stop;Stop.request_stop();ExteriorHeightPayload P;
        Require(!GetExteriorInteriorBounds(P,{}, {},0,Stop.get_token())&&Rejections&&Outside,"preflight missed cancellation/in-view/out-of-view controls");
        std::cout<<"[Terrain:ExteriorQuality] actual constrained containment/totalerror/nearplane/float/viewchange rejection implication PASS\n";
    }
    void SourceVisualQueryDomainBoundaries(){
        std::vector<SampleBox>Domains;
        for(int Z=-16;Z<16;++Z)for(int X=-16;X<16;++X)
            Domains.push_back({{X*32,-64,Z*32},{X*32+32,96,Z*32+32}});
        // Nonuniform nested boxes exercise prefix maxima rather than relying
        // on the current uniform32-cell fallback-island implementation.
        Domains[3]={{-900,-32,-70},{800,64,70}};
        Domains[29]={{-800,100,-800},{-799,101,800}};
        SourceVisualQueryDomains Index;Index.Capture(Domains);
        std::size_t OriginalChecks{},IndexedChecks{},Positive{},Negative{};
        for(double Spacing:std::array{.125,1.,1.3})for(unsigned N=0;N<160;++N){
            const VisualTileKey Target{std::int64_t(N*17%40)-20,0,std::int64_t(N*23%40)-20,std::uint8_t(N%5)};
            const VisualTileKey Volume{std::int64_t(N*7%24)-12,std::int64_t(N%5)-2,std::int64_t(N*11%24)-12,std::uint8_t((N/3)%5)};
            const auto A=Target.Minimum(Spacing);const auto Width=Target.Span()*Spacing;
            const auto Pad=.25*Volume.Stride()*Spacing+128*std::numeric_limits<float>::epsilon()*(1+glm::length(glm::abs(A))+Width);
            const auto Predicate=[&](const auto&D){return GetExteriorVolumeIntersection(Volume,D)>0&&
                A.x<=D.MaxExclusive.X*Spacing+Pad&&D.Min.X*Spacing<=A.x+Width+Pad&&
                A.z<=D.MaxExclusive.Z*Spacing+Pad&&D.Min.Z*Spacing<=A.z+Width+Pad;};
            const bool Expected=std::ranges::any_of(Domains,[&](const auto&D){++OriginalChecks;return Predicate(D);});
            const bool Actual=Index.Any(Domains,{A.x,A.z},{A.x+Width,A.z+Width},Spacing,Pad,[&](const auto&D){++IndexedChecks;return Predicate(D);});
            Require(Expected==Actual,"query domain index changed the exact negative dependency/3D intersection predicate");
            Positive+=Actual;Negative+=!Actual;
        }
        Require(Positive&&Negative&&IndexedChecks<OriginalChecks,"query domain controls missed true/false outputs or reduced complete-predicate work");
        std::vector<SampleBox>Boundary{{{-32,-64,-32},{0,-32,0}},{{0,0,0},{32,32,32}},{{-1000,-1,-1000},{1000,1,1000}}};
        Index.Capture(Boundary);
        for(double Spacing:std::array{.1,1.,1.3})for(double Pad:std::array{0.,.25,1e-8})for(double Edge:std::array{-32.,0.,32.})
            for(double X:std::array{std::nextafter(Edge*Spacing+Pad,-std::numeric_limits<double>::infinity()),Edge*Spacing+Pad,
                std::nextafter(Edge*Spacing+Pad,std::numeric_limits<double>::infinity())}){
                const VisualTileKey Volume{0,0,0,0};const auto Predicate=[&](const auto&D){return GetExteriorVolumeIntersection(Volume,D)>0&&
                    X<=D.MaxExclusive.X*Spacing+Pad&&D.Min.X*Spacing<=X+Pad&&
                    X<=D.MaxExclusive.Z*Spacing+Pad&&D.Min.Z*Spacing<=X+Pad;};
                Require(Index.Any(Boundary,{X,X},{X,X},Spacing,Pad,Predicate)==std::ranges::any_of(Boundary,Predicate),
                    "closed contact/negative-coordinate/float boundary or Y-cut result changed");
            }
        Boundary[1]={{2048,0,2048},{2080,32,2080}};Index.Capture(Boundary);
        const auto AtOrigin=[](const auto&D){return D.Min.X<=0&&D.MaxExclusive.X>=0&&D.Min.Z<=0&&D.MaxExclusive.Z>=0;};
        Require(Index.Any(Boundary,{0,0},{0,0},1,0,AtOrigin)==std::ranges::any_of(Boundary,AtOrigin),"fresh domain query reused mutated interval facts");
        SourceVisualQueryDomains Empty;std::span<const SampleBox>None;Empty.Capture(None);
        Require(!Empty.Any(None,{0,0},{32,32},1,0,[](const auto&){return true;}),"empty domain index invented a dependency");
        Domains.push_back({{0,0,0},{32,32,32}});Index.Capture(Domains);std::size_t Calls{};
        Require(!Index.Any(Domains,{0,0},{0,0},1,0,[&](const auto&){++Calls;return false;})&&Calls==Domains.size(),"domain capacity overflow did not evaluate the complete original oracle");
        Index.Capture(Boundary);auto Other=Boundary;Calls=0;
        Require(!Index.Any(Other,{0,0},{0,0},1,0,[&](const auto&){++Calls;return false;})&&Calls==Other.size(),"foreign domain identity reused interval facts");
        std::cout<<"[Terrain:SourceQuery] exact domain index/3D-Y/closed-float/negative/mutation/empty/overflow controls PASS checks "<<IndexedChecks<<"/"<<OriginalChecks<<'\n';
    }
    void ExteriorObserverDiagnosticParity(){
#if defined(GARGANTUAN_WORK_TRACE)
        auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"observer-diagnostic-parity")));
        const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"observer-diagnostic-v1",-8192,-8192,8192,8192,-16,64,.25,.125,0,6,{}};
        Take(Source->ConfigureExteriorHeight(D));
        using Failure=SourceExteriorObserverDiagnostic::Failure;
        constexpr std::array Expected{Failure::None,Failure::Unknown,Failure::Invalid,Failure::Nonpositive,Failure::Exception,Failure::None};
        for(unsigned Mode=0;Mode<Expected.size();++Mode){
            std::vector<SamplePoint>OriginalReads,ObservedReads;
            const auto Reader=[&](auto&Reads){return std::function<std::optional<Sample>(SamplePoint)>([&Reads,Mode](SamplePoint Point)->std::optional<Sample>{
                Reads.push_back(Point);
                if(Point==SamplePoint{0,7,0}){
                    if(Mode==1)return {};
                    if(Mode==2)return Sample{1,1};
                    if(Mode==3)return Sample{0,0};
                    if(Mode==4)throw std::runtime_error("original verified read failure");
                }
                return Sample{1,0};
            });};
            auto Original=Reader(OriginalReads),Observed=Reader(ObservedReads);
            if(Mode==5){Original={};Observed={};}
            SourceExteriorObserverDiagnostic Diagnostic;
            const auto A=ProveSourceExteriorObserver(*Source,{0,2,0},Original);
            const auto B=ObserveSourceExteriorObserver(*Source,{0,2,0},Observed,Diagnostic);
            Require(A.Status==B.Status&&A.SamplesRead==B.SamplesRead&&OriginalReads==ObservedReads,
                "observer diagnostics changed original read order/count/result");
            Require(Diagnostic.Failed==Expected[Mode],"observer diagnostic failure kind is not the original first refusal");
            if(Mode>0&&Mode<5)Require(Diagnostic.Point==SamplePoint{0,7,0}&&ObservedReads.back()==Diagnostic.Point,
                "observer diagnostics reread or lost first failing sample");
        }
        std::cout<<"[Terrain:ExteriorObserverDiagnostic] exact original read order/count/status and unknown/invalid/nonpositive/exception/empty controls PASS\n";
#else
        throw std::runtime_error("observer diagnostic parity requires optional work tracing");
#endif
    }
    void SourceVisualTypedCollectionRace(){
        struct Work:SourceVisualWorkCompletion{unsigned Stage{};std::shared_ptr<const int>Height;int Plan{};};
        auto Baseline=std::make_shared<const int>(27);std::size_t BaselineCalls{},TypedCalls{};
        for(unsigned Stage=0;Stage<4;++Stage){
            auto Slot=std::make_shared<Work>();Slot->Stage=Stage;Slot->Plan=19;
            if(!Stage)Slot->Height=std::make_shared<const int>(32);
            const auto Pin=Slot;auto LiveHeight=Baseline;
            const auto IsBaseline=[](const Work&W){return W.Stage==0;};
            const auto Admit=[&](const auto&Job){++BaselineCalls;LiveHeight=Job->Height;};
            Require(!CollectSourceVisualBaseline(Slot,IsBaseline,Admit)&&Slot==Pin&&LiveHeight==Baseline,
                "unfinished work entered baseline admission");
            // Deterministic actual race order: the typed collector first
            // observes unfinished, then completion precedes the generic poll.
            const bool TypedSawDone=Slot->Done.load(std::memory_order_acquire);Require(!TypedSawDone,"late-finish fixture setup failed");
            Slot->Finish();const bool Collected=CollectSourceVisualBaseline(Slot,IsBaseline,Admit);
            if(!Stage)Require(Collected&&!Slot&&LiveHeight&&*LiveHeight==32,"completed baseline did not retain ordinary collection");
            else{
                Require(!Collected&&Slot==Pin&&LiveHeight==Baseline&&Slot->Plan==19,
                    "late Plan/Build/proof was consumed as a null baseline or lost its typed owner");
                // The stage-unaware historical path would have erased it.
                auto HistoricalHeight=LiveHeight;HistoricalHeight=Pin->Height;Require(!HistoricalHeight,"negative control no longer reproduces lost numerical data");
                auto Typed=std::move(Slot);++TypedCalls;
                Require(Typed->Done.load(std::memory_order_acquire)&&Typed->Plan==19&&LiveHeight==Baseline,
                    "next typed collection lost completed metadata or changed the canonical numerical payload");
            }
        }
        Require(BaselineCalls==1&&TypedCalls==3,"typed completion crossed collector families");
        std::cout<<"[Terrain:TypedCollection] unfinished-before/Done-after race; baseline vs Plan/Build/proof; negative loss control; retained typed owner and numerical payload PASS\n";
    }
    void SourceVisualBatchSelectionBoundaries(){
        std::set<VisualTileKey>Keys;for(std::int64_t X=-32;X<33;++X)Keys.insert({X,0,0,0,VisualTileKind::ExteriorHeight});
        std::optional<VisualTileKey>Cursor;std::set<VisualTileKey>Seen;std::size_t Calls{};
        for(unsigned Step=0;Step<5;++Step){
            const auto Count=VisitSourceVisualBatchCandidates(Keys,Cursor,16,[&](auto K){Seen.insert(K);++Calls;return true;});
            Require(Count==16,"batch service exceeded or lost its fixed visit quota");
        }
        Require(Seen==Keys&&Calls==80,"bounded batch cursor starved unchanged membership");
        const auto Removed=*Cursor;Keys.erase(Removed);Keys.insert({-100,0,0,0,VisualTileKind::ExteriorHeight});Seen.clear();
        for(unsigned Step=0;Step<5;++Step)VisitSourceVisualBatchCandidates(Keys,Cursor,16,[&](auto K){Require(Keys.contains(K),"erased scheduling key was reused");Seen.insert(K);return true;});
        Require(Seen==Keys,"inserted key before an erased cursor did not receive bounded service");
        const auto Prior=Cursor;Calls=0;
        Require(!VisitSourceVisualBatchCandidates(Keys,Cursor,0,[&](auto){++Calls;return true;})&&Cursor==Prior&&!Calls,
            "zero service quota changed its cursor or evaluated readiness");
        std::set<VisualTileKey>Empty;Require(!VisitSourceVisualBatchCandidates(Empty,Cursor,16,[&](auto){++Calls;return true;})&&!Calls,
            "empty batch selection visited an absent key");
        Calls=0;const auto Count=VisitSourceVisualBatchCandidates(Keys,Cursor,16,[&](auto){return ++Calls<3;});
        Require(Count==3&&Calls==3,"filled sibling batch failed to stop before further predicates");
        // A cursor is never a cached decision. Changed readiness must be read
        // again when that key is reached, including a full membership wrap.
        const auto Target=*Cursor;bool Ready=false,Observed=false;
        VisitSourceVisualBatchCandidates(Keys,Cursor,Keys.size(),[&](auto K){if(K==Target){Observed=true;Require(!Ready,"test readiness setup changed");}return true;});
        Require(Observed,"full cycle omitted cursor key");Ready=true;Observed=false;
        VisitSourceVisualBatchCandidates(Keys,Cursor,Keys.size(),[&](auto K){if(K==Target){Observed=Ready;}return true;});
        Require(Observed,"scheduling cursor retained an obsolete readiness result");
        std::set<VisualTileKey>Sparse;for(std::int64_t X=0;X<129;++X)Sparse.insert({X,0,0,0,VisualTileKind::ExteriorHeight});
        std::optional<VisualTileKey>SparseCursor;std::size_t Exact{},Metadata{};bool Found{};
        VisitSourceVisualBatchCandidates(Sparse,SparseCursor,GetSourceVisualPlanDiscoveryWindow(16,true),[&](auto K){
            ++Metadata;if(K.X<124)return true;++Exact;Found|=K.X==127;return Exact<4;
        });
        Require(Found&&Metadata==128&&Exact==4&&SparseCursor->X==127,
            "broad sparse discovery failed ready-tail service or skipped the exact-probe quota boundary");
        Exact=0;VisitSourceVisualBatchCandidates(Sparse,SparseCursor,128,[&](auto K){++Exact;return false;});
        Require(Exact==1&&SparseCursor->X==128,"filled exact-probe quota skipped its next eligible candidate");
        std::cout<<"[Terrain:SourceBatchSelection] bounded visits/fairness/wrap/insert/erase/stop/fresh-read controls PASS\n";
    }
    void SourceVisualHeightContactBoundaries(){
        const GridSpec Grid{};
        const ExteriorHeightDefinition Definition{ExteriorHeightProvider::Procedural,"query-contacts-v1",-32768,-32768,32768,32768,-16,48,44,1.04,0,1,{}};
        const auto Make=[&](std::int64_t X,std::int64_t Z,std::uint8_t L){return ExteriorRenderKey({X,Z,L},Definition,Grid);};
        // Frozen original structural predicate, independent of the production
        // visitor and its final contact filter. Include corner-only contacts.
        const auto Touches=[](VisualTileKey A,VisualTileKey B){const auto X=A.Span(),Y=B.Span();
            return A.X*X<=(B.X+1)*Y&&B.X*Y<=(A.X+1)*X&&A.Z*X<=(B.Z+1)*Y&&B.Z*Y<=(A.Z+1)*X;};
        const auto Edge=[](VisualTileKey K,VisualTileKey O){const auto A=K.Span(),B=O.Span();
            const auto X=std::min((K.X+1)*A,(O.X+1)*B)-std::max(K.X*A,O.X*B);
            const auto Z=std::min((K.Z+1)*A,(O.Z+1)*B)-std::max(K.Z*A,O.Z*B);
            return (X==0&&Z>0)||(Z==0&&X>0);};
        std::size_t Cases{},BruteChecks{},Probes{},OverflowRows{};
        const auto Check=[&](const std::set<VisualTileKey>&Keys,bool Indexed,bool MissingMemo=false,bool OverflowMemo=false){
            ++Cases;std::vector<std::pair<VisualTileKey,VisualTileKey>>Expected,Actual;
            std::map<VisualTileKey,std::vector<VisualTileKey>>Peers;
            for(const auto&A:Keys)for(const auto&B:Keys){++BruteChecks;if(A!=B&&Touches(A,B))Peers[A].push_back(B);
                if(A<B&&Touches(A,B))Expected.emplace_back(A,B);}
            const auto Visits=VisitSourceVisualHeightContacts(Keys,Make,[&](auto A,auto B){Require(A<B,"contact visitor changed original endpoint ordering");Actual.emplace_back(A,B);});
            Probes+=Visits.MembershipProbes;std::ranges::sort(Actual);
            Require(Actual==Expected&&Visits.Pairs==Expected.size()&&Visits.Indexed==Indexed,"bounded contacts differ from original whole-set closed contact graph");
            Require(!Indexed||Visits.MembershipProbes<=9*(VisualTileKey::MaximumLevel+1)*Keys.size(),"dyadic contact membership probes exceeded the per-level bound");
            if(Indexed&&Keys.size()==MaximumSourceVisualQueryHeights)
                Require(Visits.MembershipProbes<Keys.size()*Keys.size()/8,"uniform maximum-sized contact fixture retained quadratic probing");
            std::map<VisualTileKey,unsigned>Memo;
            for(const auto&K:Keys)Memo.emplace(K,0);
            if(MissingMemo&&!Keys.empty())Memo.erase(*Keys.rbegin());
            if(OverflowMemo)for(std::size_t N=0;Memo.size()<=SourceVisualQuery::MaximumRecords;++N)Memo.emplace(VisualTileKey{std::int64_t(N),0,0,0},0);
            SourceVisualQuery Query;
            for(unsigned Mode=0;Mode<4;++Mode){
                Query.Capture(Memo);Query.CaptureHeightContacts(Keys,Make);
                std::map<VisualTileKey,std::uint64_t>Versions;
                std::map<VisualTileKey,bool>Current,HeightReady,Compatible;
                std::size_t N{};for(const auto&K:Keys){Versions[K]=++N;Current[K]=Mode!=1||N%5!=0;HeightReady[K]=N%3!=0;}
                std::set<std::tuple<VisualTileKey,VisualTileKey,std::uint64_t>>Witness;
                N=0;for(const auto&[A,B]:Expected){if((++N&1)!=0)Witness.emplace(A,B,Versions[B]);else Witness.emplace(B,A,Versions[A]);}
                // Version represents the immutable prepared plan, including
                // its material layout. Fresh queries must reject stale or
                // missing forward/backward witnesses after either changes.
                if(Mode==2&&!Keys.empty())++Versions[*Keys.rbegin()];
                if(Mode==3&&!Expected.empty()){const auto&[A,B]=Expected.back();Witness.erase({A,B,Versions[B]});Witness.erase({B,A,Versions[A]});}
                const auto HasWitness=[&](auto A,auto B){return Witness.contains({A,B,Versions[B]})||Witness.contains({B,A,Versions[A]});};
                std::map<VisualTileKey,unsigned>PlanCalls;
                for(const auto&K:Keys){
                    std::vector<VisualTileKey>ExpectedOrder,ActualOrder;
                    const auto Native=Query.AllHeightNeighbors(K,[&](auto O){ActualOrder.push_back(O);return true;});
                    const bool RowIndexed=Indexed&&!MissingMemo&&!OverflowMemo&&Peers[K].size()<=12;
                    Require(Native.has_value()==RowIndexed,"contact row accepted partial/overflow/missing membership");
                    if(RowIndexed)Require(*Native&&ActualOrder==Peers[K],"contact row lost a corner peer or changed full-key peer order");
                    else if(Indexed&&!MissingMemo&&!OverflowMemo)++OverflowRows;
                    ActualOrder.clear();
                    bool Original=Current[K];if(Original)for(const auto&O:Peers[K]){ExpectedOrder.push_back(O);if(!Current[O]||!HasWitness(K,O)){Original=false;break;}}
                    const auto Value=[&]{if(!Query.Check(K,SourceVisualQueryFact::Plan,[&]{++PlanCalls[K];return Current[K];}))return false;
                        const auto Peer=[&](auto O){ActualOrder.push_back(O);
                            return Query.Check(O,SourceVisualQueryFact::Plan,[&]{++PlanCalls[O];return Current[O];})&&HasWitness(K,O);};
                        if(const auto Result=Query.AllHeightNeighbors(K,Peer))return *Result;
                        for(const auto&O:Peers[K])if(!Peer(O))return false;return true;};
                    const bool Optimized=Query.Check(K,SourceVisualQueryFact::Compatible,Value);
                    Require(Optimized==Original&&ActualOrder==ExpectedOrder,"contact currentness/material witness result or early-rejection peer order changed");
                    Compatible[K]=Optimized;
                    if(!MissingMemo&&!OverflowMemo){const auto Calls=PlanCalls;
                        Require(Query.Check(K,SourceVisualQueryFact::Compatible,Value)==Original&&PlanCalls==Calls,"structural lookup rearmed a memoized role predicate");}
                }
                if(!MissingMemo&&!OverflowMemo)for(const auto&[K,Count]:PlanCalls)Require(Count==1,"contact query repeated a plan-current predicate");
                const auto Count=[&](const auto&Contacts){std::pair<std::size_t,std::size_t>R{};
                    for(const auto&[K,O]:Contacts)if(Edge(K,O)){++R.first;R.second+=HeightReady[K]&&HeightReady[O]&&Compatible[K];}return R;};
                Require(Count(Actual)==Count(Expected),"contact interface totals or oriented readiness counts changed");
            }
        };
        Check({},true);
        std::set<VisualTileKey>Corners{Make(-1,-1,0),Make(0,-1,0),Make(-1,0,0),Make(0,0,0)};Check(Corners,true);
        std::set<VisualTileKey>Levels;for(unsigned L=0;L<=6;++L){Levels.insert(Make(3*L,3*L,std::uint8_t(L)));Levels.insert(Make(3*L+1,3*L,std::uint8_t(L)));}Check(Levels,true);
        const std::array<ExteriorHeightKey,3>Required{{{0,0,0},{4,-4,0},{-3,2,0}}};
        for(double Distance:{64.,256.,1024.,4096.}){const auto Plan=Take(BuildExteriorHeightPlan(Definition,Grid,{-17.25,30,33.5},Distance,Required,1024,1536,GetExteriorHeightPlanWorkBytes(1024,1536)));
            std::set<VisualTileKey>Keys;std::size_t N{};for(const auto&L:Plan.Leaves)if(!L.VolumeFallback&&++N%11)Keys.insert(Make(L.Key.X,L.Key.Z,L.Key.Level));Check(Keys,true);}
        // Deliberately unbalanced neighbors overflow a coarse row. Its late
        // peers remain obligations, via the exhaustive fallback, not truncation.
        std::set<VisualTileKey>Unbalanced{Make(0,0,4)};for(int Z=0;Z<16;++Z)Unbalanced.insert(Make(16,Z,0));Check(Unbalanced,true);
        Require(OverflowRows>0,"contact row overflow fallback fixture did not exercise a coarse/fine fanout");
        std::set<VisualTileKey>Full;for(int X=-16;X<16;++X)for(int Z=-16;Z<16;++Z)Full.insert(Make(X,Z,0));Check(Full,true);
        Full.insert(Make(16,0,0));Check(Full,true);
        for(int X=-32;X<32;++X)for(int Z=-16;Z<16;++Z)Full.insert(Make(X,Z,0));Check(Full,true);
        Full.insert(Make(32,0,0));Check(Full,false);
        auto WrongChart=Corners;auto Wrong=*WrongChart.begin();WrongChart.erase(Wrong);++Wrong.Y;WrongChart.insert(Wrong);Check(WrongChart,false);
        Check(Corners,true,true);Check(Corners,true,false,true);
        std::set<VisualTileKey>Changed{Make(-1,-1,0),Make(0,-1,0)};std::map<VisualTileKey,unsigned>Memo;
        SourceVisualQuery Query;
        for(unsigned Change=0;Change<3;++Change){
            if(Change==1)Changed.insert(Make(0,0,0));if(Change==2)Changed.erase(Make(0,-1,0));
            Memo.clear();for(const auto&K:Changed)Memo.emplace(K,0);Query.Capture(Memo);Query.CaptureHeightContacts(Changed,Make);
            std::vector<VisualTileKey>Expected,Actual;for(const auto&K:Changed)if(K!=Make(-1,-1,0)&&Touches(K,Make(-1,-1,0)))Expected.push_back(K);
            const auto Result=Query.AllHeightNeighbors(Make(-1,-1,0),[&](auto O){Actual.push_back(O);return true;});
            Require(Result&&*Result&&Actual==Expected,"fresh query retained stale added/removed corner membership");
        }
        std::cout<<"[Terrain:SourceContacts] Cases="<<Cases<<" OriginalPairChecks="<<BruteChecks<<" MembershipProbes="<<Probes<<" OverflowRows="<<OverflowRows
            <<" exact contacts/corners/currentness/material/order/fallback PASS\n";
    }
    void SourceVisualVolumeCandidateBoundaries(){
        std::vector<VisualTileKey>Keys{{-1,-2,0,0},{-1,0,0,0},{-1,4,0,0},{2,0,0,0},{0,0,0,1},{128,0,0,0}};
        std::vector<SampleBox>Boxes{{{-64,-128,-32},{128,96,64}},{{-64,128,-32},{0,160,64}},{{4096,0,0},{4128,32,32}}};
        SourceVisualQuery Query;
        {
            SourceVisualQuery Empty;unsigned Calls{};
            const auto Far=Empty.AllVolumeCandidates(Keys,Boxes,{-16000,-16000},{-15968,-15968},1,.0001,[&](auto){++Calls;return false;});
            Require(Far&&*Far&&!Calls&&Empty.VolumeKeysCaptured&&!Empty.VolumeIndexBuilt&&!Empty.VolumeMaskCapacity,
                "empty padded domain query allocated a relation, invoked a callback or failed exact exclusion");
            bool Upper{};const auto Near=Empty.AllVolumeCandidates(Keys,Boxes,{-32,0},{0,32},1,.0001,[&](auto K){Upper|=K.Y==4;return true;});
            Require(Near&&*Near&&Upper&&Empty.VolumeIndexBuilt&&Empty.VolumeMaskCapacity,
                "empty-domain discovery became a stale positive/all-Y membership certificate");
            auto Invalid=Keys;Invalid[0].Kind=VisualTileKind::ExteriorHeight;
            Require(!Empty.AllVolumeCandidates(Invalid,Boxes,{-16000,-16000},{-15968,-15968},1,.0001,[](auto){return true;}),
                "empty-domain path falsely certified an unsupported complete key chart");
            Empty.Capture(std::map<VisualTileKey,unsigned>{});
            Require(!Empty.VolumeKeysCaptured&&!Empty.VolumeIndexBuilt,"fresh query retained old geometry chart authority");
        }
        for(const double Spacing:{.5,1.,2.})for(const double X:{-128.,-64.,-32.,0.,31.,63.,127.,4096.}){
            const std::array<double,2>Low{X,-16},High{X+32,16};const double Round=.0001;
            std::vector<VisualTileKey>Expected,Actual;
            const auto Exact=[&](VisualTileKey K){const auto Pad=.25*K.Stride()*Spacing+Round;
                return std::ranges::any_of(Boxes,[&](const auto&B){return GetExteriorVolumeIntersection(K,B)&&
                    Low[0]<=B.MaxExclusive.X*Spacing+Pad&&B.Min.X*Spacing<=High[0]+Pad&&
                    Low[1]<=B.MaxExclusive.Z*Spacing+Pad&&B.Min.Z*Spacing<=High[1]+Pad;});};
            for(const auto&K:Keys)if(Exact(K))Expected.push_back(K);
            const auto Indexed=Query.AllVolumeCandidates(Keys,Boxes,Low,High,Spacing,Round,[&](auto K){if(Exact(K))Actual.push_back(K);return true;});
            Require(Indexed&&*Indexed&&Actual==Expected,"volume candidate index omitted/reordered an exact all-Y/domain negative dependency");
        }
        Require(Query.VolumeMaskCapacity*sizeof(std::uint64_t)<=SourceVisualQuery::MaximumVolumeIndexBytes,
            "volume query index exceeded its explicit transient allowance");
        // Wide domains retain remote-XZ volume leaves too; proximity to the
        // height itself is not a sufficient negative membership predicate.
        bool Remote{},Upper{};
        Require(Query.AllVolumeCandidates(Keys,Boxes,{-32,0},{0,32},1,.0001,[&](auto K){Remote|=K.X==2;Upper|=K.Y==4;return true;}).value_or(false)&&Remote&&Upper,
            "volume query erased wide-domain or upper-Y support");
        unsigned Calls{};const auto Failed=Query.AllVolumeCandidates(Keys,Boxes,{-32,0},{0,32},1,.0001,[&](auto){++Calls;return false;});
        Require(Failed&&!*Failed&&Calls==1,"volume index did not preserve original first-failure short circuit");
        Keys.push_back({-1,-3,0,0});Boxes.push_back({{-32,-96,0},{0,-64,32}});Query.Capture(std::map<VisualTileKey,unsigned>{});
        bool Inserted{};Require(Query.AllVolumeCandidates(Keys,Boxes,{-32,0},{0,32},1,.0001,[&](auto K){Inserted|=K.Y==-3;return true;}).value_or(false)&&Inserted,
            "fresh query missed a newly inserted negative dependency");
        auto Invalid=Keys;Invalid[0].Kind=VisualTileKind::ExteriorHeight;
        Require(!Query.AllVolumeCandidates(Invalid,Boxes,{-32,0},{0,32},1,.0001,[](auto){return true;}),"invalid chart must use the exhaustive original predicate");
        // Inspect the complete relation, not just a few successful targets.
        // Unequal/overlapping boxes, negative coordinates and all-Y volumes
        // must produce exactly the same bits as exhaustive 3D intersection.
        std::vector<SampleBox>ManyBoxes;std::vector<VisualTileKey>ManyKeys;
        for(int X=-16;X<16;++X)for(int Z=-8;Z<8;++Z)
            ManyBoxes.push_back({{X*32,-1024+(X%3)*32,Z*32},{X*32+32+(Z%3+3)*8,1024-(Z%3)*32,Z*32+32}});
        ManyBoxes.push_back({{-4096,-4096,-4096},{4096,4096,4096}});
        for(int N=0;N<1200;++N)ManyKeys.push_back({(N*17%131)-65,(N*19%89)-44,(N*23%127)-63,std::uint8_t(N%6)});
        Query.Capture(std::map<VisualTileKey,unsigned>{});
        Require(Query.CaptureVolumeDomains(ManyKeys,ManyBoxes),"bounded full volume relation did not construct");
        std::size_t Intersections{};
        for(std::size_t D=0;D<ManyBoxes.size();++D)for(std::size_t N=0;N<ManyKeys.size();++N){
            const bool Expected=GetExteriorVolumeIntersection(ManyKeys[N],ManyBoxes[D])!=0;
            const bool Actual=(Query.VolumeDomainMasks[D*Query.VolumeWords+N/64]>>(N%64))&1;
            Require(Expected==Actual,"indexed volume relation lost an exact 3D domain/leaf intersection");Intersections+=Actual;
        }
        Require(Intersections>100,"full volume relation did not exercise positive all-Y/overlapping domains");
        ManyBoxes.pop_back();Query.Capture(std::map<VisualTileKey,unsigned>{});
        Require(Query.CaptureVolumeDomains(ManyKeys,ManyBoxes),"regional volume relation did not construct");
        for(std::size_t D=0;D<ManyBoxes.size();++D)for(std::size_t N=0;N<ManyKeys.size();++N)
            Require(bool((Query.VolumeDomainMasks[D*Query.VolumeWords+N/64]>>(N%64))&1)==
                bool(GetExteriorVolumeIntersection(ManyKeys[N],ManyBoxes[D])),"regional integer pruning changed exact volume relation");
        Query.Capture(std::map<VisualTileKey,unsigned>{});
        Boxes.resize(SourceVisualQueryDomains::MaximumDomains+1);
        Require(!Query.AllVolumeCandidates(Keys,Boxes,{-32,0},{0,32},1,.0001,[](auto){return true;}),"oversized domains must fall back without truncated membership");
        std::cout<<"[Terrain:VolumeQuery] exact candidate parity/order/all-Y/wide-domain/insertion/failure/bounds/fallback PASS\n";
    }
    void SourceVisualHeightReadCandidateBoundaries(){
        ExteriorHeightDefinition Definition{ExteriorHeightProvider::Procedural,"read-candidates",-32768,-32768,32768,32768,-16,128,44,1.04,0,1,{}};
        std::uint64_t Random=0x5b32c1987ULL;std::size_t ExactChecks{},IndexedChecks{},Cases{};
        const auto Next=[&]{Random=Random*6364136223846793005ULL+1442695040888963407ULL;return Random>>32;};
        {
            std::set<VisualTileKey>Set;
            for(unsigned N=0;N<2000;++N)Set.insert({std::int64_t(Next()%100)-50,std::int64_t(Next()%200)-100,std::int64_t(Next()%100)-50,std::uint8_t(N%4)});
            const std::vector<VisualTileKey>Volumes(Set.begin(),Set.end());SourceVisualQuery Query;
            for(unsigned N=0;N<1500;++N){const ExteriorHeightKey H{std::int64_t(Next()%80)-40,std::int64_t(Next()%80)-40,std::uint8_t(N%6)};
                const bool Expected=std::ranges::any_of(Volumes,[&](auto K){return !K.Level&&ExteriorHeightCoreContact(H,{K.X,K.Z,0});});
                const auto Actual=Query.HasVolumeAnchor(Volumes,H);Require(Actual&&*Actual==Expected,"volume anchor lookup lost closed contact, negative coordinates, a level or arbitrary Y support");
            }
            auto Invalid=Volumes;std::ranges::reverse(Invalid);
            Require(!Query.HasVolumeAnchor(Invalid,{0,0,0}),"unordered desired volumes did not preserve original fallback");
            Query.Capture(std::map<VisualTileKey,unsigned>{});
            const std::vector<VisualTileKey>Added{{0,100,0,0}};
            Require(Query.HasVolumeAnchor(Added,{0,0,0}).value_or(false),"fresh anchor scope missed a newly inserted high-Y member");
            Require(!Query.HasVolumeAnchor(Added,{32767,32767,0}),"unknown source chart gained a negative anchor proof");
        }
        for(const auto Shift:{-1,0,1}){const GridSpec Grid{std::int8_t(Shift)};
            const auto Make=[&](auto X,auto Z,auto L){return ExteriorRenderKey({X,Z,L},Definition,Grid);};
            std::set<VisualTileKey>Keys;
            const auto Add=[&](std::int64_t X,std::int64_t Z,std::uint8_t L){if(ExteriorHeightKey{X,Z,L}.IsValid())Keys.insert(Make(X,Z,L));};
            for(unsigned Level=0;Level<=6;++Level){const auto Limit=VisualTileKey::CoordinateLimit/(32LL<<Level);
                for(unsigned N=0;N<90;++N)Add(std::int64_t(Next()%(2*Limit+1))-Limit,std::int64_t(Next()%(2*Limit+1))-Limit,std::uint8_t(Level));
                for(int X=-2;X<=2;++X)for(int Z=-2;Z<=2;++Z)Add(X,Z,std::uint8_t(Level));
                Add(-Limit,-Limit,std::uint8_t(Level));Add(Limit-2,Limit-2,std::uint8_t(Level));
            }
            std::map<VisualTileKey,unsigned>Graph;for(const auto&K:Keys)Graph.emplace(K,0);
            // A retained non-desired height Tile and a volume row share the
            // query, but must not become members of the negative-read chart.
            Graph.emplace(Make(7,9,std::uint8_t(0)),0);Graph.emplace(VisualTileKey{0,0,0,0},0);
            SourceVisualQuery Query;Query.Capture(Graph);Query.CaptureHeightContacts(Keys,Make);
            unsigned Selected{};
            for(const auto&Target:Keys){if(++Selected%7)continue;
                const ExteriorHeightKey H{Target.X,Target.Z,Target.Level};const auto Y=Target.Minimum(Grid.GetSpacing()).y;
                for(const auto Origin:{Y,4194304.,-4194304.}){
                    std::vector<VisualTileKey>Expected,Actual;
                    const auto Exact=[&](auto Peer){return ExteriorHeightReadPotential(Definition,Grid,H,Origin,{Peer.X,Peer.Z,Peer.Level});};
                    for(const auto&K:Keys){++ExactChecks;if(Exact(K))Expected.push_back(K);}
                    const auto Result=Query.AllHeightReadCandidates(Definition,Grid,H,Origin,[&](auto K){
                        ++IndexedChecks;Require(Keys.contains(K),"height read index included retained/non-desired membership");if(Exact(K))Actual.push_back(K);return true;});
                    if(!Result||!*Result||Actual!=Expected){
                        std::cerr<<"[Terrain:HeightReadCandidateFailure] Shift="<<Shift<<" Target="<<Target.X<<','<<Target.Y<<','<<Target.Z<<','<<unsigned(Target.Level)
                            <<" Origin="<<Origin<<" Indexed="<<Query.HeightContactsIndexed<<" Levels="<<Query.HeightReadLevels<<" Expected="<<Expected.size()<<" Actual="<<Actual.size()<<'\n';
                        for(const auto&K:Expected)if(std::ranges::find(Actual,K)==Actual.end())std::cerr<<"[Terrain:HeightReadMissing] "<<K.X<<','<<K.Y<<','<<K.Z<<','<<unsigned(K.Level)<<'\n';
                    }
                    Require(Result&&*Result&&Actual==Expected,"height read candidates omitted/reordered an original possible negative dependency");
                    std::vector<VisualTileKey>Failure;
                    const auto Stop=Query.AllHeightReadCandidates(Definition,Grid,H,Origin,[&](auto K){if(!Exact(K))return true;Failure.push_back(K);return false;});
                    Require(Stop&&!*Stop&&Failure.size()==1&&Failure.front()==Expected.front(),"height read index changed original first rejection order");++Cases;
                }
            }
            auto Invalid=Definition;Invalid.MinimumY=Invalid.MaximumY;
            Require(!Query.AllHeightReadCandidates(Invalid,Grid,{0,0,0},0,[](auto){return true;})&&
                !Query.AllHeightReadCandidates(Definition,Grid,{0,0,0},.1,[](auto){return true;}),"unknown height chart bypassed exhaustive fallback");
            Query.Capture(Graph);Require(!Query.AllHeightReadCandidates(Definition,Grid,{0,0,0},0,[](auto){return true;}),"fresh query reused old desired membership rows");
            const auto Unsupported=Make(32767,32767,std::uint8_t(0));Keys.insert(Unsupported);Graph.emplace(Unsupported,0);
            Query.Capture(Graph);Query.CaptureHeightContacts(Keys,Make);
            Require(!Query.AllHeightReadCandidates(Definition,Grid,{0,0,0},0,[](auto){return true;}),"source-halo fringe did not preserve original unknown/all-peer fallback");
        }
        Require(Cases>900&&IndexedChecks<ExactChecks/2,"height read control did not exercise useful bounded pruning");
        std::cout<<"[Terrain:HeightReadCandidates] Cases="<<Cases<<" ExactChecks="<<ExactChecks<<" CandidateChecks="<<IndexedChecks<<" exact negative/positive/ordering/unknown/signed/global-Y bounds PASS\n";
    }
    void SourceVisualRetirementReadBounds(){
        const ExteriorHeightDefinition Definition{ExteriorHeightProvider::Procedural,"retirement-union",-32768,-32768,32768,32768,-16,128,44,1.04,0,1,{}};
        std::uint64_t Random=0x9bd9720a4fULL;std::size_t Checked{},Skipped{},Contacts{};
        const auto Next=[&]{Random=Random*6364136223846793005ULL+1442695040888963407ULL;return Random>>32;};
        for(const auto Shift:{-1,0,1})for(const auto Y:{-4194304.,-64.,0.,2000000.,4194304.})for(unsigned Case=0;Case<128;++Case){
            const GridSpec Grid{std::int8_t(Shift)};std::array<ExteriorHeightKey,4>Targets;
            ExteriorHeightReadUnion Union;
            for(auto&H:Targets){H.Level=std::uint8_t(Next()%7);const auto Bound=MaximumSampleCoordinate/H.Span()-2;
                H.X=std::int64_t(Next()%(2*Bound+1))-Bound;H.Z=std::int64_t(Next()%(2*Bound+1))-Bound;
                Require(H.IsValid(),"retirement union fixture created an invalid target");Union.Include(Definition,Grid,H,Y);}
            Require(Union.Known&&!Union.Empty,"supported retirement read chart became unknown");
            for(const auto&H:Targets){Require(!Union.Disjoint(H,Grid),"closed self contact escaped retirement read union");++Contacts;}
            for(unsigned N=0;N<32;++N){ExteriorHeightKey Peer;Peer.Level=std::uint8_t(Next()%7);
                const auto Bound=MaximumSampleCoordinate/Peer.Span()-2;
                Peer.X=std::int64_t(Next()%(2*Bound+1))-Bound;Peer.Z=std::int64_t(Next()%(2*Bound+1))-Bound;
                const bool Disjoint=Union.Disjoint(Peer,Grid);Skipped+=Disjoint;
                for(const auto&H:Targets){++Checked;Require(!Disjoint||!ExteriorHeightReadPotential(Definition,Grid,H,Y,Peer),
                    "negative retirement union omitted an original exact numeric read");}
            }
            for(const auto&H:Targets)for(const auto Offset:{-1,1}){auto Peer=H;Peer.X+=Offset;
                if(Peer.IsValid()){++Checked;Require(!Union.Disjoint(Peer,Grid)||!ExteriorHeightReadPotential(Definition,Grid,H,Y,Peer),
                    "retirement union lost a closed edge or floating halo contact");}}
        }
        Require(Skipped&&Contacts&&Checked>100000,"retirement union did not exercise actual positive and negative charts");
        for(unsigned Case=0;Case<5;++Case){ExteriorHeightReadUnion Union;auto Bad=Definition;GridSpec Grid{};ExteriorHeightKey Target{0,0,0};double Y{};
            Union.Include(Definition,Grid,Target,Y);
            if(Case==0)Target.Level=7;else if(Case==1)Y=std::numeric_limits<double>::infinity();else if(Case==2)Bad.MinimumY=Bad.MaximumY;
            else if(Case==3)Y=.1;else Grid.SpacingShift=2;
            Union.Include(Bad,Grid,Target,Y);Require(!Union.Known&&!Union.Disjoint({200,200,0},{}),"unknown read union invented a negative proof");}
        ExteriorHeightReadUnion Union;Union.Include(Definition,{}, {0,0,0},0);
        Require(!Union.Disjoint({200,200,0},{1})&&!Union.Disjoint({0,0,7},{}),"unsupported peer/grid escaped exhaustive fallback");
        SourceVisualQuery Query;std::map<VisualTileKey,unsigned>Graph{{{0,0,0,0},1}};
        Query.RetirementHeightReads=Union;Query.RetirementHeightReadsCaptured=true;Query.Capture(Graph);
        Require(!Query.RetirementHeightReadsCaptured&&Query.RetirementHeightReads.Empty,"query recapture retained old height read geometry");
        Require(sizeof(Query)<=256*1024,"retirement read union exceeded the calibrated query stack ceiling");
        std::cout<<"[Terrain:RetirementReadUnion] ExactChecks="<<Checked<<" NegativeSkips="<<Skipped<<" Contacts="<<Contacts
            <<" dyadic/negative/large-Y/closed/unknown/reset bounds PASS\n";
    }
    void HeightChangeCandidateControls(){
        const auto Broad=[](VisualTileKey A,VisualTileKey B,double S){const auto X=A.Minimum(S),Y=B.Minimum(S);
            const auto W=A.Span()*S,V=B.Span()*S;
            const auto Pad=.25*B.Stride()*S+128*std::numeric_limits<float>::epsilon()*(1+glm::length(glm::abs(X))+glm::length(glm::abs(Y))+W+V);
            return X.x<=Y.x+V+Pad&&Y.x<=X.x+W+Pad&&X.z<=Y.z+V+Pad&&Y.z<=X.z+W+Pad;};
        const ExteriorHeightDefinition D{ExteriorHeightProvider::Procedural,"changed-height-fixture",-8388608,-8388608,8388608,8388608,1,48,44,1.04,0,1,{}};
        std::set<VisualTileKey> Set;
        for(unsigned L=0;L<=6;++L)for(const auto X:{-512,-63,-2,-1,0,1,2,63,512})for(const auto Z:{-512,-2,-1,0,1,2,512}){
            const auto Limit=VisualTileKey::CoordinateLimit/(32*(std::int64_t(1)<<L))+1;
            for(const auto Y:{-Limit,std::int64_t(0),Limit-1}){VisualTileKey K{X,Y,Z,std::uint8_t(L),VisualTileKind::ExteriorHeight};
                if(K.IsValid()&&ExteriorHeightKey{K.X,K.Z,K.Level}.IsValid())Set.insert(K);}}
        const std::vector<VisualTileKey> Changes(Set.begin(),Set.end());const SourceHeightChangeCandidates Indexed(Changes);
        std::size_t Cases{},FullChecks{},IndexedChecks{};
        for(const int Shift:{-1,0,1}){const GridSpec Grid{std::int8_t(Shift)};
            for(unsigned L=0;L<=6;++L)for(const auto X:{-1024,-7,-1,0,1,7,1024})for(const auto Z:{-1024,-1,0,1,1024}){
                VisualTileKey Target{X,0,Z,std::uint8_t(L),VisualTileKind::ExteriorHeight};if(!Target.IsValid())continue;
                for(unsigned Mode=0;Mode<3;++Mode){const auto Predicate=[&](auto K){const bool B=Broad(Target,K,Grid.GetSpacing());
                    const bool R=ExteriorHeightReadPotential(D,Grid,{Target.X,Target.Z,Target.Level},Target.Minimum(Grid.GetSpacing()).y,{K.X,K.Z,K.Level});
                    return Mode==0?B:Mode==1?R:B||R;};
                    const bool Expected=std::ranges::any_of(Changes,[&](auto K){++FullChecks;return Predicate(K);});
                    const bool Actual=Indexed.Any(Target,&D,Grid,[&](auto K){++IndexedChecks;return Predicate(K);});
                    Require(Expected==Actual,"height change candidate exclusion changed an exact dependency result");++Cases;
                    std::size_t ExpectedMatches{},ActualMatches{};
                    for(const auto K:Changes)ExpectedMatches+=Predicate(K);
                    Indexed.Any(Target,&D,Grid,[&](auto K){ActualMatches+=Predicate(K);return false;});
                    if(ExpectedMatches!=ActualMatches)std::cerr<<"[Terrain:HeightChanges] Mismatch Target="<<Target.X<<","<<Target.Y<<","<<Target.Z
                        <<" Level="<<L<<" Shift="<<Shift<<" Mode="<<Mode<<" Expected="<<ExpectedMatches<<" Actual="<<ActualMatches<<"\n";
                    Require(ExpectedMatches==ActualMatches,"height change candidate exclusion omitted a later exact dependency");
                }
            }
        }
        auto Unsorted=Changes;std::ranges::reverse(Unsorted);const SourceHeightChangeCandidates Fallback(Unsorted);
        std::size_t Calls{};const VisualTileKey Target{0,0,0,0,VisualTileKind::ExteriorHeight};
        Require(!Fallback.Any(Target,&D,GridSpec{},[&](auto){++Calls;return false;})&&Calls==Changes.size(),"unsorted height changes lost exhaustive fallback");
        auto Bad=D;Bad.MaximumY=std::numeric_limits<double>::infinity();Calls=0;
        Require(!Indexed.Any(Target,&Bad,GridSpec{},[&](auto){++Calls;return false;})&&Calls==Changes.size(),"unknown height chart certified a candidate exclusion");
        Require(!SourceHeightChangeCandidates({}).Any(Target,&D,GridSpec{},[](auto){return true;}),"empty height changes invented a dependency");
        const std::array EdgeChanges{VisualTileKey{-512,0,0,6,VisualTileKind::ExteriorHeight}};
        Require(EdgeChanges[0].IsValid()&&!ExteriorHeightKey{-512,0,6}.IsValid(),"height halo edge fixture no longer distinguishes address domains");
        Calls=0;Require(SourceHeightChangeCandidates(EdgeChanges).Any(Target,&D,GridSpec{},[&](auto K){++Calls;
            return ExteriorHeightReadPotential(D,GridSpec{},{0,0,0},0,{K.X,K.Z,K.Level});})&&Calls==1,
            "valid visual key with invalid height halo lost exhaustive unknown dependency");
        std::cout<<"[Terrain:HeightChanges] Cases="<<Cases<<" ReferenceChecks="<<FullChecks<<" CandidateChecks="<<IndexedChecks<<" signed/level/large-Y/spacing/fallback parity PASS\n";
        // Repeatable numerical invalidation shape, not a gameplay timing claim.
        // No early match: compare ALL exact contacts, including later peers.
        std::set<VisualTileKey> Sparse;
        for(std::int64_t I=0;I<583;++I)Sparse.insert({I%53-26,0,I/53-5,std::uint8_t(I%4),VisualTileKind::ExteriorHeight});
        const std::vector<VisualTileKey> Peers(Sparse.begin(),Sparse.end());const SourceHeightChangeCandidates Filter(Peers);
        std::array<std::size_t,2> Hits{},Checks{};std::array<double,2> Milliseconds{};
        for(unsigned Run=0;Run<6;++Run)for(unsigned Turn=0;Turn<2;++Turn){const unsigned Mode=(Run+Turn)%2;
            const auto Start=std::chrono::steady_clock::now();
            for(std::int64_t I=0;I<2048;++I){const VisualTileKey T{I%64-32,0,I/64-16,std::uint8_t(I%4),VisualTileKind::ExteriorHeight};
                const auto Exact=[&](auto K){++Checks[Mode];Hits[Mode]+=Broad(T,K,1)||ExteriorHeightReadPotential(D,GridSpec{},
                    {T.X,T.Z,T.Level},0,{K.X,K.Z,K.Level});return false;};
                if(Mode)Filter.Any(T,&D,GridSpec{},Exact);else std::ranges::any_of(Peers,Exact);
            }
            Milliseconds[Mode]+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-Start).count();
        }
        Require(Hits[0]==Hits[1]&&Checks[1]<Checks[0],"height invalidation workload lost exact contacts or excluded no work");
        std::cout<<"[Terrain:HeightChanges] Targets=2048 Changes="<<Peers.size()<<" Repetitions=6 ReferenceMs="<<Milliseconds[0]
            <<" CandidateMs="<<Milliseconds[1]<<" ReferenceChecks="<<Checks[0]<<" CandidateChecks="<<Checks[1]<<" ExactHits="<<Hits[0]<<"\n";
    }
    void SourceVisualQueryBoundaries(){
        HeightChangeCandidateControls();
        {
            struct Snapshot{std::map<ChunkKey,unsigned>Chunks;};
            auto Raw=std::make_shared<Snapshot>(),Fine=std::make_shared<Snapshot>();
            Raw->Chunks.emplace(ChunkKey{-8,1024,-3},0);Raw->Chunks.emplace(ChunkKey{-1,1024,-1},0);
            Fine->Chunks.emplace(ChunkKey{5,-1024,7},0);
            auto GeometryOwner=std::make_unique<SourceVisualQuery>();auto&Geometry=*GeometryOwner;
            for(int X=-12;X<12;++X)for(int Z=-12;Z<12;++Z)for(unsigned L=0;L<5;++L){
                const ExteriorHeightKey Target{X,Z,std::uint8_t(L)};bool Exact{};
                for(const auto&State:{Raw,Fine})for(const auto&[K,V]:State->Chunks)Exact|=ExteriorHeightCoreContact(Target,{K.X,K.Z,0});
                Require(!Geometry.PhysicalAnchorsDisjoint(Raw,Fine,Target)||!Exact,"physical-anchor envelope erased a closed contact or Y slab");
            }
            Require(!Geometry.PhysicalAnchorsDisjoint(Raw,Fine,{0,0,0})&&Geometry.PhysicalAnchorsDisjoint(Raw,Fine,{100,100,0}),
                "physical-anchor bounds missed a corner or retained unrelated far support");
            Geometry.Capture(std::map<VisualTileKey,unsigned>{});Raw=std::make_shared<Snapshot>();Fine=std::make_shared<Snapshot>();
            Require(Geometry.PhysicalAnchorsDisjoint(Raw,Fine,{0,0,0}),"fresh empty physical support reused prior contact");
            Geometry.Capture(std::map<VisualTileKey,unsigned>{});Raw->Chunks.emplace(ChunkKey{INT64_MAX,0,0},0);
            Require(!Geometry.PhysicalAnchorsDisjoint(Raw,Fine,{100,100,0}),"unknown physical key incorrectly proved independence");
        }
        SourceVisualHeightReadCandidateBoundaries();
        SourceVisualRetirementReadBounds();
        SourceVisualVolumeCandidateBoundaries();
        SourceVisualQueryDomainBoundaries();
        {
            auto QueryOwner=std::make_unique<SourceVisualQuery>();auto&Query=*QueryOwner;
            std::map<VisualTileKey,unsigned>Graph{{{0,0,0,0},1}};Query.Capture(Graph);
            std::array<unsigned,10>Owners{};std::array<unsigned,10>Calls{};
            for(unsigned Pass=0;Pass<3;++Pass)for(std::size_t N=0;N<Owners.size();++N)
                Require(Query.CheckHeightMembership(&Owners[N],[&]{++Calls[N];return N%2==0;})==(N%2==0),"height metadata identity changed its original exact answer");
            for(std::size_t N=0;N<Owners.size();++N)Require(Calls[N]==(N<8?1u:3u),"height metadata witness exceeded its bound or repeated cached validation");
            Query.Capture(Graph);
            for(std::size_t N=0;N<Owners.size();++N)
                Require(Query.CheckHeightMembership(&Owners[N],[&]{++Calls[N];return N%2!=0;})==(N%2!=0),"new query reused stale positive/negative height membership");
            unsigned NullCalls{};for(unsigned N=0;N<2;++N)Require(!Query.CheckHeightMembership(nullptr,[&]{++NullCalls;return false;}),"null metadata identity gained authority");
            Require(NullCalls==2,"unknown metadata identity bypassed exact fallback");
        }
        const VisualTileKey Height{0,0,0,0,VisualTileKind::ExteriorHeight},Volume{0,0,0,0};
        std::map<VisualTileKey,unsigned>Roles{{Height,1},{Volume,2}};unsigned Revision=1;
        std::array<unsigned,8>Calls{};
        const auto Check=[&](SourceVisualQuery&Query,VisualTileKey Key,SourceVisualQueryFact Fact){
            return Query.Check(Key,Fact,[&]{++Calls[std::size_t(Fact)];return Revision==1&&Roles.at(Key)==1;});
        };
        {
            auto QueryOwner=std::make_unique<SourceVisualQuery>();auto&Query=*QueryOwner;Query.Capture(Roles);
            for(unsigned Pass=0;Pass<4;++Pass)for(unsigned Role=0;Role<Calls.size();++Role){const auto Fact=SourceVisualQueryFact(Role);
                Require(Check(Query,Height,Fact)&&!Check(Query,Volume,Fact),"query roles/namespaces changed exact currentness");}
            for(auto Count:Calls)Require(Count==2,"one pure query repeated an identical role validation");
        }
        // Mutation occurs BETWEEN scopes. Neither the true nor false facts
        // from the preceding decision may authorize the new source graph.
        Revision=2;
        {
            auto QueryOwner=std::make_unique<SourceVisualQuery>();auto&Query=*QueryOwner;Query.Capture(Roles);
            for(unsigned Pass=0;Pass<3;++Pass)for(unsigned Role=0;Role<Calls.size();++Role){const auto Fact=SourceVisualQueryFact(Role);
                Require(!Check(Query,Height,Fact)&&!Check(Query,Volume,Fact),"new query reused pre-mutation currentness");}
            for(auto Count:Calls)Require(Count==4,"fresh query omitted/repeated an exact role validation");
        }
        {
            auto QueryOwner=std::make_unique<SourceVisualQuery>();auto&Query=*QueryOwner;Query.Capture(Roles);
            Require(!Query.Check(Height,SourceVisualQueryFact::Height,[]{return false;})&&
                Query.Check(Height,SourceVisualQueryFact::FrontierRetainedHeight,[]{return true;})&&
                Query.Check(Volume,SourceVisualQueryFact::Volume,[]{return true;})&&
                !Query.Check(Volume,SourceVisualQueryFact::FrontierRetainedVolume,[]{return false;}),
                "actual retained validity borrowed desired readiness or vice versa");
        }
        std::map<VisualTileKey,unsigned>Full;
        for(std::size_t N=0;N<SourceVisualQuery::MaximumRecords;++N)Full.emplace(VisualTileKey{std::int64_t(N),0,0,0},0);
        auto QueryOwner=std::make_unique<SourceVisualQuery>();auto&Query=*QueryOwner;Query.Capture(Full);unsigned Count{};
        for(unsigned N=0;N<3;++N)Require(Query.Check({},SourceVisualQueryFact::Plan,[&]{++Count;return true;}),"bounded query lost its maximum record");
        Require(Count==1,"maximum-sized query failed bounded role reuse");
        Full.emplace(VisualTileKey{std::int64_t(Full.size()),0,0,0},0);Query.Capture(Full);Count=0;
        for(unsigned N=0;N<3;++N)Require(Query.Check({},SourceVisualQueryFact::Plan,[&]{++Count;return N!=1;})==(N!=1),
            "query capacity overflow did not evaluate the exact current predicate");
        Require(Count==3&&Query.Count==0&&sizeof(Query)<=256*1024,"query capacity overflow exceeded256KiB metadata or cached incomplete membership");
        std::cout<<"[Terrain:SourceQuery] exact per-role reuse/fresh mutation scopes/bounded overflow fallback PASS\n";
    }
    void GroupedAuthoredVisualHalo(){
        Field Author;std::vector<SampleWrite>Writes;Writes.reserve(32*32*32);
        const std::array<ChunkKey,3>Keys{{{-1,0,0},{0,0,0},{1,0,0}}};
        // Construct the same dense three-page source with ordinary bounded
        // transactions; the Field batch limit is one32³ page, not98,304 writes.
        for(const auto&K:Keys){Writes.clear();
            for(int Z=0;Z<32;++Z)for(int Y=0;Y<32;++Y)for(int LocalX=0;LocalX<32;++LocalX){
                const auto X=int(K.X*32)+LocalX;const auto D=std::int16_t(std::clamp(std::floor((Y-12.25-(X+32)%7*.125)*256),-1024.,1024.));
                Writes.push_back({{X,Y,Z},{D,D<0?MaterialId(1+(X+32)%3):0}});
            }
            auto Prepared=Field::Prepare(Take(Author.Capture(std::array{K})),Writes);
            Require(bool(Prepared),"grouped authored source page setup exceeded a normal Field transaction");
            Require(bool(Author.Commit(std::move(*Prepared))),"grouped authored source page setup failed currentness");
        }
        constexpr ProjectId Project{{4,2,6,8}};const auto Dataset=GetTerrainDatasetId(Project);Archive Files;
        const auto Captured=Take(CaptureTerrain(Author,Project,Dataset));Files.Add(Captured);
        const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Captured.ManifestDigest}),Project,Dataset));
        const auto Source=Take(RegionSource::Create(Definition(RegionSourceKind::Authored,"grouped-authored-halo"),Manifest,Files.Reader()));
        for(const auto Key:std::array<VisualTileKey,4>{{{0,0,0,0},{-1,-1,-1,0},{0,0,0,2},{-1,-1,-1,1}}}){
            std::vector<Sample>Actual(VisualAuthoredHaloCount,AirSample),Expected;Expected.reserve(Actual.size());
            for(std::size_t N=0;N<Actual.size();++N)Expected.push_back(Take(Author.Read(GetVisualAuthoredHaloPoint(Key,N))));
            std::map<ChunkKey,std::vector<Sample>>Cache;std::set<ChunkKey>Unique;std::size_t Reads{},Visits{};
            const auto ArtifactsBefore=Files.Reads.load();
            const auto Status=VisitVisualAuthoredHalo(Key,GetVisualAuthoredHaloOrderWorkBytes(),[&](std::size_t At,SamplePoint P){
                ++Visits;const auto K=GetChunkKey(P);Unique.insert(K);auto Found=Cache.find(K);
                if(Found==Cache.end()){
                    ++Reads;if(Cache.size()==2)Cache.erase(Cache.begin());
                    const auto Region=Take(Source->ReadAuthored(K));std::vector<Sample>Page(32*32*32,AirSample);
                    if(Region.Bytes){const auto Decoded=Take(DecodeChunk(*Region.Bytes,K,{}));
                        for(const auto&W:Decoded.Writes){const auto Q=W.Point;Page[std::size_t(Q.X-K.X*32+32*(Q.Y-K.Y*32+32*(Q.Z-K.Z*32)))]=W.Value;}}
                    Found=Cache.emplace(K,std::move(Page)).first;
                }
                Actual[At]=Found->second[std::size_t(P.X-K.X*32+32*(P.Y-K.Y*32+32*(P.Z-K.Z*32)))];
                Require(Cache.size()<=2,"grouped halo increased decoded page retention");return SurfaceStatus::Success;
            });
            std::size_t Nonempty{};for(const auto&K:Keys)Nonempty+=Unique.contains(K);
            Require(Status==SurfaceStatus::Success&&Actual==Expected&&Visits==Actual.size()&&Reads==Unique.size()&&
                Files.Reads.load()-ArtifactsBefore==Nonempty,"grouped authored halo changed samples or repeatedly verified the same canonical page");
        }
        std::size_t Visits{};const auto Visit=[&](std::size_t,SamplePoint){++Visits;return SurfaceStatus::Success;};
        Require(VisitVisualAuthoredHalo({},GetVisualAuthoredHaloOrderWorkBytes()-1,Visit)==SurfaceStatus::WorkLimit&&!Visits,
            "denied ordering scratch invoked a source read");
        std::stop_source Stop;Stop.request_stop();
        Require(VisitVisualAuthoredHalo({},GetVisualAuthoredHaloOrderWorkBytes(),Visit,Stop.get_token())==SurfaceStatus::Canceled&&!Visits,
            "pre-canceled grouped halo invoked a source read");
        std::stop_source During;
        Require(VisitVisualAuthoredHalo({},GetVisualAuthoredHaloOrderWorkBytes(),[&](std::size_t,SamplePoint){
            if(++Visits==128)During.request_stop();return SurfaceStatus::Success;},During.get_token())==SurfaceStatus::Canceled&&Visits<=192,
            "grouped halo cancellation did not stop bounded traversal");
        std::cout<<"[Terrain:AuthoredHalo] exact negative/strided samples; one verified read per canonical page; two decoded pages; work/cancel PASS\n";
    }
    void DenseAuthoredVisualReadBudget(){
        constexpr std::size_t MiB=1024u*1024u,Page=32u*32u*32u;
        Require(GetSourceVisualPayloadBudget(16*MiB,4*MiB)==64*MiB&&GetSourceVisualPayloadBudget(24*MiB,4*MiB)==64*MiB&&
            GetSourceVisualPayloadBudget(40*MiB,8*MiB)==64*MiB&&GetSourceVisualPayloadBudget(40*MiB,24*MiB)==64*MiB&&
            GetSourceVisualPayloadBudget(80*MiB,16*MiB)==96*MiB&&GetSourceVisualPayloadBudget(80*MiB,24*MiB)==104*MiB&&
            GetSourceVisualPayloadBudget(127*MiB,31*MiB)==158*MiB&&GetSourceVisualPayloadBudget(160*MiB,16*MiB)==176*MiB&&
            GetSourceVisualPayloadBudget(224*MiB,32*MiB)==256*MiB&&GetSourceVisualPayloadBudget(224*MiB+1,32*MiB)==256*MiB+1,
            "smaller source retained profiles preserve their selected64/512MiB bounds");
        Require(GetSourceVisualPayloadBudget(SIZE_MAX,SIZE_MAX)==1024*MiB&&GetSourceVisualPayloadBudget(1,SIZE_MAX)==512*MiB&&
            GetSourceVisualPayloadBudget(256*MiB,SIZE_MAX)==512*MiB&&
            FitsSourceVisualPayload(88*MiB,8*MiB,96*MiB)&&!FitsSourceVisualPayload(88*MiB+1,8*MiB,96*MiB)&&
            !FitsSourceVisualPayload(SIZE_MAX,1,96*MiB)&&!FitsSourceVisualPayload(1,SIZE_MAX,96*MiB),"source payload limit addition and reservation subtraction cannot overflow");
        Require(!FitsSourceVisualPayload(58'940'697,8*MiB,64*MiB)&&FitsSourceVisualPayload(58'940'697,8*MiB,96*MiB)&&
            GetSourceVisualWorkBudget(16*MiB)==8*MiB,"captured convergence payload is admitted by calibrated retained budget without raising worker scratch");
        Require(!FitsSourceVisualPayload(125'981'643,8*MiB,128*MiB)&&
            FitsSourceVisualPayload(125'981'643,8*MiB,GetSourceVisualPayloadBudget(160*MiB,16*MiB))&&
            FitsSourceVisualPayload(248*MiB,8*MiB,256*MiB)&&!FitsSourceVisualPayload(248*MiB+1,8*MiB,256*MiB),
            "later optional refinement fits its selected High payload envelope while the absolute reservation boundary remains exact");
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
        Until([&]{Poll();Request=Retry.TakeRequest(Issuer);return Request.has_value();});
        const auto OldToken=Request->Token;Require(Retry.Residency->FailRequest(OldToken,Issuer),"producer failure remains explicit under larger payload profile");
        const auto Failed=Retry.Residency->GetInfo().Visual.Failures;
        Require(Failed>0&&Retry.Residency->RetryFailures()==1,"existing source retry contract did not reopen the failed generation");
        Until([&]{Poll();Request=Retry.TakeRequest(Issuer);return Request.has_value();});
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
    void HierarchicalGeneratingOverlap(){
        const SpatialResidencyAudience Issuer{{12,1},4};
        const VisualTileKey Wanted{1,0,0,1},Neighbor{2,0,0,1},Other{3,0,0,1};
        const std::set<VisualTileKey> WantedKeys{Wanted};const std::array<VisualTileKey,1>Inputs{Neighbor};
        Require(IsSourceVisualGenerationInputHeld(Wanted,WantedKeys,Inputs)&&
            IsSourceVisualGenerationInputHeld(Neighbor,WantedKeys,Inputs)&&
            !IsSourceVisualGenerationInputHeld(Other,WantedKeys,Inputs),"generation must exclude every pending wanted and neighbor input key");
        struct Gate{std::atomic<bool>Started{},Released{},Finished{};};
        struct ReleaseGates{std::array<std::shared_ptr<Gate>,2>All;~ReleaseGates(){for(const auto&G:All)if(G)G->Released.store(true);}};
        for(unsigned Mode=0;Mode<5;++Mode){
            Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"generating-overlap-"+std::to_string(Mode)))));
            ReleaseGates Gates;
            auto Hierarchy=std::make_unique<SourceVisualHierarchy>(Test.Source,Test.Durable,Test.Storage,*Test.Runtime,
                [&](auto Audience){return Test.IssuerAlive&&Audience==Issuer;});
            auto Camera=VisualCamera();Camera.FarPlane=64;auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
            Require(Test.Runtime->ConfigureVisuals(&Policy,1),"overlap policy admitted");
            Until([&]{Test.Step();return Test.Durable->IsInitialized();});
            Hierarchy->Update(Camera,&Policy,1);Hierarchy->Step(false);
            const auto First=Hierarchy->TakeRequest(Issuer);Require(First.has_value(),"first generation available before native work");
            for(auto&G:Gates.All){G=std::make_shared<Gate>();Test.Runtime->QueueSourceRead([G]{G->Started.store(true);while(!G->Released.load())std::this_thread::sleep_for(1ms);G->Finished.store(true);});}
            Until([&]{return Gates.All[0]->Started.load()&&Gates.All[1]->Started.load();});
            const std::vector<std::uint8_t>Air(35*35*35*6);
            Require(Hierarchy->Complete(First->Token,Issuer,Air).empty(),"first generation queues the sole native extraction");
            const auto Before=Hierarchy->GetInfo();
            std::vector<SourceGenerationRequest>Overlapped;
            for(unsigned I=0;I<4;++I){const auto Next=Hierarchy->TakeRequest(Issuer);
                Require(Next&&Next->Token!=First->Token&&Next->Bounds.Min!=First->Bounds.Min&&
                    std::ranges::none_of(Overlapped,[&](const auto&R){return R.Token==Next->Token||R.Bounds.Min==Next->Bounds.Min;}),
                    "four distinct immutable computations must overlap the sole queued native owner");
                Overlapped.push_back(*Next);
            }
            Require(!Hierarchy->TakeRequest(Issuer)&&!Hierarchy->TakeRequest({{12,1},5}),"overlap never grants a fifth generating token or foreign issuer");
            for(auto At=Overlapped.rbegin();At!=Overlapped.rend();++At)
                Require(Hierarchy->Complete(At->Token,Issuer,Air)=="Busy"&&Hierarchy->GetInfo().Jobs==1&&Hierarchy->GetInfo().Bytes==Before.Bytes,
                    "four reverse-ready Busy results retain no native payload or additional work reservation");
            Require(Hierarchy->Complete(Overlapped.front().Token,{{12,1},5},Air)=="Stale","overlapping completion remains issuer fenced");
            bool PhysicalBusy=false;
            if(Mode==1){auto Disabled=Policy;Disabled.Enabled=false;Hierarchy->Update(Camera,&Disabled,2);}
            if(Mode==2){PhysicalBusy=true;Hierarchy->SetPhysicalBusy(true);}
            if(Mode==3)Test.IssuerAlive=false;
            if(Mode==4)Hierarchy.reset();
            if(Mode>0&&Hierarchy){
                for(const auto&R:Overlapped)Require(Hierarchy->Complete(R.Token,Issuer,Air)=="Stale","cancellation or issuer retirement admitted a retained speculative result");
                Require(!Hierarchy->TakeRequest(Issuer),"cancellation or issuer retirement admitted a fresh speculative result");
                Require(Hierarchy->GetInfo().Jobs==1,"cancellation preserves queued native ownership until actual drain");
            }
            for(const auto&G:Gates.All)G->Released.store(true);
            if(Mode==4){Until([&]{Test.Step();return Gates.All[0]->Finished.load()&&Gates.All[1]->Finished.load();});continue;}
            Until([&]{Test.Step();Hierarchy->Step(PhysicalBusy);return Hierarchy->GetInfo().Jobs==0;});
            if(Mode==0){
                for(auto At=Overlapped.rbegin();At!=Overlapped.rend();++At){
                    Require(Hierarchy->Complete(At->Token,Issuer,Air).empty(),"exact retained reverse-ready result admits after native drain");
                    Require(Hierarchy->Complete(At->Token,Issuer,Air)=="Stale","accepted overlap token remains single use");
                    if(At+1!=Overlapped.rend())Require(Hierarchy->Complete((At+1)->Token,Issuer,Air)=="Busy"&&Hierarchy->GetInfo().Jobs==1,
                        "next retained result started another native owner");
                    Until([&]{Test.Step();Hierarchy->Step(false);return Hierarchy->GetInfo().Jobs==0;});
                }
                Require(Hierarchy->GetInfo().Failures==0&&Test.Storage.GetStats().MaterializedPages==0,"overlap changes neither source failure nor authoritative physical residency");
            }
            if(Mode==2){Hierarchy->SetPhysicalBusy(false);Hierarchy->Step(false);const auto Fresh=Hierarchy->TakeRequest(Issuer);
                Require(Fresh&&std::ranges::none_of(Overlapped,[&](const auto&R){return R.Token==Fresh->Token;}),"physical preemption retires all four overlap generations before fresh work");}
        }
    }
    void HierarchicalFourRequestPipeline(){
        const SpatialResidencyAudience Issuer{{12,1},4};
        Require(CanRefineSourceVisualGeneration(false,0)&&!CanRefineSourceVisualGeneration(true,0)&&
            !CanRefineSourceVisualGeneration(false,1)&&!CanRefineSourceVisualGeneration(false,2)&&
            !CanRefineSourceVisualGeneration(false,3)&&!CanRefineSourceVisualGeneration(false,4),
            "plan-mutating canonical override refinement must await all native and external generation owners");
        for(unsigned Mode=0;Mode<6;++Mode){
            Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"four-generating-"+std::to_string(Mode)))));
            auto Hierarchy=std::make_unique<SourceVisualHierarchy>(Test.Source,Test.Durable,Test.Storage,*Test.Runtime,
                [&](auto Audience){return Test.IssuerAlive&&Audience==Issuer;});
            auto Camera=VisualCamera();Camera.FarPlane=64;auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
            Require(Test.Runtime->ConfigureVisuals(&Policy,1),"four-generating policy admitted");
            Until([&]{Test.Step();return Test.Durable->IsInitialized();});
            Hierarchy->Update(Camera,&Policy,1);Hierarchy->Step(false);
            const auto First=Hierarchy->TakeRequest(Issuer),Second=Hierarchy->TakeRequest(Issuer);
            Require(First&&Second&&First->Token!=Second->Token&&First->Bounds.Min!=Second->Bounds.Min,
                "idle hierarchy must issue two distinct immutable requests without waiting for a completion");
            const auto Third=Hierarchy->TakeRequest(Issuer),Fourth=Hierarchy->TakeRequest(Issuer);
            Require(Third&&Fourth,"idle hierarchy did not expose the third and fourth generating claims");
            const std::array Requests{*First,*Second,*Third,*Fourth};
            for(std::size_t I=0;I<Requests.size();++I)for(std::size_t J=I+1;J<Requests.size();++J)
                Require(Requests[I].Token!=Requests[J].Token&&Requests[I].Bounds.Min!=Requests[J].Bounds.Min,"four idle claims alias an address or generation");
            Require(!Hierarchy->TakeRequest(Issuer)&&!Hierarchy->TakeRequest({{12,1},5})&&Hierarchy->GetInfo().Jobs==0,
                "fifth generating token or foreign issuer must be denied without reserving native work");
            const std::vector<std::uint8_t>Air(35*35*35*6);
            Require(Hierarchy->Complete(First->Token,{{12,1},5},Air)=="Stale"&&Hierarchy->Complete(Second->Token,Issuer,{})=="Invalid",
                "four requests preserve per-token issuer and sample-length validation");
            if(Mode==0){
                for(std::size_t I=Requests.size();I-->0;){
                    Require(Hierarchy->Complete(Requests[I].Token,Issuer,Air).empty(),"later claimed request may become ready first");
                    Require(Hierarchy->Complete(Requests[I].Token,Issuer,Air)=="Stale","reverse completion remains single use");
                    if(I)Require(Hierarchy->Complete(Requests[I-1].Token,Issuer,Air)=="Busy"&&Hierarchy->GetInfo().Jobs==1,"four claims retain only one native preparation");
                    Until([&]{Test.Step();Hierarchy->Step(false);return Hierarchy->GetInfo().Jobs==0;});
                }
                Require(Hierarchy->GetInfo().Failures==0&&Test.Storage.GetStats().MaterializedPages==0,"four visual claims neither create physical pages nor hide a failure");
            }else if(Mode==1){
                Hierarchy->SetPhysicalBusy(true);
                for(const auto&R:Requests)Require(Hierarchy->Complete(R.Token,Issuer,Air)=="Stale","physical demand failed to revoke one of four visual tokens");
                Require(!Hierarchy->TakeRequest(Issuer),"physical demand admitted another visual token");
                Hierarchy->SetPhysicalBusy(false);const auto Fresh=Hierarchy->TakeRequest(Issuer);
                Require(Fresh&&std::ranges::none_of(Requests,[&](const auto&R){return R.Token==Fresh->Token;}),"physical preemption cannot reuse any old generation");
            }else if(Mode==2){
                auto Disabled=Policy;Disabled.Enabled=false;Hierarchy->Update(Camera,&Disabled,2);
                for(const auto&R:Requests)Require(Hierarchy->Complete(R.Token,Issuer,Air)=="Stale","policy cancellation failed to retire one of four tokens");
                Require(!Hierarchy->TakeRequest(Issuer),"policy cancellation admitted another visual token");
            }else if(Mode==3){
                Test.IssuerAlive=false;
                for(const auto&R:Requests)Require(Hierarchy->Complete(R.Token,Issuer,Air)=="Stale"&&!Hierarchy->FailRequest(R.Token,Issuer),
                    "retired issuer observed or failed an outstanding generation");
                Require(!Hierarchy->TakeRequest(Issuer),"retired issuer claimed a fresh generation");
            }else if(Mode==4){
                Require(Hierarchy->FailRequest(First->Token,Issuer)&&!Hierarchy->FailRequest(First->Token,Issuer),"failure removes only its exact one-use request");
                Require(Hierarchy->Complete(Third->Token,Issuer,{})=="Invalid"&&Hierarchy->Complete(Fourth->Token,Issuer,{})=="Invalid",
                    "failure revoked an unrelated third or fourth token");
                Require(Hierarchy->Complete(First->Token,Issuer,Air)=="Stale"&&Hierarchy->Complete(Second->Token,Issuer,Air).empty(),
                    "failure of one request must not revoke the other request");
                Until([&]{Test.Step();Hierarchy->Step(false);return Hierarchy->GetInfo().Jobs==0;});
                Require(Hierarchy->GetInfo().Failures==1,"successful peer completion must preserve the explicit earlier failure");
            }else{
                const SamplePoint Point{First->Bounds.Min.X+16*First->Stride,First->Bounds.Min.Y+16*First->Stride,First->Bounds.Min.Z+16*First->Stride};
                Field Edits;const auto Edit=Change(Edits,Point,{-1024,1});
                Require(Test.Source->Install(Take(Test.Source->PrepareOverrides(Edit.GetPreview(),Edit.GetChanges()))),"four-token override revision installed");
                Require(Hierarchy->Complete(First->Token,Issuer,Air)=="Stale","affected override must revoke a previously claimed numerical result");
                const auto Span=32*std::int64_t(Second->Stride);
                const VisualTileKey Peer{(Second->Bounds.Min.X+Second->Stride)/Span,(Second->Bounds.Min.Y+Second->Stride)/Span,
                    (Second->Bounds.Min.Z+Second->Stride)/Span,Second->Level};
                const bool Affected=VisualReadsOverride(Peer,GetChunkKey(Point));
                for(const auto&R:std::array{*Third,*Fourth}){const auto Width=32*std::int64_t(R.Stride);
                    const VisualTileKey K{(R.Bounds.Min.X+R.Stride)/Width,(R.Bounds.Min.Y+R.Stride)/Width,(R.Bounds.Min.Z+R.Stride)/Width,R.Level};
                    Require(Hierarchy->Complete(R.Token,Issuer,{})==(VisualReadsOverride(K,GetChunkKey(Point))?"Stale":"Invalid"),
                        "third/fourth token regional invalidation diverged from its exact footprint");
                }
                Require(Hierarchy->Complete(Second->Token,Issuer,Air)==(Affected?"Stale":""),"regional override invalidation must follow each token's exact input footprint");
                Until([&]{Test.Step();Hierarchy->Step(false);return Hierarchy->GetInfo().Jobs==0;});
                Require(Test.Storage.GetStats().MaterializedPages==0,"visual override cancellation cannot materialize authoritative physical pages");
            }
        }
    }
    void HierarchicalCompletedSourceHandoff(){
        using Identity=std::tuple<unsigned,unsigned,unsigned,unsigned>;
        SourceVisualCompletionHandoff<Identity> Handoff;
        using Opportunity=SourceVisualCompletionHandoff<Identity>::Opportunity;
        const auto Zero=std::chrono::steady_clock::time_point{};
        const Identity Token{1,7,12,30};
        const auto Current=[&](const Identity&Value){return Value==Token;};
        Require(Handoff.Offer(Current,Zero)==Opportunity::None,"unobserved completion created a native scheduling hold");
        Handoff.Observe(Token); // Busy at t0: no free native slot exists yet.
        Handoff.Observe(Token); // Busy again at t5; next producer retry is t10.
        // The first actual free/eligible slot is t6. Fast hosted steps at t8
        // and t9 must preserve it until the already-scheduled retry at t10.
        for(unsigned Tick=6;Tick<=10;++Tick)
            Require(Handoff.Offer(Current,Zero+Tick*1ms)==Opportunity::Grace,"first-Busy anchoring stole the t10 retry after a t6 native drain");
        Handoff.Observe(Token); // Even a further Busy cannot extend the t14 end.
        Require(Handoff.Offer(Current,Zero+13ms)==Opportunity::Grace&&Handoff.Offer(Current,Zero+14ms)==Opportunity::Due,
            "first-free-slot grace lost its exact eight millisecond boundary");
        for(unsigned I=0;I<32;++I){Handoff.Observe(Token);Require(Handoff.Offer(Current,Zero+15ms+I*1ms)==Opportunity::None,"same provider token indefinitely starved native preparation");}
        for(unsigned Failure=0;Failure<4;++Failure){
            Handoff.Reset();Handoff.Observe(Token);
            const unsigned Epoch=Failure==0?2:1,Generation=Failure==1?8:7,Issuer=Failure==2?13:12,Now=Failure==3?30:29;
            Require(Handoff.Offer([&](const auto&Value){return Value==Identity{Epoch,Generation,Issuer,30}&&Now<30;},Zero+5ms)==Opportunity::None&&!Handoff.Get(),
                "retired epoch/generation/issuer or expired deadline retained a handoff");
        }
        Handoff.Observe(Token);Handoff.Reset();Require(Handoff.Offer(Current,Zero+8ms)==Opportunity::None,"physical/policy revocation left a handoff live");
        const Identity Peer{1,8,12,30},Third{1,9,12,30},Fourth{1,10,12,30},Fifth{1,11,12,30};
        const auto Both=[&](const Identity&Value){return Value==Token||Value==Peer;};
        const std::array ReadyOrder{Fourth,Third,Peer,Token};
        const auto All=[&](const Identity&Value){return std::ranges::find(ReadyOrder,Value)!=ReadyOrder.end();};
        for(const auto&Value:ReadyOrder)Require(Handoff.Observe(Value),"four-entry completion FIFO denied a current identity");
        Require(!Handoff.Observe(Fifth)&&Handoff.Size()==4,"fifth unique completion exceeded fixed metadata capacity");
        for(unsigned I=0;I<ReadyOrder.size();++I){const auto Start=Zero+(6+9*I)*1ms;
            Require(Handoff.Offer(All,Start)==Opportunity::Grace&&*Handoff.Get()==ReadyOrder[I]&&
                Handoff.Offer(All,Start+7ms)==Opportunity::Grace&&Handoff.Offer(All,Start+8ms)==Opportunity::Due&&*Handoff.Get()==ReadyOrder[I],
                "four reverse-ready nonretrying results lost FIFO order or their individual bounded grace");
            for(const auto&Value:ReadyOrder)Require(Handoff.Observe(Value),"retry lost an existing completion identity");
        }
        for(unsigned Tick=42;Tick<58;++Tick){for(const auto&Value:ReadyOrder)Handoff.Observe(Value);
            Require(Handoff.Offer(All,Zero+Tick*1ms)==Opportunity::None,"four nonretrying identities rearmed their completed opportunities");}
        Handoff.Remove(Peer);Require(Handoff.Size()==3&&Handoff.Observe(Fifth)&&Handoff.Size()==4,
            "acceptance or failure did not release exactly one metadata slot");
        Require(Handoff.Offer([&](const Identity&Value){return Value==Fifth;},Zero+58ms)==Opportunity::Grace&&Handoff.Size()==1&&*Handoff.Get()==Fifth,
            "expired or revoked nonhead metadata must be pruned without revoking a live peer");
        Handoff.Reset();Handoff.Observe(Token);Handoff.Observe(Peer);
        Require(Handoff.Offer(Both,Zero+6ms)==Opportunity::Grace,"two-token head grace must start at the first eligible slot");
        Handoff.Remove(Peer);Require(Handoff.Offer(Current,Zero+14ms)==Opportunity::Due,"peer failure reset the retained head opportunity");
        Handoff.Remove(Token);Require(!Handoff.Get()&&Handoff.Size()==0,"all terminal identities must release fixed metadata");
        Handoff.Observe(Token);Handoff.Observe(Peer);
        // Match Observe while a long native owner still blocks Offer: pruning
        // must make space now, without requiring a free/current-plan gate.
        Handoff.Prune([&](const Identity&Value){return Value==Peer;});
        Require(Handoff.Size()==1&&Handoff.Observe(Third)&&Handoff.Observe(Token)&&Handoff.Size()==3,"stale metadata blocked a fresh valid Busy observation before native drain");
        Require(Handoff.Offer([&](const Identity&Value){return Value==Peer||Value==Third;},Zero+6ms)==Opportunity::Grace&&*Handoff.Get()==Peer,
            "pre-Observe stale pruning changed valid completion FIFO order");
        for(unsigned Failure=0;Failure<4;++Failure){
            Handoff.Reset();Handoff.Observe(Token);Handoff.Observe(Peer);
            const auto IsCurrent=[&](const Identity&Value){const auto [Epoch,Generation,Issuer,Deadline]=Value;
                return Value==Peer||(Epoch==(Failure==0?2u:1u)&&Generation==(Failure==1?9u:7u)&&Issuer==(Failure==2?13u:12u)&&(Failure==3?30u:29u)<Deadline);};
            Require(Handoff.Offer(IsCurrent,Zero+6ms)==Opportunity::Grace&&Handoff.Size()==1&&*Handoff.Get()==Peer,
                "stale epoch/generation/issuer/deadline head must not block the remaining current identity");
        }
        Handoff.Reset();
        struct Gate{std::atomic<bool>Started{},Released{};};
        struct Release{std::array<std::shared_ptr<Gate>,2>Gates;~Release(){for(auto&G:Gates)if(G)G->Released.store(true);}};
        const SpatialResidencyAudience Issuer{{12,1},4};
#if defined(GARGANTUAN_WORK_TRACE)
        std::optional<std::pair<std::size_t,std::size_t>>FaceLagWindow;
#endif
        for(unsigned Mode=0;Mode<4;++Mode){
            Fixture Test(Take(RegionSource::Create(Definition(RegionSourceKind::Procedural,"completion-handoff-"+std::to_string(Mode)))));
            Release Gates;
            auto Hierarchy=std::make_unique<SourceVisualHierarchy>(Test.Source,Test.Durable,Test.Storage,*Test.Runtime,
                [&](auto Audience){return Test.IssuerAlive&&Audience==Issuer;});
            auto Camera=VisualCamera();Camera.Position={16,16,16};Camera.FarPlane=32;
            auto Policy=VisualPolicy();Policy.HierarchicalTerrain=true;
            Require(Test.Runtime->ConfigureVisuals(&Policy,1),"completion handoff policy admitted");
            Until([&]{Test.Step();return Test.Durable->IsInitialized();});
            Hierarchy->Update(Camera,&Policy,1);Hierarchy->Step(false);
            const auto First=Hierarchy->TakeRequest(Issuer);Require(bool(First),"handoff fixture requires first source request");
            const auto Data=[](const SourceGenerationRequest&R){std::vector<std::uint8_t>Bytes(35*35*35*6);
                for(std::size_t Z=0;Z<35;++Z)for(std::size_t Y=0;Y<35;++Y)for(std::size_t X=0;X<35;++X){
                    const auto WY=R.Bounds.Min.Y+std::int64_t(Y)*R.Stride;const auto D=std::int16_t(std::clamp(std::floor((double(WY)-14.25)*256/R.Stride),-1024.,1024.));
                    const auto Bits=std::bit_cast<std::uint16_t>(D);const auto At=(X+35*(Y+35*Z))*6;
                    Bytes[At]=Bits&255;Bytes[At+1]=Bits>>8;Bytes[At+2]=D<0?1:0;
                }return Bytes;};
            for(auto&G:Gates.Gates){G=std::make_shared<Gate>();Test.Runtime->QueueSourceRead([G]{G->Started.store(true);while(!G->Released.load())std::this_thread::sleep_for(1ms);});}
            Until([&]{return Gates.Gates[0]->Started.load()&&Gates.Gates[1]->Started.load();});
            Require(Hierarchy->Complete(First->Token,Issuer,Data(*First)).empty(),"first native geometry queued behind controlled workers");
            const auto Second=Hierarchy->TakeRequest(Issuer);Require(bool(Second),"source calculation overlaps first geometry");
            const auto Third=Mode==1?Hierarchy->TakeRequest(Issuer):std::nullopt;
            const auto Fourth=Mode==1?Hierarchy->TakeRequest(Issuer):std::nullopt;
            const auto Fifth=Mode==1?Hierarchy->TakeRequest(Issuer):std::nullopt;
            if(Mode==1)Require(Third&&Fourth&&Fifth&&!Hierarchy->TakeRequest(Issuer),"four no-retry providers must consume exactly four external slots");
            const auto ReadyData=Data(*Second);
            Require(Hierarchy->Complete("not-a-token",Issuer,ReadyData)=="Stale"&&Hierarchy->Complete(Second->Token,Issuer,{})=="Invalid",
                "invalid/unknown completion changed request admission");
            Require(Hierarchy->Complete(Second->Token,{{12,1},5},ReadyData)=="Stale","foreign completion cannot reserve a handoff");
            const auto BusyAt=std::chrono::steady_clock::now();
            if(Mode!=2)Require(Hierarchy->Complete(Second->Token,Issuer,ReadyData)=="Busy","completed result must observe actual native ownership");
            if(Third)Require(Hierarchy->Complete(Third->Token,Issuer,Data(*Third))=="Busy","second no-retry result must register its own bounded opportunity");
            if(Fourth)Require(Hierarchy->Complete(Fourth->Token,Issuer,Data(*Fourth))=="Busy","third no-retry result must register its own bounded opportunity");
            if(Fifth)Require(Hierarchy->Complete(Fifth->Token,Issuer,Data(*Fifth))=="Busy","fourth no-retry result must register its own bounded opportunity");
            auto NativeDone=std::make_shared<std::atomic<bool>>(false);Test.Runtime->QueueSourceRead([NativeDone]{NativeDone->store(true);});
            // FIFO queue + one released worker means this sentinel runs only
            // after the actual first geometry job, without elapsed sleeps.
            Gates.Gates[0]->Released.store(true);Until([&]{return NativeDone->load();});
#if defined(GARGANTUAN_WORK_TRACE)
            const auto LagBegin=trace::Owner().Used.load(std::memory_order_acquire);
#endif
            Hierarchy->Step(false); // collect actual work; face epoch changed
#if defined(GARGANTUAN_WORK_TRACE)
            if(Mode==3)FaceLagWindow=std::pair{LagBegin,trace::Owner().Used.load(std::memory_order_acquire)};
#endif
            if(Mode!=3){
                Hierarchy->Update(Camera,&Policy,1);
                Hierarchy->Step(false); // current plan would otherwise queue publication
            }
            if(Mode==2){Require(Hierarchy->GetInfo().Jobs==1,"invalid or foreign completion delayed native presentation without a valid Busy result");}
            else Require(Hierarchy->GetInfo().Jobs==0,"new presentation work stole the completed source result's free-slot opportunity");
            if(Mode==0||Mode==3){
                // Match the real host post-draw path: Poll/Consume can occur
                // repeatedly before the scheduled 5ms producer retry. They do
                // not advance the source visual scheduler or consume its offer.
                do{for(const auto&Receipt:Test.Runtime->Poll())Test.Residency->Consume(Receipt);}
                while(std::chrono::steady_clock::now()<BusyAt+5ms);
                Require(Hierarchy->Complete(Second->Token,Issuer,ReadyData).empty(),"valid completed result did not admit in its handoff opportunity");
                Require(Hierarchy->Complete(Second->Token,Issuer,ReadyData)=="Stale","handoff bypassed one-shot token ownership");
                if(Mode==3){
                    Hierarchy->Update(Camera,&Policy,1);
                }
            }else if(Mode==1){
                Until([&]{Hierarchy->Step(false);return Hierarchy->GetInfo().Jobs==1;});
                Require(Hierarchy->GetInfo().Jobs==1,"provider that did not retry kept native presentation blocked beyond one opportunity");
            }
            for(auto&G:Gates.Gates)G->Released.store(true);
        }
#if defined(GARGANTUAN_WORK_TRACE)
        // Every fixture/native owner has now drained. Never inspect recorder
        // entries while the newly accepted numerical job may still append.
        Require(FaceLagWindow&&FaceLagWindow->second<=trace::Owner().Records.size(),"handoff lag trace absent/overflowed");
        bool FaceLagGrace{};
        for(auto N=FaceLagWindow->first;N<FaceLagWindow->second;++N){const auto&E=trace::Owner().Records[N];
            Require(E.Name,"incomplete joined handoff lag record");
            FaceLagGrace|=std::string_view(E.Name)=="SourceHierarchyCompletionGrace"&&(E.Related&2);}
        Require(FaceLagGrace,"current Busy completion lacked its bounded grace before face-plan reconciliation");
#endif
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
                // Give the replanned face epoch a publication opportunity
                // before the synchronous producer fills every remaining key.
                // Mode0 requires an eligible unrelated request during Pending.
                if(Mode==0)Test.Step();
                if(const auto R=Test.TakeRequest(Issuer)){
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
                    if(Mode==0)Test.Step();
                    // Observe every iteration. This fixture's synchronous
                    // producer waits while publication owns the native slot.
                    if(Test.Residency->GetInfo().Visual.PublicationJobs)return true;
                    if(const auto R=Test.TakeRequest(Issuer)){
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
            Require(!Test.TakeRequest(Issuer),"synchronous fixture producer waits while publication owns its native reservation");
            std::optional<SourceGenerationRequest>Overlapped;
            if(Mode==0){
                Overlapped=Test.Residency->TakeRequest(Issuer);
                Require(Overlapped&&Overlapped->Token!=Last->Token,"one unrelated computation may overlap immutable publication preparation");
                const auto Peer=Test.Residency->TakeRequest(Issuer);
                Require(Peer&&Test.Residency->Complete(Overlapped->Token,Issuer,Data(*Overlapped))=="Busy"&&
                    Test.Residency->Complete(Peer->Token,Issuer,Data(*Peer))=="Busy","pending publication permits two bounded immutable results without another native owner");
                Require(Test.Residency->FailRequest(Peer->Token,Issuer),"peer failure releases only that external publication-overlap token");
                const auto Held=Test.Runtime->CaptureRender();
                Require(Held==Before&&Test.Residency->GetInfo().Visual.PublicationReservedBytes==Info.PublicationReservedBytes,
                    "overlapping computation changes neither actual old cover nor pending native reservation");
            }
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
            if(Mode!=3){Require(Test.Residency->GetInfo().Visual.PublicationJobs==1&&!Test.TakeRequest(Issuer),"cancellation dropped still-queued input pins or reopened source work before drain");
                Second->Released.store(true);First->Released.store(true);}
            const auto Stale=Info.Stale,Publications=Info.Publications;
            Wait("publication-drain",[&]{Test.Step();return Test.Residency->GetInfo().Visual.PublicationJobs==0;});
            const auto After=Test.Residency->GetInfo().Visual;
            if(Mode==0)Require(After.Publications>Publications&&After.Stale==Stale,"unrelated source revision invalidated immutable publication inputs");
            else Require(After.Stale>Stale,"affected override policy or physical snapshot admitted a stale prepared cohort");
            if(Mode==3)Require(RequiredRequested&&RequiredVolumeRequested,"physical collar fixture did not inspect canonical and complete-root request order");
            Require(After.PublicationPreparedBytes==0&&After.PublicationReservedBytes==0,"completed or canceled publication retained its reservation diagnostics");
            if(Overlapped){
                Require(Test.Residency->Complete(Overlapped->Token,Issuer,Data(*Overlapped)).empty(),"overlapped result survives unchanged pending wanted/neighbor identities and unrelated source revision");
                Wait("overlap-result-drain",[&]{Test.Step();return Test.Residency->GetInfo().Visual.Jobs==0;});
            }
        }
    }
    void VisualPlanPairReuse(){
        using testing::ReferenceVisualTilePlan;
        const std::array<VisualTileKey,28>Required{{{-8,0,-7,0},{-8,0,-6,0},{-8,0,-5,0},{-8,0,-4,0},{-8,0,-3,0},{-7,-1,-5,0},{-7,-1,-4,0},{-7,-1,-3,0},{-7,0,-7,0},{-7,0,-3,0},{-6,-1,-7,0},{-6,-1,-6,0},{-6,-1,-5,0},{-6,-1,-4,0},{-6,0,-7,0},{-6,0,-3,0},{-5,-1,-6,0},{-5,-1,-4,0},{-5,-1,-3,0},{-5,0,-7,0},{-5,0,-3,0},{-4,-1,-6,0},{-4,-1,-4,0},{-4,0,-7,0},{-4,0,-6,0},{-4,0,-5,0},{-4,0,-4,0},{-4,0,-3,0}}};
        const std::array<VisualTileKey,2>Refine{{{-1,-1,-1,1},{-4,0,0,2}}};
        // Exact forced-key union in CompletionViews1024-02. Replay both
        // conservative unknown faces and stable certified-empty predicates.
        const std::array<VisualTileKey,18>ActualRefine{{{-6,-1,-3,1},{-6,0,-1,2},{-6,0,0,2},{-5,-1,-3,1},{-5,-1,-1,2},{-5,0,-1,2},{-5,0,0,2},{-4,-1,-4,1},{-4,0,-4,3},{-4,0,-3,2},{-4,0,-3,3},{-4,0,-2,2},{-4,0,-2,3},{-4,0,-1,2},{-4,0,-1,3},{-3,0,-4,3},{-3,0,-3,3},{-2,0,-4,3}}};
        std::uint64_t OldBalanceCalls{},NewBalanceCalls{},OldEmptyCalls{},NewEmptyCalls{};unsigned Cases{};
        for(const auto Distance:{64.,256.,512.,1024.})for(const auto Spacing:{.5,1.,2.})for(unsigned Mode=0;Mode<4;++Mode){
            const auto Capacity=Mode==0?SourceVisualCapacity{192,256,512}:Mode==1?SourceVisualCapacity{320,512,1024}:SourceVisualCapacity{768,1024,2048};
            const auto Position=Mode==3?glm::dvec3(0,16,0):glm::dvec3(-190,17,-154);
            const std::span<const VisualTileKey>Fine=Mode==3?std::span<const VisualTileKey>{}:Required;
            const std::span<const VisualTileKey>Forced=Mode>=2?std::span<const VisualTileKey>(ActualRefine):Refine;
            const auto Optional=Mode==0?std::size_t(0):Mode==1?std::size_t(2):Mode==2?std::size_t(24):SIZE_MAX;
            const auto Balance=[&](VisualTileKey A,VisualTileKey B){return Mode<2||((A.X+B.X+3*A.Y+B.Z+7*A.Level)%5)!=0;};
            const auto Empty=[&](VisualTileKey K){return Mode>=2&&((K.X+3*K.Y+7*K.Z+K.Level)%4)==0;};
            const auto OriginalUnforced=ReferenceVisualTilePlan::Build(Position,Distance,Spacing,Capacity.Leaves,{},Fine,Balance,Empty,Optional,Capacity.Records,Capacity.Certificates);
            const auto ReusedUnforced=VisualTilePlan::Build(Position,Distance,Spacing,Capacity.Leaves,{},Fine,Balance,Empty,Optional,Capacity.Records,Capacity.Certificates);
            Require(bool(OriginalUnforced)==bool(ReusedUnforced),"graph-only reuse changed original unforced plan admission");
            if(OriginalUnforced)Require(OriginalUnforced->Roots==ReusedUnforced->Roots&&OriginalUnforced->Leaves==ReusedUnforced->Leaves&&
                OriginalUnforced->EmptyLeaves==ReusedUnforced->EmptyLeaves&&OriginalUnforced->RequiredParents==ReusedUnforced->RequiredParents&&
                OriginalUnforced->CapacityLimited==ReusedUnforced->CapacityLimited&&OriginalUnforced->RequiredComplete==ReusedUnforced->RequiredComplete&&
                OriginalUnforced->RefinementComplete==ReusedUnforced->RefinementComplete,"graph-only reuse changed frozen original output");
            const auto Old=ReferenceVisualTilePlan::Build(Position,Distance,Spacing,Capacity.Leaves,Forced,Fine,
                [&](auto A,auto B){++OldBalanceCalls;return Balance(A,B);},[&](auto K){++OldEmptyCalls;return Empty(K);},Optional,Capacity.Records,Capacity.Certificates,true);
            const auto New=VisualTilePlan::Build(Position,Distance,Spacing,Capacity.Leaves,Forced,Fine,
                [&](auto A,auto B){++NewBalanceCalls;return Balance(A,B);},[&](auto K){++NewEmptyCalls;return Empty(K);},Optional,Capacity.Records,Capacity.Certificates);
            Require(bool(Old)==bool(New),"pair-reuse planner changed admission against frozen original");
            if(Old)Require(Old->Roots==New->Roots&&Old->Leaves==New->Leaves&&Old->EmptyLeaves==New->EmptyLeaves&&
                Old->RequiredParents==New->RequiredParents&&Old->CapacityLimited==New->CapacityLimited&&
                Old->RequiredComplete==New->RequiredComplete&&Old->RefinementComplete==New->RefinementComplete,
                "pair-reuse planner changed exact leaves, mandatory split order, proofs or capacity termination");
            ++Cases;
        }
        const std::array<VisualTileKey,1>InteriorTarget{{{-2,-2,-2,1}}};
        const auto Original=ReferenceVisualTilePlan::Build({0,0,0},256,1.,768,InteriorTarget,{},[](auto,auto){return true;},[](auto){return false;},0,1024,2048);
        const auto Closed=VisualTilePlan::Build({0,0,0},256,1.,768,InteriorTarget,{},[](auto,auto){return true;},[](auto){return false;},0,1024,2048);
        Require(Original&&Closed&&!Original->RefinementComplete&&!Original->CapacityLimited&&Closed->RefinementComplete&&!Closed->CapacityLimited,
            "forced interior refinement must complete required coarser balance closure even with zero optional splits");
        const auto Bounded=VisualTilePlan::Build({0,0,0},256,1.,8,InteriorTarget,{},[](auto,auto){return true;},[](auto){return false;},0,1024,2048);
        Require(Bounded&&Bounded->CapacityLimited&&!Bounded->RefinementComplete&&Bounded->Leaves.size()<=8,
            "required forced closure must still deny honestly at actual leaf capacity");
        const auto Actual=VisualTilePlan::Build({-190,17,-154},1024,1.,768,ActualRefine,Required,
            [](auto,auto){return true;},[](auto){return false;},0,1024,2048);
        Require(Actual.has_value(),"captured1024 forced-key replay must remain a bounded admitted plan");
        std::cout<<"[Terrain:VisualPlanForcedReplay] Forced="<<ActualRefine.size()<<" Leaves="<<Actual->Leaves.size()
            <<" Proofs="<<Actual->EmptyLeaves.size()<<" Limited="<<Actual->CapacityLimited<<" Required="<<Actual->RequiredComplete
            <<" Refined="<<Actual->RefinementComplete<<'\n';
        for(const auto Position:{glm::dvec3(-64,-64,-64),glm::dvec3(-.001,.001,-.001),glm::dvec3(64,64,64)}){
            const auto Old=ReferenceVisualTilePlan::Build(Position,256,1.,192);
            const auto New=VisualTilePlan::Build(Position,256,1.,192);
            Require(Old&&New&&Old->Leaves==New->Leaves&&Old->Roots==New->Roots&&Old->RequiredParents==New->RequiredParents&&
                Old->CapacityLimited==New->CapacityLimited,"unconfigured predicates or dyadic negative boundary changed exact optional tie order");
        }
        Require(NewBalanceCalls<OldBalanceCalls&&NewEmptyCalls<OldEmptyCalls,"per-build reuse did not remove repeated immutable predicate work");
        Require(VisualTilePlan::GetMaximumBuildScratchBytes(1024,2048)<1024*1024&&
            VisualTilePlan::GetMaximumBuildScratchBytes(1025,2048)==SIZE_MAX,
            "planner graph/returned vectors must remain bounded and reject oversized scratch envelopes");
        std::cout<<"[Terrain:VisualPlanPairReuse] Cases="<<Cases<<" Balance="<<OldBalanceCalls<<"->"<<NewBalanceCalls
            <<" Empty="<<OldEmptyCalls<<"->"<<NewEmptyCalls<<'\n';
    }
    void LargeVisualPlanCapacity(){
        constexpr std::size_t MiB=1024u*1024u;
        const auto Previous=GetSourceVisualCapacity(128*MiB-1),Large=GetSourceVisualCapacity(128*MiB);
        Require(Previous==SourceVisualCapacity{768,1024,2048}&&GetSourceVisualCapacity(80*MiB)==Previous&&
            Large==SourceVisualCapacity{1024,1536,2048}&&GetSourceVisualCapacity(160*MiB)==Large,
            "large reservation tier changed smaller defaults or missed exact128MiB boundary");
        const auto Mixed=GetSourceExteriorCapacity(160*MiB);
        Require(GetSourceExteriorCapacity(128*MiB-1)==Previous&&Mixed==SourceVisualCapacity{1536,2304,2048},
            "mixed metadata calibration changed smaller profiles or escaped its bounded reservation");
        Require(GetSourceExteriorCapacity(256*MiB-1)==Mixed&&GetSourceExteriorCapacity(256*MiB)==SourceVisualCapacity{2048,2304,2048}&&
            GetSourceVisualCapacity(256*MiB)==Large,"256MiB combined profile changed a lower or pure/live/certificate ceiling");
        // Actual Native38/512-F:537 height leaves/713 records left487 leaves;
        // the486-leaf volume plan could not perform its next bounded split.
        const auto MixedLeaves=std::min<std::size_t>(1024,Mixed.Leaves-537),
            MixedRecords=std::min<std::size_t>(1536,Mixed.Records-713);
        Require(Large.Leaves-537<486+7&&MixedLeaves>=486+7&&
            GetExteriorVolumePlanWorkBytes(MixedLeaves,MixedRecords)!=SIZE_MAX&&
            GetExteriorHeightPlanWorkBytes(std::min<std::size_t>(1024,Mixed.Leaves-486),
                std::min<std::size_t>(1536,Mixed.Records-823))!=SIZE_MAX,
            "mixed calibration still starved the observed split or passed oversized inputs to a pure planner");
        Require(VisualTilePlan::Build({0,0,0},32,1.,8,{},{},{},{},0,1536,2048).has_value()&&
            !VisualTilePlan::Build({0,0,0},32,1.,8,{},{},{},{},0,1537,2048)&&
            !VisualTilePlan::Build({0,0,0},32,1.,1025,{},{},{},{},0,1536,2048)&&
            !VisualTilePlan::Build({0,0,0},32,1.,8,{},{},{},{},0,1536,2049),
            "only the bounded record ceiling may expand; leaf/certificate validators remain exact");
        const auto OldScratch=VisualTilePlan::GetMaximumBuildScratchBytes(Previous.Leaves,Previous.Certificates);
        const auto NewScratch=VisualTilePlan::GetMaximumBuildScratchBytes(Large.Leaves,Large.Certificates);
        Require(NewScratch>OldScratch&&NewScratch-OldScratch<128*1024&&NewScratch<MiB&&
            (Large.Leaves-Previous.Leaves)*sizeof(VisualTileFaces)==33'454'080,
            "large tier scratch or potential retained face payload escaped its explicit estimate");
        Require(MaximumRenderTerrainChunks==4096&&RenderStage::MaximumPhysicalChunks==512&&EditCoordinator::MaximumActiveChunks==512&&MaximumPackedVisualMeshVertices==16384&&MaximumPackedVisualMeshIndices==49152&&
            GetSourceVisualWorkBudget(16*MiB)==8*MiB&&GetSourceVisualPayloadBudget(160*MiB,16*MiB)==176*MiB&&
            MaximumSourceVisualPayloadBytes==1024*MiB&&GetSourceVisualPayloadBudget(384*MiB,16*MiB)==1024*MiB&&
            GetSourceVisualPayloadBudget(256*MiB,16*MiB)==272*MiB&&SourceVisualResidency::MaximumBytes==64*MiB,
            "planning tier must not grant geometry, renderer, work or source payload capacity");
        const std::array<VisualTileKey,28>Required{{{-8,0,-7,0},{-8,0,-6,0},{-8,0,-5,0},{-8,0,-4,0},{-8,0,-3,0},{-7,-1,-5,0},{-7,-1,-4,0},{-7,-1,-3,0},{-7,0,-7,0},{-7,0,-3,0},{-6,-1,-7,0},{-6,-1,-6,0},{-6,-1,-5,0},{-6,-1,-4,0},{-6,0,-7,0},{-6,0,-3,0},{-5,-1,-6,0},{-5,-1,-4,0},{-5,-1,-3,0},{-5,0,-7,0},{-5,0,-3,0},{-4,-1,-6,0},{-4,-1,-4,0},{-4,0,-7,0},{-4,0,-6,0},{-4,0,-5,0},{-4,0,-4,0},{-4,0,-3,0}}};
        // Exact43 forced-target union from CompletionViews1024-03. Immutable
        // actual face facts are unavailable here; unknown contacts deliberately
        // remain conservative, so this replay does not promise live coverage.
        const std::array<VisualTileKey,43>Forced{{{-7,-1,-2,1},{-6,-1,-3,1},{-6,-1,-2,1},{-6,-1,-1,1},{-6,0,-1,2},{-5,-1,-3,1},{-5,-1,-2,1},{-5,-1,-1,1},{-5,-1,-1,2},{-5,0,-1,2},{-4,-1,-4,1},{-4,-1,-4,3},{-4,-1,-3,2},{-4,-1,-3,3},{-4,-1,-2,3},{-4,-1,-1,1},{-4,0,-4,3},{-4,0,-3,2},{-4,0,-3,3},{-4,0,-2,2},{-4,0,-2,3},{-4,0,-1,3},{-3,-1,-4,3},{-3,-1,-3,3},{-3,-1,-1,1},{-3,0,-4,3},{-3,0,-3,3},{-2,-1,-4,1},{-2,-1,-4,3},{-2,-1,-1,1},{-2,0,-5,1},{-2,0,-4,2},{-2,0,-4,3},{-2,0,-3,3},{-1,-1,-4,1},{-1,-1,-4,3},{-1,-1,-3,1},{-1,-1,-2,1},{-1,-1,-1,1},{-1,0,-4,1},{-1,0,-4,2},{-1,0,-4,3},{-1,0,-3,1}}};
        const auto Build=[&](SourceVisualCapacity C){return VisualTilePlan::Build({-190,17,-154},1024,1.,C.Leaves,Forced,Required,
            [](auto,auto){return true;},[](auto){return false;},0,C.Records,C.Certificates);};
        const auto Before=Build(Previous),After=Build(Large);
        Require(Before&&After&&Before->CapacityLimited&&!Before->RefinementComplete&&After->Leaves.size()>Before->Leaves.size(),
            "captured forced shape must exercise real extra metadata admission rather than invent completeness");
        const auto Reference=testing::ReferenceVisualTilePlan::Build({-190,17,-154},1024,1.,Large.Leaves,Forced,Required,
            [](auto,auto){return true;},[](auto){return false;},0,Large.Records,Large.Certificates,true);
        Require(Reference&&Reference->Roots==After->Roots&&Reference->Leaves==After->Leaves&&Reference->EmptyLeaves==After->EmptyLeaves&&
            Reference->RequiredParents==After->RequiredParents&&Reference->CapacityLimited==After->CapacityLimited&&
            Reference->RequiredComplete==After->RequiredComplete&&Reference->RefinementComplete==After->RefinementComplete,
            "larger bounded tier changed exact planner behavior beyond admission limits");
        std::int64_t RootVolume{},LeafVolume{};std::set<VisualTileKey>Records;
        for(const auto&R:After->Roots)RootVolume+=R.Span()*R.Span()*R.Span();
        const auto Retain=[&](VisualTileKey K,bool Empty){LeafVolume+=K.Span()*K.Span()*K.Span();if(!Empty)Records.insert(K);
            const auto Half=[](std::int64_t V){return V/2-(V%2<0);};while(K.Level<After->Roots.front().Level){
                K={Half(K.X),Half(K.Y),Half(K.Z),std::uint8_t(K.Level+1)};Records.insert(K);}};
        for(const auto&K:After->Leaves)Retain(K,false);for(const auto&K:After->EmptyLeaves)Retain(K,true);
        Require(RootVolume==LeafVolume&&After->Leaves.size()<=Large.Leaves&&Records.size()<=Large.Records&&
            Records.size()+After->EmptyLeaves.size()<=Large.Certificates,"expanded admission omitted volume or exceeded live metadata bounds");
        std::cout<<"[Terrain:LargeVisualPlan] Forced="<<Forced.size()<<" OldLeaves="<<Before->Leaves.size()<<" NewLeaves="<<After->Leaves.size()
            <<" Records="<<Records.size()<<" Proofs="<<After->EmptyLeaves.size()<<" Limited="<<After->CapacityLimited<<" Refined="<<After->RefinementComplete
            <<" Scratch="<<NewScratch<<" ExtraFaceCapacityBytes="<<33'454'080<<'\n';
    }
    void HighVisualPlanCapacity(){
        LargeVisualPlanCapacity();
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
            Require(RootVolume==LeafVolume&&Records.size()<=High.Records&&MaximumRenderTerrainChunks==4096&&RenderStage::MaximumPhysicalChunks==512&&SourceVisualResidency::MaximumBytes==MinimumSourceVisualPayloadBytes&&
                GetSourceVisualPayloadBudget(80*MiB,16*MiB)==96*MiB&&MaximumSourceVisualPayloadBytes==1024*MiB,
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
            Require(GetCombinedTerrainRenderLimit(&Profile)==159*MiB,"explicit profile retains fine32 plus selected127 within bounded converted maximum");
            Profile.ResidentGeometryBudget=192*MiB;Profile.TerrainResidentGeometryBudget=160*MiB;
            Require(Profile.IsValid()&&Profile.GetBlockGridResidentGeometryBudget()==32*MiB&&
                GetCombinedTerrainRenderLimit(&Profile)==192*MiB&&
                GetSourceVisualPayloadBudget(Profile.GetTerrainResidentGeometryBudget(),16*MiB)==176*MiB,
                "calibrated High keeps converted and source ceilings independent and guarantees32MiB scenery");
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
                if(const auto R=Overflow.TakeRequest(Issuer)){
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
            Require(!VisualTilePlan::Build({8,24,8},256,1.,192,{},{},{},{},0,1537,512)&&!VisualTilePlan::Build({8,24,8},256,1.,192,{},{},{},{},0,256,2049),"planner rejects unbounded record and proof requests");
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
            auto FaceOwner=std::make_unique<std::array<VisualTileFaces,5>>();
            auto&Air=(*FaceOwner)[0];auto&FarContour=(*FaceOwner)[1];auto&Solid=(*FaceOwner)[2];
            auto&Thin=(*FaceOwner)[3];auto&Outside=(*FaceOwner)[4];
            for(auto&Face:Air.Faces)Face.Samples.fill(AirSample);
            FarContour=Air;Solid=Air;for(auto&Face:Solid.Faces)Face.Samples.fill(Sample{-1024,1});
            FarContour.Faces[0].Samples[32+33*32]={-1024,1};
            const VisualTileKey Fine{7,0,0,0},Coarse{1,0,0,3};
            Require(HasNoVisualBoundary(Fine,VisualFaceCertificate(Air),Coarse,VisualFaceCertificate(FarContour)),"exact uniform contact patch permits only irrelevant balance exemption");
            Thin=Air;Thin.Faces[1].Samples[16+33*16]={-1024,1};
            Require(!HasNoVisualBoundary(Fine,VisualFaceCertificate(Thin),Coarse,VisualFaceCertificate(Air)),"thin fine face component keeps conservative balancing");
            Require(!HasNoVisualBoundary(Fine,VisualFaceCertificate(Air),Coarse,VisualFaceCertificate(Solid)),"disagreeing uniform phases never bypass balancing");
            Outside=Air;Outside.Faces[0].Samples[5+33*2]={-1024,1};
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
                auto FacesOwner=std::make_unique<VisualTileFaces>();auto&Faces=*FacesOwner;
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
            if(const auto R=Test.TakeRequest(Issuer)){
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
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);Request=Test.TakeRequest(Issuer);return bool(Request);});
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
        Until([&]{Test.Step(); Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1); Claimed=Test.TakeRequest(Issuer); return Claimed.has_value();});
        Require(!Test.TakeRequest({{12,1},5}),"visual tokens retain issuing run authorization");
        const std::vector<std::uint8_t> Dummy(32*32*32*6);
        const auto VisualToken=Claimed->Token;
        Test.Areas={Area({100,0,0})};
        Require(Test.Residency->SetDemand(Test.Areas),"physical demand arrives while sole producer holds visual request");
        Require(Test.Residency->Complete(VisualToken,Issuer,Dummy)=="Stale",
            "physical preemption invalidates visual completion immediately instead of producer-blocking Busy");
        const auto Physical=Test.TakeRequest(Issuer);
        Require(Physical && Physical->Token!=VisualToken && Physical->Bounds.Min.X>=99*32 && Physical->Bounds.Min.X<=101*32,
            "same producer can immediately take required physical source work without visual deadline expiry");
        Require(Test.Residency->FailRequest(Physical->Token,Issuer),"physical request retains normal issuer ownership");
        Test.Areas.clear();
        Until([&]{Test.Step();Test.Residency->UpdateVisualDemand(Camera,640,360,&Policy,1);
            Claimed=Test.TakeRequest(Issuer);return Claimed.has_value();});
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
            if(const auto Request=Test.TakeRequest(Issuer)) {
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
        // Observe the first ticket before Poll can commit a fast worker's result.
        Until([&] {
            F.Persistence->Pump();
            Require(F.Residency->SetDemand(F.Areas), "fallback demand accepted");
            F.Residency->Step();
            return F.Runtime->GetEditResourceInfo().PendingEdits != 0;
        });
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
    #include "BorrowedAdmissionFixture.hpp"
    #include "SourcePauseFixture.hpp"
    void DisjointSourcePackets(bool Intersect=false,unsigned CapacityPolicy=0) {
        constexpr ProjectId Project{{8,6,9,1}};
        const ChunkKey A{0,0,0},B{Intersect?2:10,0,0},C{20,0,0};
        const SamplePoint AP{2,2,2},BP{B.X*32+2,2,2},CP{C.X*32+2,2,2};
        const Sample Solid{-1024,1};
        Field Author;Archive Files;
        Take(Author.Commit(Change(Author,AP,Solid)));Take(Author.Commit(Change(Author,BP,Solid)));
        if(CapacityPolicy)Take(Author.Commit(Change(Author,CP,Solid)));
        const auto Captured=Take(CaptureTerrain(Author,Project,GetTerrainDatasetId(Project)));Files.Add(Captured);
        const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Captured.ManifestDigest}),Project,GetTerrainDatasetId(Project)));
        Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Authored),Manifest,Files.Reader())));
        F.Areas={Area(A)};F.Ready(A);
        const auto Before=F.Storage.GetRevision();
        const auto SourceBefore=F.Source->GetRevision();
        Require(Before==1&&Take(F.Storage.Read(AP))==Solid,"source pair fixture must start with one real admission");
        // Ticket 2 must belong to B. Independent reads can finish in either
        // order, so request C only once B owns the admission slot. Keep both
        // results eligible before retiring A, without polling a receipt.
        const auto AwaitAdmission = [&](unsigned Expected) {
            Until([&] {
                F.Persistence->Pump();
                Require(F.Residency->SetDemand(F.Areas), "pair demand accepted");
                F.Residency->Step();
                return F.Runtime->GetEditResourceInfo().PendingEdits == 1 &&
                    F.Residency->GetPhysicalInfo().Admitting == Expected;
            });
        };
        F.Areas={Area(A),Area(B)};
        AwaitAdmission(1);
        if (CapacityPolicy) {
            F.Areas.push_back(Area(C));
            AwaitAdmission(2);
        }
        Until([&]{return F.Runtime->GetEditResourceInfo().PreparedEdits==1;});
        const EditTicket Admission=2,Retirement=3;
        struct Gate{std::atomic<bool>Started{},Released{};};
        struct Release{std::array<std::shared_ptr<Gate>,2>Gates;void Open(){for(const auto&G:Gates)if(G)G->Released.store(true);}
            ~Release(){Open();}}Held;
        for(auto&G:Held.Gates){G=std::make_shared<Gate>();F.Runtime->QueueSourceRead([G]{G->Started.store(true);
            const auto End=PersistenceClock::now()+5s;while(!G->Released.load()&&PersistenceClock::now()<End)std::this_thread::yield();});}
        Until([&]{return Held.Gates[0]->Started.load()&&Held.Gates[1]->Started.load();});
        F.Areas={Area(B)};if(CapacityPolicy)F.Areas.push_back(Area(C));
        Require(F.Residency->SetDemand(F.Areas),"withdrawn source demand accepted");F.Residency->Step();
        Require(F.Runtime->GetEditResourceInfo().PendingEdits==(Intersect?1u:2u),
            "exact source dependency gate did not distinguish disjoint from intersecting read halos");
        // For this sparse fixture targets{0} and{2} differ, but their captured
        // read halos share key1. The native gate must use Dependencies, not
        // target inequality. Far B has a truly disjoint captured closure.
        const auto Queued=F.Residency->GetPhysicalInfo();
        Require(Queued.Admitting==(CapacityPolicy?2u:1u)&&Queued.Retiring==1&&!F.Residency->Covers(Area(B))&&
            Take(F.Storage.Read(AP))==Solid&&Take(F.Storage.Read(BP))==AirSample,
            "queued source packets granted readiness or changed physical samples before publication");
        Require(!F.Residency->Consume({UINT64_MAX,EditStatus::Committed,0}),"foreign ticket stole a source slot");
        for(unsigned I=0;I<8;++I){F.Residency->Step();Require(F.Runtime->GetEditResourceInfo().PendingEdits==(Intersect?1u:2u),
            "source pipeline admitted another same-role packet or exceeded two source slots");}
        if(CapacityPolicy){
            Require(!Intersect&&F.Runtime->Cancel(Admission)&&F.Runtime->Cancel(Retirement),"policy fixture cancels actual pair before commit");
            F.Areas={Area(A),Area(B),Area(C)};Require(F.Residency->SetDemand(F.Areas),"clearing source re-demanded while pending");
            Held.Open();std::map<EditTicket,EditReceipt>Stopped;
            Until([&]{for(const auto&R:F.Runtime->Poll())Stopped.emplace(R.Ticket,R);return Stopped.size()==2;});
            Require(Stopped.contains(Admission)&&Stopped.contains(Retirement)&&
                Stopped.at(Admission).Status==EditStatus::Canceled&&Stopped.at(Retirement).Status==EditStatus::Canceled&&
                !Stopped.at(Admission).CommittedRevision&&!Stopped.at(Retirement).CommittedRevision&&F.Storage.GetRevision()==Before,
                "policy control must actually cancel/drain both jobs without inventing a commit");
            // Explicit policy-only stimulus, like the existing source leaf
            // capacity fallback control: rewrite a canceled zero-commit receipt
            // after real drain, never fabricate samples or renderer success.
            auto Pressure=Stopped.at(Admission);Pressure.Status=EditStatus::FieldBytesExceeded;
            Require(F.Residency->Consume(Pressure),"source did not own exact admission ticket");
            // C is already decoded/eligible and its admission slot is free.
            // Fresh C must not refill around B's serial retry and keep the
            // source pipeline permanently non-idle under continued demand.
            for(unsigned I=0;I<8;++I){F.Residency->Step();Require(!F.Runtime->GetEditResourceInfo().PendingEdits&&
                Take(F.Storage.Read(CP))==AirSample&&!F.Residency->Covers(Area(C)),
                "eligible third admission refilled around the serial retry drain barrier");}
            Require(F.Residency->GetPhysicalInfo().Failures==0&&F.Residency->Consume(Stopped.at(Retirement)),
                "peer-canceled retry either hid ownership or became a premature permanent failure");
            Require(F.Runtime->GetEditResourceInfo().PendingEdits==1,"peer drain did not start exactly one ordinary serial retry");
            if(CapacityPolicy==2){
                Require(F.Runtime->Cancel(4),"ordinary retry actual job canceled for intrinsic failure control");
                std::optional<EditReceipt>Serial;
                Until([&]{for(const auto&R:F.Runtime->Poll())Serial=R;return Serial.has_value();});
                Require(Serial->Ticket==4&&Serial->Status==EditStatus::Canceled&&!Serial->CommittedRevision,
                    "serial intrinsic control did not drain its actual zero-commit job");
                Serial->Status=EditStatus::FieldBytesExceeded;Require(F.Residency->Consume(*Serial),"ordinary retry receipt ownership lost");
                // Typed FieldBytesExceeded maps to the existing LimitExceeded
                // policy: a WHOLE leaf first falls back to bounded16^3 packets.
                // Keep that contract, including serial-only ownership. Only a
                // subsequent actual subpacket capacity failure is permanent.
                Require(F.Runtime->GetEditResourceInfo().PendingEdits==1&&!F.Residency->GetPhysicalInfo().Failures&&
                    !F.Residency->Covers(Area(B))&&Take(F.Storage.Read(BP))==AirSample&&Take(F.Storage.Read(CP))==AirSample,
                    "whole-leaf capacity fallback lost serial ownership or granted readiness");
                Require(F.Runtime->Cancel(5),"actual bounded fallback packet canceled for intrinsic failure control");
                std::optional<EditReceipt>Fallback;
                Until([&]{for(const auto&R:F.Runtime->Poll())Fallback=R;return Fallback.has_value();});
                Require(Fallback->Ticket==5&&Fallback->Status==EditStatus::Canceled&&!Fallback->CommittedRevision,
                    "intrinsic fallback control did not drain its actual zero-commit subpacket");
                Fallback->Status=EditStatus::FieldBytesExceeded;
                Require(F.Residency->Consume(*Fallback),"bounded fallback receipt ownership lost");
                Until([&]{F.Step();return F.Residency->Covers(Area(C))&&!F.Runtime->GetEditResourceInfo().PendingEdits;});
                Require(F.Residency->GetPhysicalInfo().Failures==1&&F.Residency->GetPhysicalInfo().Failed==1&&
                    !F.Runtime->GetEditResourceInfo().PendingEdits&&!F.Residency->Covers(Area(B)),
                    "intrinsic serial capacity failure was hidden by an unbounded retry");
                Require(Take(F.Storage.Read(CP))==Solid,"failed serial-only record blocked an unrelated ready admission");
                Require(F.Residency->RetryFailures()==1,"failed serial retry remains explicitly retryable");
            }
            F.Ready(A);F.Ready(B);F.Ready(C);
            Require(Take(F.Storage.Read(AP))==Solid&&Take(F.Storage.Read(BP))==Solid,
                "canceled/re-demanded peer or serial retry changed exact source samples");
        }else{
            std::vector<EditTicket>Semantic;
            if(!Intersect){
                for(const int X:{640,960})Semantic.push_back(Take(F.Runtime->Submit(std::vector{SampleWrite{{X+2,2,2},Solid}})));
                Require(F.Runtime->GetEditResourceInfo().PendingEdits==EditCoordinator::MaximumOutstanding&&
                    F.Runtime->Submit(std::vector{SampleWrite{{1282,2,2},Solid}}).error()==EditStatus::OutstandingEditsExceeded,
                    "two source slots changed the shared four-edit coordinator envelope");
                for(const auto T:Semantic)Require(F.Runtime->Cancel(T),"semantic bounded fixture canceled before commit");
            }
            Held.Open();bool AdmissionOwned=false,RetirementOwned=false;
            Until([&]{F.Persistence->Pump();Require(F.Residency->SetDemand(F.Areas),"current pair demand accepted");F.Residency->Step();
                for(const auto&R:F.Runtime->Poll()){
                    if(std::ranges::find(Semantic,R.Ticket)!=Semantic.end()){
                        Require(R.Status==EditStatus::Canceled&&!F.Residency->Consume(R),"source stole a semantic receipt");continue;
                    }
                    Require(R.Status==EditStatus::Committed&&F.Residency->Consume(R),"actual source packet receipt was not routed to its owner");
                    AdmissionOwned|=R.Ticket==Admission;RetirementOwned|=R.Ticket==Retirement;
                }
                return AdmissionOwned&&RetirementOwned&&F.Residency->Covers(Area(B))&&!F.Residency->GetPhysicalInfo().Retiring;});
            Require(Take(F.Storage.Read(AP))==AirSample&&Take(F.Storage.Read(BP))==Solid&&F.Source->GetRevision()==SourceBefore&&
                !F.Residency->GetPhysicalInfo().Failures,"disjoint/serialized materialization changed source semantics or exact samples");
        }
        F.Empty();Require(!F.Runtime->GetEditResourceInfo().PendingEdits,"source pair left coordinator work after retirement drain");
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
        auto First = F.TakeRequest(Issuer); Require(bool(First), "Main procedural request becomes available");
        Require(!F.Residency->Covers(Area({0, 0, 0})), "unresolved generated source is not authoritative air");
        Require(F.Residency->Complete(First->Token, {{12, 1}, 5}, {}).size() > 0, "foreign execution cannot submit result");
        Require(F.Residency->FailRequest(First->Token, Issuer), "generation failure is explicit");
        Require(F.Residency->GetInfo().Failed == 1 && !F.Residency->Covers(Area({0, 0, 0})), "failure does not open coverage");
        Require(F.Residency->RetryFailures() == 1, "explicit retry creates fresh activity");
        F.Step(); auto Retried = F.TakeRequest(Issuer); Require(Retried && Retried->Token != First->Token, "retry token differs");
        Require(F.Residency->Complete(First->Token, Issuer, {}).size() > 0, "stale generation result is rejected");
        F.Areas = {Area({20, 0, 0})}; F.Step(); F.Areas = {Area({0, 0, 0})}; F.Step();
        Require(!F.Residency->Complete(Retried->Token, Issuer, {}).empty(), "withdrawal and re-demand do not resurrect old token");
        Until([&] {
            F.Step();
            while (const auto Request = F.TakeRequest(Issuer)) {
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
#include "RendererSourceTerrainEconomics.hpp"
}
int main(int Argc,char **Argv) try {
    if(Argc==3 && std::string_view(Argv[1])=="--render-resource-economics") {
        SourceTerrainResourceEconomics(std::filesystem::path(Argv[2]));return 0;
    }
    // Separate pacing diagnostic only. The default process and all fixture
    // predicates/deadlines remain untouched. Real gameplay can initialize
    // these shipped SDL ticks through Random's ordinary default constructor.
    struct HostClockScope{
        bool Active{};
        HostClockScope(){const auto*Value=std::getenv("GARGANTUAN_GROUNDWORK_HOST_CLOCK");
            if(Value&&std::string_view(Value)=="SDL"){(void)SDL_GetTicksNS();Active=true;
                std::cout<<"[Terrain:HostClockDiagnostic] ShippedSDLTicks=1 OriginalDefaultClockQualification=0\n";}}
        ~HostClockScope(){if(Active)SDL_Quit();}
    }HostClock;
    if(Argc==2 && std::string_view(Argv[1])=="--numeric-membership-index") {NumericMembershipIndexControl();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-regional-height-read") {ExteriorRegionalHeightReads();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-coherent-frontier") {ExteriorCoherentFrontiers();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-coherent-plan-build") {ExteriorCoherentFrontiers(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-pair-decision-reuse") {ExteriorCoherentFrontiers(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-immediate-height") {ExteriorHeightOwnerAcquisition(false,false,false,1);ExteriorHeightOwnerAcquisition(false,false,false,2);ExteriorHeightOwnerAcquisition();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-reentry") {ExteriorRetiredHeightReentry();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-base-override") {ExteriorCanonicalBaseOverride();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-plan-build-local") {PhysicalHeightDemandEnvelope();ExteriorHeightReadPlanning();ExteriorPlannedCancellationControls();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-clear-diagnostics") {SourceVisualQueryBoundaries();ExteriorObserverDiagnosticParity();ExteriorPlannedCancellationControls();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-observer-edit-fence") {SourceObserverRegionalEditFence();ExteriorPlannedCancellationControls();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-pending-hold") {ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,false,false,true);ExteriorPlannedCancellationControls();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-pending-hold-only") {ExteriorHeightMixedPublication(false,false,nullptr,false,0,nullptr,false,false,false,true,false,false,false,false,true);return 0;}
    if(Argc==2 && (std::string_view(Argv[1])=="--exterior-high-profile"||std::string_view(Argv[1])=="--exterior-generation-fairness")) {LargeVisualPlanCapacity();ExteriorGenerationFairness();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-plan-build-cancel") {ExteriorPlannedCancellationControls(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-local-build") {PhysicalHeightDemandEnvelope();ExteriorHeightReadPlanning();ExteriorHeightMixedPublication(false,false,nullptr,false,3,nullptr,true);ExteriorHeightMixedPublication(false,false,nullptr,false,4,nullptr,true);ExteriorHeightMixedPublication(false,false,nullptr,false,5,nullptr,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-same-step-query") {SourceVisualHeightContactBoundaries();SourceVisualQueryBoundaries();ExteriorSameStepQueries();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-availability-query") {ExteriorAvailabilityQueries();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-borrowed-admissions") {BorrowedSourceAdmissions(false);BorrowedSourceAdmissions(true);BorrowedSourceAdmissions(true,true);BorrowedSourceAdmissions(true,false,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-shared-read-admissions") {BorrowedSourceAdmissions(true,true,false,true);BorrowedSourceAdmissions(true,false,false,true,true);BorrowedSourceAdmissions(true,true,true,true);SourceSharedReadSemanticFence();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-pause-claims") {SourcePauseClaims();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--streaming-service-denied") {StreamingServiceDenied();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--legacy-startup-controls") {LegacyStartupValidation();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-ground-probe") {VisualGroundProbeControl();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-physical-regions") {SourcePhysicalRegionProfiles();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-disjoint-packets") {DisjointSourcePackets();DisjointSourcePackets(true);DisjointSourcePackets(false,1);DisjointSourcePackets(false,2);PacketRefillsAtPublication();BoundedSourceLeafAdmission();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-presented-count") {HierarchicalPresentedCount();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-completion-deadline") {SourceVisualCompletionDeadlines();SourceVisualSubmissionRejection();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--legacy-visual-completion") {LegacyVisualOwnerCompletionDeadlines();SourceVisualCompletionDeadlines();SourceVisualSubmissionRejection();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-transition-preflight") {VisualTransitionPreflight();RegionalVisualOverrideFences();QueuedHierarchyPublicationFences();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-addition-cancel") {ExteriorHeightAdditionCancellation();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-addition") {ExteriorHeightAdditivePublication();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-order") {ExteriorHeightBuildOrdering();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-root-build") {ExteriorHeightRootScopedBuild();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-root-plan-service") {ExteriorRootPlanService();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-build-batch") {ExteriorHeightBuildBatches();SourceVisualCompletionDeadlines();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-preview-preparation") {AuthoredIndependentVisualResidency(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-read-envelope") {PhysicalHeightDemandEnvelope();ExteriorHeightReadPlanning();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-regional-read-shadow") {ExteriorRegionalReadShadow();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-early-plan") {ExteriorHeightEarlyPlanning();ExteriorHeightMixedPublication(false,true);HierarchicalFourRequestPipeline();HierarchicalCompletedSourceHandoff();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-quality") {ExteriorQualityRejectionPreflight();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-query") {SourceVisualBatchSelectionBoundaries();SourceVisualHeightContactBoundaries();SourceVisualQueryBoundaries();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-typed-collection") {SourceVisualTypedCollectionRace();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-regional-selection") {RegionalOwnedSelectionControl();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-demand-retirement") {ExteriorDemandRetirementControl();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-boundary-support") {ExteriorBoundarySupportRecovery();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-boundary-support-unrelated") {ExteriorBoundarySupportRecovery(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-current-peer-certificates") {ExteriorCurrentPeerCertificates();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--regional-convergence") {RegionalConvergenceFixture();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--regional-convergence-batch") {RegionalConvergenceFixture(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--regional-convergence-wide") {RegionalConvergenceFixture(true,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--regional-convergence-sixteen") {RegionalConvergenceFixture(true,true,true);return 0;}
    if(Argc==3 && std::string_view(Argv[1])=="--regional-groundwork") {GroundworkConvergenceFixture(std::filesystem::path(Argv[2]));return 0;}
    if(Argc==3 && std::string_view(Argv[1])=="--regional-groundwork-warm") {GroundworkConvergenceFixture(std::filesystem::path(Argv[2]),false,true);return 0;}
    if(Argc==3 && std::string_view(Argv[1])=="--regional-groundwork-settling") {GroundworkConvergenceFixture(std::filesystem::path(Argv[2]),true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-preparation-batch") {SourcePreparationBatches();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-preparation-wide") {SourcePreparationBatches(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-preparation-sixteen") {SourcePreparationBatches(true,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--height-baseline-batch") {ExteriorHeightOwnerAcquisition(false,false,false,3);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-source-claims") {SourceVisualClaimBounds();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--source-workers") {SourcePreparationWorkerBounds();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-regional-numeric-wait") {RegionalNumericWaitControl();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-root-generation") {ExteriorRootGeneration();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-authored-halo") {GroupedAuthoredVisualHalo();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-mixed-exit") {ExteriorHeightMixedPublication(false,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-mixed-all") {ExteriorQualityRejectionPreflight();SourceVisualHeightContactBoundaries();SourceVisualQueryBoundaries();GroupedAuthoredVisualHalo();ExteriorHeightMixedPublication(false);ExteriorHeightMixedPublication(true);ExteriorHeightMixedPublication(false,true);ExteriorHeightOwnerAcquisition(false,true);ExteriorHeightOwnerAcquisition(false,true,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-mixed") {ExteriorHeightMixedPublication(false);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-restore") {ExteriorHeightMixedPublication(false);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-mixed-baked") {ExteriorHeightMixedPublication(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-owner") {ExteriorHeightOwnerAcquisition();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-publication") {ExteriorHeightOwnerAcquisition(true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-domains") {ExteriorHeightOwnerAcquisition(false,true);return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--exterior-height-domain-exit") {ExteriorHeightOwnerAcquisition(false,true,true);return 0;}
    if(Argc==2 && (std::string_view(Argv[1])=="--visual-four-request"||std::string_view(Argv[1])=="--visual-two-request")) {HierarchicalFourRequestPipeline();HierarchicalCompletedSourceHandoff();HierarchicalGeneratingOverlap();CanonicalVisualOverrides();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-completion-handoff") {HierarchicalCompletedSourceHandoff();HierarchicalGeneratingOverlap();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-large-capacity") {LargeVisualPlanCapacity();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-submit-rejection") {SourceVisualSubmissionRejection();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-preparation-cover") {VisualPreparationFutureCoverProgress();VisualPublishedVariantReuse();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-plan-reuse") {VisualPlanPairReuse();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-neighbors") {VisualPublicationNeighborParity();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-plan-capacity") {HighVisualPlanCapacity();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-backpressure") {HierarchicalPublicationBackpressure();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-read-budget") {DenseAuthoredVisualReadBudget();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-overlap") {HierarchicalGeneratingOverlap();QueuedHierarchyPublicationFences();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-publication") {QueuedHierarchyPublicationFences();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-canonical-overrides") {CanonicalVisualOverrides();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-overrides") {RegionalVisualOverrideFences();RegionalHierarchicalEdits();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-collar") {HierarchicalPhysicalCollar();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-collar-compact") {HierarchicalPhysicalCollar("Compact");return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-collar-balanced") {HierarchicalPhysicalCollar("Balanced");return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-hierarchy") {HierarchicalVisualSource();AuthoredHierarchicalFeature();HierarchicalIssuerRetirement();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-frontier-repro") {SurfaceFrontierFindsGroundOutsideCameraRays();return 0;}
    if(Argc==2 && std::string_view(Argv[1])=="--visual-empty-repro") {EmptyVisualTargetsDoNotStarveSurfaces();return 0;}
    if(Argc!=1)throw std::invalid_argument("Unknown source-residency test selection; refusing the default suite");
    VisualPublicationNeighborParity();VisualPreparationFutureCoverProgress();VisualPublishedVariantReuse();SourceVisualCompletionDeadlines();SourceVisualSubmissionRejection();
    AuthoredIndependentVisualResidency(); ProceduralVisualTokensAndCancellation();
    FinePreviewDoesNotAssumePhysicalRadius();
    SurfaceFrontierFindsGroundOutsideCameraRays();
    HierarchicalVisualSource();
    VisualTransitionPreflight();
    AuthoredHierarchicalFeature();
    HierarchicalIssuerRetirement();
    RegionalVisualOverrideFences();RegionalHierarchicalEdits();
    CanonicalVisualOverrides();
    ExteriorQualityRejectionPreflight();
    SourceVisualHeightContactBoundaries();SourceVisualQueryBoundaries();
    GroupedAuthoredVisualHalo();
    DenseAuthoredVisualReadBudget();
    HierarchicalPublicationBackpressure();
    HighVisualPlanCapacity();
    VisualPlanPairReuse();
    QueuedHierarchyPublicationFences();
    HierarchicalGeneratingOverlap();
    HierarchicalFourRequestPipeline();
    HierarchicalCompletedSourceHandoff();
    // The complete workload uses the calibrated explicit partition. The legacy
    // allocation remains separately reproducible through --visual-collar.
    HierarchicalPhysicalCollar("Compact");
    EmptyVisualTargetsDoNotStarveSurfaces();
    AuthoredTravelSaveReopen(); BoundedSourceLeafAdmission(); PacketRefillsAtPublication();DisjointSourcePackets();DisjointSourcePackets(true);DisjointSourcePackets(false,1);DisjointSourcePackets(false,2); ProceduralFailureStalenessAndReversal(); DurableGcAndFailure(); MultipartAndUncertainReopen();
    RetiredWriterProgressAndReplacement();
    std::cout << "[Terrain:SourceResidencyTests] Passed\n"; return 0;
} catch (const std::exception &Error) { std::cerr << "[Terrain:SourceResidencyTests] " << Error.what() << '\n'; return 1; }
