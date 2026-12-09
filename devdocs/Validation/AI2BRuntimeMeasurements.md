# AI2B matched runtime measurements

Actual Windows Release Engine/Server-Luau execution on the leased Ryzen9 5900X worker. Each process has 120 warmup and 600 measured fixed 16.666667ms ticks. Timings are microseconds unless stated. Raw distributions and all samples are in the reports ZIP.

## Dormant population:1,000 versus100,000 records

Three same-binary matched pairs per row; 100 active activities throughout. Materiality is a descriptive median increase >50µs AND >10%, not a statistical test. Equal delivered work requires every pair within 5% for activities, routes, movement admissions and distance.

| Bodies | Queries | Mode | Median p95 delta µs | Median ratio | Material increase | All delivered work matched |
| --- | --- | --- | ---: | ---: | --- | --- |
| 0 | 10 | 0 | 7.20 | 1.0161 | False | False |
| 0 | 100 | 0 | 15.50 | 1.0293 | False | True |
| 100 | 10 | 0 | -0.20 | 0.9998 | False | True |
| 100 | 100 | 0 | 0.10 | 1.0001 | False | True |
| 100 | 100 | 3 | 71.20 | 1.0241 | False | True |

No matched set crosses the chosen material threshold. The C0/Q10 row has route completion variance above 5% in two pairs, so it does not establish equal delivered work. Mode3 has a positive 71.2µs median tail difference(2.4%), retained here. Earlier AI2A adverse slices and their confirmations remain historical limits.

## Independent active work, query count and physical count

R=100,000;trial1. Mode0 queries separate abstract individuals; physical bodies remain real and receive Stop movement servicing. Mode1 is direct destination,2 authored detour,3 planned following. S is grid side. A is scheduled activity count, Q the route-user demand. G indicates finite static wall changes.

