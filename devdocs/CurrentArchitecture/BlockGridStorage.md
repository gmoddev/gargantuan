# Native BlockGrid cell field and binary dataset

## Bounded logical visual proxy aggregation — source candidate

`AggregateVisualFeatures` consumes an immutable final visual recipe and pinned
definitions. It does not materialize cells or grant collision/query coverage.
Only ordinary cubes with fully covered Opaque/MASK material faces can merge;
actual cutouts, transparent, custom, slab, wedge, stairs and clipped pieces remain
exact. Definition IDs and orientations never mix. All foreign original material/
orientation pieces, including otherwise eligible wood or soil cubes, block newly
expanded hulls. A bounded immutable BVH with eight-reference leaves performs that
query; no quadratic all-pairs scan is required. Same-material unsupported shapes
also block expansion. Zero-error unions can still merge without adding coverage.

Candidate groups use a stable signed spatial lattice and deterministic recursive
partitions. A proxy contains every original box. Zero-error unions are preferred;
otherwise a whole-hull certificate is required against the **original** boxes.
The cheap certificate bounds the farthest hull corner's distance to one reference
box. The general certificate subtracts the union of reference boxes expanded by
MaximumError/sqrt3 from the hull; empty remainder proves every added point is
within the declared Euclidean error. Different aspect ratios and disconnected
boxes cannot pass on centre distances alone. Errors never accumulate through
previous proxies.

Protected clear/history and exact-resident volumes are eligibility barriers:
intersecting groups can only use certified zero-error unions. They are not clear
commands reapplied after later fills. The caller must retain/provide that
provenance; authored snapshots without it must choose a conservative policy.
This pure module does not select distance, change public settings or introduce
another coordinator. Integration must derive error from an explicit creator
screen-error policy, use distance tiers/hysteresis and the existing source worker,
and charge retained baseline, protection, proxies and scratch through its owners.

Input is bounded to65,536pieces and protection boxes,128members per candidate,
256certificate fragments and a bounded proof-work allowance. Work exhaustion or
failed certificates retain exact pieces; output denial never silently drops
features. Original noneligible draw order remains unchanged. The new native
`gargantuan_logical_visual_aggregation` regression covers error, aspect ratios,
protected holes/refills, materials/orientations, signed order, MASK eligibility,
work/output limits and cancellation. Execution and actual1024m capacity/appearance
are not established by this source-only candidate.

## Logical source-backed visual candidate

An empty static BlockGrid with collision/query disabled can bind an explicit
offline-server logical visual source. Its pinned definitions/materials remain
ordinary BlockGrid metadata. `TakeVisualRequest` is driven by the existing
WorldRoot camera/visual-policy opportunity and shared level-keyed tile planner;
there is no second public demand registry or physical provider. Procedural
callbacks obey source-version, owner/script epoch, deadline, scope, membership,
configuration and definition-pin admission checks.

Optional paired integer `MinY`/`MaxExclusiveY` declare logical cell-space vertical
content bounds. The same WorldRoot demand owner then uses complete128-cell scenery
roots, intersected with that vertical range, rather than a Terrain megatile whose
exact forest recipe could exceed payload limits before refinement. Root demand
is ordered near-first and includes one preparation ring when the256-record budget
permits. Larger configured extents may increase the root level and report
CapacityLimited, preserving complete coverage rather than silently dropping tiles.
At1024m distance on a two-metre grid with[-8,49) content,242 complete roots fit;
this is a deterministic planner check, not a generation-throughput measurement.

Authored sources require `SourceGrid` in ConfigureVisualSource. Native captures
the actual immutable Field and hydrated definition pins, capped at8MiB within
the16MiB source budget. The source must share the template's cell chart and
DataModel; a map parented outside Workspace is supported without activating far
collision/query/render cells. Existing native demand prepares captured leaves
on the same bounded worker pool, without a Luau callback. Uniform cube content
merges into boxes; partial/rotated shapes preserve unit geometry and orientation.
Committed edits, configuration or asset revision recapture/invalidate while the
source grid remains live. Destroying the source retains its last immutable
baseline, so map retirement does not erase distant content. Configure with a new
SourceGrid explicitly replaces that baseline; no save/durability grant is implied.

Requests expose grid-cell-space tile bounds, Level, Stride and zero-based Batch.
`CompleteVisualRequest` accepts up to4096 ordered Features with exact Min and
MaxExclusive boxes, an authored Definition/Orientation or `Clear=true`, and
definition digest Bindings. `More=true` continues a recipe without publishing it
partially. At most256batches,256demand records and16MiB retained payload per source
are allowed; a world admits at most four source templates. Failed/unknown work
never becomes certified air. Empty completed recipes explicitly certify visual
air only. Invalidate withdraws old derived data/tokens after logical edits; no
cell/sample persistence format changes or implicit durability claims occur.
An expired generating token is replaced while its previously acknowledged More
batches remain retained. A fresh request for that tile reports the continuation Batch;
a creator must retry its unacknowledged payload under the fresh token, including
a final result whose coroutine has already completed. Fresh Batch zero means a
new prefix and requires new override retrieval. A creator evicting a resumable
producer must explicitly invalidate its region so an orphaned accepted prefix
restarts at zero; silently forgetting a nonzero continuation is insufficient.

Final recipe admission now queues immutable metadata/batches onto the existing
TerrainRuntime two-worker pool through WorldRoot. The worker builds the ordered
box Boolean using a bounded16³ spatial index, not an all-prior-feature scan on
Main. It reads no DataModel or live Grid. Up to two logical preparations share
16MiB globally through variable reservations covering retained inputs, immutable
pins and bounded scratch, including canceled work until the last callable drains.
Complete may return Busy without consuming the token; producers retry the same
result. Preparing, current preparation bytes, global job count and LastFailure
are separate from generator completion and visual Ready. Physical Terrain demand
or edits preempt these optional tasks cooperatively. There is no fallback pool
or lazy Physics initialization when the existing runtime is unavailable.
Canceled completed recipes resume from their immutable native input after physical
priority clears; they never request a fictitious Luau continuation batch. Renderer
retention additionally checks that the native source still owns each tile identity,
so camera retirement cannot accumulate obsolete tiles behind a failed replacement.
Descriptor/tile map records and retained vector capacities are included in logical
geometry charges alongside mesh, material-range and instance data.
Stable publication opportunities compare a bounded same-owner dependency snapshot:
world activation/policy, source lifetime and admission/retirement revision, source
membership/configuration/assets, captured tile identities, certified resident bounds
and the remaining shared ordinary-LOD budgets. A complete unchanged cohort retains
its existing maps and immutable draw closure without copying/scanning/sorting its
instances. Ordinary BlockGrid deltas still merge the prior logical range; full
resync republishes meshes normally. Incomplete preparation continues progressing,
and changed ownership or dependencies withdraw/rebuild through normal admission.
The snapshot commits transactionally with its publication and resets with renderer
scope; its vector capacities are charged to the same logical resident budget.
It is derived renderer state, never a second source or readiness authority.
An incomplete cohort retries unchanged input only while retained tile/descriptor
state actually progresses. A persistent unchanged capacity denial retains its
incomplete state and bounded diagnostics without repeatedly walking instances.
Source/dependency or policy changes retry normally; a publication-byte denial
records the exact required allowance and retries when that allowance becomes
available. Unprepared candidates release discarded instance-vector capacity while
retaining descriptor progress. No denial becomes certified coverage or readiness.
The32-descriptor quota counts every expensive mesh/section attempt, including
certified-empty partial shapes. Empty results retain explicit proofs in the same
bounded descriptor map, without a synthetic GPU identity. Tile proof references,
map records and ownership stamps consume the existing logical resident budget.
Proof progress participates in retry decisions, so a tile with more than32distinct
empty charts can complete over several opportunities instead of repeating all
clips or freezing after its first quota denial. Source lifetime/revision,
membership/configuration/assets and renderer-world activation fence reuse;
retirement and disabled policy release the proofs through normal publication.
Actual logical renderer coverage is copied through immutable publication/projection
to EditorViewportVisualDiagnostics, separately from source Ready/Visible counts.
Required counts current demanded leaves, including pending source demand. Held
requires admitted selected renderer coverage (or a prepared certified-empty tile),
allowing a valid held ancestor. Incomplete is Required minus Held. CapacityBlocked
counts source-available missing coverage under an unchanged renderer capacity
denial, not ordinary source preparation.
Capacity-denial attribution is owner-scoped unless the actual denial concerns
the global draw closure; another source's unsupported shape is not relabeled
as capacity exhaustion.
Owner lifetime/revision, world activation
and policy accompany the counters; aggregate counts cover all sources, with up to
four owner detail records and explicit SourceCount/OwnerCount. These observations
grant no collision, query, source or gameplay readiness.

