# Exact disappearing-component transition preflight

Native Journey09 remains a failed gameplay result. Its complete delayed trace
contains 103,577 records with zero drops, approximately 180–251.916 seconds,
SHA256 `42b5317fa7b0a8e460d11f06edf4d7bd108bb8071e3c3e100f1ef3752a28fc40`.
It records 60 late transition-refinement events for 59 distinct coarse keys:
48 level-1 events and 12 level-2 events. Only one coarse key is rejected twice.
The 59 keys imply 472 distinct direct child addresses. Of those, 456 are
extracted in the window, all after the corresponding rejection, with median
delay 289 ms, p95 778 ms and maximum 1.642 seconds. The remaining 16 children
are absent at the tail. There are 1,057 unique extraction addresses after the
stationary stage begins near 192 seconds. These are newly discovered cohorts,
not thousands of repeated extractions at one address.

Native transition execution totals 1.346 seconds across 463 spans, compared
with 36.956 seconds Compute execution in the recorded window. A broad negative
cache or faster triangle loop does not by itself address those late generation
waves. Existing RejectedNeighbors memoizes immutable whole-neighbor signatures,
and the face-certificate count ends at 1,861 below its 2,048 ceiling. The trace
does not distinguish the different Degenerate causes; it does not prove that
every rejected coarse tile has a mathematically unavoidable topology loss.

The bounded candidate moves one exact existing rejection earlier. For each
fine-face 3x3 block, BuildVisualTransitionFace rejects when all four coarse
corners have the same density sign but another fine sample has the opposite
sign. A component disappears at the coarse representation. VisualFaceCertificate
now derives six cached bits from the same current face sign lattice using the
same predicate as the full builder. It examines at most 256 blocks per mixed
face when capturing a certificate; there is no per-frame volume/noise scan.
Uniform faces skip that scan. Added fixed metadata is included in existing
sizeof-based certificate accounting.

Publication considers the bit only for an actual selected Cover.Wanted next-
coarser dyadic face, with current Ready fine and coarse face owners and a fine
base mesh. Same-level, arbitrary nearby, reversed, edge-only and corner-only
contacts cannot trigger it. Current source/override refresh removes affected
halo certificates, accepted worker inputs are revalidated before RememberFaces,
and the existing plan/face/forced/optional epoch and physical-snapshot gates
still precede publication. The preflight retains no worker snapshots or payloads.

The future-cover branch marks the same coarse MustRefine state and calls the
existing forced-refinement path before reserving another seam preparation. The
whole-root rollback and old compatible publication remain in force. At most
eight coarse identities newly enter preflight refinement per Publish step;
further work defers to a later step. The full transition builder remains the
geometry oracle for every non-preflighted case. Exact density, materials,
boundaries, collision readiness, edit authority and all source/geometry/work
budgets are unchanged. This is not a successful seam, air proof or heightfield
substitution.

The fixed trace event SourceHierarchyTransitionPreflight emits once when a
coarse identity newly enters MustRefine: id is the fine generation, related is
the coarse generation, x/y/z are the coarse key, and units contains
`(CoarseLevel << 8) | Face`. The existing late TransitionRefinement event remains.
Unique key/generation counts must be compared when measuring eligible fraction;
do not assume all 59 historical rejects satisfy this predicate. Publish gate 20
denotes the per-step preflight limit. The C++-only SourceVisualInfo counter
TransitionPreflights is cumulative scheduling diagnostics and is absent from the
public Luau/wire record.

`gargantuan_sourceresidencytests --visual-transition-preflight` authors focused
controls for all 512 sign cases (62 disappearing patterns), an independent
full-face reference scan, all six faces at interior and tile-edge/corner blocks,
complementary phases, negative coordinates, actual dyadic selection and denied
edge/corner/reversed contacts. Actual extracted MC33 plane/cave surfaces compare
the cached decision with the full transition oracle; accepted material halos
and cancellation rollback remain exact. A real source scheduler fixture requires
an early preflight with one native job maximum and the eight-per-step bound,
then checks physical preemption, policy cancellation and absence of old face
facts in a fresh neighbor/source epoch before new data arrives. Existing regional
override and queued publication lifecycle controls run under the same flag.

These controls were not executed by the implementation lane. No native/remote
workload or foreground automation was started. Focused native execution and the
owner-controlled affected journey must measure whether eligible early rejects
improve child-generation scheduling. Journey09's failed coverage and all prior
receipts remain retained; no complete Far recovery is claimed.
