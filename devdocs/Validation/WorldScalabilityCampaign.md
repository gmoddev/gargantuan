> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `de2679de815c546703a3b791d015f6ee6733034d5cff80efe338a10fc68237e7`.

# World scalability and rendering maturity campaign

Implementation in progress; no promotion or complete release qualification yet.
Initial source checkpoint: `85ffa8fb2d56c8e6348d784e122ad71b9dcec64b`.
Branch: `campaign/world-scalability-20261128`, baseline
`b350fd5406776353d680af05ef1bd811bed4ef46` (published runtime integration plus
benchmark-only correction). The later moving-compound acceptance branch has no
newer physics/BlockGrid implementation to merge over the lifecycle integration.
Published Studio: `56d4ef04270da0445a2ee4933cdc50f18f67f39e`;
Node: `bc9add3c4b982a732db750485e12bee7a8603217`.

Canonical Groundwork remains untouched: ProjectGroundwork
`e5d0848b70784b9cea2db5cd66904a8ce06b0fcd`, dedicated Classic checkpoint
`684e8175648f0474287ec32c38e79df8b586cffd`, Hybrid
`efe78e732d8518577112cc46708662f7ec9636c6`. Their actual deficiency register,
native receipts and comparative screenshots are retained in Hybrid Docs.
Acceptance adaptations require independent branches and save identities.

The companion creator-maturity supervisor owns application preferences,
VSync/pacing, save compatibility, Steam, authenticated session integration and
Studio. This branch owns spatial storage/publication/admission, queries,
collision, block/terrain materials and shipped locomotion. Geometry/material
changes must preserve application, gameplay and domain lifetimes, responsive
pause UI, direct startup and the separate graphics-configuration interface.

## Disposition ledger

| Finding | Current work; remaining acceptance |
| --- | --- |
| 009 preview shadows | Cause remains unconfirmed; CastShadow comparison and foreground reproduction pending. |
| 010 cell sizes | Discrete 3/4 support implemented in the candidate; native addressing/physics/roundtrip/replica tests pending. |
| 012 / 016 primitive materials and UVs | Definition-level Lua and EditorHost authoring implemented, including bounded UVs, asset pins and conditional BGRD v5. Native execution and directional-material render qualification pending. |
| 013 finite world | Game-policy qualification limit; residency/scale guidance and acceptance pending, not a presumed Engine defect. |
| 017 foliage visibility | Original cause remains unconfirmed; large-world geometry/opacity reproduction pending. |
| 018 internal boundaries | Private 32³ render pages implemented; source regressions cover same-grid hidden faces across pages. Unrelated moving grids retain independent ownership. Native execution pending. |
| 021 collision | Static same-participation cube cuboids aggregate within native leaves into providers of at most128 children. Original pieces still charge the65536 world ceiling;4096 providers/grid remains. Fragmented-world native tests pending. |
| 022 queries | Native provider identity/category filters implemented; mixed-world/filter/authority verification pending. |
| 023 edit stalls | Bounded page-local draws/cache implemented; dependency detection still scans leaf identities. GPU retirement, actual edit latency and ordinary-path gates pending. |
| 024 terrain textures | Opt-in triplanar material path implemented; mixed/unsupported material triangles retain tint fallback. Graphical/LOD/edit verification pending. |
| 025 terrain scale | Resource-specific admission diagnostics implemented without raising limits or adding demand-driven residency. Actual384m denial must be reproduced before naming its exhausted resource. |
| 027 uphill speed | Shipped policy consumes unspent tick displacement; retained native Terrain probe passes. Complete native build/domain/platform/network qualification pending. |

## Initial locomotion evidence

`WorldScalability/LocomotionNative.json` records the edited shipped Luau policy
loaded as an ordinary test ModuleScript in published native EditorHost, using
the retained packed-Terrain slope fixture and public capsule admission. Stock
baseline uphill speed:31.0162m/s against configured16m/s. Candidate one-second
uphill horizontal distances at30/60/120Hz:14.0512/14.3311/15.0372m with positive
rise. Flat16m/s walking,24m/s sprinting and jumping pass. A floor solve's tiny
positive velocity roundoff required a bounded grounded epsilon to preserve jump
eligibility. This verifies script policy against the existing native runtime;
it is not an executable built from the complete candidate or an ordinary-path
performance gate. PlayerRuntimeTests adds a permanent actual per-tick slope
displacement regression; its compiled result remains pending.

## Native qualification update — November 29 UTC

