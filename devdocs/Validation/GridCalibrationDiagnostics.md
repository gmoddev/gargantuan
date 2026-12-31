---
status: validation
owner: engine-tests
date: 2026-12-30
source_base: aaa0e660b824b0b40accada428b77ef6c60019e1
---

# Pressure, camera and upload controls for grid calibration

The [main comparison](GridCalibration.md) uses the original P10 build
in the same 4K scene on two physical PCs. These checks investigate timing
changes under pressure, the correctness of shadow restoration and the cost
of opening and retiring batches of small meshes. The camera and display
experiments isolate one visual setting at a time. Keep their timings
separate from the release comparison.

## Pressure and indirect cost

### Why the controller waits

The original release comparison on the GTX used `b26ccf397` (P6).
Its settled junction edits changed from 3,047.1 to 682.2 KiB per edit
and from 18 to 66 draw calls with offline control. Late 120 Hz slots
fell from 509 to 323 in the complete junction runs. The smaller layout
saved upload work at the cost of more draws. No existing owner was
repartitioned on a live edit.

The same build also showed higher CPU tails on equal-geometry work in
some comparisons. Separate diagnostic builds locked all three settings.
On the GTX the first Windows counter poll took about 200 ms **on its
own worker**. The following collection cost about 10 ms on that worker
even though its result was already too old. The frame-side control
bracket was orders of magnitude smaller. The release candidate
[`3b194c994`](../../src/host/calibration/PressureMonitor.cpp) checks
free memory before opening the provider, skips a collection after
an expired setup and lowers the priority of this worker alone.

These changes cannot remove the operating system's provider setup cost.
A fresh session without support stays at its default or pinned settings.
Use the pressure and disabled comparisons to judge possible indirect
costs. A timing change in a background thread is insufficient evidence
for a game-thread speedup.

The P8b timing overlay interleaved four identical-geometry arms in four
orders. On the RX PC the background worker's median active wall time
per process was 479 ms, including 183 ms of initial provider setup
in the ordinary priority arm. On this PC 314 of 356 counter collection
attempts across the three enabled arms reported disk pressure. Only one
process admitted samples. On the GTX the corresponding ordinary priority
total was 429 ms. The diagnostic includes per-frame worker and thread
accounting and is separate from P10.

On RX during the 512 forced-denial slots per process, median paired
CPU p95 increased by 0.128 ms for the lower-priority variant that also
skipped expired setup work versus no monitor. Three of the four changes
were positive. Service p99 fell by a median 0.820 ms. Three 60 Hz misses
in a different arm followed a 29.777 ms late start. These are real costs
and variable timings under a busy host. Do not interpret this experiment
as an estimate of healthy sampling cost or assume zero indirect overhead.

### How to read the pressure comparisons

Pre covers frames 0–2,047 including forced denial at 384–895.
Recovery covers 896–2,047. Post starts after the first reload frame. Settled omits the first 128 frames after
re-entry. All includes every measured frame. Multiple windows overlap,
so the rows cannot be counted as independent findings. Local is the
offline arm and Pin is the pinned arm. Wall measures service. End adds
the delay before service started. Deltas are trial minus fixed in ms.

### GTX 1650 SUPER paired timing warnings

Across equal-geometry comparisons, 11 tails were consistently slower with median differences above the reference range.

| Mode | Scene | Window | Metric | Fixed range | Deltas |
| --- | ---: | ---: | ---: | ---: | ---: |
| Tight | Junction | Pre | P99CpuMs | 0.134 | 1.2481 0.8519 0.0768 0.0354 |
| Local | Junction | Recovery | P99CpuMs | 0.1624 | 0.1639 0.0576 0.1716 0.4478 |
| Tight | Junction | Recovery | P99CpuMs | 0.1624 | 0.8915 0.5958 0.301 0.1042 |
| Tight | Mixed | All | P95WallMs | 0.1173 | 0.1796 0.0751 0.1658 0.0482 |
| Tight | Mixed | All | P95CpuMs | 0.0731 | 0.2356 0.1338 0.034 0.0175 |
| Tight | Mixed | All | P95EndMs | 0.1123 | 0.1698 0.1337 0.1348 0.0358 |
| Tight | Mixed | Post | P95CpuMs | 0.0467 | 0.2489 0.0676 0.0569 0.056 |
| Local | Mixed | Recovery | P95CpuMs | 0.1879 | 0.404 0.0992 0.1407 0.8626 |
| Pin | Mixed | Recovery | P95CpuMs | 0.1879 | 0.3113 0.2059 0.1724 0.2186 |
| Tight | Mixed | Settled | P95CpuMs | 0.0531 | 0.2512 0.0676 0.0569 0.0624 |
| Tight | Mixed | Settled | P99EndMs | 0.4681 | 0.4676 0.5247 0.6678 0.5639 |

