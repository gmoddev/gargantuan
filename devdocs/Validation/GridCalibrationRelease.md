---
status: validation
owner: engine-tests
date: 2026-12-31
source_base: 8fcff1de1ae554556a61896205a1b7f123ea57e2
---

# Grid release checks on two physical GPUs

**Keep calibration optional.** In 96 automatic re-entries,
83 requests for smaller pages encountered the admission limit.
All 96 kept the larger layout. Both cards completed all automatic re-entries within
16.67 ms. **None met 8.33 ms.** The same geometry and upload bytes
as the default layout mean that the earlier settled speedups from
16-cell pages do not apply to this scene. Smaller owners remain
eligible. Explicit 16-cell pages still have the original cost.

Calibration defaults off and works offline. A separate flag
is necessary even to offer one summary to a memory-only capability.
No data was sent. See [usage and limits](GridCalibration.md#how-to-use-it)
and the [ABI boundary](../CurrentArchitecture/TelemetryIntegration.md).

## Scope and host conditions

This comparison covers the Windows release with two changes since the
[original qualification](GridCalibration.md). First, newly visible
owners must fit the automatic compact-page allowance. Second, an
opted-in session waits through five worker wakes before opening
Windows counters. It skips three polls after two consecutive negative
checks, primes fresh rates and still requires two clear measurements.
The render thread never waits for the worker. Neither change relaxes
the 25% margin, individual frame or host-capacity checks.

The scene uses the same 4K offscreen Vulkan workload, edit sequence,
camera motion and planned retirement at frame 2,048. Fixed and
automatic use the same executable. We rotated the six modes over
eight rounds per PC and reversed the order of the two brushes on
alternate rounds. Each process contributes one 4,096-frame trial.
All counts include cold re-entry, pressure and late starts. The
controller has no knowledge of the next input. The image checks
and timings measure rendering in this scene. They cannot establish
onscreen latency, server convergence or performance on other PCs.

The RX release checks used the desktop under ordinary background
activity. The local test harness recorded the initial load and
tagged this condition per process. It allowed ordinary input and
skipped the initial threshold on total GPU activity. The controller's
own capacity checks were unchanged. The separate competing GPU work,
game, concurrent benchmark, copy, temperature, memory, error and
watchdog checks stayed active. Both arms of every release pair
used the same protocol. Earlier RX measurements required an idle
window. Keep their counts separate. A change between those series
cannot be attributed to the engine alone.

Across the 96 RX comparison processes the initial total activity
counter ranged from 0 to 100% with a median of 16%. One initial
sample read 100%. In that process the other GPU activity reading
was 8.41%. Across all processes it peaked at 10.70%. The edge,
hotspot and VRAM peaks were 44, 56 and 61 °C. Total dedicated memory
peaked at 4,676 MiB with at least 11,826 MiB free host memory.
The GTX had its normal quiet check. Its maximum edge temperature
was 35 °C with at least 18,387 MiB free host memory and at most
1,383 MiB total dedicated memory. These are sampled whole-host
readings, separate from process peaks. Light analysis and evidence
transfers shared the desktop. There were no simultaneous benchmarks
on the same card.

### The same admission as the original 32-cell control

The original P10 runs and candidate P12 runs are separate series.
The P10 entries here use the earlier test. The Reference arm below
uses fresh trials paired with P12.
Each row combines both 4K brushes. Auto combines Local, Present and Share.
Requested counts the target size at re-entry. Used counts the actual
compact layout. Service gives the median and nearest-rank p95 across
re-entry frames. Late slots include late starts. A default request alone
does not exercise the upper bound. The distinct manual 16-cell control
is in the additional release checks.

| PC | Build | Control | Entries | Requested 16 | Used 16 | Service p50 / p95 ms | Late 120 / 60 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | P10 | Fixed | 8 | 0 | 0 | 10.916 / 12.671 | 8 / 0 |
| GTX | P10 | Pinned | 8 | 0 | 0 | 10.431 / 11.305 | 8 / 0 |
| GTX | P10 | Auto | 24 | 23 | 23 | 12.731 / 15.066 | 24 / 0 |
| GTX | P12 | Fixed | 16 | 0 | 0 | 10.451 / 12.359 | 16 / 0 |
| GTX | P12 | Pinned | 16 | 0 | 0 | 10.392 / 12.887 | 16 / 0 |
| GTX | P12 | Auto | 48 | 43 | 0 | 10.388 / 12.472 | 48 / 0 |
| RX | P10 | Fixed | 8 | 0 | 0 | 10.665 / 11.085 | 8 / 0 |
| RX | P10 | Pinned | 8 | 0 | 0 | 10.955 / 12.334 | 8 / 0 |
| RX | P10 | Auto | 24 | 24 | 24 | 16.993 / 17.866 | 24 / 17 |
| RX | P12 | Fixed | 16 | 0 | 0 | 11.531 / 14.242 | 16 / 0 |
| RX | P12 | Pinned | 16 | 0 | 0 | 11.319 / 12.990 | 16 / 0 |
| RX | P12 | Auto | 48 | 40 | 0 | 11.282 / 13.150 | 48 / 0 |

## Reading the release tables

Each row represents eight processes and 32,768 scheduled slots per
brush. The first 128 warm-up frames per process are separate. No
measured outliers were removed. Fixed uses the candidate without
calibration. Reference is the prior release with an observing session
and explicit settings. Pin is the same configuration on the candidate.
Local has no library, Present has a library without consent, and Share
enables one offer to the in-memory test sink. Automatic controls use
the ordinary 60 Hz reference while the test targets 120 Hz.

All times are milliseconds unless marked. Percentiles use nearest
rank per process followed by the median across processes. Service
runs from the actual start through completion and includes CPU work
and waits. GPU times overlap. The service 1% low divides 1,000 by the
mean of each process's slowest 41 service times and reports the median
rate. It describes available service throughput. On time/s counts the
slots that actually met their 120 Hz deadline per scheduled second.
Overrun counts service above 8.33 or 16.67 ms. Late includes late starts.

The next table gives maxima across the same runs, cumulative decimal
GB of upload and the total meshes created at re-entry. Memory figures
are medians of process peaks in MiB. Device counts local process
memory. The final table isolates the original 512-slot veto in each
process. There are no reads or offers in that interval. Observer
time includes checking permission. Recovered counts processes that
read after the veto. Budget changed counts processes with a transition
in requested settings, including those with a delayed or declined
layout change.

### GeForce GTX 1650 SUPER

| Brush | Mode | CPU p95 / p99 | GPU p95 / p99 | Service p95 / p99 | Service 1% low | Overrun 120 / 60 | Late 120 / 60 | On time/s |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 4.49 / 5.64 | 3.45 / 4.57 | 7.10 / 8.70 | 106.3 | 480 / 0 | 704 / 0 | 117.42 |
| Mixed | Reference | 4.39 / 5.55 | 3.40 / 4.55 | 7.01 / 8.52 | 107.0 | 481 / 0 | 684 / 0 | 117.50 |
| Mixed | Pin | 4.40 / 5.62 | 3.15 / 4.55 | 6.96 / 8.60 | 104.9 | 437 / 0 | 616 / 0 | 117.74 |
| Mixed | Local | 4.45 / 5.62 | 3.27 / 4.45 | 7.10 / 8.97 | 103.1 | 551 / 0 | 724 / 0 | 117.35 |
| Mixed | Present | 4.44 / 5.62 | 3.98 / 4.72 | 7.03 / 8.56 | 106.3 | 392 / 0 | 598 / 0 | 117.81 |
| Mixed | Share | 4.44 / 5.58 | 3.68 / 4.72 | 7.03 / 8.64 | 106.3 | 450 / 0 | 646 / 0 | 117.63 |
| Junction | Fixed | 4.84 / 5.75 | 3.80 / 4.75 | 7.68 / 8.99 | 104.3 | 706 / 0 | 1031 / 0 | 116.22 |
| Junction | Reference | 4.86 / 5.63 | 3.83 / 4.70 | 7.62 / 9.07 | 103.2 | 700 / 0 | 985 / 0 | 116.39 |
| Junction | Pin | 4.79 / 5.73 | 3.05 / 4.52 | 7.59 / 9.21 | 102.3 | 763 / 0 | 1033 / 0 | 116.22 |
| Junction | Local | 4.84 / 5.74 | 4.07 / 4.80 | 7.53 / 8.61 | 108.5 | 599 / 0 | 856 / 0 | 116.87 |
| Junction | Present | 4.82 / 5.75 | 3.80 / 4.67 | 7.69 / 9.10 | 104.6 | 762 / 0 | 1071 / 0 | 116.08 |
| Junction | Share | 4.80 / 5.68 | 3.63 / 4.59 | 7.67 / 9.06 | 104.5 | 738 / 0 | 981 / 0 | 116.41 |

| Brush | Mode | Reads / offers | Service max | Slot max | Upload GB | Created at entry | RSS / private | Device |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 0 / 0 | 12.278 | 12.412 | 8.695 | 80 | 94.9 / 337.4 | 229.0 |
| Mixed | Reference | 3582 / 8 | 11.281 | 11.560 | 8.695 | 80 | 101.5 / 343.2 | 229.0 |
| Mixed | Pin | 3448 / 8 | 12.222 | 12.226 | 8.695 | 80 | 101.4 / 342.8 | 229.0 |
| Mixed | Local | 3584 / 0 | 12.930 | 12.934 | 8.695 | 80 | 101.1 / 343.4 | 229.0 |
| Mixed | Present | 3541 / 0 | 12.472 | 12.476 | 8.695 | 80 | 100.9 / 342.9 | 229.0 |
| Mixed | Share | 3211 / 8 | 12.769 | 12.774 | 8.695 | 80 | 101.0 / 342.7 | 229.0 |
| Junction | Fixed | 0 / 0 | 12.359 | 12.364 | 13.197 | 80 | 93.9 / 336.6 | 229.0 |
| Junction | Reference | 3844 / 8 | 11.613 | 12.002 | 13.197 | 80 | 100.8 / 343.9 | 229.0 |
| Junction | Pin | 3610 / 8 | 12.887 | 12.891 | 13.197 | 80 | 100.7 / 343.0 | 229.0 |
| Junction | Local | 3126 / 0 | 12.328 | 12.630 | 13.197 | 80 | 100.9 / 343.1 | 229.0 |
| Junction | Present | 3612 / 0 | 12.389 | 12.393 | 13.197 | 80 | 100.6 / 342.3 | 229.0 |
| Junction | Share | 3681 / 8 | 11.735 | 11.954 | 13.197 | 80 | 100.9 / 342.5 | 229.0 |

| Brush | Mode | Veto p95 / p99 | Observer p99 µs | Late 120 / 60 | Recovered | Budget changed |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 7.85 / 8.60 | 0.50 | 157 / 0 | 0 | 0 |
| Mixed | Reference | 7.74 / 8.94 | 1.20 | 144 / 0 | 8 | 0 |
| Mixed | Pin | 7.78 / 9.17 | 1.00 | 146 / 0 | 8 | 0 |
| Mixed | Local | 7.79 / 9.03 | 1.05 | 155 / 0 | 8 | 8 |
| Mixed | Present | 7.77 / 9.00 | 1.05 | 140 / 0 | 8 | 8 |
| Mixed | Share | 7.76 / 9.20 | 1.10 | 149 / 0 | 8 | 8 |
| Junction | Fixed | 8.10 / 8.99 | 0.40 | 238 / 0 | 0 | 0 |
| Junction | Reference | 8.03 / 9.22 | 1.20 | 195 / 0 | 8 | 0 |
| Junction | Pin | 8.02 / 9.02 | 1.00 | 223 / 0 | 8 | 0 |
| Junction | Local | 8.05 / 8.90 | 1.10 | 206 / 0 | 7 | 7 |
| Junction | Present | 8.11 / 8.72 | 1.10 | 235 / 0 | 8 | 8 |
| Junction | Share | 8.02 / 9.18 | 1.00 | 193 / 0 | 8 | 8 |

### Radeon RX 7900 XT

| Brush | Mode | CPU p95 / p99 | GPU p95 / p99 | Service p95 / p99 | Service 1% low | Overrun 120 / 60 | Late 120 / 60 | On time/s |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 3.88 / 5.14 | 0.32 / 1.16 | 4.63 / 6.04 | 148.7 | 13 / 0 | 27 / 0 | 119.90 |
| Mixed | Reference | 3.78 / 5.23 | 0.31 / 0.64 | 4.47 / 5.99 | 154.4 | 11 / 0 | 16 / 0 | 119.94 |
| Mixed | Pin | 3.85 / 5.12 | 0.31 / 0.71 | 4.51 / 5.88 | 157.8 | 12 / 0 | 15 / 0 | 119.95 |
| Mixed | Local | 3.82 / 5.05 | 0.31 / 1.02 | 4.51 / 6.00 | 150.1 | 33 / 0 | 38 / 0 | 119.86 |
| Mixed | Present | 3.88 / 5.05 | 0.31 / 0.88 | 4.58 / 5.78 | 161.1 | 10 / 0 | 14 / 0 | 119.95 |
| Mixed | Share | 3.86 / 5.18 | 0.31 / 0.65 | 4.55 / 5.94 | 147.6 | 43 / 0 | 65 / 0 | 119.76 |
| Junction | Fixed | 4.22 / 5.32 | 0.32 / 0.84 | 5.19 / 6.21 | 149.3 | 35 / 0 | 51 / 0 | 119.81 |
| Junction | Reference | 4.33 / 5.33 | 0.31 / 1.03 | 5.10 / 6.06 | 153.8 | 13 / 0 | 82 / 61 | 119.70 |
| Junction | Pin | 4.22 / 5.15 | 0.31 / 1.07 | 4.97 / 6.01 | 156.4 | 10 / 0 | 11 / 0 | 119.96 |
| Junction | Local | 4.32 / 5.24 | 0.31 / 0.96 | 5.15 / 6.16 | 150.4 | 14 / 0 | 29 / 0 | 119.89 |
| Junction | Present | 4.34 / 5.17 | 0.31 / 0.73 | 5.19 / 6.03 | 155.4 | 69 / 0 | 86 / 0 | 119.69 |
| Junction | Share | 4.26 / 5.14 | 0.31 / 0.92 | 4.98 / 6.26 | 148.2 | 10 / 0 | 16 / 0 | 119.94 |

| Brush | Mode | Reads / offers | Service max | Slot max | Upload GB | Created at entry | RSS / private | Device |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 0 / 0 | 12.129 | 12.130 | 8.695 | 80 | 82.3 / 370.6 | 301.5 |
| Mixed | Reference | 2947 / 6 | 13.706 | 13.709 | 8.695 | 80 | 88.8 / 375.7 | 301.5 |
| Mixed | Pin | 3216 / 7 | 12.990 | 12.994 | 8.695 | 80 | 89.0 / 375.9 | 301.5 |
| Mixed | Local | 3271 / 0 | 13.610 | 13.614 | 8.695 | 80 | 88.9 / 375.7 | 301.5 |
| Mixed | Present | 2805 / 0 | 11.900 | 11.902 | 8.695 | 80 | 88.7 / 375.9 | 301.5 |
| Mixed | Share | 3526 / 8 | 12.160 | 12.164 | 8.695 | 80 | 89.3 / 375.9 | 301.5 |
| Junction | Fixed | 0 / 0 | 14.242 | 14.244 | 13.197 | 80 | 81.7 / 370.0 | 301.5 |
| Junction | Reference | 2936 / 6 | 13.187 | 420.972 | 13.197 | 80 | 88.6 / 375.4 | 301.5 |
| Junction | Pin | 3739 / 8 | 12.287 | 12.289 | 13.197 | 80 | 88.9 / 375.7 | 301.5 |
| Junction | Local | 3134 / 0 | 13.055 | 13.059 | 13.197 | 80 | 88.3 / 375.5 | 301.5 |
| Junction | Present | 2777 / 0 | 13.150 | 13.153 | 13.197 | 80 | 88.4 / 375.5 | 301.5 |
| Junction | Share | 3221 / 7 | 13.969 | 13.973 | 13.197 | 80 | 88.7 / 375.9 | 301.5 |

| Brush | Mode | Veto p95 / p99 | Observer p99 µs | Late 120 / 60 | Recovered | Budget changed |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed | 5.62 / 6.24 | 0.75 | 4 / 0 | 0 | 0 |
| Mixed | Reference | 5.67 / 6.18 | 1.55 | 0 / 0 | 6 | 0 |
| Mixed | Pin | 5.64 / 6.10 | 1.75 | 3 / 0 | 7 | 0 |
| Mixed | Local | 5.60 / 6.09 | 1.70 | 9 / 0 | 7 | 7 |
| Mixed | Present | 5.46 / 5.88 | 1.40 | 0 / 0 | 6 | 6 |
| Mixed | Share | 5.55 / 6.06 | 1.55 | 14 / 0 | 8 | 8 |
| Junction | Fixed | 5.93 / 6.74 | 0.80 | 11 / 0 | 0 | 0 |
| Junction | Reference | 5.99 / 6.43 | 1.50 | 3 / 0 | 6 | 0 |
| Junction | Pin | 5.83 / 6.08 | 1.60 | 0 / 0 | 8 | 0 |
| Junction | Local | 5.86 / 6.17 | 1.70 | 2 / 0 | 7 | 7 |
| Junction | Present | 5.81 / 6.17 | 1.40 | 33 / 0 | 6 | 6 |
| Junction | Share | 5.73 / 6.27 | 1.55 | 2 / 0 | 7 | 7 |

## Matched service and pressure

For each pair, subtract the base from the test in the same round.
Each cell gives the median of eight differences, with the number
of increases in parentheses. Times are milliseconds. Late columns
use slot counts per process. The veto occupies frames 384–895.
Recovery runs from 896 through 2,047. Full covers all 4,096 frames.
The two reference rows isolate the change to the observer with
the original geometry pinned. Local versus Present checks library
availability without opt-in. Present versus Share checks permission
with the same library installed. The automatic cases may learn
different budgets even when the actual graphics work matches.

We screened CPU, GPU and service p95 and p99, service overruns and
late slots across all process windows including the edit subsets.
A rise in at least seven pairs calls for review. A count alone
cannot show that the feature caused the change or establish a
negligible effect. The raw contrasts, baseline ranges and individual
differences are preserved in the confirmation tables.

### GTX pairs

| Brush | Base / test | Veto p95 | Recovery p95 | Full p95 | Full p99 | Late 120 | Late 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed / Reference | -0.107 (0) | 0.040 (5) | -0.074 (3) | -0.007 (4) | -1.5 (3) | 0.0 (0) |
| Mixed | Reference / Pin | 0.144 (5) | -0.450 (2) | -0.011 (3) | -0.052 (4) | -3.5 (4) | 0.0 (0) |
| Mixed | Fixed / Pin | -0.006 (4) | -0.166 (1) | -0.110 (1) | 0.072 (4) | -3.5 (3) | 0.0 (0) |
| Mixed | Fixed / Local | -0.046 (2) | -0.182 (1) | 0.059 (5) | 0.201 (5) | -0.5 (3) | 0.0 (0) |
| Mixed | Local / Present | -0.042 (3) | 0.150 (6) | -0.095 (1) | -0.465 (1) | -9.5 (1) | 0.0 (0) |
| Mixed | Present / Share | -0.041 (2) | -0.063 (3) | 0.002 (4) | 0.109 (4) | 7.5 (6) | 0.0 (0) |
| Mixed | Fixed / Share | -0.085 (2) | -0.164 (1) | -0.080 (1) | -0.142 (3) | -10.0 (2) | 0.0 (0) |
| Junction | Fixed / Reference | -0.081 (2) | 0.043 (5) | -0.091 (3) | 0.077 (4) | 5.5 (5) | 0.0 (0) |
| Junction | Reference / Pin | -0.005 (4) | -0.222 (2) | 0.018 (5) | -0.052 (3) | 4.0 (5) | 0.0 (0) |
| Junction | Fixed / Pin | -0.085 (3) | -0.179 (1) | -0.150 (2) | 0.195 (5) | -15.5 (3) | 0.0 (0) |
| Junction | Fixed / Local | -0.010 (4) | -0.130 (2) | -0.108 (3) | -0.474 (3) | -41.0 (3) | 0.0 (0) |
| Junction | Local / Present | 0.042 (6) | 0.100 (6) | 0.187 (6) | -0.016 (4) | 35.0 (5) | 0.0 (0) |
| Junction | Present / Share | -0.159 (2) | -0.099 (2) | -0.038 (2) | -0.083 (3) | -14.0 (3) | 0.0 (0) |
| Junction | Fixed / Share | -0.181 (2) | -0.176 (2) | -0.053 (3) | 0.128 (4) | -18.5 (3) | 0.0 (0) |

### What repeated on the GTX

Across the 96 processes all 393,216 slots met the 60 Hz deadline.
The candidate kept all 48 automatic re-entries on the larger pages,
including 43 requests for smaller ones. Every re-entry missed 120 Hz.
All 49,152 forced slots across the six arms had zero reads and offers.
One offline junction process recorded no clear interval. It reported
disk pressure in 2,411 slots. A single worker check can affect many
slots. The other 63 candidate processes with the observer enabled
resumed reading.

During forced denial with pinned geometry the candidate's junction
CPU p95 and p99 **increased in all eight pairs versus P10**, by 0.133
and 0.107 ms. Mixed CPU p95 increased 0.131 ms in seven. Compare
those results with the same binary's fixed mode. Junction CPU p95
and p99 changed by −0.009 and −0.042 ms, while mixed CPU p95
changed by −0.020 ms. The prior observer itself had lower junction
CPU p99 than fixed in all eight pairs. Junction service p95 in the
veto changed by −0.005 ms against P10 with four increases. Recovery
service p95 fell 0.222 ms in the median pair. No indication of a
recurring service penalty here explains the CPU differences.
The check for permission itself is measurable. During denial
candidate observer p99 increased by 0.55–0.70 µs relative to fixed
in the median pair, with increases in every round.

With the library available but no consent, mixed GPU p95 rose 0.357 ms
against the no-library arm in seven pairs. All changes were within
the range of the reference runs. The host did not map that library.
The corresponding service p95 fell 0.095 ms in the median pair.
Sharing increased mixed 120 Hz misses from 598 to 646 in total and
decreased junction misses from 1,071 to 981. That difference changed
direction between brushes and did not reach the seven-pair screen.
No sharing configuration met every 120 Hz slot.

### RX pairs

| Brush | Base / test | Veto p95 | Recovery p95 | Full p95 | Full p99 | Late 120 | Late 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Mixed | Fixed / Reference | 0.018 (5) | 0.333 (7) | -0.155 (2) | -0.118 (4) | -0.5 (2) | 0.0 (0) |
| Mixed | Reference / Pin | 0.099 (5) | -0.497 (2) | 0.046 (6) | 0.001 (4) | -0.5 (2) | 0.0 (0) |
| Mixed | Fixed / Pin | 0.087 (5) | -0.197 (2) | -0.092 (2) | 0.034 (5) | -0.5 (1) | 0.0 (0) |
| Mixed | Fixed / Local | -0.101 (3) | -0.217 (2) | -0.122 (1) | 0.066 (5) | -0.5 (3) | 0.0 (0) |
| Mixed | Local / Present | -0.206 (2) | 0.043 (5) | 0.103 (7) | -0.375 (2) | 0.5 (4) | 0.0 (0) |
| Mixed | Present / Share | 0.172 (6) | 0.068 (4) | -0.088 (3) | 0.233 (6) | 2.5 (6) | 0.0 (0) |
| Mixed | Fixed / Share | -0.022 (4) | 0.005 (5) | -0.096 (2) | 0.151 (5) | 0.5 (4) | 0.0 (0) |
| Junction | Fixed / Reference | -0.084 (2) | 0.118 (5) | 0.053 (4) | -0.213 (3) | 0.0 (4) | 0.0 (1) |
| Junction | Reference / Pin | -0.453 (3) | -0.262 (2) | -0.151 (2) | -0.244 (3) | -1.0 (1) | 0.0 (0) |
| Junction | Fixed / Pin | -0.194 (4) | -0.304 (3) | -0.106 (3) | -0.088 (4) | -0.5 (0) | 0.0 (0) |
| Junction | Fixed / Local | -0.200 (3) | 0.241 (5) | 0.101 (5) | -0.188 (3) | -0.5 (3) | 0.0 (0) |
| Junction | Local / Present | 0.040 (4) | -0.020 (4) | -0.064 (3) | 0.108 (5) | 0.0 (3) | 0.0 (0) |
| Junction | Present / Share | -0.033 (4) | -0.021 (3) | -0.119 (2) | 0.109 (5) | 0.5 (4) | 0.0 (0) |
| Junction | Fixed / Share | -0.316 (1) | -0.250 (3) | -0.212 (2) | -0.175 (4) | -1.0 (3) | 0.0 (0) |

### What repeated on the RX

In the 80 candidate processes every service time and every slot stayed
under 16.67 ms. None of the 40 automatic requests for smaller pages
changed the large owner's actual layout. Across the 48 automatic
re-entries, p95 service was 13.150 ms. In the earlier idle-window P10
comparison it was 17.866 ms across 24. These are different series
under different conditions. Inspect the contemporaneous fixed
control at 14.242 ms and the 32-cell work signatures as well.

Eight of 64 enabled candidate processes took no observations.
All eight had zero clear slots and 2,410–2,413 slots reporting disk
pressure. The monitor can suspend calibration for an entire session.
The other 56 processes resumed. A reading can be denied for missing
or stale counters even if the machine seems idle.

Compare the two pinned observers against the same fixed control.
Before re-entry the earlier observer increased mixed service p95
by 0.548 ms in the median pair with seven increases. The newer one
had two increases in mixed CPU p95 and two in recovery service p95.
There was no seven-pair warning against fixed for CPU, service or
deadline counts in the veto. Pinned junction GPU p99 did increase
by 0.051 ms over the full run in eight pairs. No change exceeded
the range of the fixed runs. In the offline pair, adding a library
without permission increased mixed CPU p95 by 0.081 ms in eight
pairs. The library did not load. This is a limit on attributing
small changes to the data channel.

All 61 misses at 60 Hz came from a single pinned P10 reference
process. At junction frame 32 the slot ended 7.162 ms after its
scheduled start. Frame 33 began 419.672 ms late, leaving a gap of
420.843 ms outside service. It then needed 1.301 ms to finish.
The maximum service time for **any** reference junction frame was
13.187 ms. This process never read a sample or offered a summary.
The gap can include pacing, harness, host or scheduling time. The
traces do not separate them. It remains in all slot totals.

### Did the call itself miss a deadline?

We compared the same installed sink with and without explicit
permission. The rows use eight matched pairs. Read and offer counts
are restricted to late slots in the sharing run. Near means within
eight slots of the offer, including the offer itself. Sum service and
late counts separately. A late start can make a short frame late.

| PC | Brush | Late 120 off / on | Service over 8.33 off / on | Before first read or no read | Read | Offer | Near | Forced off / on |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Mixed | 598 / 646 | 392 / 450 | 298 | 52 | 0 | 2 | 140 / 149 |
| GTX | Junction | 1,071 / 981 | 762 / 738 | 381 | 97 | 2 | 6 | 235 / 193 |
| RX | Mixed | 14 / 65 | 10 / 43 | 37 | 1 | 0 | 0 | 0 / 14 |
| RX | Junction | 86 / 16 | 69 / 10 | 5 | 0 | 0 | 0 | 33 / 2 |

On the GTX two of the 16 offers coincided with a missed 120 Hz slot.
Both were junction edits at frame 1,688. The observer took 1.3 and
1.6 µs. The slots finished 0.531 and 0.442 ms over budget. Removing
only that interval would still have missed both deadlines. None of
the matched comparison slots was late. The largest observer interval
on any offer was 1.7 µs.

On the RX all 15 offers and all slots within eight positions of each
offer met 120 Hz. The longest such slot took 5.788 ms from its target
start. The largest observer interval on an offer was 2.8 µs. All 65
late mixed slots were edits. The first process accounted for 39.
Fourteen were already denied, including 11 in the first process.
One late mixed slot recorded a read. The largest timed observer
interval on any of these 65 slots was 1.1 µs.

The increase in mixed misses on both cards deserves attention.
The median difference was +7.5 late slots per 4,096 on the GTX
and +2.5 on the RX, with six increases in eight pairs on each.
On the RX, mixed service p99 during recovery increased in seven
pairs relative to the installed but unopened library, by 0.260 ms
in the median pair. Against fixed, the difference was −0.054 ms
with four increases. The earlier RX consent comparison had five
increases over eight in the same window. At junctions the total
number of misses fell with permission on both cards.

These results rule out the measured submission interval alone
as the explanation. They cannot exclude indirect costs. Keep the
sharing flag off for frame-sensitive use. When targeting 120 Hz,
set the actual target. The 60 Hz margin here cannot protect an
8.33 ms schedule.

### Checking order and brush selection

In the first P12 test the sharing arm ran first within each
permission pair whenever the mixed brush led. We repeated the
original two-arm consent protocol. Each new pair used the same
P12 executable, in-memory test library, edits and cutoffs. Both
arms always ran the junction brush first, then mixed. Permission
was off first in rounds 1, 4, 6 and 7 and on first in the others.
Keep the two series separate.

Each row uses eight pairs. Late totals include every slot. The first
difference measures late 120 Hz slots per process, on minus off.
Veto uses only the 512 slots under forced denial. Recovery and full
columns show differences in service time in ms. Parentheses count
increases. A repeat of at least six mixed late-count increases or
seven recovery p99 increases warranted closer inspection in this
repeat. The [earlier diagnostic results](GridCalibrationDiagnostics.md)
remain separate.

| PC | Order | Brush | Late 120 off / on | Median Δ (rises) | Veto Δ | Recovery p99 Δ | Full p95 Δ | Full p99 Δ | Late 60 off / on |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Original | Mixed | 598 / 646 | +7.5 (6) | +1.5 (5) | +0.037 (4) | +0.002 (4) | +0.109 (4) | 0 / 0 |
| GTX | Original | Junction | 1,071 / 981 | -14.0 (3) | -4.0 (3) | -0.236 (2) | -0.038 (2) | -0.083 (3) | 0 / 0 |
| GTX | Balanced | Mixed | 728 / 693 | -3.5 (3) | -1.0 (2) | +0.186 (5) | +0.014 (4) | +0.071 (4) | 0 / 0 |
| GTX | Balanced | Junction | 1,052 / 988 | -25.5 (3) | -3.5 (2) | -0.287 (2) | -0.086 (3) | -0.130 (3) | 0 / 0 |
| RX | Original | Mixed | 14 / 65 | +2.5 (6) | 0.0 (3) | +0.260 (7) | -0.088 (3) | +0.233 (6) | 0 / 0 |
| RX | Original | Junction | 86 / 16 | +0.5 (4) | 0.0 (1) | -0.147 (3) | -0.119 (2) | +0.109 (5) | 0 / 0 |
| RX | Balanced | Mixed | 39 / 131 | -0.5 (3) | 0.0 (0) | -0.127 (2) | +0.045 (5) | -0.092 (3) | 0 / 109 |
| RX | Balanced | Junction | 22 / 57 | -0.5 (2) | 0.0 (2) | -0.017 (4) | -0.081 (3) | -0.247 (3) | 0 / 0 |

The GTX mixed deadline increase did not repeat. The median difference
went from +7.5 to −3.5 late slots per process with three increases.
No offer frame missed its slot in the new series. Across all 16 calls
the peak observer interval was 2.6 µs. The slowest offer slot
finished 6.679 ms from its planned start.

On the RX, the mixed count rose in three pairs. Median recovery p99
fell by 0.127 ms with two increases. The two warning criteria did not
repeat. The total still rose from 39 to 131 late slots. All ten
new offers met 120 Hz. The slowest offer slot took 3.136 ms and
the largest observer interval was 2.1 µs. All 109 misses at 60 Hz
were in two processes with permission. Each had a different pattern.

- In round one the gap from completion at mixed frame 926 to the
  next start was 69.259 ms. Frame 927 began 61.580 ms late. All
  eight late frames from 927–934 count. The process had no
  observations or offers at any point.
- In round five, 18 mixed frames took over 16.67 ms of service from
  frames 32–136, with 101 late completions through 148. All 18
  had unknown capacity, an observer interval of at most 0.5 µs and
  an immediately following suspended decision. The first change in
  the capacity reading appeared at 590, the first sample at 1,371 and
  the first offer at 1,686. The worst service time, 77.650 ms on
  frame 72, included 75.044 ms of CPU time with 40.159 ms publishing
  and 29.680 ms in mesh handling. The GPU measured 0.209 ms. Without
  permission the same edit in the same round used 5.412 ms of service.
  Both sent 3,124,476 bytes, drew 18 times and had 29,088 triangles.
  The other seven sharing trials needed 5.384–6.423 ms at that position.

This remains a serious intermittent CPU delay. The loaded module
and the process environment can matter before the first observation.
The experiment does not establish that either caused it. The check
from the previous frame cannot predict this burst. Both sharing and automatic calibration remain opt-in, with
observation suspended throughout the slow interval.

## Additional coverage

### Additional release controls

The following 48 processes per PC use 4,096 slots apiece. Loaded counts
processes which mapped a library. The next two columns count actual
observations and summary calls. The page column counts compact owners
at re-entry. Held slots count forced denials. No forced slot admitted
any observation. Clocks off disables the measurement timestamps only.

| PC | Setup | Trials | Loaded | Reads | Offers | 16 cells | Held slots | Late 120 / 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Manual 16 | 4 | 0 | 0 | 0 | 4 | 2,048 | 9 / 1 |
| GTX | No library | 4 | 0 | 1,807 | 0 | 0 | 2,048 | 429 / 0 |
| GTX | V1 library | 4 | 0 | 1,827 | 0 | 0 | 2,048 | 448 / 0 |
| GTX | Aggregate library | 4 | 4 | 1,796 | 4 | 0 | 2,048 | 373 / 0 |
| GTX | Withdrawal | 4 | 4 | 1,134 | 4 | 0 | 4,096 | 392 / 0 |
| GTX | 120 Hz target | 8 | 8 | 0 | 0 | 0 | 4,096 | 818 / 0 |
| GTX | Clocks off, fixed | 4 | 0 | 0 | 0 | 0 | 2,048 | 440 / 0 |
| GTX | Clocks off, pinned | 4 | 4 | 1,792 | 4 | 0 | 2,048 | 425 / 0 |
| GTX | Clocks off, sharing | 4 | 4 | 1,816 | 4 | 0 | 2,048 | 451 / 0 |
| GTX | LOD off, fixed | 4 | 0 | 0 | 0 | 0 | 2,048 | 1,925 / 0 |
| GTX | LOD off, sharing | 4 | 4 | 1,805 | 4 | 0 | 2,048 | 1,919 / 0 |
| RX | Manual 16 | 4 | 0 | 0 | 0 | 4 | 2,048 | 12 / 6 |
| RX | No library | 4 | 0 | 1,815 | 0 | 0 | 2,048 | 9 / 0 |
| RX | V1 library | 4 | 0 | 1,713 | 0 | 0 | 2,048 | 7 / 0 |
| RX | Aggregate library | 4 | 4 | 1,759 | 4 | 0 | 2,048 | 9 / 0 |
| RX | Withdrawal | 4 | 4 | 1,170 | 4 | 0 | 4,096 | 6 / 0 |
| RX | 120 Hz target | 8 | 8 | 0 | 0 | 0 | 4,096 | 18 / 0 |
| RX | Clocks off, fixed | 4 | 0 | 0 | 0 | 0 | 2,048 | 12 / 0 |
| RX | Clocks off, pinned | 4 | 4 | 1,728 | 4 | 0 | 2,048 | 10 / 0 |
| RX | Clocks off, sharing | 4 | 4 | 1,697 | 4 | 0 | 2,048 | 5 / 0 |
| RX | LOD off, fixed | 4 | 0 | 0 | 0 | 0 | 2,048 | 41 / 0 |
| RX | LOD off, sharing | 4 | 4 | 1,863 | 4 | 0 | 2,048 | 123 / 0 |

The remaining four short processes on each PC check isolated profile
reuse, withdrawal during pressure, the 120 Hz margin and healthy opt-in.
An offer on a withdrawal run must precede revocation at 2,432.
Every test here uses an installed test library. Only explicit sharing
permits it to load.

| PC | Case | Reads | First offer | Reads after 2,816 | Saved and reloaded | Late 120 / 60 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | Cache | 454 | — | 243 | 1 | 58 / 0 |
| GTX | Withdraw | 292 | 1687 | 183 | — | 68 / 0 |
| GTX | NoMargin | 0 | — | 0 | — | 88 / 0 |
| GTX | Opted | 434 | 1895 | 230 | — | 104 / 0 |
| RX | Cache | 413 | — | 201 | 1 | 1 / 0 |
| RX | Withdraw | 293 | 1684 | 183 | — | 10 / 0 |
| RX | NoMargin | 0 | — | 0 | — | 1 / 0 |
| RX | Opted | 467 | 1684 | 256 | — | 9 / 0 |

### Longer camera and edit loops

Each run repeated 40,960 slots with 5,120 edit operations. The sharing
process enabled both automatic calibration and the local test sink.
The cumulative upload uses decimal GB. Local means process device
memory. Changes count settings transitions, including ones before
the next visual owner can use them.

| PC | Mode | Seconds | Reads / offers | Changes | Total GB | Late 120 / 60 | Peak resident / commit / local MiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GTX | Fixed | 343.14 | 0 / 0 | 0 | 10.819 | 678 / 0 | 93.6 / 337.9 / 229.0 |
| GTX | Sharing | 343.19 | 7,492 / 1 | 1 | 10.819 | 623 / 0 | 100.8 / 343.3 / 229.0 |
| RX | Fixed | 343.09 | 0 / 0 | 0 | 10.819 | 28 / 0 | 82.5 / 370.6 / 301.5 |
| RX | Sharing | 343.16 | 7,840 / 1 | 1 | 10.819 | 2 / 0 | 88.7 / 375.8 / 301.5 |

Timings are in ms. Early covers frames 4,096–12,287, late covers the
final 8,192 frames. The memory columns here use sampled medians. One
process per mode cannot resolve small effects or exclude longer drift.

| PC | Mode | Window | CPU p95 / p99 | GPU p95 / p99 | Service p95 / p99 | Late 120 / 60 | Resident / commit / local MiB |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| GTX | Fixed | All | 4.272 / 4.906 | 2.879 / 4.441 | 6.794 / 8.859 | 678 / 0 | 90.6 / 334.8 / 228.7 |
| GTX | Fixed | Early | 4.333 / 5.082 | 2.807 / 4.375 | 6.894 / 9.248 | 168 / 0 | 89.5 / 334.6 / 229.0 |
| GTX | Fixed | Late | 4.244 / 4.695 | 2.986 / 4.373 | 6.694 / 8.348 | 93 / 0 | 91.7 / 335.7 / 228.7 |
| GTX | Sharing | All | 4.270 / 4.934 | 3.581 / 4.663 | 6.798 / 8.571 | 623 / 0 | 97.1 / 339.3 / 228.7 |
| GTX | Sharing | Early | 4.259 / 4.913 | 2.864 / 3.685 | 6.741 / 8.490 | 113 / 0 | 96.2 / 338.6 / 229.0 |
| GTX | Sharing | Late | 4.275 / 4.827 | 4.233 / 4.914 | 6.837 / 7.936 | 75 / 0 | 98.4 / 340.5 / 228.7 |
| RX | Fixed | All | 3.776 / 4.282 | 0.306 / 0.661 | 4.373 / 5.357 | 28 / 0 | 77.8 / 365.2 / 301.5 |
| RX | Fixed | Early | 3.772 / 4.213 | 0.307 / 0.922 | 4.413 / 5.397 | 5 / 0 | 76.6 / 364.1 / 301.5 |
| RX | Fixed | Late | 3.782 / 4.177 | 0.309 / 1.035 | 4.424 / 5.268 | 2 / 0 | 79.2 / 366.5 / 301.5 |
| RX | Sharing | All | 3.743 / 4.222 | 0.306 / 0.326 | 4.362 / 5.232 | 2 / 0 | 85.0 / 371.9 / 301.5 |
| RX | Sharing | Early | 3.730 / 4.169 | 0.307 / 0.526 | 4.320 / 4.876 | 0 / 0 | 83.2 / 370.0 / 301.5 |
| RX | Sharing | Late | 3.753 / 4.087 | 0.306 / 0.740 | 4.364 / 5.908 | 0 / 0 | 86.2 / 372.9 / 301.5 |

### What the controls caught

For each adapter, the 33 readbacks cover 11 camera and edit states
with default, learned and explicit compact pages. Near, far, board
cut, both cuts, junction, replacement, return, interior, distant
interior, placement and distant placement all matched within the
device and across devices by channel and SHA-256. These are fixed
views with known assets. Other lighting and view paths can differ.

The ordinary, older and missing libraries did not change the need
for separate permission. The older and missing cases had no mapped
capability at frame time. Withdrawal removed the local record and
blocked any later offer. A 120 Hz calibration target on a 120 Hz
absolute schedule left no safety margin. There were zero reads and
zero offers in every such case, even with the test library mapped.
The profile checks ran against a private cache and removed it.

On the GTX the single additional 60 Hz miss was a manual 16-cell
junction re-entry. Service took 16.745 ms, with 12.152 ms of CPU
work and 4.594 ms of fence wait. The packet created 34 transfers
and uploaded 6,115,888 bytes. The observer was off. There was no
60 Hz miss in either 40,960-frame process. Sharing raised resident
memory by about 6.6 MiB at the median and kept the median local
device reading unchanged. Late GPU p95 increased from 2.864 to
4.233 ms within the sharing process while service p99 fell from
8.490 to 7.936 ms. These intervals overlap in the graphics pipeline.
The difference needs more evidence before attributing it to a
particular stage or to the observer.

On the RX all four manual compact re-entries exceeded 16.67 ms.
Service ranged from 22.752 to 24.827 ms. The following two junction
frames took only 1.042 and 1.102 ms of service, but both finished
late as well. All six misses were in these manual cases with
observation off.

The short RX controls with authored LOD disabled are a separate
warning. Sharing plus calibration missed 123 of 16,384 slots at
120 Hz against 41 for fixed. The difference was at junctions
(33 and 56 against four and two). Of the 123, 76 preceded the
first observation and 28 were under forced denial. Seven involved
a read. The largest timed observer interval on a miss was 2.2 µs.
The earlier P10 idle-window junction controls went the other way
(zero and one against seven and four). Two repeats under each
condition cannot resolve that spread. Keep this limitation visible
when choosing settings for an authored scene.

Both longer RX runs met 60 Hz. The median local device reading
was unchanged. Within the sharing process, median resident memory
increased by 3.0 MiB between early and late windows. Fixed increased
by 2.6 MiB. Sharing service p99 rose from 4.876 to 5.908 ms while
no late slot occurred in either window. These runs cover about
5.7 minutes each. They cannot establish a long-term memory bound.

### Functional and sanitizer checks

The Windows release was built on a separate worker at `8fcff1de1`.
All 44 changed implementation, configuration and test inputs in the
calibration overlay matched the committed tree. The four kits had
the same executable (SHA-256
`9c4907d9cbb6fccb3bb5136ed515e5b1470334613365947cfcd3f435238fa14f`).
The other 34 common files, including SDL and shaders, matched P10.
Only the optional library varied. See `P12Identity.log`.

All 28 selected Windows tests, both shadow tests and five repetitions
each of the mesh staging and mixed LOD Vulkan tests passed. The Engine
exercised an absent library, an older API, the ordinary release and
the local test sink. The admission change was also checked separately
in `CalLimit.log`. It passed all three targeted tests.

The Clang 19 Linux checks covered the offline controller, unsupported
monitor shutdown and incompatible telemetry with AddressSanitizer,
LeakSanitizer and UBSan. The first wrapper treated the
deliberate incompatible-library diagnostic on stderr as a PowerShell
error. The same script with both streams captured inside the remote
container passed. See `CalP12Portable.log` and `CalP12PortableB.log`.
No test or sanitizer check was removed.

The Windows address sanitizer policy test also passed. Invalid settings,
headless or editor-host combinations and conflicting reset options were
rejected. Two resets touched only the temporary profile. In a separate
optimized policy loop on the worker, 4,000 batches of 256 calls per case
had zero counted heap allocations. The p99 batch mean per call was
6.25 ns with the policy disabled, 7.81 ns under queue pressure, 9.38 ns
on a missed frame or inadequate margin, 10.16 ns with unknown capacity
and 11.33 ns under healthy conditions. The four denial controls never
armed or read a sample. This loop excludes the worker, renderer, clock
reads around individual frames and the operating system. See
`CalP12Gate.log` and `GateCosts12.csv`.

## How to repeat the checks

Start with the [hardware procedure](GridCalibration.md#reproducing-the-comparison).
Use an isolated output directory per process. Run the six modes with
the same 3,840 × 2,160 scene, 64 × 64 board and eight-layer volume.
The brush changes 128 cells every eighth frame. The reference uses the earlier P10 pinned build. The candidate cases share a binary.
Use the two standard plans for each mode in alternating rounds. Plan
A starts with mixed edits. Plan B starts at the junction. Preserve
every completed process, even with zero reads. Keep pressure overrides
veto-only. The standard runner still requires its normal idle window.

| Round | Plan | Order |
| ---: | --- | --- |
| 1 | A | Fixed, Pin, Reference, Local, Share, Present |
| 2 | B | Pin, Local, Fixed, Present, Reference, Share |
| 3 | A | Reference, Fixed, Share, Pin, Present, Local |
| 4 | B | Local, Present, Pin, Share, Fixed, Reference |
| 5 | A | Share, Reference, Present, Fixed, Local, Pin |
| 6 | B | Present, Share, Local, Reference, Pin, Fixed |
| 7 | A | Pin, Share, Local, Reference, Fixed, Present |
| 8 | B | Present, Fixed, Reference, Local, Share, Pin |

Use the [public runner](../../tests/blockgrid/hardware/RunHardware.py)
and [analysis](../../tests/blockgrid/hardware/AnalyzeHardware.py).
Inspect both the pressure decision and the following frame when
reviewing a late position. Slot end includes start delay. Require
unchanged edits, raster, draw and transfer signatures for work-matched
pairs. In particular, 18 draws, ten new meshes and nine new transfers
at the planned re-entry identify the canonical page layout here.

The local GridCalibration evidence directory contains both hosts'
`P12Confirm`, `P12Extra` and `P12Consent` archives with the host
prefixes GT and RX. Each contains the measured runs and checksums.
The interactive `GridP12Measured.html` covers the primary comparison.
`AccountSlots.py`, `ConfirmDisclosure.py`, `ReviewRelease.py`,
`ConditionLog.py` and the paired tables preserve the finer attribution.
No trace, executable, machine identifier or sampled metric is an
input to a normal Engine session.
