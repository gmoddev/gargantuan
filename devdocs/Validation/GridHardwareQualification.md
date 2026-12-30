---
status: validation
owner: engine-tests
date: 2026-12-29
source_base: 5f7add777d4df6977c27286aec8498e81d92860e
---

# PixelGrid, BlockGrid and mixed mining on two physical GPUs

**The first thing to improve is the cost of replacing dirty mesh pages.**
In the 4K test with one board and one quarry, mining across a four-page
junction moved 6.15 MB per mixed edit. The same brush inside a page
moved 1.56 MB with the visual policy on. Changing resolution had little
effect on those peaks. In contrast, panning over hundreds of independent
pairs made the graphics commands themselves expensive.

The GTX benefited from the opt-in policy during mixed edits. On the RX
it made interior edits cheaper but increased the cost of a junction edit
at 64 cells per side. On both hosts it avoided the steep increase in cost
as a single grid grew past 64. Keep it opt-in. Neither 120 fps during
arbitrary mining nor a universal 60 fps limit is supported by these tests.

This report extends [the workshop and peer evidence](PixelGridWorkshop.md).
It covers a fenced offscreen renderer, a separate gameplay check and separate
three-peer trials. No graphics defaults, gameplay code, serialization,
replication, collision or production ownership changed.

## Hardware and acceptance

The same worker-built Windows x64 Release package ran on both hosts.
The test checks the SDL adapter name, then obtains the Vulkan physical
device from the command buffer's renderer. [HardwareDevice](../../tests/blockgrid/hardware/HardwareDevice.hpp)
requires a discrete device, a matching DXGI adapter LUID, vendor and device
IDs, dedicated memory and a non-software adapter. The viewport checks
identify both capture adapters by name. Software Vulkan results are excluded.

| Host | Windows build | Driver | Vulkan vendor and device, decimal | Clock |
| --- | ---: | --- | --- | --- |
| Ryzen 9 5900X, GTX 1650 SUPER | 26200 | 32.0.15.9186 | 4318 / 8583 | 64 valid bits, 1 ns per tick |
| Ryzen 9 7950X3D, RX 7900 XT | 26300 | 32.0.32031.5009 | 4098 / 29772 | 64 valid bits, 10 ns per tick |

Engine base `5f7add777`, observer correction `2a3e5d359`, native probe
`896b2e25d`. The final [trace plans](../../tests/blockgrid/hardware/TracePlans.py)
are at `aa36a5e93`. The package SHA-256 was
`2a57d5b4e0e8de6875cedb29604b12251b17318f4567c081aaa004104f58b731`.
The shared file manifest SHA-256 was
`5c7390ee3cc808923929a0f8b0c1071437b7e31e6a8464acc14778ff59ae0dd5`.

The common set had 286 runs per card. Each card completed 91 ordinary
settings three times, 10 longer tests once and three readback sequences.
That is 115,840 measured frames per host. The Radeon then completed
18 larger settings three times and nine longer runs, including three
timestamp controls. Across all groups,
**635 complete runs** gave **260,480 measured frames**, excluding
80,512 warm frames and the initial draws. Of the measured frames,
8,704 are controls with timed-frame stamps disabled.

All 286 paired labels matched. For every frame, including warmup, the
comparison checked the frame index, camera distance, signed edit count,
render-pass, draw and triangle counts, depth and variant work, uploaded
bytes, resynchronization, seam selection and visible lights. The six
readbacks at each resolution matched across devices. Timing and
memory were measured independently.

Two 1440p RX attempts stopped because a Windows GPU counter query
failed. Both were retained separately and repeated from the unfinished
row in a new directory. The supervisor permits a single resample of
an invalid rate counter. Earlier preflight runs also stopped twice on
ambiguous competing GPU activity. System copy traffic rose during
uploads. Its ownership cannot be established from the counter alone.
The supervisor records it separately, gates it before starting and
continues to gate other processes throughout. Preflight results do not
enter any reported percentile. No qualifying run lost the device.

## Moving and editing one pair

