# Ember Basin qualification

31 December 2026. Sample on Engine `ead9fb2539e7e04595db1749de93e431d3298696`. [Play and reproduce](README.md) with the same MSVC Release build, seed 491731 and runner. All 52 planned processes completed. These figures describe two Windows systems rendering offscreen with GPU completion every frame. Interactive play, swapchain presentation, live network behavior and sustained thermal limits remain unmeasured.

**The main obstacle to consistent 120 Hz was sector turnover.** Uncapped 4K fixed throughput reached 224 FPS on GTX and 527 FPS on RX. Their respective 1% lows were 89 and 79 FPS. Of 1,352 uncapped service times above 8.33 ms across all settings, 1,341 coincided with changing sectors. All 2,880 uncapped individual mining and placement steps fit that budget. Building blasts and multiplayer admission had separate spikes.

## What ran

- **GTX** used a GeForce GTX 1650 SUPER, driver 32.0.15.9186, Ryzen 9 5900X and Windows build 26200. Solo trial mean host load ranged from 2.09% to 5.67%.
- **RX** used a Radeon RX 7900 XT, driver 32.0.32031.5009, Ryzen 9 7950X3D and Windows build 26300. **All RX trials include background activity.** Mean host load ranged from 5.50% to 12.91% and mean other GPU activity from 6.56% to 8.20% in the solo trials. The input and background exceptions retained game, competing workload, temperature and memory checks. CPU, driver, clocks and load differ between systems.
- The Windows worker produced one kit. ZIP SHA-256 was `b5edebcd8f9795c345031841b33b9e972c760e2f18481c7f0bf39a4968902dc7`. The 37-file manifest hashed to `f72a97f6d53064d6b102bf8318f881dc8c1cff9492a10ddaae4b522f9eb27fdb`. Every graphics run identified the physical Vulkan device and matched its DXGI LUID. No software renderer, telemetry library or upload endpoint was used.
- Each PC ran a 640-wide probe, functional verification, headless four-client session, two rendered sessions, one capture sweep and 20 solo trials. The 40 full solo traces agree at every measured step on phase, camera position, changed cell count, submitted samples, loads, retirements and incoming bytes. Real Terrain completion steps can differ.
- [Journey.cpp](Journey.cpp) drives the overlook (0–419), cottage (420–719), salvage (720–1199), demolition (1200–1479), cave (1480–1839), frontier (1840–2119) and return (2120–2399). Salvage alternates mining and construction every four steps and updates the relay every 16. After ignition there is a tree harvest at 1224, wall damage at 1296, 1328 and 1360, and a crater at 1416. The route combines smooth motion and cuts. Corner-to-corner persistence is a separate functional test.
- Per solo run there were 192 warm steps, 2,400 measured steps, 959 grid cell changes counting repeats, 98 Terrain samples submitted and committed, 89 sector installs and 89 retirements. There were 96,000 measured solo frames. Two fresh processes contribute 4,800 measured frames per row. F means fixed, A means offline automatic. Widths are 1920, 2560 and 3840 at 16∶9.

## Solo rendering

Times are milliseconds. [Measurement.cpp](Measurement.cpp) always advances simulation by the same indexed 1/120 s steps. The uncapped switch skips only the benchmark wait. [Report.py](Report.py) reconstructs completion intervals as start interval plus current service less previous service, using the last warm frame for the first difference. This includes tracing overhead between frames. FPS is total completions divided by elapsed time. The 1% low uses the mean duration of the 48 slowest completions per row. Percentiles use nearest rank. Misses count strict exceedances of 1,000 / 60 and 1,000 / 120 ms, respectively.

Service starts after the optional wait and ends at GPU completion. CPU is elapsed service less the final completion wait, including scheduling and driver time. GPU is the graphics timestamp interval. The separate vertex and index transfer has its own timestamp. These intervals overlap. The opt-in [Vulkan timing hook](../../tests/blockgrid/hardware/GridStamps.inl) keeps same-command HUD copies in graphics time and still rejects multiple independent mesh transfer commands.

### Uncapped throughput

Order was F A A F at 1080p and 4K and A F F A at 1440p on each system.

