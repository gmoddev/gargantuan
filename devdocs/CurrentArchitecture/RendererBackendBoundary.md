---
status: current
owner: rendering
last_verified: 2026-12-30
related_code:
  - include/gargantuan/render/
  - src/render/sdl/
  - src/host/calibration/
  - src/render/
  - include/gargantuan/editor/EditorViewport.hpp
  - src/editor/EditorViewport.cpp
related_adrs: []
---

# Renderer backend boundary

Foundation 2B makes immutable `RenderPublication` the supported runtime and
EditorViewport contract. `RenderSnapshot` remains compatibility scaffolding and
the input to full-state extraction, not the normal renderer seam. Foundation 2C
selects SDL GPU after two-hardware deformable/GUI validation; see
[Renderer Foundation 2C](RendererFoundation2C.md).

## Replaceability contract

The established high-level seam remains unchanged:

```text
DataModel / WorldRoot
    -> render-dirty classification and RenderPublisher
    -> immutable RenderPublication
    -> BaseRenderer
    -> backend-owned persistent RenderProjection
    -> backend implementation
       -> backend-owned meshes, shaders, pipelines, passes, textures, and handles
```

`RenderPublication` contains value-oriented frame state, deterministic
create/update/remove operations, persistent mesh lifecycle/ranges, transient UI
batches, diagnostics, and stable generational identities. It owns no Instance
or GPU pointer. `BaseRenderer` accepts immutable publication ownership, resize
dimensions, and exposes viewport size; it contains no SDL type. The compatibility
snapshot overload translates a complete snapshot into a full-resync
publication before calling the production virtual method.

This milestone does not add a buffer/command/descriptors/barrier RHI. Primitive
geometry remains a semantic `RenderGeometry` value. Generation-safe mesh,
material, and texture identities are renderer-neutral values; their device
residency and handles remain backend-owned.

Asset Foundation 1 feeds canonical image and mesh residency into this existing
seam. `AssetService` derives generation-safe render identities and publishes
texture create/update/remove plus mesh create/remove values. `RenderPublisher`
retains asset mesh state for full resync. The renderer receives canonical bytes,
vertices, indices, bounds, and revisions; it never receives source paths,
importers, `AssetId`, or catalog authority.

The publisher retains incremental state for one live WorldRoot, its spatial activation and its owning DataModel. A different owner, replacement at the same address, or region reactivation starts a full publication. The retained references are weak. A stable realm reuses its previously published ObjectId without acquiring the Instance identity mutex again.

## SDL backend ownership

The [native player settings candidate](NativePlayerSettings.md) layers closed
local light/shadow budgets and camera distance onto the existing copied standalone
presentation frame. Authored worlds and publications remain immutable. A private
SDL frame-context switch suppresses legacy/cascade/spot shadow passes and binds
initialized fallbacks under Off. Quality changes invalidate only renderer-owned
shadow caches; no geometry/material mapping or spatial representation is changed.

The explicit `SDLRenderer` public entry point uses an incomplete private
implementation. Its public header contains no SDL include or handle. Backend
helpers live under `src/render/sdl/`:

| Private helper | Owns |
| --- | --- |
| `SDLGpuMesh` | Persistent SDL vertex/index/transfer buffers and bounded vertex-range uploads. |
| `SDLMeshCache` | Device-local primitive and dynamic mesh lifecycle/cache. |
| `SDLTextureCache` | Generation-safe resident textures and persistent atlas upload buffers. |
| `SDLShader` / `SDLFileShader` | SDL shader selection, creation, and release. |
| `SDLPipelineBuilder` | SDL vertex layout and graphics-pipeline creation info. |
| `SDLRenderPass` / `SDLFrameContext` | SDL command, target, sampler, pipeline, and pass state. |

The shadow, Sky/background, opaque, and active GUI pass implementations are SDL backend code.
Their generic-looking former names did not establish engine semantics. Shader
and pipeline resources are now released by the shared private pass base; this
also closes the previous hidden-member lifetime leak where a derived pass's
shader handles were not the handles destroyed by `RenderPass::Destroy`.

SDL passes iterate the persistent `RenderProjection`, not a complete snapshot.
Unchanged objects perform no publication/application work. Transform, material,
and visibility updates preserve geometry resources. Mesh create/remove follows
generation-safe publication identities; stable-topology deformable updates copy
only the requested vertex range.

Environment Foundation 1 adds only renderer-neutral colors, derived sun/fog/
exposure values, and six optional texture identities to the publication. SDL
owns the Sky sampler/pass and lighting shader implementation. The pass order is
shadow, Sky, opaque, GUI; GUI therefore remains independent of world exposure
and fog. No Lighting or Sky Instance crosses this boundary.