The board has a 64 × 64 face. The quarry has the same face and eight
layers. Every eighth frame removes or restores an 8 × 8 patch. The mixed
workload changes 128 cells across two owners. Three trials of 384 frames
give 1,152 frames per row. Percentiles and lows are medians of the three
run statistics. Miss counts pool the three runs. An arrow goes from
**policy off to on**. The policy enables page-based tint rendering as well
as distant variants, so this comparison changes more than distance selection.

| GPU | Mixed burst | Wall p95 ms | GPU p95 ms | CPU-side p95 ms | 1% low fps | Frames over 16.67 ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | 1080p | 15.32 → 10.78 | 0.43 → 0.46 | 14.87 → 10.77 | 61.0 → 82.5 | 3 → 0 |
| GTX | 1440p | 15.42 → 10.85 | 0.70 → 0.71 | 14.75 → 10.85 | 60.0 → 86.4 | 7 → 0 |
| GTX | 4K | 16.27 → 10.89 | 1.32 → 1.19 | 15.13 → 10.89 | 56.1 → 83.2 | 50 → 0 |
| RX | 1080p | 14.94 → 16.36 | 0.10 → 0.11 | 14.94 → 16.35 | 64.8 → 57.3 | 0 → 44 |
| RX | 1440p | 15.31 → 16.55 | 0.15 → 0.15 | 15.31 → 16.55 | 62.7 → 55.0 | 5 → 51 |
| RX | 4K | 15.20 → 16.28 | 0.30 → 0.29 | 15.18 → 16.27 | 61.4 → 55.2 | 2 → 42 |

At 4K the GTX p99 went from 17.49 to 11.80 ms and the RX from 15.99
to 17.92 ms. In separate 3,072-frame continuous trials the GTX went
from 16.00 to 9.99 ms p95 with 71 to zero misses at 60. The RX went
from 14.91 to 15.60 ms with 15 to 88 misses. The longest frame with
the policy on was 12.69 ms on the GTX and 27.21 ms on the RX.
The 4K median with the policy on was only 1.11 ms on GTX and 0.39 ms
on RX in the three standard runs. Both medians hide the edit spikes.

### Where an edit spends time

The following medians use only the relevant edited frames of the 4K mixed
traces. Each median is calculated separately. Transfer includes the earlier
mesh copy submission. Submit is the later graphics submission. Both
include host work and possible driver waits. The GPU interval excludes
the earlier copy command.

| Host | Policy and location | Upload bytes | Wall ms | Publish ms | Transfer ms | Submit ms | GPU ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Off, junction | 6,119,168 | 16.21 | 11.29 | 2.68 | 0.55 | 1.03 |
| GTX | On, interior | 1,556,032 | 4.77 | 2.30 | 1.06 | 0.46 | 0.85 |
| GTX | On, junction | 6,146,720 | 11.29 | 5.64 | 3.38 | 1.68 | 0.90 |
| RX | Off, junction | 6,119,168 | 15.19 | 10.63 | 3.23 | 0.72 | 0.21 |
| RX | On, interior | 1,556,032 | 5.65 | 2.12 | 2.17 | 1.14 | 0.21 |
| RX | On, junction | 6,146,720 | 16.81 | 5.10 | 6.46 | 4.85 | 0.21 |

The edit gateway itself took 0.05–0.07 ms at the median for those junctions.
With the policy off, an interior edit moved the same bytes as a junction.
With it on, the RX saved 5.53 ms in median publication at a junction but
spent more in mesh transfer and graphics submission. This supports profiling
resource creation and submission. It cannot distinguish driver scheduling,
transfer execution and queue backpressure inside those calls.

The 1080p location controls put every edit in one class while keeping
the camera path unchanged. At sides 64, 96 and 128 the interior and
junction frame p95 values were 4.10/11.16, 4.02/10.86 and 3.73/10.77 ms
on the GTX and 5.75/17.12, 5.70/16.39 and 5.19/16.82 ms on the RX.
These isolate the alignment effect from increasing grid area.

### Increasing a single grid

