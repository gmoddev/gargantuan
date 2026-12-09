---
status: measured-scoped-candidate
owner: rendering
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `29ab274e6a4f57a46206df62ef6425821a0128864845485e1d32e611d2ef895f`.


# Rendering Foundation 6 cost and quality assessment

Compiled source `a45413124`, frozen `NativeCandidate05`, is measured against the
fully recompiled `9139dec79` renderer. Evidence is retained under
`[retained private locator]` and locally in
`[retained private locator]`.
`Work/Evidence03.zip` retains the full raw images/motion, CSVs and historical
attempts; the local mirror selectively extracts metadata and lossless PNGs.

## Measurement boundary

Performance03 contains 58 sequential cases on physical Vulkan NVIDIA GTX 1650
SUPER, 120 measured frames after 30 warmups each: **6,960 measured frames**.
Outdoor, interior and alpha-masked foliage fixtures contain ordinary legacy/PBR
geometry, roughness variation, local lights, emission and directional shadows.
Low/Medium/Ultra use the existing immutable application camera/light/shadow
overlay plus new effects policy. The fixtures attribute renderer cost; they are
small synthetic scenes and do not predict gameplay FPS.

The native loop times CPU projection, inclusive command recording/submission and
serialized whole-frame fence-complete latency. No presentation or image readback
occurs inside that timed loop. The pinned SDL API exposes no native GPU timestamp
query. **Fence waits are not isolated GPU pass execution times.** Inclusive CPU
pass intervals overlap their containing phases and must not be summed blindly.
Warmup excludes cold shader creation, initial uploads and target allocation;
first-use hitch cost is not qualified by these steady-state distributions.

Logical optional texel storage excludes HDR/base targets, shadows, material
residency, alignment and driver metadata. Process private bytes are sampled host
memory, not GPU heap usage. No native GPU heap accounting or universal frame
budget is claimed. RX 7900 XT evidence is exact-binary small-fixture correctness,
not a high-end performance matrix.

## Disabled target and measured overhead

Every native disabled still is byte-identical across renderer arms: six
scene/resolution controls. All 48 candidate cases execute their requested work
and have **zero target allocations after warmup**. Disabled bloom, exposure, AO,
contact and atmospheric image targets/passes are zero. Tiny cached shader,
pipeline and sampler objects may remain after an enabled configuration.

Outdoor A/B/B/A aggregates below pool the 240 measured frames per arm. This is
the median of pooled frames, not the mean of two per-run medians.

| Resolution | Frozen median ms | Candidate median ms | Difference |
| --- | ---: | ---: | ---: |
| 1280x720 | 0.49115 | 0.51720 | +0.02605 ms / +5.30% |
| 1920x1080 | 0.79075 | 0.80460 | +0.01385 ms / +1.75% |

The 720p baseline run medians span 0.44135–0.50345 ms; candidate medians span
0.48860–0.53330 ms. One bounded matrix does not isolate the remaining difference
from scheduling/clock variation. **Do not advertise zero disabled overhead.**

The first valid matrix, Performance02, exposed about 17% disabled FXAA overhead
from using the richer resolve shader for every edge sample. The final mandatory
base resolve uses one sampler/16-byte uniforms and has byte-identical SPIR-V to
the frozen legacy shader (`43568d62...f784a5f`). Actual effects lazily use the
unchanged three-sampler/48-byte shader (`7ff558d6...17e4823`). An unavailable
optional pipeline suppresses upstream work and falls back to ordinary resolve.

| Runtime FXAA | Frozen P50 / P95 ms | Final P50 / P95 ms | Median difference |
| --- | ---: | ---: | ---: |
| 1280x720 | 0.59935 / 0.9961 | 0.61280 / 1.0009 | +2.24% |
| 1920x1080 | 1.12880 / 1.8495 | 1.14605 / 1.8217 | +1.53% |

