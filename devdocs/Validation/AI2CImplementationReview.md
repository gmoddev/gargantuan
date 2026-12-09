---
status: implementation-review
owner: runtime
date: 2026-12-05
baseline_revision: 6ce4db6d5
---

# AI2C implementation and evidence review

Performed by the implementation agent, not an independent reviewer. Historical
AI1/AI2A independent reviews and AI2B implementation review retain their original
source identities; they do not qualify this new module. Final performance
interpretation remains separate in the execution ledger.

| Boundary | Reviewed behavior and evidence |
| --- | --- |
| Ownership | Ordinary game Luau owns target/priority/deadline choices. Existing population, body, collision, intent, following and movement owners remain authoritative. No new native class/registry, VM/thread pool, physics controller or Studio infrastructure. |
| Bounds | At most128 explicit demands, one copied goal/current ticket/ready sample each; planning1–16, submissions1–8, visits1–128 per Step. Native requests128 and workers2/jobs4 stay bounded. No dormant-population scan. Producer loops are separately charged and not magically bounded by coalescing. |
| Current identity | Native exact handle/durable identity/ownership, body epoch/ObjectId, intent revision and geometry validation remain intact. Policy revisions are factory-object scoped; a future external adapter must supply provider generation and retirement. Old game callbacks retain their original factory reference. |
| Supersession | Review found the initial policy guarded only already-issued native requests. Successor guards also protect queued intent and simultaneous geometry/intent failure precedence. Target replacement releases old route; native canceled physical work remains owned. |
| Recovery | Native geometry invalidation carries the failed ticket's old generation, so a rebuilt ready snapshot permits retry. Unchanged failed geometry/intent/body/capsule/location signatures do not retry each frame. Ordinary data revisions do not wake them. External newer intent terminates old demand rather than auto-reclaiming it. |
| Pause/deadline | Uses existing population simulation time; zero delta/paused clock admits no demand/following and spends no deadline. DeadlineExceeded is typed, cooperative route-availability failure; expiry is not successful work or hard worker preemption. |
| Fairness | Priority, deadline and stable ordering with every-fourth oldest visited admission. Actual control admits ordinary demand within four new requests in its bounded feasible cohort. This is not arbitrary-overload liveness or a wall-time guarantee. |
| Native service | Sole configured owner uses the already existing aggregate two-dispatch allowance. Multi-owner rotation/shares, capture/visit/time budgets and independent AI1/AI2A categories remain fixed. Wait reasons are diagnostic only. |
| Completion sweep | Early smoke evidence showed native queue reduction with worse total latency. Source tracing found map-end service left unused visits and deferred older completed jobs behind appended requests. The successor wraps at most once over initially present slots, without expanding time/count limits or busy polling. A direct actual worker-publication/append/adoption regression passes. |
| Physical teardown | Review found shared executor destruction could wait for closed population userdata retained in a pinned VM. Binding stop now explicitly joins the pool. An internal Main-only weak lifecycle probe tests actual started worker count2→0 while the VM/owner and executor remain retained. It is not a Host/Luau API. |
| Actual authored execution | Native save/reopen and real relocated compiled package run a six-body settlement through coalescing, route arrival, state recovery, demotion and reembodiment. Actual RootPart reference and authored conventions survive. No Studio authoring/selection or graphical Player proof is implied. |
| Measurement | Finite cohorts compare delivered routes/activities/physical service; continuous demand separately conserves issued/completed/expired/outstanding work. End-to-end wall latency includes upstream waiting and earlier producer work. Native queue alone is insufficient. |
| Worker protection | Explicit lease, baseline output sealing and build/runtime process checks protect pre-existing native work. Deferrals retain process/path evidence without stopping that work. Before/after census does not eliminate every transient/noise source. |

Residual limits: cooperative budgets/VM deadlines, native allocator failure outside
tested conditions, conservative resident flat geometry, no crowds/streaming,
sampled rather than allocator-exact memory peaks, intentionally pinned VM/Host
references after shutdown, no new sanitizer/independent review, no GPU/physical
transport or implemented Studio consumer. Unchanged prepared routes still require
actual movement admission and may become obstructed by other actors.