The first sampled 1080p mixed burst to miss a repeatable 120 fps p95
was side 48 with the policy off on both hosts. With it on, the first
miss was side 64 on GTX and 48 on RX. At 60 fps both hosts first
missed at side 80 with the policy off. With it on, GTX passed through
192 and RX missed one repeat at 64 and one at 192. Intermediate RX
sizes passed p95 but still had slow frames. The response is not monotonic.

| Side | Occupied cells | GTX p95 ms off → on | RX p95 ms off → on |
| ---: | ---: | ---: | ---: |
| 16 | 2,304 | 1.28 → 1.56 | 2.11 → 3.34 |
| 32 | 9,216 | 4.34 → 4.18 | 4.81 → 5.79 |
| 48 | 20,736 | 8.79 → 7.03 | 8.84 → 12.46 |
| 64 | 36,864 | 15.32 → 10.78 | 14.94 → 16.36 |
| 80 | 57,600 | 25.94 → 10.55 | 26.10 → 15.84 |
| 96 | 82,944 | 34.52 → 10.68 | 35.18 → 16.04 |
| 128 | 147,456 | untested → 10.21 | untested → 16.16 |
| 160 | 230,400 | untested → 10.01 | untested → 15.60 |
| 192 | 331,776 | untested → 10.91 | untested → 16.32 |

Sides 16 and 32 have no internal 32-cell junction. The large-size extension
used only the page path once the whole-mesh path had exceeded both budgets.

## Motion, distance and separate owners

| Scene at 4K | GTX motion p95 ms | GTX editing p95 ms | RX motion p95 ms | RX editing p95 ms |
| --- | ---: | ---: | ---: | ---: |
| PixelGrid | 1.20 → 1.05 | 5.40 → 5.50 | 0.42 → 0.44 | 4.72 → 8.20 |
| BlockGrid | 1.23 → 1.24 | 11.31 → 7.22 | 0.50 → 0.37 | 10.45 → 9.55 |
| Both | 1.34 → 1.45 | 16.27 → 10.89 | 0.44 → 0.50 | 15.20 → 16.28 |

At 64 cells per side, moving away from a mixed pair reduced drawn camera
triangles from 37,376 to 704. The two owners contributed 16,896 → 320
and 20,480 → 384 respectively. The renderer recorded ten draws in the
distant view with paging and four without. The repeated 128-frame motion
went from zero through two, four and eight variant draws on the way out
and five, three, two and zero on the way back. Selection is per page.
The camera Z coordinate alone does not specify each page's distance.
Across the 1,152 standard 4K motion frames with paging there were 63
changes in variant draw count per device. None took over 8.33 ms.
In the corresponding burst runs, all 72 junction frames per device
missed 120 fps. The 42 RX misses at 60 fps were all junction edits.
No interior or movement-only frames missed either budget. The slowest
extended RX frame was restoration at frame 520, with 5.78 ms publication,
12.76 ms transfer, 6.54 ms graphics submission and a 0.29 ms graphics
timestamp interval.

At a **fixed distant** 4K view of the 128-side mixed pair, camera triangles
went from 140,288 to 2,432, with draws from 4 to 34. GTX GPU p95 fell
from 1.14 to 0.90 ms and wall p95 from 1.37 to 1.09 ms. RX GPU p95
fell from 0.23 to 0.17 ms while wall p95 moved from 0.49 to 0.53 ms.
The decrease in geometry alone overstates the frame-time benefit.

At **8 × 8 independent pairs** and 4K, only the center pair receives edits.
GTX mixed burst p95 fell from 20.77 to 12.87 ms and misses at 60 from
96 to 2 in 768 frames. RX fell from 16.61 to 14.77 ms with 30 to zero
misses. In motion alone the same toggles cost 5.73 → 6.08 ms on GTX and
1.92 → 2.08 ms on RX. In the distant part of that path, median camera
triangles fell from 2,391,936 to 1,218,560. The
[bounded visual preparation](../../src/render/BlockGridPublication.cpp)
and distance selection can leave many fine meshes. This test does not
attribute the residual count to any single limit.

### Timestamp controls

