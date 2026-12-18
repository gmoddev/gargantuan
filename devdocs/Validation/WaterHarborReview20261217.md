---
status: current
owner: physics
last_verified: 2026-12-17
related_code:
  - assets/examples/water-harbor.luau
  - tests/WaterCapacity.hpp
  - tests/WaterSurfaceTests.cpp
  - tests/WaterSurfaceGpuTests.cpp
  - samples/WaterHarbor/BuildProject.py
related_adrs:
  - docs/adr/WaterSurface.md
---

# Water Harbor controls and capacity

This follows the [V1 validation](WaterSurface20261217.md) using the same
Windows Release configuration. [Water Harbor](../../samples/WaterHarbor/README.md)
is an offline example. Its panel, input bindings and temporary probes belong
to the script. Both buttons and semantic actions use one handler. The
simulation clock drives transitions. The hull remains under native physics.

## Reproduction on a build worker

Use the configured build directory and a fresh output directory per run.
The commands below assume a single-configuration Windows Release build.
The ordinary water tests run short capacity and control checks. The
additional options record longer measurements without adding their full
cost to CTest.

```powershell
cmake --build . --parallel 6 --target gargantuan_water_surface_tests gargantuan_water_surface_gpu_tests
ctest -C Release --parallel 2 --output-on-failure --no-tests=error -R '^gargantuan_(water_surface(_gpu)?|fluid_forces|renderer_publication|renderer_temporal_state|renderer_execution_component|surface_variation_gpu|packaged_shaders|packaging|player_graphics_overlay|gameplay_input|platform_input_boundary|player_runtime|input_action(_benchmark_smoke)?|gui_foundation(_benchmark_smoke)?|gas_package_input)$'
.\gargantuan_water_surface_tests.exe --fleet
.\gargantuan_water_surface_tests.exe --profile
.\gargantuan_water_surface_tests.exe --queries
.\gargantuan_water_surface_gpu_tests.exe Review --review
.\gargantuan_water_surface_gpu_tests.exe Endurance --endurance
```

## Controls

The test fires the connected buttons in the example. It interrupts a blend,
repeats a selection, hides and reopens the panel, checks the camera and
gauges and compares rounded readings to a current sample at the transformed
center of the upper hull face. At a held step the ripple switch preserves
height, normal and velocity. Removing the sea tears down the panel, probes
and input. The keyboard test exercises the input services separately.

For independent pointer coverage, a fresh EditorHost Play session sent
pointer presses and releases through `SendPlayInput` at 960 × 540. Captures
showed the selected state, low view, collapse and restore. An instrumented
copy of the player exposed button state for 11 pointer checks including
three completed blends. The unmodified distribution verified the view
switch and return via presented sky pixels. The distributed script has no
test observer. The packaged player passed validation, headless and graphical
startup. Extracted archives matched all 74 player and five project files.

## Physics and admission

The field contains eight disjoint 552 × 338 patches. Each has six wave
modes and a 256 × 128 grid. The sum is exactly 262,144 cells. Each patch
supports 16 separate boxes, each with eight column samples. Every step
checks all 128 bodies and 1,024 samples, the identity of each supporting
body, the completed step, finite freeboard and an upright hull. Contacts
are disabled. This workload excludes ship fittings, collisions and rendering.

After 120 warmup steps, 10,000 fixed 60 Hz steps on the Ryzen 9 5900X
took 327.6 µs at p50, 344.0 µs at p95 and 357.2 µs at p99. The maximum
was 517.1 µs. This times the complete `StepPhysics` call. Validation runs
outside that interval. Center clearance ranged from 0.275 to 0.704 world
units and the smallest vertical component of the hull up vector was 0.9927.
The separate 128-hull sampling and force benchmark measured 166.6 µs at
p50 and 190.2 µs at p99. These measurements overlap in scope.

One excess eligible hull produces one deferral. Widening the first patch
to 555 units exceeds the grid cap independently of overlap. The test
requires `GridLimit`, no applied water forces and no published water draw.
Restoring 552 recovers forces and rendering without rebuilding the world.

The endurance fixture measures a different load with the welded, moored
sailboat. Each run checks five deck points at every one of 108,000 steps.
The center estimate uses the hull origin plus 0.8 vertically. The panel
instead transforms the upper face center including pitch and roll.

| 30-minute simulation | Minimum center estimate | Lowest deck sample | Wet steps |
| --- | ---: | ---: | ---: |
| Harbor | 0.5033 | 0.4564 | 0 |
| Swell | 0.1952 | 0.0737 | 0 |
| Calm, Swell and Harbor in 20-second intervals | 0.2059 | 0.1353 | 0 |

## Renderer and image evidence

The GTX 1650 SUPER rendered eight strips totaling 528,384 submitted
vertices and 524,288 nondegenerate triangles. The eight draws include
degenerate row connectors in the vertex count. `Capacity.csv` records 300
captures at 2560 × 1440 after 30 warmups. Median host submission, synchronous
readback wait and CPU extraction times were 199.5, 2,998 and 6,000.5 µs.
The corresponding p99 values were 296, 4,391 and 6,719 µs. Each column
describes a stage of the capture path. These timings cannot establish
isolated GPU cost or interactive frame rate.

The standard raster check sampled 1,192 columns in each of six cases. The
maximum measured surface error was 0.013131 world units. The checks require
agreement between Luau and the native fluid provider at that step.

- `Poses.csv` records the hull transform, size, water step and time for
  each preset. The 18 PNGs pair follow, low and overhead cameras with
  ripples enabled and disabled. Each pair holds the same pose and time.
- `Motion.csv` compares 180 adjacent intervals in a fixed view at 60 Hz.
  Each of two bands samples 36,864 pixels per interval. The reference is
  the mean of the corresponding four display-space luma samples rendered
  at twice the width and height. The scale and signed-change differences
  measure consistency between resolutions. Real wave movement and
  resolution-dependent filtering also contribute.
- `Conditions.csv` compares all three presets at each of 36 fixed times,
  half a second apart. The overhead view covers open water. The central
  640 × 480 rectangle contains 80 tiles of 64 × 60 pixels. The population
  standard deviation of the tile means measures broad contrast, including
  bright glints. The median was 0.46 for Calm, 1.35 for Harbor and 13.51
  for Swell on a 0–255 luma scale. Contrast increased in preset order at
  28 of 36 times. This single lighting setup cannot establish ordinal
  perceptual quality or guarantee visibility in other scenes.

## Scope

The 18 focused tests passed. See the [original suite record](WaterSurface20261217.md#suite-coverage)
for the separate full-suite result and its unrelated sample limitation.
These fixtures preserve the [water contract](../CurrentArchitecture/WaterSurface.md).
They do not qualify arbitrary hulls, moving wakes, multiplayer, infinite
water, submerged optics or shoreline depth. The standard debug player
and this engine change use the original water material. Separate shader
experiments are outside this validation record.
