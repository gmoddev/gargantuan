---
status: implementation candidate; source review complete, native qualification pending
owner: large-world-rendering frame-publication lane
last_verified: 2026-11-30
---

# Detached static collision preparation

## Evidence and decision

The accepted throughput base `3f45478c28bba79fdc38f7f1073fc0ae3b1f6c13`
records Main collision preparation nested inside publication. The short optimized
trace reports publication p95 about 24.7 ms and maximum 32.9 ms. This is retained
prior evidence, not a measurement of this candidate. Native05 EditorHost SHA256 is
`8f089b40e83891778f5ebbf38b41177f98a93db9e643fab0ced14d23dcbcd1d6` and Player is
`eeb77213bde05efcd4d1d5f1b9b98c06ae4fcfb6e6b59951554e1a9103d23133`.
Hosted callback gaps do not measure foreground GPU time.

The synchronous critical path is `EditCoordinator::Publish` →
`RuntimePublisher::Stage` → `PhysicsStage::Stage` → `PhysicsWorld::CreateBody` →
Box3D `GetNativeMesh` → `BuildBox3DMeshChunks` → live body/shapes. The builder
creates a global adjacency mesh and bounded 255-triangle local BVHs, preserving
the globally identified edge flags. Stage creates live bodies immediately.
Spreading live Stage across frames would violate its no-query/no-step safe-point
contract. The chosen split moves immutable native BVH construction to workers;
all live body creation, Field/content admission and atomic install remain Main.

Root approved this boundary before implementation. There is no new Luau API,
thread pool, physics dependency change, GPU queue or alternate geometry format.

## Native boundary

`PhysicsWorld::ReserveMeshPreparation` is Main-only and accepts bounded geometry
counts. A successful null permit means an unsupported custom provider retains
the original synchronous Stage path. Main allocates canonical conversions only
after admission, then `PhysicsMeshPreparation::SetSources` binds immutable buffers
exactly once. `Run(stop_token)` owns only sources, detached mesh blobs and a shared
reservation ledger. It cannot access the backend, world, bodies or mutable cache.

`PhysicsWorld::AdmitMeshPreparation` is Main-only. It checks the exact world
ledger, live lifetime, completed state, canonical identity and active-cache
conflicts. A distinct `PhysicsMeshAdoption` handle pins the adopted native resources
while existing body creation reuses the exact buffer pointers/resource/revision.
The handle is never placed in the worker-held result. Consequently, late worker
destruction can only return reservations and destroy detached blobs; it cannot
retire live accounting through a raw backend pointer. An adopted handle may
outlive its world safely, but must still be destroyed on Main.

Before adoption, PhysicsStage checks namespace, spacing, selected chunk keys,
indices and exact positions against the publication candidate. A same-key changed
geometry is stale. Existing live-cohort transaction rollback, failed-retirement
quarantine and revision publication are unchanged.

## Bounded admission and cancellation

The backend lazily creates its detached ledger only on first use. Admission
reserves existing active resources plus all permits against the configured
resource/canonical/native ceilings. Synchronous cache misses subtract outstanding
reservations from their available budget. The native bound includes the global
mesh and all retained local blobs simultaneously, not merely final bytes.

There are at most four batches, 128 sources per batch, and 64 MiB aggregate
scratch reservation. Per-source scratch charge is
`2 MiB + 128 * vertices + 512 * triangles`. This deliberately conservative work
reservation covers conversion arrays, pinned builder arrays/hash tables, and
bounded local reconstruction. It is not measured allocator overhead, resident
memory, native-shape bytes or a replacement allocator quota. Native blob bytes
are charged separately. Count bounds remain 262,144 vertices and 1,048,575 indices
per source. A large source cohort can be denied before canonical allocation and
use the existing source packet fallback; denial never implies readiness.

Abandoned, failed, canceled and unadopted completed work returns charges through
a mutex-protected ledger without a backend pointer. Adoption transfers charges
once to exact active resources and releases excess. World destruction invalidates
the shared lifetime before destroying live state. TerrainRuntime still joins its
existing two-worker JobSystem before provider teardown.

