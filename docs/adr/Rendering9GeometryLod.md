---
status: accepted-bounded-opt-in-experiment
owner: rendering-and-runtime-assets
date: 2026-12-05
---

# Bounded static mesh LOD within existing immutable geometry ownership

Rendering Foundation9 starts at qualified `461d90896`. This extends the existing
two-variant neutral contract and renderer-owned per-view selection; it creates
no second asset authority or new rendering backend. Current ordinary publication
closure validates alternate meshes. Ordinary camera/depth selection now consumes
those bindings; existing BlockGrid selection remains distance-based.

Projected-error descriptors additionally bind exact fine topology/vertex
revisions and carry finite nonnegative estimated local error. Fine changes must
refresh or remove their bindings atomically; fine fallback does not grant reuse
of a stale source permit. Coarse bounds remain within the fine culling bounds.
The legacy selector declines projected descriptors without an explicit view-error
predicate. This is an internal neutral publication extension, not a script or
network contract. Canonical mesh encoding remains unchanged; optional prepared
references and closed-package compatibility are described below.

Ordinary static opaque geometry may select an admitted alternate only when the
independent native mesh LOD policy is enabled. `GARGANTUAN_RENDER_MESH_LOD=1`
opts native publisher construction and package-time preparation in; explicit
native callers can use `SetMeshLodEnabled`. The default is off. Terrain and
BlockGrid bounded-visual policy is independent. Current fine source, actual
uploaded coarse identity/revisions and complete material closure must agree.
Nonaffine models retain fine geometry. Euclidean projected error uses transformed bounds and an error envelope that remains
clear of W/near-plane crossings. Enter/retain targets are 0.75/1.0 pixels, with
the existing distance floor/hysteresis. Estimated error is not a certified source
Hausdorff bound or a universal pixel-equivalence claim.

Variant objects stay out of optional instancing. Ordinary and BlockGrid selected
copies share the existing4096 bound, clear once before traversal, and retain
stable addresses through deferred recording. Main/depth use the same source
policy; fine shadow, query, picking and collision semantics remain. Missing,
invalid, disabled or over-capacity optional selection retains fine geometry.

Fine and coarse meshes currently own separate packed vertices/device buffers
and staging. Index-only simplification is not native vertex sharing or a VRAM
claim. Focused preparation, provenance, persistence, pressure and lifecycle
qualification supports the bounded opt-in experiment, with measured costs and
compatibility limits retained in the current architecture record below.

The private MIT meshoptimizer 1.3 allocator/simplifier dependency is pinned at
`9e1f07b159d3cb777f1c67ed31fc11fd117986f4`. Trusted native preparation runs through
AssetService's existing two workers and import/preparation gate. At most eight
new meshes and 8 MiB canonical input are attempted per default batch. The source
ceiling is 65,536 vertices/196,608 indices, no skeleton or skin. The two fixed
normal/tangent/UV-aware recipes lock primitive borders, retain source attributes
exactly, and compact selected vertices losslessly. Canonical digest and pinned
recipe bind each disposable source-subset artifact. Estimated error does not
certify silhouette, shading, UV or texture equivalence. Bounded cancellation,
deadline and allocator failure retain canonical content. Stable admission denial
uses exact source, policy and independent pressure-channel witnesses.

Geometry shares the existing 16 MiB optional owner allowance with prepared
textures and the combined 64 MiB CPU ceiling. Geometry vector capacity, encoded
artifact capacity, source pins, conservative cook reservation and decoder scratch
are charged; logical artifact bytes are separately reported. Load reserves future
level descriptors before native residency exists. Exact-content aliases share
immutable derived backing, with a charged handoff before scoped retirement.
External snapshot/publication/backend holds have separate lifetimes: this service
limit is not a global process or VRAM bound.

The existing optional project-v3/runtime-v2 prepared reference carries the
kind-specific `GARGLOD1` artifact; canonical mesh encoding is unchanged. Invalid,
missing, stale, unsupported or over-capacity optional data leaves fine available.
Closed package verification still requires every declared artifact and its hash.
Its prepared-kind allowlist admits images and meshes only. Packages containing
prepared mesh records require the Foundation 9 verifier/runtime; older image-only
closed-package validators reject them. Loose asset-loader fallback does not imply
backward package compatibility or permission to omit declared package files.
Native level identities append two prepared domains on the source fine slot,
with one owner-monotonic nonzero generation counter. Prepared identities cannot
become canonical object, skin or nested viewport meshes. Availability revision
and generations do not reset on deletion/re-admission within an owner.

The publisher captures exact availability once per full publication. Existing
textures, Terrain, BlockGrid, logical and UI choices precede whole-bundle mesh
admission in the remaining ordinary 64 MiB ceiling. Terrain's extra allowance
cannot finance optional mesh LOD. The committed admitted closure is not GPU
readiness. Incremental bindings can refer only to that closure and retain
unchanged immutable descriptors for hysteresis. Optional metadata is fitted last;
omissions stay fine until fresh full admission. Source changes, explicit recovery,
real eligibility transitions, geometry/hierarchy changes and actual UI capacity
relief permit retry. Unchanged color/same-size UI updates must not spin fulls.
Busy consumers retain the existing requirement for a fresh full recovery.

The independent design record is outside the source tree in the isolated
campaign's Artifacts/Lanes/G/DesignReview01. Native tests and measured comparisons
must establish acceptance; no default promotion, Terrain/TV1 integration, main
merge, push, publication or broad hardware qualification follows from this ADR.

Verified implementation and qualification scope are recorded in
[`RendererFoundation9.md`](../../devdocs/CurrentArchitecture/RendererFoundation9.md).
The ordinary disabled path avoids optional availability snapshots, candidate
traversal and local optional hash-container construction. Persistent cache
construction, retained capacity and one-time disable cleanup have separate costs.
This source cleanup does not establish a causal timing improvement.
