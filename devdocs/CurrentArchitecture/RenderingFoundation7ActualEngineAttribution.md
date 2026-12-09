---
status: implementation-candidate
owner: rendering
related_code:
  - tools/rendering-foundation6/ProjectWorkload.cpp
  - include/gargantuan/render/SDLRenderer.hpp
  - include/gargantuan/render/RenderExtractor.hpp
related_adrs: []
---

# Foundation 7 actual Engine execution attribution

The existing project workload can optionally add a bounded geometry fixture to
the freshly deserialized in-memory project. It does not edit or save the source
project. Original cases without `ExecutionFixture` or `RendererExperiments`
retain their original options, readiness schedule, CSV columns and summary
fields. There is no runtime renderer, Physics or Terrain execution change.

## Private case additions

```json
{
  "ExecutionFixture": {
    "Count": 10000,
    "VisibleCount": 256,
    "Layout": "Sparse",
    "DynamicPercent": 1,
    "CastShadow": false
  },
  "RendererExperiments": {
    "VisibilityMode": "Indexed",
    "Instancing": false,
    "InstancingOrder": "Proof",
    "ReuseInstancePreparation": true,
    "ShadowIndex": false,
    "ProfileDetailed": false,
    "CompactTraversal": false
  }
}
```

These additions overlay an ordinary case with its exact saved project, camera,
lighting, resolution and local quality. They are not a substitute for that case.
Count and VisibleCount are integers from zero through 100000, with VisibleCount
at most Count. Layout is Sparse, Clustered or Overlap. DynamicPercent accepts
only 0, 1 or 100; changed count is the percentage rounded up, and zero at Count
zero. Unknown fields, incorrect types and bounds fail explicitly. Requested
controls absent from an older source build also fail; they are never silently
ignored. Effective settings and available controls are written to the report.
Options not explicitly requested keep the existing SDL defaults. Instancing
continues to require its explicit opt-in.
InstancingOrder accepts Proof or Contiguous and changes the existing ordering
flag only when explicitly supplied. The report exports its effective option.
Contiguous execution retains the renderer's existing qualified-backend gate;
requesting the option does not make unsupported backends use the Vulkan path.
Use explicit Contiguous arms for current/improved retained-grouping comparisons
and retain Proof as a separate correctness control. The object accepts at most
seven fields; original cases keep their default ordering.

Each object is a real ordinary Part parented under a new Folder in the same
selected WorldRoot used by Engine publication (Workspace or its selected region),
with Anchored=true, CanCollide=false, CanTouch=false and the requested CastShadow.
Its initial position is deterministic in the fixed camera's basis. Sparse fits
the visible prefix within the frustum and spreads remaining Parts behind the
camera; Clustered uses bounded groups; Overlap deliberately increases overlap.
The same VisibleCount gives the same initial visible prefix regardless of total
Count. Prefix Parts keep their physical size for that VisibleCount. Authored
objects, GASP geometry, native Terrain and existing Physics remain present.
This is geometry/publication/renderer workload evidence, not a Physics-throughput
benchmark or a production recommendation to disable collision.

The fixture stays static during the existing readiness warmup. Measured mutation
index starts at zero in every arm, independent of preparation duration. Each
frame changes the deterministic rotating subset through normal SetCFrame calls;
motion is bounded and does not move the prefix across the frustum. A requested
update that would round to a no-op at the selected world precision fails rather
than pretending to produce dynamic work. Input pose fingerprints are captured
before measurement and after the first measured mutation, outside timed scopes.
The final full native publication must contain every fixture ObjectId and match
the requested frustum working set exactly. These are frustum-membership gates,
not proof that every Part contributes an unoccluded pixel. The authored ordinary
background count is reported separately. Fixture fingerprints do not establish
equivalence of authored background dynamics: retained deformables require equal
simulation/warmup phase and separate background-output controls across arms.
Source dirty limits can legitimately
cause a full publication during high churn; raw publication counts expose that
behavior instead of bypassing it with direct RenderPublication fixtures.

## Attribution hierarchy

Requested runs additionally write `attribution-frames.jsonl` and an
ExecutionAttribution summary. Existing `frames.csv` remains available unchanged.

