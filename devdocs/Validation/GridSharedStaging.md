---
status: validation
owner: engine-tests
date: 2026-12-30
source_base: 416236e484292e268a49c4cdfbb72395b7097049
---

# Shared staging and mixed grid frame times

**Unpaced 4K junction edits over 8.33 ms fell from 618 to 3 on the
GTX 1650 SUPER and from 694 to 1 on the RX 7900 XT**, out of 2,048
edits on each build. Neither machine sustained the complete 120 Hz
junction test across both timing modes. Late slots with GPU timestamps
were 162 and 2 per 6,144 respectively. Without timestamps they were
235 and 18. On a moving board, p95 for the combined edit and following
frame improved from 6.75 to 5.36 ms on the GTX and from 6.79 to
4.88 ms on the RX. A distinct RX CPU stall remains unattributed.

## Implementation and checks

The [previous upload path](GridMeshUploads.md) reused compatible destination
buffers and copied changed ranges. New small meshes could still create a
transfer object each time. That mattered on frames after a fine mesh edit,
when the publisher refreshed the visual tiers.

- **359a29f45** gives each [local cache](../../src/render/MeshProvider.cpp)
  three lazy 64 KiB pages. A packet can use one page. Eligible incremental
  packets contain at most 32 creates and 32 removals. An immutable grid
  upload without retained staging can use at most 32 KiB of the page.
  A lone initial create keeps dedicated staging. After a multi-create
  packet starts sharing, later lone uploads can reuse the pool.
- [Recording](../../src/render/GpuMesh.cpp) maps once without cycling,
  writes four-byte aligned windows and unmaps before encoding copies.
  Copies precede same-packet patches. The existing transfer submission
  returns a fence. Only completed pages can be reused. Busy pages,
  insufficient space and oversized work fall back to dedicated transfers
  without a wait. Map and allocation errors propagate. A failed submit
  invalidates dynamic state. Removing the last local grid or tearing down
  the cache releases pages and fences through SDL. The 192 KiB bound covers
  logical shared staging per cache. Dedicated transfers, in-flight driver
  storage and destination buffers are accounted separately.
- **ef3eec6a9** uses one byte of hidden-face flags per cell to size eligible
  built-in fine [surfaces](../../src/render/BlockGridPublication.cpp) with
  512 through 32,768 occupied cells. **2abbc45c1** packs vertices in place.
  A subsequent create may reuse a retired CPU array in the same packet
  only after both comparisons and donation of both GPU buffers. Spare
  capacity must fit within one eighth of the array.
- **925c7316e** skips repeated field queries across an absent leaf on that
  sizing path when the current leaf contains eight or more occupied cells.
  Present neighbors retain exact coverage checks. The edit gateway, field
  data, collision, replication and distance policy are unchanged.

On the remote Windows worker, 25 selected CTests passed, covering renderer,
workshop, streaming, persistence and mixed grid paths. The Vulkan LOD and
staging tests passed ten additional runs apiece.
[Readbacks](../../tests/RendererMeshBackingChecks.hpp) retain earlier
snapshots across replacements, compare actual vertex and index bytes,
exercise oversized uploads and page pressure, verify patch order and
check cleanup. The [surface oracle](../../tests/blockgrid/MixedGridLodTests.cpp)
compares ordered geometry against the general path, including negative
neighbors and the seven-to-eight-cell transition.

A separate worker harness forced busy fences, allocation and map errors
and a failed return after real submission. On the GTX, targeted MSVC
AddressSanitizer runs passed ten normal and ten injected iterations on
the mesh modules at 2abbc45c1, unchanged in 925c7316e. This covers those
host modules only. Linux Clang 19 AddressSanitizer and UndefinedBehaviorSanitizer
with leak detection passed 16 headless tests at 925c7316e and five further
iterations each of four grid tests. Evidence for device lifetime comes
from the Vulkan readbacks, pressure tests and resource counts.

## Measurement method

The primary scene moves the camera over a 64 × 64 PixelGrid board and
a separate 64 × 64 × 8 BlockGrid quarry. The brush edits each participating
owner every eighth frame, alternating mining and placement. Each junction
brush crosses four 32-cell pages per owner. The point test changes one cell
per owner. The board-only and LOD-disabled controls isolate different paths.
Each frame waits for completion offscreen. These results cover renderer
service, with no measurement of presentation, multiplayer latency or the
rest of a game loop.

Within each machine the four-way comparison rotates order over four rounds.
The first series compares the original **52aa31e53**, previous qualification
**416236e48**, staging alone **359a29f45** and sizing plus packing
**2abbc45c1**. The confirmation series replaces the staging-only slot with
the complete candidate **925c7316e**. Each series has its own controls.
The candidate release executable has SHA-256
`8894d25033fe190ee0936cfd6b680c6a90ce073afd15be2789c29b780df9323d`.
Operation probes and timer overlays are separate executables.

- Exclude 128 warm frames. Count all service misses using unrounded
  1000/120 and 1000/60 ms budgets. Short trials report medians of per-run
  nearest-rank percentiles. A setting passes the p99 criterion only when
  both all-frame and edit p99 fit the budget on **every** repeat. Count
  zero misses separately. Repeated frames within a trial are correlated.
- Measure edit frames, following frames with deferred work and the sums of
  the first two and all eight frames of a cycle. Rank each interval directly.
  The CPU figure includes synchronous calls and any preemption before the
  last wait. GPU intervals may overlap host work. Do not add marginal p95s.
