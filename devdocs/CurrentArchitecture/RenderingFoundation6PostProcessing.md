---
status: implementation-candidate
owner: rendering
related_code:
  - src/render/passes/SceneResolvePass.cpp
  - src/render/sdl/SDLPostProcessing.hpp
  - assets/shaders/post-process.frag
  - assets/shaders/scene-resolve.glsl
  - tests/PostProcessingGpuTests.cpp
  - assets/services/Lighting.luau
---

# Rendering Foundation 6 post-processing and authoring

This candidate extends the existing SDL HDR resolve. It does not replace the
renderer, introduce an RHI, or make optional effects authoritative. Runtime and
EditorViewport resolve pass instances own independent resources and exposure
history. GUI ViewportFrame retains its existing opaque-only SDR path and does
not run these post effects. All effect inputs are immutable environment values;
renderer code never reads Lighting Instances.

The ordered dependencies are world scene-linear HDR -> optional luminance
reduction/adaptation and bloom pyramid -> final scene resolve -> GUI.
Both consumers keep the phase on each constructed pass. Direct SDR omits scene
resolve. It still draws the nested ViewportFrame targets immediately before
GUI, even though the list of active passes is shorter than the definition list.

Exposure metering reads the scene before bloom or grading. Bloom combines with
scene radiance before exposure, RGB balance and tone mapping. Saturation and
contrast operate in display-linear space after tone mapping. Existing FXAA
works on the resulting sRGB-encoded samples before output encoding. GUI remains
outside bloom, metering, grading and FXAA.

The final resolve has two compact shader variants sharing the same FXAA body.
With no active bloom or automatic exposure and identity grading, the mandatory
base variant uses one sampler and a 16-byte exposure/encoding uniform. Its
shader contains no post-effect guards, extra samplers or grading operations.
The effect-aware variant keeps the existing three samplers and 48-byte uniform
(three vec4 values). Its shader, pipeline and linear sampler are prepared lazily
only when an effect or nonidentity grading is requested. After intermediate
preparation, actual bloom/exposure availability and grading select the variant;
an unavailable intermediate with identity grading returns to the base variant.
This adds no full-resolution target and preserves the resolve-before-GUI order.

Optional resolve creation failure is latched for that pass lifetime. It uses
ordinary manual exposure through the base variant and suppresses upstream bloom
and luminance preparation, retiring their intermediate images/history. Mandatory
base creation failure remains an ordinary renderer initialization failure.
Already-created optional shader objects can remain cached while the base variant
is selected. Exposure history still commits only on successful submission and
keeps its existing abort/resize/disable behavior.

The original specialization addressed measured Performance02 disabled/FXAA fence cost.
Before the subsequent FXAA refinement, with the existing local shaderc
compiler and production compile arguments, the newly compiled base SPIR-V was
byte-identical to the legacy resolve at source9139dec79, and the effect-aware
SPIR-V was byte-identical to the pre-specialization effect shader. That historical
shader identity does not apply to the refined FXAA body described below. Physical
qualification and matched performance measurements must be rerun on each composed
native candidate before asserting an improvement.

## Exact zero-spread bloom

The December renderer audit removes a zero-contribution bloom dependency:
when authored `BloomSpread` is exactly zero, the effective pyramid has one
level, retaining the original nine-tap thresholded half-resolution extraction.
All positive values, including tiny positive values, retain the requested
quality's pyramid. High therefore records one bloom pass instead of nine and
Ultra one instead of eleven only at that exact authored edge value. Targets
follow the effective count; switching spread, disabling and odd resize reuse
the existing bounded retirement/failure behavior. No new history or public
setting is added. `PostProcessingGpuTests.cpp` records an unchanged-source
legacy arm and the corrected arm with nonconstant colored HDR, levels1–6,
grading/GUI, FXAA/exposure and resource/pass controls. Executed qualification
and pixel tolerances remain in the audit evidence rather than being inferred
from this implementation description.

## Bounded spatial antialiasing

`assets/shaders/scene-resolve.glsl` supplies the same FXAA-style reconstruction
to both resolve variants. Each source texel is tone mapped, graded when active,
and converted to perceptual sRGB before interpolation. The local-contrast gate
reads the center and four cardinal neighbors. Surviving pixels read the four
diagonals, select the edge tangent and the stronger normal gradient, and search
both tangent directions at integer distances 1, 2, 4 and 8. Unresolved endpoints
use a distance of 12 (the final sample plus its last stride). Endpoint sign
rejection prevents reconstruction toward an incompatible edge endpoint.

