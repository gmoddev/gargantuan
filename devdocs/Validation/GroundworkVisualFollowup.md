# Groundwork visual follow-up — bounded evidence

Computer Use is off. Filament, Studio, Node and dependencies are untouched. No
merge or publication. Exact source, binary, package and evidence identities are
recorded by the campaign's `Promotion/VisualFollowupReview.json`. Frozen runtime
VisualNative03 contains the production changes described here; older closures
remain unchanged.

## Implemented and verified

- Dense-index blend conversion preserves canonical geometry and weight order.
  Terrain render/surface gates pass. The matched current-controller walking pair
  is reported in the material ADR, including the memory regression.
- Source previews remember at most512 successful empty tiles per view epoch,
  free target/halo capacity, separate fine extraction from reducer work limits,
  and no longer assume DetailedDistance is physically resident. Native source,
  render and surface gates pass. The new inner-radius test publishes fine visual
  geometry without Field pages, logical edits or collision/area readiness.
- Actual Groundwork foliage materials alone use opaque-pixel MASK and two-sided
  rendering. The real block/material fixture reproduces sky through the canopy
  interior and missing wood top before, then visible foliage and wood after.
  Terrain/wood intersection, occupancy and removal stages are retained. This is
  a game asset correction, not a global native culling change. More exposed leaf
  faces and loss of opaque aggregation eligibility have a real cost. Exterior
  silhouettes/palette remain, but27,813of307,200pixels differ by up to29/255;
  top-face texture/shading changes are visible. No pixel-identical claim.

## Product limitations retained

The owner seed string871904 is distinct from numeric871904. Full-game captures
at the settlement junction near(-137.25,29.74,-96.68) compare blended, unblended
and single-material rendering, with identical camera poses and LOD disabled.
They isolate the repeated path wedges to material classification/interpolation
at this location. They do not prove every earlier protrusion report has the same
cause. Four separate groundwork-seed halos have no MC33 interior vertices; the
speculative interior-vertex cause was rejected and the extractor is unchanged.

Matched128/256/512/1024m demand tests retain full scenery, two camera elevations,
eight seconds per pose and diagnostic fog-off. Optional extraction denials fall
to zero, but screenshots still show disconnected Terrain tiles and an exposed
prepared-world edge. Target counts and a clamped far plane do not establish a
complete radius.512/1024m remain exploratory and are not added to the game menu.
BlockGrid scenery remains bounded to nine nearby regions. No distant forest or
settlement source is implemented. Loading interruptions and increased observed
process memory remain open. See the concrete handoff below.

## Smallest coherent distant-source handoff

Existing procedural Terrain requests are fixed32³ leaves at one spacing. Each
preview needs a full35³ fine halo; exact-collar reduction happens after generation
and extraction. It cannot make wide horizons cheap. Rejected raw2:1 extraction
loses thin caves and mismatches seams. Resident BlockGrid aggregation cannot draw
definitions/cells from regions never materialized. Increasing distance/caps alone
does not address either source of work.

The next foundation should extend the existing spatial coordinator with bounded,
level-keyed immutable **visual** source tiles. Authored worlds supply an offline
verified hierarchy; procedural worlds supply deterministic pure tile inputs/results.
Both bind source version, lattice/extent, palette and asset pins, audience, durable
override revision and lifetime generation. One shared admission/cache/worker owner
must charge decoded input, prepared geometry, retained publication and upload work;
physical demand preempts it. Stale/canceled work cannot become a replacement tile.

Coarse/fine boundary ownership, exact refinement collars, hysteresis and cave/thin
feature preservation need an accepted topology contract before coarse extraction.
Visual tiles must not grant collision or query readiness. BlockGrid visual sources
need logical cell/definition/material and cross-region feature ownership independent
of resident Instances. Edits must invalidate or recompose affected hierarchy levels,
including retired regions, before a stale summary is reused. Nearby exact gameplay,
collision and durability stay authoritative. This is a shared authored/procedural
foundation, not a second Groundwork streamer or a terrain-only heightfield shortcut.

The extension crosses public source contracts, persistence invalidation and shared
resource ownership; it is larger than a cap adjustment. No partial private source
API is introduced in this follow-up.

## Evidence discipline

Before01 canopy setup failed due to an unavailable optional image package; worker
captures now use raw RGB and local conversion. A large inline density visual
fixture lost its EditorHost response; it is retained as an infrastructure failure,
not an extraction failure. Real-game seed-matched captures replace that diagnostic.
Early empty-target tests passed their weaker coverage assertions before the fix;
they are not failing starvation reproductions. Camera-origin differences in the
first distance pair are retained; the later pair pins camera coordinates.
No broad suite, new foreground harness, installed motion or GPU-duration claim.
