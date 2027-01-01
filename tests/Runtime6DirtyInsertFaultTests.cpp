// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <algorithm>
#include <any>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <variant>

namespace gargantuan {
	struct WorldRootTestAccess {
		static void Track(WorldRoot &World, const std::shared_ptr<BasePart> &Target) { World.TrackPart(Target); }
		static bool Untracked(const WorldRoot &World, ObjectId Id) {
			return !World.TrackedParts.contains(Id) && !World.PhysicsConnections.contains(Id) &&
				World.TrackedMeshPartCount == 0 && World.DirtyBodies.empty();
		}
		static bool Registered(const WorldRoot &World, ObjectId Id, std::size_t Count, std::size_t Meshes) {
			return World.TrackedParts.contains(Id) && World.PhysicsConnections.at(Id).size() == Count &&
				World.TrackedMeshPartCount == Meshes;
		}
		static bool FullPartScanNeeded(const WorldRoot &World) { return World.FullPartScanNeeded; }
		static std::size_t DirtyCount(const WorldRoot &World) { return World.DirtyBodies.size(); }
		static void ClearPendingDirtyHint(WorldRoot &World) {
			World.DirtyBodies.clear();
		}
		static SignalConnection::Pointer PropertyConnection(const WorldRoot &World, ObjectId Object, std::size_t Index) {
			auto Found = World.PhysicsConnections.find(Object);
			return Found == World.PhysicsConnections.end() || Found->second.size() <= Index ? nullptr : Found->second[Index];
		}
		static std::optional<PhysicsBodyState> State(const WorldRoot &World, ObjectId Object) {
			auto Found = World.PartBodies.find(Object);
			return Found == World.PartBodies.end() ? std::nullopt : World.Physics.GetBodyState(Found->second);
		}
	};
}

namespace {
	thread_local long long FailAllocation = -1;
	void *Allocate(std::size_t Bytes, std::size_t Alignment) {
		if (FailAllocation == 0) throw std::bad_alloc();
		if (FailAllocation > 0) --FailAllocation;
		Alignment = std::max(Alignment, alignof(void *));
		if (Bytes > std::numeric_limits<std::size_t>::max() - Alignment - sizeof(void *)) throw std::bad_alloc();
		void *Raw = std::malloc(Bytes + Alignment + sizeof(void *));
		if (!Raw) throw std::bad_alloc();
		const auto Start = reinterpret_cast<std::uintptr_t>(Raw) + sizeof(void *);
		const auto Address = (Start + Alignment - 1) & ~(static_cast<std::uintptr_t>(Alignment) - 1);
		auto Result = reinterpret_cast<void **>(Address);
		Result[-1] = Raw;
		return Result;
	}
	void Free(void *Value) noexcept { if (Value) std::free(static_cast<void **>(Value)[-1]); }
}

void *operator new(std::size_t Bytes) { return Allocate(Bytes, alignof(std::max_align_t)); }
void *operator new[](std::size_t Bytes) { return Allocate(Bytes, alignof(std::max_align_t)); }
void *operator new(std::size_t Bytes, std::align_val_t Align) { return Allocate(Bytes, static_cast<std::size_t>(Align)); }
void *operator new[](std::size_t Bytes, std::align_val_t Align) { return Allocate(Bytes, static_cast<std::size_t>(Align)); }
void *operator new(std::size_t Bytes, const std::nothrow_t &) noexcept { try { return ::operator new(Bytes); } catch (...) { return nullptr; } }
void *operator new[](std::size_t Bytes, const std::nothrow_t &) noexcept { try { return ::operator new[](Bytes); } catch (...) { return nullptr; } }
void *operator new(std::size_t Bytes, std::align_val_t Align, const std::nothrow_t &) noexcept { try { return ::operator new(Bytes, Align); } catch (...) { return nullptr; } }
void *operator new[](std::size_t Bytes, std::align_val_t Align, const std::nothrow_t &) noexcept { try { return ::operator new[](Bytes, Align); } catch (...) { return nullptr; } }
void operator delete(void *Value) noexcept { Free(Value); }
void operator delete[](void *Value) noexcept { Free(Value); }
void operator delete(void *Value, std::size_t) noexcept { Free(Value); }
void operator delete[](void *Value, std::size_t) noexcept { Free(Value); }
void operator delete(void *Value, std::align_val_t) noexcept { Free(Value); }
void operator delete[](void *Value, std::align_val_t) noexcept { Free(Value); }
void operator delete(void *Value, std::size_t, std::align_val_t) noexcept { Free(Value); }
void operator delete[](void *Value, std::size_t, std::align_val_t) noexcept { Free(Value); }
void operator delete(void *Value, const std::nothrow_t &) noexcept { Free(Value); }
void operator delete[](void *Value, const std::nothrow_t &) noexcept { Free(Value); }
void operator delete(void *Value, std::align_val_t, const std::nothrow_t &) noexcept { Free(Value); }
void operator delete[](void *Value, std::align_val_t, const std::nothrow_t &) noexcept { Free(Value); }

