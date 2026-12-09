---
status: implementation-candidate
owner: rendering
related_code:
  - src/render/passes/OpaquePass.cpp
  - src/render/sdl/SDLOcclusion.hpp
  - assets/shaders/screen-occlusion.frag
  - assets/shaders/opaque-material.glsl
  - tests/ScreenOcclusionGpuTests.cpp
---

# Rendering Foundation 6 screen-space visibility

This candidate adds optional geometry-dependent ambient occlusion and bounded
directional contact shadows to the existing SDL forward renderer. These are
screen-space approximations, not global illumination or volumetric lighting.
Physical GPU validation and measured costs belong to the composed campaign
receipt; shader compilation alone does not qualify pixels or performance.

## Frame dependencies and ownership

`OpaquePass` owns one `SDLOcclusion` resource set per renderer/view. If authored
AO or contact shadows is requested and local quality permits it, a specialized
depth-color prepass reuses the same world traversal, geometry variant selection,
skin palettes, transforms, camera culling and masked-material evaluation as the
main forward draw. Transparent primitives are excluded from this prepass.
Published Terrain materials are opaque; their specialized depth variant skips
layer texture evaluation. The depth prepass uses ordinary draws, including when
the main pass uses optional instancing. This adds a scene traversal and caster
draws, so few fullscreen samples alone do not establish a low total cost.

The prepass writes zero-to-one depth magnitude into R32_FLOAT, with its sign
encoding the published object's CastShadow flag (negative means noncaster).
An existing unused per-draw projection component transports that flag; shader
bindings and uniform layouts do not expand. AO reconstructs from absolute depth
and retains all visible geometry. Contact traces reject the noncaster sign bit,
including negative zero, so CastShadow=false retains its creator meaning.
Hidden casters behind a visible noncaster remain unavailable to this screen
method, like other hidden geometry. The hardware depth test is unchanged, with a
separate D32 depth attachment. Both use the selected internal resolution. A
fullscreen pass reconstructs view positions with the inverse projection and
derives geometric normals from adjacent depth differences. The refinement
candidate selects each derivative side using two-pixel device-depth planar
extrapolation error, rather than the shortest view-depth difference. No full-resolution normal
attachment or motion vectors are required. A fixed low-discrepancy spiral
evaluates four through sixteen bounded samples inside the authored world-space
radius. No history, frame-varying noise or synchronous readback is used.

The RGBA16F result packs ambient visibility, contact visibility, logarithmic view
depth and an exact integer octahedral depth-normal code (1–1024; zero is invalid).
AO retains four-tap depth-aware reconstruction. Contact uses nine-tap
visibility-only reconstruction with receiver-plane depth and geometric-normal
agreement. Missing/invalid coverage preserves
unoccluded light. AO multiplies only `EvaluateEnvironment` for PBR and authored
ambient for legacy materials; direct sun, local lights and emission remain
independent. Contact visibility multiplies only the directional sun. Transparent
receivers bypass both approximations rather than inheriting the opaque surface
behind them. Material occlusion remains independently authored.

Contact shadows trace toward the sun in reconstructed view space with the same
bounded sample count. Samples outside the viewport, behind the eye, at cleared
depth or beyond bounded thickness are ignored. Edge fading reduces abrupt
screen-boundary disappearance. The effect supplements the existing directional
shadow path and remains independently selectable when shadow maps are off.
Contact-only frames with zero sun intensity skip the optional preparation and
release targets; independently enabled AO still runs.

## Prior visual maturity refinement

The post-`2052d43bc` candidate reconstructs each sampled depth at its nearest
texel centre. The previous nearest-depth/arbitrary-UV pair could invent an
off-plane point on a tilted receiver; a bounded CPU geometric reproduction is
retained in the showcase maturity Lane B notes. AO still estimates ambient
visibility from the same samples, authored radius, strength and world-space bias.

