---
status: current
owner: networking
last_verified: 2026-09-03
related_code:
  - include/gargantuan/network/Scheduler.hpp
  - src/network/Scheduler.cpp
  - tests/SchedulerContractTests.cpp
  - tests/SimulatedTransportTests.cpp
related_adrs:
  - docs/src/content/docs/developing/networking-architecture.mdx
---

# Network scheduler contract

## Profiled structural byte admission (2026-09-12)

The trusted [reliable deployment profile](NetworkingReliableDeploymentContract.md)
adds an optional GameSession resource check **before** this scheduler accepts a
prepared structural frame. It uses exact encoded bytes plus adapter framing,
finite elapsed-time peer/global credit and observed reliable backlog. Insufficient
capacity leaves 3J work pending; it does not add a message queue or mutate Known.
Accepted submission retains the existing acceptance/ordering contract below.
Failed submission refunds its reservation and follows existing terminal cleanup.
The scheduler's own queue, per-step limits, late-send allowance, traffic ordering,
and 3J operation/planning bounds are not increased or repurposed as a rate limit.
Legacy sessions without a profile remain unqualified for the approved latency
class; actual profiled service qualification requires the official-path gates.

## Validation checkpoint

The deterministic simulator and pure contracts now prove the transport and
scheduler-facing portion of the accepted networking architecture. The simulator
owns delivery mechanics, connection lifecycle, in-flight transport limits, and
transport observations. The production `NetworkScheduler` owns bounded work
before transport submission. Neither layer owns application or DataModel
authority.

The validation matrix is deliberately explicit about later layers:

| Accepted requirement | Classification | Evidence or remaining owner |
| --- | --- | --- |
| Reliable healthy-connection delivery | `PROVEN` | Simulator eventual-delivery and stress tests |
| Reliable ordering | `PROVEN` | Per-direction ordered simulator delivery tests |
| Unreliable loss | `PROVEN` | Seeded forced-loss test and drop statistics |
| Unreliable duplication | `PROVEN` | Seeded forced-duplication test and duplicate statistics |
| Unreliable reordering | `PROVEN` | Seeded bounded-reorder test |
| Unreliable sequenced stale rejection | `PROVEN` | Reordered older sequence is discarded per channel |
| Connection lifecycle | `PROVEN` | Connect, authenticate, connected, close, timeout, and replacement tests |
| Structured disconnect | `PROVEN` | Local/remote, timeout, resource, and transport failure tests |
| Reliable and event-queue boundedness | `PROVEN` | Hard ceilings, overflow closure, and bounded stress tests |
| Datagram boundedness/no unreliable fragmentation | `PROVEN` | Prequeue datagram rejection test |
| Bandwidth throttling | `PROVEN` | Deterministic serialization/drain test |
| Explicit deterministic time | `PROVEN` | `Advance`/`Pump`, monotonic exhaustion, and clock-chunk tests |
| Deterministic seeded faults | `PROVEN` | Repeated equal-seed traces and different-seed divergence |
| Stale connection identity | `PROVEN` | Slot reuse advances generation and stale operations fail |
| Transport statistics | `PROVEN` | Queue, delivery, receive, drop, duplication, and unavailable-value tests |
| Scheduler traffic precedence | `PROVEN` | Deterministic policy proof orders control through background |
| Scheduler reliable admission/backpressure | `PROVEN` | Bounded queue, temporary `WouldBlock`, and terminal exhaustion tests |
| Scheduler unreliable drop/supersession | `PROVEN` | Pre-transport drop and same-channel newest-wins tests |
| Scheduler budgets and flush semantics | `PROVEN` | Per-flush limits, multi-tick drain, and simulator integration tests |
| `ChangeJournal.Sequence` type separation | `PROVEN` | No scheduler/transport contract accepts journal sequence |
| Irrelevant journal skipping and state coalescing | `PROVEN ABOVE SCHEDULER` | `ReplicationCoordinator` tests skip and coalesce per peer |
| Publish/unpublish execution | `PROVEN ABOVE SCHEDULER` | Basic replication simulator and GNS tests apply explicit operations |
| Remote request termination and handler budgets | `PROVEN ABOVE SCHEDULER` | `RemoteManager` and Luau tests cover all terminal outcomes and ceilings |
| Reference visibility/dependency policy | `PROVEN ABOVE SCHEDULER` | Mixed simulator/GNS and adversarial Remote tests cover materialization and rejection |
| Backend retransmission, congestion control, and path behavior | `DEFERRED TO REAL TRANSPORT` | Simulator proves semantics, not backend mechanics |
| Ticket validation and authenticated peer establishment | `DEFERRED TO AUTHENTICATION` | Opaque handshake data carries no authority |
| Transport and scheduler authority separation | `PROVEN` | No DataModel, mutation, capability, schema, or Luau dependency |

