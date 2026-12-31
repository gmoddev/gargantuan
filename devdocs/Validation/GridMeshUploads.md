---
status: validation
owner: engine-tests
date: 2026-12-29
source_base: 92a66189009e73419d9535be2d14e961871767ca
---

# Incremental grid uploads under sustained mining

**The four-page edit now transfers 3.12 MB, down from 6.15 MB.**
In the [matched 4K cases](#4k-edit-frames), every junction edit
finished within the 60 Hz budget on both cards. Some still missed
120 Hz. [Four hours of active edits](#four-active-hours-on-each-physical-card)
per host showed stable throughput and [bounded resource counts](#memory-and-ownership-over-four-hours).
[Rare late frames](#latency-and-individual-stalls) and a [deferred
upload cost](#isolating-the-frames-after-an-edit) remain relevant.

## Why measure this path

The [original physical qualification](GridHardwareQualification.md) measured
6.15 MB per edit across a page junction and 1.56 MB for the same two brushes
inside a page. The page builder must re-evaluate both sides of a seam. A
change in the number of visible faces can also move later vertices and reverse
index winding. The question was how much of each validated replacement the
backend actually had to upload.

## What the comparison measures

One 64 × 64 PixelGrid board and a separate 64 × 64 × 8 BlockGrid quarry
share the camera. On every eighth frame, each owner receives a revision-
checked edit through the mutation gateway. An edit frame means two transactions
and 128 changed cells for the paired brush, or two cells for the point test.
The brush alternates removal and restoration. An interior cut touches one
32-cell page per owner. A junction cut spans four per owner. The point case
touches (31, 31, −1) on each owner and can expose neighbors across two page
edges. The camera moves between near and distant tiers every 128 frames.
With the visual policy disabled, these owners use one fine mesh apiece.
With it enabled, both paged extraction and optional distant variants participate.

The timing runs use a physical Vulkan device and an offscreen SDL draw with
a completion fence. The driver name, Vulkan physical-device type, vendor, device
ID, node mask and DXGI adapter LUID must agree. A software adapter cannot qualify.
The two cards are on different hosts. Compare builds **within** a host.

- Frame time includes the edit, publication, draw and explicit completion wait.
  CPU time subtracts just that final wait and can include driver blocking.
  The transfer timer includes mesh conversion, staging, recording and submitting
  the copy pass. The submit timer covers the later graphics queue submission.
- [GridStamps](../../tests/blockgrid/hardware/GridStamps.inl) records distinct
  timestamp pairs for graphics and vertex/index uploads. The copy interval
  starts just before the first native buffer copy and ends with its command
  buffer. The graphics interval starts before the first render pass and ends
  with the graphics command buffer. Barriers, scheduling and overlap affect
  both. Adding these intervals to CPU time would double count work.
- The byte counter sums native copy sizes. These include alignment and any
  unchanged data inside a changed interval. They measure requested transfers
  without estimating PCIe traffic. Publication budgets continue to charge
  full CPU payloads. MB denotes 10⁶ bytes and MiB denotes 2²⁰ bytes.
- [CompareMeshes](../../tests/blockgrid/hardware/CompareMeshes.py) checks
  the plan arguments, adapter, occupancy, cold mesh bytes, every warm and
  measured frame's camera distance, signed changes, pass and draw counts,
  triangles, selected variants, mesh events, lights and recovery flags.
  It checks renderer bytes against the Vulkan copy ledger and compares RGB
  hashes between builds on each host. Timings pool equal-length repeats
  using nearest rank. Counts over 16.67 and 8.33 ms use the exact 60 and
  120 Hz periods. Tails on the edit frames and across all frames differ.
- [GridVisual](../../tests/blockgrid/hardware/GridVisual.hpp) compares an
  independent fine-only viewport with the tested viewport. Near and distant
  images must restore exactly after placement. A separate comparison against
  the original build catches defects common to both viewport paths.

## Measured result

At a four-page junction, average vertex and index transfers fell **49.2%**.
With distance LOD enabled, edit-frame p95 fell **23.1% on the GTX** and
**47.5% on the RX**. The same change cut 35.1% of bytes for the interior
brush and 66.3% for a single-cell edit on each owner. None of the 384
junction edits per host exceeded 16.67 ms on the combined build.
The 8.33 ms budget remains a problem at junctions.

The original renderer is the production code from `92a661890` with the
measurement harness through `52aa31e53`. The buffer-only step is
`63b3b730e`. The combined step adds the fine-geometry change in
`dc10a6d2e`. An inventory of 1,962 source, test and build paths matched
each corresponding Git tree. Each host used the same worker-built Windows
Release binaries for a given step, built with MSVC 14.51.36231, CMake
3.31.10 and Ninja. Both used the same instrumented SDL and prebuilt shaders.

| Host | Processor | Vulkan device | Windows 11 build | Driver | Timestamp period |
| --- | --- | --- | --- | --- | --- |
| GTX | Ryzen 9 5900X | GeForce GTX 1650 SUPER | 26200 | 32.0.15.9186 | 1 ns |
| RX | Ryzen 9 7950X3D | Radeon RX 7900 XT | 26300 | 32.0.32031.5009 | 10 ns |

### Identical work and images

Each build completed 82 cases per host. The 72 timing traces contributed
46,848 measured frames and 9,216 warmup frames. Nine visual cases contributed
84 RGB readbacks. The final case exercised 16 complete renderer lifetimes.
For each card independently, the two optimized builds matched the original
on the geometry and event fields listed above and all 84 RGB hashes.
The timing traces agreed with the native copy ledger on every measured
and warmup frame. The restart case has a separate set of lifetime checks.

In one earlier measurement attempt the wrapper requested timing fields
missing from the restart summary. The renderer finished its loops but the
wrapper failed. The harness now records actual restart frame timings and
checks the frame ceiling before marking completion. Both hosts reran the
full reference set. The incomplete attempt contributes no timing data.

### 4K edit frames

Each row pools three runs with 128 measured edit frames apiece. The arrow
goes from the original to the combined build. Bytes are means. Wall times
are in ms. Misses count edit frames above each budget. Mixed alternates
junction and interior brushes. The point workload changes one cell per
owner. The isolated brush cases always mine and restore the same size area.

| Host | Edit | LOD | Bytes per edit | Wall p95 | Wall p99 | Miss 60 | Miss 120 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | Junction | On | 6,146,720 → 3,120,192 | 12.31 → 9.47 | 13.63 → 9.85 | 0 → 0 | 384 → 229 |
| GTX | Junction | Off | 6,119,168 → 3,455,052 | 17.48 → 10.22 | 17.92 → 11.08 | 72 → 0 | 384 → 369 |
| GTX | Interior | On | 1,556,032 → 1,010,565 | 5.61 → 4.13 | 6.50 → 4.81 | 0 → 0 | 1 → 0 |
| GTX | Interior | Off | 6,119,168 → 3,455,052 | 17.55 → 9.90 | 17.99 → 10.54 | 94 → 0 | 384 → 341 |
| GTX | Point | On | 4,625,292 → 1,559,630 | 9.75 → 7.70 | 10.42 → 8.09 | 0 → 0 | 275 → 2 |
| GTX | Point | Off | 6,130,648 → 3,448,544 | 17.45 → 10.01 | 18.59 → 10.50 | 126 → 0 | 384 → 367 |
| GTX | Mixed | On | 3,851,376 → 2,065,379 | 12.28 → 9.21 | 13.84 → 10.05 | 0 → 0 | 192 → 164 |
| GTX | Mixed | Off | 6,119,168 → 3,455,052 | 17.68 → 10.09 | 18.49 → 10.67 | 144 → 0 | 384 → 374 |
| RX | Junction | On | 6,146,720 → 3,120,192 | 18.11 → 9.52 | 22.26 → 9.99 | 186 → 0 | 384 → 321 |
| RX | Junction | Off | 6,119,168 → 3,455,052 | 17.15 → 8.64 | 20.17 → 9.23 | 23 → 0 | 384 → 68 |
| RX | Interior | On | 1,556,032 → 1,010,565 | 6.34 → 4.03 | 6.76 → 4.30 | 0 → 0 | 1 → 0 |
| RX | Interior | Off | 6,119,168 → 3,455,052 | 16.59 → 9.48 | 21.01 → 10.94 | 19 → 0 | 384 → 116 |
| RX | Point | On | 4,625,292 → 1,559,630 | 14.13 → 7.17 | 16.32 → 7.93 | 3 → 0 | 384 → 1 |
| RX | Point | Off | 6,130,648 → 3,448,544 | 16.73 → 8.55 | 22.90 → 8.89 | 23 → 0 | 384 → 46 |
| RX | Mixed | On | 3,851,376 → 2,065,379 | 17.47 → 9.79 | 19.42 → 10.67 | 94 → 0 | 194 → 183 |
| RX | Mixed | Off | 6,119,168 → 3,455,052 | 17.50 → 8.66 | 19.44 → 9.06 | 26 → 0 | 384 → 59 |

Each cell below reports p95 / p99 in ms. CPU includes submission. Copy
and graphics are separately timestamped GPU intervals.

| Host | Edit | LOD | CPU before | CPU after | Graphics before | Graphics after | Copy before | Copy after |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | Junction | On | 12.21 / 13.02 | 8.69 / 9.10 | 1.85 / 2.26 | 1.19 / 2.05 | 0.54 / 0.77 | 0.32 / 0.36 |
| GTX | Junction | Off | 15.71 / 16.53 | 8.96 / 9.61 | 1.90 / 2.22 | 1.24 / 1.99 | 1.41 / 1.42 | 0.45 / 0.47 |
| GTX | Interior | On | 4.71 / 5.37 | 3.01 / 3.25 | 1.38 / 2.15 | 1.26 / 2.28 | 0.13 / 0.14 | 0.10 / 0.10 |
| GTX | Interior | Off | 15.87 / 16.62 | 8.50 / 8.89 | 2.10 / 2.23 | 1.19 / 2.03 | 1.41 / 1.43 | 0.43 / 1.32 |
| RX | Junction | On | 18.10 / 22.26 | 9.51 / 9.99 | 0.31 / 0.37 | 0.31 / 0.31 | 0.31 / 0.41 | 0.21 / 0.24 |
| RX | Junction | Off | 17.14 / 20.16 | 8.16 / 8.60 | 0.31 / 0.39 | 0.31 / 0.31 | 0.31 / 0.39 | 0.20 / 0.23 |
| RX | Interior | On | 6.33 / 6.76 | 4.03 / 4.30 | 0.31 / 0.31 | 0.31 / 0.31 | 0.10 / 0.14 | 0.07 / 0.09 |
| RX | Interior | Off | 16.58 / 21.00 | 8.93 / 10.54 | 0.31 / 0.40 | 0.31 / 0.32 | 0.32 / 0.52 | 0.25 / 0.31 |

### What changed the cost

[Buffer reuse](../CurrentArchitecture/RenderingFoundation7MeshRecovery.md#incremental-blockgrid-uploads)
removes ten vertex and ten index allocations on the steady junction edit.
After reuse, most copies still issue because compact face lists shift on
removal. The smaller ranges reduce bytes substantially. The engine still
builds and validates an entire CPU mesh. The second change uses
[local occupancy](../CurrentArchitecture/BlockGridStorage.md) for built-in
cubes, avoiding repeated field searches without changing iteration or
the fallback for custom geometry.

[MeshProvider](../../src/render/MeshProvider.cpp) keeps eligible buffers
only until the end of the incremental publication. [GpuMesh](../../src/render/GpuMesh.cpp)
compares packed vertices and indices, including their winding, before
uploading one aligned changed interval per affected buffer.
[BlockGridPublication](../../src/render/BlockGridPublication.cpp)
resolves internal cube faces in the current leaf. All three changes
operate downstream of authoritative edits, revision checks, storage
and replication.

These are medians in ms for the junction cases. New V counts new vertex
buffers per edit. Copies counts average native vertex and index writes.
The individual medians need not sum to the median frame.

| Host | LOD | Build | Edit | Publish | Project | Transfer | Submit | Fence | Wall | New V | Copies |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | On | Original | 0.062 | 5.499 | 0.283 | 3.453 | 1.702 | 0.004 | 11.091 | 10.00 | 20.0 |
| GTX | On | Buffers | 0.063 | 5.565 | 0.284 | 2.310 | 0.738 | 0.459 | 9.587 | 0.00 | 19.5 |
| GTX | On | Both | 0.060 | 4.521 | 0.284 | 2.280 | 0.701 | 0.467 | 8.491 | 0.00 | 19.5 |
| GTX | Off | Original | 0.063 | 11.081 | 0.369 | 2.747 | 0.516 | 1.017 | 16.000 | 2.00 | 4.0 |
| GTX | Off | Buffers | 0.063 | 11.169 | 0.360 | 2.155 | 0.019 | 1.181 | 15.264 | 0.00 | 4.0 |
| GTX | Off | Both | 0.060 | 4.977 | 0.364 | 2.325 | 0.020 | 1.106 | 9.104 | 0.00 | 4.0 |
| RX | On | Original | 0.070 | 4.948 | 0.250 | 6.311 | 4.985 | 0.005 | 16.634 | 10.00 | 20.0 |
| RX | On | Buffers | 0.066 | 4.925 | 0.255 | 2.249 | 1.905 | 0.004 | 9.623 | 0.00 | 19.5 |
| RX | On | Both | 0.065 | 4.087 | 0.255 | 2.367 | 1.932 | 0.004 | 8.815 | 0.00 | 19.5 |
| RX | Off | Original | 0.076 | 10.509 | 0.250 | 3.303 | 0.727 | 0.005 | 15.008 | 2.00 | 4.0 |
| RX | Off | Buffers | 0.072 | 10.390 | 0.261 | 2.226 | 0.025 | 0.487 | 13.601 | 0.00 | 4.0 |
| RX | Off | Both | 0.068 | 4.755 | 0.266 | 2.161 | 0.023 | 0.430 | 7.865 | 0.00 | 4.0 |

The largest RX gain on the paged path came from time spent in transfer
and graphics submission. Median driver submission stayed higher with
paging enabled than with one mesh per owner. The timed graphics commands
did little of the work saved. On the GTX some submission time moved into
the explicit fence wait. Neither result identifies a specific driver
mechanism. With LOD disabled, the largest remaining gain came from CPU
publication on both hosts.

### Controls and tails

With LOD enabled, the table below pools **all** measured frames, including
frames without an edit. Motion uses the paired 4K scene without edits.
1080p and 1440p use the paired junction. Board and quarry exercise each
owner alone at 4K. The 96 × 96 case alternates brushes at 1080p.

| Host | Control | Frames | Wall p95 | Wall p99 | Graphics p95 | Miss 60 |
| --- | --- | --- | --- | --- | --- | --- |
| GTX | Motion | 3072 | 1.45 → 1.39 | 2.10 → 2.09 | 1.21 → 1.10 | 0 → 0 |
| GTX | 1080p | 1152 | 11.24 → 8.12 | 11.82 → 8.67 | 0.46 → 0.47 | 0 → 0 |
| GTX | 1440p | 1152 | 11.19 → 8.32 | 12.09 → 8.80 | 0.71 → 0.74 | 0 → 0 |
| GTX | Board | 1152 | 6.06 → 4.31 | 6.71 → 5.07 | 0.93 → 0.99 | 0 → 0 |
| GTX | Quarry | 1152 | 7.68 → 6.51 | 8.51 → 7.19 | 1.06 → 1.10 | 0 → 0 |
| GTX | 96 × 96 | 1152 | 10.90 → 7.43 | 12.35 → 8.04 | 0.58 → 0.59 | 0 → 0 |
| RX | Motion | 3072 | 0.52 → 0.47 | 0.63 → 0.61 | 0.29 → 0.29 | 0 → 0 |
| RX | 1080p | 1152 | 16.89 → 9.26 | 17.79 → 9.90 | 0.11 → 0.11 | 80 → 0 |
| RX | 1440p | 1152 | 17.20 → 9.10 | 18.02 → 9.46 | 0.15 → 0.16 | 105 → 0 |
| RX | Board | 1152 | 8.56 → 3.84 | 9.16 → 4.18 | 0.23 → 0.23 | 0 → 0 |
| RX | Quarry | 1152 | 10.01 → 5.73 | 10.54 → 6.05 | 0.23 → 0.23 | 0 → 0 |
| RX | 96 × 96 | 1152 | 15.93 → 8.27 | 17.11 → 9.04 | 0.13 → 0.13 | 26 → 0 |

In the original three repeats each of the 22 edit groups improved its
edit-frame p95 in every pair on both hosts. This includes LOD off.
Whole-trace p95 improved in 23 of 24 groups by median paired difference.
The motion-only LOD-off median difference was +0.040 ms GTX and +0.015 ms
RX. Individual groups of clean frames also varied, including +0.173 ms
GTX for the board-only LOD-on control and +0.079 ms RX for 1080p interior
with LOD off. These small absolute differences motivated a separate
alternating-order test.

### Alternating-order controls

Both hosts ran 10 cases in four matched pairs. The candidate ran second
in pairs one and three, first in pairs two and four. Each trace contains
128 warmup frames and 1,536 measured frames. GPU queries were disabled
during these frames. Adapter verification still ran. The control kept
the CPU timers, per-frame CSV, rendering and explicit fence wait. The same
driver, adapter, camera, signed mutations and per-frame geometry were
required. The cases were selected to recheck the junction and the largest
clean-frame differences seen above. This selection limits inference beyond
the tested scenes.

All eight edit workloads reduced edit-frame p95 in each of the four pairs
on both PCs. Median paired differences in ms for the LOD-on 4K junction
were −3.103 GTX and −8.405 RX. Without edits, moving the camera over the
two owners changed p95 by +0.001 GTX and −0.040 RX with LOD off, and
+0.003 on each with LOD on. The earlier RX 1080p differences changed sign
between pairs. A background documentation check overlapped part of the
third pair on the RX.

One GTX exception recurred. Board-only 4K frames with no new mutation
had a median p95 difference of +0.120 ms across the four pairs, all
positive. Some frames still finished variant work. Distinguishing these
phases shows a mean 27,552 bytes on deferred upload frames in both builds.
On frames without a mutation or any mesh event, median per-run p95 rose
from 1.022 to 1.124 ms, including a fence wait that went from 0.939 to
1.027 ms. CPU p95 stayed near 0.090 ms. The complete eight-frame edit
cycle improved from 14.38 to 12.85 ms at p95. The smaller RX 4K
interior difference on unchanged frames also recurred (+0.015 ms median
paired p95).

### Isolating the frames after an edit

A follow-up enabled timestamps again and used four alternating pairs of
32 cycles each. Each row below covers 16,384 frames per build with LOD on
at 4K. The edit cadence and camera path stay fixed. Values are medians of
the four per-run percentiles in ms. The eight-frame column sums one
complete block before taking p95. Counts in the last column are totals.

| Host | Workload | Frame p95 | Frame p99 | Eight-frame p95 | Miss 120 |
| --- | --- | --- | --- | --- | --- |
| GTX | Board motion | 1.11 → 1.07 | 1.91 → 1.91 | 9.00 → 8.97 | 0 → 0 |
| GTX | Board junction | 5.79 → 4.09 | 6.43 → 4.68 | 14.55 → 12.75 | 17 → 0 |
| GTX | Both interiors | 4.63 → 3.38 | 5.37 → 3.99 | 14.10 → 12.95 | 1 → 0 |
| RX | Board motion | 0.48 → 0.50 | 0.60 → 0.62 | 3.14 → 3.26 | 0 → 0 |
| RX | Board junction | 8.45 → 3.54 | 8.98 → 4.00 | 12.77 → 7.83 | 991 → 0 |
| RX | Both interiors | 5.54 → 3.67 | 6.08 → 4.10 | 9.07 → 7.09 | 1 → 0 |

For the GTX board junction, p95 for actual edit frames fell from
6.70 to 4.95 ms, while the 2,048 deferred upload frames per build rose
from 1.77 to 2.35 ms. The median paired change in the deferred frame
was +0.388 ms, including +0.374 ms for the fence. The 12,288 pure
draws rose from 1.044 to 1.065 ms at p95 and changed by less than
0.002 ms at p99. Motion without editing showed no consistent GTX
slowdown. The small RX interior draw difference was mixed in this
follow-up. RX board motion was slower in three of four pairs and
changed by less than 0.001 ms at p95 for each of CPU and graphics
by median paired difference.

The GTX deferred-frame increase is a real cost in these runs. Shifting
work between submission and the fence is consistent with the timings.
They do not identify a particular driver cause. Retaining the change is
supported by lower end-to-end tails and cycle times for both edit
workloads, lower upload volume and no new deadline misses in these
controls. No extra waits or driver changes were introduced.

### Regression checks

The combined build passed all 25 selected native Windows CTests. These
cover field edits, collision, storage, bindings, picking, persistence,
multiplayer, streaming, GridWorkshop, both graphical grid views, renderer
instance records, mesh staging and native readback. A separate Clang 19
RelWithDebInfo worker build passed 16 headless grid CTests with AddressSanitizer,
leak detection and UndefinedBehaviorSanitizer. Five additional executions
of each of four tests passed (mixed grids, mixed LOD, render edits and
visual aggregation). The sanitizer runs do not cover the native GPU driver.
Fifteen in-memory negative controls changed one parity field each on
a warm, first or last frame. The comparison rejected every change and
accepted the unchanged 1,152-frame control.

The first CPU candidate failed to compile on MSVC because a nested lambda
used a local constant without capturing it. Giving the constant static
storage fixed the build. All combined results use the corrected binary.

## Longer runs

[GridSoak](../../tests/blockgrid/hardware/GridSoak.hpp) keeps one process and
renderer through four warmup loops, then repeats complete 128-frame cycles.
Half the edit frames cross the junction. Active throughput divides completed
paired edits by elapsed active wall time, including polling and sampling.
It excludes planned idle periods. The matched shorter runs use at least 54
active seconds per minute and keep the remaining interval for recovery.
The four-hour profile takes 240 separate windows of at least 60 **active**
seconds in one process. Its warmup, recovery and restart probes are separate.

Every interval ends in 16 settling frames, a two-second idle sample and eight
recovery frames. Every third interval and the last destroy both owners and
drain for 16 frames. All but the last rebuild both owners. The renderer is
destroyed once at the end. A different trace starts and destroys the whole
renderer and scene 16 times while keeping the process alive.

Per-frame data in the long runs feeds fixed histograms with 10 µs upper
edges, exact maxima and exact missed-budget counts. The four-hour mode
also accumulates whole-run histograms. Live memory observations are sampled
roughly every four seconds and at each phase transition. Process private
bytes, DXGI local and non-local usage, Vulkan allocator used and reserved
bytes, logical mesh ownership and pending work are different measurements.
Queue observations follow completion fences. Transient in-flight peaks can
be higher. Retained native allocation capacity and stable driver caches can
remain after removing both owners.

The sensor guard still checks every poll during endurance runs and records
three-second extrema, including minimum host memory. A stale progress
watchdog, per-frame and process deadlines, adapter, temperature, occupancy,
game and other-work safeguards remain active. A stopped trace is separate
evidence and contributes no time toward a successful continuous run.

The `Over33` column uses the exact 30 Hz period, 1000 / 30 ms. The
extra endurance counters use strictly over 50 and 100 ms. The minute
records retain separate maxima for the whole frame, CPU, graphics, copy,
publication, junction and interior. A whole-frame peak higher than both
edit peaks must be a frame without a new edit. Co-occurring peaks in
different timers can belong to different frames.

### Sustained before and after comparison

The GTX ran 36 windows on each build. The RX ran six. The original
short run used production code from `92a661890` and the first measurement
harness at `b655eb491`. The extended harness added separate endurance
and restart checks. Short runs kept their 54-second minimum, 128-frame
loop, brushes, timestamps and sampling schedule. All runs here predate
the independent four-hour clocks.

The wall p95 / p99 columns are medians of per-window percentiles in ms.
Misses count all frames across the run. Bytes per paired edit include
deferred uploads on other frames, which explains the difference from the
edit-only table. The combined build improved active throughput by 11.4%
on the GTX and 42.3% on the RX. Native bytes per edit fell by 45.8%.

| Host | Build | Active s | Frames | Paired edits | Edits/s | Bytes/edit | p95 / p99 | Miss 60 | Miss 120 | Miss 30 | Max ms |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | Before | 1,947.657 | 971,008 | 121,376 | 62.32 | 3,897,952 | 9.50 / 10.99 | 70 | 61,017 | 0 | 29.94 |
| GTX | After | 1,947.909 | 1,082,240 | 135,280 | 69.45 | 2,112,197 | 6.96 / 8.39 | 40 | 8,777 | 4 | 64.96 |
| RX | Before | 324.845 | 172,416 | 21,552 | 66.35 | 3,897,952 | 14.29 / 16.16 | 939 | 10,780 | 0 | 23.75 |
| RX | After | 324.441 | 245,120 | 30,640 | 94.44 | 2,112,056 | 7.17 / 8.56 | 0 | 3,316 | 0 | 13.21 |

The GTX candidate had four frames over 33.33 ms. The affected windows
were 12, 22, 25 and 33, each with one. The first three had both edit
maxima below 22 ms. The fourth included a 51.13 ms interior edit.
In each of those windows the CPU timer exceeded 40 ms while maximum
publication stayed under 6.1 ms, graphics under 14.4 ms and GPU copy
under 1.8 ms. The aggregate data cannot distinguish a CPU scheduling
delay from a driver stall. The reference had no frames over 33.33 ms.

Memory below is in MiB. The first six numeric columns describe samples
after both owners were removed. The slope is the median of pairwise
private-memory slopes per numbered interval. Two observations on RX
are insufficient to establish a trend. End values follow destruction of
the renderer. The last column comes from a separate 16-cycle restart
trace.

| Host | Build | Drains | Private range | MiB/min | Local range | Used | Reserved | End private | End local | Restart 16 private |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | Before | 12 | 333.62–337.16 | -0.0039 | 228.72–228.72 | 144.53 | 224.01 | 323.08 | 3.00 | 333.29 |
| GTX | After | 12 | 321.88–326.29 | 0.1253 | 228.72–228.72 | 144.53 | 224.01 | 312.35 | 3.00 | 323.87 |
| RX | Before | 2 | 433.07–434.36 | 0.4284 | 301.50–301.50 | 147.02 | 288.01 | 180.82 | 0.00 | 187.75 |
| RX | After | 2 | 357.36–358.17 | -0.2708 | 301.50–301.50 | 147.02 | 288.01 | 180.79 | 0.00 | 182.76 |

The GTX candidate's first and last drained private samples differed by
+2.50 MiB. On each host, the settled live buffers used 86,592 more native
bytes at peak. This difference disappeared after owner removal. All
drains returned to five meshes, 56 buffers and 15 native allocations.
Pending buffers, pending textures and submitted command buffers were
zero at those checkpoints. Use the longer runs below to judge persistence.

The 16 full renderer restarts exercised a separate lifetime. On the
combined build the first to last post-destruction private readings rose
from 304.89 to 323.87 MiB on GTX and from 182.65 to 182.76 MiB on RX.
The GTX first-five and last-five medians were 325.64 and 325.82 MiB.
Each restart left the same DXGI local and nonlocal readings on its host,
3.00 and 6.52 MiB on GTX and zero for both on RX. These are process
readings after renderer teardown. The sample does not identify which
allocator or driver retains memory.

The guard recorded the following temperature maxima in °C, memory in MiB,
minimum available host RAM and process-local budget, and high-water counts.
The VRAM sensor reports whole-device usage.

| Host | Build | Edge | Hot | VRAM temp | VRAM MiB | Free host | Private peak | Local peak | Budget min | Buffers | Pending queue |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | Before | 49 | — | — | 1383 | 17970 | 353.66 | 229.03 | 3,340.50 | 104 | 0 |
| GTX | After | 52 | — | — | 1383 | 17721 | 349.83 | 229.03 | 3,340.50 | 104 | 0 |
| RX | Before | 48 | 60 | 64 | 3035 | 17977 | 452.68 | 301.50 | 19,652.81 | 104 | 0 |
| RX | After | 48 | 59 | 64 | 3000 | 17707 | 381.39 | 301.50 | 19,652.81 | 104 | 0 |

### Four active hours on each physical card

Both sessions ran concurrently on 2026-12-29. One process per host
completed all 240 active windows without a stop, retry, device change or
full resync. Each launched after the matched runs and an independent
one-window probe. No earlier frames count toward the four hours.
The engine, SDL and 33 precompiled shaders on both PCs came from one
Windows Release package at `dc10a6d2e`. The executable SHA-256 was
`53b3bb1f2275c769b8a7a97eadc2a1f9346fe38d7b72c62969ba95ff9d48d796`.
The package file manifest SHA-256 was
`a0a2766692eedd23817ceed921e54d41a2a7aed44ea8ef1fd7742874823319c9`.

Run `GTX240a` matched vendor/device 4318/8583 and `RX240a` matched
4098/29772, both discrete Vulkan devices with matching Windows adapter
identities. Start times are in UTC. Elapsed seconds include warmup,
recovery, owner removal, reconstruction and final renderer teardown.
The active clock rounded up to the end of a complete 128-frame cycle in
each window. TB uses decimal units and counts command sizes.

| Host | PID | Start UTC | Active s | Elapsed s | Frames | Paired edits | Edits/s | Bytes/edit | TB copied |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | 34032 | 11:51:24 | 14,428.799 | 14,933.672 | 7,999,104 | 999,888 | 69.30 | 2,112,191 | 2.1120 |
| RX | 8824 | 11:51:28 | 14,420.289 | 14,911.422 | 11,026,816 | 1,378,352 | 95.58 | 2,112,128 | 2.9113 |

The two runs exercised 304,414,720 cell changes in 2,378,240 pairs of
transactions. A pair averaged 19.75 vertex and index copy commands
including deferred work. Unlike the per-edit budget charged at publication,
the copy ledger reflects the actual ranges recorded for the GPU.
Throughput including planned recovery fell to 66.96 and 92.44 paired
edits per wall second respectively.

Each active window had ten logical mesh replacements per paired edit
on average, including deferred variants. GTX created 4,125,249 new
vertex/index buffer pairs for 9,998,880 replacements. RX created
5,686,413 for 13,783,520. Across the two runs, 58.74% of replacements
needed no new pair. In the original shorter runs every replacement
required a fresh pair. These count creation calls at the SDL boundary.
An underlying driver allocation can serve many buffers.

### Latency and individual stalls

The table pools the whole four hours from the last `Cumulative.csv`
row. Entries are p95 / p99 in ms. The guard prints the highest single
window's p95 for each timer, which was 7.43 ms GTX and 7.49 ms RX for
wall time. These values serve a different purpose from the pooled tails.
The copy histogram includes only frames with copies. Junction and
interior refer to edit frames. CPU excludes the explicit completion
wait. Graphics and copy timings are device timestamps.

| Host | Frame | CPU | Graphics | Copy | Publish | Junction | Interior |
| --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | 6.84 / 8.21 | 6.29 / 7.58 | 1.15 / 1.98 | 0.28 / 0.28 | 3.57 / 4.49 | 8.82 / 9.50 | 4.36 / 4.97 |
| RX | 7.04 / 8.39 | 7.03 / 8.38 | 0.30 / 0.31 | 0.18 / 0.20 | 3.05 / 3.86 | 8.98 / 9.64 | 3.75 / 4.21 |

The final three columns below partition **only** missed 30 Hz periods.
For each window, a junction or interior maximum above the budget proves
at least one late edit of that type. A wall maximum above both proves a
late frame without a new edit. When both edit maxima are below budget,
all misses in that window were on frames without a new edit. The rest
remain unknown.

| Host | Miss 120 | Miss 60 | Miss 30 | Over 50 ms | Over 100 ms | Max ms | Edit | No new edit | Unknown |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | 67,322 | 8 | 7 | 2 | 0 | 58.85 | 5 | 2 | 0 |
| RX | 120,193 | 46 | 18 | 11 | 3 | 142.33 | 5 | 0 | 13 |

- GTX missed 60 Hz in six windows, numbered 63, 89, 91, 98, 104 and 105.
  The 58.85 ms peak in window 105 had no new edit. Both edit maxima
  were below 13 ms. Across the affected windows, maximum publication
  stayed below 6 ms, graphics below 5.41 ms and GPU copy below 1.37 ms.
- RX missed 60 Hz in just three windows, 58, 129 and 202, with 17, 17
  and 12 late frames respectively. Peak CPU times were 142.33, 105.66
  and 80.96 ms. Publication peaked at 103.48, 55.73 and 52.63 ms.
  Graphics stayed below 0.69 ms and GPU copy below 0.54 ms. Peak reported
  competing GPU utilization around those windows was 2.15%.
- On both PCs the slow frames occurred after ordinary recovery as well
  as after rebuilding the owners. The records show long host-side
  intervals. They do not resolve thread scheduling, driver blocking or
  the precise contribution of publication to each individual stall.
  The 8.33 ms budget was missed by 0.84% of all GTX frames and 1.09%
  of all RX frames. On each host the junction p95 alone exceeds that budget.

### First and last half hour

Each row covers 30 active windows and ten owner drains. Times are
medians of per-window p95 / p99 in ms. Private and local are medians of
the post-drain process readings in MiB. Neither host had a late 60 Hz
frame in these intervals. The middle of the runs matters for the stalls.

| Host | Windows | Edits/s | Bytes/edit | Frame | CPU | Graphics | Junction | Miss 60 | Private | Local |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | 1–30 | 68.72 | 2,112,172 | 7.04 / 8.49 | 6.53 / 7.92 | 1.15 / 1.98 | 9.01 / 9.71 | 0 | 323.36 | 228.72 |
| GTX | 211–240 | 69.46 | 2,112,193 | 6.93 / 8.13 | 6.45 / 7.50 | 1.15 / 1.98 | 8.64 / 9.29 | 0 | 321.99 | 228.72 |
| RX | 1–30 | 95.55 | 2,112,113 | 7.20 / 8.56 | 7.20 / 8.55 | 0.30 / 0.31 | 9.19 / 9.75 | 0 | 359.46 | 301.50 |
| RX | 211–240 | 95.62 | 2,112,130 | 7.11 / 8.34 | 7.11 / 8.32 | 0.30 / 0.31 | 8.88 / 9.57 | 0 | 359.86 | 301.50 |

Active throughput changed by +1.08% on GTX and +0.07% on RX. Bytes per
edit changed by about +0.001% on each. Different numbers of complete
loops fit into an interval. These are observations on the two PCs and
do not establish a hardware-independent rate.

### Memory and ownership over four hours

Every third interval removed the grid owners. Each host completed
80 removals, 79 reconstructions and one final renderer teardown. The
range, first, last and slope columns describe process private memory
after owner removal. Slopes use the median of pairwise changes per
elapsed hour over all 80 observations and the last 40. Local and
nonlocal are DXGI process readings, used and reserved are Vulkan
allocator readings, and end values follow renderer teardown. Sizes
are in MiB.

| Host | Range | First | Last | MiB/h | Late MiB/h | Local | Nonlocal | Used | Reserved | End private | End local |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | 320.82–324.38 | 321.56 | 321.80 | -0.127 | -0.301 | 228.72 | 14.36 | 144.53 | 224.01 | 314.06 | 3.00 |
| RX | 357.32–362.16 | 359.00 | 358.92 | 0.123 | 0.510 | 301.50 | 0.36 | 147.02 | 288.01 | 190.70 | 0.00 |

First-to-last private differences were +0.24 MiB on GTX and −0.08 MiB
on RX. The first-to-last half-hour median differences were −1.37 and
+0.39 MiB. The positive RX slope over the last 40 drains stayed inside
the earlier observed range. The GTX increase seen in the shorter
comparison did not persist at that rate. Both hosts had a fixed native
allocation footprint after removal. There is no evidence here of
unbounded mesh accumulation. Allocator noise and the finite duration
limit sensitivity to a small or intermittent leak.

The live settled and drained counts were invariant. Staging, used and
reserved columns are MiB. Peak pending covers all sampled phases and
counts buffers, textures and submitted command buffers together.

| Host | Phase | Meshes | Buffers | Textures | Allocations | Staging | Used | Reserved | Peak pending |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | Settled | 21 | 104 | 9 | 31 | 6.006 | 156.524 | 230.008 | 0 |
| GTX | Drained | 5 | 56 | 9 | 15 | 0.009 | 144.530 | 224.010 | 0 |
| RX | Settled | 21 | 104 | 9 | 31 | 6.006 | 159.014 | 294.007 | 0 |
| RX | Drained | 5 | 56 | 9 | 15 | 0.009 | 147.019 | 288.010 | 0 |

The guard saved compact three-second checkpoints. Samples count the
separate renderer and process memory inventories. Temperatures are
maxima in °C. Free host is minimum available system memory in MiB.
DXGI share is peak process-local usage divided by the contemporaneous
budget. Dashes indicate sensors absent from the captured device data.

| Host | Polls | Checkpoints | Samples | Edge | Hot | VRAM temp | VRAM MiB | Free host | DXGI share | Private peak | Local peak |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| GTX | 81,399 | 4,788 | 4,480 | 57 | — | — | 1,383 | 17,927 | 6.86% | 348.96 | 229.03 |
| RX | 121,853 | 4,874 | 4,480 | 44 | 55 | 60 | 3,008 | 17,324 | 1.53% | 385.90 | 301.50 |

The two hosts used the same hidden, offscreen path. These runs exercise
real edit transactions, mesh publication and GPU lifetime. They exclude
display pacing, player input, multiplayer transport and arbitrary content.
The explicit completion wait is stricter than ordinary frame overlap.
This qualification supports the tested working set and workload.

## Follow-up on rare GTX stalls

The four stalls in the shorter optimized run warranted a separate
frame-level check. Both four-hour runs finished first. A temporary test
patch kept at most 128 misses plus the slowest frame per window, with
the most recent passing observation at the same phase when available.
The counters reconciled all 136 misses. Each process used the 4K mixed
scene, LOD on and 18 short windows, each with at least 54 seconds of
active input. The first and last processes used the original renderer.
All observations in this section are separate from the qualification
above. They do not locate the cause of any particular four-hour stall.

| GTX run | Frames | Edits/s | Miss 60 | Over 33.33 ms | Over 50 ms | Peak ms |
| --- | --- | --- | --- | --- | --- | --- |
| SpikeA1 original | 485,376 | 62.32 | 45 | 1 | 1 | 57.22 |
| SpikeB1 combined | 537,856 | 69.01 | 26 | 3 | 2 | 52.77 |
| SpikeB2 combined | 536,832 | 68.88 | 32 | 10 | 5 | 78.04 |
| SpikeA2 original | 480,896 | 61.69 | 33 | 0 | 0 | 26.12 |

The combined build had fewer late frames overall and more severe
outliers. In an exploratory split, 66 of 78 original misses and 38
of 58 combined misses occurred in the first 128 frames after recovery.
None of those exceeded 33.33 ms. The final fence wait was the largest
CPU-side interval in 59 of those 66 original misses and all 38 combined
misses. The short plan has a final idle gap
before the next minute. Median sampled GPU clock was 345 MHz before
input resumed and 1,935 MHz during steady activity. Sensor polls cannot
identify the clock on a specific frame. The four-hour plan omits that
extra gap because each input window already lasts at least a minute.

For all 32 later misses, the preceding passing frame at that camera and
edit phase had equal native copy bytes and mesh creation count. The
largest increase in each case was the host mesh timer in
[Renderer.cpp](../../src/render/Renderer.cpp). The one severe original
event was a junction placement. The combined build had one severe
junction cut and twelve severe frames with no new edit. Those twelve
each created two meshes and copied 26,240–34,112 bytes. The GPU copy
interval stayed below 0.009 ms. The host mesh interval ranged from
35.24 to 73.30 ms, versus 0.15–0.21 ms in the matched controls.

The result flags a possible tail regression. It does not establish a
new failure mode specific to buffer reuse. The original renderer also
stalled, events clustered by run and the trials share one host. Neither
a large copy nor a slow graphics pass explains the twelve small-upload
events. A CPU timer includes time spent waiting or descheduled. For
the 13 severe combined events, the median ratio to control was 23.5
for elapsed time and 1.21 for the thread cycle count. These ratios
describe the same frame pairs. The cycle count cannot identify a
scheduling or driver cause.

### Transfer-buffer creation on GTX

Two separate diagnostic executables added ten host timers inside mesh
transfer. They ran for twelve short windows each, combined then original.
The test also retained frames 1,024–1,151 of each window, one full camera
cycle independent of the timing threshold. Each build therefore sampled
96 junction and 96 interior edits in these fixed cycles. Timing probes can
change performance. Neither executable contributed to the earlier results.

The combined diagnostic, FineB, had three frames over 33.33 ms. Each
paired control was one 128-frame camera cycle earlier in the same window.
Each had equal upload bytes and mesh creation count. The stage columns
sum time inside `SDL_CreateGPUTransferBuffer` on the renderer thread for
the frame. Times are in ms.

| Window / frame | Work | Bytes | Wall | Prior wall | Stage | Prior stage | Mesh submit | GPU copy |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 4 / 10,040 | Interior place | 1,051,120 | 39.19 | 3.11 | 34.965 | 0.111 | 0.027 | 0.099 |
| 8 / 26,768 | Interior mine | 1,066,280 | 42.56 | 3.94 | 39.153 | 0.114 | 0.038 | 0.100 |
| 11 / 28,705 | Deferred | 34,112 | 53.56 | 2.20 | 51.247 | 0.136 | 0.025 | 0.009 |

The [hardware profile](../../tests/blockgrid/hardware/Profile.cmake)
checks the Vulkan backend in the [pinned SDL tree](https://github.com/libsdl-org/SDL/tree/f87239e71e42da91ca317a12eefb82cfbf3393eb).
In its `SDL_gpu_vulkan.c`, `VULKAN_CreateTransferBuffer` (lines 7014–7027)
requests a dedicated allocation per transfer buffer.
`VULKAN_INTERNAL_BindResourceMemory` (lines 1951–2150)
skips the free-region search and allocates while holding the allocator
lock. Buffer construction includes initial Vulkan mapping for host-visible
memory. The timer for the later SDL map call is separate. These intervals
locate the delay at the API boundary. They cannot separate device allocation,
initial mapping, binding, mutex contention or thread scheduling.

FineB ran 360,320 frames with 18 misses at 60 Hz. The original
diagnostic, FineA, ran 323,840 frames with 23 misses at 60 Hz, no frames
over 33.33 ms and a 25.40 ms peak. The four combined misses and two
original misses with matched controls all showed their largest increase
in transfer-buffer creation. For those two original misses, it rose
from 0.79 and 0.80 ms to 7.06 and 8.18 ms. This is a shared source of
delay in these samples. The observed severity differs.

The fixed cycles show where reuse helped. Medians below are milliseconds
per frame, original then combined. **Stage seen** counts frames with
nonzero transfer-buffer creation time. Pack includes allocating and
constructing the CPU mesh. The timings are nested inside transfer and
must not be added to the frame.

| Work | Frames/build | Transfer | Pack | Stage creation | Stage seen | Mesh submit |
| --- | --- | --- | --- | --- | --- | --- |
| Junction | 96 | 2.439 → 1.527 | 1.097 → 1.109 | 0.770 → 0.000 | 96 → 24 | 0.042 → 0.036 |
| Interior | 96 | 0.726 → 0.526 | 0.284 → 0.282 | 0.275 → 0.116 | 96 → 96 | 0.023 → 0.023 |
| Deferred | 288 | 0.160 → 0.162 | 0.006 → 0.006 | 0.108 → 0.112 | 288 → 288 | 0.020 → 0.020 |

The best next experiment is a bounded shared transfer for small meshes
created without a retiring partner. Count dedicated allocations and late
frames separately. Before retaining a change, compare alternating runs,
verify readback across queued replacements, and require bounded staging
capacity and a clean owner drain. These traces do not justify changing
the GPU driver, increasing frame deadlines or retaining unbounded spares.
The RX stalls still need their own frame-level evidence.

The companion evidence contains the temporary patches and plans in
`Stall` and `Fine`, plus the raw ledgers and offline replay scripts.
Use the same two revisions and apply the appropriate observation patch
to each clean source independently. The ten-timer patches already
include the frame ledger. Keep all of them out of the qualified build.

## Reproduction

Use the [remote build and kit instructions](GridHardwareQualification.md)
with the same opt-in Windows profile, pinned SDL, Release toolchain and
prebuilt shaders. Run each build on a quiet worker in a private workspace.
Generate plans once. Use distinct directories per build, card and attempt.
Run each plan through the guard and review a stop before continuing.
Choose `Nvidia` on the GTX host and `Amd` on the RX host. The optional
`--attended` switch requires the desktop user's authorization and changes
only the ordinary input check.

```powershell
$Tools = 'tests/blockgrid/hardware'
python -B "$Tools/TracePlans.py" Plans --mesh
python -B "$Tools/RunHardware.py" Nvidia Kit Before Plans/Restarts.json
python -B "$Tools/RunHardware.py" Nvidia Kit Before Plans/Point.json
python -B "$Tools/RunHardware.py" Nvidia Kit Before Plans/Pictures.json
python -B "$Tools/RunHardware.py" Nvidia Kit Before Plans/Edit4KR1.json
python -B "$Tools/RunHardware.py" Nvidia Kit Before Plans/ControlR1.json
```

Complete all three numbered Edit4K and Control groups on each build.
For the long comparison use GTX.json or RX.json in a new folder for each
build. Use EnduranceProbe.json separately before FourHours.json. Keep the
same final executable, SDL library and shaders for both endurance hosts.

The two supplementary checks use the same runner. Each JSON row contains
the case name, scene, action, width, side, LOD, cycles, timing, columns and
lights. Give each case a unique name. Set columns to 1 and lights to 0.
Use the following order for pairs one and four and reverse it for two
and three. Run the original first in pairs one and three. The evidence
archive includes the exact lists under `Control10` and `Steady`.

- Query-disabled cases use 12 cycles and `control`. In order, use mixed
  motion at 3840 with LOD off then on, mixed seam at 3840 on, mixed inside
  at 1920 off, mixed burst at 1920 on with side 96, mixed seam at 3840 off,
  mixed inside at 3840 on and 1920 on, flat seam at 3840 on and mixed seam
  at 1920 off. All other sides are 64.
- Longer traces use 32 cycles and `stamps`, width 3840, side 64 and LOD on.
  The three cases are flat motion, flat seam and mixed inside.

```powershell
python -B "$Tools/AnalyzeHardware.py" Before.csv Before
python -B "$Tools/AnalyzeHardware.py" After.csv After
python -B "$Tools/CompareMeshes.py" Before After Paired.csv Plans/Pictures.json Plans/Point.json `
  Plans/Edit4KR1.json Plans/Edit4KR2.json Plans/Edit4KR3.json `
  Plans/ControlR1.json Plans/ControlR2.json Plans/ControlR3.json
```

The [staging readback tests](../../tests/RendererMeshBackingChecks.hpp)
queue snapshots across retirements before waiting on their fences. They check
packed vertex and index bytes, growth, shrink, equal bounds, staging options,
packet limits, failure and recovery. The [grid coverage oracle](../../tests/blockgrid/MixedGridLodTests.cpp)
computes expected unit faces through authoritative cell lookups at negative
coordinates, inside cavities and across the origin.

## Design references

- [SDL_UploadToGPUBuffer](https://wiki.libsdl.org/SDL3/SDL_UploadToGPUBuffer)
  and its [Japanese manual entry](https://maruhiro-ver0.github.io/sdl3manual-ja/SDL_UploadToGPUBuffer.html)
  describe destination cycling and overwriting. The Japanese entry is a
  translation of the same contract.
- [SDL GPU API Concepts: Data Transfer and Cycling](https://moonside.games/posts/sdl-gpu-concepts-cycling/)
  distinguishes CPU writes to transfer memory from ordered GPU commands.
  The backend cycles the mapped source and preserves the current destination
  for partial writes. The pinned SDL Vulkan implementation and native readback
  tests determine applicability here.
- [内存传输 – Vulkan 指南](https://guide.vulkan.net.cn/docs/chapter-5/memory_transfers/)
  separates CPU-visible staging from the device buffers.
  [Vulkan API и асинхронность. Введение. Требования к архитектуре](https://habr.com/ru/articles/1011504/)
  distinguishes GPU ordering from host fence waits. These explain the
  measurement boundaries. All performance values come from this engine.
