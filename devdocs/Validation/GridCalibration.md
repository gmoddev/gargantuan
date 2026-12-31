---
status: validation
owner: engine-tests
date: 2026-12-30
source_base: aaa0e660b824b0b40accada428b77ef6c60019e1
---

# Offline grid calibration and the aggregate test channel

Automatic calibration is available in the standalone graphical host.
It is **off by default**. It runs locally. No library or data sharing
is needed. A separate opt-in can offer a single four-byte summary to
an in-memory test channel. This version cannot send it over a network.

This page records the original P10 measurements. The
[admission study](GridCalibrationAdmission.md) explains why automatic
compact pages now have a smaller admission allowance. The
[monitor study](GridCalibrationMonitor.md) separates the effects
of starting the Windows counters from polling them. Use the
[release comparison](GridCalibrationRelease.md) for behavior after
those changes. A request for 16-cell pages can now leave a large
field at 32 cells.

In the original P10 comparison, changing from 32 to 16 cells per visual
page reduced upload volume during repeated edits and increased draws.
Once the new owners were in use, offline mixed service p95 fell from
6.85 to 4.45 ms on the GTX and from 4.10 to 1.81 ms on the RX.
However, building all the smaller pages at once cost more. Including
that work and every late start, offline mode missed fewer deadlines
on the GTX and more on the RX. Neither card sustained 120 Hz throughout.
The [diagnostic report](GridCalibrationDiagnostics.md) examines the
tradeoffs, including cases where the best choice was to do nothing.

## How to use it

Append `--grid-calibration auto` to a standalone graphical Engine command.
It works offline. Add `--grid-target-hz 120` to budget for 120 Hz. The default
target is 60 Hz. This sets the admission threshold and never changes pacing.
A system already running close to the requested deadline can legitimately
learn nothing. Leave the feature off by omitting the flags.

- For a stable offline profile across runs, also add `--save-grid-calibration`.
  The Windows file is
  `%LOCALAPPDATA%\Gargantuan\Renderer\grid-budget.local`. The profile
  checks the format, local device compatibility, target rate and viewport
  before reuse. Run `--grid-calibration reset` alone to remove the saved
  file and exit. Never copy the local profile into an evidence package.
- For a fixed comparison, `--grid-page-cells 32 --grid-lod-preparations 2
  --grid-upload-kib 32` pins all three settings. An explicit field wins even
  when automatic learning is active. Page size applies on visual admission.
  Never hide a live board just to change an optimization setting.
- Sharing requires separate, explicit `--share-grid-calibration` with auto.
  Keep this flag absent for local operation. The channel can make one
  in-memory offer and has no network path. No other telemetry consent enables it.