### RX 7900 XT paired timing warnings

Across equal-geometry comparisons, 30 tails were consistently slower with median differences above the reference range.

| Mode | Scene | Window | Metric | Fixed range | Deltas |
| --- | ---: | ---: | ---: | ---: | ---: |
| Local | Junction | Recovery | P95WallMs | 0.2693 | 0.3019 0.2828 0.0223 0.9763 |
| Local | Mixed | Denied | P95EndMs | 0.0956 | 0.1106 0.2152 0.1732 0.0685 |
| Local | Mixed | Pre | P95WallMs | 0.052 | 0.3112 0.5101 0.0791 0.5683 |
| Local | Mixed | Pre | P99CpuMs | 0.2056 | 0.0571 0.1757 0.3116 0.3079 |
| Local | Mixed | Pre | P95EndMs | 0.2 | 0.3641 0.4462 0.1382 0.6766 |
| Local | Mixed | Pre | P99EndMs | 0.2224 | 0.434 0.2046 0.3033 0.3175 |
| Pin | Mixed | Pre | P95WallMs | 0.052 | 0.1529 0.0868 0.5106 0.7106 |
| Pin | Mixed | Pre | P95CpuMs | 0.0815 | 0.2485 0.1693 0.5342 0.6352 |
| Pin | Mixed | Pre | P95EndMs | 0.2 | 0.1502 0.034 0.5352 0.8472 |
| Present | Mixed | Pre | P95WallMs | 0.052 | 0.2684 0.0044 0.3948 0.2747 |
| Present | Mixed | Pre | P95CpuMs | 0.0815 | 0.2534 0.1086 0.4055 0.3488 |
| Share | Mixed | Pre | P95WallMs | 0.052 | 0.4921 0.4221 0.0568 0.5589 |
| Share | Mixed | Pre | P99WallMs | 0.3112 | 0.346 1.493 0.0547 0.401 |
| Share | Mixed | Pre | P95CpuMs | 0.0815 | 0.4877 0.3948 0.1047 0.5254 |
| Share | Mixed | Pre | P95EndMs | 0.2 | 0.4862 0.4177 0.0746 0.6215 |
| Share | Mixed | Pre | P99EndMs | 0.2224 | 0.3694 1.6361 0.0578 0.3615 |
| Local | Mixed | Recovery | P99WallMs | 0.2869 | 0.215 0.2906 0.5076 0.669 |
| Local | Mixed | Recovery | P99CpuMs | 0.3227 | 0.1548 0.3084 0.4834 0.5414 |
| Local | Mixed | Recovery | P99EndMs | 0.2813 | 0.4872 0.3362 0.464 0.9453 |
| Pin | Mixed | Recovery | P95WallMs | 0.2331 | 0.1208 0.264 0.8158 0.8581 |
| Pin | Mixed | Recovery | P95CpuMs | 0.1233 | 0.092 0.263 0.9329 0.9258 |
| Pin | Mixed | Recovery | P95EndMs | 0.1019 | 0.1377 0.2419 0.8731 0.7964 |
| Present | Mixed | Recovery | P95EndMs | 0.1019 | 0.2598 0.0533 0.6492 0.1276 |
| Share | Mixed | Recovery | P95WallMs | 0.2331 | 0.6522 0.4845 0.1616 0.3173 |
| Share | Mixed | Recovery | P99WallMs | 0.2869 | 0.4449 1.2939 0.3552 0.553 |
| Share | Mixed | Recovery | P95CpuMs | 0.1233 | 0.6735 0.4599 0.2649 0.3792 |
| Share | Mixed | Recovery | P99CpuMs | 0.3227 | 0.3965 0.2523 0.3225 0.5408 |
| Share | Mixed | Recovery | P95EndMs | 0.1019 | 0.5217 0.7103 0.1902 0.4196 |
| Share | Mixed | Recovery | P99EndMs | 0.2813 | 0.3481 1.0943 0.2766 0.4457 |
| Pin | Mixed | Settled | P99CpuMs | 0.2464 | 0.3378 0.1913 0.016 0.326 |

### GTX matched pressure check

Eight new paired rounds covered 262,144 scheduled slots. Each arm ran each brush eight times, with orders reversed and balanced. The 120 Hz controls differed only in DLL availability. The pinned control used the 60 Hz reference, default geometry and a test sink. All 64 processes used identical draw, edit, copy and allocation sequences within each brush. Values below are medians of eight per-run percentiles in ms. All misses count, including delayed starts.

