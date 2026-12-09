# Surface variation candidate

The local SurfaceVariation setting defaults Off. High enables two rotated/translated
samples per eligible map under High, Ultra or Custom RenderQuality. Current
creator eligibility is opaque PBR with positive WorldTextureScale, including
Terrain layers. Every referenced sampler must support repeat and mip filtering;
ordinary color maps additionally require prepared native-sRGB views. Ordinary UV
meshes retain their authored mapping. There is no new material attribute or
Terrain storage/model change.

`surface-variation.glsl` computes a world-anchored continuous scalar field and
uses it to blend two shared UV transforms. Consecutive phase indices select eight
proper 45-degree rotations cyclically plus the existing shared hashed translations;
all five PBR roles use the same transforms and weight within each layer. Color
views decode to linear before blending; scalar maps remain linear. Each decoded
normal tap's xy is multiplied by the inverse rotation before the two vectors are
blended and normalized. The existing normal strength and signed triplanar basis
then apply. A flat normal remains neutral; no mirror, scale or normal-strength
gain is introduced. Original world-position gradients are computed before
nonuniform material selection, projected onto each axis, rotated by each tap's
UV rotation and passed to textureGrad. Hash/phase transitions do not supply
implicit derivatives. Proper rotations preserve footprint magnitude but rotate
its orientation in source space; ordinary mip/anisotropic sampler policy remains.

The Native02 shared-shader implementation failed actual held Alpine pixel
stability even with both new controls Off. An exact old opaque-SPIR-V overlay on
the same core restored bounded pre-roll and motion. The replacement therefore
specializes color wrappers: base and depth wrappers preprocess out every surface
helper, global, branch and function. Surface color wrappers use explicit original
world gradients for every Terrain lookup, including nonvaried fallback layers.
Native03 confirmed all six base SPIR-V files byte-identical to Native01. Its
new mixed-layer fixture then exposed a pre-existing base Terrain derivative
problem: Surface03c retained continuing 5-13 changed pixels versus its held Off reference,
while the explicit-gradient High control stayed exact. Texture/upload/preparation
counters remained constant in each arm. This was not a last-upload transition.

Base Terrain color map and normal lookups now also use original world-position
gradients computed before the material-layer loop. Each role still takes three
triplanar samples; projection, color, normal basis and Terrain infrastructure are
unchanged. Off performs no mapping/hash/blend ALU. The two Terrain color SPIR-V
files intentionally change for this correctness fix. Four ordinary/depth wrappers
retain baseline source tokens. Native04 compiled parity and strict mixed-layer
held tests passed as recorded below. Alpine pre-roll, real scene appearance,
motion and performance remain execution gates; the fixture alone does not
qualify those outcomes.

Bindings reuse ScreenVisibility.w (global mode), TextureProjection.y (ordinary
eligibility), and TerrainLayer.Presence.y (layer eligibility). Zero preserves the
original mapping through specialized shaders. Depth/shadow and alpha coverage are outside
this feature. There are no additional textures, targets, history or publication
resources. Four-role triplanar rock increases from twelve to twenty-four texture
samples per active layer; five roles increase from fifteen to thirty. Hashing,
mapping and branches add ALU/register cost. Mixed Terrain layers multiply this
cost. Up to three optional ordinary/Terrain/instanced shader-pipeline sets, each
with two cull variants, are created only on an eligible draw under the High
control. UV-only/Off frames create none. Partial failures release their resources,
log once and keep original mapping. Created optional sets remain bounded until
pass destruction. Two-phase blending can soften contrast or produce doubled motifs: it is
not histogram-preserving synthesis.

