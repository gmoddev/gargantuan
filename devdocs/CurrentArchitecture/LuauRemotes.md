# Bounded Luau remotes

## Status

Networking Foundation 7 implements Gargantuan-owned application messaging over
the existing scheduler and `IGameTransport` boundary. Remotes and replication
share connection, scheduling, delivery, and transport contracts, but they do
not share semantic operations:

```text
Replication
    -> ReplicationCoordinator
    -> ReplicationOperation
    -> NetworkScheduler
    -> IGameTransport

Application messaging
    -> RemoteManager
    -> RemoteMessage
    -> NetworkScheduler
    -> IGameTransport

Character realtime control/state
    -> AuthoritativeCharacterNetwork / PredictedCharacterNetwork
    -> NetworkScheduler
    -> IGameTransport
```

A decoded Remote message is application data. It is never interpreted as a
DataModel mutation, schema update, capability grant, execution-domain change,
or authority transfer. Core Character input, action identity, authoritative
state, and reconciliation never use RemoteEvent/RemoteFunction messages; see
`CharacterNetworkingFoundation.md`.

## Instance classes and identity

The canonical runtime schema registers these ordinary Instance classes:

| Class | Delivery contract | Runtime state |
| --- | --- | --- |
| `RemoteEvent` | reliable ordered event | connections only |
| `UnreliableRemoteEvent` | best-effort unordered event | connections only |
| `UnreliableSequencedRemoteEvent` | best-effort newest-wins state | connections and per-session sequence state |
| `RemoteFunction` | reliable bounded request/response | handlers and pending requests |

`RemoteEventBase` and `RemoteBase` are abstract schema classes. A Remote uses
its ordinary generation-safe `ObjectId` plus a per-peer `RemotePublicationId`
as semantic wire identity and publication lifetime. No global
mutable Remote-name registry or pointer identity is used. Connection-local
compact indexes are deliberately deferred because the current bounded frame is
already sufficient and an index would add publication lifecycle state without
demonstrated value.

Remote Instances persist, load, clone, reparent, replicate, and destroy through
the ordinary Instance/schema mechanisms. Only ordinary Instance state is
persisted. Signal connections, peer associations, request IDs, request
callbacks, sequence counters, rate windows, scheduler state, and transport
state remain runtime-only. A clone receives the ordinary new `ObjectId` and
does not inherit networking state.

## RemoteManager ownership

One `RemoteManager` owns application semantics for one trusted server or client
runtime. It owns:

- peer/session association and publication state;
- Remote class validation;
- encode/decode and scheduler submission;
- per-peer/per-Remote admission;
- incoming safe-point dispatch;
- request IDs, deadlines, cancellation, and exactly-once completion;
- per-peer publication and sequence state;
- explicit reliable materialization dependencies; and
- Remote-specific metrics.

It does not own DataModel authority, replication relevance policy, transport
handles, scheduler implementation, physics, schema mutation, or player
identity. A weak lifetime token prevents an Instance or VM teardown from
dereferencing a destroyed manager.

`RemoteManager::HandleTransportEvent` only decodes and enqueues validated
semantic work. `RemoteManager::Pump` is the explicit runtime safe point that
performs Remote/visibility/rate validation and invokes gameplay handlers. No
GNS or simulator callback runs Luau directly.

Server registration follows the live Remote in its owning DataModel.
A same-scope move keeps the binding. An unparented Instance retains that
owner, but the old audience loses access immediately. Delivery and Instance
arguments require both accepted knowledge and a current entry in the live
relevance index. This also covers moves under a server-only service or
another player's private GUI. Destruction or final release clears the binding
before completing pending invocations, including reentrant cleanup.

An accepted Leave retires the peer's publication. An Unpublish destroys the
local replica, cancels its pending work and removes handlers, permissions and
sequence state. Only the previous publication number survives, keyed by the
full source ObjectId in that peer generation. Re-entry increments the number
on both endpoints. A move back before any accepted Leave keeps the same
publication. A delivered Destroy discards the number.

An Enter and Leave can both commit before graph service, and structural
traffic can cross the Ready handshake. The session counts those completed
lifetimes even when no gameplay manager has attached yet. Attachment imports
only the numbers and confers no permission to deliver. Each bootstrap can
track up to `MaximumSnapshotObjects` (65,536) different retired identities.
A source can die while hidden without another message, so the client also
bounds dormant numbers to 65,536 beyond live publications. Exhaustion
terminates the affected connection. Disconnect drops the history.

