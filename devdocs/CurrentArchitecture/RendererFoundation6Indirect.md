# Rendering Foundation 6: indirect-lighting investigation

Status: bounded native offline producer with scoped Architecture scene acceptance;
final composed-runtime qualification is recorded separately in the campaign
evidence. Original runtime/source 9e09110de and the 601-image corpus stay frozen.

## Observed cause and existing implementation

The six warmed original-runtime source controls in the campaign's
`Maturity/Evidence/IndirectImagesOriginal01` show substantial illumination with
only the existing external HDR environment: zero ambient, zero direct light,
manual EV0, identity grading, no screen occlusion or fog. Both Architecture and
Woodland therefore contradict a missing/disabled diffuse irradiance hypothesis.
The independent reviewer reproduced this reading. These are diagnostic states,
not saved defaults or a proposed global illumination increase.

`ibl_convolve.frag` averages cosine-distributed incident radiance (E/pi);
`probe-lighting.glsl` applies diffuse albedo, nonmetallic energy and Fresnel, and
split-sum specular IBL. Do not insert an extra pi multiplier. The current fixed
probes contain the same outdoor HDR source, not radiance captured inside a room.
Their finite influence and priority replace global contributions. Boundary fades
and source intensity differences explain part of the darker probe-only control;
they do not independently establish incorrect transport. Woodland disables its
authored Sky and uses the enclosing fixed probe at intensity .25. A global
IblIntensity .6 does not activate a missing Sky. Actual geometry-aware room bounce
and environment visibility are absent from this model.

## Bounded alternatives

The following are architectural estimates until measured on the actual corpus.

| Approach | Runtime cost and memory | Update behavior | Main concern |
| --- | --- | --- | --- |
| Calibrate existing fixed HDR sources and volumes | Existing two selected probes/pixel, up to 12 resident; no new pass | Immediate property changes | Does not capture room bounce or visibility |
| Offline scene HDR cube inputs to existing probes | Existing runtime probe path; 6x32x32 RGBA32F canonical bytes = 96 KiB/input before artifact overhead | Explicit six-face bake after lighting/geometry edits | Static single-point visibility, influence-volume leakage, no dynamic bounce |
| Diffuse irradiance grid | Additional grid storage/interpolation; new asset/visibility contract | Offline bake or incremental updates | New authoring and leakage controls; specular remains separate |
| Screen-space indirect light | Additional screen targets and depth-dependent ray samples | Per-frame; history needed for stable low sample counts | Missing offscreen transport, view instability, cost and invalidation |
| Dynamically updated irradiance probes | Probe radiance/visibility storage, ray/capture budget, relocation/update scheduling | Bounded but delayed updates | Much larger architecture and qualification surface |

The experiment reuses existing HDR asset import, convolution, probe residency,
volume blending, save/package and ReflectionQuality Off contracts. It adds no
runtime GI pass, probe grid or persistent Terrain machinery. Retain only if
matched actual images demonstrate useful scene-dependent illumination/occlusion
with acceptable cost; brighter pixels alone are insufficient.

## Experimental offline producer

`gargantuan-probe-baker project-root capture.json fresh-output-directory` reads an
ordinary project without saving it. Configuration explicitly supplies Position,
FaceSize (power of two 32..256), EnvironmentIntensity (0..16), and optional
EnableAuthoredSky. The external sky must be a suitable radiance source, without a
second encoded solar disc when a separate directional light represents the sun.
EnvironmentIntensity calibrates both external diffuse/specular lighting and
depth-clear background radiance; it is not a final ambient/exposure multiplier.

The production renderer captures linear half-float scene radiance and D32 depth,
before display exposure/tone mapping/UI. Each face settles for at least 60 frames,
16 identical radiance frames and no pending material preparation, bounded by the
configured maximum. Scripts/default avatars are disabled in memory. Enabled
deformable simulation rejects: bake a deliberately static source copy. Source
local probes are excluded to prevent recursive prior-bake feedback. Ambient,
screen occlusion/contact shadows, fog/atmosphere and post effects are excluded.
Direct lights plus the external HDR seed illuminate the captured scene surfaces.
This represents one captured generation of scene-dependent radiance, not a
general multipass path tracer or dynamically updated GI system.

Output is six ordinary Radiance RGBE files, six little-endian D32 faces and an
explicit receipt. Capture readiness also requires complete requested/chosen
Terrain coverage and a real Terrain draw when the scene requests Terrain. A
caller must verify the capture point is above Terrain and clear of geometry;
readiness alone does not establish a useful location. Import each
through the supported ImportAsset workflow, bind the returned image references
to a bounded ReflectionProbe and save normally. Keep influence inside the room;
re-bake after geometry, source lighting or preset changes. A single cube cannot
provide per-receiver visibility, replace a dense irradiance volume, or prevent
leaks across arbitrary geometry. Baked source orientation and linear energy must
pass native numerical controls before scene acceptance. Native six-axis controls
verify orientation and linear input scale; HDR readback controls verify exposure
independence and reject unsupported SDR capture.

## Authored Architecture result and validity

The retained room trial binds two 32-square native captures at unit intensity.
The main volume is confined to the reading room and its ceiling, rather than
letting the original wide boundary fade suppress the captured ceiling lighting.
Matched default-preset images and an inside/outside route show warmer, more
readable ceiling bounce. Some furniture and wall regions become darker. This is
scene-dependent radiance redistribution, not a uniform brightness correction or
proof of physically accurate multi-bounce transport. Independent review accepts
that bounded improvement; strong shadows and single-point visibility remain.

The copied showcase controller binds this field only for its captured Warm
afternoon preset. Other presets restore the original probe faces, intensities
and volumes. Source-light changes invalidate the bake until an explicit preset
reset; a disabled probe stays disabled during binding changes. AO, contact,
grading, bloom and display exposure do not invalidate the captured source.
General creators must implement equivalent invalidation or explicitly rebake
after source changes. This is a scene controller convention, not automatic
Engine bake dependency tracking. There is no new runtime GI architecture.

The first Woodland experiment used a point below the actual native Terrain and
is rejected. Its replacement requires the retained native clearance proof and
separate visual evaluation; the Architecture result does not qualify outdoors.

## References

- [Filament material and image-based lighting reference](https://google.github.io/filament/Filament.html).
- [An Efficient Representation for Irradiance Environment Maps](https://lightfield.stanford.edu/papers/envmap/).
- [Dynamic Diffuse Global Illumination with Ray-Traced Irradiance Fields](https://jcgt.org/published/0008/02/01/).
- [SDL native texture download fence contract](https://wiki.libsdl.org/SDL3/SDL_DownloadFromGPUTexture).