Contact evaluation tests the view-depth interval traversed by each existing ray
step against the unchanged finite source-depth slab, rather than testing only its
endpoint. A hit distance interpolated within that interval controls attenuation.
Occluders must rise above the receiver's reconstructed tangent plane; confidence
fades over one bias width above that plane. This prevents a coarse interval from
treating another point on the same receiver plane as an occluder. The independent
CastShadow sign, viewport fade, cleared-depth rejection and direct-sun-only
application remain unchanged. This is conservative screen-space approximation,
not a guarantee against grazing-surface leakage or unsampled thin geometry.

No pass, history, shader binding, target format, allocation limit or sample-count
control is added. The shader performs more interval arithmetic but the same
bounded depth reads in that prior revision. Actual native before/after Gallery contact captures at
ordinary High quality, moving-camera evidence and cost measurements are required
before accepting the candidate. Existing frozen qualification is not evidence
that this refinement improves pixels or performance.

`gargantuan_screen_occlusion_gpu_tests --contact-refinement <output-directory>`
adds independent geometric ray/box coverage, open-floor rejection, planar receiver
neutrality and held/moved-camera controls at four, eight and sixteen samples. The
default executable retains the original controls and also runs this fixture.

## Contact spatial refinement candidate (2026-12-03)

This continuation begins at `3c39128d1` / frozen Native06. The retained native
Gallery contact study still has stepped/comb edges and a small dark patch on the
slanted wedge. The patch was previously described as false without a geometric
oracle. The faithful creator-geometry sun-ray control instead finds a real
neighboring-box shadow there; its presence is not a rejection criterion. The
combined curated-daylight hero also contains shadow-map
shading; it is not an isolated contact comparison. New qualification belongs
under `ShowcaseSuite/Refinement/Contact`; all prior Maturity evidence is frozen.

At crossing surfaces, the smallest one-pixel view-depth difference can belong
to an adjacent plane. The candidate compares `abs(2 * NeighborDepth -
SecondNeighborDepth - ReceiverDepth)` on each side, using absolute device depth.
Planar device depth is affine in screen coordinates, so the same-plane side
extrapolates to the receiver even when a different surface is closer in depth.
The four first neighbors remain the reconstructed derivative endpoints; four
additional depth reads select their sides. The CPU perspective-plane control
reproduces a false tangent height of 0.258064 units with the prior choice versus
less than 1e-10 with planar selection, against a 0.03 bias. This establishes a
mechanism, not attribution of every native wedge-patch pixel.

The first continuation candidate (Contact01) filtered four actual depths at each
of 4–16 ray endpoints. Its native fixture passed, but the matched Gallery still
retained the comb and only subtly softened its edges. That visual result does
not qualify a stepped-shadow fix. The full previous-to-current depth interval
was tested against a texel at the endpoint's different XY position; filtering
that endpoint cannot make the interval spatially coherent.

Contact02 instead spends the same maximum depth-fetch budget on 16/32/64
sequential projected-line samples for 4/8/16 logical quality samples. Both axes
clip each sampled texel's footprint to the projected ray. Perspective-correct
interpolation recovers the corresponding view-space interval, and only that
interval is tested against the unchanged source-depth slab. Slab-overlap
coverage fades a grazing hit continuously. Source caster bits, tangent-plane
rejection, distance attenuation and viewport fade remain independent per texel.
Repeated samples in the same texel are skipped. The strongest hit is retained;
neither early partial hits nor repeated observations are summed. Segments are
clipped before the eye plane. Long projected rays can still skip thin texels at
the explicit sample ceiling; this is bounded screen-line sampling, not complete
unbounded pixel traversal. AO retains its authored spiral and indirect-only
application, with the improved receiver-normal estimate. Contact remains
independent and modifies only direct sun.

No target, binding, format, quality setting or allocation ceiling changes. Off
still omits both optional passes and all targets. The Contact02 fullscreen shader
uses nine receiver/normal depth reads, plus the active AO spiral (4–16), plus
16–64 maximum contact depth reads (including duplicate-cell skipping). These bounds exclude
the unchanged material reconstruction and depth prepass. Matrix arithmetic and
texture traffic increase; equal resources do not establish equal execution
cost. Actual Contact02 Gallery AA-Off imagery replaces the large comb fingers
with a connected slanted floor shadow while retaining the neighboring-box
shadow. Tests07 `FinalOcclusion02` passed the complete native suite in 6.078
seconds on Vulkan / RX 7900 XT, including all 8/16-sample Gallery geometric
coverage and neighboring-shadow pixels. However the matched 32-frame native
route exposed broad checker/hatching on a newly visible grazing plinth strip.
The candidate is rejected as finished despite those passing tests. Increasing
center-depth sample density alone to 128/256 retains this pattern in the CPU
control. A center-depth cell cannot represent a steep caster's slope.

