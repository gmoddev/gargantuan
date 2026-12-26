---
status: planned
authority: non-normative
---

# Replication and network service

[Engine performance roadmap](../PerformanceRoadmap.md) · [Ranking and evidence](../PerformanceRoadmap.md#ranked-work)

The first replay should distinguish four clocks. A server can produce an
update on time while client apply, callback delivery or visible motion stalls.
The [3L publication trace](../../CurrentArchitecture/ContentAvailabilityFoundation3L_3.md#publication-latency-boundary)
stops at different boundaries for simulated and real peers.

## N1. Localize incremental replica validation

**Why first.** In the [3L client stop gate](../../CurrentArchitecture/ContentAvailabilityFoundation3L_3.md#client-stop-gate-preserve-validation-define-the-required-seam),
one changed Name across 8,193 identities took 87.30–94.65 ms in ten samples.
Validation LoadSnapshot took 70.49–77.85 ms. At the roadmap baseline,
[ReplicaApplier](../../../src/network/ReplicaApplier.cpp) copies semantic state and builds
indices even for tiny increments. Recheck each phase after integration, including
sibling reservation, repeated writes, validation handoff and batched removals.
Retain any qualified reductions and pursue only work still charged.

1. Run `gargantuan_replication_benchmark --incremental-scaling`. The
   [fixture](../../../tests/ReplicationBenchmark.cpp) changes one fixed-width value ten
   times then destroys an object in four worlds of 65, 513, 2,049 and 8,193
   identities. Report destroy separately. Add identical writes, references,
   reparenting, wide siblings and mixed frames. Count copies, indexed and
   preflight identities, receiver visits, allocations, destruction and live work.
2. Isolate copy-on-write candidate storage from validation. Compare a private
   overlay of changed objects and dependent edges with full preflight as oracle.
   Include incoming references, native setter effects, removal subtrees,
   class and schema constraints. Fall back to the complete transaction whenever
   the affected set or a setter's behavior cannot be proved.
3. Require matching accept/reject, final graph, identity, epoch, sequence,
   notification order and journal suppression in [replica tests](../../../tests/ReplicationTests.cpp).
   Inject failure at the last setter and verify no visible prefix or lost
   retry. Preserve validation of direct and altered frames. Retain a narrower
   path only if work scales with the affected set and the actual Player tail
   falls. An unchanged-value win alone leaves this row open.

## N2. Bound activation and structural publication bursts

In the [Runtime 6 replay](../../Validation/RuntimeFoundation6Qualification.md), five of eight
processes **per arm** missed the 250 ms Event ACK gap goal with a rooted
512-object load/reload and 32 simulated peers. The [3L continuation](../../CurrentArchitecture/ContentAvailabilityFoundation3L_3.md#final-native-measurement-and-tradeoff)
already bounded dependency planning. Its reload tick improved while convergence
took longer. Avoid optimizing the tick by moving work into a longer queue.

Repeat the [content workload](../../../tests/ContentAvailabilityBenchmark.cpp) and
[session runs](../../../tests/GameSessionBenchmark.cpp) with steady, join, eviction and
reload phases. Use the [rooted fixture](../../../tests/QualifiedScalePackage.cpp) and
[gameplay checks](../../../tests/ContentScaleGameplay.hpp) for the 512-object case. Record
whether the run applies real replicas or only observes simulated packets.
Attribute staging, indivisible Main admission, invalidated
plans, reference fixup, selection, publication, observer drain and N1 separately.
Prepare immutable inputs earlier and interleave independent ready groups.
Keep each dependency group atomic, preserve lifecycle and reference order,
and advance Known and journal progress only on actual acceptance. Require
better worst-peer gap **and** convergence, within planning, byte, retention
and startup journal limits. Recheck real recipients.

## N3. Protect gameplay service under mixed traffic

Reproduce the loaded peer alongside healthy peers, with movement, construction,
critical ACKs, RPCs and bulk reload. In [scheduling](../../../src/network/Scheduler.cpp)
and [GNS transport](../../../src/network/GameNetworkingSocketsTransport.cpp), count unused
eligible service, poll batches, lock time, copies, retry age and backend
backlog. Trace birth, eligibility, acceptance, wire, apply, callback and
presentation independently. Compare a proposed rotation in shadow mode,
then bounded drains and a shared per-step allowance. Stop on worse slow-peer
progress, out-of-order dependency, stale callback or a longer movement hold.

Isolate three sources of wasted work before changing the queue policy.

- A caller's event cap need not bound the per-connection drain inside a
  single poll. Measure total receives and time holding the adapter lock.
- With a budget of 64 callbacks, two frozen queues of 63 and 1 can use
  just 33 slots under the [single pass](../../../src/network/RemoteManager.cpp). Test
  another fair pass over the same eligible prefixes, excluding new arrivals.
- Count searches for queued sequenced messages superseded by newer ones.
  Only test an index if lookup dominates under churn. Key by connection
  generation and the complete order domain. Exercise cancellation and expiry.

Keep the [serial possession control](../../Validation/GameplayFoundation7.md) distinct from
independently paced traffic. On a GNS-enabled worker run
`gargantuan_gameplay_allocation_workload --generic-possession-scale gns 40 3000 on deadline`.
Its 40 clients share one process. Report missed deadlines separately and
repeat with tracing off. A controller consuming input does not prove movement.

Use [simulated sessions](../../../tests/GameSessionTests.cpp), [GNS fairness](../../../tests/GnsServiceFairnessTests.cpp)
and [real loopback](../../../tests/GameSessionGnsTests.cpp) with blocked send, loss and
reconnect. Preserve the [D03 service contract](../../CurrentArchitecture/RealGameTransport.md) including
FIFO, exact ACK retention, separate execution credit, conservation and liveness.
Timing remains diagnostic for `POOLED_CORRECTNESS_V1`. Track the separate
[physical Local32 and real-TLS Node32 work](../../../tests/Foundation3LFinalAcceptance.md)
without claiming either from a loopback result.

## N4. Reduce repeated interest and membership work

[3L attribution](../../CurrentArchitecture/ReplicationDerivationAssessment3L.md) found 9,864 unchanged
root sets in 10,064 evaluations. The sorted join already helped. In the
[later breakdown](../../CurrentArchitecture/ContentAvailabilityFoundation3L_3.md#previous-slice-derivation-versus-serial-commit-2026-09-11)
3E used 853 ms across 301 Local ticks but only 33.11 ms of one 652.59 ms
gap. This targets average server CPU. N2 and N3 cover gaps.

Measure candidate visits, hysteresis, Character shell setup, accepted
membership deltas and [Remote visibility](../../CurrentArchitecture/LuauRemotes.md) at 1/32/200/500 peers.
Compare incremental maintenance with a full sweep under movement, visibility
loss, implicit removal and generation reuse. Keep owner pinning and delivery
checks. If query CPU still dominates, try a pinned same-tick spatial read
view with private deduplication and bounded scratch, then serial validation
and installation. Today's mutable query and reservations cannot run concurrently.
Reject if invalidation, barriers or retention erase the gain. Use the
[relevance reference tests](../../../tests/ReplicationRelevanceTests.cpp) and
[Character benchmark](../../../tests/CharacterNetworkingBenchmark.cpp). A stable membership
revision alone says nothing about other actors moving.

## N5. Reuse equivalent grid and collision preparation

[Native requests](../../CurrentArchitecture/SpatialMovementAdmission.md) already share matching captures.
Count duplicate page selection, encoding and digest work across peers
downstream in [BlockGrid](../../../src/network/BlockGridPeer.cpp). Contrast identical and
disjoint views, then nearby and unrelated edits. Measure proof renewal,
blocked motion ticks and displacement in the [network fixture](../../../tests/SpatialConstructionNetworkPerformance.cpp)
and [motion admission path](../../../src/network/SpatialSessionMotion.inl).

At this baseline [GameSession](../../../src/network/GameSession.cpp) checks motion before
pumping the active grid. The server can schedule the next check six terrain
ticks out before a digest exists. Trace the first denial, fresh proof, offer,
echo and displacement. Compare one bounded retry after service when proof
becomes current. Keep the original denial whenever proof is missing.

Compare bounded immutable reuse keyed by exact coverage, content, source
generation, configuration, motion and fence. Separately test whether more
local invalidation can prove unchanged dependencies. Keep grants, receipts,
acknowledgements and movement authority per peer. Exercise eviction, world
replacement, disconnect and an edit just inside coverage. Reject stale
admission or churn that costs more than rebuilding.

## N6. Avoid wasted structural encoding on retries

The [3L trace](../../CurrentArchitecture/ReplicationDerivationAssessment3L.md#encoding-and-acceptance-are-different-boundaries)
attributed 4.48% of busy time in 200-peer load and 6.46% in 500-peer reload
to two encodes together. **That diagnosis has changed.** At this baseline
[GameSession](../../../src/network/GameSession.cpp) moves prepared bytes through its
structural queue. The [frame-taking helper](../../../src/network/ReplicationTransport.cpp)
still encodes in some tests. Confirm which entry point a benchmark exercises.

Count produced, discarded and retried bytes per accepted byte under
backpressure. Split size validation, operation validation, reference patching,
encoding and copies. Try an exact size precheck or a bounded, immutable
validated handoff only for demonstrated repeat work. Keep direct and altered
frames fully checked. Require equal bytes, limits, schema, sequence, error
handling and acceptance-only progress. Charge any retained bytes.

## N7. Keep demand, motion and Remote work proportional

The [3M sweep](../../Validation/TrustedResidencyDemand3M.md) measured 781.6 µs p99 per bounded
tick at 65,536 units and 500 moving focuses. Watch completion age and retained
bytes alongside tick cost. Test focus churn and teleport with
[residency demand](../../../tests/ResidencyDemandBenchmark.cpp). Preserve the separation
between demand and 3L admission.

For saturated [Character publication](../../CurrentArchitecture/CharacterNetworkingFoundation3G.md),
count offered versus selected relationships and due bookkeeping, then
measure replay, interpolation holds and recovery under loss. Test shared
immutable value preparation for equivalent [Remote fanout](../../../tests/RemoteBenchmark.cpp)
only if serialization dominates. Keep authorization, object visibility,
reference epochs, payload budgets and backpressure recipient-specific.
Reopen new subscriptions, cadence changes or compression only against an
attributed CPU, byte or presentation limit.
