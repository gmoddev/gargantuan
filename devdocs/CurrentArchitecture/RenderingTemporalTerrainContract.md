---
status: qualified-renderer-contract-proposed-terrain-consumer
owner: rendering
last_verified: 2026-12-07
---

# Temporal history seam for independent Terrain representations

This renderer-facing handoff accompanies isolated Rendering Foundation 10 from
`5d0d73e37`. Frozen TV1 `286fda38` and Groundwork/TV2 are independent owners, not
dependencies or qualified runtime pairings. It does not change Terrain generation,
physical readiness, source availability, coverage selection or publication policy.

The consumer clock is the last successfully submitted rendering for the exact
native view. A simulation tick, prepared CPU resource, publication receipt,
mailbox delivery or latest camera acknowledgement is not that frame. Skipped or
busy viewport submissions consume no temporal state. Submitted images later
superseded by the mailbox still belong to the ordered rendered history chain.

For future valid surface motion, bind current and previous submitted witnesses to:

- The view lifetime/epoch, submitted sequence, actual camera and raster jitter.
- The actual chosen representation/domain/mesh identity and topology/vertex or
  sample-resource revisions, with immutable backing held through native completion.
- The selected height/normal/tint payload, grid extent, regional origin/scale,
  reusable-template interpretation and any deformation/morph phase.
- Material field, palette, format/mips/wrap/alpha and actual sampling-view identity.
- Complete current and previous rendered bounds and display/physical masks.

A shared template pointer, unchanged canonical geography or repeated byte count
alone is not an interchangeable rendered position field. Terrain owner ObjectId
alone is not a regional key: many native regions share it. Preserve domain and
actual mesh/sample identity. Previous local positions reconstructed from a height
payload require that exact previous payload and interpretation; the current
payload cannot stand in for it.

The first F10 implementation does not retain TV1/TV2 height history. It uses
camera-only reprojection for unchanged supported mesh witnesses. New/retired
regions, edits, source/sample changes, coarse/exact switches, categorical/palette
changes and unsupported deformation must reject history over conservative old and
new visible footprints, plus depth-disocclusion rejection. Opaque-only depth does
not provide valid motion for transparent layers. Regions with uncertain bounds
fail closed; complete view invalidation is the bounded fallback if local support
cannot be proven. A mask outside the actually changed footprint must not grant
new coverage or authority to the terrain owner.

Physical-mask coexistence remains a Groundwork/Terrain contract. A temporal
sample cannot conceal a coverage hole, certify collision availability or replace
the actual requested/chosen draw witness. A physical fallback and its optional
coarse exterior may have different temporal eligibility. Atomic cohort/collar
and complete material/geometry closure still precede display admission. Retired
resources remain charged/alive until their actual renderer users retire; temporal
reuse does not extend canonical durability or create a publication permit.

Future regional velocity could reconstruct both submitted height fields and
project their exact positions without duplicating the source authority. That is
a separate implementation/measurement decision. Until then, explicit local
rejection is the supported integration behavior. No Groundwork/TV1/TV2 source,
worktree, representation or defaults are adopted by this handoff.