| System / height / mode | Repeat FPS | FPS | 1% low | Completion p95 / p99 / max | Late 60 / 120 | Service p95 / p99 / max | Over 60 / 120 | CPU p95 / p99 | GPU p95 / p99 |
| --- | --- | ---: | ---: | --- | --- | --- | --- | --- | --- |
| GTX 1080 F | 485.3 / 485.8 | 485.51 | 116.57 | 3.53 / 7.85 / 10.92 | 0 / 24 | 3.46 / 7.81 / 10.85 | 0 / 22 | 1.71 / 6.63 | 1.64 / 2.61 |
| GTX 1080 A | 486.4 / 480.6 | 483.50 | 114.96 | 3.47 / 7.90 / 10.92 | 0 / 37 | 3.42 / 7.85 / 10.87 | 0 / 32 | 1.72 / 6.76 | 1.64 / 2.61 |
| GTX 1440 F | 369.5 / 367.1 | 368.31 | 96.08 | 4.26 / 8.61 / 63.55 | 1 / 64 | 4.20 / 8.52 / 63.48 | 1 / 58 | 1.81 / 6.83 | 2.55 / 3.34 |
| GTX 1440 A | 369.9 / 369.7 | 369.77 | 107.85 | 4.23 / 8.62 / 11.88 | 0 / 63 | 4.18 / 8.57 / 11.84 | 0 / 60 | 1.83 / 6.82 | 2.48 / 3.32 |
| GTX 2160 F | 224.8 / 223.9 | 224.33 | 89.02 | 6.65 / 10.38 / 12.88 | 0 / 148 | 6.60 / 10.28 / 12.83 | 0 / 143 | 1.88 / 7.02 | 5.35 / 5.75 |
| GTX 2160 A | 224.8 / 222.9 | 223.88 | 86.68 | 6.75 / 10.12 / 16.14 | 0 / 140 | 6.66 / 10.05 / 16.07 | 0 / 139 | 1.86 / 7.01 | 5.36 / 5.76 |
| RX 1080 F | 664.0 / 693.9 | 678.60 | 86.78 | 3.76 / 10.26 / 14.09 | 0 / 150 | 3.70 / 10.16 / 13.96 | 0 / 146 | 1.98 / 9.68 | 0.51 / 1.06 |
| RX 1080 A | 648.9 / 682.8 | 665.39 | 87.33 | 3.82 / 10.26 / 13.98 | 0 / 148 | 3.75 / 10.13 / 13.92 | 0 / 142 | 2.08 / 9.60 | 0.50 / 1.30 |
| RX 1440 F | 655.0 / 678.1 | 666.36 | 93.19 | 3.58 / 10.00 / 12.95 | 0 / 143 | 3.50 / 9.91 / 12.85 | 0 / 138 | 1.92 / 9.14 | 0.69 / 1.24 |
| RX 1440 A | 626.4 / 622.1 | 624.26 | 81.24 | 3.76 / 11.29 / 14.51 | 0 / 160 | 3.67 / 11.19 / 14.45 | 0 / 156 | 2.10 / 10.31 | 0.70 / 1.25 |
| RX 2160 F | 552.8 / 503.1 | 526.75 | 79.09 | 4.13 / 11.10 / 15.55 | 0 / 158 | 4.06 / 11.00 / 15.49 | 0 / 154 | 2.08 / 9.86 | 1.29 / 1.71 |
| RX 2160 A | 534.1 / 551.8 | 542.83 | 84.52 | 3.75 / 10.70 / 15.04 | 0 / 163 | 3.68 / 10.60 / 14.95 | 0 / 162 | 1.94 / 9.49 | 1.26 / 1.52 |

The GTX render p95 grew from 1.64 to 5.35 ms at fixed settings as pixel count increased. The completion wait dominated routine 4K frames. RX render p95 stayed below 1.30 ms at all three fixed resolutions. Its CPU p99 ranged from 9.14 to 9.86 ms. The host side, especially work on sector changes, set a much lower floor on smoothness than mean FPS suggests.

### Paced with a 120 Hz start timer

Order was F A A F at 1080p and A F F A at 4K. There was no paced 1440p comparison. A private high-resolution timer waits until at least one step has elapsed since the previous start. There is no catch-up. Even small overshoots or service variation increase the strict 120 Hz completion miss count.