The native owner requests coarse parents before refinements and holds a ready
parent until every child result is complete. Renderer preparation independently
holds the previous admitted draw cohort until replacement geometry is complete.
Shared descriptor meshes bind definition, orientation, box dimensions and exact
authored UV phase. Repeated logical boxes use native display identities and
ordinary renderer instancing, never forged ObjectIds. At most32new descriptors
and one new tile recipe are prepared per publication. Source payload, retained
descriptor/instance closure, publication and GPU ownership remain separate
accounting domains; optional BlockGrid geometry and draw closure consume the
existing BlockGrid half of WorldVisualPolicy budgets.
Ordinary native BlockGrid LOD bytes are subtracted from that same half before
logical descriptors are prepared or retained; these are not independent pools.
A same-key replacement subtracts the replaced tile's retained capacity before
admission. Optional overflow preserves still-owned prior selected cohorts where
they fit and emits a capacity diagnostic, instead of repeatedly withdrawing all
valid far scenery. None of these paths raises policy or publication limits.

RegisterVisualResident(Grid,Min,MaxExclusive) associates creator-certified exact
near regions, including air, with the actual grid's generation/membership and
configuration. Multiple regions may share one grid. Unregister takes the same
grid and bounds; dead or reassigned grids cease suppression automatically. These
associations clip derived boxes and grant no collision/query readiness. The game
must register only after its existing exact-region readiness guard succeeds.
Ordered clears create actual cube pieces and jamb surfaces; exact nearby cells,
queries, collision and durable overrides remain authoritative.

This source checkpoint is under active integration. Native source/projection
regressions and GPU/game acceptance are not yet executed. Native slab/wedge/stair
Boolean pieces retain their original shape chart. Face polygons are clipped and
cut caps use the native convex pieces, preserving the missing stair quadrant and
authored face materials/UVs. Imported custom mesh Boolean intersections still
deny unsupported caps rather than stretching geometry. The ongoing campaign owns
that topology prerequisite, source-recipe throughput and actual256/512/1024m
coverage qualification; method existence alone does not close them.

## Coplanar two-sided cube faces

Masked two-sided cubes can retain both opposing faces at a shared boundary.
Their front/back pairs then compete at identical depth. Asset resolution derives
six `FullPixelCoverage` booleans from the exact pinned face material and image
alpha: only Opaque or a MASK whose minimum alpha (including base factor) meets
the cutoff qualifies. Actual cutouts, transparent, missing and custom mesh inputs
remain conservative. This metadata is derived, never persisted or creator-set.

For ordinary cube-face extraction only, a two-sided back is disabled when the
opposing cube front is both guaranteed fully covered and still emitted. Both
authored front faces and their original UV/material mappings remain. Exterior
and isolated faces retain two-sidedness; neighbor removal restores it through
the existing topology rebuild. Wood-face suppression, gameplay/collision/query
participation and the resident aggregation eligibility rules are unchanged.
The renderer does not track camera containment or modify authoritative cells.
Focused render-edit tests cover covered and genuine-cutout pairs and removal;
the actual-library canopy sweep crosses boundaries in both directions. Native
execution and image assessment remain the campaign owner's qualification gate.

The opt-in [exact resident visual aggregation candidate](../Validation/BlockGridVisualAggregationCandidate.md)
derives distant page geometry from immutable exact cells without changing storage,
query or collision admission. Its source-only status, sampler/material eligibility,
cache bounds and required renderer/game acceptance are recorded separately.

The world-scalability candidate's [provider and collision grouping contract](SpatialQueryProviderFiltering.md)
adds leaf-local static cube aggregation and read-only `GetCollisionInfo()`
diagnostics. Static provider counts are bounded by the unchanged 65,536 world
piece budget, rather than the obsolete 4,096 body-filter quota. Moving grids
retain their 4,096 auxiliary provider ceiling and all assembly limits.

For an opt-in rejected-candidate trace, launch the native process with
`GARGANTUAN_BLOCKGRID_ADMISSION_DIAGNOSTICS=1`. An admission failure then reports
its actual reason, candidate provider split (mesh/convex), semantic piece lower
bound, prior world reservation and candidate leaf/cell counts in the synchronous
`[BlockGrid:Admission]` error. Counts describe the rejected candidate, not
`GetCollisionInfo()`'s accepted state. Piece traversal stops after the existing
piece ceiling, so the diagnostic labels that count as a lower bound. This switch
does not change admission, collision participation, provider or assembly limits.

The grid owns signed integer cells. Air is implicit. The private 8³ leaves use a single value for uniform occupancy, sorted index/value pairs for at most 64 occupied cells, and dense values for mixed higher occupancy. Stone and Brick have stable definition IDs 1 and 2. ID 0 is air and accepts only orientation 0. Occupied cells accept 24 proper cube orientations, with 0 as identity. Data has no per-cell Instance, worker or simulation tick.

Coordinates range from −1,048,576 through 1,048,575. A half-open maximum can equal 1,048,576. Edits admit up to 1,024 commands and 32,768 cumulative visits. The field caps live pages at 16,384, occupied cells at 1,048,576 and its encodable dataset at 16 MiB. All checks happen before installation. A changed command batch advances one data revision. A rejected batch or one that restores its original state preserves the old data and revision. Immutable page payloads allow existing snapshots to keep their own contents.

An optional synchronous provider admission sees the exact candidate through an overlay of the prior directory and prepared changes. A provider can read a candidate cell, enumerate candidate pages, or inspect changed pages including removals. The overlay expires as the callback returns. Installation moves prepared nodes and releases old references. Provider denial keeps the prior source intact.

Studio-origin cell edits enter the ordinary DataModel transaction history. Only that path captures the changed coordinates' before/after block values, budgets their retained vector capacity and honors implicit or explicit transaction ownership. Repeated commands targeting one position produce one semantic difference. Undo and redo validate each expected current cell before applying any differences. A changed touched cell rejects replay, while edits outside the touched set survive. Replay submits one bounded atomic cell patch, including up to 32,768 individual restored values. Gameplay placement allocates no authoring inverse.

