# AI2C runtime measurements

Actual headless Windows Release Engine/Server-Luau on the leased Ryzen 9 5900X. Each fresh process uses 120 warmup/600 measured fixed 16.666667 ms steps. All 89 selected cases and before/after native process checks pass. Full samples, source manifests and binary seals remain in the ZIP.

## Dormant population at matched active demand

Three matched pairs: 1,000→100,000 records with 100 activities and 100 route users. Mode 0=finite raw queries, 1=finite demand policy, 2=short physical following, 3=continuous demand policy. Materiality is median Step p95 >50 µs AND >10%, descriptive rather than statistical significance. Equal delivered work requires every pair within 5% for completions, expiry, arrivals and movement admissions/distance.

| Bodies | Mode | Median p95 delta µs | Median ratio | Material increase | Delivered work matched |
| --- | --- | ---: | ---: | --- | --- |
| 0 | 0 | 5.000 | 1.0109 | False | True |
| 0 | 1 | -18.800 | 0.9617 | False | True |
| 0 | 3 | 19.400 | 1.0168 | False | True |
| 100 | 0 | -7.300 | 0.9944 | False | True |
| 100 | 1 | 11.800 | 1.0087 | False | True |
| 100 | 2 | -50.700 | 0.9764 | False | True |
| 100 | 3 | 0.100 | 1.0000 | False | True |
| 500 | 0 | 2.600 | 1.0006 | False | False |
| 500 | 1 | 7.000 | 1.0016 | False | True |
| 500 | 3 | 13.500 | 1.0027 | False | True |

No group crosses the chosen materiality rule. Groups with mismatched delivered movement work do not establish equal-work independence. Native timing budgets can cap CPU while changing delivered service; the workload ratios are retained explicitly. Positive tails, including continuous C100, remain observations, not zero-cost or universal dormant-tail claims. Prior AI2A/AI2B limitations remain unchanged.

## Equal finite cohort: raw queries versus policy

R=100,000, A100, Q100, one target write. Median of three trials. Every cohort delivers 100 full routes and 10,000 activities. Producer cost and all upstream waiting are included in observed demand-to-ready wall latency; physical travel is a separate observation. Native queue alone cannot establish improvement.

| Bodies | Raw native queue p95 ms | Policy native queue p95 ms | Raw total ready p95 ms | Policy total ready p95 ms | Raw Step p95 µs | Policy Step p95 µs | All work matched |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 0 | 11.360 | 0.084 | 11.858 | 26.569 | 461.500 | 476.900 | True |
| 100 | 50.660 | 1.054 | 52.051 | 68.621 | 1306.000 | 1415.700 | True |
| 500 | 156.506 | 4.073 | 159.468 | 214.850 | 4347.900 | 4418.000 | False |

The policy buys explicit coalescing, admission fairness/deadlines and dependency safety; these cases do not establish an overall latency win over direct raw query admission. Native queue reduction largely moves waiting upstream, and policy projection/selection adds CPU. The completion-sweep correction fixes a demonstrated unnecessary delay; the preserved pre-correction smokes are not a matched speedup claim.

## Continuous demand throughput and service

R100,000, A100, Q100, mode 3, trial 1. Issued=completed+expired+outstanding; outstanding includes waiting policy users and unconsumed ready results. Priority delivery is intentionally weighted, not equal. Ready wall time includes policy/native/adoption stages; ages are wall ms, Step and Lua durations µs.

| Bodies | Completed | Outstanding | Completed by priority0/1/2/3 | Step p50/p95/p99/max | Ready p95 ms | Native queue p95 ms | Worker p95 µs | Adoption p95 ms | Lua policy p95 µs | CPU s |
| --- | ---: | ---: | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 1194 | 98 | 100/99/99/896 | 705.500/1172.600/1241.900/1541.000 | 118.949 | 0.074 | 83.900 | 1.151 | 747.000 | 0.500000 |
| 100 | 1194 | 98 | 100/99/99/896 | 1580.300/2026.800/2420.800/3469.500 | 251.626 | 0.979 | 28.300 | 2.025 | 789.800 | 0.984375 |
| 500 | 1194 | 98 | 100/99/99/896 | 4649.700/5152.500/5276.300/6079.100 | 685.735 | 4.125 | 31.000 | 5.152 | 828.100 | 2.750000 |

Every A100 case delivers 10,000 activities per 10 simulated seconds with 2500 per partition. Measured wall/process-CPU service rates are not production capacity. Maximum movement service gaps and per-priority first/last readiness, raw pending demand and physical distance remain in individual results.

