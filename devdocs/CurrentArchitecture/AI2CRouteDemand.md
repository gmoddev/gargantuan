---
status: qualified-with-explicit-scope
owner: runtime
last_verified: 2026-12-05
related_code:
  - assets/runtime/PopulationNavigationDemand.luau
  - src/population/Navigation.cpp
  - src/scripting/LibPopulation.cpp
related_adrs:
  - docs/adr/AI2C-route-demand.md
---

# Bounded route demand and latency policy

AI2C starts from AI2B `6ce4db6d5`. The [AI2B ledger](../Validation/AI2BQualification.md)
and its exact source/binary/raw-result identities retain their original scope.
The individual, body, collision, immutable worker computation, intent revision and
actual movement remain under those existing owners. This slice is explicit sparse
demand policy, not an ECS, behavior scheduler, native NPC class or another store.

PopulationNavigationDemand is an ordinary replaceable ModuleScript. One instance
retains at most128 explicit handles, each with one latest copied goal, a game-policy
revision, bounded admission metadata, one current native route ticket and one
bounded ready-time diagnostic sample. No table, coroutine, signal or maintenance
scan is allocated per dormant record. Revision is a nonwrapping exact hex string
within the policy's lifetime; it never replaces durable individual or native scope.

Set validates bounded data before changing desired state. Identical target/options
are no-ops, including their original deadline. Different target writes replace one
desired value instead of growing a history. A current native ticket is released
on supersession; canceled physical work remains owned by the native draining owner.
Repeated writes before Step produce one current request. Set is not free CPU:
games must bound producer loops, and producer cost is measured separately from Step.

Step visits at most its count limit, default64/max128, and admits at most its
submission limit, default2/max8. Planning is independently bounded, default4/max16;
Ready/following routes retain their explicit slots without consuming planning quota.
The native four-job/128-retained-request limits still apply across all callers.
Selection prefers higher priority0–3, earlier simulation deadline, then stable
sequence. Every fourth admitted request instead selects oldest visited demand.
Finite feasible demand and recurring bounded service are required for liveness;
there is no wall-time completion guarantee under arbitrary overload.

MaximumWaitSeconds is an optional route-availability deadline in the existing
population simulation clock, checked until policy first observes a complete or
partial route. Pausing neither spends the deadline nor admits/follows new work.
Expiry is explicit DeadlineExceeded, cancels the current ticket and retains its
typed outcome until release/new target. It does not preempt an already executing
worker, convert partial into arrival, or set a deadline for physical travel.

Typed waits distinguish geometry, embodiment, policy planning limit, admission
budget, native capacity and unchanged failed dependencies. Unchanged unavailable
data never becomes open space. Goal-blocked and other failed
requests retain a geometry/body/intent, capsule dimensions and accepted-location
dependency signature; ordinary unrelated record/data
revisions do not wake them. A meaningful geometry/body change or new target can
permit another bounded request. Material location changes use a0.05-unit threshold;
this is not a general pose/rotation observer beyond the qualified upright tier.
Newer external movement intent supersedes demand even while queued before native
admission, or when a simultaneous geometry error masks native StaleIntent. It
is never automatically reclaimed. Ownership change/removal retire the old
identity; an old handle cannot redirect to a reused record slot.

The policy composes existing PopulationNavigation following and PopulationLocomotion
movement. PlanningOnly supports explicit query consumers; it never moves a logical
or physical person. Default following requires an actual body; AllowAbstract permits
an explicitly composed logical follower, whose StepAbstract remains game-owned.
There is no implicit promotion, crowd avoidance or automatic infinite replan loop.
Close releases this module's routes, not the population, bodies or activities.

Native additions expose read-only wait reasons: AdmissionBudget, WorkerCapacity,
Worker, MainCompletion, Geometry, Paused or None. The sole configured navigation
owner can consume the existing aggregate two dispatches per Engine turn; multiple
owners keep rotating one-dispatch shares. Worker count2, admitted jobs4, total Main
time/count budgets and independent AI1/AI2A activity/transition/movement budgets
remain unchanged. A route is still revalidated before completion and every waypoint.
The bounded request sweep wraps at map end and visits each initially present slot
at most once per service call. Appending new requests therefore does not defer
older completed jobs merely because the cursor reached the map end. It neither
busy-polls jobs nor expands the count/time budget.
Binding teardown explicitly stops/joins the shared executor after managers cancel
and drain. Closed population userdata and diagnostic references may outlive that
binding in a pinned VM; their lifetime must not keep idle worker threads alive.
An individual population close can still leave the shared pool available to other
live owners in the same binding.

The [API](AI2CLuauAPI.md), [Studio handoff](AI2CStudioHandoff.md) and
[execution ledger](../Validation/AI2CQualification.md) separate implemented behavior,
measured qualification and absent consumers. Runtime demand/diagnostic samples are
not durable checkpoints, authoring changes or automatic client publications.