Linux Release compiled the Engine and focused native targets with Clang19.1.1,
CMake3.31.10 and real shaderc. Runtime source was `811cf6165`; the initial build
also included the recorded test-only PhysicsWorld constructor correction. The
first focused run passed7/10 tests and retained three failures: default
non-Archivable clone setup, client-authority mutation in a query fixture, and
the useful one-metre step traversal regression. Correcting the first two test
fixtures, without widening runtime permissions, passed BlockGridBinding,
PhysicsBackend, Foundation and SpatialDomain (4/4,2.12s). The movement failure
requires a policy correction and remains open until the candidate native rerun.

A separately instrumented standalone BlockGridField target passed ASan, UBSan
and leak detection (1/1). Its field/codec/storage/geometry source coverage is
not full-core, controller or renderer sanitizer qualification. Original failed
configure/build/test attempts are retained alongside successful retries under
the campaign's `.validation/qualification worker` evidence directory. The Linux packaged player
before the diagnostic follow-up has SHA256
`112e020d59f4ada432420ff2e83aba30f4561cbb8942f979bc4b710907867965`.

The companion supervisor independently composed all five campaign checkpoints
through `37e97ea68` into its Windows integration tree. Its actual native build
compiled core/renderers, shaders and test targets. Its initial focused matrix
reported passes for Terrain field/coordinator/render/runtime, BlockGrid field,
render-edit, persistence/session, authenticated simulation/protocol, application
settings and Release packaging, and the same three world-owned failures above.
Those are companion-reported results for its composed source, not receipts for
an executable built solely from this branch. Updated policy/diagnostic execution,
foreground material/visibility checks, actual world scale, construction latency,
full sanitizer coverage and the formal ordinary Workspace performance gates
remain required. No promotion is qualified.

## Build admission history

Sustained builds use qualification worker's common worker lease. Initial acquisition was
Busy under CreatorMaturityStudio; no competing load or sustained local fallback
was started. Subsequent Linux qualification uses an isolated, bounded task
container on qualification worker while the companion owns the Windows build worker. No
larger-world, texture screenshot, multiplayer, construction-latency
improvement or promotion success is claimed at this checkpoint.

Additional focused checks: four opaque shader variants compile using the existing
shaderc tool (2.60s total; `WorldScalability/TerrainShaderCompile.json`); all fourteen
embedded binding-test Luau fixtures compile; native class generation succeeds in
the isolated worker workspace. Documentation integrity passes with534documents,
85declarations and zero errors. The generated creator reference now reads this
candidate's pinned source rather than the historical spatial reference. None of
these checks substitutes for a complete native C++ build or rendered appearance.

Follow-up checkpoint `31218d7d832a75ab7b66889513e32d625cf76c21` adds
EditorHost face authoring and rejection/undo/reopen regressions, face-asset audience
denial tests, and native Terrain/controller and duplicate/domain query assertions.
Independent source review follows that checkpoint. Source assertions are not test
execution receipts. No chat reservation or foreign worker lease is used; Windows
integration is performed by the companion under its own valid host admission.

Independent source review corrected mixed Terrain palettes promoting zero-scale
entries into PBR shading, missing first-publication texture-view demand for
generated draws, and full-resync page admission silently omitting an oversized
grid. Focused regressions now cover those cases and noncolliding opaque/cutout/
transparent foliage across a native render-page boundary. These native/GPU
regressions were initially unexecuted; the native update above identifies later
executed coverage. The foliage source assertions do not reproduce
or resolve the owner's larger-world visual report.

`WorldScalability/LocomotionReview.md` and its separate native receipt extend the
existing-binary policy probe to stairs, descent, jump edges, airborne re-jump
denial and an explicit named-domain BlockGrid at30/60/120Hz. Native downhill
contact projection still produces small horizontal speed variation (observed
peak17.51m/s); the correction bounds extra step-assist travel, not all native
contact displacement. No exploratory per-tick preview query ships.

Isolated game acceptance sources: `C:/Groundwork/Acceptance/Classic` branch
`groundwork/acceptance-scalability-classic-20261128` at `f4ca27c`, and Hybrid
branch `groundwork/acceptance-scalability-hybrid-20261128` at `8837a1a`.
Public CreateProject generated independent identities
`59aebc4fe709f489f163c81220759814` and `03c52ad1fabb1cc448f8ff48490a9c3b`.
Both remove mirrored halos/hidden duplicate grids/query fanout; Hybrid additionally
binds textured Terrain, uses native primitive face materials and enables the shipped
controller. Their adapted sources are not yet authored into native scenes or
packaged/played with the candidate Engine. Existing game packages/saves are intact.
Their full-world measurement helper now requires the actual Engine revision and
hashes its executable rather than recording the historical baseline unconditionally.
