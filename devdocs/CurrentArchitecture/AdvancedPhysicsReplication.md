---
status: current
owner: physics
last_verified: 2026-12-02
related_code:
  - tests/MechanicalReplicationTests.cpp
  - src/network/GameSession.cpp
  - src/network/ReplicaApplier.cpp
  - src/runtime/Snapshot.cpp
related_adrs:
  - docs/src/content/docs/developing/networking-architecture.mdx
---

# Advanced physics configuration replication

The mechanical, environmental and fluid additions use the existing schema-driven
structural configuration path. This does not add solver-state replication,
general vehicle prediction, client body ownership or a second transport.

`replicated=true` in a native class declaration generates
`InstanceProperty::Replication::FutureReplicated`. Despite that historical enum
name, Snapshot capture and ReplicaApplier currently consume exactly this policy.
It is live structural replication metadata, not a marker for unsupported future
behavior. Native bool/integer/float/vector and optional Instance references use
existing WireValue/reference representations. All peers must have the same
frozen schema identity/version manifest.

The relevant new fields are:

| Configuration | Existing representation |
| --- | --- |
| JointConstraint EnableServo, TargetPosition, spring/motor tuning and break thresholds | Reflected scalar properties |
| WorldRoot Gravity, RigidSubsteps, WindVelocity and flat fluid settings | Reflected integer/vector/scalar properties |
| BasePart BuoyancyEnabled and FluidDrag | Reflected bool/scalar properties |
| SoftBodyMaterial AirDrag | Reflected scalar property |
| SoftBodyAttachment Target | Nullable typed Attachment reference with ordinary peer reference fixups |

Configuration publication remains one-way: authoritative server state, committed
journal, peer relevance and dependency selection, structural coordinator, bounded
GRPL codec, reliable scheduler, transport and client ReplicaApplier. An optional
reference can be nil while its target is outside the peer's view; materialization
and reference fixups follow the existing reference contract. The new Target
property does not grant force authority or make an unavailable pin target live.

Ordinary ClientRuntime is allowed to mutate local Workspace state. Consequently,
a local replica property edit is not universally denied by a new physics rule.
It changes only that replica, has no upstream structural publication path, and
can be replaced by a later server-authored update. Native client graphics or
render-quality settings do not select server physics configuration. A client
cannot send a GRPL property-update frame to mutate authoritative server objects:
GameSession accepts structural replication only in its client receive role.
An upstream GRPL frame reaches the existing protocol rejection and terminal peer
cleanup path. No physics-specific message or exception bypasses that boundary.

The `gargantuan_mechanical_replication` fixture in
`tests/MechanicalReplicationTests.cpp` composes actual production GameSession,
Engine, schema, coordinator, codec, scheduler, applicator, and independent replica
graphs over deterministic **SimulatedNetwork** transport. It configures two
initial clients and one late third client. The fixture checks complete current
baselines, incremental scalar/vector configuration, identity-preserving servo
target updates, initial/incremental break thresholds, authoritative disable and
re-enable, soft-target materialization/fixups, teardown and reconstruction,
local replica edit isolation, and rejection of a valid GRPL servo update sent in
the forbidden client-to-server direction. The nonoffending peers then receive
another authoritative update. The injected transport latency/jitter are simulator
inputs; no sockets, physical NICs, packet-loss envelope or internet authentication
are exercised.

The fixture additionally advances the real server mechanism through 120 Engine
frames at each of two servo targets (+0.35 and -0.4 radians) on a deterministic
17 ms host clock. The server's accepted arm angle must move and settle within
0.04 radians of each target. Fixture Engine advancement then pauses while
GameSession and the simulator continue servicing reliable publication. For both
clients, a copied received GRPL arm CFrame must exactly equal the accepted
server's encoded float components, and the live arm CFrame must converge within
0.0001 of that accepted pose.
This checks actual native server actuation and authoritative pose delivery,
including reversal, rather than configuration arrival alone. The pause makes
the final-state acceptance cut explicit; it does not measure continuous-motion
interpolation quality or correction under an uninterrupted delayed simulation.

## Gravity omission found by the composed workload

The first actual pose-convergence run failed with a server arm angle of
+0.349943 radians and both client arms at -0.353597 radians. Server position was
(1.87879, 5.68569, 0); clients were (1.87147, 4.28923, 0). Captured immutable
received GRPL CFrame values at reliable sequence 90 matched the server's
positive-angle pose exactly, while copied snapshots of the live client graphs
showed the negative-angle pose. The wire codec had delivered the correct pose;
subsequent local simulation changed it.

The fixture's server Gravity was 0 and both client Gravities were 196.2. The
existing WorldRoot Gravity declaration lacked both persistence and replication
metadata. A controlled diagnostic run that assigned the server Gravity locally
on each client made both original strict physical pose checks pass unchanged:
initial +0.349943 and retargeted -0.399738 radians. That diagnostic bypass was
removed. The production repair marks the existing Gravity property saved and
replicated through the same schema mechanism as the other world configuration.
Its units, default, setter, role ownership and wire representation are unchanged.
The fixture now checks a nondefault Gravity persistence round trip, initial
client values, incremental change/restoration and the late-client baseline.

The longer fixture also exposed a harness clock error: feeding the already
advanced server tick to a newly started client instantly consumed that client's
180-tick handshake allowance. Each client now advances its own session tick
from zero. The timeout remains 180 ticks; no network gate was raised or removed.
Original failed/control receipts are retained in the campaign evidence.

The repaired Windows Release fixture passes all 33 checks, including the exact
received-pose and live-pose acceptance cuts, initial and retarget server angles
+0.349943 and -0.399738 radians, persistence, incremental configuration, the late
third-client baseline, teardown/reconstruction, break thresholds/disable and
client-to-server structural authority rejection. This is the recorded local
simulated-transport receipt, not a physical GNS result.

Test execution receipts belong to the campaign validation ledger. Passing this
fixture qualifies configuration transport, the tested server hinge/servo
response, accepted pose delivery and authority boundaries in the stated
topology. It does not qualify multiplayer vehicles, replicated flexible vertex
states, physical force agreement between platforms, rigid solver prediction,
correction quality, real GNS network behavior or high-latency driving. Those
require separate representative runtime and physical-session workloads. Local
native numerical tests remain the evidence for constraint, fluid and cloth
behavior; configuration arrival alone cannot establish physical correctness.
