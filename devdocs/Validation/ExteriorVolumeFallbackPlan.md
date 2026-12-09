# Restricted volume demand inside exterior cover

`BuildExteriorVolumePlan` is a private pure planning component for the existing
Terrain source owner. It accepts a complete2D height plan and turns each level0
volume-fallback XZ cell into an explicit volume subdomain across the requested
camera Y interval. Height node MinimumY/MaximumY do not bound all caves, overhangs
or authored/edited content; they never truncate that volume or certify air.
The cached Y interval encloses the entire current 32-sample observer cell,
including its upper endpoint, plus the requested distance on both sides.
Additional fringe is retained demand, not inferred empty content.

The component builds a normal3D dyadic forest only where its cells intersect
these subdomains. A parent is replaced by all children intersecting the declared
domain, together with complete necessary2:1 balancing splits. Other children are
counted as excluded demand, separately from empty-source certificates. Canonical
near requirements run before other forced refinement. Coarse vertical siblings
retain ordinary VolumeV1 LOD/source semantics; the entire column is not forced
to canonical resolution merely because one surface interface needs level0.

Leaf and record counts come from the existing owner's remaining shares, bounded
by1024/1536. Temporary node/split/output/island storage is preflighted. A denied
split leaves the complete old structural domain partition but sets
RequiredComplete=false and CapacityLimited=true; it cannot grant canonical
interface readiness. Cancellation and unsupported numeric/input bounds return a
typed result. Source/geometry/work/renderer quotas remain independent.

`IsExteriorVolumePartition` is only an integer structural check: disjoint current
dyadic leaves partition each declared requested volume, with one root lineage and
no duplicate/overlapping leaves or islands. The owner must separately require
current actual source jobs/empty-derived certificates, exact clipping to those
domains, matching actual shared contours/material regions, immutable identity
fences and atomic render admission. Structural completeness is neither scene
readiness nor canonical/collision coverage. Mixed coverage accounting remains
separate from the legacy27-cube volume roots.

`BuildExteriorVolumeClips` constructs the exact complement of those islands
inside each actual volume source tile, using bounded32-sample XZ masks and
coalesced row rectangles plus the requested Y cuts. It uses the existing512-box
and captured work allowance; fragmentation denial requires source refinement or
volume fallback, never omission of an unknown region. The existing bounded
`SubtractExteriorVolumeCoverage` wrapper gates the actual source triangles before
the existing `SubtractVisualCoverage` cutter removes outside-demand geometry while
keeping the original local material frame. Actual resulting draw geometry must
be captured by the shared-contour helper; an uncut Base is not an interface
witness. The legacy cutter treats cut boxes as closed: it can erase a complete
positive-area triangle coplanar with a retained domain's cut face. The wrapper
therefore returns typed `NeedsVolume` whenever an actual triangle has positive
area inside any cut-face rectangle. This conservative gate applies to every
complement face, using exact f32 plane equality and fixed double-precision 2D
polygon clipping; no epsilon shrink or fabricated boundary is used. Disjoint
coplanar triangles and zero-area touches pass. Crossing triangles still use the
unchanged cutter. Every failure preserves output and requires the owner to keep
the old complete cover or obtain an actual compatible volume representation.

The gate has at most1KiB fixed scratch, checked against the same captured work
allowance and released before the cutter's allocation-owning work begins. Clips,
source pins, and installed/canceled output storage remain separately charged by
the owner. Cancellation is checked per triangle and cut box. The returned boxes
have no independent source/plan identity: the owner must retain current immutable
domain, source/override/physical, grid and actual cut-mesh fences through atomic
publication. The wrapper itself does not grant visibility, air or collision.

Focused controls cover the original actual coplanar loss, all six face directions,
positive-area denial preserving output, ordinary crossing/clipped coordinates,
disjoint/touch cases, retained attributes and quota/cancellation/input denials.

The component is connected to shared-owner acquisition and actual domain cuts;
complete mixed selection/publication remains pending. Prepared inputs cannot
grant admitted mixed coverage.
`gargantuan_exterior_volume_plan_tests` covers256/512/1024 requested volume measure,
canonical near leaves,2:1 adjacency, excluded demand, coarse vertical siblings,
missing/duplicate partitions, low-capacity whole-split denial and scratch/cancel
bounds. Source author has not executed native tests or workload measurements.

## Composed Windows component evidence — December 2

Root implementation `7ccf7a571` includes production correction `933f41727` plus
test-only fixture corrections. The affected two-target incremental build154
passes in 13.813 seconds, with unchanged production objects carried from build153.
No unrelated full suite was rerun.

| Control | Result and exact scope |
|---|---|
| `CompletionExteriorVolumePlan04` | PASS 0.157 s; nine islands at 256/512/1024 m use 42/50/58 leaves and 62/78/94 structural records, with 770,048 bytes of declared planning scratch. Requested whole-cell Y measure, canonical near leaves, adjacency, exclusion, clipping and denials pass. These synthetic structural counts do not certify an actual landscape. |
| `CompletionExteriorDomains02` | PASS 1.891 s; real source/worker preparation, restricted XZ requests, canonical top plus coarse lower siblings, stable subcell demand, changed nonempty Y cuts and a second fallback island. Admitted mixed fallback count must still be zero. No canonical page, revision or collision grant follows. |
| `CompletionExteriorDomainExit02` | PASS 1.437 s; both workers held before queued domain work, observer leaves exterior without a policy reset, captured work remains charged and the old token is stale. After drain, bounded legitimate legacy scheduling reaches the same request bounds/stride with a fresh token. This proves queued cancellation and eventual same-address retry; it does not prove the same tile record survived legacy replanning or cover an already-executing decode. |

SourceResidency executable SHA256:
`cbab91a424afafc19676cfa671b9a4881849fca5d0cd1862d0036124e9d6ec2e`.
Planner executable SHA256:
`70b733dc62d531eb4e574967a6790397d94eb06701cf56dacb75d46e0a9ced2d`.

Independent source review found missing changed-plan cache identity, missing
Ready-cut reprepare and exit-active liveness handling; corrections are composed.
A later temporary cover/job reservation overlap is also corrected. Review
supplement SHA256:
`30600bb44cf93e95f80960adc0ddb45f8aea016dda25707dc497750c8e791cf4`.

All three first controls failed and remain retained. Their corrected fixtures
use a lower plane at -176.25 m that actually crosses the changed requested cut,
allow legitimate earlier legacy requests before requiring the exact old address,
and expect the whole-cell upper Y bound consistently with the independent
volume measure. No acceptance equality, contour, resource bound or authority
criterion was relaxed. Full mixed geometry/material admission, actual-game
coverage, performance and final sanitizer acceptance remain open.
