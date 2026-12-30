---
status: validation
owner: engine-tests
date: 2026-12-29
source_base: 8bf665cde792c31a4e29c9ed95d2e9a3ba45e83b
---

# PixelGrid and BlockGrid working together

This report covers the [public tools](../../docs/src/content/docs/api/block-grid-and-spatial-domains.mdx),
the [playable quarry](../../samples/GridWorkshop/README.md) and the [storage and streaming contract](../CurrentArchitecture/BlockGridStorage.md).
One BlockGrid owns the cells. A pixel view maps coordinates into that owner.
Two independent objects have separate transactions, collision, subscriptions
and lifetimes. The meter in the sample is a presentation of the last successful
tool action. Observers can receive its update on a different tick from the wall.

The isolated branch began with rewritten main `8bf665cde`. Only the PixelGrid
delta was replayed as `0eb44aed3`. The resulting tree matched the original
`addb3a17d`. The PR 62 integration branch was outside this experiment.

For a quick check, press **E, E, B** in the workshop. Stone takes two hits.
The second hit exposes the next layer. B fills the opening with Brick.
R replaces an occupied cell. The client selects an action. The server
checks the player, line of sight, reach, occupancy and revision before
making the edit.

The combined moving burst lost a grid on 108 of 120 sampled frames in
the first simulated run series. The final simulation and high-rate socket
comparison kept both grids present. The default socket rate still had
visible gaps. The [single-edit controls](#separate-movement-and-single-edits)
explain why a lower edit count can still coincide with a long interruption.
The [cost measurements](#authoritative-edits) separate local work from
[delivery and callback delay](#what-the-slowest-peer-received).

## Functional evidence

| Question | What was exercised and what was checked |
| --- | --- |
| Do independent grids and overlapping views interfere? | [MixedGrid](../../tests/blockgrid/gameplay/MixedGrid.luau) and [the native driver](../../tests/blockgrid/MixedGridTests.cpp) interleave ordinary 3D and pixel writes, signed chunk edges, three planes, neighboring and coincident views, shared revisions and stale batches. The driver checks both render objects, saves to disk, loads fresh identities, pumps two real BlockGridPeer receivers at different budgets, mutates during transfer and reconnects. The original three delivery totals were 7,465, 6,330 and 5,813 bytes, including the encoded control traffic in that fixture. |
| Can a tool edit the intended face? | [GridManipulation](../../tests/blockgrid/gameplay/GridManipulation.luau) exercises six faces on rotated half-unit cells, hit and adjacent coordinates, signed limits, occupied placement, missing targets, stale revisions, orientation, override resets and conditional boxes. The world normal serves the scene. The integer local face and optional adjacent cell serve the edit. A pixel ray reports the first owner hit only when it belongs to the view. |
| Can two miners both win? | [MiningCompetition](../../tests/blockgrid/gameplay/MiningCompetition.luau) runs the sample module on controlled poses and a clock. It changes the blocker, reach, permission, avatar, revision and ticket between aim and confirm. The [session fixture](../../tests/blockgrid/GridWorkshopSessionTests.cpp) loads a generated project, hydrates client code and presses E on two real clients in the same frame. One break and one stale result advance the quarry by one revision. A held incoming stream sees the prior partial hit. Denial leaves the revision unchanged. The survivor places, breaks and replaces. A fresh identity sees the updated back layer and can place. |
| What survives a reload? | [GridWorkshopPlay](../../tests/blockgrid/GridWorkshopPlay.py) drives E, E, B, E, R, E, E through Play input. It inspects cells, wear and meter, verifies Stop leaves the authored project unchanged and, on SQLite, reopens partial damage in a second process. A conditional save and a live edit are separate operations. A failed save pauses the example. |
| Can logical boards exceed 32,768 pixels? | [TileCoverage](../../tests/blockgrid/PixelGridRasterTests.cpp) checks every address of a 523 × 263 rectangle on each plane. [PixelTiles](../../tests/blockgrid/gameplay/PixelTiles.luau) checks the 517 × 259 edge tiles, overlapping seam windows, rotated axes and sparse endpoints of a 2,097,152 × 2,097,152 address space. Creating the layout allocates no cells. Each tile or window still fits a normal edit. Source, read, persistence, collision and streaming limits apply. No operation claims atomicity across multiple commits. |
| What if data is absent? | [PixelGridTests](../../tests/blockgrid/PixelGridTests.cpp) checks installed pages, out-of-window reads, picks and authority on a replica. The session fixtures check positive coverage in addition to matching public bytes. Air can be certified. An unavailable cell cannot serve as air. |

The first Workshop byte comparison failed on the idle meter. The server had
defined jade before drawing any green pixels. [ReplicaPages](../../src/blockgrid/ReplicaPages.cpp)
sends only referenced materials. The test now derives the expected **public**
schema from a whole-page capture and compares every encoded byte on the client.
It also checks every border and interior meter cell independently, including
zero, half and full readings. A preliminary attempt to set a network avatar's
pose failed the spatial admission rule. The final scenario uses both default
spawn poses. Neither rule was changed.

The original shoulder view test found that a centered avatar hid the mined
cell. An intermediate camera used the wrong aspect ratio before Play's first
resize. The [local sight](../../samples/GridWorkshop/Controls.luau) now projects
the target with the resolved GUI dimensions. The viewport check waits for
three matching centers after landing. It samples the interior 10 × 10 square
at 960 × 540. At (393, 295) the initial Stone and the half-worn Stone each
had zero red-dominant pixels. The placed Brick had 100. The label and the
separate meter both reported the intermediate wear. The preview submits no
coordinates or hit results to the server.

## Live camera, edits and streaming

[MixedGridSessionTests](../../tests/blockgrid/MixedGridSessionTests.cpp) runs a
GameSession server and three client engines. [MixedGridLoad](../../tests/blockgrid/gameplay/MixedGridLoad.luau)
holds the per-owner workload constant across a 24 × 24 × 8 volume, a 24 × 24
board and both together. The heavy variant adds 288 persistent public indexed
wear overrides per owner. The workload changes a visible band and a six-bit
serial together. Twenty commits per owner arrive in ten two-tick bursts.
Each run measures 120 frames paced at 60 Hz, drains five steps, checks exact
public convergence and removes all three players. The moving peer holds W.
Its 960 × 600 published camera follows an independently verified path. Trusted
focus points stay on the constructions. Another peer polls every fourth sample.
The transport limit is 24 KiB and 16 messages per peer per tick.

Each frame records Luau edit duration, server session step, moving client
publication, total active work across the four runtimes, mesh payload and
per-connection grid traffic. The times overlap. Render publication is CPU
extraction. Mesh bytes count creates and vertex updates. Grid bytes are
application payloads across all peers during the measured frames. Neither
includes driver or network framing. A gap is any sampled frame with a missing
owner on at least one peer. A consecutive run counts one peer and owner.
Only the first client checks the actual render projection. Others check
replica residency. The transport may coalesce superseded revisions. The
catch-up delay for a serial ends on the first observed serial at least as new
on the same peer and owner. A marker delay for an actually seen serial alone
would omit that waiting time.

### Where views disappeared

The failure was a withdrawal of replica coverage during service. No sampled
frame in the following runs spent 16.67 ms in active work. A rendered wall
could still disappear for many frames. A separate application stall mentioned
in [known issues](../../KNOWN_ISSUES.md) has no captured application trace
here. These fixtures cannot identify its cause.

1. With a stationary player, consecutive public edits to a supplemental view
   could retire an unchanged landing before the first movement challenge had
   requested its digest. One control lost a grid on 100 of 120 frames. Hashing
   the acknowledged controller at installation and retesting its public
   projection before continuing an existing offer reduced that control to zero.
2. Walking alone caused 36 missing frames. Keeping the exact same authorized
   focus origins when moving between empty footprints cut that to zero. The
   moving peer's application bytes in that idle control fell from 39,116
   to 3,294. The new rectangle still needs installation.
3. [MixedGridTests](../../tests/blockgrid/MixedGridTests.cpp) also isolates
   an acknowledgement crossing a new movement request. A fully sent camera
   update may wait one pass for the reply when the new landing is empty. No
   extra data is sent in that pass. Missing confirmation on the following
   pass, occupied landings and revoked focus all cancel. This reduced 29
   missing frames to 27 in the mixed simulated burst.
4. A simultaneous paint and empty movement step could still withdraw the
   camera. [BlockGridPeer](../../src/network/BlockGridPeer.cpp) can prepare a
   combined view for small fields and an identical approved focus. The
   changed public bytes must fit one contiguous literal under the current
   service estimate. At 96 bytes the test requires the landing first and
   then the separate camera delivery. A view never licenses a different
   landing. The real queue and fragment limits still apply on every send.

Six runs per scene and mode in each of three early series used the in-process
transport with 1 ms base latency. These are sequential development checkpoints,
so the timing differences also include changes outside the service lane.
The table shows the mixed channel-heavy burst. Each duration is the median of
six run p95 values in microseconds. A run reports the 95th percentile of the
nonzero samples for edits. Other phases use all 120 samples.

| Checkpoint | Missing / 120 | Longest run | Cancellations | Markers / 120 | Catch-up max, ticks | Active | Edit | Publish | Grid bytes | Mesh bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Initial session | 108 | 19 | 30 | 57 | 21 | 2,235 | 499 | 511 | 190,944 | 6,013,440 |
| Confirmed controller and unchanged focus | 29 | 11 | 1 | 81 | 13 | 1,864 | 492 | 615 | 247,213 | 10,579,200 |
| After local edit work | 29 | 11 | 1 | 81 | 13 | 1,884 | 349 | 634 | 247,213 | 10,579,200 |

More completed updates also cost bandwidth, mesh traffic and extraction time.
The initial small payload is partly the cost of **not** delivering the scene.

### Matched moving tests

The comparison built the same camera harness with the three network source
files at `4b8777bbb` and with the crossing-reply and combined-view changes.
Six pairs alternated build order at run time. The simulation used both plain
and channel-heavy scenes. The socket arms used channel-heavy scenes only.
Both used Linux release binaries with GameNetworkingSockets
`2cb93a06350bb065db53abdb0d87cf297e0bfd34` in an isolated loopback namespace.
The rate setting is a configuration input. Neither loopback nor in-process
delivery predicts a public network.

| Transport and scene | Missing frames before → after | Worst run before → after | Markers after | Worst peer p95 after, ticks | Max catch-up across runs before → after, ticks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Simulation, volume | 5 → 0 | 5 → 0 | 59 / 60 | 7 | 7 → 7 |
| Simulation, board | 5 → 0 | 5 → 0 | 59 / 60 | 7 | 7 → 7 |
| Simulation, both | 29 → 0 | 11 → 0 | 84 / 120 | 11 | 13 → 11 |
| 256 KiB/s, volume | 8 → 3 | 5 → 3 | 58 / 60 | 7 | 9 → 9 |
| 256 KiB/s, board | 4 → 0 | 4 → 0 | 58 / 60 | 7 | 8 → 7 |
| 256 KiB/s, both | 36.5 → 11.5 | 12 → 8.5 | 83 / 120 | 11 | 17 → 13 |
| 16 MiB/s, volume | 8 → 5 | 5 → 5 | 59 / 60 | 7 | 9 → 9 |
| 16 MiB/s, board | 8 → 5 | 5 → 5 | 59 / 60 | 7 | 9 → 9 |
| 16 MiB/s, both | 32 → 11 | 11 → 11 | 81 / 120 | 11 | 18 → 18 |

The first four metric columns are medians across six runs. Worst-peer p95
takes the largest peer p95 within each trial. The last column takes maxima.
The simulation had the same missing counts with and without channels.
Every trial required real server movement, all outstanding callbacks and
final public convergence. Measured travel was about 30 world units.

| Updated scene | Edit p95 µs | Session p95 µs | Publish p95 µs | Active p95 µs | CPU mesh bytes | Grid bytes | Longest observed marker delay ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Plain volume | 83 | 243 | 651 | 1,641 | 9,799,680 | 342,344 | 118.3 |
| Plain board | 87 | 219 | 195 | 844 | 6,369,792 | 129,880 | 117.8 |
| Plain both | 120 | 248 | 646 | 1,793 | 11,759,616 | 227,352 | 184.9 |
| Heavy volume | 245 | 262 | 650 | 1,731 | 9,799,680 | 364,873 | 118.3 |
| Heavy board | 170 | 241 | 192 | 899 | 6,369,792 | 152,409 | 117.4 |
| Heavy both | 356 | 282 | 640 | 1,900 | 11,759,616 | 246,101 | 184.8 |
| Heavy both, 256 KiB/s | 361 | 311 | 622 | 1,939 | 11,024,640 | 231,601 | 201.1 |
| Heavy both, 16 MiB/s | 344 | 334 | 643 | 1,982 | 10,891,008 | 224,946 | 184.8 |

The first six rows use the simulation. Last column is the maximum across
six runs, measuring from the end of the edit to observation after the client
step. Other columns use run medians. In the mixed socket cases, active p95
moved from 1,982 to 1,939 µs at the default rate and 1,887 to 1,982 µs at the
higher rate. The gain here is availability. At the higher rate the longest
catch-up still took 18 ticks. The worst motion callback gap across all the
matched trials was under 68 ms, with one client intentionally polling every
fourth tick.

A preliminary run combined standard output and error. A shutdown warning
interrupted a trace line. It is excluded. Subsequent runs used separate
streams. A diagnostic with explicit counters recorded one rejected submission
after the third client stopped in each socket mode, zero on the simulated
transport. Live rejection fails the harness. The final telemetry flushes
before any stop and records the counters separately. The native transport
shutdown behavior is unchanged.

### A fragment that crossed a movement request

Separate instrumented runs at default and high socket rates found a remaining
withdrawal with an outstanding camera literal. In one trace, the server had
one byte left to send. In another, 2,189 bytes remained. The camera source
and the active grant still matched. The next movement rectangle had changed.
This suggested testing whether an update could finish before withdrawal.

Several isolated experiments were **discarded**. Sending every eligible short
camera edit with its offer reduced missing frames in the mixed test, yet the
default-rate volume control went from 3 to 8 missing frames. At the high rate
its active p95 grew from 1.80 to 2.40 ms. Sending early only with a second
waiting owner still increased the fast mixed p95 from 1.94 to 2.27 ms in
four pairs. A 4 KiB limit caused ten missing frames in the simulation and a
median 22 at the default rate in six pairs. Restricting early work to moving
controllers also left 22 at the default rate. The final implementation keeps
the single-message schedule.

The [crossing cases](../../tests/blockgrid/MixedGridTests.cpp) failed first on
the previous implementation. They require zero authorization from the old
receipt for the new landing. When only the final page bytes remain in a
retained update, the service can use the pass that would send a withdrawal.
The page data must still have the same revision and focus. Both old and new
controller footprints must be empty, the remaining literal must fit, and the
header and all old controller bytes are excluded. A successful submission
starts the existing single reply interval. Missing or partial credit, changed
source, revoked focus, obstruction, refused queue and a late acknowledgement
have independent assertions. The deterministic session test separately
blocks one reliable head twice and checks that exactly one recovery occurs.

The following six-pair experiment varied only [BlockGridPeer](../../src/network/BlockGridPeer.cpp)
against `6c4bf23e1` using the same trace driver. Each build ran one process
per scene and transport in alternating order, with no diagnostic probes.
Every scene has channels. All 108 runs drained and converged. The driver
now also rejects a transport close before teardown. The body of the timed
profile does not inject refusals.

| Scene | Missing / 120 before → after | Catch-up max, ticks | Active p95 µs | Edit / publish p95 µs after | Grid bytes after | Mesh bytes after |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Simulation, volume | 0 → 0 | 7 → 7 | 1,725 → 1,780 | 209 / 653 | 364,873 | 9,799,680 |
| Simulation, board | 0 → 0 | 7 → 7 | 947 → 922 | 168 / 196 | 152,409 | 6,369,792 |
| Simulation, both | 0 → 0 | 11 → 11 | 1,921 → 1,902 | 346 / 647 | 246,101 | 11,759,616 |
| 256 KiB/s, volume | 3 → 5 | 9 → 9 | 2,359 → 2,346 | 214 / 645 | 356,951 | 8,908,800 |
| 256 KiB/s, board | 0 → 0 | 7 → 7 | 997 → 972 | 170 / 195 | 147,639 | 6,080,256 |
| 256 KiB/s, both | 14 → 4.5 | 13 → 11 | 2,027 → 1,979 | 362 / 642 | 235,859 | 11,614,848 |
| 16 MiB/s, volume | 5 → 0 | 9 → 7 | 1,872 → 1,800 | 218 / 642 | 364,873 | 9,799,680 |
| 16 MiB/s, board | 5 → 0 | 9 → 7 | 1,043 → 1,032 | 171 / 197 | 152,409 | 6,369,792 |
| 16 MiB/s, both | 11 → 0 | 18 → 11 | 1,975 → 1,956 | 359 / 625 | 226,694 | 11,470,080 |

The catch-up column takes the worst observation across all six trials.
Other columns use medians. At the default socket rate three mixed runs still
missed a grid for nine frames. Three had full residency. The maximum active
time in any updated scene was 4.873 ms and the maximum motion callback gap
was 67.212 ms. High-rate mixed grid payload grew from 224,946 to 226,694
bytes while median observed markers grew from 81 to 83. Default mixed
payload grew from 224,352 to 235,859 bytes and markers from 82 to 84.

Repeating the default-rate volume and mixed workloads for 12 more pairs
gave these results. The volume control merits separate investigation because
its median moved in the wrong direction.

| Scene | Median missing / 120 | Worst catch-up, ticks | Median active p95 µs |
| --- | ---: | ---: | ---: |
| Volume | 3 → 5 | 9 → 9 | 2,358 → 2,315 |
| Both | 9 → 4.5 | 13 → 11 | 1,992 → 1,940 |

In a diagnostic build, toggling just the last-fragment decision in the same
binary across 12 volume pairs reached that send path **zero times**. Nine
runs had three missing frames. The combined update needed 10,403 bytes and
the first available budget was 4,384 to 4,412 bytes. In the other 15 runs a
new edit invalidated the pending data and five frames lacked the grid. Both
outcomes occurred in both arms. The mix depends on timing. We cannot infer
that the additional sends caused the volume regression. The budget and stale
checks still apply. Diagnostic timings are excluded from the comparison.

All 72 socket runs of the final six pairs recorded a rejected submission
to peer 3 after that client stopped. The counters showed none before Stop.
Every session still had to retire all peers. The three-peer load is a narrow
streaming and editing test, with no claim about a production disconnect.

### Separate movement and single edits

A further four alternating pairs per row used the same two builds as the
last-fragment comparison. Both grids were present, with channels. The socket
setting was 256 KiB/s. The camera still panned in the stationary controls.
The movement switch controls the character, independently of that camera.
A single edit means one commit per owner every 12 frames. A burst uses two
consecutive frames in each group of 12.

| Edits | Character | Missing frames in the four earlier runs | Missing frames in the four final runs | Worst catch-up ticks before → after |
| --- | --- | --- | --- | ---: |
| Idle | Still | 0, 0, 0, 0 | 0, 0, 0, 0 | No edits |
| Idle | Walking | 0, 0, 0, 0 | 0, 0, 0, 0 | No edits |
| Single | Still | 0, 0, 0, 0 | 0, 0, 0, 0 | 8 → 8 |
| Single | Walking | 10, 10, 10, 10 | 11, 11, 10, 10 | 15 → 17 |
| Burst | Still | 0, 0, 0, 0 | 0, 0, 0, 0 | 11 → 11 |

For single edits while walking, only the volume on the moving client dropped
out, beginning at frame 77 or 78. The worst catch-up increased two ticks in
these four pairs. In 12 diagnostic repeats using the same binary with the
final fragment decision switched off and on, simulation and 16 MiB/s both
kept the two grids. At 256 KiB/s a changed rectangle crossed a still-current
volume update. For example, 5,247 bytes were left with a budget of 4,285.
The one-fragment rule requires all remaining bytes to fit. The sender
withdrew the old view. Further deliveries restored the scene. These gaps
are visible even when active CPU work stays within one frame.

A scratch alternative started **long** camera transfers during the offer
pass using only the remaining byte allowance. Across six more pairs, single
moving edits improved from a maximum of 17 to 14 ticks. Median grid bytes
rose from 271,016 to 277,788. The volume burst alone improved from nine to
seven ticks. For combined bursts the board could still disappear. In the
first six pairs, three original and four candidate runs had a gap. In 18 new
pairs seven runs in each arm had a gap. Across those 24 pairs the original
had 90 missing frames and the candidate 88 out of 2,880 each. Worst catch-up
remained 11 ticks. Median active p95 moved from 1,938 to 1,838 µs and median
server step p95 from 312 to 321 µs. The experiment added a second service call
without a consistent residency gain for the combined scene. It was discarded.
The worker sources were restored and the rebuilt binary matched the original
byte for byte.

### What the slowest peer received

The motion times below give the largest per-run p99 of server transport
acceptance to the matched client callback, in milliseconds. Gap is the
largest elapsed time between consecutive matched callbacks. Each row also
reports the largest catch-up to an equal or newer edit. These are the six
final mixed burst runs per transport. A callback and grid installation are
distinct observations.

| Transport | Peer | Motion p99 ms | Gap ms | Catch-up ticks |
| --- | --- | ---: | ---: | ---: |
| Simulation | Moving | 16.974 | 50.060 | 7 |
| Simulation | Regular | 16.976 | 50.065 | 7 |
| Simulation | Polls every fourth tick | 66.358 | 67.212 | 11 |
| 256 KiB/s | Moving | 16.739 | 50.092 | 11 |
| 256 KiB/s | Regular | 16.742 | 50.144 | 9 |
| 256 KiB/s | Polls every fourth tick | 66.785 | 67.124 | 11 |
| 16 MiB/s | Moving | 16.633 | 50.030 | 7 |
| 16 MiB/s | Regular | 16.659 | 50.028 | 7 |
| 16 MiB/s | Polls every fourth tick | 66.645 | 66.979 | 11 |

The per-peer counters in the driver include the drain. The tables use the
120 frame records for byte counts. Three older socket controls sent another
5,594 grid bytes during drain. All 108 runs in the final six-pair comparison
had the same grid byte totals before and after drain.

## Authoritative edits

All timing tables use the isolated Linux worker, Clang 19 Release and
sequential processes. Unrelated services stayed running. No active second
build or benchmark was admitted during timed comparisons. Values are specific
to these inputs and this machine. Memory figures describe declared buffers
or retained mesh data. There was no process-wide allocation counter.

### Channel overrides

The single-rectangle path in [State.cpp](../../src/blockgrid/State.cpp)
previously built temporary full cell states when a field held overrides.
It now visits immutable leaves in order and only filters override pages where
the **definition** changed. Repainting a block with a new orientation preserves
its state. Other edit shapes use the regular planner. The [native fixture](../../tests/blockgrid/BlockGridFieldTests.cpp)
compares the result against that planner and restores the input outside each
timed interval. The [Luau control](../../tests/blockgrid/gameplay/PixelGridCost.luau)
keeps the top row marked while changing the rows below it.

Medians of eight alternating pairs in microseconds. Each native process drops
four warmups then measures 40 calls. Luau measures ten large calls or 100 point
calls per process. The original combined Luau timing entry exceeded one normal
gameplay time limit. Each arm now runs the same scripts in separate entries
with the original limit. The stopped run was excluded.

| 128 × 128 operation | Prior p50 | Current p50 | Prior p95 | Current p95 |
| --- | ---: | ---: | ---: | ---: |
| Native packed replacement, 16,384 overrides | 10,128.7 | 1,272.2 | 10,449.3 | 1,298.8 |
| Native identical image, same population | 6,588.2 | 255.8 | 6,707.1 | 266.1 |
| Native every 67th cell, same population | 7,023.9 | 454.6 | 7,383.3 | 479.9 |
| Native packed replacement, no overrides | 1,271.7 | 1,120.1 | 1,320.4 | 1,164.6 |
| Luau fill, 128 retained overrides | 8,209.8 | 1,419.4 | 8,893.0 | 1,642.6 |
| Luau packed, 128 retained overrides | 8,277.9 | 1,684.7 | 8,873.5 | 1,747.6 |
| Luau point, 128 retained overrides | 4.32 | 4.10 | 4.93 | 4.32 |

### Small edit overhead

[BlockGridAdvanced](../../src/classes/BlockGridAdvanced.cpp) defers the
private shadow field for immediate commands. A batch or a new binding can
still require a snapshot. The original pin budget, lifetime and revision
checks remain. Ten alternating pairs measured 120 calls per group after
warmup, with 4, 256 and 1,024 sparse leaves.

| Luau operation | Leaves | Prior p50 µs | Current p50 µs | Prior p95 µs | Current p95 µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Wear write | 4 | 3.78 | 3.69 | 3.89 | 3.79 |
| Wear write | 256 | 7.73 | 3.68 | 9.93 | 3.91 |
| Wear write | 1,024 | 27.08 | 3.69 | 42.07 | 3.80 |
| Stroke | 1,024 | 31.32 | 10.05 | 40.44 | 11.66 |
| Disk | 1,024 | 34.56 | 12.58 | 43.33 | 14.63 |
| Ordinary pixel | 1,024 | 7.02 | 6.91 | 7.72 | 8.11 |
| Explicit batch | 1,024 | 29.19 | 29.55 | 35.00 | 36.38 |

The ordinary pixel and explicit-batch controls show no consistent acceleration.
Use a batch for shared publication and ordering.

### Incremental fill

[PixelFlood](../../src/blockgrid/PixelGrid.cpp) checks a bounded queue,
then prepares a solid box, sparse operations or a packed box. It never
publishes partial work. A stale owner or revision, invalid step, abandonment
or cancellation discards the job. The native differential runs 240 seeded
steps on each plane, plus a maximum-size diagonal checkerboard and a
32,768-cell single row. [Luau tests](../../tests/blockgrid/gameplay/PixelFlood.luau)
cover independent handles, conflicting edits across yields, cancellation,
limits, channels and job lifetime. A pose change is used to test invalidation
because a populated field rejects cell-size changes.

Eight pairs with 12 measured calls per shape and mode give 96 observations
per column on each 256 × 128 image. Each slice receives 256 work credits.
These are back-to-back calls, excluding any deliberate yields. The step p95
is the 95th percentile of each fill's **slowest** step.

| Input | Steps | Immediate median µs | Sliced total median µs | Step p95 µs | Commit p95 µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Single cell | 1 | 275.8 | 7.0 | 1.4 | 4.1 |
| Ring | 12 | 675.1 | 181.1 | 13.5 | 153.1 |
| Solid | 128 | 3,779.0 | 2,218.4 | 50.5 | 905.1 |
| Diagonal checker | 256 | 3,913.6 | 4,793.7 | 58.1 | 3,108.1 |

The first sliced ring repacked its full enclosing rectangle in 134 steps and
888.3 µs. The sparse choice reduced both work and storage. It applies only
when the command count, visits, state and storage checks allow it. The checker
remains more expensive overall. Final commit still runs synchronously. A step
credit is a work limit, with no wall-clock guarantee.

## Distance representation

The existing offline visual policy remains opt-in. [BlockGridPublication](../../src/render/BlockGridPublication.cpp)
partitions eligible tint-only geometry into bounded 32³ render pages.
[Visual aggregation](../../src/render/BlockGridVisualAggregation.cpp) keeps a
neighbor halo and uses exposed rectangles and edge strips for thin boards
and six oriented exterior surfaces for volumes. It keeps full fine geometry
resident. Unsupported materials or page budgets can fall back to fine detail.
The first full-volume scan made the bulk edit cost about 17.1 ms. That
candidate was discarded. Scanning the occupied extent and preserving neighbor
visibility gave the result below.

[MixedGridLodTests](../../tests/blockgrid/MixedGridLodTests.cpp) compares
expanded surface coverage, color and normals. It moves the camera past both
thresholds, mines and restores, tests page seams and fallback, and rechecks
collision. The timing scene uses a 128 × 128 board, a 64 × 32 × 32 box or both
with collision disabled to isolate rendering. Each process records 12 startup
frames, 20 edited frames and 20 camera-only frames. Both builds enable the
same policy for this comparison. Medians over eight alternating pairs follow.

| Edited scene | Prior publish p50 / p95 ms | Current publish p50 / p95 ms | Prior / current mesh bytes |
| --- | ---: | ---: | ---: |
| Flat | 4.734 / 5.422 | 0.408 / 0.572 | 7,721,192 / 476,992 |
| Volume | 7.676 / 7.770 | 2.449 / 2.510 | 2,376,144 / 1,190,392 |
| Both | 12.721 / 16.221 | 2.859 / 2.943 | 10,097,336 / 1,667,384 |

Mixed CPU projection fell from 534 to 79 µs. Edited resident mesh bytes rose
from 10,097,336 to 10,112,880. The settled unedited selection modeled
87,040 fine triangles and 116 far triangles. Camera-only publication on the
volume moved from 3.56 to 4.78 µs. The two LOD metrics do not predict GPU time.

A separate software Vulkan comparison on Mesa llvmpipe with LLVM 20.1.2
rendered the ore body and the sign simultaneously. Its six RGB images
exactly matched a second fine-only viewport. The near views selected zero
variants. The four far views selected two, drawing 64, 84, 92 and 64 variant
triangles through mining and restoration. The original pixel erase changed
56 pixels and restoration left zero residual pixels. The later
[Windows hardware qualification](GridHardwareQualification.md) measured
frame times and memory on two physical Vulkan adapters. It also identified
a separate observer timing error in the Workshop play test.

## Verification scope

The last functional revision was `e9e6514ce`. The builds used separate
workspaces on the same remote Linux worker. Each native job used at most
four compiler processes. The worker had 24 logical processors. Timing
processes ran serially with capped CPU and memory, without a second build.
The lists overlap. They are separate configurations and should not be added
as distinct tests.

| Configuration | Passed | CTest wall time | Coverage |
| --- | ---: | ---: | --- |
| Release | 28/28 | 11.56 s | Field, pixel, projection, LOD, collision, binding, construction, persistence, Workshop, peer service, session, replication, remotes and character network |
| AddressSanitizer and UndefinedBehaviorSanitizer | 20/20 | 18.57 s | Grid and Workshop tests including the competing client session |
| Software Vulkan | 4/4 | 8.92 s | Erase and restore, mixed distance selection, spatial construction, playable sight |
| Local SQLite | 3/3 | 6.67 s | Competing clients, Play loop, second-process restore |
| GameNetworkingSockets build | 6/6 | 1.30 s | Regional, mixed, service and session tests, including the socket fixture |

Five more consecutive runs per selected test passed. These covered four
GNS-build tests in 5.62 s, the three SQLite tests in 32.99 s and six grid
sanitizer tests in 19.64 s. All 65 additional invocations completed.

A separate compatibility check used all four source and test files changed
between the initial base and `a15dd65c9`. The remaining upstream changes
were five reports and the generated inventory. In disposable remote sources,
all nine selected tests passed in 8.25 s. They covered the ordinary and
mixed sessions, Workshop, spatial transfer, BlockGrid service, GameSession
and replication. Restoring the original files and rebuilding passed the same
nine in 8.13 s. No branch was rebased or merged for this check. Regenerate
the documentation inventory against the eventual integration base to retain
both sets of reports.

The session test build emitted two pre-existing switch warnings in
[FarmAdmissionEvidence](../../src/host/server/FarmAdmissionEvidence.hpp)
for `NativeCapacityReturned` and `ResourceUnavailable`. These are outside
the edited grid code. No CI runs, driver qualification or full-repository
test run are included here.

## Design references

The following engineering sources informed the design. All numbers in this
report come from the Engine runs.

- [使用 Unity Tilemap 优化 2D 游戏的性能](https://unity.com/cn/how-to/optimize-performance-2d-games-unity-tilemap)
  describes the component cost of many individual sprite objects. [TileMapLayer](https://docs.godotengine.org/en/4.4/classes/class_tilemaplayer.html)
  describes batching tile work. These informed the single backing field and
  the explicit edit batch. The server must still check a revision at commit.
- [Tilemapはいいぞ！2020 〜すごいぞ、プロジェクト専用拡張Brush〜](https://learning.unity3d.jp/4256/)
  describes project-specific brushes. Here hardness, permissions and tool
  power live in the sample. The engine exposes occupancy checks and bounds.
- [閉領域の塗り潰し](https://www.hiramine.com/programming/graphics/2d_seedfill.html)
  describes iterative traversal of row segments. [Алгоритмы заливки многоугольников](https://cgraph.ru/node/282)
  discusses seed and boundary selection. [OpenCV floodfill.cpp](https://raw.githubusercontent.com/opencv/opencv/4.x/modules/imgproc/src/floodfill.cpp)
  illustrates scanline connectivity. The immediate tool uses spans. The
  incremental tool checks exact definition and orientation with bounded work
  per step. Independent cell-by-cell comparisons check both connectivity modes.

## Repeat the measurements

Follow the [native build prerequisites](../Compiling.md) on a build worker.
Use Release with `BUILD_TESTING=ON` and `GARGANTUAN_TRACY=OFF`. Run the following commands
from the build directory with a single configuration. Record standard output
and diagnostics separately. The optional loopback profiles require
`GARGANTUAN_WITH_GNS=ON`. The durable fixture requires
`GARGANTUAN_WITH_LOCAL_SQLITE=ON`. The viewport tests require
`GARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE=ON`, a display and Vulkan. Python
fixtures also require the EditorHost executable.

```sh
ctest --output-on-failure -R '^gargantuan_(blockgrid_.*|pixel_grid.*|mixed_grid.*|grid_workshop.*|spatial_construction_integration)$'
./gargantuan_blockgrid_field_tests --profile-channels
./gargantuan_pixel_grid_tests --profile-channels
./gargantuan_pixel_grid_tests --profile-small
./gargantuan_pixel_grid_tests --profile-flood
./gargantuan_mixed_grid_lod_tests --profile
./gargantuan_mixed_grid_session_tests --profile mixed heavy burst walk > sim.log 2> sim.err
./gargantuan_mixed_grid_session_tests --profile-gns mixed heavy burst walk > normal.log 2> normal.err
./gargantuan_mixed_grid_session_tests --profile-gns-fast mixed heavy burst walk > fast.log 2> fast.err
python3 -B /path/to/engine/tests/blockgrid/SummarizeGridSessions.py sim.log normal.log fast.log
```

Substitute `block`, `pixel` or `mixed` and `plain` or `heavy`. Each optional
pair selects `idle`, `single` or `burst` with `still` or `walk`. Run one
process at a time on the same idle worker. Log each separately and reverse
before/after order on alternate trials. The [summary script](../../tests/blockgrid/SummarizeGridSessions.py)
reports nearest-rank p95, an independent maximum for each delay series
and one row per run. Run medians never replace the worst observed delay.
To reproduce the earlier controls, keep the same timing driver in both builds
and vary only the source under test. The per-stage comparisons isolate the
channel planner, immediate writer, publication path and grid service.

## Remaining evidence in priority order

1. Get a trace from the application that visibly stalls. Align presentation,
   frame timing, focus changes, acknowledgement age and peer budgets.
   Reproduce the default-rate volume and mixed cases with scripted delivery
   intervals, then test more peers and a non-loopback link. Keep explicit
   withdrawal for stale, revoked and over-budget content.
2. Isolate the [cost of four-page edits](GridHardwareQualification.md#where-an-edit-spends-time)
   in the Windows renderer. Check distant edge quality and camera motion
   with textured and high-entropy scenes. Verify multiplayer residence
   before extending the visual policy to a networked client.
3. Measure the persistence and incremental transfer envelopes of populated
   tiled worlds. The largest layout test touches sparse endpoints. Tiles
   neither reserve world capacity nor make a series of edits atomic.
4. Measure frame cost for complex fills with many channels, especially the
   diagonal checker. Its final publish dominates a small step. Any future
   staging should retain one revision check and one visible commit.
5. Validate game-specific save recovery, moving platforms and equipment
   permissions before using the quarry as persistent multiplayer gameplay.
   The sample's bounded save is for one fixed layout.
