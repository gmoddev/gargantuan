// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include "gargantuan/editor/EditorHost.hpp"

#include "editor/EditorHostSchedule.hpp"
#include "terrain/ThroughputTrace.hpp"

#include <condition_variable>
#include <deque>
#include <iostream>
#include <mutex>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace gargantuan {
	namespace {
		using Schedule = editor_detail::EditorHostSchedule;
		constexpr std::size_t MaximumQueuedRequests = 64;

		enum class LineReadStatus { Empty, Complete, End, Oversized, Failed };

		LineReadStatus ReadBoundedLine(std::istream &Input, std::string &Line) {
			Line.clear();
			if (Input.bad()) return LineReadStatus::Failed;
			if (Input.eof()) return LineReadStatus::End;
			// One sentry per line, as for getline. Per-byte istream::get also
			// flushes a tied stdout for every byte in a project transfer.
			std::istream::sentry Ready(Input, true);
			if (!Ready) return LineReadStatus::Failed;
			auto &Buffer = *Input.rdbuf();
			bool Oversized = false;
			for (;;) {
				const auto Next = Buffer.sbumpc();
				if (Next == std::char_traits<char>::eof()) {
					try {
						Input.setstate(std::ios::eofbit);
					} catch (const std::ios_base::failure &) {
						// An explicit EOF exception mask cannot discard the last request.
						if (!Input.eof() || Input.bad()) throw;
					}
					if (Line.empty() && !Oversized) return LineReadStatus::End;
					return Oversized ? LineReadStatus::Oversized : LineReadStatus::Complete;
				}
				if (Next == '\n') return Oversized ? LineReadStatus::Oversized : LineReadStatus::Complete;
				if (Next == '\0') Oversized = true;
				if (!Oversized && Line.size() < EditorHostMaximumRequestBytes) Line.push_back(static_cast<char>(Next));
				else Oversized = true;
			}
		}

		struct PendingLine {
			LineReadStatus Status = LineReadStatus::Empty;
			std::string Value;
#if defined(GARGANTUAN_WORK_TRACE)
			std::uint64_t ReadIndex = 0;
#endif
		};

		// The reader owns only bounded input bytes. It never calls the host or
		// touches a viewport, the simulation or a project.
		class RequestQueue final {
		  public:
			~RequestQueue() {
#if defined(_WIN32)
				if (DeadlineTimer) CloseHandle(DeadlineTimer);
				if (InputEvent) CloseHandle(InputEvent);
#endif
			}

			void Read(std::istream &Input) {
				try {
#if defined(GARGANTUAN_WORK_TRACE)
					std::uint64_t Index = 0;
#endif
					for (;;) {
						PendingLine Next;
						Next.Status = ReadBoundedLine(Input, Next.Value);
						if (Next.Status == LineReadStatus::Oversized) std::string{}.swap(Next.Value);
#if defined(GARGANTUAN_WORK_TRACE)
						if (Next.Status == LineReadStatus::Complete || Next.Status == LineReadStatus::Oversized) {
							Next.ReadIndex = ++Index;
							terrain::trace::Event("HostRequestRead", Next.ReadIndex);
						}
#endif
						std::unique_lock Lock(Mutex);
						SpaceAvailable.wait(Lock, [&] { return Stopped || Lines.size() < MaximumQueuedRequests; });
						if (Stopped) return;
						if (Next.Status == LineReadStatus::End || Next.Status == LineReadStatus::Failed) {
							End = Next.Status;
							Signal();
							return;
						}
						Lines.push_back(std::move(Next));
						Signal();
					}
				} catch (...) {
					// A stream with exceptions enabled may fail instead of returning EOF.
					std::scoped_lock Lock(Mutex);
					End = LineReadStatus::Failed;
					Signal();
				}
			}

			PendingLine Take(Schedule::Time Wake, bool Presenting) {
				std::unique_lock Lock(Mutex);
				if (!Ready()) Wait(Lock, Wake, Presenting);
				if (Lines.empty()) return {End, {}};
				auto Next = std::move(Lines.front());
				Lines.pop_front();
				SpaceAvailable.notify_one();
				return Next;
			}

			void Stop() {
				std::scoped_lock Lock(Mutex);
				Stopped = true;
				SpaceAvailable.notify_one();
			}

		  private:
			std::mutex Mutex;
			std::condition_variable Changed;
			std::condition_variable SpaceAvailable;
			std::deque<PendingLine> Lines;
			LineReadStatus End = LineReadStatus::Empty;
			bool Stopped = false;
#if defined(_WIN32)
			HANDLE InputEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
			HANDLE DeadlineTimer = nullptr;
			bool TriedTimer = false;
			bool WaitingForEvent = false;
#endif

			bool Ready() const { return End != LineReadStatus::Empty || !Lines.empty(); }

			// Called with Mutex held, including while switching wait strategies.
			// An already queued command must not leave an extra event for a later turn.
			void Signal() {
#if defined(_WIN32)
				if (WaitingForEvent) {
					SetEvent(InputEvent);
					return;
				}
#endif
				Changed.notify_one();
			}

			void Wait(std::unique_lock<std::mutex> &Lock, Schedule::Time Wake, bool Presenting) {
#if defined(_WIN32)
				if (Presenting && !TriedTimer) {
					TriedTimer = true;
					DeadlineTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
						TIMER_MODIFY_STATE | SYNCHRONIZE);
				}
				if (Presenting && DeadlineTimer && InputEvent) {
					const auto Remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(Wake - Schedule::Clock::now()).count();
					if (Remaining <= 0) return;
					LARGE_INTEGER Due{};
					Due.QuadPart = -std::max<LONGLONG>(1, Remaining / 100);
					if (SetWaitableTimer(DeadlineTimer, &Due, 0, nullptr, nullptr, FALSE)) {
						HANDLE Handles[] = {InputEvent, DeadlineTimer};
						WaitingForEvent = true;
						Lock.unlock();
						const auto Status = WaitForMultipleObjects(2, Handles, FALSE, INFINITE);
						Lock.lock();
						WaitingForEvent = false;
						if (Ready()) ResetEvent(InputEvent);
						if (Status == WAIT_OBJECT_0 || Status == WAIT_OBJECT_0 + 1) return;
					}
				}
#else
				(void)Presenting;
#endif
				Changed.wait_until(Lock, Wake, [&] { return Ready(); });
			}
		};

		class RequestReader final {
		  public:
			explicit RequestReader(std::istream &Input)
				: ProcessInput(&Input == &std::cin), Thread([Shared = Queue, &Input] { Shared->Read(Input); }) {}

			~RequestReader() {
				if (!Thread.joinable()) return;
				Queue->Stop();
				// The process pipe can still be blocked in get() on output loss.
				// Only process-lifetime stdin can outlive this call. Borrowed test
				// streams must be joined before their owner destroys them.
				if (ProcessInput) Thread.detach();
				else Thread.join();
			}

			PendingLine Take(Schedule::Time Wake, bool Presenting) {
				auto Next = Queue->Take(Wake, Presenting);
				if (Next.Status == LineReadStatus::End || Next.Status == LineReadStatus::Failed) Thread.join();
				return Next;
			}

		  private:
			std::shared_ptr<RequestQueue> Queue = std::make_shared<RequestQueue>();
			bool ProcessInput;
			std::thread Thread;
		};
	}

	int EditorHost::Run(std::istream &Input, std::ostream &Output, std::function<void()> ProcessObserver) {
		using Clock = editor_detail::EditorHostSchedule::Clock;
		RequestReader Reader(Input);
		auto NextObserver = Clock::now();
		for (;;) {
			const auto Wake = Schedule->NextWake(Clock::now(), {
				.ViewportReady = ReadyViewport().has_value(),
				.ReadbackPending = ViewportRenderer && ViewportRenderer->GetPresentationReadiness().Pending != 0,
				.PlayRunning = ActivePlaySession && ActivePlaySession->GetState() == PlaySessionState::Running,
				.TerrainPending = HasPendingTerrainWork(),
			});
			const auto Pending = Reader.Take(Wake, Schedule->Presenting());
			if (Pending.Status == LineReadStatus::End) return 0;
			if (Pending.Status == LineReadStatus::Failed) return 1;
			if (Pending.Status != LineReadStatus::Empty) {
#if defined(GARGANTUAN_WORK_TRACE)
				terrain::trace::Scope Trace("HostRequestDispatch", Pending.ReadIndex);
#endif
				const auto Response = Pending.Status == LineReadStatus::Oversized
					? OversizedRequestResponse() : HandleRequest(Pending.Value);
				try {
					Output << EditorHostResponsePrefix << Response << '\n';
					Output.flush();
				} catch (const std::ios_base::failure &) {
					return 1;
				}
				if (!Output) return 1;
			}

			// Admit one queued command before simulation and optional capture.
			// Busy input cannot starve Play, fence retirement or terrain work.
			PumpPlaySession();
			PumpViewportPresentation();
			PumpTerrainAuthoring();
			const auto Now = Clock::now();
			if (ProcessObserver && Now >= NextObserver) {
				try {
					ProcessObserver();
				} catch (...) {
					// Process observers are optional and cannot affect the protocol loop.
				}
				NextObserver = Now + editor_detail::EditorHostSchedule::ObserverInterval;
			}
		}
	}
}