Cancellation/lifetime checks occur before and during conversions, during bounded
validation, between local chunk builds and after global construction. Each batch
has a 30-second elapsed deadline checked at those boundaries. A single native
`b3CreateMesh` call is not preemptible. Queue time counts toward that deadline.

## Existing coordinator

Only source-backed RuntimePublisher opts into detached preparation. Fully resident
Terrain and custom publishers keep their original path unless they opt in.
Coordinator transitions are geometry preparation → Main reserve/bind → worker
cook → Main publication. No wait/join is added to Poll. A dispatched cook is
observed on a later poll, even if it completes immediately.

Original immutable snapshots, expected Field/logical revisions and activity
generations are revalidated both before dispatch and before publication. Geometry
is not committed while cooking. Canceled work can release its coordinator leases
while the detached worker retains disposable sources; it cannot publish afterward.
Independent completed jobs can progress around an unfinished disjoint cook;
overlapping dependencies retain their original ordering.

The existing AssetCollision/SolidGeometryCompiler path already builds immutable
canonical data on JobSystem, but AssetService::Decode waits for its JobGroup and
does not cook Box3D resources. Reusing that synchronous API would recreate a wait.

## Pinned dependency finding

Box3D gitlink `8441b4a06d6d09dcfb0b0f704df4d847d1437b92` was inspected read-only.
`src/mesh.c` creates/destroys owned mesh buffers without a world argument and has
no mutable file-scope cook data. `src/core.c` uses atomic allocation accounting;
allocator/log/assert callbacks and length-unit globals are read by the operation.
Engine source/tests do not reconfigure these globals at runtime. Concurrent cook
support therefore requires immutable process configuration and focused native
concurrency/sanitizer evidence; this source audit alone is not that qualification.

The pinned recursive native builder is not interruptible inside one call. Its
invalid-bounds and failed-DFS-sort paths can return null without releasing every
temporary allocation; its allocator also does not provide recoverable allocation
failure. These pre-existing dependency limitations are retained. The Engine still
validates indices, finite geometry and degenerates before entry and rejects
changed/rejected native geometry. This candidate neither changes the dependency
nor claims hard wall-clock preemption or native allocator-failure recovery.

## Diagnostics and qualification

New trace scopes separate `PhysicsDetachedMeshCook`, `PhysicsCookedMeshAdmission`,
`PhysicsNativeMeshLookupOrCook`, `PhysicsLiveBodyCreate`,
`PhysicsLiveBodyRetirement` and `PhysicsLiveCohortStage`. Existing collision
residency diagnostics now expose batch/canonical/native/scratch reservations.
These spans are CPU wall intervals, not GPU timestamps. Existing GPU mesh upload
submission likewise measures CPU buffer allocation/copy/submission only.

Focused tests are authored in TerrainPhysicsStageTests and TerrainCoordinatorTests
for concurrent cook/query parity, exact tunnel geometry, atomic install/discard,
stale geometry and repeated adoption, resource/scratch exhaustion, malformed input,
cancellation, abandoned/foreign/retired owners, parallel cooks, and independent
publication sequencing. Existing tests retain custom-publisher synchronous
fallback, coherent Field/content publication, body rollback and retirement faults.

Final candidate checkpoint: Windows compilation and the focused coordinator,
physics-stage, source-residency and player regressions passed. The real textured
Hybrid managed journey passed direction reversals, edits/return and fresh-process
reopen. In one matched 128m out/return pair, Main collision preparation p95 fell
from25.21ms to0.68ms; detached worker cook p95 remained25.96ms. Main publication
p95 fell from25.25ms to13.50ms. The candidate also enables material blending and
optional visuals: grouped mesh/material preparation now costs13.26ms p95. These
CPU elapsed spans and hosted callback gaps do not establish foreground frame rate
or GPU duration. The full receipts, failures and production hashes are retained
under the campaign's Native03 delivery and PerformanceComparison.json.

Sanitizer coverage, pinned allocator-failure recovery, hard cook deadlines and
practical foreground frame-time qualification remain open. Passing focused tests
does not close those gates or establish hitch-free play. Computer Use was disabled
by the owner before final native qualification; no new foreground pass is claimed.