See the [supported controls and safety thresholds](../CurrentArchitecture/RendererBackendBoundary.md#standalone-controls)
and the [ABI and consent contract](../CurrentArchitecture/TelemetryIntegration.md#independent-calibration-capability).
The [pre-calibration path](GridSharedStaging.md) remains the default.

## What was measured

The main comparison used release build P10 from `3b194c994` on
the isolated replay of the grid work onto `a15dd65c9`. The integration
commit `f3d479e28` has the identical tree `4d1aab162`. Earlier commit
IDs below identify the source of each measurement. Its executable
SHA-256 was `63afffe448f37120d66c20ce573958881ef052371d8ec04ff4f779fb2e4ce174`.
The worker input check matched 44 implementation, build and test files.
All four packages had the same 35 common files.
The unchanged reference was built from `aaa0e660b`. DLL variants came
from telemetry `300215585` and its pre-extension base `66841e6ab`.
Builds used the isolated remote worker. Each GPU ran the same checked
binaries, SDL and shaders. Test probes and absolute scheduling exist only in
the hardware harness. The main results use the release build without
the diagnostic overlays. Never pool pilot and confirmation runs.

- Each main Vulkan workload uses a moving camera at 3840 × 2160, a 64 × 64
  PixelGrid and an eight-layer BlockGrid volume. A brush removes or replaces
  128 cells every eighth frame. One test alternates original interior and
  four-page junction brushes. The other always crosses the junction.
  A former interior position can become a boundary at 16 cells.
- Each timed process warms up for 128 frames and records 4,096 at 120 Hz.
  At frames 384–895 the test injects queue pressure. It never injects
  healthy readings. Frame 2,048 follows an extra hide submission outside
  the timing window. This retires visual owners and restarts the slot clock.
  The test checks both field encodings and revisions. Visibility changes
  invalidate configuration and composite edit tokens. The reload and all
  later misses count. The settled subset starts at 2,176.
- Fixed disables the observer. Pinned uses the observer, test sink and
  manual defaults. Offline omits the DLL. Present has the sink beside the
  executable with no sharing flag. Share opts into that sink. Tight uses
  the same 120 Hz reference as the slot timer. The other automatic arms
  use a 60 Hz reference. Reverse both case and brush order on alternate
  rounds, rotating the case order by three before round three.
- Times below are medians of four per-run nearest-rank percentiles in ms.
  Every miss counts. Service runs from wake through edit, publication,
  command recording and completion. CPU excludes the measured completion
  fence. GPU time comes from timestamps. The slot also includes wake
  lateness. CPU and GPU can overlap. The offscreen harness waits for
  completion on each frame and does not measure scanout.
- The production [observer](../../src/host/calibration/GridSession.cpp)
  reads existing host counters. Effective upload throughput is mesh bytes
  divided by **mesh application time**, including CPU work. Submission and
  waits come from the previous completed frame. Only the test harness reads
  GPU timestamps, process memory, clocks and temperatures in the frame loop.

Before comparing builds we chose a test for timing changes on identical
work. A metric triggers review if the difference in **each** of the four
paired runs exceeds the entire range across the four fixed runs. We also
show consistent increases with a median larger than that range. Compare
p95 and p99 of CPU, GPU and service, including the forced pressure window.
This is a screen for large repeatable changes. Four repeats on one system
cannot prove statistical equivalence or rule out smaller effects.

## GeForce GTX 1650 SUPER

### All measured frames

| Scene and mode | Service p95 / p99 | CPU | GPU | 1% low | Service >8.33 | Late 120 | Late 60 | RSS / private |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed · Fixed | 6.99 / 8.67 | 4.38 / 5.51 | 3.59 / 4.63 | 108.6 | 194 | 284 | 0 | 94.6 / 338.1 |
| Mixed · Pinned | 7.08 / 8.64 | 4.42 / 5.53 | 3.38 / 4.51 | 104.5 | 246 | 340 | 0 | 102.2 / 345.1 |
| Mixed · Offline | 4.95 / 8.27 | 2.18 / 5.50 | 3.20 / 4.33 | 104.6 | 136 | 216 | 0 | 98.4 / 344.0 |
| Mixed · Present | 5.72 / 8.01 | 2.19 / 5.54 | 3.78 / 4.67 | 116.4 | 87 | 164 | 0 | 98.2 / 342.7 |
| Mixed · Share | 5.48 / 8.11 | 2.19 / 5.56 | 3.73 / 4.68 | 113.1 | 115 | 200 | 0 | 98.2 / 342.7 |
| Mixed · Tight | 7.09 / 8.87 | 4.46 / 5.58 | 4.01 / 4.76 | 105.5 | 274 | 370 | 0 | 94.0 / 338.7 |
| Junction · Fixed | 7.59 / 9.17 | 4.66 / 5.63 | 3.56 / 4.53 | 104.5 | 421 | 556 | 0 | 94.4 / 337.7 |
| Junction · Pinned | 7.67 / 9.28 | 4.85 / 5.72 | 3.41 / 4.65 | 101.0 | 414 | 539 | 0 | 100.8 / 343.9 |
| Junction · Offline | 6.97 / 8.24 | 4.38 / 5.64 | 3.45 / 4.49 | 114.6 | 165 | 278 | 0 | 99.5 / 342.3 |
| Junction · Present | 6.91 / 8.75 | 4.32 / 5.58 | 3.76 / 4.83 | 106.1 | 225 | 301 | 0 | 96.6 / 339.0 |
| Junction · Share | 6.99 / 8.04 | 4.44 / 5.59 | 3.64 / 4.63 | 113.8 | 102 | 180 | 0 | 97.5 / 339.7 |
| Junction · Tight | 7.68 / 9.36 | 4.75 / 6.01 | 2.99 / 4.42 | 101.4 | 553 | 654 | 0 | 94.7 / 337.3 |

Each row has 16,384 frames. CPU and GPU columns retain the p95 / p99 convention. For each run, divide 1,000 by the mean service time of the slowest 1% of frames. The 1% low is the median of those rates. The last two columns show medians of per-process sampled peaks in MiB. The late counts include service overruns.

### After re-entry, frames 2,176–4,095

| Scene and mode | 16 cells | Service | Edit only | GPU | KiB/frame | Draws/frame | Late 120 | On time/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed · Fixed | 0/4 | 6.85 / 8.10 | 8.40 / 9.37 | 3.73 / 4.74 | 257.8 | 12.5 | 85 | 118.67 |
| Mixed · Offline | 4/4 | 4.45 / 5.13 | 5.08 / 5.75 | 2.94 / 3.84 | 94.3 | 50.0 | 0 | 120.00 |
| Mixed · Share | 4/4 | 4.60 / 5.71 | 6.17 / 6.77 | 3.43 / 4.57 | 94.3 | 50.0 | 0 | 120.00 |
| Junction · Fixed | 0/4 | 7.39 / 9.22 | 9.46 / 9.91 | 2.93 / 4.51 | 392.3 | 14.0 | 268 | 115.81 |
| Junction · Offline | 3/4 | 4.54 / 5.58 | 5.73 / 6.57 | 3.01 / 4.20 | 87.7 | 50.0 | 28 | 119.56 |
| Junction · Share | 4/4 | 4.53 / 5.18 | 5.42 / 6.22 | 3.17 / 4.21 | 87.7 | 50.0 | 0 | 120.00 |

All trials remain in each mode, including sessions that kept the original pages. On time/s is the fraction of slots meeting the deadline multiplied by 120. It measures scheduled service, excluding the extra visibility submission.

### Pressure and observer cost

| Mode | Denied frames | p99 µs | Max µs | Late 120 | Recovered | Reads | Offers |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Fixed | 4,096 | 0.60 | 2.40 | 149 | 0/8 | 0 | 0 |
| Pinned | 4,096 | 1.25 | 13.90 | 184 | 8/8 | 3,508 | 8 |
| Offline | 4,096 | 1.30 | 4.40 | 161 | 8/8 | 3,754 | 0 |
| Present | 4,096 | 1.35 | 3.20 | 161 | 8/8 | 3,836 | 0 |
| Share | 4,096 | 1.30 | 3.40 | 145 | 8/8 | 3,533 | 8 |
| Tight | 4,096 | 1.45 | 8.10 | 246 | 0/8 | 0 | 0 |

Every forced frame rejected observations and offers. The first four figures per mode cover the denial window. Timings measure the pre-edit bracket including harness clocks. The p99 is the larger of the two scene medians. Recovery, total reads and offers cover complete sessions.

Clock replay verified 196,608 frames including 53,345 with an observable reason to reject. 14,631 readings included 6,787 actual mesh transfers. The least spare time among admitted frames was 6.15 ms. The hardware monitor's earlier status cannot be reconstructed from the frame clock alone.

### GTX 1650 SUPER admission and edit cost

For the 32 automatic processes with a 60 Hz reference, 32 made at least one reading. 14,631 observations included 6,787 frames with uploads. The smallest observed reserve was 6.15 ms. Median effective mesh application throughput was 1,600 MiB/s across reporting processes, with a range of 1,348 to 2,021. Submission and wait p95 at those admitted observations were 0.038 and 4.072 ms by process median. The eight 120 Hz reference processes accepted 0 of 32,768 intervals. Of 24 unpinned automatic processes with the 60 Hz reference, 23 admitted smaller visual pages after re-entry.

Each row covers the 960 scheduled edits in the settled windows of four runs, including runs where no recommendation took effect. Upload and draw figures are medians of the four run means. The GPU includes the draw work. The copy is timed separately.

| Scene | Mode | KiB per edit | Draws | Service p95 / p99 | CPU p95 / p99 | GPU p95 / p99 | Copy p95 / p99 | Late at 120 Hz |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 2,017.0 | 18.0 | 8.396 / 9.367 | 5.081 / 5.467 | 4.337 / 4.917 | 0.309 / 0.312 | 85 |
| Mixed | Offline | 731.8 | 66.0 | 5.083 / 5.749 | 1.878 / 1.992 | 3.186 / 3.894 | 0.132 / 0.134 | 0 |
| Mixed | Present | 731.8 | 66.0 | 5.983 / 6.522 | 1.877 / 2.004 | 4.237 / 4.816 | 0.133 / 0.134 | 0 |
| Mixed | Share | 731.8 | 66.0 | 6.174 / 6.772 | 1.882 / 1.989 | 4.206 / 4.964 | 0.133 / 0.134 | 0 |
| Junction | Fixed | 3,047.1 | 18.0 | 9.462 / 9.912 | 5.048 / 5.337 | 4.630 / 5.115 | 0.312 / 0.314 | 268 |
| Junction | Offline | 682.2 | 66.0 | 5.730 / 6.571 | 1.817 / 1.982 | 3.975 / 5.012 | 0.120 / 0.121 | 28 |
| Junction | Present | 682.2 | 66.0 | 6.308 / 6.726 | 1.803 / 1.992 | 4.614 / 5.018 | 0.119 / 0.120 | 0 |
| Junction | Share | 682.2 | 66.0 | 5.420 / 6.218 | 1.864 / 1.989 | 3.351 / 4.430 | 0.119 / 0.120 | 0 |

The total across all modes was 4,082 late slots. Only 3 would change classification if the entire measured observer bracket were free. Among the 24,576 forced-denial slots the corresponding counts were 1,046 and 1. That subtraction ignores indirect effects such as scheduling and the graphics clock.

In the fourth offline GTX junction process the first reading came at
frame 1,616. The controller first recommended 16 cells at 2,399, after
the re-entry at 2,048. That process retained the 32-cell owners. All
its timings and misses count. This is the expected cost of leaving a
live partition alone. In the same comparison the aggregate late count
for junctions fell from 556 to 278 offline and 180 with the sink.
Over the 960 settled junction edits the offline total was 1,251.812 MB
against 2,995.384 MB fixed. This is a 58.2% reduction, averaging
1,273.4 KiB per offline edit across all runs. The median run mean of
682.2 KiB omits that variation. The sink arm's lower miss count does
not imply that sharing improves speed.

An unforced disk pressure episode occurred on GTX in the first
junction run with sharing. The monitor reported disk pressure for
frames 2,675–3,884. All 1,210 showed zero readings and zero offers.
The next reading was at 4,041. The worker status is logged after
the frame and can change between admission and logging. All 14,631
observations in the GTX main comparison coincided with a clear status.
Treat this as supporting evidence for the deterministic denial checks.

The maximum change in settled private memory was +0.26 MiB. Compare median zero-phase samples in the first and last four complete settled cycles within each run. No inference about leaks over hours follows from 34 seconds of scheduled frames.

### Optional capabilities

| Control | Trials | Mapped | Reader | Reads | Offers | Post-revoke reads |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Manual 16 | 4 | 0 | 0 | 0 | 0 | 0 |
| No DLL | 4 | 0 | 0 | 1915 | 0 | 0 |
| Legacy | 4 | 0 | 0 | 1910 | 0 | 0 |
| Release | 4 | 4 | 0 | 1921 | 4 | 0 |
| Withdraw | 4 | 4 | 4 | 1239 | 4 | 725 |

Mapped means the DLL remained loaded at the end of the trial. A legacy library can be probed and unloaded immediately. Only a qualification DLL has the reader. Post-revoke reads count local observations after the second pressure interval.

## Radeon RX 7900 XT

### All measured frames

| Scene and mode | Service p95 / p99 | CPU | GPU | 1% low | Service >8.33 | Late 120 | Late 60 | RSS / private |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed · Fixed | 4.18 / 5.41 | 3.62 / 4.84 | 0.30 / 0.31 | 172.2 | 4 | 4 | 0 | 82.1 / 370.0 |
| Mixed · Pinned | 4.21 / 5.62 | 3.66 / 5.03 | 0.30 / 0.31 | 165.2 | 6 | 7 | 0 | 89.2 / 376.0 |
| Mixed · Offline | 2.63 / 5.65 | 1.88 / 5.09 | 0.30 / 0.32 | 159.8 | 5 | 12 | 3 | 85.9 / 372.7 |
| Mixed · Present | 2.91 / 5.41 | 1.85 / 4.86 | 0.30 / 0.32 | 170.9 | 4 | 8 | 1 | 86.3 / 374.2 |
| Mixed · Share | 2.69 / 5.76 | 1.89 / 5.06 | 0.30 / 0.32 | 160.8 | 4 | 8 | 4 | 85.7 / 373.0 |
| Mixed · Tight | 4.25 / 5.38 | 3.68 / 4.83 | 0.30 / 0.31 | 175.2 | 4 | 4 | 0 | 83.3 / 371.8 |
| Junction · Fixed | 4.67 / 5.69 | 4.08 / 4.94 | 0.30 / 0.32 | 164.2 | 4 | 4 | 0 | 81.8 / 370.3 |
| Junction · Pinned | 4.71 / 5.65 | 4.14 / 5.07 | 0.30 / 0.32 | 162.7 | 6 | 8 | 0 | 88.7 / 375.5 |
| Junction · Offline | 4.34 / 5.99 | 3.68 / 5.10 | 0.30 / 0.32 | 153.4 | 6 | 18 | 2 | 84.1 / 371.6 |
| Junction · Present | 4.25 / 5.53 | 3.67 / 4.92 | 0.30 / 0.32 | 164.7 | 5 | 9 | 3 | 84.1 / 371.9 |
| Junction · Share | 4.19 / 5.61 | 3.64 / 5.06 | 0.30 / 0.32 | 164.8 | 24 | 67 | 46 | 83.9 / 370.9 |
| Junction · Tight | 4.52 / 6.07 | 3.92 / 4.94 | 0.30 / 0.32 | 154.5 | 5 | 9 | 0 | 82.9 / 370.9 |

Each row has 16,384 frames. CPU and GPU columns retain the p95 / p99 convention. For each run, divide 1,000 by the mean service time of the slowest 1% of frames. The 1% low is the median of those rates. The last two columns show medians of per-process sampled peaks in MiB. The late counts include service overruns.

### After re-entry, frames 2,176–4,095

| Scene and mode | 16 cells | Service | Edit only | GPU | KiB/frame | Draws/frame | Late 120 | On time/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed · Fixed | 0/4 | 4.10 / 4.79 | 4.90 / 5.30 | 0.30 / 0.31 | 257.8 | 12.5 | 0 | 120.00 |
| Mixed · Offline | 4/4 | 1.81 / 2.06 | 2.03 / 2.24 | 0.30 / 0.32 | 94.3 | 50.0 | 0 | 120.00 |
| Mixed · Share | 4/4 | 1.84 / 2.60 | 2.07 / 2.28 | 0.30 / 0.32 | 94.3 | 50.0 | 0 | 120.00 |
| Junction · Fixed | 0/4 | 4.36 / 5.05 | 5.18 / 5.71 | 0.30 / 0.31 | 392.3 | 14.0 | 0 | 120.00 |
| Junction · Offline | 4/4 | 2.49 / 2.85 | 2.01 / 2.23 | 0.30 / 0.32 | 87.7 | 50.0 | 0 | 120.00 |
| Junction · Share | 4/4 | 2.20 / 3.41 | 2.92 / 3.18 | 0.30 / 0.31 | 87.7 | 50.0 | 57 | 119.11 |

All trials remain in each mode, including sessions that kept the original pages. On time/s is the fraction of slots meeting the deadline multiplied by 120. It measures scheduled service, excluding the extra visibility submission.

### Pressure and observer cost

| Mode | Denied frames | p99 µs | Max µs | Late 120 | Recovered | Reads | Offers |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Fixed | 4,096 | 0.80 | 2.60 | 0 | 0/8 | 0 | 0 |
| Pinned | 4,096 | 1.35 | 2.10 | 1 | 8/8 | 3,929 | 8 |
| Offline | 4,096 | 1.60 | 3.50 | 4 | 8/8 | 3,930 | 0 |
| Present | 4,096 | 1.30 | 2.70 | 1 | 8/8 | 3,929 | 0 |
| Share | 4,096 | 1.35 | 3.60 | 2 | 8/8 | 3,826 | 8 |
| Tight | 4,096 | 1.45 | 5.40 | 0 | 0/8 | 0 | 0 |

Every forced frame rejected observations and offers. The first four figures per mode cover the denial window. Timings measure the pre-edit bracket including harness clocks. The p99 is the larger of the two scene medians. Recovery, total reads and offers cover complete sessions.

Clock replay verified 196,608 frames including 53,273 with an observable reason to reject. 15,614 readings included 7,237 actual mesh transfers. The least spare time among admitted frames was 6.98 ms. The hardware monitor's earlier status cannot be reconstructed from the frame clock alone.

### RX 7900 XT admission and edit cost

For the 32 automatic processes with a 60 Hz reference, 32 made at least one reading. 15,614 observations included 7,237 frames with uploads. The smallest observed reserve was 6.98 ms. Median effective mesh application throughput was 1,746 MiB/s across reporting processes, with a range of 1,556 to 2,352. Submission and wait p95 at those admitted observations were 0.035 and 1.260 ms by process median. The eight 120 Hz reference processes accepted 0 of 32,768 intervals. Of 24 unpinned automatic processes with the 60 Hz reference, 24 admitted smaller visual pages after re-entry.

Each row covers the 960 scheduled edits in the settled windows of four runs, including runs where no recommendation took effect. Upload and draw figures are medians of the four run means. The GPU includes the draw work. The copy is timed separately.

| Scene | Mode | KiB per edit | Draws | Service p95 / p99 | CPU p95 / p99 | GPU p95 / p99 | Copy p95 / p99 | Late at 120 Hz |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 2,017.0 | 18.0 | 4.901 / 5.296 | 4.357 / 4.695 | 0.317 / 0.317 | 0.162 / 0.179 | 0 |
| Mixed | Offline | 731.8 | 66.0 | 2.027 / 2.244 | 1.595 / 1.784 | 0.309 / 0.310 | 0.078 / 0.087 | 0 |
| Mixed | Present | 731.8 | 66.0 | 2.038 / 2.268 | 1.589 / 1.780 | 0.309 / 0.311 | 0.076 / 0.088 | 0 |
| Mixed | Share | 731.8 | 66.0 | 2.069 / 2.284 | 1.608 / 1.747 | 0.309 / 0.310 | 0.082 / 0.090 | 0 |
| Junction | Fixed | 3,047.1 | 18.0 | 5.175 / 5.706 | 4.482 / 4.979 | 0.316 / 0.317 | 0.172 / 0.209 | 0 |
| Junction | Offline | 682.2 | 66.0 | 2.011 / 2.232 | 1.569 / 1.687 | 0.309 / 0.311 | 0.069 / 0.076 | 0 |
| Junction | Present | 682.2 | 66.0 | 2.060 / 2.302 | 1.541 / 1.707 | 0.324 / 0.326 | 0.068 / 0.080 | 0 |
| Junction | Share | 682.2 | 66.0 | 2.924 / 3.182 | 1.473 / 1.588 | 0.309 / 0.318 | 0.068 / 0.077 | 13 |

The total across all modes was 158 late slots. No slots would change classification if the entire measured observer bracket were free. Among the 24,576 forced-denial slots the corresponding counts were 8 and 0. That subtraction ignores indirect effects such as scheduling and the graphics clock.

The maximum change in settled private memory was -0.25 MiB. Compare median zero-phase samples in the first and last four complete settled cycles within each run. No inference about leaks over hours follows from 34 seconds of scheduled frames.

### Optional capabilities

| Control | Trials | Mapped | Reader | Reads | Offers | Post-revoke reads |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Manual 16 | 4 | 0 | 0 | 0 | 0 | 0 |
| No DLL | 4 | 0 | 0 | 1967 | 0 | 0 |
| Legacy | 4 | 0 | 0 | 1967 | 0 | 0 |
| Release | 4 | 4 | 0 | 1965 | 4 | 0 |
| Withdraw | 4 | 4 | 4 | 1261 | 4 | 730 |

Mapped means the DLL remained loaded at the end of the trial. A legacy library can be probed and unloaded immediately. Only a qualification DLL has the reader. Post-revoke reads count local observations after the second pressure interval.

## Cross-checks on both PCs

### Render checks and test conditions

In the 4K readback check, each PC rendered the same eleven near, far,
cut, replacement and restored views with three settings. They were
32 cells, two jobs and 32 KiB per upload, then 16 cells at the same
job and upload limits, then 16 cells, one job and 16 KiB. The settings
were pinned to test the possible outputs directly. Every readback agreed
with its full-detail reference. The complete images also agreed across
settings at each step on each card. The comparison does not require
identical rasterization between vendors.

Each row below covers 48 timed main processes on one machine. Temperature
and display memory are sampled maxima. The minimum free RAM and peak
process RSS and private commit are in MiB. Each PC kept its own guards.
Clock ranges include idle periods. A sample can miss a shorter peak.

| PC | Readbacks | Max variants | Max edge °C | Clock MHz | Display MiB | Free RAM | RSS | Private |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | 33 | 16 | 36 | 360–1530 | 1,383 | 18,025 | 102.2 | 345.1 |
| RX | 33 | 16 | 48 | 10–1580 | 5,407 | 13,103 | 89.2 | 376.0 |

### Profile, pressure and withdrawal

In the four 4,096-frame controls per PC, the installed library stayed
unloaded during an offline profile save and reload. The GTX supplied
478 readings and the RX supplied 492. Both passed the restore and reset
checks. A separate 120 Hz reference run on each PC kept the library
loaded for the opt-in test but admitted **zero** observations.

In the healthy opt-in control each process made one offer at frame
1,570. In the withdrawal control the GTX offered at 1,569 and the RX at
1,568. The harness denied frames 2,304 through 2,815 and revoked at
2,432. Neither admitted a reading during denial. From 2,816 onwards
the GTX admitted 176 readings and the RX 182. There were no more
offers. Both in-memory sinks reported empty after withdrawal. All
[checks](../../tests/blockgrid/hardware/GridCalibrationTrial.hpp)
ran without a network collector.

### Timing mode and authored LOD

The no-timestamp control keeps authored LOD. The separate LOD-off
control records GPU timings and leaves the author’s choice intact.
Each entry includes 8,192 slots from two orders. Smaller counts actual
compact owners at re-entry in the sharing arm. A recommendation alone
does not count. Each pair is fixed / automatic with the test sink.

| PC | Scene | Control | Smaller | Service p95 | Service p99 | Late 120 | Late 60 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | Mixed | No timestamps | 2/2 | 6.964 / 4.963 | 8.695 / 8.294 | 165 / 113 | 0 / 0 |
| GTX | Junction | No timestamps | 2/2 | 7.554 / 6.876 | 9.066 / 8.414 | 256 / 139 | 0 / 0 |
| GTX | Mixed | LOD off | 0/2 | 8.909 / 8.924 | 10.445 / 10.292 | 923 / 932 | 0 / 0 |
| GTX | Junction | LOD off | 0/2 | 8.906 / 9.012 | 10.309 / 10.771 | 936 / 938 | 0 / 0 |
| RX | Mixed | No timestamps | 2/2 | 4.246 / 2.815 | 5.613 / 5.540 | 4 / 4 | 0 / 0 |
| RX | Junction | No timestamps | 2/2 | 4.545 / 4.216 | 6.173 / 5.516 | 4 / 4 | 0 / 0 |
| RX | Mixed | LOD off | 0/2 | 6.095 / 6.295 | 6.707 / 7.384 | 6 / 31 | 0 / 0 |
| RX | Junction | LOD off | 0/2 | 6.032 / 5.970 | 6.944 / 6.479 | 11 / 1 | 0 / 0 |

### Sustained calibration

Each separate process ran for 40,960 scheduled frames and 5,120 edits.
Runtime includes startup. The other columns exclude warmup. On time/s
counts slots completed by their 120 Hz deadline, normalized to a second.
The fixed and sharing cases use the same kit, including the test DLL.
Fixed leaves the observer off. Each configuration ran once per PC.

| PC and mode | Run s | Reads / offers | Service p95 / p99 | CPU p95 / p99 | GPU p95 / p99 | Late 120 / 60 | On time/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX Fixed | 343.2 | 0 / 0 | 6.730 / 8.562 | 4.176 / 4.691 | 3.391 / 4.611 | 584 / 0 | 118.29 |
| GTX Share | 343.2 | 7,574 / 1 | 4.381 / 5.260 | 1.666 / 1.960 | 2.849 / 3.962 | 71 / 0 | 119.79 |
| RX Fixed | 343.0 | 0 / 0 | 4.029 / 4.633 | 3.489 / 4.064 | 0.300 / 0.313 | 3 / 0 | 119.99 |
| RX Share | 343.0 | 7,864 / 1 | 2.516 / 3.211 | 1.344 / 1.618 | 0.305 / 0.316 | 2 / 1 | 119.99 |

The next table compares frames 4,096–12,287 with 32,768–40,959.
Memory values are medians at the same position in each 128-frame
cycle, in MiB. Local GPU memory uses the per-process adapter reading.
These are short tests of stability under a repeating workload.

| PC and mode | Service p99 early / late | Late 120 | RSS | Private | Local GPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| GTX Fixed | 8.574 / 8.803 | 114 / 129 | 89.6 / 92.5 | 333.9 / 335.9 | 229.0 / 228.7 |
| GTX Share | 4.832 / 5.003 | 0 / 0 | 94.2 / 96.2 | 338.3 / 339.9 | 229.0 / 228.7 |
| RX Fixed | 4.534 / 4.461 | 0 / 0 | 77.1 / 80.0 | 365.3 / 368.2 | 301.5 / 301.5 |
| RX Share | 2.917 / 3.275 | 0 / 0 | 81.2 / 84.3 | 367.5 / 370.3 | 301.5 / 301.5 |

### Cost with calibration disabled

Pairs are the replay before calibration / P10 with the flags omitted.
The same game and draw traces ran without a slot timer, injected pressure
or a hide. Each side of a row has four processes with 2,048 measured
frames each. Only service can miss 8.33 ms in this test. The release
comparison includes all renderer changes, including the shadow repair.
It cannot isolate the cost of a single disabled branch.

| PC | Scene | GPU timestamps | CPU p95 | CPU p99 | Service p95 | Service p99 | Over 8.33 ms |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | Mixed | On | 4.560 / 4.469 | 5.324 / 5.193 | 5.756 / 5.759 | 6.565 / 6.515 | 1 / 0 |
| GTX | Junction | On | 5.062 / 4.971 | 5.571 / 5.492 | 6.232 / 6.184 | 7.009 / 6.911 | 1 / 1 |
| GTX | Mixed | Off | 4.426 / 4.387 | 5.280 / 5.251 | 5.595 / 5.599 | 6.609 / 6.548 | 0 / 0 |
| GTX | Junction | Off | 5.028 / 4.903 | 5.411 / 5.286 | 6.179 / 6.075 | 6.770 / 6.600 | 0 / 0 |
| RX | Mixed | On | 4.115 / 3.966 | 4.826 / 4.689 | 4.677 / 4.557 | 5.746 / 5.647 | 0 / 0 |
| RX | Junction | On | 4.514 / 4.262 | 4.998 / 4.699 | 5.146 / 4.873 | 5.911 / 5.664 | 0 / 0 |
| RX | Mixed | Off | 4.007 / 3.970 | 4.810 / 4.764 | 4.661 / 4.610 | 5.688 / 5.541 | 0 / 0 |
| RX | Junction | Off | 4.487 / 4.270 | 4.884 / 4.762 | 5.083 / 4.847 | 5.725 / 5.485 | 0 / 0 |

Across the eight rows no CPU, GPU or service p95 or p99 increased in
all four pairs by more than the spread of the corresponding baseline.
This comparison supports keeping calibration disabled by default.
It does not bound the extra work of starting the observer.

### Re-entry and interruptions

The table groups **actual** visual owners in the main trials, including
the delayed learning case. These are medians across all re-entries in
each group. All 96 re-entry slots exceeded 8.33 ms. The last column
counts slots above 16.67 ms. Each smaller re-entry created 34 meshes
and 34 transfer buffers. The 32-cell frames created ten meshes and
nine transfers. The changes in draws, allocations and admission work
occurred in the same frame, so the main results cannot assign the
extra time to a specific operation.

| Host | Cells | Re-entries | Service ms | Worst ms | Late 60 |
| --- | ---: | ---: | ---: | ---: | ---: |
| GTX | 32 | 25 | 10.458 | 14.200 | 0 |
| GTX | 16 | 23 | 12.745 | 16.476 | 0 |
| RX | 32 | 24 | 10.753 | 12.334 | 0 |
| RX | 16 | 24 | 16.993 | 18.360 | 17 |

The other 42 late RX slots over 16.67 ms were all in the fourth
sharing junction run, between frames 2,592 and 2,670. Six had service
over 16.67 ms. Of the 42, 34 started more than 16.67 ms late and
38 immediately followed an overrun. No observation or offer occurred
on any of them. At frame 2,640 the service time was 54.904 ms, including
6.090 ms in editing, 36.790 ms publishing and 8.535 ms applying meshes.
GPU work took 0.204 ms and timed copies 0.075 ms. The observer took
0.2 µs. The same frame in the other three runs took 1.576–3.377 ms,
including 0.654–0.689 ms publishing. All four uploaded 680,752 bytes
with no new transfer buffers. The longest slot, 99.200 ms, began
87.531 ms late.

The 130-slot stretch contained one observation in this run and 26 in
each control. The asynchronous monitor can miss a short interruption.
A late frame can already have admitted work on the evidence of its
predecessor. The observations locate elapsed time and the effect on
later slots. They do not identify the cause of the interruption.

### Observer cost under pressure

All 49,152 forced slots in the two main series had zero observations
and zero offers. The largest per-arm p99 of the observer bracket under
that forced condition was 1.45 µs on the GTX and 1.60 µs on the RX.
A sample-free interval still has the cost of deciding to abstain.
Counting the entire bracket as avoidable would change one GTX deadline
in that interval and no RX deadlines. This calculation excludes any
indirect effect of running the background worker.

In both main series no forced-interval or full-run **equal-work**
comparison of CPU, GPU or service p95 or p99 exceeded the spread of
the corresponding fixed runs in all four pairs. Some subsets did.
The GTX tight mixed CPU warning reversed in all eight follow-up pairs.
The RX mixed service p95 warning persisted directionally in all eight
offline pairs, with a median increase of 0.438 ms **before** any layout
change. This remained smaller than the new fixed range of 0.676 ms.
Later measurements include a 101.638 ms service interruption outside
the primary series. See the [pressure confirmation and incident analysis](GridCalibrationDiagnostics.md#rx-timing-and-pressure-confirmation).

### Pacing and capacity

At the 120 Hz calibration target a perfectly paced 8.33 ms frame
already consumes the entire deadline. Both tight arms abstained.
At the 60 Hz target the same slot normally has enough headroom.
The controller can still abstain when the screen is static, a counter
is unavailable, or a single recurring wait interrupts every window.
These results do not establish a guaranteed deadline. Check the
[paired warnings and timing controls](GridCalibrationDiagnostics.md)
before applying the settings to a new workload.

## Safety, consent and regression coverage

The host requires at least 25% and one millisecond of spare time. It
rejects pressure before reading optional work. A separate, rate-limited
Windows worker can withdraw permission. Counter failures or an ambiguous
device withhold permission. A host reading can lag a change and expires
after 1.5 seconds. The frame guard can reject immediately. Interrupted
samples are discarded. Two agreeing windows are needed before changing a
recommendation, with a three-second cooldown. A recommendation can affect
optional LOD preparation and staging immediately. Live visual owners keep
their existing partition.

- [Policy tests](../../tests/GridCalibrationTests.cpp) exercise threshold
  boundaries, unavailable providers, interrupted windows, stale profiles,
  corrupt files, manual settings, cooldown, and different packet mixes.
  The isolated policy benchmark counted zero heap allocations during each
  of eight loops. For 4,000 batches of 256 calls, p99 of batch means was
  8.98–11.33 ns per denied call and 13.28 ns under healthy conditions. This
  excludes the monitor and renderer. The hardware comparisons include both.
- [GPU readbacks](../../tests/RendererMeshBackingChecks.hpp) check the
  staging caps at 8, 16 and 32 KiB. In a deliberately skewed packet,
  a 16 KiB cap leaves two dedicated transfers instead of eight. For the
  two large meshes alone it costs two instead of zero. Require repeated
  positive net savings. [Grid tests](../../tests/blockgrid/MixedGridLodTests.cpp)
  verify faces, corners, retirement and fallback when a compact owner
  grows beyond its supported bounds.
- [The adapter tests](../../tests/OptionalTelemetryTests.cpp) cover
  independent consent, a missing or older DLL, refusal, a malformed table,
  single-attempt accounting and purge. Rust exercised all 27 valid bucket
  combinations, invalid values and concurrent withdrawal. The only retained
  bytes are version, upload, submission and synchronization bands. The
  release build has no test reader. Neither the V1 envelope nor a transport
  receives a calibration event. IP addresses and request timing could still
  associate a record with a sender on a network. This test makes no claim
  of anonymity over a network.

The remote Windows Release build passed 28 selected CTests. Two further
tests covered directional and spotlight depth. Mesh staging and mixed
LOD passed five additional runs apiece on Vulkan. The MSVC address
sanitizer run covered the policy suite. The command line rejected ten
invalid combinations before creating a host and cleared an isolated cache
twice. A Linux Clang 19 run with ASan, LeakSanitizer and UBSan covered
policy, unavailable providers, repeated shutdown and the
optional adapter with fake and missing capabilities. The first wrapper
treated intentional diagnostic output as an error. Routing that output
through the child process log allowed the unmodified checks to finish.
The portable suite excludes Windows PDH, DXGI and the graphics driver.
The analyzer accepted 18 reference traces and
rejected 15 deliberately damaged copies. Three positive and ten
negative clock cases independently exercised timing admission.

In the Rust repository, 34 default-feature and 37 all-feature tests
passed. These sets overlap. Formatting, Clippy with warnings denied,
native C and .NET 10 V1 smoke checks passed. C++ checked the real legacy,
release and test-only DLLs. The native sink accepted the canonical
four-byte representation, rejected a second record and returned no
record after withdrawal. No calibration payload was persisted or sent.

## Reproducing the comparison

Use [TracePlans.py](../../tests/blockgrid/hardware/TracePlans.py) with a
fresh output directory and `--calibration`. Run the named plans with
[RunHardware.py](../../tests/blockgrid/hardware/RunHardware.py) and a
verified kit per variant on an available physical GPU. Keep the host,
adapter, memory and thermal checks active. Use separate output folders.
Never substitute an interrupted process for a complete run.

1. Use `TiledViews` for the staged 16-panel shadow restoration check.
   Use `PageViews` for fixed, compact and reduced-LOD readbacks.
   Compare the before and disabled binaries with `BarePair` in ABBA
   order twice. Each executes both brush patterns with timestamps on and off.
2. Use `Scenefixed`, `Scenepinned`, `Scenelocal` twice, `Sceneshare`
   and `Scenetight` with the A or B order suffix. Fixed and the first
   local control have no DLL. Pin, present, share and tight use the test DLL.
3. Run manual pages, missing, legacy, release, withdraw, no-stamp and
   authored LOD-off controls in both orders. Withdraw injects another
   denial at 2,304–2,815 and revokes at 2,432. Require a purged sink and
   zero offers thereafter, even if local observation recovers.
4. Use `ProfileTrial` with an isolated temporary folder and the test DLL
   installed. Keep sharing off and verify that the DLL stays unloaded.
   Exercise the pressure gate and withdrawal with `CutTrial`. Compare
   `SteadyFixed` and `SteadyShare` at 320 loops of 128 frames each.
5. [AnalyzeHardware.py](../../tests/blockgrid/hardware/AnalyzeHardware.py)
   checks a single kit at a time. It verifies budget bounds, timing
   admission from the independent slot clock, the exact preceding frame,
   aggregate counts, zero reads during denial, hardware identity and
   accounting. Preserve raw traces, manifests and distribution tables
   separately from the repository.

## Limits and review decision

This is an opt-in standalone Windows path. Automatic capacity monitoring
needs usable PDH and DXGI readings and an unambiguous hardware adapter.
Other platforms keep manual controls. There is no automated calibration
in a headless process or EditorHost. The graphics driver and the host
can still stall. Monitoring is asynchronous and does not predict the
cost of a new frame.

The tests measured offscreen Vulkan service on one PC per card. CPU,
memory, driver, desktop traffic and clocks differ. Enabling timestamps
can affect behavior. The frame timer is a qualification tool and cannot
represent a particular game's presentation or multiplayer latency.
The test harness deliberately retires owners once. A continuously
visible world can retain its previous partition for its entire lifetime.
Do not promise the settled gains before a natural re-entry or use this
evidence to change the default.

Only the local test channel was exercised. An installed compatible library
can retain a single four-byte record in memory when requested. There is
no service endpoint, queued retry, local spool, calibration upload, remote
profile or population tuning. An external relay, collector and retention
policy would need separate privacy review before any network trial.
