---
status: current
owner: networking
last_verified: 2026-10-21
related_code:
  - include/gargantuan/network/GameNetworkingSocketsTransport.hpp
  - src/network/GameNetworkingSocketsTransport.cpp
  - cmake/GameNetworkingSockets.cmake
  - tests/GameNetworkingSocketsTransportTests.cpp
  - tests/RemoteGnsTests.cpp
  - tests/CharacterNetworkGnsTests.cpp
  - tests/GameSessionGnsTests.cpp
related_adrs:
  - docs/src/content/docs/developing/networking-architecture.mdx
---

# Real game transport

## Current D03 non-real-time contract (2026-10-20)

`PooledServiceNonRealtime()` / Server `POOLED_SERVICE` select
`POOLED_CORRECTNESS_V1`, with separate native capacity and exact ACK retention.
The supported Server composition uses one exclusive native-worker domain and
actual DATA arbitration; standard native flags are still explicit constructor
state. `PooledService(false)` / Server `POOLED_SERVICE_LEGACY_V1` retain the old
strict profile as a safe fallback. A latency-compatibility requirement rejects
the non-real-time profile. No client preference or handshake grants this policy.

Timing flags and maxima remain observable, but elapsed time alone cannot make
the new ledger unhealthy, deny future eligible service or forgive ownership.
Counter, chronology, generation, reference, FIFO and resource violations remain
fatal. Native completion returns only execution capacity; ACK/verified terminal
purge returns retention. Existing21/3-MiB/s nested DATA allocation and bounded
class/request rotation preserve algorithmic service under continuing execution.
The100/150ms,37.3243865966796875ms and50ms values remain diagnostic targets.