These FXAA rows contain 120 frames per arm. Auxiliary EditorViewport PPMs have
AA Off and do not establish Runtime FXAA pixel parity. The AA pass counter
confirms actual Runtime execution; existing display-space ordering is preserved.

## Feature costs at 1920x1080

Each row below is one 120-frame candidate outdoor case. Off is the first
candidate run, separate from the pooled comparison above. Times are whole-frame
CPU/fence boundaries, not independent additive effect costs. All distributions,
including means, P99 and maxima, remain in Summary.json and raw CSVs.

| Configuration | Frame P50 / P95 ms | CPU record / fence P50 ms | Optional MiB | Process private peak MiB |
| --- | ---: | ---: | ---: | ---: |
| Off | 0.804 / 1.308 | 0.061 / 0.734 | 0.00 | 171.6 |
| Grading | 0.850 / 1.340 | 0.064 / 0.779 | 0.00 | 172.6 |
| Height fog | 0.817 / 1.432 | 0.061 / 0.746 | 0.00 | 171.2 |
| Cached atmosphere | 0.881 / 1.370 | 0.064 / 0.807 | 0.06 | 170.8 |
| Density-updated atmosphere | 0.895 / 1.493 | 0.064 / 0.820 | 0.06 | 171.4 |
| Bloom | 1.084 / 1.765 | 0.080 / 0.993 | 10.52 | 171.5 |
| Auto exposure | 1.119 / 1.815 | 0.083 / 1.027 | 1.32 | 172.9 |
| AO | 1.012 / 1.657 | 0.074 / 0.927 | 7.91 | 171.7 |
| Contact shadows | 1.015 / 1.669 | 0.079 / 0.928 | 7.91 | 172.5 |
| Combined Low | 1.463 / 2.567 | 0.093 / 1.353 | 11.52 | 171.7 |
| Combined Medium | 1.694 / 2.781 | 0.121 / 1.566 | 19.74 | 238.1 |
| Combined High | 1.806 / 2.879 | 0.133 / 1.659 | 19.81 | 237.9 |
| Combined Ultra | 2.850 / 4.504 | 0.141 / 2.712 | 43.56 | 238.9 |
| Combined High + FXAA | 2.372 / 3.848 | 0.137 / 2.228 | 19.81 | 238.0 |

At 720p combined High/Ultra frame medians are 0.965/1.467 ms. At 1080p the
interior Off/AO/combined medians are 0.977/1.202/1.981 ms, and foliage values
are 1.265/1.595/2.472 ms. These remain attribution fixtures, not representative
gameplay guarantees. Ultra is an opt-in cost, not the default.

## Quality and computational interpretation

- Bloom uses five levels/nine passes at High, three/five at Low and six/eleven
  at Ultra. It retains HDR highlights and normalized constant-field energy.
  The largest intermediate is half dimensions; spread changes footprint rather
  than multiplying constant energy. Fused grading adds no image target/pass.
- Exposure records eleven metering/adaptation passes per measured frame at
  these resolutions, without ordinary CPU readback. Odd-edge weights, bounds,
  adaptation, independent history and abort recovery pass. It meters the sky
  and has no percentile/histogram or camera-cut detector.
- Atmosphere uses a 64 KiB LUT. Static cases rebuild zero times after warmup;
  the density-only update case rebuilds 120 times with zero shadow-map passes.
  The frame-time difference includes environment CPU work and is not isolated
  LUT GPU timing. Rayleigh/Mie single scattering, analytic aerial perspective
  and height fog improve depth separation. There is no multiple scattering,
  ozone, atmosphere IBL or complete twilight/night radiometry claim.
- AO/contact High uses half dimensions and eight shared samples; Ultra uses
  full dimensions/sixteen samples, raising 1080p target storage from 7.91 to
  31.64 MiB. Only actually executing effects raise the shared budget. Low skips
  both. AO preserves direct/emissive light; contacts honor CastShadow. Hidden,
  offscreen and subpixel geometry remain limitations. Strong low-resolution AO
  shows coarse sample patterns; application motion review remains necessary.