The GUI pass consumes renderer-neutral ordered batches and owns growth-only
vertex/index/upload buffers, atlas bindings, alpha blending, scissors, and draw
commands. Texture lifecycle values remain neutral; SDL textures, samplers,
transfer buffers, cycling, and teardown stay backend-private. Partial updates
preserve untouched destination bytes; full replacements may cycle the whole
destination resource.

`Mesh` and `Vertex` remain backend-neutral CPU semantic/source data. SDL vertex
buffer descriptions were removed from `Mesh.hpp` and are built inside the SDL
pipeline implementation. Primitive `Mesh` construction remains general code;
upload and device lookup are backend-private.

## Editor viewport

`EditorViewportRenderer` exposes only dimensions, immutable publications, RGB
frame bytes, and stable picking identity. Its header uses a private
implementation and contains no SDL or GPU handle. The current implementation
still deliberately uses the SDL GPU backend and reuses its private mesh/pass
helpers, but Studio and EditorHost semantic contracts remain pixels and
`ObjectId`, never backend resources.

The viewport has its own publisher consumer. EditorHost maintains a CPU-only
persistent projection for picking, while `EditorViewportRenderer` maintains a
separate disposable projection plus GPU resources for capture. Both consume the
same immutable publications. Creation or recreation requests full resync,
resize replaces targets and frame-global state, and ordinary Edit/Play changes
are incremental. Picking never initializes a GPU device, preserving headless
CI coverage without changing the capture path.

Shutdown waits for the device, destroys mesh resources and passes before
textures/samplers and the GPU device, and releases any SDL video-subsystem
ownership last. Resize creates a complete replacement color/depth/download set
before releasing the current targets, so allocation failure does not leave a
partially replaced viewport.

## Scene depth contract (KI-008)

Runtime and offscreen EditorHost rendering share a private SDL scene-depth
descriptor and pipeline format: checked `D32_FLOAT`, without stencil or a D16
fallback. Conventional Z uses `LESS`, clear=1 and explicit right-handed
zero-to-one camera projections from both extraction/publication producers.
Near/far remain .1/100000. The separate D32 shadow attachment/light projection
is unchanged. Resize preserves replacement-before-release behavior and the
viewport's required full resync. See the
[Engine KI-008 receipt](../Validation/RendererDepthKI008.md) for attribution,
device support, raw frames, tests, memory cost and finite-precision limitations.

## Leakage audit

Before hardening, these general/public headers exposed SDL GPU types:

| Previous header | SDL GPU leakage | Resolution |
| --- | --- | --- |
| `GpuMesh.hpp` | buffers, transfer buffer, copy pass, device | Replaced by private `SDLGpuMesh`. |
| `MeshProvider.hpp` | device and backend mesh cache | Replaced by private `SDLMeshCache`. |
| `Mesh.hpp` | SDL vertex descriptions/attributes | Vertex layout moved into SDL pipeline code. |
| `Shader.hpp` | shader handles, formats, create info, device | Replaced by private SDL shader helper. |
| `PipelineBuilder.hpp` | SDL shaders, formats, pipeline/create info | Replaced by private SDL pipeline builder. |
| `RenderPass.hpp` | command buffers, textures, sampler, pipeline, pass, device | Replaced by private SDL pass/context. |
| `EditorViewport.hpp` | device, textures, sampler, transfer buffer | Replaced by PIMPL. |
| `SDLRenderer.hpp` | window/device/textures/sampler and pass constructors | Replaced by PIMPL; remains an explicit backend class. |

The post-change source audit finds no `SDL_GPU*` symbol in
`include/gargantuan`. Remaining SDL GPU references are confined to
`src/render/`, `src/editor/EditorViewport.cpp`, explicit Filament/SDL backend
implementation code, backend-specific tests, and dependency/build setup.

## Replacement expectations and accepted dependencies

A future renderer backend can implement `BaseRenderer` and consume
`RenderPublication` without modifying DataModel, input, networking, serialization,
physics, Luau semantics, or exposing SDL GPU types. The remaining backend
coupling is implementation-only: the current executable selects `SDLRenderer`,
and the current offscreen editor viewport constructs the SDL-private pass
stack. Replacing the viewport renderer requires an implementation change in its
PIMPL, not a Studio or EditorHost contract change.

SDL remains the selected platform and rendering implementation. GLM remains an
accepted foundational C++ value representation, Luau remains product
semantics, and the STL is not abstracted. Renderer replacement, a generic RHI,
advanced asset material/mesh-consumer semantics, local lights and advanced environment rendering, retained UI paint production, render
threading, and advanced Play rendering remain deferred. Minimal Play reuses the
current offscreen EditorHost renderer through the publication boundary.