## Developer-facing API

### Events

All three event classes expose the same targeting and submission surface:

```luau
Remote:FireServer(...)
Remote:FireClient(Player, ...)
Remote:FireClient(PeerSlot, PeerGeneration, ...)
Remote:FireAllClients(...)

Remote.OnPlayerEvent:Connect(function(Player, ...) end)
Remote.OnServerEvent:Connect(function(Peer, ...) end)
Remote.OnClientEvent:Connect(function(...) end)
```

`FireServer` is client-runtime only. `FireClient` and `FireAllClients` are
server-runtime only. `OnServerEvent` retains its read-only peer table containing
`Slot`, `Generation`, and `Epoch`. `OnPlayerEvent` receives a Player when the
server's current mapping is ready and live. The legacy signal fires first.
Before each Player subscriber, the engine checks the Remote publication and
the sender's exact association. Retirement during an earlier callback prevents
later Player callbacks for that event.
Both signals create no request tracking.

`TryFireServer` and `TryFireClient` take the same arguments as their `Fire*`
counterparts and return `Accepted, Code`. `TryFireAllClients` returns accepted
and rejected recipient counts and a table of rejected counts by admission code.
These results observe local admission, including deferred reliable publication
dependencies. Successful admission can precede disconnect, failure to
materialize a referenced Instance, or unreliable congestion loss.

Broadcast validates every peer independently. A peer that cannot see the
Remote or an Object argument is rejected without affecting other peers. Payload
reuse is limited to cases where the peer-specific checks already succeeded.
Logical broadcasts and actual peer submissions have separate metrics. The
manager admits at most 512 peers. Before per-peer copies are made, a logical
broadcast must fit the manager's 4096-submission and 16 MiB one-second aggregate
budgets; an invocation that does not fit is rejected as a whole.

### RemoteFunction

The initial request surface is:

```luau
local Results = Function:InvokeServer(...)
local Results = Function:InvokeServerWithTimeout(Seconds, ...)
local Results = Function:InvokeClient(Player, ...)
local Results = Function:InvokeClientWithTimeout(Player, Seconds, ...)
local Results = Function:InvokeClient(PeerSlot, PeerGeneration, ...)
local Results = Function:InvokeClientWithTimeout(PeerSlot, PeerGeneration, Seconds, ...)

Function:SetServerHandler(function(Peer, ...) return ... end)
Function:SetPlayerHandler(function(Player, ...) return ... end)
Function:SetClientHandler(function(...) return ... end)
```

An invocation is legal only from a yieldable Luau coroutine. The engine Main
coroutine is rejected rather than blocked. Success returns the handler values.
A non-success terminal result resumes with:

```luau
nil, StatusName, SanitizedMessage
```

`TryInvokeServer(Seconds, ...)` and `TryInvokeClient(Player, Seconds, ...)` cover
ordinary operational failures explicitly. They return `true, ...Results` on
success, or `false, Code, Message` on failure, optionally followed by the
structured error code. `TryInvokeClient` accepts the same explicit-peer overload
as `InvokeClientWithTimeout`. Both forms preserve programming errors as errors.
The original invocation methods retain their return and submission semantics.

Nested RemoteFunction calls are supported: a handler may suspend on another
RemoteFunction without blocking unrelated handlers. Each nested request keeps
its own ID and deadline. Arbitrary application-level cyclic dependencies still
have no distributed deadlock detection; finite deadlines terminate them.
The exact `ScriptSecurityContext` at scheduling or suspension is restored around
every `task.spawn`, `task.defer`, `task.delay`, `task.wait`, RemoteFunction, and
signal-wait continuation, so yielding cannot upgrade a game coroutine to the
engine thread's ambient authority. `task.wait` is rejected inside an incoming
RemoteFunction handler because that boundary supports only nested
RemoteFunction suspension; a rejected handler cannot remain scheduled and run
after its terminal error. The shared script task queue is capped at 65,536
entries.

The two server handler methods address one runtime handler slot. Installing
`SetServerHandler` selects peer context and installing `SetPlayerHandler` selects
authoritative Player context. Client handler signatures remain unchanged.
All three handler forms execute under the runtime's networking-only capability
set. An authoritative Player argument can key ordinary closure state. Reflected
DataModel reads and mutations require separate capabilities. RemoteEvent
connections use the security context captured by the subscribing script.