| A | Bodies | Q | Mode | S | G | Step p50 | p95 | p99 | Max | Routes | Arrivals | Accepted distance | CPU s |
| --- | --- | --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 0 | 10 | 0 | 128 | 0 | 15.40 | 456.40 | 482.70 | 593.90 | 93 | 0 | 0.00 | 0.062500 |
| 100 | 0 | 100 | 0 | 128 | 0 | 115.00 | 557.40 | 610.80 | 640.30 | 600 | 0 | 0.00 | 0.125000 |
| 100 | 100 | 10 | 0 | 128 | 0 | 844.80 | 1317.80 | 1438.30 | 2065.70 | 90 | 0 | 0.00 | 0.562500 |
| 100 | 100 | 100 | 0 | 128 | 0 | 933.60 | 1418.50 | 1489.10 | 2098.00 | 600 | 0 | 0.00 | 0.656250 |
| 0 | 0 | 0 | 0 | 128 | 0 | 12.90 | 16.30 | 24.20 | 33.90 | 0 | 0 | 0.00 | 0.031250 |
| 0 | 10 | 0 | 0 | 128 | 0 | 138.50 | 204.20 | 229.70 | 250.00 | 0 | 0 | 0.00 | 0.109375 |
| 0 | 100 | 0 | 0 | 128 | 0 | 820.30 | 917.10 | 1047.70 | 1661.10 | 0 | 0 | 0.00 | 0.515625 |
| 0 | 500 | 0 | 0 | 128 | 0 | 3845.70 | 4042.90 | 4214.30 | 4586.60 | 0 | 0 | 0.00 | 1.984375 |
| 100 | 0 | 0 | 0 | 128 | 0 | 14.00 | 455.70 | 746.90 | 823.50 | 0 | 0 | 0.00 | 0.062500 |
| 100 | 10 | 0 | 0 | 128 | 0 | 146.10 | 577.30 | 608.40 | 706.80 | 0 | 0 | 0.00 | 0.156250 |
| 100 | 100 | 0 | 0 | 128 | 0 | 848.20 | 1278.50 | 1353.80 | 2368.20 | 0 | 0 | 0.00 | 0.562500 |
| 100 | 500 | 0 | 0 | 128 | 0 | 3878.10 | 4394.70 | 4624.40 | 5462.20 | 0 | 0 | 0.00 | 2.156250 |
| 100 | 10 | 10 | 0 | 128 | 0 | 150.10 | 587.40 | 623.80 | 838.60 | 90 | 0 | 0.00 | 0.156250 |
| 100 | 10 | 100 | 0 | 128 | 0 | 244.90 | 705.20 | 743.00 | 1126.70 | 600 | 0 | 0.00 | 0.234375 |
| 100 | 500 | 10 | 0 | 128 | 0 | 3821.90 | 4322.40 | 4459.70 | 4565.80 | 90 | 0 | 0.00 | 1.984375 |
| 100 | 500 | 100 | 0 | 128 | 0 | 3922.70 | 4475.10 | 4608.90 | 5311.80 | 600 | 0 | 0.00 | 2.015625 |
| 0 | 100 | 100 | 0 | 128 | 0 | 914.30 | 1019.40 | 1088.00 | 1563.80 | 600 | 0 | 0.00 | 0.593750 |
| 100 | 100 | 100 | 0 | 64 | 0 | 943.50 | 1413.80 | 1530.00 | 2110.00 | 600 | 0 | 0.00 | 0.625000 |
| 100 | 0 | 100 | 0 | 128 | 1 | 98.30 | 564.00 | 888.80 | 1029.30 | 488 | 0 | 0.00 | 0.140625 |
| 100 | 100 | 100 | 0 | 128 | 1 | 914.40 | 1386.80 | 1526.80 | 1986.00 | 471 | 0 | 0.00 | 0.625000 |
| 100 | 10 | 10 | 1 | 128 | 0 | 241.80 | 664.50 | 695.50 | 714.60 | 0 | 0 | 72.03 | 0.203125 |
| 100 | 10 | 10 | 2 | 128 | 0 | 228.50 | 644.20 | 690.70 | 1074.00 | 0 | 10 | 795.37 | 0.187500 |
| 100 | 10 | 10 | 3 | 128 | 0 | 296.50 | 717.80 | 743.70 | 1528.00 | 10 | 10 | 768.31 | 0.250000 |
| 100 | 100 | 100 | 1 | 128 | 0 | 1840.00 | 2440.00 | 3539.30 | 4295.10 | 0 | 28 | 4634.10 | 1.156250 |
| 100 | 100 | 100 | 2 | 128 | 0 | 1744.50 | 2251.00 | 2654.70 | 3351.00 | 0 | 52 | 7979.87 | 1.125000 |
| 100 | 100 | 100 | 3 | 128 | 0 | 2431.00 | 2930.80 | 3081.20 | 4075.90 | 60 | 60 | 7798.26 | 1.531250 |
| 100 | 500 | 100 | 1 | 128 | 0 | 2731.20 | 3613.60 | 3958.00 | 4869.60 | 0 | 28 | 4642.36 | 1.671875 |
| 100 | 500 | 100 | 2 | 128 | 0 | 2787.60 | 3477.60 | 4360.30 | 4903.60 | 0 | 52 | 7972.80 | 1.671875 |
| 100 | 500 | 100 | 3 | 128 | 0 | 3549.50 | 3969.50 | 4402.50 | 4919.30 | 60 | 60 | 7796.92 | 2.125000 |

Direct movement can hit the wall and does less useful travel. These are observed policy costs, not equal-throughput algorithm speedups. Planned and authored paths differ too. Each active case completes 10,000 activities in10 simulated seconds; actual process CPU/wall windows are distinct from simulated time.

## Navigation service and latency

Trial1 query-only128-side grid,A100. Delivered ages are wall milliseconds; worker is elapsed microseconds. Mode3 policy does not collect individual delivered latency samples; its native maxima remain in raw diagnostics.

| Bodies | Q | G | Main p95 µs | Queue p95 ms | Worker p95 µs | Completion adoption p95 ms | Queue max ms | Prepar. cumulative µs | Invalidation max µs |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 10 | 0 | 4.10 | 0.77 | 43.70 | 0.58 | 0.82 | 45.60 | 0.00 |
| 0 | 100 | 0 | 7.70 | 20.48 | 24.00 | 6.36 | 28.87 | 39.70 | 0.10 |
| 100 | 10 | 0 | 5.80 | 8.63 | 35.70 | 7.96 | 10.76 | 53.90 | 0.10 |
| 100 | 100 | 0 | 10.10 | 99.25 | 35.20 | 29.81 | 152.90 | 53.50 | 0.10 |
| 10 | 10 | 0 | 5.00 | 2.48 | 52.60 | 2.05 | 3.03 | 57.40 | 0.10 |
| 10 | 100 | 0 | 9.20 | 33.31 | 28.10 | 10.35 | 49.97 | 49.80 | 0.00 |
| 500 | 10 | 0 | 7.20 | 34.17 | 53.40 | 27.93 | 39.88 | 45.90 | 0.10 |
| 500 | 100 | 0 | 12.10 | 325.71 | 34.40 | 92.47 | 497.89 | 43.70 | 0.00 |
| 0 | 100 | 1 | 8.80 | 7.92 | 26.10 | 1.51 | 13.02 | 461.40 | 1.10 |
| 100 | 100 | 1 | 11.50 | 39.77 | 29.00 | 7.12 | 55.32 | 462.40 | 1.00 |

