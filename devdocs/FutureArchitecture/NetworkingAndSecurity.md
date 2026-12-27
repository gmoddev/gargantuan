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

## Networking decoupling qualification record

Stage 1 and checkpoint A passed on `refactor/network-stage-one` at
`cfb67363d`, measured against main `d402e06b0`. Stage 1.5 is frozen on
`refactor/network-preflight` at `08c8c6a12`. Items 4–6 and checkpoint B
passed on `refactor/network-stage-two` at `b881acb4c`. Item 7 is stacked
on that tip on `refactor/network-stage-three`. The results below retire
the temporary plan. They describe local branches. The later
[combined qualification](../Validation/RuntimeNetworkIntegration.md)
compares both refactors, including #42 in every timing build. Public
multiplayer Player distribution remains gated.

A distant edit could delay movement even with zero grid payload in the
four-controller study. Main separately took the mapped controller and
replacement proof fix in `37ff62945` (#42). Stages 1–3 exclude that
change. The [subsequent grid admission comparison](#shared-connection-grid-admission)
includes it in both builds. The shared-connection delay has a separate
reproducer.

### Stage 1 — Reduce repeated replica and membership work

1. **Replica transactions** (`e4ea1c95c`, `a479fc6b6`, `cfb67363d`). The applier
   owns preflight and live commit. The transaction prepares private state
   and reuses validated offsets across stable layouts. Repeats still run
   live setters. Consecutive removals share a receiver scan. The later
   sizing pass reserves sibling storage before ordered adoption. At this checkpoint,
   one changed value still copied and preflighted the complete semantic world.
   Stage 1.5 below narrows the copy.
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
`--transaction-scaling`, `--incremental-scaling` and `--full`. Stage 1.5 adds
`--property-preflight` for Part updates at two widths and world sizes. Run
`--replica-graph` on `gargantuan_game_session_tests` for timing and
`gargantuan_gameplay_allocation_workload` for allocation counts. Use
`gargantuan_character_networking_tests` for the six-case replay.
Keep the same probes on each production revision. Retain further changes
only with measured benefit, matching behavior and no repeatable regression
outside baseline variation.

### Stage 1.5 — Changed properties and whole-world preflight

**Local candidate `3540b09ce` on `refactor/network-preflight`.** The Stage 1
regression suite and checkpoint A passed again. The first structural
operations below still have measurable costs. The zero-regression goal
remains open. No scheduling, transport or publication change is included.

#### What changed

A frame of native property updates now copies one map per written identity.
Static and native validation read the same staged values. The temporary world
still includes every surviving object. A load reuses frozen class definitions,
reserves its identity map and avoids a redundant policy lookup for ordinary
values on the matching class. Every live setter still runs in wire order.
See [transaction semantics](../CurrentArchitecture/BasicClientReplication.md#application-and-transaction-semantics)
and [the two callback failures](../../KNOWN_ISSUES.md#networking--reentrant-replica-application).
Mixed frames and structural changes still copy a full candidate.

The control at `660d3fe12` adds matching probes and a rollback test to
`0c1e68602` without changing production code. Across the same six production
files, lines went from 1,767 to 1,883. The two test files went from 1,849
to 2,046. The extra private receiver field requires a native rebuild.

#### Retained measurements

Windows x64, MSVC 19.51, Ninja Release, GNS on, Tracy off. Each direct
and simulated-session comparison used 100 matched process pairs with
alternating order. Exclude and repeat the entire pair on detected competing
work or mean system utilization above 9%. Retain all elapsed-time outliers.
Times below are pooled observations. The session has one authenticated
simulated peer, two Characters and 128 global RemoteEvents. The callback
gap measures a structural callback to a following Character state callback
in the same client poll. It excludes presentation and physical input.

| Time in ms, Stage 1 → 1.5 | Samples per build | Median | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: | ---: |
| Name, 8,192 Folders | 1,000 | 29.42305 → 25.9502 | 32.5345 → 30.151 | 35.4273 → 32.3853 | 38.0041 → 34.478 |
| Prepare that update | 1,000 | 1.1374 → 0.005 | 1.3988 → 0.1001 | 1.647 → 0.2109 | 1.8864 → 0.2451 |
| Full preflight | 1,000 | 21.67225 → 20.6395 | 23.0646 → 22.7662 | 24.9139 → 24.7115 | 27.1171 → 26.2096 |
| Release temporary world | 1,000 | 5.96105 → 5.17145 | 7.4087 → 7.2708 | 8.9757 → 8.63 | 9.475 → 9.8158 |
| Transparency, 1 of 1,024 Parts | 1,000 | 13.19965 → 9.66545 | 14.1966 → 10.6638 | 15.8947 → 11.7332 | 19.0629 → 13.1676 |
| Transparency, 128 of 1,024 Parts | 1,000 | 12.8514 → 10.0131 | 14.0829 → 10.8333 | 15.6514 → 12.0488 | 19.3079 → 12.9148 |
| Transparency, 128 of 128 Parts | 1,000 | 1.5604 → 1.4191 | 1.6373 → 1.5074 | 1.7714 → 1.7312 | 2.0946 → 2.0209 |
| Repeated Name, 8,192 Folders | 1,000 | 0.0016 → 0.0016 | 0.0067 → 0.0063 | 0.0092 → 0.0089 | 0.0277 → 0.0244 |
| 512 repeated writes | 1,100 | 0.2604 → 0.25725 | 0.2968 → 0.2954 | 0.3072 → 0.3121 | 0.3856 → 0.3721 |
| Reparent, 8,192 Folders | 100 | 29.29035 → 28.40585 | 33.4158 → 35.0142 | 35.0672 → 35.8983 | 35.9184 → 37.0324 |
| 32 destroys, 8,192 Folders | 100 | 30.79525 → 30.1909 | 34.4729 → 34.3283 | 37.5505 → 35.8731 | 38.4972 → 37.5266 |
| Baseline apply, 10,000 Folders | 100 | 30.99115 → 30.2652 | 32.5838 → 32.4451 | 34.151 → 33.9071 | 37.1109 → 34.6646 |
| Single change, session | 12,000 | 0.6333 → 0.5933 | 0.8833 → 0.6572 | 0.9993 → 0.8596 | 1.6418 → 1.485 |
| Bulk-only Advance | 12,000 | 1.1301 → 1.0876 | 1.2124 → 1.1506 | 1.3688 → 1.202 | 2.3004 → 2.032 |
| Bulk-only callback gap | 4,100 | 0.7982 → 0.7568 | 0.8702 → 0.8057 | 0.9802 → 0.8461 | 1.6398 → 1.4733 |
| Movement + bulk Advance | 12,000 | 1.1281 → 1.0909 | 1.2033 → 1.153 | 1.3698 → 1.2895 | 2.0835 → 2.0254 |
| Movement + bulk gap | 4,100 | 0.79205 → 0.7545 | 0.8486 → 0.8007 | 0.9747 → 0.9039 | 1.4871 → 1.4268 |

All 100 process pairs improved the median single Folder and both 1,024-Part
probes. The mixed callback median improved in 99. One Name update copied
8,193 records before and one property map after, with 8,193 identities
preflighted in both. In 16 additional instrumented pairs, 119 delivery
ticks per launch and mode preflighted 150 identities. Copies fell from 150
to one for a single edit and to 128 for bulk and mixed. The first tick
pumps the preceding mode. Wire bytes, indexing, pruning, 129 callback pairs,
313 handled Character messages, zero stale drops and 32 units of mixed
displacement matched.

For a Name change, static validation rose from 1.423 to 1.641 ms and
construction fell from 11.919 to 10.788 ms. Preflight and temporary world
release still took 20.640 and 5.171 ms respectively. The median component
times are independent. This remains a whole-world operation.

| Median resource use | Stage 1 | Stage 1.5 |
| --- | ---: | ---: |
| One Name allocation requests | 213,055 | 196,661 |
| One Name requested MiB | 22.187 | 18.38 |
| One Part allocation requests | 55,354 | 27,723 |
| One Part requested MiB | 6.694 | 3.11 |
| Mixed requests per tick | 9,403 | 9,019 |
| Mixed bytes per tick | 1,356,339 | 1,279,412 |
| Transaction process peak MiB | 94.09 | 92.779 |
| Part process peak MiB | 42.119 | 39.414 |
| Session process peak MiB | 30.67 | 30.52 |
| Transaction process CPU ms | 750 | 718.75 |
| Part process CPU ms | 375 | 296.875 |
| Session process CPU ms | 453.125 | 437.5 |

The direct allocation probes used four pairs and the session allocation
workload used twelve. Bytes are cumulative allocation requests. Peak working
sets and CPU times cover the complete processes. Timings from the extra
allocation and client instrumentation are excluded from the primary results.

#### Remaining costs and stopping point

| First structural operation after property updates | Median ms, Stage 1 → 1.5 | p99 ms | Faster pairs |
| --- | ---: | ---: | ---: |
| Reparent, 513 identities | 1.29585 → 1.36350 | 1.5519 → 1.4837 | 17/100 |
| Remove, 65 identities | 0.15640 → 0.17310 | 0.2030 → 0.2129 | 25/100 |
| Remove, 513 identities | 1.39225 → 1.45100 | 1.6573 → 1.6274 | 17/100 |

The additional 17–68 µs mostly appeared in temporary construction. At 513
identities reparent construction rose from 0.5535 to 0.6337 ms even as
preparation fell from 0.0496 to 0.0304 ms. In 18 separate paired launches,
the first reparent with shared names took 1.37955 → 1.43145 ms. The next
eleven per launch took 1.35505 → 1.32250 ms. Distinct longer names also
showed a slower first move and faster later moves. The underlying allocation
cause is unproven. Also retain the higher pooled p99 for the 512 repeats
and the largest reparent above.

Bulk-only Advance exceeded 2 ms twice on the control and once on this
candidate, across 12,000 ticks each. The 2.032 ms candidate tick spent
1.3691 ms in structural apply and 0.0017 ms in graph synchronization.
Its callback gap was 1.4733 ms. Mixed Advance also went from two to one
such ticks. Timers overlap and include any preemption. The three earlier
Stage 1 outliers belong to the separate comparison above.

A later twelve-round experiment projected surviving records and staged
whole records on first write. Its simplest version reduced the 513-identity
first reparent from 1.4024 to 1.2200 ms versus this candidate in those
rounds. Mixed callback median rose from 0.75455 to 0.76655 ms and requested
bytes per mixed tick rose from 1,279,412 to 1,313,507. It passed six focused
tests and the replay. The experiment is outside this branch and lacks the
full qualification and tail series. Retain the simpler property-only change
pending a separate decision on structural costs.

#### Checkpoint A repeated

Both endpoints passed all 31 Stage 1 CTests, including real GNS cases,
and five session guards each. The isolated property, malformed, denied,
reparent, destroy and visibility replay preserved next sequences
`3, 3, 3, 4, 5, 6`, signals `N, N, N, NP, NPD, NPDU`, Character X values
1 through 6 and removal visits `0, 0, 0, 0, 5, 4`. Additional tests cover
a masked invalid intermediate write, rollback, reset and replacement at
the same cursor, nested application and a permitted post-commit successor.
No Linux, multi-peer load, PixelGrid latency or public multiplayer release
claim follows from this run.

### Stage 2 — Separate production, scheduling and transport

4. **GameSession orchestration.** Separated structural preparation,
   submission and acceptance while preserving tick order, cancellation
   ownership and the shared send allowance.
5. **Scheduling.** Compared alternative service decisions in shadow
   mode. Kept ordered dependencies, callback eligibility and per-peer
   limits after the mixed traffic and uneven queue controls.
6. **Transport.** Measured GNS lock duration, receive volume, copies
   and event age. Bounded native reads by available output space and
   removed a payload copy.

#### Item 4 — GameSession structural service

Passed the focused Windows Release checks on `refactor/network-stage-two`.
The control is `08c8c6a12` with the same probes as `91964beb1`. Production
changed in `2750c7b2a`. [The service contract](../CurrentArchitecture/NetworkSchedulerContract.md)
describes local acceptance, cancellation and the four flush points.
`GameSession.cpp` fell from 4,665 to 4,026 lines and `Step` from 837 to
219. With 709 lines in `SessionStructural.inl`, total production grew by
70 lines. `GameSessionTests.cpp` grew from 5,070 to 5,121.

Both builds passed seven focused CTests and eight direct runs, including
a rejected frame with an exact byte refund, Ready handoff and both GNS
profiles. Each pooled session accounted for 8,714 bytes, 7,886 retired
and 828 closed at teardown, leaving zero. The split passed all 38 selected
CTests. Its 192-peer simulated burst committed 1,728 of 1,728 selected
transitions with a 256 per-tick cap and no rejected or removed peers.

MSVC 19.51 x64 Release, Tracy off, GNS enabled. Each of 24 alternating
pairs ran 120 ticks per mode in `--replica-graph`. Advance includes the
simulated exchange and both sessions. Callback gap covers paired client
GRPL to GCHR callbacks only. There were 984 such observations per build
in each of the two rows below that measure callbacks.

| ms, control → split | p50 | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: |
| Bulk server Step | 0.3187 → 0.3210 | 0.3357 → 0.3729 | 0.3702 → 0.4093 | 0.6013 → 0.6660 |
| Bulk Advance | 1.0927 → 1.0951 | 1.1443 → 1.2700 | 1.1918 → 1.3709 | 1.6659 → 2.0347 |
| Bulk callback gap | 0.7624 → 0.7632 | 0.8074 → 0.8836 | 0.8602 → 0.9571 | 1.0986 → 1.3866 |
| Mixed server Step | 0.3227 → 0.3239 | 0.3401 → 0.3406 | 0.3648 → 0.3575 | 0.4337 → 0.4322 |
| Mixed Advance | 1.0964 → 1.0957 | 1.1511 → 1.1514 | 1.2353 → 1.1937 | 1.6807 → 1.6105 |
| Mixed callback gap | 0.7601 → 0.7586 | 0.8041 → 0.7995 | 0.8627 → 0.8520 | 1.3252 → 1.1674 |

Keep the bulk tail visible. Two adjacent split launches account for 177 of
187 ticks at or above 1.25 ms. Both the server phase and unchanged client
application slowed. The cause is unproven. In a separate 12-pair repeat
with each child on logical processor 10, bulk Advance p99 went from
1.1971 to 1.1902 ms and callback p99 from 0.8439 to 0.8356 ms. Bulk server
Step p50 rose from 0.3277 to 0.3282 ms and p99 from 0.3597 to 0.3704 ms.
Treat the split as a maintainability change. No speedup or strict tail
equivalence is established.

All graph runs agreed on encoded bytes, zero retries and post-service lag,
129 paired callbacks, 313 handled messages and zero stale states per run.
Median peak working set was 30.60 → 30.50 MiB in the unpinned comparison.
Four separate allocation pairs matched exactly per tick. One busy pair
was excluded and replaced before analysis.

#### Item 5 — Service and dispatch shadows

Keep the current policy. In `a0bdcfa25` a 96-byte step first blocks and
the other peer still sends. On recovery two 64-byte control fragments,
an 8-byte Ready acknowledgement, 48 bytes of lifecycle and two 24-byte
motion offers leave on ticks **1, 2, 2, 3, 3, 3**. Only the fixture knows
the first motion subject is already materialized. With that extra fact the
shadow can move it to tick 1 while leaving every other decision intact.
Traffic class alone cannot prove this dependency. Do not skip an ordered
prefix or promote arbitrary control packets on the strength of that result.

With seven queued events on one peer and one on another, a six-callback
Remote pump dispatches four. Giving away the two spare slots would violate
the busy peer's three-callback allowance. An arrival inside a handler waited
for the next pump. Keep the [per-peer contract](../CurrentArchitecture/LuauRemotes.md)
and frozen eligibility. Revisit only with explicit dependency information or
a separate decision to change that allowance.

Windows Release passed nine selected CTests. The scheduler and Remote
executables took 0.07 s and 0.03 s respectively both before and after at
CTest display precision. Use the service ticks to compare order.
`Scheduler.cpp` and `RemoteManager.cpp` stayed at 464 and 1,560 lines.
Their tests grew from 994 to 1,063 and 1,840 to 1,878.

#### Item 6 — GNS receive work

The [adapter contract](../CurrentArchitecture/RealGameTransport.md) now
bounds native payload reads by actual output capacity and resumes at the
next peer generation after saturation. `c3a48d804` added measurement only.
In eight paired allocation runs, `226aba0ff` reduced 2,084-byte allocations
on the polling thread from 18,640 to 9,320 for 9,320 delivered GRMT
requests. That removes 19,422,880 cumulative bytes of temporary allocation
in this sample. Validation still runs on the owned event. Native receipt
cleanup also covers exceptions. The copy change alone left the quiet
peer waiting as long as 25 polls.

After that check, `2c9cdc39f` bounded reads. Both production changes passed
14 selected Windows Release CTests and the pooled profile with 8,714 bytes
accounted for and none outstanding. The single-slot check also verifies
the receive counter during a 1,000-message burst. The adapter grew from
1,450 to 1,455 to 1,473 lines. Transport tests grew from 993 to 1,005,
session tests from 5,121 to 5,132 and the new probe adds 224 lines.

Eight matched triples alternated original and final order with copy-only
in the middle. Each run used two GNS loopback senders at a trusted test
rate of 16 MiB/s. Both uneven directions ran. All 9,320 payloads per build
and mode matched after release, in order. Columns below show original →
copy-only → bounded. Times are microseconds. First-call and whole-burst
sums exclude private timing hooks and reader sleeps. The separate lock
sample is an upper estimate from mutex acquisition to poll return, including
measurement and unlock. It includes callbacks, drain and close work.

| Requests / output slots | Peak native reads | First call p50 | Sum of calls p50 | Max lock estimate |
| --- | ---: | ---: | ---: | ---: |
| 8 + 1 / 128 | 9 → 9 → 9 | 35.2 → 33.4 → 34.5 | 35.2 → 33.4 → 34.5 | 52.4 → 55.9 → 59.6 |
| 192 + 1 / 128 | 193 → 193 → 128 | 182.4 → 156.4 → 109.3 | 185.4 → 159.7 → 156.2 | 270.4 → 292.4 → 222.2 |
| 192 + 1 / 8 | 193 → 193 → 8 | 162.5 → 161.8 → 13.4 | 266.5 → 279.3 → 292.8 | 233.6 → 254.3 → 85.4 |
| 192 + 192 / 128 | 384 → 384 → 128 | 398.2 → 383.9 → 119.1 | 408.2 → 393.8 → 373.9 | 647.6 → 503.9 → 237.7 |

With eight slots, readers slept 1 ms between calls. The quiet peer's
worst first delivery from polling start fell from poll 25 to 2 and
36.03 to 1.60 ms. Over 400 polls per arm, uninstrumented p99 fell
from 214.7 to 54.7 µs. Instrumented drain p99 fell from 193.2 to 27.6 µs
and the lock estimate from 196.7 to 32.1 µs. Mutex wait stayed below
1 µs on this isolated host. Peak adapter backlog fell from 185 payloads
to zero after return. Delaying the reader still costs time. Including
the deliberate initial wait, native-ready age p99 rose from 59.19 to
70.57 ms and adapter residence p99 fell from 34.37 to 0.017 ms. Per-event
combined age p99 rose from 69.54 to 70.57 ms, maximum fell from 91.01 to
72.60 ms. Keep the extra 26.3 µs median total polling work for the slow
burst visible. The ordinary nine-message maximum call rose from 43.4
to 64.0 µs in eight samples. Median process peak working set was
21.12 → 21.16 MiB. These are local fairness and work bounds only.

Reproduce with `gargantuan_game_session_tests --gns-poll-control` for
elapsed times, `--gns-poll-profile` for named counter and native event
samples and `gargantuan_gameplay_allocation_workload --gns-poll-profile`
for the separate size-filtered allocation count. The header ends with
each sender's first delivery poll and elapsed ns. Each poll row reports
wall ns, wait/hold/drain QPC ticks, reads, deliveries and allocations. Event
rows report zero-based dequeue poll, prior depth, ready µs and residence ns.

#### Minor validation B — Before Stage 3

**Functional checks passed. Performance tradeoffs remain.** Windows x64
Release compared the frozen `08c8c6a12` production tree with `2c9cdc39f`
using identical tests from `d62a3dfb9`. Sixteen simulated pairs and 12 GNS
loopback pairs reversed launch order equally. The existing 288 CTest
registrations retained their order, commands and properties. The new
`gargantuan_blockgrid_service` runs the simulation. Run
`gargantuan_blockgrid_session_tests --service-gns` separately on a quiet
host. All 39 selected CTests passed on the final build. Both direct GNS
profiles passed, with 8,714 pooled bytes retired and zero outstanding.

One player holds W. After 32 ordinary ticks the other client polls every
fourth tick. Each 96-tick phase changes 8,192 noncolliding cells three
times. In the independent phase only the slow client receives full-size
fragments. In the shared phase both do. The first draft incorrectly
compared a moving regional window with the entire field. The final
fixture grants both halves by trusted camera focus and verifies full
edited coverage and exact public bytes when each client is entitled to
them. It then retires the slow peer, checks a new server generation and
verifies a fresh edit on both surviving clients.

Each simulated run refused the slow peer's first grid message of the
independent phase on four successive steps. There was one attempt per
step. The same head succeeded four ticks after first refusal. The 25,375
queued reliable bytes drained in two steps of 16,854 and 8,521 bytes.
Peak accepted payload per peer per step was 16,854 bytes in simulation
and 16,625 on GNS. Both stayed at or below three messages, within the
24,576-byte and 16-message limits. Simulated runs matched work, including 124
ordered deliveries and 74 measured Character state callbacks apiece. Each
GNS run recorded one send rejection after client Stop, including on the
control. No live peer rejection, out-of-order reliable callback, stale
generation callback, dropped stale state on the moving client or missing
measured state occurred. All three Players were removed at teardown.

Times below run from successful server handoff to the first line of client
message handling for each GCHR state frame on the moving client. They
include the fixture's observation and polling costs. They do not measure
input consumption or presentation. Simulated time advances by 16 ms
without sleeping. GNS sleeps 3 ms per exchange. Interpret tick counts
using those fixture schedules.

| Callback ms, control → Stage 2 | Samples per build | p50 | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| Simulation, independent | 512 | 0.0705 → 0.0695 | 1.792 → 1.738 | 3.576 → 3.573 | 3.639 → 3.835 |
| Simulation, shared | 512 | 0.0694 → 0.0678 | 1.802 → 1.781 | 1.916 → 1.898 | 2.144 → 2.025 |
| GNS, independent | 384 | 8.037 → 8.040 | 9.992 → 10.044 | 11.560 → 11.510 | 11.899 → 12.875 |
| GNS, shared | 279 | 63.456 → 62.577 | 93.725 → 93.521 | 95.901 → 96.050 | 96.295 → 97.474 |

GNS p99 stayed at two ticks independent and 22 shared. Independent
maximum stayed at three ticks. The largest gap between consecutive
callbacks within that phase rose from four to five ticks. Shared gaps
reached 25 ticks on both builds. Maximum simulated lag stayed at one
and two ticks respectively. The server Character moved horizontally in
every phase. GNS mean displacement was 21.96 → 21.84 independent and
15.36 → 15.64 shared, with 24 throughout simulation.

For each step with a timed service, take the largest producer age from
scheduler enqueue through successful service. This includes earlier
blocked time and excludes work that has not yet reached service.
The blocked grid head is also timed from first refusal until acceptance.
Its simulated median was 2.057 → 2.053 ms.

| Oldest serviced message, ms | p50 | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: |
| Simulation, independent | 0.0150 → 0.0154 | 0.1692 → 0.1693 | 2.0555 → 2.0536 | 2.1726 → 2.1295 |
| Simulation, shared | 0.0175 → 0.0179 | 0.1597 → 0.1552 | 0.3186 → 0.3177 | 0.4053 → 0.3478 |
| GNS, independent | 0.0222 → 0.0227 | 0.0429 → 0.0470 | 0.1961 → 0.1956 | 0.2380 → 0.2103 |
| GNS, shared | 0.0179 → 0.0188 | 0.1723 → 0.1698 | 0.3401 → 0.3300 | 0.4228 → 0.3468 |

Ordinary mean server Step rose 0.52 µs in simulation and 2.30 µs on GNS.
The independent and shared GNS mean deltas changed sign on the reversed
repeat. Combined independent Step averaged 99.40 → 99.34 µs and shared
104.35 → 105.32 µs. GNS Step p99 was 0.306 → 0.300 ms independent and
0.411 → 0.421 ms shared. Median process peak working set was
32.58 → 32.82 MiB simulated and 34.68 → 34.37 MiB on GNS.
`BlockGridSessionTests.cpp` grew from 429 to 653 lines. The test-only
transport and trace add 173 and CTest registration adds two.
Across Stage 2, changed production files total 6,115 → 6,208 lines and
C++ tests and fixtures 9,326 → 10,128.

The [shared connection delay](../../KNOWN_ISSUES.md) remained open.
The checkpoint measured from successful server handoff to callback.
Stage 3 separated the phases before considering any policy change.
This two-peer exercise gives no scale or release guarantee.

### Stage 3 — Share equivalent projection preparation

**Item 7. A server pass can reuse one immutable public grid manifest
across equal views.** This saved work for observers with the same view.
In the checkpoint B simulation, the moving player and the slow receiver
had no matching requests to reuse. The shared-connection delay remains
[open](../../KNOWN_ISSUES.md).

#### Where the shared connection waits

Before changing production, `972e61b72` and `981d593ac` added two modes to
`gargantuan_blockgrid_session_tests`. Eight pairs on Stage 2 production
alternated `--service-gns` with `--service-trace-gns`. The trace uses
the existing private GNS observer on the moving connection. It checks
native message number, connection generation, exact accepted payload,
callback entry and handling completion. The status queries take locks.
The plain run provides a control at the original 3 ms sleep cadence.

| Character state, ms | Independent p99 | Shared p50 | Shared p95 | Shared p99 | Shared max |
| --- | ---: | ---: | ---: | ---: | ---: |
| Server send returned to client callback, plain | 10.951 | 61.845 | 93.134 | 95.486 | 96.724 |
| Same interval, traced | 10.888 | 63.049 | 93.812 | 96.461 | 97.403 |
| Send returned to estimated native receive | 6.925 | 59.801 | 90.958 | 93.917 | 95.086 |
| Received message age through decode | 5.592 | 3.006 | 5.530 | 5.974 | 6.141 |
| Post-decode observation to callback | 0.069 | 0.022 | 0.343 | 0.459 | 0.459 |
| Callback to handled, additional | 0.007 | 0.002 | 0.004 | 0.007 | 0.025 |

Subtracting GNS message age from the post-decode clock estimates when
the complete message became available natively. The first interval
includes sender service and transfer. There are no UDP timestamps.
Percentiles of separate phases cannot be added. Of 525 traced states,
256 were independent and 183 shared a connection with the grid.
The rest preceded the mixed phases.

The effective rate and both bounds read 262,144 B/s. The post-send
queue estimate tracked the shared pre-receive interval (Pearson
`r = 0.992`). All ten slowest shared callbacks had at least 21,643
pending reliable bytes, at least 90.24 ms before estimated receive
and at most 5.09 ms from there to callback. This points to service
behind bulk traffic. It cannot establish the contribution of each
transport phase or explain a separate PixelGrid stall. Delivery policy,
rate, wire format and scheduler order are unchanged.

#### What the server can reuse

`0ceb80079` preserves [per-peer window selection](../CurrentArchitecture/BlockGridStorage.md#multiplayer-cell-coverage).
It shares only the digest and immutable bytes, page ranges and coverage
after an exact match on live grid identity, membership, configuration,
public revision and complete coverage. Each recipient still resolves
its own grants and derives its own transfer and installation state.
Any asset binding takes the existing recipient-specific schema and pin
path. The one entry holds up to 65,536 bytes of vector capacity plus
fixed overhead. Larger valid windows bypass retention. It expires at
the end of the spatial pass. No receipt, placement or movement check
is shared.

[The projection fixture](../../tests/blockgrid/ProjectionWorkload.inl)
uses one or four simulated observers without controllers. Each edit
changes a dense 8,192-cell volume. Trusted camera origins select a
common or distinct distant marker. Each client verifies its marker,
public channel, occupied count, edited cells and installed coverage.
A client leaves after a common offer and before its first fragment.
Its replacement needs a new identity and fresh coverage.
[Regional tests](../../tests/blockgrid/BlockGridStreamTests.cpp)
also check public mutation, certified air, eviction, configuration,
reparenting, replacement in another world, expiry, a valid oversized
view, denied coverage and missing or stale asset pins.

Temporary counters on both builds measured the first server step of
24 edits after two warmups. Each pass counted its own repeated inputs.
With four equal views, 192 geometric selections included 144 repeats
across recipients. Coverage selection stays local because each controller,
camera and staged destination can change it. Most of the time was spent
on encoding and hashing. Manifest captures and hashes
fell from 96 to 24, occupied page records from 1,728 to 432 and
bytes hashed from 2,488,032 to 622,008. Mean time in µs per edit step
was 29.34 → 28.23 for geometric selection, 13.85 → 5.03 for page and
schema selection, 226.12 → 69.57 for encoding and 342.13 → 90.22 for
hashing. Main-thread scalar allocation requests averaged 459.3 → 291.3
and requested bytes 641,837 → 191,735. The largest prepared buffers
used 28,662 bytes. Neither the single observer nor the four different
views eliminated a capture. Their request counts and bytes matched.

A second temporary probe mirrored the rotated controller stream on
two independent subscriptions with separate replica worlds and epochs.
The control and first implementation each made 875 binding lookups and
44 exact footprint captures in 80 ticks across two grids. Four server
captures covered 42 page records and 62,404 bytes, with only two exact
cross-recipient repeats. Both controllers retained 75 continuous ticks
with no camera cancellation. Total captures including ordinary public
manifests fell from 84 to 64. Keep the existing per-recipient receipt
memoization. Adding a shared collision proof cache for two repeats
would also need separate invalidation evidence against #42.

#### Matched projection timing

Windows x64 Release, MSVC 19.51, Ninja, GNS enabled and Tracy disabled.
The control used `b881acb4c` production with the same timed fixtures
from `46778cc73`. The retained build was `0344763fe`. Counter probes were
absent. Launch order alternated. The exclusion criteria were competing
work, mean host use at or above 11.5% or VM use at or above 0.25 core.
All measured pairs passed. All in-run outliers remain in the data. The
following tables show baseline → candidate, pooled median and
nearest-rank upper percentiles unless stated otherwise.

| Server Step immediately after edit, ms | p50 | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: |
| Four equal views | 0.6793 → 0.2514 | 0.7743 → 0.3432 | 0.8233 → 0.3914 | 1.2399 → 0.4502 |
| Four distinct views | 0.6970 → 0.6987 | 0.7891 → 0.7700 | 0.8747 → 0.8035 | 1.0872 → 1.2231 |
| One observer | 0.1945 → 0.1973 | 0.2693 → 0.2695 | 0.2968 → 0.2949 | 0.3138 → 0.3085 |

Run `gargantuan_blockgrid_session_tests --projection`. The 12 pairs
and eight reversed confirmation pairs gave 480 edit steps per case
per build. Four equal views were faster in 20/20 paired medians
and saved a mean 0.417 ms over each ten-step edit cycle. Their
steady step median moved from 23.8 to 24.6 µs. The extracted pass
was slower on 19 of 20 steady-step medians for equal views. Distinct
and single edit steps improved in only seven and six pairs. Those
ten-step cycles cost an extra 2.37 and 6.38 µs on average. Median
process peak working set was 38.97 → 39.27 MiB and peak commit
34.39 → 34.29 MiB. Accept this small overhead for the common-view
win. No improvement is established for differing views.

### Final qualification

#### Checkpoint B replay and paced movement

We repeated `--service` and `--service-gns` for 12 pairs each and
`--service-paced-gns` for eight. In the latter, only the two mixed
windows use cumulative 16.667 ms deadlines for 96 ticks each. The
slow peer still polls every fourth tick. The moving peer holds W.
Independent means only the slow peer gets bulk edits. Shared means
the moving peer also gets them. The grid is noncolliding.

| Server send returned to Character callback, ms | p50 | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: |
| Simulation, independent | 0.069 → 0.070 | 1.749 → 1.754 | 3.375 → 3.481 | 3.705 → 3.566 |
| Simulation, shared | 0.068 → 0.069 | 1.764 → 1.762 | 1.900 → 1.858 | 1.946 → 1.942 |
| GNS, independent | 8.015 → 8.000 | 10.113 → 10.017 | 11.710 → 10.887 | 12.697 → 12.627 |
| GNS, shared | 61.063 → 62.402 | 93.454 → 94.054 | 95.531 → 96.117 | 96.737 → 96.820 |
| Paced GNS, independent | 16.585 → 16.595 | 17.830 → 18.248 | 20.904 → 21.117 | 21.723 → 21.290 |
| Paced GNS, shared | 16.626 → 16.611 | 67.308 → 67.752 | 83.728 → 83.765 | 84.009 → 84.893 |

Each simulated run held the grid head through four refusals, serviced
it after a median 2.072 → 2.025 ms and delivered 124 ordered messages
and 74 measured states. Maximum accepted per-peer work was 16,854
bytes and three messages within the 24,576-byte and 16-message limits.
Every GNS run recorded one rejection after Stop. No live rejection,
stale callback, missing measured state or order failure occurred.
Clients converged and the replacement rejoined. GNS traffic varies
with progress. The moving peer received 81,476 grid bytes in the
shared paced window on all eight controls and six of eight retained
runs. The other two received 130,805 and 155,271. Both still converged.
In the simulated independent and shared windows the two peers made
14 and 12 manifest captures respectively, with no cross-peer repeats.
The preparation win requires a common view.

Neither build missed a pre-wait deadline or ran past the next target
over 1,536 paced mixed ticks per build. Shared server Step p99 was
0.447 → 0.411 ms. Maximum start lateness was 2.66 → 2.78 ms.
The sessions accepted 2,970 → 2,968 Character commands across both
peers. This is separate from fresh input consumption by an individual
controller.

| Longest run without horizontal change | Independent ticks | Shared ticks | Longest shared gap between changes, ms |
| --- | ---: | ---: | ---: |
| Authoritative Character | 1 → 1 | 1 → 3 | 34.84 → 66.16 |
| Client simulation transform | 2 → 2 | 7 → 6 | 132.68 → 118.82 |
| Client presentation transform | 3 → 3 | 7 → 6 | 132.68 → 118.82 |

A change requires at least 0.00001 units within one tick. Gaps compare
the end times of changing ticks within the same window. The moving
Character advanced at least 23.4 units authoritatively in each window.
The retained run with the largest grid volume had three unchanged
server ticks (209–211). Each accepted one command across the session
and no grid bytes for the mover. Presentation still advanced on all
three. An earlier control also had a three-tick pause. These maxima
do not establish a motion fix or a new repeated failure. The samples
exclude physical display latency.

#### Serial 40-peer control

The [possession fixture](../Validation/GameplayFoundation7.md#extended-possession-scaling)
runs a server and 40 headless clients in one process. Each run has
180 warmup and 3,000 measured frames. Spatial streaming is disabled.
These figures measure a serial harness. They exclude independent client
machines, WAN transit and display latency.

The first implementation (`e5586ed8f`) retained the repeated-view
benefit but raised deadline GameSession p99 from 1.072 to 1.164 ms
in four preliminary pairs. We made one adjustment. `0344763fe`
moved ordered connection traversal and the manifest lifetime from
`Step` into `PumpGridPass`. The session still reacquires each peer
after a call that could retire it. We compared Stage 2, the first
implementation and the extracted pass in all six launch orders under
each GNS pacing mode. The original slowdown varied across runs.
Deadline GameSession p99 was 1.133, 1.097 and 1.080 ms respectively.
Relative p99 was 1.180, 1.305 and 1.123 ms. The extracted pass beat
Stage 2 on this metric in 11 of 12 comparisons. Keep the narrower
lifetime. The inactive grid path and varying maxima make a general
network speedup claim unwarranted.

Run `gargantuan_gameplay_allocation_workload --generic-possession-scale`
with `sim 40 3000 off`, `gns 40 3000 on deadline` and
`gns 40 3000 on relative`. The simulation used two pairs. The GNS
rows use all 18,000 frames per build and mode, except the first interval
in each run. Packet timing samples every 32nd sequence. Each GNS mode per build
joins 22,560 client scheduler admissions to fresh authoritative input
consumption and 118,128 pose handoffs to client transform application.
The latter measures simulation state. The paced grid fixture above
measures presentation separately.

| Server or end-to-end interval, ms | p50 | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: |
| Simulation Engine | 0.210 → 0.211 | 0.238 → 0.237 | 0.355 → 0.342 | 0.606 → 0.630 |
| Simulation GameSession | 0.312 → 0.312 | 0.536 → 0.536 | 0.582 → 0.579 | 4.591 → 4.611 |
| Deadline Engine | 0.295 → 0.296 | 0.432 → 0.415 | 0.574 → 0.570 | 0.785 → 0.773 |
| Deadline GameSession | 0.469 → 0.465 | 0.835 → 0.802 | 1.133 → 1.080 | 7.697 → 5.295 |
| Deadline input → consumption | 15.854 → 15.776 | 17.300 → 17.188 | 17.723 → 17.623 | 18.479 → 18.264 |
| Deadline pose → application | 16.820 → 16.939 | 18.548 → 18.631 | 19.251 → 19.471 | 21.982 → 20.507 |
| Deadline frame interval | 16.603 → 16.611 | 18.470 → 18.426 | 20.086 → 20.013 | 66.751 → 66.276 |
| Relative Engine | 0.298 → 0.299 | 0.453 → 0.432 | 0.587 → 0.579 | 1.627 → 0.725 |
| Relative GameSession | 0.461 → 0.461 | 0.842 → 0.819 | 1.180 → 1.123 | 5.250 → 7.776 |
| Relative input → consumption | 18.888 → 18.890 | 20.369 → 20.393 | 21.821 → 21.663 | 23.852 → 23.788 |
| Relative pose → application | 20.095 → 20.158 | 22.302 → 22.751 | 24.018 → 24.034 | 25.322 → 25.302 |
| Relative frame interval | 19.706 → 19.662 | 22.062 → 21.803 | 23.547 → 23.482 | 77.519 → 99.862 |

All GNS runs admitted 120,000 inputs, committed 120,000 motion
updates and applied 628,660 poses. Every authoritative entity moved
independently. Relative pacing consumed every input. With cumulative
deadlines, work reached the wait late 19 → 18 times. Both builds
coalesced 120 inputs per run and consumed 119,880 fresh inputs, with
at most three consecutive ticks without a fresh consumption across the
cohort. Held input can still drive motion. No sampled events overflowed
and no malformed, unauthorized, stale or expired inputs were reported.

In every GNS run the worst server session step was frame index 732.
Client structural application peaked at index 733, followed by the
longest interval at 734. Relative maximum aggregate apply across the
serial clients rose from 53.88 to 72.62 ms. The largest individual
apply rose from 2.16 to 2.81 ms. Keep this outlier and the higher
relative session maximum visible. The first implementation reached
91.39 ms aggregate and a 118.75 ms frame. No per-client stall of that
length was measured.

| Process and server allocation metrics | Scalar requests per step, mean | Requested bytes per step, mean | Median peak working set, MiB | Median peak commit, MiB |
| --- | ---: | ---: | ---: | ---: |
| Simulation | 3,446.9 → 3,446.9 | 180,598 → 180,598 | 146.68 → 147.40 | 158.31 → 158.51 |
| Deadline | 3,299.7 → 3,299.8 | 178,117 → 178,128 | 173.00 → 172.95 | 188.87 → 188.50 |
| Relative | 3,305.2 → 3,305.2 | 178,595 → 178,594 | 172.35 → 172.52 | 188.57 → 188.66 |

Request counts cover scalar C++ allocation on server Main phases.
Process peaks include the headless clients and, in GNS mode, the
diagnostic buffers. The two pacing modes have different wait rules.

#### Previous regression controls

The six `--replica-graph` scenarios ran for eight pairs each in
`gargantuan_game_session_tests` and `gargantuan_gameplay_allocation_workload`.
Structural bytes, journal lag, retries, Remote counts, registrations and
scalar allocations matched tick for tick, with no stale delivery.
The following intervals run from the structural callback to the later
Character callback in the same poll.

| Callback interval, ms | p50 | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: |
| Bulk only | 0.757 → 0.749 | 0.818 → 0.785 | 0.837 → 0.805 | 1.030 → 0.822 |
| Mixed | 0.752 → 0.748 | 0.785 → 0.786 | 0.802 → 0.804 | 0.829 → 0.827 |
| Bulk, allocation tracking | 0.761 → 0.761 | 0.809 → 0.816 | 0.903 → 0.837 | 0.980 → 0.942 |
| Mixed, allocation tracking | 0.758 → 0.758 | 0.805 → 0.786 | 0.824 → 0.809 | 1.122 → 1.096 |

Bulk p99 fell in seven of eight ordinary pairs and three of eight
allocation pairs. Mixed p99 fell in four and five respectively.
Across the earlier control and first implementation, ordinary bulk
p99 had risen from 0.867 to 1.017 ms and its maximum from 0.988 to
1.290 ms. Keep those outliers in the record. There was no consistent
change across both harnesses.

Four pairs of `--gns-poll-control` and `--gns-poll-profile` retained
the 8/128 event bounds. Both peers were serviced by the second poll.
The allocation control counted one payload allocation per delivery
(4,660 each). In the eight-slot case the latest first service across
the peers took 2.050 → 1.541 ms plain and 2.077 → 1.536 ms observed.
Wall times include the fixture's between-poll wait.

Four paired repetitions of the property, transaction, incremental,
full baseline and journal workloads matched all 876 work records.
For 1,025 objects, one changed Part property took 9.397 → 9.330 ms
median. With 8,193 objects, the first reparent took 31.26 → 27.77 ms
and removal of 32 took 32.83 → 29.96 ms. These small samples still
expose the whole-world preflight cost. Stage 3 leaves it in place.

#### Scope and final review

| Changed lines in Stage 3, physical source | Before | After |
| --- | ---: | ---: |
| `BlockGridPeer.cpp` | 522 | 550 |
| `BlockGridPeer.hpp` | 87 | 99 |
| `GameSession.cpp` | 4,026 | 4,033 |
| Main session `Step` within that file | 219 | 213 |
| Production total, three files | 4,635 | 4,682 |
| `BlockGridServiceTrace.hpp` | 173 | 272 |
| `BlockGridSessionTests.cpp` | 653 | 699 |
| `BlockGridStreamTests.cpp` | 140 | 226 |
| `ProjectionWorkload.inl` | 0 | 140 |
| Grid instrumentation and tests, four files | 966 | 1,337 |
| `GnsAckCycleFixture.hpp` | 473 | 479 |
| `ReliableServiceFeedbackFixture.hpp` | 750 | 765 |
| Test total, six files | 2,189 | 2,581 |

Across all stages from `d402e06b0`, the 23 changed C++ production
files total 15,374 → 16,039 lines and the 16 changed C++ test
and fixture files 18,426 → 20,465. These counts exclude documentation,
CMake and temporary profiling probes.

Windows Release passed 44/44 selected CTests on the pre-change production
tree and on `0344763fe`. All 289 registered cases kept their commands,
properties and order. The 11 directed checks on the retained build also
passed. These covered byte admission, late handoff, Remote retirement,
relevance, Character retirement, replica graph, two reliable profiles,
native timing, equal and differing projections and paced service.
The pooled profile retired all 8,714 created bytes with zero terminal
or outstanding bytes. Test setup initially omitted explicit session
limits, and the new regional test had an ambiguous `Write`. Both harness
errors were corrected before acceptance.

The [Character loss test](../../tests/CharacterNetworkingTests.cpp)
uses seeded loss, duplication and reorder and verifies convergence
and teardown. The simulator tests preserve reliable order under
unreliable loss. Authentication, grant checks, replica rollback,
reentrancy, removal and callback retirement ran in separate tests.
The exact-payload shared-connection trace assumes lossless delivery.

Linux x86-64 used Clang 19.1.1, ASan with leak detection and UBSan
in a loopback-only container. With `0344763fe`, 37 of 39 CTests passed.
`gargantuan_real_transport` and `gargantuan_gns_failed_send_retry_safety`
stopped on UBSan virtual pointer checks while enabling simulated packet
loss. Both failures reproduced on `b881acb4c` at the same two fixture
lines. The pinned GNS library builds without RTTI. The test executable
retains RTTI and full sanitizer instrumentation.

`80b3b0dda` switched all 14 fault settings and cleanup calls in the
[feedback](../../tests/ReliableServiceFeedbackFixture.hpp) and [ACK
cycle](../../tests/GnsAckCycleFixture.hpp) fixtures to the adapter's
[flat GNS API](../CurrentArchitecture/RealGameTransport.md). Retry passed.
The feedback test then reached another virtual call across the same
boundary when opening its native socket pair. `3a52235ac` switched that
fixture's 12 socket calls to the equivalent flat operations. Arguments,
fault levels, assertions, runtime and sanitizer settings stayed unchanged.

The corrected Linux run passed 39/39 selected CTests, three more
transport cases (packet tail, four-grant safety and mixed traffic)
and the projection, ordinary GNS, traced GNS and paced GNS scenarios.
No sanitizer finding remained in these runs. The repository's
`GARGANTUAN_GNS_UPSTREAM_UBSAN_COMPAT` settings stayed confined to
the pinned dependency. Linux results cover correctness only.

Windows Release passed all 11 CTests linked to the rebuilt transport
executable after each fixture change. Three were part of the original
44. Across the 52 distinct Windows cases, these were the only 11
affected by the final two test commits. The timed production sources
and grid workloads are unchanged from `0344763fe`.

**Stage 3 closeout at `0876fdb08`, before the shared-connection follow-up.**

- Keep application validation and rollback, membership retirement,
  structural acceptance boundaries, demand-limited receive and bounded
  identical-view preparation. The [scheduler contract](../CurrentArchitecture/NetworkSchedulerContract.md)
  still distinguishes local admission, transport acceptance and peer
  installation. No authority, callback eligibility, public API, wire
  format or delivery guarantee changed in item 7.
- Keep collision proofs, grant checks, ordered service and per-peer
  limits independent. The follow-up measures pending reliable bytes,
  Character delay and time to complete the edit together. Follow the [reliable service envelope](../CurrentArchitecture/NetworkingReliableServiceEnvelope.md)
  decision on supported rate and oversized groups before changing
  service policy. The data do not justify a new lane or a higher rate.
- Keep whole-world preflight and serial-client spikes visible. Any
  narrower preflight needs the same live setters, observer ordering,
  identity, rollback and recovery proofs.
- At Stage 3 closeout, the remaining integration check was #42 at
  `516bcad13`, covering transfer continuation and movement admission.
  Keep the motion challenge after the last grid fragment, after
  reacquiring the live peer. Preserve the old source revision when a
  supplemental transfer finishes against an unchanged controller
  rectangle. Revoke changed footprints and require both live proofs.
  The Stage 3 measurements exclude the combined sources. Neither
  physical multi-host nor public multiplayer Player qualification
  follows from these results.

## Shared-connection grid admission

**Scope.** Local follow-up to the retired plan. The parent `0876fdb08`
remains frozen. `40132bd53` carries the changes from movement PR #42
(`37ff62945`, landed on main at `516bcad13`). This is the baseline
for both arms. The current grid still runs before the motion challenge,
with a live peer lookup between them. The staged lane uses its own
grant. A supplemental refresh can finish against an unchanged controller,
retaining the old source revision until the latest edit is sent.
A replacement requires the exact live installation before movement.
Neither comparison uses pre-#42 movement as a control.

**Localization.** On Windows Release, eight pairs alternating untraced
and traced runs reproduced the original 3 ms sleep plus work fixture.
The moving peer's independent / shared Character callback p99 was
10.543 / 95.750 ms normally and 11.321 / 96.177 ms with tracing.
All 538 traced states saw the same fixed 262,144 B/s send rate.
Of 195 shared states, the slowest ten each had at least 21,643 pending
reliable bytes at the sender. Transport acceptance to estimated native
receive took at least 90.483 ms there. Completed-message residence plus
callback dispatch took at most 4.861 ms. The native interval correlated
with the GNS queue estimate (Pearson r = 0.995). It includes packet
transit and reassembly. These are same-host measurements without packet
timestamps.

`b9df310c3` adds timing for each edit and both replicas. Four alternating
pairs with the original and extended fixtures measured 97.665 and
96.364 ms shared p99 on identical production code. Every comparison
below uses the same extended service fixture. A first observation checks
two cells unique to the edit. Each convergence barrier compares the
entire public field and requires its replica coverage. The slow client
polls every fourth mixed tick. It polls normally during drain.

### Rejected pacing policies

The application can submit a whole literal before GNS sends it. Slowing
that submission can extend a transfer across a grant change. A client
can also receive a final fragment and its revocation in a single Poll.
The client must retire the transfer before the next Step can publish it.

| 3 ms sleep plus work, six alternating pairs | Shared callback p99, ms | Moving client observed edits | Eight-edit drain, ms, four other pairs |
| --- | ---: | ---: | ---: |
| Two intervals of pending work, `3ea9d578f` | 96.58 → 42.89 | 16/18 → 6/18 | 885 → 957 |
| One nominal interval per step with four intervals of pending work, `9049d6594` | 95.00 → 75.26 | 14/18 → 7/18 | 890 → 921 |

Both converged. Both lost too many intermediate edits. A separate
test-only observer matched the second design's sends to arrivals by
transfer serial and connection. Of 18 large moving-client offers
in four accelerated runs, seven were canceled before completion.
Six more had the last fragment and Forget in the same poll. In four
60 Hz runs all 24 large offers finished without cancellation during
the equivalent window. These offers include repeat views. Each window
edits the field three times. The two counts measure different things.

The selected policy uses the actual service interval. The bound
ServerHost advances its deadline by 16,667 µs, then can run catch-up
steps without waiting. The fixture with a 3 ms sleep advances simulated
movement much faster than wall time. Retaining its original fragment
size protects short grants. Reliable messages can arrive
in order while an intermediate edit stays unpublished. An invalidated
view must remain unavailable even if its bytes have arrived.

### Retained admission and primary controls

The measured build at `c74fc14dc` uses [elapsed service capacity](../CurrentArchitecture/BlockGridStorage.md#grid-fragment-admission)
before accepting new literal bytes. On the inherited 256 KiB/s link
a 16,667 µs turn normally offers 4,369 bytes. On a fast catch-up turn
below 2 KiB of service capacity the original maximum remains available.
Missing rate or pending-byte telemetry also retains the original maximum.
The 2 KiB cutoff is a local heuristic and establishes no supported
link-rate floor. This changes no delivery mode, GNS setting, queue owner,
hard limit or wire representation. The appended native
[rate statistic](../CurrentArchitecture/NetworkingContracts.md#limits-and-statistics)
requires a rebuild for C++ consumers. There is no Luau API change.

Paired Windows Release runs alternate order on one reserved worker. Each
run uses 32 ordinary ticks, 96 ticks with only the slow client receiving
the bulk edit and 96 ticks with both clients receiving it. The three
edits per window each replace 8,192 cells. The moving client continues
to send input. Pacing uses cumulative deadlines only for the two mixed
windows. The table reports transport send return to moving-client
Character callback in ms, pooled across states in each window. Times
use the median and nearest-rank p95 and p99. Max is the worst sample.

| Workload | Pairs | States | Median | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Independent, 3 ms sleep plus work | 12 | 384 → 384 | 8.18 → 8.08 | 9.70 → 9.80 | 11.54 → 11.04 | 12.56 → 12.73 |
| Shared, 3 ms sleep plus work | 12 | 288 → 287 | 60.82 → 60.35 | 94.02 → 93.70 | 96.84 → 96.61 | 97.99 → 97.64 |
| Independent, 60 Hz | 8 | 256 → 256 | 16.54 → 16.55 | 17.63 → 18.11 | 20.04 → 21.49 | 21.07 → 22.09 |
| Shared, 60 Hz | 8 | 255 → 256 | 17.09 → 16.63 | 67.28 → 17.79 | 83.67 → 33.34 | 85.02 → 34.21 |
| Shared, 16 MiB/s and 3 ms sleep plus work | 6 | 192 → 192 | 8.54 → 8.51 | 10.22 → 10.17 | 10.76 → 12.25 | 12.21 → 13.20 |

Shared p99 improved in all eight 60 Hz pairs. The largest gap between
callbacks fell from 117.64 to 67.59 ms. The longest gaps between
horizontal changes were 35.06 → 41.06 ms on the server, 132.22 → 72.60 ms
in the client simulation and 132.22 → 84.74 ms in presentation. The
longest unchanged runs were 1 → 1, 7 → 3 and 7 → 4 ticks. Neither build
missed or overran a paced deadline across 1,536 mixed turns per arm.
Shared server Step p99 was 0.365 → 0.373 ms. Median peak process working
set was 34.69 → 34.96 MiB and median peak commit 27.16 → 27.63 MiB.

Each paced client observed 24/24 shared edits. Median edit delay was
134.21 → 134.10 ms on the mover and 133.63 → 133.66 ms on the slow
reader. Including the final drain, the mover's median shared traffic
rose from 105,425 to 106,133 grid bytes for the same 102,403 literal
bytes. The slow reader used 75,864 → 76,572 grid bytes. This is a
framing cost. The largest observed per-peer submission in a measured
paced tick fell from 16,625 to 4,987 bytes. Full fragments can still
appear outside the timed windows.

**Residual accelerated behavior.** Shared latency at 3 ms plus work
remains close to 96 ms. The mover observed 32/36 → 28/36 intermediate
and final edits in the primary test, 16/24 → 18/24 in separate native
traces and 20/24 → 23/24 before the bulk drain. The slow reader observed
all shared edits in these arms. All final barriers converged. These
counts vary with the timing of the footprint change, revocation and
client poll. The accelerated run provides no evidence for an improvement
in intermediate edit delivery.

Eight separate pairs admitted the next dense edit only after both
clients verified the preceding one. At the original cadence each client
observed 64/64 edits. Median time for eight edits was 886.27 → 886.80 ms
with 198,648 literal bytes per peer, or 218.89 → 218.76 KiB/s. The
16 MiB/s control completed 48/48 per client in six pairs, taking
245.82 → 247.72 ms per eight edits. This includes complete application
barriers and does not measure raw link saturation.

In eight simulation pairs the blocked head was refused four times,
recovered after a median 2.046 → 2.056 ms and retained its bytes and
order. Each arm delivered 124 reliable messages and 74 measured states
per run. The observed peak of 16,854 bytes and three messages stayed
inside the 24,576-byte and 16-message per-peer turn limits. One simulation
pair exceeded the VM load cutoff and was excluded and repeated. Each
GNS run recorded one submission rejection after Stop. No live rejection,
stale callback, missing measured state, failed final barrier or old peer
reuse occurred.

### Sustained service and repeatability

`3acc47286` extends only the test. To reproduce the comparisons,
run `gargantuan_blockgrid_session_tests` with each switch on the
same test source over the two production pins. The primary timings
use the service fixture at `b9df310c3`. The confirmation and steady
timings use the extended fixture from `3acc47286` over the same two
production revisions. Each of the following values comes from a new
process per arm. Compare within rows.

| Mode | Pairs | Moving peer outside bulk p99, ms | Shared p99, ms | Shared maximum, ms | Mover observed edits |
| --- | ---: | ---: | ---: | ---: | ---: |
| `--service-steady-gns`, traced 60 Hz | 8 | 21.39 → 20.62 | 83.92 → 32.82 | 84.41 → 33.78 | 24/24 → 24/24 |
| `--service-paced-gns`, ordinary 60 Hz | 6 | 21.60 → 20.70 | 84.24 → 33.83 | 84.82 → 34.81 | 18/18 → 18/18 |
| `--service-gns`, 3 ms sleep plus work | 6 | 11.08 → 10.56 | 94.96 → 95.31 | 95.02 → 96.43 | 17/18 → 14/18 |
| `--service-headroom-gns`, 16 MiB/s | 6 | 12.58 → 12.12 | 12.15 → 12.06 | 12.21 → 12.22 | 18/18 → 18/18 |

The 60 Hz improvement held in all 22 pairs across the primary,
confirmation and traced runs. Both clients saw all 66 shared edits in
both builds. No paced turn missed its deadline. The server reported zero
scheduler reliable bytes left after every measured turn in those runs.
This counter excludes work still with the producer or already at GNS.
At shared Character acceptance the traced pending reliable p99 fell from
20,064 to 4,743 bytes. The GNS queue
estimate p99 fell from 73.41 to 17.27 ms. Acceptance to estimated
native receive p99 fell from 78.61 to 18.06 ms. Receiver residence
p99 rose from 14.02 to 15.76 ms. Callback dispatch p99 was
0.338 → 0.345 ms. These phase percentiles are separate observations.
The traced shared server Step p99 rose from 0.395 to 0.419 ms, while
the second ordinary paced series measured 0.420 → 0.367 ms. Small
independent and high-rate p99 differences changed direction on repeat.

In 18 pairs the server sent exactly 102,403 literal bytes to the mover
in each arm. The smallest paired reduction in shared callback p99 there
was 48.61 ms. With about 32 samples per run that individual p99 is the
maximum. In the other four pairs the mover received a different amount
of content, with 151,335 literal bytes in one baseline run and three
candidate runs. Across all 22 pairs the mover's grid traffic rose 4.96%
(2,369,196 → 2,486,824 bytes). This includes different views as well
as framing. The slow reader had identical literal volume in every pair
and 0.94% more grid bytes overall. Grid totals count encoded GBGS
messages before reliable service and transport headers.

The steady mode also keeps the eight sequential full-field barriers
on a 60 Hz clock. Each peer received 64/64 edits without cancellation.
Median time per eight edits was 1,072.4 → 1,072.1 ms, about 7.46
verified edits/s. Per peer this carried the same 198,648 literal bytes,
180.90 → 180.95 KiB/s. Median grid bytes increased from 202,304 to
204,192, with 16 → 48 literal fragments. The worst edit took
136.30 → 136.03 ms. The throughput measurement includes both client
barriers and excludes transport headers from the literal byte count.

Keep the faster-than-real-time case open. Across the two ordinary
accelerated series the moving client observed fewer shared edits
(49/54 → 42/54). Seven pairs showed fewer, seven the same and four
more. The final edit always arrived. In the separate accelerated native
trace and pre-drain series the direction reversed (36/48 → 41/48).
The two ordinary series had identical aggregate size counts in both
arms for measured turns with over 1 KiB of shared grid submissions to
the mover. Client visibility can still change across a poll boundary.
Only the final complete view is checked at each mixed barrier. Retain
revocation and track edit visibility explicitly in future scheduling work.

### Change size and safety checks

Physical lines in edited production and test files, including blanks.
The left column already includes #42. The totals cover only changed
files in each category.

| Source | Before | After |
| --- | ---: | ---: |
| `include/gargantuan/network/Statistics.hpp` | 23 | 25 |
| `src/network/Statistics.cpp` | 11 | 12 |
| `src/network/GameNetworkingSocketsTransport.cpp` | 1,473 | 1,475 |
| `src/network/GameSession.cpp` | 4,037 | 4,056 |
| `src/network/BlockGridPeer.hpp` | 114 | 119 |
| `src/network/BlockGridPeer.cpp` | 613 | 647 |
| **Production** | **6,271** | **6,334** |
| `tests/GameNetworkingSocketsTransportTests.cpp` | 1,005 | 1,008 |
| `tests/NetworkingContractsTests.cpp` | 264 | 266 |
| `tests/blockgrid/BlockGridServiceTrace.hpp` | 272 | 292 |
| `tests/blockgrid/BlockGridSessionTests.cpp` | 699 | 791 |
| `tests/blockgrid/BlockGridStreamTests.cpp` | 226 | 283 |
| **Tests** | **2,466** | **2,640** |

Counting the movement integration as well, the edited files from
`0876fdb08` through `3acc47286` total 6,393 → 6,549 production lines
and 3,234 → 3,460 test lines. Independently applying the Stage 3 stack
to `516bcad13` in a temporary index gave the same implementation,
tests and build inputs as `40132bd53`. The local branch is single-parent.
It does not incorporate unrelated roadmap changes from main.

The regional stream tests exercise missing telemetry, ample headroom,
saturating subtraction, idle progress, zero allowance, refusal and retry
with the same cursor, partial accepted prefixes and revocation. The
transport tests verify positive optional rate reporting. The original
simulation, `--service-gns`, `--service-trace-gns`, `--service-paced-gns`,
`--service-drain-gns`, `--service-headroom-gns` and `--service-steady-gns`
cover separate observation and service conditions.

### Serial 40-client regression controls

The 40 headless clients run serially on the same host. Spatial content
is disabled, so these runs cannot measure grid admission or predict
multi-host capacity. Each process used 3,000 ticks. The command
`gargantuan_gameplay_allocation_workload --generic-possession-scale`
used `sim 40 3000 off` for two pairs, then `gns 40 3000 on deadline`
and `gns 40 3000 on relative` for four pairs each. Order alternated
within each series. The same gameplay fixture ran over `40132bd53`
and `c74fc14dc`. Cumulative deadlines and a fixed wait after work
produce different frame intervals.

The GNS rows pool 12,000 ticks per mode and arm, excluding each first
interval. Every 32nd sequence was sampled. Per mode and arm, 15,040
input and 78,752 pose samples linked scheduler acceptance to fresh
authoritative consumption and client transform application respectively.
The pose measurement ends at simulation state. Requests below are mean
scalar C++ allocations on the server Main phases. Memory is the median
process peak including clients and sampling buffers.

| Serial clients, ms | Median | p95 | p99 | Max |
| --- | ---: | ---: | ---: | ---: |
| Initial simulation Engine | 0.210 → 0.211 | 0.236 → 0.241 | 0.353 → 0.354 | 0.517 → 0.477 |
| Initial simulation GameSession | 0.310 → 0.314 | 0.531 → 0.537 | 0.574 → 0.608 | 4.668 → 4.593 |
| Deadline Engine | 0.296 → 0.296 | 0.427 → 0.430 | 0.578 → 0.578 | 0.742 → 0.791 |
| Deadline GameSession | 0.469 → 0.466 | 0.820 → 0.819 | 1.147 → 1.136 | 5.764 → 5.157 |
| Deadline input to consumption | 15.746 → 15.860 | 17.306 → 17.245 | 17.609 → 17.706 | 18.006 → 18.271 |
| Deadline pose to application | 16.949 → 17.247 | 18.769 → 18.900 | 19.686 → 19.927 | 21.523 → 20.910 |
| Deadline frame interval | 16.538 → 16.615 | 18.486 → 18.511 | 20.206 → 19.982 | 65.170 → 66.242 |
| Relative Engine | 0.299 → 0.299 | 0.436 → 0.439 | 0.583 → 0.586 | 0.737 → 0.803 |
| Relative GameSession | 0.463 → 0.460 | 0.814 → 0.822 | 1.134 → 1.149 | 7.876 → 5.121 |
| Relative input to consumption | 18.947 → 18.886 | 20.460 → 20.516 | 21.649 → 21.918 | 24.119 → 23.809 |
| Relative pose to application | 20.310 → 20.353 | 22.892 → 22.816 | 24.750 → 24.262 | 26.114 → 25.100 |
| Relative frame interval | 19.669 → 19.672 | 21.726 → 21.763 | 23.502 → 23.575 | 80.993 → 72.778 |

| Mode | Allocations per tick | Requested bytes per tick | Peak working set, MiB | Peak commit, MiB |
| --- | ---: | ---: | ---: | ---: |
| Initial simulation | 3,446.9 → 3,447.0 | 180,596 → 180,602 | 147.21 → 147.62 | 158.60 → 158.25 |
| Deadline | 3,299.5 → 3,299.5 | 178,100 → 178,092 | 173.08 → 173.60 | 188.81 → 189.06 |
| Relative | 3,305.2 → 3,305.2 | 178,594 → 178,594 | 172.78 → 173.19 | 188.85 → 188.49 |

All GNS processes accepted 120,000 inputs, committed 120,000 motion
updates and applied 628,660 poses. Every relative run consumed all inputs.
Every deadline run coalesced 120 inputs and consumed 119,880. The longest
gap without a fresh consumption was three → two ticks. The input check
reported no expiry, stale input, denial, malformed traffic or rate
limiting. No sampled events overflowed or went unmatched.

Both builds reached their slowest GameSession step at index 732, the
client structural work at 733 and the longest interval at 734 in every
run. The deadline workload reached the wait late 12 → 13 times across
the four runs. The extra miss at index 737 followed a 51.49 ms aggregate
apply over all 40 clients. The largest individual apply in that series
was 1.51 → 1.54 ms. Relative maximum aggregate apply was 57.45 → 50.59 ms
and maximum single-client apply 2.08 → 1.56 ms.

The initial simulation GameSession p99 rose in both pairs. Four
additional pairs using the same binaries measured 0.652 → 0.835 ms
pooled. Across all six pairs it was 0.619 → 0.665 ms, with three pairs
faster and three slower. The median paired difference was +0.009 ms.
The first repeat accounted for 94/182 baseline and 112/181 candidate
frames at or above each build's pooled session p99. It also had longer
client and Engine tails and met the load criteria, so it remains in
the results. Across the six pairs, p99 for total serial work rose from
3.55 to 3.89 ms. Each build consumed all 720,000 inputs and applied
3,772,050 poses. The source of the timing difference is unresolved.

GNS GameSession p99 fell in four deadline pairs and rose in three of
four relative pairs. Internal probes sample every eighth step. On steps
without those probes, GameSession p99 was 1.119 → 1.061 ms for deadline
and 1.079 → 1.107 ms for relative. Input p99 increased by 0.10 and
0.27 ms respectively. The active grid workload is the basis for the
admission decision.

### Verification and disposition

Windows Release with GNS and local SQLite passed the 44-test baseline
and the expanded 52-test candidate selection. Nine more direct checks
covered byte admission, late handoff, remote retirement, relevance
materialization, Character retirement, replica graphs, projection and
the two reliable-service profiles. The combined source also passed
39 Linux CTests plus the hybrid packet tail, four-grant safety and
hybrid mixed traffic tests under Clang 19 ASan and UBSan with leak
detection. The upstream GNS compatibility setting applied only to the
dependency. The Linux projection run and all six GNS service modes
passed separately. Linux timings are excluded from the comparisons.

On both systems the controller tests completed 75 continuous ticks with
nine supplemental offers and no camera cancellation. The paired test
acknowledged two installations, withheld one participant and rejected
the half-installed state. The blocked send, fresh identity, retirement
and convergence checks remained active. The scratch observer initially
failed to build without its own stream include. Only the observer was
corrected. Its timing does not enter the retained comparisons.

**Decision.** Keep the bounded change on this local branch for review.
It reduces shared delay under the measured 60 Hz conditions at a cost
in grid bytes. [Accelerated service remains open](../../KNOWN_ISSUES.md#networking--character-state-delay-when-a-peer-also-receives-bulk-grid-edits).
Future work should correlate authorized view changes with poll and
publication timing before trying smaller catch-up fragments. Preserve
revocation even when a revoked transfer has fully arrived. This work
does not qualify physical networks, change public Player distribution
or identify the cause of a PixelGrid stall.
