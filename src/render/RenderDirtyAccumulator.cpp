// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/render/RenderDirtyAccumulator.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>

namespace gargantuan {
	namespace {
		using ProfileClock = std::chrono::steady_clock;

		constexpr auto SaturatedBytes = std::numeric_limits<std::size_t>::max();

		std::size_t AddBytes(std::size_t Total, std::size_t Added) noexcept {
			return Added > SaturatedBytes - Total ? SaturatedBytes : Total + Added;
		}

		std::uint64_t ProfileNanoseconds(ProfileClock::duration Duration) {
			return static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(Duration).count()
			);
		}
	}

	RenderDirtyAccumulator::RenderDirtyAccumulator(RenderDirtyLimits LimitsValue) : Limits(LimitsValue) {
		if (Limits.MaximumScopes == 0 || Limits.MaximumConsumers == 0 || Limits.MaximumDistinctObjects == 0 ||
			Limits.MaximumDeformableBytes == 0 || Limits.MaximumUiBytes == 0 ||
			Limits.MaximumPublicationBytes == 0 || Limits.MaximumDiagnostics == 0)
			throw std::invalid_argument("Render dirty limits must be nonzero");
	}

	RenderDirtyAccumulator &RenderDirtyAccumulator::Get() {
		static RenderDirtyAccumulator Accumulator;
		return Accumulator;
	}

	RenderUpdateDomain RenderDirtyAccumulator::Classify(const ChangePayload &Payload) {
		if (const auto *Created = std::get_if<ObjectCreatedChange>(&Payload)) {
			if (Created->ClassName == "Lighting" || Created->ClassName == "Sky" ||
				Created->ClassName == "PointLight" || Created->ClassName == "SpotLight" || Created->ClassName == "ReflectionProbe")
				return RenderUpdateDomain::Environment | RenderUpdateDomain::Hierarchy;
			return RenderUpdateDomain::Transform | RenderUpdateDomain::Material | RenderUpdateDomain::Visibility |
				RenderUpdateDomain::Geometry | RenderUpdateDomain::Hierarchy;
		}
		if (std::holds_alternative<ObjectDestroyedChange>(Payload))
			return RenderUpdateDomain::Visibility | RenderUpdateDomain::Hierarchy | RenderUpdateDomain::Environment;
		if (std::holds_alternative<ObjectReparentedChange>(Payload))
			return RenderUpdateDomain::Visibility | RenderUpdateDomain::Hierarchy | RenderUpdateDomain::Environment;
		const auto *Property = std::get_if<PropertyUpdatedChange>(&Payload);
		if (!Property) return RenderUpdateDomain::None;
		if (Property->PropertyName == "CFrame" || Property->PropertyName == "Size" ||
			Property->PropertyName == "JointPath")
			return RenderUpdateDomain::Transform;
		if (Property->PropertyName == "Color" || Property->PropertyName == "Transparency" ||
			Property->PropertyName == "CastShadow")
			return RenderUpdateDomain::Material;
		if (Property->PropertyName == "Shape" || Property->PropertyName == "Mesh") return RenderUpdateDomain::Geometry;
		if (Property->PropertyName == "Material") return RenderUpdateDomain::Material;
		if (Property->PropertyName == "Destroyed" || Property->PropertyName == "Visible")
			return RenderUpdateDomain::Visibility;
		if (Property->PropertyName == "Ambient" || Property->PropertyName == "SunColor" ||
			Property->PropertyName == "Brightness" || Property->PropertyName == "ClockTime" ||
			Property->PropertyName == "ExposureCompensation" || Property->PropertyName == "EnvironmentColor" ||
			Property->PropertyName == "EnvironmentRotation" || Property->PropertyName == "IblIntensity" ||
			Property->PropertyName == "ToneMapping" ||
			Property->PropertyName.starts_with("Bloom") || Property->PropertyName.starts_with("ColorSaturation") ||
			Property->PropertyName == "ColorContrast" || Property->PropertyName == "ColorBalance" ||
			Property->PropertyName.starts_with("AutoExposure") || Property->PropertyName.starts_with("Atmosphere") ||
			Property->PropertyName.starts_with("HeightFog") || Property->PropertyName.starts_with("AmbientOcclusion") ||
			Property->PropertyName.starts_with("ContactShadow") ||
			Property->PropertyName.starts_with("Probe") || Property->PropertyName.starts_with("Shadow") ||
			Property->PropertyName == "FogEnabled" || Property->PropertyName == "FogColor" ||
			Property->PropertyName == "FogStart" || Property->PropertyName == "FogEnd" ||
			Property->PropertyName == "FogSkyEnabled" || Property->PropertyName == "FogHorizonAngle" ||
			Property->PropertyName == "Enabled" || Property->PropertyName.starts_with("Skybox") ||
			Property->PropertyName == "LightEnabled" || Property->PropertyName == "LightColor" ||
			Property->PropertyName == "LightIntensity" || Property->PropertyName == "LightRange" ||
			Property->PropertyName == "LightCFrame" || Property->PropertyName == "LightConeAngles" ||
			Property->PropertyName == "LightShadows" || Property->PropertyName == "LightShadowPriority")
			return RenderUpdateDomain::Environment;
		return RenderUpdateDomain::None;
	}

	std::uint64_t RenderDirtyAccumulator::AdvanceVersion(ScopeState &State) noexcept {
		if (State.NextVersion == std::numeric_limits<std::uint64_t>::max()) {
			MarkFailure(State, "Render dirty version exhausted; a full resync is required");
			return State.NextVersion;
		}
		return State.NextVersion++;
	}

	void RenderDirtyAccumulator::MarkFailure(ScopeState &State, std::string Diagnostic) noexcept {
		// An earlier loss may already be captured or acknowledged by a faster
		// reader. Even when the diagnostics are full, each loss needs a version.
		State.FullResyncVersion = State.NextVersion;
		if (State.NextVersion != std::numeric_limits<std::uint64_t>::max()) ++State.NextVersion;
		if (State.Diagnostics.size() >= Limits.MaximumDiagnostics) return;
		try { State.Diagnostics.push_back(std::move(Diagnostic)); }
		catch (...) { MarkGlobalFailureLocked(); }
	}

	void RenderDirtyAccumulator::MarkGlobalFailureLocked() noexcept {
		GlobalFailureVersion = NextGlobalVersion;
		if (NextGlobalVersion != std::numeric_limits<std::uint64_t>::max()) ++NextGlobalVersion;
	}

	void RenderDirtyAccumulator::MarkGlobalFailure() noexcept {
		try {
			std::scoped_lock Lock(Mutex);
			MarkGlobalFailureLocked();
		} catch (...) {}
	}

	void RenderDirtyAccumulator::RecordChange(
		ObjectId Scope,
		ObjectId Object,
		const ChangePayload &Payload
	) noexcept {
		const bool Profile = ProfilingEnabled.load(std::memory_order_relaxed);
		const auto ClassificationStart = Profile ? ProfileClock::now() : ProfileClock::time_point{};
		const auto Domains = Classify(Payload);
		if (Profile) {
			ProfileClassificationCalls.fetch_add(1, std::memory_order_relaxed);
			ProfileClassificationNanoseconds.fetch_add(
				ProfileNanoseconds(ProfileClock::now() - ClassificationStart), std::memory_order_relaxed
			);
		}
		if (Domains == RenderUpdateDomain::None) return;
		const auto AccumulationStart = Profile ? ProfileClock::now() : ProfileClock::time_point{};
		Mark(Scope, Object, Domains);
		if (Profile) {
			ProfileAccumulationCalls.fetch_add(1, std::memory_order_relaxed);
			ProfileAccumulationNanoseconds.fetch_add(
				ProfileNanoseconds(ProfileClock::now() - AccumulationStart), std::memory_order_relaxed
			);
		}
	}

	void RenderDirtyAccumulator::RecordBatch(
		ObjectId Scope,
		std::span<const std::pair<ObjectId, ChangePayload>> Changes
	) noexcept {
		if (Changes.empty()) return;
		const auto Object = Changes.front().first;
		for (const auto &[Candidate, Payload] : Changes) {
			(void)Payload;
			if (Candidate != Object) {
				for (const auto &[RecordObject, RecordPayload] : Changes)
					RecordChange(Scope, RecordObject, RecordPayload);
				return;
			}
		}
		const bool Profile = ProfilingEnabled.load(std::memory_order_relaxed);
		const auto ClassificationStart = Profile ? ProfileClock::now() : ProfileClock::time_point{};
		auto Domains = RenderUpdateDomain::None;
		for (const auto &[RecordObject, Payload] : Changes) {
			(void)RecordObject;
			Domains = Domains | Classify(Payload);
		}
		if (Profile) {
			ProfileClassificationCalls.fetch_add(Changes.size(), std::memory_order_relaxed);
			ProfileClassificationNanoseconds.fetch_add(
				ProfileNanoseconds(ProfileClock::now() - ClassificationStart), std::memory_order_relaxed);
		}
		if (Domains == RenderUpdateDomain::None) return;
		const auto AccumulationStart = Profile ? ProfileClock::now() : ProfileClock::time_point{};
		Mark(Scope, Object, Domains);
		if (Profile) {
			ProfileAccumulationCalls.fetch_add(1, std::memory_order_relaxed);
			ProfileAccumulationNanoseconds.fetch_add(
				ProfileNanoseconds(ProfileClock::now() - AccumulationStart), std::memory_order_relaxed);
		}
	}

	void RenderDirtyAccumulator::Mark(
		ObjectId Scope,
		ObjectId Object,
		RenderUpdateDomain Domains,
		std::size_t EstimatedDeformableBytes
	) noexcept {
		if (!Scope.IsValid() || !Object.IsValid() || Domains == RenderUpdateDomain::None) return;
		try {
			std::scoped_lock Lock(Mutex);
			auto FoundScope = Scopes.find(Scope);
			if (FoundScope == Scopes.end()) {
				if (Scopes.size() >= Limits.MaximumScopes) {
					MarkGlobalFailureLocked();
					return;
				}
				FoundScope = Scopes.emplace(Scope, ScopeState{}).first;
			}
			auto &State = FoundScope->second;
			auto Found = State.Entries.find(Object);
			if (Found == State.Entries.end()) {
				if (State.Entries.size() >= Limits.MaximumDistinctObjects) {
					MarkFailure(State, "Render dirty distinct-object limit exceeded; partial publication was suppressed");
					return;
				}
				Found = State.Entries.emplace(Object, Entry{}).first;
			}
			auto &EntryValue = Found->second;
			EntryValue.Domains = EntryValue.Domains | Domains;
			if (HasRenderUpdateDomain(Domains, RenderUpdateDomain::DeformableVertices)) {
				// A saturated sum has lost information. Stay conservative until
				// acknowledgement recomputes the sum of the retained entries.
				if (State.EstimatedDeformableBytes != SaturatedBytes) {
					State.EstimatedDeformableBytes = AddBytes(
						State.EstimatedDeformableBytes - EntryValue.EstimatedDeformableBytes, EstimatedDeformableBytes);
				}
				EntryValue.EstimatedDeformableBytes = EstimatedDeformableBytes;
			}
			EntryValue.Version = AdvanceVersion(State);
			if (State.EstimatedDeformableBytes > Limits.MaximumDeformableBytes || State.EstimatedDeformableBytes == SaturatedBytes)
				MarkFailure(State, "Render dirty deformable-byte limit exceeded; partial publication was suppressed");
		} catch (...) { MarkGlobalFailure(); }
	}

	void RenderDirtyAccumulator::MarkUi(ObjectId Scope, std::size_t EstimatedUiBytes) noexcept {
		if (!Scope.IsValid()) return;
		try {
			std::scoped_lock Lock(Mutex);
			auto Found = Scopes.find(Scope);
			if (Found == Scopes.end()) {
				if (Scopes.size() >= Limits.MaximumScopes) {
					MarkGlobalFailureLocked();
					return;
				}
				Found = Scopes.emplace(Scope, ScopeState{}).first;
			}
			auto &State = Found->second;
			State.EstimatedUiBytes = EstimatedUiBytes;
			State.UiVersion = AdvanceVersion(State);
			if (EstimatedUiBytes > Limits.MaximumUiBytes)
				MarkFailure(State, "Render dirty UI-byte limit exceeded; partial publication was suppressed");
		} catch (...) { MarkGlobalFailure(); }
	}

	void RenderDirtyAccumulator::RequestFullResync(ObjectId Scope, std::string Diagnostic) noexcept {
		if (!Scope.IsValid()) return;
		try {
			std::scoped_lock Lock(Mutex);
			auto Found = Scopes.find(Scope);
			if (Found == Scopes.end()) {
				if (Scopes.size() >= Limits.MaximumScopes) {
					MarkGlobalFailureLocked();
					return;
				}
				Found = Scopes.emplace(Scope, ScopeState{}).first;
			}
			MarkFailure(Found->second, std::move(Diagnostic));
		} catch (...) { MarkGlobalFailure(); }
	}

	RenderDirtyConsumerId RenderDirtyAccumulator::CreateConsumer() {
		auto Result = NextConsumer.load(std::memory_order_relaxed);
		for (;;) {
			if (Result == InvalidRenderDirtyConsumerId || Result == std::numeric_limits<RenderDirtyConsumerId>::max())
				throw std::overflow_error("Render dirty consumer identity exhausted");
			if (NextConsumer.compare_exchange_weak(Result, Result + 1, std::memory_order_relaxed)) break;
		}
		std::scoped_lock Lock(Mutex);
		if (ConsumerGlobalVersions.size() >= Limits.MaximumConsumers)
			throw std::length_error("Render dirty consumer limit exceeded");
		ConsumerGlobalVersions.emplace(Result, 0);
		return Result;
	}

	void RenderDirtyAccumulator::ReleaseConsumer(RenderDirtyConsumerId Consumer, ObjectId Scope) {
		if (Consumer == InvalidRenderDirtyConsumerId) return;
		std::scoped_lock Lock(Mutex);
		if (!Scope.IsValid()) ConsumerGlobalVersions.erase(Consumer);
		for (auto Position = Scopes.begin(); Position != Scopes.end();) {
			if (Scope.IsValid() && Position->first != Scope) {
				++Position;
				continue;
			}
			Position->second.ConsumerVersions.erase(Consumer);
			if (Position->second.ConsumerVersions.empty()) Position = Scopes.erase(Position);
			else ++Position;
		}
	}

	void RenderDirtyAccumulator::ReleaseScope(ObjectId Scope) {
		std::scoped_lock Lock(Mutex);
		Scopes.erase(Scope);
	}

	RenderDirtyBatch RenderDirtyAccumulator::Capture(ObjectId Scope, RenderDirtyConsumerId Consumer) {
		if (!Scope.IsValid()) throw std::invalid_argument("Render dirty capture requires a valid scope");
		if (Consumer == InvalidRenderDirtyConsumerId)
			throw std::invalid_argument("Render dirty capture requires a valid consumer");
		std::scoped_lock Lock(Mutex);
		const auto GlobalConsumer = ConsumerGlobalVersions.find(Consumer);
		if (GlobalConsumer == ConsumerGlobalVersions.end())
			throw std::invalid_argument("Render dirty capture consumer is not registered");
		auto Found = Scopes.find(Scope);
		if (Found == Scopes.end()) {
			if (Scopes.size() >= Limits.MaximumScopes) {
				MarkGlobalFailureLocked();
				RenderDirtyBatch Batch{
					.Scope = Scope,
					.Consumer = Consumer,
					.GlobalCaptureVersion = GlobalFailureVersion,
					.FullResyncRequired = true,
				};
				Batch.Diagnostics.emplace_back("Render dirty scope limit exceeded; a full resync is required");
				return Batch;
			}
			Found = Scopes.emplace(Scope, ScopeState{}).first;
		}
		auto &State = Found->second;
		auto Reader = State.ConsumerVersions.find(Consumer);
		if (Reader == State.ConsumerVersions.end()) {
			if (NextSubscription == std::numeric_limits<std::uint64_t>::max())
				throw std::overflow_error("Render dirty subscription identity exhausted");
			Reader = State.ConsumerVersions.emplace(Consumer, Acknowledgement{
				.Global = GlobalConsumer->second, .Subscription = NextSubscription++
			}).first;
		}
		const auto &Acknowledged = Reader->second;
		RenderDirtyBatch Batch{
			.Scope = Scope,
			.Consumer = Consumer,
			.GlobalCaptureVersion = GlobalFailureVersion,
			.FullResyncRequired = GlobalFailureVersion > Acknowledged.Global ||
				GlobalFailureVersion == std::numeric_limits<std::uint64_t>::max(),
			.Subscription = Acknowledged.Subscription,
		};
		// The saturated version can no longer identify distinct writes. Never
		// acknowledge it as a usable incremental base.
		Batch.CaptureVersion = State.NextVersion - 1;
		const auto ConsumerVersion = Acknowledged.Local;
		Batch.FullResyncRequired = Batch.FullResyncRequired || State.FullResyncVersion > ConsumerVersion;
		Batch.UiDirty = State.UiVersion > ConsumerVersion;
		Batch.EstimatedDeformableBytes = State.EstimatedDeformableBytes;
		Batch.EstimatedUiBytes = State.EstimatedUiBytes;
		Batch.Diagnostics = State.Diagnostics;
		// Retained objects can all belong to a slower reader. Every newer
		// entry needs a distinct version until the counter saturates.
		auto Capacity = State.Entries.size();
		if (State.NextVersion != std::numeric_limits<std::uint64_t>::max()) {
			if (ConsumerVersion >= Batch.CaptureVersion) return Batch;
			const auto NewVersions = Batch.CaptureVersion - ConsumerVersion;
			if (NewVersions < Capacity) Capacity = static_cast<std::size_t>(NewVersions);
		}
		Batch.Records.reserve(Capacity);
		for (const auto &[Object, EntryValue] : State.Entries)
			if (EntryValue.Version > ConsumerVersion)
				Batch.Records.push_back({Object, EntryValue.Domains, EntryValue.EstimatedDeformableBytes, EntryValue.Version});
		std::ranges::sort(Batch.Records, {}, &RenderDirtyRecord::Object);
		return Batch;
	}

	void RenderDirtyAccumulator::Acknowledge(const RenderDirtyBatch &Batch) {
		if (!Batch.Scope.IsValid() || Batch.Consumer == InvalidRenderDirtyConsumerId)
			throw std::invalid_argument("Render dirty acknowledgement requires a valid scope and consumer");
		std::scoped_lock Lock(Mutex);
		auto GlobalConsumer = ConsumerGlobalVersions.find(Batch.Consumer);
		if (GlobalConsumer == ConsumerGlobalVersions.end()) return;
		// Even a scope rejected at capacity can complete a full publication.
		// This initial watermark never advances another live subscription.
		if (Batch.Subscription == 0) {
			if (Batch.FullResyncRequired)
				GlobalConsumer->second = std::max(GlobalConsumer->second, Batch.GlobalCaptureVersion);
			return;
		}
		auto Found = Scopes.find(Batch.Scope);
		if (Found == Scopes.end()) return;
		auto &State = Found->second;
		auto Consumer = State.ConsumerVersions.find(Batch.Consumer);
		if (Consumer == State.ConsumerVersions.end() || Consumer->second.Subscription != Batch.Subscription) return;
		GlobalConsumer->second = std::max(GlobalConsumer->second, Batch.GlobalCaptureVersion);
		// A global failure affects every world. This publication only rebuilt
		// the world identified by the batch, even for a shared consumer.
		auto &Acknowledged = Consumer->second;
		Acknowledged.Local = std::max(Acknowledged.Local, Batch.CaptureVersion);
		Acknowledged.Global = std::max(Acknowledged.Global, Batch.GlobalCaptureVersion);
		std::uint64_t MinimumAcknowledged = std::numeric_limits<std::uint64_t>::max();
		auto DetailThrough = MinimumAcknowledged;
		for (const auto &[ConsumerId, Version] : State.ConsumerVersions) {
			(void)ConsumerId;
			MinimumAcknowledged = std::min(MinimumAcknowledged, Version.Local);
			if (Version.Local >= State.FullResyncVersion && Version.Global >= GlobalFailureVersion)
				DetailThrough = std::min(DetailThrough, Version.Local);
		}
		// Readers awaiting a rebuild cannot use individual deltas. Keep
		// their recovery obligation, but let recovered readers reclaim detail.
		// Until any reader catches up, retain the ordinary retry boundary.
		if (DetailThrough == std::numeric_limits<std::uint64_t>::max()) DetailThrough = MinimumAcknowledged;
		// A new mark can only move its record forward. A reader stuck at
		// the same version cannot make more entries eligible for removal.
		if (DetailThrough > State.PrunedThrough || State.EstimatedDeformableBytes == SaturatedBytes) {
			std::size_t RetainedBytes = 0;
			for (auto EntryPosition = State.Entries.begin(); EntryPosition != State.Entries.end();) {
				if (EntryPosition->second.Version > DetailThrough) {
					RetainedBytes = AddBytes(RetainedBytes, EntryPosition->second.EstimatedDeformableBytes);
					++EntryPosition;
					continue;
				}
				// A slow reader might already have a repair in flight. Its
				// receipt can cover the original loss but miss a later edit that
				// the recovered readers now release. Require coverage of the
				// last discarded edit, leaving separately retained UI usable.
				if (EntryPosition->second.Version > MinimumAcknowledged)
					State.FullResyncVersion = std::max(State.FullResyncVersion, EntryPosition->second.Version);
				EntryPosition = State.Entries.erase(EntryPosition);
			}
			State.EstimatedDeformableBytes = RetainedBytes;
			State.PrunedThrough = std::max(State.PrunedThrough, DetailThrough);
		}
		if (State.UiVersion != 0 && State.UiVersion <= MinimumAcknowledged) {
			State.UiVersion = 0;
			State.EstimatedUiBytes = 0;
		}
		if (State.FullResyncVersion != 0 && State.FullResyncVersion <= MinimumAcknowledged) {
			State.FullResyncVersion = 0;
			State.Diagnostics.clear();
		}
	}

	void RenderDirtyAccumulator::Clear() {
		std::scoped_lock Lock(Mutex);
		Scopes.clear();
		// Never recycle receipt identities or global versions. A caller can
		// still return a batch captured before Clear().
		GlobalFailureVersion = 0;
		for (auto &[Consumer, Version] : ConsumerGlobalVersions) {
			(void)Consumer;
			Version = 0;
		}
	}

	std::size_t RenderDirtyAccumulator::GetPendingObjectCount(ObjectId Scope) const {
		std::scoped_lock Lock(Mutex);
		const auto Found = Scopes.find(Scope);
		return Found == Scopes.end() ? 0 : Found->second.Entries.size();
	}

	void RenderDirtyAccumulator::ResetProfile() {
		ProfileClassificationCalls.store(0, std::memory_order_relaxed);
		ProfileAccumulationCalls.store(0, std::memory_order_relaxed);
		ProfileClassificationNanoseconds.store(0, std::memory_order_relaxed);
		ProfileAccumulationNanoseconds.store(0, std::memory_order_relaxed);
	}

	RenderDirtyProfile RenderDirtyAccumulator::GetProfile() const {
		return {
			ProfileClassificationCalls.load(std::memory_order_relaxed),
			ProfileAccumulationCalls.load(std::memory_order_relaxed),
			ProfileClassificationNanoseconds.load(std::memory_order_relaxed),
			ProfileAccumulationNanoseconds.load(std::memory_order_relaxed),
		};
	}
}