## Local grid rendering budgets

`GridRenderBudget` is a value passed between host and presentation owners.
It has no path to the DataModel, simulation tick, edit gateway, picking, collision,
streaming, network protocol or persistence. It never changes world policy or
authored distances. Invalid settings are rejected as a unit. Defaults stay
32-cell visual pages, two optional LOD preparations per publication and a
32 KiB per-mesh limit in the existing shared staging pool.

- RenderPublisher can select 16-cell pages on first admission for built-in,
  tint-only fields of at most 256 leaves when visual paging is already enabled.
  An automatic request, including one restored from disk, additionally shares
  an admission allowance of 16 occupied leaves per publication. Each fresh
  eligible owner must fit in the remainder or it uses 32 cells in full. An
  aligned 8-cell leaf touches one page, so this bounds newly admitted compact
  fine pages without a page scan. It does not bound canonical pages, optional
  preparation, later edits or elapsed time. A manual page size bypasses only
  this extra admission rule. Reported budgets are requests. Inspect actual
  draws to determine which partitions were used.
  Existing owners pin their partition. Adding definitions or growing beyond that
  bound returns to 32-cell pages in one transactional replacement. No mixed
  partition survives failed admission. Mesh identities and retirements stay
  in the immutable publication. Negative coordinates use floor division.
  Aggregation still uses the 32-cell canonical halo with an exact clipped
  occupied region. Asset pages and logical visual tiles keep their existing size.
- Zero, one or two new distant variants may be prepared per publication.
  Optional preparation never raises derived geometry or per-world byte limits.
  Already ready variants, fine geometry and authored LOD opt-in retain priority.
- The SDL cache may restrict individual shared transfers to 8, 16 or 32 KiB.
  The fixed three 64 KiB pages, alignment, fences, per-packet count and dedicated
  fallback remain unchanged. Each selected packet can compare the two
  automatic limits in the actual transfer order with two integer byte totals
  and the signed difference in the number of transfers that fit. This
  comparison needs no extra copy, allocation, GPU query or mesh handle.
- When the normal grid replacement cannot reuse geometry, an immutable grid
  larger than 32 KiB can take a dedicated upload buffer retired from the
  same local incremental packet. Choose the smallest capacity that fits with
  at most one eighth unused. Charge the full capacity, cycle the transfer
  before writing and upload all new vertex and index bytes. This never
  transfers geometry, identity, bounds or an upload witness. No spare
  survives the packet. Full recovery, release after submission, the shared
  pages and transfers for other domains retain their existing policies.
- Passive frame counters expose submission, existing completion and presentation
  waits, visual admission, staging pressure and the texture cache's live
  deferral count. A frame with no resident grid has no calibration capacity.
  An enabled optional upload budget must still have a resource slot, a quarter
  of its bytes and a quarter of its mip area free. The optional frame cost
  view latches byte and camera triangle differences over one draw. Mesh
  application time includes CPU preparation. The core library consumes only
  visual settings and never loads telemetry or queries the OS for calibration.

## Standalone calibration ownership

The standalone graphical host owns one `calibration::GridSession` when a user
requests narrow visual overrides or opts in to automatic control. No Studio,
server, project or script can turn it on. Nothing is enabled by default.
Automatic control needs no telemetry library. The default learned budget is
session-local. A separate local profile opt-in permits one 40-byte file at
`%LOCALAPPDATA%/Gargantuan/Renderer/grid-budget.local`. The host loads this file at setup
and saves only on a clean exit with a fresh safety decision. The versioned cache checks the viewport, target Hz,
a local compatibility checksum of adapter, backend and driver, budget bounds
and record integrity. A matching checksum only suggests compatibility. It never enters telemetry or logs. Missing or incompatible data
is a cold start. Explicit reset removes the profile. There are no project
paths or raw observations in the cache.

