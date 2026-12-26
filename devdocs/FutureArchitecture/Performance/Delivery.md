---
status: planned
authority: non-normative
---

# Assets, tools and persistence

[Engine performance roadmap](../PerformanceRoadmap.md) · [Ranking and evidence](../PerformanceRoadmap.md#ranked-work)

These items target first usable frame, editing delays, memory pressure and
service latency. Compare them within the named workflow. Studio and Node
results are integration leads for their respective owners.

## D1. Speed up project hydration and high-volume codecs

[GAS Foundation 1](../../Validation/GASFoundation1.md) measured Windows 5K-instance encode at
408.71 ms JSON versus 49.17 ms GASP, but decode **including materialization**
at 286.42 versus 332.20 ms. Follow the [gameplay handoff](../../Validation/GasGameplayIntegration.md).
In the [serialization benchmark](../../../tests/SerializationBenchmark.cpp) use `--gas`
and real project opens. Split IO, parse, validation, reflected conversion,
allocation, adoption and first usable frame. Try direct typed construction of
a validated detached graph. Measure peak overlap with old document and Play
state. Preserve references, defaults, schema, revisions, rejection and atomic
replacement. Share findings with R2 and N1 without sharing their commit rules.

A separate [JSON backend experiment](../../CurrentArchitecture/SerializationBackendEvaluation.md) measured
10K Snapshot encode plus decode at 249.040 → 110.741 ms and 10K journal
operations at 111.473 → 41.885 ms using the typed prototype. Identify actual
high-volume callers first. Compare the existing optional backend with the
production codec and targeted allocation reuse. Require [golden bytes and errors](../../../tests/GlazeSerializationTests.cpp), float spellings, UTF-8, duplicate-key
policy, input limits and cross-language round trips. Include toolchain cost.
Keep dynamic JSON surfaces unchanged absent independent evidence.

## D2. Avoid repeated import work and blocking waits

[AssetService](../../../src/services/AssetService.cpp) performs worker preparation before
the authoritative commit. The [import contract](../../CurrentArchitecture/AssetFoundation1.md) describes
the caller wait. The [geometry campaign](../../Validation/AssetGeometryCampaignValidation.md)
observed 2.1786 ms unchanged glTF reimport and 3.0961 ms with one texture
changed in one run. Measure a whole library, including dependency discovery,
hashing, decode, generated children, collision cooking, publication and UI
stall. Distinguish an unchanged refresh from an explicit forced reimport.

Test skipping expensive preparation only when complete source and dependency
bytes, settings, importer and format versions match. Charge cache validation
and metadata. If waits dominate, test bounded asynchronous progress with Main
commit and cancellation. Preserve [mount confinement](../../CurrentArchitecture/SourceMount.md), stale
revision denial, asset identity, rollback, in-flight limits and package parity
in [import benchmarks](../../../tests/AssetFoundationBenchmark.cpp) and
[failure tests](../../../tests/AssetFoundationTests.cpp). Attribute bulk MeshPart creation
to R2 separately from collision, upload and G4.

## D3. Reduce save, package and startup stalls

Trace capture, file enumeration, dependency closure, duplicate reads,
encoding, verification, publication, module load and first useful interaction.
Compare cold and warm small/large packages, changed and unchanged dependencies,
open projects, local Play and relocated Player/Server using the
[package benchmark](../../../tests/PackagingBenchmark.cpp) and [lifecycle checks](../../Validation/StandaloneLifecycle.md).
Test immutable snapshot handoff for save work after capture, verified reuse of
unchanged artifacts and reduced intermediate copies. Preserve the
[captured revision](../../CurrentArchitecture/ProjectRevisionAndPersistence.md), atomic replacement,
cancellation, failure recovery and exact dependency and audience checks.
An edit after capture must leave the project dirty. Keep [terrain saves](../../Validation/TerrainPersistence.md)
and content residency in the memory ledger.

[Managed loading](../../../docs/adr/Runtime-Distribution-1.md) admits entries during bootstrap.
Evaluate bounded producer caches or lazy module materialization only after
profiling first-use stalls and retention. Preserve authentication before use,
source isolation, denial behavior and closed-package compatibility. Trace
provider startup separately with [entitlement workloads](../../../tests/EntitlementProviderBenchmark.cpp).
Do not treat packaging time as Player startup time.

## D4. Limit editor document copying

In the old [Debug editor profile](../../CurrentArchitecture/AttributesTagsEvaluation.md#studio-profile),
one 256-record mixed batch used 14.0 MB and 64 ms while 20 separate single
records used 267.3 MB and 2,168 ms. Workloads differ and the consumer has
evolved. Verify current Studio still clones at the same boundary. Compare
equal ordered edits individually and batched through the [Host protocol](../../CurrentArchitecture/EditorHostProtocol.md).
Measure changed nodes, snapshot bytes, JSON, managed allocations, GC, patch
application, first paint and resync. Try immutable changed branches or one
private candidate per legal batch.

Preserve revision fences, ordered callbacks, failed-batch isolation, undo,
selection, document switching and [Team Create authority](../../../tests/TeamCreateAuthorityTests.cpp).
Use the [script document controls](../../CurrentArchitecture/ScriptDocumentBindingQualification20261103.md)
before adding another lookup index. Check idle, Play and reset with
[Host scheduling tests](../../../tests/EditorHostScheduleTests.cpp). G3 owns image latency.

## D5. Reuse unchanged solid geometry

The [solid measurements](../../Validation/AssetGeometryCampaignValidation.md) give 7.0873 ms
p99 for dense intersection and **one** 105.857 ms near-cap call. Replay
parameter dragging, nested solids, repeated subexpressions and cancellation
with the [compiler benchmark](../../../tests/SolidGeometryBenchmark.cpp) and
[allocation probe](../../../tests/SolidGeometryAllocationProbe.cpp). Compare bounded
subtree reuse keyed by canonical operands, transforms, operation, settings
and compiler version. Measure pair units, retained meshes, join time,
publication and collider refresh. Require identical accepted output, topology,
winding, resource denial and deterministic recovery. Treat
[mesh ordering](../SolidGeometryCompilerResearch.md) as a separate render experiment
with provenance and geometry checks.

## D6. Reduce persistence query amplification

The [Foundation 11 warm query](../../Validation/Foundation11Persistence.md) returned 1,024
SQL candidates for 64 matches at 7.40 ms and about 2.14 MB of Go allocation
per query. Compare selective filtering and bounded index plans in Node under
matched data, ordering and concurrent updates. Include index maintenance,
write cost and cold recovery. On Engine, measure queue age, serialization,
provider round trips and Script pump separately. That pump recorded zero C++
allocations in 191 measured calls on the delayed 4 KiB fixture.

Exercise [local](../../../tests/LocalPersistenceProviderTests.cpp) and
[Node](../../../tests/NodePersistenceProviderTests.cpp) providers with contention, retry,
lost acknowledgement, restart and cancellation. Keep revision conflicts,
pagination, atomicity and unknown-outcome reconciliation. Only change SQLite
batching or checkpoints if durable commit or recovery is the measured owner.

## D7. Bound audio preparation and mixing

The [WAV baseline](../../CurrentArchitecture/AudioFoundation1.md#performance-and-validation) measured
46.072 ms maximum-size clip decode. At 256 admitted voices the mixer used
741.908 ms **over 500 steps**. Separate import, first play, reconciliation,
spatial updates, mix and software queue age with the
[audio benchmark](../../../tests/AudioFoundationBenchmark.cpp). Compare decoding before
first use, active-voice work and reuse of unchanged spatial parameters.
Test short loops, moving emitters, device loss and overload. Preserve timeline,
gain, pan, completion and shutdown. Software submission cannot certify
audible latency. Gate bounded streaming on long-clip memory pressure and
virtual voices on actual audible priority loss.