- In a separate test, schedule each frame against an absolute slot time
  using a one-shot timer. Skip no slots. Measure the deadline from the
  scheduled start to actual completion. A frame can miss the deadline
  even when its service time fits the budget.

On each PC the Vulkan hardware adapter produced 84 whole images per
build. Each set contained 1,180,571,028 bytes. Within each card the
original, previous, packed and candidate images matched byte for byte.
Camera state, geometry and edit traces also matched. The original predates
the changed-range algorithm. For each measured workload in this comparison,
copy sizes, copy counts and destination allocations matched across the three
later versions. Times below are in ms.

## 4K edit service, previous / candidate

| Device | Workload | Edits each | p95 | p99 | Over 8.33 ms | Over 16.67 ms | Worst candidate p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Board junction | 2048 | 4.811 / 3.734 | 5.437 / 4.272 | 0 / 0 | 0 / 0 | 4.392 |
| GTX | Mixed interior | 2048 | 4.277 / 3.487 | 5.095 / 4.070 | 3 / 0 | 3 / 0 | 4.210 |
| GTX | Mixed junction | 2048 | 9.276 / 6.851 | 10.133 / 7.591 | 618 / 3 | 0 / 0 | 7.687 |
| GTX | Mixed alternating | 2048 | 8.976 / 6.712 | 9.637 / 7.141 | 415 / 1 | 0 / 0 | 7.338 |
| GTX | Junction, LOD off | 1024 | 10.227 / 7.968 | 12.349 / 9.261 | 969 / 21 | 0 / 0 | 10.980 |
| RX | Board junction | 2048 | 4.438 / 3.580 | 5.795 / 4.662 | 0 / 0 | 0 / 0 | 5.015 |
| RX | Mixed interior | 2048 | 4.643 / 3.218 | 5.513 / 4.427 | 0 / 0 | 0 / 0 | 4.582 |
| RX | Mixed junction | 2048 | 9.270 / 6.042 | 9.690 / 7.204 | 694 / 1 | 0 / 0 | 7.770 |
| RX | Mixed alternating | 2048 | 8.981 / 5.890 | 9.490 / 7.097 | 456 / 1 | 0 / 0 | 7.134 |
| RX | Junction, LOD off | 1024 | 9.051 / 6.968 | 9.835 / 8.286 | 218 / 35 | 0 / 0 | 9.930 |

## Junction edit components, p95 / p99

| Device | Workload | Build | CPU | Graphics | Copy | Wait |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | Board junction | Previous | 3.839 / 4.296 | 1.072 / 1.962 | 0.131 / 0.131 | 1.459 / 1.868 |
| GTX | Board junction | Candidate | 2.424 / 2.659 | 1.124 / 1.903 | 0.128 / 0.128 | 1.787 / 2.065 |
| GTX | Mixed junction | Previous | 8.645 / 9.264 | 1.251 / 2.054 | 0.272 / 0.274 | 1.208 / 1.650 |
| GTX | Mixed junction | Candidate | 5.417 / 5.906 | 1.517 / 2.130 | 0.266 / 0.267 | 2.056 / 2.406 |
| RX | Board junction | Previous | 4.055 / 4.304 | 0.237 / 0.246 | 0.095 / 0.110 | 0.867 / 2.140 |
| RX | Board junction | Candidate | 2.289 / 2.535 | 0.235 / 0.242 | 0.088 / 0.103 | 1.538 / 2.821 |
| RX | Mixed junction | Previous | 9.163 / 9.522 | 0.307 / 0.317 | 0.193 / 0.229 | 0.161 / 1.145 |
| RX | Mixed junction | Candidate | 5.048 / 5.383 | 0.307 / 0.315 | 0.180 / 0.213 | 1.190 / 2.878 |

## Late slots, GPU timestamps on / off

| Device | Workload | 60 Hz | 90 Hz | 120 Hz | Worst 120 Hz edit p99 |
| --- | --- | ---: | ---: | ---: | ---: |
| GTX | Board | 0 / 0 | 44 / 53 | 53 / 31 | 13.483 / 14.070 |
| GTX | Interior | 0 / 0 | 50 / 60 | 0 / 0 | 7.537 / 8.051 |
| GTX | Junction | 24 / 33 | 70 / 55 | 162 / 235 | 10.335 / 11.226 |
| GTX | Alternating | 14 / 18 | 57 / 63 | 152 / 179 | 11.081 / 11.135 |
| RX | Board | 1 / 0 | 0 / 0 | 0 / 0 | 4.274 / 4.300 |
| RX | Interior | 0 / 0 | 0 / 0 | 0 / 0 | 5.528 / 3.471 |
| RX | Junction | 0 / 0 | 0 / 3 | 2 / 18 | 7.526 / 8.851 |
| RX | Alternating | 0 / 0 | 64 / 0 | 1 / 14 | 7.740 / 9.088 |

Each schedule has 6,144 slots, 768 of them edits. Each column compares
separate cohorts with and without GPU queries. Use the 120 Hz edit p99
to judge the margin on the expensive frames. On the GTX only the
interior case passed both all-frame and edit p99 across all repeats for
both cohorts in the table. At 60 Hz the board also passed. The mixed
junction failed even at 60 Hz. The inversion at 90 Hz shows why an
average FPS number cannot qualify a target.