- Genuine shadowed volumetric lighting was assessed separately and not adopted.
  It requires light/shadow injection, bounded volume/depth resources,
  reconstruction and stability work. No measured prototype justifies a cost or
  quality claim here. Analytic fog is not called volumetric. TAA/motion vectors,
  dynamic GI, point cube shadows and LUT-asset grading likewise remain explicit
  follow-ups. Existing bounded cascades/spotlight caching and FXAA are retained.

## Representative native projects and motion

LandscapeDetailed01 uses the same frozen approved Detailed palette and geometry
in both arms: 229,376 imported terrain triangles with authored connectivity hash
`171583dabbf02aa3203c8bfa5239716ec4a4561b8f6a33ed37a320e287473b01`.
Four cameras at 1024x640 cover valley, settlement, overlook and forest. Eight
configurations retain 1,920 measured capture calls, separate from the native cost
matrix. All eight disabled camera/sky pairs match exactly; all 212 input files
remain unchanged. Combined effects add depth haze and shadow separation;
authored Sky remains visible unless explicitly removed in memory.

The retained public presentation diagnostics provide these separate medians:

| Landscape arm | CPU extraction ms | Host record/submit ms | GPU completion/readback interval ms |
| --- | ---: | ---: | ---: |
| Frozen Off | 1.383 | 0.980 | 10.935 |
| Candidate Off | 1.337 | 1.037 | 11.819 |
| Candidate combined | 1.369 | 1.901 | 14.032 |
| Candidate Low | 1.195 | 1.034 | 11.198 |
| Candidate Ultra | 1.204 | 1.832 | 14.097 |

The completion/readback interval includes synchronization and copying; it is
not an isolated GPU render time. These are 240 capture calls per arm across
four cameras, not a controlled gameplay presentation loop.

Capture wall medians Off/combined/Low/Ultra are 46/47/32/47 ms, but include
readback, base64 and IPC and are **not gameplay frame times or FPS**. Do not infer
an isolated effect cost from them. Detailed native presentation diagnostics are
retained for every call. Editor images use AA Off. Visible foliage aliasing,
repeated rock patterns, hard imported material ranges and shadow-pattern
observations remain; no new Terrain blend or shadow defect is inferred from them.

The archive retains six native 24-frame moving-camera sequences plus 36 actual
Landscape gameplay frames. Static AO, silhouettes, masks and deformable vertex
updates also have independent exact-current-geometry/restoration controls.
The distant gameplay flag does not establish close cloth appearance. There is
no claim of universal thin-foliage temporal stability or TAA-quality reconstruction.

Groundwork startup arms both complete cleanly with seed 871904, nine Terrain
draws and 1,238 logical BlockGrid instances. `LogicalBlockGridHeld/Required` is
2/162, `LogicalBlockGridIncomplete` is 160, and camera Y differs by 0.3333. They demonstrate actual game
Terrain/BlockGrid/GUI and authored effects, without a matched-camera/geometry,
far-coverage, journey or release acceptance claim.

## Reproduction and review

Use the committed tools in `tools/rendering-foundation6` with an admitted worker
and fresh task-owned outputs. Keep the binary/shader closure, source manifest,
exact project, cameras, raw clocks and diagnostic fields with results. The native
benchmark uses current material validation; its rejected over-range emissive
setup and corrected rerun are retained. The capture wrapper's malformed semantic
field attempt and CMake regeneration's missing MSVC environment are likewise
retained alongside corrected execution.

The independent evidence audit recomputed every statistic from all 58 CSVs and
verified every archived native still, six parities, eight Landscape pairs,
native/cross-vendor identities and all 48 delivered files. See
[qualification](RenderingFoundation6Qualification.md),
[review](RenderingFoundation6Review.md) and
[integration handoff](RenderingFoundation6Integration.md).
