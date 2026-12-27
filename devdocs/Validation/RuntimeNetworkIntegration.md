---
status: implemented
evidence: branch-local
owner: runtime and networking
production_commit: 0a757c3d1cdf8f3d8c33d492ac7f1328941551a6
source_base: 516bcad13c34a3f14db32d4efd5ac5b5423325fc
---

# Runtime and network integration

This record covers the local `integration/runtime-network` candidate.
The [Instance comparison](InstanceDecoupling.md) and
[networking qualification](../FutureArchitecture/NetworkingAndSecurity.md#networking-decoupling-qualification-record)
describe their earlier standalone builds. The
[performance roadmap](../FutureArchitecture/PerformanceRoadmap.md) tracks
the remaining work. Public multiplayer Player distribution stays gated.

## Decision

**Advance the retained candidate to protected review.** Keep both
refactors and the [property publication adjustment](#stabilizing-property-publication).
The local checks cover the combined source. A merge still depends on
normal review and CI against its actual target. This pass did not change
main or publish a branch.

The [combined tests](#correctness-and-registration) exercise a single
#42 movement path, rollback, ordered callback reentry and release of
the last DataModel owner. Earlier registrations remain in place.
The following Windows results compare main with the final production code.

| Measure | Main | Retained | Scope |
| --- | ---: | ---: | --- |
| Recursive name lookup, median | 3,218 ns | 296 ns | [Long name](#stabilizing-property-publication) |
| Native Name write and read, median | 407 ns | 409 ns | Paired difference +0.37%, initially +7.3% |
| 10,000 setters and physics drain, mean | 19.94 ms | 20.52 ms | Drain accounts for 0.40 ms of the increase |
| One real Name change, median | 80.29 ms | 25.68 ms | [8,193 identities](#stabilizing-property-publication) |
| Projection per edit, median process mean | 1.056 ms | 0.643 ms | [Four identical views](#structural-and-grid-work) |
| Shared Character callback p99 | 84.24 ms | 31.29 ms | [60 Hz with bulk](#motion-during-edits), 708 more framing bytes |
| Shared Character callback p99 | 95.50 ms | 96.75 ms | Accelerated, 3 ms sleep plus work |
| Longest deadline interval | 68.85 ms | 83.69 ms | [40 clients in one process](#serial-tail-on-the-retained-build) |

The native write comparison includes a rebuilt control that explains part
of the initial shift. A peer outside the edit audience saw a higher
simulated tail under backpressure. Sixteen inputs hit admission limits
during natural deadline recovery on the retained build, zero on main.
Skipping three polls reproduced the limit on **both** builds.

Prioritize the [full-world preflight](../FutureArchitecture/Performance/Network.md#n1-localize-incremental-replica-validation).
One real edit still took 25.68 ms at the median for 8,193 objects. In
parallel, measure [fresh input after stalled service](../FutureArchitecture/Performance/Network.md#n3-protect-gameplay-service-under-mixed-traffic)
with independent clocks. Keep the current admission bounds during that
investigation. Measure [physics drain](../FutureArchitecture/Performance/Runtime.md#r1-reduce-ordinary-mutation-and-publication-cost)
through physical draw before treating the headless result as a frame win.
Accelerated shared traffic, WAN behavior and physical presentation remain
outside the 60 Hz result.

## What changed

The candidate starts from `516bcad13` (main after #42). Both source branches
start at `d402e06b0`. The first local merge `02e6567d5` adds Instance
`8160ae3f4`. The second, `98287bd32`, adds networking `ec6cd007b`. The
latter includes `40132bd53`, a port of `37ff62945` from #42. Comparing the
zero-context patches gave the same added and removed lines in nine files
(stable patch ID `f0aa32e85683e46889d2c28bc302e2fed34fb94e`). The merge
retains one implementation of the receipt and replacement checks. The issue
register needed manual reconciliation. Each of the other 3,585 paths in
the merge matched its expected input blob or submodule entry.

| Compared with main | Production | Test sources and scripts | Test registration |
| --- | ---: | ---: | ---: |
| Instance alone | 1,953 → 2,408 | 340 → 1,376 | 326 → 339 |
| Networking alone | 15,490 → 16,218 | 18,690 → 20,903 | 119 → 121 |
| Both at `98287bd32` | 17,443 → 18,626 | 19,030 → 22,279 | 445 → 460 |
| With integration tests at `abc37992c` | 17,443 → 18,626 | 19,030 → 22,362 | 445 → 460 |
| Stabilized at `0a757c3d1` | 17,443 → 18,632 | 19,030 → 22,385 | 445 → 460 |

Counts cover complete files changed in each comparison, including new
files at zero and excluding documentation. The 41 production files are
two disjoint sets of 16 and 25 under `src` and `include`. `Instance.cpp`
fell from 1,887 to 124 lines, `GameSession.cpp` from 4,711 to 4,056 and
`ReplicaApplier.cpp` from 645 to 488. Most of that code moved. The net
increase is 1,183 production lines before stabilization and 1,189 after.

Three targeted tests exercise the intersection.

- `df696b8a7` adds `--service-ordinary-gns` to the
  [grid session fixture](../../tests/blockgrid/BlockGridSessionTests.cpp)
  (791 → 803 lines). Keep the 60 Hz clock, slow reader, focus change and
  reconnect. Omit dense edits in both windows. Check actual motion, less
  than one fragment of literal traffic and a fresh edit after rejoin.
- `abc37992c` adds `TestReplicaAttributeRecovery` to
  [replication tests](../../tests/ReplicationTests.cpp) (1,759 → 1,830).
  A bad intermediate setter after an attribute write must reach live
  application, restore the accepted state, cancel the queued signal and
  preserve the source mapping and next sequence. The retry fires once.
  A nested incremental is refused during synchronous dispatch. A deferred
  observer can apply the next sequence on the same receiver after commit.
- `0a757c3d1` adds `ReleaseOwnerInPropertySignal` to
  [Instance tests](../../tests/InstanceTests.cpp) (746 → 769). The first
  Name callback checks the journal entry and revision, releases the last
  owner and renames the detached child. The test checks that publication
  kept no extra reference through dispatch.

### Compatibility and ownership

- The DataModel retains authoritative mutation. Publication stays
  synchronous. Each replicated write uses its own scope. Destruction can
  disconnect an observer while its current dispatch still owns the signal.
- The session owns teardown. The [structural pass](../../src/network/SessionStructural.inl)
  is local to a step. Acceptance commits byte reservations and membership.
  Already accepted bytes remain charged even on a later peer failure.
  Preparing a frame grants no permission to address a Remote.
- [Direct frames](../../src/network/ReplicaApplier.cpp) retain validation.
  The decoder can hand off an owned, validated frame. Reliable order,
  authority, per-peer installation and retry remain separate from
  immutable preparation. The new input observation did not justify
  increasing either the receive or admission cap.
- Rebuild native dependents together. [Statistics](../../include/gargantuan/network/Statistics.hpp)
  adds an optional send-rate estimate and the
  [applier](../../include/gargantuan/network/ReplicaApplier.hpp) has new
  private state. A missing rate estimate remains supported. The value
  cannot grant bandwidth. The integration leaves Luau declarations,
  persistent schema, wire versions, thread ownership and distribution
  policy unchanged.

## Correctness and registration

On Windows Release, `abc37992c` passed 108 selected CTests in 199.99 s
and 16 additional invocations. The original 17-case main selection also
passed. See [case names and durations](RuntimeNetworkChecks.csv).
The first 108-case attempt passed 103 and failed the GUI and four Reactive
cases because the staging manifest omitted `docs/examples`. All 21 files
were identical across the inputs. After staging and verifying those files,
the same binaries passed the complete selection. Include the examples in
future source snapshots.

The final code at `0a757c3d1` passed the same 108 cases in 200.22 s,
one more [physics readback case](../../tests/Runtime6ReadbackFaultTests.cpp)
and the 16 direct scenarios. There were no skips. The fault case located
a failed index rebuild at allocation site 2 on Windows. Accepted motion
survived and the index returned at the next safe point. At the two
earlier injection sites exceptions escaped the step and the fixture
caught them. The test proves targeted fallback, with no general guarantee
of allocation failure recovery.

Windows discovery increased from 319 to 321 cases. Only
`gargantuan_instance` and `gargantuan_blockgrid_service` were new.
CTest JSON matched the previous order, arguments and properties for
all existing cases. Comparing all generated invocations also covered
command paths missing from discovery for unbuilt executables. Discovery
was identical again after restoring the combined source. The diagnostic
overlay generator found its insertion sites both in the old Instance
file and across the three affected units in this build.

The additional Windows runs used `gargantuan_game_session_tests` with
`--byte-admission`, `--late-handoff`, `--remote-retirement`,
`--relevance-materialization`, `--character-retirement` and
`--replica-graph`. The real session transport test ran `--reliable-profile`
both with and without `--pooled`. The grid session test ran `--projection`
and `--service-` with each suffix `gns`, `trace-gns`, `ordinary-gns`,
`paced-gns`, `drain-gns`, `steady-gns` and `headroom-gns`. The pooled
profile deliberately disconnects the client. The Windows run charged
8,714 bytes and retired all 8,714 with
zero outstanding bytes or active grants. The Character retirement case
revoked the old binding and destroyed the old Character.

The guarded [Instance test](../../tests/InstanceTests.cpp) deliberately
supplies a fallback owner if the last external handle would disappear
during attribute dispatch. M and N needed it and reported failure.
I and C passed without it. The fixed signal stays alive through dispatch
without delaying receiver retirement. The guard avoids dereferencing a
released signal on older builds. The stock main suite predates this case.

### Linux sanitizers

The exact final source passed 96 primary cases in 102.40 s and four
more in 1.50 s. The four exercise packet tails, four-grant safety,
mixed traffic and readback failure. All 16 direct scenarios also
passed. Neither platform skipped a selected case. Times here and above
are CTest wall times. There were no AddressSanitizer, LeakSanitizer or
UndefinedBehaviorSanitizer diagnostics. Clang issued warnings in
unchanged files. The four-grant safety case establishes no wall-clock
service guarantee.

On Linux, the targeted readback fallback ran at allocation site 1.
The preceding exception escaped to the fixture. Paired receipts and
controller continuity matched Windows. The pooled disconnect test
retired all 8,714 charged bytes. In the seven direct grid service
modes stderr went to the enclosing shell log. The first offline tally
looked only at per-mode stdout. Matching each exact gate line in both
logs accounted for one expected rejected submission for the stopped
peer per mode. No binaries or gates changed.

The separate edge-case branch at `75c9d1251` recorded a plan and creator
references. It provided no committed results to incorporate. The
readback fault case above is the existing repository test.

## Instance and ordinary writes

These are the four original inputs before the follow-up experiment. The
letters M, I, N, C denote main, Instance only, networking only and combined.
The [operation fixture](../../tests/InstanceBenchmark.cpp) checks completed
work and signal delivery. Each value is the median of process medians,
in ns per operation. There are five measured batches after a warm-up and
16 matched blocks including one repeat of the original eight.

| Operation | M | I | N | C |
| --- | ---: | ---: | ---: | ---: |
| Direct child by name | 8.34 | 8.16 | 8.59 | 8.37 |
| Long recursive name | 3,235 | 299 | 3,200 | 296 |
| Missing name | 614 | 255 | 667 | 255 |
| Exact class | 8,415 | 4,299 | 8,502 | 4,328 |
| All descendants | 1,355 | 1,125 | 1,362 | 1,093 |
| Published ID | 10.08 | 8.61 | 9.89 | 8.82 |
| Native Name write and read | 409 | 404 | 415 | 438 |
| Observed wire Name | 837 | 745 | 831 | 774 |
| Equal attribute among 16 | 1,454 | 859 | 1,472 | 881 |
| Absent deletion among 16 | 651 | 74 | 656 | 77 |
| Changed attribute | 14,235 | 13,815 | 14,456 | 13,905 |
| Changed attribute with observer | 14,315 | 13,834 | 14,647 | 14,016 |
| Reparent eight | 1,916 | 1,679 | 1,858 | 1,668 |
| Adopt and destroy eight | 25,723 | 24,739 | 25,929 | 24,700 |
| Clone eight | 115,849 | 115,163 | 117,493 | 115,860 |

C improved recursive search, observed wire writes, changed attributes and
reparenting over M in all 16 comparisons. Clone was effectively tied.
Unobserved native Name writes cost more in all 16 blocks (median paired
change +7.3%). The I-only path did not show that pattern. The result
applies to these linked executables. It does not identify the cost of
a particular function call.

The separate allocation probe ran four blocks. Per 8,000 recursive searches
C made 8,000 counted C++ allocations versus 792,000 in M. For 12,000
absent deletions the count went from 204,000 to zero. For 20,000 native
Name writes the first batch in every build requested 4,204,224 bytes
across 32,764 calls. The other four requested 4,000,000 bytes across
20,000 calls each.

### Runtime consumers

Times below are arithmetic means in ms per frame, including the first
frame. The 12-frame Luau workload checks every journal delta and the
immediate values and order at both listeners. Each physics case uses
10,000 bodies, checks the requested number of changes, drains the dirty
set and verifies backend transforms. The dense 120-frame loop changed
and projected 10,000 objects every frame.

| Work per frame | Blocks | M | I | N | C |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 Luau writes, no listeners | 4 | 1.243 | 1.183 | 1.289 | 1.163 |
| 1,000 Luau writes, two listeners | 8 | 2.566 | 2.401 | 2.661 | 2.439 |
| 10,000 Luau writes, no listeners | 4 | 19.094 | 17.944 | 19.307 | 18.528 |
| 10,000 Luau writes, two listeners | 4 | 41.264 | 39.651 | 41.680 | 40.687 |
| 500 native setters + physics drain | 12 | 0.679 | 0.680 | 0.662 | 0.693 |
| 10,000 native setters + physics drain | 8 | 20.051 | 20.408 | 20.717 | 20.516 |
| Dense dirty accumulation | 4 | 14.665 | 14.427 | 14.422 | 14.467 |
| Dense publication | 4 | 6.475 | 6.522 | 6.507 | 6.600 |
| Dense projection | 4 | 1.442 | 1.477 | 1.491 | 1.478 |
| Dense through headless completion | 4 | 22.682 | 22.568 | 22.515 | 22.629 |

The 500-change setter took 0.456 → 0.469 ms. The initial four blocks
had a +6.5% median paired shift in the per-run setter median. The
eight-block repeat measured +3.6%. The dense physics result also varied,
with setter plus drain medians moving −1.9% in the first four blocks and
+4.8% in the second four. Keep both series. For the headless end-to-end
measurement, pooled p99 rose 26.72 → 27.51 ms. With two listeners p99
rose 3.65 → 3.79 ms at 1,000 and 46.67 → 48.63 ms at 10,000.
These results support specific lookup and write improvements, with
remaining setter and frame-tail costs.

## Replica apply

M is current main at the recorded pin, I is Instance only, N is networking
only and C is both. The [replication benchmark](../../tests/ReplicationBenchmark.cpp)
measures one complete application. All values below are pooled medians in
milliseconds. Each changed-Name series has 40 values per build, each
Transparency series 80, and each first reparent or removal four.

| Work | M | I | N | C |
| --- | ---: | ---: | ---: | ---: |
| One Name, 65 objects | 0.168 | 0.163 | 0.136 | 0.137 |
| One Name, 513 | 1.731 | 1.704 | 1.281 | 1.310 |
| One Name, 2,049 | 9.665 | 9.458 | 5.401 | 5.339 |
| One Name, 8,193 | 80.239 | 79.508 | 26.713 | 25.723 |
| Repeat same Name, 8,193 | 2.317 | 2.315 | 0.0016 | 0.0015 |
| 512 repeated Name operations, 8,193 | 2.550 | 2.494 | 0.260 | 0.241 |
| First reparent, 8,193 | 79.995 | 78.316 | 29.258 | 29.497 |
| Remove 32 siblings, 8,193 | 82.183 | 82.987 | 30.281 | 30.473 |
| Remove one, direct frame, 8,193 | 80.523 | 78.986 | 29.812 | 30.615 |
| One Transparency, 1,025 | 14.614 | 14.248 | 9.722 | 9.640 |
| 128 Transparencies, 1,025 | 14.323 | 14.111 | 10.040 | 9.798 |

The single removal uses `--incremental-scaling` and direct native frames.
The other rows include byte decoding. The first reparent and removals
still copy a full candidate. C cost 0.24, 0.19 and 0.80 ms more than N
respectively at the medians. Single removal still scans 8,193 receiver
entries. For 32 removals the visits fell from 261,680 to 8,193, with
8,161 identities remaining in preflight. Keep these cases separate.

For one real Name change at 8,193 identities, copying fell from 8,193
objects to one property map. The first index build still visits 8,193.
Subsequent edits on a stable layout reuse it. Exact repeats avoid
preflight and preserve ordered live setters. For 128 distinct Part edits,
C copied 128 maps. The temporary edit vector still scales with world size.

| One real Name, 8,193 | M | C |
| --- | ---: | ---: |
| Copy | 1.347 | 0.004 |
| Full preflight | 68.472 | 20.292 |
| Within preflight, validation | 1.506 | 1.689 |
| Within preflight, construction | 11.650 | 10.548 |
| Within preflight, parenting | 54.607 | 7.443 |
| Release | 7.926 | 5.260 |
| Live apply | 0.0049 | 0.0037 |

The largest change is in parenting, consistent with reserving sibling
storage. Validation alone grew slightly. Subphases overlap their parent
and medians need not add up. **A real change still preflights every
identity.** At 8,193, even median total apply exceeded a 16.67 ms frame.
At 1,025 with one changed Transparency, 9.162 ms of 9.640 was preflight.
The next decision should use real setter and reference dependencies and
compare against full validation, including rollback and notification order.

## Structural callbacks and grid service

[Replica graph](../../tests/GameSessionTests.cpp) uses six 120-step phases
in each of eight fresh processes per build. Each saw 129 paired callbacks,
313 handled Character messages and zero stale states. Authoritative
displacement was 31.47 for movement and 32 in the mixed phase. The
callback interval starts on GRPL entry and ends on the following GCHR
state callback in that same client poll. It excludes transport time.

| M → C, milliseconds | p50 | p99 | Maximum |
| --- | ---: | ---: | ---: |
| Steady advance | 0.0297 → 0.0170 | 0.0495 → 0.0338 | 0.0674 → 0.1073 |
| Property callback | 0.673 → 0.552 | 0.981 → 0.625 | 1.185 → 0.723 |
| Bulk advance | 1.235 → 1.091 | 1.333 → 1.185 | 1.695 → 1.391 |
| Bulk callback | 0.884 → 0.756 | 0.967 → 0.833 | 1.206 → 1.057 |
| Mixed advance | 1.237 → 1.085 | 1.350 → 1.284 | 1.987 → 1.511 |
| Mixed callback | 0.876 → 0.747 | 0.943 → 0.919 | 1.043 → 1.074 |

The steady maximum increased, as did the mixed callback maximum.
At mixed p99 C also cost 0.072 ms more than N. All builds averaged
3,648 structural bytes per mixed step with no journal lag or encode
retry. Mean counted allocations in that step fell from 9,939 to 8,821
and requested bytes from 1,524,058 to 1,268,303. The steady phase went
from 165 to 30 allocations and 128 to zero Remote graph visits per step.

The [projection workload](../../tests/blockgrid/ProjectionWorkload.inl)
measures server work over ten steps per edit, with 24 measured edits per
process after two warm-ups. Median process mean milliseconds across eight
blocks follow. The same code checks channel privacy, exact coverage,
convergence, marker isolation, disconnect during an offer and replacement.

| View | M | I | N | C |
| --- | ---: | ---: | ---: | ---: |
| One observer | 0.341 | 0.352 | 0.351 | 0.344 |
| Four identical | 1.068 | 1.077 | 0.651 | 0.646 |
| Four distinct | 1.095 | 1.093 | 1.113 | 1.099 |

In the identical case, first-step p99 fell from 0.822 to 0.457 ms.
Small changes with one or distinct views give no general speedup claim.
[Regional stream tests](../../tests/blockgrid/BlockGridStreamTests.cpp)
exercise invalidation, bounded retention, retirement and grant changes.
A rejected submission preserved the pending literal byte for byte on
retry. The [controller stream](../../tests/blockgrid/ControllerGridStream.inl)
reported two initial fragments, nine secondary offers, 75 continuous
ticks and zero camera cancellations. An unrelated edit left the actor
receipt valid before grid service. A changed collider invalidated it
immediately. [Paired receipts](../../tests/blockgrid/PairedGridStream.inl)
covered both acknowledgements, a withheld participant and denial of a
half-installed pair.

The [spatial transfer test](../../tests/SpatialSessionTransferTests.cpp)
goes beyond receipt counters. In its fixed-latency simulated arm,
changing collision inside the receipt but clear of the sweep rejected
the first motion without displacement. After each of two edits, the
requested translation succeeded within five exchanges and the client
saw the replacement material. The GNS transfer case runs separately
without that five-exchange assertion.

In the blocked simulation the slow peer refused four consecutive sends.
Its reliable backlog reached 25,375 bytes, then drained across two steps
under the 24,576-byte and 16-message per-step allowance. Peak admission
was 16,854 bytes and three messages. Both endpoints saw all expected
edits. The unaffected Character callback p99 was 3.536 → 3.708 ms, and
the shared phase 1.967 → 1.998 ms. These are elapsed test-process times
with simulated network time advanced explicitly.

## Ordinary motion and shared bulk traffic

The [session fixture](../../tests/blockgrid/BlockGridSessionTests.cpp)
runs 32 warm-up samples then two 96-step windows. The slow peer polls
every fourth step in both windows. The mover is outside the edit audience
in the first and inside in the second. The no-edit control keeps the
clock and focus changes. Each process disconnects the slow peer, checks
that its retained grid lost the field, joins a new peer and verifies a
fresh edit. The [trace](../../tests/blockgrid/BlockGridServiceTrace.hpp)
starts at transport acceptance and ends at Character callback entry.
Times are pooled GNS loopback p99 in milliseconds. Eight blocks per row,
except four with headroom.

| Workload | M | I | N | C |
| --- | ---: | ---: | ---: | ---: |
| 60 Hz, no edits, first window | 18.60 | 18.04 | 18.08 | 18.52 |
| 60 Hz, no edits, second window | 18.19 | 18.17 | 18.16 | 17.70 |
| 60 Hz, outside audience | 20.86 | 20.04 | 20.50 | 20.98 |
| 60 Hz, shared connection | 83.87 | 84.36 | 33.19 | 33.15 |
| Traced 60 Hz, shared | 84.30 | 83.75 | 32.99 | 32.80 |
| Accelerated, outside audience | 11.62 | 11.56 | 11.49 | 11.51 |
| Accelerated, shared | 96.12 | 96.18 | 96.79 | 96.08 |
| Accelerated with headroom, shared | 12.21 | 11.84 | 13.06 | 11.68 |

### Delivery and movement

Neither M nor C missed a cumulative target before waiting or finished the
body past the next target in the three paced modes. In the no-edit second
window, body p99 rose 0.472 → 0.545 ms. The presentation gap p99 stayed
near 68 ms. Presentation gaps measure intervals between observed changes,
including normal state cadence. There is no GPU or monitor here.

In the untraced 60 Hz shared phase M → C, authoritative command acceptances
were 1,487 → 1,489 and Character states delivered 255 → 253. Each accepted
state reached its callback. The interval between callbacks peaked at
118.42 → 67.95 ms. The p99 gaps between observed changes were 33.86 →
33.74 ms on the server, 121.43 → 70.76 ms on the replica and 111.41 →
83.32 ms in presentation. Longest runs without a change were 1 → 1,
7 → 3 and 6 → 4 steps respectively. The body p99 was 6.272 → 6.269 ms.

Each peer observed all 24 shared edits per build. The mover's edit median
was 133.93 → 134.63 ms, p95 146.21 → 149.08 and maximum 148.91 → 165.16.
The slow reader's median was 133.85 → 133.41 ms. Including convergence,
the shared window took 1,728.14 → 1,727.87 ms at the median. The mover's
102,403 median literal bytes traveled at 57.87 → 57.88 KiB/s. Median
framing grew from 3,022 to 3,730 bytes. This includes drain traffic,
which can use full fragments. During sampled steps the largest per-peer
submission total was 16,551 → 4,972 bytes. The fresh peer's median time
to see the rejoin edit was 107.29 → 107.10 ms.

### Backlog and adverse conditions

In the traced 60 Hz arm the native rate was 262,144 B/s. Pending reliable
bytes at p99 fell from 20,064 to 4,753. The p99 interval to estimated
native receive fell from 78.79 to 17.60 ms. That estimate includes sender
queueing and transfer. The p99 time resident before observation rose from
13.82 to 15.15 ms. The p99 from observation to callback was 0.349 →
0.352 ms. These percentiles come from different messages. Every one of
64 further changes arrived at both peers before the next was offered.
Median literal throughput for the mover was 180.89 → 180.85 KiB/s,
with 16 → 48 fragments and 3,656 → 5,544 framing bytes.

At 3 ms sleep plus work, M and C both showed 22 of 24 edits to the mover
and 24 to the slow peer. Intermediate views can be superseded. The slowest
observed edit took 217.12 → 299.75 ms, the longest callback interval
112.05 → 113.25 ms and the maximum delay remained 23 steps. The median
window through convergence was 464.69 → 468.89 ms. The maximum was
602.48 → 599.25 ms. Headroom allowed both peers to see 12 of 12 mixed
edits and 32 of 32 subsequent changes in each build.

Across the sampled workloads the 24,576-byte and 16-message per-peer
limits held. There were no stale Character states. The transport wrapper
attributes expected rejected sends during teardown to stopping peers
and requires counts to match the log. The accelerated tail remains open.
These tests do not assign a cause to a particular game's stall.

## Serial 40-client control

One server and 40 headless clients step sequentially in
[one process](../../tests/GameSessionTests.cpp). Each uses a possessed
body. Spatial streaming is off. The workload measures a different path
from Character callbacks under grid traffic. These numbers cannot be
extrapolated to 40 independent machines, a rendered game or a WAN.

Each process ran 180 warm-up and 3,000 measured steps. Simulation ran
eight blocks and advanced its network by 17 ms per step. GNS loopback
ran four blocks per mode. Deadline adds 16,667 µs to a cumulative target.
Relative sleeps 16 ms after work. Median measured time was 50.01 → 50.00 s
and 59.59 → 59.35 s respectively. The latter is slower than 60 Hz.

| M → C in ms | Median | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: |
| Simulation Engine | 0.211 → 0.204 | 0.241 → 0.232 | 0.367 → 0.347 | 0.540 → 0.619 |
| Simulation GameSession | 0.317 → 0.309 | 0.544 → 0.532 | 0.603 → 0.578 | 5.215 → 4.810 |
| Simulation serial work | 1.927 → 1.863 | 2.369 → 2.266 | 3.525 → 3.330 | 59.208 → 53.235 |
| Deadline Engine | 0.296 → 0.288 | 0.429 → 0.440 | 0.575 → 0.573 | 0.753 → 0.751 |
| Deadline GameSession | 0.469 → 0.464 | 0.823 → 0.819 | 1.182 → 1.141 | 8.941 → 5.222 |
| Deadline serial work | 2.855 → 2.780 | 4.853 → 5.017 | 6.606 → 6.639 | 64.797 → 56.465 |
| Deadline input to consumption | 15.814 → 15.653 | 17.253 → 17.220 | 17.640 → 17.656 | 18.269 → 18.202 |
| Deadline pose to application | 17.129 → 17.113 | 18.852 → 18.932 | 20.003 → 19.963 | 23.055 → 21.329 |
| Deadline interval | 16.556 → 16.609 | 18.453 → 18.510 | 20.228 → 20.089 | 70.009 → 65.819 |
| Relative Engine | 0.297 → 0.289 | 0.428 → 0.423 | 0.583 → 0.577 | 0.832 → 1.479 |
| Relative GameSession | 0.464 → 0.455 | 0.823 → 0.793 | 1.119 → 1.081 | 5.576 → 6.083 |
| Relative serial work | 2.898 → 2.812 | 4.854 → 4.770 | 6.729 → 6.517 | 59.616 → 66.038 |
| Relative input to consumption | 18.866 → 18.804 | 20.130 → 20.028 | 21.421 → 21.564 | 23.340 → 23.627 |
| Relative pose to application | 20.210 → 20.123 | 22.260 → 21.638 | 23.856 → 23.674 | 25.046 → 24.989 |
| Relative interval | 19.678 → 19.584 | 21.679 → 21.552 | 23.534 → 23.333 | 76.750 → 82.183 |

Pooled percentiles include outliers. Serial work sums the measured
pump, poll, Engine and session phases across the host, excluding waits.
Intervals exclude the first step. Simulation GameSession p99 fell in
eight of eight matched comparisons. With GNS, it fell in two of four
deadline comparisons and three of four relative comparisons. The deadline
pose p99 improved in only one pair, despite the pooled decrease.

The [scaling fixture](../../tests/GameplayScalingFixture.hpp) samples
internal phases every eighth GNS step. Without those phase samples
GameSession p99 was 1.087 → 1.082 ms and 1.066 → 1.021 ms. Packet times
start at scheduler acceptance. In each GNS mode per build, 15,040 inputs
and 78,752 poses matched at stride 32 with all 40 input endpoints present.
No capture overflow or unmatched sampled endpoints occurred. These samples
miss the full cost of a step with no fresh input.

| Mode | Server allocations per step | Requested bytes per step | Peak working set MiB | Peak commit MiB |
| --- | ---: | ---: | ---: | ---: |
| Simulation | 3,567.0 → 3,446.8 | 185,400 → 180,590 | 146.70 → 147.06 | 158.49 → 158.62 |
| Deadline | 3,459.7 → 3,299.5 | 184,990 → 178,101 | 172.83 → 172.91 | 188.85 → 189.09 |
| Relative | 3,465.2 → 3,305.2 | 185,474 → 178,592 | 172.94 → 172.41 | 189.26 → 188.61 |

Allocation figures are means for counted C++ allocations in the three
server phases. Memory figures are median process peaks including clients,
transport and any sampling buffers.

### Delivery and deadline recovery

Every run produced 120,000 inputs, committed 120,000 motion updates and
accepted 628,660 outbound poses. The maximum consumed input age was one
tick. All endpoints remained connected. No malformed, unauthorized, stale
or expired inputs, protocol rejects, scheduler drops or final scheduler
backlogs were recorded. The simulation and relative runs consumed every
input and applied 628,675 and 628,660 poses respectively. The client and
server counters cover the same wall interval with traffic already in
flight. They need not describe identical packets.

| Four deadline runs | Pre-wait misses | Rate limited | Accepted | Coalesced | Freshly consumed | Poses applied |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| M | 16 | 0 | 480,000 | 480 | 479,520 | 2,514,601 |
| I | 15 | 0 | 480,000 | 480 | 479,520 | 2,514,562 |
| N | 12 | 8 | 479,992 | 465 | 479,527 | 2,514,600 |
| C | 12 | 12 | 479,988 | 475 | 479,513 | 2,514,600 |

All 64 processes reached the slowest GameSession step at measured index
732, the main client structural application at 733 and their longest
interval at 734. In deadline mode the maximum aggregate structural time
fell 58.57 → 50.62 ms across clients. The maximum single-client time rose
2.26 → 2.34 ms. M reached the wait late at indices 734–737 in each run,
C at 734–736. Maximum observed lateness after the wait fell from 49.99
to 40.31 ms. Both went up to three steps without fresh consumption.
In relative mode the worst aggregate rose 54.17 → 59.85 ms, and the
largest individual apply rose 1.61 → 2.42 ms. The deadline comparison
includes different amounts of delivered work. Faster catch-up alone
does not establish a net input improvement.

### Controlled input burst

In the initial four-build comparison the three natural deadline runs with
rate limiting all admitted 128 inputs at measured index 737. To separate queue shape from structural
cost, a diagnostic copy of the common scaling fixture omitted only
`Server.Poll()` at zero-based measured indices 20–21, 50–52 and 80–82.
It left clients, simulation, server steps and waits running. Use 120
measured steps after the same 180 warm-up steps. Keep the two-poll
pause below the limit and repeat the three-poll pause twice.

In each of four M/T pairs per transport the two-poll pause admitted 120
inputs on return, consumed 40 and coalesced 80. For each three-poll
pause, four inputs per peer were queued when polling resumed.

| Per process | First admission | Fresh | Next admission | Fresh | Total limited | Total freshly consumed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Simulation, both builds | 128 | 40 | 72 | 40 | 0 | 4,480 |
| GNS, both builds | 128 | 32 | 64 | 40 | 16 | 4,464 |

The first two pairs of columns describe each return and the next step.
Totals cover the entire process. All 16 runs sent 4,800 inputs, coalesced
320, committed motion 4,800 times and applied 25,600 poses.

[GameSession](../../src/network/GameSession.cpp) takes up to 128 events
per poll. [GNS](../../src/network/GameNetworkingSocketsTransport.cpp)
reads consecutive messages per connection. Main can queue the excess
in the adapter. The candidate stops reading when output slots run out
and resumes from the next peer. In this case the first session poll
served 32 peers. For the eight left over, four queued inputs
and a new one can reach the same server tick. [Admission](../../src/network/GameplayInput.cpp)
allows [four attempts per lease per tick](../../include/gargantuan/network/GameplayInput.hpp).
The fifth exceeds the allowance. This explains eight rate limits per
burst in both builds. Motion commits counted even without fresh input.
The diagnostic establishes a pre-existing limit interaction. It cannot
assign the frequency of bursts to a particular change, guarantee fairness
under other loads or measure a live game's response time. No rate,
authority, queue or wire policy changed in this pass.

## Stabilizing property publication

An attached ordinary property with replication and persistence resolved
its world first to select the journal and again to advance the revision.
[Publication](../../src/classes/InstancePublication.cpp) now reuses the
temporary owner during that synchronous work (136 → 142 lines). It
releases the reference before native invalidation and public signals.
The [runtime contract](../CurrentArchitecture/FoundationRuntime.md#instance-implementation-boundaries)
also covers detached and nonreplicated writes. The change leaves hierarchy
ownership, encoding, suppression and journal order intact.

To separate the code change from rebuilding, the follow-up compared M
and C with a rebuilt C control R and the retained change T. R and T
also have the integrated rollback test and the new ownership test.
They differ only in the publication source. Both passed those tests.
All eight matched blocks favored T over C and R for unobserved Name
writes. Rebuilding alone changed the result, so crediting the entire
M-to-C shift to the duplicated lookup would overstate the evidence.

| Follow-up | M | C | R | T |
| --- | ---: | ---: | ---: | ---: |
| Native Name, ns | 407.0 | 439.7 | 425.4 | 409.2 |
| Observed wire Name, ns | 839.8 | 775.5 | 760.3 | 745.5 |
| Long recursive name, ns | 3,218 | 298 | 293 | 296 |
| 1,000 Luau writes, no listeners, ms | 1.240 | 1.173 | 1.178 | 1.171 |
| 1,000 Luau writes, two listeners, ms | 2.581 | 2.442 | 2.379 | 2.416 |
| 10,000 Luau writes, no listeners, ms | 19.072 | 17.750 | 17.647 | 18.148 |
| 10,000 Luau writes, two listeners, ms | 41.623 | 40.193 | 39.590 | 40.028 |
| 500 setters + physics drain, ms | 0.692 | 0.685 | 0.698 | 0.700 |
| 10,000 setters + physics drain, ms | 19.939 | 20.458 | 20.290 | 20.519 |
| 10,000 dirty through headless completion, ms | 23.321 | 23.181 | 23.324 | 22.889 |

The first three rows use medians of process medians. The rest are means
per frame, with equal weight per process. The paired median Native Name
shift was −7.53% against C, −2.67% against R and +0.37% against M, with
four wins against M. Allocation counts were unchanged. T improved the
headless median against R in all four blocks. Its p99 fell 27.66 → 26.28
ms. All eight 1,000-write Luau blocks with listeners were faster than M
and slower than R. The longest 10,000-write frame with listeners rose
from 48.15 ms in M to 50.80 ms in T. The listener-free 10,000-write
case also cost 0.40 ms more than C.

The 10,000-body physics arm warranted a repeat. Setter plus drain had
a +6.80% paired median against M in the first four blocks and +1.59%
in eight more. Against R the shifts were +3.48% and −0.08%. Across all
12 blocks T was faster than M in three, C in seven and R in five.
The largest time was 26.67 → 28.47 ms from M to T. Of the mean 0.58 ms
difference, 0.40 ms came from drain. Excluding the first frame left mean
drain at 5.70 → 6.12 ms. Both builds showed their two largest mean drains
at zero-based frames 2 and 8. The [safe point](../../src/classes/WorldRoot.cpp)
takes a zero delta here. Every dirty count, backend transform and journal
delta matched. Its implementation and the physics backend were unchanged.
This identifies the phase, with no specific extra operation established.
At 500 changes p99 fell 1.372 → 1.347 ms. The larger workload remains a
cost to track. The main benefits of the retained change were on the
attached Name path and the longer headless loop.

The four-block repeat of the 8,193-object Name change measured 80.29 →
25.68 ms from M to T. T staged one property map with no reindexing,
then spent 20.27 ms preflighting all 8,193 objects. Median construction
was 10.75 ms, parenting 7.32 ms and later release 5.22 ms. Reparent was 78.78 →
28.22 ms and removal of 32 was 81.87 → 30.27 ms. Removal cost 0.62 ms
more than R. Eight blocks at 1,025 objects gave 13.95 → 9.30 ms for
one Transparency and 13.66 → 9.57 ms for 128.

## Final matched controls

These runs compare the same main M with retained production T
(`0a757c3d1`). They are independent of the earlier four-build comparison.
Use the [workload ledger](RuntimeNetworkWorkloads.csv) for the commands,
block counts and per-process peak memory. The review retained every
observation in each eligible block.

### Structural and grid work

The direct-frame repeat at 8,193 identities took 80.16 → 25.73 ms at the
median for one real change. Preflight took 68.26 → 20.22 ms. Removing
one took 80.65 → 29.23 ms. Removal still copied and visited 8,193 entries
and preflighted 8,192. Median process peaks for this series were
96.83 → 92.42 MiB of working set and 91.56 → 87.39 MiB of commit.

The six replica phases again handled 313 Character messages and paired
129 callbacks per process. Displacement, zero stale states and mean
structural bytes matched the earlier run. Mixed allocations averaged
9,939 → 8,821 per step. In the eight-pair projection repeat, the median
process mean for four identical views fell from 1.056 to 0.643 ms. One
view cost 0.338 → 0.342 ms and four distinct views 1.095 → 1.096 ms.

| Local work, ms | p99 M → T | Maximum M → T |
| --- | ---: | ---: |
| Property callback | 1.051 → 0.763 | 1.120 → 0.798 |
| Bulk callback | 1.039 → 0.842 | 1.410 → 1.234 |
| Mixed callback | 1.063 → 0.850 | 1.228 → 0.867 |
| Mixed advance | 1.454 → 1.212 | 1.856 → 1.395 |

With the slow peer blocking four sends, the same 25,375-byte backlog
drained in two steps. Peak admission stayed at 16,854 bytes and three
messages. In simulation the unaffected peer's callback p99 again rose,
3.156 → 3.339 ms (two of eight pairs faster). Shared p99 was
1.876 → 1.873 ms. Treat the increase outside the audience as an open
cost. Its direction differed across the two real loopback tests below.

### Motion during edits

Eight GNS pairs per row except four with headroom. The columns measure
Character state acceptance to callback entry. The outside column also
covers the first window of the ordinary control.

| Workload | Outside p99, ms | Shared p99, ms | Pairs with lower shared p99 |
| --- | ---: | ---: | ---: |
| 60 Hz, no edits | 18.158 → 17.859 | 18.128 → 17.798 | 5/8 |
| 60 Hz, bulk | 20.806 → 20.089 | 84.241 → 31.293 | 8/8 |
| 60 Hz, bulk with tracing | 20.287 → 20.868 | 84.065 → 33.225 | 8/8 |
| Accelerated | 11.091 → 10.454 | 95.499 → 96.746 | 1/8 |
| Accelerated with headroom | 11.989 → 11.886 | 11.632 → 11.683 | 2/4 |

All three paced modes had zero pre-wait misses and body overruns. In the
ordinary control each window delivered 256 states per build and accepted
1,488 commands. Presentation change gaps stayed near 68 ms at p99.
The first window's body p99 rose 0.456 → 0.492 ms.

For untraced shared bulk, M → T delivered 256 → 254 states and accepted
1,489 → 1,488 commands. Every accepted state arrived. Callback latency
was 16.639 → 16.635 ms at p50, 67.098 → 17.881 at p95 and 85.138 → 33.394
at maximum. The longest interval between callbacks fell from 118.76 to
67.97 ms. The longest delivery delay fell from five to three steps.
Body p99 was 6.266 → 6.194 ms. The p99 change gaps were 33.99 → 34.65 ms
on the server, 121.12 → 68.58 on the replica and 111.14 → 78.52 in
presentation. The longest runs without change were 1 → 1, 6 → 3 and
6 → 4 steps.

Both peers observed 24/24 shared edits across the eight runs. Mover
edit latency was 134.39 → 133.74 ms at median, 146.20 → 148.22 at p95
and 148.77 → 148.36 at maximum. The slow reader's median was
134.03 → 133.42 ms. The earlier 165 ms worst edit did not recur here.
Median time through convergence was 1,729.93 → 1,725.77 ms. At 102,403
median literal bytes the mover sustained 57.81 → 57.95 KiB/s. Fragments
rose 11 → 23, adding 708 framing bytes (3,022 → 3,730). The largest
per-peer submission during the sampled steps fell 16,625 → 5,153 bytes,
with a maximum of three messages. The rejoin edit arrived in a median
105.15 → 105.21 ms. Median process peaks were 34.65 → 34.68 MiB working
set and 27.36 → 27.24 MiB commit.

With tracing, p99 pending reliable bytes fell 20,064 → 4,755. Time to
estimated receive fell 78.12 → 17.58 ms at p99. Residence before
observation rose 12.09 → 16.24 ms, and callback dispatch cost
0.338 → 0.329 ms. Both peers received all 64 further changes.
Throughput was 180.94 → 180.82 KiB/s with 16 → 48 fragments per window
and 1,888 more framing bytes per recipient at the median.

At the accelerated rate the maximum delay stayed at 23 steps. The mover
saw 22 → 23 of 24 edits with a maximum of 218.04 → 218.68 ms, the slow
peer all 24. Time through convergence fell 590.40 → 460.80 ms at median
but rose 596.26 → 597.90 ms at maximum. Median mover literal bytes also
changed from 127,294 to 101,806, so that duration comparison cannot
establish faster delivery of equal work. With headroom both peers
observed 12/12 edits and 32/32 further changes. All modes converged,
stayed within 24,576 bytes and 16 messages per peer per sampled step,
and reported no stale Character states. This does not establish the
cause of any stall in PixelGrid.

### Serial tail on the retained build

These 32 additional processes use the [same serial 40-client fixture](#serial-40-client-control).
Each GNS mode again yielded 15,040 matched inputs and 78,752 matched
poses per build. There was no capture overflow or missing sampled
endpoint. The final deadline sample includes one slower structural
frame and two separate runs with rate limits. All three are retained.

| p99 in ms, M → T | Simulation | Deadline | Relative |
| --- | ---: | ---: | ---: |
| Engine | 0.357 → 0.357 | 0.575 → 0.564 | 0.581 → 0.579 |
| GameSession | 0.590 → 0.589 | 1.093 → 1.130 | 1.108 → 1.058 |
| Serial work | 3.377 → 3.496 | 6.577 → 6.598 | 6.633 → 6.595 |
| Input to consumption | — | 17.743 → 17.652 | 21.399 → 21.627 |
| Pose to application | — | 19.877 → 19.652 | 24.187 → 24.229 |
| Step interval | 3.386 → 3.508 | 19.985 → 19.863 | 23.394 → 23.318 |

T had a lower GameSession p99 in one of four deadline pairs and two
of four relative pairs. Removing phase-sampled steps gave 1.034 → 1.049
and 1.050 → 1.005 ms. Maximum interval was 68.85 → 83.69 ms at deadline
and 81.25 → 76.62 ms with relative pacing. The largest relative Engine
step rose 0.751 → 1.476 ms. In deadline mode, counted server allocations
per step averaged 3,460 → 3,300 and requested bytes 184,978 → 178,113.
Median process peak working set was 172.85 → 173.50 MiB and peak commit
189.05 → 188.82 MiB.

| Four deadline runs | Pre-wait misses per run | Rate limited | Accepted | Coalesced | Freshly consumed | Poses applied |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| M | 4, 4, 3, 4 | 0 | 480,000 | 480 | 479,520 | 2,514,601 |
| T | 3, 3, 5, 3 | 16 | 479,984 | 480 | 479,504 | 2,514,560 |

Both builds produced 480,000 inputs, committed motion 480,000 times and
sent 2,514,640 poses. T limited eight inputs in each of runs one and
four. M limited none. The maximum gap without fresh consumption was
three ticks on both builds. The [controlled burst](#controlled-input-burst)
reproduced the same cap interaction on main. These natural runs still
show a difference in delivered work. It needs a follow-up with independently
paced clients before drawing a conclusion about the frequency or impact.

Combining the initial 16 and final eight natural deadline runs shows
a timing pattern. All five runs with rate limits used the networking
changes. Their aggregate structural time was 48.23–49.01 ms. At index
737 they spent 6.13–7.13 ms in the wait before polling and admitted
exactly 128 inputs, with fresh consumption for 32–36 peers. The other
19 runs waited at most 5.56 ms there and admitted at most 120. This
is consistent with earlier catch-up leaving more time for inputs to
arrive together. The fixture measures the wait and admission counts.
It does not record every native arrival or establish a wait threshold.

The slowest session step was again 732, the structural application 733
and the longest interval 734. Aggregate structural times for T were
48.42, 50.22, 64.97 and 48.58 ms. M peaked at 53.87 ms. Worst individual
apply rose 1.60 → 2.38 ms and worst lateness after the wait rose
44.56 → 58.92 ms. Across 12,000 steps per build there were 15 → 14
pre-wait misses. The outlier occurred in a run with no input rate limits.

Simulation and relative pacing consumed all 120,000 inputs per process
and applied 628,675 and 628,660 poses respectively. All modes committed
120,000 motion updates per run. Maximum consumed input age was one tick.
No stale, expired, malformed or unauthorized inputs, protocol rejects,
scheduler drops or outstanding scheduler backlog were observed.

## Reproduction

Use a separate checkout per arm or a verified incremental build. Windows 11
Pro 10.0.26200, Ryzen 9 5900X (12 cores, 24 logical CPUs), 32 GiB, MSVC
14.51.36231 x64, Ninja Release `/O2 /Ob2 /DNDEBUG`. Enable testing, GNS,
local SQLite, renderer and serialization benchmarks. Disable Tracy and the
Glaze prototype. Use the x64-windows vcpkg triplet, the manifest under
`cmake/gns`, a single link slot and five build jobs. Source verification
covered tracked build inputs, 170 generated files and Git submodule pins.
The build used the worker's existing dependency cache. This did not
exercise a clean dependency download.

1. Run the [selected tests](RuntimeNetworkChecks.csv) directly on main
   at `516bcad13`, the integrated source at `abc37992c` and the final
   candidate at `0a757c3d1` without fixture substitutions. An empty cell
   means the case was outside that selection. Times are in seconds.
2. For timing only, use M = `516bcad13`, I = `02e6567d5`, N = `ec6cd007b`
   and C = `df696b8a7`. All four carry #42. C and `abc37992c` have identical
   production and build inputs. Use these files under `tests/` from
   `df696b8a7` in each timing build.

   - `InstanceTests.cpp`, `InstanceBenchmark.cpp` and `ReplicationBenchmark.cpp`
   - `blockgrid/BlockGridSessionTests.cpp`, `blockgrid/BlockGridServiceTrace.hpp`
     and `blockgrid/ProjectionWorkload.inl`
   - `cmake/registration/{FoundationAndPopulation,WindowsRuntime,GameplayNetworking}.cmake`

3. For the tenth common file start with `tests/GameSessionTests.cpp` from
   `516bcad13`. Prepend the includes for `<cstring>` and `<string>` in that
   order. From `df696b8a7` insert the block from the comment starting
   “Primary client only” up to but excluding `TestAcceptedRemoteRetirement`
   just before `TestProtocolBounds`. Insert its `--replica-graph` dispatch
   just before `--generic-possession`. The LF file SHA-256 is
   `64ca604b165665a781e799de8e00acf88c5931aacb6fd5f311cbaf20b0a12e81`.
   This keeps the comparison executable independent of newer test hooks.
4. Use [these arguments](RuntimeNetworkWorkloads.csv). Each row gives
   the number of matched blocks and the builds with measurements.
   Unprefixed and Repeat rows use M I N C. Probe and Review rows use
   M C R T. R is `abc37992c` with `InstanceTests.cpp` from `0a757c3d1`.
   T is `0a757c3d1`. R and T take only the common GameSession file
   from step 3. The other timed sources already match. Use one process
   at a time. For four builds A B C D, use orders A B D C, B C A D,
   C D B A, D A C B. For eight blocks repeat in reverse block order.
   The Final and Burst rows use alternating M T and T M. Burst uses
   the diagnostic fixture described above. The two new lifecycle tests
   are separate from the timing executables.
5. Verify executable hashes. Reject the entire block on competing worker
   activity, host CPU at or above 11.5% including the benchmark, or VM CPU
   at or above 0.25 core. Keep outliers in accepted blocks. Windows memory
   numbers are per-process peak working set and peak commit, in MiB.

Across 54 rows the run retained 1,104 process results in 320 complete
blocks. The initial four builds supplied 156 blocks, Probe and Review
56 and 20, Burst eight and Final 80. Three whole blocks were repeated.
The VM used 0.336 core during Allocation and 0.728 during ProbeGraph.
Host CPU reached 12.18% during Luau1. Only the replacement blocks enter
the tables. There were no competing benchmark jobs in accepted blocks.

Unless specified, medians average the two central samples for even counts.
p95 and p99 use nearest rank. Compare matched runs to assess direction.
Treat tail estimates based on few observations as descriptive. Callback
timestamps measure the path stated in each table. Neither synthetic replay
nor headless projection establishes latency on a physical display.

### Linux build and evidence scope

Build the exact final source with the generated files, pinned submodules,
`docs/examples`, local SQLite and GNS. Use a fresh Ninja tree on Ubuntu
24.04, Clang 19.1.1, GCC 14 standard library, CMake 3.31.10 and
RelWithDebInfo `-O2 -gline-tables-only -DNDEBUG`. Add
`-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all`
to C and C++, link the sanitizer runtimes and keep RTTI.
[Upstream GNS compatibility](../../cmake/GameNetworkingSockets.cmake)
disables function and alignment checks only for that dependency.
Command inspection verified sanitizer flags and the absence of those
exclusions on the sampled Engine and test units.

Use four build jobs, then run CTest serially with the Linux selection
in the [check ledger](RuntimeNetworkChecks.csv), followed by the same
16 supplemental commands. Use `SDL_VIDEODRIVER=dummy`,
`ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and
`UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`. The isolated worker
container had five CPUs, 11 GiB RAM and loopback only. Its image ID was
`sha256:b74eb1a555bcb66e6542878c3319c91118b56664e4f9f705bb22d3515cab5914`.
The input archive contained 28,479 verified files, with SHA-256
`7abe900816a24a618201f3bbb3e5dae23a27e61e762b2ac0a92249da651157a3`.

The local documentation checks covered document integrity and inventory,
API and lifecycle generation, 11 documentation tests, ten CI registration
and report tests and five repository link tests. The 22 changed Markdown
files had no broken links or anchors. The checker retained 49 older
non-current findings. The full hosted matrix, documentation site build,
standalone Luau syntax pass and deployment are outside this result.

Local raw evidence stays outside Git in `build/RuntimeNetwork516b`.
The timing archive `Timing.zip` has SHA-256
`62e744324e38d741c41a3c762f16ba1b8d544caba80175972cee3cadbcc08396`.
The full archive `CombinedEvidence.zip` includes both operating systems,
the input manifests and run logs. Its SHA-256 is
`eaa48d87f3eea21bc41a60f53218c0dc7538b8ea211c802e65bf0e5afb712b56`.
