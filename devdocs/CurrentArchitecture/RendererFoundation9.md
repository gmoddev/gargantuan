---
status: current-isolated-opt-in
owner: rendering-and-runtime-assets
last_verified: 2026-12-05
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `6bb0492fd02e6cf98098c680d477af96e4f2a4b35038d102d124ca2588c7f294`.


# Rendering Foundation 9: bounded ordinary geometry LOD

This isolated foundation extends qualified Engine `461d90896` with optional
prepared geometry for ordinary static opaque MeshParts. It is distinct from the
older ViewportFrame Foundation 9. The default remains disabled. Enable native
publisher construction and trusted offline package preparation explicitly with
`GARGANTUAN_RENDER_MESH_LOD=1`, or use native `SetMeshLodEnabled` for a publisher.
No script, Studio or network schema exposes a new policy.

The [decision record](../../docs/adr/Rendering9GeometryLod.md) defines the recipe,
limits, ownership and compatibility. Canonical geometry remains authoritative for
collision, queries, picking and shadows. Terrain, TV1 and deformable/skinned meshes
do not gain this path. There is no HLOD, meshlet, virtualized geometry or backend
replacement.

## Ownership and execution

AssetService prepares at most two derived levels through its existing two workers
and import/preparation serialization gate. The private MIT meshoptimizer 1.3
simplifier is pinned at `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`.
Per-primitive border locking and weighted normal/tangent/UV simplification retain
exact canonical vertex attributes, then compact the selected subset losslessly.
The disposable `GARGLOD1` artifact binds canonical content and the pinned recipe;
decoding validates ranges, mappings, source membership, counts and digest.

The default batch admits eight meshes/8 MiB source; individual input is bounded
to 65,536 vertices/196,608 indices without skin or skeleton. Simplifier scratch
has an 8 MiB allocator ceiling. Cancellation and the two-second cook deadline are
checked between upstream calls; this is not hard preemption inside a call.
Optional geometry and prepared textures share the existing 16 MiB owner allowance
and combined 64 MiB CPU ceiling. Charged capacities include descriptors, encoded
backing, source holds and conservative work/decode reservations. Logical bytes,
external publication holds, upload traffic and backend buffers are separate.
Fine and coarse device/packed buffers coexist: no process-RAM or VRAM saving is
established.

Exact-content aliases share derived immutable backing. An owner-monotonic nonzero
generation identifies each new prepared level in two dedicated native domains;
deletion/re-admission never resets that generation. Canonical source revisions
and actual immutable backing remain part of publication validation. Stable
denials bind exact source/policy/pressure witnesses; transient worker and
allocation failures remain retryable. Scoped alias handoff retains charges until
the new owner has acquired the backing.

The publisher admits complete bundles only after existing textures, Terrain,
BlockGrid, logical and UI work within remaining ordinary publication capacity.
Terrain's extra allowance cannot fund optional meshes. Incremental metadata fits
after existing choices; omitted bindings remain fine until fresh full admission.
Committed availability is not native GPU readiness. Actual readiness, exact
fine/coarse revisions and complete material closure gate per-view selection.
Near-plane/W crossings, nonaffine models, stale/unready resources or capacity
exhaustion retain fine geometry. The projected Euclidean error estimate uses
0.75/1.0 pixel enter/retain targets; it is not a certified Hausdorff, shading,
silhouette or final-RGB bound.

Ordinary geometry shares the existing 4,096 selected-copy bound with BlockGrid.
Stable deferred addresses and identical camera/depth policy are preserved;
variant objects are excluded from optional instancing. Full-ring rejection and
fresh-full recovery retain the qualified base's resource-retirement path. The
disabled mode skips optional snapshots/traversal/local hash construction; it
does not promise zero persistent-cache construction or retained capacity.

## Persistence and compatibility