| Brush | Mode | Service p95 / p99 | CPU p95 / p99 | GPU p95 / p99 | Late 120 / 60 | Forced late 120 | Forced bracket p99 µs |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 7.054 / 9.019 | 4.389 / 5.481 | 2.817 / 4.348 | 728 / 0 | 140 | 0.65 |
| Mixed | Tight | 6.943 / 8.443 | 4.351 / 5.540 | 3.544 / 4.625 | 556 / 0 | 126 | 1.35 |
| Mixed | Tight, DLL absent | 6.982 / 9.036 | 4.382 / 5.545 | 2.876 / 4.440 | 706 / 0 | 132 | 1.10 |
| Mixed | Pinned | 7.038 / 8.673 | 4.350 / 5.512 | 3.246 / 4.446 | 612 / 0 | 114 | 1.30 |
| Junction | Fixed | 7.577 / 9.285 | 4.693 / 5.638 | 2.982 / 4.432 | 1073 / 0 | 202 | 0.60 |
| Junction | Tight | 7.687 / 9.276 | 4.732 / 5.624 | 3.260 / 4.511 | 1073 / 0 | 211 | 1.35 |
| Junction | Tight, DLL absent | 7.434 / 8.803 | 4.697 / 5.625 | 3.972 / 4.746 | 805 / 0 | 167 | 1.00 |
| Junction | Pinned | 7.503 / 8.986 | 4.843 / 5.602 | 3.693 / 4.639 | 877 / 0 | 172 | 1.30 |

Neither 120 Hz arm admitted a sample. The worker status indicated no frame pulse for 131,072 of 131,072 measured slots. All 32,768 forced slots across the four arms recorded zero offers and observations. Of 216 primary comparisons with fixed, 0 exceeded the corresponding reference spread in every repeat and 0 had eight increases and a median above the spread.

| Mixed, settled CPU p95 | Compared with | Range | Median Δ | Positive | Eight shifts in ms |
| --- | --- | ---: | ---: | ---: | ---: |
| Tight | Fixed | 0.1495 | -0.0427 | 0/8 | -0.0050 -0.0147 -0.1086 -0.0216 -0.0393 -0.0721 -0.0461 -0.0529 |
| Missing | Fixed | 0.1495 | -0.0358 | 3/8 | +0.0070 -0.0424 -0.1608 -0.0292 -0.0933 +0.0542 -0.1117 +0.0225 |
| Pin | Fixed | 0.1495 | -0.0694 | 2/8 | +0.0351 -0.1341 -0.1146 -0.0557 -0.0831 -0.0107 -0.1973 +0.0644 |
| Tight | Missing | 0.1537 | +0.0176 | 5/8 | -0.0120 +0.0277 +0.0522 +0.0076 +0.0540 -0.1263 +0.0656 -0.0754 |
| Pin | Tight | 0.1465 | -0.0200 | 3/8 | +0.0401 -0.1194 -0.0060 -0.0341 -0.0438 +0.0614 -0.1512 +0.1173 |

In the original four settled mixed runs, Tight CPU p95 had increased
by 0.2512, 0.0676, 0.0569 and 0.0624 ms, exceeding the 0.0531 ms range
of fixed results every time. Including frames 2,049–2,175 gave a similar
warning. No service, CPU or GPU p95 or p99 crossed the strict threshold
for either the whole process or the forced interval. The original Tight
arm missed 86 more mixed and 98 more junction slots than fixed.

All eight new comparisons reversed the sign for that settled CPU metric.
Changing the library alone showed mixed signs. In both tests the Tight
worker reported no frame pulse in every measured interval. The new Tight
arm missed 172 fewer mixed slots and exactly as many junction slots as
fixed. No arm missed a 60 Hz slot in the repeat. This evidence leaves
the original timing shift unresolved. It does not establish either a
speedup from a dormant observer or equivalence. Do not relax the
headroom requirement or change thread scheduling on this basis.

### RX timing and pressure confirmation

The eight-pair repeat interleaved all six modes in 48 groups. The first
six rounds formed a Williams design with balanced order and immediate
predecessors. The last two reversed each other. Each group ran both
brushes in separate processes. All 96 were complete. Before re-entry,
each brush matched its full edit, camera, draw, variant, copy and
allocation sequence across all six modes.

The original eight warnings were all in mixed frames. Pre covers
0–2,047. Recovery covers 896–2,047. The ranges below are across the
eight new fixed runs. The last two columns compare each paired change
against the original and repeated ranges. Local is offline. Pin uses
the same page, preparation and staging limits as fixed. Levels are
medians of eight process percentiles. Count all misses.