The little-endian dataset starts with ASCII `BGRD`, version byte 1 and an unsigned 32-bit leaf count. Leaves appear in ascending signed Z, Y, X order. Each begins with three signed 32-bit X, Y, Z origin coordinates aligned to 8 and a one-byte storage tag. A block record is a 16-bit definition and 8-bit orientation. Tag 0 carries one occupied uniform block. Tag 1 carries a 16-bit count and strictly increasing 16-bit local offsets paired with occupied block records. Tag 2 carries 512 blocks in X-fastest order. Empty pages, noncanonical forms, unknown definitions and rotations, repeated pages, excess capacity, truncated or trailing bytes fail decoding. The encoded form excludes runtime revisions, callbacks, resources and caches. The outer persistence system owns document binding, integrity and atomic publication.

Run the `gargantuan_blockgrid_field` CTest for signed addressing, bounded transactions, provider denial, value snapshots, canonical round trips and malformed-input cases.

## Saving a large grid

Project save, Play, `Instance:Clone()` and trusted package capture use the same canonical cell encoder with the relevant authored or copy policy. Fields through 256 KiB retain their inline representation. Larger fields are sliced into 256 KiB segments with one SHA-256 digest per segment and a digest for the complete field. An individual grid can use its full 16 MiB native limit. A document admits 64 MiB of segmented native data across its owners, including repeated references. Identical segments share content by digest.

The project JSON keeps the small ordered manifest on the owning grid. Writers establish and verify every required file under `.gargantuan/blockgrid/<sha256>.bgseg` before replacing the scene root. A failed save can leave unreferenced immutable segments. The prior root continues to select its previous closure. Reopening validates exact lengths, hashes and native records. Copying a project directory must include its `.gargantuan` directory. Play and clone retain an immutable in-memory capture for the lifetime of the restore.

Portable GASM and GASP files carry their segments in GAS format 4. File-based GASP export and restore accept the extended profile. The Studio inline GAS transfer has a separate 512 KiB control-message limit. A trusted runtime package pins each required segment through its package manifest and verifies the full grid before exposing the world. Managed distributed players receive the existing per-recipient public grid stream.

The `gargantuan_blockgrid_persistence` CTest covers a 393,216-cell grid, project save and reload, clone, Play, GASM, GASP, trusted package load, damaged or missing data, frozen captures and failed root replacement. The `gargantuan_gas_document` CTest also checks a 16,775,679-byte field with 703,950 occupied cells, 64 distinct segments and a 16,780,255-byte portable model.

## Creatable class and Main admission

The nullable saved `SpatialRegion` reference uses the existing generation-aware membership mixin. A grid can remain parented to Workspace while participating in its assigned chart. Runtime block revisions and work handles bind to the effective WorldRoot, its activation and the grid's own native registration lifetime. Leaving and returning to the same chart invalidates earlier work, including a handle opened while the region was detached. Reparenting inside the same effective chart preserves the registration and a dynamic grid's body and velocity.

`Instance.new("BlockGrid")` creates an independent, empty grid with unit cells and identity pose. Configure `CellSize` to 0.5, 1, 2, 3 or 4 while empty. These exact discrete values are representable without approximation; arbitrary fractional scaling is not admitted. A proper rigid `CFrame` locates the local grid, and `Visible`, `CanCollide` and `CanQuery` govern the corresponding consumers. These five descriptor properties participate in ordinary persistence. Existing values and encodings are unchanged; newer three/four-unit authored descriptors require a runtime admitting those values. Native field addresses, pages, orientation and the cell codec remain integer and independent of world scale. Dynamic hull, mass and cell-coordinate limits and the physics world-coordinate envelope remain unchanged: increasing cell size does not waive mass or world bounds. Terrain sampling choices are a separate contract. The native cells have their own versioned codec. `BlockRevision` is a scoped read-only observation, excluded from saved and replicated properties.

After adoption, an authoritative offline or server creator can call `SetBlock`, `RemoveBlock`, `Fill` and `Clear`. The typed synchronous mutation command checks the current Main domain, actor capability, generation and DataModel identity. A changed edit advances the world revision and publishes one committed BlockRevision notification. A duplicate write preserves its revision. `GetBlock` returns a fresh definition/orientation table for an occupied cell and nil for known air. `ReadRegion` checks up to 4,096 positions and returns the captured revision and occupied cells in X-fastest order. On a network client, both calls require installed coverage for the cells they read. `IsRegionAvailable` checks that coverage before a read. `CellToWorld` returns a center. `WorldToCell` floors the inverse rigid transform in double precision.

The native [coordinate profile](WorldCoordinates.md) has a separate world
query for mining. It carries the original double segment through grid
selection. On a stationary axis a cube includes its lower face and excludes
its upper face. For a fully installed grid of up to eight occupied leaves,
the query can skip traversal if every closed leaf box misses the segment
on at least one axis. A partial replica must still prove coverage of the
traversed pages. A cell edit still goes through the ordinary admission and
revision checks.

`Grid:Raycast(Origin, Direction)` tests current queryable primitives independently of collision publication. World segment length must be 0.0001 through 100,000. A crossing advances all tied DDA axes and resolves equal hits by owner coordinate X, Y, Z then face. A ray starting strictly inside a primitive returns its first exit. A surface entry returns zero distance. Tangent-only contact has no interior. Segment traversal that exhausts 4,096 visits before determining the nearest hit raises a limit error. A hit contains a read-only cell, definition/orientation, world normal, world position and scoped revision.

## Guarded gameplay actions

[BlockGridManipulation](../../src/classes/BlockGridManipulation.cpp) checks a live
server target, local bounds, registered definitions, occupancy and the original
scoped revision. It submits one existing edit request with that revision for
revalidation at admission. Single-cell actions preserve the point-edit
invalidation path. A conditional region builds one ordered packed rectangle
bounded by MaximumEditVisits. The accepted change count compares geometry.
Pixel views translate coordinates and use the same methods. Eligibility, aim,
line of sight and tool rules remain gameplay decisions.

Direct and world hits share PushGridHit. The world normal remains exact.
The local face step selects the largest absolute inverse-rotated component,
with X, Y, Z precedence within 1e-6. A legal neighbor can still be occupied
or outside replica coverage. Pixel raycasts project the first owner hit only.
The [mixed fixture](../../tests/blockgrid/MixedGridTests.cpp) uses two owners,
intersecting views, an ordinary project save, real grid messages, a partial
transfer during edits and a fresh recipient after retirement. This exercises
the in-process projections independently of transport scheduling.

## PixelGrid views and drawing

The main gameplay VM registers [PixelGrid](../../src/scripting/LibPixelGrid.cpp).
A view owns a weak reference to the live BlockGrid and a validated rectangle in
one local XY, XZ or YZ layer. Its positive integer dimensions fit one 32,768-cell
packed image. Code recreates the view from the owner, origin, size and plane.
The BlockGrid retains identity, palette, channels, pose, collision, render
publication, history, serialization and streaming. Existing field formats and
network messages are unchanged. Availability is still decided for the actual
3D request. A geometric segment pick can identify a coordinate on an empty or
unavailable board without reading any cell content.

