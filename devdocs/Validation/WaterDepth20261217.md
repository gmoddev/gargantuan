---
status: current
owner: physics
last_verified: 2026-12-17
related_code:
  - tests/WaterDepthTests.cpp
  - tests/WaterSurfaceTests.cpp
  - tests/WaterSurfaceGpuTests.cpp
  - tests/terrain/SourceBindingTests.cpp
  - tests/terrain/TerrainFieldTests.cpp
  - samples/WaterHarbor/BuildProject.py
  - assets/examples/water-harbor.luau
related_adrs:
  - docs/adr/WaterSurface.md
---

# Finite water and terrain validation

The [water contract](../CurrentArchitecture/WaterSurface.md) supports one
exposed column per horizontal location. A terrain column requires four
classified neighbors. A missing neighbor is unavailable. A verified bed
at or above the current wave is dry. A height read works above and below a
wet interval. A boat uses only the submerged part of its hull.

These measurements extend the [original water tests](WaterSurface20261217.md).
The [earlier fleet](WaterHarborReview20261217.md) used noncolliding boxes
and cannot establish terrain grounding. The bank case below uses real
terrain contacts. Timing values describe one worker and these inputs.

## Reproduce on a build worker

This extends the Water Harbor controls and capacity change.
Windows x64, Ryzen 9 5900X, GTX 1650 SUPER, MSVC 19.50, CMake 3.31.10,
Ninja Release. Regenerate the schema, use the pinned dependencies and the
[original worker configuration](WaterSurface20261217.md#reproduction).
The full build used six jobs, a link pool of two and SQLite enabled.
Run in the build directory with a short writable temporary path.

```powershell
ctest -C Release --parallel 2 --output-on-failure --no-tests=error -R '^gargantuan_(water_depth|water_surface(_gpu)?|fluid_forces|sourcebindingtests|terrainfieldtests)$'
./gargantuan_water_depth_tests.exe --fleet
./gargantuan_water_depth_tests.exe --profile
./gargantuan_water_depth_tests.exe --capacity
./gargantuan_water_surface_tests.exe --profile
./gargantuan_water_surface_tests.exe --queries
./gargantuan_water_surface_gpu_tests.exe captures --depth
./gargantuan_water_surface_gpu_tests.exe captures --depth-profile
ctest -C Release --parallel 2 --timeout 300 --output-on-failure --no-tests=error
```

## Coverage and identity

- The Luau fixture uses mean Y 5, a four-unit fixed bed and a crest at
  Y 6. A point at Y 0 reads height 6, signed immersion 6 and column depth
  5. The bed and waterline are outside the strict immersion interval.
  A trough crossing a shallow bed is dry. The fixed orbital profile is
  checked at the surface, at the floor and below it.
- A restored project preserves the mode and values under a fresh world
  epoch. A serialized body with all eight new keys removed reopens
  unbounded with attenuation and wakes disabled. A structural baseline
  passes through encoding and replica application. An incremental update
  switches to Terrain while retaining the inactive fixed value. This
  checks property replication only. Phase and visual history stay local.
- For each of the dense palette and lossless column representations, a
  scalar scan of 33 × 33 columns through 71 vertical samples matches the
  bulk classifier. This exercises partial bricks, zero density, signed
  chunk seams and one-layer cavities. Additional fixtures exercise
  spacings 0.5, 1 and 2, field replacement, one-tile edits, retained old
  frames, an interrupted refresh and a coverage guard disappearing.
- The procedural source test reads `TerrainCoverage` before load, then
  bed Y 8 with depth 1. Paint leaves the water revision unchanged. An
  excavation below intact solid returns `UnsupportedColumn`. Eviction at
  unchanged logical revision returns `TerrainCoverage`. Reload restores
  the unsupported classification with an adjacent valid probe. No
  automatic residency request originates from a water query.
- An unavailable hull gets no partial lift and increments
  `UnavailableBodies`. A second nearby hull still receives support.
  A small render publication budget accepts unbounded water, denies an
  oversized retained bed and accepts it with sufficient space.

## Finite displacement and grounding

A 2 × 1.6 × 2 box spans a one-unit layer. Both layouts return volume 4,
lift 40 and horizontal drag −8. Moving the same box below the bed gives
zero volume. A second test compares seven rolls from zero to π against
128³ midpoint samples between a horizontal surface and a sloping plane
with normal proportional to (0.12, 1, −0.04).

| Layout | Largest relative volume error | Largest torque error, world units |
| --- | ---: | ---: |
| Eight clipped cells | 0.0233% | 0.00521 |
| Eight hull columns with the sideways prism transition | 0.5094% | 0.25755 |

The reference itself has discretization error. At 90° the reference
volume is 3.20013 and both layouts give 3.20000. Before the prism transition
the column error reached 8.34% in this fixture. Curved surfaces, partial
horizontal coverage, discontinuities and very short wavelengths remain
approximations.

The colliding case steps 128 separate 4 × 1 × 2 dynamic boxes, alternating
layouts, over a 2.5-unit basin and a 0.32-unit bank. It uses gravity 10,
drag 3, two wave trains with spread, terrain attenuation and vessel effects
enabled. Every step used all 1,024 samples with zero failures, deferrals
or unavailable bodies. After settling, every sixth step checked the center
Y minus half the nominal height against the local bed. A sampled center gap
cannot guarantee clearance of the entire swept hull.

| Metric | 3,600 steps at 60 Hz |
| --- | ---: |
| 16 grounded boxes, center gap | 0.00496–0.00499 |
| 112 floating boxes, minimum center gap | 1.62027 |
| Minimum Y component of local up | 0.998887 |
| Whole physics step, p50 / p95 / p99 | 1.009 / 1.054 / 1.073 ms |
| Slowest measured step | 1.474 ms |

The timer excludes the first 120 steps and the extra verification reads.
The fixtures do not establish behavior for ships colliding with each other,
full-size keels, storms, arbitrary masses or source-world vehicle admission.

## Tile budget and invalidation

At spacing 1 a centered 640 × 640 bed covers 21 × 21 padded tiles,
1,806,336 height bytes and 16,257,024 potential density visits. The
first synchronous capture took 4.72 ms. Among 10,000 unchanged resident
captures p95 was 0.1 µs, near the timer resolution. Across 256 single-edit
captures p50 / p95 / p99 were 51.1 / 55.8 / 76.5 µs. Each replaced one
tile. The timer starts after the terrain commit.

A separate 1022 × 1022 field at center (−0.5, 0, −0.5) and limit 30
reaches **both** ceilings. It reserves 1,024 tiles, 33,554,432 possible
visits and 4,194,304 bytes of heights. One more layer is denied before
scanning. Dropping half of coverage replaces no height payload. Restoring
it rebuilds exactly 512 tiles and recovers the original content stamp.

| Source layout | Terrain owned bytes | Cold | Guarded hit p95 | Half eviction | Half reload |
| --- | ---: | ---: | ---: | ---: | ---: |
| Uneven top over uniform ground | 36,249,600 | 10.94 ms | 0.137 ms | 0.131 ms | 5.60 ms |
| Nonuniform throughout | 138,289,152 | 21.09 ms | 0.131 ms | 0.128 ms | 10.55 ms |

The dense case exceeds the default 64 MiB terrain field allowance. Its
benchmark alone uses a 256 MiB source field. The water limits are identical.
Guarded hits use a trivial always-ready predicate over 1,000 captures.
A real residency provider has additional costs. Cold and half-reload times
are individual observations. A previous scalar implementation took 16.66
and 36.45 ms cold respectively. Checking sign transitions eight at a time
reduces the work without assuming continuous ground.

**A dense cold capture can exceed the 16.67 ms fixed-step interval.**
Preload large fields outside critical movement. Cache hits, edits and
reloads have different costs. The 4 MiB figure excludes directory entries,
version stacks, retained earlier publications, source terrain and GPU
memory. The renderer reserves tile payload even for missing slots.

## Cost at 128 hulls

These timings are separate from the colliding case. Each row measures
2,000 iterations after 200 warmups. It prepares one six-component body,
builds the 1,024 positions, samples them and computes the forces. The bed
is already available. The timer excludes contact solving, rendering and
script calls.

| Depth mode | Cells p50 / p95 | Columns p50 / p95 |
| --- | ---: | ---: |
| Unbounded | 167 / 173 µs | 175 / 180 µs |
| Fixed | 516 / 553 µs | 243 / 258 µs |
| Terrain | 573 / 601 µs | 289 / 324 µs |
| Terrain with attenuation | 902 / 946 µs | 611 / 644 µs |

The original eight-body, six-component profile gives a separate comparison.
For 10,000 iterations at 128 hulls the unbounded medians were 168.2 µs
for cells and 175.3 µs for columns. An isolated build of the pre-depth
evaluator, provider and force implementation with the same workload gave
157.9 and 164.7 µs. The new median is about 6.5% higher, roughly 10–11 µs
absolute. Reported checksums agreed. The comparison uses separate binaries
and is indicative. Neither path performs a bed scan or uploads a bed.

In the original open-water Luau fixture at 128 positions, median height-only
calls took 101.6 µs, individual detailed calls 227.8 µs and one detailed
batch 132.4 µs. These figures exclude guarded terrain checks. A batch
shares one capture across its positions.

## Rendering and trails

Six orthographic captures compare **472,824** pixel centers in total with
the CPU wet/dry decision, including a fixed trough, a calm island, an
overhang, a coverage gap, an attenuated crossing sea and a wake across
excluded regions. There were zero mismatches. The calm patch used two
triangles. Four initial uploads were followed by zero uploads on repeat
and one after an edit. Replaying the retained pre-edit publication restored
its original pixels. The original silhouette checks still peaked at
0.01314 world units or less across 1,192 columns per image.

A moving box leaves bounded foam which advects with the current and expires
after removal. Paused frames reuse the same history. Teleports break
the stroke. A stationary block has contact lighting without foam. With
simulation time held still, moving it shifted the center of the darkened
pixels from X 452 to X 823. Removing it eliminated that reflection. The
approximation covers up to four current opaque primitive boxes. It does
not reflect arbitrary scene meshes, rigging or sails.

The 1920 × 1080 synthetic graphics profile captures 150 frames per case,
omitting the first 30 from percentiles. The same scene and camera contain
four boxes. An immutable synthetic field exercises the maximum tile count.
The last two cases attach four contact IDs and 16 segments explicitly.
The last case replaces one central tile every frame.

| Render case | Triangles | Submit + wait p50 / p95 | Uploaded tiles over 150 frames |
| --- | ---: | ---: | ---: |
| Unbounded | 127,916 | 1.54 / 2.46 ms | 0 |
| Fixed | 127,916 | 1.39 / 2.14 ms | 0 |
| Terrain | 127,916 | 1.44 / 2.18 ms | 1,024 initially |
| Terrain with attenuation | 522,242 | 1.52 / 2.28 ms | 0 |
| Add contacts and wakes | 522,242 | 1.97 / 2.69 ms | 0 |
| Also edit one tile each frame | 522,242 | 2.12 / 3.06 ms | 150 |

These sums include host submission, driver scheduling and the synchronous
readback fence. They cannot establish GPU-only duration or frame rate.
The first full transfer used 8 MiB including row padding. Subsequent edits
used 8 KiB each. A packed 32 × 32 tile grid needs 4 MiB of R32F texture
data. Rectangular atlases can reserve padding in the last row. GPU driver
storage and temporary in-flight allocations are additional.

## Water Harbor trial

The [project builder](../../samples/WaterHarbor/README.md#editable-project-and-standalone-player)
saved the cove, reopened it and checked three terrain rays. The standalone
packager validated the original and extracted Release directories. The
extracted player ran headless and presented pixels. A pointer test on the
standalone window selected the low camera and returned to the first view.
The executable and both compiled water shaders matched the build outputs.
Fourteen 960 × 540 viewport captures exercised the saved project in play
mode, including the three depth targets, both extra views, a hidden panel,
wake toggling and all sea presets. Selected-button colors were checked in
each visible view.

A switch from open swell to a four-unit bed initially put the center of
the top hull face 1.052 units underwater. Fixed-depth dispersion changes
the phase at a given simulation time. The panel now reduces both amplitudes
to zero in two seconds, changes dispersion and restores the selected sea
over two seconds. Native assignments continue to take effect immediately.
The GPU test exercises cancellation and repeated input. Both directions of
the fixed-depth switch in swell stay within 0.12 units between consecutive
60 Hz samples at (−3, 0, 2). The transition preserves the native hull pose
and leaves weather interpolation on its own clock.

A temporary monitor on an unsaved copy of the project drove the existing
controls. The twelve ten-second phases were, in order, Terrain/Harbor,
Terrain/Swell, Fixed/Swell, Unbounded/Swell, Fixed/Calm, Terrain/Calm,
Unbounded/Harbor, Terrain/Swell, Terrain/Harbor, Fixed/Harbor,
Unbounded/Calm and Terrain/Calm. Each phase requested a nudge at two
and seven seconds. The observer ignored duplicate callbacks at an
unchanged step and checked the selected mode at each phase end.

| Observation | Result |
| --- | ---: |
| Simulation steps through the final boundary | 7,200 |
| Six keel probes at each step from 1 through 7,199 | 43,194 |
| Skipped steps, failed mode changes, missed force batches | 0 |
| Unavailable readings or keel points below a known bed | 0 |
| Smallest measured gap where there was a bed | 2.161 |
| Center freeboard range | 0.292–0.978 |
| Smallest upright Y component | 0.982 |
| Peak speed | 6.52 |
| Largest marker height change in one step | 0.033 |

The moored demonstration hull has collision disabled. The independent
bank fixture above supplies the grounding evidence. The debug probes sample
clearance. They apply no forces.

## Calm and Harbor texture continuity

The former vertex shader chose the first active wave direction and fell
back to +X for a flat plane. At the exact start or end of Calm the fine
ripple field rotated by 20°. A chop-only sea also inherited the chop angle.
The fragment stage now uses the published primary heading at every amplitude.
The existing detail uniform has room for the two axis components. Its size
stays at 848 bytes. The simulation clock, phase, wave count and two-triangle
calm surface are unchanged.

Run `gargantuan_water_surface_gpu_tests.exe captures --review` on the build
worker. The panel test settles Calm, triggers Harbor, completes the blend
and selects Calm again. It checks the first moving step on departure and
the last moving step before settling. At each endpoint, keep the camera,
pose, clock and lighting fixed. Capture the actual near-zero amplitudes,
chop alone and a completely flat surface. Restore the original values
and require an identical replay. A control rotates only the primary
heading from 20° to 0° while flat so a missing ripple effect fails the test.

The measured rectangle contains reflected sky to the right of the sail.
It spans [832,1216) × [259,432) in the 1280 × 720 RGB8 readback. Values
below are mean absolute changes per channel in 8-bit levels relative to
the paired flat frame. The previous renderer was tested with the same
added measurement before applying the change.

| Transition | Old moving | New moving | New chop only | New rotation control |
| --- | ---: | ---: | ---: | ---: |
| Depart Calm, step 5,938 | 2.67004 | 0.00048 | 0.00096 | 2.66986 |
| Return to Calm, step 6,896 | 2.42493 | 0.00094 | 0.00052 | 2.42474 |

Of 66,432 pixels, the count with a change of at least three in any
channel fell from 41,122 and 37,192 respectively to zero in both pairs.
The largest observed change in the rectangle was one. A whole-frame
comparison still includes silhouette pixels at the hull and distant
shore, where even tiny physical displacements can change visibility.
These comparisons isolate the switch. Real-time playback also includes
wave travel, camera motion and drift.

A separate live play session on the saved project captured 590 consecutive
viewport images at 960 × 540. The camera stayed in follow mode, depth was
Unbounded and ripples stayed on. The pointer selected Harbor at 1.11 seconds
and Calm at 10.09 seconds. Within 0.2 seconds of either zero-amplitude
endpoint, the mean absolute channel change between successive frames
stayed below 0.20 in each of three patches. The rectangles were
[30,155) × [308,407), [590,642) × [280,417) and [72,604) × [476,522).
These timings refer to captured images. Capture overhead and the live
camera make this a visual check only.

The panel separately fades the shallow depth range and shore foam when
easing the waves down for a fixed-bed change. Tests check intermediate
values, cancellation, zero contribution at the handoff and restoration.
A normal weather blend leaves both settings untouched.

## Suite coverage

All six focused tests passed. The full Windows Release suite passed 256 of
257 tests. The sole failure, `gargantuan_reactive_creator_lifecycle`, read
`Enabled` on a missing Beacon Outpost GUI template. An isolated build of the
original engine produced the same error. See the
[baseline result](WaterSurface20261217.md#suite-coverage).
