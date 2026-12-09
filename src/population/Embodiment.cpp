#include "gargantuan/population/Embodiment.hpp"
#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/Animator.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/services/AssetService.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <sstream>
#include <set>
#include <stdexcept>
#include <tuple>

namespace gargantuan::population {
namespace {
using Clock = std::chrono::steady_clock;
using HandleKey = std::tuple<std::uint64_t, std::uint32_t, std::uint32_t>;
HandleKey Key(PopulationHandle Handle) { return {Handle.Scope, Handle.Slot, Handle.Generation}; }
bool Finite(glm::vec3 Value) { return std::isfinite(Value.x) && std::isfinite(Value.y) && std::isfinite(Value.z); }
bool Alive(const std::shared_ptr<Instance> &Value) { return Value && !Value->GetDestroyed() && !Value->IsDestroying(); }
struct Measure {
    std::uint64_t &Counter;
    Clock::time_point Started = Clock::now();
    ~Measure() { Counter += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Started).count(); }
};
bool InWorld(const std::shared_ptr<Instance> &Value) {
    auto Parent = Value->GetParent();
    while (Parent && *Parent) {
        if (std::dynamic_pointer_cast<WorldRoot>(*Parent)) return true;
        Parent = (*Parent)->GetParent();
    }
    return false;
}
EmbodimentView Failure(PopulationHandle Handle, EmbodimentStatus Code) {
    EmbodimentView View; View.Handle = Handle; View.Code = Code; return View;
}
}

const char *EmbodimentStateName(EmbodimentState Value) noexcept {
    switch (Value) {
    case EmbodimentState::Abstract: return "Abstract";
    case EmbodimentState::Preparing: return "Preparing";
    case EmbodimentState::Embodied: return "Embodied";
    case EmbodimentState::Retiring: return "Retiring";
    case EmbodimentState::Denied: return "Denied";
    }
    return "Unknown";
}
const char *EmbodimentStatusName(EmbodimentStatus Value) noexcept {
    switch (Value) {
#define EMBODIMENT_STATUS(Name) case EmbodimentStatus::Name: return #Name
    EMBODIMENT_STATUS(Ok); EMBODIMENT_STATUS(InvalidArgument); EMBODIMENT_STATUS(StaleHandle);
    EMBODIMENT_STATUS(RevisionConflict); EMBODIMENT_STATUS(StaleEpoch); EMBODIMENT_STATUS(Capacity);
    EMBODIMENT_STATUS(Stopped); EMBODIMENT_STATUS(AlreadyEmbodied); EMBODIMENT_STATUS(Busy);
    EMBODIMENT_STATUS(Pinned); EMBODIMENT_STATUS(Cooldown); EMBODIMENT_STATUS(UnsupportedTemplate);
    EMBODIMENT_STATUS(TemplateLimit); EMBODIMENT_STATUS(AssetNotReady); EMBODIMENT_STATUS(WorldNotReady);
    EMBODIMENT_STATUS(PlacementBlocked); EMBODIMENT_STATUS(GroundMissing); EMBODIMENT_STATUS(CloneFailed);
    EMBODIMENT_STATUS(CharacterLost); EMBODIMENT_STATUS(RecordRemoved);
#undef EMBODIMENT_STATUS
    }
    return "Unknown";
}

struct EmbodimentManager::Implementation {
    struct Entry {
        EmbodimentView View;
        std::shared_ptr<KinematicCharacter> Template;
        std::shared_ptr<WorldRoot> World;
		std::shared_ptr<KinematicCharacter> Candidate;
        double ChangedAt = 0.0;
        bool Removed = false;
        bool HasTransition = false;
    };
    PopulationRuntime &Runtime;
    std::shared_ptr<DataModel> Model;
    EmbodimentConfiguration Limits;
    std::map<std::uint64_t, Entry> Entries;
    std::map<HandleKey, std::uint64_t> Handles;
    EmbodimentDiagnostics Totals;
    std::uint64_t NextEpoch = 1, Generation = 1, ServiceCursor = 0;
    double Time = 0.0;
    bool Stopped = false;

