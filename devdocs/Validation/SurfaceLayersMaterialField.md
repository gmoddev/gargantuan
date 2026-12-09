# Explicit SurfaceLayersV1 material reconstruction

This is a bounded material-contract implementation candidate for the separately
owned ExteriorHeightSurface source foundation. It does not enable a height
source, replace the current volumetric hierarchy or establish a playable result.
The ordinary near/volumetric path remains the default, including its full 27-tap
categorical reconstruction and all five PBR channels.

The closed TerrainMaterialFieldMode discriminator is shared by SurfaceMesh and
RenderTerrainBlend. VolumeV1 is value 1 and the default. Its renderer field
dimensions remain 4–35 on every axis, normally 35 cubed. SurfaceLayersV1 is value
2 and requires exactly extent `{35,1,35}` with 1,225 categorical material IDs in
X-fast order `X+35*Z`. The core is 32 cells and the halo spans `[-1,33]` on both
horizontal axes. MaterialSpacing is the horizontal sample step in local world
units, bounded to the existing renderer interval 0.5–1,048,576. No dimension-one
VolumeV1 field is implicitly converted into a surface layer.

FieldExtent.w in the existing shader uniform is explicitly 0 for tuple-only
draws, 1 for VolumeV1 and 2 for SurfaceLayersV1. The latter ignores local P.y
before integer coordinate conversion and addresses row zero of the existing
3D R8_UNORM categorical texture. It reconstructs nine horizontal quadratic
B-spline taps, including air exclusion and normalization, rather than clamping
or replicating a missing vertical volume. Uniform-neighborhood detection checks
all nine taps. The geometry's true normals/world positions still drive the
existing triplanar base-color, normal, metallic/roughness, emissive and occlusion
maps. The same 64-layer palette, prepared texture arrays and bounded upload owner
remain in use. SurfaceLayersV1 is explicitly a different far-surface material
contract; it does not claim equivalence to arbitrary volumetric stratification.

Surface and renderer validation reject unknown modes, transposed/incomplete
surface fields and unbound material IDs. The renderer projection rejects an
invalid replacement atomically. MakeTerrainBlendGeometry maps exact IDs through
the same palette and charges the 1,225-byte GPU field plus existing geometry and
metadata. Immutable compact/direct material storage retains every original ID.
Equality, coverage rebuilds and density-reduction outputs preserve the mode.
The legacy volumetric repaint operation rejects SurfaceLayersV1, because a new
top-ID input contract must not be silently interpreted as a density frame.

SurfaceLayersV1 requires BlendedPbr and an available palette at RenderStage
admission. Tint/PrimitivePbr cannot discard its field and count vertex color as
an equivalent result. The existing MC33 transition builder rejects a surface
mode input: exterior-to-volume geometry requires the separately specified mixed
boundary contract. This also prevents the legacy SourceVisualHierarchy Seamed
manual-copy path from converting a surface layer into VolumeV1. No changes to
SourceVisualHierarchy or RegionSource are part of this checkpoint.

The process-private cold codec keeps ordinary VolumeV1 GVM1 output and its
49-byte header unchanged. SurfaceLayersV1 has a distinct GVM2 magic and one
explicit mode byte (50-byte header). The checksum covers format, mode and all
streams. Unknown modes, a GVM2 mode other than 2, bad dimensions and ambiguous
duplicate surface storage reject before decode allocation. Existing maximum
encoded/decode/work envelopes remain unchanged; fixed object size is accounted
through sizeof. This is derived process-local storage, not a persistent world
format migration or a new replication protocol.

Authored focused execution commands for the owner are:

- `gargantuan_terrainrendertests --surface-layers`: typed conversion, exact IDs,
  byte denial, immutable compact/cold round trip, mode-sensitive equality,
  volumetric-paint rejection, coverage propagation, unsupported MC33/Tint
  paths, renderer replacement denial, local-Y-independent normalized weights,
  plus unchanged volumetric field and 27-tap algebra controls.
- `gargantuan_visualmeshcodectests`: existing GVM1 exact/corrupt/entropy/cancel
  controls plus GVM2 raw/shared round trips, resealed mode/extent denial and
  explicit preservation of default GVM1 output.
- `gargantuan_terrainrendertests --surface-layers-probe <ExistingOutputDirectory>`:
  focused CPU controls followed by an actual five-channel rolling-surface GPU
  probe at local Y approximately 4,096. It holds vertex material labels fixed,
  requires completed typed-array draws and a visible top-ID field repaint, then
  checks superseded texture revisions and the existing per-opportunity budgets.
  The high local Y would invalidate the old volumetric lookup; a fallback-only
  picture cannot satisfy the repaint requirement. This fixture tests an exterior
  surface only and intentionally does not reinterpret the cave control as 2D.
- The existing `--blend-probe` remains the VolumeV1 rolling/cave GPU regression.

The implementation lane performed no workloads. The campaign owner subsequently
composed the reviewed candidate as1cbae6a52 with the typed source foundation and
its missing-validator-include correction5e751b8f5. Incremental build134 passes
64.781s with four compile jobs, including both material shaders and products.
Build132's incorrect target name and build133's missing declaration failure are
retained; no tests were run on stale executables after either failure.

Focused owner receipts on December2 pass:

- Exterior foundation:0.156s, framing/identity/observer/bounded2D planning only.
- Surface material CPU controls:0.156s; codec exact/malformed controls:0.219s.
- SurfaceLayersHighY Vulkan probe:0.672s, actual typed-array draws, five-channel
  maps, top-field repaint and superseded revision checks. No fallback-only pass.
- Unchanged VolumeV1 rolling/cave probe and render controls:0.859s.
- Existing public source binding baseline:15.297s.

The material test executable SHA256 is
`5506c4a93e440fc3c35cf09c7d4767dee1875e6394d0e99283970e652b41eda7`;
the codec executable is
`6480fe68fe52ee5ecb3707438e75a27c5c78b377024b16966303fb7332b5f183`.
Receipts/captures are retained under the campaign's `Evidence/Completion/Remote`
as CompletionSurfaceLayersCpu01, Codec01, Gpu01 and VolumeRegression01. GPU scope
is the worker's GTX1650SUPER/Vulkan591.86; validation layers were unavailable.
These are bounded offscreen fixture checks, not installed foreground or actual
Groundwork acceptance. Full source-backed height admission, regional overrides,
coherent mixed boundaries and actual gameplay qualification remain separate.
