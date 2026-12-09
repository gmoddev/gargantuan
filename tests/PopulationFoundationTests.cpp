#include "gargantuan/population/PopulationRuntime.hpp"
#include "gargantuan/population/GameplayZones.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace gargantuan::population;
int Failures = 0;
int Checks = 0;

void Check(bool Condition, const char *Message) {
	++Checks;
	if (Condition) return;
	++Failures;
	std::cerr << "[AI:Qualification] FAIL " << Message << '\n';
}

Configuration Limits(std::uint32_t Records = 128) {
	Configuration Value;
	Value.MaximumRecords = Records;
	Value.MaximumPartitions = 4;
	Value.MaximumActivities = Records * ActivityKindCount;
	Value.MaximumDeliveries = std::min<std::uint32_t>(128, Value.MaximumActivities);
	Value.MaximumQueryResults = 64;
	Value.MaximumQueryScans = 128;
	return Value;
}

PopulationHandle Create(PopulationRuntime &Runtime, std::uint64_t Value, std::uint32_t Partition = 0,
	Fidelity SimulationFidelity = Fidelity::Abstract) {
	RecordValue Record;
	Record.Partition = Partition;
	Record.SimulationFidelity = SimulationFidelity;
	Record.Position = {static_cast<double>(Value), 0, 0};
	const auto Result = Runtime.Create({71, Value}, Record);
	Check(Result.Code == Status::Ok, "fixture individual creation");
	return Result.Handle;
}

std::uint64_t Revision(PopulationRuntime &Runtime, PopulationHandle Handle) {
	const auto Record = Runtime.Get(Handle);
	Check(Record.has_value(), "fixture handle is live");
	return Record ? Record->Revision : 0;
}

ServiceBudget Budget(std::uint32_t Count = 16) {
	return {.MaximumEvents = Count, .MaximumSelectionVisits = 1024, .MaximumNanoseconds = 50'000'000};
}

void TestIdentityAndMutation() {
	PopulationRuntime Runtime(Limits(2), 101);
	const auto First = Create(Runtime, 1);
	const auto Second = Create(Runtime, 2);
	Check(Runtime.Create({71, 1}).Code == Status::DuplicateIdentity, "duplicate durable identity rejected");
	Check(Runtime.Create({71, 3}).Code == Status::Capacity, "record capacity rejects excessive admission");
	const auto Original = *Runtime.Get(First);
	RecordValue Changed = Original.Value;
	Changed.Position = {8, 9, 10};
	Changed.Character = {44, 7};
	Changed.SimulationFidelity = Fidelity::Full;
	Check(Runtime.Update(First, Original.Revision + 1, Changed).Code == Status::RevisionConflict,
		"optimistic mutation rejects stale record revision");
	Check(Runtime.Get(First)->Value == Original.Value, "rejected mutation leaves state unchanged");
	const auto Updated = Runtime.Update(First, Original.Revision, Changed);
	Check(Updated.Code == Status::Ok && Updated.Revision > Original.Revision, "successful mutation advances revision");
	Check(Runtime.Get(First)->Individual == Original.Individual, "Character association and fidelity preserve durable identity");
	Changed.Position.X = std::numeric_limits<double>::quiet_NaN();
	Check(Runtime.Update(First, Updated.Revision, Changed).Code == Status::InvalidArgument,
		"nonfinite logical position rejected");
	Check(Runtime.Get(First)->Revision == Updated.Revision, "invalid mutation does not advance revision");
	PopulationHandle Foreign = First;
	++Foreign.Scope;
	Check(!Runtime.Get(Foreign), "runtime handle from another population scope rejected");
	Check(Runtime.Remove(First, Updated.Revision).Code == Status::Ok, "individual removal succeeds");
	Check(!Runtime.Get(First), "removed handle immediately invalid");
	const auto Replacement = Create(Runtime, 3);
	Check(Replacement != First, "slot reuse cannot repeat runtime identity");
	Check(!Runtime.Get(First) && Runtime.Get(Replacement)->Individual.Value == 3, "old handle cannot resolve replacement");
	Check(Runtime.Find({71, 2})->Handle == Second, "durable identity lookup resolves existing runtime record");
	Check(!Runtime.Find({71, 1}), "removed durable identity is absent from live lookup");
}

