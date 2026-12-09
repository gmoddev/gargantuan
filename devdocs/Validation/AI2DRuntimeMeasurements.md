# AI2D actual runtime measurements

109 fresh-process cases: 84 paired full/summary cases plus 25 independent-factor/boundary observations. Windows Release headless Engine/Server-Luau, Ryzen 9 5900X, 120 warmup/600 fixed 16.666667 ms steps. Full raw samples, receipts and executable/input hashes remain retained.

## Same-binary full versus summary reads

A100/Q100, one target write, planning cap4, no deadline. Modes 1=finite planning, 2=short physical following, 3=continuous planning. Three alternating-order trials. Full reads select the retained implementation path in this new executable; they are not relabeled AI2C C7 timings. Columns are medians of trial p95 values. Equal work requires every pair within 5% for routes, activities, arrivals and movement admissions/distance.

| Records | Bodies | Mode | Full Step p95 µs | Summary Step p95 µs | Full policy p95 µs | Summary policy p95 µs | Full ready p95 ms | Summary ready p95 ms | Equal work |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1000 | 0 | 1 | 488.100 | 469.300 | 335.100 | 234.600 | 26.574 | 19.743 | True |
| 1000 | 0 | 3 | 1184.400 | 956.900 | 762.200 | 515.800 | 122.147 | 86.213 | True |
| 1000 | 100 | 1 | 1401.300 | 1343.000 | 344.200 | 242.800 | 67.900 | 61.786 | True |
| 1000 | 100 | 3 | 2110.100 | 1829.600 | 829.800 | 550.900 | 257.123 | 214.788 | True |
| 1000 | 500 | 1 | 4430.200 | 4364.000 | 372.600 | 256.000 | 210.790 | 188.473 | False |
| 1000 | 500 | 3 | 5151.500 | 4910.500 | 852.700 | 615.200 | 689.403 | 638.236 | False |
| 1000 | 100 | 2 | 2104.800 | 1848.300 | 1111.200 | 827.500 | 109.129 | 93.808 | True |
| 100000 | 0 | 1 | 491.100 | 475.400 | 329.500 | 222.000 | 26.401 | 19.861 | True |
| 100000 | 0 | 3 | 1174.300 | 966.900 | 750.700 | 565.000 | 120.092 | 89.526 | True |
| 100000 | 100 | 1 | 1376.300 | 1361.700 | 345.000 | 246.700 | 68.463 | 61.563 | True |
| 100000 | 100 | 3 | 2079.200 | 1828.600 | 816.700 | 556.100 | 248.785 | 214.311 | True |
| 100000 | 500 | 1 | 4400.200 | 4366.100 | 381.200 | 277.400 | 199.442 | 164.089 | False |
| 100000 | 500 | 3 | 5137.300 | 4883.700 | 860.000 | 592.200 | 689.718 | 641.866 | False |
| 100000 | 100 | 2 | 2091.300 | 1835.700 | 1097.700 | 831.700 | 108.444 | 95.394 | True |

## Dormant records at fixed active demand

Summary reads, 1,000→100,000 records, A100/Q100. Materiality is >50 µs AND >10% median paired Step p95; descriptive only. Changing delivered service cannot establish equal-work independence.

| Bodies | Mode | Median paired p95 delta µs | Median ratio | Material increase | Equal work |
| --- | --- | ---: | ---: | --- | --- |
| 0 | 1 | 6.100 | 1.0130 | False | True |
| 0 | 3 | 10.000 | 1.0105 | False | True |
| 100 | 1 | 18.700 | 1.0139 | False | True |
| 100 | 3 | 8.000 | 1.0044 | False | True |
| 500 | 1 | 7.400 | 1.0017 | False | False |
| 500 | 3 | 7.500 | 1.0015 | False | True |
| 100 | 2 | -18.600 | 0.9903 | False | True |

## Continuous service and memory

Summary reads, R100,000/A100/Q100, trial1. Elapsed Lua policy sections include native calls; worker elapsed intervals overlap Main and are not CPU shares. Sampled private/Lua peaks overlap native estimates. Native metadata excludes allocator headers, signal objects and stacks.

| Bodies | Routes completed/outstanding/expired | Priority0/1/2/3 | Step p50/p95/p99/max µs | Ready p95 ms | Queue p95 ms | Worker p95 µs | Adoption p95 ms | Policy p95 µs | CPU s |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 1194/98/0 | 100/99/99/896 | 491.400/986.700/1475.100/1792.100 | 99.983 | 0.091 | 98.900 | 0.971 | 696.000 | 0.453125 |
| 100 | 1194/98/0 | 100/99/99/896 | 1343.600/1823.300/1922.500/2839.000 | 214.311 | 0.970 | 27.100 | 1.821 | 556.100 | 0.859375 |
| 500 | 1194/98/0 | 100/99/99/896 | 4391.700/4918.000/5011.300/6007.800 | 644.813 | 4.071 | 33.800 | 4.918 | 581.900 | 2.593750 |