`GameSession` owns both directions of the Player association. Its native lookup
uses the originating session's full connection identity and replication epoch, the ready phase, the
live Player generation, and membership in that runtime's `Players` service.
Pending session and peer failures invalidate lookup immediately. Outbound Player
targeting resolves through this association and then uses the existing
RemoteManager publication and admission path. Player addressing supplies no
exception to peer visibility, publication, or admission. Sender identity comes
from the transport delivery context and the current server association.

A handler may construct a codec-valid result that exceeds its peer's negotiated
reliable frame size. If its response cannot be submitted, the caller can settle
at its deadline. Keep replies inside the negotiated transport envelope and
handle the timeout outcome in the caller.

## Event semantics

Reliable events use `ReliableOrdered` delivery and `ReliableApplication`
traffic. A Remote's published lifetime is its outgoing event ordering stream
for each peer. An admitted event waiting for materialization retains its place
ahead of later events in that stream. Connection receive dispatch preserves
the order in which the transport admitted frames to the manager. Terminal
disconnect ends the delivery promise. The local caller can observe outbound
admission failure through the bounded submission API.

Unreliable events use `UnreliableUnordered` and `EphemeralApplication`. They may
drop, duplicate, or reorder. `RemoteManager` never retries them. The encoded
frame must fit both the 256 KiB Remote frame ceiling and the smaller negotiated
unreliable datagram limit. The scheduler bounds unreliable work to the current
tick and preferentially drops it under congestion.

An `UnreliableSequencedRemoteEvent` is one state channel per Remote, peer,
connection session, and publication lifetime. It uses its own
`RemoteEventSequence` and `RemotePublicationId` domains and the
scheduler's `RemoteEventOrder`; it never reuses replication sequences,
`ChangeJournal.Sequence`, or packet numbers. A newer queued value may supersede
an older unsent value. Duplicate or reordered values at or below the latest
accepted sequence are discarded. Disconnect, unpublication, and republish
clear the relevant sequence state. A republished Remote receives a newer
publication ID, so an old high sequence cannot supersede or poison the new
publication's low sequence.

## Request lifecycle

Each peer owns a monotonic nonzero `RemoteRequestId` sequence. A request record
contains the local connection identity, Remote identity, ID, monotonic deadline,
and completion callback. The default deadline is 10 seconds and the maximum is
30 seconds. Zero, negative, non-finite Luau values, and longer deadlines are
rejected.

All functions share the request-ID ordering stream in one direction of a
connection. The sender retains later requests behind a materialization-dependent
request in that stream. Replies complete by correlation and can be produced
in a different order from their requests. An independent event stream or
correlated reply can proceed while a request waits for materialization.

Every admitted request reaches exactly one terminal state:

| Terminal state | Cause |
| --- | --- |
| success | correlated validated response |
| timeout | local monotonic deadline expires |
| cancelled | explicit native cancellation |
| disconnected | peer/session closes |
| remote error | bounded structured handler rejection |
| protocol rejected | Remote lifecycle or protocol validation invalidates it |
| resource rejected | scheduler or bounded resource policy rejects it |

Completion removes tracking before invoking the callback. Duplicate,
nonexistent, mismatched, late, old-connection, and post-timeout responses cannot
resume a coroutine. Cancellation sends a best-effort reliable cancellation
control message after completing locally. Any unsent materialization-dependent
request frame is removed atomically at every terminal state, so cancellation or
timeout cannot release the original request later. Disconnect terminates outgoing
requests, removes incoming requests, drops queued and deferred work, clears
sequence/rate state, and removes the peer.

A terminal scheduler result is preserved in `RemoteSendResult`, drained into the
same peer teardown path, and exposed to the host through a terminal callback.
Reliable queue exhaustion therefore resumes older pending requests with
`disconnected` exactly once instead of leaving them until their deadlines.

Cancellation or a peer-selected short deadline revokes reply eligibility but
does not immediately release the handler-work admission slot. The slot remains
charged until the handler acknowledges termination or the fixed 30-second work
lease expires. This prevents start/cancel and short-deadline churn from evading
the per-peer concurrent-handler ceiling. Native handlers that launch work
outside the runtime must make that work cooperative with their own cancellation
policy.

Handler exceptions become the remote error code `handler_error` with the
sanitized text `Remote handler failed`. Native stacks, filesystem paths,
pointer values, backend diagnostics, and arbitrary exception text are never
sent. Richer detail may remain in local `[Networking:Remote]` logs.

## Argument model

Remote application arguments use `RemoteValue` and share the existing scalar
`WireValue` representations and binary helpers with other codecs. Reflection,
attributes, snapshots, structural replication, and persistence retain their
own value domains. Luau Remote values include these types.

