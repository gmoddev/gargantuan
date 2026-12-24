#pragma once

#include "gargantuan/runtime/Limits.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"

#include <lua.h>
#include <chrono>
#include <functional>
#include <cstddef>
#include <deque>
#include <optional>
#include <vector>

namespace gargantuan {
	class ScriptEngine;

	struct TaskTurnMetrics {
		std::size_t ScheduledExamined = 0;
		std::size_t DeferredExamined = 0;
		std::size_t Resumed = 0;
		bool Limited = false;
	};

	struct TaskQueueMetrics {
		std::size_t Scheduled = 0;
		std::size_t Deferred = 0;
		std::size_t PeakPending = 0;
		std::uint64_t RejectedFull = 0;
		bool AtWarning = false;
		std::uint64_t OldestPendingTurns = 0;
		std::uint64_t LimitedTurns = 0;
		TaskTurnMetrics LastTurn;
	};

	class ThreadEngine {
		struct TaskEntry {
			lua_State *Thread = nullptr;
			int ThreadReference = LUA_NOREF;
			int ArgumentReference = LUA_NOREF;
			int ArgumentCount = 0;
			ScriptSecurityContext SecurityContext;
			std::uint64_t QueuedTurn = 0;
		};

	  public:
		struct ArgumentRange {
			lua_State *Source = nullptr;
			int First = 0;
			int Count = 0;
		};

		struct ScheduledTask {
			enum class Type {
				// task.wait()
				Wait,
				// task.delay()
				Delay,
			};

			Type type = Type::Wait;
			TaskEntry Entry;
			double ScheduledTime = 0;
			double WakeTime = 0;
			std::uint64_t Order = 0;
		};

		ThreadEngine(lua_State *mainState, TaskQueueLimits Limits = {});
		[[nodiscard]] const TaskQueueLimits &GetLimits() const { return Limits; }
		// Main only. Reading age scans pending timers, never the ordinary step.
		[[nodiscard]] TaskQueueMetrics GetQueueMetrics() const;
		[[nodiscard]] bool IsStepping() const { return Stepping; }
		int TakeThreadReference(lua_State *thread);
		void ShutdownRuntime();
		void Step();
		void SetDevelopmentClock(std::function<std::chrono::steady_clock::time_point()> Clock);
		void ResumeThread(lua_State *thread, int threadReference, int argumentCount);
		bool CancelPendingTasks(lua_State *Caller, lua_State *Thread);
		void RetireOwner(ObjectId Owner, std::uint64_t Generation);
		bool QueueScheduledTask(lua_State *Thread, ScheduledTask::Type Type, double DelaySeconds, ArgumentRange Arguments);
		bool QueueDeferredTask(lua_State *Thread, ArgumentRange Arguments);

	  private:
		friend class ScriptEngine;
		// A frame and both standalone scheduler entry points share one turn.
		// Only the owner that acquired it may clear the guard on unwind.
		struct TurnScope final {
			explicit TurnScope(ThreadEngine &Queue) : Active(Queue.Stepping ? nullptr : &Queue.Stepping) {
				if (Active) *Active = true;
			}
			TurnScope(const TurnScope &) = delete;
			TurnScope &operator=(const TurnScope &) = delete;
			~TurnScope() { if (Active) *Active = false; }
			explicit operator bool() const { return Active != nullptr; }

		  private:
			bool *Active;
		};
		// The caller pins this VM for the entire turn, including shutdown callbacks.
		void DispatchReadyTasks(ScriptEngine &VM);
		lua_State *L;
		bool Stepping = false;
		bool PreferDeferred = false;
		std::uint64_t TurnNumber = 0;
		std::uint64_t TimerOrder = 0;
		std::uint64_t LimitedTurns = 0;
		TaskTurnMetrics LastTurn;
		const TaskQueueLimits Limits;
		std::size_t PeakPending = 0;
		std::uint64_t RejectedFull = 0;
		[[nodiscard]] bool CanEnqueue();
		void RecordEnqueue();
		bool Stopping = false;
		std::function<std::chrono::steady_clock::time_point()> DevelopmentClock;
		[[nodiscard]] double Now() const;

		struct CompareWakeTime {
			bool operator()(const ScheduledTask &Left, const ScheduledTask &Right) const {
				if (Left.WakeTime == Right.WakeTime) return Left.Order > Right.Order;
				return Left.WakeTime > Right.WakeTime;
			};
		};

		std::vector<ScheduledTask> ScheduledQueue;
		std::deque<TaskEntry> DeferredQueue;

		TaskEntry CaptureTask(lua_State *Thread, ArgumentRange Arguments);
		void ReleaseTask(const TaskEntry &Task);
		bool CancelMatching(const std::function<bool(const TaskEntry &)> &Matches);
		bool ResumeQueuedTask(ScriptEngine &VM, TaskEntry Task, std::optional<double> Elapsed = std::nullopt);
		void ResumeThreadWithContext(
			ScriptEngine &VM,
			lua_State *thread,
			int threadReference,
			int argumentCount,
			ScriptSecurityContext securityContext
		);
	};
} // namespace gargantuan