For continuous service, increase the square side only while p99 fits
and resource headroom remains. On the GTX, side 128 had two misses in
768 candidate edits. Side 160 passed with zero misses in 768 edits
and worst edit p99 of 7.622 ms. Side 192 stopped the sweep with five
misses and worst edit p99 of 8.517 ms. The previous build missed
205 and 303 edits at the two larger sizes. These sizes qualify the
sampled board, eight-layer quarry and fixed brush only.

## RX mining under a frame timer

On the RX 7900 XT, mixed junctions passed the scheduled p99 criterion
at 60 and 90 Hz in both timing modes. Only the timestamped run passed
at 120 Hz. With timestamps, 567 previous and 2 candidate junction slots
ran late out of 6,144 each. The two candidate misses fit the service
budget. Interior and board-only trials met every 120 Hz deadline with
timestamps both on and off.

Without GPU timestamps, the 120 Hz junction had 18 late slots, all edits.
Five exceeded the budget on service alone. The other 13 lost the margin
to their starts. For those 18 and their on-time controls with the same
frame phase and work, median service took 8.256 and 6.311 ms. The median
paired increase was 1.597 ms in the final wait and 0.247 ms before it.
A final wait cannot distinguish GPU execution, driver latency or a late
return to the CPU. In the two cohorts, sampled median graphics clocks
were 268 and 266 MHz. The cohort difference does not establish a benefit
from enabling timestamps.

With alternating brushes the candidate met the p99 criterion in both
cohorts only at 60 Hz. Keep the 90 Hz burst described below. At 120 Hz
the timestamped run missed 1 slot and its counterpart missed 14. With
LOD off the junction missed 39 and 110 slots, including 10 and 55 service
overruns. A 120 Hz result for the board or interior does not carry over
to a mixed mining game.

The fourth paced candidate group stopped in its LOD-off run at the
hardware monitor's request. Windows reported an invalid denominator in
a performance counter. Keep all four original trial records outside
the timing pool, including three complete trials. After 23 clean
preflight checks, the replacement group repeated all eight scenes.
The other groups and guard limits were unchanged.

On the RX, the 96-cell setting passed all four candidate p99 checks
with zero late edits in 1,024. At 128 cells the worst edit p99 reached
8.472 ms and 3 of 768 edits exceeded 8.33 ms. This stopped the RX sweep.
These host and GPU pairs have different CPUs, drivers and memory systems.
Side length alone cannot establish a graphics-card ranking.

## Isolating the GTX board change

On the GTX 1650 SUPER, the [earlier comparison](GridMeshUploads.md)
had a 1.774 to 2.348 ms increase in deferred p95. The completion wait
p95 rose from 1.061 to 1.677 ms and mesh handling p95 from 0.218 to
0.226 ms. Both builds still created two transfers on that frame. The
count alone cannot explain the regression. The first two frames together
fell from 8.376 to 6.764 ms.

In the first fresh series, sharing alone reduced deferred p95 in all four
orders. Matched per-frame probes on 416236e48 found an average 0.426 ms
spent creating transfers in the slowest five percent of deferred frames
and 0.125 ms on same-work typical controls. Both costs fell to zero with
sharing. This isolates a recurring expense. The variation in completion
waits remains.

| 4K moving board at the page junction, GTX | Edit p95 | Following p95 | First two p95 | Cycle p95 |
| --- | ---: | ---: | ---: | ---: |
| First series, original | 6.818 | 1.966 | 8.438 | 14.486 |
| First series, previous | 4.871 | 2.421 | 6.716 | 12.851 |
| First series, shared staging only | 4.987 | 1.702 | 6.528 | 12.617 |
| First series, plus sizing and packing | 3.771 | 1.650 | 5.354 | 11.575 |
| Confirmation, previous | 4.811 | 2.347 | 6.748 | 12.817 |
| Confirmation, candidate | 3.734 | 1.950 | 5.360 | 11.521 |

Within the confirmation series the candidate's deferred p95 rose by
a paired median 0.386 ms versus sizing and packing alone. Completion
wait p95 rose by 0.440 ms. First-two p95 still favored the candidate in
three of four pairs.

**Scheduled at 120 Hz**, the previous and candidate deferred p95 were
4.167 and 4.409 ms. Transfer work improved from 0.358 to 0.089 ms, while
graphics p95 rose from 3.052 to 3.704 ms. The first two frames went from
11.098 to 10.154 ms, the whole cycle from 26.816 to 27.919 ms and late
slots from 177 to 133 out of 16,384 each. The paced board still has a
tail cost. It would be misleading to promise a faster following frame
on every schedule.

## Board behavior on the RX

Each entry summarizes four processes with 2,048 edit cycles in total.
The moving 64-cell board crosses four visual pages. All figures are p95
service times in ms. The second frame prepares optional camera geometry.
The pair and cycle values rank sums from the same runs.

| Series | Version | Edit | Following | First two | Eight frames |
| --- | --- | ---: | ---: | ---: | ---: |
| Initial | Previous | 4.575 | 2.637 | 6.753 | 9.433 |
| Initial | Staging only | 4.718 | 1.030 | 6.039 | 8.902 |
| Confirmation | Original | 8.796 | 1.768 | 10.425 | 13.858 |
| Confirmation | Previous | 4.438 | 2.587 | 6.786 | 9.356 |
| Confirmation | Complete | 3.580 | 0.958 | 4.877 | 7.686 |
| 120 Hz | Previous | 4.326 | 1.661 | 6.152 | 11.547 |
| 120 Hz | Staging only | 4.232 | 0.979 | 5.092 | 10.273 |
| 120 Hz | Complete | 2.948 | 0.997 | 3.814 | 9.307 |

