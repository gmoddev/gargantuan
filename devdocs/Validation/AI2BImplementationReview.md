---
status: implementation-review
owner: runtime
date: 2026-12-05
baseline_revision: 6e84b82bc
---

# AI2B implementation and evidence review

Performed by the implementation agent against the final working input and actual
C5/C6 controls,54-case matrix and18-reference evidence. This is **not independent review**. AI1/AI2A
independent reviews are retained as historical baseline evidence only.

| Boundary | Review result |
| --- | --- |
| Ownership | Population owns durable records; existing EmbodimentManager owns bodies; WorldRoot proves collision readiness; Character:Move accepts physical motion. No alternative class/schema, physics, asset, Studio or movement authority. |
| Worker isolation | Pure grid header has no Instance/Lua types. Captures are immutable boxes/grid/scalars and task flags/results. Completion uses release/acquire. Pool owner is not captured, avoiding worker-side last-owner destruction/self-join. |
| Bounded scheduling | Four populations maximum; shared two-worker pool/four admitted jobs;128 retained requests per configured population including draining cancellation; bounded capture, visits, dispatch and elapsed cooperative service. No dormant-population scan. |
| Current-result validation | Exact handle/scope/individual, ownership, body epoch/ObjectId, geometry generation, intent revision, profile and captured start validated on Main. Ordinary record revisions remain independent. Each waypoint validates prior accepted arrival. |
| Cancellation | Cancel/replacement stops only matching body/intent revision. Older navigation cannot overwrite a newer external intent. Draining ownership persists until actual worker completion; close drains the shared executor before owner release. |
| Delayed completion/pause | Final review found the original stale-intent control replaced before dispatch. The focused successor waits for actual worker publication, holds Engine turns without adoption, then replaces the same body's intent and rejects the old result. C6 passes; production/benchmark bytes remain unchanged. |
| Geometry | Accepted resident Box copies only. Unsupported data fails closed. Actor IDs survive post-detach removal; static IDs separately retain true removals. Changed geometry invalidates before old paths admit further waypoints. |
| Public boundary | Existing Server/Main/owning-script admission and exact hex identities reused. Client population state remains unavailable. No new reflection class, network wire format or durable save checkpoint. |
| Luau policy | Replaceable bounded following, observed logical/physical distances distinct, obstruction explicit. Actual movement and logical progression retain existing owners. No automatic unlimited replan loop. |
| Save/package | Actual RootPart reference codec preserved. Real native save/reopen and admitted relocated compiled execution pass. Serialized fixtures are Engine-authored conventions; no Studio control-authoring claim. |
| Evidence | Same final benchmark hash for54 selected cases; exact samples and quantile checks retained.18 inherited references deliver10000 activities with equal partition service. Failed fixtures/production defect retained separately. |

The observed production invalidation defect is corrected and closed by focused
static/actor reparent and demotion controls plus repeated authored/package cycles.
No unresolved correctness defect was demonstrated by the final execution corpus.

Residual risks: cooperative time budgets, native allocation failure outside tested
conditions, conservative false negatives, no dynamic actor avoidance, finite scene
and one-profile limits, wall-clock queue growth under physical load, no sanitizer,
no graphical/Studio consumer or real transport qualification. Metadata diagnostics
are estimates; worker elapsed intervals are not CPU attribution. A future independent
review can consume this sealed input and corpus without repeating all completed
native qualification or unfreezing Studio.