| System / height / mode | Repeat FPS | FPS | 1% low | Completion p95 / p99 / max | Late 60 / 120 | Service p95 / p99 / max | Over 60 / 120 | CPU p95 / p99 | GPU p95 / p99 |
| --- | --- | ---: | ---: | --- | --- | --- | --- | --- | --- |
| GTX 1080 F | 115.8 / 115.8 | 115.81 | 69.13 | 10.37 / 11.52 / 18.12 | 7 / 3734 | 5.63 / 9.42 / 17.58 | 1 / 113 | 2.00 / 7.03 | 3.89 / 4.65 |
| GTX 1080 A | 115.8 / 115.8 | 115.82 | 69.53 | 10.36 / 11.54 / 18.07 | 6 / 3762 | 5.61 / 9.30 / 12.35 | 0 / 113 | 1.95 / 7.11 | 3.89 / 4.63 |
| GTX 2160 F | 115.6 / 115.5 | 115.56 | 69.73 | 9.95 / 11.89 / 18.62 | 4 / 3712 | 6.63 / 10.53 / 12.92 | 0 / 164 | 2.02 / 7.07 | 5.12 / 5.65 |
| GTX 2160 A | 115.6 / 115.5 | 115.54 | 68.48 | 9.93 / 12.27 / 18.58 | 6 / 3699 | 6.60 / 10.61 / 14.91 | 0 / 159 | 2.00 / 7.15 | 5.18 / 5.65 |
| RX 1080 F | 115.4 / 115.3 | 115.35 | 62.72 | 10.77 / 12.00 / 19.90 | 24 / 3638 | 4.02 / 10.04 / 14.22 | 0 / 134 | 2.23 / 9.56 | 0.53 / 1.13 |
| RX 1080 A | 114.9 / 115.1 | 115.02 | 60.42 | 10.85 / 12.72 / 21.68 | 24 / 3667 | 4.02 / 10.87 / 14.41 | 0 / 155 | 2.45 / 10.25 | 0.53 / 1.29 |
| RX 2160 F | 115.1 / 115.0 | 115.08 | 60.76 | 11.28 / 12.87 / 20.32 | 26 / 3617 | 5.23 / 11.23 / 14.59 | 0 / 164 | 2.21 / 10.02 | 1.60 / 2.56 |
| RX 2160 A | 114.5 / 114.9 | 114.71 | 58.26 | 11.31 / 13.38 / 25.65 | 28 / 3586 | 5.16 / 11.39 / 19.39 | 2 / 161 | 2.30 / 10.16 | 1.60 / 2.54 |

There were 125 paced completion gaps over 16.67 ms and three paced service overruns at that deadline. One additional service overrun occurred uncapped. These high throughput and paced measurements answer different questions.

### What automatic mode did

All uncapped measured frames retained the starting request of 32 cells, two LOD preparations and 32,768 shared upload bytes. RX measured routes took about 3.5–4.8 seconds and all automatic decisions were suspended. The [pressure monitor](../../src/host/calibration/PressureMonitor.hpp) skips the first five one-second wakes. GTX 1080p and 1440p were also suspended throughout. GTX automatic 4K had 217 sampled frames across its two runs without a stable budget change.

In the paced automatic pairs, a 16-cell request appeared on 398 and 367 GTX frames at 1080p and 4K and 425 and 362 RX frames. Requests alone do not prove a live page change. Mesh copy totals were identical. This route shows no dependable automatic speedup. RX uncapped 1440p automatic throughput was 6.3% lower than fixed, with both repeats lower. The automatic dispatch averaged around 0.00026 ms, no samples were accepted and mean host load was higher in both automatic trials (10.03% and 8.79% versus 7.74% and 5.93%). At 4K fixed RX throughput itself varied from 503 to 553 FPS. Two repeats cannot isolate a controller penalty or a benefit. Keep fixed as the sample default.

## Editing, streaming and stalls

Fixed uncapped 4K, two repeats per system. Component columns report p95 in ms. Wall and tree results have only six and two frames per card. Read their maxima as individual events. The last column is mean mesh copy volume per complete route for that subset. Rows can overlap. Other excludes turnover, edits and receipts. Stream includes the frames that installed or retired a sector. Edit includes replay and immediate callbacks. Step includes Engine work and render publication. Mesh apply is host-side. Carve is submission, commit is the later Terrain receipt frame.

