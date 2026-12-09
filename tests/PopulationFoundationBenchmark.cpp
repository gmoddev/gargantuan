#include "gargantuan/population/PopulationRuntime.hpp"
#include "gargantuan/population/GameplayZones.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <new>
#include <numeric>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

// Requested C++ allocation bytes are distinct from allocator overhead and OS
// private commit. This isolated executable measures both; it does not estimate
// total memory from sizeof(IndividualRecord).
namespace AllocationTracking {
struct alignas(std::max_align_t) Header { std::size_t Bytes; };
std::atomic<std::uint64_t> Calls = 0;
std::atomic<std::uint64_t> LiveBytes = 0;
}

void *operator new(std::size_t Bytes) {
	if (Bytes > static_cast<std::size_t>(-1) - sizeof(AllocationTracking::Header)) throw std::bad_alloc();
	auto *Header = static_cast<AllocationTracking::Header *>(std::malloc(sizeof(AllocationTracking::Header) + Bytes));
	if (!Header) throw std::bad_alloc();
	Header->Bytes = Bytes;
	++AllocationTracking::Calls;
	AllocationTracking::LiveBytes += Bytes;
	return Header + 1;
}
void operator delete(void *Pointer) noexcept {
	if (!Pointer) return;
	auto *Header = static_cast<AllocationTracking::Header *>(Pointer) - 1;
	AllocationTracking::LiveBytes -= Header->Bytes;
	std::free(Header);
}
void *operator new[](std::size_t Bytes) { return ::operator new(Bytes); }
void operator delete[](void *Pointer) noexcept { ::operator delete(Pointer); }
void operator delete(void *Pointer, std::size_t) noexcept { ::operator delete(Pointer); }
void operator delete[](void *Pointer, std::size_t) noexcept { ::operator delete(Pointer); }

namespace {
using namespace gargantuan::population;
using Clock = std::chrono::steady_clock;

std::uint64_t PrivateBytes() {
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS_EX Value{};
	if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&Value), sizeof(Value)))
		return Value.PrivateUsage;
#endif
	return 0;
}

template <class Function> double Microseconds(Function &&Operation) {
	const auto Start = Clock::now();
	Operation();
	return std::chrono::duration<double, std::micro>(Clock::now() - Start).count();
}

void Require(bool Condition) {
	if (!Condition) throw std::runtime_error("[AI:Benchmark] Workload did not satisfy the runtime contract");
}

double Percentile(const std::vector<double> &Sorted, double Fraction) {
	return Sorted[std::min(Sorted.size() - 1, static_cast<std::size_t>(Fraction * (Sorted.size() - 1)))];
}