```text
fixture setter wall scope
EngineStep wall scope
  simulation / services / publication / renderer dispatch
  SDLRenderer Draw wall scope
    projection/application
    command recording and submission
      shadow / sky / opaque / resolve / GUI recording
        index query / instance preparation / material work
    explicit whole-frame GPU completion fence wait
```

Setter time includes deterministic fixture-index/pose calculation and the normal
setter calls. EngineOutsideDraw is EngineStep minus the nested backend Draw wall
scope; it includes simulation, services, extraction, overlay/copy and dispatch
costs. It is not an isolated simulation or publisher timer. SetterPlusEngine is
the sum of two sequential measured scopes. It excludes reporting, fingerprinting
and process-memory sampling overhead, so it is not application frame throughput
or game FPS. JSON construction and file writing occur outside those clocks.
Cold first EngineStep, renderer setup, Engine startup and fixture construction
are retained separately from steady measurement. Process-private snapshots at
load/renderer/Engine/fixture/first-step boundaries are endpoint observations,
not a continuously sampled cold peak.

Publisher profiling follows the explicitly requested ProfileDetailed flag. With
it off, unavailable publisher clock columns are zero and are not evidence of
zero extraction work. With it on, existing dirty capture/expansion, extraction,
construction and reconciliation clocks are reported. Compare matched detailed
on/off arms to estimate instrumentation overhead; do not prescribe overhead
percentages from source. All nested host scopes are nonadditive. No isolated GPU
pass time, hardware counter or GPU timestamp is invented.

The tool exports existing B/C/D metrics only when their actual types/fields are
present. B's query/build/last-maintenance fields are last-operation clocks;
insertion/removal/update/reinsertion counters are cumulative owner observations.
C preparation builds/reuses and ordinary draw/upload counters are cumulative;
preparation capacity is a retained-vector gauge. D visited/query/node/candidate
and query-nanosecond counters are cumulative; candidate capacity is a gauge.
Keep raw before/after and per-frame data; delta cumulative counters to attribute
one frame. Camera detailed counters depend on ProfileDetailed. Index candidates,
frustum selections, draw counts and visible pixels are distinct facts.

## Resource inventory

The post-measurement full publication and resident AssetService catalog supply
a shared-backing ledger. It counts each typed vector backing once and retains
all observed roles, including canonical decoded images/mesh/collision arrays,
neutral Scene/Terrain/BlockGrid geometry, texture publication sources and nested
viewport mesh arrays. It records vector size bytes and capacity bytes separately.
Catalog queries do not resolve/reimport resources. Reference counts include the
temporary diagnostic catalog snapshot and do not imply exclusive ownership.

| Owner/domain | Observable accounting | Qualification limit |
| --- | --- | --- |
| Canonical assets | Catalog/payload counts, unique vector size/capacity, existing retained-artifact/collision byte counters | Strings, variant/control storage and several nonvector payloads are not deep counted; artifact totals overlap vector totals |
| Native Terrain Field | Existing Field owned-byte/page counters | Source ownership only; no generation, residency, publication or collision-readiness amendment |
| Neutral mesh and texture arrays | Deduplicated actual final-publication backing | Shared canonical/neutral arrays are charged once; logical bytes are not device residency |
| Backend CPU mesh arrays | Explicit unknown | Current workload API does not expose the converted CPU backing/capacity |
| Texture sources/views/preparation | Existing renderer byte gauges and upload/staging counters | Terrain palettes share existing ledgers; these gauges must not be blindly added |
| Instance records and preparation | Existing upload traffic and C retained-vector capacity when available | Record-slot/device capacity and allocator overhead remain unexposed |
| B visibility index | Actual available capacity/nodes/objects/operation counters | Estimated container accounting has its owner's stated scope; not complete allocator or device memory |
| Historical publications | Harness retains only Last; backing sharing is deduplicated in the selected snapshot | Other owners' retained generations are unknown; no universal history total |
| E editor readback slots | Absent from timed SDLRenderer runtime | The optional auxiliary still uses a separate later Editor renderer; no claim about an active editor's slots |
| A diagnostic staging | Environment-enabled state; known 64 MiB logical admission limit | Actual collector bytes have no public getter; logical release can precede SDL physical retirement |
| SDL/driver retirement and shadow allocations | Explicit unknown where no named byte getter exists | Handle-release counts are not physical retired bytes or total VRAM |