namespace {
	template <class PartType>
	void CheckListenerRegistration(std::size_t ExpectedCount, std::size_t ExpectedMeshes) {
		using namespace gargantuan;
		// Inject only around listener setup, after identity allocation and before backend body creation.
		for (long long Index = 0; Index < 512; ++Index) {
			WorldRoot World;
			const std::shared_ptr<BasePart> Target = std::make_shared<PartType>();
			const auto Id = Target->GetObjectId();
			const auto Size = Target->GetPropertyChangedSignal("Size");
			const auto External = Size->Connect([](std::monostate) {});
			bool Failed = false;
			FailAllocation = Index;
			try { WorldRootTestAccess::Track(World, Target); }
			catch (const std::bad_alloc &) { Failed = true; }
			FailAllocation = -1;

			if (Failed) {
				if (!WorldRootTestAccess::Untracked(World, Id))
					throw std::runtime_error("partial listener registration blocked readmission");
				for (const auto &[Name, Signal] : Target->PropertyChangedSignals) {
					if (Signal->Connections.size() != (Name == "Size" ? 1u : 0u))
						throw std::runtime_error("failed registration left a callback behind");
				}
				if (!External->Connected || Size->Connections.size() != 1 || Size->Connections.front() != External)
					throw std::runtime_error("failed registration disturbed another listener");
				WorldRootTestAccess::Track(World, Target);
			}
			if (!WorldRootTestAccess::Registered(World, Id, ExpectedCount, ExpectedMeshes))
				throw std::runtime_error("registration failed to install the full listener set");
			Size->Fire(std::monostate{});
			if (WorldRootTestAccess::DirtyCount(World) != 1 || Size->Connections.size() != 2)
				throw std::runtime_error("recovered listener did not queue exactly one update");
			if (!Failed) {
				std::size_t Position = 0;
				const auto CheckListener = [&](const char *Name) {
					WorldRootTestAccess::ClearPendingDirtyHint(World);
					const auto Source = Target->GetPropertyChangedSignal(Name);
					if (Source->Connections.empty() ||
						Source->Connections.back() != WorldRootTestAccess::PropertyConnection(World, Id, Position++))
						throw std::runtime_error("missing or misordered physics listener");
					Source->BaseSignal::Fire(std::any{42});
					if (WorldRootTestAccess::DirtyCount(World)) throw std::runtime_error("mistyped event accepted");
					Source->Fire(std::monostate{});
					if (WorldRootTestAccess::DirtyCount(World) != 1) throw std::runtime_error("property event lost");
				};
				for (const auto *Name : {"CFrame", "Size", "Anchored", "Kinematic", "CanCollide", "CanTouch",
					"CollisionGroup", "CollisionMask", "LinearDamping", "AngularDamping", "GravityScale", "SleepEnabled",
					"MovingBodyCCD", "Friction", "Restitution"})
					CheckListener(Name);
				if (ExpectedMeshes) {
					CheckListener("Mesh");
					CheckListener("CollisionMode");
				} else CheckListener("Shape");
				if (Index == 0) throw std::runtime_error("allocation fault injection was inactive");
				std::cout << "[Runtime6:PhysicsListeners] Connections=" << ExpectedCount
				          << " FailurePoints=" << Index << '\n';
				return;
			}
		}
		throw std::runtime_error("listener allocation sweep did not reach success");
	}
}

