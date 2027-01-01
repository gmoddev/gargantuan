#pragma once

#include "gargantuan/classes/BasePart.hpp"
#include "gargantuan/classes/Constraint.hpp"
#include "gargantuan/classes/DeformableBody.hpp"
#include "gargantuan/classes/SoftBodyAttachment.hpp"
#include "gargantuan/classes/SoftBodyMaterial.hpp"
#include "gargantuan/classes/generated/WorldRoot.hpp"
#include "gargantuan/datatypes/RaycastParams.hpp"
#include "gargantuan/physics/PhysicsBackend.hpp"
#include "gargantuan/physics/FluidForces.hpp"
#include "gargantuan/physics/SoftBodyBackend.hpp"
#include "gargantuan/runtime/RuntimeMode.hpp"
#include "gargantuan/runtime/SpatialDestination.hpp"
#include "gargantuan/runtime/SpatialResidency.hpp"
#include "gargantuan/runtime/WorldVisualPolicy.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"
#include "gargantuan/water/Surface.hpp"
#include <span>

#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace gargantuan {
	class AssetService;
	class BlockGrid;
	namespace blockgrid { class Field; enum class TransferMotion : std::uint8_t; }
	struct BlockGridParticipant;
	struct BlockGridWorldState;
	class LocalLight;
	class ReflectionProbe;
	class WaterBody;
	class Terrain;
	class PersistenceRuntime;
	struct RenderCameraInput;
	struct WorldRootTestAccess;

	namespace network {
		class GameSession;
	}

	namespace terrain {
		enum class EditStatus;
		class Field;
		class PhysicsStage;
		class TerrainMaterialPalette;
		class TerrainRuntime;
		class RegionSource;
		class SourceResidency;
		struct ChunkPublicationCandidate;
		struct TerrainMutation;
		struct SourceConfiguration;
		struct ExteriorHeightDefinition;
		struct RenderState;
        struct SourceVisualInfo;
	}

	// Synchronous snapshot of one synchronized rigid body. AbsolutePosition
	// comes from the solver. Transform is relative to View for this capture.
	struct PhysicsPoseView {
		WorldFrame Frame;
		ObjectId Part;
		WorldOrigin View;
		glm::dvec3 AbsolutePosition;
		CFrame Transform;
		glm::vec3 LinearVelocity;
		glm::vec3 AngularVelocity;
		bool Awake;
	};

	// Copy one synchronized pose on the owning thread. Project on demand
	// without a second world lookup. A copy never authorizes later writes.
	class PhysicsPoseSample final {
		friend class WorldRoot;
		WorldFrame Frame;
		ObjectId Part;
		glm::dvec3 Position;
		glm::mat3 Rotation;
		glm::vec3 LinearVelocity, AngularVelocity;
		bool Awake;

		PhysicsPoseSample(const WorldFrame &Source, ObjectId Owner, glm::dvec3 Point, const PhysicsBodyState &State)
			: Frame(Source), Part(Owner), Position(Point), Rotation(State.Transform.Rotation),
			  LinearVelocity(State.LinearVelocity), AngularVelocity(State.AngularVelocity), Awake(State.Awake) {}

	  public:
		[[nodiscard]] std::optional<PhysicsPoseView> Project(WorldOrigin View) const;
	};

	struct WorldRaycastResult {
		PhysicsOperationStatus Status = PhysicsOperationStatus::Success;
		std::string Message;
		std::shared_ptr<BasePart> Instance;
		glm::vec3 Position{0.0f};
		glm::vec3 Normal{0.0f};
		float Distance = 0.0f;
		std::shared_ptr<Terrain> TerrainInstance;
		std::shared_ptr<BlockGrid> GridInstance;
		std::optional<glm::ivec3> Cell;

		[[nodiscard]] bool Succeeded() const {
			return Status == PhysicsOperationStatus::Success;
		}
		[[nodiscard]] bool HasHit() const {
			return Instance != nullptr || TerrainInstance != nullptr || GridInstance != nullptr;
		}

		[[nodiscard]] std::shared_ptr<gargantuan::Instance> GetHitInstance() const;
	};

	class WorldRoot : public Instance {
		I_WorldRoot;
		friend class Character;
		friend class SpatialDomainMember;

		static constexpr int MAX_STEPS_PER_FRAME = 4;
		static constexpr float STEP_INTERVAL = 1.0f / 60.0f;
		static constexpr std::size_t MaximumRaycastFilterTraversal = 16'384;

		WorldRoot();
		~WorldRoot() override;
		[[nodiscard]] static std::shared_ptr<WorldRoot> GetEffectiveWorld(const Instance &Member);
		[[nodiscard]] std::expected<SpatialDestinationReceipt, PhysicsOperationStatus> PrepareSpatialDestination(
			const SpatialDestinationBounds &Bounds, std::span<const ObjectId> RequiredOwners = {});
		[[nodiscard]] bool ValidateSpatialDestination(const SpatialDestinationReceipt &Receipt);
		[[nodiscard]] bool CanHoldSpatialCollision(ObjectId Subject) const;
		[[nodiscard]] bool CanHoldSpatialSubject(ObjectId Subject);
		[[nodiscard]] static std::optional<SpatialMovementProfile> DescribeSpatialMovement(const std::shared_ptr<BasePart> &Subject);
		[[nodiscard]] PhysicsOperationResult CheckSpatialLanding(const std::shared_ptr<BasePart> &Member,
			const SpatialMovementRequest &Movement,const SpatialDestinationReceipt &Receipt);
		[[nodiscard]] std::uint64_t GetSpatialActivation() const noexcept { return SpatialActivation; }
		[[nodiscard]] std::optional<WorldFrame> GetWorldFrame() const;
		// A read-only projection. A view can follow a rigid body beyond the
		// original gameplay window without rebinding any live coordinates.
		[[nodiscard]] std::optional<PhysicsPoseSample> CapturePhysicsBody(const WorldFrame &Frame, ObjectId Part) const;
		[[nodiscard]] std::optional<PhysicsPoseView> ProjectPhysicsBody(
			const WorldFrame &Frame, ObjectId Part, WorldOrigin View) const;
		// Synchronized mixed-solver position within the gameplay window.
		[[nodiscard]] std::optional<glm::dvec3> ReadPhysicsWorldPosition(const WorldFrame &Frame, ObjectId Part) const;
		[[nodiscard]] std::expected<std::shared_ptr<SpatialCollisionLease>,SpatialRequestFailure> RequestSpatialCollision(
			SpatialResidencyAudience Audience,const SpatialDestinationBounds &Bounds,std::span<const ObjectId> RequiredOwners,
			SpatialDemandPriority Priority,std::chrono::milliseconds Duration,SpatialResidencyClock::time_point Now);
		[[nodiscard]] SpatialCollisionWork PumpSpatialCollision(SpatialResidencyClock::time_point Now,std::size_t MaximumCaptures=2);
		[[nodiscard]] SpatialDemandStatistics GetSpatialDemandStatistics(SpatialResidencyClock::time_point Now) const;
		void RetireSpatialAudience(SpatialResidencyAudience Audience);
		// Main-only checked teleport for one ordinary rigid Part. Clearance uses its conservative oriented box.
		[[nodiscard]] PhysicsOperationResult CommitSpatialTransfer(const std::shared_ptr<BasePart> &Member,
			const SpatialMovementRequest &Movement, const SpatialDestinationReceipt &Receipt, const SpatialMovementLease &Admission = {});
		[[nodiscard]] const std::map<ObjectId, std::weak_ptr<Instance>> &GetExplicitSpatialRoots() const { return ExplicitSpatialRoots; }

		PhysicsWorld Physics;
		SoftBodyWorld Deformables;
		glm::vec3 WindVelocity{0.0f};
		float StepAccumulator = 0.0f;
		bool SteppingPhysics = false;
		std::vector<std::shared_ptr<BasePart>> Parts;
		std::unordered_set<ObjectId> PartMembership;
		struct DynamicReadbackRecord {
			ObjectId Object;
			PhysicsBodyId Body;
			std::weak_ptr<BasePart> Part;
		};
		std::vector<DynamicReadbackRecord> DynamicReadback;
		std::unordered_map<ObjectId, std::size_t> DynamicReadbackPositions;
		bool FullDynamicReadbackNeeded = false;
		bool IndexedDynamicReadbackActive = false;
		bool AcceptedDynamicBodyCountKnown = true;
		std::size_t AcceptedDynamicBodyCount = 0;
		struct DynamicReadbackPolicy {
			std::size_t ActivatePartCount = 8192;
			std::size_t RetirePartCount = 4096;
			std::size_t ActivateDynamicDivisor = 8;
			std::size_t RetireDynamicDivisor = 4;
		} ReadbackPolicy;
		std::vector<std::shared_ptr<DeformableBody>> SoftBodies;
		std::unordered_map<ObjectId, PhysicsBodyId> PartBodies;
		std::unordered_map<PhysicsBodyId, std::weak_ptr<BasePart>> BodyParts;
		std::unordered_map<ObjectId, SoftBodyId> DeformableIds;
		std::unordered_map<SoftBodyId, std::weak_ptr<DeformableBody>> IdDeformables;
		std::unordered_map<ObjectId, SoftBodyState> DeformableStates;
		SoftBodyStepProfile LastSoftBodyProfile;
		std::unordered_map<ObjectId, PhysicsConstraintId> ConstraintJoints;
		std::unordered_map<ObjectId, std::weak_ptr<BasePart>> TrackedParts;
		std::unordered_map<ObjectId, std::weak_ptr<DeformableBody>> TrackedDeformables;
		std::unordered_map<ObjectId, std::weak_ptr<SoftBodyMaterial>> TrackedSoftBodyMaterials;
		std::unordered_map<ObjectId, ObjectId> SoftBodyAttachmentOwners;
		std::unordered_map<ObjectId, std::weak_ptr<Constraint>> TrackedConstraints;
		std::unordered_map<ObjectId, std::vector<SignalConnection::Pointer>> PhysicsConnections;
		std::unordered_map<ObjectId, std::vector<SignalConnection::Pointer>> JointAttachmentConnections;
		std::unordered_set<ObjectId> DirtyBodies;
		bool FullPartScanNeeded = false;
		// Test-only, Main-owned attribution. Normal listener behavior is unchanged when disabled.
		struct CFrameDirtyCallbackProfile {
			std::uint64_t Calls = 0;
			std::uint64_t NewDirty = 0;
			std::uint64_t Coalesced = 0;
			std::uint64_t Suppressed = 0;
			std::uint64_t Nanoseconds = 0;
		};
		bool ProfileCFrameDirtyCallback = false;
		std::uint32_t TrackedMeshPartCount = 0;
		CFrameDirtyCallbackProfile CFrameDirtyProfile;
		std::unordered_set<ObjectId> FailedMeshUpdatesLogged;
		std::unordered_set<ObjectId> DirtyDeformables;
		std::unordered_set<ObjectId> RigidSoftBodyAttachmentOwners;
		std::unordered_set<ObjectId> DirtyConstraints;
		std::unordered_set<ObjectId> FailedConstraintUpdatesLogged;
		SignalConnection::Pointer GravityConnection;
		SignalConnection::Pointer DestroyingConnection;
		SignalConnection::Pointer DescendantRemovedConnection;
		std::function<void()> UnbindDescendants;
		bool GravityDirty = false;
		ObjectId PublishingPhysicsPart;
		bool ShuttingDownPhysics = false;
		bool RaycastFailureLogged = false;
		bool DynamicMeshFallbackLogged = false;
		bool MeshScaleFallbackLogged = false;
		std::weak_ptr<AssetService> CollisionAssets;
		std::uint64_t CollisionAssetChangeSequence = 0;
		std::map<ObjectId, std::weak_ptr<LocalLight>> LocalLights;
		std::map<ObjectId, std::weak_ptr<ReflectionProbe>> ReflectionProbes;
		void ForEachBlockGrid(const std::function<void(const BlockGrid &)> &Visit) const;
		void NoteLogicalVisualSource() noexcept {HasLogicalVisualSourceParticipants=true;}
		[[nodiscard]] bool QueueSourceVisualWork(std::function<void()> Work);
		[[nodiscard]] bool HasPendingPhysicalSourceWork()const;
		bool HasLogicalVisualSourceParticipants{};
		[[nodiscard]] bool HasBlockGrids() const { return BlockGridState != nullptr; }
		[[nodiscard]] std::size_t GetRegisteredBlockGridCount() const;
		struct GridCollisionInfo {
			bool Available{}, Ready{};
			std::size_t ReservedPieces{}, PreparedProviders{}, InstalledProviders{}, WorldReservedPieces{};
			std::size_t MaximumProviders{}, MaximumWorldPieces{};
		};
		[[nodiscard]] GridCollisionInfo GetGridCollisionInfo(const BlockGrid &Grid) const;
		[[nodiscard]] bool VerifyReplicaGridInstallation(const BlockGrid &Grid);

		void StepPhysics(double DeltaTime, std::optional<std::vector<std::shared_ptr<Instance>>> Instances);
		[[nodiscard]] PhysicsKinematicMotionResult ResolveKinematicMotion(const PhysicsKinematicMotionRequest &Request);
		[[nodiscard]] WorldRaycastResult
		ResolveRaycast(glm::vec3 Origin, glm::vec3 Direction, const RaycastParams &Params = {});
		// Absolute input, local hit result. The caller retains Frame for interpreting the hit.
		[[nodiscard]] WorldRaycastResult ResolveWorldRaycast(const WorldFrame &Frame,
			glm::dvec3 AbsoluteOrigin, glm::vec3 Direction, const RaycastParams &Params = {});
		[[nodiscard]] WorldRaycastResult ResolveShapeCast(const PhysicsQueryShape &Shape, glm::vec3 Direction, const RaycastParams &Params = {});
		struct OverlapResult {
			struct GridCell { std::shared_ptr<BlockGrid> Grid; glm::ivec3 Cell; std::string Revision; };
			PhysicsOperationStatus Status = PhysicsOperationStatus::Success;
			std::string Message;
			std::vector<std::shared_ptr<BasePart>> Parts;
			bool Truncated = false;
			std::shared_ptr<Terrain> TerrainInstance;
			std::vector<std::shared_ptr<BlockGrid>> BlockGrids;
			std::vector<GridCell> GridCells;
			[[nodiscard]] bool Succeeded() const { return Status == PhysicsOperationStatus::Success; }
		};
		[[nodiscard]] OverlapResult ResolveOverlap(const PhysicsQueryShape &Shape, const RaycastParams &Params = {}, std::size_t MaxResults = MaximumPhysicsOverlapResults);
		// Native bounded admission proof for resident Part placement. Flush once;
		// unavailable or failed current collision is distinct from empty space.
		[[nodiscard]] bool HasCurrentPartCollision(std::span<const std::shared_ptr<BasePart>> RequiredParts);
		[[nodiscard]] std::optional<SoftBodyState> GetDeformableState(ObjectId Object) const;
		[[nodiscard]] std::optional<SoftBodyInspection> GetDeformableInspection(ObjectId Object) const;
		[[nodiscard]] std::optional<glm::vec3> GetDeformableVertex(ObjectId Object, std::size_t VertexIndex) const;
		[[nodiscard]] const SoftBodyStepProfile &GetLastSoftBodyProfile() const { return LastSoftBodyProfile; }
		[[nodiscard]] const FluidStepProfile &GetLastFluidProfile() const { return LastFluidProfile; }
		// Trusted native override on Main. Null restores the authored field or legacy flat fallback.
		void SetFluidProvider(std::shared_ptr<const IFluidProvider> Provider);
		[[nodiscard]] water::Frame CaptureWaterFrame() const;
		[[nodiscard]] const std::map<ObjectId, std::weak_ptr<LocalLight>> &GetLocalLights() const { return LocalLights; }
		[[nodiscard]] const std::map<ObjectId, std::weak_ptr<ReflectionProbe>> &GetReflectionProbes() const { return ReflectionProbes; }
		[[nodiscard]] std::shared_ptr<Terrain> GetOwnedTerrain() const;
		void RestoreTerrainField(std::unique_ptr<terrain::Field> Restored, std::shared_ptr<terrain::RegionSource> Source = {});
		[[nodiscard]] std::shared_ptr<const terrain::RenderState> GetTerrainRenderState() const noexcept;
		[[nodiscard]] std::optional<std::shared_ptr<const terrain::RenderState>> GetPhysicalTerrainRenderState() const noexcept;
        [[nodiscard]] terrain::SourceVisualInfo GetTerrainVisualInfo() const;
		[[nodiscard]] bool IsTerrainCollisionReady() const noexcept { return HasTerrainRuntime(); }
		[[nodiscard]] const WorldVisualPolicy *GetVisualPolicy() const noexcept { return VisualPolicy.get(); }
		[[nodiscard]] std::uint64_t GetVisualPolicyRevision() const noexcept { return VisualPolicyRevision; }

	  private:
		static int PushRaycastResult(lua_State *L, const WorldRaycastResult &Result);
		std::unique_ptr<const WorldVisualPolicy> VisualPolicy;
        [[nodiscard]] std::string ApplyVisualPolicy(const WorldVisualPolicy &Policy);
		std::uint64_t VisualPolicyRevision = 0;
		std::shared_ptr<const IFluidProvider> FluidProvider;
		FluidStepProfile LastFluidProfile;
		double FluidSimulationTime = 0.0;
		std::uint64_t FluidStep = 0, WaterEpoch = 0, NextWaterId = 1;
		struct WaterMember {
			std::weak_ptr<WaterBody> Body;
			std::uint64_t Id;
			mutable std::shared_ptr<water::BedCache> Bed;
			std::shared_ptr<water::WakeHistory> Wakes;
		};
		std::map<ObjectId, WaterMember> WaterBodies;
		[[nodiscard]] water::Frame CopyWaterFrame() const;
		void ApplyFluidForces();
		[[nodiscard]] static bool FindEffectiveWorld(
			const Instance &Member, std::shared_ptr<WorldRoot> &World, const Instance *RequiredAncestor = nullptr);
		[[nodiscard]] bool ResolveLocalSpatialWorld(std::shared_ptr<WorldRoot> &World) const override;
		friend class Engine;
		friend class BlockGrid;
		friend class PreparedGridTransfer;
		std::unique_ptr<BlockGridWorldState> BlockGridState;
		void AddBlockGrid(const std::shared_ptr<Instance> &Value);
		[[nodiscard]] std::function<void()> PrepareBlockGridTransfer(BlockGrid& Source,const blockgrid::Field& SourceAfter,
			BlockGrid& Destination,const blockgrid::Field& DestinationAfter,blockgrid::TransferMotion Motion);
		[[nodiscard]] std::function<void()> PrepareGridMomentum(BlockGridParticipant& A,const blockgrid::Field& SourceAfter,
			BlockGridParticipant& B,const blockgrid::Field& DestinationAfter,blockgrid::TransferMotion Motion);
		void RemoveBlockGrid(const std::shared_ptr<Instance> &Value);
		bool SyncBlockGridCollision();
		[[nodiscard]] bool SetGridMotion(BlockGrid& Grid,bool Dynamic);
		[[nodiscard]] bool SetGridVelocity(BlockGrid& Grid,glm::vec3 Linear,glm::vec3 Angular);
		[[nodiscard]] std::pair<PhysicsBodyState,PhysicsMassProperties> GetGridAssemblyState(const BlockGrid& Grid);
		void ReadGridMotion();
		void RefreshGridAssembly(BlockGrid& Grid);
		void SetGridPose(BlockGrid& Grid,const CFrame& Pose);
		std::shared_ptr<BlockGrid> ResolveBlockGrid(PhysicsBodyId Body) const;
		std::optional<glm::ivec3> ResolveBlockCell(PhysicsBodyId Body, glm::vec3 Position, glm::vec3 Normal) const;
		PhysicsOperationStatus VisitBlockOverlap(PhysicsBodyId Body,const PhysicsQueryShape& Query,std::size_t& Work,
			const std::function<bool(glm::ivec3)>& Emit) const;
		friend class EditorHost;
		friend class Project;
		void RestoreAuthoringSource(std::shared_ptr<terrain::RegionSource> Source);
		friend class MutationGateway;
		friend class Terrain;
		friend class Workspace;
		friend class SpatialRegion;
		friend class Instance;
		void InitializeTerrain();
		std::weak_ptr<Terrain> TerrainChild;
		bool TerrainRestored = false;
		friend class network::GameSession;
		// A negotiated controller needs a live session proof for its proposed movement.
		bool RequiresSpatialMotionProof{};
		using SpatialMotionGuard = std::function<bool(WorldRoot &, ObjectId, glm::vec3, glm::vec3, glm::vec3)>;
		std::weak_ptr<const SpatialMotionGuard> SpatialMotionAdmission;
		// A Main-owned session may bound motion to its installed collision coverage.
		using TerrainMotionGuard = std::function<bool(ObjectId, glm::vec3, glm::vec3)>;
		std::weak_ptr<const TerrainMotionGuard> TerrainMotionAdmission;
		bool TerrainReplicaCoverageRequired{};
		[[nodiscard]] bool HasTerrainQueryCoverage(glm::vec3 Origin, glm::vec3 Destination, glm::vec3 Extents) const;
		[[nodiscard]] bool HasTerrainSourceCoverage(const SpatialDestinationBounds &Bounds) const;
		[[nodiscard]] bool InstallTerrainReplica(std::unique_ptr<terrain::Field> Field,
			std::vector<terrain::ChunkPublicationCandidate> Chunks, std::uint64_t Publication, bool BindDatasetSpacing = false);
		void InvalidateTerrainReplica() noexcept;
		void UpdateTerrainVisualDensity(const RenderCameraInput &Camera, std::uint32_t Width, std::uint32_t Height);
		[[nodiscard]] WorldRaycastResult ResolveQueryHit(PhysicsRaycastResult Result, bool IncludeTerrain);
		static int RunShapeQuery(lua_State *L, Instance *Value, PhysicsQueryShapeKind Kind, bool IsOverlap);
		friend struct WorldRootTestAccess;
		[[nodiscard]] PhysicsBodyDesc DescribePart(const BasePart &Part);
		[[nodiscard]] SoftBodyDefinition DescribeDeformable(DeformableBody &Body);
		[[nodiscard]] PhysicsBodyId CreatePartBody(const std::shared_ptr<BasePart> &Part);
		void SyncDynamicReadback(const std::shared_ptr<BasePart> &Part, PhysicsBodyId Body);
		void RemoveDynamicReadback(ObjectId Object);
		void DeactivateDynamicReadback();
		[[nodiscard]] bool ShouldIndexDynamicReadback() const;
		void ReadbackOrderedParts(bool RecountAcceptedDynamics);
		void ReadbackDynamicBodies();
		[[nodiscard]] SoftBodyId CreateDeformableBody(const std::shared_ptr<DeformableBody> &Body);
		[[nodiscard]] PhysicsConstraintId CreateConstraintJoint(const std::shared_ptr<Constraint> &Constraint);
		std::map<ObjectId, std::weak_ptr<Instance>> ExplicitSpatialRoots;
		static void MoveSpatialMembers(const std::shared_ptr<Instance> &Root,
			const std::shared_ptr<WorldRoot> &Before, const std::shared_ptr<WorldRoot> &After, const CFrame *DestinationPose = nullptr);
		void AdmitSpatialMember(const std::shared_ptr<Instance> &Member);
		void RemoveSpatialMember(const std::shared_ptr<Instance> &Member, bool PreserveMotion = false);
		void TrackPart(const std::shared_ptr<BasePart> &Part);
		bool MarkPartDirty(ObjectId Object);
		void TrackDeformable(const std::shared_ptr<DeformableBody> &Body);
		void TrackSoftBodyAttachment(const std::shared_ptr<SoftBodyAttachment> &Attachment);
		void TrackSoftBodyMaterial(const std::shared_ptr<SoftBodyMaterial> &Material);
		void TrackConstraint(const std::shared_ptr<Constraint> &Constraint);
		void RefreshJointAttachmentConnections(const std::shared_ptr<Constraint> &Constraint);
		void RemovePart(const std::shared_ptr<BasePart> &Part, bool PreserveMotion = false);
		void RemoveDeformable(const std::shared_ptr<DeformableBody> &Body);
		void RemoveSoftBodyAttachment(const std::shared_ptr<SoftBodyAttachment> &Attachment);
		void RemoveSoftBodyMaterial(const std::shared_ptr<SoftBodyMaterial> &Material);
		void RemoveConstraint(const std::shared_ptr<Constraint> &Constraint);
		void ApplyPendingPhysicsChanges();
		void ApplyPendingDeformableChanges();
		void RefreshRigidSoftBodyAttachments();
		void ObserveCollisionAssetChanges();
		void ApplyPendingImpulses();
		void ApplyPendingDeformableForces();
		[[nodiscard]] std::vector<SoftBodyCollider> BuildSoftBodyColliders() const;
		void ReconcileConstraint(const std::shared_ptr<Constraint> &Constraint);
		void RemoveInvalidConstraintMappings();
		void ShutdownPhysics();
		[[nodiscard]] std::shared_ptr<BasePart> ResolvePart(PhysicsBodyId Body) const;
		[[nodiscard]] std::shared_ptr<Terrain> GetTerrainQueryOwner() const;
		[[nodiscard]] PhysicsOperationResult
		BuildRaycastFilter(const RaycastParams &Params, PhysicsQueryFilter &Filter);

		void InitializeTerrainRuntime(RuntimeMode Mode, bool AdmitNetworkTerrain = false,
			bool ExperimentalVisualDensity = false, std::shared_ptr<const terrain::TerrainMaterialPalette> Palette = {});
		void PollTerrainWork(bool DiscoverDemand = true);
		void BindTerrainSource(const std::shared_ptr<PersistenceRuntime> &Persistence);
		[[nodiscard]] std::string ConfigureTerrainSource(const Terrain &Owner, const terrain::SourceConfiguration &Configuration);
		[[nodiscard]] std::string ConfigureTerrainVisualSource(const Terrain &Owner,const terrain::ExteriorHeightDefinition &Configuration);
		void UpdateTerrainSourceDemand();
		void CollectSpatialCollisionDemand(std::vector<SpatialDestinationBounds> &Areas);
		[[nodiscard]] bool IsTerrainSimulationCovered() const;
		[[nodiscard]] std::vector<SpatialDestinationBounds> GetTerrainCharacterDemand() const;
		RuntimeMode TerrainMode{RuntimeMode::Offline};
		void RetireDomainRuntime();
		[[nodiscard]] bool IsSpatiallyAvailable() const;
		std::uint64_t SpatialActivation{1};
		friend class SpatialCollisionLease;
		std::shared_ptr<SpatialCollisionQueue> CollisionDemand;
		bool SpatialDemandScheduled{};
		void RetireSpatialCollision();
		std::uint64_t TerrainTicketBase{};
		std::uint64_t LastTerrainTicket{};
		[[nodiscard]] std::expected<std::uint64_t, terrain::EditStatus>
		SubmitTerrainEdit(const Terrain &Owner, const terrain::TerrainMutation &Edit);
		[[nodiscard]] bool CancelTerrainEdit(const Terrain &Owner, std::uint64_t Ticket) noexcept;
		struct TerrainTicketInfo {
			std::string_view Status;
			std::optional<std::uint64_t> Revision;
			std::string_view Diagnostic;
			std::string_view Resource;
		};
		[[nodiscard]] std::optional<TerrainTicketInfo> GetTerrainTicket(std::uint64_t Ticket) const noexcept;
		[[nodiscard]] bool HasTerrainRuntime() const noexcept;

		[[nodiscard]] const terrain::PhysicsStage *GetTerrainPhysics() const noexcept;
		std::unique_ptr<terrain::TerrainRuntime> TerrainRuntimeValue;
		std::unique_ptr<terrain::SourceResidency> TerrainSourceValue;
		std::weak_ptr<PersistenceRuntime> TerrainPersistenceRuntime;
		struct TerrainTickets;
		std::unique_ptr<TerrainTickets> TerrainEditTickets;
	};
}
