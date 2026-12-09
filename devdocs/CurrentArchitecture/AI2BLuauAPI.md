---
status: current
owner: runtime
last_verified: 2026-12-05
related_code:
  - src/scripting/LibPopulation.cpp
  - include/gargantuan/population/Navigation.hpp
related_adrs:
  - docs/adr/AI2B-resident-navigation.md
---

# AI2B population navigation API

Extends [AI2A](AI2ALuauAPI.md) under the same live Server/Main and owning-script
authority. Tickets, generations, epochs and intent revisions are exact16-character
lowercase hexadecimal strings, never floating-point identities. There is no client
population API or new native Instance class.

| Method | Contract |
| --- | --- |
| P:ConfigureNavigation(World, Config) | Status. Same live Workspace. Config has Origin={X,Y,Z}, Width/Depth2–128, CellSize.25–8, Radius.05–8, Height2×Radius–32, Margin.01–.25. Origin is cell(0,0)'s capsule-center pose. One profile per population. Preparation is asynchronous. Repeating unchanged configuration does not retry an unchanged unavailable dependency. |
| P:RequestNavigation(Handle, Goal, MaximumExpansions?) | View. Defaults4096 expansions;1–16384 admitted. Pending is not success. Abstract queries use logical start; bodies use actual accepted pose and must match capsule profile. |
| P:InspectNavigation(Handle, Ticket) | Bounded copied View; no dispatch, adoption or simulation advance. A superseded/released ticket returns StaleTicket. |
| P:ApplyNavigationWaypoint(Handle, Ticket, Index, Speed, ArrivalRadius) | Conditional status. One-based sequential index; prior accepted position must have reached the preceding point. Speed0–128, radius.01–CellSize/4. Repeating current index is idempotent. Uses existing intent; never moves the body itself. |
| P:FinishNavigation(Handle, Ticket, Outcome) | Outcome Arrived, PartialEnd or Obstructed. Arrival requires the final admitted waypoint and accepted position; Ready and Partial are distinct. Stops only the still-owned intent. |
| P:CancelNavigation(Handle, Ticket) | Cancels the exact current ticket and conditionally stops its owned intent. Physical jobs remain owned while draining. |
| P:ReleaseNavigation(Handle, Ticket) | Retires its inspection/current selection and frees the bounded slot after physical completion. Not a durable history log. |
| P:GetNavigationDiagnostics() | Geometry state/generation; query counts; physical worker completions including canceled work; main/worker/preparation/invalidation timings; queue ages; grid/path/scratch and conservative metadata attribution. |

View contains Handle, Ticket, Generation, Epoch, IntentRevision, CharacterId when present, Status, RouteStatus,
Goal, Waypoint, Expanded, WorkerComplete, up to256 Points and queue/worker/completion
wall seconds. Pending/Running have no usable route. Ready/Partial supply different
route outcomes; Following does not mean arrival. GeometryChanged, StartChanged,
OwnershipChanged, StaleIntent/Embodiment/Handle/Ticket, Cancelled, Capacity,
Unavailable/UnsupportedGeometry, ProfileMismatch, endpoint failures and WorkerFailed
are explicit. No unchanged-failure retry storm is installed by native code.

AI2A embodiment inspection adds IntentRevision. Every successful SetMovementIntent
advances it, even on the same body; epochs still govern representation lifetime.
Navigation advances its expected revision after its own waypoint/stop. An unrelated
new intent invalidates older navigation without being overwritten by cancellation.
Ordinary RecordRevision is not used as a substitute for this intent lifetime.

The ordinary PopulationNavigation factory takes Speed, ArrivalRadius,
ObstructionSeconds and MaximumTracked(up to128). Request/Step/Inspect/Cancel/Release
are batched game-policy operations. Step takes positive Delta and a1–128 visit cap,
defaults32; call it before PopulationLocomotion.Step. Abstract callers hold their
own logical progression during planning and invoke StepAbstract explicitly during
following. Inspect reports physical representation, observed physical distance and
logical distance separately. A static route is not proof of past physical travel.

Completed query scratch is measured from vector capacities; path bytes include
adopted and completed/unadopted output. Metadata is conservative container accounting,
not an allocator census; allocator headers, signal objects and thread stacks are
excluded. Worker times are elapsed intervals; process CPU and private
memory are separate qualification observations. Paused worker completion is visible
as WorkerComplete without Main adopting it. Shutdown physically drains bounded work.