| Event | Frames | Service p95 / max | Over 120 | Edit | Stream | Step | Mesh apply | CPU | GPU | GPU copy | Copy MiB |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX Other | 4370 | 6.07 / 8.28 | 0 | 0.000 | 0.003 | 0.381 | 0.062 | 0.985 | 5.290 | 0.008 | 10.079 |
| GTX Stream | 178 | 11.72 / 12.83 | 137 | 0.000 | 0.891 | 4.671 | 1.226 | 7.873 | 4.910 | 0.149 | 127.402 |
| GTX Mine | 120 | 6.96 / 7.09 | 0 | 0.082 | 0.003 | 0.513 | 0.113 | 1.303 | 5.696 | 0.012 | 4.290 |
| GTX Place | 120 | 6.92 / 7.01 | 0 | 0.076 | 0.003 | 0.420 | 0.083 | 1.226 | 5.747 | 0.008 | 2.119 |
| GTX Fell | 2 | 6.15 / 6.15 | 0 | 0.560 | 0.003 | 0.276 | 0.006 | 1.315 | 4.796 | 0.000 | 0.000 |
| GTX Wall | 6 | 11.13 / 11.13 | 6 | 0.152 | 0.003 | 3.636 | 0.842 | 5.566 | 6.105 | 0.045 | 1.088 |
| GTX Carve | 2 | 5.45 / 5.45 | 0 | 0.111 | 0.002 | 0.133 | 0.000 | 0.439 | 4.953 | 0.000 | 0.000 |
| GTX Commit | 2 | 7.75 / 7.75 | 0 | 0.000 | 0.002 | 2.441 | 0.384 | 3.549 | 4.388 | 0.043 | 0.369 |
| RX Other | 4370 | 2.75 / 6.00 | 0 | 0.000 | 0.004 | 0.371 | 0.049 | 1.028 | 1.263 | 0.009 | 10.079 |
| RX Stream | 178 | 13.47 / 15.49 | 154 | 0.001 | 0.942 | 5.401 | 2.822 | 11.724 | 1.473 | 0.118 | 127.402 |
| RX Mine | 120 | 3.45 / 6.29 | 0 | 0.115 | 0.004 | 0.820 | 0.169 | 2.035 | 1.498 | 0.038 | 4.290 |
| RX Place | 120 | 3.45 / 5.72 | 0 | 0.109 | 0.004 | 0.616 | 0.116 | 1.626 | 1.551 | 0.009 | 2.119 |
| RX Fell | 2 | 3.00 / 3.00 | 0 | 0.493 | 0.003 | 0.324 | 0.008 | 1.561 | 1.235 | 0.000 | 0.000 |
| RX Wall | 6 | 7.28 / 7.28 | 0 | 0.168 | 0.003 | 3.164 | 1.240 | 6.090 | 1.000 | 0.022 | 1.088 |
| RX Carve | 2 | 1.39 / 1.39 | 0 | 0.100 | 0.002 | 0.108 | 0.000 | 0.351 | 0.817 | 0.000 | 0.000 |
| RX Commit | 2 | 5.05 / 5.05 | 0 | 0.000 | 0.002 | 2.400 | 0.977 | 4.550 | 0.797 | 0.025 | 0.369 |

The 89 sector changes per route accounted for 133,590,304 of 152,407,724 mesh bytes in these pairs. Each solo run streamed 3,170,871 bytes of encoded procedural fields. These are logical loads into the world, separate from GPU and transport traffic. The Terrain request to receipt took 6.64–11.36 ms across GTX runs and 5.29–11.27 ms on RX. No service time on an action frame exceeded 16.67 ms. One of 4,800 mine or place frames across all solo trials exceeded 8.33 ms, on paced GTX 1080p at step 728. Its service was 8.46 ms, including 6.74 ms of graphics time.

All four solo service spikes above 16.67 ms occurred during one install plus one retirement with zero grid edits or Terrain submissions or commits.

| Trial | Step | Service | CPU | GPU | Step work | Mesh apply |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Gtx13P1080F1 | 2334 | 17.58 | 11.92 | 3.37 | 2.92 | 7.10 |
| Gtx13U1440F2 | 1202 | 63.48 | 62.05 | 1.96 | 3.42 | 56.60 |
| Rx13P2160A1 | 239 | 17.11 | 15.87 | 1.01 | 6.64 | 4.13 |
| Rx13P2160A1 | 1480 | 19.39 | 14.62 | 4.39 | 6.39 | 3.45 |