void TestGameDataBounds() {
	auto ConfigurationValue = Limits(3);
	ConfigurationValue.MaximumGameDataBytes = 8;
	ConfigurationValue.MaximumTotalGameDataBytes = 12;
	PopulationRuntime Runtime(ConfigurationValue, 102);
	const auto First = Create(Runtime, 1);
	const auto Second = Create(Runtime, 2);
	Check(Runtime.SetGameData(First, Revision(Runtime, First), "value123").Code == Status::Ok, "bounded game-owned bytes accepted");
	Check(Runtime.GetGameData(First) == std::optional<std::string>("value123"), "game-owned bytes round trip");
	Check(Runtime.SetGameData(Second, Revision(Runtime, Second), "value123").Code == Status::Capacity,
		"aggregate game data bound enforced");
	Check(Runtime.SetGameData(Second, Revision(Runtime, Second), "123456789").Code == Status::Capacity,
		"per-record game data bound enforced");
	Check(Runtime.SetGameData(First, Revision(Runtime, First), "").Code == Status::Ok, "game-owned data can retire");
	Check(Runtime.SetGameData(Second, Revision(Runtime, Second), "value123").Code == Status::Ok,
		"retiring game data returns capacity");
}

void TestTimeAndDisposition() {
	PopulationRuntime Runtime(Limits(), 103);
	const auto Handle = Create(Runtime, 1);
	const auto Scheduled = Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 0, .DueTime = 1, .Payload = 911});
	Check(Scheduled.Code == Status::Ok, "discrete activity admitted");
	Check(Runtime.Acquire(Budget()).Events.empty(), "future activity not prematurely delivered");
	Check(Runtime.Advance(10, true) == Status::Ok && Runtime.GetDiagnostics().SimulationTime == 0,
		"pause does not advance simulation time despite elapsed wall time");
	Check(Runtime.Acquire(Budget()).Code == Status::Paused, "pause suppresses due work service");
	Check(Runtime.Advance(0.5) == Status::Ok && Runtime.Acquire(Budget()).Events.empty(), "resume advances only supplied simulation delta");
	Check(Runtime.Advance(0.5) == Status::Ok, "variable step reaches absolute due time");
	auto Due = Runtime.Acquire(Budget());
	Check(Due.Events.size() == 1 && Due.Events[0].Activity.Payload == 911, "due event has exact payload");
	Check(Runtime.Acquire(Budget()).Events.empty(), "claimed discrete activity cannot deliver twice");
	if (!Due.Events.empty()) {
		const auto First = Due.Events[0];
		Check(Runtime.Complete(First, Disposition::Retry, 2) == Status::Ok, "failed service explicitly retries same activity");
		Check(Runtime.Complete(First, Disposition::Complete) == Status::StaleDelivery, "old attempt cannot commit after retry");
		Check(Runtime.Advance(1) == Status::Ok, "clock advances to retry");
		auto Retried = Runtime.Acquire(Budget());
		Check(Retried.Events.size() == 1, "retry delivered once");
		if (!Retried.Events.empty()) {
			Check(Retried.Events[0].ActivityId == First.ActivityId && Retried.Events[0].Attempt != First.Attempt,
				"retry preserves activity identity with distinct attempt");
			Check(Runtime.Complete(Retried.Events[0], Disposition::Complete) == Status::Ok, "explicit completion succeeds");
			Check(Runtime.Complete(Retried.Events[0], Disposition::Complete) == Status::StaleDelivery,
				"discrete event cannot complete twice");
		}
	}
	const double Before = Runtime.GetDiagnostics().SimulationTime;
	for (const double Delta : {-1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN(), 86'401.0})
		Check(Runtime.Advance(Delta) == Status::InvalidArgument, "invalid or excessive delta explicitly rejected");
	Check(Runtime.GetDiagnostics().SimulationTime == Before, "rejected clock updates do not progress time");
	Check(Runtime.GetDiagnostics().CompletedActivities == 1, "one confirmed semantic completion counted");
}

void TestCancellationReplacementAndTransfer() {
	PopulationRuntime Runtime(Limits(), 104);
	const auto Handle = Create(Runtime, 1);
	const auto Activity = Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 0, .DueTime = 0});
	Check(Activity.Code == Status::Ok, "transfer fixture activity admitted");
	Check(Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 0, .DueTime = 0}).Code == Status::ActivityExists,
		"discrete event is not silently replaced");
	auto Old = Runtime.Acquire(Budget());
	Check(Old.Events.size() == 1, "old partition owns one claimed event");
	const auto Before = *Runtime.Get(Handle);
	Check(Runtime.Transfer(Handle, Before.Revision, 2).Code == Status::Ok, "exclusive partition transfer commits");
	const auto After = *Runtime.Get(Handle);
	Check(After.OwnershipEpoch != Before.OwnershipEpoch && After.Value.Partition == 2,
		"partition transfer advances ownership epoch");
	Check(After.Individual == Before.Individual, "partition transfer retains durable individual");
	if (!Old.Events.empty()) Check(Runtime.Complete(Old.Events[0], Disposition::Complete) == Status::StaleDelivery,
		"old partition lease cannot commit after transfer");
	auto New = Runtime.Acquire(Budget());
	Check(New.Events.size() == 1 && New.Events[0].Partition == 2 && New.Events[0].ActivityId == Activity.ActivityId,
		"new partition receives same activity once");
	for (const auto &Event : New.Events) Check(Runtime.Complete(Event, Disposition::Complete) == Status::Ok, "new owner completes activity");
	const auto Replaceable = Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 1, .DueTime = 0, .Payload = 1, .Replaceable = true});
	auto Claimed = Runtime.Acquire(Budget());
	const auto Replaced = Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 1, .DueTime = 0, .Payload = 2, .Replaceable = true});
	Check(Replaceable.Code == Status::Ok && Replaced.Code == Status::Ok, "replaceable activity explicitly coalesces");
	Check(Runtime.Cancel(Handle, 1, Replaceable.ActivityId) == Status::StaleDelivery,
		"old activity identity cannot cancel a replacement reservation");
	for (const auto &Event : Claimed.Events) Check(Runtime.Complete(Event, Disposition::Complete) == Status::StaleDelivery,
		"superseded lease cannot commit replaceable work");
	auto Latest = Runtime.Acquire(Budget());
	Check(Latest.Events.size() == 1 && Latest.Events[0].Activity.Payload == 2, "only newest replaceable payload delivered");
	Check(Runtime.Cancel(Handle, 1) == Status::Ok, "claimed activity can be explicitly cancelled");
	for (const auto &Event : Latest.Events) Check(Runtime.Complete(Event, Disposition::Complete) == Status::StaleDelivery,
		"cancelled delivery rejects late completion");
	Check(Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = ActivityKindCount, .DueTime = 0}).Code == Status::InvalidArgument,
		"out-of-range work category rejected");
	Check(Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 0, .DueTime = std::numeric_limits<double>::quiet_NaN()}).Code == Status::InvalidArgument,
		"nonfinite due time rejected");
}

