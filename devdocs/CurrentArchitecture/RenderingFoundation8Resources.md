---
status: current-qualified-bounded-scope
owner: rendering-and-runtime-assets
last_verified: 2026-12-05
---

# Rendering Foundation 8 prepared resources

This isolated continuation starts at qualified Foundation 7B
`9a55706e0efc30b187fd0bc9a26703c03978f48f`. Its accepted design is
[the prepared-resource ADR](../../docs/adr/Rendering8PreparedResources.md).
Source existence, focused native controls, authored quality and integrated
qualification are distinct evidence. The [qualification record](../Validation/RenderingFoundation8Qualification.md)
accepts the bounded resource slice while retaining a mixed latency criterion.

## Existing owners and immutable publication

AssetService owns the canonical catalog and artifacts, import/reimport, semantic
bindings and disposable prepared references. AssetId, canonical GARGAS bytes and
ContentId retain their prior meaning. An optional GARGTEX1/v1 artifact uses the
existing SHA-256 store; it is not a second canonical store or residency owner.
Its recipe binds canonical source content, dimensions, semantic, wrap, alpha
interpretation, storage, quality and exact codec/settings versions.

RenderTextureCreate/full Update can carry at most six immutable prepared views.
Each contains an exact complete base-to-1x1 chain. Neutral validation checks
enums, dimensions, block extents, mip counts, packed offsets, exact payload size
and BC7 mode prefixes before backend allocation. Canonical pixels and prepared
payload share the existing publication admission limit. Unsupported optional
views preserve canonical fallback. Optional readiness never grants canonical
availability, Terrain coverage, collision or persistence authority.

Canonical ContentRevision and native TextureRevision are separate. Adding or
discarding a prepared view advances native texture publication without changing
the canonical content revision. Native revision exhaustion follows the existing
generation replacement path. Sky/probe extraction uses the native revision;
captured canonical identity remains unchanged.

## Preparation and persistence

`AssetService::PrepareProjectTextures` is a bounded synchronous caller over the
existing two-worker job owner. It is intended for creator preparation and package
capture, outside routine rendering. Defaults admit at most 16 images, 16 MiB
source work and 16 MiB derived payload per batch, scalar BC7 quality 1, with no
additional RGBA derivative. Existing source/canonical/snapshot budgets still
apply; these values are not additive process-memory allowances.

Foundation 8's original selection-before-warm-check behavior remains historical
qualification evidence. Foundation 8B checks warm compatibility before new-work
quota. A bounded cursor in the existing batch owner rotates new opportunities;
only the current immutable source is strongly pinned. Unchanged denied work has
a bounded weak source/content/revision/role/recipe/policy/pressure witness. Fresh
per-call quota and changed capacity permit retry. Finite feasible demand receives
eventual service across continuing uncancelled calls; no elapsed-time guarantee
exists without caller opportunities. Queue age counts batch opportunities.

Result SourceBytes measures unique pixel work admitted to new cook attempts;
warm reuse reports zero new source work. This is separate from the conservative
current-source pin and scratch reservation reported in InFlightReservedBytes.
No SourceBytes field is a process-memory or retained-capacity measurement.

Trusted native options can supply a complete potential material-consumer snapshot.
Absent MaterialRoots retains catalog scope; present empty requests no optional
work. Unknown/nonmaterial roots do not widen scope. Authoritative package/tool
callers capture effective MeshPart/AttachmentMesh overrides or primitive default
materials, including stored templates, before workers start. This is conservative
potential use, not camera visibility or a chosen draw. Global material-role safety
and the shared-normal exclusion remain. Canonical dependency/package closure is
unchanged. Scoped batches discard optional service references outside demand and
publish valid ordinary replacement; existing publication/device holders retain
their own bytes until released. Callers cancel and drain before changing demand;
workers never observe the Instance graph or infer a later consumer scope.

