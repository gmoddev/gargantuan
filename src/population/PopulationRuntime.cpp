#include "gargantuan/population/PopulationRuntime.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace gargantuan::population {
	const char *StatusName(Status Value) noexcept {
		switch (Value) {
#define POPULATION_STATUS(Name) case Status::Name: return #Name
			POPULATION_STATUS(Ok); POPULATION_STATUS(InvalidArgument); POPULATION_STATUS(Capacity);
			POPULATION_STATUS(StaleHandle); POPULATION_STATUS(RevisionConflict); POPULATION_STATUS(DuplicateIdentity);
			POPULATION_STATUS(NotFound); POPULATION_STATUS(ActivityExists); POPULATION_STATUS(QueueFull);
			POPULATION_STATUS(StaleDelivery); POPULATION_STATUS(Paused); POPULATION_STATUS(Stopped);
			POPULATION_STATUS(RevisionExhausted); POPULATION_STATUS(CursorStale);
#undef POPULATION_STATUS
		}
		return "InvalidStatus";
	}

	namespace {
		constexpr auto Missing = std::numeric_limits<std::uint32_t>::max();
		constexpr auto MaximumTime = 1.0e15;
		bool ValidTime(double Value) { return std::isfinite(Value) && Value >= 0 && Value <= MaximumTime; }
		bool ValidFidelity(Fidelity Value) { return Value >= Fidelity::Full && Value <= Fidelity::Dormant; }
		std::uint64_t Mix(std::uint64_t Value) {
			Value ^= Value >> 30;
			Value *= 0xbf58476d1ce4e5b9ULL;
			Value ^= Value >> 27;
			Value *= 0x94d049bb133111ebULL;
			return Value ^ (Value >> 31);
		}
	}

	struct PopulationRuntime::Implementation {
		struct Slot {
			IndividualRecord Record;
			std::array<std::uint32_t, ActivityKindCount> Activities;
			std::uint32_t Generation = 1;
			bool Alive = false;
			Slot() { Activities.fill(Missing); }
		};
		struct IdentityBucket {
			IndividualId Key;
			std::uint32_t SlotIndex = Missing;
			std::uint8_t State = 0; // empty or live
		};
		struct ActivityEntry {
			PopulationHandle Handle;
			ActivitySpec Spec;
			std::uint64_t Id = 0;
			std::uint64_t Attempt = 0;
			std::uint32_t Partition = 0;
			std::uint32_t HeapPosition = Missing;
			bool Alive = false;
			bool Claimed = false;
		};
		struct PartitionState {
			std::array<std::vector<std::uint32_t>, 2> Heaps;
			std::uint32_t OrdinaryCounter = 0;
		};

		Configuration Limits;
		std::uint64_t Scope;
		std::vector<Slot> Slots;
		std::vector<std::uint32_t> FreeSlots;
		std::vector<IdentityBucket> Identities;
		std::vector<ActivityEntry> Activities;
		std::vector<std::uint32_t> FreeActivities;
		std::vector<PartitionState> Partitions;
		std::unordered_map<std::uint32_t, std::string> GameData;
		mutable Diagnostics Metrics;
		std::uint64_t CatalogRevision = 1;
		std::uint64_t NextActivityId = 1;
		std::uint64_t TotalHeapCapacity = 0;
		std::uint32_t NextPartition = 0;
		std::uint32_t RetirementCursor = 0;

		Implementation(Configuration Input, std::uint64_t InputScope) : Limits(Input), Scope(InputScope) {
			if (Scope == 0 || Limits.MaximumRecords == 0 || Limits.MaximumRecords > 1'000'000 ||
				Limits.MaximumPartitions == 0 || Limits.MaximumPartitions > 256 ||
				Limits.MaximumActivities == 0 || Limits.MaximumActivities > 1'000'000 ||
				Limits.MaximumDeliveries == 0 || Limits.MaximumDeliveries > Limits.MaximumActivities ||
				Limits.MaximumQueryResults == 0 || Limits.MaximumQueryResults > 4'096 ||
				Limits.MaximumQueryScans == 0 || Limits.MaximumQueryScans > 1'000'000 ||
				Limits.MaximumGameDataBytes > 1024 * 1024 || !ValidTime(Limits.MaximumAdvanceSeconds) ||
				Limits.MaximumAdvanceSeconds == 0)
				throw std::invalid_argument("[AI:Population] Invalid configuration");
			Slots.reserve(Limits.MaximumRecords);
			FreeSlots.reserve(Limits.MaximumRecords);
			Identities.resize(std::bit_ceil(std::max<std::size_t>(8, std::size_t(Limits.MaximumRecords) * 2)));
			Activities.reserve(Limits.MaximumActivities);
			FreeActivities.reserve(Limits.MaximumActivities);
			Partitions.resize(Limits.MaximumPartitions);
		}

		bool ValidRecord(const RecordValue &Value) const {
			return Value.Partition < Limits.MaximumPartitions && Value.SchemaVersion != 0 &&
				ValidFidelity(Value.SimulationFidelity) && std::isfinite(Value.Position.X) &&
				std::isfinite(Value.Position.Y) && std::isfinite(Value.Position.Z) &&
				((Value.Character.Slot == 0) == (Value.Character.Generation == 0));
		}
		Slot *Resolve(PopulationHandle Handle) {
			if (Metrics.Stopped || Handle.Scope != Scope || Handle.Slot == 0 || Handle.Slot > Slots.size()) return nullptr;
			auto &Found = Slots[Handle.Slot - 1];
			return Found.Alive && Found.Generation == Handle.Generation ? &Found : nullptr;
		}
		const Slot *Resolve(PopulationHandle Handle) const { return const_cast<Implementation *>(this)->Resolve(Handle); }
		std::size_t IdentityHome(IndividualId Key) const {
			return static_cast<std::size_t>(Mix(Key.World) ^ std::rotl(Mix(Key.Value), 23)) & (Identities.size() - 1);
		}
		std::size_t FindIdentity(IndividualId Key, bool) const {
			const auto Mask = Identities.size() - 1;
			auto Position = IdentityHome(Key);
			for (std::size_t Count = 0; Count < Identities.size(); ++Count) {
				++Metrics.IdentityProbeVisits;
				const auto &Bucket = Identities[Position];
				if (Bucket.State == 0) return Position;
				if (Bucket.State == 1 && Bucket.Key == Key) return Position;
				Position = (Position + 1) & Mask;
			}
			return Identities.size();
		}
		void EraseIdentity(IndividualId Key) {
			const auto Mask = Identities.size() - 1;
			auto Hole = FindIdentity(Key, false);
			if (Hole >= Identities.size()) return;
			Identities[Hole] = {};
			auto Next = (Hole + 1) & Mask;
			// Backshift the affected collision cluster; no historical tombstones survive churn.
			for (std::size_t Count = 0; Count < Identities.size() && Identities[Next].State != 0; ++Count) {
				++Metrics.IdentityProbeVisits;
				const auto Home = IdentityHome(Identities[Next].Key);
				if (((Next - Home) & Mask) >= ((Hole - Home) & Mask)) {
					Identities[Hole] = Identities[Next];
					Identities[Next] = {};
					Hole = Next;
					++Metrics.IdentityRelocations;
				}
				Next = (Next + 1) & Mask;
			}
		}
		Status Check(PopulationHandle Handle, std::uint64_t ExpectedRevision, Slot *&Found) {
			if (Metrics.Stopped) return Reject(Status::Stopped);
			Found = Resolve(Handle);
			if (!Found) return Reject(Status::StaleHandle);
			if (ExpectedRevision != Found->Record.Revision) return Reject(Status::RevisionConflict);
			if (Found->Record.Revision == std::numeric_limits<std::uint64_t>::max() ||
				CatalogRevision == std::numeric_limits<std::uint64_t>::max()) return Reject(Status::RevisionExhausted);
			return Status::Ok;
		}
		Status Reject(Status Code) { ++Metrics.RejectedOperations; return Code; }
		void Changed(Slot &Found) { ++Found.Record.Revision; ++CatalogRevision; }
		std::vector<std::uint32_t> &Heap(std::uint32_t Partition, bool Urgent) {
			return Partitions[Partition].Heaps[Urgent ? 1 : 0];
		}
		bool PrepareHeap(std::uint32_t Partition, bool Urgent) {
			auto &Values = Heap(Partition, Urgent);
			if (Values.size() < Values.capacity()) return true;
			const auto Desired = std::min<std::size_t>(Limits.MaximumActivities, std::max<std::size_t>(4, Values.capacity() * 2));
			if (Desired <= Values.capacity() || TotalHeapCapacity + Desired - Values.capacity() >
				std::uint64_t(Limits.MaximumActivities) * 2 + std::uint64_t(Limits.MaximumPartitions) * 8) return false;
			const auto Previous = Values.capacity();
			try { Values.reserve(Desired); } catch (const std::bad_alloc &) { return false; }
			TotalHeapCapacity += Values.capacity() - Previous;
			return true;
		}
		bool Earlier(std::uint32_t Left, std::uint32_t Right) const {
			const auto &A = Activities[Left];
			const auto &B = Activities[Right];
			return A.Spec.DueTime < B.Spec.DueTime || (A.Spec.DueTime == B.Spec.DueTime && A.Id < B.Id);
		}
		void SwapHeap(std::vector<std::uint32_t> &Values, std::size_t A, std::size_t B) {
			std::swap(Values[A], Values[B]);
			Activities[Values[A]].HeapPosition = static_cast<std::uint32_t>(A);
			Activities[Values[B]].HeapPosition = static_cast<std::uint32_t>(B);
		}
		void HeapUp(std::vector<std::uint32_t> &Values, std::size_t Position) {
			while (Position > 0) {
				const auto Parent = (Position - 1) / 2;
				if (!Earlier(Values[Position], Values[Parent])) break;
				SwapHeap(Values, Position, Parent);
				Position = Parent;
			}
		}
		void HeapDown(std::vector<std::uint32_t> &Values, std::size_t Position) {
			while (Position * 2 + 1 < Values.size()) {
				auto Child = Position * 2 + 1;
				if (Child + 1 < Values.size() && Earlier(Values[Child + 1], Values[Child])) ++Child;
				if (!Earlier(Values[Child], Values[Position])) break;
				SwapHeap(Values, Position, Child);
				Position = Child;
			}
		}
		void Push(std::uint32_t Index) {
			auto &Entry = Activities[Index];
			auto &Values = Heap(Entry.Partition, Entry.Spec.Urgent);
			Entry.HeapPosition = static_cast<std::uint32_t>(Values.size());
			Values.push_back(Index);
			HeapUp(Values, Values.size() - 1);
		}
		void Unqueue(std::uint32_t Index) {
			auto &Entry = Activities[Index];
			if (Entry.HeapPosition == Missing) return;
			auto &Values = Heap(Entry.Partition, Entry.Spec.Urgent);
			const auto Position = Entry.HeapPosition;
			SwapHeap(Values, Position, Values.size() - 1);
			Values.pop_back();
			Entry.HeapPosition = Missing;
			if (Position < Values.size()) {
				if (Position > 0 && Earlier(Values[Position], Values[(Position - 1) / 2])) HeapUp(Values, Position);
				else HeapDown(Values, Position);
			}
		}
		void EraseActivity(std::uint32_t Index, bool Cancelled) {
			auto &Entry = Activities[Index];
			if (!Entry.Alive) return;
			Unqueue(Index);
			if (Entry.Claimed) --Metrics.ClaimedActivities;
			auto &Owner = Slots[Entry.Handle.Slot - 1];
			Owner.Activities[Entry.Spec.Kind] = Missing;
			Entry.Alive = false;
			Entry.Claimed = false;
			--Metrics.PendingActivities;
			if (Cancelled) ++Metrics.CancelledActivities;
			FreeActivities.push_back(Index);
		}
		void EraseSlot(std::uint32_t Index) {
			auto &Found = Slots[Index];
			for (const auto Entry : Found.Activities) if (Entry != Missing) EraseActivity(Entry, true);
			EraseIdentity(Found.Record.Individual);
			if (auto Data = GameData.find(Index); Data != GameData.end()) {
				Metrics.GameDataBytes -= Data->second.size();
				GameData.erase(Data);
			}
			Found.Alive = false;
			--Metrics.LiveRecords;
			if (Found.Generation != std::numeric_limits<std::uint32_t>::max()) {
				++Found.Generation;
				FreeSlots.push_back(Index);
			}
			if (CatalogRevision != std::numeric_limits<std::uint64_t>::max()) ++CatalogRevision;
		}
	};

	PopulationRuntime::PopulationRuntime(Configuration Limits, std::uint64_t Scope)
		: State(std::make_unique<Implementation>(Limits, Scope)) {}
	PopulationRuntime::~PopulationRuntime() = default;

	MutationResult PopulationRuntime::Create(IndividualId Individual, const RecordValue &Value) {
		auto &S = *State;
		if (S.Metrics.Stopped) return {S.Reject(Status::Stopped)};
		if (Individual.World == 0 || Individual.Value == 0 || !S.ValidRecord(Value)) return {S.Reject(Status::InvalidArgument)};
		const auto IdentityPosition = S.FindIdentity(Individual, true);
		if (IdentityPosition < S.Identities.size() && S.Identities[IdentityPosition].State == 1)
			return {S.Reject(Status::DuplicateIdentity)};
		if (S.Metrics.LiveRecords >= S.Limits.MaximumRecords || IdentityPosition == S.Identities.size() ||
			(S.FreeSlots.empty() && S.Slots.size() == S.Limits.MaximumRecords)) return {S.Reject(Status::Capacity)};
		if (S.CatalogRevision == std::numeric_limits<std::uint64_t>::max()) return {S.Reject(Status::RevisionExhausted)};
		std::uint32_t Index;
		if (S.FreeSlots.empty()) { Index = static_cast<std::uint32_t>(S.Slots.size()); S.Slots.emplace_back(); }
		else { Index = S.FreeSlots.back(); S.FreeSlots.pop_back(); }
		auto &Found = S.Slots[Index];
		Found.Record = {{S.Scope, Index + 1, Found.Generation}, Individual, 1, 1, Value};
		Found.Alive = true;
		Found.Activities.fill(Missing);
		S.Identities[IdentityPosition] = {Individual, Index, 1};
		++S.Metrics.LiveRecords;
		++S.CatalogRevision;
		return {Status::Ok, Found.Record.Handle, Found.Record.Revision};
	}

	std::optional<IndividualRecord> PopulationRuntime::Get(PopulationHandle Handle) const {
		if (const auto *Found = State->Resolve(Handle)) return Found->Record;
		return std::nullopt;
	}
	std::optional<IndividualRecord> PopulationRuntime::Find(IndividualId Individual) const {
		if (State->Metrics.Stopped) return std::nullopt;
		const auto Position = State->FindIdentity(Individual, false);
		if (Position >= State->Identities.size() || State->Identities[Position].State != 1 ||
			State->Identities[Position].Key != Individual) return std::nullopt;
		return State->Slots[State->Identities[Position].SlotIndex].Record;
	}

	MutationResult PopulationRuntime::Update(PopulationHandle Handle, std::uint64_t ExpectedRevision, const RecordValue &Value) {
		auto &S = *State;
		Implementation::Slot *Found = nullptr;
		const auto Checked = S.Check(Handle, ExpectedRevision, Found);
		if (Checked != Status::Ok) return {Checked};
		if (!S.ValidRecord(Value)) return {S.Reject(Status::InvalidArgument), Handle, Found->Record.Revision};
		if (Value.Partition != Found->Record.Value.Partition) {
			const auto Transferred = Transfer(Handle, ExpectedRevision, Value.Partition);
			if (Transferred.Code != Status::Ok) return Transferred;
			// The combined value update is one logical revision, including transfer.
			Found->Record.Value = Value;
			return {Status::Ok, Handle, Found->Record.Revision};
		}
		if (Value != Found->Record.Value) { Found->Record.Value = Value; S.Changed(*Found); }
		return {Status::Ok, Handle, Found->Record.Revision};
	}
	MutationResult PopulationRuntime::Remove(PopulationHandle Handle, std::uint64_t ExpectedRevision) {
		Implementation::Slot *Found = nullptr;
		const auto Checked = State->Check(Handle, ExpectedRevision, Found);
		if (Checked != Status::Ok) return {Checked};
		const auto Revision = Found->Record.Revision + 1;
		State->EraseSlot(Handle.Slot - 1);
		return {Status::Ok, Handle, Revision};
	}
	MutationResult PopulationRuntime::Transfer(PopulationHandle Handle, std::uint64_t ExpectedRevision, std::uint32_t Partition) {
		auto &S = *State;
		Implementation::Slot *Found = nullptr;
		const auto Checked = S.Check(Handle, ExpectedRevision, Found);
		if (Checked != Status::Ok) return {Checked};
		if (Partition >= S.Limits.MaximumPartitions) return {S.Reject(Status::InvalidArgument)};
		if (Partition == Found->Record.Value.Partition) return {Status::Ok, Handle, Found->Record.Revision};
		if (Found->Record.OwnershipEpoch == std::numeric_limits<std::uint64_t>::max())
			return {S.Reject(Status::RevisionExhausted)};
		// Reserve all destination storage before changing the committed owner.
		std::array<std::uint32_t, 2> Needed{};
		for (const auto Index : Found->Activities) if (Index != Missing) {
			const auto &Entry = S.Activities[Index];
			if (Entry.Attempt == std::numeric_limits<std::uint64_t>::max()) return {S.Reject(Status::RevisionExhausted)};
			++Needed[Entry.Spec.Urgent ? 1 : 0];
		}
		for (std::size_t Priority = 0; Priority < 2; ++Priority) {
			auto &Values = S.Heap(Partition, Priority != 0);
			if (Values.size() + Needed[Priority] > Values.capacity()) {
				const auto Desired = std::max(Values.size() + Needed[Priority], std::max<std::size_t>(4, Values.capacity() * 2));
				if (S.TotalHeapCapacity + Desired - Values.capacity() > std::uint64_t(S.Limits.MaximumActivities) * 2 +
					std::uint64_t(S.Limits.MaximumPartitions) * 8) return {S.Reject(Status::Capacity)};
				const auto Previous = Values.capacity();
				try { Values.reserve(Desired); } catch (const std::bad_alloc &) { return {S.Reject(Status::Capacity)}; }
				S.TotalHeapCapacity += Values.capacity() - Previous;
			}
		}
		for (const auto Index : Found->Activities) if (Index != Missing) {
			auto &Entry = S.Activities[Index];
			S.Unqueue(Index);
			if (Entry.Claimed) { Entry.Claimed = false; --S.Metrics.ClaimedActivities; }
			Entry.Partition = Partition;
			++Entry.Attempt;
			S.Push(Index);
		}
		Found->Record.Value.Partition = Partition;
		++Found->Record.OwnershipEpoch;
		S.Changed(*Found);
		return {Status::Ok, Handle, Found->Record.Revision};
	}

	MutationResult PopulationRuntime::SetGameData(PopulationHandle Handle, std::uint64_t ExpectedRevision, std::string_view Bytes) {
		auto &S = *State;
		Implementation::Slot *Found = nullptr;
		const auto Checked = S.Check(Handle, ExpectedRevision, Found);
		if (Checked != Status::Ok) return {Checked};
		const auto Index = Handle.Slot - 1;
		const auto Previous = S.GameData.find(Index);
		const auto OldSize = Previous == S.GameData.end() ? 0 : Previous->second.size();
		if (Bytes.size() > S.Limits.MaximumGameDataBytes ||
			S.Metrics.GameDataBytes - OldSize + Bytes.size() > S.Limits.MaximumTotalGameDataBytes)
			return {S.Reject(Status::Capacity), Handle, Found->Record.Revision};
		if ((Previous == S.GameData.end() && Bytes.empty()) || (Previous != S.GameData.end() && Previous->second == Bytes))
			return {Status::Ok, Handle, Found->Record.Revision};
		try {
			if (Bytes.empty()) S.GameData.erase(Index);
			else {
				std::string Candidate(Bytes);
				S.GameData.insert_or_assign(Index, std::move(Candidate));
			}
		} catch (const std::bad_alloc &) { return {S.Reject(Status::Capacity), Handle, Found->Record.Revision}; }
		S.Metrics.GameDataBytes = S.Metrics.GameDataBytes - OldSize + Bytes.size();
		S.Changed(*Found);
		return {Status::Ok, Handle, Found->Record.Revision};
	}
	std::optional<std::string> PopulationRuntime::GetGameData(PopulationHandle Handle) const {
		if (!State->Resolve(Handle)) return std::nullopt;
		const auto Found = State->GameData.find(Handle.Slot - 1);
		return Found == State->GameData.end() ? std::string{} : Found->second;
	}

	ActivityResult PopulationRuntime::Schedule(PopulationHandle Handle, std::uint64_t ExpectedRevision, const ActivitySpec &Activity) {
		auto &S = *State;
		Implementation::Slot *Found = nullptr;
		const auto Checked = S.Check(Handle, ExpectedRevision, Found);
		if (Checked != Status::Ok) return {Checked};
		if (Activity.Kind >= ActivityKindCount || !ValidTime(Activity.DueTime)) return {S.Reject(Status::InvalidArgument)};
		const auto Previous = Found->Activities[Activity.Kind];
		if (Previous != Missing && (!Activity.Replaceable || !S.Activities[Previous].Spec.Replaceable))
			return {S.Reject(Status::ActivityExists)};
		if (Previous == Missing && S.Metrics.PendingActivities >= S.Limits.MaximumActivities)
			return {S.Reject(Status::QueueFull)};
		if (S.NextActivityId == std::numeric_limits<std::uint64_t>::max()) return {S.Reject(Status::RevisionExhausted)};
		const bool ReusesQueuedPlace = Previous != Missing && !S.Activities[Previous].Claimed &&
			S.Activities[Previous].Spec.Urgent == Activity.Urgent;
		if (!ReusesQueuedPlace && !S.PrepareHeap(Found->Record.Value.Partition, Activity.Urgent))
			return {S.Reject(Status::Capacity)};
		std::uint32_t Index;
		if (Previous != Missing) {
			Index = Previous;
			S.Unqueue(Index);
			if (S.Activities[Index].Claimed) --S.Metrics.ClaimedActivities;
			++S.Metrics.ReplacedActivities;
		} else if (!S.FreeActivities.empty()) {
			Index = S.FreeActivities.back();
			S.FreeActivities.pop_back();
			++S.Metrics.PendingActivities;
		} else {
			Index = static_cast<std::uint32_t>(S.Activities.size());
			S.Activities.emplace_back();
			++S.Metrics.PendingActivities;
		}
		auto &Entry = S.Activities[Index];
		Entry = {Handle, Activity, S.NextActivityId++, 0, Found->Record.Value.Partition, Missing, true, false};
		Found->Activities[Activity.Kind] = Index;
		S.Push(Index);
		S.Changed(*Found);
		return {Status::Ok, Entry.Id};
	}
	std::vector<ActivityView> PopulationRuntime::GetActivities(PopulationHandle Handle) const {
		std::vector<ActivityView> Result;
		const auto *Found = State->Resolve(Handle);
		if (!Found) return Result;
		for (const auto Index : Found->Activities) if (Index != Missing) {
			const auto &Entry = State->Activities[Index];
			Result.push_back({Entry.Id, Entry.Spec, Entry.Claimed});
		}
		return Result;
	}
	Status PopulationRuntime::Cancel(PopulationHandle Handle, std::uint8_t Kind, std::uint64_t ExpectedActivityId) {
		auto &S = *State;
		if (S.Metrics.Stopped) return S.Reject(Status::Stopped);
		auto *Found = S.Resolve(Handle);
		if (!Found) return S.Reject(Status::StaleHandle);
		if (Kind >= ActivityKindCount) return S.Reject(Status::InvalidArgument);
		const auto Index = Found->Activities[Kind];
		if (Index == Missing) return Status::NotFound;
		if (ExpectedActivityId != 0 && S.Activities[Index].Id != ExpectedActivityId)
			return S.Reject(Status::StaleDelivery);
		if (Found->Record.Revision == std::numeric_limits<std::uint64_t>::max() ||
			S.CatalogRevision == std::numeric_limits<std::uint64_t>::max()) return S.Reject(Status::RevisionExhausted);
		S.EraseActivity(Index, true);
		S.Changed(*Found);
		return Status::Ok;
	}
	Status PopulationRuntime::Advance(double DeltaSeconds, bool Paused) {
		auto &S = *State;
		if (S.Metrics.Stopped) return S.Reject(Status::Stopped);
		if (!ValidTime(DeltaSeconds) || DeltaSeconds > S.Limits.MaximumAdvanceSeconds ||
			S.Metrics.SimulationTime > MaximumTime - DeltaSeconds) return S.Reject(Status::InvalidArgument);
		S.Metrics.Paused = Paused;
		if (!Paused) S.Metrics.SimulationTime += DeltaSeconds;
		return Status::Ok;
	}

	ServiceResult PopulationRuntime::Acquire(const ServiceBudget &Budget) {
		auto &S = *State;
		ServiceResult Result;
		if (S.Metrics.Stopped) { Result.Code = S.Reject(Status::Stopped); return Result; }
		if (S.Metrics.Paused) { Result.Code = Status::Paused; return Result; }
		if (Budget.MaximumEvents > S.Limits.MaximumDeliveries || Budget.MaximumSelectionVisits > 1'000'000) {
			Result.Code = S.Reject(Status::InvalidArgument); return Result;
		}
		if (Budget.MaximumEvents == 0 || Budget.MaximumSelectionVisits == 0 || Budget.MaximumNanoseconds == 0) {
			Result.Deferred = S.Metrics.PendingActivities != 0; return Result;
		}
		const auto Started = std::chrono::steady_clock::now();
		Result.Events.reserve(Budget.MaximumEvents);
		std::uint32_t EmptyVisits = 0;
		while (Result.Events.size() < Budget.MaximumEvents && Result.SelectionVisits < Budget.MaximumSelectionVisits &&
			S.Metrics.ClaimedActivities < S.Limits.MaximumDeliveries) {
			if (std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - Started).count() >=
				static_cast<std::int64_t>(std::min<std::uint64_t>(Budget.MaximumNanoseconds,
					std::numeric_limits<std::int64_t>::max()))) break;
			const auto Partition = S.NextPartition;
			S.NextPartition = (S.NextPartition + 1) % S.Limits.MaximumPartitions;
			++Result.SelectionVisits;
			++S.Metrics.SelectionVisits;
			// At least every fourth selected service prefers ordinary work, independent of urgent arrivals.
			const bool PreferUrgent = S.Partitions[Partition].OrdinaryCounter % 4 != 3;
			auto *Chosen = &S.Heap(Partition, PreferUrgent);
			if (Chosen->empty() || S.Activities[Chosen->front()].Spec.DueTime > S.Metrics.SimulationTime)
				Chosen = &S.Heap(Partition, !PreferUrgent);
			if (Chosen->empty() || S.Activities[Chosen->front()].Spec.DueTime > S.Metrics.SimulationTime) {
				if (++EmptyVisits >= S.Limits.MaximumPartitions) break;
				continue;
			}
			EmptyVisits = 0;
			++S.Partitions[Partition].OrdinaryCounter;
			const auto Index = Chosen->front();
			auto &Entry = S.Activities[Index];
			if (Entry.Attempt == std::numeric_limits<std::uint64_t>::max()) {
				Result.Code = S.Reject(Status::RevisionExhausted); break;
			}
			const auto *Owner = S.Resolve(Entry.Handle);
			if (!Owner) { Result.Code = S.Reject(Status::StaleHandle); break; }
			S.Unqueue(Index);
			Entry.Claimed = true;
			++Entry.Attempt;
			++S.Metrics.ClaimedActivities;
			S.Metrics.MaximumLateness = std::max(S.Metrics.MaximumLateness, S.Metrics.SimulationTime - Entry.Spec.DueTime);
			Result.Events.push_back({Entry.Handle, Owner->Record.Individual, Entry.Id, Entry.Attempt,
				Owner->Record.OwnershipEpoch, Owner->Record.Revision, Entry.Partition, Entry.Spec, S.Metrics.SimulationTime});
		}
		Result.Deferred = S.Metrics.PendingActivities > S.Metrics.ClaimedActivities;
		return Result;
	}

	Status PopulationRuntime::Complete(const ActivityDelivery &Delivery, Disposition Outcome, double RetryDueTime) {
		auto &S = *State;
		if (S.Metrics.Stopped) return S.Reject(Status::Stopped);
		auto *Owner = S.Resolve(Delivery.Handle);
		const auto Stale = [&] { ++S.Metrics.StaleCompletions; return S.Reject(Status::StaleDelivery); };
		if (!Owner || Delivery.Activity.Kind >= ActivityKindCount || Owner->Record.OwnershipEpoch != Delivery.OwnershipEpoch ||
			Owner->Record.Individual != Delivery.Individual || Owner->Record.Value.Partition != Delivery.Partition) return Stale();
		const auto Index = Owner->Activities[Delivery.Activity.Kind];
		if (Index == Missing) return Stale();
		auto &Entry = S.Activities[Index];
		if (!Entry.Claimed || Entry.Id != Delivery.ActivityId || Entry.Attempt != Delivery.Attempt) return Stale();
		if (Outcome != Disposition::Complete && Outcome != Disposition::Cancel && Outcome != Disposition::Retry)
			return S.Reject(Status::InvalidArgument);
		if (Owner->Record.Revision == std::numeric_limits<std::uint64_t>::max() ||
			S.CatalogRevision == std::numeric_limits<std::uint64_t>::max()) return S.Reject(Status::RevisionExhausted);
		if (Outcome == Disposition::Retry) {
			if (!ValidTime(RetryDueTime)) return S.Reject(Status::InvalidArgument);
			if (!S.PrepareHeap(Entry.Partition, Entry.Spec.Urgent)) return S.Reject(Status::Capacity);
			Entry.Spec.DueTime = RetryDueTime;
			Entry.Claimed = false;
			--S.Metrics.ClaimedActivities;
			S.Push(Index);
		} else {
			S.EraseActivity(Index, Outcome == Disposition::Cancel);
			if (Outcome == Disposition::Complete) ++S.Metrics.CompletedActivities;
		}
		S.Changed(*Owner);
		return Status::Ok;
	}

	QueryResult PopulationRuntime::Query(const QueryFilter &Filter, QueryCursor Cursor, std::uint32_t Limit,
		std::uint32_t MaximumScans) const {
		const auto &S = *State;
		QueryResult Result;
		if (S.Metrics.Stopped) { Result.Code = Status::Stopped; return Result; }
		if (Limit == 0 || Limit > S.Limits.MaximumQueryResults || MaximumScans == 0 ||
			MaximumScans > S.Limits.MaximumQueryScans || (Filter.Partition && *Filter.Partition >= S.Limits.MaximumPartitions) ||
			(Filter.SimulationFidelity && !ValidFidelity(*Filter.SimulationFidelity))) {
			Result.Code = Status::InvalidArgument; return Result;
		}
		if (Cursor.Scope == 0 && Cursor.CatalogRevision == 0 && Cursor.NextSlot == 0 && !Cursor.CapturedFilter)
			Cursor = {S.Scope, S.CatalogRevision, 0, Filter};
		if (Cursor.Scope != S.Scope || Cursor.CatalogRevision != S.CatalogRevision || Cursor.NextSlot > S.Slots.size() ||
			!Cursor.CapturedFilter || *Cursor.CapturedFilter != Filter) {
			Result.Code = Status::CursorStale; return Result;
		}
		Result.Records.reserve(Limit);
		while (Cursor.NextSlot < S.Slots.size() && Result.Scanned < MaximumScans && Result.Records.size() < Limit) {
			const auto &Found = S.Slots[Cursor.NextSlot++];
			++Result.Scanned;
			if (!Found.Alive) continue;
			const auto &Value = Found.Record.Value;
			if ((Filter.Partition && *Filter.Partition != Value.Partition) || (Filter.Group && *Filter.Group != Value.Group) ||
				(Filter.SimulationFidelity && *Filter.SimulationFidelity != Value.SimulationFidelity) ||
				(Filter.HasCharacter && *Filter.HasCharacter != (Value.Character.Slot != 0))) continue;
			Result.Records.push_back(Found.Record);
		}
		Result.Next = Cursor;
		Result.Complete = Cursor.NextSlot == S.Slots.size();
		return Result;
	}
	Diagnostics PopulationRuntime::GetDiagnostics() const {
		auto Result = State->Metrics;
		Result.OwnedCapacityBytes = State->Slots.capacity() * sizeof(Implementation::Slot) +
			State->FreeSlots.capacity() * sizeof(std::uint32_t) + State->Identities.capacity() * sizeof(Implementation::IdentityBucket) +
			State->Activities.capacity() * sizeof(Implementation::ActivityEntry) + State->FreeActivities.capacity() * sizeof(std::uint32_t) +
			State->Partitions.capacity() * sizeof(Implementation::PartitionState) + State->TotalHeapCapacity * sizeof(std::uint32_t);
		return Result;
	}
	const Configuration &PopulationRuntime::GetConfiguration() const { return State->Limits; }
	void PopulationRuntime::Shutdown() { State->Metrics.Stopped = true; }
	std::uint32_t PopulationRuntime::Retire(std::uint32_t MaximumRecords) {
		auto &S = *State;
		if (!S.Metrics.Stopped) return 0;
		std::uint32_t Retired = 0;
		for (std::uint32_t Scanned = 0; Scanned < MaximumRecords && S.RetirementCursor < S.Slots.size(); ++Scanned) {
			const auto Index = S.RetirementCursor++;
			if (S.Slots[Index].Alive) { S.EraseSlot(Index); ++Retired; }
		}
		return Retired;
	}
}