| Bodies | Native activity maximum lateness s | Pending/claimed at end | Population Lua p95 µs | Movement Lua p95 µs | Main navigation p95 µs |
| --- | ---: | --- | ---: | ---: | ---: |
| 0 | 5.21540677312e-09 | 100/0 | 456.300 | 4.800 | 9.000 |
| 100 | 5.21540677312e-09 | 100/0 | 442.000 | 894.100 | 10.700 |
| 500 | 5.21540677312e-09 | 100/0 | 467.300 | 3960.800 | 11.300 |

These lateness counters cover the measured activity window: warmup has no scheduled activities. Pending activities are recurring future work, not proof of overdue work. Scheduling uses service-time-plus-period self-throttling, rather than a fixed external arrival stream.

## Independent factors and boundaries

R100,000, trial 1. Bodies are actual concurrently accepted physical Characters. Mode 2 follows a two-unit flat route with actual displacement; the authored six-body settlement separately proves wall detours. Finite and continuous modes must not be mixed as equal-throughput workloads.

| A | Bodies | Q | Mode | Writes | Planning cap | Deadline s | Step p95 µs | Completed/expired/outstanding | Producer ms | Ready p95 ms | Native attempts/coalesces |
| --- | --- | --- | --- | --- | --- | --- | ---: | --- | ---: | ---: | --- |
| 100 | 0 | 100 | 0 | 1 | 4 | 0.0 | 464.700 | 100/0/0 | 0.693 | 11.858 | 0/0 |
| 100 | 0 | 100 | 1 | 1 | 4 | 0.0 | 471.800 | 100/0/0 | 1.464 | 25.601 | 100/0 |
| 100 | 0 | 100 | 3 | 1 | 4 | 0.0 | 1172.600 | 1194/0/98 | 1.482 | 118.949 | 1200/0 |
| 100 | 100 | 100 | 0 | 1 | 4 | 0.0 | 1299.000 | 100/0/0 | 0.777 | 53.518 | 0/0 |
| 100 | 100 | 100 | 1 | 1 | 4 | 0.0 | 1415.700 | 100/0/0 | 1.522 | 66.892 | 100/0 |
| 100 | 100 | 100 | 3 | 1 | 4 | 0.0 | 2026.800 | 1194/0/98 | 1.489 | 251.626 | 1200/0 |
| 100 | 500 | 100 | 0 | 1 | 4 | 0.0 | 4347.900 | 100/0/0 | 0.747 | 159.468 | 0/0 |
| 100 | 500 | 100 | 1 | 1 | 4 | 0.0 | 4418.000 | 100/0/0 | 2.691 | 214.850 | 100/0 |
| 100 | 500 | 100 | 3 | 1 | 4 | 0.0 | 5152.500 | 1194/0/98 | 1.610 | 685.735 | 1200/0 |
| 0 | 0 | 0 | 1 | 1 | 4 | 0.0 | 22.000 | 0/0/0 | 0.073 | — | 0/0 |
| 0 | 10 | 0 | 1 | 1 | 4 | 0.0 | 168.300 | 0/0/0 | 0.077 | — | 0/0 |
| 0 | 100 | 0 | 1 | 1 | 4 | 0.0 | 929.900 | 0/0/0 | 0.082 | — | 0/0 |
| 0 | 500 | 0 | 1 | 1 | 4 | 0.0 | 4049.100 | 0/0/0 | 0.107 | — | 0/0 |
| 100 | 0 | 0 | 1 | 1 | 4 | 0.0 | 446.500 | 0/0/0 | 0.285 | — | 0/0 |
| 100 | 10 | 0 | 1 | 1 | 4 | 0.0 | 581.400 | 0/0/0 | 0.284 | — | 0/0 |
| 100 | 100 | 0 | 1 | 1 | 4 | 0.0 | 1326.100 | 0/0/0 | 0.299 | — | 0/0 |
| 100 | 500 | 0 | 1 | 1 | 4 | 0.0 | 4359.900 | 0/0/0 | 0.314 | — | 0/0 |
| 100 | 0 | 1 | 1 | 1 | 4 | 0.0 | 445.100 | 1/0/0 | 0.301 | 0.247 | 1/0 |
| 100 | 0 | 10 | 1 | 1 | 4 | 0.0 | 452.500 | 10/0/0 | 0.445 | 1.485 | 10/0 |
| 100 | 0 | 128 | 1 | 1 | 4 | 0.0 | 610.400 | 128/0/0 | 1.954 | 40.513 | 128/0 |
| 100 | 100 | 1 | 1 | 1 | 4 | 0.0 | 1286.100 | 1/0/0 | 0.307 | 1.984 | 1/0 |
| 100 | 100 | 10 | 1 | 1 | 4 | 0.0 | 1282.700 | 10/0/0 | 0.450 | 6.373 | 10/0 |
| 100 | 100 | 128 | 1 | 1 | 4 | 0.0 | 1605.600 | 128/0/0 | 2.976 | 91.662 | 128/0 |
| 100 | 500 | 1 | 1 | 1 | 4 | 0.0 | 4330.500 | 1/0/0 | 0.355 | 5.067 | 1/0 |
| 100 | 500 | 10 | 1 | 1 | 4 | 0.0 | 4325.300 | 10/0/0 | 0.450 | 18.410 | 10/0 |
| 100 | 500 | 128 | 1 | 1 | 4 | 0.0 | 4468.000 | 128/0/0 | 1.930 | 250.020 | 128/0 |
| 100 | 100 | 128 | 0 | 1 | 4 | 0.0 | 1318.800 | 128/0/0 | 0.901 | 67.263 | 0/0 |
| 100 | 500 | 128 | 0 | 1 | 4 | 0.0 | 4331.000 | 128/0/0 | 0.856 | 214.226 | 0/0 |
| 100 | 100 | 100 | 1 | 1 | 1 | 0.0 | 1484.300 | 100/0/0 | 1.567 | 246.704 | 100/0 |
| 100 | 100 | 100 | 1 | 1 | 16 | 0.0 | 1473.600 | 100/0/0 | 1.522 | 77.547 | 100/0 |
| 100 | 0 | 100 | 1 | 8 | 4 | 0.0 | 473.500 | 100/0/0 | 7.176 | 27.239 | 100/700 |
| 100 | 0 | 100 | 1 | 1000 | 4 | 0.0 | 477.900 | 100/0/0 | 775.245 | 745.617 | 100/99900 |
| 100 | 100 | 100 | 1 | 8 | 4 | 0.0 | 1381.000 | 100/0/0 | 7.123 | 68.838 | 100/700 |
| 100 | 100 | 100 | 1 | 1000 | 4 | 0.0 | 1384.200 | 100/0/0 | 797.755 | 775.244 | 100/99900 |
| 100 | 100 | 100 | 1 | 1 | 4 | 0.05 | 1351.200 | 0/100/0 | 1.500 | — | 4/0 |
| 100 | 100 | 100 | 1 | 1 | 4 | 0.25 | 1477.600 | 24/76/0 | 1.498 | 21.823 | 28/0 |
| 100 | 100 | 100 | 2 | 1 | 4 | 0.0 | 2037.500 | 100/0/0 | 1.673 | 107.439 | 100/0 |
| 100 | 10 | 10 | 2 | 1 | 4 | 0.0 | 597.600 | 10/0/0 | 0.502 | 3.151 | 10/0 |
| 100 | 500 | 100 | 2 | 1 | 4 | 0.0 | 4444.000 | 100/0/0 | 1.699 | 194.244 | 100/0 |