The existing packaged session test composes worker/arbitration in distinct
Server/Player processes; shared-process workload adapters retain their compatibility
topology. Physical Farm mode requires the explicit legacy profile because its
readers retain historical strict identities. New core acceptance cannot certify
physical or Node32 deployment behavior. See [D03](../../docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md#final-adoption--2026-10-20-non-real-time-correctness-contract).
Core correctness is qualified on execution sourceb420a7fd1 by Windows97/97,
Linux53/53, GNS11/11 and all five Release workloads. The
[final receipt](../../tests/Foundation3LCoreAcceptance20261021.json) closes
KI-006/core3L under this scope. Physical/provider certification remains deferred;
the later offline reader and closure records are not relabeled native executions.

The following candidate checkpoints describe their original pre-adoption scope.

## Unqualified capacity/ACK candidate (2026-10-20)

The Main-owned production admission/feedback code has an explicit native opt-in
for four send leases independent of exact per-peer ACK retention, with a 32G
retained ceiling. It is disabled by the standard profile and reports not latency
compatible. A second default-off `EnableNativeDataArbitration` flag selects
protected unique ordinary DATA separately from positive retained retries inside
the existing pinned SNP collector. It requires the exclusive worker domain and
single native lane. The residual24-MiB/s wire allocation becomes21MiB/s protected
and3MiB/s retained/bulk beneath the unchanged24-MiB/s parent and its one-packet
burst, with bounded ready-flow FIFOs and a seven-protected-packet retry
opportunity quantum. Pending/native-rate-blocked requests suspend without losing
age, so they cannot own another peer's ready turn. Serialized control-only packets
refund DATA reservations before native queueing. Packet/nonce, ACK and reliable reference ownership
remain with GNS; all positive native bytes are charged, including partial
results that cannot receive unique service credit. The original shared-bucket
66646-us counterexample remains historical. Split-bucket allocation feasibility
alone does not qualify native execution or activate capacity separation. See the
[D03 implementation checkpoint](../../docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md#capacity-separation-implementation-checkpoint--2026-10-20-partial--blocked).
No V2 runtime or physical qualification is claimed by the focused tests.

## Foundation 3L finite-grant delivery

The current coordinated health contract is
[D03 / HYBRID_F1_V1](../../docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md).
It preserves native-positive truth, exact generation/token retirement and
bounded protected ordinary completion while retaining the legacy F1 curves as
diagnostics. Qualification remains pending. Ready pooled server policy and an
explicit trusted client declaration classify the existing combined ordinary
source envelope independently of optional publication observers. Acceptance
metadata remains on the existing scheduler/native message; positive unique
BODY completion and a complete pending-result frontier drive runtime health.
Seven non-owning per-origin native lists add no payload queue or scheduler.
Diagnostic table overflow cannot invalidate production byte accounting or
change runtime protection membership. Hard protection breaches remain sticky
for the connection lifetime. Native metadata footprint is covered by resource
qualification rather than claimed unchanged.

The following finite-grant experiment describes the prior D01 mechanism and
its historical qualification. D03 supersedes its hard timing/health conjunction.

The [F1 amendment](../../docs/adr/D01-pooled-service-curve.md) governs the current
token-bearing POOLED_SERVICE path. It uses reliable ordered NoNagle for unique
first-send drain. Direct UDP additionally permits a funded immediate ACK request
on the final unique packet of a multi-packet grant. The adapter activates the
policy once per generation at its first attributed structural submission;
native token/size/transport checks and conservative bidirectional wire funding
decide each request. Unfunded grants retain ordinary ACK scheduling. The
historical Q-only experiment is unavailable. Ordinary reliable and
FULL_RESERVATION messages retain their flags and cannot initiate this policy.

ACK remains independently observed delivery truth. A failed native packet
releases only its temporary in-flight segment references after placing those
segments on the existing retry list; zero packet references do not free a
retry-owned segment or its message. This preserves mixed-message FIFO and lets
the later real ACK release exact message/retirement ownership. It neither
credits failed sends nor fabricates delivery. The bounded native observer is
opt-in for qualification; normal connections do not allocate its event buffer.

The source-derived request/response and periodic-control funding proof is in
D01. Credit, pending/debt, four ACK-owned slots and independent C3/C5 recovery
deadlines remain intact; D03 explicitly amends hard completion and fairness.
Hosted CI and fresh physical recovery qualification
remain separate from the native prototype results. Historical deployment
captures below describe their original revisions, not this delivery policy.

## Trusted rate configuration (2026-09-12)

The adapter now accepts an optional positive signed-range `SendRate` at startup.
It applies matching GNS send min/max values to its listener/connection options,
not the backend-global defaults or another adapter. Omission retains the inherited
rate. Buffer limits, flags, reliable FIFO and unreliable sequencing are unchanged.
The [ServerHost deployment profile](NetworkingReliableDeploymentContract.md)
owns application reservations and separately funded backend packet/realtime
headroom; GNS's configured on-wire rate is not measured application throughput.
GameSession consumes pending reliable bytes as conservative admission feedback.
The existing native status read also supplies `EstimatedSendRateBytesPerSecond`
when `m_nSendRateBytesPerSecond` is positive. A pending BlockGrid literal
uses that same sample for [fragment sizing](BlockGridStorage.md#grid-fragment-admission)
and the reliable queue check. No extra GNS query is needed to obtain the
rate. Pending reliable bytes include retries and exclude sent bytes
awaiting acknowledgement. The estimate neither proves drain nor grants
send credit. See [reliable byte ownership](ReliableTransportFeedbackProof3L.md#pinned-source-and-reliable-byte-lifecycle).
The single transport lane, reliable FIFO, negotiated caps and configured
rates are unchanged. The [loopback comparison](../FutureArchitecture/NetworkingAndSecurity.md#shared-connection-grid-admission)
measures the service intervals and remaining limits.

## Backend selection and build

`GameNetworkingSocketsTransport` is Gargantuan's first real `IGameTransport`
adapter. It uses Valve GameNetworkingSockets 1.6.0 at immutable source revision
`2cb93a06350bb065db53abdb0d87cf297e0bfd34`. GNS was selected because its
connection-oriented, message-oriented API directly supplies reliable ordered
and best-effort unreliable delivery, encryption, congestion control, connection
diagnostics, and compatible statistics without dictating Gargantuan replication
or scheduling policy. The dependency is BSD-3-Clause; its required notice is
preserved in `cmake/gns/LICENSE.txt`.

The immutable revision carries one narrow local timer-fairness correction in
`cmake/gns/ApplyServiceFairness.cmake`. A dispatch pass considers only timers due
at its entry, while each callback still receives a fresh timestamp. This returns
control to UDP/ACK reads before newly scheduled timers run. The full normalized
source hash is checked before an idempotent patch is applied; an unexpected
dependency source change fails configuration. The
[KI-008 attribution and validation](GnsPacketSequenceAttribution3L.md) records
the demonstrated receive starvation, direct dependency control and regression.
This changes neither packet validation nor wire/API/ABI, buffers, rates, ordering
domains, or Gargantuan admission ownership. It is a local correction, not an
upstream backport or dependency upgrade.

The adapter is opt-in with `GARGANTUAN_WITH_GNS=ON`. GNS is fetched at the exact
revision, built static, and exposed only through the optional
`gargantuan_gns_transport` target. Backend-neutral `gargantuan_core` and its
unrelated tests do not inherit GNS or Protobuf; no GNS header or native handle
appears in Gargantuan's public transport contracts. Examples, tools, GNS tests,
ICE, Steam WebRTC, and the shared GNS target are disabled.
Windows uses BCrypt and the reference Curve25519 implementation. Other platforms
use OpenSSL. Foundation 3E.1 verified Linux x86-64 with Clang 19 in Release mode
through the base adapter, Remote, Character, and complete GameSession localhost
tests. macOS remains configured but unverified.

GNS requires Protobuf. `cmake/gns/vcpkg.json` records a pinned vcpkg manifest
for Protobuf and OpenSSL on non-Windows systems. A normal manifest build can use
the vcpkg toolchain with `VCPKG_MANIFEST_DIR` set to `cmake/gns`. The milestone
verified 64-bit Windows MSVC Debug and Release configurations. Foundation 3E.1
adds Linux Clang 19 Release evidence; macOS still requires platform CI evidence
before Gargantuan claims it as a verified configuration.

The adapter calls the pinned `steamnetworkingsockets_flat.h` entry points instead
of applying C++ virtual dispatch across the upstream static library's
`-fno-rtti` boundary. These entry points, their opaque interface handle, and all
native connection handles remain private to the adapter. A GNS-on UBSan probe
also reaches a function-pointer signature mismatch inside the pinned upstream
`steamnetworkingsockets_lowlevel.h`; no sanitizer suppression was added. The
complete Gargantuan ASan/UBSan/LSan suite is therefore validated at the normal
GNS-off core boundary, while the optional backend has the four clean Release
localhost executions above.

## Identity and lifecycle mapping

GNS connection and listener handles remain private implementation details.
Every live backend connection is mapped to a Gargantuan `ConnectionId` slot and
generation. Closed slots are reusable only after generation increment; exhausted
generations fail closed. Callback lookup validates the currently registered
backend handle, and queued events retain only `ConnectionId`, never a pointer or
GNS handle. A delayed callback for an unregistered handle cannot address a new
generation.

The mapping is:

| GNS state or action | Gargantuan semantic state |
| --- | --- |
| outbound creation | `Connecting` |
| inbound accepted or outbound handshake progressing | `Authenticating` |
| GNS connected | `Connected` |
| explicit endpoint/connection close | `Closing -> Closed` |
| peer close or local backend failure | one structured terminal disconnect |

`Authenticating` currently denotes the transport cryptographic handshake only.
It does not establish a Gargantuan user, ticket, capability, or mutation
authority. Endpoint `Stop` and per-connection `Disconnect` are idempotent at the
backend level and return explicit invalid-state/invalid-connection results when
repeated through the Gargantuan contract. Terminal closure removes pending
message events and backend mappings before a slot may be reused.

## Message and delivery mapping

`ReliableOrdered` maps to the GNS reliable message flag. GNS owns fragmentation,
reassembly, acknowledgement, retransmission, congestion control, encryption,
and reliable ordering after it accepts the message. `UnreliableUnordered` and
`UnreliableSequenced` both map to GNS unreliable messages. Sequenced stale-state
rejection remains scheduler policy; the adapter carries the strong order/channel
metadata without interpreting application state.

Peer relevance remains above this adapter. The production `GameSession` uses
the same accepted `ConnectionId` with server-owned relevance to queue bounded
structural Publish/Unpublish frames and relevant GCHR state; GNS transports
those frames without accepting focus, pin, region, or ObjectId requests from a
client. No 3E-specific backend or envelope field was required.

The adapter adds a private 32-byte compatibility envelope to each GNS message.
It carries a fixed magic, adapter-envelope version, validated delivery mode,
traffic class, order-domain kind, state channel, and strong sequence. It contains
the Remote publication lifetime when the order domain is a Remote and contains
no authority, capability, schema, DataModel command, or backend handle. This is
an internal adapter compatibility boundary, not the future gameplay packet codec
or a public wire-layout promise. Receive rejects truncated frames, bad magic or
version, forged enums, invalid sequence metadata, delivery/backend-flag mismatch,
empty payloads, and values outside active limits before exposing an event.

Unreliable messages use a conservative 1,200-byte complete-frame ceiling and
are never fragmented by Gargantuan, yielding 1,168 application bytes after the
envelope. Reliable messages are bounded by both active `NetworkLimits` and GNS's
512 KiB send-message ceiling, including the envelope. The adapter exposes the
effective unreliable application ceiling through `GetAvailableDatagramBytes`.

## Polling, threads, and lifetime

### Verified reliable service limitation (Foundation 3L, 2026-09-12)

The subsequent [reliable-service envelope assessment](NetworkingReliableServiceEnvelope.md)
tests rate-scaled byte admission without changing this production adapter. It
finds bounded small-group FIFO service feasible in the laboratory, but leaves
trusted deployment/aggregate capacity and oversized-group compatibility decisions
open. It is not a new default rate or an official non-starvation guarantee.

The pinned backend defaults **both** `SendRateMin` and `SendRateMax` to
262,144 bytes/s. `SNP_ClampSendRate` treats equal bounds as a fixed send rate;
it is not an automatically expanding bandwidth estimate. The adapter does not
override either setting. The official failing Local/Node captures confirm that
configured minimum, maximum and effective estimate all remain 262,144 bytes/s.
This is a configured backend service limit, not a measured LAN capacity ceiling.

All adapter sends use lane zero. `TrafficClass` survives as validated envelope
metadata, but does **not** configure GNS priority, independent reliable ordering
or send-rate allocation. Reliable messages use `k_nSteamNetworkingSend_Reliable`
without NoNagle/NoDelay flags; unreliable messages use the ordinary unreliable
flag. GNS owns packetization, retransmission, reassembly and FIFO reliable delivery.
Even unreliable submissions can wait behind already-queued work in this lane;
the scheduler cannot supersede messages after handing them to GNS.

The official session permits 2 MiB per tick and 16 MiB queued reliable bytes.
These finite bounds do not constitute a latency guarantee. Four 437–469 kB GRPL
messages generate 1.813 MB of payload, reaching 1.450 MB pending reliable bytes.
A tagged RPC response is accepted by GNS within microseconds, with an estimated
5.32–5.34-second queue wait. Recipient-local request-acceptance-to-response-receive
is 5.52–5.54 seconds; completed-message receive-to-poll age is 13–18 ms for that
response. The client event loop is not the multi-second owner.

`m_cbPendingReliable` is backend not-yet-sent/retransmission work, **not** the
engine scheduler queue or all sent-unacknowledged bytes. `m_usecQueueTime` is a
rate-based estimate, not an actual per-message transmit timestamp. Its single-lane
calculation includes pending unreliable work and rounds to packet units. Measured
receiver age uses GNS's local clock and completed-message timestamp; it does not
measure time spent reassembling an incomplete ordered message. Exact per-packet
send, retransmission and receiver reassembly residence remain unmeasured.

The private `GnsServiceDiagnostics.hpp` borrowed Main-thread sink is inactive by
default. Official hosts enable the fixed-header, 131,072-record/output-line cap
only with trusted `--session-smoke` **and** `GARGANTUAN_TRANSPORT_SERVICE_TRACE=1`.
No payload, token, native handle or history is retained. A 1,024-byte stack row,
saturating dropped count, complete connection generations and scoped restoration
bound its ownership. Output occurs only in this test mode; it can affect measured
host time. The ordinary path has no diagnostic status queries, timestamps or log.

`tests/GnsCapacityBenchmark.cpp` is a bounded **backend-only** discriminator, not
a replication/RemoteManager correctness fixture. Same bytes at the default rate
take about 5.71 seconds regardless of 470 kB versus 16 kB messages. A preceding
RPC takes about 12 ms, a following RPC 5.71 seconds. Test-only fixed rate changes
to 1/4 MiB/s reduce the latter to 1.43/0.36 seconds, establishing configured-rate
causality on loopback without changing production settings or ordering.

**No behavioral correction is retained.** Raising a fixed minimum based on
loopback throughput does not establish a supported network envelope; merely
raising the buffer hides the problem. Byte pacing must bound both already-queued
bytes and the maximum dependency-complete/clear-removal group's bytes, preserving
3J acceptance, KI-007 and eventual service. A single 469 kB message already costs
roughly 1.8 seconds at the default rate, so message-count caps alone cannot prove
prompt service. The next owner is a **Networking Reliable Service Envelope**:
explicit rate/capacity policy, complete-group byte admission and bounded backend
backlog. Independent GNS lanes are available, but are not implemented or proven
necessary; any split first requires lifecycle/reference ordering review, reconnect
and compatibility design. See the
[measured ledger](ContentAvailabilityFoundation3L_3Validation.md#official-reliable-service-attribution-2026-09-12).

### Main-thread and backend ownership

The default adapter uses GNS's internal service thread for transport mechanics.
The Windows opt-in native-egress candidate additionally owns four OS-only
workers and 64 fixed tickets inside one exclusive pooled process domain.
Workers copy datagrams and publish native results; SNP retains all protocol
ownership and permits one unresolved numbered packet per peer. Ready results
receive bounded actor checkpoints before socket draining, between receive
callbacks and after thinker callbacks. The actor reconciles the native outcome
and replays ordered receive feedback before preparing another packet. A busy
connection lock is skipped and receives an ASAP thinker request; earlier
deadlines and KI-008's fixed thinker eligibility cutoff remain intact. The
[ownership decision](../FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#12-bounded-actor-reconciliation-investigation-2026-10-11)
records bounds and outstanding capacity qualification. Gargantuan lifecycle callbacks are run
only when `PollEvents` calls GNS `RunCallbacks`, and application code receives
only copied `TransportEvent` values through caller-owned output storage. No
DataModel mutation, Luau callback, or scheduler action occurs in a GNS callback.

The existing opt-in Farm service-timing observer can retain a bounded private
initial-service trace in the native worker path: one active and one completed
value per peer, copied into existing feedback and the bounded first-failed
witness. It joins original activation, adapter/native API boundaries, initial
SNP entry, packet preparation and actual worker/OS timestamps by token/message.
Two QPC phases observe native Send connection-lock acquisition and payload copy.
The observer owner outlives native joins; disabled tracing adds no clock reads,
and no diagnostic value changes F1 or protocol decisions. Full callback observer
cost is unmeasured, so these traces cannot qualify capacity. The
[initial-service assessment](../FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#15-initial-service-causal-investigation-2026-10-11)
records the bounded diagnostic's non-reproduction of the delayed initial witness
and the remaining execution-boundary decision.

The final `GARGANTUAN_FARM_SERVICE_TIMING=initial` diagnostic mode retains
zero-first-send breaches separately from general running failures. Its pure
predicate uses the canonical finite intercept: elapsed µs times 16,777,216
strictly exceeds 101,911,296,000 byte-µs. The first integer-clock breach is
6,075 µs, independent of grant size. A valid first native-positive event invokes
the existing borrowed observer during actor reconciliation, before remaining
grant drain can overwrite the pre-event history. An atomic once claim owns the
freeze fields; they are read only after native joins. The actual native event
and later observer clock remain distinct. Main retains the completed initial
witness independently, with unchanged F1 verdicts and chronology validation.
This mode suppresses individual thinker callbacks and post-first-send sender
spans before QPC capture, while keeping aggregate wait/receive/thinker and API
lock/copy spans. Existing local SNP eligibility and the first prior packet's
immutable worker result supplement the stage chain. Eligibility is a requested
data deadline, not proof of actor dispatch; total observer cost remains unmeasured.

GNS global initialization, callback routing, adapter lifetime, and public adapter
operations are serialized by one recursive mutex. Registries are removed before
connection/listener destruction and the last adapter releases the global GNS
instance. A stopped adapter can be polled to drain terminal events, but it cannot
restart until all old events are consumed; this prevents event generations from
crossing endpoint lifetimes.

## Bounds and backpressure

Configuration validates bounded connection count, pending event count, and
pending receive bytes before startup. Event capacity reserves all lifecycle and
terminal events needed by admitted connections. Message events cannot consume
that reserve. Inbound connections are refused before identity allocation when
the connection or event budget is exhausted.

On the Stage 2 branch, `PollEvents` runs callbacks first. Each native
message taken consumes one of the caller's output slots remaining after
already queued events, including when decode fails. This bounds payload
dequeues across connections. It does not bound callback work, the scan of
live connections or elapsed time. An empty span still pumps callbacks and
reconciles closes. At saturation the next poll with space starts at the
following connection in the snapshot. The cursor includes the generation.
A missing generation falls back to normal traversal. This rotates access
under load without a cross-peer ordering guarantee. Retained events and
reliable messages within a peer keep their order.

Native bytes still waiting for a slow reader stay in GNS and remain
subject to backend limits and disconnect. On dequeue the adapter copies
the payload once into an owning event, validates that variant and releases
the native receipt before queuing. No borrowed storage escapes the call.
The pending byte and event caps still apply to the owned event queue.

Every receive is checked before allocation/exposure against the GNS native
message maximum, envelope rules, active reliable/unreliable and decoded-message
limits, the per-poll receive byte/message limits, pending receive bytes, and
pending event capacity. Malformed input closes with `ProtocolViolation`;
reliable receive-resource exhaustion closes with `ResourceExhaustion`. No valid
prefix of an invalid message is emitted.

Before reliable submission, the adapter compares GNS pending reliable bytes
against the validated Gargantuan reliable-queue ceiling without overflowing.
GNS acceptance results map to structured success, temporary blocking, resource
exhaustion, invalid state/connection, message rejection, or transport failure.
The production scheduler remains responsible for semantic admission, prioritization,
per-tick policy, unreliable supersession, and retrying a temporary submission.

## Statistics and disconnect mapping

Application bytes/messages sent and received are cumulative Gargantuan counters.
Current queued reliable bytes and smoothed RTT are populated from compatible GNS
metrics. GNS metrics without the same Gargantuan semantic meaning—application
messages delivered, unreliable application drops, duplicates, and loss ratio—
remain unavailable rather than being fabricated. Scheduler pre-transport drops
remain separate from all transport statistics.

Local/remote shutdown, timeout, resource exhaustion, protocol/version failures,
and other transport failures map to `DisconnectReason`. Backend-native integer
codes never leave the adapter. Caller diagnostics remain in local Gargantuan
events; only fixed bounded ASCII reason text is sent to GNS. The adapter's private
application end-reason range maps resource, protocol, and version failures
symmetrically at the peer.

## Security and authority boundary

GNS supplies encrypted transport mechanics, not Gargantuan peer authentication.
The host-owned `OpaqueHandshakeMaterial` hook remains distinct from application
payload and authority; this adapter rejects nonempty material until a ticket and
identity protocol is designed. Payload cannot assign capabilities or create a
`MutationAuthorityContext`. The adapter has no DataModel, `MutationGateway`,
schema registry, script context, replication coordinator, or Luau dependency.

## Simulator comparison and deferred work

The deterministic simulator remains the semantic fault laboratory: explicit
time, seeded loss/duplication/reordering, deterministic bandwidth, and exact
trace reproduction. GNS supplies real localhost/OS networking, encryption,
congestion behavior, reliable delivery, real connection failure, and backend
metrics; it does not promise deterministic timing or injected faults through
this adapter.

The production `GameSession` now composes `NetworkScheduler`,
`ReplicationCoordinator`/client applicator, bounded `RemoteManager`, and the
dedicated Character realtime managers over one GNS connection lifetime. The
localhost acceptance test covers bounded GSES limit negotiation, server Player
creation, trusted `LocalPlayer`, Character control, movement, action/state, and
disconnect. Packaged headless server and client processes use the same adapter.
External authentication tickets, general realtime physics ownership, Node,
spatial interest management, and Studio multiplayer orchestration remain
unimplemented.

Foundation 3E.1 narrows the unauthenticated DevelopmentLocal path above this
adapter: GameSession accepts only parsed IPv4 loopback or exact IPv6 loopback
unless the native host explicitly enables insecure development and logs a
`[Network:Security]` warning. This restriction does not replace the deferred
GNS ticket/identity protocol. Adapter terminal results are drained through
peer- versus session-scoped teardown; no GNS callback owns world destruction.
