// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "BlockGridWorldState.hpp"
#include "terrain/ScenePersistence.hpp"
#include "terrain/SourceResidency.hpp"
#include "terrain/TerrainMutation.hpp"
#include <algorithm>
#include <stdexcept>

namespace gargantuan {
    void WorldRoot::RestoreAuthoringSource(std::shared_ptr<terrain::RegionSource> Source) {
        AssertAuthoritativeMutation("RestoreAuthoringSource");
        const auto Owner = GetOwnedTerrain();
        if (!Owner || !Owner->Field || Owner->Source || TerrainRuntimeValue || !Source ||
            Source->GetDefinition().Kind != terrain::RegionSourceKind::Authored ||
            Source->GetDefinition().Grid != Owner->Field->GetGrid() || Owner->Field->GetStats().MaterializedPages)
            throw std::invalid_argument("[Terrain:Source] Expected a detached empty authoring projection");
        Owner->Source = std::move(Source);
    }
    namespace {
        terrain::SourceResidency::IssuerCheck SourceIssuer(const WorldRoot &World) {
            const std::weak_ptr<DataModel> Realm = World.GetDataModel();
            return [Realm](SpatialResidencyAudience Issuer) {
                const auto World = Realm.lock();
                const auto Script = std::dynamic_pointer_cast<gargantuan::Script>(ObjectRegistry::Get().Lookup(Issuer.Owner));
                return World && Script && Script->IsCurrentExecution(Issuer.Epoch) &&
                    SpatialRegion::FindAttachedWorld(*Script) == World;
            };
        }
    }
    void WorldRoot::BindTerrainSource(const std::shared_ptr<PersistenceRuntime> &Persistence) {
        TerrainPersistenceRuntime = Persistence;
        const auto Owner = GetOwnedTerrain();
        if (!Owner || !Owner->Source || TerrainSourceValue) return;
        if (TerrainMode != RuntimeMode::Offline || !TerrainRuntimeValue)
            throw std::runtime_error("[Terrain:Source] This foundation admits authoritative offline sources only");
        if (Owner->Source->GetDefinition().MaterialContract != TerrainRuntimeValue->GetMaterialContract().ToString())
            throw std::runtime_error("[Terrain:Source] The saved material contract differs from this world");
        auto Durable = Owner->SourcePersistence;
        if (Durable && !Durable->UsesRuntime(Persistence))
            throw std::runtime_error("[Terrain:Source] A bound source cannot move between world storage lifetimes");
        if (!Durable) Durable = terrain::SourceDurability::Start(Owner->Source, Persistence);
        if (!Durable) throw std::runtime_error("[Terrain:Source] Durable world storage or unique source-slot ownership is unavailable");
        auto Residency = std::make_unique<terrain::SourceResidency>(Owner->Source, Durable,
            *Owner->Field, *TerrainRuntimeValue, SourceIssuer(*this));
        TerrainRuntimeValue->BindLogicalSource(Owner->Source);
        Owner->SourcePersistence = std::move(Durable);
        TerrainSourceValue = std::move(Residency);
        Owner->SourcePersistence->Activate();
    }

