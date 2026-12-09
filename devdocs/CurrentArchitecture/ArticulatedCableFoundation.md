---
status: current
owner: physics
last_verified: 2026-12-02
related_code:
  - assets/examples/articulated-cable.luau
  - tests/ArticulatedCableTests.cpp
related_adrs: []
---

# Segmented cable authoring

`assets/examples/articulated-cable.luau` demonstrates hanging/tethered structures
using existing rigid Boxes, ordinary Attachments and native BallSocket joints.
It is an explicitly segmented cable/chain approximation, with twelve thin links,
one anchored support and an end weight. There is no new class, solver, force
callback or authoritative transform animation. Its station is at X=-30, Z=4.

The example costs fourteen rigid bodies and thirteen native joints. Each
additional link adds one body, one joint and two authoring Attachments. More
segments increase contact/island/constraint work and can worsen error propagation
under high end-load mass ratios. Resolution is a creator choice, not a free
increase in rope fidelity. The fixture uses gravity 30 and the default four rigid
substeps. Its regression executes the exact public Luau example, measures adjacent
attachment separation, checks hanging-load retention and impulse response over
420 fixed steps, and checks complete teardown and generation-safe reconstruction.
Execution and measured error values belong to the campaign validation receipt.

Collision group 2 excludes other group-2 bodies while retaining ordinary scenery
contacts; `CollideConnected=false` also disables immediate neighbor contact. This
demo policy avoids self-contact instability but permits links to pass through
one another. Change groups/masks for a game's actual mechanisms. This does not
establish self tangling, one-dimensional rope collision, a stretch/bend material
model, continuous cable contact, arbitrary segment counts or high-load accuracy.
Ball sockets allow free relative rotation; they do not model cable bending
stiffness or torsion. The native joints retain their ordinary serialized and
replicated configuration/authority contracts, without a separate rope protocol.

This is useful for hanging weights, segmented tethers and chain-like authored
structures within a measured operating envelope. Dedicated one-dimensional
rope/cable topology, rendering and collision remain separately scoped; the rigid
approximation is not relabeled as that unsupported backend feature.
