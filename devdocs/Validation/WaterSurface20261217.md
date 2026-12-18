---
status: current
owner: physics
last_verified: 2026-12-17
related_code:
  - tests/WaterSurfaceTests.cpp
  - tests/WaterSurfaceGpuTests.cpp
  - tests/RendererTemporalStateTests.cpp
  - tests/PackagingTests.cpp
  - assets/examples/water-harbor.luau
  - samples/WaterHarbor/BuildProject.py
related_adrs:
  - docs/adr/WaterSurface.md
---

# Water surface V1 validation

The [water contract](../CurrentArchitecture/WaterSurface.md) requires an
air point, an immersed point, native buoyancy and rendering to agree on the
same moving interface for the same simulation boundary. An opaque provider
and invalid authoring must fail explicitly. The [harbor](../../assets/examples/water-harbor.luau)
makes this visible. A script moves a marker. Native forces move the boat.

See the [follow-up measurements](WaterHarborReview20261217.md) for the
clickable panel, maximum fleet, grid recovery and matched camera captures.

## Reproduction

> Public documentation derivative. The measurements below cover the original
> Windows development build of Water V1. The implementation and test changes
> match this branch. The public checkout has a separate source history and
> was not independently benchmarked. Original document SHA-256 is
> `abeda3806396bcb5b960990aa471ba62ec2c190db34f3bc7215633f27615b4dd`.

Windows x64 worker, Ryzen 9 5900X, GTX 1650 SUPER, driver 32.0.15.9186.
MSVC 19.50, CMake 3.31.10, Ninja Release, six build jobs and two link slots.
The worker used the pinned vendor bundles, controlled shader compiler and
OpenSSL cache. Configure with `GARGANTUAN_WITH_LOCAL_SQLITE=ON` (SQLite
3.54.1) for the full project lifecycle suite. Tracy and GNS were off.
Generate classes before configuring.
Use a short writable temporary directory for the nested packaging fixtures.

Run on a build worker in the configured build directory. For a multi-config
generator, select Release and use the executable directory for that configuration.

```powershell
ctest -C Release --output-on-failure --no-tests=error -R '^gargantuan_(water_surface(_gpu)?|fluid_forces|renderer_publication|renderer_temporal_state|renderer_execution_component|surface_variation_gpu|packaged_shaders|packaging)$'
.\gargantuan_water_surface_tests.exe --profile
.\gargantuan_water_surface_tests.exe --queries
.\gargantuan_water_surface_gpu_tests.exe WaterFrames
.\gargantuan_water_surface_gpu_tests.exe WaterCapture --profile
.\gargantuan_water_surface_gpu_tests.exe WaterMovie --sequence
.\gargantuan_water_surface_gpu_tests.exe WaterControls --controls
.\gargantuan_water_surface_gpu_tests.exe WaterEndurance --endurance
```

The normal CTest path requires no capture directory. The optional GPU runs
emit raster comparisons and harbor stills. `--profile` also writes
`WaterCapture.csv`. `--sequence` writes `Harbor.rgb`, 450 tightly packed
RGB24 images at 1280 × 720 for 30 fps playback. Allocate 1,244,160,000 bytes
for that raw sequence. `--controls` sends the sample's real key events
through physical and semantic input and writes 900 frames in the same
format to `Conditions.rgb` (2,488,320,000 bytes). `--endurance` runs the
three long trials described below. Image recording and diagnostic readback
never feed a production water query.

## Correctness measurements

| Fixture | Result | Acceptance |
| --- | --- | --- |
| Analytic field, 17,500 point/time comparisons through one year | Maximum absolute height error 0.000001782, normal angle 0.00001654°, particle velocity 0.000008651, vertical rate 0.000009210 | Height ≤ 0.001, normal ≤ 0.25°, both velocities ≤ 0.01 |
| Triangles, 344,064 samples including high coordinates | Peak absolute vertical discrepancy 0.010355 | ≤ 0.02 world units |
| SDL front edge vs Luau and native queries, six captures × 1,192 columns | All heights in each query pair equal. Largest measured edge discrepancy 0.013131 | Every column present and peak ≤ 0.02 |
| Stationary 2 × 2 × 2 box at density ratio 0.7 | Draft 1.39999, expected 1.4 | Within 1% after 900 steps |
| Moving short box | Height ranged from −1.016 to 0.305. Predicted initial lift, current response and torque direction agreed | Bounded, observable response through 720 additional steps |
| Harbor, 900 steps at 60 Hz | Center freeboard estimate 0.528785–0.711035. Five deck probes, minimum clearance 0.505176, zero wet steps. All marker heights agreed | One native hull, eight samples per step, attached fittings, upright pose, positive center clearance, minimum deck clearance above −0.1 and fewer than 30 wet steps |

