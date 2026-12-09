---
status: current
owner: runtime
last_verified: 2026-12-05
related_code:
  - src/scripting/LibPopulation.cpp
  - assets/runtime/PopulationNavigationDemand.luau
  - assets/runtime/PopulationNavigation.luau
related_adrs:
  - docs/adr/AI2D-navigation-reads.md
---

# AI2D targeted navigation read API

This extends the existing Population userdata and ordinary game demand/follower
modules. No class/schema, Host protocol, persistence or network format is added.
See the [architecture](AI2DNavigationReads.md) and [qualification](../Validation/AI2DQualification.md).

| Call | Result and boundary |
| --- | --- |
| P:InspectNavigationState(Handle, Ticket?) | One copied current dependency view and optional copied Route summary. Existing owning runtime/Script, Main Server and read/mutation capability checks apply. Does not require/configure navigation or create workers. |
| Navigation.InspectSummary(Handle) | Nil when untracked; otherwise copied current native summary plus existing observed physical/logical traversal counters and policy status. No Points array. |
| Demand.InspectSummary(Handle) | Nil when untracked; otherwise the same copied demand revision/goal/deadline/phase/wait/latency/ready-sample envelope as full Inspect, with summary Native instead of full path. |
| Configuration.UseSummaryReads | Default true for demand/follower recurring reads. False uses prior full reads for same-binary comparison. This is read strategy, not an authority, budget, behavior or geometry choice. |

Handle retains canonical exact scope/slot/generation text. Ticket, when supplied,
must be canonical exact-width hexadecimal; zero yields a stale route. Malformed
identity types/width/characters fail before reading state. Absent ticket omits Route.
Outer Status is Ok/StaleHandle/Stopped. Invalid/retired records return only status
and requested handle; they never return another record's data. Closed population
inspection is allowed while its binding remains live; stopped runtime/retired
owning Script or foreign context is rejected by existing access checks.

Current outer fields: World, Individual, OwnershipEpoch, logical Position, State,
Epoch, IntentRevision, IntentKind, Radius and Height. Current live body adds exact
CharacterId and PhysicalPosition. There is no Character userdata, arbitrary game
data, record Revision or mutation closure. Logical position, physical observation
and route Goal remain distinct. This is a sample during the current Main call,
not a retained body lookup or an externally versioned consumer DTO.

Route fields preserve full inspection's Handle, Ticket, Generation, Epoch,
IntentRevision, optional CharacterId, Status, RouteStatus, WaitReason, Goal,
Waypoint, Expanded, WorkerComplete, QueueSeconds, WorkerSeconds and CompletionSeconds.
PointCount is bounded by 256. Optional WaypointPoint is one copied current point,
or the first point when Waypoint is zero. There is no Points array. Full
P:InspectNavigation, Navigation.Inspect and Demand.Inspect remain available for
explicit bounded path consumers. Native commands independently revalidate state.

Route.Status can reject captured identity even while outer Status is Ok. A current
outer CharacterId and an old route's CharacterId can differ; neither may be used to
redirect stable individual selection. ReadyNative remains a historical ready-time
scalar sample with its existing timing labels. Future external consumers still
require provider/project/Play/population generation and retirement contracts.

Inspection performs no dispatch, adoption, movement, deadline advance, callback or
population scan. A worker may concurrently publish completion; successive reads
can observe that monotonic change without Main adopting it. Paused inspection
cannot resume or advance simulation. Caller read loops still consume cooperative
CPU/allocation budget and must remain bounded; no hard real-time promise is added.
