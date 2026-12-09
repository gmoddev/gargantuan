---
status: current
owner: runtime
last_verified: 2026-12-05
related_code:
  - assets/runtime/PopulationNavigationDemand.luau
related_adrs:
  - docs/adr/AI2C-route-demand.md
---

# AI2C route demand API

Factory: `require(PopulationNavigationDemand)(Population, Configuration)` as an
ordinary game ModuleScript. Existing Server/Main and owning-script checks remain
at every native population operation; module provenance grants no privilege.

| Configuration | Bounds/default |
| --- | --- |
| MaximumTracked |1–128, default128 explicit demand entries. |
| MaximumPlanning |1–16, default4 simultaneous policy planning requests. Native jobs remain capped4. |
| MaximumSubmissions |1–8, default2 new native requests per Step. |
| PlanningOnly | Default false. True returns Ready to an explicit query consumer and does not follow. |
| AllowAbstract | Default false except PlanningOnly. Logical progression still needs explicit StepAbstract. |
| Speed/ArrivalRadius/ObstructionSeconds | Existing PopulationNavigation configuration and limits. |

| Method | Contract |
| --- | --- |
| Set(Handle, Goal, Policy?, ExpectedRevision?) | Copied View. Goal is finite bounded `{X,Y,Z}`. Policy has Priority0–3(default0), MaximumWaitSeconds0–300(default0/disabled), MaximumExpansions1–16384(default4096). One latest target. Exact repeated inputs do not extend deadline or reissue. Capacity/StaleDemand/StaleHandle/Stopped are explicit rejected phases. |
| Inspect(Handle) | Nil or bounded copied View, without admission or simulation advance. Does not expose internal mutable goal/sample tables. |
| Step(Delta, VisitLimit?) | Ok/Paused/Stopped. Uses existing population simulation time for deadlines, positive Delta for existing follower policy; visit limit1–128, default64. Paused population or zero Delta does no new policy work. |
| Cancel(Handle, ExpectedRevision?) | Ok/StaleDemand. Conditional cancellation retains a typed terminal entry until Release. |
| Release(Handle, ExpectedRevision?) | Retires this explicit demand and its current ticket. Native physically draining ownership remains intact. |
| Close() | Idempotent, bounded by128 entries. Does not close the population or destroy bodies/activities. |
| GetDiagnostics() | Copied bounded counters, entries/planning, per-priority admissions, coalesces/unchanged inputs, retries/expiry, maximum waits and policy Step elapsed time. |

View includes Handle, exact policy Revision, copied Goal, Priority, optional absolute
simulation Deadline, Phase, WaitReason, current Ticket/NativeStatus and optional
bounded Native route inspection. QueuedSimulationSeconds and QueuedWallSeconds
remain distinct. ReadyAtWallSeconds/ReadyAtSimulationTime identify first policy
observation; ReadyWallSeconds/ReadySimulationSeconds measure from latest target.
ReadyNative is one copied scalar diagnostic sample from that time, explicitly
historical after body/intent/route changes; it is never a current Locate target.
Native is separately validated against the current ticket when it exists.

Phases include Queued, Planning, Waiting, Ready, Following, Arrived, PartialEnd,
Obstructed, DeadlineExceeded, Cancelled, Superseded, StaleHandle, OwnershipChanged
and Stopped. WaitReason distinguishes AdmissionBudget, PlanningLimit, NativeCapacity,
Geometry, Embodiment, DependencyChange, Paused and native service reasons.
These game-policy phases do not manufacture native NavigationStatus values.

External newer intent produces Superseded, requiring a meaningful new Set/release
to resume rather than automatically overriding it. Ordinary record Revision changes
do not count as geometry or intent changes. Delayed callers should supply the exact
policy revision to Cancel/Release/Set. A removed handle never follows a replacement.
The revision is scoped to this factory object, not globally unique across module
replacement. Delayed game callbacks retain that exact object; they must not send
an old revision through a variable rebound to another factory. An eventual external
consumer needs its own exact policy-provider generation and retirement mapping.

Native `P:InspectNavigation` adds WaitReason with no wire/schema change. Existing
raw request and following APIs retain their scope. Counts/time budgets are
cooperative; caller target-write loops and Lua callbacks are not hard-preempted.

AI2D extends this module with `InspectSummary(Handle)` and default targeted native
reads; full Inspect remains explicit. `UseSummaryReads=false` retains the full-read
path for controlled comparison. See the [current read contract](AI2DNavigationReads.md).