int main() {
	using namespace gargantuan;
	try {
		BootstrapNativeRuntimeSchema();
		CheckListenerRegistration<Part>(16, 0);
		CheckListenerRegistration<MeshPart>(17, 1);
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		if (!World) throw std::runtime_error("Workspace unavailable");
		World->SetGravity(0.0f);
		auto PartValue = std::make_shared<Part>();
		PartValue->SetAnchored(true);
		PartValue->SetCanCollide(false);
		PartValue->SetCanTouch(false);
		PartValue->SetCFrame(CFrame(0.0f, 5.0f, 0.0f));
		PartValue->SetParent(World);
		const auto Object = PartValue->GetObjectId();
		const auto Connection = WorldRootTestAccess::PropertyConnection(*World, Object, 0);
		const auto SizeConnection = WorldRootTestAccess::PropertyConnection(*World, Object, 1);
		const auto Initial = WorldRootTestAccess::State(*World, Object);
		if (!Connection || !SizeConnection || !Initial || Initial->Description.Transform.Position.x != 0.0f)
			throw std::runtime_error("initial anchored body or physics listeners unavailable");
		PartValue->SetCFrame(CFrame(3.0f, 5.0f, 0.0f));
		if (WorldRootTestAccess::DirtyCount(*World) != 1)
			throw std::runtime_error("authored CFrame did not queue first dirty body update");
		// Test-only fault injection models a consumed derived hint just before a new first mark.
		// The authored Part state stays authoritative and must survive insertion failure.
		WorldRootTestAccess::ClearPendingDirtyHint(*World);
		bool Threw = false;
		FailAllocation = 0;
		try { Connection->Callback(std::monostate{}); }
		catch (const std::bad_alloc &) { Threw = true; }
		FailAllocation = -1;
		if (!Threw || !WorldRootTestAccess::FullPartScanNeeded(*World) ||
			WorldRootTestAccess::DirtyCount(*World) != 0)
			throw std::runtime_error("failed first dirty insertion did not retain conservative scan");
		World->StepPhysics(0.0, std::nullopt);
		const auto State = WorldRootTestAccess::State(*World, Object);
		if (!State || State->Description.Transform.Position.x != 3.0f ||
			WorldRootTestAccess::FullPartScanNeeded(*World) ||
			WorldRootTestAccess::DirtyCount(*World) != 0)
			throw std::runtime_error("conservative scan lost the committed authored CFrame");
		PartValue->SetCFrame(CFrame(4.0f, 5.0f, 0.0f));
		World->StepPhysics(0.0, std::nullopt);
		const auto Recovered = WorldRootTestAccess::State(*World, Object);
		if (!Recovered || Recovered->Description.Transform.Position.x != 4.0f ||
			WorldRootTestAccess::DirtyCount(*World) != 0)
			throw std::runtime_error("ordinary dirty insertion did not resume after allocation recovery");

		PartValue->SetSize({6.0f, 2.0f, 3.0f});
		if (WorldRootTestAccess::DirtyCount(*World) != 1)
			throw std::runtime_error("authored Size did not queue a body update");
		WorldRootTestAccess::ClearPendingDirtyHint(*World);
		Threw = false;
		FailAllocation = 0;
		try { SizeConnection->Callback(std::monostate{}); }
		catch (const std::bad_alloc &) { Threw = true; }
		FailAllocation = -1;
		if (!Threw || !WorldRootTestAccess::FullPartScanNeeded(*World))
			throw std::runtime_error("failed generic Part insertion did not request a conservative scan");
		World->StepPhysics(0.0, std::nullopt);
		const auto SizeState = WorldRootTestAccess::State(*World, Object);
		if (!SizeState || SizeState->Description.Shape.Size.x != 6.0f ||
			WorldRootTestAccess::FullPartScanNeeded(*World))
			throw std::runtime_error("conservative scan lost the committed authored Size");
		const auto OldCallback = Connection->Callback;
		PartValue->SetParent(nullptr);
		OldCallback(std::monostate{});
		SizeConnection->Callback(std::monostate{});
		if (Connection->Connected || SizeConnection->Connected || !WorldRootTestAccess::Untracked(*World, Object))
			throw std::runtime_error("removed Part kept an active physics listener");

		const auto Region = std::make_shared<SpatialRegion>();
		Region->SetParent(World);
		PartValue->SetParent(Region);
		const auto Regional = WorldRootTestAccess::PropertyConnection(*Region, Object, 0);
		if (!Regional || !Regional->Connected || !WorldRootTestAccess::Untracked(*World, Object))
			throw std::runtime_error("Part was not isolated to its new physics world");
		Region->StepPhysics(0.0, std::nullopt);
		PartValue->SetCFrame(CFrame(7.0f, 5.0f, 0.0f));
		if (WorldRootTestAccess::DirtyCount(*Region) != 1 || WorldRootTestAccess::DirtyCount(*World))
			throw std::runtime_error("authored edit did not reach only the live physics world");

		PartValue->SetParent(World);
		Regional->Callback(std::monostate{});
		if (Regional->Connected || !WorldRootTestAccess::Untracked(*Region, Object))
			throw std::runtime_error("previous physics world received a stale edit");
		World->StepPhysics(0.0, std::nullopt);
		OldCallback(std::monostate{});
		SizeConnection->Callback(std::monostate{});
		if (Connection->Connected || SizeConnection->Connected || WorldRootTestAccess::DirtyCount(*World))
			throw std::runtime_error("stale listener dirtied a replacement registration");
		const auto Current = WorldRootTestAccess::PropertyConnection(*World, Object, 0);
		if (!Current || !Current->Connected) throw std::runtime_error("missing replacement listener");
		auto Replacement = WorldRootTestAccess::PropertyConnection(*World, Object, 1);
		if (!Replacement || !Replacement->Connected) throw std::runtime_error("missing size listener");
		const auto Copied = Replacement->Callback;
		Replacement.reset();
		std::weak_ptr<WorldRoot> Retired = World;
		Game->Destroy();
		World.reset();
		Game.reset();
		if (!Retired.expired() || Current->Connected) throw std::runtime_error("listener retained its world");
		Current->Callback(std::monostate{});
		Copied(std::monostate{});
		std::cout << "[Runtime6:PhysicsDirtyInsertFault] PASS\n";
		return 0;
	} catch (const std::exception &Failure) {
		FailAllocation = -1;
		std::cerr << "[Runtime6:PhysicsDirtyInsertFault] " << Failure.what() << '\n';
		return 1;
	}
}