Staging alone improved the whole cycle despite the slower initial edit.
In the confirmation, deferred mesh handling fell from 0.894 to 0.051 ms.
Deferred GPU work was nearly unchanged at 0.237 and 0.236 ms. The
previous edit fence p95 of 0.867 ms grew to 1.538 ms on the candidate.
With the 120 Hz timer the deferred fence was 0.369 and 0.441 ms.
These wait differences depend on the card and rate. Do not infer that
saving allocations always reduces the time of each individual frame.

## What limits the GTX at 120 Hz

The 4K mixed junction had 618 over-budget edits on 416236e48 without a
timer. Of those, 185 exceeded the slot before the final wait and 433
crossed the budget with the wait included. The candidate had one and
two respectively. Neither graphics nor copy alone exceeded the slot on
these frames. Disabling GPU timestamps yielded 486 and zero misses among
1,536 junction edits. With LOD off and no timestamps, 965 and 34 of
1,024 exceeded the budget.

Under a 120 Hz schedule, 162 of 6,144 candidate slots completed late.
All 162 were edits. Service exceeded the slot on 74. Late starts used up
the margin on the other 88. None immediately followed another miss.
The interior case had zero late slots in the same length. Dropping the
junction case to 1080p still left 161 late.

The same first 12 loops of each trial contained identical work. From
continuous to scheduled execution, the median sampled graphics clock
fell from 1,950 to 637.5 MHz. Graphics p95 rose from 1.357 to 2.726 ms,
completion wait from 1.980 to 3.202 ms and edit p95 from 7.138 to
8.586 ms. Within the scheduled trials, service misses rose from 5 to 25
of 192 edits between the first and last three loops. The early and late
sensor quarters had median clocks of 1,530 and 630 MHz. No clocks were
forced. The results show how little margin remains after submission,
scheduling and GPU completion, without assigning a cause to clock
changes.

## Two different long frames

**GTX transfer creation.** In four one-minute operation traces per build,
one previous-build junction frame took 87.084 ms against 7.238 ms on the
same phase one loop earlier. Both created ten meshes and submitted
3,115,912 bytes. The SDL transfer creation interval took 80.155 versus
0.092 ms. Thread cycles were 21.87 versus 22.64 million. Submit, wait
and GPU copy were within 0.05 ms of their respective controls. This
localizes that occurrence to the elapsed allocation interval. It does
not distinguish preemption from driver or memory waits. No candidate
probe allocated a transfer after warmup in those four short runs.

**RX CPU delay.** The [previous 142.3305 ms frame](GridMeshUploads.md)
has only window-level measurements. An instrumented 416236e48 run
completed 78 active minutes, 3,431,040 frames and 26 clean drains before
a competing GPU engine reached 19.41% against the 18% guard. The partial
window was excluded. A 248.574 ms mining frame and its 7.635 ms same-work
control both made zero transfer allocations. Publication took 136.708 ms
on the slow frame. Packing took 50.783 ms within 65.602 ms of mesh
handling. Submission took 31.378 ms, final wait 0.011 ms, graphics
0.228 ms and copy 0.161 ms. Thread cycles rose from 25.56 to 47.26
million. Process faults fell from 1,617 to 382.

Four frames longer than 50 ms overlapped aggregate CPU utilization above
80% in a single episode. None of the matched controls did. The host
reached 99.9% CPU with 14 ready and roughly 473,000 context switches per
second. Two independent host observations without the benchmark rejected
a prediction of a pulse every 74 minutes. This evidence supports host
contention as one possible contributor to a recurrence. The original
incident remains unattributed. A scheduler change would need more
specific evidence.

## RX recurrences across two workloads

An earlier build and the candidate both experienced long CPU intervals.
These cases use the same RX, distinct test loads and separate processes.

- On the previous build at side 96, seven frames in a single 2,048-frame
  run exceeded 50 ms. Five exceeded 100 ms. The slowest took 393.293 ms.
  A matched frame at index 1,112 in another process took 8.643 ms.
  Publication took 194.603 versus 4.327 ms. Mesh handling took 71.445
  versus 2.192 ms. Submission took 76.515 versus 1.723 ms. The final
  wait was 0.011 versus 0.004 ms, and GPU work 0.228 versus 0.202 ms.
  Both frames uploaded 2,821,504 bytes with zero new staging objects.
- At side 64 the candidate alternated brushes at 90 Hz. In round four
  frame 776 started 74.027 ms late. Service took 91.173 ms, including
  54.673 ms of publication and 29.719 ms of mesh handling. The same
  phase one cycle earlier took 5.977 ms, with 2.908 and 2.034 ms in
  those stages. Both used 3,124,476 bytes and zero new transfers. GPU
  time was 0.306 and 0.291 ms. Of the 64 late slots, 14 also exceeded
  the service budget. Another 50 fit that budget after waking.
  Keep the late starts in the 90 Hz results.

### The 96-cell repeat

The repeat covered both releases and their diagnostic builds. The four
orders balanced predecessor pairs. Each arm ran 8,192 measured frames.
All 32,768 stayed below 16.67 ms. The previous build missed the 120 Hz
service budget on 516 of 1,024 edits and the instrumented copy missed
517. Neither candidate missed any. The matched frame at index 1,112 on
the previous release took 7.296–8.713 ms. Its instrumented counterpart
took 7.569–8.907 ms with zero staging or device-buffer creation on that
frame. The candidate release took 4.617–7.050 ms. The highest one-second
aggregate CPU reading covering these repeats was 12.2%. No system
observation at that resolution can rule out a shorter scheduling gap.