Out of 312 equal-work comparisons with the fixed arm, 0 exceeded the repeat reference spread in all eight pairs. In 0, all eight differences were positive and the median increase exceeded that spread.

| Window | Mode | Measure | Spread ms | Median Δ ms | Higher | Above first spread | Above new spread |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| Pre | Local | P95WallMs | 0.6758 | +0.4385 | 8/8 | 8/8 | 1/8 |
| Pre | Pin | P95WallMs | 0.6758 | +0.3185 | 8/8 | 8/8 | 2/8 |
| Pre | Share | P95WallMs | 0.6758 | +0.4551 | 7/8 | 7/8 | 1/8 |
| Pre | Pin | P95CpuMs | 0.5698 | +0.2582 | 8/8 | 6/8 | 2/8 |
| Pre | Present | P95CpuMs | 0.5698 | +0.2351 | 6/8 | 5/8 | 2/8 |
| Pre | Share | P95CpuMs | 0.5698 | +0.4619 | 7/8 | 6/8 | 2/8 |
| Recovery | Share | P99WallMs | 0.9676 | +0.1210 | 5/8 | 2/8 | 1/8 |
| Recovery | Share | P95CpuMs | 0.4585 | +0.4169 | 7/8 | 6/8 | 3/8 |

| Mixed, before re-entry | Service p95 / p99 | CPU p95 / p99 | GPU p95 / p99 | Late 120 / 60 | Reads | Peak RSS / private MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Fixed | 4.705 / 5.584 | 4.147 / 4.985 | 0.302 / 0.313 | 1 / 0 | 0 | 75.7 / 364.1 |
| Pin | 5.088 / 6.439 | 4.379 / 5.267 | 0.303 / 0.312 | 25 / 0 | 353 | 82.6 / 369.5 |
| Local | 5.158 / 5.922 | 4.547 / 5.324 | 0.304 / 0.311 | 9 / 0 | 440 | 81.7 / 369.4 |
| Present | 5.078 / 5.697 | 4.499 / 5.163 | 0.301 / 0.312 | 2 / 0 | 528 | 81.8 / 369.4 |
| Share | 5.104 / 5.583 | 4.521 / 4.976 | 0.303 / 0.313 | 4 / 0 | 530 | 81.9 / 369.1 |
| Tight | 4.848 / 5.609 | 4.273 / 5.041 | 0.301 / 0.312 | 0 / 0 | 0 | 75.8 / 364.3 |

All three mixed service p95 comparisons were directionally concerning.
The offline and pinned estimates were higher in every pair, by medians
of 0.438 and 0.318 ms. The repeat's larger fixed range obscured these
differences in the strict check. They warrant a separate test of the
provider. In 128-slot blocks of forced denial, the offline CPU p95 had
a higher median than fixed in all eight rounds, with median paired
difference 0.201 ms. The analogous tight change was 0.040 ms. No block
was counted as an independent trial.

Across the 393,216 slots, there were 20,163 observations and 21
in-memory offers. The monitor reported disk pressure for 73,538 slots.
There were no readings or offers on any of the 49,152 forced slots.
The largest per-arm forced bracket p99 was 1.50 µs. Of 377 late
120 Hz slots, 87 exceeded 16.67 ms. Nineteen of those occurred at
compact re-entry. Fourteen occurred during forced denial. All fourteen
were delayed starts in fixed or tight controls with service under
16.67 ms.

The remaining 54 occurred near the end of the fourth sharing mixed run.
Fifty-one began over 16.67 ms late. Thirteen had service over 16.67 ms.
Fifty-three immediately followed an overrun. There were no observations
on these frames. The only offer in that process was at frame 1,567.
At frame 4,056 service took 101.638 ms, including 25.597 ms in
publication and 61.366 ms recording. The same frame took 1.698–3.159 ms
in five other runs with the same mode and rendering work. All six
uploaded 785,184 bytes with no new transfer allocation. GPU time was
0.208 ms, against a median 0.207 ms in the controls. The longest slot
reached 450.453 ms and the final slot was still 377.801 ms on that
clock. The record ended before recovery.