The Contact03 prototype adapts candidate density to twice the major projected
pixel length, capped at 64/128/256 candidates at logical 4/8/16 quality. It
retains projected-cell clipping as fallback. A potential caster may propose a
local plane only after six signed-depth samples pass: a 2x2 affine device-depth
fit, two external slope witnesses, and bounded relative view-depth spread.
The extra witnesses reject the shallow aligned 2+2 depth step which four
corners alone incorrectly accept as a planar ramp. Out-of-bounds, cleared or
noncaster support cannot authorize a plane. A real grazing plane is allowed
up to ten percent relative depth spread, additionally bounded by four trace
thicknesses; this is not itself proof of planarity.

The sunlight ray intersects that plane analytically. Distance must lie between
the bias and the clipped authored world-distance limit; near-parallel,
nonfinite, behind-eye and offscreen candidates are rejected. Crucially the
actual projected hit texel must independently contain a caster whose depth
matches the plane prediction at that texel center. Device-depth float tolerance
grows with extrapolation distance but agreement is also capped to a quarter of
the world bias (at least .001 units) in view depth. The trace thickness does not
authorize plane hits. Attenuation, viewport fade and receiver-plane confidence
use the solved hit, rather than the sampled source endpoint. Proven planes
without a verified hit add no shadow; unproven planes retain the nearest-depth
cell-clipped fallback. Alpha holes and disconnected surfaces therefore do not
gain authority from an unverified plane extension. This still resolves only
nearest-texel geometry coverage, not subpixel alpha visibility.

Source receiver-plane rejection precedes extra plane reads. It is a practical
conservative approximation and may miss a sloping caster whose sampled point
lies near the receiver plane even if another part rises above it. Repeated
source cells are skipped. The maximum is seven depth reads per candidate,
896 at High / 1792 at Ultra, plus nine receiver/normal reads and active AO.
No new texture, target, pass, public quality option or history is added.
These are substantial worst-case work bounds; actual time and pixels decide
retention. Contact03 shader source is frozen at SHA256
`cf40e54b4d8eb6a98ff050284c5f37f92b81504594fd612bbdbfe8e375654e93`.
Its actual 32-frame review still found broad strip hatching in frames 20–27;
the expanded native oracle also failed with 20/1340 false open-floor pixels.
It is retained failed evidence, not the accepted refinement.

### Retained Filter05 refinement and qualification scope

The final candidate adds a bounded fallback slab and coherent visibility
reconstruction to the verified-plane trace. Unproven source planes retain a
nearest-depth fallback, but its thickness is now at most 1.5 source-pixel world
footprints (at least .005 units), capped by the prior thickness. At the study
distance this is approximately .02 rather than .16 view-depth units. Verified
plane-hit tests are unchanged. Depth/normal filtering alone did not remove the
20 false floor pixels; reducing this unproven extrusion did, with no oracle
relaxation. CPU localization places the failed pixels in the thin visible gap
beside/below the right box, not in the legitimate neighboring-box wedge shadow.

The existing RGBA16F alpha channel stores a 5+5-bit octahedral receiver normal
as integer 1–1024; all codes are exactly representable in half float. Empty
pixels remain zero. The material shader treats `w>0` as validity, never as a
weight proportional to the packed code. It compares decoded normals to the
camera-oriented true rasterized triangle normal, derived before divergent
material sampling/discard. Authored/shading normals are not substituted: the
legacy native wedge's authored normal differs from its actual slant. No extra
normal attachment, sampler or uniform-layout change is introduced.

