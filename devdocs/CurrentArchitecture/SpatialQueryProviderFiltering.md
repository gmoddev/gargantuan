# Spatial query provider filtering

World query preparation retains bounded semantic descendant traversal and ordinary
Part body filters. A BlockGrid contributes one opaque provider value, formed from
the semantic owner's complete ObjectId slot and generation. Its native query
proxies carry that value as immutable body-description metadata. This is not a
registry, serialized identity, pointer, or new ownership authority.

The native broadphase selects spatial candidates first. Ray, shape-cast and overlap
callbacks then apply category flags, collision masks, and exact Include/Exclude
membership against sorted body/provider values. Selecting a large grid therefore
does not enumerate every proxy into a 4,096-body query-preparation vector. Terrain
participation is a category flag; including its semantic owner sets a membership
bit. Excluding Terrain no longer expands every resident chunk into the body list.

Both body and provider lists remain bounded to 4,096 entries. Existing root,
descendant, candidate, result, coordinate and collision resource limits remain.
Unsorted backend filters fail validation. Full-generation provider values prevent
a retired semantic owner's slot reuse from matching an old filter. Domain-local
preparation validates roots before selecting providers; provider metadata never
crosses world ownership or grants query authority.

Static cube cuboids with matching collision/query participation now aggregate
within their existing 8³ native leaf, in groups of at most 128 convex children per
anchored provider. Meshes and other primitive pieces keep their existing provider
path; physical moving assemblies keep their existing hull/mass/coordinate envelope.
Each aggregate retains immutable original cuboids for exact ray-cell ownership
and overlap refinement. A leaf bounding volume never fills its air gaps. Unchanged
leaves keep their providers; replacement and teardown retire grouped resources
through the same native body owner. Grid pose updates reuse the immutable hulls.

Static grids no longer have the obsolete per-grid 4,096 body-filter quota: their
queries name one immutable semantic owner, regardless of the number of native
bodies. Each provider contains at least one original piece, so providers remain
bounded by the unchanged world ceiling of 65,536 reservations, which charges
original cuboids or noncube pieces,
not grouped bodies: packing cannot conceal extra shape work under a body count.
Thus a fragmented static construction can use one logical grid while still being
denied at an explicit bounded world resource budget. It does not
claim unbounded casts: genuinely dense ray/shape candidates still fail explicitly
at the existing candidate bound rather than returning an incomplete nearest hit.
Moving grids retain their existing 4,096 auxiliary provider ceiling, including
staged split/merge destinations; physical compound hull, cell, mass and coordinate
limits are unchanged. Ordinary Part and backend native resource budgets also
remain unchanged. Mesh consumer, shape, canonical/native byte and staging checks
still fail closed at their independent limits.

The unchanged Classic384 workload attributed its old denial to 4,210 providers
(2,899 mesh and 1,311 convex) while charging only 6,212 world pieces; it had not
exhausted the 65,536 piece budget. This attribution motivated retiring the stale
static filter quota, not raising a replacement constant or changing the workload.

Obsolete bodies retire before replacement creation within each participant. A
failed retirement stops that synchronization attempt; pending bodies from removed
grids block all new provider creation until retirement succeeds. This prevents
repeated edits from accumulating stale collider generations. Queries and actor
motion remain unavailable while synchronization fails. Ordering is per member,
not an atomic world-wide native resource swap: independent backend resource checks
can deny a transient replacement until an old member retires, and a later attempt
can then recover. No larger old-plus-new staging allowance is introduced.

`PhysicsBackendTests.cpp` adds backend category/provider, generation-reuse,
ray/shape/overlap and invalid-filter cases, plus a public Luau regression selecting
two grids with 4,400 total proxies through one semantic folder. Execution receipts
must be recorded separately; source assertions alone do not establish a pass.

`BlockGrid:GetCollisionInfo()` is a ReadDataModel observation of the bound world's
last-admitted collision reservation. Available means a native world participant
exists. Ready additionally requires current cells, assets, pose, configuration and
completed native provider installation/retirement. ReservedPieces counts merged
cube cuboids plus other geometric collision/query pieces, not occupied cells.
PreparedProviders counts the last admitted provider plan; InstalledProviders counts
currently installed bodies. WorldReservedPieces includes other grids in the same
effective spatial world. For a static grid, MaximumProviders reports the upper
bound implied by the global charged-piece budget, not a separate local reservation
or remaining capacity. For a moving grid it reports the unchanged auxiliary
provider ceiling. MaximumWorldPieces reports the unchanged world piece ceiling.
Before world binding, Available is false and other values
are unavailable/zero. Reading does not cook, synchronize, reserve or estimate a
future edit; an admitted edit may still await actual native provider installation.
These values do not account for independent terrain/mesh-resource budgets.

Ordinary Part overlaps still select the lowest semantic ObjectIds before result
truncation, independently of insertion or native broadphase order. The spatial
extension retains Parts, then Terrain, then grid-cell budget precedence. GridCells
are deduplicated and sorted by grid identity and Z/Y/X coordinates. A complete
nontruncated query retains every exact occupied intersection. A truncated cell
query exposes a bounded deterministic subset for its current provider layout,
with Truncated true; the API has not promised the globally lowest cell subset.
Page aggregation can change that valid truncated subset, so callers needing all
cells must subdivide an explicitly truncated query. Repeated queries of unchanged
geometry and provider state retain the same subset. Existing cast distance,
Part/Terrain precedence and semantic nearest-owner tie rules remain unchanged.

Binding tests add a rotated named-domain grid with 5,120 isolated cuboids, verify
provider reduction within the unchanged piece ceiling, exact occupied/air rays and
overlaps, local removal, read-only diagnostics and native readiness. The test is
pending execution until the native qualification receipt is recorded.

Additional quota-retirement regressions use one named-domain grid with 5,120
actual imported sloped-mesh providers plus a native cube. They require exact
narrow ray/air/overlap results, semantic descendant filtering and local removal
above the former quota. A small native backend consumer budget independently
denies partial mesh installation without exposing partial queries. A delegating
real-backend fixture injects failed `DestroyBody` calls: repeated edits must not
create replacement generations, removed owners block new allocation, actor motion
and queries remain closed, and successful retirement restores the new owner's
exact identity. These are source assertions until native execution is recorded.
