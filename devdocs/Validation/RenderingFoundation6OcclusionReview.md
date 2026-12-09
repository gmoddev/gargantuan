# Rendering Foundation 6 visibility and post-processing review

Review date: 2026-12-02. This is a source review and an authored-test inventory,
not a native execution or physical GPU acceptance receipt.

## Reviewed identities

- Post-processing implementation: `fde7a3d109d28e37cd464a1658e20492f8c0676a`.
- AO/contact implementation: `88a2045f08bbc215f6e47f65edd0197a7c493fd5`.
- AO corrections: `797a4b118a1f7efb2258551d96a35009e8b4aff4`.
- Frozen Terrain/renderer campaign base: `9139dec798e767ffd126e7e654b2b2ae5270dee4` (the retained source at
  campaign start, not a claim that the independent Terrain campaign is qualified).

The AO author independently reviewed the post-processing lane. The supervisor
and atmosphere lane independently reviewed the AO integration. This review
does not substitute for their final composed-source review or execution.

## Post-processing check

Exposure reduction propagates log-luminance sums and coverage with identical
normalization through each level. Their final ratio preserves clipped odd-edge
coverage without accumulating half-float pixel counts. Ping-pong history advances
only in `OnFrameSubmitted`; cancellation leaves the previously submitted source
history selected. Queue ordering protects dependent history writes without an
added CPU fence. Target recreation/disable resets history, and SDL deferred
release protects in-flight resources. Default grading takes identity branches;
scene texels remain exact fetches despite the sampler's bloom filtering mode.

No blocking post-processing code finding was identified at the reviewed source.
The initial documentation incorrectly included GUI ViewportFrame in the HDR
post-processing ownership claim. That surface uses its existing opaque-only SDR
path; the post-processing author corrected the claim after review.

Recommended actual-GPU controls are an analytically known odd-size luminance
image, cancellation after adaptation recording, resumed history parity, and exact
disabled grading parity against the frozen resolve. Test source added later in
the post-processing lane requires its own execution receipt; this review does
not claim those pixels passed.

## AO/contact check and corrections

The prepass reuses the forward world's transforms, current uploaded deformable
mesh, skin palette resolution, primitive material alpha evaluation and camera
culling. It uses the original traversal and strict LESS depth, while bypassing
optional batching/instancing. Main-pass reordering remains bounded by the
existing disjoint-coverage proof or contiguous-order batching. Terrain's depth
variant relies on the existing opaque Terrain material contract. Reduced
resolution still cannot preserve subpixel foliage coverage or hidden geometry.

Two concrete findings were corrected in `797a4b118`:

1. AO bias was documented in world units but subtracted from a normalized
   angular dot product. It now subtracts world-space bias before distance
   normalization, consistent with the contact ray's world-space normal offset.
2. Resizing to unsupported dimensions could retain a formerly valid target set.
   That fallback now retires the old intermediate textures immediately.

This supplemental change also skips contact-only preparation when sun intensity
is zero. When AO is independently enabled it still runs at night. The same
resource-release policy handles transitions, preserving authored world state.

## Supplemental native controls awaiting execution

`tests/ScreenOcclusionGpuTests.cpp` now includes enabled AO controls for a fully
masked plane versus absent geometry, a half mask versus explicitly clipped
opaque geometry, and fixed-topology mesh vertex updates versus freshly created
current geometry. It requires stable vertex/index buffers, nonzero vertex
uploads, changed pixels after deformation and exact restored pixels. Camera
movement through silhouettes/near geometry must agree between independently
published views and restore the original static image exactly. Contact-only
night frames must skip visibility passes and retain zero intermediate bytes.

The half-mask comparison permits at most 64 RGB components differing by more
than one code value for rasterized cut-edge ties. A failure requires inspection
of the actual matched images; it must not be waived by broadening tolerance
without evidence. RGB capture checks output dimensions and nonempty display
content, but does not prove every HDR intermediate is finite.

Affected GLSL compiled with the installed real `glslc` and `git diff --check`
passed during implementation. At the original lane handoff the supplemental
native tests had not been compiled or executed. The supervisor owns the
composed remote build, physical pixel/motion review and measured performance
acceptance.

## First actual qualification failure and diagnosis

The supervisor subsequently built the composed native source and ran the fixture
on GTX 1650 SUPER. The first `Qualification01/Occlusion.log` exits 1 at the
stable-topology upload/buffer gate. The retained binary SHA-256 is
`238bf42bc228dc5b392933172108d3e85ac0a10664e7cea762e62314ee9285db`.
Earlier sequential image controls, including the deformed image versus freshly
created current geometry, reached their assertions without failure. The later
restore/motion/resize controls were not reached and are not qualified.

Source inspection identifies a concrete instrumentation gap: unlike Runtime,
EditorViewport constructed `SDLMeshCache` without its optional `Metrics` pointer.
`SDLGpuMesh` increments creation/upload counters only when that pointer is set.
`Frame.Metrics` records draws but cannot retroactively observe mesh uploads.
Thus an actual vertex update can pass the current-geometry pixel oracle while
the viewport upload counters remain zero. No mesh-reuse production defect is
inferred from this failed counter assertion.

The supervisor is wiring the viewport resource-cache metrics. The test retains
its buffer-reuse and current-geometry gates, now prints exact before/after
creation, upload and cycling counters plus expected vertex bytes before checking,
requires a nonzero initial mesh census, and requires at least the current vertex
payload's byte count to be observed. These conditions strengthen rather than
waive the original behavior gate. Corrected execution remains pending; the
failed attempt remains historical evidence.

## Corrected execution disposition

The supervisor's `Qualification02` runs the corrected composed fixture to
completion on physical Vulkan GTX 1650 SUPER. The same exact binary
`805012234caad66b190fa808e5d2413292a46f2aec9c572ea65034d33eeceb5e`
also passes on physical Vulkan RX 7900 XT. Buffer creations stay 8 vertex/8
index across the stable-topology update, uploads increase by the expected
1,824 bytes, and the retained pixel/restoration/camera/resize/night controls pass.
This resolves the initial instrumentation failure without weakening its gates.
It is small-fixture compatibility evidence, not representative performance.

The final source review additionally corrected inactive authored AO raising
contact-only quality cost. Separate per-effect budgets now resolve against
actual executing effects. The CPU overlay control passes; the newly added GPU
half/full-residency control awaits the refreshed final fixture run. Later
execution must keep its own binary identity rather than inherit Qualification02.
