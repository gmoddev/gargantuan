---
status: qualified-with-explicit-scope
owner: runtime
last_verified: 2026-12-04
related_code:
  - src/scripting/LibPopulation.cpp
  - include/gargantuan/population/Embodiment.hpp
related_adrs:
  - docs/adr/AI2A-embodiment-lifecycle.md
---

# AI2A Population API additions

This records the qualified AI2A baseline. [AI2B](AI2BLuauAPI.md) subsequently adds
IntentRevision and native stale-navigation admission; the original no-intent-revision
limitation below remains a statement about AI2A6e84b82bc, not the extended API.

These methods extend the existing [AI1 API](AI1LuauAPI.md). They require the same
live Server/Main gameplay authority, owner execution generation, read/mutation
capabilities and runtime scope. No client population API is added. All 64-bit
epochs and revisions use canonical lowercase hexadecimal strings of exactly 16
characters. Handles retain AI1's exact scope/slot/generation format.
The [qualification ledger](../Validation/AI2AQualification.md) records actual
execution scope, conditional performance findings and remaining boundaries.

| Method | Result and contract |
| --- | --- |
| `P:RequestEmbodiment(Handle, Revision, Template, World)` | View of the accepted Preparing transition, or an explicit rejection. Template is a real KinematicCharacter definition under existing ReplicatedStorage, outside every WorldRoot in this DataModel. World is the supported live Workspace. No immediate physical success is implied. |
| `P:RequestAbstraction(Handle, Epoch)` | View. Requests retirement; pins and minimum residence can deny. Repeating an already accepted retirement is idempotent. |
| `P:CancelEmbodiment(Handle, Epoch)` | View. Cancels a pending transition through retirement. An already Embodied body returns Busy; use RequestAbstraction. |
| `P:InspectEmbodiment(Handle)` | Current bounded targeted View; no simulation advancement or implicit promotion. |
| `P:SetMovementIntent(Handle, Epoch, Intent)` | Status. Epoch-conditional request. Epoch zero may allocate a sparse abstract intent entry when none exists; inspect its minted epoch afterward. |
| `P:SetEmbodimentPinned(Handle, Epoch, Boolean)` | Status. Explicit game interaction/policy pin. Does not change fidelity or grant client control. |
| `P:ReadEmbodiments(CursorOrNil, Limit)` | Status, Page. Limit 1–256; visits sparse active metadata, including pending/denied entries. |
| `P:ProcessEmbodiments(Callback, Limit?)` | Status, optional bounded error. One active page per batched nonyielding callback; default limit 256. Rotating continuation and per-frame completion prevent ordinary repeated full-set service. |
| `P:GetEmbodimentDiagnostics()` | Native sparse entry counts, lifetime work/timing attribution and pending latency. |

`View` contains Handle, Revision, Epoch, State, Status, Pinned, Intent, RequestedAt,
CompletedAt and LastTransitionSeconds. Live records additionally expose exact
World/Individual, Fidelity and logical Position. A validated live body exposes
actual Character userdata, CharacterId (`slot8:generation8`) and PhysicalPosition.
Unavailable physical state is absent. A rejected request's Status is not necessarily
the last stored transition status; inspect current state for the current association.

`Intent = {Kind = "Stop" | "Direction" | "Destination", Vector = {X,Y,Z},
Speed = Number, ArrivalRadius = Number}`. Vector must remain finite after conversion
to native float. Speed is 0–128 and ArrivalRadius 0–64. The shipped policy steers in
X/Z, leaving gravity to physical policy and leaving logical height unchanged under
abstract policy. Destination is a steering goal, not a path. Stop also supplies the
generic wait behavior; activities remain AI1 scheduling/Complete/Cancel operations.

Epoch checking rejects work for an earlier representation. SetMovementIntent does
not advance the population RecordRevision and supplies no native same-body intent
revision. An asynchronous game policy must retain a bounded game-owned intent/
navigation ticket, compare it with the current target/dependencies and live handle/
epoch on Main, and call SetMovementIntent without yielding. Same-body stale intent
results are that ticket owner's responsibility; AI2A does not implement navigation.

`Page = {Entries, Complete, Scanned, Cursor?}`. The opaque cursor binds population
scope, active membership generation and exclusive epoch offset. Changed membership
returns StaleEpoch, never a silently mixed continuation. It is independent of AI1
record-query cursors. Continuous churn may invalidate pages; stable individual
selection uses exact identity, not a row or cursor.

`ProcessEmbodiments` rotates across pages and shares a finite per-turn allowance.
Games may request multiple pages to cover more than 256 bodies. It returns Paused
without invoking policy on a held simulation turn. PolicyError reports a bounded
diagnostic; accepted movement earlier in that callback remains accepted. Reentry
is rejected, and the existing outer VM deadline remains the execution boundary.
The allowance is cooperative; native calls and a callback can overrun it.

Diagnostics separate Entries/Physical/Preparing/Retiring, Promotions/Demotions/
Denials/StaleOperations, ServiceVisits/ServiceNanoseconds, AssemblyNanoseconds,
PlacementNanoseconds, DestructionNanoseconds, SynchronizationNanoseconds,
MaximumServiceNanoseconds, PendingOldestSeconds and MaximumTransitionLatencySeconds.
OwnedCapacityBytes/MetadataBytes describe native metadata attribution, not measured
process-private bytes or Character/renderer/allocator memory. Timings are cumulative
wall time; transition age uses accepted simulation time.

Logical `P:Update(...,{Position=...})` returns PhysicalAuthority while a changed
position would conflict with Preparing, Embodied or Retiring ownership. Game data,
activities and fidelity remain available through the original revisioned API.
Refresh `P:Get(Handle).Revision` after an association or accepted-pose sync changes
the record. Do not retain a revision as an identity.

Template capsule geometry uses existing runtime CapsuleRadius/Height values within
the native admission bounds. Those fields are not saved or structurally replicated
by the existing Character schema. Store desired tuning in ordinary authored game
configuration and reapply it before requesting embodiment after reopen. The native
manager copies validated geometry onto the detached clone. It does not introduce a
new Character schema codec or custom-dimension client prediction contract.

Typical policy explicitly observes success, projects game data onto that new body,
sets intent with its current epoch and starts movement. Before requesting normal
retirement, game code captures any selected gameplay properties back into its own
opaque bytes. No implicit health/state codec or transactional callback is supplied.