void TestFairnessAndRecovery() {
	PopulationRuntime Runtime(Limits(128), 105);
	std::set<std::uint64_t> Expected;
	for (std::uint32_t Index = 0; Index < 80; ++Index) {
		const auto Handle = Create(Runtime, Index + 1, Index % 4);
		const auto Result = Runtime.Schedule(Handle, Revision(Runtime, Handle), {.Kind = 0, .DueTime = 0, .Urgent = Index % 2 == 0});
		Check(Result.Code == Status::Ok, "fairness workload admitted");
		Expected.insert(Result.ActivityId);
	}
	std::set<std::uint64_t> Delivered;
	std::array<std::size_t, 4> PartitionCounts{};
	std::size_t Ordinary = 0;
	for (std::size_t Turn = 0; Turn < 160 && Delivered.size() < Expected.size(); ++Turn) {
		auto Service = Runtime.Acquire(Budget(1));
		Check(Service.Events.size() <= 1 && Service.SelectionVisits <= 1024, "service operation and selection budgets respected");
		for (const auto &Event : Service.Events) {
			Check(Delivered.insert(Event.ActivityId).second, "no duplicate activity delivery in normal execution");
			++PartitionCounts[Event.Partition];
			if (!Event.Activity.Urgent) ++Ordinary;
			Check(Runtime.Complete(Event, Disposition::Complete) == Status::Ok, "fairness event completes");
		}
		if (Turn == 15) Check(Ordinary > 0 && std::ranges::all_of(PartitionCounts, [](auto Count) { return Count > 0; }),
			"ordinary work and every partition progress while urgent backlog persists");
	}
	Check(Delivered == Expected, "finite temporary overload converges to exact admitted event set");
	Check(Runtime.GetDiagnostics().PendingActivities == 0 && Runtime.GetDiagnostics().ClaimedActivities == 0,
		"all scheduling resources retire after recovery");
}

