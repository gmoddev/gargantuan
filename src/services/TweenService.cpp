#include "gargantuan/services/TweenService.hpp"
#include "gargantuan/reactive/ReactiveRuntime.hpp"
#include "../scripting/LuauTableStorage.hpp"

#include "gargantuan/classes/Script.hpp"
#include "gargantuan/datatypes/CFrame.hpp"
#include "gargantuan/datatypes/Color3.hpp"
#include "gargantuan/datatypes/UDim2.hpp"
#include "gargantuan/datatypes/Vector2.hpp"
#include "gargantuan/gui/PlayerGuiScope.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ApplicationPresentation.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/scripting/ScriptEngine.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace gargantuan {
	namespace {
		void RequireAccess(const ScriptSecurityContext &Context) {
			if (GetCurrentExecutionDomain() != ExecutionDomain::Main ||
				!Context.HasCapability(ScriptCapability::ReadDataModel) ||
				!Context.HasCapability(ScriptCapability::MutateDataModel))
				throw std::runtime_error("[Tween:Playback] Tweening requires Main and gameplay read/write capabilities");
		}

		void ValidateValue(const InstanceProperty &Property, const std::any &Value) {
			if (!Property.IsValueValid(Value))
				throw std::invalid_argument("[Tween:Property] A value fails the property's validation");
            TweenRuntime::ValidateInterpolatedValue(Value);
        }
        void ValidateNativeValue(const std::any &Value) {
            const auto Wire = EncodeNativeWireValue(Value);
            if (!Wire) throw std::invalid_argument("[Tween:Value] Unsupported native value");
            ValidateProtocolWireValue(*Wire);
			if (const auto *Transform = std::any_cast<CFrame>(&Value)) {
				const auto &Rotation = Transform->Rotation;
				const auto Product = glm::transpose(Rotation) * Rotation;
				for (int Column = 0; Column < 3; ++Column)
					for (int Row = 0; Row < 3; ++Row)
						if (std::abs(Product[Column][Row] - (Column == Row ? 1.0f : 0.0f)) > 0.001f)
							throw std::invalid_argument("[Tween:Property] CFrame rotation must be orthonormal");
				if (std::abs(glm::determinant(Rotation) - 1.0f) > 0.001f)
					throw std::invalid_argument("[Tween:Property] CFrame rotation must preserve orientation");
			}
		}

		void RequireTargetAuthority(const Instance &Target, const ScriptSecurityContext &Context) {
			if (Context.Domain != ScriptExecutionDomain::Client) return;
			if (GetInstanceServicePolicy(Target) == SchemaServicePolicy::Replicated || IsStarterGuiTemplate(Target))
				throw std::invalid_argument("[Tween:Property] The target is server-authoritative");
			if (const auto Gui = FindPlayerGuiScope(Target); Gui && !IsLocalPlayerGui(*Gui))
				throw std::invalid_argument("[Tween:Property] The target belongs to another PlayerGui");
		}

		const InstanceProperty &RequireProperty(Instance &Target, const std::string &Name,
			const ScriptSecurityContext &Context) {
			auto *Property = Target.FindProperty(Name);
			if (!Property || !Property->Tweenable || !Property->Read || !Property->Write || !Property->FromStack ||
				Property->ReadPermission != Enums::Permission::None || Property->WritePermission != Enums::Permission::None ||
				!Property->CanRead(Context) || !Property->CanWrite(Context))
				throw std::invalid_argument("[Tween:Property] Goal must name an accessible read/write property");
			return *Property;
		}

		const InstanceProperty &RequireCachedProperty(const Tween::Goal &Goal,
			const ScriptSecurityContext &Context) {
			const auto &Property = *Goal.Descriptor;
			if (!Property.CanRead(Context) || !Property.CanWrite(Context))
				throw std::invalid_argument("[Tween:Property] Current context cannot access the property");
			return Property;
		}

		struct Sample {
			float Alpha;
			bool Complete;
		};

		Sample SampleTween(const TweenInfo &Info, double Elapsed) {
			const double Time = Info.Time;
			const double SinceDelay = Elapsed - Info.DelayTime;
			const double LegsPerCycle = Info.Reverses ? 2.0 : 1.0;
			const double CycleTime = Time * LegsPerCycle;
			if (Time == 0.0 || (Info.RepeatCount >= 0 &&
				SinceDelay >= CycleTime * (static_cast<double>(Info.RepeatCount) + 1)))
				return {Info.Reverses ? 0.0f : 1.0f, true};
			const double CyclePosition = std::fmod(SinceDelay, CycleTime);
			if (CyclePosition == 0.0 && SinceDelay > 0.0)
				return {Info.Reverses ? 0.0f : 1.0f, false};
			const bool Reverse = Info.Reverses && CyclePosition >= Time;
			const float Progress = static_cast<float>(Reverse ? (CyclePosition - Time) / Time : CyclePosition / Time);
			const float Alpha = EasingCurves::CalculateAlpha(Progress, Info.EasingStyle, Info.EasingDirection);
			return {Reverse ? 1.0f - Alpha : Alpha, false};
		}
	}

	int TweenService::Create(lua_State *L, Instance *Service) {
		auto *Engine = ScriptEngine::Get(L);
		if (Engine->IsStopping() || Service->GetDataModel() != Engine->DataModel)
			throw std::invalid_argument("[Tween:Service] TweenService requires the current live runtime");
		auto Target = CheckStackValue<std::shared_ptr<Instance>>(L, 2);
		const auto Info = CheckStackValue<TweenInfo>(L, 3);
		luaL_checktype(L, 4, LUA_TTABLE);
		return StackValue<Tween::Pointer>::Push(L, Engine->GetTweenRuntime().Create(L, Target, Info, 4));
	}

    void TweenRuntime::ValidateInterpolatedValue(const std::any &Value) { ValidateNativeValue(Value); }
    std::pair<float, bool> TweenRuntime::SampleValueTween(const TweenInfo &Info, double Elapsed) {
        if (Elapsed < Info.DelayTime) return {0.0f, false};
        const auto Result = SampleTween(Info, Elapsed); return {Result.Alpha, Result.Complete};
    }
    std::uint64_t TweenRuntime::ScheduleValueAnimation(std::function<bool(float)> Sample) {
        if (Stopped || !Sample || ValueAnimations.size() >= MaximumPlaybacks || LastValueAnimation == std::numeric_limits<std::uint64_t>::max())
            throw std::runtime_error("[Reactive:Animation] Runnable value animation allowance exhausted or runtime stopped");
        const auto Id = ++LastValueAnimation; ValueAnimations.emplace(Id, std::move(Sample)); return Id;
    }
    void TweenRuntime::CancelValueAnimation(std::uint64_t Id) { ValueAnimations.erase(Id); }

	int TweenService::GetValue(lua_State *L, Instance *) {
		const double Alpha = luaL_checknumber(L, 2);
		const auto Style = CheckStackValue<EnumItem>(L, 3);
		const auto Direction = CheckStackValue<EnumItem>(L, 4);
		if (!std::isfinite(Alpha) || !Style.EnumType || Style.EnumType->Name != "EasingStyle" ||
			!Direction.EnumType || Direction.EnumType->Name != "EasingDirection")
			throw std::invalid_argument("[Tween:Value] Expected finite alpha and easing style/direction enums");
		const auto EasingStyle = static_cast<Enums::EasingStyle>(Style.Value);
		const auto EasingDirection = static_cast<Enums::EasingDirection>(Direction.Value);
		const auto Family = EasingCurves::CURVES.find(EasingStyle);
		if (Family == EasingCurves::CURVES.end() || !Family->second.contains(EasingDirection))
			throw std::invalid_argument("[Tween:Value] Unknown easing style or direction");
		lua_pushnumber(L, EasingCurves::CalculateAlpha(static_cast<float>(std::clamp(Alpha, 0.0, 1.0)),
			EasingStyle, EasingDirection));
		return 1;
	}

	std::shared_ptr<Instance> TweenRuntime::ResolveTarget(ObjectId Object) const {
		if (Stopped) return {};
		auto Target = ObjectRegistry::Get().Lookup(Object);
		if (!Target || Target->GetDestroyed() || Target->IsDestroying() ||
			Target->GetDataModel() != Engine.DataModel) return {};
		return Target;
	}

	bool TweenRuntime::IsOwnerLive(const Tween &Value) const {
		if (Value.Destroyed) return false;
		const auto IsCurrent = [&](const ScriptSecurityContext &Context) {
			if (const auto *App = Engine.GetApplicationPresentation())
				return App->IsOwnerCurrent(Context.IssuingScript, Context.ExecutionGeneration);
			if (!Context.IssuingScript.IsValid()) return true;
			const auto Owner = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Context.IssuingScript));
			return Owner && Owner->GetDataModel() == Engine.DataModel &&
				Owner->IsCurrentExecution(Context.ExecutionGeneration);
		};
		if (!IsCurrent(Value.CreationContext)) return false;
		if (!Value.HasOwner) return true;
		const auto Owner = Value.Owner.lock();
		return Owner && Owner->IsCurrentExecution(Value.CreationContext.ExecutionGeneration);
	}

	Tween::Pointer TweenRuntime::Create(lua_State *L, const std::shared_ptr<Instance> &Target,
		const TweenInfo &Info, int GoalsIndex) {
		const auto Context = GetCurrentScriptSecurityContext();
		RequireAccess(Context);
		Info.Validate();
		if (Stopped || !Target || Target->GetDestroyed() || Target->IsDestroying() ||
			Target->GetDataModel() != Engine.DataModel)
			throw std::invalid_argument("[Tween:Service] Expected a live target owned by this DataModel");
		RequireTargetAuthority(*Target, Context);
		if (lua_getmetatable(L, GoalsIndex)) {
			lua_pop(L, 1);
			throw std::invalid_argument("[Tween:Service] Goals must be a plain property table");
		}
		std::vector<Tween::Goal> Goals;
		constexpr std::size_t MaximumGoalTableSlots = 256;
		if (LuauTableStorageSlots(lua_topointer(L, GoalsIndex)) > MaximumGoalTableSlots)
			throw std::invalid_argument("[Tween:Service] Goal table exceeds 256 backing slots");
		lua_pushnil(L);
		while (lua_next(L, GoalsIndex)) {
			if (Goals.size() == MaximumGoals || lua_type(L, -2) != LUA_TSTRING)
				throw std::invalid_argument("[Tween:Service] Expected one through 16 named goal properties");
			size_t Length;
			const char *Bytes = lua_tolstring(L, -2, &Length);
			const std::string_view Name(Bytes, Length);
			ValidateProtocolString(Name, MaximumProtocolIdentifierBytes, "Tween property name");
			const auto &Property = RequireProperty(*Target, std::string(Name), Context);
			// Integer reflection consumes native int, so check the full Luau double
			// before the generic property conversion can truncate or narrow it.
			using Type = InstanceProperty::DataType;
			if (Property.SemanticType == Type::Integer || Property.SemanticType == Type::Number) {
				if (lua_type(L, -1) != LUA_TNUMBER)
					throw std::invalid_argument("[Tween:Property] Expected a numeric goal");
				const double Number = lua_tonumber(L, -1);
				if (!std::isfinite(Number))
					throw std::invalid_argument("[Tween:Property] Expected a finite numeric goal");
				if (Property.SemanticType == Type::Integer && (std::trunc(Number) != Number ||
					Number < std::numeric_limits<int>::min() || Number > std::numeric_limits<int>::max()))
					throw std::invalid_argument("[Tween:Property] Expected an in-range integer goal");
				if (Property.WireType == "Float" && std::abs(Number) > std::numeric_limits<float>::max())
					throw std::invalid_argument("[Tween:Property] Goal exceeds the native float range");
			}
			if (!Property.IsStack || !Property.IsStack(L, -1))
				throw std::invalid_argument("[Tween:Property] Goal type differs from the reflected property type");
			auto End = Property.FromStack(L, -1);
			const auto Interpolate = Interpolation::Find(Property.SemanticType, End);
			if (!Interpolate) throw std::invalid_argument("[Tween:Property] Property type cannot be interpolated");
			ValidateValue(Property, End);
			const auto Claim = Property.TweenGroup.empty() ? std::string(Name) : Property.TweenGroup;
			if (std::ranges::any_of(Goals, [&](const auto &Goal) { return Goal.Claim == Claim; }))
				throw std::invalid_argument("[Tween:Property] Goals contain overlapping semantic properties");
			Goals.push_back({std::string(Name), std::move(End), Interpolate, &Property, Claim});
			lua_pop(L, 1);
		}
		if (Goals.empty()) throw std::invalid_argument("[Tween:Service] Expected at least one goal property");
		std::ranges::sort(Goals, {}, &Tween::Goal::Property);
		auto Owner = Engine.FindManagedScriptThread(L).lock();
		if (Context.IssuingScript.IsValid())
			Owner = std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(Context.IssuingScript));
		if ((Context.IssuingScript.IsValid() && !Owner) ||
			(Owner && !Owner->IsCurrentExecution(Context.ExecutionGeneration)))
			throw std::runtime_error("[Tween:Service] Creating Script execution has retired");
		auto Result = std::make_shared<Tween>(weak_from_this(), Target->GetObjectId(), Info, std::move(Goals), Owner);
		if (Owner) Result->OwnerSignalId = Owner->TrackTweenSignal(Result->Completed,
			[Weak = std::weak_ptr<Tween>(Result)] { if (const auto Value = Weak.lock()) Value->Retire(); });
		return Result;
	}

	void TweenRuntime::Play(Tween &Value) {
		const auto Context = GetCurrentScriptSecurityContext();
		RequireAccess(Context);
		auto Target = ResolveTarget(Value.Target);
		if (Stopped || !Target || !IsOwnerLive(Value) ||
			Value.SchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration())
			throw std::runtime_error("[Tween:Playback] Target, Script or runtime has retired");
		RequireTargetAuthority(*Target, Context);
		if (Value.Sequence) {
			Value.Resume();
			return;
		}
		if (Active.size() + PendingCount >= MaximumPlaybacks || LastSequence == std::numeric_limits<std::uint64_t>::max())
			throw std::runtime_error("[Tween:Playback] Playback capacity exceeded");

		const auto Sequence = LastSequence + 1;
		std::array<std::uint64_t, MaximumGoals> Conflicts{};
		std::size_t Count = 0;
		std::vector<std::any> Initial;
		Initial.reserve(Value.Goals.size());
		std::map<PropertyKey, std::uint64_t> NewOwners;
		for (const auto &Goal : Value.Goals) {
			const auto &Property = RequireCachedProperty(Goal, Context);
			auto Start = Property.Read(Target.get());
			if (Start.type() != Goal.End.type())
				throw std::invalid_argument("[Tween:Property] Property type changed after creation");
			ValidateValue(Property, Start);
			Initial.push_back(std::move(Start));
			const PropertyKey Key(Value.Target, Goal.Claim);
			if (auto Reactive = Engine.GetExistingReactiveRuntime(); Reactive && Reactive->HasPropertyBinding(Value.Target, Goal.Claim))
				throw std::runtime_error("[Tween:Playback] Property is owned by a reactive binding");
			if (const auto Found = PropertyOwners.find(Key); Found != PropertyOwners.end()) {
				if (Context.Domain == ScriptExecutionDomain::Client &&
					Active.at(Found->second)->Context.Domain != ScriptExecutionDomain::Client)
					throw std::runtime_error("[Tween:Playback] Client cannot supersede authoritative playback");
				if (std::find(Conflicts.begin(), Conflicts.begin() + Count, Found->second) == Conflicts.begin() + Count)
					Conflicts[Count++] = Found->second;
			}
			NewOwners.emplace(Key, Sequence);
		}
		std::sort(Conflicts.begin(), Conflicts.begin() + Count);
		Active.emplace(Sequence, Value.shared_from_this());
		try {
			Runnable.insert(Sequence);
			auto &Record = Targets[Value.Target];
			Record.Sequences.insert(Sequence);
			if (!Record.Destroying) {
				const auto Signal = Target->Destroying;
				const auto Connection = Signal->Connect([Weak = weak_from_this(), Id = Value.Target](std::monostate) {
					if (const auto Runtime = Weak.lock()) Runtime->RetireTarget(Id);
				});
				// Disconnect alone leaves a spent connection in the signal until
				// its next Fire. Scope this subscription's storage as well as its
				// callback, including signals retained after final target release.
				Record.Destroying = SignalConnection::Pointer(Connection.get(),
					[Connection, WeakSignal = std::weak_ptr<BaseSignal>(Signal)](SignalConnection *) noexcept {
						Connection->Disconnect();
						if (const auto Signal = WeakSignal.lock()) std::erase(Signal->Connections, Connection);
					});
			}
		} catch (...) {
			Runnable.erase(Sequence);
			Active.erase(Sequence);
			if (const auto Found = Targets.find(Value.Target); Found != Targets.end()) {
				Found->second.Sequences.erase(Sequence);
				if (Found->second.Sequences.empty()) Targets.erase(Found);
			}
			throw;
		}
		for (std::size_t Index = 0; Index < Count; ++Index) Finish(*Active.at(Conflicts[Index]), PlaybackState::Cancelled);
		PropertyOwners.merge(NewOwners);
		Value.Initial = std::move(Initial);
		Value.Context = Context;
		Value.Sequence = Sequence;
		Value.Elapsed = 0.0;
		Value.State = Value.Info.DelayTime > 0.0f ? PlaybackState::Delayed : PlaybackState::Playing;
		LastSequence = Sequence;
	}

	void TweenRuntime::Reauthorize(Tween &Value, const ScriptSecurityContext &Context) {
		RequireAccess(Context);
		auto Target = ResolveTarget(Value.Target);
		if (Stopped || !Target || !IsOwnerLive(Value) ||
			Value.SchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration())
			throw std::runtime_error("[Tween:Playback] Target, Script or runtime has retired");
		RequireTargetAuthority(*Target, Context);
		for (const auto &Goal : Value.Goals) (void)RequireCachedProperty(Goal, Context);
		Value.Context = Context;
	}

	void TweenRuntime::Finish(Tween &Value, PlaybackState State, bool Notify) {
		if (!Value.Sequence) return;
		const auto Sequence = std::exchange(Value.Sequence, 0);
		Runnable.erase(Sequence);
		if (const auto Found = Targets.find(Value.Target); Found != Targets.end()) {
			Found->second.Sequences.erase(Sequence);
			if (Found->second.Sequences.empty()) {
				Found->second.Destroying->Disconnect();
				Targets.erase(Found);
			}
		}
		Value.State = State;
		Value.Initial.clear();
		if (!Notify) Value.Completed->DisconnectAll();
		for (const auto &Goal : Value.Goals) PropertyOwners.erase(PropertyKey(Value.Target, Goal.Claim));
		if (Notify) {
			Pending[(PendingHead + PendingCount) % MaximumPlaybacks] = {Active.at(Sequence), State};
			++PendingCount;
		}
		Active.erase(Sequence);
	}

	void TweenRuntime::RetireTarget(ObjectId Target) {
		while (true) {
			const auto Found = Targets.find(Target);
			if (Found == Targets.end()) return;
			const auto Value = Active.at(*Found->second.Sequences.begin());
			Finish(*Value, PlaybackState::Cancelled);
		}
	}

	void TweenRuntime::Update(Tween &Value, float DeltaTime) {
		if (!IsOwnerLive(Value) || Value.SchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration()) {
			Finish(Value, PlaybackState::Cancelled, false);
			return;
		}
		auto Target = ResolveTarget(Value.Target);
		if (!Target) {
			Finish(Value, PlaybackState::Cancelled);
			return;
		}
		if (Value.State == PlaybackState::Paused) return;
		Value.Elapsed += DeltaTime;
		if (Value.Elapsed < Value.Info.DelayTime) return;
		Value.State = PlaybackState::Playing;
		Value.SampleInterrupted = false;
		const auto [Alpha, Complete] = SampleValueTween(Value.Info, Value.Elapsed);
		const auto Sequence = Value.Sequence;
		const ScriptSecurityScope Scope(Value.Context);
		try {
			RequireTargetAuthority(*Target, Value.Context);
			std::array<std::any, MaximumGoals> Samples;
			for (std::size_t Index = 0; Index < Value.Goals.size(); ++Index) {
				const auto &Goal = Value.Goals[Index];
				const auto &Property = RequireCachedProperty(Goal, Value.Context);
				Samples[Index] = Goal.Interpolate(Value.Initial[Index], Goal.End, Alpha);
				ValidateValue(Property, Samples[Index]);
			}
			for (std::size_t Index = 0; Index < Value.Goals.size(); ++Index) {
				const auto &Goal = Value.Goals[Index];
				if (Target->ApplyResolvedPropertyMutation(*Goal.Descriptor, Samples[Index],
					Enums::Permission::None, Value.Context) != MutationStatus::Success)
					throw std::runtime_error("[Tween:Playback] Property mutation rejected");
				// Property notifications can cancel, pause or replace this playback,
				// retire its owner or destroy the runtime before the next write.
				if (Stopped || Value.Sequence != Sequence || Value.SampleInterrupted) return;
				if (Value.SchemaGeneration != GetRuntimeSchemaLifecycle().GetActiveGeneration()) {
					Finish(Value, PlaybackState::Cancelled, false);
					return;
				}
				if (!IsOwnerLive(Value)) {
					Finish(Value, PlaybackState::Cancelled, false);
					return;
				}
				if (Target->GetDestroyed() || Target->IsDestroying()) {
					Finish(Value, PlaybackState::Cancelled);
					return;
				}
				if (Index + 1 < Value.Goals.size()) RequireTargetAuthority(*Target, Value.Context);
			}
		} catch (const std::exception &) {
			if (Value.Sequence == Sequence) {
				// The per-step trace counts failures without logging unbounded
				// script-supplied names, native exception text or property values.
				runtime_detail::RecordWorkDisposition(runtime_detail::WorkPhase::TweenStep, false);
				Finish(Value, PlaybackState::Cancelled);
			}
			return;
		}
		if (Complete) Finish(Value, PlaybackState::Completed);
	}

	bool TweenRuntime::HasPropertyClaim(ObjectId Target, std::string_view Group) const {
		return PropertyOwners.contains(PropertyKey(Target, Group));
	}
	void TweenRuntime::DispatchCompletions() {
		const std::size_t Count = PendingCount;
		for (std::size_t Index = 0; Index < Count && !Stopped; ++Index) {
			auto CompletionValue = std::exchange(Pending[PendingHead], {});
			PendingHead = (PendingHead + 1) % MaximumPlaybacks;
			--PendingCount;
			if (IsOwnerLive(*CompletionValue.Value)) {
				try {
					CompletionValue.Value->Completed->Fire(CompletionValue.State);
				} catch (const std::exception &) {
					runtime_detail::RecordWorkDisposition(runtime_detail::WorkPhase::TweenStep, false);
				}
			}
		}
	}

	void TweenRuntime::Step(float DeltaTime) {
		if (Stopped || Stepping || !std::isfinite(DeltaTime) || DeltaTime < 0.0f ||
			(Runnable.empty() && PendingCount == 0 && Targets.empty() && ValueAnimations.empty())) return;
		runtime_detail::WorkScope Work(runtime_detail::WorkPhase::TweenStep);
		struct ReentryGuard {
			bool &Stepping;
			~ReentryGuard() { Stepping = false; }
		} Guard{Stepping};
		Stepping = true;
        const auto ValueFence = LastValueAnimation;
		// Final shared-owner release does not fire Instance::Destroying. Reconcile
		// a fixed number of held targets, including paused ones, without a scan
		// proportional to inactive playback population.
		const auto Checks = std::min(MaximumLifecycleChecks, Targets.size());
		for (std::size_t Index = 0; Index < Checks && !Stopped && !Targets.empty(); ++Index) {
			auto Next = Targets.upper_bound(MaintenanceCursor);
			if (Next == Targets.end()) Next = Targets.begin();
			MaintenanceCursor = Next->first;
			if (!ResolveTarget(MaintenanceCursor)) RetireTarget(MaintenanceCursor);
		}
		const auto Fence = LastSequence;
		std::uint64_t Prior = 0;
		while (!Stopped) {
			const auto Next = Runnable.upper_bound(Prior);
			if (Next == Runnable.end() || *Next > Fence) break;
			Prior = *Next;
			auto Value = Active.at(Prior);
			runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::TweenStep);
			Update(*Value, DeltaTime);
		}
        std::uint64_t PriorValue = 0;
        while (!Stopped) {
            auto Next = ValueAnimations.upper_bound(PriorValue);
            if (Next == ValueAnimations.end() || Next->first > ValueFence) break;
            PriorValue = Next->first; auto Sample = Next->second;
            ++ValueAnimationSamples;
            runtime_detail::RecordWorkUnits(runtime_detail::WorkPhase::TweenStep);
            try { if (!Sample(DeltaTime)) ValueAnimations.erase(PriorValue); }
            catch (const std::exception &) {
                ValueAnimations.erase(PriorValue);
                Engine.EmitRuntimeDiagnostic("Error", "[Reactive:Animation] Native value track stopped after sample failure");
            }
        }
		DispatchCompletions();
	}

	void TweenRuntime::Shutdown() {
		Stopped = true;
        ValueAnimations.clear();
		for (auto &[Id, Record] : Targets) Record.Destroying->Disconnect();
		Targets.clear();
		Runnable.clear();
		PropertyOwners.clear();
		for (const auto &[Sequence, Value] : Active) {
			Value->Sequence = 0;
			Value->State = PlaybackState::Cancelled;
			Value->Initial.clear();
			Value->Completed->DisconnectAll();
		}
		Active.clear();
		for (auto &CompletionValue : Pending) {
			if (CompletionValue.Value) CompletionValue.Value->Completed->DisconnectAll();
			CompletionValue = {};
		}
		PendingHead = 0;
		PendingCount = 0;
	}
}