[PixelTiles](../../src/blockgrid/PixelGrid.hpp) shares that mapping and owner
with ordinary views. It checks both endpoints before mapping, including the
fixed axis, and never multiplies the two logical dimensions. Integer division
locates a tile. The index is checked before computing its origin. Edge tiles
clip to the remaining extent. A tile or explicit cross-tile window constructs
the same bounded PixelGrid. The layout has no independent field, cursor,
region operation or revision. A window batch can paint across a seam atomically.
Separate commits retain their usual conflict and failure boundaries.

Connectivity and indexed-state cursors project seeds and bounds into one
layer, require coverage there and reuse the BlockGrid snapshot and work
budgets. The cursor retains the coordinate mapping by value so the final
page can return local pixels after the traversal releases its field.

[Rasterization](../../src/blockgrid/PixelGrid.cpp) operates in local integer
coordinates. Lines use the major axis with an exact half-step tie rule. Lines,
disks and borders produce disjoint runs, with the same visit and command budgets
as BlockGrid writes. The iterative bucket marks horizontal spans in a private
packed snapshot of the staged field. Its full-area charge bounds both scratch
space and work, even for eight-connected checkerboards.

An independent `BeginFloodFill` uses the same owner, pin, lifetime and
gateway as a batch. A bounded queue and two bit sets separate discovered
pixels from matched pixels, including a one-cell nonmatching boundary.
Each step revalidates authority and the original revision before reading
the live field. A step charges one unit per inspected position or prepared
output. A horizontal span of length 32,768 cannot run in a single unit.
At most two passes over the area are needed. A filled box becomes one write.
A sparse perimeter can stage individual positions when they require less
work and storage, fit the command limit and have no override state. Other
shapes pack their bounding box with original values in gaps. The synchronous
span implementation remains available inside explicit batches. Final
admission is atomic and synchronous. The handle owns all scratch data,
including any private material, through completion, cancellation or expiry.

Ordinary point and box writes use the existing direct BlockGrid methods.
Composed operations and explicit batches use the shared
[edit writer](../../src/classes/BlockGridAdvanced.cpp), including pin accounting,
owner and lifetime checks, material resolution and revision conflict handling.
Each batch stage updates a private field for later operations. The writer
checks the original revision even before its first write. It copies the
directory on the first batch stage or when resolving a new material. An
immediate tool using existing bindings reads the field only during the
native call. Both paths reserve the same pin allowance. The handle closes
before submitting its one guarded request to the mutation gateway. Failed
stages cancel the whole edit.
For one packed write, or one rectangular write on a field with overrides,
[field admission](../../src/blockgrid/State.cpp) checks each input in Z, Y, X
order. Adjacent reads reuse an immutable leaf. Only occupied cells changing
definition mark the bounded reset mask. A rotation keeps the existing channel
values. The writer filters sparse override pages against that mask and builds
the new channel directories before geometry admission. A rejection leaves both
the geometry and the channels untouched. Mixed and overlapping commands still
use the general state planner. The field tests compare ordered admission,
snapshot and public projections against that planner across signed leaf edges.

[Raster comparisons](../../tests/blockgrid/PixelGridRasterTests.cpp) use
independent distance and queue models. [Runtime checks](../../tests/blockgrid/PixelGridTests.cpp)
cover Luau, provider denial, field round trips, render publication and regional
replica installation. The optional Release `--profile` invocation prints sample
count, median and p95 microseconds for single-cell edits, diagonal strokes,
bucket fills and packed replacements. `--profile-small` varies owner size
from four to 1,024 leaves for direct, guarded, batched, wear and brush edits.
`--profile-channels` exercises writes beside retained channel overrides.
`--profile-flood` compares immediate and incremental fills of a solid,
perimeter, diagonal checkerboard and isolated pixel. The sliced measurement
includes progress calls and records the longest step and commit separately.
`--preview` emits
the [Harbor sample](../../samples/PixelGrid/Harbor.server.luau) as a P3 image of
the stored colors before lighting. With a Vulkan display, `--vulkan` checks
that a hole visibly changes the rendered scene and repainting it exactly
restores the original frame. Supply a path after the flag to save the original
960 by 600 P6 viewport capture.

## Primitive definitions

`Grid:DefineBlock("project:ramp", {Shape="Wedge"})` registers an immutable local descriptor and returns the grid revision. Names after `project:` start with a lowercase ASCII letter and contain up to 48 lowercase letters, digits, underscores or hyphens. A grid admits 1,024 custom bindings. The optional fields are Shape, Color, Collision, Queryable and Ports. Defaults select a white cube with Shape collision, a query volume and all six ports. An empty port array disconnects every face. Unsupported fields, duplicate ports and unresolved shapes raise errors before admission.

Use `ReplaceDefinition(Key, Spec, ExpectedGridRevision)` to change a binding while retaining cell identities and orientations. Installation precedes no observable callback until dependent provider capacity is admitted. The native reverse index stores up to 65,536 occupied definition-to-leaf links and limits a replacement to 1,024 affected leaves. Built-in-only occupancy has no index allocation. `GetDefinitionDigest` returns the 64 lowercase hexadecimal digits of the engine SHA-256 for canonical descriptor content. Definition and cell source changes share a scoped grid revision. Studio records authoring inverses for both.

Cube, Slab, Wedge and Stairs share a fixed catalog of 24 proper rotations about cell center. A local slab occupies the bottom half. A wedge rises toward +Z and fills Y ≤ Z. Stairs add the upper half of the back half to the lower slab. The catalog supplies outward triangles or quads, exact full-face coverage, and native collision pieces. The Box3D wedge's internal forward direction is converted in the collision piece orientation. Independent physical and query participation can retain a queryable shape with collision disabled.

Datasets containing definitions use BGRD version 2. Before the leaf count, a 16-bit count and ordered entries bind IDs 3 onward to key bytes, shape, three IEEE binary32 color components, collision/query flags and six port bits. The reader rebuilds reverse dependencies and validates finite colors, names, capacity and every bound ID before returning a field. Built-in-only grids retain the version 1 byte representation.

## State and ordered edits

A field can declare sixteen Bool, UInt8, Int32 or finite Float32 channels. A channel stores its shared default and allocates sparse immutable leaf values when occupied cells have overrides. Each value page is sorted by local cell index. The optional channel directory provides indexed traversal over nondefault pages. Default-valued writes release their entries. Common placement retains the uniform-leaf path while the grid has no overrides. The pilot caps nondefault values at 65,536 per grid.

Ordered operations stage occupancy and state together. Reorientation preserves values. Replacing a key removes overrides. A remove/reinsert command sequence resets values even when its resulting block key matches the original. Copy applies the channel's copy flag, while move preserves all state and includes air. Both read an immutable source slice for overlapping boxes. Native state-only writes advance the semantic revision and retain the geometry revision. Server-only changes also retain the public revision. Frozen snapshots share immutable value pages.

BGRD version 3 wraps the canonical geometry dataset with projected schema and nondefault values. Authored encoding includes persistent channels. ClientPersistent further restricts them to RelevantPeers. RelevantPeers includes both persistent and transient channels visible to clients. Clone preserves schema and only copies values for channels declaring OnCopy=Value. A projection with no eligible channel emits the original geometry bytes. Readback validates bound, occupied, unique ordered coordinates, scalar types and schema limits.