The focused SurfaceVariationGpuTests fixture covers repeated world projection,
constant scalar color, UV-only and incompatible-wrap fallback, all five roles,
held-frame determinism, exact Off restoration and texture allocation counters.
It also exercises a categorical two-layer nonuniform Terrain field for sixteen
held captures in each arm and verifies no optional shader/pipeline creation for
UV-only and incompatible-wrap controls. Native04 executed the translation-only controls in
campaign `Maturity/Evidence/Surface04`, exit 0, BelowNormal priority. The executable
SHA256 is `b3f5098c624c0780c0d0487a01c54a3843eb581face1a992830551bd1ae907e2`.
Both held CSVs independently contain sixteen measured frames plus a reference;
all differences versus reference and prior frames are zero in both Off and High.
Texture creation/release/upload and preparation tuples remain unchanged within
each arm; the palette is ready and preparation bytes are zero. The native log
also confirms all five roles, exact opt-out restoration, constant scalar and
UV/wrap fallbacks, no texture allocation, and lazy pipeline gates passed. Its
1.984 seconds is process wall time, not effect GPU cost.

`Surface04/BaseShaderParity.json` confirms four ordinary/depth SPIR-V files
byte-identical to Native01. The two intentional corrected Terrain identities are:

- terrain-blend.frag.spv: `d0092de6b1bbf664f924fae3ca21a5bd7536f1b3a5d0cb27c6f9e9d209928101`.
- terrain-blend-portable.frag.spv: `1ea433a6318479f9bbc10b985700314566dc960de7ece460f553785fc7ed7520`.

PlayerSettingsTests and PlayerGraphicsOverlayTests cover defaults, capability
denial, enum rejection and preset ceilings. CPU numerical contracts under
ShowcaseSuite/Maturity/LaneD passed phase/macro-cell continuity and translated
tangent-basis checks, with constant scalar error below 1.2e-16. Final Native05
passed the same strict fixture, six original-scene Alpine stills and two matched
32-pose camera routes. Two independent reviewers accept modest fine repetition
breakup with some local softening, without obvious large seams/noise patches or
texture swimming in the inspected sequence. Large vertical source stripes and
simple rock geometry remain. This is a bounded opt-in improvement, not a geology
or universal temporal-stability correction.

On RX7900XT/Vulkan at 1024x640, 180 post-readiness frames per arm measured
RockAndRidge draw-wall p50 2.9874ms Off versus 3.0944ms High (+0.1070ms).
Reversing run order gives 2.9569ms versus 3.1317ms (+0.1748ms). These inclusive
CPU/fence observations are not isolated GPU timings. Material view/upload/target
counters are equal; High creates the expected two extra shaders/pipelines in
this Terrain case. Raw cases, CSVs, stills and motion remain in the campaign's
SurfaceAlpine05 and Measurements{Candidate,SurfaceReverse}05 evidence.

## Rotated-phase refinement: bounded native qualification

The approved refinement retains two texture taps per role and all existing
eligibility/caps/resources. Consecutive phase indices select all eight proper
rotations without mirrors or an extra rotation hash. A phase transition still
shares the same end/start transform, including its rotation, so the existing
smooth weights retain mapping continuity. World projection signs and normal
strength are applied only after both source normals return to the common
projection tangent basis. Rotation adds ALU/register pressure; unchanged sample
count is not an equal-cost claim.

The rotated-phase source change affects only the optional shared mapping and
High normal calls; it leaves all six Off/base normal calls and their
preprocessor branches untouched. Its isolated compiled parity proof is retained
in `ShowcaseSuite/Refinement/Rock/CompiledClosureParity01.json`: at that snapshot,
the then-current LocalBuild06 and frozen Refinement Native07 matched all 30
shader hashes, with six ordinary/depth/Terrain Off shaders byte-identical to
Native06. That closure changed seven files (two resolve, screen occlusion and
four optional surface High shaders), leaving 23 exact. Source preprocessing
also preserved all six baseline token streams. This historical proof qualifies
the isolated rock change, not the later composed contact closure.