void Run(std::uint32_t Count, std::uint32_t Active) {
	Require(Count > 0 && Active <= Count);
	std::vector<PopulationHandle> Handles;
	Handles.reserve(Count);
	std::vector<double> ServiceTimes;
	ServiceTimes.reserve(300);
	const auto PrivateBefore = PrivateBytes();
	const auto AllocationBefore = AllocationTracking::Calls.load();
	const auto RequestedBefore = AllocationTracking::LiveBytes.load();
	Configuration Limits;
	Limits.MaximumRecords = Count;
	Limits.MaximumPartitions = 4;
	Limits.MaximumActivities = std::max<std::uint32_t>(64, Active * ActivityKindCount);
	Limits.MaximumDeliveries = std::min<std::uint32_t>(128, Limits.MaximumActivities);
	auto Runtime = std::make_unique<PopulationRuntime>(Limits, 91);
	const double Creation = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Count; ++Index) {
			RecordValue Value;
			Value.Template = 1;
			Value.Group = Index % 16;
			Value.Partition = Index % 4;
			Value.Position = {static_cast<double>(Index), 0, 0};
			Value.SimulationFidelity = Index < Active ? Fidelity::Abstract : Fidelity::Dormant;
			const auto Result = Runtime->Create({43, Index + 1}, Value);
			Require(Result.Code == Status::Ok);
			Handles.push_back(Result.Handle);
		}
	});
	const auto RecordDiagnostics = Runtime->GetDiagnostics();
	const auto PrivatePopulated = PrivateBytes();
	const auto RequestedPopulated = AllocationTracking::LiveBytes.load() - RequestedBefore;
	const auto CreationAllocations = AllocationTracking::Calls.load() - AllocationBefore;
	std::uint64_t Checksum = 0;
	const double Sequential = Microseconds([&] {
		for (const auto Handle : Handles) Checksum += Runtime->Get(Handle)->Individual.Value;
	});
	const double IdentityLookup = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Count; ++Index) {
			const auto Record = Runtime->Find({43, Index + 1});
			Require(Record.has_value());
			Checksum += Record->Revision;
		}
	});
	std::uint64_t RandomState = 102030405;
	const double RandomLookup = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Count; ++Index) {
			RandomState = RandomState * 6364136223846793005ULL + 1442695040888963407ULL;
			Checksum += Runtime->Get(Handles[(RandomState >> 16) % Count])->Individual.Value;
		}
	});
	const auto Mutations = std::min<std::uint32_t>(Count, 1000);
	const double Mutation = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Mutations; ++Index) {
			const auto Record = *Runtime->Get(Handles[Index]);
			auto Value = Record.Value;
			Value.Position.X += 0.5;
			Require(Runtime->Update(Record.Handle, Record.Revision, Value).Code == Status::Ok);
		}
	});
	const double Transfer = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Mutations; ++Index) {
			const auto Record = *Runtime->Get(Handles[Index]);
			Require(Runtime->Transfer(Record.Handle, Record.Revision, (Record.Value.Partition + 1) % 4).Code == Status::Ok);
		}
	});
	const double Cancellation = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Mutations; ++Index) {
			const auto Record = *Runtime->Get(Handles[Index]);
			Require(Runtime->Schedule(Record.Handle, Record.Revision, {.Kind = 1, .DueTime = 1000}).Code == Status::Ok);
			Require(Runtime->Cancel(Record.Handle, 1) == Status::Ok);
		}
	});
	const double PagedIteration = Microseconds([&] {
		QueryCursor Cursor;
		for (;;) {
			const auto Page = Runtime->Query({}, Cursor, 256, 4096);
			Require(Page.Code == Status::Ok);
			for (const auto &Record : Page.Records) Checksum += Record.Individual.Value;
			if (Page.Complete) break;
			Cursor = Page.Next;
		}
	});
	GameplayZones Zones;
	const double ZoneDefinition = Microseconds([&] {
		for (std::uint64_t Index = 1; Index <= GameplayZones::MaximumZones; ++Index) {
			const double Width = static_cast<double>(Count) / 4;
			Require(Zones.Put({Index, Index % 2 == 0 ? ZoneShape::Box : ZoneShape::Sphere,
				{static_cast<double>(Index % 4) * Width, 0, 0}, {Width, Width, Width}}, Zones.GetRevision()) == Status::Ok);
		}
	});
	const double ZoneMembership = Microseconds([&] {
		for (const auto Handle : Handles)
			Checksum += std::popcount(Zones.GetMembership(Runtime->Get(Handle)->Value.Position).Bits);
	});
	const double ZoneQuery = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Mutations; ++Index)
			Checksum += Zones.GetIds(Zones.GetMembership(Runtime->Get(Handles[Index])->Value.Position)).size();
	});
	for (std::uint32_t Index = 0; Index < Active; ++Index) {
		const auto Record = *Runtime->Get(Handles[Index]);
		Require(Runtime->Schedule(Record.Handle, Record.Revision, {.Kind = 0, .DueTime = 0, .Payload = Index}).Code == Status::Ok);
	}
	std::uint64_t Served = 0;
	std::uint64_t SelectionVisits = 0;
	std::uint64_t MaximumPending = 0;
	const auto ServiceAllocationsBefore = AllocationTracking::Calls.load();
	for (std::size_t Turn = 0; Turn < 300; ++Turn) {
		ServiceTimes.push_back(Microseconds([&] {
			Require(Runtime->Advance(1.0 / 60) == Status::Ok);
			const auto Service = Runtime->Acquire({.MaximumEvents = Limits.MaximumDeliveries, .MaximumSelectionVisits = 1024, .MaximumNanoseconds = 1'000'000});
			Require(Service.Code == Status::Ok);
			SelectionVisits += Service.SelectionVisits;
			for (const auto &Event : Service.Events) {
				++Served;
				Require(Runtime->Complete(Event, Disposition::Retry, Event.ServiceTime + 0.1) == Status::Ok);
			}
			MaximumPending = std::max(MaximumPending, Runtime->GetDiagnostics().PendingActivities);
		}));
	}
	const auto ServiceAllocations = AllocationTracking::Calls.load() - ServiceAllocationsBefore;
	const auto Final = Runtime->GetDiagnostics();
	std::sort(ServiceTimes.begin(), ServiceTimes.end());
	const double Removal = Microseconds([&] {
		for (std::uint32_t Index = 0; Index < Mutations; ++Index) {
			const auto Record = *Runtime->Get(Handles[Index]);
			Require(Runtime->Remove(Record.Handle, Record.Revision).Code == Status::Ok);
		}
	});
	const double Retirement = Microseconds([&] {
		Runtime->Shutdown();
		for (std::size_t Turn = 0; Runtime->GetDiagnostics().LiveRecords > 0; ++Turn) {
			Require(Turn <= Count);
			(void)Runtime->Retire(256);
		}
	});
	Runtime.reset();
	const auto PrivateRetired = PrivateBytes();
	const auto RequestedRetired = AllocationTracking::LiveBytes.load();
	Require(RequestedRetired == RequestedBefore);
	std::cout << std::fixed << std::setprecision(3)
		<< "{\"Population\":" << Count << ",\"Active\":" << Active << ",\"PhysicalCharacters\":0"
		<< ",\"CreationMicroseconds\":" << Creation << ",\"SequentialLookupMicroseconds\":" << Sequential
		<< ",\"DurableLookupMicroseconds\":" << IdentityLookup << ",\"RandomLookupMicroseconds\":" << RandomLookup
		<< ",\"MutationCount\":" << Mutations << ",\"MutationMicroseconds\":" << Mutation
		<< ",\"PartitionTransferMicroseconds\":" << Transfer << ",\"ScheduleCancelMicroseconds\":" << Cancellation
		<< ",\"PagedIterationMicroseconds\":" << PagedIteration
		<< ",\"ZoneCount\":64,\"ZoneDefinitionMicroseconds\":" << ZoneDefinition
		<< ",\"ZoneMembershipQueries\":" << Count << ",\"ZoneMembershipMicroseconds\":" << ZoneMembership
		<< ",\"ZoneIdQueryCount\":" << Mutations << ",\"ZoneIdQueryMicroseconds\":" << ZoneQuery
		<< ",\"PopulationTurnP50Microseconds\":" << Percentile(ServiceTimes, 0.50)
		<< ",\"PopulationTurnP95Microseconds\":" << Percentile(ServiceTimes, 0.95)
		<< ",\"PopulationTurnP99Microseconds\":" << Percentile(ServiceTimes, 0.99)
		<< ",\"PopulationTurnMaxMicroseconds\":" << ServiceTimes.back()
		<< ",\"CreationAllocationCalls\":" << CreationAllocations << ",\"ServiceAllocationCalls\":" << ServiceAllocations
		<< ",\"RuntimeRequestedAllocationBytes\":" << RequestedPopulated << ",\"OwnedCapacityBytes\":" << RecordDiagnostics.OwnedCapacityBytes
		<< ",\"ProcessPrivateBeforeBytes\":" << PrivateBefore << ",\"ProcessPrivatePopulatedBytes\":" << PrivatePopulated
		<< ",\"ProcessPrivateRetiredBytes\":" << PrivateRetired << ",\"RequestedBytesReturnedToBaseline\":true"
		<< ",\"ServedAttempts\":" << Served << ",\"SelectionVisits\":" << SelectionVisits
		<< ",\"MaximumPending\":" << MaximumPending << ",\"MaximumLatenessSeconds\":" << Final.MaximumLateness
		<< ",\"RemovalMicroseconds\":" << Removal << ",\"RetirementMicroseconds\":" << Retirement
		<< ",\"Checksum\":" << Checksum << "}\n";
}
} // namespace

int main(int ArgumentCount, char **Arguments) {
	try {
		if (ArgumentCount == 3) Run(static_cast<std::uint32_t>(std::stoul(Arguments[1])), static_cast<std::uint32_t>(std::stoul(Arguments[2])));
		else if (ArgumentCount == 1)
			for (const auto Count : {100U, 1000U, 10000U, 50000U, 100000U})
				for (const auto Active : {0U, 10U, 100U}) Run(Count, Active);
		else throw std::invalid_argument("[AI:Benchmark] Expected optional Population Active arguments");
	} catch (const std::exception &Error) {
		std::cerr << Error.what() << '\n';
		return 1;
	}
	return 0;
}
