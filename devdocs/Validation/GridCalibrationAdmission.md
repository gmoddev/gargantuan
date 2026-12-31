---
status: validation
owner: engine-tests
date: 2026-12-31
source_base: 8fcff1de1ae554556a61896205a1b7f123ea57e2
---

# Containing the first frame of a grid

**Keep the existing upload paths.** Combining large initial transfers
helped the first packet in isolation. It also deferred allocations
into edits and failed the timing check on the unchanged part of the
workload. The integrated change instead bounds how much new fine
geometry automatic calibration may request. For hardware timings
with that bound see the [final comparison](GridCalibrationRelease.md).

## Why measure the first packet separately?

In the [P10 re-entry test](GridCalibration.md#re-entry-and-interruptions)
the new 16-cell visual owners needed 34 meshes at once. Later edits
covered fewer faces, but 17 of the 24 compact RX re-entries took more
than 16.67 ms. The cost of creating transfer buffers is only one part
of admission. A change that saves time once can increase the cost of
the first edit on every mesh.

All trials use the 4K mixed scene, original geometry, 120 Hz absolute
schedule and the same camera and brush operations. Frame 2,048 is a
deliberate re-entry after retiring the previous visual owners. The
application never retires a visible board for calibration. Separately
inspect the earlier 32-cell work, including denial, where the proposed
allocation was never reached. Any repeated cost there counts against
retaining it. The totals include delayed starts and all reloads.

## How the integrated build limits admission

The renderer keeps the established 32-cell layout when an automatic
request for 16-cell pages would consume more than the available
allowance on first visibility. The allowance starts at 16 occupied
leaves for the whole publication. An aligned 8-cell leaf intersects
only one fine page with either layout. This conservative upper bound
is available without walking the field or predicting time from an
adapter name. Charge a fitting owner as a unit. A larger owner costs
no allowance and uses canonical pages. The order can affect which
simultaneous owners qualify.

We chose 16 as a conservative bound on new compact fine pages in
the observed burst of 32 plus two optional variants. It is not an
estimate of a safe deadline on all devices. It can reject a dense
field whose actual page count would be small. Keeping the larger
layout gives up the smaller steady-state uploads seen in the original
trials. A new budget cannot repartition an existing owner on a live
edit. Changes to eligibility can still take an owner back to
canonical pages. The existing checks for growth, definitions,
assets and visibility still apply.

The [admission regression](../../tests/blockgrid/MixedGridLodTests.cpp)
uses isolated 16- and 17-leaf owners, simultaneous admission, live
growth, full replay, manual selection, an invalid budget and release
followed by a new admission. It checks mesh retirement, exact exposed
faces and the authoritative revision. The [publisher](../../src/render/BlockGridPublication.cpp)
uses the same check for newly learned and restored page requests.
Manual 16-cell settings remain available within the original limits.

## Why the existing shared buffer stays small

The [small-upload pool](GridSharedStaging.md) already reuses fenced
storage. We separately tried combining large initial transfers.
P9q is a diagnostic build of the P10 application with that change.
Packets had to introduce 33–64 grid meshes without removals, vertex
patches or a full resync. It combined at most 32 full copies larger
than 32 KiB each, up to 8 MiB total, and kept the original capacity
as a hint for the first dedicated edit. It did not put the temporary
buffer in the small pool. No new allocation policy is in the release.

The following pre-integration comparison uses the original idle-window
condition on each PC. Each brush ran eight matched manual 16-cell
pairs, eight automatic pairs and four 32-cell control pairs. No
library was installed. Each process ran 128 warm-up and 4,096 timed
frames. The original and experiment alternated within a block and
brush order was balanced. The primary test needed a median saving
of 0.25 ms or more in at least six faster re-entries out of eight
per manual case. The saving also had to survive the first 16 edit
cycles. We checked later work separately.

Columns give original / experiment on the re-entry frame. Service and
mesh times are medians in ms. The change is the median of paired
differences. Faster counts pairs with lower service time. The final
columns sum late 60 Hz slots and transfers in the matched cases.
One automatic RX mixed pair had different layouts and is excluded
from this table only. All processes remain in the deadline totals.

| PC | Controls | Faster / pairs | Service | Median Δ | Mesh | Over 60 Hz | Transfers |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Manual 16 mixed | 8 / 8 | 14.857 / 12.760 | -2.185 | 7.933 / 5.901 | 1 / 0 | 272 / 24 |
| GTX | Manual 16 junction | 8 / 8 | 15.813 / 12.872 | -3.286 | 8.223 / 6.044 | 3 / 0 | 272 / 24 |
| GTX | Auto 16 mixed | 7 / 8 | 12.676 / 11.348 | -1.223 | 5.903 / 3.679 | 0 / 0 | 272 / 24 |
| GTX | Auto 16 junction | 7 / 8 | 12.679 / 10.630 | -2.052 | 5.844 / 3.681 | 0 / 0 | 272 / 24 |
| GTX | Fixed 32 mixed | 4 / 4 | 10.473 / 10.303 | -0.226 | 3.955 / 3.993 | 0 / 0 | 36 / 36 |
| GTX | Fixed 32 junction | 2 / 4 | 10.968 / 10.801 | -0.181 | 3.895 / 4.138 | 0 / 0 | 36 / 36 |
| RX | Manual 16 mixed | 8 / 8 | 23.971 / 16.948 | -7.023 | 19.607 / 12.625 | 8 / 4 | 272 / 24 |
| RX | Manual 16 junction | 8 / 8 | 25.020 / 17.238 | -7.406 | 20.482 / 12.631 | 8 / 7 | 272 / 24 |
| RX | Auto 16 mixed | 7 / 7 | 17.047 / 9.393 | -7.654 | 12.723 / 5.586 | 5 / 0 | 238 / 21 |
| RX | Auto 16 junction | 8 / 8 | 17.535 / 10.475 | -7.263 | 13.281 / 6.080 | 5 / 0 | 272 / 24 |
| RX | Fixed 32 mixed | 2 / 4 | 10.557 / 11.019 | 0.017 | 6.984 / 7.062 | 0 / 0 | 36 / 36 |
| RX | Fixed 32 junction | 2 / 4 | 12.915 / 12.948 | 0.049 | 7.636 / 8.612 | 0 / 0 | 36 / 36 |

The GTX manual mixed case saved a median 0.835 ms of mesh work
through the first 16 edit cycles. The junction saved 1.899 ms.
Whole service across those cycles improved in only four pairs for
each brush. More junction edits missed their 120 Hz deadline in the
32-cell phase before re-entry. That prompted a separate check
of costs before the experiment could run.

On the RX manual mixed brush, mesh handling saved 2.666 ms over
the first 16 cycles. Whole service **rose** by 0.217 ms. The first
two edits after admission originally created four and three transfers.
They now created seven and six, with median mesh handling going from
1.61 to 2.40 ms and from 1.49 to 2.15 ms. The first packet no longer
needed a separate transfer on each mesh, but those meshes needed
storage for subsequent edits. Across all RX modes late 60 Hz slots
fell from 40 to 11. This did not remove the risk to later work.

## Cost before any combined upload

The follow-up and order check below were on the GTX. A repeated
penalty on that machine was sufficient to reject this allocation
policy. We did not extend the rejected prototype to a further RX
order study. Both machines contributed to the initial comparison.

Neither early workload used the new path. At every position we checked
the edits, mesh creates and removals, transfer bytes and creations,
device allocations, draws and triangles for equality. Each run had 256
edits within the first 2,048 frames. The following check on existing
traces was prompted by the repeated junction deadline increases on the
GTX. Open is the initial trial and Witness is the follow-up.
Late counts late edit slots at 120 Hz. Other columns give changes in
mean edit cost in ms. Each change is the median of the paired
differences. Parentheses show the number of increases. The fence
wait and CPU times sum to service per frame. GPU time overlaps them.

| PC | Series | Mode | Brush | Pairs | Late | Service | CPU | Wait | GPU |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Open | Fixed | Mixed | 4 | -14.5 (1) | -0.149 (0) | -0.063 (1) | -0.107 (1) | -0.082 (0) |
| GTX | Open | Fixed | Junction | 4 | -15.0 (2) | -0.175 (2) | 0.069 (3) | -0.194 (1) | -0.201 (1) |
| GTX | Open | Auto | Mixed | 8 | 5.0 (5) | 0.056 (5) | 0.003 (4) | 0.067 (5) | 0.053 (5) |
| GTX | Open | Auto | Junction | 8 | 17.0 (6) | 0.143 (5) | 0.088 (6) | 0.039 (4) | 0.046 (5) |
| GTX | Witness | Fixed | Mixed | 8 | 1.0 (4) | -0.013 (3) | -0.005 (4) | -0.020 (3) | 0.002 (4) |
| GTX | Witness | Fixed | Junction | 8 | 18.0 (5) | 0.168 (5) | 0.060 (6) | 0.133 (5) | 0.018 (5) |
| GTX | Witness | Auto | Mixed | 8 | 6.0 (5) | 0.020 (4) | -0.006 (3) | -0.012 (3) | -0.026 (3) |
| GTX | Witness | Auto | Junction | 8 | 17.0 (6) | 0.177 (6) | -0.029 (2) | 0.211 (6) | 0.132 (6) |

GTX automatic junction trials had a median of 17 additional late edits
in **both** sets of eight pairs. The pattern of costs differed. Mean
CPU time rose by 0.088 ms in the first test and fell by 0.029 ms in
the next. In the repeat, fence wait increased by 0.211 ms and GPU
execution by 0.132 ms. Order also mattered. With the candidate first,
the median was 52 additional late slots in the repeat. With the reference
first it was five fewer. The earlier tests had 28 and 11.5 additional
late slots respectively. An unchanged path does not guarantee the
same timing after a rebuild. These findings do not identify a cause.

### Reversing order within the same block

The extra study isolates startup and the period *before* the combined
allocation could occur. Each of eight blocks contains four consecutive
pairs of processes in ABBA or BAAB order, balancing which release
runs first. Each pair has one junction process with timestamps and one
without. Each release runs once in each position within that pair.
Every process uses offline automatic calibration, no library, 128 warm-up
slots and 4,096 measured slots. No change was made to the adapter,
thermal guards, clock settings or scheduling. Geometry, edit and copy
signatures must match before the reload.

Only the first 256 edit slots per process enter the primary comparison.
The 64 denied edits are a subset. Service means time spent on the frame.
Late includes starting behind schedule. For each metric compare the
two-process mean in one arm to the other within the same block. Show
the median of eight differences and the number of increases. Early
and veto timings are in ms. A repeated service or deadline penalty in
six blocks in either timing mode disqualifies the combined transfer.
The separate columns for CPU and GPU can overlap. GPU times are
unavailable without timestamps.

| PC | Timing | Interval | Late 120 | Service mean | Service p95 | Service p99 | CPU p95 | CPU p99 | GPU p95 | Wait mean |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | On | Early | 2.00 (4) | -0.002 (4) | 0.105 (6) | 0.310 (5) | -0.003 (4) | 0.015 (4) | 0.479 (5) | 0.029 (5) |
| GTX | On | Veto | 0.50 (4) | 0.046 (4) | 0.482 (6) | 0.310 (6) | -0.035 (3) | -0.091 (2) | 0.569 (5) | 0.107 (6) |
| GTX | On | After | 2.00 (5) | 0.005 (4) | 0.029 (4) | 0.129 (5) | -0.073 (3) | -0.205 (2) | 0.210 (5) | 0.023 (6) |
| GTX | Off | Early | 5.75 (5) | 0.042 (6) | 0.071 (4) | 0.047 (6) | -0.017 (3) | 0.024 (4) | — | -0.032 (3) |
| GTX | Off | Veto | 0.25 (4) | 0.128 (5) | 0.041 (4) | -0.034 (3) | 0.013 (4) | 0.007 (4) | — | -0.101 (3) |
| GTX | Off | After | -0.75 (4) | -0.001 (4) | 0.051 (7) | 0.028 (5) | 0.025 (5) | 0.092 (5) | — | 0.006 (4) |

The early total includes 4,096 edit positions per release and timing
mode. The old / new columns show medians of block means except for
late counts, which are totals. Repeat gives the median absolute
difference in early mean service between the two same-build processes
within each block. Larger counts increases above both same-build gaps.
The last column counts reads over both builds and processes with any
read after the veto, out of 32.

| PC | Timing | Early late old / new | Mean old / new | p95 old / new | Repeat old / new | Larger | Full late 120 | Full late 60 | Read / return |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | On | 1,233 / 1,155 | 7.790 / 7.765 | 9.379 / 9.591 | 0.324 / 0.105 | 0 | 1,261 / 1,172 | 0 / 0 | 15,284 / 32 |
| GTX | Off | 1,073 / 1,122 | 7.690 / 7.720 | 9.492 / 9.209 | 0.223 / 0.316 | 1 | 1,173 / 1,139 | 0 / 0 | 15,113 / 32 |

**Do not retain the new transfer path.** With timestamps, service
p95 before use rose 0.105 ms. The number of edits taking over
8.33 ms increased by 5.5 in the median block. Both rose in six
blocks. Without timestamps the cost of all early edits rose by
10.697 ms in the median block, or 0.042 ms per edit, with six
increases. Late slot counts themselves rose in four and five blocks,
respectively. Only one mean cost increase exceeded both same-build
gaps. Some full-run counts improved. The early service criterion
was sufficient to reject the candidate. Nothing here establishes
which build, CPU or GPU behavior explains the differences.
No P9q source or new staging policy is part of this integration.

## Reproduction and limits

The local GridCalibration folder holds the diagnostic overlays, plans,
tables and traces. The [release procedure](GridCalibration.md#reproducing-the-comparison)
covers the shared qualification harness. Use a separate output path for
each kit, case and trial. Keep all hardware and deadline checks enabled.

- `ReloadCost.md`, `InitialBulk.md`, `InitialCorrection.md` and
  `DeferredStaging.md` describe the initial question and controls.
  P9h, P9n and P9o were diagnostic GTX studies. P9i used a field from the
  wrong type and failed the remote compile. We preserved that error,
  corrected the overlay in P9n and used the same checks and order.
- `Open.md` sets the release criteria. `GTP9qOpen.zip` and
  `RXP9qOpen.zip` contain the initial release results.
  The inputs, diagnostic fallback tests and injected errors are
  recorded in `AdmissionChecksP9q.zip` and `AdmissionFaultsP9q.zip`.
- `Witness.md` specifies the paired follow-up. `PreAdmission.md`
  records the reason for the GTX order check. `Balance.md` specifies the
  independent four-process blocks and rejection conditions. Keep
  measurements with and without GPU timestamps separate.

These results concern one bounded scene and memory layout on two
machines. A packet above the byte limit, a full resync or a different
mix of removals and updates would not have the same transfer history.
In particular, a lower first-packet allocation count cannot establish
lower latency for sustained mining or other geometry.
