# Networking and security architecture

## Non-negotiable model

Clients are hostile. The server owns gameplay truth, object creation permissions,
damage, inventory/currency, persistence, competitive movement outcomes, and every
privileged service. A client sends input or a constrained intent—not an arbitrary
property write or “I hit this player” result.

Network ownership, if exposed, is a revocable simulation lease used for latency
and bandwidth. It never grants gameplay authority. The server validates state,
can correct it, and owns final event generation.

## Connection and session layers

Keep control plane separate from gameplay transport:

- **Discovery/session service:** finds deployments, issues short-lived join
  grants, selects protocol/build/content versions, and returns endpoints.
- **Game transport:** authenticated encrypted connection, connection migration if
  needed, reliable ordered streams plus bounded unreliable datagrams.
- **Game protocol:** versioned handshake, clock/tick synchronization, replication,
  events/requests, snapshots, acknowledgements, budgets, and disconnect reasons.

Prefer a mature encrypted transport (for example QUIC where platform support is
acceptable) behind a transport interface. Do not invent cryptography or bake
game semantics into socket callbacks. Self-hosted deployments use the same
protocol and can replace discovery/auth providers through server-only adapters.

Handshake fields should include protocol range, engine build, project/package
identity, schema hash, required asset manifest hash, feature flags, compression,
authentication proof, and server nonce. Reject mismatches before allocating a
world/player or loading large content.

## Replication model

The schema registry marks each class/property as `ServerOnly`, `OwnerOnly`,
`RelevantClients`, `InitialOnly`, `UnreliableState`, or `NotReplicated`, with
quantization and validation rules. Never infer security from a container name.

Replication records are explicit and bounded:

- create: `ObjectId`, class/schema ID, parent ID, initial property mask/values;
- update: baseline/tick ID, object ID, property mask, delta/absolute values;
- reparent and destroy: IDs plus ordered journal sequence;
- event: channel ID, sequence/tick, schema-validated payload;
- acknowledgement: received baseline/ranges and client timing;
- correction: authoritative state and prediction reconciliation metadata.

Use per-client baselines and deltas, periodic recovery snapshots, deterministic
ordering, and generation-checked IDs. Unknown IDs, duplicate creates, stale
generations, invalid parent graphs, non-finite values, and payloads outside schema
limits are protocol errors—not unchecked engine operations.

## Interest and streaming

An `InterestService` computes relevance from spatial cells, player/party/team
relationships, explicit subscriptions, and always-relevant objects. It returns a
budgeted priority set; it does not serialize data itself. Replication maintains a
per-client view and streams create/update/remove transitions.

Start with a uniform spatial grid plus explicit always-relevant roots. Measure
before adopting a complex spatial structure. Define hysteresis so objects do not
thrash at cell boundaries, and prioritize player-critical state over decoration.

## Events and requests

Use two deliberately different APIs:

- `NetworkEvent`: one-way, asynchronous, schema-defined payload, explicit
  direction, delivery class, rate and size budget.
- `NetworkRequest`: asynchronous request/response with request ID, schema-defined
  input/output, deadline, cancellation, concurrency limit, and structured error.

No synchronous cross-network function illusion. Handlers run through the bounded
script scheduler. Server handlers receive authenticated player/session context
out-of-band; clients cannot provide or replace it. Channel definitions are built
or registered ahead of time, not created from untrusted arbitrary strings.

## Prediction and simulation

The first multiplayer slice should use server-authoritative movement with client
input sequence numbers, local prediction, server snapshots, reconciliation, and
remote interpolation. Begin with a deliberately simple character controller; do
not attempt general client-owned rigid-body replication first.

For physics objects, server simulation is the default. Later simulation leases
require ownership eligibility, bounded velocities/forces, validation windows,
server resimulation/correction, revocation, and abuse telemetry. Contact-based
gameplay events are emitted by the authority.

## Bandwidth and abuse budgets

Enforce limits before allocation/deserialization and again after schema decode:

