# Logical BlockGrid display identity

The world camera/visual-policy owner may admit render-only scenery from logical
content. Its descriptors reuse the BlockGrid mesh domain and ordinary material,
texture, lifetime and GPU-resource owners. They are not Instances, authoritative
cells, collision providers or query coverage.

`RenderObjectCreate.LogicalInstance` is a nonzero, native globally allocated
64-bit display identity for this subset. Zero retains ordinary object/page
semantics. BlockGrid draw closures contain strictly mesh-ordered legacy pages
first (existing4096cap), followed by strictly identity-ordered logical instances
(131072 aggregate cap). A tile's Boolean preparation stays separately bounded
to65536 pieces. Logical instances may share immutable descriptor meshes; they cannot
carry page-LOD variants or enter ordinary Instance creates or Terrain draws.
Publication validation is atomic. Removing a descriptor still referenced by a
logical instance is rejected. Source reset, audience/world lifetime replacement
and explicit visual withdrawal remove logical slots through ordinary publication.

The public ObjectId remains the source template shell and is never forged or
repurposed as a display identity. Renderer instance caches use a separate logical
namespace. Mesh sharing preserves exact authored descriptor geometry, materials
and face UV phase; near certified region coverage clips far recipes independently
of collision demand. This extension alone does not qualify authored/procedural
generation, distant coverage or GPU instancing; those gates are recorded by the
integrating campaign.

Qualification scope (2026-12-01): the introduction checkpoint left native
projection execution pending. Later integrating-campaign receipts qualify their
exact source/runtime identities and exercised workloads; the historical ADR is
not a pending-test ledger or independent proof of current distant coverage,
performance, installed gameplay or foreground qualification. Public source Ready
also remains distinct from copied renderer Required/Held coverage observations.

## Synchronous source witness reuse

Logical descriptor preparation uses the immutable per-Grid `VisualSourceInfo`
snapshot already captured by its Main-owned preparation loop. This native path
does not yield, dispatch script callbacks or mutate source records while building
the part instances. Descriptor keys retain the same source revision and definition
revision; owner stamps retain the same source lifetime, activation, membership,
configuration and asset publication revisions. Recipe/tile identities, resident
clips and regional invalidation remain separate unchanged dependencies.

Previously every part, including a descriptor-cache hit, called
`InspectVisualSource` again. That query scans the source record graph, coverage
ancestors and variants and constructs a captured-tile vector. A tile containing
many instances therefore multiplied a complete source inspection by its part
count. Reusing the synchronous snapshot removes this repeated pure diagnostic
work without moving authority or changing displayed geometry, materials, budgets
or the descriptor cache.

The retained `CompletionViews1024-04` trace contains3308 `LogicalSceneryPrepare`
calls totaling5.9136606s. All130 calls above16.67ms occur among161 full preparation
opportunities (5.5669168s total), with none in the3147 reuse opportunities. This
supports investigating the changed-closure path; it does not quantify the saved
time from this source correction. Existing large-scene reuse, regional-edit,
rotation and resident-clipping regressions plus a matched actual1024m run remain
the output/lifecycle/performance checks. Other closure-copy/sort work is not
claimed removed or measured by this change.

## Immutable tile instance retention

The following correction targets the remaining changed-closure work after the
source-witness reuse. `CompletionViews1024-05` retained3504 logical preparation
spans,168 full opportunities and a57.723ms maximum; the owner measured103 spans
above16.67ms. The trace does not attribute time to individual statements. Source
inspection established that each full opportunity deep-copied every valid tile's
instance vector into the candidate map, rescanned those instances for descriptor
meshes already recorded by that tile, and rebuilt/sorted/compared the selected
draw closure even when only unrelated preparation metadata changed.

Prepared per-tile instance arrays are now immutable shared native values. Local
construction finishes before freezing; copying an unchanged tile map shares the
same array. The retained charge still includes its vector/control storage and
full capacity, once per tile in the candidate map. The prior committed map keeps
its backing until successful replacement or retirement; a rejected candidate
cannot mutate it. Published draw packets continue to own their independent
immutable draw values. Descriptor-mesh sets remain an exact superset of every
instance's mesh and also retain bounded unfinished descriptor progress, so
walking every instance to reconstruct that same set is unnecessary.

An opportunity with unchanged selected tile keys and array identities may keep
the existing draw closure while committing source/descriptor progress. Reuse
also requires unchanged world/activation, policy revision/value, source lifetime
and revision, definition/assets, membership/configuration and resident clips.
Grid pose, cell size and visibility belong to that configuration/context fence.
Full resync and ordinary draw updates always take the existing rebinding path.
Mesh lifecycle publication and coverage diagnostics still run; omitting an
unchanged draw packet grants no new resource capacity or readiness. Actual new
selected geometry still rebuilds the closure with its existing ordering and
publication bounds. `LogicalSceneryDrawClosure` and
`LogicalSceneryDrawClosureReused` distinguish these paths in an enabled trace.

The existing20480-instance control now verifies backing identity across unrelated
demand changes, unchanged output publication, descriptor ownership, retirement
of replaced backing and continued validity of an older draw packet. Its existing
ordinary/resync/policy/budget/edit/region/rotation/clipping controls remain the
semantic acceptance gates. No native execution or matched performance result is
claimed by the implementation checkpoint; the owner must record those results.

## Bounded lightweight draw ordering

