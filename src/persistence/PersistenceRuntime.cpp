#include "gargantuan/persistence/PersistenceRuntime.hpp"

#include "../runtime/RuntimeWorkDiagnostics.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/filesystem/ProjectIdentity.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/JobSystem.hpp"

#include <algorithm>
#include <atomic>
#include <stdexcept>

namespace gargantuan {
	struct PersistenceResultBudget final {
		std::atomic_size_t Reserved = 0;
	};

	namespace {
		struct WorkerResult final {
			PersistenceRequest Request;
			PersistenceResult Result;
			std::atomic_bool Ready = false;
		};

		void RequireMain() {
			if (GetCurrentExecutionDomain() != ExecutionDomain::Main)
				throw std::logic_error("[Persistence:Runtime] Main execution domain required");
		}

		bool SameOwner(const std::weak_ptr<Script>& Left, const std::weak_ptr<Script>& Right) {
			return !Left.owner_before(Right) && !Right.owner_before(Left);
		}

		std::size_t ReserveResultBytes(const PersistenceRequest& Request) {
			const auto RecordBytes = sizeof(PersistenceRecord) + PersistenceMaxKeyBytes + PersistenceMaxValueBytes;
			const auto DocumentBytes = RecordBytes + PersistenceMaxDocumentNodes * sizeof(PersistenceDocumentField);
			if (Request.Operation == PersistenceOperation::Query)
				return Request.Query.Limit * DocumentBytes + PersistenceMaxCursorBytes;
			if (Request.Operation == PersistenceOperation::Get)
				return Request.Kind == PersistenceStoreKind::Document ? DocumentBytes : RecordBytes;
			return 0;
		}

		PersistenceResult ExecuteRequest(IPersistenceProvider& Provider, const PersistenceRequest& Request,
			std::stop_token Stop) {
			if (Stop.stop_requested()) return {.Status = PersistenceStatus::Cancelled};
			if (PersistenceClock::now() >= Request.Deadline) return {.Status = PersistenceStatus::Deadline};
			// Native exceptions or malformed success responses cannot prove that
			// a dispatched mutation did not commit.
			try {
				auto Result = Provider.Execute(Request, Stop);
				if (IsPersistenceResultValid(Request, Result)) return Result;
			} catch (...) {
			}
			return {.Status = IsPersistenceMutation(Request.Operation) ?
				PersistenceStatus::UnknownOutcome : PersistenceStatus::Unavailable};
		}
	}

	struct PersistenceRuntime::State final {
		struct Entry final {
			std::weak_ptr<Script> Owner;
			std::shared_ptr<PersistenceHandle> Handle;
			std::shared_ptr<WorkerResult> Work;
			bool Mutation;
		};
		std::shared_ptr<IPersistenceProvider> Provider;
		std::shared_ptr<PersistenceResultBudget> ResultBudget = std::make_shared<PersistenceResultBudget>();
		std::weak_ptr<DataModel> World;
		JobSystem Workers{2, JobSystem::StartPolicy::OnFirstSubmission};
		std::vector<Entry> Entries;
		struct UncertainWrite {
			std::shared_ptr<const PersistenceRequest> Request;
			std::shared_ptr<WorkerResult> Read;
		};
		std::vector<UncertainWrite> Uncertain;
		std::optional<std::vector<std::shared_ptr<PersistenceHandle>>> Drain;
		std::vector<std::shared_ptr<PersistenceWriteSource>> WriteSources;
		std::size_t SourceCursor = 0;
		bool FlushingSources = false;
		bool Tracking = false;
		std::string RequestPrefix;
		std::uint64_t Sequence = 0;
		bool Stopping = false;
	};

	bool PersistenceHandle::Cancel() {
		RequireMain();
		return Result.Status == PersistenceStatus::Pending && Stop.request_stop();
	}

	PersistenceHandle::~PersistenceHandle() { ReleaseReservation(); }