At 4K with the policy on, a second run series alternated stamps and the
same instrumented build with timed-frame queries disabled. Mixed burst wall
p95 was 11.13 vs 11.04 ms on GTX and 16.61 vs 16.33 ms on RX. The RX
ranges overlapped at 16.50–16.82 and 16.01–16.63 ms. Motion p95 was
1.34 vs 1.45 ms on GTX and 0.49 vs 0.43 ms on RX. The stamp overhead
does not explain the edit spikes. Near-threshold differences and small
changes in sub-millisecond motion are uncertain. The disabled mode still
uses the same binary, initial identity check and completion fence.

## 4K walls and practical limits

Each panel is one 64 × 64 board plus one 64 × 64 × 8 quarry. A side of
8 means **64 independent pairs**, with one shared camera. The close pan
uses a distance of 0.765 spans, LOD off and no edits. The additional
24-point-light configuration checks that all lights reach the renderer
with no dropped tile indices. The field of view, light range limits,
occlusion and culling make these specific scene limits. Each short trial
measures 256 frames after warmup.

The table shows the last passing side followed by the first sampled side
where at least one of three p95 values exceeded the budget. Parentheses
give medians in ms. This is a threshold for **frame service time**.
It does not guarantee smooth display.

| GPU | Point lights | 120 fps, 8.33 ms | 60 fps, 16.67 ms |
| --- | ---: | --- | --- |
| GTX | 0 | 9 (7.65) → 10 (8.72) | 16 (16.42) → 17 (18.12) |
| GTX | 24 | 1 (7.58) → 2 (8.35) | 6 (15.74) → 7 (18.56) |
| RX | 0 | 18 (8.09) → 19 (8.85) | Passed through 23 (13.89), next size untested |
| RX | 24 | 15 (7.78) → 16 (8.95) | 22 (15.88) → 23 (17.01) |

Only one of three GTX trials met 120 fps p95 at side 2 with 24 lights.
At side 17 without point lights, the GTX drew up to 10,166,272 camera
triangles and 546 draws from 10,653,696 occupied cells. The GPU interval
was 16.92 ms p95. At side 8 with 24 lights it reached 21.29 ms p95
for at most 2,392,064 triangles and 130 draws.

The RX at side 23 drew up to 18,523,648 camera triangles and 991 draws
from 19,501,056 occupied cells. Adding 24 lights raised GPU p95 from
11.01 to 14.10 ms. CPU-side p95 moved from 2.89 to 2.91 ms. The
number of frames over 16.67 ms went from 3 to 118 out of 768. The
fenced wall p95 range with lights was 17.00–17.66 ms. Its 1% low
was 43.4 fps.

### Continuous checks near the thresholds

One longer trial per setting tested whether the short-run limit left room
for slow frames. These are seconds-long windows. They establish neither
thermal equilibrium nor multi-hour stability. The two miss columns count
individual frames.

| GPU | Side | Lights | Frames | Wall p95 ms | GPU p95 ms | 1% low fps | Over 8.33 ms | Over 16.67 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | 9 | 0 | 2,048 | 7.70 | 7.35 | 124.1 | 2 | 0 |
| GTX | 15 | 0 | 1,152 | 15.17 | 14.36 | 62.2 | 1,152 | 0 |
| GTX | 16 | 0 | 1,152 | 16.62 | 15.70 | 57.1 | 1,152 | 47 |
| GTX | 2 | 24 | 2,048 | 8.54 | 8.22 | 112.6 | 303 | 0 |
| GTX | 6 | 24 | 1,280 | 16.05 | 15.64 | 61.0 | 1,280 | 1 |
| RX | 14 | 0 | 1,280 | 4.87 | 3.96 | 140.5 | 5 | 0 |
| RX | 17 | 0 | 1,536 | 7.15 | 5.83 | 112.6 | 5 | 0 |
| RX | 18 | 0 | 1,536 | 8.02 | 6.59 | 90.5 | 22 | 0 |
| RX | 8 | 24 | 4,096 | 3.09 | 2.73 | 122.0 | 2 | 0 |
| RX | 15 | 24 | 1,792 | 8.03 | 6.81 | 79.6 | 31 | 0 |
| RX | 18 | 24 | 1,152 | 11.23 | 9.50 | 64.0 | 1,152 | 0 |
| RX | 22 | 24 | 768 | 16.23 | 13.37 | 46.6 | 768 | 35 |

