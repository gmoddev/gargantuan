---
status: current
owner: physics
last_verified: 2026-12-02
related_code:
  - assets/classes/WorldRoot.luau
  - assets/classes/SoftBodyMaterial.luau
  - assets/classes/SoftBodyAttachment.luau
  - src/classes/WorldRoot.cpp
  - src/classes/SoftBodyAttachment.cpp
  - src/physics/XpbdSoftBodyBackend.cpp
  - tests/SoftBodyPhysicsTests.cpp
related_adrs: []
---

# Native wind response and rigid cloth attachments

This extends the existing XPBD and Main safe-point ownership in
[soft-body control](PhysicsFoundationSoftControl.md). It introduces no solver,
worker, renderer ownership, or cross-solver feedback path. Source and focused
tests define the implementation; campaign qualification records actual execution
and platform coverage separately.

## Air field and response

`WorldRoot.WindVelocity` is authoritative uniform air velocity in that world's
coordinate space. Each component must be finite and within `[-1000, 1000]`
world units/second. Invalid writes reject before commitment; the native soft
step rejects an invalid field before consuming pending body inputs. The default
is zero. The value is saved and replicated through ordinary reflection and
mutation paths. Client rendering preferences never select this value.

`SoftBodyMaterial.AirDrag` is a finite coefficient in `[0, 10]`, default zero.
It includes the effective air density and pressure coefficient in engine
mass/volume units. This avoids assuming an SI scale for authored worlds.
Zero preserves the previous solver path exactly, including still-air motion.
The existing `ApplyForce` and impulse queues remain available for creator
policies; wind does not introduce a parallel queue.

Each fixed step captures the committed air velocity once into the immutable
soft-body batch. The worker computes two-sided normal pressure from each current
render-topology triangle's area, normal and average velocity relative to the air.
With area `A`, coefficient `c`, relative normal velocity `u`, pressure is
`c A u |u|` along the surface normal. The total impulse is split over the three
vertices and applied according to their inverse masses. Pinned vertices retain
zero velocity. Degenerate triangles contribute no pressure. Both Cloth and the
existing RubberBody surface can opt in.

The scalar normal-drag equation is integrated analytically for each triangle
while its geometry is frozen for that step. This prevents the explicit
quadratic-drag overshoot at high speed, small particle mass or large timestep;
it is not an additional undocumented damping constant. Triangle order remains
fixed and jobified/synchronous execution uses the same calculation. Air work is
linear in the bounded surface triangle count and is attributed to integration.
AirDrag-only updates use the existing attachment-update staging path, retaining
deformed positions, velocities and topology even when a worker owns the old
record. Latest generation/revision checks govern the merge.

This is a normal-pressure gameplay approximation. It does not provide fluid
occlusion, tangential skin drag, a lift model, turbulence, wind volumes or CFD.
It does not apply the equal-and-opposite pin reaction to the carrier rigid body.
A sail responds visually and physically within XPBD, but is not a qualified
boat propulsion mechanism. Global gusts can be authored by changing one field
in `RunService.PreSimulation`, without a callback per cloth vertex or body.
Future spatial wind providers should supply bounded immutable samples before
worker dispatch and preserve this separation of field and material response.

## Rigid attachment targets

`SoftBodyAttachment.Target` is an optional ordinary `Attachment` reference.
When absent, `Position` retains its existing world-position meaning. When set,
the target must be live, directly parented to a live BasePart, and resolve to the
same available WorldRoot. The target's current `WorldCFrame.Position` supplies
the pin position. Detached, cross-world or nonfinite targets release that pin
until they become available again; their semantic reference is retained. Actual
target destruction immediately disables the pin and clears Target through the
ordinary Main mutation/commit path. The disabled state prevents an unintended
fallback to Position and remains safe to save or snapshot before another physics
step. Explicitly re-enable the pin after retargeting or selecting Position.
Setting Target to nil on a still-enabled pin explicitly restores Position.
Enabled and stable zero-based VertexIndex retain
their existing meaning; lowest ObjectId still wins duplicate vertices.

Main refreshes targets after each rigid step publishes transforms and before
the soft-body snapshot, including each catch-up step. Targeted admitted bodies
are visited in ObjectId order. A derived owner-ID set skips refresh traversal
for bodies with no rigid targets; semantic target references remain the sole
authority. Refresh resolves current hierarchy/liveness each time, compares
accepted pin positions/counts, and queues only changed definitions. No live
Attachment, Part, callback or backend handle enters a worker. Existing staged
attachment updates preserve free vertices and topology. Destroy/teardown clears
the derived owner set with the existing body identity mappings.

Each pin owns one weak-owner, target-specific Destroying subscription. Retarget
disconnects and removes the old connection; a retained old callback checks the
current target before mutation. A synchronous disable observer may retarget the
pin, and old-target cleanup preserves that newer relationship. Notification
exceptions are reported after both cleanup mutations have been attempted,
following existing Character teardown behavior, so they do not abort target
destruction or keep a dead reference. Pin destruction retires the connection.

Targets, air response and field values are reconstructible semantics saved and
replicated by the existing schema. Particle positions, forces and solver IDs
remain runtime state. This does not add replicated deformation or client physics
authority. Hosted multi-client cloth presentation needs separate qualification.

## Authoring and remaining flexible-structure scope

[`assets/examples/wind-sail.luau`](../../assets/examples/wind-sail.luau) authors a
native cloth flag with two rigid pins and a global gust policy. Resolution,
stretch/bend compliance, particle mass and iteration-quality behavior retain the
existing controls and documented cost model. Start with a small mesh and tune
AirDrag in the world's mass/length scale. High wind on a lightly constrained
large sail is still a demanding XPBD load; finite-value tests are not a blanket
stability or energy guarantee for arbitrary constraint/mass configurations.

The native representation currently creates 2D cloth grids and 3D rubber
lattices. A narrow cloth strip is a simulated ribbon with surface area, not a
1D cable. A dedicated rope requires a centerline topology/render contract,
collision thickness and endpoint semantics; no rope claim is made by drawing a
thin animated line or renaming a ribbon. Self-collision, tearing and bidirectional
rigid coupling remain separately scoped backend work.

Focused tests cover zero response, normal versus edge-on wind, projected area,
relative-velocity equilibrium, still-air drag, equal jobified/reference output,
invalid material/field rollback, finite long-step stress, runtime and in-flight
air mutation, dynamic-carrier catch-up, target detach/return/destroy, restoration
of Position, semantic persistence and read-only mutation denial. These test
definitions do not themselves claim execution or multiplayer acceptance.