At step 1202 the 63.55 ms completion gap was isolated. The three other GTX uncapped 1440p runs applied the same 1,504,472 mesh bytes in 0.70–0.75 ms at that step. GPU copy on the slow frame took 0.125 ms. The host interval includes allocation, driver calls and possible preemption. No single cause is established. The two RX automatic spikes spent 1.4 and 0.6 microseconds in automatic dispatch. No causal link to calibration was measured.

### Sector policy pilot

An earlier paired RX background run at fixed 1080p exposed repeated eviction during salvage. A four-metre margin plus a limit of one entry and one retirement per step removed 70 salvage loads. Across these two pilot routes, installs fell from 168 to 89, peak simultaneous retirements from nine to one, incoming bytes from 6,090,782 to 3,170,871, and incomplete outer-ring steps from 136 to 72. Service p95 fell from 7.48 to 3.98 ms and p99 from 18.89 to 10.81 ms. Service misses at 60 Hz fell from 32 to zero. This used the earlier timer, art and 956-cell edit sequence. Only one trial per version was taken. The two changes were measured together and those pilot timings are excluded above.

### Memory, rendering and coverage

Peak observed MiB in each set of solo trials. RSS is process working set. Private is process private commit. Local and nonlocal are process DXGI usage, sampled every eighth step and at the end. Budget is the maximum observed process-local fraction of the corresponding budget. Device used includes other applications. Peaks need not coincide. These short processes cannot establish leak behavior.

| System | Trials | RSS | Private | Local | Nonlocal | Budget | Device used | Edge °C |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX 1080 | 8 | 255.9 | 422.7 | 149.0 | 64.4 | 4.46% | 1303 | 41 |
| GTX 1440 | 4 | 255.3 | 486.0 | 213.0 | 64.4 | 6.38% | 1367 | 46 |
| GTX 2160 | 8 | 257.8 | 552.7 | 277.0 | 64.4 | 8.29% | 1431 | 54 |
| RX 1080 | 8 | 241.5 | 388.8 | 157.8 | 50.4 | 0.80% | 4603 | 44 |
| RX 1440 | 4 | 234.5 | 446.9 | 221.8 | 50.4 | 1.13% | 4667 | 47 |
| RX 2160 | 8 | 241.3 | 581.1 | 349.8 | 50.4 | 1.78% | 4795 | 50 |

RX peak junction and VRAM temperatures were 75 and 64 °C. Minimum free host memory was 18,519 MiB on GTX and 11,554 MiB on RX. There were no safety stops in the final matrix.

- Each route issued 1,467 mesh creates, 1,466 removes and zero vertex updates. The p95 draw count was 335 and camera triangle p95 was 132,226, with maxima of 350 and 145,230. Up to seven lights were visible and zero tile light indices were dropped. No measured solo frame required a full resync.
- Total engine upload counters per route were 993.41–993.48 MB at 1080p and 1,051.97–1,052.02 MB at 1440p and 4K. They include the HUD (387.83–387.89 MB), meshes and other uploads. Subtracting HUD gives exactly 605,585,708 bytes at 1080p and 664,140,908 bytes at the other resolutions. Independent mesh copies were 152,407,724 bytes each run.
- In every trace the outer ring was still filling for 72 frames. There were zero missing centers, incomplete attachment flags, zero-triangle frames or frames lacking either Terrain or grid pages. These are coverage counters. They cannot exclude a small missing surface.
- Twenty 1080p fixed readbacks per system covered town, harvest, breach, crater, cave, forest and night. Across 41,472,000 paired pixels, 274 differed by more than one channel level, 245 by more than eight and 170 by more than 32. Mean absolute channel difference was 0.030 on a 0–255 scale, maximum 197. The capture path uses separate full publications. This is limited cross-device visual evidence. It does not establish pixel equality or continuous incremental and automatic rendering parity.

## Multiplayer

[Peers.cpp](Peers.cpp) ran one authority and four simultaneous native clients per process on a seeded simulated transport. Initial admissions were sequential. All clients were present for the 16 simultaneous input waves. Each sender supplied one reliable event per wave and the server selected the scripted tool pose for that peer. The server managed a shared inventory. Each of the 64 inputs, one tree action and one crater had to reach all four replicas before the next phase. The fourth client then left and a fresh client joined while a survivor mined again. Each of the six runs produced 264 ordered active observations plus four replacement-phase observations, 1,608 in all. This exercises GameSession in one process with 4 ms base latency and 16,667 µs simulated exchanges. There were no live sockets, separate player PCs, packet loss tests or interactive co-op.

