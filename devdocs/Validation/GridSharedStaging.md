---
status: validation
owner: engine-tests
date: 2026-12-30
source_base: 416236e484292e268a49c4cdfbb72395b7097049
---

# Shared staging and mixed grid frame times

**On the GTX 1650 SUPER, 4K junction edits over 8.33 ms fell from 618
to 3 of 2,048.** A separate test with a 120 Hz timer still finished
162 of 6,144 slots late. On the moving board the candidate improved the
unpaced two-frame p95 from 6.75 to 5.36 ms. The staged uploads are
bounded, and all 80 drains in a four-hour diagnostic returned to the
same inventory. The RX 7900 XT evidence below covers a previous-build
stall. A workload guard prevented candidate qualification on that PC
during this pass.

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

The confirmed GTX runs used the Vulkan hardware adapter on the worker.
For that card, 84 whole image files per build (1,180,571,028 bytes each
set) were identical across the original, previous, packed and candidate
versions. Camera state, geometry and edit traces matched. The original
predates the changed-range algorithm. Copy sizes, copy counts and
destination allocations also matched across the three later versions
for every measured workload in this comparison. Times below are in ms.

## 4K edit service, previous / candidate

| Device | Workload | Edits each | p95 | p99 | Over 8.33 ms | Over 16.67 ms | Worst candidate p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Board junction | 2048 | 4.811 / 3.734 | 5.437 / 4.272 | 0 / 0 | 0 / 0 | 4.392 |
| GTX | Mixed interior | 2048 | 4.277 / 3.487 | 5.095 / 4.070 | 3 / 0 | 3 / 0 | 4.210 |
| GTX | Mixed junction | 2048 | 9.276 / 6.851 | 10.133 / 7.591 | 618 / 3 | 0 / 0 | 7.687 |
| GTX | Mixed alternating | 2048 | 8.976 / 6.712 | 9.637 / 7.141 | 415 / 1 | 0 / 0 | 7.338 |
| GTX | Junction, LOD off | 1024 | 10.227 / 7.968 | 12.349 / 9.261 | 969 / 21 | 0 / 0 | 10.980 |

## Junction edit components, p95 / p99

| Device | Workload | Build | CPU | Graphics | Copy | Wait |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | Board junction | Previous | 3.839 / 4.296 | 1.072 / 1.962 | 0.131 / 0.131 | 1.459 / 1.868 |
| GTX | Board junction | Candidate | 2.424 / 2.659 | 1.124 / 1.903 | 0.128 / 0.128 | 1.787 / 2.065 |
| GTX | Mixed junction | Previous | 8.645 / 9.264 | 1.251 / 2.054 | 0.272 / 0.274 | 1.208 / 1.650 |
| GTX | Mixed junction | Candidate | 5.417 / 5.906 | 1.517 / 2.130 | 0.266 / 0.267 | 2.056 / 2.406 |

## Late slots, GPU timestamps on / off

| Device | Workload | 60 Hz | 90 Hz | 120 Hz | Worst 120 Hz edit p99 |
| --- | --- | ---: | ---: | ---: | ---: |
| GTX | Board | 0 / 0 | 44 / 53 | 53 / 31 | 13.483 / 14.070 |
| GTX | Interior | 0 / 0 | 50 / 60 | 0 / 0 | 7.537 / 8.051 |
| GTX | Junction | 24 / 33 | 70 / 55 | 162 / 235 | 10.335 / 11.226 |
| GTX | Alternating | 14 / 18 | 57 / 63 | 152 / 179 | 11.081 / 11.135 |

Each schedule has 6,144 slots, 768 of them edits. Each column compares
separate cohorts with and without GPU queries. Use the 120 Hz edit p99
to judge the margin on the expensive frames. At this cadence only the
interior case passed both all-frame and edit p99 across all repeats for
both cohorts in the table. At 60 Hz the board also passed. The mixed
junction failed even at 60 Hz. The inversion at 90 Hz shows why an
average FPS number cannot qualify a target.

For continuous service, increase the square side only while p99 fits
and resource headroom remains. At side 128 there were two misses in
768 candidate edits. Side 160 passed with zero misses in 768 edits
and worst edit p99 of 7.622 ms. Side 192 stopped the sweep with five
misses and worst edit p99 of 8.517 ms. The previous build missed
205 and 303 edits at the two larger sizes. These sizes qualify the
sampled board, eight-layer quarry and fixed brush only.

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