### The 90 Hz repeat

In the original run, 56 of the 64 late slots began with an unfinished
predecessor at the scheduled start. From frames 768 through 812, 45
consecutive slots finished late. Only nine in that sequence took more
than 11.11 ms of service. Frame 776 finished 165.200 ms after its
scheduled start. At the exact same frame in round two, service took
5.866 ms and GPU execution took 0.290 ms. Eleven frames across that
first cohort took more than 16.67 ms of service. Four exceeded 50 ms.

The focused 90 Hz test balanced four runs with GPU timestamps and four
without. All 12,288 follow-up slots were on time. The worst service times
were 9.748 and 8.439 ms respectively. The maximum sampled CPU utilization
was 11.6%. Both this check and the 96-cell repeat retained their workload
signatures. The same work can finish on time. The trigger for the
original long frames remains unknown. These results do not justify
changing the scheduler or GPU synchronization.

## GTX endurance and remaining costs

The unmodified release workload ran 36 windows per version. Each window
had at least 54 seconds of active editing, a recovery interval and an
explicit resource drain every third window. Divide paired edits by
measured active seconds. The 36-window timing columns below are medians
of window percentiles.

| 4K mixed, GTX | Frames | Edits/s | Wall p95 / p99 | CPU p95 / p99 | Graphics p95 / p99 | Over 8.33 / 16.67 ms | Transfer creations |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous | 1,082,240 | 69.449 | 6.965 / 8.390 | 6.470 / 7.770 | 1.140 / 1.970 | 8,777 / 40 | 558,129 |
| Candidate | 1,197,056 | 76.824 | 5.370 / 6.140 | 4.210 / 4.735 | 1.140 / 1.980 | 369 / 33 | 88 |

The candidate still copied about 2.112 MB per paired edit over complete
cycles. The change reduces CPU work and the number of staging objects.
The full payload comparison matched the previous version for each
equivalent loop and owner generation. In a separate six-window trace,
all five frames over 16.67 ms occurred within the first 33 frames after
a break. Their completion waits were 12.81 to 14.96 ms. The release
histograms alone cannot locate those 33 slow frames.

### Four active hours with operation clocks

One process completed **14,424.775 active seconds** within 14,930.266 s
elapsed after a fresh start. GTTuned240b used 240 windows of at least
60 active seconds plus recovery. Including idle time inside a 60-second
window would miss the requested duration. A previous attempt stopped
after ten complete windows on a worker load check. No frames from it
were carried over.

- 8,834,432 frames and 1,104,304 paired edits, 76.556 edits/s. Exactly
  448 frames exceeded 8.33 ms, one exceeded 16.67 ms and none exceeded
  33 ms. Peak temperature was 61 °C. Cumulative wall p95 / p99 were
  5.11 / 6.15 ms, CPU 3.91 / 4.78, graphics 1.14 / 1.98 and copy
  0.27 / 0.27. The previous release run used different instrumentation,
  so use the 36-window runs above for the performance comparison.
- Across the first and last 30 windows the rate was 76.594 and 76.632
  edits/s. Median window wall p99 was 6.08 and 6.09 ms. Drained private
  memory medians were 321.88 and 321.71 MiB. All 80 drains returned
  to 5 meshes, 56 buffers, 9 textures and 15 allocations. Pending
  buffers, pending textures and submissions were zero. Drained GPU
  local memory was 228.719 MiB throughout and 3 MiB at shutdown.
  Private memory after drains stayed within 320.38 to 324.27 MiB.
  These measurements show no sustained growth in this working set.
- The 632 transfer creations were eight per recreation after warmup.
  No first-frame donors survive resource destruction. The 17.255 ms
  outlier was frame zero of window 64. The nearest recorded previous
  peak with the same owner order, phase, ten creates and 4,804,676 bytes
  took 11.570 ms in window 58. Transfer creation was 7.015 versus
  0.396 ms. Wait was 2.947 versus 3.025 ms. These first-loop records
  contain peaks and misses, so they cannot estimate the typical
  allocation time. The independent wake witness had no gap over 20 ms.
  The available host samples showed no overlap with 80% CPU usage.

Keep large dedicated uploads on recovery. Extending shared-page lifetime
through an explicit teardown to save eight allocations every third
window would change the ownership contract.

## RX endurance and remaining costs

The same release workload ran for six windows on each version. These
sessions were a day apart. Match workload and device within the pair.
Do not treat the comparison as simultaneous or infer a cross-host speed
ratio. The wall, CPU and graphics columns give medians of window
percentiles. Throughput counts paired edits per active second.

| 4K mixed, RX | Frames | Edits/s | Wall p95 / p99 | CPU p95 / p99 | Graphics p95 / p99 | Over 8.33 / 16.67 ms | Transfer creations |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous | 245,120 | 94.439 | 7.170 / 8.565 | 7.170 / 8.565 | 0.300 / 0.310 | 3,316 / 0 | 126,399 |
| Candidate | 337,152 | 129.950 | 4.290 / 5.130 | 3.735 / 4.425 | 0.300 / 0.310 | 19 / 0 | 8 |