void TestAdmissionAndChurn() {
	auto ConfigurationValue = Limits(4);
	ConfigurationValue.MaximumActivities = 2;
	ConfigurationValue.MaximumDeliveries = 1;
	PopulationRuntime Runtime(ConfigurationValue, 107);
	const auto First = Create(Runtime, 1);
	const auto Second = Create(Runtime, 2);
	const auto Third = Create(Runtime, 3);
	Check(Runtime.Schedule(First, Revision(Runtime, First), {.Kind = 0, .DueTime = 0}).Code == Status::Ok,
		"first finite event reservation admitted");
	Check(Runtime.Schedule(Second, Revision(Runtime, Second), {.Kind = 0, .DueTime = 0}).Code == Status::Ok,
		"last finite event reservation admitted");
	Check(Runtime.Schedule(Third, Revision(Runtime, Third), {.Kind = 0, .DueTime = 0}).Code == Status::QueueFull,
		"excess discrete event is explicitly rejected before ownership");
	const auto Claimed = Runtime.Acquire(Budget(1));
	Check(Claimed.Events.size() == 1, "outstanding delivery cap bounds returned leases");
	Check(Runtime.Acquire(Budget(1)).Events.empty(), "held delivery reservation prevents excessive in-flight work");
	for (const auto &Event : Claimed.Events) Check(Runtime.Complete(Event, Disposition::Complete) == Status::Ok,
		"lease completion returns service capacity");
	const auto Remaining = Runtime.Acquire(Budget(1));
	Check(Remaining.Events.size() == 1, "deferred exact event remains available after capacity returns");
	for (const auto &Event : Remaining.Events) Check(Runtime.Complete(Event, Disposition::Complete) == Status::Ok,
		"deferred event completes");
	Check(Runtime.Schedule(Third, Revision(Runtime, Third), {.Kind = 1, .DueTime = 0, .Replaceable = true}).Code == Status::Ok,
		"replaceable churn fixture admitted");
	const auto ChurnBefore = Runtime.GetDiagnostics();
	for (std::uint64_t Index = 0; Index < 1000; ++Index)
		Check(Runtime.Schedule(Third, Revision(Runtime, Third), {.Kind = 1, .DueTime = 0, .Payload = Index, .Replaceable = true}).Code == Status::Ok,
			"replaceable wakeup replaces existing bounded reservation");
	const auto ChurnAfter = Runtime.GetDiagnostics();
	Check(ChurnAfter.PendingActivities == 1 && ChurnAfter.OwnedCapacityBytes == ChurnBefore.OwnedCapacityBytes,
		"replaceable wakeup storm does not grow retained activity capacity");
	const auto Final = Runtime.Acquire(Budget(1));
	Check(Final.Events.size() == 1 && Final.Events[0].Activity.Payload == 999, "coalescing preserves newest explicit replaceable activity");
	const auto ThirdRecord = *Runtime.Get(Third);
	Check(Runtime.Remove(Third, ThirdRecord.Revision).Code == Status::Ok, "serviced individual may be removed");
	const auto Replacement = Create(Runtime, 4);
	for (const auto &Event : Final.Events) Check(Runtime.Complete(Event, Disposition::Complete) == Status::StaleDelivery,
		"completion cannot affect recycled individual slot");
	Check(Runtime.Get(Replacement)->Individual.Value == 4 && !Runtime.Get(Third), "replacement survives stale completion unchanged");
	PopulationRuntime Churn(Limits(128), 109);
	std::vector<PopulationHandle> Keepers;
	for (std::uint64_t Index = 1; Index <= 12; ++Index) Keepers.push_back(Create(Churn, Index));
	for (std::uint64_t Index = 1000; Index < 3048; ++Index) {
		const auto Temporary = Create(Churn, Index);
		Check(Churn.Remove(Temporary, Revision(Churn, Temporary)).Code == Status::Ok,
			"unique identity churn retires temporary individual");
		for (std::size_t Keeper = 0; Keeper < Keepers.size(); ++Keeper)
			Check(Churn.Find({71, Keeper + 1})->Handle == Keepers[Keeper],
				"deleting an identity cluster member preserves every surviving lookup");
	}
	for (const auto Keeper : Keepers) Check(Churn.Remove(Keeper, Revision(Churn, Keeper)).Code == Status::Ok,
		"identity churn fixture retires surviving records");
	const auto ProbeBefore = Churn.GetDiagnostics().IdentityProbeVisits;
	Check(!Churn.Find({71, 99999}), "absent identity stays absent after extensive churn");
	Check(Churn.GetDiagnostics().IdentityProbeVisits - ProbeBefore == 1,
		"empty identity table does not retain tombstones causing a full-capacity miss scan");
}

