// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/scripting/ThreadEngine.hpp"

#include <algorithm>
#include <utility>

namespace gargantuan {
	double ThreadEngine::Now() const {
		const auto Time = DevelopmentClock ? DevelopmentClock() : std::chrono::steady_clock::now();
		return std::chrono::duration<double>(Time.time_since_epoch()).count();
	}

	void ThreadEngine::SetDevelopmentClock(std::function<std::chrono::steady_clock::time_point()> Clock) {
		DevelopmentClock = std::move(Clock);
	}

	bool ThreadEngine::CanEnqueue() {
		if (Stopping) return false;
		if (ScheduledQueue.size() + DeferredQueue.size() < Limits.Capacity) return true;
		++RejectedFull;
		return false;
	}

	void ThreadEngine::RecordEnqueue() {
		PeakPending = std::max(PeakPending, ScheduledQueue.size() + DeferredQueue.size());
	}

	TaskQueueMetrics ThreadEngine::GetQueueMetrics() const {
		auto Oldest = DeferredQueue.empty() ? TurnNumber : DeferredQueue.front().QueuedTurn;
		for (const auto &Timer : ScheduledQueue) Oldest = std::min(Oldest, Timer.Entry.QueuedTurn);
		return {
			.Scheduled = ScheduledQueue.size(),
			.Deferred = DeferredQueue.size(),
			.PeakPending = PeakPending,
			.RejectedFull = RejectedFull,
			.AtWarning = Limits.WarningAt != 0 && ScheduledQueue.size() + DeferredQueue.size() >= Limits.WarningAt,
			.OldestPendingTurns = TurnNumber - Oldest,
			.LimitedTurns = LimitedTurns,
			.LastTurn = LastTurn,
		};
	}

	void ThreadEngine::ShutdownRuntime() {
		if (Stopping) return;
		Stopping = true;
		for (const auto &Task : ScheduledQueue) ReleaseTask(Task.Entry);
		ScheduledQueue.clear();
		for (const auto &Task : DeferredQueue) ReleaseTask(Task);
		DeferredQueue.clear();
	}

	bool ThreadEngine::CancelPendingTasks(lua_State *Caller, lua_State *Thread) {
		if (Stopping || !Caller || !Thread || lua_mainthread(Caller) != L || lua_mainthread(Thread) != L ||
			lua_costatus(Caller, Thread) != LUA_COSUS)
			return false;

		return CancelMatching([&](const TaskEntry &Task) { return Task.Thread == Thread; });
	}

	void ThreadEngine::RetireOwner(ObjectId Owner, std::uint64_t Generation) {
		(void)CancelMatching([&](const TaskEntry &Task) {
			return Task.SecurityContext.IssuingScript == Owner && Task.SecurityContext.ExecutionGeneration == Generation;
		});
	}

	bool ThreadEngine::CancelMatching(const std::function<bool(const TaskEntry &)> &Matches) {
		const auto Release = [&](const TaskEntry &Task) {
			if (!Matches(Task)) return false;
			ReleaseTask(Task);
			return true;
		};
		const auto RemovedScheduled = std::erase_if(ScheduledQueue, [&](const auto &Task) { return Release(Task.Entry); });
		if (RemovedScheduled != 0) std::make_heap(ScheduledQueue.begin(), ScheduledQueue.end(), CompareWakeTime{});
		const auto RemovedDeferred = std::erase_if(DeferredQueue, Release);
		return RemovedScheduled != 0 || RemovedDeferred != 0;
	}

	bool ThreadEngine::QueueScheduledTask(
		lua_State *Thread, ScheduledTask::Type Type, double DelaySeconds, ArgumentRange Arguments
	) {
		if (!CanEnqueue()) return false;
		const auto Scheduled = Now();
		const auto Entry = CaptureTask(Thread, Arguments);
		try {
			ScheduledQueue.push_back({
				.type = Type, .Entry = Entry, .ScheduledTime = Scheduled,
				.WakeTime = Scheduled + DelaySeconds, .Order = ++TimerOrder,
			});
		} catch (...) {
			ReleaseTask(Entry);
			throw;
		}
		std::push_heap(ScheduledQueue.begin(), ScheduledQueue.end(), CompareWakeTime{});
		RecordEnqueue();
		return true;
	}

	bool ThreadEngine::QueueDeferredTask(lua_State *Thread, ArgumentRange Arguments) {
		if (!CanEnqueue()) return false;
		const auto Entry = CaptureTask(Thread, Arguments);
		try {
			DeferredQueue.push_back(Entry);
		} catch (...) {
			ReleaseTask(Entry);
			throw;
		}
		RecordEnqueue();
		return true;
	}

	void ThreadEngine::DispatchReadyTasks(ScriptEngine &VM) {
		++TurnNumber;
		const auto CurrentTime = Now();
		auto Remaining = Limits.PerTurn;
		TaskTurnMetrics Turn;

		// Due timers run first. Reserve only what is waiting, up to half the
		// turn. With a single slot, alternate when both queues stay ready.
		const auto Reserve = Limits.PerTurn == 1 ? std::size_t(PreferDeferred) : Limits.PerTurn / 2;
		while (!Stopping && !ScheduledQueue.empty() && ScheduledQueue.front().WakeTime <= CurrentTime) {
			if (Remaining <= std::min(Reserve, DeferredQueue.size())) {
				Turn.Limited = true;
				break;
			}
			--Remaining;
			++Turn.ScheduledExamined;
			std::pop_heap(ScheduledQueue.begin(), ScheduledQueue.end(), CompareWakeTime{});
			auto Task = std::move(ScheduledQueue.back());
			ScheduledQueue.pop_back();
			const auto Elapsed = Task.type == ScheduledTask::Type::Wait
				? std::optional<double>(CurrentTime - Task.ScheduledTime) : std::nullopt;
			if (ResumeQueuedTask(VM, std::move(Task.Entry), Elapsed)) ++Turn.Resumed;
		}

		// Never detach a batch. Carried tasks remain visible to cancellation,
		// retirement and shutdown, and new deferrals append behind survivors.
		while (!Stopping && !DeferredQueue.empty()) {
			if (Remaining == 0) {
				Turn.Limited = true;
				break;
			}
			--Remaining;
			++Turn.DeferredExamined;
			auto Task = std::move(DeferredQueue.front());
			DeferredQueue.pop_front();
			if (ResumeQueuedTask(VM, std::move(Task))) ++Turn.Resumed;
		}

		PreferDeferred = Turn.ScheduledExamined != 0 && !DeferredQueue.empty();
		if (Turn.Limited) ++LimitedTurns;
		LastTurn = Turn;
	}
} // namespace gargantuan