- handshake bytes/time and unauthenticated connection count per source;
- packet, message, collection, string, and nesting sizes;
- events/requests per channel, player, server, and time window;
- concurrent requests and response bytes;
- replicated objects/properties and interest churn per tick;
- asset download size/rate and decompression ratio;
- script time/memory caused by one peer; and
- logs/metrics cardinality to prevent operational denial of service.

Use token buckets with small bursts, backpressure where meaningful, priority
queues, and explicit disconnect policy. Record structured, privacy-conscious
reason codes. Never let a rejected message interpolate into a log format string
or emit raw terminal control characters.

## Execution domains and capabilities

| Domain | Allowed examples | Forbidden examples |
|---|---|---|
| Server experience | Authoritative World, Players, approved storage/HTTP connectors, NetworkEvent send | Host process control, arbitrary filesystem, editor commands |
| Client experience | Replicated World view, local player/input/camera/UI/audio, client-to-server channels | Server-only storage/secrets, arbitrary replicated writes, other-player identity fabrication |
| Editor tool | Selected document/asset APIs granted by project/user | Silent host-wide filesystem/network/process access |
| Plugin | Manifest-declared brokered APIs, ideally isolated process/VM | Ambient credentials, unrestricted native loading, direct engine pointers |
| Build tool | Explicit project and output roots | Paths outside granted roots, runtime secrets |

Capabilities are unforgeable native handles bound to a domain. Permission checks
must occur inside native operations, not only in Luau wrappers. Sensitive server
connectors should use deployment secret references resolved outside project data.

## Project, asset, and plugin trust

- Opening a new project starts in restricted mode: parse manifests and display
  metadata, but do not run scripts, imports, plugins, build hooks, or network calls.
- Trust is recorded against canonical path plus project identity; changed
  capability declarations require renewed consent.
- `SourceMount` and build outputs are confined to canonical allowed roots with
  explicit symlink/junction policy.
- Assets are imported by type-specific sandboxed workers, bounded before and
  after decompression, hashed, validated, and promoted into a content-addressed
  cache only on success.
- Plugins declare version, publisher/signature, capabilities, network origins,
  and project scopes. Prefer out-of-process execution and a revocable broker.

## Operational and supply-chain baseline

- immutable dependency/action pins, reviewed lock updates, SBOM, signed builds,
  provenance attestations, and published checksums;
- server secrets from a deployment secret store with rotation and audit logs;
- structured security telemetry, rate-limit metrics, crash dumps with secret
  redaction, protocol-version dashboards, and emergency feature/channel kills;
- security policy and supported-version window; reproducible disclosure intake;
- routine fuzzing of wire/parser/import surfaces and sanitizer builds; and
- replayable protocol test vectors plus malicious-client integration tests.

## Network implementation sequence

1. Freeze stable IDs, schema flags, change journal, and server/client domains.
2. Build loopback transport and version handshake with strict limits.
3. Replicate a read-only primitive scene from server to client.
4. Add player session and input-command channel.
5. Add one predicted/reconciled character controller.
6. Add typed events/requests and abuse tests.
7. Add interest grid, baselines/deltas, recovery, and bandwidth profiling.
8. Add remote encrypted transport, discovery/auth adapter, operations tooling, and
   multi-process soak tests.

The multiplayer exit test is two real client processes joining one server,
moving independently under latency/loss simulation, seeing replicated parts and
UI, using one validated gameplay event/request, reconnecting or failing cleanly,
and rejecting a malicious-client corpus without crashes, unbounded work, or
unauthorized state changes.

## Temporary networking decoupling roadmap

Stage 1 and checkpoint A passed on the local branch `refactor/network-stage-one`
at `cfb67363d`, measured against main `d402e06b0`. Items 4–7 and checkpoint B
are pending. This checkpoint leaves the multiplayer Player distribution gate
in place. MovementRecovery owns collision proof invalidation and retry timing.
A distant edit delayed movement even with zero grid payload in the four-controller
study. Keep that case separate from queue contention and coordinate before
changing shared motion or grid paths.