A second burst in a fourth sharing run warrants attention even though
the workload and timing differed from the main incident. These traces
cannot attribute either burst to the library or exclude an indirect
effect. The [earlier staging campaign](GridSharedStaging.md#rx-recurrences-across-two-workloads)
also found intermittent CPU delays on this PC without calibration.

We kept the original trials intact and repeated only the first two
orders, including all controls. These 24 fresh processes contained
98,304 slots. Pinned, offline and present each admitted observations in
all four processes. Sharing admitted two of four. The other two recorded
6,214 disk-pressure slots between them, zero reads and zero offers.
Across the fresh trials there were 6,864 reads, six local offers,
247 late 120 Hz slots and nine late 60 Hz slots. No observation occurred
in any of the 12,288 forced slots.

Replacing exactly those two complete orders left six orders shared
with the first analysis. This sensitivity check is correlated. The
mixed service p95 before re-entry was higher for pinned, local and
sharing than for fixed in all eight pairs, with median increases of
0.308, 0.454 and 0.498 ms respectively. During mixed recovery the
sharing CPU p95 increased in all eight, with a +0.629 ms median against
a fixed spread of 0.4085 ms. Six changes exceeded that spread. Two of
312 comparisons had both eight positive changes and a median larger
than the new fixed spread. No comparison exceeded that range in all
eight pairs. The second result is important despite the strict check.

### Startup and the Windows performance provider

P9u held camera position, edit order, geometry, copy and allocation
signatures fixed over 36 independent processes per host. In each of
six balanced orders, Bare omitted the monitor. Pulse started it with a
heartbeat and the opt-in test channel, without opening any counters.
Opened set up Windows counters but made no collections. Measured also
polled, with capacity permission held at zero. Pinned let the P10
controller observe with all three settings fixed. Later delayed opening
until after 18 inactive polls. Elapsed time includes instrumentation.
These private controls could withhold permission. None could fabricate it.

On the GTX the first counter setup in the ordinary pinned runs took a
median 197.88 ms on the worker. The other polls spent a median 7.54 ms
collecting counters. Out of 24,576 measured slots, 317 overlapped a poll.
The worker accumulated 423.01 ms of wall time per process at the median.
The frame thread did not wait on the worker. The cost of creating the
provider may affect work even when no observations are being made.

Before re-entry the pinned CPU p95 rose in six of six pairs relative to
Bare, by a median 0.229 ms. Publication p95 increased by 0.163 ms.
Measured, with no readings admitted, was also higher in all six.
Cumulative process faults up to slot 2,048 increased in all six pairs
for both cases. The medians of the paired changes were +20,288 and
+20,970 respectively. Opening without collection raised the fault count
in five pairs. The median change for delayed opening was +1,776.
The counts are a reason to investigate staging and CPU mesh creation.
They cannot locate individual faults.

The same RX checks showed a median increase of 31,881 process faults
before re-entry when opening without collecting. In all six pairs the
CPU p95 increased both before re-entry and during the 512-slot denial.
Most of this period came after setup had returned. An earlier decision
to start the observer can affect later work even after admission stops.

The table uses mixed edits at 4K. Each row covers six processes. Bare
gives the median CPU time in ms. Other rows show the median paired
difference from Bare. Parentheses count increases in the six pairs.
The first four columns use CPU p95 over frames 0–2,047, 384–895,
896–2,047 and 2,176–4,095, respectively. Full columns include all
4,096 measured frames. The last column sums late slots including
late starts. No arm changed the visual page size.

| PC | Worker | Before | Forced | Recovery | Settled | Full p95 | Full p99 | Late 120 / 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Bare | 4.786 | 5.355 | 4.534 | 4.232 | 4.365 | 5.541 | 476 / 0 |
| GTX | Pulse | -0.012 (3) | -0.085 (1) | +0.002 (3) | +0.051 (3) | +0.024 (4) | -0.040 (1) | 405 / 0 |
| GTX | Opened | +0.284 (5) | +0.064 (4) | +0.214 (5) | +0.070 (4) | +0.057 (5) | +0.115 (6) | 567 / 0 |
| GTX | Measured | +0.217 (6) | +0.048 (4) | +0.333 (6) | -0.034 (2) | +0.006 (3) | +0.063 (5) | 498 / 0 |
| GTX | Pinned | +0.229 (6) | -0.048 (2) | +0.216 (6) | +0.028 (4) | +0.033 (3) | +0.029 (3) | 424 / 0 |
| GTX | Later | +0.124 (4) | -0.009 (2) | -0.013 (3) | +0.028 (5) | -0.004 (3) | -0.002 (3) | 464 / 0 |
| RX | Bare | 4.327 | 4.640 | 4.073 | 3.531 | 3.643 | 5.287 | 32 / 0 |
| RX | Pulse | +0.048 (3) | -0.019 (2) | -0.168 (2) | +0.012 (4) | +0.003 (3) | +0.062 (4) | 45 / 0 |
| RX | Opened | +0.323 (6) | +0.168 (6) | +0.235 (5) | -0.020 (2) | +0.111 (5) | +0.398 (4) | 252 / 213 |
| RX | Measured | +0.352 (6) | +0.241 (6) | +0.350 (5) | +0.011 (4) | +0.113 (6) | +0.265 (5) | 151 / 0 |
| RX | Pinned | +0.521 (6) | +0.268 (6) | +0.603 (6) | -0.034 (2) | +0.019 (4) | +0.497 (5) | 107 / 0 |
| RX | Later | -0.142 (1) | +0.071 (4) | -0.186 (0) | -0.014 (2) | +0.036 (4) | +0.011 (3) | 36 / 0 |

P9u added thread and worker diagnostics. Use it to locate costs.
Use the separate release comparison for timing a build without them.
For instance, on RX the Opened case produced 213 late 60 Hz slots
in process two. Only 22 took longer than 16.67 ms to service.
It performed no collections, accepted no observations and offered
no summary. Frame 1,672 took 254.564 ms versus a 5.341 ms median
for the same work in the five other processes. Publication took
159.070 versus 2.773 ms and mesh handling 75.363 versus 1.648 ms.
Graphics took 0.306 versus 0.290 ms. All cases transferred 3,124,476
bytes with no new transfer. Frame-thread work rose from 19.71 to
40.28 million cycles. The cycle and wall-time ratios differ.
A local telemetry offer is unnecessary for this failure pattern.
The [timing controls](GridSharedStaging.md#rx-endurance-and-remaining-costs)
cover the intermittent host signal separately.

In six additional fresh processes per PC we timed the first call to
register a counter. It took 194–214 ms on the GTX host and 147–163 ms
on the RX. Changing counter order and using the localized API directly
did not eliminate that startup cost. The comparison used the existing
Windows language settings on these PCs. A direct path using English
counter names on other locales would not be reliable.

### Recovery during observed stalls

We reconstructed the prior interval from the absolute 120 Hz timer
and each actual start. The controller still used a 60 Hz reference.
For each of three RX incidents, extend from the frames taking over
50 ms through the contiguous run of scheduled finishes later than
16.67 ms. Every frame in each resulting span was late at 60 Hz.
The check covers 296 slots. The counter is read at the start of a
slot, before the workload for that slot.

| Process | Frames | Service above 50 ms | Suspended slots | Reads / offers | Longest service / graphics ms |
| --- | --- | ---: | ---: | ---: | ---: |
| P10 main, junction with local sharing | 2,640–2,670 | 1 | 7 | 0 / 0 | 54.904 / 0.204 |
| P10 repeat, mixed with local sharing | 4,043–4,095 | 4 | 17 | 0 / 0 | 101.638 / 0.208 |
| P9u counter opening only, mixed | 1,632–1,843 | 6 | 212 | 0 / 0 | 254.564 / 0.306 |

Every next frame after the eleven slow frames reported suspension.
Other slots could have just completed a healthy frame but still be
waiting for enough clear readings. The first process last read at
2,574 and resumed at 3,096, 3.742 seconds after the suspension
following frame 2,640. The repeat had no further reading before exit.
The last control intentionally granted no capacity. These are three
selected incidents. They cannot establish safety for all stalls.
A deadline can be missed on a frame that begins with room to spare.

## Image and controller checks

### Camera and shadow parity

Staging a 4 × 4 array of grid pairs exposed a stale shadow map. The
original test found a 27-pixel discrepancy on both the GTX 1650 SUPER
and RX 7900 XT after restoring the far view. The camera, gameplay fields
and all edited cells had returned to their original state. On the GTX
six unchanged publications agreed with each other. On each card a forced
shadow rebuild and a separate shadows-off control each passed all 11
readbacks. The directional and spotlight
cache tests both failed before the change.

Those caches already drew the grid casters. They missed some changes
to the separate grid draw list when the scene's ordinary objects did
not change. The [shadow cache fix](../CurrentArchitecture/RenderingFoundation7Shadows.md#grid-shadow-reuse)
tracks the fine caster list separately. The permanent `TiledViews`
check stages one new pair per frame. It compares each of 11 readbacks
with a second viewport restricted to fine geometry and verifies
restoration. The two viewports can agree on a stale shadow, so
restoration is a separate condition.

### Simultaneous admissions and camera motion

A private workload overlay added a status display to the 4K mixed
scene. It admitted ten small meshes together, then withdrew them two
frames later. A separate 1,920 × 1,080 scene moved the camera past
sixteen grid pairs while mining one. Each study pinned the other two
controls. The observer was active and the library absent even with a
manually pinned cap. P9f used the P10 controller and renderer. Each
mode below includes two repeats of 4,096 frames. The pilots and the
earlier P9e comparison stay separate. Show covers just the 240
admission slots per run from frame 2,176 onward.

| PC | Display policy | Dedicated transfers | Service p95 / p99 | Show p95 / p99 | Late 120 / 60 |
| --- | --- | ---: | ---: | ---: | ---: |
| GTX | 32 KiB | 9,250 | 6.893 / 8.657 | 5.130 / 7.121 | 153 / 2 |
| GTX | Automatic | 5,774 | 6.906 / 8.351 | 4.961 / 5.717 | 107 / 0 |
| GTX | 16 KiB | 3,618 | 6.820 / 8.368 | 4.861 / 5.575 | 115 / 0 |
| RX | 32 KiB | 9,250 | 4.272 / 6.171 | 3.476 / 3.593 | 16 / 2 |
| RX | Automatic | 9,250 | 4.199 / 5.450 | 3.524 / 3.821 | 2 / 0 |
| RX | 16 KiB | 3,618 | 4.494 / 5.949 | 1.637 / 1.793 | 5 / 0 |

GTX selected 16 KiB at frame 1,570 in both repeats. RX kept 32 KiB.
Its automatic runs had 445 and 446 previous graphics submissions over
the 2.083 ms safety limit outside forced denial. Each occurred one
frame after hiding the display. The safe streak never exceeded 15 frames,
so neither run had a single observation. Pinning 16 KiB reduced transfer
count and display admission time but increased overall RX p95.
Any difference between automatic and 32 KiB on RX reflects variation
with the **same policy**. The two slow RX wide slots over 16.67 ms started
22.875 and 18.883 ms late. Service took 4.257 and 0.552 ms.

Across the six repeats and an automatic pilot, replay checked all 28,672
display frame choices per card against both fixed caps. Each of the
3,274 GTX and 979 RX signed predictions matched the difference in
dedicated transfers in the previous frame. Both positive and negative
results count. Only the pinned 16 KiB trials supplied RX predictions.

At the density boundary the original setting on one GTX repeat
changed from two preparations to one and then back. The other repeat
kept two. Both RX repeats changed twice or more. The controller now
enters the reduced budget at one triangle per eight viewport pixels
and restores two below one per ten. Both P9f repeats on each card
went from two jobs to one, at 1,700 on GTX and 1,709 on RX. They stayed
there for the rest of their 4,096 frames. All 33 readbacks per PC were
identical across the two diagnostic builds. The dense variants also
matched the forced shadow control.

| PC | Jobs per publication | Service p95 / p99 | Late 120 / 60 |
| --- | --- | ---: | ---: |
| GTX | Two | 6.671 / 8.348 | 135 / 0 |
| GTX | Automatic | 6.075 / 8.126 | 96 / 0 |
| GTX | One | 6.011 / 7.855 | 70 / 0 |
| RX | Two | 4.411 / 5.260 | 4 / 0 |
| RX | Automatic | 4.337 / 4.915 | 3 / 0 |
| RX | One | 4.255 / 4.694 | 7 / 1 |

The RX automatic pilot missed three 60 Hz slots in succession. The
first started 25.539 ms late and took 1.134 ms to service. The next two
started late as well. Neither a sample nor a policy change occurred
in these three slots. The one-job RX control also had an 18.853 ms
late start. No timing in these supplementary arms enters the main results.

## Upload costs and frame timing

### Where two GTX mesh delays occurred

An earlier P9f pilot spent 15.407 ms applying one packet, against
0.261 ms in a matched repeat. A wide-cap run spent 16.872 ms against
1.252 ms. Neither event admitted a sample. A separate P9g diagnostic
bracketed packing and individual SDL calls without changing the scene.
It matched all 49,152 frame choices in four orders. Two transfer
intervals exceeded 8.33 ms. They are **new** observations. Neither
took 16.67 ms in total service.

| GTX run and frame | Mesh ms | Transfer creation ms | Slowest creation ms | CPU Mcycles | GPU ms | GPU copy ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Automatic 3, 156 | 9.497 | 9.295 | 7.668 | 3.92 | 1.720 | 0.018 |
| Automatic 1, 156 | 0.782 | 0.644 | 0.103 | 3.89 | 1.731 | 0.018 |
| Wide 4, 2,364 | 8.552 | 8.374 | 7.256 | 3.75 | 2.428 | 0.017 |
| Wide 1, 2,364 | 0.896 | 0.729 | 0.137 | 3.89 | 1.841 | 0.017 |

The long interval was inside transfer-buffer creation. Frame-thread
cycles were similar to those in the controls. That distinguishes an
elapsed delay from a proportionate rise in CPU work. It does not
distinguish driver waits from scheduling or establish that the earlier
P9f events had the same cause. Across 2,048 display admissions per cap,
median per-run p95 for transfer-buffer creation was 1.059 ms wide
and 0.260 ms narrow. Mesh application was 1.253 and 0.452 ms.
Mapping p95 was below 0.002 ms in each.

## Controls and artifacts

The local GridCalibration evidence directory contains the frozen orders,
plans, manifests and raw traces. Keep hardware details and session traces out of
calibration sharing. Check the recorded hashes before comparing results.

- `P10Identity.log` records the input and kit comparison.
  `TrialMethods.md` and `FollowupControls.md` define the timing checks.
  `VetoPlan.json` supplies balanced cases and brush orders. Recheck the
  draw, copy, allocation and edit signatures before comparing costs.
- The P9f display adds ten small meshes on phase four of each eight-frame
  cycle and removes them on phase six. P9g retains that sequence and times
  host operations. P9j moves retirement one slot earlier or reduces the
  display to six meshes, keeping separate controls for each change.
  P9k switches between displays when visual owners retire. Each arm
  checks its own field encoding and the original mining and camera trace.
- `TransferReplay.py`, `TransferTailAnalysis.py`, `DisplayPhaseReview.py`
  and `DisplayTransitionReview.py` compare actual transfer creation against
  the two manually pinned caps. At frame N the estimator reports its
  projection for frame N−1. The actual cap applies to N. Score these
  separately. Keep a negative net saving when the smaller limit costs
  more transfers.
- `DisplayIncidents.py` pairs each frame with a 60 Hz miss or at least
  8.33 ms of mesh application with another process at the same frame,
  geometry, transfer count and actual cap. It prefers the other order of
  the same case without filtering on speed. The admission controls are
  diagnostic overlays. The engine does not add a display, alter clocks
  or run these probes during gameplay.

## References behind the controls

The sources informed the questions and timing boundaries. All thresholds
and measurements here belong to this Engine and these workloads.

- [动态分辨率](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/dynamic-resolution?application_version=4.27)
  and [Dynamic Resolution in Unreal Engine](https://dev.epicgames.com/documentation/unreal-engine/dynamic-resolution-in-unreal-engine?lang=en-US)
  discuss using timing history and waiting between changes. Here the controller
  limits work on visual meshes and preserves the chosen resolution.
- [Track timing and thermal data](https://docs.unity.com/ja-jp/engine/6000.3/manual/analysis/runtime-performance-scaling/adaptive-performance/performance-metrics/track-timing-thermal-data)
  and [Vulkan profiling](https://docs.vulkan.org/guide/latest/profiling.html)
  inform the separate accounting of host, GPU and wait intervals.
- [GPUs in the Task Manager](https://devblogs.microsoft.com/directx/gpus-in-the-task-manager/),
  [PdhGetFormattedCounterArrayW 函数](https://learn.microsoft.com/zh-cn/windows/win32/api/pdh/nf-pdh-pdhgetformattedcounterarrayw)
  and [IDXGIAdapter3::QueryVideoMemoryInfo](https://learn.microsoft.com/ja-jp/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo)
  provide background on the pressure monitor. Reject collections that
  do not fit the scratch space or have no matching hardware adapter.
- [RFC 9458, Oblivious HTTP](https://www.ietf.org/ietf-ftp/rfc/rfc9458.html#section-1)
  explains why connection metadata matters even with a small payload.
  This implementation makes no calibration requests over a network.
- [About Performance Counters](https://learn.microsoft.com/en-us/windows/win32/perfctrs/about-performance-counters)
  recommends low frequency polling. The Windows worker waits a full second
  between attempts. [パフォーマンス データの収集](https://learn.microsoft.com/ja-jp/windows/win32/perfctrs/collecting-performance-data)
  describes the two samples required for rate counters. The first poll
  after an interruption primes these counters and grants no capacity.
- [PdhAddEnglishCounterW 函数](https://learn.microsoft.com/zh-cn/windows/win32/api/pdh/nf-pdh-pdhaddenglishcounterw)
  explains the treatment of wildcards during localization. Read the
  instances together using [PdhGetFormattedCounterArrayW](https://learn.microsoft.com/en-us/windows/win32/api/pdh/nf-pdh-pdhgetformattedcounterarrayw).
  An incomplete array cannot authorize calibration.
- [QueryThreadCycleTime 函数](https://learn.microsoft.com/zh-cn/windows/win32/api/realtimeapiset/nf-realtimeapiset-querythreadcycletime)
  cautions against converting cycle counts into elapsed time.
  [PROCESS_MEMORY_COUNTERS_EX](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-process_memory_counters_ex)
  reports faults for a process. The diagnostic takes differences at the
  existing 128-frame memory checks. These counts cannot identify a specific
  allocation or tell how much time was spent reading from disk.