- positional nil, boolean, and finite number;
- valid UTF-8 strings;
- `Vector2`, `Vector3`, `Color3`, `UDim`, `UDim2`, and `CFrame`;
- registered `EnumItem` values;
- visible, live Instance references;
- arrays and dictionaries containing supported values; and
- native Luau buffers, including zero-length buffers.

A table with exactly the numeric keys `1..n` is an array. A nonempty table
with only string keys is a dictionary. An empty table encodes as an empty
array and reconstructs as an empty Luau table. Mixed keys, sparse indices,
fractional or nonpositive indices, and other key types reject the whole
message. Strings and dictionary keys use valid UTF-8 without embedded nulls.
Dictionary keys can be empty, and
the wire orders them by byte value. Receiver table iteration follows Luau's
usual rules. Assigning nil removes a dictionary entry. Nil inside an array
would leave a hole and is rejected. Numeric values use signed int32 when
representable and integral, or a finite IEEE 754 binary64 value otherwise.
Positional numeric strings retain the established numeric conversion. A
numeric string nested in a container preserves its string type.

Tables use raw traversal and must have no metatable or cycles. Shared
acyclic subtrees are serialized at each occurrence and reconstructed
independently. A large preallocated table can exceed the cumulative
8,192-storage-slot scan budget even when it has few live entries. The engine
uses its pinned Luau table layout only to read that capacity before raw
iteration. This check keeps raw traversal bounded when a table has mostly
empty backing storage.

A buffer may contain arbitrary bytes. Submission snapshots the buffer into
bounded native storage. Changes after submission leave queued bytes intact.
Each callback or function result receives a fresh Luau buffer owned by the
receiver, even when one sender buffer appears in several positions. Buffers
and all container overhead count toward the full encoded frame budget. The
negotiated unreliable frame limit can be much smaller than the individual
buffer limit.

Event dispatch shares the immutable native argument snapshot and one bounded
reference lookup across signal subscribers. Conversion rechecks reference
liveness before returning a receiver-owned Luau value. If a reference has
retired, conversion rejects the entire callback argument tuple.

The native codec also carries `WireFloat` and frozen-schema enum values.
Frozen-schema enum values reject at the Luau boundary. An unsupported or stale
value in a correlated response completes the invocation with
`protocol_rejected`. Functions, threads, arbitrary userdata, capabilities,
and execution contexts have no wire representation.

## Binary protocol version 3

The Remote protocol is Gargantuan-owned, language-neutral little-endian binary.
It is independent of GNS, Box3D, nlohmann, Glaze, compiler ABI, and C++ struct
layout. The fixed 52-byte header is:

| Offset | Bytes | Field |
| ---: | ---: | --- |
| 0 | 4 | magic `GRMT` |
| 4 | 2 | protocol version (`3`) |
| 6 | 1 | message kind |
| 7 | 1 | zero reserved |
| 8 | 8 | Remote `ObjectId` slot/generation |
| 16 | 8 | peer-local `RemotePublicationId` |
| 24 | 8 | `RemoteRequestId`, or zero |
| 32 | 8 | `RemoteEventSequence`, or zero |
| 40 | 4 | request deadline milliseconds, or zero |
| 44 | 2 | argument count |
| 46 | 2 | zero reserved |
| 48 | 4 | payload bytes |

Opcode assignments are `0 ReliableEvent`, `1 UnreliableEvent`,
`2 SequencedEvent`, `3 Request`, `4 Response`, `5 RequestError`, and
`6 Cancellation`. Unknown versions, opcodes, nonzero reserved fields, invalid
field combinations, count/length mismatches, invalid tags, invalid UTF-8,
non-finite values, invalid IDs, and trailing bytes fail closed.

`GRMT` v3 preserves the header layout, opcodes, and scalar tags 0–14 of v2.
Three tags carry structured values and buffers.

| Tag | Payload |
| ---: | --- |
| 15 | Array. An unsigned 16-bit count followed by that many complete tagged values. |
| 16 | Dictionary. A nonzero unsigned 16-bit count, followed by each UTF-8 key and its tagged value. Each key has an unsigned 32-bit byte length. Keys must be strictly increasing in byte order. |
| 17 | Buffer. An unsigned 32-bit byte length followed by that many bytes. |