A first district layout exceeded the [eight-shell allowance](../../src/network/BlockGridPeer.hpp). Packing the four central forest sectors into one grid brought the district to six shells. The initial Terrain bootstrap was 606,858 bytes in 18 artifacts. The harness uses explicit trusted focus, complete cell coverage and definition and orientation comparisons after palette remapping for the kiln, relay and harvest tree. Remaining layers follow spatial interest. Every client showed the kiln in all 83 mining and building exchanges with no absent field. All four agreed on the changed Terrain samples and passed the crater collider check after re-entry. The server counted four live Ready identities after the fifth cumulative admission. This district does not measure streaming four independent views of the whole roaming landscape.

Input to observed replica state in wall ms. Mine and place p95 use 128 observations each per run. Tree and Terrain maxima cover four each. Peer indices begin at zero. The crater was the worst active input in every run. Each replacement time includes bootstrap. Edit p95 is the immediate server callback across active observations. It excludes delivery, the asynchronous Terrain commit and the time to observe its result.

| System / view | Ticks | Mine p95 | Place p95 | Tree max | Terrain max / peer | Survivor max | Replacement | Edit p95 |
| --- | ---: | ---: | ---: | ---: | --- | ---: | ---: | ---: |
| GTX headless | 538 | 135.8 | 84.7 | 84.2 | 231.57 / 3 | 84.4 | 1402.8 | 0.086 |
| GTX 1080 | 538 | 136.7 | 90.9 | 83.3 | 231.83 / 3 | 85.2 | 1402.3 | 0.085 |
| GTX 2160 | 538 | 135.9 | 84.7 | 81.5 | 235.45 / 3 | 84.2 | 1408.7 | 0.091 |
| RX headless | 539 | 137.1 | 85.1 | 83.5 | 240.09 / 3 | 85.7 | 1400.4 | 0.083 |
| RX 1080 | 539 | 137.1 | 84.7 | 83.0 | 247.25 / 3 | 86.0 | 1420.6 | 0.109 |
| RX 2160 | 539 | 135.7 | 87.8 | 84.1 | 244.82 / 3 | 86.0 | 1405.3 | 0.086 |

The first wave took eight ticks and the rest of the mine and place waves took five. The slowest active observation was 247.247 ms on peer 3 in Rx13C1080. Server transport totals across four connections plus the retired connection were 3,426,489 bytes sent and 25,133 received in each run. Outbound deltas were 2,561,940 for initial delivery and warmup, 81,092 for the 16 waves, 1,632 for the tree, 144,752–144,944 for Terrain and 636,881–637,073 for rejoin including the new mine.

### One rendered client with three headless peers

[PeerView.hpp](PeerView.hpp) draws client zero's incremental publications offscreen on the same host as the server and other three clients. The session starts exchanges at most 60 times per second. Client zero sees the pending action. There is no solo HUD. Initial load and warmup are excluded. Each cell below has one short run. The 81-frame replacement segments make nearest-rank p99 equal to the maximum. Peak RSS and local DXGI are MiB.