	void PersistenceHandle::ReleaseReservation() noexcept {
		if (ReservedBytes != 0) {
			Budget->Reserved.fetch_sub(ReservedBytes, std::memory_order_relaxed);
			ReservedBytes = 0;
			Budget.reset();
		}
	}

	void PersistenceHandle::ConsumePayload() {
		RequireMain();
		if (Result.Status != PersistenceStatus::Ok || Result.Revision != 0) return;
		Result = {.Status = PersistenceStatus::Consumed};
		ReleaseReservation();
	}

	PersistenceRuntime::PersistenceRuntime(std::shared_ptr<IPersistenceProvider> Provider, std::weak_ptr<DataModel> World)
		: Runtime(std::make_unique<State>()) {
		Runtime->Provider = std::move(Provider);
		Runtime->World = std::move(World);
		Runtime->Entries.reserve(MaximumInFlight);
		if (Runtime->Provider) Runtime->RequestPrefix = ProjectId::New().ToString();
	}

	PersistenceRuntime::~PersistenceRuntime() { Shutdown(); }

	PersistenceCapabilities PersistenceRuntime::Capabilities() const {
		return Runtime->Provider ? Runtime->Provider->Capabilities() : PersistenceCapabilities{};
	}

	std::shared_ptr<PersistenceHandle> PersistenceRuntime::Submit(PersistenceRequest Request, std::weak_ptr<Script> Owner,
		std::chrono::milliseconds Timeout) {
		RequireMain();
		auto Handle = std::make_shared<PersistenceHandle>();
		const auto Reject = [&](PersistenceStatus Status) {
			Handle->Result.Status = Status;
			return Handle;
		};
		if (Timeout <= std::chrono::milliseconds::zero() || Timeout > MaximumDeadline ||
			!IsPersistenceRequestValid(Request)) return Reject(PersistenceStatus::Invalid);
		if (Runtime->Stopping) return Reject(PersistenceStatus::Cancelled);
		if (IsPersistenceMutation(Request.Operation) && (Runtime->Drain || !Runtime->Uncertain.empty()))
			return Reject(PersistenceStatus::Busy);
		if (!Runtime->Provider) return Reject(PersistenceStatus::Unavailable);
		const auto Features = Capabilities();
		if ((Request.Kind == PersistenceStoreKind::KeyValue && !Features.KeyValue) ||
			(Request.Kind == PersistenceStoreKind::Document && !Features.Documents) ||
			(Request.Operation == PersistenceOperation::Query && !Features.DocumentQueries))
			return Reject(PersistenceStatus::Unsupported);
		if (Runtime->Entries.size() >= MaximumInFlight) return Reject(PersistenceStatus::Busy);
		const bool HasOwner = !SameOwner(Owner, {});
		if (HasOwner) {
			const auto ScriptValue = Owner.lock();
			if (!ScriptValue || !ScriptValue->GetEnabled() || ScriptValue->GetDestroyed() ||
				ScriptValue->IsDestroying() || ScriptValue->GetDataModel() != Runtime->World.lock())
				return Reject(PersistenceStatus::Cancelled);
		}
		const auto Count = std::ranges::count_if(Runtime->Entries, [&](const State::Entry& Entry) {
			return SameOwner(Entry.Owner, Owner);
		});
		if (Count >= (HasOwner ? MaximumPerOwner : MaximumUnattributed)) return Reject(PersistenceStatus::Busy);

		const auto Bytes = ReserveResultBytes(Request);
		const auto& Budget = Runtime->ResultBudget;
		if (Bytes > MaximumReservedResultBytes - Budget->Reserved.load(std::memory_order_relaxed))
			return Reject(PersistenceStatus::Busy);
		if (Bytes != 0) {
			Budget->Reserved.fetch_add(Bytes, std::memory_order_relaxed);
			Handle->Budget = Budget;
			Handle->ReservedBytes = Bytes;
		}

		Request.Deadline = PersistenceClock::now() + Timeout;
		Request.RequestId = Runtime->RequestPrefix + "-" + std::to_string(++Runtime->Sequence);
		auto Work = std::make_shared<WorkerResult>();
		const bool Mutation = IsPersistenceMutation(Request.Operation);
		Work->Request = std::move(Request);
		try {
			Runtime->Workers.Submit([Provider = Runtime->Provider, Work, Stop = Handle->Stop.get_token()] {
				Work->Result = ExecuteRequest(*Provider, Work->Request, Stop);
				Work->Ready.store(true, std::memory_order_release);
			});
		} catch (...) {
			Handle->ReleaseReservation();
			return Reject(PersistenceStatus::Unavailable);
		}
		Runtime->Entries.push_back({std::move(Owner), Handle, std::move(Work), Mutation});
		return Handle;
	}