This checkpoint corrected validation sequencing, not an accepted invariant:
transport and scheduler semantics are the gate before a real adapter; remote and
replication behavior must be proven against the simulator when those layers are
implemented. Requiring nonexistent later layers to pass before the real adapter
would contradict the accepted implementation order.

## Scheduler ownership

`INetworkScheduler` defines the narrow production boundary:

```text
trusted engine subsystem
    -> validated NetworkMessageIntent
    -> RegisterConnection / Submit
    -> explicit Flush for one connection and tick budget
    -> IGameTransport::Send
```

The scheduler owns:

- generation-safe registered connection state and validated negotiated limits;
- per-connection semantic queues;
- admission, per-connection and manager-wide byte/message accounting, and
  observable rejection;
- traffic-class selection at explicit tick/flush boundaries;
- reliable backlog policy and transport-backpressure retention;
- unreliable congestion drop and sequenced unsent-state supersession;
- per-connection bytes/messages submitted per tick;
- opportunities for semantics-preserving future batching; and
- scheduler statistics distinct from transport statistics.

It does not traverse or mutate a DataModel, invoke `MutationGateway`, decide
replication relevance, own schema identity, execute remote handlers or Luau,
assign capabilities, authenticate peers, expose backend handles, retransmit,
encrypt, or implement transport congestion control.

## Register, submit, flush, and cancellation

`RegisterConnection` supplies one connected generation and its already validated
session limits from host-owned connection state. Invalid identities, invalid
limits, duplicate registrations, and a live conflicting generation fail closed.
Registration is lifecycle bookkeeping, not authentication metadata.

`Submit` validates the intent against the registered session even though
`NetworkMessageIntent` construction already performs structural validation. It
queues accepted work; it does not call the transport, create a packet, or imply
delivery. Invalid/stale destinations and wider-than-session payloads are
rejected.

`Flush(Connection, Budget)` is the explicit per-connection scheduler tick
boundary. It makes currently eligible work available to `IGameTransport::Send`
within the supplied validated bytes/messages budget. `Drained` describes the
scheduler queue, not the remote peer. `BudgetLimited` retains bounded work for a
later tick. `TransportBackpressured` retains accepted reliable work after
`WouldBlock`. A terminal transport outcome clears that connection's queued state.
There is no acknowledgement implication.

`CancelConnection` removes only the exact generation. It is called for terminal
connection lifecycle and cannot cancel a newer generation that reused the slot.

## Traffic policy

The semantic precedence is:

1. control;
2. structural replication;
3. reliable application;
4. realtime sequenced state;
5. ephemeral application; and
6. background.

This is selection order, not a lane, stream, OS priority, or fixed bandwidth
percentage. Background work cannot delay already eligible control work. Control
always remains first. When structural replication and reliable application work
are both queued, production scheduling submits at most eight consecutive
structural messages before one reliable application message. This prevents a
sustained replication baseline from starving admitted terminal Remote responses
or requests while retaining structural precedence. A budget-limited tick may
leave lower-priority work queued. There is still no implicit causal ordering
between replication and Remote traffic on unrelated logical channels.

## Reliable and unreliable congestion

Accepted reliable work is counted against
`NetworkLimits.MaximumQueuedReliableBytes` per connection and the production
scheduler's 256 MiB manager-wide ceiling. It is never silently discarded while
the connection is healthy. Transport `WouldBlock` is temporary backpressure:
the scheduler retains the work and reports it. Crossing the hard scheduler
backlog ceiling is terminal `ResourceExhaustion` for the submitting connection;
its queued charge is cleared immediately, so one peer cannot retain aggregate
capacity after terminal rejection. Accepted work cannot be promised after that
connection failure.

Unreliable work never gains an unbounded scheduler backlog. The initial contract
retains at most one negotiated tick's byte/message budget before transport;
excess ordinary unreliable intent is dropped observably before submission.
For `UnreliableSequenced`, existing `StateChannelId` and strong sequence metadata
are sufficient: a newer unsent value replaces the older value in the same
domain/channel, while an older or equal value is dropped. No gameplay channel
vocabulary is introduced.

