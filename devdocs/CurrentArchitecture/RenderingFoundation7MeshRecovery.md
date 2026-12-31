---
status: current-qualified-scope
owner: rendering
related_code:
  - src/render/MeshProvider.cpp
  - src/render/GpuMesh.cpp
  - src/render/sdl/SDLGpuMesh.hpp
  - tests/EditorViewportSmoke.cpp
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `a415e41eac00963a73f73fd1d358d76f8a9c898bcca862db57c63c448aad58ce`.


# Foundation 7 native mesh recovery

Source identity is base639e03b225aa4ef6f28514e779c2ba4448d30e50 plus the exact recovery patch recorded by the frozen candidate. Combined recovery patch SHA256 is1d12da560e4aead3d7d795726cf17adb857e3af1d525edc43c7502bc7175c13a. Corrected native/host gates pass as scoped below. The final documentation commit records this qualified composition.

## Ownership and currentness

A complete renderer-neutral publication remains the authority for full recovery. The native mesh cache may retain individual already-uploaded meshes when the incoming complete state has the exact immutable input currently represented by that residency. This is a derived reuse proof, not a new scene authority or a second publication history.

SDLMeshCreateWitness records weak references to vertices,32/16-bit indices, skin influences and TerrainBlend, together with mesh identity/generation, topology/vertex revisions, bounds, index format and skeleton identity/joint count. Reuse requires all metadata and locked source pointers to match, plus actual native vertex/index buffers. Equal bytes in newly allocated backing are deliberately not sufficient. Expired backing, changed generations/revisions/format/bounds/skin/field backing and missing resources recreate through the existing upload path.

On full resync, the cache first identifies matching meshes, releases absent/changed entries individually and uploads new/changed entries. One changing cloth/deformable mesh therefore does not force unchanged terrain geometry to reupload. This recovery proof and its temporary identity set apply only to full recovery. Incremental grid replacement has the separate allocation transfer described below. A partial vertex upload invalidates the immutable-create witness before changing CPU/GPU contents, including a full-range replacement through that incremental API. A later full create carrying the original pointer/revision must recreate rather than reuse modified residency.

Weak witnesses do not keep old payload arrays or publications alive. Existing native mesh/field ownership remains unchanged. Upload failure retains the existing cancellation/destroy/invalidate boundary; no failed upload becomes reusable. SDL logical release and physical device retirement remain separate. This work changes no resource ABI, Terrain/Physics ownership, image-slot count, metadata/picking identity or wire schema.

## Incremental BlockGrid uploads

The [local SDL cache](../../src/render/MeshProvider.cpp) can transfer a
retired grid's vertex, index and staging allocations to a fresh grid mesh
in the **same incremental publication**. Projection still validates complete
creates and removals, and the retired identity stops resolving. The incoming
mesh owns its own converted vertices, exact indices, revisions, bounds,
alpha state and weak recovery witness. A child cache cannot borrow a
parent's retirement. Full recovery keeps its existing exact-backing rule.

Pairing runs only for packets with at most 32 creates and 32 removes.
The sum of retained vertex and index capacities is limited to 32 MiB for
that call. No spare destination survives the packet. Each incoming active byte count
must fit its corresponding allocation and leave at most one eighth unused.
The mesh inventory charges retained capacity. Draws use the active counts.
A larger change takes the ordinary creation path. The same fallback covers
missing witnesses, skins, compact indices, terrain blends and different bounds.

Matching bounds only suggests where to look. [Native upload](../../src/render/GpuMesh.cpp)
compares the actual packed vertex and uint32 index shadows independently,
skipping exact aligned prefixes and suffixes. One contiguous interval per
buffer covers all remaining changes. Growth always writes the new tail,
even when a previous shrink left spare capacity. Dedicated staging cycles
if still in flight. The ordered GPU copies keep the destination
backing intact outside those intervals. Submitted staging retirement follows
the configured release policy. The existing cancellation and cache
invalidation path owns failures after the handoff.

After both GPU buffers have changed owners, the old packed CPU vertex
array has finished supplying comparisons and upload data. A later eligible
grid in that packet may take its storage if the new vertex count fits and
leaves at most one eighth unused. Conversion clears the array, constructs
every vertex again and recomputes bounds and opacity. Allocation reuse
does not establish a mesh identity or satisfy an upload comparison.
Any unused arrays die with the packet. CPU capacity remains charged to
the new mesh independently of the destination and transfer buffers.

### Shared upload pages

The [mesh cache](../../src/render/sdl/SDLMeshCache.hpp) owns up to three
64 KiB upload pages. It starts sharing on an incremental batch with
multiple creates and can reuse an existing page for a single create.
The same 32-create and 32-remove admission limits apply. Only immutable,
unskinned BlockGrid meshes with uint32 indices, no terrain blend and
no dedicated staging qualify. Combined vertex and index ranges must
fit 32 KiB per mesh. Full recovery, release-after-submit mode and
oversized ranges keep their existing upload paths.

