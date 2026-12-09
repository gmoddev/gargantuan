#pragma once

#include "gargantuan/population/PopulationRuntime.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace gargantuan { class DataModel; class KinematicCharacter; class WorldRoot; }
namespace gargantuan::population {
enum class EmbodimentState : std::uint8_t { Abstract, Preparing, Embodied, Retiring, Denied };
enum class EmbodimentStatus : std::uint8_t {
    Ok, InvalidArgument, StaleHandle, RevisionConflict, StaleEpoch, Capacity, Stopped,
    AlreadyEmbodied, Busy, Pinned, Cooldown, UnsupportedTemplate, TemplateLimit,
    AssetNotReady, WorldNotReady, PlacementBlocked, GroundMissing, CloneFailed,
    CharacterLost, RecordRemoved
};
const char *EmbodimentStatusName(EmbodimentStatus Code) noexcept;
const char *EmbodimentStateName(EmbodimentState State) noexcept;
enum class MovementIntentKind : std::uint8_t { Stop, Direction, Destination };
struct MovementIntent {
    MovementIntentKind Kind = MovementIntentKind::Stop;
    glm::vec3 Vector{0.0f};
    float Speed = 0.0f;
    float ArrivalRadius = 0.25f;
};
struct EmbodimentConfiguration {
    std::uint32_t MaximumEntries = 1024;
    std::uint32_t MaximumPhysical = 512;
    std::uint32_t MaximumTemplateNodes = 64;
    std::uint32_t MaximumTemplateBytes = 262144;
    std::uint32_t MaximumAssetReferences = 64;
    std::uint32_t MaximumWorldNodes = 8192;
    double MinimumResidenceSeconds = 0.25;
    float GroundTolerance = 0.25f;
};
struct EmbodimentView {
    PopulationHandle Handle;
    std::uint64_t RecordRevision = 0;
    std::uint64_t Epoch = 0;
    std::uint64_t IntentRevision = 0;
    EmbodimentState State = EmbodimentState::Abstract;
    EmbodimentStatus Code = EmbodimentStatus::Ok;
    ObjectId CharacterId;
    std::shared_ptr<KinematicCharacter> Character;
    MovementIntent Intent;
    bool Pinned = false;
    double RequestedAt = 0.0, CompletedAt = 0.0, LastTransitionSeconds = 0.0;
};
struct EmbodimentBudget {
    std::uint32_t MaximumVisits = 256;
    std::uint32_t MaximumTransitions = 8;
    std::uint64_t MaximumNanoseconds = 1000000;
};
struct EmbodimentServiceResult {
    std::uint32_t Visits = 0;
    std::uint32_t Transitions = 0;
    bool Deferred = false;
    std::uint64_t Nanoseconds = 0;
};
struct EmbodimentBatch {
    EmbodimentStatus Code = EmbodimentStatus::Ok;
    std::vector<EmbodimentView> Entries;
    std::uint64_t Generation = 0;
    std::uint64_t NextEpoch = 0;
    std::uint32_t Scanned = 0;
    bool Complete = true;
};
struct EmbodimentDiagnostics {
    std::uint64_t Entries = 0, Physical = 0, Preparing = 0, Retiring = 0;
    std::uint64_t Promotions = 0, Demotions = 0, Denials = 0, StaleOperations = 0;
    std::uint64_t ServiceVisits = 0, ServiceNanoseconds = 0, OwnedCapacityBytes = 0;
    std::uint64_t AssemblyNanoseconds = 0, PlacementNanoseconds = 0, DestructionNanoseconds = 0;
    std::uint64_t SynchronizationNanoseconds = 0, MaximumServiceNanoseconds = 0, MetadataBytes = 0;
    double PendingOldestSeconds = 0.0, MaximumTransitionLatencySeconds = 0.0;
};
// Main-owned, sparse projection of PopulationRuntime. Never scans dormant rows.
class EmbodimentManager {
public:
    explicit EmbodimentManager(PopulationRuntime &Runtime, std::shared_ptr<DataModel> Model, EmbodimentConfiguration Limits = {});
    ~EmbodimentManager();
    EmbodimentManager(const EmbodimentManager &) = delete;
    EmbodimentManager &operator=(const EmbodimentManager &) = delete;
    EmbodimentView RequestPromotion(PopulationHandle Handle, std::uint64_t ExpectedRevision,
        std::shared_ptr<KinematicCharacter> Template, std::shared_ptr<WorldRoot> World);
    EmbodimentView RequestDemotion(PopulationHandle Handle, std::uint64_t ExpectedEpoch, bool Forced = false);
    EmbodimentView Cancel(PopulationHandle Handle, std::uint64_t ExpectedEpoch);
    void ForgetRemoved(PopulationHandle Handle);
    bool IsPhysicalAuthority(PopulationHandle Handle) const;
    EmbodimentView Inspect(PopulationHandle Handle) const;
    EmbodimentStatus SetIntent(PopulationHandle Handle, std::uint64_t ExpectedEpoch, const MovementIntent &Intent);
    EmbodimentStatus SetPinned(PopulationHandle Handle, std::uint64_t ExpectedEpoch, bool Pinned);
    // Cursor is exclusive epoch; generation changes only with membership changes.
    EmbodimentBatch ReadActive(std::uint64_t Generation = 0, std::uint64_t AfterEpoch = 0, std::uint32_t Limit = 256) const;
    EmbodimentServiceResult Service(const EmbodimentBudget &Budget = {}, double DeltaSeconds = 0.0, bool Paused = false);
    EmbodimentDiagnostics GetDiagnostics() const;
    void Shutdown();
    EmbodimentServiceResult Retire(const EmbodimentBudget &Budget = {});
private:
    struct Implementation;
    std::unique_ptr<Implementation> State;
};
}