## Batching and budgets

The scheduler itself does not merge opaque application messages. Character
Networking Foundation 3C now supplies the first game-owned batching contract
above it: one GCHR v4 unreliable-sequenced intent contains up to 15 independently
sequenced compact absolute Character states. The Character manager preserves
application boundaries and negotiated datagram limits before `Submit`; the
scheduler still cannot merge reliable and unreliable semantics, fragment one
oversized unreliable message, change application meaning, or carry authority.
Other codecs remain unbatched unless they define an equally explicit frame.

### Session commit interpretation

Serialization call sites must accept both the outer codec `expected` and the
inner `SchedulerSubmitResult`. For reliable structural work, `GameSession` uses
a terminal-peer model: the coordinator may prepare and advance its local view,
but rejected local admission immediately destroys that peer before another
delta, Remote materialization update, GCHR publication, or gameplay command can
use the undelivered state. `Submit` remains local queue admission, not a remote
acknowledgement.

Reliable Remote and GCHR rejection enters a bounded manager terminal callback
and then `FailPeer` (or the client's `FailSession`) at the session safe point.
Required reliable Character state clears only after accepted publication. An
unreliable Character input drop is normally lossy rather than terminal, but
prediction, input sequence, and replay history do not advance for that drop.

`SchedulerTickBudget` is valid only against validated negotiated
`NetworkLimits`. It is nonzero, fits the session's per-tick bytes/messages
ceilings, and can submit any one session-valid message. The scheduler does not
invent an independent unbounded budget.

`GameSession::Implementation::Step` runs the structural pass between relevance
planning requests and server graph synchronization. The private helpers in
`src/network/SessionStructural.inl` use a step-local `StructuralPass` for the
selection budgets and progress of the current rotation.
The coordinator owns the prepared membership until scheduler acceptance.
`SubmitStructural` moves the encoded bytes into the scheduler once. Queue
rejection refunds any reservation and fails the peer. After local acceptance,
`AcceptStructural` charges the grant, commits membership and applies recipient
changes. Later failure cannot refund accepted bytes. Session teardown still
owns cancellation and generation removal.

`GameSession` shares one per-peer negotiated send allowance across the early
flush, immediate Ready pooled grant flush, post-structural flush and final
flush within one `Step`. A drained earlier flush permits newly produced
Character/Remote work to use only remaining
bytes/messages at the final service point. Any non-drained result stops further
flush attempts for that peer in the step, preserving queued structural
prerequisites and avoiding backpressure retries. A residual smaller than the
existing minimum valid `SchedulerTickBudget` waits for the next step; no credit
accumulates. This fixed counter state owns no messages and does not change
scheduler precedence, reliable ordering, queue ceilings or 3J acceptance.
It guarantees a bounded local service opportunity, not backend delivery or
same-step service when capacity is exhausted. See the Foundation 3L.3 ledger
for recording-transport and tight-byte/message-budget validation.

## Scheduler statistics

`SchedulerStatistics` reports intent admission/rejection, reliable backlog
exhaustion, unreliable drops before transport, sequenced supersession, transport
submissions, batching, budget-limited flushes, transport backpressure, and exact
queued bytes/messages. These counters never masquerade as `NetworkStatistics`.
Queue validity applies byte ceilings to byte totals. Message-count consistency is
derived separately from exact queue accounting and the non-empty payload invariant;
a byte limit is never interpreted as a message-count limit. In particular, a
scheduler drop does not increment a transport drop counter.

## Deterministic policy proof and production implementation

`SchedulerContractTests.cpp` retains the deterministic policy proof that
established the interface. It proves selection, admission,
supersession, flush, backpressure, cancellation, statistics separation, a bounded
5,000-message burst, aggregate multi-peer reliable exhaustion and charge release,
bounded structural/application fairness, and integration with
`SimulatedTransport`. `NetworkScheduler`
now implements that policy in production, and basic client replication exercises
it through both the simulator and the optional real GNS adapter. Identical
simulator state, intent order, limits, and ticks produce identical submission traces.

The scheduler is explicitly tick/flush driven; it does not own a thread or
timer. `RemoteManager` supplies bounded Luau application traffic without
changing scheduler semantics. The Character manager selects its own measured
20 Hz publication cadence and submits already-framed unreliable state, while
reliable control/action decisions and client input retain their 3B lanes.
Authentication/tickets, Node, and Studio play mode remain unimplemented.