| Bodies | Native population bytes | Metadata peak estimate | Path peak bytes | Grid bytes | Largest completed scratch | Lua peak KiB | Private peak bytes | Activity max lateness s | Pending/claimed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 0 | 21900592 | 3656.0 | 432.0 | 16384.0 | 327840.0 | 1615.0 | 35790848.0 | 5.2154067731180476e-09 | 100/0 |
| 100 | 21900592 | 14088.0 | 432.0 | 16384.0 | 327840.0 | 2250.0 | 39260160.0 | 5.2154067731180476e-09 | 100/0 |
| 500 | 21900592 | 43784.0 | 432.0 | 16384.0 | 327840.0 | 3884.0 | 54779904.0 | 5.2154067731180476e-09 | 100/0 |

## Independent factors and admission boundaries

R100,000, summary reads, trial1. These are single observations, not repeated capacity estimates. Expiry changes delivered route work and does not establish an equal-work speedup.

| Activities | Bodies | Query users | Writes | Planning cap | Deadline s | Step p95 µs | Completed/expired/outstanding | Producer ms | Ready p95 ms |
| --- | --- | --- | --- | --- | --- | ---: | --- | ---: | ---: |
| 100 | 0 | 100 | 1 | 4 | 0.0 | 475.400 | 100/0/0 | 1.286 | 20.706 |
| 100 | 100 | 100 | 1 | 4 | 0.0 | 1361.700 | 100/0/0 | 1.317 | 61.998 |
| 100 | 500 | 100 | 1 | 4 | 0.0 | 4371.400 | 100/0/0 | 1.426 | 164.089 |
| 0 | 0 | 0 | 1 | 4 | 0.0 | 22.700 | 0/0/0 | 0.075 | — |
| 0 | 10 | 0 | 1 | 4 | 0.0 | 166.000 | 0/0/0 | 0.078 | — |
| 0 | 100 | 0 | 1 | 4 | 0.0 | 934.000 | 0/0/0 | 0.085 | — |
| 0 | 500 | 0 | 1 | 4 | 0.0 | 3978.500 | 0/0/0 | 0.104 | — |
| 100 | 0 | 0 | 1 | 4 | 0.0 | 452.200 | 0/0/0 | 0.281 | — |
| 100 | 10 | 0 | 1 | 4 | 0.0 | 604.500 | 0/0/0 | 0.277 | — |
| 100 | 100 | 0 | 1 | 4 | 0.0 | 1342.000 | 0/0/0 | 0.307 | — |
| 100 | 500 | 0 | 1 | 4 | 0.0 | 4340.100 | 0/0/0 | 0.322 | — |
| 100 | 0 | 1 | 1 | 4 | 0.0 | 454.700 | 1/0/0 | 0.300 | 0.303 |
| 100 | 0 | 10 | 1 | 4 | 0.0 | 444.000 | 10/0/0 | 0.406 | 1.964 |
| 100 | 0 | 128 | 1 | 4 | 0.0 | 484.700 | 128/0/0 | 1.595 | 28.545 |
| 100 | 100 | 1 | 1 | 4 | 0.0 | 1306.700 | 1/0/0 | 0.329 | 1.920 |
| 100 | 100 | 10 | 1 | 4 | 0.0 | 1321.000 | 10/0/0 | 0.418 | 6.601 |
| 100 | 100 | 128 | 1 | 4 | 0.0 | 1396.600 | 128/0/0 | 1.716 | 82.518 |
| 100 | 500 | 1 | 1 | 4 | 0.0 | 4358.300 | 1/0/0 | 0.345 | 8.078 |
| 100 | 500 | 10 | 1 | 4 | 0.0 | 4326.100 | 10/0/0 | 0.515 | 24.696 |
| 100 | 500 | 128 | 1 | 4 | 0.0 | 4381.500 | 128/0/0 | 1.668 | 245.729 |
| 100 | 0 | 100 | 8 | 4 | 0.0 | 470.800 | 100/0/0 | 5.415 | 20.842 |
| 100 | 0 | 100 | 1000 | 4 | 0.0 | 477.000 | 100/0/0 | 571.590 | 548.280 |
| 100 | 100 | 100 | 8 | 4 | 0.0 | 1360.500 | 100/0/0 | 5.442 | 68.751 |
| 100 | 100 | 100 | 1000 | 4 | 0.0 | 1399.400 | 100/0/0 | 557.513 | 543.406 |
| 100 | 100 | 100 | 1 | 1 | 0.0 | 1485.800 | 100/0/0 | 1.326 | 221.483 |
| 100 | 100 | 100 | 1 | 16 | 0.0 | 1348.400 | 100/0/0 | 1.296 | 61.190 |
| 100 | 100 | 100 | 1 | 4 | 0.05 | 1316.600 | 0/100/0 | 1.272 | — |
| 100 | 100 | 100 | 1 | 4 | 0.25 | 1338.000 | 24/76/0 | 1.228 | 17.341 |

All accepted A100 cases deliver 10,000 recurring activities with 2500 per partition. Issued routes equal completed+expired+outstanding. Each result retains body counts, actual movement admissions/distance/gaps, producer cost, native/memory phase observations, per-tick samples and shutdown ownership. Deadline expiry is not route completion. Fixed-step self-rescheduling is not a fixed external arrival stream or arbitrary-overload capacity proof.

Native/memory observers run outside Step and inside observed CPU/wall. VM/Host references remain pinned after shutdown; zero workers/owners is not a complete allocator leak test. No graphical Player, physical transport, general geometry, sanitizer or independent AI2D review is implied.