The [headless tests](../../tests/WaterSurfaceTests.cpp) cover legacy flat
coverage, two distinct levels, a dry gap, overlap, steepness and resource
limits, disabled membership, removal, identity, persistence, custom-provider
priority, authority denial, malformed batches, frozen results, stale time,
held snapshots, zero delta and catch-up. A rejected field applies no partial
batch of native forces.

The [GPU test](../../tests/WaterSurfaceGpuTests.cpp) compares the visible
silhouette against world samples on the near edge at Z = 3 using an
orthographic camera and a dry control. It checks still water, one and six
geometric components, both grid orientations, a quality change, repeated
presentation, incremental motion, pipeline reuse and removal. The measured
raster error includes pixel quantization. It applies to these views. The
separate grid test covers interpolation across the interior. A passing edge
test gives no pixel guarantee for arbitrary projections.

## Eight-station boat checks

A 24 × 4 × 2 level box centered 0.4 below mean occupies two complete
wavelengths of a 12-unit, 0.24-amplitude wave. Under a central crest,
the original four horizontal locations each see −0.24. The exact draft
equivalent of the lift is 1.40, the original cells produce 1.16 and the
opt-in columns produce 1.40. A separate first-step rigid-body check
confirms the balanced raft. A center-only reading would err in the
opposite direction.

For 25 headings and 32 phases at each wavelength, compare the upright lift
and both moments with the sinusoid integrated over the footprint. The
normalization is density × gravity × wave amplitude × footprint area,
multiplied by half-length for pitch or half-beam for roll. Values are RMS
residuals relative to those scales. There are 3,200 poses per layout.

| Wavelength | Lift, cells / columns | Pitch, cells / columns | Roll, cells / columns |
| ---: | ---: | ---: | ---: |
| 96 | 0.04855 / 0.00015 | 0.03666 / 0.00083 | 0.00598 / 0.000013 |
| 48 | 0.07443 / 0.00224 | 0.06075 / 0.00570 | 0.01188 / 0.00011 |
| 24 | 0.10645 / 0.02357 | 0.05323 / 0.02349 | 0.02259 / 0.00148 |
| 12 | 0.37143 / 0.04049 | 0.14626 / 0.05007 | 0.04292 / 0.01099 |

Tests for four prescribed heel conditions include two near neutral
stability. At 1° heel the original cells reversed the expected sign for
both borderline cases. At beam 2.22, draft 1.40 the columns recovered
−0.006599 units of righting arm per radian against −0.006598 analytically.
At beam 2.46, draft 0.80 they recovered +0.030471 against +0.030470.
These fixtures cut both side walls. Deck clipping, steep heel and waves
shorter than the station spacing still need separate qualification.

## Harbor endurance and live control

After the 900-step case, the standard GPU test sends P, 1, 3, V, 2, V and P
through the input services. It checks a smooth eight-second transition at
each step, both camera settings and the creation, tracking and removal of
the four gauges. The four script readings matched the native surface at
all 7,200 probe positions through 1,800 steps. The orange marker also
matched. The optional recording checks the published revision and step
against that same state on every captured frame.

The initial unmoored example drifted out of coverage after 18 simulated
minutes. With a compliant distance joint and initial density 1.12 the
first heavy-swell trial had 1,922 wet steps. Extending the mooring limit
from 12 to 22 left the result unchanged. With drag 1.5 or 4.5 alone,
1,390 or 2,161 steps were wet. The final sample uses density 1.35, drag
2.5 and an initial hull center 0.17 below the surface. These changes only
apply to this example. The heavy preset still uses 2.75 amplitude and
0.44 chop. The engine defaults and original test thresholds remain intact.

Each trial starts a new world and runs 108,000 steps at 60 Hz. A wet step
has at least one of the five deck probes below the queried height. Center
freeboard here is the hull center Y plus its half-height, less the local
surface height. Deck probes use the rotated world pose. Radius is the
horizontal distance from the launch point.

| Trial | Peak radius | Center freeboard | Lowest deck probe | Wet steps |
| --- | ---: | ---: | ---: | ---: |
| Harbor | 3.65106 | 0.503327–0.711035 | 0.456409 | 0 |
| Key 3 at launch | 6.41761 | 0.195176–0.802375 | 0.073733 | 0 |
| Repeat 1, 3, 2 every 20 seconds for 90 changes | 5.93891 | 0.205948–0.796568 | 0.135321 | 0 |

The sample remains a rectangular displacement model. These cases cover
one hull and specific waves. The five gauges cannot rule out water reaching
other parts of a vessel or establish seaworthiness.