The inventory combines final source arrays after timing with renderer gauges at
the measured end; the extra full resync may recreate backend resources. It does
not sum those snapshots into a simultaneous physical peak. Sampled process
private memory remains a separate process metric, not VRAM or additive ownership.
E's three logical presentation slots do not bound all pending native uploads,
device commands or driver-retained allocations. Its busy/full-resync protocol
and real completion/retirement proof belong to that lane's composed qualification.

## Bounded execution-overlap alternatives

These are source-backed options for review after root's actual Engine matrix;
none is implemented by this instrumentation.

| Option | Existing support and work avoided | Additional costs/boundaries | Current decision |
| --- | --- | --- | --- |
| A: retain synchronous ownership, remove/reuse serial work | Engine publishes immediately before Draw; B/C/D can reduce discovery/grouping/caster work without a queue | Main still waits for preparation/submission and this qualification's explicit completion fence | Control; measure total SetterPlusEngine and actual selected content first |
| B: coarse immutable CPU jobs through existing JobSystem | Existing Submit/JobGroup and worker exception capture can compute independent bounds/conversion/classification | Immutable snapshot retention, bounded admission, join/merge cost, stable legacy order, stale revision/resource checks; workers cannot use live Part setters or mutate the graph | Conditional experiment only if residual CPU preparation dominates and a bounded independent chunk exists |
| B subcase: independent view preparation through the same pool | Per-view immutable inputs can separate some pure work | Shared GPU caches and RenderProjection query scratch are mutable; views need disjoint scratch and resource/currentness boundaries; device commands remain with the qualified owner | Component-only exclusive-copy experiments; no production overlap or automatic parallel-loop conversion |
| C: bounded pipelined preparation | Immutable published input could separate preparation from a later authoritative/device collection point | Frame identity, fresh consumer permission, retained bytes, cancellation, backpressure and input/image age need independent qualification | Deferred; component worker speedup does not establish a safe or faster frame pipeline |
| D: dedicated render owner with a bounded publication queue | Immutable publication boundary is a possible ownership seam | Device/command-thread ownership, resize/teardown, backpressure, publication retention bytes, latency/input age, resource revision and completion retirement; queueing does not remove GPU cost | Deferred; no measured residual critical-path justification established here |

JobSystem currently has Main/Worker execution behavior, a mutex-protected queue
that can grow, JobGroup completion, default draining shutdown and no cancellation
tokens/work stealing. Thus a rendering owner would need its own bounded admission
and lifetime proof; the existing pool alone is not a bounded rendering pipeline.
Engine's current publication/Draw path is synchronous, and current passes hold
mutable CPU/GPU caches. Moving a clock off Main does not establish less total
work or useful overlap. Root's matched measurements, retained bytes and latency
evidence must choose an experiment; this lane adds no thread or scheduling owner.

## Qualification still required

Root exclusively builds/runs native and GPU work. Validate unchanged original
cases; Count zero; bounds/type/unknown/unsupported denials; exact fixture and
frustum counts; equal first input/final published fixture fingerprints across
matched renderer arms; 0/1/100% update calls; original GASP/Terrain/Physics
presence; linear/indexed/automatic and instancing/reuse/shadow arms under matched
content; and detailed on/off overhead. Sparse fixed-visible sweeps expose work
proportional to total world size; clustered/overlap controls reveal degeneracy.
No overall speedup, crossover or execution-overlap result is accepted from source
alone or from the earlier direct-publication synthetic benchmark.

Source evidence is pinned to base `fed23190a6adb4eb03aade5429d6597ea68c7de6`
for the existing contracts: Engine.cpp publishes/draws synchronously at the end
of Step; RenderExtractor.hpp exposes RenderPublisherProfile and profiling opt-in;
runtime/JobSystem.cpp owns the growing queue, worker domain and group completion;
SDLInstanceRecordCache.hpp bounds records at 131072; SDLGpuMesh.hpp distinguishes
retained CPU mesh data and SDL device buffers; SDLTextureCache.hpp exposes the
shared source/view/preparation ledgers. B/C/D/E metrics and behavior remain
candidate-source-dependent and are qualified in root's composed closure. A's
logical diagnostic admission contract is the separate diagnostic commit
`2d5c42b5fc904076c38a5667f1792afe61957dd2`, not proof of a getter or physical
memory total in older builds.