The candidate made 42,144 edits in 324.309 active seconds. It uploaded
89,009,393,516 bytes. Mean bytes per edit rounded to 2.112 MB on both
builds. Junction p95 / p99 fell from 9.210 / 9.820 to 5.965 / 7.110 ms.
Interior p95 improved from 3.820 to 2.985 ms. Interior p99 increased
from 4.190 to 4.245 ms. The candidate's two drains each left five
meshes, 56 buffers, 15 tracked allocations and zero pending buffers or
submissions. Private memory at these drains was 356.0 and 354.0 MiB.
Neither a pair of drains nor the throughput gain excludes longer drift.

### Interrupted RX endurance run

The RX used the same tuned instrumented kit and 4K workload as the
GTX. At 11,440.156 seconds elapsed, competing 3D activity reached
20.93% against the 18% guard. The process stopped with status 77.
**This was not a completed four-hour run.** We kept the 184 complete
windows and excluded the partial minute 185. Time in other sessions
and warm-up never counted toward the active duration.

The 11,052.863 active seconds included 10,690,048 frames and 1,336,256
paired edits. The rate was 120.897 edits/s. Uploads and timed copies
matched at 2,822,297,858,204 bytes. The 488 new transfer buffers
include re-creation cycles. At 8.33 and 16.67 ms the frame counts
over budget were 9,290 and 49. Sixteen exceeded 50 ms. This run
measured unpaced service, without an absolute frame schedule.

| RX interval | Edits/s | Wall | CPU | Graphics | Copy | Junction | Interior | Over 8.33 / 16.67 ms | Private / local MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1–30 | 119.325 | 4.560 / 6.090 | 3.980 / 5.235 | 0.300 / 0.325 | 0.180 / 0.195 | 7.170 / 8.545 | 3.765 / 4.700 | 1,832 / 15 | 355.61 / 301.50 |
| 155–184 | 120.812 | 4.510 / 5.900 | 3.845 / 5.145 | 0.300 / 0.330 | 0.160 / 0.180 | 6.905 / 8.270 | 3.770 / 4.665 | 1,455 / 20 | 356.19 / 301.50 |
| 1–184 | 120.897 | 4.180 / 5.860 | 3.540 / 5.030 | 0.300 / 0.330 | 0.160 / 0.190 | 7.050 / 8.650 | 3.830 / 4.720 | 9,290 / 49 | 355.81 / 301.50 |

The first and last rows of 30 windows use medians of per-window
p95 / p99 in ms. Whole-run percentiles use cumulative histograms.
Memory is the median of corresponding drain readings. Each of the
61 drains returned to five meshes, 56 buffers, nine textures, 15
tracked allocations, zero pending buffers or textures and no
outstanding submissions. Private commit after drain ranged from
354.69 to 357.61 MiB. Process local GPU memory stayed at 301.50 MiB.
The peak sampled process commit was 376.92 MiB. The device used at
most 5,820 MiB. Peak edge, junction and VRAM temperatures were
48, 60 and 64 °C. The stop prevented measuring final release after
normal shutdown. These partial data cannot exclude a longer leak.

The summary is reproducible with `MeasuredBeforeStop.py`. We corrected
its first check to use 128 changed cells per paired edit. It now
verifies the actual cell count, 316 copies and 160 creates and removals
per 128 frames. No frame or device trace was changed.

Host activity varied. At 11,349.547 seconds, during minute 183,
the checkpoint reported peak system copy activity of 18.82%, other
GPU work of 9.22% and a minimum 9,268 MiB of free RAM. The copy
threshold applies only before launch. The in-run checks on competing
load, games, free memory and temperature remained active. Minute 183
reached 112.777 edits/s versus 122.379 a minute earlier. Its 86
frames over 8.33 ms included none over 16.67 ms. We kept the window.
This timing coincidence does not identify the source of the change.

### Could the delay originate outside the engine?

The older four-hour run with the range uploader had three minutes
with frames above 50 ms. Their maximums were 142.331, 105.664 and
81.241 ms. Its clock resolves only the containing minute. The later
range diagnostic saw bursts about 74 minutes apart. Later independent
workloads also produced clusters at roughly 74 or 76 minute intervals.
We used those observations to choose five future UTC windows on
December 30. We froze the times and thresholds before the first test.
The earlier cases are exploratory.

Two earlier controls tested a fixed 74-minute interval. On December 30
they sampled 01:15:34–01:20:50 UTC and 02:29:35–02:34:50 UTC,
targeting 01:18:35 and 02:32:35. The peaks were just 48.29% and
39.62%. A fixed 74-minute rule did not hold. The direct 00:04:35
episode above had 0.985 s of high CPU within active mining, away
from the two-second recovery period. Five more separate workloads
supplied approximate times, some only to within a few seconds.
The next test allowed the intervals to alternate. Keep all three
host-only controls in the record.

With the renderer closed and no benchmark on either PC, the primary
window was 18:49:38 UTC ±30 s. On the RX host, 17 consecutive system
CPU intervals exceeded 80% starting 1.20 s after the target. Those
intervals covered 1.807 s at a mean 97.47% CPU. Kernel execution
excluding idle accounted for about 82.06 percentage points and user
execution 15.41. The other 514.95 s outside the window had no such
readings. Independently, the one-second counter peaked at 98.68%,
with 409,843 context switches per second against a session median of
27,150. The independent wake check recorded no gaps above 20 ms among
55,320 intervals. The longest was 12.40 ms.