Contact reconstruction uses a continuous 3x3 quadratic B-spline footprint,
filtering visibility rather than depth. The fragment's device-depth derivatives
predict its receiver-plane depth at each sample. Depth agreement and normal
agreement gate those samples; poor receiver support conservatively fades the
contact contribution toward unoccluded light. Raw coherent footprint support
fades from .9 to 1.0, so a few normalized samples cannot authorize a full shadow
for an underresolved receiver. AO still uses the original four bilinear weights
and valid-surface test from the same nine fetched texels, with independent
normal/support gates applied only to contact. The increased forward fetch/ALU
cost is part of qualification; target bytes remain unchanged.

Filter05 source SHA256 identities are screen shader
`db03cc7394e0d796954d1f2a1bc80f31dda6f4c7e0681063ef7fbac460e1d5a9`
and material include
`1af7ec03d55a4f80fd34f9ab78cea3afbea778ec5f001952a85df08705eab098`.
The actual compiled screen shader is
`7e7c3055926ad8ce8e0f2409442d735122c0bf5110b8cbfa704839614e4e44fc`.
Writer and all forward readers must be staged as one matching shader closure;
an old reader interpreting the packed code as coverage is incompatible.

`Refinement/Evidence/FilterOcclusion05` passed the full native executable in
3.718 seconds on Vulkan / RX 7900 XT (test binary SHA256
`ffb009c256b98756a5cec45d31377d6c7800660c3daec8d79027d1d5df985c15`).
All twelve Gallery cases have zero false open pixels. High floor coverage is
3423/3455 initially and 1908/1972 late (about 99.1/96.8 percent), neighboring
shadow coverage is complete, and the late grazing strip is 2919/2919. Original
AO/direct/emission, mask, fixed-topology deformation, independent-view, held,
resize, night/Off/resource controls pass. These are execution facts for this
closure. Final staged Native09 `Refinement/Evidence/FinalOcclusion04` also passes
the full suite in 3.843 seconds, including the supplemental .50 pose. All fifteen
Gallery cases have zero false open pixels and complete neighboring-shadow
coverage; .50/.65 grazing-strip coverage is 3043/3043 and 2919/2919 at all three
qualities. Its test binary SHA256 is
`eb62a660dfde1ba29c3467a29213859acdeeafd440a9b276203126f163dcb793`.
All thirty Native09 shaders are byte-identical to Filter05, nineteen also match
Native06. Adjacent SDL and shader closure are pinned by the execution receipt.
Process duration is not GPU frame time.

Independent review of `MotionFilter05` viewed full native frames 0/16/24/25/31
and all 32 native-scale tracked crops. The large wedge comb and broad midroute
strip checker are removed; shadows stay connected and the physically valid
neighboring-box patch remains. No gross pop, lag trail or broad halo was observed
on this route. A fine one-to-two-pixel foot/boundary rim remains. The authored
parts actually have a .05-unit gap above the plinth, and sunlight has zero Z
component, so a sunlit floor line immediately in front of their Z bounds is
geometrically plausible. Conservative support can still attenuate real thin
boundary contacts; the measured geometric coverage is not 100 percent. This is
accepted as a bounded improvement for the matched 32 native Play poses and
manual exposure, not universal halo-free contact, complete subpixel recovery,
temporal AA, a game-FPS measurement or a matched simulation-clock guarantee.
The final Native09 `MotionAfter04` receipt also has 32 matched native Play poses;
its entire contact-study region below image row 100 is pixel-exact to Filter05
through all 32 frames. The small differing region above it is outside the
reviewed contact study. Final composed qualification includes fourteen stills,
four 32-frame routes and complete postprocessing/surface suites.

Measured cost is material: High renderer-draw medians increase from .454 to
.667 ms in Architecture and .516 to .743 ms in Gallery; reverse-order controls
increase from .489 to .630 and .559 to .734 ms respectively. Gallery Ultra
increases from .542 to 1.566 ms. These saved-project 1024x640 measurements include
complete-frame fence wait, not isolated GPU timestamps. Resources match and
both-disabled pixels are exact, but this is not a zero-cost or universal-FPS
claim. The authoritative comparison counts fifty physical runs / 9000 measured
frames across the refinement, counting reused baselines once. See the
[final refinement qualification](../Validation/RenderingFoundation6Refinement.md)
for primary/reverse, AO-only/both/disabled controls and full execution identities.