`BeginEdit` captures a scoped revision. Fill, clear, per-cell writes, value updates, transfers and packed images stage in call order. Enqueue failure closes the handle. Commit rechecks authority and revision and publishes one native transaction. Packed buffers contain little-endian one-based 16-bit palette indices in X-fastest order, with zero for air. The reader returns the cell dimensions, palette and per-key content digests. The writer validates and copies those inputs at enqueue.

`FindConnected` pins immutable cells, definitions and channel pages. It checks reciprocal rotated ports when requested and traverses face, edge or corner adjacency inside the supplied bounds. Each Step consumes the caller's budget on individual frontier emissions and neighbor probes. A discovered eligible cell beyond MaxVisited yields Limit. Exhausting the frontier at exactly the cap yields Complete. An indexed `FindActive` checks nondefault entries and skips disjoint pages. Terminal cursors release their pins. Scripts can continue reading the terminal status and empty result pages.

The VM admits four edits and four traversals per grid, up to 64 total handles, 64 MiB of conservatively charged pin memory per VM, and 128 MiB across VMs. Handles expire after five idle seconds or thirty seconds total. VM stepping, handle access, grid generation/domain changes and runtime shutdown release expired work. The server-side PoweredGate fixture in `tests/blockgrid/gameplay/PoweredGate.luau` demonstrates a four-cell circuit, a bounded connectivity proof, a guarded state change and a wire removal.

WorldRoot merges adjacent cubes with identical effective collision/query participation. Slabs and stairs use one or two oriented boxes per cell. Wedges use a native Box3D hull. An opted-in sphere, box or capsule overlap returns distinct grid cells with a pinned grid revision. Detailed pieces directly identify their cell. Merged cubes are subdivided in grid coordinates with the same Box3D convex overlap predicate and tolerance used by the world query. A result that proves one additional unique participant sets `Truncated`. Exhausting 32,768 refinement checks reports unavailability. With `IncludeBlockGrids`, the combined limit admits ordinary Parts in their existing order, then the Terrain owner, then grid cells. At equal nearest cast distance an existing Part or Terrain hit retains precedence.

## Project materials and static mesh definitions

### Incremental textured render pages

Native primitive definitions additionally accept `TopMaterial`, `BottomMaterial`
and `SideMaterial` defaults, and `FaceMaterials` overrides keyed by `Right`,
`Left`, `Top`, `Bottom`, `Back` and `Front` (+X, -X, +Y, -Y, +Z and -Z in the
unrotated block). Individual overrides win over the three convenience defaults;
the whole `Material` remains the final fallback. `FaceUV` uses those same keys
with optional `QuarterTurns` (integer 0 through 3) and `Scale` (finite 1/16 through
16). Material references still belong to the reusable definition, not each cell.
The six face roles share the existing bounded transitive resource closure.

Primitive UVs are generated in block-local coordinates and rotate with the
block. Vertical sides use upright V and horizontal U; top and bottom use local
X/Z planes. Quarter turns rotate UVs around the face center before applying the
repeat scale; tangent directions follow that rotation for normal mapping. Slabs,
stairs and wedges select the nearest local normal face, preferring Y at an equal
slope, so tread/slope materials use the top and risers use their corresponding
side. Imported Mesh definitions retain their authored material slots and UVs;
they reject native face overrides. A UV override requires a material resource.

BGRD version 5 adds face-role and UV masks only to descriptors with nondefault
face metadata. Existing definitions retain their version 1, 2 or 4 encoding;
version 3 state wrappers can contain the new base. Face descriptor digests use
version 3 while existing descriptor digests remain unchanged. Pinned closure
validation, replica bytes, authoring inverse capture and dependency limits share
the canonical descriptor. Unknown face names, unsupported UV settings, invalid
asset roles and out-of-bound values reject before semantic installation.

Asset-backed fields publish private 32³ render pages under the original grid's
ObjectId. Native 8³ semantic leaves remain the sole cell owners; render pages
are derived meshes, never Instances, collision owners or persistence records.
The renderer consumes their immutable mesh/material bindings through a separate
BlockGrid draw list. Transform-only updates reuse every page mesh. With the
default policy untextured owners retain their single mesh and isolated-cube
patch path.

With `Enabled` and `BlockGridLod` set, tint-only owners can use the same
private pages and distance selection. Asset-backed grids reserve capacity
first. Each aligned 8³ leaf can touch only one page. Its count gives a
conservative upper bound for optional paging. Large sparse owners can
retain the single-mesh path even when the exact page count would fit.
Switching policy retires obsolete bindings and republishes the required
geometry even if the field revision stayed constant.

[Surface aggregation](../../src/render/BlockGridVisualAggregation.cpp) bounds
its face masks and one-cell halo to the occupied box of a pinned page. This
turns a 32 by 32 by 1 layer into two broad faces and edge strips where the
blocks agree. Volumes use all six directions and retain cavities. A halo
crosses page boundaries to hide shared faces. Logical sources still provide
the complete validated 34³ input. Matching definition, orientation and
material sampling remain necessary for aggregation. Both paged and single-mesh fine extraction use
the same leaf order. Inside a leaf of built-in cubes, full occupancy proves
each internal face hidden. A partially occupied leaf uses a temporary local
occupancy table to distinguish exposed cavity walls from hidden faces.
Unresolved edges and leaves containing custom content keep the field-level
coverage test. This decision changes neither authoritative data nor face order.

For 512 through 32,768 occupied cells in one fine mesh, the publisher can
size the vertex and index arrays before emission. This path requires built-in
definitions only and no retained isolated-cube slots. The first traversal
stores a six-bit hidden-face mask in one byte per occupied cell. In this
pass a leaf with at least eight occupied cells checks the six neighboring
leaf origins once. An absent leaf proves the entire shared side opens to
air. Any present leaf still requires exact coverage tests along that side,
including across visual pages. Smaller leaves skip the six lookups. If the
exposed faces fit the existing byte budget, a second traversal over the
same immutable leaves emits them in their original order. Custom definitions
and optional coarse meshes keep their own material and coverage checks. A cube without asset
bindings needs no rotation into material space.