    std::string WorldRoot::ConfigureTerrainSource(const Terrain &Owner, const terrain::SourceConfiguration &Configuration) {
        const auto Target = GetOwnedTerrain();
        if (!Target || Target.get() != &Owner || TerrainMode != RuntimeMode::Offline || !HasTerrainRuntime() ||
            TerrainSourceValue || Target->Source || TerrainRuntimeValue->GetEditResourceInfo().PendingEdits || SteppingPhysics)
            return "[Terrain:Source] Configure once on a live idle authoritative offline Terrain";
        if (Configuration.Kind == terrain::RegionSourceKind::Procedural && Target->Field->GetStats().MaterializedPages)
            return "[Terrain:Source] A procedural baseline requires an empty initial Field";
        terrain::TerrainManifest Baseline;
        terrain::TerrainArtifactReader Reader;
        if (Configuration.Kind == terrain::RegionSourceKind::Authored) {
            const auto Project = ProjectId::New();
            auto Capture = terrain::CaptureTerrain(*Target->Field, Project, terrain::GetTerrainDatasetId(Project));
            if (!Capture) return "[Terrain:Source] Could not capture the complete authored baseline";
            const auto *Root = terrain::FindTerrainArtifact(Capture->Artifacts,
                {terrain::TerrainArtifactPurpose::Manifest, Capture->ManifestDigest});
            auto Manifest = terrain::DecodeTerrainManifest(*Root->Bytes, Project, terrain::GetTerrainDatasetId(Project));
            if (!Manifest) return "[Terrain:Source] Could not bind the authored baseline";
            Baseline = std::move(*Manifest);
            auto Artifacts = std::make_shared<const std::vector<terrain::TerrainArtifact>>(std::move(Capture->Artifacts));
            Reader = [Artifacts](const terrain::TerrainArtifactId &Id, std::size_t Max) {
                return terrain::ReadCapturedTerrainArtifact(*Artifacts, Id, Max);
            };
        }
        auto Source = terrain::RegionSource::Create({Configuration.Kind, Target->Field->GetGrid(), Configuration.Slot,
            Configuration.Version, Configuration.Seed, Configuration.Configuration,
            TerrainRuntimeValue->GetMaterialContract().ToString()}, std::move(Baseline), std::move(Reader));
        if (!Source) return "[Terrain:Source] Invalid or over-budget source definition";
        (*Source)->SetAutomaticDemand(Configuration.AutomaticDemand);
        auto Durable = terrain::SourceDurability::Start(*Source, TerrainPersistenceRuntime.lock());
        if (!Durable) return "[Terrain:Source] Durable world storage or unique source-slot ownership is unavailable";
        auto Residency = std::make_unique<terrain::SourceResidency>(*Source, Durable,
            *Target->Field, *TerrainRuntimeValue, SourceIssuer(*this));
        Target->Source = std::move(*Source);
        Target->SourcePersistence = std::move(Durable);
        TerrainRuntimeValue->BindLogicalSource(Target->Source);
        TerrainSourceValue = std::move(Residency);
        Target->SourcePersistence->Activate();
        return {};
    }
    std::string WorldRoot::ConfigureTerrainVisualSource(const Terrain&Owner,const terrain::ExteriorHeightDefinition&Configuration){
        const auto Target=GetOwnedTerrain();
        if(!Target||Target.get()!=&Owner||TerrainMode!=RuntimeMode::Offline||!HasTerrainRuntime()||!Target->Source||!TerrainSourceValue||
            TerrainRuntimeValue->GetEditResourceInfo().PendingEdits||SteppingPhysics)
            return "[Terrain:VisualSource] A live idle authoritative source Terrain is required";
        const auto Bound=Target->Source->ConfigureExteriorHeight(Configuration);
        return Bound?std::string{}:"[Terrain:VisualSource] Invalid, changed or over-budget exterior descriptor";
    }
    void WorldRoot::UpdateTerrainSourceDemand() {
        if (!TerrainSourceValue) return;
        std::vector<SpatialDestinationBounds> Areas;
        CollectSpatialCollisionDemand(Areas);
        const auto Owner = GetOwnedTerrain();
        const float Spacing = static_cast<float>(Owner->Source->GetDefinition().Grid.GetSpacing());
        for (const auto &Box : TerrainRuntimeValue->GetSourceEditBounds())
            Areas.push_back({glm::vec3(Box.Min.X, Box.Min.Y, Box.Min.Z) * Spacing,
                glm::vec3(Box.MaxExclusive.X - 1, Box.MaxExclusive.Y - 1, Box.MaxExclusive.Z - 1) * Spacing});
        if (Owner->Source->HasAutomaticDemand()) {
            const auto Characters = GetTerrainCharacterDemand();
            Areas.insert(Areas.end(), Characters.begin(), Characters.end());
        }
        static_cast<void>(TerrainSourceValue->SetDemand(Areas));
        TerrainSourceValue->Step();
    }
    bool WorldRoot::HasTerrainSourceCoverage(const SpatialDestinationBounds &Bounds) const {
        const auto Owner = GetOwnedTerrain();
        return !Owner || !Owner->Source || (TerrainSourceValue && TerrainSourceValue->Covers(Bounds));
    }
    bool WorldRoot::IsTerrainSimulationCovered() const {
        if (!TerrainSourceValue) {
            const auto Owner = GetOwnedTerrain();
            return !Owner || !Owner->Source;
        }
        for (const auto &Area : GetTerrainCharacterDemand()) if (!TerrainSourceValue->Covers(Area)) return false;
        for (const auto &[Id, Weak] : TrackedParts) {
            static_cast<void>(Id);
            // Unlike bounded Character moves, the rigid step can apply queued
            // impulses and constraints after this check. Until its actual swept
            // motion contributes native demand, do not certify a clamped guess
            // or simulate these bodies through unresolved source contents.
            if (const auto Part = Weak.lock(); Part && !Part->GetAnchored() && !Part->GetDestroyed()) return false;
        }
        // Other moving native providers retain their own readiness contract.
        // Until bounded source demand is implemented for soft/deformable bodies,
        // source worlds with such bodies fail closed rather than simulate air.
        return SoftBodies.empty() && (!BlockGridState || BlockGridState->Assemblies.empty());
    }
    std::vector<SpatialDestinationBounds> WorldRoot::GetTerrainCharacterDemand() const {
        std::vector<SpatialDestinationBounds> Result;
        const auto Realm = GetDataModel();
        const auto Service = Realm ? std::dynamic_pointer_cast<Players>(Realm->FindFirstChildOfClass("Players", false)) : nullptr;
        if (!Service) return Result;
        for (const auto &Player : Service->GetPlayers()) {
            const auto Character = std::dynamic_pointer_cast<KinematicCharacter>(Player->GetCharacter().value_or(nullptr));
            if (!Character || Character->GetDestroyed() || Character->IsDestroying()) continue;
            std::shared_ptr<WorldRoot> Routed;
            if (!Character->ResolveMotionWorld(Routed) || (Routed ? Routed.get() != this : !dynamic_cast<const Workspace *>(this))) continue;
            const auto Position = Character->GetCFrame().Position;
            const auto Owner = GetOwnedTerrain();
            const auto Spacing = Owner && Owner->Source ? static_cast<float>(Owner->Source->GetDefinition().Grid.GetSpacing()) : 1.f;
            // Bound the shipped walking sweep in lattice units, including its
            // step/probe clearance. A fixed world-space padding over-demands
            // the half-metre lattice before a stationary actor can initialize.
            const auto Extent = glm::vec3(Character->GetCapsuleRadius(), Character->GetCapsuleHeight() * .5f,
                Character->GetCapsuleRadius()) + glm::vec3(2.f * Spacing + 1.5f);
            auto Ahead = Character->GetVelocity();
            const auto Length = glm::length(Ahead);
            if (Length > 0.f) Ahead *= std::min(Length, std::min(8.f, 2.f * Spacing)) / Length;
            Result.push_back({glm::min(Position, Position + Ahead) - Extent, glm::max(Position, Position + Ahead) + Extent});
        }
        return Result;
    }
}