void TestQueriesFidelityAndShutdown() {
	PopulationRuntime Runtime(Limits(1000), 106);
	std::vector<PopulationHandle> Handles;
	for (std::uint32_t Index = 0; Index < 1000; ++Index) Handles.push_back(Create(Runtime, Index + 1, Index % 4, Fidelity::Dormant));
	const auto Before = Runtime.GetDiagnostics();
	auto Empty = Runtime.Acquire(Budget());
	Check(Empty.Events.empty() && Empty.SelectionVisits <= 16, "dormant population does not require a full population service scan");
	Check(Before.PendingActivities == 0, "dormant individuals require no periodic queue entries");
	QueryFilter Filter;
	Filter.Partition = 2;
	QueryCursor Cursor;
	std::set<std::uint64_t> Results;
	for (std::size_t Page = 0; Page < 1000; ++Page) {
		const auto Result = Runtime.Query(Filter, Cursor, 7, 17);
		Check(Result.Code == Status::Ok && Result.Records.size() <= 7 && Result.Scanned <= 17, "query output and scan work bounded independently");
		for (const auto &Record : Result.Records) {
			Check(Record.Value.Partition == 2 && Results.insert(Record.Individual.Value).second,
				"paged filter gives only matching records without duplicate identities");
		}
		if (Result.Complete) break;
		Cursor = Result.Next;
	}
	Check(Results.size() == 250, "bounded paged query eventually visits all matching records");
	const auto FilterPage = Runtime.Query(Filter, {}, 1, 17);
	auto ChangedFilter = Filter;
	ChangedFilter.Partition = 3;
	Check(Runtime.Query(ChangedFilter, FilterPage.Next, 1, 17).Code == Status::CursorStale,
		"inspection cursor cannot be reused under another partition filter");
	ChangedFilter = Filter;
	ChangedFilter.Group = 4;
	Check(Runtime.Query(ChangedFilter, FilterPage.Next, 1, 17).Code == Status::CursorStale,
		"inspection cursor cannot be reused under another group filter");
	ChangedFilter = Filter;
	ChangedFilter.SimulationFidelity = Fidelity::Full;
	Check(Runtime.Query(ChangedFilter, FilterPage.Next, 1, 17).Code == Status::CursorStale,
		"inspection cursor cannot be reused under another fidelity filter");
	ChangedFilter = Filter;
	ChangedFilter.HasCharacter = true;
	Check(Runtime.Query(ChangedFilter, FilterPage.Next, 1, 17).Code == Status::CursorStale,
		"inspection cursor cannot be reused under another Character filter");
	const auto Page = Runtime.Query({}, {}, 1, 17);
	const auto Record = *Runtime.Get(Handles[0]);
	auto Value = Record.Value;
	Value.SimulationFidelity = Fidelity::Full;
	Check(Runtime.Update(Handles[0], Record.Revision, Value).Code == Status::Ok, "logical fidelity change succeeds");
	Check(Runtime.Get(Handles[0])->Individual == Record.Individual, "fidelity change preserves individual state identity");
	Check(Runtime.Remove(Handles[1], Revision(Runtime, Handles[1])).Code == Status::Ok, "query fixture removal succeeds");
	Check(Runtime.Query({}, Page.Next, 1, 17).Code == Status::CursorStale, "catalog mutation invalidates old inspection cursor");
	Check(Runtime.Schedule(Handles[0], Revision(Runtime, Handles[0]), {.Kind = 0, .DueTime = 0}).Code == Status::Ok,
		"meaningful event wakes logical individual");
	Runtime.Shutdown();
	Check(!Runtime.Get(Handles[0]) && Runtime.Acquire(Budget()).Code == Status::Stopped, "shutdown immediately invalidates access and service");
	Check(Runtime.Create({71, 1001}).Code == Status::Stopped, "shutdown closes new admission");
	std::uint32_t Retired = 0;
	for (std::size_t Turn = 0; Turn < 1001; ++Turn) {
		const auto Count = Runtime.Retire(13);
		Check(Count <= 13, "cleanup retires no more than its operation budget");
		Retired += Count;
		if (Count == 0) break;
	}
	Check(Retired <= 1000 && Runtime.GetDiagnostics().LiveRecords == 0, "shutdown bounded retirement visits each slot and releases every remaining record");
	PopulationRuntime Prefix(Limits(32), 108);
	std::vector<PopulationHandle> PrefixHandles;
	for (std::uint64_t Index = 1; Index <= 32; ++Index) PrefixHandles.push_back(Create(Prefix, Index));
	for (std::size_t Index = 0; Index < 16; ++Index)
		Check(Prefix.Remove(PrefixHandles[Index], Revision(Prefix, PrefixHandles[Index])).Code == Status::Ok,
			"retirement fixture creates a dead slot prefix");
	Prefix.Shutdown();
	Check(Prefix.Retire(8) == 0 && Prefix.GetDiagnostics().LiveRecords == 16,
		"zero retired count does not falsely indicate cleanup completion across dead prefix");
	for (std::size_t Turn = 0; Turn < 32 && Prefix.GetDiagnostics().LiveRecords > 0; ++Turn)
		Check(Prefix.Retire(8) <= 8, "cleanup remains bounded after a dead prefix");
	Check(Prefix.GetDiagnostics().LiveRecords == 0, "recurring bounded cleanup eventually retires live suffix");
}