## Measured costs

Ranges below cover three separate Release runs per workload.
The native workload places all positions in the last of eight bodies with
six geometric components each. It includes field preparation, box sample
construction, selection, water evaluation and force calculation. It excludes
the graph walk, Luau, force submission and the rigid solve. Each run warms up
500 steps and records 10,000 at each load.

| Layout | Boxes | Samples | Median | 95th percentile |
| --- | ---: | ---: | ---: | ---: |
| Cells | 1 | 8 | 2.8 µs | 3.0 µs |
| Cells | 32 | 256 | 40.1–40.2 µs | 42.2–43.5 µs |
| Cells | 128 | 1,024 | 158.0–160.9 µs | 164.5–171.5 µs |
| Columns | 1 | 8 | 2.8 µs | 2.9–3.0 µs |
| Columns | 32 | 256 | 41.8–42.2 µs | 44.0–45.5 µs |
| Columns | 128 | 1,024 | 166.2–168.5 µs | 172.2–179.2 µs |

The public API fixture uses one moving body with six components. It times
a protected Luau call, iteration, result construction and summing the
heights. It excludes position setup and the step advancing the world.
All three paths must return matching checksums. Each load discards 256
iterations and records 3,600. All entries are **p95 for all positions**
in microseconds. Detailed scalar calls and batches also return normal,
velocities, immersion and identity.

| Positions | Height calls | Detailed calls | One detailed batch |
| ---: | ---: | ---: | ---: |
| 1 | 0.8–0.9 | 2.1–2.2 | 2.7–2.8 |
| 8 | 5.4–5.5 | 15.0–15.4 | 11.4–11.7 |
| 32 | 21.5–22.8 | 59.5 | 38.8–39.5 |
| 128 | 85.9–91.3 | 215.9–223.6 | 185.0–190.3 |

For graphics, each pair captures the same published camera, lighting, boat
pose and time at 1920 × 1080. One copy retains water and the other clears
only the water field. Order alternates. Each run discards 100 pairs, then
measures 3,600 pairs covering 60 simulated seconds. Per pair subtract the dry
sum of submission and readback wait from the wet sum. Across three runs the
median was 0.468–0.478 ms, p95 1.156–1.163 ms and p99 1.482–1.497 ms.
These are **host timings** including driver, queue and fence costs. CPU image
extraction is separate. No GPU timestamp or whole-game frame budget follows
from these measurements.

The 640 × 640 harbor uses 297 × 242 cells, 143,748 nondegenerate triangles
and 144,716 submitted vertices in one draw. Generating a strip along the long
axis saves 286,528 vertex submissions against an unindexed list for this
patch. CPU queries retain the same geometric field.

## Distribution check

The [harbor project builder](../../samples/WaterHarbor/README.md) opened,
saved and reopened the native project through the editor host. The stored
script matched the example, including the column flag. The Release package
passed validation and both headless and graphical startup on the worker.
After ZIP extraction all 5 project files and 74 distribution files matched
their original SHA-256 digests. The extracted player passed package
validation again and started in a graphical window on the worker. The
interactive player follows the passive hull. The 15-second recording uses
a separate orbiting camera. The 30-second recording exercises the script
controls through the engine input services.

A separate Play check opened a fresh copy of the extracted project with
persistence disabled, sent the same keys through `SendPlayInput` and
captured five successive 960 × 540 native viewport frames. They showed
the initial harbor, a calm surface with gauges, the low view in heavy
swell, the restored following view and the gauges switched off. There
were zero error diagnostics. Stop returned to one saved Harbor script
with the temporary boat, probes and water absent from the edit graph.

## Suite coverage

All nine focused tests in the reproduction command passed. A full Release
run with SQLite enabled passed 255 of 256. The sole failure was
`gargantuan_reactive_creator_lifecycle`. Its Beacon Outpost fixture
accessed `Enabled` on a missing GUI template. A separate build of the
unmodified base reproduced the failure. A diagnostic test-only change
instantiated the sample's saved template and expected its three current
actions. With that correction the full suite passed 256 of 256. The
diagnostic change was reverted on the worker and is outside this water
change. The unmodified benchmark remains a known limitation of this run.

## Scope

These checks cover an ordinary resident world with bottomless disjoint
rectangles and short rigid boxes in relatively long waves. They establish no
general ship stability, terrain exclusion, swimming, persistent wakes,
underwater optics, infinite streaming, network phase or late-join behavior.
See [fluid forces](../CurrentArchitecture/FluidForcesFoundation.md) for
the existing force and torque ceilings and box approximation.