Project-v3/runtime-v2 optional PreparedContentId now carries kind-specific image
or mesh artifacts; canonical mesh bytes remain unchanged. Loose unavailable or
invalid optional data falls back to fine. Closed packages still require every
declared file and exact hash, and reject other prepared kinds. Packages with mesh
prepared references require the matching Foundation 9 verifier/runtime. Older
image-only closed validators reject them. The shared RuntimeCompatibility value
1 does not negotiate this capability: matching is a manual deployment restriction.
An older runtime's loose-project fallback does not establish old closed-package
compatibility. Final original and relocated offline headless Player startup pass;
visible Player/display and arbitrary creator/runtime mixing are unqualified.

## Verification and measured limits

The retained campaign packet is `../Artifacts` relative to the isolated Engine
checkout (`[retained private locator]`). Final
current binaries are `Candidates/Geometry17`, built from the base plus frozen
source inputs in `Build/Inputs/20261205T100419-e26a013085`. Final commit identity
is reconciled separately; later documentation/attribute changes do not retag a
binary. All 30 production shader files are unchanged.

Focused owner/publication/native controls cover exact revisions, malformed and
truncated artifacts, quotas, aliases, source retirement, cancellation, retry,
4096 shared selection pressure, near/far/FOV/resize/off/on, depth policy,
three-slot rejection and fresh-full recovery without unchanged mesh reupload.
Actual glTF unchanged/changed reimport checks prove CPU backing/currentness and
fresh generations; changed reimport is not subsequently rendered in that test.
Focused MSVC AddressSanitizer covers cooker/artifact/AssetTypes/private meshopt;
it does not cover the full AssetService/publisher/Engine/GPU path.

The native qualification device is RX 7900 XT with Vulkan. All five existing
fixed scene views are byte-exact with LOD disabled against the qualified base in
the executed Geometry14 cohort. After the publisher-only disabled-path cleanup,
the final Geometry17 bridge repeats Woodland and Gallery with exact pixels;
the other three views were not rerun on Geometry17.
The authored gallery reduces camera **and depth** indexed triangles per frame
from **39,596 to 31,244**, with **828 draw calls unchanged**. Five prepared source
records do not mean five selected objects. Localized rear-object edge/shading
differences affect 3,572 pixels: mean absolute channel error 0.005511791 and
maximum channel error 77 at 1280x720. The other four scenes have no prepared or
selected mesh benefit. The generated curved diagnostic reduces 819,200 to
204,800 camera triangles with maximum channel difference 1; its image result
does not certify the authored gallery or arbitrary meshes.

Repeated gallery Draw P50 medians are 1.54235 ms fine / 1.54715 ms LOD (six runs
each, 120 measured frames/run, overlapping ranges); the initial adverse singleton
1.3267 / 1.5777 ms is retained. Draw includes host submission and completion-fence
wait, not isolated GPU time or FPS. The curved fixture also retained extra
1,267,864 cumulative upload bytes and adverse paired CPU submission observations.
These controls establish reduced indexed work, not general acceleration.

Host latency uses the unchanged 144-cadence, 15-second readiness, two-second
observation helper and ends at the current native mailbox. All final 12 Off
comparison runs have zero unmatched replies. Median resize latency is
71.26165 ms base / 71.2998 before cleanup / 69.4512 after cleanup; camera P50 is
26.02815 / 25.2587 / 26.2697 ms. Adverse camera P95 medians are
36.06115 / 38.0979 / 39.96635 ms, with final P95 run range 38.2557-48.3965 above
base 35.9841-37.9026 in all four runs. P99 medians are
40.5579 / 40.53655 / 45.51775 ms. Earlier Host18 adverse resize results also
remain: Woodland base/Off 64.48045/74.3617 ms and Gallery base/Off/On
25.1918/26.23285/35.3459 ms. No universal default-Off timing preservation,
allocator causality, physical display latency or general performance promotion
is supported. Desktop background load remained present and was not stopped.

The feature is qualified only as a bounded opt-in geometry experiment. Default
promotion, broader hardware, a negotiated package capability and practical
general performance acceleration remain outside this accepted scope.
