---
status: current-qualified-scope
owner: rendering
related_code:
  - src/render/RenderProjection.cpp
  - src/render/passes/OpaquePass.cpp
  - src/render/passes/ShadowPass.cpp
  - src/render/MeshProvider.cpp
  - src/editor/EditorViewport.cpp
  - src/editor/EditorHost.cpp
---

# Rendering Foundation 7 execution

The [Foundation 7B continuation](RenderingFoundation7B.md) supersedes the dynamic
update and Edit admission details below. This document retains the original
Foundation 7 qualification and its measured limitations as historical evidence.

The Engine/EditorHost owner still advances the live graph, extracts immutable
publications and records native commands serially. The renderer owns disposable
projection, discovery, preparation and device state. Foundation 7 adds reuse and
bounded optional-image completion without a production render thread, frame
pipeline, second instancing system or new task runtime.

The qualification packet distinguishes the frozen Foundation 6 correction
runtime (`61a671a89e`), diagnostic-only continuation (`d14c47aa50`), starting
documentation checkpoint (`fed23190a6`), committed implementation through
`639e03b225`, and the subsequently qualified recovery/tool composition. Exact
candidate closures and build-input patches take precedence over a branch name.
FinalNative03 changes only the private workload executable and closure metadata
from FinalNative02; all other runtime bytes are identical. No code equality with
independent Groundwork, Terrain, Physics or Studio candidates is assumed.

## Implemented mechanisms and policy

| Mechanism | Current policy and boundary |
| --- | --- |
| [Incremental visibility](RendererFoundation7Visibility.md) | Optional dynamic AABB tree with dirty-object/reverse-mesh updates, conservative unknown/pose handling, exact retained local-frustum predicate and legacy ordinal output. Linear remains default. Automatic's size heuristic is provisional. |
| [Compatible submission](RenderingFoundation7Submission.md) | Existing opt-in instancing may retain unchanged preparation/visible-slot work under exact owner/revision/camera/dimension/order/mode keys. Any object update conservatively rebuilds the grouping; this is not dynamic per-object grouping maintenance. |
| [Shadow discovery](RenderingFoundation7Shadows.md) | Opt-in independent light-space broad candidates for dirty cascades/spots, followed by the existing exact caster/material/dependency predicates. Off-camera casters remain eligible; Terrain/BlockGrid retain their loops. No new shadow instancing is implemented. |
| [Probe copies](RenderingFoundation7ProbeCopies.md) | Same-format/extent cube-to-array copies use explicit copy passes with destination cycling disabled. Device evidence establishes a bounded Q-01 correction on the executed RX 7900 XT/Vulkan path; the old-blit mechanism remains unknown. |
| [Optional editor images](../Validation/EditorViewportAsyncReadback.md) | Three fixed transfer/fence slots, nonblocking completion polling, latest-completed delivery and backpressure. Explicit BGRA/HDR capture remains separately synchronous. |
| [Full native recovery](RenderingFoundation7MeshRecovery.md) | Exact weak immutable-source witnesses preserve individual unchanged uploaded meshes. Absent/changed/expired sources recreate; partial vertex uploads invalidate the witness. Neutral validation remains before native mutation. |
| [Explicit HDR failure](RenderingFoundation7ExplicitCaptureRecovery.md) | Healthy setup failures cancel unsubmitted commands and retire their own scene fence only after completion. A stronger copy fence owns submitted HDR work. Failed completion retains ownership for teardown. |

Spatial indexing is not uniformly faster. Matched actual-Engine source639
measurements with a fixed visible fixture show sparse static/mild-dynamic
benefits and all-visible/fully dynamic regressions. Index maintenance remains
costly even when fat bounds avoid reinsertion. Structural map-order refresh is
still O(N). These results justify optional paths, not automatic promotion.

## Editor semantic ownership

The Host CPU projection consumes every ordered Play publication while image
slots are busy. Busy presentation does not enqueue native resource uploads.
When capacity returns, one fresh full publication restores the native chain;
unchanged proven mesh residency can survive that restoration. This is not a
publication replay queue or permission to reuse a stale renderer transaction.

Each pending image owns captured generation, session, camera/source revision,
Edit epoch and immutable GUI placement. Cancellation retains incomplete fences
and transfer storage until real completion. Older completed camera pixels may
remain displayable; their captured identity is never rewritten to the latest
camera. Changed rays retire picking witnesses, including reused camera revision
numbers. Studio interaction readiness and Engine stale-frame denial remain
separate from permission to display older pixels.

Corrected native lifecycle checks and the actual Woodland 720p/4K ABBA host
matrix pass. Routine observed image metadata has zero synchronous readback-wait
time. Request and resize timings improve, while exact Edit command-to-observed
image medians worsen; one final request is observation-tail censored at shutdown.
These are metadata-consumer/request clocks, not Studio display or true Play
input-to-visible-pose latency. No universal interactivity improvement is claimed.

## Execution alternatives

Alternative A remains the production serial owner with redundant work removed.
Alternative B uses the existing JobSystem only in component experiments with
exclusive per-view copies and bounded jobs. Dense immutable multi-view queries
can benefit, but sparse queries, full-copy cost, update fan-out and retained
memory are adverse. The experiments do not overlap live simulation/device work.
Alternative C (pipelined preparation) and Alternative D (independent render
owner) are not implemented or justified by those component results.

## Accounting and external ownership

CPU EngineStep contains Draw and its children; setter time is sequential and
separate. Nested preparation/submission/fence clocks must not be summed as GPU
execution. The pinned SDL API and bounded profiler attempts have not supplied
isolated GPU-pass timing. Logical payload, owned vector capacity, index/container
estimates, process-private memory, driver allocation and in-flight retirement
remain distinct. Shared immutable vector backings are deduplicated where exposed.
Three image slots are not a cap on all physical GPU/driver memory.

Weak mesh witnesses retain control metadata but do not keep source payload arrays
or publication histories alive. Their storage and temporary full-recovery identity
set add CPU overhead. Newly allocated equal-content backing is conservatively
not reused. SDL release can precede physical retirement; released handles do not
prove zero resident bytes.

Terrain source, regional scheduling, chosen/requested draw authority, collision
readiness and physical fallback remain with their existing owners. Incoming
immutable publications and resource currentness are still validated. Preserving
an exact GPU geometry buffer does not preserve an old publication permit or
grant canonical Terrain authority to the renderer. Full texture streaming,
compressed publication and broader immutable-validation reuse remain future work.

Detailed source identities, original 57 dispositions, additional integration
findings, matched raw data and limitations belong to the
[Foundation 7 qualification record](../Validation/RenderingFoundation7Qualification.md).