The focused `--contact-refinement <output-directory>` fixture retains all prior
coverage/open-floor/planar gates, expands thin-caster controls to six subpixel
camera poses, and adds a convex slanted-receiver oracle at 4/8/16 samples. A ray
leaving its sunlit top cannot intersect the convex wedge or noncasting floor;
meaningful darkening over more than one percent of the inset top is rejected.
CSV and matched PPMs are written before that assertion, including on failure.
Held repeatability, independent views and exact disabled restoration remain
required. A faithful additional control uses the actual Gallery primitive sizes,
plinth, translated camera and ClockTime 13.6 sun. Analytic convex-wedge/box ray
intersections select continuous shadow coverage, open floor beyond a small
boundary margin, and the physically valid neighboring-box shadow. Coverage,
open-floor rejection, neighboring-shadow preservation, held stability and exact
Off restoration remain separate gates, with raw evidence written before failure.
The first candidate's passing isolated slanted fixture does not establish this
compound-scene behavior.
The faithful control now runs at the actual 1024x640 viewport and includes the
midroute .50-unit and late .65-unit camera offsets which exposed the grazing strip. Its analytic
shadow coverage has a separate 95-percent High/Ultra requirement on that strip.
Contact-mask controls compare a fully clear alpha hole with absent geometry and
a half mask with its clipped geometric equivalent. A scalar shallow-step
counterexample explains the witness requirement; it does not claim native GPU
rejection coverage by itself.

## Resource bounds, changes and fallback

The targets contain sixteen logical bytes per internal pixel. Local quality
chooses an internal divisor from one through four. At 1280x720 and divisor two,
the targets contain 3,686,400 logical bytes. Full-resolution 3840x2160 contains
132,710,400 logical bytes. An 8,388,608-pixel ceiling (128 MiB) automatically
increases the divisor for larger targets. Width and height above 8192 fall back
to unoccluded shading. These logical costs exclude driver alignment/metadata.

The resources are created lazily, reused at the same dimensions, recreated on
resize/quality changes and released as soon as both requested features are
disabled or locally suppressed. SDL deferred release protects in-flight uses;
there is no added frame-path fence. Texture-format or pipeline creation failure
latches this optional path unavailable for that view, retaining ordinary
lighting instead of repeatedly allocating or presenting modal errors. Pipeline
and shader caches may remain until view destruction; disabled effects retain no
intermediate textures and perform no prepass/visibility evaluation.

`OcclusionDepthDraws`, `OcclusionPasses`, target allocations/releases/bytes and
`LastOcclusionRecordingNanoseconds` expose actual work. The latter is inclusive
CPU command preparation/recording for depth plus visibility, not isolated GPU
execution. The existing opaque recording phase contains it as a nested interval.

## Qualification boundary and limitations

The native fixture checks nonzero geometry-dependent ambient darkening,
direct-only and emissive-only invariance, independently enabled contact shadows,
exact disabled restoration, static repeatability, independent views, reduced
target size, odd resize and zero steady-state allocation while disabled. It also
compares masked holes with absent/clipped geometry, fixed-topology vertex
updates with freshly created current geometry, restored deformation and camera
motion with independently published views. These supplemental controls require
native execution; authored assertions are not pixel acceptance. The fixture can
write matched PPM images from the actual engine when passed an output directory.
These tests require real SDL GPU support and do not silently pass on a skipped
GPU. Run the registered candidate target in the composed build.

Depth-only screen-space methods cannot see offscreen or hidden occluders.
Reduced-resolution geometry can omit thin foliage or subpixel coverage. Four-tap
reconstruction reduces unrelated-surface halos but does not recover absent
geometry, and contact thickness can miss very thin casters. Fixed sampling
avoids temporal noise/ghosts but still requires motion review for spatial
undersampling and silhouette changes. There is no temporal accumulation and
no claim of GTAO equivalence. Large-radius low-quality AO is an artistic
approximation with sample-count limits; compare quality settings on the actual
scene before selecting expensive defaults.
