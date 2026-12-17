#pragma once

#include "gargantuan/classes/Tween.hpp"
#include "gargantuan/services/generated/TweenService.hpp"

#include <array>
#include <functional>
#include <utility>
#include <map>
#include <set>
#include <string_view>

namespace gargantuan {
	class DataModel;
	class ScriptEngine;

	class TweenService : public Instance {
		I_TweenService;
	};

	// There is one lazy scheduler per ScriptEngine. The service itself owns no
	// playback state, and a Tween value cannot retain a DataModel or Script.
	class TweenRuntime : public std::enable_shared_from_this<TweenRuntime> {
	  public:
		static constexpr std::size_t MaximumGoals = 16;
		static constexpr std::size_t MaximumPlaybacks = 1024;
		static constexpr std::size_t MaximumLifecycleChecks = 8;

		explicit TweenRuntime(ScriptEngine &Engine) : Engine(Engine) {}
		Tween::Pointer Create(lua_State *L, const std::shared_ptr<Instance> &Target, const TweenInfo &Info, int GoalsIndex);
		void Step(float DeltaTime);
		void Shutdown();
		bool HasPropertyClaim(ObjectId Target, std::string_view Group) const;
        // Native reactive value tracks share this simulation phase and clock.
        // Only runnable tracks are registered; callbacks never receive authority.
        std::uint64_t ScheduleValueAnimation(std::function<bool(float)> Sample);
        void CancelValueAnimation(std::uint64_t Id);
        std::size_t GetValueAnimationCount() const { return ValueAnimations.size(); }
        std::uint64_t GetValueAnimationSamples() const { return ValueAnimationSamples; }
        static std::pair<float, bool> SampleValueTween(const TweenInfo &Info, double Elapsed);
        static void ValidateInterpolatedValue(const std::any &Value);

	  private:
		friend class Tween;
		using PlaybackState = Enums::PlaybackState;
		using PropertyKey = std::pair<ObjectId, std::string_view>;

		struct Completion {
			Tween::Pointer Value;
			PlaybackState State;
		};

		ScriptEngine &Engine;
		std::map<std::uint64_t, Tween::Pointer> Active;
		std::set<std::uint64_t> Runnable;
		std::map<PropertyKey, std::uint64_t> PropertyOwners;
		struct TargetRecord {
			std::set<std::uint64_t> Sequences;
			SignalConnection::Pointer Destroying;
		};
		std::map<ObjectId, TargetRecord> Targets;
		std::array<Completion, MaximumPlaybacks> Pending{};
		std::size_t PendingHead = 0;
		std::size_t PendingCount = 0;
		std::uint64_t LastSequence = 0;
		ObjectId MaintenanceCursor{};
		bool Stepping = false;
		bool Stopped = false;
        std::map<std::uint64_t, std::function<bool(float)>> ValueAnimations;
        std::uint64_t LastValueAnimation = 0;
        std::uint64_t ValueAnimationSamples = 0;

		[[nodiscard]] std::shared_ptr<Instance> ResolveTarget(ObjectId Target) const;
		[[nodiscard]] bool IsOwnerLive(const Tween &Value) const;
		void Play(Tween &Value);
		void Reauthorize(Tween &Value, const ScriptSecurityContext &Context);
		void Finish(Tween &Value, PlaybackState State, bool Notify = true);
		void Update(Tween &Value, float DeltaTime);
		void DispatchCompletions();
		void RetireTarget(ObjectId Target);
	};
}