Queue age grows with physical cost because each fast-as-possible fixed step services a bounded number of requests. Worker compute and completion adoption are separate. Current oldest pending age and raw arrays include uncompleted demand; delivered samples alone must not imply that every request was delivered. Worker completion counters include canceled submitted work through shutdown. Native worker time is elapsed, not CPU time. Process CPU includes worker threads and the post-Step diagnostic observer.

## Memory attribution

All sizes below bytes, except explicitly KiB. Native population reports reserved capacity; grid/path report vector capacities; metadata is an estimate of container/node ownership, excluding allocator headers, signal objects and thread stacks. Scratch is the largest completed query scratch, not a simultaneous heap census. Process-private and Luau heap phases are observations with broader attribution.

| R | Bodies | Q | Native population | Navigation metadata | Grid | Path | Scratch peak | Actor IDs | Record-stage private delta | Ready private delta | Lua ready KiB |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | 100 | 100 | 214288 | 24000.0 | 16384.0 | 720.0 | 327840.0 | 200.0 | 598016 | 2961408 | 129 |
| 100000 | 0 | 0 | 21900592 | 1416.0 | 16384.0 | 0.0 | 0.0 | 0.0 | 22384640 | 122880 | 121 |
| 100000 | 0 | 100 | 21900592 | 13568.0 | 16384.0 | 720.0 | 327840.0 | 0.0 | 22265856 | 135168 | 121 |
| 100000 | 100 | 100 | 21900592 | 24000.0 | 16384.0 | 720.0 | 327840.0 | 200.0 | 22392832 | 2957312 | 129 |
| 100000 | 500 | 100 | 21900592 | 53696.0 | 16384.0 | 720.0 | 327840.0 | 1000.0 | 22409216 | 14401536 | 164 |

Record phase includes pending promotion metadata and the game driver. Ready phase combines physical bodies, geometry capture/grid and worker startup. Per-query scratch may be live on up to four admitted jobs; grid preparation also allocates a temporary blocked-cell array. These categories must not be summed as exact total heap. Post-shutdown samples retain the VM, Bench globals and Host service pointers, and are not a full leak test.

## Inherited service and physical controls on the final core

The selected 18 unchanged AI1/AI2A benchmark cases retain their original fixtures. The first reference campaign stopped after one valid AI1 measurement because the new plan mistakenly passed a body count to a Boolean Moving argument; corrected 17 remaining cases ran separately. No valid case was discarded or relabeled. Native AI1, AI2A and SimulatedNetwork controls passed before that plan error.

| Fixture | R | Bodies | Median Step p95 µs | Activity lateness p95 max s | Pending age max s | Partition completions |
| --- | --- | --- | ---: | ---: | ---: | --- |
| AI1 | 1000 | 0 | 152.10 | 5.21540677e-09 | 0 | 2500/2500/2500/2500 |
| AI1 | 100000 | 0 | 157.80 | 5.21540677e-09 | 0 | 2500/2500/2500/2500 |
| AI2A | 1000 | 100 | 1557.00 | 5.21540677e-09 | 0 | 2500/2500/2500/2500 |
| AI2A | 1000 | 500 | 3350.10 | 5.21540677e-09 | 0 | 2500/2500/2500/2500 |
| AI2A | 100000 | 100 | 1567.10 | 5.21540677e-09 | 0 | 2500/2500/2500/2500 |
| AI2A | 100000 | 500 | 3503.10 | 5.21540677e-09 | 0 | 2500/2500/2500/2500 |

All 18 deliver 10,000 activities, equal four-partition service and zero overdue pending age at these demands. These are low-overload baseline observations; finite navigation pressure and four-owner fairness have separate native controls. Cooperative budgets are not hard real-time guarantees.

No sanitizer, graphical Player/Studio, live transport, general Terrain, crowds or universal capacity claim is made. Full input manifests, failures, binary seals and individual raw arrays are retained separately.
