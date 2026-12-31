---
status: validation
owner: engine-tests
date: 2026-12-31
source_base: 8fcff1de1ae554556a61896205a1b7f123ea57e2
---

# What the grid capacity monitor costs

The integrated [capacity monitor](../../src/host/calibration/PressureMonitor.cpp)
leaves Windows counters closed through the first five one-second
wakes. It also skips three checks after two consecutive refusals
due to pressure or failed readings. There is no queue of missed
samples. Recovery requires a fresh rate baseline and consecutive
healthy readings. In the interim the host cannot authorize sampling
from a stale reading. The two changes have separate motivations.
Opening the provider can affect the early frame times. Rechecking a
busy resource every second can do work that has no chance of letting
the controller proceed.

See the [production comparison](GridCalibrationRelease.md) for
both changes together, including the revised page allowance. Only
an opted-in session can start the monitor. The tests below include
diagnostic builds that can suppress work or change a timer. None of
those controls can enable a sample without a healthy host.

## What the controls isolate

In the [original comparison](GridCalibration.md), even a run with
no observations had to decide to abstain. The
[startup controls](GridCalibrationDiagnostics.md#startup-and-the-windows-performance-provider)
also found a cost before any Windows counter collection. On the RX,
opening the provider and leaving it idle raised CPU p95 through the
first veto in six of six pairs. This matters because a frame timer
around the controller cannot see work caused elsewhere in the process.

The following tests keep the original 32-cell geometry and upload
policy even when the observer would normally recommend a change.
Each run uses the same offscreen hardware workload at 4K. All GPU
work is real. A synthetic veto only removes clearance. The host can
deny additional work at any time. The 120 Hz absolute schedule and
the 60 Hz observer target serve different purposes. Read late 120 as
a missed 8.33 ms slot including delayed starts. A missed 60 Hz slot
exceeds 16.67 ms. The totals include effects of warm-up on later work.
They exclude warm-up frames.

The process is the unit of replication. Each timing change is paired
within the same PC and order. All durations include the costs of that
test's own instrumentation. A delay in startup may simply move work
into recovery. The repeated-pressure and return controls check this
separately. They do not establish a bound on every Windows provider
or prove equality when timings overlap.

The P9v RX run used the original idle-window protocol for one
complete order. A competing benchmark and later sustained desktop
activity prevented further starts. The separately authorized
background protocol was used for the remaining five orders and
all RX startup, pause and return tests below. The host effectively
experienced different conditions. For example, peak concurrent
GPU activity was 17.85% in the six idle-window processes and 9.90%
in the later 30. Keep these orders separate. The integrated
[release report](GridCalibrationRelease.md) describes the change
in launch protocol. No controller admission threshold changed.

The RX rows below report measured host conditions. Both initial
activity columns show minimum / median / maximum percentages.
Other peak is the largest concurrent GPU reading during the runs.
Temperatures are sampled maxima in °C. Used is peak total dedicated
GPU memory. Free is minimum available host memory. Memory is in MiB.

| Study | Window | Processes | Initial GPU | Initial other | Other peak | Edge | Hotspot | VRAM | Used | Free |
| --- | --- | ---: | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| P9vImpact | Idle window | 6 | 1 / 7.0 / 12 | 0.3 / 2.92 / 8.38 | 17.85 | 42 | 53 | 59 | 5277 | 11031 |
| P9vImpact | Background | 30 | 0 / 9.0 / 13 | 6.98 / 7.77 / 7.94 | 9.9 | 44 | 55 | 61 | 4713 | 11890 |
| P9wDelay | Background | 36 | 0 / 10.0 / 27 | 7.04 / 7.78 / 8.06 | 10.27 | 44 | 55 | 61 | 4714 | 12323 |
| P9sCooldown | Background | 36 | 2 / 10.0 / 21 | 7.05 / 7.78 / 8.04 | 9.92 | 44 | 55 | 61 | 4713 | 12295 |
| P9tCadence | Background | 50 | 8 / 10.0 / 59 | 6.96 / 7.81 / 8.48 | 10.08 | 44 | 56 | 62 | 4717 | 11700 |
| P9rShift | Background | 64 | 0 / 10.0 / 14 | 6.99 / 7.78 / 8.01 | 10.48 | 44 | 56 | 62 | 4715 | 11769 |

### Separating a late start from a slow frame

In P9v we used the earlier observer controls and timed mesh writes at
each of 512 edit positions per process. Bare kept the worker disabled.
Opened registered Windows counters without polling. Measured polled
and withheld permission. Later delayed opening by 18 polls.
The GTX repeated each control six times. On the RX there were one
idle-window and five background measurements per control. Neither RX
group alone reaches the six-pair threshold used in this study.

On the GTX the first half with the provider open but idle cost
0.122 ms more at CPU p95, in six of six pairs. The corresponding
conversion changed by 0.042 ms, also in six pairs. The number
of faults during conversion rose in four. Extra faults often
coincided with slower writes, but the direction varied across
runs. Neither the fault count nor the measured observer interval
explains every deadline miss.

In the first RX P9v Measured process, frame 4,027 ended at
76,560,588,804,500 ns on the process clock. The next start was
76,562,011,659,400 ns. The **1,422.855 ms gap** left only 68
slots in the test. All 68 ended late at 60 Hz. The first one
started 1,415.571 ms late and took 1.150 ms to service. The
maximum service time in the entire run was 12.431 ms.

The worker checked for a heartbeat during the gap and returned
NoFrames in 3.4 µs, with no collection. The measured control
had no reads or offers anywhere in the process. Its last provider
call before the gap had ended before frame 4,027 began. The interval
between the [draw completion and next start](../../tests/blockgrid/hardware/GridHardware.cpp)
includes trace processing, safety polling, timer pacing and any time
the thread did not run. We have no trace separating those components.
The event stays in the deadline totals. No measured GPU draw,
edit or observer call lasted 1.4 seconds. See the frame, poll,
calibration and CPU phase records in `RXP9vImpactMeasured1/Measured`.

The first Later process also missed two slots at 60 Hz. Frame 1,781
started 25.320 ms late and needed 0.846 ms of service. The following
frame took 0.455 ms. Both carried a missing-frame reading and denied
observation. All 30 background processes in this write-cost control
met 60 Hz. Neither setting rules out further stalls.

## Choosing when to check capacity

### Separating startup from recurring costs

P9w used the original safety checks. It delayed the earliest possible
Windows registration to one of five monitor polls. An unsafe or
stale frame could delay it further. A fixed control ran without the
monitor. We pinned the other five processes to the same geometry,
carried out six balanced orders per PC and injected two separate
periods of pressure. Calibration sharing used the in-memory test
library. The harness withdrew consent at slot 2,432 while capacity was
denied. No observations occurred in slots 384–895 or 2,304–2,815.
No offers occurred after withdrawal.

The setup range is the first measured slot overlapping or preceding
provider opening in each of six processes. Negative positions are
warm-up. Worker time is the median total across the session.
Early counts sessions learning before re-entry at 2,048. Recovered
counts those with an observation after the second veto. The two
miss counts include all 24,576 slots per row, including warm-up
effects on measured work.

| PC | First poll | Setup range | Worker ms | Early | Ever stable | Recovered | Reads | Offers | Late 120 / 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Fixed | n/a | 0.0 | 0 | 0 | 0 | 0 | 0 | 446 / 0 |
| GTX | 1 | -11 to -11 | 389.8 | 6 | 6 | 6 | 1,824 | 6 | 555 / 0 |
| GTX | 3 | 229 to 230 | 369.0 | 6 | 6 | 6 | 1,813 | 6 | 486 / 0 |
| GTX | 6 | 950 to 950 | 359.0 | 6 | 6 | 6 | 1,682 | 6 | 430 / 0 |
| GTX | 10 | 1070 to 1070 | 356.3 | 6 | 6 | 6 | 1,627 | 6 | 421 / 0 |
| GTX | 19 | 2151 to 2152 | 283.9 | 0 | 6 | 6 | 681 | 0 | 431 / 0 |
| RX | Fixed | n/a | 0.0 | 0 | 0 | 0 | 0 | 0 | 13 / 0 |
| RX | 1 | -11 to -11 | 418.7 | 6 | 6 | 6 | 1,892 | 6 | 8 / 0 |
| RX | 3 | 229 to 229 | 389.3 | 6 | 6 | 6 | 1,898 | 6 | 6 / 0 |
| RX | 6 | 949 to 950 | 382.1 | 6 | 6 | 6 | 1,747 | 6 | 16 / 0 |
| RX | 10 | 1070 to 1070 | 375.5 | 6 | 6 | 6 | 1,650 | 6 | 11 / 0 |
| RX | 19 | 2151 to 2151 | 280.0 | 0 | 6 | 6 | 681 | 0 | 7 / 0 |

Fixed gives median per-session times in ms. Every other row gives the
median of paired changes from fixed and the number of increases out
of six. The columns give p95 except where marked. Recovery starts
after the first veto and ends before re-entry. Return covers the
1,280 slots following the second veto.

| PC | Poll | First veto CPU | Second veto CPU | Recovery CPU | Return CPU | Full CPU | Full service | Full service p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Fixed | 5.267 | 4.301 | 4.478 | 4.260 | 4.363 | 6.976 | 8.593 |
| GTX | 1 | 0.062 (5) | -0.000 (3) | 0.432 (5) | -0.033 (2) | 0.039 (5) | 0.158 (6) | 0.149 (3) |
| GTX | 3 | 0.011 (4) | -0.056 (2) | 0.326 (5) | 0.014 (4) | 0.027 (4) | -0.046 (3) | 0.063 (5) |
| GTX | 6 | 0.060 (5) | -0.053 (1) | -0.048 (2) | -0.021 (1) | -0.056 (1) | -0.100 (1) | -0.024 (3) |
| GTX | 10 | 0.020 (4) | 0.086 (4) | 0.065 (4) | 0.021 (4) | -0.000 (3) | -0.040 (2) | -0.008 (3) |
| GTX | 19 | 0.019 (3) | 0.010 (3) | -0.006 (3) | -0.011 (3) | -0.027 (2) | 0.030 (4) | -0.037 (3) |
| RX | Fixed | 4.633 | 3.680 | 3.808 | 3.558 | 3.686 | 4.280 | 5.612 |
| RX | 1 | 0.160 (5) | -0.070 (1) | 0.451 (6) | -0.007 (3) | -0.039 (2) | 0.009 (3) | 0.073 (4) |
| RX | 3 | 0.240 (5) | -0.058 (2) | 0.054 (4) | -0.041 (2) | -0.064 (1) | -0.084 (1) | 0.011 (3) |
| RX | 6 | 0.040 (4) | -0.064 (1) | 0.020 (4) | -0.046 (2) | -0.056 (1) | -0.094 (2) | -0.071 (3) |
| RX | 10 | 0.039 (4) | -0.089 (1) | -0.109 (1) | -0.047 (2) | -0.058 (1) | -0.076 (2) | 0.011 (3) |
| RX | 19 | 0.075 (4) | -0.028 (2) | -0.068 (2) | 0.037 (4) | -0.015 (2) | 0.080 (4) | 0.024 (3) |

In the RX timing control with the original veto, opening the
provider on wake one coincided with a 0.451 ms increase in
recovery CPU p95 against fixed in all six pairs. Waiting through
wake five reduced the median difference to 0.020 ms, with four
increases. All six still reached a stable decision by re-entry.
Waiting until wake 19 prevented all six from doing so. The sixth
wake overlapped denial, so the first actual setup was at frames
949–950. The new schedule still missed 16 of 24,576 slots at
120 Hz versus 13 with fixed settings. There were no 60 Hz misses
in the 36 RX processes.

### Moving the pressure interval

In P9w the first pressure interval overlapped worker poll six. This
delayed opening until approximately frame 950 on the GTX. A separate
control moved the same 512-slot veto eight complete edit cycles later,
to 1,408–1,919. It kept the original controller, 32-cell manual
settings, frame deadlines and admission checks. The new validation
script rejected an unmodified trace for having the old schedule. Each
arm ran in eight balanced orders with both brushes on each PC. No call
timers were added to the render loop. The diagnostic recorded one
startup duration per process and wrote it at shutdown.

The first check of four GTX groups failed in the second parser.
The main analyzer required the new interval but a supporting loader
still required the original one. We preserved the failed scripts
and reviewed the original traces again with both parsers set to
the new interval. Each parser accepted its own schedule and rejected
the other at the exact pressure assertion across two original and
eight moved traces. This changed no input, ordering or measurement.
See Moved.md and ScheduleCheck.py in the local evidence.

Each row covers 32,768 slots. Open gives the median duration of the
first poll opening the provider. Early, ever and back count sessions
learning before the veto, learning at any time and resuming reads after
the veto. On time/s is the number meeting a 120 Hz schedule normalized
to one second. Memory figures are the highest readings.

| PC | Brush | Earliest poll | Actual | Open ms | Early / ever / back | Reads / offers | Late 120 / 60 | On time/s | RSS / commit MiB |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Mixed | Fixed | — | — | 0 / 0 / 0 | 0 / 0 | 635 / 0 | 117.67 | 95.4 / 340.6 |
| GTX | Mixed | 1 | 1 | 197.7 | 8 / 8 / 8 | 3,662 / 8 | 709 / 0 | 117.40 | 102.1 / 345.4 |
| GTX | Mixed | 6 | 6 | 195.2 | 7 / 8 / 8 | 3,270 / 8 | 580 / 0 | 117.88 | 102.1 / 347.7 |
| GTX | Mixed | 10 | 10 | 196.4 | 0 / 8 / 8 | 2,358 / 8 | 539 / 0 | 118.03 | 102.6 / 347.0 |
| GTX | Junction | Fixed | — | — | 0 / 0 / 0 | 0 / 0 | 998 / 0 | 116.35 | 94.1 / 338.6 |
| GTX | Junction | 1 | 1 | 199.5 | 7 / 8 / 8 | 3,884 / 8 | 774 / 0 | 117.17 | 101.6 / 345.6 |
| GTX | Junction | 6 | 6 | 199.8 | 5 / 8 / 8 | 3,212 / 8 | 935 / 0 | 116.58 | 101.3 / 345.3 |
| GTX | Junction | 10 | 10 | 198.0 | 0 / 8 / 8 | 2,401 / 8 | 969 / 0 | 116.45 | 102.3 / 343.6 |
| RX | Mixed | Fixed | — | — | 0 / 0 / 0 | 0 / 0 | 17 / 0 | 119.94 | 83.3 / 371.2 |
| RX | Mixed | 1 | 1 | 164.5 | 8 / 8 / 8 | 3,971 / 8 | 14 / 0 | 119.95 | 89.4 / 376.8 |
| RX | Mixed | 6 | 6 | 163.4 | 7 / 7 / 7 | 3,080 / 7 | 10 / 0 | 119.96 | 89.4 / 376.6 |
| RX | Mixed | 10 | 10 | 163.1 | 0 / 8 / 8 | 2,444 / 8 | 13 / 0 | 119.95 | 162.3 / 445.2 |
| RX | Junction | Fixed | — | — | 0 / 0 / 0 | 0 / 0 | 26 / 0 | 119.90 | 82.0 / 371.0 |
| RX | Junction | 1 | 1 | 163.5 | 8 / 8 / 8 | 4,027 / 8 | 12 / 0 | 119.96 | 88.8 / 375.7 |
| RX | Junction | 6 | 6 | 163.4 | 8 / 8 / 8 | 3,380 / 8 | 15 / 0 | 119.95 | 89.2 / 376.4 |
| RX | Junction | 10 | 10 | 164.3 | 0 / 8 / 8 | 2,446 / 8 | 14 / 0 | 119.95 | 88.9 / 375.9 |

Moving the veto exposed a tradeoff on the GTX. Every sixth-wake
run resumed, though only 12 of 16 reached a stable result before
the veto. None of 16 did so when waiting for wake ten. During the
veto the mixed p95 penalty against fixed fell from 0.379 ms to
0.092 ms when waiting through five wakes. In all eight direct
pairs service p95 fell compared with immediate opening. The
remaining rise relative to fixed occurred in six pairs. Junction
service p95 during the veto fell by 0.145 ms compared with fixed.

The sixth-wake mixed arm missed 580 slots across eight runs, down
from 709 with immediate opening and 635 with no calibration. On
junctions the corresponding counts were 935, 774 and 998. Settled
junction p99 rose by 0.686 ms versus immediate opening in the
median pair, with six increases. Against fixed the same comparison
was −0.191 ms with three increases. The mixed opening p99 also
rose by 0.266 ms in seven pairs versus fixed before the deferred
provider could open. The p99 of the host check rose in all pairs
by about 0.6–0.9 µs at every stage. This small direct cost cannot
be used to dismiss timing changes elsewhere.

On the RX, sixth-wake registration overlapped real work before
the shifted veto. During the veto mixed service p95 moved from
+0.504 ms in all eight immediate pairs to −0.101 ms against fixed,
with one increase. Compared directly with immediate opening the
change was −0.755 ms with no increases. In the earlier interval
896–1,407, service p95 was still 0.506 ms above fixed in seven
pairs. This was 0.480 ms below immediate opening in the median
pair. The cost did not vanish. During the veto the median junction
change versus fixed was +0.005 ms with four increases.

Fifteen of 16 sixth-wake sessions learned before the veto and
resumed afterward. Mixed round eight had no clear reading. It
reported the network veto in 2,518 slots and never observed. The
tenth-wake control missed the early learning opportunity in all 16
sessions but learned later. The 64 RX processes met every 60 Hz
slot. Only the mixed tenth-wake group exceeded 90 MiB peak resident
memory, reaching 162.3 MiB. This is a process reading and cannot
be attributed to a specific allocation.

### Costs while repeatedly denied

On the RX, P9u recorded 123 disk refusals across six processes in two
consecutive rounds. Of these, 112 immediately followed another disk
refusal. They cost 1,234 ms of background counter collection in total.
A refusal means that a counter exceeded its threshold or was unusable.
We cannot conclude that any particular device was busy. The GTX had no
such readings in P9u but had 17 in P9v, including 14 repetitions costing
125 ms. The render thread did not wait for these reads.

P9s tested a pause of three worker polls after two consecutive refusals.
It required unprimed rates on resumption and two actual clear polls.
Each control used 4,096 measured mixed slots, a 32-cell partition,
a 512-frame veto and six balanced orders. Fixed disabled the worker.
Normal enabled the proposed policy without any added refusal. Busy
and Pause changed any actual clearance at polls 10–22 to disk pressure.
Short and Single did so only at poll 14. Busy and Short used the old
cadence. Pause and Single used the new one. No test could convert a
host refusal into a clearance.

Calls, skipped polls and median collector time cover polls 10–22.
Worker time covers a whole process including opening. Denied checks
count frame decisions entirely between worker polls, with no valid
witness at the time. Resumed and learned count sessions reading and
learning after poll 22. Counts include all six processes in each row.

| PC | Control | Calls / skipped | Collector ms | Worker ms | Denied checks | Reads / offers | Resumed / learned | Late 120 / 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Fixed | 0 / 0 | 0.00 | 0.00 | 0 | 0 / 0 | 0 / 0 | 503 / 0 |
| GTX | Busy | 75 / 0 | 96.56 | 421.03 | 15,840 | 1,027 / 6 | 6 / 6 | 461 / 0 |
| GTX | Pause | 42 / 36 | 54.10 | 378.64 | 15,840 | 1,044 / 6 | 6 / 6 | 458 / 0 |
| GTX | Normal | 78 / 0 | 98.65 | 425.07 | 7,923 | 2,577 / 6 | 6 / 6 | 471 / 0 |
| GTX | Short | 78 / 0 | 96.03 | 420.25 | 8,760 | 2,685 / 6 | 6 / 6 | 479 / 0 |
| GTX | Single | 76 / 0 | 94.38 | 424.21 | 10,080 | 2,325 / 6 | 6 / 6 | 541 / 0 |
| RX | Fixed | 0 / 0 | 0.00 | 0.00 | 0 | 0 / 0 | 0 / 0 | 13 / 0 |
| RX | Busy | 78 / 0 | 128.85 | 468.82 | 15,941 | 1,069 / 6 | 6 / 6 | 125 / 113 |
| RX | Pause | 42 / 36 | 70.46 | 403.55 | 15,846 | 1,103 / 6 | 6 / 6 | 14 / 0 |
| RX | Normal | 78 / 0 | 129.11 | 472.34 | 6,479 | 2,947 / 6 | 6 / 6 | 12 / 0 |
| RX | Short | 78 / 0 | 129.21 | 472.85 | 7,919 | 2,946 / 6 | 6 / 6 | 9 / 0 |
| RX | Single | 78 / 0 | 129.64 | 467.57 | 7,916 | 2,946 / 6 | 6 / 6 | 7 / 0 |

The reduction is the median paired percentage over polls 10–22. The
threshold columns count pairs with at least 25% less work out of the
pairs in which the original code made a collection. A single refusal
should have no effect on cadence.

| PC | Window | Call reduction | ≥25% | Time reduction | ≥25% |
| --- | --- | ---: | ---: | ---: | ---: |
| GTX | Pause | 43.91% | 6 / 6 | 44.63% | 6 / 6 |
| GTX | Single | 0.00% | 0 / 6 | 1.55% | 0 / 6 |
| RX | Pause | 46.15% | 6 / 6 | 45.46% | 6 / 6 |
| RX | Single | 0.00% | 0 / 6 | 0.34% | 0 / 6 |

Every pair on both hosts reduced collector time and calls by at least
25% in the sustained veto. The paired median time reductions were
44.63% on the GTX and 45.46% on the RX. All 12 paused processes
resumed and learned. Poll 14 alone did not trigger a pause when
both neighboring checks were healthy. On the RX, return CPU p95
rose 0.039 ms against Busy in six of six pairs. The next check tests
whether the cost persists without the diagnostic clocks.

### A slow interval during repeated denial

On the RX, one of the six Busy trials accounts for all 113 slots
above 16.67 ms in P9s. Nine frames took more than 16.67 ms of
service. None overlapped a measured capacity poll. All nine denied
observation and preceded the next worker entry by at least 117 ms.
A 163.663 ms counter collection at poll 22 started **after** the
service spikes. It overlapped the resulting backlog.

Frame 2,472 in that process took 176.312 ms including 84.496 ms in
publication and 42.171 ms handling meshes. GPU time was 0.213 ms and
the timed observer interval was 0.9 µs. Another denied frame in the
burst measured 581.1 µs around the observer. It began and ended
the surrounding CPU phase on different logical processors. A wall
clock interval can include descheduling anywhere in the timed code.

The table compares exactly the same positions in the six Busy
processes. The signature includes edits, draws, triangles, upload
bytes, mesh creations and transfer creations. Mcycles is the sum of
the current thread's Windows cycle deltas. Moved counts frames with
different processor numbers at the four probe points.

| Round | Service sum 2,464–2,576 ms | Mcycles | Moved | Service at 2,472 ms | Mcycles at 2,472 | GPU ms |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 135.522 | 308.251 | 94 | 4.842 | 18.119 | 0.205 |
| 2 | 154.189 | 310.366 | 97 | 4.840 | 17.798 | 0.200 |
| 3 | 133.127 | 328.891 | 93 | 4.584 | 17.129 | 0.200 |
| 4 | 135.468 | 306.458 | 97 | 3.956 | 14.489 | 0.201 |
| 5 | 136.783 | 325.400 | 99 | 4.922 | 18.342 | 0.199 |
| 6 | 828.774 | 452.506 | 104 | 176.312 | 28.486 | 0.213 |

The change in charged cycles is much smaller than the change in
elapsed time. Processor changes were common even on fast frames.
The sample cannot distinguish waiting, clock behavior and host
scheduling. Do not convert these cycles into seconds or infer a
cause from the processor numbers. This result rules out a direct
overlap with the next counter call. It does not establish that
a pause would have prevented the burst. The first fixed process
also reached 155.0 MiB RSS and 441.4 MiB commit without a single
60 Hz miss. See `CompareBusy.py` and `RXP9sBusyFrames.csv`.

### Does the cost move into recovery?

We retested the pause with the unmodified P10 renderer and frame loop.
The only overlay runs on the worker. It records the poll disposition
in a fixed array, without extra clocks, then writes it on exit.
The 4K mixed brush retained all three pinned settings, genuine pressure
checks, the 512-slot veto and a test sink. A second veto refused any
clear worker reading from wake 10 through 22. It could never force a
clear result. Ten balanced orders of five modes gave 50 separate
processes on each PC. The 128 warm-up slots were excluded. No run
was removed for having a busy host.

- Fixed leaves calibration off.
- First and Hold can start on the first wake. Hold adds the pause.
- Sixth and Together wait through five wakes. Together adds the pause.

The early veto spans slots 384–895. The second interval spans
1,280–2,303 within the repeated refusal. The later period starts at
2,432. The primary return period spans 3,200–4,095. These intervals
overlap. The test checks actual reads in the two denied intervals.
Recovery counts runs with a read on or after slot 2,304 and those
with a stable decision there. Held counts only pauses inside wakes
10–22. Pace counts on-time slots per second of scheduled work.
Memory shows maximum resident and private MiB. Times are medians
of ten process percentiles in ms.

| Host | Mode | Late 120 / 60 | Pace | CPU p95 / p99 | GPU p95 / p99 | Service p95 / p99 | Memory | Held | Reads / offers | Recovery |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Fixed | 871 / 0 | 117.45 | 4.401 / 5.573 | 3.128 / 4.533 | 7.017 / 8.844 | 95.2 / 340.2 | 0 | 0 / 0 | 0 / 0 |
| GTX | First | 823 / 0 | 117.59 | 4.416 / 5.637 | 3.651 / 4.583 | 7.059 / 8.721 | 101.8 / 346.8 | 0 | 1,688 / 10 | 10 / 10 |
| GTX | Hold | 841 / 0 | 117.54 | 4.406 / 5.614 | 3.605 / 4.679 | 7.066 / 8.724 | 102.6 / 344.9 | 60 | 1,743 / 10 | 10 / 10 |
| GTX | Sixth | 764 / 0 | 117.76 | 4.363 / 5.586 | 3.511 / 4.515 | 6.963 / 8.571 | 101.9 / 346.2 | 0 | 1,712 / 10 | 10 / 10 |
| GTX | Together | 668 / 0 | 118.04 | 4.334 / 5.537 | 3.935 / 4.776 | 6.948 / 8.399 | 101.9 / 347.3 | 60 | 1,738 / 10 | 10 / 10 |
| RX | Fixed | 20 / 0 | 119.94 | 3.697 / 4.935 | 0.301 / 0.313 | 4.325 / 5.558 | 153.5 / 439.4 | 0 | 0 / 0 | 0 / 0 |
| RX | First | 27 / 0 | 119.92 | 3.663 / 5.016 | 0.302 / 0.312 | 4.315 / 5.625 | 89.5 / 376.0 | 0 | 1,824 / 10 | 10 / 10 |
| RX | Hold | 17 / 0 | 119.95 | 3.647 / 4.994 | 0.304 / 0.312 | 4.255 / 5.691 | 90.0 / 376.6 | 60 | 1,837 / 10 | 10 / 10 |
| RX | Sixth | 19 / 0 | 119.94 | 3.654 / 4.958 | 0.302 / 0.312 | 4.249 / 5.628 | 89.4 / 376.8 | 0 | 1,823 / 10 | 10 / 10 |
| RX | Together | 18 / 0 | 119.95 | 3.604 / 4.933 | 0.301 / 0.312 | 4.200 / 5.625 | 89.9 / 376.6 | 60 | 1,845 / 10 | 10 / 10 |

Each cell gives the paired median service p95 difference in ms and
the count of increases in parentheses. Return p99, CPU p95 and the
number of late 120 Hz slots use their named metrics. An increase in
return service p95 in seven pairs is a warning. Eight increases
in CPU or service tails or deadline misses also require review.
Check the fixed comparison independently even if polling costs fall.

| Host | Reference | Test | Original veto | Repeated veto | Later | Return | Return p99 | Return CPU | Return late | Full p95 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | First | Hold | 0.023 (7) | -0.098 (3) | 0.009 (5) | -0.035 (5) | 0.099 (7) | -0.011 (4) | 2.5 (7) | -0.006 (4) |
| GTX | Sixth | Together | -0.023 (5) | 0.030 (5) | 0.062 (6) | -0.009 (5) | -0.218 (4) | 0.042 (7) | -4.0 (4) | 0.001 (5) |
| GTX | First | Sixth | 0.063 (7) | -0.280 (0) | -0.063 (4) | -0.111 (3) | -0.332 (4) | -0.053 (3) | -2.5 (4) | -0.076 (2) |
| GTX | First | Together | 0.047 (6) | -0.204 (1) | -0.015 (5) | -0.046 (3) | -0.080 (3) | -0.016 (4) | 1.5 (5) | -0.130 (2) |
| GTX | Fixed | First | -0.052 (3) | 0.133 (8) | 0.004 (5) | 0.024 (6) | -0.398 (3) | -0.010 (4) | -5.5 (3) | 0.036 (6) |
| GTX | Fixed | Hold | -0.047 (4) | 0.024 (6) | -0.008 (5) | 0.028 (6) | -0.531 (4) | 0.012 (5) | -1.0 (4) | 0.053 (6) |
| GTX | Fixed | Sixth | 0.045 (7) | -0.106 (3) | 0.005 (6) | -0.046 (4) | -0.216 (4) | -0.039 (4) | 0.0 (4) | -0.051 (4) |
| GTX | Fixed | Together | -0.080 (4) | -0.163 (2) | -0.075 (4) | -0.122 (3) | -0.483 (2) | -0.023 (4) | -5.0 (3) | -0.124 (2) |
| RX | First | Hold | 0.066 (8) | 0.030 (6) | -0.067 (2) | -0.084 (3) | -0.097 (4) | -0.042 (2) | 0.0 (0) | -0.033 (4) |
| RX | Sixth | Together | -0.062 (4) | -0.076 (2) | -0.044 (3) | -0.044 (3) | -0.232 (3) | -0.038 (4) | 0.0 (0) | -0.054 (3) |
| RX | First | Sixth | -0.048 (3) | -0.174 (4) | -0.036 (3) | -0.049 (4) | 0.044 (5) | -0.001 (5) | 0.0 (0) | -0.030 (4) |
| RX | First | Together | -0.020 (5) | -0.264 (3) | -0.050 (3) | -0.037 (3) | -0.092 (4) | -0.023 (4) | 0.0 (0) | -0.069 (3) |
| RX | Fixed | First | 0.124 (6) | 0.116 (6) | -0.018 (5) | -0.024 (4) | -0.037 (3) | 0.010 (6) | 0.0 (0) | -0.047 (4) |
| RX | Fixed | Hold | 0.155 (8) | 0.152 (7) | -0.076 (2) | -0.066 (2) | -0.126 (4) | -0.050 (2) | 0.0 (0) | -0.073 (3) |
| RX | Fixed | Sixth | 0.017 (5) | -0.025 (4) | -0.050 (3) | -0.073 (3) | 0.043 (5) | -0.027 (5) | 0.0 (0) | -0.049 (2) |
| RX | Fixed | Together | 0.081 (7) | -0.062 (4) | -0.075 (2) | -0.059 (2) | -0.057 (5) | -0.027 (4) | 0.0 (0) | -0.107 (3) |

### Interpreting the GTX returns

The earlier six-pair test raised a warning about service after the
pause. Against the original schedule, return p95 increased in four
of the ten new pairs for pause alone and in three with both changes.
Against fixed settings, the combined schedule had no eight-pair CPU,
service or deadline warning in any of the windows, including edits.
There were **zero** service or slot misses at 60 Hz in all 204,800
scheduled frames. At 120 Hz the combined schedule still missed 668
of 40,960 slots. Fixed missed 871. All 40 observing processes reached
a stable decision after the veto.

There is a measurable cost even with suspended sampling. Of 130
warnings across every comparison and window, 95 involved the timed
observer or surrounding interval. Against fixed, the combined
observer's p99 rose by 0.55 µs in the initial veto and 0.75 µs in
the repeated veto, in ten pairs out of ten. This includes checking
whether sampling is permitted. There were also warnings against
other observing schedules. GPU p99 during repeated veto was 0.345 ms
higher than delaying startup alone in the median pair. Later fence
p95 and GPU p99 rose by 0.123 and 0.063 ms versus opening at the
first wake. Each rose in eight pairs. Respectively zero, zero and
one difference exceeded the reference range. These are warnings
to check on the production executable. They do not identify a GPU
cause or justify a promise of zero cost.

### Interpreting the RX returns

All 40 observing processes resumed and reached a stable decision.
Across 204,800 measured slots there were no 60 Hz misses. The two
changes together missed 18 of 40,960 slots at 120 Hz. Fixed missed
20 and the original schedule missed 27. The repeated return cost from
P9s did not hold up. Comparing a pause alone with the original,
return CPU p95 fell by 0.042 ms in the median pair, with just two
increases. With both changes it fell by 0.023 ms with four increases.

There were 168 timing warnings across all comparisons, 97 for
the observer or its enclosing interval. During the two periods of
refusal the combined observer p99 exceeded fixed by 0.75 and 0.85 µs
in the median pair. Both rose in all ten pairs. In the first veto
the total service cost of the 64 edit frames increased by 2.338 ms
versus fixed (0.037 ms per edit). Their p99, the maximum of 64,
rose by 0.185 ms. Both rose in eight pairs. Zero and one differences
respectively exceeded the reference range. Both changes reversed
against the immediate schedule. Under repeated refusal the combined
edit p99 fell by 0.193 ms versus fixed with three increases.

Before the first veto the combined schedule raised edit service p95
by 0.207 ms in nine pairs against immediate opening. That period is
before the delayed provider opens. In the same window the summed
edit service time changed by −0.102 ms against fixed with five
increases. These comparisons establish a small measurable cost at
the permission check. They do not isolate the cause of the changes
elsewhere in the frame. The [release check](GridCalibrationRelease.md#what-repeated-on-the-rx)
did not reproduce a consistent increase in service time during
the first veto against fixed settings.

### Coverage of real long frames

We also counted every frame that took more than 16.67 ms of service.
A slot can finish later because it started late. That does not imply
a slow frame in the renderer. This test uses service time and checks
the *next* decision. A current decision can only observe the previous
frame. The test uses the existing pre-frame and post-frame clocks.
It does not start another observer.

In P10 all 23 slow RX frames were followed by suspension. Seventeen
were reloads at position 2,048. The first subsequent read came
281.8–283.2 ms after that suspension. The other six shared a later
recovery at frame 3,096. In the withheld P9u arm, another 22 such
frames all had a suspended decision next. That arm could never supply
a healthy witness. It cannot establish recovery.

The table uses the 60 Hz calibration target and only modes capable of
observation. It excludes fixed, forced-inactive provider controls and
the tight 120 Hz reference from the denominator. Late counts scheduled
slots over 16.67 ms. Slow counts service times over that limit. Before
counts any reads at the start of those slow frames. Stopped / seen
is suspension at the next decision in the same continuous timer period.
Back counts cases with a subsequent read in the same period. Several
slow frames can share that read. An end of process or an intervening
clock restart limits follow-up.

| PC | Study | Slots | Late | Slow | Above 50 ms | Reads before | Stopped / seen | Back |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | P10 | 131,072 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P9u | 49,152 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P9v | 49,152 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P9w | 122,880 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P9r | 196,608 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P9s | 122,880 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P9t | 163,840 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P12 | 262,144 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | Prior pinned | 65,536 | 0 | 0 | 0 | 0 | — | 0 |
| GTX | P12 balanced | 131,072 | 0 | 0 | 0 | 0 | — | 0 |
| RX | P10 | 131,072 | 59 | 23 | 1 | 0 | 23 / 23 | 23 |
| RX | P9u | 49,152 | 0 | 0 | 0 | 0 | — | 0 |
| RX | P9v idle | 8,192 | 2 | 0 | 0 | 0 | — | 0 |
| RX | P9v background | 40,960 | 0 | 0 | 0 | 0 | — | 0 |
| RX | P9w | 122,880 | 0 | 0 | 0 | 0 | — | 0 |
| RX | P9r | 196,608 | 0 | 0 | 0 | 0 | — | 0 |
| RX | P9s | 122,880 | 113 | 9 | 3 | 0 | 9 / 9 | 9 |
| RX | P9t | 163,840 | 0 | 0 | 0 | 0 | — | 0 |
| RX | P12 | 262,144 | 0 | 0 | 0 | 0 | — | 0 |
| RX | Prior pinned | 65,536 | 61 | 0 | 0 | 0 | — | 0 |
| RX | P12 balanced | 131,072 | 109 | 18 | 2 | 0 | 18 / 18 | 18 |

See `PostStall.md` and `HitchResponse.py` in GridCalibration. The
analysis includes positions with other vetoes. It makes no claim
that an earlier reading caused a later delay.

## Edit spikes during veto and recovery

We checked the actual edit frames of all 256 comparison and
order-repeat processes on both PCs. Each contributed 64 in the
forced interval and 144 in recovery, or **53,248 edit positions**
in total. At each position, signed cell count, draw and triangle
counts, uploaded bytes, mesh creation and retirement, new vertex,
index and transfer counts matched within each brush. No forced
frame authorized a read. The distinct pressure experiments above
are excluded.

Pinned compares the candidate with manual settings and observation
to the same build with observation off. Share compares explicit
permission with the library present but no permission. Repeat uses
that same pairing in the junction-first check. Each timed column
shows the median of eight within-round differences in milliseconds,
with the number of increases. Mean is total service divided by edits.
The forced p99 is the maximum of 64 edits. Recovery p99 is the
second slowest of 144. Overrun and Late count edits exceeding
8.33 ms of service and scheduled time respectively, base / test.

| Host | Test | Brush | Period | Mean | Service p95 | Service p99 | CPU p99 | Overrun | Late |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Pinned | Mixed | Forced | -0.153 (3) | 0.986 (6) | 1.320 (5) | -0.015 (4) | 96 / 90 | 157 / 146 |
| GTX | Pinned | Junction | Forced | -0.044 (4) | 0.136 (5) | 0.358 (5) | 0.047 (5) | 130 / 141 | 238 / 223 |
| GTX | Pinned | Mixed | Recovery | -0.147 (1) | -0.238 (3) | 0.030 (4) | 0.261 (5) | 179 / 162 | 257 / 216 |
| GTX | Pinned | Junction | Recovery | -0.051 (3) | 0.267 (5) | 0.186 (5) | -0.223 (3) | 205 / 178 | 282 / 226 |
| GTX | Share | Mixed | Forced | 0.010 (4) | 0.346 (6) | 0.332 (5) | -0.036 (4) | 87 / 90 | 140 / 149 |
| GTX | Share | Junction | Forced | -0.025 (3) | 0.311 (5) | 0.280 (4) | 0.278 (5) | 149 / 127 | 235 / 193 |
| GTX | Share | Mixed | Recovery | 0.057 (4) | 0.168 (4) | 0.064 (6) | 0.070 (4) | 141 / 152 | 219 / 214 |
| GTX | Share | Junction | Recovery | -0.138 (2) | -0.265 (2) | -0.117 (3) | -0.206 (3) | 193 / 167 | 261 / 236 |
| GTX | Repeat | Mixed | Forced | 0.017 (6) | 0.180 (5) | 0.038 (4) | 0.051 (5) | 100 / 103 | 161 / 157 |
| GTX | Repeat | Junction | Forced | -0.081 (2) | -0.341 (2) | -0.034 (4) | 0.095 (5) | 152 / 131 | 242 / 221 |
| GTX | Repeat | Mixed | Recovery | -0.053 (2) | -0.037 (3) | -0.071 (4) | -0.307 (1) | 178 / 174 | 224 / 225 |
| GTX | Repeat | Junction | Recovery | -0.124 (2) | -0.321 (2) | -0.078 (3) | -0.115 (4) | 243 / 172 | 317 / 228 |
| RX | Pinned | Mixed | Forced | 0.044 (4) | 0.041 (4) | -0.228 (4) | 0.124 (4) | 2 / 2 | 4 / 3 |
| RX | Pinned | Junction | Forced | -0.040 (4) | -0.510 (1) | -1.101 (0) | -1.160 (2) | 8 / 0 | 11 / 0 |
| RX | Pinned | Mixed | Recovery | -0.146 (1) | -0.394 (2) | -0.380 (3) | -0.073 (4) | 1 / 0 | 4 / 0 |
| RX | Pinned | Junction | Recovery | -0.138 (4) | -0.442 (3) | -0.034 (4) | -0.169 (3) | 3 / 0 | 3 / 0 |
| RX | Share | Mixed | Forced | 0.189 (6) | 0.276 (6) | 1.339 (7) | 0.238 (6) | 0 / 8 | 0 / 14 |
| RX | Share | Junction | Forced | -0.176 (3) | -0.027 (3) | 0.579 (5) | -0.047 (3) | 26 / 0 | 33 / 2 |
| RX | Share | Mixed | Recovery | 0.176 (7) | 0.358 (7) | 0.723 (8) | 0.292 (6) | 0 / 12 | 0 / 19 |
| RX | Share | Junction | Recovery | -0.033 (4) | -0.147 (3) | -0.064 (4) | 0.141 (5) | 2 / 0 | 8 / 1 |
| RX | Repeat | Mixed | Forced | 0.003 (4) | 0.078 (4) | -0.211 (4) | 0.128 (6) | 3 / 1 | 4 / 1 |
| RX | Repeat | Junction | Forced | -0.172 (3) | -0.428 (2) | -0.754 (3) | -0.183 (4) | 0 / 7 | 5 / 16 |
| RX | Repeat | Mixed | Recovery | -0.049 (2) | -0.155 (2) | -0.216 (2) | -0.071 (3) | 13 / 0 | 15 / 1 |
| RX | Repeat | Junction | Recovery | -0.118 (3) | -0.058 (3) | -0.214 (3) | -0.090 (4) | 0 / 1 | 1 / 7 |

On RX, sharing raised mixed recovery edit p99 in **eight of eight**
pairs by a median 0.723 ms. The repeat had just two increases and
a median reduction of 0.216 ms. The largest forced mixed edit rose
in seven pairs then four. The late 120 Hz count moved in opposite
directions between brushes and rounds. This is why the original
increase remains a warning. It did not reproduce in the order check.

On GTX, pinned junction CPU p99 during denial rose 0.383 ms in
seven pairs versus the previous observer. Against the candidate's
fixed mode it rose 0.047 ms with five increases. None of the pinned
comparisons with fixed settings reproduced a seven-pair edit service
or CPU tail increase during these intervals. A tail can still move
by over a millisecond in a median pair.

| PC | Slowest candidate edit | Round / frame | Service ms | Publication | Mesh | Fence | GPU | Observer µs |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Forced pinned mixed | 5 / 520 | 11.641 | 3.622 | 2.060 | 5.265 | 4.886 | 0.5 |
| GTX | Recovery offline junction | 2 / 1,888 | 12.294 | 4.335 | 2.261 | 5.001 | 4.703 | 0.4 |
| RX | Forced present junction | 7 / 536 | 10.580 | 4.477 | 2.711 | 2.827 | 0.241 | 0.3 |
| RX | Recovery fixed junction | 8 / 1,032 | 9.445 | 4.096 | 2.696 | 2.092 | 1.462 | 0.2 |

No edit in either window took over 16.67 ms of service. One missed
its slot at 60 Hz. The initial analysis incorrectly expected zero
late completions and stopped on the RX repeat. Frame 928 in mixed
round one with sharing started 54.189 ms late following the gap
at 927. Its service time was 5.481 ms. It had no observation.
The corrected reader asserts that exact exception and retains all
measurements. See `EditCheckP12.py`, `EditCheckP12B.py` and the
`EditCheckP12` windows, peaks and pairs files in the local evidence.
This check ends before re-entry and does not cover the initial CPU
burst at frames 32–136.

## Decision

Keep the slower startup and the pause under pressure. The monitor
does less unnecessary counter work, preserves the refusal path and
resumes after sustained clearance. Opening can still cost over
160 ms of elapsed worker time. Some sessions never acquire a valid
reading. Calibration is optional and can remain inactive for their
entire duration. At a tight 120 Hz budget the workload did not have
room to observe. Do not waive the safety margin.

The original observer, the modified one and runs with no observer
all have timing variability. A sub-microsecond increase around the
guard is measurable. The experiments do not establish zero overhead
or a reliable way to prevent the occasional long CPU delay. Keep
automatic collection and sharing off by default. No external
transport is available. The [release report](GridCalibrationRelease.md)
covers the separate tradeoff in fine-page admission.

## Reproduction

Use the local GridCalibration evidence folder with the exact P10 kit
and the [original workload](GridCalibration.md#reproducing-the-comparison).
The diagnostic overlays and counters belong only in isolated remote
builds. Each archive has the case order, inputs, measured outputs and
relevant analysis scripts. Keep the host and GPU checks active. There
is no external collector.

| Study | Purpose | Primary local files |
| --- | --- | --- |
| P9u | Separate opening from polling | `Access.md`, `GTP9uImpact.zip`, `RXP9uImpact.zip` |
| P9v | Time CPU mesh writes and count process faults | `PhaseCosts.md`, `GTP9vImpact.zip`, `RXP9vImpact.zip` |
| P9x | Bound possible vector reuse on GTX | `ConversionQuestion.md`, `GTP9xImpact.zip` |
| P9w | Delay provider registration | `Ramp.md`, `GTP9wDelay.zip`, `RXP9wDelay.zip` |
| P9r | Move the veto by 1,024 slots | `Shift.md`, `Moved.md`, `GTP9rShift.zip`, `RXP9rShift.zip` |
| P9s | Measure repeated collection and single vetoes | `Withhold.md`, `GTP9sCooldown.zip`, `RXP9sCooldown.zip` |
| P9t | Retest without extra clocks on either thread | `Cadence.md`, `GTP9tCadence.zip`, `RXP9tCadence.zip` |

`ColdStart.md` and `SafetyDecision.md` record the decision rules.
Check all phase and edit-only warnings in the paired tables. Displayed
medians may round away a small change. The engine has no dependency
on these artifacts. The process-local timing, adapter and memory data
must never enter the calibration channel.
