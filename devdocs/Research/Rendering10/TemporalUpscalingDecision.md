---
status: deferred-conditional-scope
owner: rendering
date: 2026-12-07
---

# Temporal upscaling decision for Rendering Foundation 10

**Defer temporal upscaling, mandatory SDK integration and dynamic resolution.**
Deliver native-resolution TAA as an independently selectable opt-in path with its
existing Off/FXAA reference and failure behavior. A useful native temporal path
does not establish the quality or economics of reconstructing fewer input
samples into a larger output image. This decision adds no SDK, framework,
controller or new rendering workload.

## What is actually implemented

The existing runtime and EditorViewport path sizes scene HDR/depth and output
to the same view dimensions. Its presentation blit uses matching extents; a
window/capture resize is not an independently controlled lower-resolution scene
render. No qualified general spatial upscaler or separate internal-resolution
policy was recovered in this source. There is therefore no measured engine
spatial-upscale baseline to invent or relabel.

Foundation 10 adds a reusable submitted-sequence/view-lifecycle/jitter contract
and native-resolution reconstruction. The current algorithm derives camera
reprojection from depth for unchanged rendered surfaces. It rejects affected
regions for unsupported or changed motion instead of supplying a complete
reliable rigid/skinned/instanced/deformed motion stream. Its small-footprint
foreground depth history is an AA/disocclusion proxy, not canonical geometry.
Sky, transparency, geometry variants and changing vegetation have explicit
coverage restrictions. Large lighting/environment changes reject history.

Color/depth histories cost24 logical bytes per native pixel, plus the bounded
mask and upload staging. The optional owner caps image/mask/staging capacity,
and enabling depth sampling can replace the existing current D32 target, with
old/new coexistence until deferred retirement. That replacement is not evidence
of an additional permanently retained depth target. Those costs and resize-time
coexistence remain relevant
even if a future producer renders fewer pixels. Nominal format bytes are not
physical VRAM or GPU bandwidth measurements. Final native performance/resource
receipts and their hardware scope are recorded by the composed campaign; this
decision provides no hypothetical upscaling speedup.

## Relevant public reference families

AMD's [FSR1 page](https://gpuopen.com/fidelityfx-superresolution/) identifies FSR1
as a spatial upscaler. Its [published source](https://github.com/GPUOpen-Effects/FidelityFX-FSR)
is MIT licensed. It offers a comparison family for future equal-output spatial
reconstruction, not a currently integrated Gargantuan option or a measured
performance result.

The published [FSR2.2.1 integration contract](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/master/README.md)
requires explicit render/output dimensions, current-to-previous motion, jitter,
depth and exposure interpretation; reactive/composition inputs address color
not reliably described by opaque depth/motion. It performs temporal
reconstruction itself rather than expecting another TAA pass afterward. Its
[MIT license](https://raw.githubusercontent.com/GPUOpen-Effects/FidelityFX-FSR2/master/LICENSE.txt)
allows adoption with its notice, but does not qualify an SDL integration or make
backend/resource adaptation free. These specific published versions are design
references, not a recommendation to adopt a moving vendor package. No code from
either reference is copied by this decision.

## Why current TAA is insufficient as an upscaler

| Existing useful mechanism | Additional upscaling requirement |
| --- | --- |
| Exact view epoch and successful-submission history | Keep that identity while render and output extents differ and when internal resolution changes |
| Native pixel jitter and canonical output grid | Define jitter/sampling footprints in both grids; qualify phase length and subpixel detail at the scale ratio |
| Camera reprojection plus explicit dynamic rejection | Produce reliable motion or acceptable reconstruction fallback for dynamic/masked/transparent coverage at reduced input resolution |
| HDR history before exposure and tone mapping | Specify exposure/reactivity/composition semantics under lighting changes; maintain HDR range |
| Small nearest-foreground history-depth proxy | Establish suitable depth/disocclusion and edge evidence for a larger output footprint |
| One native resolve and bounded histories | Include resampling/sharpening, added resources, transitions, producer cost, resize coexistence and complete frame time |
| Opt-in native quality controls | Independently compare equal-output reconstruction, consecutive motion, ghosting, detail and disocclusion against native TAA and spatial reference |

Stretching the current native TAA result, increasing its history weight or
renaming a same-extent blit would not satisfy those requirements. A sharper
filter can conceal blur while amplifying temporal noise; sharpening therefore
needs its own constrained quality comparison. Current explicit rejection is a
correct fallback, but at lower input resolution a large current-only dynamic
region can expose substantially fewer source samples. That is a quality question
requiring measurement, not permission to invent motion.

## Conditions for a later bounded experiment

Reconsider adoption only after a concrete workload justifies separate render
and output dimensions under existing view ownership. Establish producer
motion/depth/reactive coverage first, choose a fixed scale and compare at equal
output resolution against native Off/FXAA/TAA and an explicit spatial reference.
Use matched trajectories, scene/material states and sample windows. Inspect
consecutive thin detail, vegetation, rigid/animated motion, reveals and cuts;
report detail retention and ghosting alongside independently scoped reference
error. Measure the whole frame including reconstruction and motion production,
not only the reduced-resolution opaque pass.

Keep native TAA separately selectable and retain exact current-image fallback
when resources or input witnesses are unavailable. An external SDK is optional;
its integration would need a frozen version, license notice, bounded resource
mapping and the same lifecycle/measurement controls. A general adaptive quality
controller, vendor-specific neural reconstruction and frame generation remain
outside this decision. No default enablement follows from permissive licensing
or a positive vendor example.

The [future-effect handoff](../../CurrentArchitecture/RenderingTemporalFutureHandoff.md)
and [Terrain integration seam](../../CurrentArchitecture/RenderingTemporalTerrainContract.md)
state reusable existing ownership and the remaining representation-specific
requirements. TV1/TV2 experiments remain independent; they are not imported as
motion or resource dependencies. Foundation 9 geometry LOD remains default Off.
This documented deferral prevents optional upscaling from delaying a separately
qualified native temporal foundation.