    Implementation(PopulationRuntime &RuntimeValue, std::shared_ptr<DataModel> ModelValue, EmbodimentConfiguration LimitsValue)
        : Runtime(RuntimeValue), Model(std::move(ModelValue)), Limits(LimitsValue) {
        AssertAuthoritativeMutation("[Population:Embodiment] Construction");
        if (!Model || Limits.MaximumEntries == 0 || Limits.MaximumEntries > 4096 ||
            Limits.MaximumPhysical == 0 || Limits.MaximumPhysical > Limits.MaximumEntries ||
            Limits.MaximumTemplateNodes == 0 || Limits.MaximumTemplateNodes > 128 ||
            Limits.MaximumTemplateBytes == 0 || Limits.MaximumTemplateBytes > 1048576 ||
            Limits.MaximumAssetReferences == 0 || Limits.MaximumAssetReferences > 128 ||
            Limits.MaximumWorldNodes == 0 || Limits.MaximumWorldNodes > 16384 ||
            !std::isfinite(Limits.MinimumResidenceSeconds) || Limits.MinimumResidenceSeconds < 0.0 ||
            !std::isfinite(Limits.GroundTolerance) || Limits.GroundTolerance <= 0.0f || Limits.GroundTolerance > 1.0f)
            throw std::invalid_argument("[Population:Embodiment] Invalid configuration");
    }
    Entry *Find(PopulationHandle Handle) {
        auto Found = Handles.find(Key(Handle));
        return Found == Handles.end() ? nullptr : &Entries.at(Found->second);
    }
    const Entry *Find(PopulationHandle Handle) const {
        auto Found = Handles.find(Key(Handle));
        return Found == Handles.end() ? nullptr : &Entries.at(Found->second);
    }
    Entry &Admit(Entry Value, std::uint64_t PreviousEpoch = 0) {
        const auto Epoch = Value.View.Epoch;
        const auto Handle = Value.View.Handle;
        // Allocate the replacement before retiring the old sparse demand. If
        // either map allocation fails, both old indexes remain authoritative.
        const auto [Position, Inserted] = Entries.emplace(Epoch, std::move(Value));
        if (!Inserted) throw std::logic_error("[Population:Embodiment] Epoch was reused");
        try {
            const auto Existing = Handles.find(Key(Handle));
            if (Existing == Handles.end()) Handles.emplace(Key(Handle), Epoch);
            else Existing->second = Epoch;
        } catch (...) {
            Entries.erase(Position);
            throw;
        }
        if (PreviousEpoch) Entries.erase(PreviousEpoch);
        return Position->second;
    }
    std::uint64_t Physical() const {
        return Totals.Promotions - Totals.Demotions;
    }
    void Deny(Entry &Value, EmbodimentStatus Code) {
		if (Value.Candidate && Alive(Value.Candidate)) {
			Value.View.State=EmbodimentState::Retiring; Value.View.Code=Code; ++Generation; return;
		}
        Value.View.State = EmbodimentState::Denied;
        Value.View.Code = Code;
        Value.Template.reset(); Value.World.reset(); Value.ChangedAt = Time;
        Finished(Value);
        ++Totals.Denials; ++Generation;
    }
	bool DisposeCandidate(Entry &Value) {
		if (!Value.Candidate) return true;
		try {
			Measure Timing{Totals.DestructionNanoseconds};
			if (Alive(Value.Candidate)) Value.Candidate->Destroy();
		} catch (...) {
			Value.View.State=EmbodimentState::Retiring; Value.View.Code=EmbodimentStatus::Busy; ++Generation; return false;
		}
		if (Alive(Value.Candidate)) return false;
		Value.Candidate.reset(); return true;
	}
    void Finished(Entry &Value) {
        Value.HasTransition = true;
        Value.View.CompletedAt = Time;
        Value.View.LastTransitionSeconds = std::max(0.0, Time - Value.View.RequestedAt);
        Totals.MaximumTransitionLatencySeconds = std::max(Totals.MaximumTransitionLatencySeconds, Value.View.LastTransitionSeconds);
    }
    // Every traversal is capped before pushing children. Unknown world providers
    // fail closed; only resident Parts and the empty built-in Terrain are admitted.
    EmbodimentStatus CheckWorld(const std::shared_ptr<WorldRoot> &World,
        std::vector<std::shared_ptr<KinematicCharacter>> &Characters) const {
        if (!Alive(World) || World->GetDataModel() != Model || World->GetClassName() != "Workspace")
            return EmbodimentStatus::WorldNotReady;
        std::vector<std::shared_ptr<Instance>> Pending{World};
		std::vector<std::shared_ptr<BasePart>> RequiredParts;
        std::uint32_t Visited = 0;
        while (!Pending.empty()) {
            auto Node = std::move(Pending.back()); Pending.pop_back();
            if (++Visited > Limits.MaximumWorldNodes || !Alive(Node)) return EmbodimentStatus::WorldNotReady;
            const auto Class = Node->GetClassName();
            if (Node != World) {
                if (auto TerrainValue = std::dynamic_pointer_cast<Terrain>(Node)) {
                    if (TerrainValue->GetRegionSource() || TerrainValue->GetContentRevision() != 0)
                        return EmbodimentStatus::WorldNotReady;
                } else if (auto Character = std::dynamic_pointer_cast<KinematicCharacter>(Node)) {
                    Characters.push_back(std::move(Character));
                } else if (const auto Mesh = std::dynamic_pointer_cast<MeshPart>(Node)) {
                    if (Mesh->GetCanCollide()) return EmbodimentStatus::WorldNotReady;
                } else if (Class != "Folder" && Class != "Part" && Class != "Animator" &&
                    Class != "Attachment" && Class != "ProximityPrompt" && Class != "Script" &&
                    Class != "LocalScript" && Class != "ModuleScript" && Class != "Camera") {
                    return EmbodimentStatus::WorldNotReady;
                }
            }
            if (Visited + Pending.size() + Node->Children.size() > Limits.MaximumWorldNodes)
                return EmbodimentStatus::WorldNotReady;
            Pending.insert(Pending.end(), Node->Children.begin(), Node->Children.end());
			if (const auto Part=std::dynamic_pointer_cast<BasePart>(Node); Part && Part->GetCanCollide()) RequiredParts.push_back(Part);
        }
		if (!World->HasCurrentPartCollision(RequiredParts)) return EmbodimentStatus::WorldNotReady;
        return EmbodimentStatus::Ok;
    }
    EmbodimentStatus EncodeTemplate(const std::shared_ptr<KinematicCharacter> &Template, std::string &Bytes) const {
        if (!Alive(Template) || Template->GetDataModel() != Model || InWorld(Template) ||
			GetInstanceServicePolicy(*Template)!=SchemaServicePolicy::Replicated ||
            Template->GetClassName() != "KinematicCharacter") return EmbodimentStatus::UnsupportedTemplate;
        if (!std::isfinite(Template->GetCapsuleRadius()) || !std::isfinite(Template->GetCapsuleHeight()) ||
            Template->GetCapsuleRadius() <= 0.0f || Template->GetCapsuleRadius() > 16.0f ||
            Template->GetCapsuleHeight() < 2.0f * Template->GetCapsuleRadius() || Template->GetCapsuleHeight() > 64.0f)
            return EmbodimentStatus::UnsupportedTemplate;
        std::vector<std::shared_ptr<Instance>> Pending{Template};
        std::vector<std::string> AssetReferences;
        const auto Assets = std::dynamic_pointer_cast<AssetService>(Model->GetService("AssetService"));
        std::uint32_t Visited = 0;
        while (!Pending.empty()) {
            auto Node = std::move(Pending.back()); Pending.pop_back();
            if (++Visited > Limits.MaximumTemplateNodes) return EmbodimentStatus::TemplateLimit;
            if (!Alive(Node) || !Node->GetArchivable()) return EmbodimentStatus::UnsupportedTemplate;
            const auto Class = Node->GetClassName();
            if (Node != Template && Class != "Folder" && Class != "Part" && Class != "MeshPart" && Class != "Animator" &&
                Class != "Attachment" && Class != "ProximityPrompt") {
                if (Class == "Script" || Class == "LocalScript" || Class == "ModuleScript" || Class.starts_with("Remote"))
                    return EmbodimentStatus::UnsupportedTemplate;
                return EmbodimentStatus::AssetNotReady;
            }
            if (auto Part = std::dynamic_pointer_cast<BasePart>(Node)) {
                if (Part->GetCanCollide() || !Part->GetAnchored()) return EmbodimentStatus::UnsupportedTemplate;
            }
            if (const auto Mesh = std::dynamic_pointer_cast<MeshPart>(Node)) {
                if (!Assets || Mesh->GetMesh().empty() || !Assets->ResolveMeshResource(Mesh->GetMesh()))
                    return EmbodimentStatus::AssetNotReady;
                AssetReferences.push_back(Mesh->GetMesh());
                if (!Mesh->GetMaterial().empty()) {
                    if (!Assets->ResolveMaterial(Mesh->GetMaterial())) return EmbodimentStatus::AssetNotReady;
                    AssetReferences.push_back(Mesh->GetMaterial());
                }
            }
            if (Class == "Animator") {
                const auto Parent = Node->ParentReference.lock();
                const auto Mesh = std::dynamic_pointer_cast<MeshPart>(Parent);
                const auto Resource = Mesh && Assets ? Assets->ResolveMeshResource(Mesh->GetMesh()) : std::nullopt;
                if (!Resource || !Resource->Value.Skeleton || !Resource->Value.SkinInfluences)
                    return EmbodimentStatus::AssetNotReady;
            }
            if (Visited + Pending.size() + Node->Children.size() > Limits.MaximumTemplateNodes)
                return EmbodimentStatus::TemplateLimit;
            Pending.insert(Pending.end(), Node->Children.begin(), Node->Children.end());
        }
        // Catalog and resolved CPU resources are readiness facts. They do not
        // assert renderer upload, presentation, or runtime animation-track state.
        std::set<AssetId> CheckedAssets;
        std::size_t AssetVisits = 0;
        while (!AssetReferences.empty()) {
            if (++AssetVisits > Limits.MaximumAssetReferences) return EmbodimentStatus::TemplateLimit;
            auto Reference = std::move(AssetReferences.back()); AssetReferences.pop_back();
            const auto Record = Assets ? Assets->GetAsset(Reference) : std::nullopt;
            if (!Record || Record->State != AssetState::Ready) return EmbodimentStatus::AssetNotReady;
            if (!CheckedAssets.insert(Record->Id).second) continue;
            if (AssetVisits + AssetReferences.size() + Record->Dependencies.size() > Limits.MaximumAssetReferences)
                return EmbodimentStatus::TemplateLimit;
            for (const auto Dependency : Record->Dependencies)
                AssetReferences.push_back(AssetReference::FromAssetId(Dependency).Value);
        }
        const auto Root = Template->GetRootPart();
        if (!Root || !*Root) return EmbodimentStatus::UnsupportedTemplate;
        Bytes = InstanceSerialization::SerializeClone(Template);
        if (Bytes.size() > Limits.MaximumTemplateBytes) return EmbodimentStatus::TemplateLimit;
        return EmbodimentStatus::Ok;
    }
    EmbodimentStatus Placement(Entry &Value, const IndividualRecord &Record, CFrame &Pose,
		float Radius, float Height, const glm::mat3 &Rotation,
        const std::shared_ptr<KinematicCharacter> &Candidate = {}) const {
        std::vector<std::shared_ptr<KinematicCharacter>> Characters;
        if (const auto Code = CheckWorld(Value.World, Characters); Code != EmbodimentStatus::Ok) return Code;
        const glm::vec3 Requested(Record.Value.Position.X, Record.Value.Position.Y, Record.Value.Position.Z);
        if (!Finite(Requested)) return EmbodimentStatus::InvalidArgument;
        PhysicsQueryShape Shape;
        Shape.Kind = PhysicsQueryShapeKind::Capsule;
        Shape.Radius = Radius;
        Shape.Height = Height;
        Shape.Transform = CFrame(Requested + glm::vec3(0, Limits.GroundTolerance, 0));
		RaycastParams PlacementQuery; PlacementQuery.CharacterMotion=true;
		// A cast starting inside a wall is an undefined-contact query in the
		// current backend. Detect known occupancy first without inventing a hit.
		const auto InitialClearance=Value.World->ResolveOverlap(Shape,PlacementQuery,256);
		if (!InitialClearance.Succeeded() || InitialClearance.Truncated) return EmbodimentStatus::WorldNotReady;
		if (!InitialClearance.Parts.empty()) return EmbodimentStatus::PlacementBlocked;
        const auto Ground = Value.World->ResolveShapeCast(Shape, {0, -2.0f * Limits.GroundTolerance, 0},PlacementQuery);
        if (!Ground.Succeeded()) return EmbodimentStatus::WorldNotReady;
        if (!Ground.HasHit()) return EmbodimentStatus::GroundMissing;
        if (Ground.Normal.y < 0.5f) return EmbodimentStatus::PlacementBlocked;
		glm::vec3 Position = Shape.Transform.Position - glm::vec3(0, Ground.Distance, 0) + glm::vec3(0, 0.002f, 0);
        if (!Finite(Position) || std::abs(Position.y - Requested.y) > Limits.GroundTolerance)
            return EmbodimentStatus::GroundMissing;
		// Commit the placement proposed by the same neutral capsule primitive
		// used by Character admission, including its accepted contact correction.
		const auto Accepted=Value.World->ResolveKinematicMotion({.Position=Position,.Radius=Radius,.Height=Height});
		if (!Accepted.Succeeded() || Accepted.PlanesTruncated || !Finite(Accepted.Position)) return EmbodimentStatus::WorldNotReady;
		if (std::abs(Accepted.Position.x-Requested.x)>.001f || std::abs(Accepted.Position.z-Requested.z)>.001f ||
			std::abs(Accepted.Position.y-Requested.y)>Limits.GroundTolerance) return EmbodimentStatus::PlacementBlocked;
		Position=Accepted.Position;
        Shape.Transform = CFrame(Position);
        Shape.Radius = std::max(0.001f, Radius - 0.001f);
        Shape.Height = std::max(2.0f * Shape.Radius, Height - 0.002f);
		// The downcast established contact with this one convex resident support.
		// Overlap includes backend contact tolerance, so that same support is not
		// an obstruction. Every other collider remains in the clearance query.
		RaycastParams Clearance;
		Clearance.CharacterMotion=true; Clearance.ExactExcludedPart=Ground.Instance;
        const auto Overlap = Value.World->ResolveOverlap(Shape, Clearance, 256);
        if (!Overlap.Succeeded() || Overlap.Truncated) return EmbodimentStatus::WorldNotReady;
        if (!Overlap.Parts.empty()) return EmbodimentStatus::PlacementBlocked;
        // Capsule-vs-capsule occupancy includes player/unmanaged Characters whose
        // normal RootPart is deliberately noncolliding and absent from queries.
        for (const auto &Other : Characters) {
			if (Other==Candidate) continue;
            if (!Alive(Other) || !Finite(Other->GetPosition())) continue;
            const float OtherRadius = Other->GetCapsuleRadius(), OtherHeight = Other->GetCapsuleHeight();
            if (!std::isfinite(OtherRadius) || !std::isfinite(OtherHeight) || OtherRadius <= 0 || OtherHeight < 2 * OtherRadius)
                return EmbodimentStatus::WorldNotReady;
            const auto Difference = Other->GetPosition() - Position;
            const float Vertical = std::max(0.0f, std::abs(Difference.y) -
                (Height * .5f - Radius) - (OtherHeight * .5f - OtherRadius));
            const float Sum = Radius + OtherRadius;
            if (Difference.x * Difference.x + Difference.z * Difference.z + Vertical * Vertical < Sum * Sum)
                return EmbodimentStatus::PlacementBlocked;
        }
        Pose = CFrame(Position, Rotation);
        return EmbodimentStatus::Ok;
    }
    void Promote(Entry &Value) {
		const auto Epoch = Value.View.Epoch;
        auto Record = Runtime.Get(Value.View.Handle);
        if (!Record) { Deny(Value, EmbodimentStatus::RecordRemoved); return; }
        if (Record->Revision != Value.View.RecordRevision) { Deny(Value, EmbodimentStatus::RevisionConflict); return; }
        if (Record->Value.Character.Slot != 0 || Record->Value.Character.Generation != 0) {
            Deny(Value, EmbodimentStatus::AlreadyEmbodied); return;
        }
        if (Physical() >= Limits.MaximumPhysical) { Deny(Value, EmbodimentStatus::Capacity); return; }
        std::string Bytes;
        EmbodimentStatus Code;
        { Measure Timing{Totals.AssemblyNanoseconds}; Code = EncodeTemplate(Value.Template, Bytes); }
        if (Code != EmbodimentStatus::Ok) { Deny(Value, Code); return; }
		// Capsule dimensions are supported runtime Character state, deliberately
		// outside the saved-property clone codec. Capture validated geometry once.
		const auto Radius=Value.Template->GetCapsuleRadius(), Height=Value.Template->GetCapsuleHeight();
		const auto Rotation=Value.Template->GetCFrame().Rotation;
        CFrame Pose;
        { Measure Timing{Totals.PlacementNanoseconds}; Code = Placement(Value, *Record, Pose, Radius, Height, Rotation); }
        if (Code != EmbodimentStatus::Ok) { Deny(Value, Code); return; }
        std::shared_ptr<KinematicCharacter> Body;
		auto FailCandidate=[&](EmbodimentStatus FailureCode) {
			if (!DisposeCandidate(Value)) return;
			if (!Stopped && !Value.Removed && Value.View.Epoch==Epoch && Value.View.State==EmbodimentState::Preparing)
				Deny(Value,FailureCode);
		};
        try {
            Measure Timing{Totals.AssemblyNanoseconds};
            std::istringstream Input(Bytes);
            auto Clone = InstanceSerialization::DeserializeClone(InstanceSerialization::InstanceFormat::Json, Input);
            Body = std::dynamic_pointer_cast<KinematicCharacter>(Clone.Instance);
			Value.Candidate=Body;
            if (!Clone.Ok || !Body || !Body->GetRootPart()) {
                if (Clone.Instance) Clone.Instance->Destroy();
                Deny(Value, EmbodimentStatus::CloneFailed); return;
            }
            Body->SetArchivable(false);
			if (Body->GetCapsuleRadius()!=Radius) Body->SetCapsuleRadius(Radius);
			if (Body->GetCapsuleHeight()!=Height) Body->SetCapsuleHeight(Height);
            Body->SetCFrame(Pose);
            Body->ApplyRuntimeControllerFacts(glm::vec3(0), {0, 1, 0}, true);
            Body->SetParent(Value.World);
			// Attachment dispatches ordinary hierarchy callbacks. They can cancel,
			// remove the individual, close the owner, or alter the provisional body.
			// None may be overwritten by this earlier preparation's completion.
			const auto Current = Runtime.Get(Value.View.Handle);
			if (Stopped || Value.Removed || Value.View.Epoch != Epoch || Value.View.State != EmbodimentState::Preparing) {
				(void)DisposeCandidate(Value);
				return;
			}
			if (!Current || Current->Revision != Record->Revision || Current->Value.Character.Slot ||
				Current->Value.Character.Generation) {
				FailCandidate(Current?EmbodimentStatus::RevisionConflict:EmbodimentStatus::RecordRemoved); return;
			}
			if (!Alive(Body) || Body->GetDataModel() != Model || !Alive(Value.World) || Body->ParentReference.lock() != Value.World) {
				FailCandidate(EmbodimentStatus::CharacterLost); return;
			}
			if (Body->GetCapsuleRadius()!=Radius || Body->GetCapsuleHeight()!=Height ||
				Value.Template->GetCapsuleRadius()!=Radius || Value.Template->GetCapsuleHeight()!=Height) {
				FailCandidate(EmbodimentStatus::UnsupportedTemplate); return;
			}
			CFrame ConfirmedPose;
			{ Measure Timing{Totals.PlacementNanoseconds}; Code=Placement(Value,*Current,ConfirmedPose,Radius,Height,Rotation,Body); }
			if (Code!=EmbodimentStatus::Ok || !Body->GetCFrame().FuzzyEq(Pose) || !ConfirmedPose.FuzzyEq(Pose)) {
				FailCandidate(Code==EmbodimentStatus::Ok?EmbodimentStatus::PlacementBlocked:Code); return;
			}
            const auto Id = Body->GetObjectId();
            auto Updated = Record->Value;
            Updated.Position = {Pose.Position.x, Pose.Position.y, Pose.Position.z};
            Updated.Character = {Id.Slot, Id.Generation};
            const auto Mutation = Runtime.Update(Record->Handle, Record->Revision, Updated);
            if (Mutation.Code != Status::Ok) {
				FailCandidate(EmbodimentStatus::RevisionConflict); return;
            }
            Value.View.RecordRevision = Mutation.Revision;
            Value.View.CharacterId = Id; Value.View.Character = std::move(Body);
			Value.Candidate.reset();
            Value.View.State = EmbodimentState::Embodied; Value.View.Code = EmbodimentStatus::Ok;
            Value.Template.reset(); Value.ChangedAt = Time;
            Finished(Value);
            ++Totals.Promotions; ++Generation;
        } catch (...) {
			FailCandidate(EmbodimentStatus::CloneFailed);
        }
    }
    bool BodyValid(const Entry &Value) const {
        const auto &Body = Value.View.Character;
        return Alive(Body) && Body->GetObjectId() == Value.View.CharacterId && Body->GetDataModel() == Model &&
            Alive(Value.World) && Body->ParentReference.lock() == Value.World;
    }
    EmbodimentView Snapshot(const Entry &Value) const {
        auto Result = Value.View;
        const auto Record = Runtime.Get(Result.Handle);
        if (!Record) {
            Result.Code = EmbodimentStatus::RecordRemoved;
            Result.Character.reset(); Result.CharacterId = {};
        } else {
            Result.RecordRevision = Record->Revision;
            if (Result.Character && !BodyValid(Value)) {
                Result.Code = EmbodimentStatus::CharacterLost;
                Result.Character.reset(); Result.CharacterId = {};
            }
        }
        return Result;
    }
    void Sync(Entry &Value, bool Clear) {
        Measure Timing{Totals.SynchronizationNanoseconds};
        auto Record = Runtime.Get(Value.View.Handle);
        if (!Record) return;
        auto Updated = Record->Value;
        if (Updated.Character != CharacterAssociation{Value.View.CharacterId.Slot, Value.View.CharacterId.Generation}) return;
        if (BodyValid(Value)) {
            const auto Position = Value.View.Character->GetPosition();
            Updated.Position = {Position.x, Position.y, Position.z};
        }
        if (Clear) Updated.Character = {};
        if (Updated == Record->Value) { Value.View.RecordRevision = Record->Revision; return; }
        const auto Mutation = Runtime.Update(Record->Handle, Record->Revision, Updated);
        if (Mutation.Code == Status::Ok) Value.View.RecordRevision = Mutation.Revision;
    }
    void Demote(Entry &Value) {
		if (!DisposeCandidate(Value)) throw std::runtime_error("[Population:Embodiment] Candidate cleanup pending");
        if (Value.View.Character) {
            // Capture accepted pose first, but retain the association until
            // native destruction succeeds (spatial ownership may deny it).
            Sync(Value, false);
            if (const auto Record = Runtime.Get(Value.View.Handle); Record &&
                Record->Value.Character == CharacterAssociation{Value.View.CharacterId.Slot, Value.View.CharacterId.Generation} &&
                Record->Revision == std::numeric_limits<std::uint64_t>::max() && !Runtime.GetDiagnostics().Stopped)
                throw std::runtime_error("[Population:Embodiment] Record revision cannot admit retirement");
            {
                Measure Timing{Totals.DestructionNanoseconds};
                if (Alive(Value.View.Character)) {
                    Value.View.Character->ApplyRuntimeControllerFacts(glm::vec3(0), {0, 1, 0}, false);
                    Value.View.Character->Destroy();
                }
            }
            Sync(Value, true);
            Value.View.Character.reset(); Value.View.CharacterId = {};
            ++Totals.Demotions;
        }
        Value.Template.reset(); Value.World.reset();
        Value.View.State = EmbodimentState::Abstract; Value.ChangedAt = Time; ++Generation;
        Finished(Value);
    }
};