The `GSES` v2 handshake requires `GRMT` v3 support at both endpoints.
The GSES message bodies retain their prior layouts. An older game client or
server fails the handshake version check before gameplay starts. Standalone
GRMT decoders require version 3. Update both endpoints together.

`DecodeRemoteMessage(span<byte>)` is independent of sockets, GNS, a DataModel,
and a Luau VM. `tests/fuzz/RemoteProtocolFuzz.cpp` is a dependency-free
libFuzzer-ready adapter. Deterministic corpus tests cover empty/truncated input,
all kinds, maximum and oversized values, invalid version/opcode/count/tag/UTF-8,
invalid references/IDs/publications, malformed request/sequence fields,
oversized errors, bounded compound counts, canonical dictionary order, and
trailing data. The fuzz adapter also checks canonical re-encoding and owning
storage accounting for accepted frames.

## Visibility and replication dependency

Remote invocation requires all of these checks:

1. the generation-safe Remote `ObjectId` exists in the manager;
2. the Remote class matches the wire message kind;
3. the peer's current session has published and materialized the Remote and the
   message carries that publication's current nonzero `RemotePublicationId`;
4. `ReplicationView`-supplied visibility authorizes the Remote; and
5. every Object argument, including one in a nested table, resolves to a live current-generation Object visible
   to that peer.

Guessing a hidden ObjectId therefore does not reveal whether an authoritative
object exists and cannot reach gameplay code.

For a reliable outgoing message, a visible live Object that is not yet
materialized creates an explicit bounded dependency. The message stays in the
per-peer deferred reliable budget until `MarkMaterialized`, invalidation, or the
30-second hard ceiling. The same count, encoded-byte and retained-argument
ceilings cover successors waiting for a dependency in their ordering stream.
Separate peers, event publications, requests and correlated replies keep their
own ordering rules. An unreliable message with an unresolved reference is rejected.
If an Object is unpublished or destroyed before dispatch, validation fails and
the Remote cannot resurrect it.

The server uses its authoritative ObjectId. A client resolves outgoing
references through its current replica's source association. A local-only,
destroyed or retired replica has no current network identity. Receipt resolves
the source identity against the current replica and preserves the receiving
VM's Instance identity.

This dependency guarantees only that a referenced Object is resolved before
the handler sees it. Gargantuan promises no general causal ordering between
Remote messages and replication on unrelated channels. A property write
followed by `FireClient` does not imply the property update is observed first.

## Execution domains and authority

Trusted runtime context, not script name, ancestry, source path, or payload,
controls direction:

| Runtime | Allowed developer direction |
| --- | --- |
| client | `FireServer`, `InvokeServer*`, `SetClientHandler` |
| server | `FireClient`, `FireAllClients`, `InvokeClient*`, `SetServerHandler` |
| PreRun | none |
| Studio/editor | none through the game Remote path |
| Core | none through the developer-facing direction methods |

Ordinary server/client game scripts do not need a gratuitous privileged
capability token to use Remotes. Incoming handlers run with a host-constructed
server/client context containing only network send/receive capabilities. A
payload cannot select that context, and coroutine continuation restores the
same host context instead of inheriting `CoreTrusted`. EditorHost remains a
separate protocol.

The engine validates protocol and transport correctness. Gameplay code must
still authorize meaning: price, proximity, ownership, inventory membership,
cooldowns, and similar rules remain application responsibilities. Successful
decode does not make a client's claim trustworthy.

## Resource policy

These are legal/resource ceilings, not a qualified latency workload. The
[Foundation 3L gameplay contract assessment](ReliableGameplayWorkloadContract3L.md)
distinguishes legal, qualified and overload traffic and records the missing
product decisions for payloads, rates, bursts, concurrency and active-peer mix.
It verifies existing RPC-count enforcement without reducing the limits below.

The initial hard ceilings are intentionally small in number:

| Resource | Ceiling |
| --- | ---: |
| encoded Remote frame | 256 KiB |
| logical retained native argument bytes per decoded message | 512 KiB |
| nested values across all positional arguments | 1,024 values, including containers |
| nested table depth | 8 containers |
| source table traversal | 8,192 Luau backing slots across all passes |
| Instance reference occurrences | 128 |
| individual buffer / dictionary key | 64 KiB / 256 bytes |
| arguments | 32 |
| UTF-8 string | 16 KiB |
| error code / message | 128 B / 1024 B |
| default / maximum request deadline | 10 s / 30 s |
| calls per peer per Remote per second | 256 |
| total calls per peer per second | 1024 |
| concurrent incoming handlers per peer | 64 and negotiated request ceiling |
| manager peers | 512 |
| manager calls per second | 8192 |
| aggregate concurrent incoming handlers | 4096 |
| aggregate in-flight outgoing requests | 8192 |
| aggregate queued dispatch | 8192 messages / 32 MiB |
| retained argument storage | 64 MiB each for queued dispatch and deferred reliable |
| aggregate broadcast per second | 4096 submissions / 16 MiB |
| generated reliable terminal messages per second | 4096 / 32 MiB |
| shared Luau task queue | 65,536 tasks |

