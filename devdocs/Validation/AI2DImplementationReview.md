---
status: implementation-review
owner: runtime
date: 2026-12-05
baseline_revision: c9f7c1036
---

# AI2D implementation review

This is the implementation agent's review, not an independent review or sanitizer
qualification. Prior independent reviews retain their original source scopes.

| Boundary | Reviewed implementation and actual acceptance |
| --- | --- |
| Ownership | Existing population/embodiment/navigation owners supply current copied values. No store, cache, provider, class, signal, pool or per-dormant metadata is added. |
| Authority | New userdata method calls existing Bound/Access before parsing/read. Main owning Server context and both read/mutation capabilities remain required. Actual Client, missing-capability and stopped-runtime denials pass. No Host/Studio or network privilege follows. |
| Native path projection | NavigationSummary owns fixed fields and one optional waypoint. Full Inspect shares summary validation and explicitly copies Points; summary does not copy the vector. Existing 128 requests/256 points and service/worker limits remain unchanged. |
| Current and captured identity | Outer stable individual/ownership and current body/intent are distinct from captured Route identities/status. Removed handles, actual record slot reuse, body destruction/replacement, wrong population scope, newer intent and geometry changes cannot redirect the sample. Actual controls pass. |
| Copy isolation | Output has no Character userdata, private game data or live pointers. Mutating returned logical/current-waypoint tables leaves native state unchanged. Historical values remain historical after replacement. |
| Pause | Inspection does not dispatch, adopt worker results or advance simulation. Actual repeated held reads preserve Running/Paused and simulation time. Worker completion is a concurrent monotonic observation, not an adoption claim. |
| Policy | Default targeted reads replace full dependency/path projection. Full Inspect remains available, new InspectSummary omits Points. UseSummaryReads=false selects full reads for same-binary comparison; priority/deadline/fairness/retry/movement rules and count/time budgets remain unchanged. |
| Follower | Current waypoint/point count replace whole-path access. Existing native ApplyWaypoint/Finish still revalidate and own intent admission; PopulationLocomotion still executes actual movement. Inherited physical route, authored settlement and relocated compiled execution pass. |
| Teardown | No new retained native owner. Existing actual worker2→0/pinned VM control passes through new defaults. Body association, record and runtime retirement remain under their existing owners. |
| Test correction | Initial read fixture attempted re-embodiment six steps after destruction, before the existing residence cooldown. It was corrected to forty steps; the successor read control passes. Production code and seven already-passing native/authored/package outputs were unchanged. Failure and both build inputs remain retained. |
| Measurement | Same-binary alternating-order comparisons retain all raw samples and equal-delivered-work checks. Lower VM projection heap growth with GC stopped is distinct from sampled steady-state peaks or total process memory. Fixed-step service is not arbitrary arrival-stream capacity. |

Residual limitations: conservative resident flat geometry/profile, cooperative
budgets, no allocator-exact attribution or full physical-heap leak test, no new
sanitizer/independent review, physical network/GPU or adopted Studio consumer.
The final ledger owns performance conclusions; no queue-only speedup is asserted.
