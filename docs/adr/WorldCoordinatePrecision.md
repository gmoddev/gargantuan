---
status: proposed
date: 2027-01-01
supersedes: null
superseded_by: null
---

# Keep world translation separate from local transforms

## Decision under review

Qualify a native, opt-in precision profile. Keep the existing compact profile
as the default. Only a host constructing a new DataModel selects a reference.
One unit represents one metre. The reference, an absolute position and a
spatial domain are three separate values. Preserve ObjectIds and activations
for runtime identity, document references for hierarchy and ownership, and
existing integer cell identities for edits. Relevance cells can be rebuilt.

This branch introduces a separate API and format for early adopters to test.
Their numbers and field names are provisional. Production distribution,
editor protocol changes, automatic conversion and a release range are outside
this decision.

## Why

A correctly acknowledged movement can stand still at a large binary32
coordinate. In the signed 100 km regression, 120 nonzero 1 mm commands
produced no motion. Translating a mining ray into an absolute float selected
the neighboring cell even though all tool calls succeeded. The translated
2,400-tick Ember Basin control at 10,000 km saved 631 block and 96 terrain
records. The local reference saved 633 and 98. An origin added after rounding
cannot recover that information.

An independent compact interior can already use local float32 geometry.
Converting every basis, vertex and shader to double would widen unrelated
data. A grid key alone gives discrete ownership without a continuous pose.
Use binary64 for the actor's authoritative translation and subtraction.
Keep rotation, collision shape, render geometry and compatibility projections
in local float32. The chosen form stores a local double triple plus an exact
signed reference. This avoids repeated accumulation at the global magnitude.

## Constraints and consequences

- Preserve the existing movement owner, collision query, transfer admission,
  gameplay authority, event delivery and journal behavior. A correction
  restores the precise position before replay. A solver may shorten or
  redirect a request.
- Check every narrow conversion at the new boundaries. Require finite inputs
  and enforce the local envelope independently of the outer address range.
  The reference is immutable for a live DataModel. No loop of property writes
  may stand in for a solver reference change.
- The published reference includes scope, effective world and activation.
  A wrong receipt cannot authorize delayed work. View choice alone cannot
  reassign an actor. Preserve the previous coherent frame on denial.
- Refuse lossy legacy export, unsupported session combinations and mixed
  state before adoption. Keep private GSES and GCHR versions separate from
  authenticated and managed profiles. Retain all existing terrain and grid
  admission requirements. Bind a spatial transfer to the precise source
  even when its float projection is unchanged. Keep destination selection
  within the existing admitted landing and local CFrame contract.
- Use the existing optional Box3D mixed mode for continuous solver trials.
  Keep one solver and one body identity for interacting shapes. Subtract the
  caller's reference before narrowing a query result. Changing the reference
  never requires a property write or a second collision world. A binary-wide
  option affects compact projects in that binary too. Qualify it separately
  and retain the default build until a release decision.
- Expose a synchronous rigid-body observation for independent local views.
  The solver owns motion. A view takes a copy with its own reference and
  scope, without rewriting a body, changing its activation or notifying
  observers. The cost is per requested body per reader. Full render, script,
  storage and networking support for rolling references remains open.
- Public native structure sizes can change. Rebuild the engine, native
  consumers and tests together. This branch makes no plugin ABI guarantee.

## Qualification and rollback

Use [the implementation contract](../../devdocs/CurrentArchitecture/WorldCoordinates.md)
and its regressions. Compare against the movement oracle, edit identities and
save bytes separately. Test the origin and signed distances, stale callbacks,
reference disagreement, malformed input, insufficient budgets and clean
re-entry. Measure both profiles under the same workloads.

Retain the original compact project and executable together. New scenes go to
a separate destination. To roll back, close the test session and all readers,
restore the matching executable and original project, then start a fresh
session. Keep a matching reader for precision-only edits. Do not round a
new-format scene into the original file. Moving an active interacting group,
project conversion, live upgrades and deployment need separate qualification.