	std::vector<std::shared_ptr<PersistenceHandle>> PersistenceRuntime::GetPendingWrites() const {
		RequireMain();
		std::vector<std::shared_ptr<PersistenceHandle>> Pending;
		for (const auto &Entry : Runtime->Entries) if (Entry.Mutation) Pending.push_back(Entry.Handle);
		return Pending;
	}

	void PersistenceRuntime::TrackSessionWrites() {
		RequireMain();
		Runtime->Tracking = true;
	}

	bool PersistenceRuntime::RegisterWriteSource(std::shared_ptr<PersistenceWriteSource> Source) {
		RequireMain();
		if (!Source || Runtime->Stopping || Runtime->Drain || Runtime->FlushingSources) return false;
		std::erase_if(Runtime->WriteSources, [](const auto &Existing) {
			return Existing.use_count() == 1 && Existing->CanRetire();
		});
		if (std::ranges::find(Runtime->WriteSources, Source) != Runtime->WriteSources.end()) return true;
		const auto Identity = Source->GetWriteIdentity();
		if (!Identity.empty() && std::ranges::any_of(Runtime->WriteSources, [&](const auto &Existing) {
			return Existing->GetWriteIdentity() == Identity;
		})) return false;
		if (Runtime->WriteSources.size() >= 64) return false;
		Runtime->WriteSources.push_back(std::move(Source));
		return true;
	}

	PersistenceStatus PersistenceRuntime::PollWriteDrain(bool ExclusiveLocal) {
		RequireMain();
		if (Runtime->FlushingSources) return PersistenceStatus::Pending;
		Pump();
		// Resolve ordinary uncertain writes before native sources try to submit:
		// Submit deliberately refuses mutations while such a receipt is unresolved.
		while (ExclusiveLocal && !Runtime->Uncertain.empty()) {
			auto &Entry = Runtime->Uncertain.back();
			auto Provider = std::dynamic_pointer_cast<ILocalMutationReceipts>(Runtime->Provider);
			if (!Provider) break;
			if (!Entry.Read) {
				auto Work = std::make_shared<WorkerResult>();
				auto Id = Entry.Request->RequestId;
				const auto Deadline = PersistenceClock::now() + MaximumDeadline;
				Runtime->Workers.Submit([Work, Provider, Id = std::move(Id), Deadline] {
					try { Work->Result.Status = Provider->ReadCommitReceipt(Id, Deadline); }
					catch (...) { Work->Result.Status = PersistenceStatus::UnknownOutcome; }
					Work->Ready.store(true, std::memory_order_release);
				});
				Entry.Read = std::move(Work);
			}
			if (!Entry.Read->Ready.load(std::memory_order_acquire)) return PersistenceStatus::Pending;
			if (Entry.Read->Result.Status != PersistenceStatus::Ok) {
				Entry.Read.reset();
				break;
			}
			Runtime->Uncertain.pop_back();
		}
		if (!Runtime->Uncertain.empty()) return PersistenceStatus::UnknownOutcome;
		// Hosts suspend authored mutation while polling. Flush native owners before
		// closing Submit's mutation gate and snapshotting remaining ordinary writes.
		// Never report a successful leave while a source still has unsent content.
		Runtime->FlushingSources = true;
		struct SourceGuard {
			bool &Active;
			~SourceGuard() { Active = false; }
		} Guard{Runtime->FlushingSources};
		for (const auto &Source : Runtime->WriteSources) {
			PersistenceStatus Status;
			try { Status = Source->Flush(); }
			catch (...) { return PersistenceStatus::Unavailable; }
			if (Status != PersistenceStatus::Ok) return Status;
		}
		if (!Runtime->Drain) Runtime->Drain = GetPendingWrites();
		Pump();
		bool Failed = false;
		for (const auto &Write : *Runtime->Drain) {
			const auto Status = Write->Poll().Status;
			if (Status == PersistenceStatus::Pending) return Status;
			Failed |= Status != PersistenceStatus::Ok && Status != PersistenceStatus::UnknownOutcome;
		}
		Runtime->Drain.reset();
		if (!Runtime->Uncertain.empty()) return PersistenceStatus::UnknownOutcome;
		return Failed ? PersistenceStatus::Unavailable : PersistenceStatus::Ok;
	}

