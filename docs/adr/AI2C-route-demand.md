---
status: accepted
owner: runtime
date: 2026-12-05
---

# AI2C: bounded game-owned route demand

Start at AI2B `6ce4db6d5`, preserving its resident geometry, body, intent and worker
ownership. Its full ledger and raw corpus retain their original scope and timings.

An ordinary PopulationNavigationDemand module owns at most128 explicit current
demands. Each handle retains one latest copied target, a nonwrapping policy revision,
one current native ticket and typed waiting state. Repeated targets coalesce before
bounded Step admission; supersession releases the old ticket while native ownership
retains any draining physical work. No queue, coroutine or scan is created per
dormant individual. Selection visits and submissions are bounded separately.

Games choose priorities0–3 and optional route-availability deadlines in population
simulation time. Pause never spends deadlines. Within a priority, earlier deadlines
then stable sequence win; every fourth admission reserves oldest visited demand to
prevent priority-only starvation. This is cooperative admission, not hard real-time
delivery. Native worker count and budgets do not become game policy.

Bound simultaneous planning separately from retained Ready/following routes. Include
the policy queue in end-to-end wall and simulation latency, rather than presenting
an upstream queue shift as a latency improvement. Uncompleted and expired demand,
actual delivered work, fairness and memory accompany timing distributions.

Unavailable geometry, missing body, planning limit, native capacity and unchanged
failed dependencies have separate reasons. A failed route is retried only after a
meaningful geometry/body dependency or explicit target changes. Ordinary record
revisions do not wake it. An external newer movement intent supersedes the demand;
the module does not automatically reclaim that intent. Removal/ownership change
retires the old demand rather than redirecting it to a successor record.

Native navigation adds bounded read-only wait reasons and lets the sole configured
navigation owner consume the existing two-dispatch aggregate allowance. Multiple
owners keep rotating one-dispatch admission; the shared two-worker/four-job pool,
Main time/count limits and independent AI1/AI2A budgets are unchanged. Navigation
still never moves an Instance and no new native class or wire format is introduced.
Main completion service wraps its bounded sweep at the map end, visiting each
initially present slot at most once. Newly appended requests must not leave older
completed work waiting while the same service call has unused visit budget.
At binding teardown the shared executor is stopped/joined explicitly after bounded
manager cancellation/drain, independent of closed userdata or retained VM lifetime.
Closing one population must not stop a pool needed by other live owners.

Qualification must run real Engine/Server-Luau policy, actual physical following,
authored save/reopen and compiled relocation. Compare selected native and policy
costs at matched records, activities, bodies and finite delivered routes. Preserve
adverse tails and do not equate reduced native queue age with end-to-end improvement.
Studio consumer adoption, broader geometry, crowds and behavior remain distinct
existing-owner successor gates, not an alternate UI or controller in this slice.
