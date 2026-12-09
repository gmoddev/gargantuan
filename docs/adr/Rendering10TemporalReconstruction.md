---
status: accepted-opt-in
owner: rendering
date: 2026-12-07
---

# Per-view submitted-frame history and native temporal reconstruction

Start from independently qualified F9 `5d0d73e37`; its mesh LOD remains default
Off. Extend existing runtime/EditorViewport and scene-resolve owners. Do not add
a simulation-camera authority, render thread, global history registry, or graph.

Each existing view owns a bounded disposable CPU witness of its last submitted
camera and immutable rendered-representation inputs. Begin stages a candidate;
successful native submission commits it. An unavailable/busy target does not
consume jitter or history. Abort invalidates uncertain pending history. Readback,
mailbox extraction, supersession and presentation are later consumers, not the
history clock. The existing EditorHost generation boundary explicitly resets
history on scene/project/Play identity replacement; ordinary same-world full
recovery does not establish a new scene by itself.

The existing resolve pass owns optional native color/depth ping-pong images and a
small rejection-mask upload. Resource preflight and optional sampled D32 depth
must succeed before jitter is applied. Failure retains an unjittered spatial
fallback and bounded diagnostics. Resource images are limited to 4096 per axis
and a 256 MiB per-view temporal image/staging ceiling, separate from CPU witness
capacity, sampled-scene-depth replacement, other views and in-flight retirement.
SDL deferred release does not prove immediate physical driver reclamation.

Use an eight-sample centered Halton(2,3) sequence indexed by successful render
submission. World raster uses jittered projection; culling, shadow selection,
LOD estimation, canonical picking and GUI remain unjittered. Reconstructed output
and color/depth history use the canonical unjittered pixel grid. Reprojection
therefore reconstructs from current jittered depth and projects to the previous
unjittered history grid. It never double-subtracts the prior jitter.

Reconstruct scene-linear HDR before existing bloom/metering/exposure/tone mapping
and GUI. Use finite bounded color, neighborhood/variance clipping in YCoCg,
depth-disocclusion rejection, history-eligibility alpha and motion/luminance-aware
history weighting. These are quality heuristics, not a certified zero-ghosting
or radiance-equivalence guarantee. Large lighting/environment discontinuities
invalidate history rather than concealing instability by accumulation.

No dedicated velocity texture is required for the first path. Camera motion of
unchanged surfaces is reconstructed analytically from depth and matrices. Changed
rigid transforms, skin/deformable state, source geometry, materials, texture
revisions, new/removed surfaces, transparency and optional LOD representations
reject conservative local screen footprints. Previous object transforms are
disposable evidence, not authority and not sufficient for changed vertices.
Terrain region keys include actual mesh identity; owner ObjectId alone aliases
many regions. Without actual selected-LOD history, variant-bearing objects
conservatively reject every frame. Actual native sampling-view generation changes
may conservatively invalidate the view because the existing stamp is global;
this is not a reset on every ordinary scene update.

Bounds include 65,536 draw witnesses, 16,384 texture witnesses and fixed 16-pixel
rejection tiles; overflow rejects history rather than growing without limit.
Unsupported prior skin palettes, arbitrary displacement and transparent velocity
remain precise future seams. Frozen TV1 and independent TV2 are not dependencies.
They must supply exact previous submitted representation/sample backing witnesses
or reject affected history, including coarse/exact transitions and physical-mask
coexistence. Static canonical geography does not certify static rendered vertices.

Native-resolution TAA remains separately selectable from Off/FXAA. Default
enablement is a later evidence-based decision. Temporal upscaling is conditional
and must not delay the core foundation. Focus32/Lower25 native controls, five
authored motion pairs, Host34 and the current original/relocated graphical
package establish bounded opt-in acceptance. Fine-detail blur, silhouette proxy
depth, missing full dynamic velocities and the adverse unattributed disabled
Woodland resize measurement remain explicit. The assumptions register and final
qualification packet retain exact executed epochs and revalidation triggers;
no default promotion or universal timing/quality guarantee follows.