void TestSemanticZones() {
	GameplayZones Zones;
	const ZoneDefinition District{91, ZoneShape::Box, {}, {2, 2, 2}};
	const ZoneDefinition Building{22, ZoneShape::Sphere, {1, 0, 0}, {1, 1, 1}};
	Check(Zones.Put(District, Zones.GetRevision()) == Status::Ok, "authored box zone admitted");
	Check(Zones.Put(Building, Zones.GetRevision()) == Status::Ok, "overlapping sphere zone admitted");
	Check(Zones.Contains(91, {2, 2, 2}) && !Zones.Contains(91, {2.0001, 2, 2}), "box boundary has explicit inclusive point semantics");
	Check(Zones.Contains(22, {2, 0, 0}) && !Zones.Contains(22, {2.0001, 0, 0}), "sphere boundary has explicit inclusive point semantics");
	const auto Inside = Zones.GetMembership({1, 0, 0});
	const auto Ids = Zones.GetIds(Inside);
	Check(Ids.size() == 2 && std::ranges::find(Ids, 91) != Ids.end() && std::ranges::find(Ids, 22) != Ids.end(),
		"abstract logical point can belong to multiple zones without a Character");
	const auto Leave = Zones.Compare(Inside, {4, 0, 0});
	Check(Leave.Code == Status::Ok && Leave.Left.size() == 2 && Leave.Entered.empty(), "final logical movement emits both exits exactly once");
	const auto Enter = Zones.Compare(Leave.Current, {1, 0, 0});
	Check(Enter.Code == Status::Ok && Enter.Entered.size() == 2 && Enter.Left.empty(), "logical movement emits overlapping entries");
	const auto Same = Zones.Compare(Enter.Current, {1.5, 0, 0});
	Check(Same.Code == Status::Ok && Same.Entered.empty() && Same.Left.empty(), "movement within same memberships invents no crossings");
	const auto RevisionBefore = Zones.GetRevision();
	Check(Zones.Put(District, RevisionBefore) == Status::Ok && Zones.GetRevision() == RevisionBefore,
		"identical authored zone update is a no-op");
	auto Edited = District;
	Edited.Center = {20, 0, 0};
	Check(Zones.Put(Edited, RevisionBefore + 1) == Status::RevisionConflict, "stale zone command rejects before edit");
	Check(Zones.Put(Edited, RevisionBefore) == Status::Ok, "zone edit commits one new revision");
	Check(Zones.Compare(Inside, {1, 0, 0}).Code == Status::CursorStale, "zone edit requires membership resync instead of false crossings");
	const auto BeforeRemove = Zones.GetMembership({1, 0, 0});
	Check(Zones.Remove(22, Zones.GetRevision()) == Status::Ok, "zone removal succeeds");
	Check(Zones.Put({777, ZoneShape::Box, {}, {1, 1, 1}}, Zones.GetRevision()) == Status::Ok, "new zone may reuse removed internal slot");
	Check(Zones.Compare(BeforeRemove, {}).Code == Status::CursorStale && Zones.GetIds(BeforeRemove).empty(),
		"old slot mask cannot become membership of a replacement zone");
	auto Invalid = District;
	Invalid.Id = 0;
	Check(Zones.Put(Invalid, Zones.GetRevision()) == Status::InvalidArgument, "zero stable zone identity rejected");
	Invalid = District;
	Invalid.Extents.X = -1;
	Check(Zones.Put(Invalid, Zones.GetRevision()) == Status::InvalidArgument, "negative zone extent rejected");
	Invalid = District;
	Invalid.Center.X = std::numeric_limits<double>::quiet_NaN();
	Check(Zones.Put(Invalid, Zones.GetRevision()) == Status::InvalidArgument, "nonfinite zone geometry rejected");
	Check(Zones.Compare(Zones.GetMembership({}), {std::numeric_limits<double>::quiet_NaN(), 0, 0}).Code == Status::InvalidArgument,
		"invalid logical movement cannot emit zone events");
	Check(!Zones.Contains(777, {std::numeric_limits<double>::infinity(), 0, 0}), "nonfinite point cannot occupy a zone");
	GameplayZones Full;
	for (std::uint64_t Index = 1; Index <= GameplayZones::MaximumZones; ++Index)
		Check(Full.Put({Index, ZoneShape::Box, {}, {1, 1, 1}}, Full.GetRevision()) == Status::Ok, "finite zone capacity admitted");
	Check(Full.GetDefinitions().size() == GameplayZones::MaximumZones && Full.GetIds(Full.GetMembership({})).size() == 64,
		"maximum overlapping zone set includes high membership bit");
	Check(Full.Put({65, ZoneShape::Box, {}, {1, 1, 1}}, Full.GetRevision()) == Status::Capacity,
		"excess zone admission explicitly rejects without unbounded growth");
}