### Stage 1 — Reduce repeated replica and membership work

1. **Replica transactions** (`e4ea1c95c`, `a479fc6b6`, `cfb67363d`). The applier
   owns preflight and live commit. The transaction prepares private state
   and reuses validated offsets across stable layouts. Repeats still run
   live setters. Consecutive removals share a receiver scan. The later
   sizing pass reserves sibling storage before ordered adoption. One changed
   value still copies and preflights the complete semantic world.
2. **Validation** (`2d5f6df46`). Decoded bytes carry immutable, validated
   operations through session policy. Direct native frames remain subject
   to complete validation, including when a caller edits decoded data.
3. **Interest management** (`00971886c`). Accepted membership deltas feed
   session interest. The Remote manager owns registration and publication.
   Delivery and object arguments also require current visibility. Keep the
   live Character root checks, spatial grant walk and client sweep for
   implicit removals. See [replica transactions](../CurrentArchitecture/BasicClientReplication.md#application-and-transaction-semantics)
   and [Remote lifetimes](../CurrentArchitecture/LuauRemotes.md#remotemanager-ownership).

#### Matched remote Release measurements

Windows x64 MSVC 19.51, Ninja Release, GNS enabled, Tracy off. Ten rotated,
order-reversed rounds used identical probes. Columns follow the actual
commit order. Times are medians in ms except where marked. The first
seven time rows use 8,192 folders. Idle through Movement + bulk measure
session Advance.
Allocation requests and requested bytes are per tick. Physical line
counts cover the same 18 production files in each column, including new files
at zero in earlier revisions. Tests grew from 12,807 to 13,455 lines across
six files.

| Measurement | Main | Transactions | Validation | Sibling reserve | Interest + A |
| --- | ---: | ---: | ---: | ---: | ---: |
| Production lines | 13,297 | 13,426 | 13,474 | 13,490 | 13,706 |
| One changed Name | 80.53 | 79.29 | 78.98 | 29.71 | 29.75 |
| Same Name again | 2.09115 | 0.0018 | 0.0017 | 0.0016 | 0.0016 |
| 512 identical writes | 2.37765 | 0.2984 | 0.2459 | 0.25045 | 0.25755 |
| Decode within 512 writes | 0.12395 | 0.1336 | 0.1058 | 0.10565 | 0.1043 |
| Preflight parenting | 54.63 | 55.08 | 54.58 | 8.01 | 7.88 |
| Reparent one folder | 79.08 | 79.9 | 79.4 | 28.84 | 29.22 |
| 32 destroys | 83.32 | 80.02 | 79.41 | 30.95 | 30.61 |
| 10,000-folder baseline apply | 100.42 | 96.47 | 96.7 | 31.17 | 31.01 |
| Transaction process CPU | 1,562.5 | 1,484.38 | 1,468.75 | 750 | 750 |
| Transaction process peak MiB | 97.21 | 96.13 | 95.9 | 94.08 | 94.12 |
| Idle | 0.0295 | 0.0292 | 0.0299 | 0.0296 | 0.0168 |
| Movement | 0.0377 | 0.0373 | 0.0378 | 0.038 | 0.025 |
| One changed property | 0.7388 | 0.71965 | 0.72945 | 0.6696 | 0.63825 |
| Folder churn | 0.0349 | 0.0342 | 0.0354 | 0.0346 | 0.0212 |
| Bulk edits | 1.24955 | 1.222 | 1.21 | 1.1759 | 1.13665 |
| Movement + bulk | 1.242 | 1.22945 | 1.2089 | 1.1706 | 1.1322 |
| Mixed callback gap | 0.8821 | 0.8719 | 0.848 | 0.8116 | 0.7973 |
| Mixed graph sync | 0.0186 | 0.0184 | 0.0188 | 0.0187 | 0.001 |
| Idle allocations | 166 | 166 | 166 | 166 | 31 |
| Mixed allocations | 9,995 | 9,682 | 9,681 | 9,541 | 9,403 |
| Mixed requested bytes | 1,533,671 | 1,519,839 | 1,519,791 | 1,361,859 | 1,356,339 |
| Session process CPU | 500 | 500 | 500 | 476.56 | 453.12 |
| Session process peak MiB | 30.83 | 30.82 | 30.85 | 30.76 | 30.67 |

At 8,192 folders plus the root, 32 consecutive destroys went from 261,680
receiver visits to 8,193. Warm identical writes copied and indexed zero
identities, down from 8,193 of each. Changed values still preflight 8,193.
The offset cache retains up to 512 KiB on x64. `ReplicaApplier.cpp` went
from 645 to 469 lines and `GameSession.cpp` from 4,707 to 4,665. Extracted
owners, guards and lifecycle corrections increased total production size
by 409 lines.

The simulated session had one authenticated peer, two Characters, 128
global RemoteEvents, 180 warmup ticks and 120 ticks per mode. Advance
includes the pump, both polls and session steps with 2 + 20 ms simulated
increments. It excludes the edits and Engine steps. Mixed holds W and
renames all 128 Remotes every tick. Callback gap measures the first GRPL
callback to the following GCHR state callback in the same client poll.
Stable property ticks went from 128 Remote checks and 150 materialization
checks to zero of each. Folder churn averaged 15.1 to 0.1 materialization
checks per tick. Each launch preserved 129 paired callbacks, 313 handled
Character messages, zero stale drops and 32 units of mixed displacement.

The validation step reduced decode within 512 repeated writes in all ten
paired rounds. Its median fell from 0.1336 to 0.1058 ms. The complete
512-write frame was fastest at that intermediate step. The final result
was 0.25755 ms against 0.2459 ms there and 2.37765 ms on main. Median live
application rose from 0.12275 to 0.13205 ms. This probe uses no session
interest processing. Its timings cannot attribute the change to membership.

#### Repeatability and remaining costs

Thirty new pairs per session and transaction probe, then a fixed 60-pair
repeat, brought each endpoint to 100 launches for those workloads and
70 for baseline snapshots. All earlier matched samples are included.
The totals below use pooled observations. Lower per-run medians occurred
in 99 of 100 pairs for both mixed Advance and the mixed callback gap.

| Time in ms, main → final | Samples per build | p50 | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| One changed Name, 8,192 folders | 1,000 | 80.0192 → 29.274 | 87.8018 → 34.512 | 101.037 → 36.348 | 131.027 → 38.3434 |
| Mixed Advance | 12,000 | 1.2413 → 1.1344 | 1.3178 → 1.2058 | 1.4372 → 1.3392 | 2.1565 → 2.1357 |
| Mixed callback gap | 4,100 | 0.8813 → 0.7983 | 0.9419 → 0.8525 | 1.0238 → 0.9470 | 1.4926 → 1.4158 |
| Bulk-only Advance | 12,000 | 1.2426 → 1.1373 | 1.3142 → 1.2245 | 1.3978 → 1.3380 | 1.9743 → 2.7345 |

Bulk-only p99 improved in 85 of 100 pairs. Three ticks across two final
runs exceeded 2 ms, against zero on main. The slowest tick spent 2.0654 ms
in structural application and 0.0013 ms in server graph synchronization.
These wall timers include any worker preemption. Keep tail tracing active
when testing paced traffic in Stage 2. The small-world 32-destroy p99 rose
from 0.1919 to 0.1960 ms with 92 of 100 pairs faster. Median encoding of
the 10,000-folder baseline rose from 1.9197 to 1.9448 ms within run-to-run
variation. Its p95 fell from 2.2627 to 2.1505 ms.

The remaining full preflight is too costly to assume a single-frame bound.
Narrowing it requires separate proofs for native setters, references,
rollback and observer order. These measurements do not diagnose PixelGrid
stalls, cover high-rate Remote invocation, measure presentation delay or
requalify the serial 40-peer fixture.

#### Minor validation A — Passed

All 31 selected CTests passed, including real GNS transport, plus targeted
retirement, graph, relevance and byte-admission runs. The isolated GRPL to
GCHR replay matched across all five builds. Each case includes a following
Character sample. The two deliberate rejections left the accepted sequence,
object identities and visible state unchanged. Live sessions retain their
disconnect policy for malformed input.

| Operation | Next sequence | Signal trace | Character X | Receiver removal visits | Apply time before callback in µs, main → final |
| --- | ---: | --- | ---: | ---: | ---: |
| Property | 3 | N | 1 | 0 | 46.0 → 38.3 |
| Truncated bytes | 3 | N | 2 | 0 | 0.6 → 0.6 |
| Failed preflight | 3 | N | 3 | 0 | 152.1 → 129.2 |
| Reparent | 4 | NP | 4 | 0 | 40.4 → 39.3 |
| Destroy | 5 | NPD | 5 | 5 | 36.8 → 36.1 |
| Visibility loss | 6 | NPDU | 6 | 4 | 30.1 → 31.2 |

N and P are Name and Parent changes. D and U are removals observed on
the surviving root. Each timing in this replay is a single diagnostic
sample. The separate membership tests cover stale and duplicate acceptance,
retained replicas, a private ancestor, detached re-entry, reentrant request
completion, join races, delayed attachment and reconnect. A further negative
test caught a mapping left behind when local destruction preceded the
accepted Leave. The final removal pass prunes that mapping before the
same identity can return. See the original double retirement and delivery
failures in [known issues](../../KNOWN_ISSUES.md).

Reproduce the probes with `gargantuan_replication_benchmark` modes
`--transaction-scaling`, `--incremental-scaling` and `--full`. Run
`--replica-graph` on `gargantuan_game_session_tests` for timing and
`gargantuan_gameplay_allocation_workload` for allocation counts. Use
`gargantuan_character_networking_tests` for the six-case replay.
Keep the same probes on each production revision. Retain further changes
only with measured benefit, matching behavior and no repeatable regression
outside baseline variation.

### Stage 2 — Separate production, scheduling and transport

4. **GameSession orchestration.** Extract preparation, submission and acceptance
   while preserving tick order, cancellation ownership and shared send allowance.
5. **Scheduling.** Compare proposed service decisions in shadow mode first.
   Test critical acknowledgements, eligible motion, lifecycle dependencies and
   bulk fragments together. Check unused dispatch capacity with uneven peer
   queues. Preserve reliable ordering and frozen callback eligibility.
6. **Transport.** Measure GNS lock duration, messages drained per poll, copies
   and event age. Bound aggregate work where justified while preserving receive
   lifetime, disconnect processing and per-peer progress.

#### Minor validation B — Before Stage 3

Run a short simulated backpressure case and GNS loopback smoke with one slow
peer, grid traffic, movement and reconnect. Force a blocked send in simulation.
Verify byte ceilings, ordered delivery, no stale callbacks and eventual
convergence. Compare oldest eligible message age and unaffected peer latency.
Resolve any regression before sharing projection state.

### Stage 3 — Share equivalent projection preparation

7. **Grid and collision projections.** Count repeated page selection, encoding
   and hashing across peers. Share immutable preparation only for proven equal
   inputs. Keep grants, installation receipts and movement admission per peer.
   Bound retained bytes and test eviction, changed coverage, world replacement
   and disconnect. Skip caching if reuse fails to justify memory cost.

### Final qualification

Repeat the matched workloads on the remote worker, including the serial
40-peer control and separately paced mixed traffic. Report p50/p95/p99/max,
longest loss of movement, missed intervals, allocation and memory changes.
Distinguish input consumption, authoritative displacement and presentation.
Require equivalent authority, lifecycle, rollback and delivery behavior under
loss, slow consumers and teardown. Check the [scheduler contract](../CurrentArchitecture/NetworkSchedulerContract.md)
and [reliable service envelope](../CurrentArchitecture/NetworkingReliableServiceEnvelope.md)
before requesting review. Retire this temporary plan after recording results.