Native32A's full-game Volume1024 trace contains3488 logical preparation calls
with median0.1108ms and p950.2467ms. The78 draw-closure rebuilds have
median15.8215ms, p9529.2699ms and p99/max37.0122ms; the largest38.8105ms
preparation contains37.0122ms in that block. These are elapsed native Main spans,
not Lua recipe compute or its separate2ms cooperative slice. Stable dependency
and selected-array reuse already avoid the heavy path. The actual run still has
104/162 required scenery recipes ready after70s and is not complete coverage.

When a changed selection requires a new draw closure, native now counts the
exact ordinary and selected logical values before allocating output. It collects
borrowed pointers to those immutable values, sorts only those pointers with the
unchanged ordinary-mesh/logical-instance comparator, then reserves the final
record count and copies every full draw once. Item, material, primitive, variant,
visibility and identity values are unchanged. The source arrays remain owned by
the candidate maps or prior/input packet throughout the operation; raw ordering
references never escape and are freed immediately after the final copy. Output
packets retain their own normal shared material/resource pins.

The reference array's count-times-pointer bytes plus a fixed two-pointer control
allowance are charged to the existing publication budget before allocation,
together with the existing binding and full-resync descriptor costs. Empty
closures need no ordering allocation. Count/byte accumulation saturates on
overflow. No prepared/resident/publication limit is raised. A denial retains the
valid owned prior closure when the existing fallback permits it, otherwise
withdraws optional logical values while preserving ordinary draws. The required
publication-budget witness includes the temporary charge so unchanged denied
inputs remain cheap and increased budget can retry. Persistent `BindingBytes`
continues to count persistent logical bindings only, not the freed scratch.

`LogicalSceneryDrawClosureCount`, `LogicalSceneryDrawClosureAssembly`,
`LogicalSceneryDrawClosureSort` and `LogicalSceneryDrawClosureCopy` separate the
remaining native costs in enabled traces. The focused render-edit control adds
reference-comparator equality for mixed ordinary/logical values, exact output
capacity, full resync, stable reuse, insufficient scratch funding with preserved
old packet and later recovery, and release/retention of material pins across
input replacement. Existing large-capacity, edit, clipping, retirement, culling,
rotation and source-ownership controls remain. Source authoring/format checks
alone do not establish a native performance win; parent-owned affected tests and
actual1024 comparison are pending at this checkpoint.

## Bounded aggregate count calibration candidate

The1024m scenery research reached65,314 actual logical bindings with37 copied
renderer capacity blocks. The aggregate publication count and shared optional SDL
instance-record cache therefore allow131,072 records. This does not raise the
65,536 per-tile Boolean piece bound: a larger complete scenery set must compose
multiple individually bounded tiles. Ordinary objects retain priority and can
preempt optional logical GPU slots. A logical draw lacking an instancing slot
still follows the existing ordinary draw path. Source/physical readiness is
independent of both optional instancing and copied renderer coverage.

The ordinary4096-page, fine Terrain32MiB/512-chunk, combined Terrain128MiB and
publication64MiB bounds are unchanged. Slots/ranges/visible indexes and SDL
instance counts use32-bit values;64-bit logical identities remain unchanged.
The16-bit coverage-grid index is only within unchanged512-object batches.

The statically asserted224-byte GPU record needs28MiB at the new count ceiling;
bit-ceil storage allocates32MiB each for device and upload buffers (64MiB pair).
Growth can overlap the old16MiB pair with the new32MiB pair (96MiB total), before
driver-deferred retirement or transfer cycling. Visible32-bit index backings add
up to512KiB each. CPU slot storage, vector capacity slack, maps/dirty vectors,
temporary wanted maps and independently retained closure/projection/old-packet
values are additional owners. A visual resident reservation is not a process or
GPU memory ceiling.

The focused native inventory prints actual `sizeof(RenderObjectCreate)`,
primitive-range size, record size, per-tile/global counts,64MiB publication
limit and count-times-binding estimates. A full131,072 PBR closure can exceed
that publication limit even if its instance values fit the resident reservation;
no blanket maximum-count admission is promised. Source `DisplayFeatures` also
counts hierarchical retained recipes and is not an exact final draw count.

Controls cover the exact131,072 projection boundary and atomic boundary-plus-one
denial, four18,432-part tiles admitted together under an explicit64MiB scenery
reservation, high32-bit cache slots, complete-upload recovery and ordinary
preemption/refill. Existing sparse/retirement/packet-immutability/clip/edit/resync
controls remain. The separate Game High224/Terrain160/BlockGrid64 candidate keeps
default2ms pacing and prepared32/Terrain16/BlockGrid16. Matched native/GPU and
actual1024m frame, memory and held-coverage measurements are still required; the
failed runs and source assessment061d80fd remain retained. No promotion or6ms
pacing adoption is implied by this numerical calibration.

The first aggregate publication fixture failed because it supplied24576 parts
per procedural source tile, exceeding the independent8MiB recipe preparation
bound (`8MiB/384 =21845`). Accepting a source result queues preparation; it does
not certify that the recipe became Ready. This was a test-stimulus error, not an
aggregate renderer denial. The original failure remains retained. The corrected
fixture requires four Ready18432-part source recipes, with no source failure,
before renderer acceptance. It still requires73728 actual draws under the same
64MiB scenery reservation, composing individually bounded procedural tiles while
preserving the unchanged65536 renderer Boolean bound. No production limit or
aggregate acceptance count changes; the affected owner-run test must pass
independently.