Undrained full image replacements coalesce to the latest generation/revision and
immutable content before transfer to a consumer. Unpublished removal cancels its
queued image; already published identities retain normal removal. Prepared CPU
payload accounting takes the union of current records and undrained prepared
publication holds, with the pending subset reported separately. This does not
count a caller's already drained publication as service-owned memory.

The existing 32 MiB pending UI and complete publication bounds remain unchanged.
When optional chains overflow, fitting retains deterministic whole bundles that
fit after mandatory content, rather than dropping every chain. Unsupported or
unfittable bundles retain ordinary fallback. All mandatory complete checks remain.

The batch validates exact recipes before warm reuse. Completion rechecks source
content, canonical revision, role interpretation and immutable backing identity.
Cancellation drains existing owners and retains their charges until release.
Reimport of identical content retains reusable derivatives; changed content or
lost roles invalidates them and publishes a full ordinary update as required.
Pressure and stale work defer optional preparation without damaging canonical
Ready/Stale state. Diagnostics are bounded data, not foreground dialogs.

Prepared project catalogs use version 3 and runtime catalogs version 2 only when
prepared references are present; ordinary snapshots retain their prior versions.
Each extended record carries PreparedContentId and PreparedDiagnostic. Canonical
assets/dependencies load before optional artifacts through existing SourceMount
integrity and admission. Missing, corrupt or stale optional owner snapshots fall
back to canonical content. Declared package integrity remains strict: a missing
or modified manifest artifact rejects the package rather than invoking owner
fallback to bypass integrity.

PackageBuilder capture automatically requests bounded preparation and includes
prepared content in the existing artifact closure. Application selection retains
the selected prepared artifacts and recognizes canonical typed WireValue string
attributes as explicit dependency roots. It keeps legacy property encoding and
rejects malformed typed attributes. No application schema or capability changes.

## Backend storage, progress and pressure

SDLTextureCache remains the native texture owner. It queries actual selected
device format support, chooses compatible semantic storage and services prepared
uploads under its existing byte/operation limits. Source holds, incomplete
candidate, completed resource and retiring owners remain charged separately.
The chosen completed storage changes only through successful submission and
completion ownership. A compressed-to-ordinary transition recreates storage;
legacy RGBA update cannot overwrite an incompatible compressed allocation.

The public prepared contract supports RGBA8 and BC1/BC3/BC7 linear/sRGB variants.
Automatic cooking chooses BC7 only for qualified color/linear data roles. Normal
RGB reconstruction/quality, MASK decoded coverage, HDR and Terrain arrays retain
their existing paths. BC4/BC5/BC6H/ASTC and portable containers remain assessment
or future work, not implicitly admitted material interpretations.

SDL provides complete native allocations here. Partial mip upload and sampling
limits do not prove sparse physical residency or VRAM savings. The existing view
budget can evict and rebuild optional derivatives; valid ordinary content remains
available. Device capability up to 4096 does not enlarge creator or publication
limits: a 4096 RGBA base alone occupies 64 MiB before prepared views.

## CPU sharing and accounting

GpuMesh shares immutable 32-bit index backing and moves owned backend mesh values,
while retaining mutable packed vertices. Width/count/range/topology/revision and
immutable lifetime requirements remain; a shared allocation is not a publication
permit. Weak reuse witnesses do not retain history or source buffers. Existing
removal, updates, deformation, picking and full-resync validation still apply.

The existing unique-backing ledger additionally visits canonical pixels, prepared
payload/descriptors/dynamic mips, encoded artifacts, shared backend indices and
strong upload holds. Identity-based deduplication occurs during synchronous
borrows; visitors must not reenter or retain owners. Logical payload, vector
capacity, reservations, upload traffic, device payload and sampled process-private
memory are separate quantities. The local backend inventory is not an aggregate
driver allocation/residency or physical retirement measurement.

Foundation 7B execution defaults, immutable frame/pick witnesses, asynchronous
mailbox admission and separate explicit capture remain unchanged. No active
Studio/Terrain/AI worktree, render thread, wire protocol or Foundation 9 feature
is introduced.