At 22 × 22 lit pairs the slowest RX frame took 25.80 ms, including
23.07 ms inside the graphics query. Unlike the restoration spike with one
board and one quarry, this slow frame spent most of its time executing or
waiting inside the graphics interval. The slowest 128-frame cycle had a
19.69 ms p95 even though the full run passed at 16.23 ms.

Replaying the same RX holds without timed queries gave p95 values of
7.81, 8.31 and 15.92 ms for 15 lit, 18 unlit and 22 lit pairs per side.
The corresponding 1% lows were 78.8, 106.4 and 48.2 fps. At 22 lit
pairs per side, 25 of 768 frames still exceeded 16.67 ms. All 15
stamped versus unstamped control pairs across the study matched frame
geometry, uploads, camera distance and edits. The spikes persist without
timed queries. Their driver or hardware cause remains undetermined.

If both p95 and the 1% low must meet 60 fps, start with at most 15 × 15
unlit or 6 × 6 lit on the GTX for this camera. The RX held that bar at
18 × 18 lit. At 120 fps, 9 × 9 unlit on GTX and 14 × 14 unlit or
8 × 8 lit on RX passed both metrics in the longer check and the three
short runs. Treat these as margins for this scene.
They still allow isolated missed frames, and a real game needs time for
other systems. The RX unlit 60 fps p95 boundary remains unmeasured.

### Memory and temperature

| GPU | Activity peak | Edge | Hotspot | Memory temperature | Adapter used MiB | Process local MiB | Process non-local MiB | Minimum free host MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | 98% | 60 °C | — | — | 3,095 | 1,941 | 1,706 | 14,275 |
| RX | 100% | 58 °C | 79 °C | 74 °C | 6,106 | 3,406 | 3,094 | 9,720 |

Each column is an independent extreme. Non-local allocations are distinct
from local video memory. The GTX sensor path exposed one temperature and
a 98.76 W power peak. The RX did not provide comparable power in this
capture. Density stopped after the measured lit limits. On GTX, another
step approached the whole-card VRAM guard. The RX host was down to about 1.5 GiB above the free RAM guard
with substantial dedicated VRAM remaining. Neither card was driven to
allocation failure. The CPU, operating system and driver differ across
hosts. Use within-host changes for comparisons.

## What changed on screen

[GridVisual](../../tests/blockgrid/hardware/GridVisual.hpp) captures a
32-side mixed pair at approach, far, board cut, both cut, restored and
return. Each capture replays the same publication through an independent
fine-only viewport with the variant bindings removed. Every RGB channel
matched that control in all 36 captures across both devices and three
resolutions. The 18 cross-device image pairs also had equal SHA-256
digests. Both cuts changed the image, restoration matched the original
far view and returning matched the initial near view. A flat hole showed
the background. A quarry hole exposed the contrasting next layer. These
checks apply to the frontal tint fixture. The dense, lit and moving traces
check commands and geometry without a full pixel comparison.

The original uninstrumented worker checks also passed the six mixed
viewport states and the single-board erase (56 pixels changed, zero
restoration residual). The first [Workshop play test](../../tests/blockgrid/GridWorkshopPlay.py)
timed out waiting for stage two despite the tool reporting damage.
A diagnostic run found the observer had locked row 3 during the fall.
After landing it aimed at row 2, with zero wear on the original cell and
one on the new target. The meter changed as expected. The test now waits
for `Actor.Grounded` before remembering the first ray target. Delays,
assertions and the game rules are unchanged.

On the GTX worker the corrected 960 × 540 viewport test passed three of
three saved and reopened projects. Each sequence damaged stone, broke
it, placed brick, broke it, replaced a block, broke it and applied another
hit. The brick check went from 0/100 to 100/100 pixels. Five focused
CTest entries passed in two groups, covering PixelGrid, mixed LOD, the
workshop and both session tests. The RX traces use the prebuilt native
edit gateway. Full Luau and EditorHost play was exercised on the worker.