	void PersistenceRuntime::Pump() {
		RequireMain();
		runtime_detail::WorkScope Measure(runtime_detail::WorkPhase::PersistencePump);
		const auto World = Runtime->World.lock();
		for (auto& Entry : Runtime->Entries) {
			if (SameOwner(Entry.Owner, {})) continue;
			const auto Owner = Entry.Owner.lock();
			if (!Owner || Owner->GetDestroyed() || Owner->IsDestroying() ||
				!Owner->GetEnabled() || Owner->GetDataModel() != World)
				(void)Entry.Handle->Cancel();
		}
		std::size_t Published = 0;
		std::erase_if(Runtime->Entries, [&](const State::Entry& Entry) {
			if (Published >= MaximumCompletionsPerStep || !Entry.Work->Ready.load(std::memory_order_acquire))
				return false;
			Entry.Handle->Result = std::move(Entry.Work->Result);
			if (Runtime->Tracking && Entry.Mutation && Entry.Handle->Result.Status == PersistenceStatus::UnknownOutcome)
				Runtime->Uncertain.push_back({std::shared_ptr<const PersistenceRequest>(Entry.Work, &Entry.Work->Request), {}});
			if (Entry.Handle->Result.Status != PersistenceStatus::Ok) Entry.Handle->ReleaseReservation();
			++Published;
			return true;
		});
		// Retired domains may retain unsent immutable parts/root work. Progress
		// native owners during normal gameplay too, before a same-slot replacement
		// is considered. Bound callbacks and mutate the registry only afterward.
		if (!Runtime->Stopping && !Runtime->FlushingSources && !Runtime->WriteSources.empty()) {
			Runtime->FlushingSources = true;
			const auto Count = std::min(MaximumCompletionsPerStep, Runtime->WriteSources.size());
			for (std::size_t Index = 0; Index < Count; ++Index) {
				Runtime->SourceCursor %= Runtime->WriteSources.size();
				try { (void)Runtime->WriteSources[Runtime->SourceCursor++]->Flush(); }
				catch (...) { /* The explicit drain retains and reports failure. */ }
			}
			Runtime->FlushingSources = false;
			std::erase_if(Runtime->WriteSources, [](const auto &Source) {
				return Source.use_count() == 1 && Source->CanRetire();
			});
		}
	}

	void PersistenceRuntime::Shutdown() {
		if (Runtime->Stopping) return;
		Runtime->Stopping = true;
		for (const auto& Entry : Runtime->Entries) Entry.Handle->Stop.request_stop();
		// Drop jobs that never began. Only the two executing jobs can delay
		// shutdown, each governed by the provider cancellation/deadline contract.
		Runtime->Workers.Shutdown(false);
		for (auto& Entry : Runtime->Entries) {
			Entry.Handle->Result = Entry.Work->Ready.load(std::memory_order_acquire) ?
				std::move(Entry.Work->Result) : PersistenceResult{.Status = PersistenceStatus::Cancelled};
			if (Entry.Handle->Result.Status != PersistenceStatus::Ok) Entry.Handle->ReleaseReservation();
		}
		Runtime->Entries.clear();
		Runtime->Provider.reset();
	}
}