void TestIntegratedPopulationConvergence() {
	auto ConfigurationValue = Limits(64);
	ConfigurationValue.MaximumDeliveries = 4;
	PopulationRuntime Runtime(ConfigurationValue, 110);
	GameplayZones Zones;
	Check(Zones.Put({11, ZoneShape::Box, {}, {3, 3, 3}}, Zones.GetRevision()) == Status::Ok,
		"integrated scenario has an authored district");
	Check(Zones.Put({12, ZoneShape::Sphere, {}, {2, 2, 2}}, Zones.GetRevision()) == Status::Ok,
		"integrated scenario has overlapping building membership");
	std::array<PopulationHandle, 32> Handles{};
	std::array<unsigned, 32> Stage{};
	std::array<ZoneMembership, 32> Memberships{};
	std::set<std::uint64_t> CommittedActivities;
	std::uint64_t CrossingLeaves = 0;
	for (std::size_t Index = 0; Index < Handles.size(); ++Index) {
		RecordValue Value;
		Value.Group = Index % 3;
		Value.Partition = static_cast<std::uint32_t>(Index % 4);
		Value.SimulationFidelity = static_cast<Fidelity>(Index % 4);
		const auto Created = Runtime.Create({82, Index + 1}, Value);
		Check(Created.Code == Status::Ok, "integrated mixed-fidelity individual created");
		Handles[Index] = Created.Handle;
		Memberships[Index] = Zones.GetMembership(Value.Position);
		if (Index < 24) Check(Runtime.Schedule(Created.Handle, Created.Revision,
			{.Kind = 0, .DueTime = 0, .Payload = Index, .Urgent = Index % 3 == 0}).Code == Status::Ok,
			"integrated activity admission includes dormant wakeups");
	}
	Check(Runtime.Remove(Handles[0], Revision(Runtime, Handles[0])).Code == Status::Ok,
		"integrated removal cancels one admitted activity");
	Check(Runtime.Cancel(Handles[1], 0) == Status::Ok, "integrated explicit cancellation retains individual");
	Check(Runtime.Advance(10, true) == Status::Ok && Runtime.Acquire(Budget(4)).Code == Status::Paused,
		"integrated paused overload does not execute or catch up work");
	std::size_t Turns = 0;
	for (; Turns < 128 && CommittedActivities.size() < 22; ++Turns) {
		Check(Runtime.Advance(1.0 / 60) == Status::Ok, "integrated clock resumes in bounded normal steps");
		const auto Batch = Runtime.Acquire(Budget(4));
		Check(Batch.Code == Status::Ok && Batch.Events.size() <= 4, "integrated overload respects finite batch admission");
		for (const auto &Event : Batch.Events) {
			const auto Index = static_cast<std::size_t>(Event.Activity.Payload);
			Check(Index > 1 && Index < 24, "cancelled and removed outcomes never leak into active service");
			if (Index <= 1 || Index >= 24) continue;
			const auto Record = *Runtime.Get(Event.Handle);
			if (Stage[Index] == 0) {
				auto Value = Record.Value;
				Value.Position = {8 + static_cast<double>(Index), 0, 0};
				Value.SimulationFidelity = Fidelity::Reduced;
				Check(Runtime.Update(Event.Handle, Record.Revision, Value).Code == Status::Ok,
					"logical travel and fidelity commit through one record owner");
				const auto Changes = Zones.Compare(Memberships[Index], Value.Position);
				Check(Changes.Code == Status::Ok && Changes.Left.size() == 2, "abstract travel leaves overlapping zones coherently");
				Memberships[Index] = Changes.Current;
				CrossingLeaves += Changes.Left.size();
				Check(Runtime.Transfer(Event.Handle, Revision(Runtime, Event.Handle), (Record.Value.Partition + 1) % 4).Code == Status::Ok,
					"logical arrival transfers exclusive partition ownership");
				Check(Runtime.Complete(Event, Disposition::Complete) == Status::StaleDelivery,
					"pre-transfer lease cannot commit arrival in old partition");
				Stage[Index] = 1;
			} else {
				Check(Stage[Index] == 1 && CommittedActivities.insert(Event.ActivityId).second,
					"new partition commits each discrete arrival outcome exactly once");
				auto Value = Record.Value;
				Value.SimulationFidelity = Fidelity::Dormant;
				Check(Runtime.Update(Event.Handle, Record.Revision, Value).Code == Status::Ok,
					"completed traveler may become dormant without identity loss");
				Check(Runtime.Complete(Event, Disposition::Complete) == Status::Ok, "arrival completes under current partition lease");
				Stage[Index] = 2;
			}
		}
	}
	Check(Turns < 128 && CommittedActivities.size() == 22 && CrossingLeaves == 44,
		"combined finite overload converges to intended exact arrivals and crossings");
	for (std::size_t Index = 2; Index < 24; ++Index)
		Check(Stage[Index] == 2 && Runtime.Get(Handles[Index])->Individual == IndividualId{82, Index + 1},
			"combined transitions preserve every surviving individual and finish the expected activity");
	Check(Runtime.GetDiagnostics().PendingActivities == 0 && Runtime.GetDiagnostics().LiveRecords == 31,
		"combined scenario retains cancelled/dormant people while retiring every activity");
	Runtime.Shutdown();
	for (std::size_t Turn = 0; Turn < 64 && Runtime.GetDiagnostics().LiveRecords > 0; ++Turn)
		Check(Runtime.Retire(3) <= 3, "combined scenario shutdown has bounded recurring cleanup");
	Check(Runtime.GetDiagnostics().LiveRecords == 0 && Runtime.GetDiagnostics().PendingActivities == 0,
		"combined scenario owns no live population work after complete shutdown");
}

} // namespace

int main() {
	try {
		TestIdentityAndMutation();
		TestGameDataBounds();
		TestTimeAndDisposition();
		TestCancellationReplacementAndTransfer();
		TestFairnessAndRecovery();
		TestAdmissionAndChurn();
		TestQueriesFidelityAndShutdown();
		TestSemanticZones();
		TestIntegratedPopulationConvergence();
	} catch (const std::exception &Error) {
		std::cerr << "[AI:Qualification] Unhandled exception: " << Error.what() << '\n';
		return 2;
	}
	std::cout << "[AI:Qualification] " << Checks << " checks, " << Failures << " failures\n";
	return Failures == 0 ? 0 : 1;
}