The subsequent Filter05 contact refinement intentionally changes four base
opaque/Terrain color readers for nine-tap receiver-plane and octahedral-normal
visibility reconstruction, alongside the optional High readers. It does not
introduce resources, APIs, targets or history. Read-only hashes in
`ShowcaseSuite/Refinement/Rock/CurrentClosureParity05.json` confirm that frozen
Filter05 changes exactly 11 of 30 shaders versus Native06 (the original seven
plus those four base color shaders); 19 remain exact, including both depth
shaders. Six-base equality is therefore not a composed Filter05 claim. The
mutable LocalBuild06 directory at the receipt05 check differed from frozen
Filter05 on the two depth shaders only; that historical mismatch remains recorded.
Guarding the new main receiver derivatives out of `GARGANTUAN_OCCLUSION_DEPTH`
and rebuilding restored both depth identities without changing any forward
shader or frozen Filter05 file. A fresh read-only 30-file comparison in
`ShowcaseSuite/Refinement/Rock/CurrentClosureParity06.json` passes: LocalBuild06
now matches frozen Filter05 on all 30 compiled shaders, and both depth shaders
remain byte-identical to Native06. Receipt05 is preserved. The rotated-phase
source remains unchanged at commit `5e0efd6` through this composition.

Ordinary UV, incompatible sampler, constant color, all-role, mixed
Terrain, exact opt-out and held controls remain in SurfaceVariationGpuTests.
New focused controls check the inverse tangent basis against finite-difference
height ramps, flat neutrality and footprint length. Native 2D and Terrain-array constant-tilted-normal
images must acquire spatial lighting variation under rotated phases (a constant
texture cannot change under translation alone), while a quantized near-flat
normal remains visually neutral. Both require held stability, no texture
creation/release and exact Off restoration. Native execution in
`ShowcaseSuite/Refinement/Evidence/SurfaceProbe01` passed all these controls and
the retained fallback/all-role/mixed-Terrain checks. CPU double-precision rotation
contracts passed with maximum error 3.1e-12.

The Native04/05 evidence and costs above qualify the former translation-only
mapping. The refinement's actual matched `Refinement/Evidence/Before01` versus
`Rock01` High stills retain original RockAndRidge, ValleyOverlook and
ForestToCirque cameras/presets/assets. All three Off image pairs are decoded-RGB
pixel-exact. Author-lane native-size review accepts materially reduced long
aligned bands in all three High views, with local soft/crossed motifs and simple
mountain geometry remaining. Fixed-ROI directional tensor anisotropy falls
0.244→0.155, 0.391→0.075 and 0.229→0.064 while high-pass contrast increases
slightly. These screen-space descriptors corroborate orientation mixing; they
are not physical-correctness or repeat-elimination proof. The readable review,
ROI/filter definitions, input-hash reproduction tool and limits are in
`ShowcaseSuite/Refinement/Rock/StaticReview01.md` and `MetricRepro01.py`.

The 32 matched acknowledged poses in `Refinement/Evidence/MotionBefore01` and
`MotionRockAfter01/Alpine-Rock-RockAndRidge-High` retain camera positions,
directions, FOV, manual EV, preset and authored state. Author-lane review of every
native-size ridge crop and selected full frames finds no new obvious ridge
popping, moving blend seam or texture swimming along this small lateral route.
Both arms retain a late foreground/clipping intrusion and black lower wedge;
the route is not certified as clean finished gameplay composition. The after
Visual01 runtime also includes the AA refinement, so fine-edge/motion changes
cannot be uniquely attributed to rock. Native wall clocks and warm-frame counts
are not forced equal. See `Refinement/Rock/MotionReview01.md` for exact scope.

Root's 180 post-readiness frames per arm under the same caps measured High
draw-wall p50 3.321→3.038ms and fence p50 2.476→2.299ms. These inclusive
CPU/fence observations do not isolate GPU shader duration or establish a
rotation-only speedup; unchanged texture sample count alone implies neither.

FoliageFiltering is a separate Authored/Off local preference, default Authored.
Its MaskMipmaps flag gates optional alpha-coverage preparation in color/shadow
paths independently from SurfaceVariation and the overall RenderQuality preset.
Authored still honors existing sampler opt-outs. Neither setting changes saved
Lighting, materials or authoritative world state.