The graphical host owns an optional Windows pressure monitor. Its thread can
poll local system counters at most once per second while receiving a recent
frame heartbeat. Only this worker requests below-normal thread priority.
The worker checks memory before opening a provider. Opening Windows counters
can exceed the entire 100 ms poll budget. It skips the subsequent collection
if the budget expired or the frame heartbeat is absent or older than 250 ms.
It rechecks both before accepting a result. A dropped poll has to prime
again. System calls already in progress can outlast this budget.
The worker does not own renderer or game objects. An exact unique hardware adapter
match is required for the DXGI budget. Missing capacity or an unsupported
platform means no observations. The host reads only the latest atomic safety
decision. Stale decisions have no value. Shutdown stops and joins the worker
outside the gameplay loop, with no frame waits. Timings are sampled from
completed work. The monitor cannot request a synthetic draw, readback, fence
or clock change. See [the separate telemetry capability](TelemetryIntegration.md#independent-calibration-capability)
for opt-in and revocation behavior.

### Standalone controls

Append these flags to a graphical Engine invocation. Headless and EditorHost
modes reject active grid controls. No setting enables the V1 crash or performance
channels. No project file, environment variable or machine-wide setting opts in.

| Option | Effect |
| --- | --- |
| `--grid-calibration auto` | Start passive local control when the capacity monitor is supported |
| `--grid-calibration off` | Default. No learning, profile access, monitor or calibration library discovery |
| `--grid-calibration reset` | Clear the local profile and exit without launching a target |
| `--grid-target-hz 60` | Reference deadline for automatic control, 30 to 240 Hz inclusive. This never paces frames |
| `--save-grid-calibration` | Permit local reuse with auto. Omit for a fresh session |
| `--grid-page-cells 16` | Pin the request for **new** eligible visual owners to 16 or 32 |
| `--grid-lod-preparations 1` | Pin optional distant preparation jobs to 0, 1 or 2 |
| `--grid-upload-kib 16` | Pin the maximum shared bytes per eligible mesh to 8, 16 or 32 KiB |
| `--share-grid-calibration` | Separate opt-in with auto. Allow one coarse in-memory offer only. No network path |

Manual fields take precedence with either auto or off. Unknown values and
incompatible combinations reject the invocation. Reset and opt-in flags
cannot be combined. With auto and no sharing flag, a missing or installed
telemetry DLL makes no difference to local control.

### Safety and decisions

The previous frame must leave at least 25% of the deadline and at least
1 ms unused. Submission must be within one eighth, completion and presentation
waits together within one third. A discontinuity, missing submission,
resync, exhausted optional budget, staging contention, material deferral or
unavailable host capacity prevents the read. The decision uses the entire
frame interval, so a tightly paced or synchronized display may never qualify.
A monitor witness expires after 1.5 s. System signals have sampling latency.
The host does not add live GPU queries or file, network or loader calls to
the loop.

- The monitor requires two successive healthy intervals. Deny at CPU 70%,
  three ready tasks, summed GPU engines 80%, other GPU work 15%, disk queue
  0.75, disk time 40%, network 1 MiB/s or one queued packet. These conservative
  totals may include unrelated processes and other adapters. An ambiguous
  active WDDM device, unavailable provider or slow counter poll also denies.
- Deny at physical memory use 80%, commit use 85%, local video use 70%,
  nonlocal video use 60%, less than 4 GiB free host memory or less than
  512 MiB of local video headroom. The worker uses the active adapter's DXGI
  budgets and total dedicated usage. Process and adapter tokens are transient
  on that worker and never form part of an aggregate.
- During initial startup the worker skips its first five one-second
  checks. A new session therefore cannot open the Windows provider
  before its sixth wake. Missing frames or low memory may delay this
  further. Elapsed time never grants permission.
- The first negative poll clears the permission witness immediately.
  After two consecutive negative host checks the worker skips the next
  three checks and discards its rate baseline. It then needs a priming
  poll and two clear measurements. Missing frames are cheap to reject
  without a provider call. They break a run of consecutive refusals,
  as do clearance and priming. This delay can postpone learning on a
  host that has just recovered.
- Discard an interrupted observation window. Require 32 healthy frames and
  250 ms before recovery. Arm only a prospective sample, accept every fifth
  healthy submission at most once per 2 ms and recheck before use. The
  bounded estimator needs 32 to 128 samples and four real mesh uploads per
  window. It requires two agreeing windows and a three-second cooldown after
  a change. There is no catch-up queue.
- Estimate host time per uploaded byte, submit and synchronization cost,
  camera triangles per output pixel and whether 16 KiB staging admits more
  copies than 32 KiB. Compare large transfers separately from small LOD
  updates. Frequent expensive edits may select smaller pages for the **next**
  eligible owner. A mean of at least one camera triangle per eight pixels,
  costly submission or long waits favor one job. After adopting the lower
  cap, two jobs require a density below one triangle per ten pixels as
  well as affordable submission and waits. The two-window rule and
  cooldown apply in both directions. Only repeated net savings can narrow
  the automatic staging limit.
  New recommendations never migrate an active page set. The existing exact
  fine mesh remains available while optional variants prepare.
- Window summaries and the profile stay local. Only a stable decision under
  a fresh capacity witness can make the independent offer. No performance
  reading is required to play or to use a manual setting.