| View and phase | Frames | FPS / 1% low | Completion p95 / p99 / max | Late 60 / 120 | Service p95 / p99 / max | Over 60 / 120 | CPU p95 / p99 | GPU p95 / p99 | Upload MiB | RSS / local |
| --- | ---: | --- | --- | --- | --- | --- | --- | --- | ---: | --- |
| GTX 1080 active | 101 | 58.76 / 36.58 | 23.58 / 25.07 / 29.60 | 58 / 101 | 9.54 / 10.59 / 14.99 | 0 / 13 | 1.15 / 2.73 | 3.76 / 8.24 | 1.3 | 153 / 101 |
| GTX 1080 rejoin | 81 | 57.58 / 20.63 | 18.28 / 48.46 / 48.46 | 61 / 80 | 2.99 / 21.53 / 21.53 | 1 / 1 | 1.35 / 20.29 | 1.48 / 2.40 | 0.2 | 158 / 101 |
| GTX 2160 active | 101 | 58.56 / 38.28 | 19.09 / 19.77 / 32.48 | 57 / 101 | 8.76 / 10.21 / 22.52 | 1 / 6 | 1.19 / 3.00 | 7.14 / 9.14 | 1.4 | 154 / 229 |
| GTX 2160 rejoin | 81 | 57.18 / 19.20 | 18.95 / 52.09 / 52.09 | 51 / 80 | 6.82 / 26.73 / 26.73 | 1 / 1 | 1.23 / 20.44 | 6.14 / 6.20 | 0.2 | 159 / 229 |
| RX 1080 active | 102 | 58.47 / 45.01 | 18.62 / 20.15 / 24.28 | 68 / 102 | 3.03 / 4.37 / 11.50 | 0 / 1 | 1.70 / 3.56 | 0.29 / 0.30 | 1.3 | 142 / 110 |
| RX 1080 rejoin | 81 | 56.75 / 18.74 | 17.91 / 53.37 / 53.37 | 72 / 80 | 2.20 / 26.04 / 26.04 | 1 / 1 | 1.70 / 25.31 | 0.22 / 0.25 | 0.2 | 147 / 110 |
| RX 2160 active | 102 | 58.61 / 46.40 | 18.81 / 20.35 / 22.76 | 69 / 102 | 3.93 / 7.96 / 9.62 | 0 / 1 | 1.40 / 6.69 | 1.02 / 1.36 | 1.4 | 142 / 302 |
| RX 2160 rejoin | 81 | 57.27 / 24.41 | 18.08 / 40.96 / 40.96 | 66 / 81 | 2.54 / 22.27 / 22.27 | 1 / 1 | 1.28 / 19.31 | 0.73 / 2.27 | 0.2 | 146 / 302 |

- All 730 rendered multiplayer frames had camera geometry. The only active service overrun at 60 Hz was the GTX 4K crater at tick 457. Processing all four clients took 13.49 ms and GPU rendering took 7.80 ms during a 22.52 ms exchange.
- Rejoin showed a service spike in **every** rendered run at tick 517 on GTX or 518 on RX, while three peers were Ready. Joining `Session.csv` to `PeerFrames.csv` by tick leaves 18.83–24.76 ms of the pre-draw interval outside the three measured step blocks. This also includes transport pumping, polling, guards and scheduling. The next completion gap was 40.96–53.37 ms, of which 38.91–51.65 ms elapsed between the previous finish and the next service start. Client construction and attachment can occur between exchanges. The timing does not identify the individual functions responsible. Render uploads on each spike frame were zero.

## World verification and limitations

Both functional runs checked the 4,000,000 m² footprint, 1,024 sectors, 4,121 trees, eight cottages and 96-cell relay. The seed describes the entire world. At most 25 sectors stream around the viewpoint. Only the central Terrain and its apron support continuous density edits. Outer ground, trees, buildings and the board use grids. The tests entered a cottage, descended to eye height −8.32 m, checked the tunnel floor, recovered from cold and rejected out-of-range tools, free ignition and overlapping pending requests. Partial demolition took 39 cells and the harvest removed 580. A crater lowered collision to about −4.17 m.

The test placed on Terrain, edited a far corner, evicted it by traveling to the opposite corner, returned, saved twice and reloaded into a fresh world. It checked the encoded layers, all 98 edited density samples, collider, beacon, pose and remote edit. Both Windows saves had 635 grid records and matched byte for byte, 8,580 bytes, SHA-256 `aa03c9dbe30feba6285161c4257057299ed324bf24c73657255f84f86df024cb`. The scripted path uses the same player controller and tool operations. The windowed keyboard and mouse experience was left unlaunched to keep both desktops quiet.

## Priorities

1. Measure sector preparation, publication and mesh creation separately. Keep a ready center, overlap margin and exact edits. Evaluate bounded preparation of approaching sectors against the same 89 transitions and check for increased missing coverage or memory.
2. Separate simulated transport polling, client bootstrap, runtime construction and attach time around rejoin. Time crater application per recipient. Repeat over live transport before using this for network targets.
3. Attribute the GTX mesh-application outlier with driver, allocation and scheduling evidence if it recurs. Review routine GTX 4K graphics time separately. The HUD accounts for about 37–39% of all uploaded bytes and is a candidate for caching if measured costs justify it.
4. Test presented frame pacing, free camera play and independent player traversal separately before making an interactive FPS or multiplayer capacity claim.