EmbodimentManager::EmbodimentManager(PopulationRuntime &Runtime, std::shared_ptr<DataModel> Model, EmbodimentConfiguration Limits)
    : State(std::make_unique<Implementation>(Runtime, std::move(Model), Limits)) {}
EmbodimentManager::~EmbodimentManager() {
    // Normal owner retirement must drain Retire before destruction. The bounded
    // capacity fallback prevents orphan bodies when exceptional shutdown skips it.
    for (auto &[Epoch, Entry] : State->Entries) { (void)Epoch; try { State->Demote(Entry); } catch (...) {} }
}
EmbodimentView EmbodimentManager::Inspect(PopulationHandle Handle) const {
    AssertAuthoritativeMutation("[Population:Embodiment] Inspection");
    if (const auto *Entry = State->Find(Handle)) return State->Snapshot(*Entry);
    auto Record = State->Runtime.Get(Handle);
    if (!Record) return Failure(Handle, EmbodimentStatus::StaleHandle);
    EmbodimentView View; View.Handle = Handle; View.RecordRevision = Record->Revision; return View;
}
bool EmbodimentManager::IsPhysicalAuthority(PopulationHandle Handle) const {
    AssertAuthoritativeMutation("[Population:Embodiment] Authority inspection");
    const auto *Entry = State->Find(Handle);
    return Entry && (Entry->View.State == EmbodimentState::Preparing || Entry->View.State == EmbodimentState::Embodied ||
        Entry->View.State == EmbodimentState::Retiring);
}
EmbodimentView EmbodimentManager::RequestPromotion(PopulationHandle Handle, std::uint64_t ExpectedRevision,
    std::shared_ptr<KinematicCharacter> Template, std::shared_ptr<WorldRoot> World) {
    AssertAuthoritativeMutation("[Population:Embodiment] Promotion request");
    if (State->Stopped) return Failure(Handle, EmbodimentStatus::Stopped);
    const auto Record = State->Runtime.Get(Handle);
    if (!Record) return Failure(Handle, EmbodimentStatus::StaleHandle);
    if (Record->Revision != ExpectedRevision) return Failure(Handle, EmbodimentStatus::RevisionConflict);
    if (Record->Value.Character.Slot || Record->Value.Character.Generation) return Failure(Handle, EmbodimentStatus::AlreadyEmbodied);
    if (!Alive(Template) || !Alive(World) || Template->GetDataModel() != State->Model || World->GetDataModel() != State->Model)
        return Failure(Handle, EmbodimentStatus::InvalidArgument);
    MovementIntent PreviousIntent;
    bool Pinned = false;
    std::uint64_t PreviousEpoch = 0;
    if (auto *Previous = State->Find(Handle)) {
        if (IsPhysicalAuthority(Handle)) { auto Result = Previous->View; Result.Code = EmbodimentStatus::Busy; return Result; }
        if (Previous->HasTransition && State->Time - Previous->ChangedAt < State->Limits.MinimumResidenceSeconds) {
            auto Result = Previous->View; Result.Code = EmbodimentStatus::Cooldown; return Result;
        }
        PreviousIntent = Previous->View.Intent; Pinned = Previous->View.Pinned;
        PreviousEpoch = Previous->View.Epoch;
    }
    if ((!PreviousEpoch && State->Entries.size() >= State->Limits.MaximumEntries) || State->NextEpoch == std::numeric_limits<std::uint64_t>::max())
        return Failure(Handle, EmbodimentStatus::Capacity);
    const auto Epoch = State->NextEpoch++;
    Implementation::Entry Entry;
    Entry.View.Handle = Handle; Entry.View.Epoch = Epoch; Entry.View.RecordRevision = Record->Revision;
    Entry.View.State = EmbodimentState::Preparing; Entry.View.Intent = PreviousIntent; Entry.View.Pinned = Pinned;
    Entry.View.RequestedAt = State->Time;
    Entry.Template = std::move(Template); Entry.World = std::move(World); Entry.ChangedAt = State->Time;
    try {
        auto &Admitted = State->Admit(std::move(Entry), PreviousEpoch);
        ++State->Generation;
        return Admitted.View;
    } catch (const std::bad_alloc &) { return Failure(Handle, EmbodimentStatus::Capacity); }
}
EmbodimentView EmbodimentManager::RequestDemotion(PopulationHandle Handle, std::uint64_t ExpectedEpoch, bool Forced) {
    AssertAuthoritativeMutation("[Population:Embodiment] Demotion request");
    if (State->Stopped) return Failure(Handle, EmbodimentStatus::Stopped);
    auto *Entry = State->Find(Handle);
    if (!Entry || Entry->View.Epoch != ExpectedEpoch) { ++State->Totals.StaleOperations; return Failure(Handle, EmbodimentStatus::StaleEpoch); }
    auto Result = State->Snapshot(*Entry);
    if (Entry->View.State == EmbodimentState::Retiring) return Result;
    if (!Forced && Entry->View.Pinned) { Result.Code = EmbodimentStatus::Pinned; return Result; }
    if (!Forced && State->Time - Entry->ChangedAt < State->Limits.MinimumResidenceSeconds) {
        Result.Code = EmbodimentStatus::Cooldown; return Result;
    }
    if (Entry->View.State != EmbodimentState::Retiring) Entry->View.RequestedAt = State->Time;
    Entry->View.State = EmbodimentState::Retiring;
    if (Forced) Entry->View.Intent = {};
    Entry->View.Code = EmbodimentStatus::Ok;
    ++State->Generation; return State->Snapshot(*Entry);
}
EmbodimentView EmbodimentManager::Cancel(PopulationHandle Handle, std::uint64_t ExpectedEpoch) {
    AssertAuthoritativeMutation("[Population:Embodiment] Cancellation");
    auto *Entry = State->Find(Handle);
    if (!Entry || Entry->View.Epoch != ExpectedEpoch) return Failure(Handle, EmbodimentStatus::StaleEpoch);
    if (Entry->View.State != EmbodimentState::Preparing && Entry->View.State != EmbodimentState::Retiring) {
        auto Result = State->Snapshot(*Entry); Result.Code = EmbodimentStatus::Busy; return Result;
    }
    Entry->View.Intent = {};
    return RequestDemotion(Handle, ExpectedEpoch, true);
}
void EmbodimentManager::ForgetRemoved(PopulationHandle Handle) {
    AssertAuthoritativeMutation("[Population:Embodiment] Removal");
    if (auto *Entry = State->Find(Handle)) {
        Entry->Removed = true; Entry->View.State = EmbodimentState::Retiring;
        Entry->View.RequestedAt = State->Time;
        Entry->View.Code = EmbodimentStatus::RecordRemoved; Entry->View.Intent = {}; ++State->Generation;
    }
}
EmbodimentStatus EmbodimentManager::SetIntent(PopulationHandle Handle, std::uint64_t ExpectedEpoch, const MovementIntent &Intent) {
    AssertAuthoritativeMutation("[Population:Embodiment] Intent update");
    if (State->Stopped) return EmbodimentStatus::Stopped;
    if (!Finite(Intent.Vector) || !std::isfinite(Intent.Speed) || Intent.Speed < 0 || Intent.Speed > 128 ||
        !std::isfinite(Intent.ArrivalRadius) || Intent.ArrivalRadius < 0 || Intent.ArrivalRadius > 64 ||
        (Intent.Kind != MovementIntentKind::Stop && Intent.Kind != MovementIntentKind::Direction && Intent.Kind != MovementIntentKind::Destination))
        return EmbodimentStatus::InvalidArgument;
    auto *Entry = State->Find(Handle);
    if (!Entry && ExpectedEpoch == 0) {
        const auto Record = State->Runtime.Get(Handle);
        if (!Record) return EmbodimentStatus::StaleHandle;
        if (State->Entries.size() >= State->Limits.MaximumEntries || State->NextEpoch == std::numeric_limits<std::uint64_t>::max())
            return EmbodimentStatus::Capacity;
        Implementation::Entry NewEntry;
        NewEntry.View.Handle = Handle; NewEntry.View.Epoch = State->NextEpoch++; NewEntry.View.RecordRevision = Record->Revision;
        NewEntry.ChangedAt = State->Time;
        try { Entry = &State->Admit(std::move(NewEntry)); ++State->Generation; }
        catch (const std::bad_alloc &) { return EmbodimentStatus::Capacity; }
    } else if (!Entry || Entry->View.Epoch != ExpectedEpoch) { ++State->Totals.StaleOperations; return EmbodimentStatus::StaleEpoch; }
    if (Entry->View.State == EmbodimentState::Retiring) return EmbodimentStatus::Busy;
    if (Entry->View.IntentRevision == std::numeric_limits<std::uint64_t>::max()) return EmbodimentStatus::Capacity;
    Entry->View.Intent = Intent;
    ++Entry->View.IntentRevision;
    return EmbodimentStatus::Ok;
}
EmbodimentStatus EmbodimentManager::SetPinned(PopulationHandle Handle, std::uint64_t ExpectedEpoch, bool Pinned) {
    AssertAuthoritativeMutation("[Population:Embodiment] Pin update");
    if (State->Stopped) return EmbodimentStatus::Stopped;
    auto *Entry = State->Find(Handle);
    if (!Entry || Entry->View.Epoch != ExpectedEpoch) return EmbodimentStatus::StaleEpoch;
    Entry->View.Pinned = Pinned; return EmbodimentStatus::Ok;
}
EmbodimentBatch EmbodimentManager::ReadActive(std::uint64_t Generation, std::uint64_t AfterEpoch, std::uint32_t Limit) const {
    AssertAuthoritativeMutation("[Population:Embodiment] Active query");
    EmbodimentBatch Result; Result.Generation = State->Generation;
    if (Limit == 0 || Limit > 256 || (Generation == 0 && AfterEpoch != 0)) { Result.Code = EmbodimentStatus::InvalidArgument; return Result; }
    if (Generation && Generation != State->Generation) { Result.Code = EmbodimentStatus::StaleEpoch; return Result; }
    auto Current = State->Entries.upper_bound(AfterEpoch);
    std::uint32_t Visits = 0;
    while (Current != State->Entries.end() && Visits++ < Limit) {
        Result.NextEpoch = Current->first;
        Result.Entries.push_back(State->Snapshot(Current->second));
        ++Current;
    }
    Result.Scanned = std::min(Visits, Limit);
    Result.Complete = Current == State->Entries.end();
    return Result;
}
EmbodimentServiceResult EmbodimentManager::Service(const EmbodimentBudget &Budget, double DeltaSeconds, bool Paused) {
    EmbodimentServiceResult Result;
    const auto Started = Clock::now();
    if (Paused && !State->Stopped) return Result;
    if (GetCurrentExecutionDomain() != ExecutionDomain::Main) return Result;
    if (std::isfinite(DeltaSeconds) && DeltaSeconds >= 0 && DeltaSeconds <= 86400) State->Time += DeltaSeconds;
    const auto Count = State->Entries.size();
    const auto MaximumVisits = std::min<std::uint32_t>(Budget.MaximumVisits, 4096);
    const auto MaximumTransitions = std::min<std::uint32_t>(Budget.MaximumTransitions, 256);
    while (Result.Visits < MaximumVisits && Result.Visits < Count && !State->Entries.empty()) {
        if (Budget.MaximumNanoseconds == 0 || static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Started).count()) >= Budget.MaximumNanoseconds) break;
        auto Current = State->Entries.upper_bound(State->ServiceCursor);
        if (Current == State->Entries.end()) Current = State->Entries.begin();
        State->ServiceCursor = Current->first; ++Result.Visits;
        auto &Entry = Current->second;
        if (State->Stopped || Entry.Removed || !State->Runtime.Get(Entry.View.Handle)) {
            if (Entry.View.State != EmbodimentState::Retiring) Entry.View.RequestedAt = State->Time;
            Entry.Removed = true; Entry.View.State = EmbodimentState::Retiring; Entry.View.Intent = {};
            Entry.View.Pinned = false;
        } else if (Entry.View.State == EmbodimentState::Embodied && !State->BodyValid(Entry)) {
            Entry.View.RequestedAt = State->Time;
            Entry.View.Code = EmbodimentStatus::CharacterLost; Entry.View.State = EmbodimentState::Retiring; Entry.View.Intent = {};
        }
        if (Entry.View.State == EmbodimentState::Embodied) State->Sync(Entry, false);
        else if ((Entry.View.State == EmbodimentState::Preparing || Entry.View.State == EmbodimentState::Retiring) && Result.Transitions < MaximumTransitions) {
            ++Result.Transitions;
            if (Entry.View.State == EmbodimentState::Preparing) {
                try { State->Promote(Entry); } catch (...) { State->Deny(Entry, EmbodimentStatus::CloneFailed); }
            } else {
                try { State->Demote(Entry); }
                catch (...) { Entry.View.Code = EmbodimentStatus::Busy; Result.Deferred = true; }
            }
        }
        if (Entry.View.State == EmbodimentState::Preparing || Entry.View.State == EmbodimentState::Retiring) Result.Deferred = true;
        if (Entry.View.State != EmbodimentState::Preparing && Entry.View.State != EmbodimentState::Embodied && Entry.View.State != EmbodimentState::Retiring &&
            (Entry.Removed || (Entry.View.State == EmbodimentState::Abstract && Entry.View.Intent.Kind == MovementIntentKind::Stop && !Entry.View.Pinned &&
                State->Time - Entry.ChangedAt >= State->Limits.MinimumResidenceSeconds))) {
            State->Handles.erase(Key(Entry.View.Handle)); State->Entries.erase(Current); ++State->Generation;
        }
    }
    Result.Deferred = Result.Deferred || Result.Visits < Count;
    Result.Nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Started).count();
    State->Totals.ServiceVisits += Result.Visits; State->Totals.ServiceNanoseconds += Result.Nanoseconds;
    State->Totals.MaximumServiceNanoseconds = std::max(State->Totals.MaximumServiceNanoseconds, Result.Nanoseconds);
    return Result;
}
EmbodimentDiagnostics EmbodimentManager::GetDiagnostics() const {
    AssertAuthoritativeMutation("[Population:Embodiment] Diagnostics");
    auto Result = State->Totals; Result.Entries = State->Entries.size(); Result.Physical = State->Physical();
    for (const auto &[Epoch, Entry] : State->Entries) {
        (void)Epoch;
        Result.Preparing += Entry.View.State == EmbodimentState::Preparing;
        Result.Retiring += Entry.View.State == EmbodimentState::Retiring;
        if (Entry.View.State == EmbodimentState::Preparing || Entry.View.State == EmbodimentState::Retiring)
            Result.PendingOldestSeconds = std::max(Result.PendingOldestSeconds, State->Time - Entry.View.RequestedAt);
    }
    // Explicit conservative container/node attribution; Character graph ownership
    // is reported separately by the engine object/physics attribution.
    Result.OwnedCapacityBytes = sizeof(Implementation) + State->Entries.size() *
        (sizeof(Implementation::Entry) + sizeof(HandleKey) + sizeof(std::uint64_t) * 2 + sizeof(void *) * 8);
    Result.MetadataBytes = Result.OwnedCapacityBytes;
    return Result;
}
void EmbodimentManager::Shutdown() {
    AssertAuthoritativeMutation("[Population:Embodiment] Shutdown");
    if (!State->Stopped) { State->Stopped = true; ++State->Generation; }
}
EmbodimentServiceResult EmbodimentManager::Retire(const EmbodimentBudget &Budget) {
    Shutdown(); return Service(Budget);
}
}
