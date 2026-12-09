---
status: validated-local
owner: rendering
last_verified: 2026-12-03
related_code:
  - assets/shaders/scene-resolve.glsl
  - assets/shaders/screen-occlusion.frag
  - assets/shaders/opaque-material.glsl
  - assets/shaders/surface-variation.glsl
---

# Rendering Foundation 6 foliage, contact and surface refinement

Native06 still showed sparse foliage speckle, repeated contact-shadow fingers
beside the Gallery wedge and aligned rock striation. The continuation retains
the five Selected02 creator sources, their PBR assets and the Native06 baseline.
The qualified shader-only profile is Native09. Its executable, SDL dependency,
runtime modules and remaining nineteen compiled shaders are byte-identical to
Native06; eleven fragment shaders change. Both depth variants remain exact.
All thirty staged shaders match the compiled source. Writer and material readers
form one required matching closure because the visibility alpha channel now
also transports an internal receiver-normal code.

## Resulting behavior

FXAA uses a wider bounded endpoint search and normal-direction subpixel
reconstruction, replacing the RGB box blend. Maximum scene-HDR reads fall from
45 to 27; effect-aware encoding can additionally sample enabled bloom/exposure
inputs. Native Woodland foliage is modestly smoother, with slight fine-needle
contrast loss. Alpine's improvement is smaller. There is no temporal history;
fine foliage aliasing and sparse crown support remain.

Contact rays test perspective-correct source-cell intervals and propose analytic
hits only from validated planar depth support. The projected hit independently
requires matching caster depth. Unproven silhouette depths use uncertainty
bounded by the actual source-texel world footprint, preventing a long view-depth
slab from extending into an unrelated sunlit floor gap. A continuous nine-tap
visibility footprint uses the fragment's true geometric receiver plane, decoded
depth normal and conservative support confidence. AO retains its four bilinear
weights. The existing RGBA16F alpha channel packs an exactly representable
5+5-bit octahedral integer code; no target, uniform or resource ceiling expands.

The broad wedge-foot fingers and grazing-strip hatching are removed in the
reviewed native route. The real neighboring-box shadow on the wedge remains.
Fine one-to-two-pixel boundary fringes and conservative attenuation remain.
The authored objects have a .05-unit floor clearance; a thin front-lit line is
geometrically plausible with this study's zero-Z sun direction. The earlier
description of the wedge-face patch as false was unsupported.

SurfaceVariation High rotates its two existing source phases through eight
proper orientations. All PBR roles share the mapping and gradients; each normal
tap returns through the inverse tangent basis before blending. Three Alpine
views show substantially less aligned striation, with some crossed motifs and
soft blends remaining. Source RGB, geometry and the optional setting's default
are preserved. Enable the existing SurfaceVariation High preference to use it.

## Executed evidence

The external campaign tree `ShowcaseSuite/Refinement` beside this Engine worktree
contains `Qualification.json`, `Measurements/Comparison.json` and the complete
Native09 closure. The final `Review09/Index.html` and its ZIP provide lossless
before/after images and four 32-pose camera sliders. Image crops retain native
pixels with labels. Browser interaction is not claimed by artifact verification.

- FinalOcclusion04 passes the full native suite, including clear/half masked
  contacts versus absent/clipped geometry, direct/emission/AO independence,
  deformation, resize, held/independent views, Off restoration and resources.
  Gallery controls at five poses and 4/8/16 samples have zero false open-floor
  pixels; both .50 and .65 grazing-strip poses cover every selected shadow pixel.
  Neighboring-box shadow coverage is complete. True floor coverage is about
  96.7–99.1 percent, rather than complete surface reconstruction.
- FinalPostProcessing04 and FinalSurface04 pass their full native GPU controls.
  Their shader and SDL profiles exactly match Native09. The earlier isolated
  AA-Off images match in two worlds; isolated surface-Off images match at three
  cameras. Final both-occlusion-disabled images match Native06 in both rooms.
- Fourteen final Edit views match baseline cameras, assets, authored lighting,
  exposure and quality. Four native Gameplay routes retain identical acknowledged
  32-pose samples. Simulation clocks are recorded independently. Actual full
  views and every tracked contact crop were reviewed, including midroute angles
  that exposed an otherwise passing candidate's hatching.
- Fifty actual saved-project measurement runs retain 9,000 timed frames.
  Isolated AA/material contrasts, final contact/AO controls, reverse contact
  order and six additional composed outdoor runs have separate identities.
  The composed outdoor runs reuse already-counted baselines. Timing excludes
  screenshot readback and retains readiness, raw distributions and resource
  counters. All source/runtime immutability gates pass.

On RX7900XT/Vulkan at 1024x640, final High contact renderer-wall p50 is
0.667ms versus 0.454ms in Architecture and 0.743ms versus 0.516ms in Gallery.
Reverse-order contrasts are 0.630/0.489ms and 0.734/0.559ms. Ultra costs more:
primary Gallery p50 rises from 0.542ms to 1.566ms. These host/fence observations
include scheduling variation and are not isolated GPU timings or gameplay FPS.
Additional composed outdoor runs show no new observed timing regression; their
lower wall times do not establish a universal speedup. Logical resource ledgers
and sampled process memory remain separate from total GPU VRAM accounting.

The physical acceptance scope is this adapter/backend and these fixed studies.
Hidden/offscreen or sufficiently thin occluders remain unavailable to bounded
screen-space sampling. Source geometry, imported material ranges and simple
mountain silhouettes remain authoring limits. The prior standalone five-package
qualification retains its previous profile; this shader-only continuation does
not extend that packaging receipt. Groundwork and Physics worktrees are untouched.