A complete replacement may also reuse [native grid allocations](RenderingFoundation7MeshRecovery.md#incremental-blockgrid-uploads)
within one incremental packet. Publication budgets still charge complete
replacement payloads.
The optional pass keeps fine geometry for partial or uncertain surfaces
and discards any candidate that fails to reduce upload bytes.

After a geometry revision changes, extraction scans the native leaf directory
and compares immutable leaf identities with a pinned prior snapshot. This is
O(number of source leaves), not constant-time semantic edit processing. Geometry
generation and upload are restricted to changed pages and face-neighbor pages
whose boundary leaves changed. For one known point delta since publication,
only a change on the actual page face invalidates the neighboring page.
A batch or revision gap restores conservative leaf-based invalidation.
Occlusion queries read the complete same-grid
field across private page boundaries. Independent grid Instances retain their
separate visibility and transform semantics. Definition or hydrated resource
changes conservatively invalidate all affected grid pages.

The projection admits at most 4,096 private BlockGrid page draws in one world.
Publication byte limits still apply. New page preparation is staged locally;
incremental denial retains the prior grid render revision and reports a
publication diagnostic rather than partially replacing that grid. A full resync
re-emits all retained mesh resources; geometry or resource admission failure
rejects the complete snapshot before committing publisher state. Removed pages, hidden or destroyed grids,
and transitions between asset-backed and ordinary geometry retire obsolete
resources in the same publication that changes their bindings. Snapshot pins and
draw lists are immutable; no worker or GPU state becomes semantic cell authority.

`gargantuan_blockgrid_binding` exercises imported material preservation, private
page aggregation, interior/edge/corner invalidation, internal boundary culling,
unchanged reuse, full resync and visibility retirement. The campaign qualification
report records executed build/test results separately; source assertions alone
are not a performance or graphical qualification.

[Mixed grid distance tests](../../tests/blockgrid/MixedGridLodTests.cpp)
expand near and far quads back to unit faces and compare positions, normals
and tints across mining and policy transitions. The optional `--profile`
mode reports publication and projection microseconds, vertex and index
bytes, and predicted fine and distant triangles using ready CPU resources.
The optional `--vulkan` mode compares a second, fine-only viewport with
the same camera and counts actual distant draws.

Its foliage regression independently checks noncolliding opaque, cutout and
transparent cube neighbors at the x31/32 page boundary through add/remove edits.
Opaque full coverage culls the shared face; alpha coverage preserves the exposed
solid face. A bounded-publication regression checks retained incremental geometry,
rejected oversized full snapshots and a successful smaller retry.

`SetBlock`, `Fill` and buffered edits accept `"material:" .. MaterialId` directly. First use pins a white, collidable cube using that project material and commits the binding with the cells in one revision. Invalid bounds, failed provider admission and edits which remove their provisional placements leave the palette untouched. A buffered edit may introduce up to sixteen new materials. Studio undo and redo include the resulting bindings and cell state together.

The Material, Mesh and CollisionAsset fields accept a project asset's 32 lowercase hexadecimal digits or its asset URL. A primitive can use a whole Material override. A Mesh must select Collision="None" or Collision="Asset" and the latter requires the visual Mesh's actual imported Collision companion. A queryable mesh with collision disabled uses its visual surface only for picking and opted-in queries. Authored material slots preserve textures, UVs, tangent space, metallic/roughness, alpha mode, emission and submesh index ranges. A whole Material overrides each slot. Native mesh vertices occupy the centered unit cube before orientation and cell scaling. Skinning, out-of-cell vertices, undersized triangles, unready resources and mismatched roles reject the definition. A mesh's cell does not guarantee full coverage of any neighboring face.

A binding pins the sorted transitive project dependency closure by asset ID, kind and canonical SHA-256. Dataset version 4 extends version 2's descriptor flags with an optional role list and closure. The runtime resolves these pins against the adopting DataModel's AssetService before publication. A missing catalog, retired resource or different content makes the asset-backed grid unavailable. An explicit revision-guarded replacement accepts updated content. A matching refresh changes the provider geometry revision while preserving authored cells and their public revision. Version 3 channel envelopes may carry a version 4 base. Versions 1 and 2 retain their existing encodings. Initial AssetService snapshot hydration publishes the ordinary asset change sequence consumed by pending providers.

Each descriptor admits 64 transitive pins, 2,048 vertices, 1,024 triangles and 32 slots. Each grid admits 1,024 pin entries and conservatively charges up to 32 MiB of pinned descriptor and geometry storage. The renderer and collision provider share immutable asset buffers. The implicit visual query surface retains one position conversion per live vertex buffer. Source mesh rays visit up to 32,768 triangles in addition to their cell limit and follow Box3D's front-facing open-segment rule. Static native mesh bodies share their source triangles and rotate about cell center. World-space mesh geometry also respects the backend's 100,000-unit coordinate limit.

### Moving shape feasibility

The native collision catalog test creates one actual Box3D dynamic body with two translated convex hulls, applies mass from its shapes, steps it onto a static floor, and removes one hull. With unit cubes at local x=0 and x=2 and density 2, the test checks mass 4, local center x=1, floor contact, stable body identity, and a reduced mass of 2 with a centered remaining hull. The pinned Box3D compound shape and triangle mesh contact APIs require a static body. Multiple individual convex hulls on one body support dynamic contact.

`SetMotionMode("Dynamic", ExpectedRevision)` turns an explicitly selected grid into one world-owned dynamic body. A collidable grid can contain 1–4,096 occupied cells. Each cell coordinate stays within ±64 of its grid origin. The physical result must fit 1–128 convex hulls and a total mass of 2,048 at density 1. Each 8³ leaf merges face-adjacent cubes into exact cuboids using their collision participation. Slabs, wedges and stairs use the catalog's oriented pieces. Decorative primitive cells consume the occupied-cell budget and can exclude physical mass. A world admits 64 dynamic grids. Mesh definitions, an empty physical assembly and exhausted budgets fail admission. Static mode freezes the current pose. Ordinary edits can change a moving grid's hulls and mass. Admission constructs the new hull set on the same native body, preserving its identity and motion on success. Failed admission preserves the old cells and body.

The dynamic body supplies physical contacts. Bounded query-only shapes follow the same rigid transform and retain exact cell ownership for mixed casts and overlaps. The world publishes the native pose back to the grid after each physical step. This updates its transform for rendering, cameras and grid-local conversions without changing authored cell data, semantic revisions or render geometry. `SetAssemblyVelocity(Linear, Angular, ExpectedRevision)` accepts world-space linear speed up to 512 units/s and angular speed up to 64 radians/s. `GetAssemblyState()` returns the frozen pose, velocities, native mass, world/local center of mass and three columns of the complete local inertia matrix.

Motion projection version 1 has its own monotone revision. A pose or velocity change can publish independently of topology. On a replica, authenticated scope ownership supplies the projection to the trusted installer. It rejects malformed data and conflicting equal revisions, ignores stale revisions and never activates a physics body. Once installed, the receipt's pose drives the grid transform, queries, camera and renderer until the receipt is cleared. Loose shell property arrivals cannot rewind it. Motion mode and state report unavailability before the first verified receipt. Authored project persistence retains the construction's selected saved pose and restarts simulation in Static mode. Reparenting within the same live chart preserves a moving grid's body and velocity. Freeze the assembly before reparenting it into a different world or changing its explicit `SpatialRegion` assignment. Detaching its chart, destroying the domain or shutting down the world retires the body. Cross-world velocity and joint transfer require a bilateral assembly contract.

A replica installation acknowledgment verifies the public field and projected transform against the native body inventory owned by that grid. Terrain readiness and the bilateral landing proof are evaluated separately for the requested destination volume. A distant grid can finish installing while a different terrain window is resident.

### Multiplayer cell coverage

An ordinary grid uses the same cell coordinates and public definition keys on the server and every client. Each authenticated recipient receives a window selected from the server's current interest origins. Moving the window preserves the BlockGrid Instance and its transform. Rotation, cell size, and grid-local coordinates continue to apply to cell lookup and hit results.

`Grid:IsRegionAvailable(Min, MaxExclusive)` reports whether every cell of a valid half-open local box has arrived. It returns false before the first verified client installation and after the window leaves. On an authoritative grid any valid box is available. `GetBlock` returns nil for verified air. Cell, channel and bulk reads outside the installed window raise `[BlockGrid:Unavailable]`. Traversals require their declared bounds to be present. A local grid ray can return a hit within installed coverage. It reports unavailability if it reaches an unknown page before it has resolved its first hit. A world query operates on the locally published providers. A client can use the same grid and cell in a later hit after checking coverage again.

The server maps up to four trusted world-space origins through the grid transform. Each selects up to 27 aligned 8³ pages. Staged landings and controlled actors receive an explicit half-open, page-aligned local rectangle enclosing their closed world-space clearance bounds. The rectangle includes implicit air and admits at most 1,024 page addresses. An entire window may contain up to 108 occupied pages. Exceeding either limit prevents a receipt for the requested footprint. With no interest, the transport can send a complete grid of up to 32 occupied pages. Normal GameSession supplies trusted current or staged interest.

GBGS version 5 carries one active transfer per peer with a source domain-membership generation. The page manifest uses BGRW v1 for explicit page lists and compact whole-grid views, and BGRW v2 for a rectangle plus up to 108 additional explicit focus pages. Both formats carry a public schema and occupied pages, with orientation and public channel overrides. Only referenced definitions enter the schema. Their asset pins must belong to the recipient's shared package. Changes outside the installed view generate no field payload. New views reuse equal records from a verified baseline. Transfer frames carry up to 16 KiB of literal data, each window admits 1 MiB, and a peer can retain eight grid subscriptions. The authored source admits 16 MiB.

During one spatial server pass with multiple connections, [GameSession](../../src/network/GameSession.cpp) can reuse the most recent immutable public manifest. [BlockGridPeer](../../src/network/BlockGridPeer.cpp) resolves each audience and computes its coverage first. A hit requires the same live grid slot and generation, native domain membership, configuration revision, public field revision and exact coverage, including the whole flag, rectangle and explicit origins for certified air. A field with asset bindings always checks the selected schema against that recipient's pins and bypasses sharing.

The single entry holds the digest and shared read-only bytes, page ranges and coverage. Its three vector capacities together may retain at most 64 KiB plus fixed object and ownership overhead. A different eligible request replaces the entry or clears it on denial or excessive size. Larger admitted manifests still stream normally. The entry expires at pass end. Individual transfers and baselines can keep their references under the existing per-peer limits. Grants, placement, fences, motion, reuse plans, cursors, install acknowledgements and collision receipts remain specific to each peer.

A movement receipt requires an installed window covering the landing, current placement, motion and native membership, and a verified collider inventory. The new controller rectangle always has priority. When moving between empty footprints, an already acknowledged set of camera pages can stay in that same transfer. The current grant must select the identical origins, both manifests must fit one 16 KiB fragment, and the configuration, lifetime and motion must still match. Asset-bound grids and bilateral transfers follow the ordinary path. The server computes the new rectangle separately to validate later edits. An unchanged public source needs just a rectangle delta. When the source has changed, only a small field (conservative snapshot charge up to 64 KiB) can try a fresh combined projection. Both footprints must have no occupied records. The new camera bytes must fit with the rectangle in one contiguous literal under the current service estimate. Otherwise the server sends the rectangle first. Neither path authorizes the new footprint before confirmation. While it remains current, an in-flight transfer can finish its bounded set of secondary focus pages as a camera moves. The next transfer selects the latest focus. The receipt hashes only the page-aligned footprint needed for the landing, so unrelated completed or in-flight camera refreshes preserve that receipt. A changed footprint, source content, configuration, domain membership or bilateral fence is rechecked before a fresh installation can authorize movement. A native same-domain split, extraction or merge stamps both participants. Their cells can arrive in different frames. Movement waits for matching installations on both visible shells, including participants of a later overlapping transfer. A structurally withheld participant keeps the paired proof unavailable and its identity stays private. The server retains simulation authority.

Before grid service runs, a public field revision can change outside the controlled area. For an already verified rectangle, the server compares its exact public projection with the receipt for the installed serial, including implicit air, schema and motion and fence stamps. Equality keeps that controller available while a changed camera page still needs delivery. A different projection clears the installation stamp on the cached digest. The server may reuse that digest for an [ordinary movement challenge](SpatialMovementAdmission.md#ordinary-controlled-motion). The peer must confirm the replacement before movement can use it. If only supplemental cells change again during an already offered refresh, an unpaired grid may finish that bounded snapshot while the controller stays current. The server keeps the earlier source revision and checks the latest view on the next delivery. A changed controller still revokes the transfer.

The first acknowledged rectangle-only installation supplies the server with the exact controller digest. The server caches it with the installed serial, public revision, motion revision and fence even if the player has never requested movement. This lets two successive edits on a distant board coalesce without clearing an unchanged controller. A camera-inclusive digest cannot seed that comparison. A changed controller cell or public channel still invalidates the old projection. Movement still needs its own matching peer confirmation and current native collision.

A fully queued camera refresh can cross a movement request. If the old controller is still current, the same focus pages remain selected and the new footprint contains only air, the server allows one tick after the final submission for the installation reply. It sends no further bytes for the old request and grants no new bounds. If the reply is missing at the next pass, the ordinary withdrawal proceeds. Changed ownership, changed assembly, an occupied destination, asset bindings, a bilateral transfer or removal of the focus excludes this wait.

When that crossing occurs one pass **before** completion, the server can
finish the last camera fragment in the pass that would otherwise withdraw it.
The grant checks above still apply. The source revision must match, the
installed, offered and requested focus origins must agree, and every occupied
page must belong to that focus. The entire offered view must fit 16 KiB.
Only one contiguous remainder inside the page records may go out, with
enough credit for the whole remainder. This excludes header changes, new
controller pages and partial continuations. Refusal leaves the progress
tick unchanged. Success allows the same single reply interval. The new
landing still needs its own confirmed installation. See the crossing cases
in [MixedGridTests](../../tests/blockgrid/MixedGridTests.cpp).

The receiver publishes a field and its projected motion together. A property callback can retire the grid or close the session. After callbacks finish, the receiver checks the same live subscription, membership, content revision, placement and native collision before acknowledging that installation. Current and staged subscriptions retire their content when their audience ends.

The `gargantuan_blockgrid_field`, `gargantuan_blockgrid_regional_stream` and native session CTests exercise a 393,216-cell source, independent focus and late join, page reuse, removal, private state, scope checks and receipt timing. The regional fixture uses a rotated half-unit grid with 120 page addresses around a default capsule. It verifies a sparse installation, denial when 120 pages contain blocks, and exclusion of a distant occupied page. The session fixture drives two grids through alternating cameras and an actual edit to the actor footprint. The regional wire test prints initial, patch and shifted-window bytes.

#### Grid fragment admission

GameSession sizes the next GBGS literal before queueing it. For a proposed joint camera edit and air rectangle, it also estimates one interval before sending the offer, using the same status sample for admission. A later rate or backlog change can still split or defer the actual literal. The server
measures the time between grid passes once per step. With a positive
transport rate and a measured pending reliable byte count, it offers
at most one interval of link capacity. Elapsed time is clamped to one
second. If a pass can carry less than 2 KiB, or either measurement is
missing, it retains the original 16 KiB limit. This avoids stretching
a short-lived grant over many small submissions during catch-up.
The 2 KiB threshold is a local policy choice. At the inherited 256 KiB/s
rate this boundary is about 7.81 ms and a 60 Hz step offers about 4.27 KiB.

For paced transfers the soft backlog target is one fifteenth of a
second of link capacity. Subtract the native pending reliable bytes,
reliable bytes already scheduled on this connection and 160 bytes for
codec and service framing, saturating at zero. With less than 512 bytes
left, defer the literal. After eight ticks without progress the sender
can try up to 512 bytes under the original queue and send limits.
This gives the transfer an opportunity without guaranteeing a deadline.
Shorter final ranges remain valid. Current and staged work count earlier
admissions on the same connection. Permission, membership, controller
coverage, configuration, pair fences, cancellation and timeout checks
precede deferral. Only an accepted literal advances the cursor, by the
submitted prefix plus verified reuse ranges. The [motion challenge](SpatialMovementAdmission.md#ordinary-controlled-motion)
still follows the final required fragment on reliable control.

The [loopback comparison](../FutureArchitecture/NetworkingAndSecurity.md#shared-connection-grid-admission)
tracks callback delay alongside intermediate edits, convergence and
completed throughput. The accelerated workload retains a shared queue tail.

### Logical source visual variants

`BlockGrid:InvalidateVisualRegion(Min, MaxExclusive)` refreshes an acknowledged
half-open cell-space edit by testing the existing bounded demanded tile set.
Only intersecting records and coarse ancestors lose their recipes, variants,
tokens and preparation. Their queued work is canceled and remains charged
until drained. Fresh monotonic request sequences reject old affected results.
Unrelated source revisions, exact/derived tile identities, in-flight callback
tokens and shared mesh descriptor keys remain valid. This avoids regenerating
the entire horizon after one nearby construction commit. Empty, reversed,
nonintegral and out-of-chart bounds fail before mutation. The same current
offline authoritative Script boundary applies. Global `InvalidateVisualSource`
continues withdrawing every record and changing the global source revision.
For a previously complete refined cohort, regional invalidation withdraws the
edited child and intersecting coarse fallback while preserving the other ready
children and their GPU identities. Required/Held reports the missing edited
leaf explicitly. The invalidated unused parent is deferred while fine demand
remains; coarsening requests a fresh parent. Ordinary initial refinement still
requires all eight children or its valid parent and does not publish a sparse
initial replacement.

`WorldVisualPolicy.BlockGridLodErrorPixels` defaults to zero (the exact source
recipe). A positive explicit preference converts actual viewport dimensions,
FOV and nearest tile distance into direction-independent power-of-two error
tiers. With focal length F, diagonal frustum cosine c, nearest convex tile
distance d and pixel preference P, E=P*c²*d/(F+P*c) bounds projection displacement
of a visible proxy point to its original reference: F*E/[c*(c*d-E)]<=P.
Both points remain inside the convex tile. Camera turns cannot retract a tier;
camera-crossing tiles stay exact.
Coarsening requires 75% tier headroom; approaching a tile begins half-tier or
exact preparation at 50% headroom. The hysteresis gap avoids stationary churn.
The exact original recipe remains immutable and is
always the reference for every derived variant, so successive proxies cannot
compound error.

Each original recipe/resident-protection fence reserves a fixed eleven-slot
identity family for deterministic power-of-two variants. Admitted and currently
valid masks certify previously derived GPU geometry without retaining extra
CPU recipe caches. The original exact identity always remains valid. A prior
tier is owned only while its certified error fits the current bound; region,
source, membership, asset and resident fences retire that ownership. Reversal
to the same deterministic tier reuses its family identity, avoiding an
unbounded history. These are display ownership proofs, never gameplay leases.

The publisher retains an owned selected representation until a same-tile
replacement finishes bounded descriptor preparation. New descriptor/proof
progress stays charged with the valid prior tile. Exact GPU preparation starts
ahead of expiry even while a finer derived worker is pending. Temporary
publication pressure can preserve the unchanged valid published closure; a
persistent no-progress denial remains cached. An actual missed deadline drops
an over-bound proxy and reports incomplete coverage instead of relaxing the
pixel limit. Cube instance vectors reserve their known nonempty part count
when it fits the retained allowance, avoiding geometric capacity padding.
The unchanged-closure dependency cache witnesses exact ownership of at most
256 published tile identities per source using four fixed words. It does not
invalidate on optional CPU prefetch admissions or unused historical tier
expiry. Expiry of an actually retained fallback invalidates that witness even
under a cached no-progress denial, so invalid geometry cannot stay displayed.

The logical source owner prepares at most one new variant per update through
the existing Terrain worker queue. At most two retained work leases share the
existing 16MiB global preparation limit. Each variable reservation includes
actual retained recipe/batch/token/protection capacities and conservative
definition or authored snapshot pins, plus scratch (8MiB procedural,
2MiB authored, or the aggregation module's sizeof-based proven bound, at most
6MiB for 32,768 inputs). The charge survives cancellation, source reset and
queue rejection until the last worker/callable releases its Work object;
`GlobalPreparationBytes` includes these still-pinned inputs. An impossible
input footprint fails as PreparationInputExceeded rather than permanent Busy.
No independent pool, source callback, Field occupancy, query or collision state
is introduced. Variant inputs are bounded to 32,768 features; the aggregation
module retains bounded scratch and returns exact features when its proof/work
budget cannot justify a merge. Original and derived recipe capacity, immutable
clear barriers and per-tile resident metadata all count against the existing
16MiB source limit. Unhelpful variants are discarded. Source pause, revision,
retirement and lifetime destruction cancel outstanding variant work. Admission
selects the deterministic tier's stable family identity. The renderer dependency
cache changes only when its captured display input or an actually retained
identity's ownership witness changes; optional prefetch and unused historical
tier expiry do not force a rebuild.

Before ordered Fill/Clear composition erases history, at most 16,384 clear
boxes are retained as immutable eligibility barriers. Overflow disables
approximation for that tile. The barriers are never replayed as edits over
later fills. Captured authored snapshots remain zero-error because they
carry no equivalent clear history. Their native preparation coalesces exact
cube unions across Field leaves using the same proven module with error zero;
this preserves every air opening, material and orientation without provenance.
Optional coalescing scratch is separately reserved alongside raw extraction and
snapshot pins. If that combined footprint cannot currently fit, native work
uses the previous raw exact path under its original reservation. Proof/work
denial preserves raw features, and whole-source cancellation still rejects and
restarts the owned job. `AuthoredRawFeatures`/`AuthoredExactFeatures` report the
actual before/after recipe counts. Exact resident bounds constrain aggregation
and are still clipped from the admitted variant afterward. Native
`VariantPreparing`, `VariantReady` and `VariantBytes` are observations of this
optional display work, not gameplay readiness or coverage certificates.

Procedural final-recipe admission rechecks the submitting Script's live
execution generation and attached DataModel on Main, including after worker
completion. Revocation cancels the retained preparation and resets the request;
it cannot install new baseline content. Already admitted baseline and separately
native-owned authored/derived display work do not acquire a lasting dependency
on the retired callback Script.
When native membership/context changes, the template also rebinds its weak
preparation-queue closure and issuer realm to the current WorldRoot before
resetting demand. Old queued work stays canceled and charged until drain;
retiring the previous world cannot strand future work on its former runtime.

The BlockGrid plan distinguishes complete requested coverage (the original
Position±Distance extent) from an optional bounded one-tile prefetch ring.
Required work schedules first. Total source Requested/Generating/Preparing/
Ready counts still include optional recipes, with RequiredTiles/RequiredReady/
RequiredPending/OptionalTiles reported separately. Optional recipes warm the
source cache but do not enter renderer Capture or renderer Required/Held
coverage; entering a prefetched tile reuses its immutable recipe. This changes
neither the requested visible extent nor the renderer's held-coverage proof.
