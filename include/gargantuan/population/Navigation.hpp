#pragma once
#include "gargantuan/population/NavigationGrid.hpp"
#include "gargantuan/population/Embodiment.hpp"
#include <memory>

namespace gargantuan { class DataModel; class WorldRoot; }
namespace gargantuan::population {
class NavigationExecutor {
public:
    NavigationExecutor();
    ~NavigationExecutor();
    void Shutdown();
    std::size_t GetWorkerCount() const;
    struct Implementation;
    std::unique_ptr<Implementation> State;
};
struct NavigationSummary {
    PopulationHandle Handle;
    std::uint64_t Ticket=0, Generation=0, Epoch=0, IntentRevision=0;
    ObjectId CharacterId;
    NavigationStatus Status=NavigationStatus::Unavailable;
    NavigationStatus RouteStatus=NavigationStatus::Unavailable;
    const char *WaitReason="None"; // Copied diagnostic vocabulary, never an authority/status.
    glm::vec3 Goal{};
    std::uint32_t PointCount=0;
    glm::vec3 WaypointPoint{};
    bool HasWaypointPoint=false;
    std::uint32_t Waypoint=0, Expanded=0;
    bool WorkerComplete=false;
    double QueueSeconds=0, WorkerSeconds=0, CompletionSeconds=0;
};
struct NavigationView : NavigationSummary {
    std::vector<glm::vec3> Points;
};
struct NavigationDiagnostics {
    NavigationStatus GeometryStatus=NavigationStatus::Unavailable;
    std::uint64_t Generation=0, Requests=0, Pending=0, Running=0, Draining=0, Ready=0;
    std::uint64_t Submitted=0, Dispatched=0, Completed=0, WorkerCompletions=0, Cancelled=0, Stale=0, Expanded=0;
    std::uint64_t CaptureNodes=0, GridBytes=0, PathBytes=0, ScratchBytes=0, WorkerJobs=0;
    std::uint64_t MetadataBytes=0, Invalidations=0, InvalidationNanoseconds=0, MaximumInvalidationNanoseconds=0;
    std::uint64_t ActorDependencies=0;
    std::uint64_t MainNanoseconds=0, WorkerNanoseconds=0, PreparationNanoseconds=0, MaximumMainNanoseconds=0;
    double OldestQueueSeconds=0, MaximumQueueSeconds=0, MaximumCompletionSeconds=0;
};
struct NavigationBudget {
    std::uint32_t Visits=64, CaptureNodes=128, Dispatches=1;
    std::uint64_t Nanoseconds=1'000'000;
};
class NavigationManager {
public:
    NavigationManager(PopulationRuntime &Runtime, EmbodimentManager &Embodiments,
        std::shared_ptr<DataModel> Model, std::shared_ptr<NavigationExecutor> Executor);
    ~NavigationManager();
    NavigationManager(const NavigationManager &)=delete;
    NavigationManager &operator=(const NavigationManager &)=delete;
    NavigationStatus Configure(std::shared_ptr<WorldRoot> World, const NavigationConfiguration &Configuration);
    NavigationView Request(PopulationHandle Handle, glm::vec3 Goal, std::uint32_t MaximumExpansions=4096);
    NavigationView Inspect(PopulationHandle Handle, std::uint64_t Ticket) const;
    NavigationSummary InspectSummary(PopulationHandle Handle, std::uint64_t Ticket) const;
    NavigationStatus ApplyWaypoint(PopulationHandle Handle, std::uint64_t Ticket, std::uint32_t Index, float Speed, float ArrivalRadius);
    NavigationStatus Finish(PopulationHandle Handle, std::uint64_t Ticket, NavigationStatus Outcome);
    NavigationStatus Cancel(PopulationHandle Handle, std::uint64_t Ticket);
    NavigationStatus Release(PopulationHandle Handle, std::uint64_t Ticket);
    void ForgetRemoved(PopulationHandle Handle);
    std::uint32_t Service(const NavigationBudget &Budget={}, bool Paused=false);
    NavigationDiagnostics GetDiagnostics() const;
    void Shutdown();
private:
    struct Implementation;
    std::unique_ptr<Implementation> State;
};
}
