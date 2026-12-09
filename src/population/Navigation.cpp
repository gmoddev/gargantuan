#include "gargantuan/population/Navigation.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/JobSystem.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_set>

namespace gargantuan::population {
namespace {
using Clock=std::chrono::steady_clock;
std::uint64_t Nanos(Clock::duration Value) {return std::chrono::duration_cast<std::chrono::nanoseconds>(Value).count();}
bool Finite(glm::vec3 V) {return std::isfinite(V.x)&&std::isfinite(V.y)&&std::isfinite(V.z);}
bool Actor(const std::shared_ptr<Instance> &Node) {
    auto Current=Node;
    for(unsigned I=0;Current&&I<256;++I) {
        if(dynamic_cast<Character*>(Current.get())) return true;
        Current=Current->ParentReference.lock();
    }
    return false; // Unknown ancestry must never make a collider disappear.
}
bool Active(NavigationStatus S) {
    return S==NavigationStatus::Pending||S==NavigationStatus::Running||S==NavigationStatus::Ready||
        S==NavigationStatus::Partial||S==NavigationStatus::Following;
}
struct Task {
    std::atomic_bool Cancelled{false}, Complete{false};
    bool Accounted=false; // Main only, after acquiring Complete.
    Clock::time_point Started{}, Finished{};
    NavigationBuildResult Build;
    NavigationPath Path;
};
}
struct NavigationExecutor::Implementation {
    JobSystem Jobs{2,JobSystem::StartPolicy::OnFirstSubmission};
    std::shared_ptr<std::atomic_uint32_t> Admitted=std::make_shared<std::atomic_uint32_t>(0);
    bool Submit(const std::shared_ptr<Task> &Value, std::function<void()> Work) {
        if(Admitted->load()>=4) return false;
        ++*Admitted;
        try {
            // Capture only the counter, never the executor/JobSystem owner. Last
            // ownership must not destroy and join the pool from its own worker.
            Jobs.Submit([Value,Work=std::move(Work),Counter=Admitted] {
                Value->Started=Clock::now();
                try {
                    if(GetCurrentExecutionDomain()!=ExecutionDomain::Worker) throw std::runtime_error("[AI:Navigation] Worker domain required");
                    Work();
                } catch(...) {Value->Path.Status=NavigationStatus::WorkerFailed;Value->Build.Status=NavigationStatus::WorkerFailed;}
                Value->Finished=Clock::now();Value->Complete.store(true,std::memory_order_release);--*Counter;
            });
        } catch(...) {--*Admitted;throw;}
        return true;
    }
};
NavigationExecutor::NavigationExecutor():State(std::make_unique<Implementation>()) {}
NavigationExecutor::~NavigationExecutor()=default;
void NavigationExecutor::Shutdown() {State->Jobs.Shutdown();}
std::size_t NavigationExecutor::GetWorkerCount() const {return State->Jobs.GetWorkerCount();}

struct NavigationManager::Implementation {
    struct RequestState {
        NavigationView View;
        IndividualId Individual;
        std::uint64_t Ownership=0;
        glm::vec3 Start{};
        std::uint32_t MaximumExpansions=4096;
        float ArrivalRadius=.1f;
        bool Current=true;
        Clock::time_point Submitted{}, Dispatched{};
        std::shared_ptr<Task> Job;
    };
    PopulationRuntime &Runtime;
    EmbodimentManager &Embodiments;
    std::shared_ptr<DataModel> Model;
    std::shared_ptr<NavigationExecutor> Executor;
    std::shared_ptr<WorldRoot> World;
    NavigationConfiguration Configuration;
    NavigationDiagnostics Totals;
    std::map<std::uint64_t,RequestState> Requests;
    std::vector<std::shared_ptr<Instance>> Pending;
    std::vector<std::shared_ptr<BasePart>> RequiredParts;
    std::vector<NavigationBox> Boxes;
    std::vector<SignalConnection::Pointer> WorldConnections;
    std::vector<SignalConnection::Pointer> PartConnections;
    std::unordered_set<ObjectId> ActorNodes;
    std::unordered_set<ObjectId> GeometryNodes;
    std::weak_ptr<Terrain> TerrainDependency;
    std::shared_ptr<Task> BuildJob;
    std::shared_ptr<const NavigationGrid> Grid;
    std::uint64_t Generation=0, BuildGeneration=0, NextTicket=1, Cursor=0;
    std::uint32_t Visited=0;
    NavigationStatus GeometryStatus=NavigationStatus::Unavailable;
    bool Configured=false, Dirty=false, Capturing=false, Stopped=false, Paused=false;
    Implementation(PopulationRuntime &R,EmbodimentManager &E,std::shared_ptr<DataModel> M,std::shared_ptr<NavigationExecutor> X)
        :Runtime(R),Embodiments(E),Model(std::move(M)),Executor(std::move(X)) {}
    void DisconnectParts() {
        for(const auto &Connection:PartConnections) Connection->Disconnect();
        PartConnections.clear();RequiredParts.clear();Boxes.clear();Pending.clear();TerrainDependency.reset();GeometryNodes.clear();Visited=0;Capturing=false;
    }
    void DisconnectWorld() {for(const auto &Connection:WorldConnections) Connection->Disconnect();WorldConnections.clear();DisconnectParts();ActorNodes.clear();}
    void Account(const std::shared_ptr<Task> &Job,bool Preparation=false) {
        if(!Job||!Job->Complete.load(std::memory_order_acquire)||Job->Accounted) return;
        Job->Accounted=true;
        if(Preparation) Totals.PreparationNanoseconds+=Nanos(Job->Finished-Job->Started);
        else {
            Totals.WorkerNanoseconds+=Nanos(Job->Finished-Job->Started);Totals.Expanded+=Job->Path.Expanded;
            Totals.ScratchBytes=std::max(Totals.ScratchBytes,Job->Path.ScratchBytes);++Totals.WorkerCompletions;
        }
    }
    RequestState *Find(PopulationHandle H,std::uint64_t T) {
        const auto It=Requests.find(T);return It!=Requests.end()&&It->second.Current&&It->second.View.Handle==H?&It->second:nullptr;
    }
    NavigationStatus Validate(const RequestState &R,bool CheckStart=false) const {
        if(Stopped) return NavigationStatus::Stopped;
        const auto Record=Runtime.Get(R.View.Handle);
        if(!Record||Record->Individual!=R.Individual) return NavigationStatus::StaleHandle;
        if(Record->OwnershipEpoch!=R.Ownership) return NavigationStatus::OwnershipChanged;
        if(R.View.Generation!=Generation||!Grid||GeometryStatus!=NavigationStatus::Ready) return NavigationStatus::GeometryChanged;
        if(!World||World->GetDestroyed()||World->IsDestroying()||World->GetDataModel()!=Model) return NavigationStatus::GeometryChanged;
        if(const auto Terrain=TerrainDependency.lock();Terrain&&(Terrain->GetRegionSource()||Terrain->GetContentRevision()!=0))
            return NavigationStatus::GeometryChanged;
        const auto V=Embodiments.Inspect(R.View.Handle);
        if(V.Epoch!=R.View.Epoch||V.CharacterId!=R.View.CharacterId||
            (V.State!=EmbodimentState::Abstract&&V.State!=EmbodimentState::Embodied)) return NavigationStatus::StaleEmbodiment;
        if(V.IntentRevision!=R.View.IntentRevision) return NavigationStatus::StaleIntent;
        glm::vec3 Position(Record->Value.Position.X,Record->Value.Position.Y,Record->Value.Position.Z);
        if(V.Character) {
            if(WorldRoot::GetEffectiveWorld(*V.Character)!=World) return NavigationStatus::StaleEmbodiment;
            if(std::abs(V.Character->GetCapsuleRadius()-Configuration.Radius)>.0001f||
                std::abs(V.Character->GetCapsuleHeight()-Configuration.Height)>.0001f) return NavigationStatus::ProfileMismatch;
            Position=V.Character->GetCFrame().Position;
            if(glm::distance(V.Character->GetCFrame().Rotation[1],glm::vec3(0,1,0))>.00001f||
                std::abs(Position.y-Configuration.Origin.y)>.1f) return NavigationStatus::ProfileMismatch;
        }
        if(CheckStart&&glm::distance(Position,R.Start)>.05f) return NavigationStatus::StartChanged;
        return NavigationStatus::Ok;
    }
    void StopIntent(RequestState &R) {
        if(!R.View.Waypoint) return;
        const auto V=Embodiments.Inspect(R.View.Handle);
        if(V.Epoch==R.View.Epoch&&V.IntentRevision==R.View.IntentRevision&&V.CharacterId==R.View.CharacterId) {
            if(Embodiments.SetIntent(R.View.Handle,V.Epoch,{})==EmbodimentStatus::Ok)
                R.View.IntentRevision=Embodiments.Inspect(R.View.Handle).IntentRevision;
        }
    }
    void End(RequestState &R,NavigationStatus Reason) {
        StopIntent(R);if(R.Job) R.Job->Cancelled=true;R.View.Status=Reason;
    }
    void Invalidate() {
        if(Stopped) return;
        const auto Started=Clock::now();
        if(Generation==std::numeric_limits<std::uint64_t>::max()) {Shutdown();return;}
        ++Generation;Dirty=true;Grid.reset();GeometryStatus=NavigationStatus::Preparing;
        if(BuildJob) BuildJob->Cancelled=true;
        for(auto &[_,R]:Requests) if(R.Current&&Active(R.View.Status)) End(R,NavigationStatus::GeometryChanged);
        const auto Duration=Nanos(Clock::now()-Started);++Totals.Invalidations;Totals.InvalidationNanoseconds+=Duration;
        Totals.MaximumInvalidationNanoseconds=std::max(Totals.MaximumInvalidationNanoseconds,Duration);
    }
    void Shutdown() {
        if(Stopped) return;
        for(auto &[_,R]:Requests) End(R,NavigationStatus::Stopped);
        if(BuildJob) BuildJob->Cancelled=true;
        Stopped=true;GeometryStatus=NavigationStatus::Stopped;Grid.reset();DisconnectWorld();
    }
    bool Visit(const std::shared_ptr<Instance> &Node) {
        if(!Node||Node->GetDestroyed()||Node->IsDestroying()||++Visited>8192) return false;
        if(Actor(Node)) {
            // Removed notifications can arrive after Parent was detached. Retain
            // exact ObjectIds, not pointers/names, until their removal event.
            if(ActorNodes.size()>=8192&&!ActorNodes.contains(Node->GetObjectId())) return false;
            ActorNodes.insert(Node->GetObjectId());
            if(Visited+Pending.size()+Node->Children.size()>8192) return false;
            Pending.insert(Pending.end(),Node->Children.begin(),Node->Children.end());return true;
        }
        GeometryNodes.insert(Node->GetObjectId());
        if(Node!=World) {
            if(auto Terrain=std::dynamic_pointer_cast<gargantuan::Terrain>(Node)) {
                TerrainDependency=Terrain;if(Terrain->GetRegionSource()||Terrain->GetContentRevision()!=0) return false;
            } else if(auto Part=std::dynamic_pointer_cast<BasePart>(Node)) {
                if(WorldRoot::GetEffectiveWorld(*Part)!=World||Part->GetDataModel()!=Model) return false;
                for(const auto *Name: {"CFrame","Size","Anchored","Kinematic","CanCollide","CollisionGroup","CollisionMask","Shape","SpatialRegion"})
                    if(Part->FindProperty(Name)) PartConnections.push_back(Part->GetPropertyChangedSignal(Name)->Connect([this](std::monostate){Invalidate();}));
                if(Part->GetCanCollide()) {
                    const auto Ordinary=std::dynamic_pointer_cast<gargantuan::Part>(Part);
                    if(!Ordinary||!Part->GetAnchored()||Ordinary->GetShape()!=Enums::PartType::Block||
                        Part->GetCollisionGroup()!=0||Part->GetCollisionMask()!=65535||Boxes.size()>=1024) return false;
                    const auto Pose=Part->GetCFrame();const auto Size=Part->GetSize();
                    if(!Finite(Pose.Position)||!Finite(Size)||glm::any(glm::lessThanEqual(Size,glm::vec3(0)))||
                        glm::any(glm::greaterThan(glm::abs(Pose.Position)+Size*.5f,glm::vec3(100000)))) return false;
                    for(int I=0;I<3;++I) for(int J=0;J<3;++J) if(std::abs(Pose.Rotation[I][J]-(I==J?1.f:0.f))>.00001f) return false;
                    Boxes.push_back({Pose.Position-Size*.5f,Pose.Position+Size*.5f});RequiredParts.push_back(Part);
                }
            } else {
                const auto Name=Node->GetClassName();
                if(Name!="Folder"&&Name!="Script"&&Name!="ModuleScript"&&Name!="LocalScript"&&Name!="Camera") return false;
            }
        }
        if(Visited+Pending.size()+Node->Children.size()>8192) return false;
        Pending.insert(Pending.end(),Node->Children.begin(),Node->Children.end());return true;
    }
};
NavigationManager::NavigationManager(PopulationRuntime &R,EmbodimentManager &E,std::shared_ptr<DataModel> M,
    std::shared_ptr<NavigationExecutor> X):State(std::make_unique<Implementation>(R,E,std::move(M),std::move(X))) {}
NavigationManager::~NavigationManager() {Shutdown();}
NavigationStatus NavigationManager::Configure(std::shared_ptr<WorldRoot> W,const NavigationConfiguration &C) {
    AssertAuthoritativeMutation("[AI:Navigation] Configure");auto &S=*State;
    if(S.Stopped) return NavigationStatus::Stopped;
    if(!ValidNavigationConfiguration(C)||!W||W->GetDestroyed()||W->IsDestroying()||W->GetDataModel()!=S.Model||W->GetClassName()!="Workspace")
        return NavigationStatus::InvalidArgument;
    if(S.Configured&&S.World==W&&S.Configuration==C) return S.GeometryStatus;
    S.DisconnectWorld();S.World=std::move(W);S.Configuration=C;S.Configured=true;S.Invalidate();
    S.WorldConnections.push_back(S.World->DescendantAdded->Connect([&S](std::shared_ptr<Instance> Node) {
        if(S.Stopped) return;
        if(Actor(Node)) {
            if(S.GeometryNodes.erase(Node->GetObjectId())) S.Invalidate();
            if(S.ActorNodes.size()<8192||S.ActorNodes.contains(Node->GetObjectId())) S.ActorNodes.insert(Node->GetObjectId());
            else {S.Invalidate();S.GeometryStatus=NavigationStatus::Capacity;S.Dirty=false;}
        } else {S.ActorNodes.erase(Node->GetObjectId());S.Invalidate();}
    }));
    S.WorldConnections.push_back(S.World->DescendantRemoved->Connect([&S](std::shared_ptr<Instance> Node) {
        if(S.Stopped) return;
        const bool KnownActor=S.ActorNodes.erase(Node->GetObjectId())!=0;
        const bool KnownGeometry=S.GeometryNodes.erase(Node->GetObjectId())!=0;
        if(KnownGeometry||(!KnownActor&&!Actor(Node))) S.Invalidate();
    }));
    S.WorldConnections.push_back(S.World->Destroying->Connect([&S](std::monostate){S.Invalidate();S.GeometryStatus=NavigationStatus::Unavailable;}));
    return S.GeometryStatus;
}
NavigationView NavigationManager::Request(PopulationHandle H,glm::vec3 Goal,std::uint32_t MaximumExpansions) {
    AssertAuthoritativeMutation("[AI:Navigation] Request");auto &S=*State;NavigationView Failure;Failure.Handle=H;Failure.Goal=Goal;
    const auto Reject=[&](NavigationStatus Code){Failure.Status=Code;Failure.WaitReason=Code==NavigationStatus::Unavailable?"Geometry":"None";return Failure;};
    if(S.Stopped) return Reject(NavigationStatus::Stopped);
    if(!Finite(Goal)||MaximumExpansions<1||MaximumExpansions>16384) return Reject(NavigationStatus::InvalidArgument);
    if(!S.Grid||S.GeometryStatus!=NavigationStatus::Ready) return Reject(NavigationStatus::Unavailable);
    auto Record=S.Runtime.Get(H);if(!Record) return Reject(NavigationStatus::StaleHandle);
    const auto Body=S.Embodiments.Inspect(H);
    if(Body.State!=EmbodimentState::Abstract&&Body.State!=EmbodimentState::Embodied) return Reject(NavigationStatus::StaleEmbodiment);
    if(Body.Character&&(std::abs(Body.Character->GetCapsuleRadius()-S.Configuration.Radius)>.0001f||
        std::abs(Body.Character->GetCapsuleHeight()-S.Configuration.Height)>.0001f)) return Reject(NavigationStatus::ProfileMismatch);
    if(S.Requests.size()>=128||S.NextTicket==std::numeric_limits<std::uint64_t>::max()) return Reject(NavigationStatus::Capacity);
    const auto Current=S.Embodiments.Inspect(H);
    Implementation::RequestState R;R.View=Failure;R.View.Ticket=S.NextTicket++;R.View.Generation=S.Generation;
    R.View.Status=NavigationStatus::Pending;R.View.Epoch=Current.Epoch;R.View.IntentRevision=Current.IntentRevision;R.View.CharacterId=Current.CharacterId;
    R.Individual=Record->Individual;R.Ownership=Record->OwnershipEpoch;R.MaximumExpansions=MaximumExpansions;R.Submitted=Clock::now();
    R.Start=Current.Character?Current.Character->GetCFrame().Position:glm::vec3(Record->Value.Position.X,Record->Value.Position.Y,Record->Value.Position.Z);
    const auto V=S.Validate(R,true);if(V!=NavigationStatus::Ok) return Reject(V);
    const auto Ticket=R.View.Ticket;
    try {S.Requests.emplace(Ticket,std::move(R));} catch(const std::bad_alloc &) {return Reject(NavigationStatus::Capacity);}
    for(auto &[Other,Previous]:S.Requests) if(Other!=Ticket&&Previous.Current&&Previous.View.Handle==H) {
        S.End(Previous,NavigationStatus::Cancelled);Previous.Current=false;
    }
    auto &Accepted=S.Requests.at(Ticket);const auto Fresh=S.Embodiments.Inspect(H);
    Accepted.View.Epoch=Fresh.Epoch;Accepted.View.IntentRevision=Fresh.IntentRevision;Accepted.View.CharacterId=Fresh.CharacterId;
    Accepted.View.WaitReason=S.Paused?"Paused":"AdmissionBudget";
    ++S.Totals.Submitted;return Accepted.View;
}
NavigationSummary NavigationManager::InspectSummary(PopulationHandle H,std::uint64_t T) const {
    auto &S=*State;const auto *R=S.Find(H,T);if(!R) {NavigationSummary V;V.Handle=H;V.Status=NavigationStatus::StaleTicket;return V;}
    auto V=static_cast<const NavigationSummary &>(R->View);
    V.PointCount=static_cast<std::uint32_t>(R->View.Points.size());
    const auto Index=V.Waypoint?V.Waypoint-1:0;
    V.HasWaypointPoint=Index<V.PointCount;
    if(V.HasWaypointPoint) V.WaypointPoint=R->View.Points[Index];
    if(Active(V.Status)) {const auto Check=S.Validate(*R);if(Check!=NavigationStatus::Ok) V.Status=Check;}
    V.WorkerComplete=R->Job&&R->Job->Complete.load(std::memory_order_acquire);
    V.WaitReason="None";
    if(V.Status==NavigationStatus::Pending)
        V.WaitReason=S.Paused?"Paused":(S.Executor->State->Admitted->load()>=4?"WorkerCapacity":"AdmissionBudget");
    else if(V.Status==NavigationStatus::Running)
        V.WaitReason=S.Paused?"Paused":(V.WorkerComplete?"MainCompletion":"Worker");
    if(V.Status==NavigationStatus::Pending) V.QueueSeconds=std::chrono::duration<double>(Clock::now()-R->Submitted).count();
    return V;
}
NavigationView NavigationManager::Inspect(PopulationHandle H,std::uint64_t T) const {
    NavigationView V;static_cast<NavigationSummary &>(V)=InspectSummary(H,T);
    if(const auto *R=State->Find(H,T)) V.Points=R->View.Points;
    return V;
}
NavigationStatus NavigationManager::ApplyWaypoint(PopulationHandle H,std::uint64_t T,std::uint32_t Index,float Speed,float Radius) {
    AssertAuthoritativeMutation("[AI:Navigation] Waypoint");auto &S=*State;auto *R=S.Find(H,T);
    if(!R) return NavigationStatus::StaleTicket;
    const auto Check=S.Validate(*R);if(Check!=NavigationStatus::Ok) {S.End(*R,Check);return Check;}
    if(!std::isfinite(Speed)||Speed<0||Speed>128||!std::isfinite(Radius)||Radius<.01f||Radius>S.Configuration.CellSize*.25f||
        Index==0||Index>R->View.Points.size()||Index<R->View.Waypoint||Index>R->View.Waypoint+1||
        (R->View.Status!=NavigationStatus::Ready&&R->View.Status!=NavigationStatus::Partial&&R->View.Status!=NavigationStatus::Following))
        return NavigationStatus::InvalidArgument;
    if(Index==R->View.Waypoint) return NavigationStatus::Ok;
    if(R->View.Waypoint) {
        const auto Body=S.Embodiments.Inspect(H);const auto Record=S.Runtime.Get(H);
        if(!Record) return NavigationStatus::StaleHandle;
        const auto P=Body.Character?Body.Character->GetCFrame().Position:glm::vec3(Record->Value.Position.X,Record->Value.Position.Y,Record->Value.Position.Z);
        const auto Previous=R->View.Points[R->View.Waypoint-1];
        if(glm::distance(glm::vec2(P.x,P.z),glm::vec2(Previous.x,Previous.z))>R->ArrivalRadius+.01f) return NavigationStatus::StartChanged;
    }
    const auto Code=S.Embodiments.SetIntent(H,R->View.Epoch,{MovementIntentKind::Destination,R->View.Points[Index-1],Speed,Radius});
    if(Code!=EmbodimentStatus::Ok) return NavigationStatus::StaleEmbodiment;
    const auto Body=S.Embodiments.Inspect(H);R->View.Epoch=Body.Epoch;R->View.IntentRevision=Body.IntentRevision;
    R->View.CharacterId=Body.CharacterId;R->View.Waypoint=Index;R->View.Status=NavigationStatus::Following;R->ArrivalRadius=Radius;
    return NavigationStatus::Ok;
}
NavigationStatus NavigationManager::Finish(PopulationHandle H,std::uint64_t T,NavigationStatus Outcome) {
    AssertAuthoritativeMutation("[AI:Navigation] Finish");auto &S=*State;auto *R=S.Find(H,T);if(!R) return NavigationStatus::StaleTicket;
    const auto Check=S.Validate(*R);if(Check!=NavigationStatus::Ok) {S.End(*R,Check);return Check;}
    if(Outcome!=NavigationStatus::Arrived&&Outcome!=NavigationStatus::PartialEnd&&Outcome!=NavigationStatus::Obstructed)
        return NavigationStatus::InvalidArgument;
    if(Outcome!=NavigationStatus::Obstructed) {
        if(R->View.Points.empty()||R->View.Waypoint!=R->View.Points.size()||
            (Outcome==NavigationStatus::Arrived&&R->View.RouteStatus!=NavigationStatus::Ready)||
            (Outcome==NavigationStatus::PartialEnd&&R->View.RouteStatus!=NavigationStatus::Partial)) return NavigationStatus::InvalidArgument;
        const auto Body=S.Embodiments.Inspect(H);const auto Record=S.Runtime.Get(H);
        if(!Record) return NavigationStatus::StaleHandle;
        const auto Position=Body.Character?Body.Character->GetCFrame().Position:glm::vec3(Record->Value.Position.X,Record->Value.Position.Y,Record->Value.Position.Z);
        if(glm::distance(glm::vec2(Position.x,Position.z),glm::vec2(R->View.Points.back().x,R->View.Points.back().z))>R->ArrivalRadius+.01f)
            return NavigationStatus::InvalidArgument;
    }
    S.End(*R,Outcome);return NavigationStatus::Ok;
}
NavigationStatus NavigationManager::Cancel(PopulationHandle H,std::uint64_t T) {
    AssertAuthoritativeMutation("[AI:Navigation] Cancel");auto *R=State->Find(H,T);if(!R) return NavigationStatus::StaleTicket;
    State->End(*R,NavigationStatus::Cancelled);++State->Totals.Cancelled;return NavigationStatus::Ok;
}
NavigationStatus NavigationManager::Release(PopulationHandle H,std::uint64_t T) {
    AssertAuthoritativeMutation("[AI:Navigation] Release");auto *R=State->Find(H,T);if(!R) return NavigationStatus::StaleTicket;
    State->End(*R,NavigationStatus::Cancelled);R->Current=false;return NavigationStatus::Ok;
}
void NavigationManager::ForgetRemoved(PopulationHandle H) {
    for(auto &[_,R]:State->Requests) if(R.Current&&R.View.Handle==H) {State->End(R,NavigationStatus::StaleHandle);R.Current=false;}
}
std::uint32_t NavigationManager::Service(const NavigationBudget &Budget,bool Paused) {
    auto &S=*State;const auto Started=Clock::now();std::uint32_t Dispatches=0;
    S.Paused=Paused;
    if(S.Stopped||Paused||!S.Configured) return 0;
    const auto Expired=[&]{return Nanos(Clock::now()-Started)>=Budget.Nanoseconds;};
    const auto Done=[&]{const auto Elapsed=Nanos(Clock::now()-Started);S.Totals.MainNanoseconds+=Elapsed;
        S.Totals.MaximumMainNanoseconds=std::max(S.Totals.MaximumMainNanoseconds,Elapsed);return Dispatches;};
    if(!S.World||S.World->GetDestroyed()||S.World->IsDestroying()||S.World->GetDataModel()!=S.Model) {
        S.Invalidate();S.GeometryStatus=NavigationStatus::Unavailable;S.Dirty=false;return Done();
    }
    if(const auto Terrain=S.TerrainDependency.lock();Terrain&&(Terrain->GetRegionSource()||Terrain->GetContentRevision()!=0)) {
        if(S.GeometryStatus!=NavigationStatus::UnsupportedGeometry) S.Invalidate();
        S.GeometryStatus=NavigationStatus::UnsupportedGeometry;S.Dirty=false;
    }
    if(S.BuildJob&&S.BuildJob->Complete.load(std::memory_order_acquire)) {
        S.Account(S.BuildJob,true);
        if(S.BuildGeneration==S.Generation&&!S.Dirty) {
            S.GeometryStatus=S.BuildJob->Build.Status;S.Grid=S.BuildJob->Build.Grid;
        }
        S.BuildJob.reset();
    }
    if(S.Dirty&&!S.BuildJob) {S.DisconnectParts();S.Pending.push_back(S.World);S.Dirty=false;S.Capturing=true;}
    for(std::uint32_t I=0;S.Capturing&&I<Budget.CaptureNodes&&!S.Pending.empty()&&!Expired();++I) {
        auto Node=std::move(S.Pending.back());S.Pending.pop_back();++S.Totals.CaptureNodes;
        if(!S.Visit(Node)) {S.Capturing=false;S.Pending.clear();S.GeometryStatus=NavigationStatus::UnsupportedGeometry;break;}
    }
    if(S.Capturing&&S.Pending.empty()&&!S.Dirty&&!Expired()&&Dispatches<Budget.Dispatches) {
        if(!S.World->HasCurrentPartCollision(S.RequiredParts)) {S.Capturing=false;S.GeometryStatus=NavigationStatus::Unavailable;}
        else {
            auto Job=std::make_shared<Task>();const auto Config=S.Configuration;const auto Generation=S.Generation;
            auto Boxes=std::make_shared<const std::vector<NavigationBox>>(S.Boxes);
            if(S.Executor->State->Submit(Job,[Job,Boxes,Config,Generation]{Job->Build=BuildNavigationGrid(Config,Generation,*Boxes,Job->Cancelled);})) {
                S.BuildJob=Job;S.BuildGeneration=Generation;S.Capturing=false;S.RequiredParts.clear();S.Boxes.clear();++Dispatches;
            }
        }
    }
    auto It=S.Requests.upper_bound(S.Cursor);
    if(It==S.Requests.end()) {S.Cursor=0;It=S.Requests.begin();}
    std::uint32_t Visits=0;
    // Visit each initially present slot at most once. Appended requests must not
    // defer older completed jobs merely because the cursor reached the map end.
    const auto MaximumVisits=std::min<std::size_t>(Budget.Visits,S.Requests.size());
    while(!S.Requests.empty()&&Visits++<MaximumVisits&&!Expired()) {
        if(It==S.Requests.end()) It=S.Requests.begin();
        auto &R=It->second;S.Cursor=It->first;S.Account(R.Job);
        if(!R.Current&&(!R.Job||R.Job->Complete.load(std::memory_order_acquire))) {It=S.Requests.erase(It);continue;}
        if(R.Current&&Active(R.View.Status)) {
            const auto Check=S.Validate(R);
            if(Check!=NavigationStatus::Ok) {S.End(R,Check);++S.Totals.Stale;}
            else if(R.Job&&R.Job->Complete.load(std::memory_order_acquire)) {
                const auto Initial=S.Validate(R,true);
                if(Initial!=NavigationStatus::Ok) {S.End(R,Initial);++S.Totals.Stale;}
                else {
                    R.View.Status=R.Job->Path.Status;R.View.RouteStatus=R.View.Status;
                    R.View.Points=std::move(R.Job->Path.Points);R.View.Expanded=R.Job->Path.Expanded;
                    R.View.QueueSeconds=std::chrono::duration<double>(R.Job->Started-R.Submitted).count();
                    R.View.WorkerSeconds=R.Job->Path.Nanoseconds/1e9;
                    R.View.CompletionSeconds=std::chrono::duration<double>(Clock::now()-R.Job->Finished).count();
                    S.Totals.MaximumQueueSeconds=std::max(S.Totals.MaximumQueueSeconds,R.View.QueueSeconds);
                    S.Totals.MaximumCompletionSeconds=std::max(S.Totals.MaximumCompletionSeconds,R.View.CompletionSeconds);
                    ++S.Totals.Completed;
                }
                R.Job.reset();
            } else if(!R.Job&&R.View.Status==NavigationStatus::Pending&&Dispatches<Budget.Dispatches) {
                auto Job=std::make_shared<Task>();auto Grid=S.Grid;const auto Start=R.Start,Goal=R.View.Goal;const auto Count=R.MaximumExpansions;
                if(S.Executor->State->Submit(Job,[Job,Grid,Start,Goal,Count]{Job->Path=FindNavigationPath(*Grid,Start,Goal,Count,Job->Cancelled);})) {
                    R.Job=Job;R.Dispatched=Clock::now();R.View.Status=NavigationStatus::Running;++Dispatches;++S.Totals.Dispatched;
                }
            }
        } else if(R.Job&&R.Job->Complete.load(std::memory_order_acquire)) R.Job.reset();
        ++It;
    }
    return Done();
}
NavigationDiagnostics NavigationManager::GetDiagnostics() const {
    auto D=State->Totals;D.Generation=State->Generation;D.GeometryStatus=State->GeometryStatus;D.Requests=State->Requests.size();
    D.GridBytes=State->Grid?State->Grid->Walkable.capacity():0;D.WorkerJobs=State->Executor->State->Admitted->load();
    D.MetadataBytes=sizeof(Implementation)+State->Requests.size()*(sizeof(Implementation::RequestState)+4*sizeof(void*))+
        State->Pending.capacity()*sizeof(std::shared_ptr<Instance>)+State->RequiredParts.capacity()*sizeof(std::shared_ptr<BasePart>)+
        State->Boxes.capacity()*sizeof(NavigationBox)+(State->WorldConnections.capacity()+State->PartConnections.capacity())*sizeof(SignalConnection::Pointer)+
        State->ActorNodes.bucket_count()*sizeof(void*)+State->ActorNodes.size()*(sizeof(ObjectId)+2*sizeof(void*));
    D.MetadataBytes+=State->GeometryNodes.bucket_count()*sizeof(void*)+State->GeometryNodes.size()*(sizeof(ObjectId)+2*sizeof(void*));
    D.ActorDependencies=State->ActorNodes.size();
    for(const auto &[_,R]:State->Requests) {
        D.PathBytes+=R.View.Points.capacity()*sizeof(glm::vec3);
        if(R.Job&&R.Job->Complete.load(std::memory_order_acquire)) D.PathBytes+=R.Job->Path.Points.capacity()*sizeof(glm::vec3);
        D.Draining+=!R.Current&&R.Job&&!R.Job->Complete.load(std::memory_order_acquire);
        D.Pending+=R.Current&&R.View.Status==NavigationStatus::Pending;D.Running+=R.Current&&R.View.Status==NavigationStatus::Running;
        D.Ready+=R.Current&&(R.View.Status==NavigationStatus::Ready||R.View.Status==NavigationStatus::Following||R.View.Status==NavigationStatus::Partial);
        if(R.Current&&R.View.Status==NavigationStatus::Pending)
            D.OldestQueueSeconds=std::max(D.OldestQueueSeconds,std::chrono::duration<double>(Clock::now()-R.Submitted).count());
    }
    return D;
}
void NavigationManager::Shutdown() {
    State->Shutdown();
    // Immutable jobs never wait on Main. Retain the draining owner until every
    // admitted bounded task has physically finished, including canceled work.
    State->Executor->State->Jobs.Drain();State->Account(State->BuildJob,true);
    for(auto &[_,R]:State->Requests) State->Account(R.Job);
}
}