Negotiated `NetworkLimits` additionally bound reliable/unreliable message size,
reliable queue bytes, in-flight outgoing requests per peer, decoded bytes per
peer tick, messages per peer tick, send/receive bytes per tick, and unreliable
datagram size. Deferred reliable bytes are accounted per peer. Incoming decoded
queues are accounted per peer and against the manager-wide ceiling. Queue
admission also charges the logical native size of the argument vectors,
dictionary entries, strings and buffers. The per-peer decoded dispatch ceiling
is four times its negotiated receive-byte budget. The per-peer deferred
argument ceiling is four times its negotiated queued-reliable byte budget.
These budgets complement encoded byte accounting and exclude allocator
metadata. Each peer owns one receive FIFO. At the runtime safe point the
manager visits ready peers in rotating order and retains the existing global
message ceiling and per-peer share. Budget exhaustion leaves each unserved
prefix in place. Admission from a callback waits until the next pump, and
unpublication or peer retirement removes affected entries from the current
eligible prefix before delivery continues. Nested pumps share the enclosing
safe point and dispatch no additional messages. Every Request frame, including
an unknown or invalid request, consumes admission before a reliable rejection
can be generated; over-rate requests are dropped and terminate at the caller's
finite deadline.

Handlers and resumed callers share the ordinary VM execution deadline described
in [Script security](ScriptSecurity.md#ordinary-gameplay-execution-budget).
Remote request deadlines cover the asynchronous request lifetime. Admission
also bounds handler count, dispatch count and nested request trees.

## Statistics

`RemoteMetrics` is separate from replication, scheduler, and transport
statistics. Saturating counters cover accepted/rejected reliable events,
accepted/dropped unreliable events, accepted/superseded/stale sequenced events,
requests started/completed/timed out/cancelled, handler errors, rate/visibility/
protocol/resource rejections, and logical/per-peer broadcasts. Gauges expose
queued dispatch bytes/messages, deferred reliable bytes/messages, logical
retained argument bytes, and in-flight requests. Permanent `RemoteEncode` and
`RemoteDecode` work phases report cost and logical byte counts when captured.

## Verification boundaries

The deterministic simulator tests latency/order delivery, forced loss,
sequence replay/reorder rejection, materialization dependency, hidden Object
references, queue/count amplification, rate limiting, request success, nested
requests, sanitized handler failure, timeout, cancellation, disconnect,
unpublication/destruction, broadcast isolation, and reconnect/epoch rejection.

The optional real GNS test proves localhost reliable/unreliable/sequenced
messages in both directions, client and server requests, a 200-event bounded
reliable workload, disconnect with a pending request, reconnect, new connection
generation, stale old-session rejection, and mixed baseline/publication plus
Remote event/request routing through one production scheduler and session. It
uses no Internet service.

Foundation 3D's `GameSession` is now that production session owner. A Remote
peer is registered only after GSES acceptance, exact Player materialization,
trusted `LocalPlayer` selection on the client, and `ClientReady`; disconnect
removes Remote, GCHR, replication, scheduler, and Player association state from
the same `ConnectionId` lifetime. Remote payloads still cannot select a Player,
Character, or script security context.

Foundation 3E.1 installs the Remote manager terminal callback into that session
owner. Every nonaccepted reliable scheduler result, including backlog
exhaustion, fails only the affected server peer (or the client's one session),
removes its Remote peer state, and completes pending RemoteFunctions through
bounded disconnect/protocol/resource outcomes. Remote
materialization is committed only after the corresponding reliable structural
frame was admitted. Teardown never exposes scheduler implementation details to
ordinary Luau.

## Deliberately deferred

This Remote milestone does not implement matchmaking, Node integration, Studio
multiplayer play orchestration, general transform/physics replication, network
ownership, rollback, streaming/interest management,
voice, HTTP/service networking, or backend messaging. Character realtime
prediction/reconciliation and production session composition are sibling
systems and deliberately do not expand Remote authority.