## Network control

[MixedGridSessionTests](../../tests/blockgrid/MixedGridSessionTests.cpp)
ran separately on the Windows worker. The heavy board and volume were
already resident. A walking client and two peers used simulated 1 ms
latency, 16 ms transport advances and 60 Hz pacing. Peer 2 polled every
fourth sample. The game session capped reliable messages and each tick
at 24 KiB and 16 messages per tick. Each of three repeats sampled 120
frames per pattern. Single edits occurred every 12 ticks. Bursts edited
on two successive ticks in each group of 12.

| Pattern | Active p95 ms | Server step p95 ms | First client publish p95 ms | Grid bytes | Visible markers / possible | Slowest peer catch-up ticks | Longest motion callback gap ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Walking only | 0.89 | 0.26 | 0.33 | 3,294 | — | — | 80.85 |
| Single | 2.34 | 0.33 | 0.98 | 269,366 | 60 / 60 | 8 | 80.83 |
| Burst | 3.00 | 0.36 | 0.97 | 246,101 | 84 / 120 | 11 | 79.88 |

The first five numeric columns use medians, the last two use maxima.
Every peer reached the final public bytes for both owners. No sampled
frame lost either grid in any of the nine trials. The active frame maximum
was 3.89 ms. Burst catch-up p95 by peer was 7, 7 and 11 ticks at worst.
The longest observed burst marker delay was 193.56 ms. Superseded
intermediate states explain the difference between direct observations
and catch-up to an equal or newer revision. Delivered grid bytes need
not scale with input count. These are headless controls. They cannot
establish the cause of a live stall or replace the
[separate socket measurements](PixelGridWorkshop.md#what-the-slowest-peer-received).

On the worker, run `gargantuan_mixed_grid_session_tests --profile mixed heavy burst walk`
from the build folder after building both session targets. Substitute
`idle` and `single`, logging each repetition separately and reversing the
order on the middle trial. The [summary tool](../../tests/blockgrid/SummarizeGridSessions.py)
accepts each log as an argument. The Windows configuration did not
exercise GameNetworkingSockets.

## Next measurements

1. Trace one interior and one junction edit through
   [dirty-page replacement](../../src/render/BlockGridPublication.cpp),
   [mesh upload](../../src/render/MeshProvider.cpp) and the final
   [draw submission](../../src/render/Renderer.cpp). Separate buffer
   creation, staging, copy command execution and driver waits. Compare
   bounded transfer reuse or grouped uploads with the same brush. Require
   both cards to retain exact restoration, page boundary coverage, collision
   and authoritative edit results. Compare misses and 1% lows as well as p95.
2. Profile real presented gameplay with timestamps for input, camera,
   focus, receipt, acknowledgement age and frame presentation. Reproduce
   default-rate socket gaps independently. Preserve withdrawal on revocation.
3. Test textured and high-entropy worlds at oblique angles. Measure how
   many fine pages remain as the camera reverses. Evaluate draw batching
   and light coverage separately before changing a visual policy.

## Reproduce on a qualification host

Use a disposable Windows x64 build tree and a prepared Engine checkout with
its pinned submodules, generated sources, MSVC toolchain, CMake, Ninja and
glslc. Follow the repository's remote build policy. These tests
used MSVC 14.51.36231, CMake 3.31.10, Ninja 1.13.2 and a Release configuration.
Run these commands **only on the build worker** in a Visual Studio x64 native
tools shell. Set `B` to the isolated build directory and `GLSLC` to the worker's
existing glslc executable.

```bat
cmake -S . -B "%B%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON ^
  -DGARGANTUAN_TRACY=OFF -DGARGANTUAN_WITH_LOCAL_SQLITE=OFF ^
  -DGARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE=ON ^
  -DGARGANTUAN_GRID_HARDWARE_PROFILE=ON "-DGARGANTUAN_GLSLC_EXECUTABLE=%GLSLC%"
cmake --build "%B%" --parallel 3 --target gargantuan_grid_hardware_tests
python -B tests/blockgrid/hardware/PackHardware.py "%B%" Hardware.zip
```

[Profile.cmake](../../tests/blockgrid/hardware/Profile.cmake) requires the
reviewed SDL source hash after line-ending normalization. It instruments
a build-directory copy of the Vulkan translation unit for **that build's
shared SDL**. Keep the entire profile build separate from any packaging,
installation, baseline or shipping build. The ordinary configuration
does not include the hook or register GPU stress in CTest.

Transfer the same zip to both test hosts. Check its SHA-256, extract into
a new empty `Kit` directory and keep the original paths. The runner verifies
the executable, DLL and 33 SPIR-V files against their manifest. Use a new
results folder per device and a distinct folder for interrupted runs.
The commands below are interpreted Python driving a prebuilt executable.
No shader compiler or SDK is needed on the measurement desktop.
The Windows runner uses Python 3, the installed GPU driver libraries,
standard Windows counters and the hardware-specific checks in
[HardwareGuard](../../tests/blockgrid/hardware/HardwareGuard.py).

```powershell
$Tools = 'tests/blockgrid/hardware'
python -B "$Tools/TracePlans.py" Plans
python -B "$Tools/RunHardware.py" Nvidia Kit NvidiaRuns Plans/Visual.json
python -B "$Tools/RunHardware.py" Nvidia Kit NvidiaRuns Plans/Core1920R1.json
python -B "$Tools/RunHardware.py" Amd Kit RadeonRuns Plans/Visual.json
python -B "$Tools/RunHardware.py" Amd Kit RadeonRuns Plans/Core1920R1.json
python -B "$Tools/AnalyzeHardware.py" Trials.csv NvidiaRuns RadeonRuns
```

Generate the additional high-memory groups in a fresh folder with
`TracePlans.py PlansFull --radeon-walls`. Only run the `Radeon*` groups on the
qualified RX host after the common sweep. Leave out any arm that cannot
fit the host's current headroom. Each child has a 45 second ceiling.
The supervisor requests a stop and allows up to two seconds for exit.

Use each device command on the corresponding host. The commands above
show the opening groups only. Collect the result
trees together before analysis. The desktop default requires a quiet
console. This campaign used `--attended` on the Radeon only after explicit
permission to tolerate ordinary input. This leaves full-screen 3D detection,
per-process competing GPU activity, temperature, memory and deadline checks
in force. Windows kernel copy traffic is sampled separately because uploads
can coincide with copies charged to System. A high pre-existing copy load
prevents starting. The controller stops on missing sensor data and preserves
the interrupted directory. A new rate counter can require a second sample.
A transient query failure gets at most one fresh 100 ms interval. Review any
stop before repeating the unfinished rows of a plan in a new directory.

[TracePlans.py](../../tests/blockgrid/hardware/TracePlans.py) emits separate
groups. Start with visual checks and the smallest workload. After inspecting
load, errors and headroom, increase density or resolution one tier at a time.
Run R1, R2 and R3 for comparisons. The panel wall and continuous hold groups
require prior evidence of adequate resources. Each JSON row gives a unique
label, scene, mode, width, side, LOD bit, number of 128-frame cycles, timing
mode, panels across and point-light count. Do not treat the highest preset
as a requirement for another machine.

## Measurement boundary

- [GridScene](../../tests/blockgrid/hardware/GridScene.hpp) constructs an
  XY board through bounded PixelGrid windows and an eight-cell-deep quarry
  using independent BlockGrid owners. Each face is N by N with contrasting
  8 by 8 checks. One 64-wide pair contains 36,864 occupied cells. The same
  camera, positions and scale apply in solo and mixed trials. The multi-pair
  groups admit one pair per frame before warmup.
- The moving camera travels from 1.10 to 3.50 panel spans and back with
  lateral and vertical motion. Enter and exit distances are 2.35 and 1.90
  spans, with one span equal to the number of pairs across times their side.
  Every eighth burst frame alternates a cut and its exact restoration.
  Four 4 by 4 writes remove or restore 64 cells per owner via the revisioned
  mutation gateway. A mixed edit therefore changes 128 cells. From N=48,
  half the pairs straddle four 32-cell pages and half stay within a page.
  Dedicated seam and interior traces isolate that distinction.
- The timed path uses the production offscreen SDL renderer, default HDR
  request, one submitted frame and a completion fence. Separate the cold
  draw, identity check, panel admission and 128 warm frames. Each ordinary
  trace retains 384 measured frames. Dense wall traces use 256. The renderer
  is synchronous so these are serialized service times. Screen presentation,
  queue depth under normal play, display latency, Luau execution, physics
  and network waiting are outside this interval.
- [GridStamps](../../tests/blockgrid/hardware/GridStamps.inl) writes a
  TOP_OF_PIPE timestamp immediately before the first native render pass
  and BOTTOM_OF_PIPE before ending that graphics command buffer. It reads
  both 64-bit values after the fence, masks to the queue's valid bits and
  applies the physical timestamp period. Missing results, multiple render
  command buffers or another device invalidate a timed sample. Initial
  lighting setup can use multiple commands and stays outside the query.
  Prior transfer submissions, CPU staging and earlier commands are outside
  this GPU interval. Queue dependencies can still affect it.
- Wall spans the edit, camera and publication through return from
  [Draw](../../src/render/Renderer.cpp). CPU-side time is elapsed wall
  minus the explicit fence wait. It includes driver waits, descheduling and
  submission overhead. Mesh transfer and submit are nested in that time.
  GPU execution overlaps the host. Never add the GPU and CPU percentiles.
  `UploadBytes` counts renderer resource traffic. `Triangles` counts indexed
  camera triangles and excludes depth-only work. Draw counts use renderer
  metric deltas. The full CSV records the counters and near/far selection.
- [AnalyzeHardware.py](../../tests/blockgrid/hardware/AnalyzeHardware.py)
  uses nearest-rank p95 and p99. A 1% low is 1,000 divided by the mean ms
  of the slowest ceiling(0.01 × frames) in a run. The report uses the median
  of three per-run measurements except where stated. A repeatable p95 pass
  requires every run within 8.333… ms at 120 fps or 16.666… ms at 60 fps.
  Report missed frames and lows separately. A crossing refers to the sampled
  settings, with no interpolation.
- Each test samples DXGI local process usage, non-local usage and budget every
  eight frames and during panel admission. The driver sensors measure the
  whole adapter separately. These are sampled high-water marks and can miss
  transients. The guard rails are conservative test choices, independent of
  vendor ratings. The worker stops at 77 °C or 82% VRAM use. The Radeon
  stops at 80 °C edge, 92 °C hotspot, 90 °C memory or 16,384 MiB dedicated
  use. Both stop above 70% of the smaller of process budget and dedicated
  capacity, on low host memory and on test errors.

### Measurement references

The [Vulkan timestamp sample](https://docs.vulkan.org/samples/latest/samples/api/timestamp_queries/README.html)
and [VkPhysicalDeviceIDProperties](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceIDProperties.html)
define the clock and Windows device identity checks. Microsoft's
[IDXGIFactory4::EnumAdapterByLuid](https://learn.microsoft.com/zh-cn/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgifactory4-enumadapterbyluid)
and [DXGI_QUERY_VIDEO_MEMORY_INFO](https://learn.microsoft.com/ja-jp/windows/win32/api/dxgi1_4/ns-dxgi1_4-dxgi_query_video_memory_info)
distinguish the matching adapter from process memory accounting. Sensor
access follows [Device Queries — NVML API Reference Guide](https://docs.nvidia.com/deploy/nvml-api/latest/api/group__nvmlDeviceQueries.html)
and [ADL Adapter Related APIs](https://gpuopen-librariesandsdks.github.io/adl/group__ADAPTERMAINAPI.html).
Windows [收集性能数据](https://learn.microsoft.com/zh-cn/windows/win32/perfctrs/collecting-performance-data)
describes rate sampling. All timing and image results here are local measurements.
