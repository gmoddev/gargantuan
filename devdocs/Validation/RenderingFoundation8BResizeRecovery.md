# Rendering Foundation 8B resize recovery

The continuation from sealed `39f6d65a2` removes a redundant Play full recovery
after viewport resize. Qualification and the predefined camera confirmation are
complete. Independent review supports closing the specific Foundation 9 blocker
within RX 7900 XT/Vulkan scope; source and delivery integrity are sealed separately.
The previous sealed HOLD
packet remains historical evidence, with no changed receipts or archives.

## Cause and correction

`PlaySession::Resize` already requests a full current-sized publication. The Host
previously consumed that full CPU-only when native recovery was available, then
requested another full regardless. The next source step rebuilt that scene
before the Host could publish the first current image. The two retained native
windows contain distinct full projection IDs 534/535 before, versus full 563
and ordered incremental 564 after. Repeated same-ID Apply fast returns do not
count as additional full rebuilds.

The Host now allows an available recovering native consumer to accept a queued
full at its current dimensions, refreshes readiness after the drain, and asks
for another full only if still needed with none awaiting submission. Both native
admission and final recovery submission reject stale-sized full scenes. Every
ordered semantic CPU delta is still consumed, including while native slots are
busy. Missing-full capacity recovery remains covered by the existing fixture.
The added fixture requires the step following Play resize to be incremental.

Ownership, immutable publication identity, three Play slots, one default Edit
image, fence retirement, explicit capture, generation/session/camera stamps and
pick witnesses retain their existing contracts. No public or wire API changes.
The current architecture description is
[RenderingFoundation7B](../CurrentArchitecture/RenderingFoundation7B.md).

## Matched measurements

The completed 36-run cohort uses six repetitions per arm in a fixed palindrome
order, with identical 213-file prepared input trees for F8/before/after. The
frozen helper retains the original 15-second readiness, two-second observation,
144 cadence and request-to-first-current-mailbox boundary. All runs pass with
zero unmatched images and unchanged source/runtime pins.

| Arm | Resize median ms | Resize range ms | Median of camera P95 ms |
| --- | ---: | ---: | ---: |
| Frozen 7B ordinary | 72.4056 | 60.6453–74.9402 | 37.6723 |
| Frozen 8 ordinary | 88.5429 | 73.3125–125.9459 | 35.5774 |
| Frozen 8 prepared, same useful input | 91.7754 | 63.6875–127.0974 | 38.4431 |
| Retained 8B prepared | 95.2004 | 65.1514–114.0718 | 38.4009 |
| Corrected 8B ordinary | 80.4250 | 66.1652–88.8771 | 37.0050 |
| Corrected 8B prepared | 75.9068 | 63.5370–90.8179 | 42.4740 |

Prepared resize is 19.2936 ms lower descriptively; ranges overlap and placement
strata differ. All three forward pairs favor the fix; all three reverse pairs
favor before. This does not prove an ordering or driver cause. Camera's
contemporaneous median-of-P95 is 4.07315 ms higher. Neither adverse observation
is erased by the older blocked cohort's 101.554 ms resize/43.482 ms camera P95.
One additional fixed six-per-arm confirmation was declared before its results,
using Before/After/After/Before repeated three times. Both cohorts and their
combined descriptive statistics are retained; no source/default tuning.

All 12 confirmation runs pass with zero unmatched images. Prepared resize
medians are 73.57905→64.6944 ms, with all six pairs favoring the correction and
both placement directions improving. Camera median-of-P95 is
40.82175→39.7298 ms, so the initial camera adverse does not repeat in this
confirmation. Combining both cohorts gives twelve prepared observations per
runtime: resize 82.4976→69.7345 ms and camera median-of-P95
39.05→40.31675 ms. The combined camera adverse is 1.26675 ms, not a claimed
camera improvement. Initial order association and overlapping ranges remain
explicit; this is no universal per-run guarantee. No further timing retuning
or favorable-cohort substitution was performed.

The native trace proves removal of redundant work, not an isolated GPU gain or
an overall trace timing win. Its request delay differs by about 14.8 ms. The
first full native Apply also moves from submission into the initial drain, so
individual submission scopes have different included work. Nested scope totals
are nonadditive. Original end-to-end metric boundaries are unchanged.

## Completed preservation controls

All 52 current-source native commands pass: 14 resource controls and 38 inherited
execution, viewport, publication, shadow, material and lifecycle commands. The
two focused retained ASan controls pass again after exact current source-pin
and executable verification; they do not instrument the changed Host or full
Engine/driver. Native builds are hidden BelowNormal, two jobs, with existing
incremental caches under the user's retained local-worker bypass.

Twelve Gallery Draw runs, three per runtime/policy arm, retain ordinary
median-of-P95 1.6515→1.6562 ms and prepared 1.9040→2.0682 ms. The latter is an
adverse 0.1642 ms observation with overlapping ranges, not a Draw improvement.
The correction does not alter Draw/resource/shader execution. Both ordinary and
prepared matched native Gallery images are RGB-exact. Earlier five-scene and
Industrial Night evidence retains its original scope; it is not a new rerun.

Automatic 14-record prepared package closure and both original and relocated
offline headless startup pass with copied build paths absent. Original project,
package, resource allowances and preparation benefits remain qualified. No
physical VRAM, installed Studio/compositor, visible Player or input-to-display
latency claim is made. Hardware remains RX 7900 XT/Vulkan; secondary SSH timed
out and independent Terrain hardware evidence does not qualify this pairing.

Raw receipts, joined traces and the immutable historical packet remain under
the isolated campaign's `Artifacts/Evidence`. New compact reports and native
comparisons are sealed separately following independent review. No merge, push,
publication, active Terrain/Studio/AI edit or Foundation 9 implementation.