Each [batch](../../src/render/GpuMesh.cpp) packs at most one page with
four-byte-aligned ranges. A page can be mapped without cycling only
after its previous copy fence signals. If all pages are in flight or
the current page lacks space, the mesh uses dedicated staging. The
renderer never waits for page space. It unmaps before recording the
copies, records those copies before vertex patches, and retains the
fence from the existing copy submission. Destination buffers stay
mesh-owned. Parent and child caches cannot borrow each other's pages.

An exception during packing unmaps before cancellation. Submission consumes
the command buffer even on failure. Cache invalidation, last-grid removal
and destruction release the pages and any fences through SDL. The renderer
charges each allocated page once in `LogicalStagingBytes`. Only encoded
payload bytes enter upload counters. The page budget excludes dedicated
fallback buffers and physical driver retirement.

[Native buffer tests](../../tests/RendererMeshBackingChecks.hpp) queue
readbacks across multiple replacements before waiting, exercise both staging
policies, and cover loss and recovery of the full-create witness. They
also compare staged bytes after overflow, same-packet vertex patches,
recording failures and teardown with outstanding submissions.

## Foundation 8 mesh backing candidate (qualification pending)

The isolated candidate moves by-value Mesh vectors into backend storage and
shares immutable published uint32 indices in `SDLGpuMesh::PublishedIndices32`,
matching the existing `CompactIndices` uint16 ownership. Built-in meshes keep
their owned index vector. Packed Vertex storage remains owned and mutable for
partial vertex upload, Tint-alpha accounting and reupload. Initial conversion
still performs all index validation and skin conversion. Neither index format
has an incremental index mutation API; changed index data uses normal complete
mesh replacement and neutral validation.

Shared index backing remains alive for this backend mesh lifetime and is never
written by vertex updates or upload. This can retain the original source index
vector until the mesh owner dies; it does not keep a whole publication or source
vertex array alive. The weak witness itself remains non-owning and currentness
still requires exact vertex/skin/field backing, identity, revisions and bounds.
Partial vertex updates still invalidate the witness before writes. Removal,
full-resync replacement, failure cleanup and logical SDL release are unchanged.

`GetBackingAccounting` separates owned vector payload/capacity, referenced index
payload/capacity, logical native vertex/index buffer payload and retained upload
staging. `SDLMeshCache::VisitOwnedMeshes` visits only its local entries; shared
view parents remain separate owners. Referenced index pointers must be merged
into the existing unique backing ledger, never added twice as owned packed
bytes. Capacity and declared SDL payload are not process-private totals, actual
device allocation or physical retirement. Terrain material-field handles and
other resource owners remain separate. Foundation 8's native mesh-backing control
passes actual upload, pointer/lifetime, partial update and reupload checks; its
authored inventories count shared indices once. This establishes the eliminated
copy and current accounting, not an attributed aggregate RSS/VRAM saving. See
[Foundation 8 qualification](../Validation/RenderingFoundation8Qualification.md).

Source: [witness](../../src/render/sdl/SDLGpuMesh.hpp), [full-recovery application](../../src/render/MeshProvider.cpp), [partial-update invalidation](../../src/render/GpuMesh.cpp).

## Actual-host reason and qualification

Original source639 passed31 scoped native/CPU commands, then actual Woodland Play failed its unchanged15s readiness gate. Full native recovery unconditionally destroyed/reuploaded every mesh. Edit reached readiness in10.206s after1.411GB uploaded; Play timed out with1.903GB uploaded. Palette allocation increased without resets; palette-pointer churn was not established.

The mesh-only frozen correction passed --mesh-resync in4.313s. The same actual Woodland720p/144Hz/two-second timed-phase case then passed Edit readiness in4.419s and Play in5.916s, both at56,667,516 cumulative uploaded bytes, zero remaining material preparation and one ready palette. All four timed phases produced images (84/71/35/38), exact Edit camera requests had zero unmatched images, and original project/runtime hashes were unchanged. Gates, source assets, settings and original failure were preserved. This establishes the bounded upload-amplification/liveness correction on that executed case; the single recovery arm is not a balanced throughput or cross-device performance certificate.

Combined Recovery02 repeated the mesh fixture successfully in4.000s. The focused fixture exercises exact weak-source denials, three busy recoveries of a65,536-vertex static visible mesh beside a changing mesh, flat busy upload counters, per-mesh creation counts, removal/reinsertion/generation and vertex-update old-source restoration, with fresh-owner pixel comparisons.

The additional changing mesh is not drawn: it is an upload/creation-counter control proving per-mesh rather than whole-set retention. Visible removal and vertex-update/restore controls supply the geometry pixel oracles. Do not describe the extra mesh as a visibly animated object.

Evidence: original failure (retained private locator), mesh fixture (retained private locator), actual host recovery (retained private locator), combined mesh fixture (retained private locator).

Final qualification: corrected FinalNative02 passed33 commands and the unchanged-gate Woodland ABBA720p/4K host matrix passed8/8 with independently rehashed pins. HostCorrected01Summary records the mixed performance outcome: request/resize improve, camera-image latency worsens, one final request remains unobserved at shutdown. No universal latency or per-run adapter claim is made. Images/other workload gates remain separate.