The [Windows CPU totals](https://learn.microsoft.com/ja-jp/windows/win32/api/processthreadsapi/nf-processthreadsapi-getsystemtimes)
are cumulative across logical processors. We differenced adjacent
readings approximately every 100 ms, subtracted idle time from kernel
time, and divided by kernel plus user time before that subtraction.
These intervals and the slower performance counter have different
boundaries. Their durations are separate estimates. Neither identifies
a process. This PC can experience the host signal without any renderer,
engine calibration, telemetry or mining. That does not identify what
caused the older uninstrumented 142 ms frame.

The RX host declined launch twice before the run. The first load check
measured 22% GPU activity and the next measured 42% CPU. The successful
start passed all 23 checks with a maximum of 13% GPU and 14% CPU.
The single benchmark process started at 19:48:36.714 UTC. The independent
high-frequency witness initially failed before its first data row.
A CSV writer reused the module name for the Windows data types.
We kept both header files and corrected only the separate recorder.
Fine clock coverage starts about 39 seconds after launch. Neither
the benchmark nor the hardware safety monitor restarted.

The predictions used UTC. A frame counts by start time. We retained
intervals with the renderer idle for the host measurements and
separately checked when the edit loop was active. A busy interval can
cross a frame boundary. Overlap describes time, without assigning
a cause. The per-window previews and the full-trace replay give the
same rows.

### Timing during continuous mining

Three predictions fell during the instrumented run. For each
primary 60-second window we matched system CPU intervals at or above
80% to individual frames. CPU and kernel are time-weighted means during
those intervals. Kernel excludes idle. Max wake measures a separate
10 ms sleep. Overlap counts frames above 50 ms intersecting high CPU.
Prior controls count those frames with a matching edit or idle frame
128 slots earlier outside high CPU.

| Target UTC | High CPU ms | CPU % | Kernel pp | Max wake ms | Above 16.67 | Above 50 | Overlap | Prior controls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 20:05:38 | 1,347.4 | 97.00 | 78.23 | 74.60 | 15 | 6 | 6 | 6 |
| 21:19:38 | 1,162.9 | 98.78 | 80.46 | 63.68 | 14 | 4 | 4 | 4 |
| 22:35:38 | 1,648.8 | 97.99 | 84.06 | 155.67 | 20 | 6 | 6 | 6 |

For each window with service above 50 ms, compare the slowest frame
with that earlier frame, in ms. Mesh creates count entries in the publication. Pack
is included in mesh handling. Device clocks can overlap the host. Faults
count process page faults. A dash means no matching control.

| Target | Minute / frame | Copied B | Mesh creates | Service | Publish | Mesh | Pack | Fence | Graphics GPU | GPU copy | Faults |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 20:05:38 | 17 / 19,280 | 971,816 | 4 | 139.902 / 1.960 | 76.443 / 1.038 | 47.016 / 0.344 | 43.240 / 0.193 | 5.370 / 0.377 | 0.202 / 0.187 | 0.054 / 0.054 | 2 / 2 |
| 21:19:38 | 88 / 56,992 | 3,121,156 | 10 | 243.090 / 6.200 | 164.764 / 3.355 | 61.014 / 1.570 | 40.619 / 1.066 | 5.688 / 0.652 | 0.227 / 0.221 | 0.155 / 0.170 | 0 / 0 |
| 22:35:38 | 162 / 21,632 | 3,121,160 | 10 | 173.964 / 4.830 | 122.881 / 2.628 | 42.722 / 1.203 | 20.831 / 0.839 | 0.478 / 0.616 | 0.327 / 0.309 | 0.154 / 0.155 | 0 / 0 |

The safety stop left the 23:49:38 UTC window unobserved. In the
three covered windows, all 16 frames above 50 ms overlapped high
CPU, compared with zero of their 16 matched controls. Those frames
occupied 1,568.179 ms, all within the high-CPU intervals measured
by the faster clock. All 49 frames above 16.67 ms began inside
these windows. Over the other 11,220.956 valid seconds of that CPU
record, no interval reached 80%. The separate, slower performance
counter estimated 3.197 seconds of high CPU in the three windows.
Its coverage bounds place all of that time in active work.

The independent host signal with the game closed and the delay in
a separate sleep support interference across the host. The timing
cannot assign a process, explain the original 142 ms frame, or rule
out engine costs in other frames. We made no driver, scheduler or
system changes.

In minute 17, one interior edit took 139.902 ms against 1.960 ms
at the preceding matching edit. Both transferred 971,816 bytes,
published four mesh creates, recorded two process faults and
spent 0.054 ms copying on the device. During the slower frame,
43.240 of the 47.016 ms of mesh work went to packing. Graphics
submission took 0.044 ms and mesh submission took 0.066 ms.
A different frame without a copy took 50.479 ms
and overlapped a 74.597 ms interval in the separate wake check.
A change to upload buffering alone cannot explain all of these delays.

In minute 88 the largest delay was 243.090 ms at a junction. Of that,
164.764 ms was spent publishing and 61.014 ms handling meshes. The process
recorded zero page faults. The same edit one cycle earlier
took 6.200 ms. Each copied 3,121,156 bytes in a publication with ten new
meshes. Mesh submission took 15.864 ms against 0.066 ms earlier.
Graphics submission took 0.030 ms against 0.017 ms. Neither case
recorded time creating staging or device buffers.
Device copy time was 0.155 ms in the slow frame and 0.170 ms
in the control. The independent 10 ms wake check reached 63.683 ms
during a different frame in that cluster. This case does not require
a page fault or a long device copy.

Minute 162 included six frames above 50 ms. In the longest frame,
publication took 122.881 ms against 2.628 ms in the preceding cycle.
The thread's cycle count increased 2.19 times while elapsed time rose
36.02 times. The device copy took 0.154 ms and the frame had no
process faults.

The same burst included a 142.338 ms junction frame starting at
22:35:40.134 UTC. Its matched control took 5.023 ms. Both copied
3,121,156 bytes, had ten mesh creates and eleven process faults.
Neither recorded a staging or device buffer creation. Publication
took 136.621 versus 2.863 ms. Graphics took 0.223 versus 0.208 ms
and the device copy took 0.204 versus 0.154 ms. This frame overlapped
an independent sleep from 22:35:40.081 to 22:35:40.236. Its elapsed
duration was 155.670 ms for a 10 ms request. The event resembles the
earlier 142 ms observation, for which no such witness is available.
These are different frames on different days.

In the longest frames of minutes 17 and 88 respectively, elapsed time rose by factors
of 71.37 and 39.21 over the matched control. The render thread's
cycle counts rose by factors of 2.15 and 1.43. A cycle count does
not give wait duration. The interval also includes time when that
thread could have been descheduled. Independent sleep delays and
aggregate host activity support an external source of interference,
without proving a scheduling mechanism.

An early note called the create count a transfer count. The trace
records the number of mesh creates in the publication. The separate
creation timers cover calls to create device and transfer buffers.
The distinction matters when a new mesh receives existing buffers.
The original input rows are unchanged. Use `OperationAudit.py` with
`ProbeTuned.patch` to check individual operations and `ReplayWindow.py`
to verify each frozen preview against the entire trace.

The stall study uses local evidence outside the engine. The estimated
times of earlier incidents are in `RXHostHistory.csv`. The frozen
`Prediction.md` has SHA-256
`ac90ee59b10add4dc295994313ac9b2e46dd3d87e17cecadba578a7ec9ed5f1f`.
The stopped-run version `StoppedPredictions.py` scores every recorded event by its start against
disjoint windows. `ActiveExposure.py` estimates how much of each minute
was actually spent in the editing loop. It uses the pre-loop and
post-loop memory checks, active duration and the range of observed
UTC offsets for that minute plus one millisecond on each side.
These are estimates. The frame times use the monotonic clock.

## Reproduction and boundaries

Use the [physical hardware procedure](GridHardwareQualification.md)
and [previous release controls](GridMeshUploads.md#reproduction).
Run each revision on a quiet worker with a private build, the same
Release compiler, SDL and shaders, fresh result folders and all guard
checks. For the four-round release series use this scene list with
the [runner](../../tests/blockgrid/hardware/RunHardware.py). Width
3840 selects 3840 × 2160. The count specifies 128-frame loops after
warmup. The endurance scene instead counts active windows.

```json
[
  ["FlatSeam", "flat", "seam", 3840, 64, 1, 32, "stamps", 1, 0],
  ["FlatMove", "flat", "motion", 3840, 64, 1, 32, "stamps", 1, 0],
  ["MixInterior", "mixed", "inside", 3840, 64, 1, 32, "stamps", 1, 0],
  ["MixSeam", "mixed", "seam", 3840, 64, 1, 32, "stamps", 1, 0],
  ["MixBurst", "mixed", "burst", 3840, 64, 1, 32, "stamps", 1, 0],
  ["MixOff", "mixed", "seam", 3840, 64, 0, 16, "stamps", 1, 0]
]
```

For the sustained series use `["SlowMixed", "mixed", "endurance",
3840, 64, 1, 240, "stamps", 1, 0]` as the sole row. Run every
test in a new process. Keep the process alive across all windows
within an endurance test. Each complete 128-frame loop copies
33,791,280 or 33,791,472 bytes depending on the alternating owner
order. The first loop after recreation adds 2,907,212 bytes. Require
the exact 316 copies, 160 creates and 160 removals per loop. Preserve
interrupted runs separately.

The timer and per-operation overlays, kit and input manifests, schedules,
controls and raw traces are in the local GridStaging evidence directory.
They are separate from the engine checkout. Replay the instrumented
studies only with their recorded overlays. Evidence from these runs
does not justify altering clocks, spin waiting, reserving CPU cores
or masking a deadline miss.

## Supporting contracts

- [SDL_SubmitGPUCommandBufferAndAcquireFence](https://wiki.libsdl.org/SDL3/SDL_SubmitGPUCommandBufferAndAcquireFence),
  [SDL_QueryGPUFence](https://wiki.libsdl.org/SDL3/SDL_QueryGPUFence)
  and [SDL_ReleaseGPUFence](https://wiki.libsdl.org/SDL3/SDL_ReleaseGPUFence)
  describe completion and ownership. [SDL_UploadToGPUBuffer](https://wiki.libsdl.org/SDL3/SDL_UploadToGPUBuffer)
  describes destination cycling.
- [双缓冲 - Vulkan 指南](https://guide.vulkan.net.cn/docs/chapter-4/double_buffering/)
  illustrates separate storage for work in flight.
  [Vulkan profiling](https://docs.vulkan.org/guide/latest/profiling.html)
  informs the separation of host and GPU timing.
- [QueryThreadCycleTime 関数](https://learn.microsoft.com/ja-jp/windows/win32/api/realtimeapiset/nf-realtimeapiset-querythreadcycletime)
  and [GetThreadTimes 函数](https://learn.microsoft.com/zh-cn/windows/win32/api/processthreadsapi/nf-processthreadsapi-getthreadtimes)
  explain the host counters. Cycles cannot be converted directly into
  elapsed time or used to prove a scheduling cause.
