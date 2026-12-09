---
status: qualified-with-limits
owner: runtime
last_verified: 2026-12-05
related_code:
  - src/population/Navigation.cpp
  - src/scripting/LibPopulation.cpp
  - assets/runtime/PopulationNavigationDemand.luau
  - assets/runtime/PopulationNavigation.luau
related_adrs:
  - docs/adr/AI2D-navigation-reads.md
---

# Current navigation dependencies and route summaries

AI2D starts at AI2C `c9f7c1036`. Its earlier exact sources, evidence and limitations
remain preserved. AI2C's measured policy projection cost motivates a targeted read
seam. Actual native and matched execution qualification is recorded in the
[ledger](../Validation/AI2DQualification.md), with its retained costs and limits.

`P:InspectNavigationState(Handle, Ticket?)` uses the existing Main/Server capability,
runtime and owning-Script checks. One call resolves one exact population handle.
No population scan, new worker, coroutine, signal, retained cache or provider is
created. Population, embodiment and navigation owners supply their current values.
Current body state and captured route state are separate fields in one copied view.

The outer table has Status (Ok/StaleHandle/Stopped), Handle and, when current,
World/Individual/OwnershipEpoch, logical Position, State, Epoch, IntentRevision,
IntentKind and capsule Radius/Height. A current body adds CharacterId and
PhysicalPosition. There is no Character userdata, game data or record revision.
CharacterId remains separately scoped to the live runtime DataModel. A copied ID
does not authorize lookup or movement; a later command must validate current state.

An exact-width ticket adds Route (zero returns StaleTicket). Its scalars match full InspectNavigation:
handle/ticket/geometry generation/body epoch/intent revision/CharacterId, status,
route status, wait reason, goal, waypoint, expansion count, worker completion and
queue/worker/adoption durations. PointCount and optional WaypointPoint replace
the full Points array. WaypointPoint is the current waypoint (first if index zero).
The fresh summary shares native validation with full inspection and copies no path
vector. Unconfigured route inspection returns StaleTicket without configuring or
creating a worker. Malformed handles/tickets are rejected by existing parsing.

Navigation workers may publish completion concurrently; inspection observes it
without adopting or advancing service. Route queue age is a live wall observation,
not a simulation clock. Paused reads do not dispatch, adopt, follow or spend a
deadline. Output is a copied sample, never a persistent cursor or lookup token.
Missing/retired records do not return the replacement's body or route.

PopulationNavigationDemand and PopulationNavigation use these summaries for their
bounded recurring work. Their full Inspect APIs still project full bounded routes
on explicit request. New InspectSummary APIs omit Points; historical ReadyNative
remains labeled by its ready-time sample. UseSummaryReads=false selects the prior
full-read implementation for controlled same-binary measurements. Policy ordering,
deadlines, retry signatures, native validation, movement authority and all budgets
are unchanged. The native struct split adds only fixed-size summary metadata;
memory attribution must retain that cost.

Studio's existing provider-generation/selection/retirement handoff remains proposed.
This is no new Host protocol, generic Attributes editor, selection adapter or frozen
Studio pairing. Broader geometry and physical presentation remain separate gates.