Every search position is integer along the tangent and half a texel along the
normal. `EncodedAxisSample` therefore interpolates exactly two individually
resolved texels, rather than fetching four for a general two-dimensional
bilinear operation. A weighted 3x3 luma estimate (cardinal weight two, diagonal
weight one) drives a smoothstep-squared subpixel offset with maximum 0.75 texel.
The final offset is the greater of that estimate and the accepted endpoint
offset, applied only along the selected normal. It does not blend a 3x3 RGB box.
The perceptual-input and directional-offset design follows the published
[NVIDIA FXAA rationale](https://developer.download.nvidia.com/assets/gamedev/files/sdk/11/FXAA_WhitePaper.pdf)
and [FXAA 3.11 presentation](https://www.iryoku.com/aacourse/downloads/09-FXAA-3.11-in-15-Slides.pdf);
this renderer retains its own explicitly bounded search and sampling code.

An early-rejected pixel performs five scene HDR texel reads. The conservative
worst case is nine neighborhood reads, sixteen endpoint reads (four positions,
two directions, two texels), and two final reconstruction reads: 27, down from
the preceding generic-bilinear body's 45. These are source-level bounds, not
GPU timing measurements; the effect-aware variant can additionally read bloom
and exposure for each resolved texel. No pass, target, history, public AA enum
or source-material alpha changes. The AA-Off branch remains unchanged and
retains the ordinary single scene read in the base variant. GUI is composited
after this world resolve.

This remains single-frame spatial antialiasing. It cannot recover occluded or
subpixel needle geometry, guarantee every leaf island's coverage, or stabilize
all motion without temporal samples. Coverage-preserving mask mips retain their
separate validated-prefix contract in `RendererFoliageFiltering.md`. Native
thin-edge, endpoint, neutral-field, broad-ridge, held-frame, base/effect variant
and AA-Off restoration controls belong to `PostProcessingGpuTests.cpp`; the
existing GUI control checks that overlay pixels stay unchanged. Those controls
alone do not establish visible foliage improvement.

The refinement's executed evidence is retained under ShowcaseSuite/Refinement:

- `Evidence/PostProcessingProbe01/Native.log` records the complete native
  `gargantuan_post_processing_gpu_tests` pass (exit 0). The new edge fixture
  reports 201 intermediate pixels, 465 preserved ridge-interior pixels and
  67 endpoints, with constant-field, held-frame and exact Off restoration
  controls passing. Existing bloom, grading/GUI, exposure bounds/history,
  abort recovery and capture-policy controls also pass.
- `Evidence/Before01` versus `Evidence/FoliageAA01` isolates the two resolve
  SPVs in actual matched 1024x640 Woodland/Alpine stills. Both AA-Off images
  are pixel-identical (655360 pixels each, zero maximum/mean channel delta).
  Requested and accepted camera, authored state, source hashes, asset pins,
  exposure and unrelated graphics settings match.
- `Evidence/MotionBefore01` versus `Evidence/MotionFoliageAfter01` contains
  32 native Gameplay poses per world with matching requested/observed camera,
  FOV, manual exposure, assets, lighting and graphics policy. All capture
  evidence gates pass and all 128 decoded before/after frame hashes verify.
  This closure also contains four changed surface-variation SPVs, with
  SurfaceVariation Off in every arm; it is not a two-SPV-only closure test.
  The review in `Foliage/MotionAA01Review/Review.md` inspects six poses including
  adjacent 15/16, finding modest fine-edge softening, stronger in Woodland,
  with no gross crown collapse or broad extra halo. Tiny needles lose some
  contrast and sparse crown support remains. Fixed-ROI spatial high-frequency
  energy falls about 11%/6%; that includes blur and is not shimmer or alpha
  coverage proof. This bounded visual refinement is retained with those limits.

`Measurements/Comparison.json` records sequential saved-project runs at
1024x640, 180 measured frames per arm after readiness-gated warmup. RendererDraw
is a host duration including a whole-frame fence wait, not isolated GPU time.
Its nested fence duration is reported separately, not added to RendererDraw.

| Actual project / AA | RendererDraw p50 before -> after (ms) | Whole-frame fence wait p50 before -> after (ms) |
| --- | ---: | ---: |
| Woodland / FXAA | 7.9397 -> 8.6745 | 6.3423 -> 6.4549 |
| Woodland / Off | 7.7150 -> 8.4416 | 6.3002 -> 6.4222 |
| Alpine / FXAA | 4.2520 -> 4.1110 | 3.2697 -> 3.0498 |
| Alpine / Off | 3.7475 -> 3.8243 | 2.9762 -> 2.9575 |

Recorded premeasurement resource counters and measured work counters match
before/after for all four arms. The similar Woodland Off timing shift and
single-run scheduling variance prevent attributing its full draw increase to
FXAA. These results establish neither a speedup nor stable gameplay FPS, and
capture cadence is not used as performance evidence. Spatial refinement and
the lower source read bound do not prove reduced temporal shimmer.

Bloom uses a half-resolution first level, nine-tap tent downsampling and a soft
highlight threshold. Further levels halve each dimension. An upsample pyramid
combines each current level with its wider neighbor using normalized weights;
spread therefore changes the shape rather than multiplying constant-field
energy by the number of levels. Local quality selects one to six levels. There
are at most six downsample and five upsample targets, never a full-resolution
bloom target. Their combined logical texels are bounded by 64 MiB; larger or
unsupported allocations disable bloom for that configuration.

Automatic exposure computes geometric-mean luminance entirely on the GPU. A
quarter-dimension first reduction reads sixteen HDR pixels per output. Further
2x2 reductions carry log-luminance and coverage weights so odd dimensions do
not overweight a clipped edge. Normalizing both values each stage avoids
half-float pixel-count overflow. The final 1x1 value drives a two-target
ping-pong adaptation history with exponential per-second adaptation. The first
valid frame initializes directly; later elapsed intervals are capped at 0.25s.
Only successful command submission advances history. Aborted commands retain
the last submitted history. Resize, disabling exposure and renderer recreation
reset history. No synchronous readback or additional CPU/GPU fence is used.
The first reduction target is limited to 16 MiB; at most sixteen reduction
levels and two 1x1 history targets can exist. Metering includes the entire view,
including the sky. It is not a histogram, percentile or spot meter, and there
is no claimed camera-cut detector or temporal reconstruction.

Optional shaders and pipelines are prepared lazily on first use. Format,
shader or allocation failures retain manual exposure and the ordinary resolve.
Exact failed dimensions/quality suppress repeated allocation attempts; resize,
re-enable or changed dimensions/quality allow a resource retry. Shader/pipeline
failure remains disabled for that pass lifetime. Texture releases use SDL's
deferred resource retirement. Disabling an effect releases its intermediate
textures and records no passes for it. Identity grading has no additional pass
or intermediate target. The helper retains its tiny pipeline/sampler objects
after first use, not image intermediates. Resource counters report logical
texture bytes, allocation and pass counts; they are not complete driver memory
or GPU execution timings.

An optional authored LUT was evaluated against the existing Image asset path.
That path has no public 3D LUT/color-space contract. RGB balance, saturation and
contrast cover the immediate authoring needs without adding a new asset type,
LUT layout convention or mandatory extra texture. LUT import remains a follow-up.

## Lighting creator controls

Every property below is an ordinary reflected Lighting property with existing
persistence, replication metadata, mutation validation, journaling and Studio
discovery. No new effect Instance or EditorHost protocol is needed. Studio
should use the running Engine's schema, property categories and numeric ranges,
then submit ordinary validated property commands. Local graphics quality may
skip expensive effects without changing these authored values. All enabled
flags default false; height fog density defaults zero. Defaults preserve the
previous image. See the composed campaign qualification for actual hardware
and visual acceptance; source implementation alone is not qualification.

| Property | Default | Accepted values and meaning |
| --- | --- | --- |
| BloomEnabled | false | Optional bloom switch. Zero intensity also skips bloom work. |
| BloomIntensity | 0.1 | 0..8 linear radiance weight. |
| BloomThreshold | 1 | 0..64 scene-linear highlight threshold; soft knee is half the threshold. |
| BloomSpread | 0.7 | 0..1 weight of wider levels. |
| ColorSaturation | 1 | 0..2; zero gives luminance grayscale. |
| ColorContrast | 1 | 0..2 contrast around display-linear 0.18. |
| ColorBalance | Vector3(1,1,1) | Vector3 RGB gains, each component 0..2, before tone mapping; gains above one survive serialization. |
| AutoExposureEnabled | false | GPU geometric-mean metering and adaptation. |
| AutoExposureKey | 0.18 | 0.01..1 target metered gray. |
| AutoExposureMinimum | 0.0625 | 1/256..1 lower multiplier before manual compensation. |
| AutoExposureMaximum | 16 | 1..256 upper multiplier before manual compensation. |
| AutoExposureAdaptation | 1 | 0..20 inverse seconds; zero freezes initialized history. |
| AtmosphereEnabled | false | Scattering and aerial perspective; visible authored Sky keeps precedence. |
| AtmosphereDensity | 1 | 0..8 optical density. |
| AtmosphereRayleigh | 1 | 0..8 molecular scattering. |
| AtmosphereMie | 1 | 0..8 aerosol scattering. |
| AtmosphereAnisotropy | 0.8 | 0..0.95 forward scattering asymmetry. |
| HeightFogDensity | 0 | 0..1 world-unit inverse analytic density; zero disables. |
| HeightFogFalloff | 0.1 | 0..10 world-unit inverse exponential falloff. |
| HeightFogBase | 0 | -100000..100000 reference height. |
| AmbientOcclusionEnabled | false | Geometry-dependent screen-space indirect occlusion. |
| AmbientOcclusionRadius | 2 | 0.01..32 world units. |
| AmbientOcclusionStrength | 1 | 0..4 indirect occlusion strength. |
| AmbientOcclusionBias | 0.03 | 0..1 world units of self-occlusion bias. |
| ContactShadowsEnabled | false | Optional bounded screen-space directional contact shadows. |
| ContactShadowDistance | 0.5 | 0.01..16 world-unit ray bound. |
| ContactShadowStrength | 1 | 0..1 sunlight attenuation. |

Exposure bounds deliberately straddle unity so independent property updates,
serialization order and batch rollback cannot create an inverted interval.
ExposureCompensation remains the existing -8..8-stop multiplier and shifts the
entire automatic range. Native publication validation rejects nonfinite and
out-of-range effect values before mutating the render projection.

## Practical recipes

A restrained outdoor starting point uses warm sunlight, cooler ambient,
AtmosphereEnabled, Density around one, low height-fog density appropriate to the
world scale, and manual ExposureCompensation. Keep bloom modest around 0.05..0.15
with threshold above ordinary diffuse surfaces. Use emissive surfaces and
appropriately bright direct lights to create highlights. The existing emissive
factor remains normalized to 0..1; balance the scene-linear threshold against
the actual authored radiance. Explicit Sky assets continue to work.

For an architectural interior, use low authored ambient, authored local lights
and local reflection probes, then enable AO to ground corners and nearby
surfaces. AO only modulates indirect contributions; it does not replace correct
direct shadows. Contact shadows can supplement bounded shadow-map detail but
cannot represent off-screen occluders.

For scenes crossing from dark interiors to bright outdoors, enable automatic
exposure with a limited range, adaptation around one or two per second, and
adjust ExposureCompensation for the intended appearance. Test moving cameras;
an isolated still does not establish stability. ColorBalance can warm or cool
the image subtly, while saturation near 0.9 and contrast near one preserve PBR
surface separation. Avoid tuning material semantics to compensate for lighting.

```lua
local Lighting = game:GetService("Lighting")
Lighting.BloomEnabled = true
Lighting.BloomIntensity = 0.1
Lighting.BloomThreshold = 1.5
Lighting.BloomSpread = 0.7
Lighting.ColorSaturation = 0.95
Lighting.AutoExposureEnabled = true
Lighting.AutoExposureMinimum = 0.25
Lighting.AutoExposureMaximum = 4
Lighting.AutoExposureAdaptation = 1.5
```

## Focused verification

The existing RendererPublicationTests gains an independently selectable
`--rendering6-effects` case for identity defaults, bounds, immutable extraction,
environment-only dirty coalescing, projection rejection atomicity, snapshot
agreement and schema serialization. Both changed GLSL shaders compile with the
existing real shaderc glslc. Native execution and matched visual/performance
evidence belong to the final composed candidate and are tracked separately.