1000 writes per 100 explicit targets coalesce storage/native submission, but still execute 100,000 producer calls. Their measured producer cost is outside EngineStep and included in initial target wall ages; games must bound those loops. Expired deadline cases conserve demand but complete less route work, so their shorter queues are not equal-work performance wins. Cap 1/4/16 observations retain their latency tradeoffs.

## Memory attribution

Observed bytes unless explicitly KiB. Native population is reserved capacity; metadata is estimated container/node ownership excluding allocator headers/signal objects/stacks. Scratch is largest completed query scratch, not simultaneous total. Sampled process-private peaks and Luau heap peaks are observations and overlap with native attribution; do not sum them as exact heap categories.

| R | Bodies | Mode | Native population | Native metadata peak | Path peak | Grid | Scratch | Lua peak KiB | Private peak bytes | Ready→demand Lua KiB delta |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | 100 | 3 | 214288 | 13960.0 | 432.0 | 16384.0 | 327840.0 | 2037.0 | 17428480.0 | 181 |
| 100000 | 0 | 1 | 21900592 | 3528.0 | 432.0 | 16384.0 | 327840.0 | 947.0 | 35123200.0 | 180 |
| 100000 | 100 | 1 | 21900592 | 13960.0 | 432.0 | 16384.0 | 327840.0 | 1739.0 | 38494208.0 | 181 |
| 100000 | 100 | 3 | 21900592 | 13960.0 | 432.0 | 16384.0 | 327840.0 | 2219.0 | 39129088.0 | 181 |
| 100000 | 500 | 3 | 21900592 | 43656.0 | 432.0 | 16384.0 | 327840.0 | 4066.0 | 54685696.0 | 181 |

Record-stage memory also includes pending promotion metadata/game driver; ready stage combines bodies, grid and worker startup. Native/memory observation runs after each Step, included in total wall/CPU but excluded from Step samples. Worker intervals are elapsed, not CPU shares. Per-job scratch can overlap across four admitted jobs, and preparation has its own temporary arrays. Shutdown explicitly drains/joins workers; post-shutdown samples still pin VM/Bench/Host references and are not a full allocator leak test.
