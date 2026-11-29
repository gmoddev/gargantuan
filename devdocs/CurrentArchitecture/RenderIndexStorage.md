---
status: implementation candidate
owner: world-scalability campaign
---

# Lossless renderer index storage

`RenderMeshCreate` accepts exactly one immutable index payload: the existing
`Indices` vector of uint32 or the optional `Indices16` vector of uint16. An empty,
missing, ambiguous, non-triangular or out-of-vertex-range payload rejects before
projection mutation. `FirstIndex`, `IndexCount`, submesh ranges and draw offsets
remain **index units**, independent of storage width. Existing producers and
32-bit assets retain their representation. Source asset and Terrain field,
surface, collision, scene, package and network encodings are unchanged.

Terrain's render derivation chooses compact storage only after material-range
reordering and any mapped/fallback vertex duplication. Every final index must be
at most65535; larger indices keep32-bit storage. Vertex positions, normals,
tangents, UVs, tints, triangle order, winding, material ranges and counts are
unchanged. A vertex array with65536 elements can address its last element using
uint16; an index of65536 requires uint32. No simplification, approximate
quantization or geometry culling is introduced.

The renderer-neutral Terrain admission ceiling remains32MiB and charges actual
vertex/index vector capacities, primitive ranges and per-chunk state. Fine-LOD
rollback still reserves `max(actual payload, RenderBytesFloor)` and retains fine
resources. Compact storage does not discard density, collision, fine coverage or
resident chunks, and does not free rollback reservations through a smaller draw.
The source surface/collision representations retain their separate native budgets.

Publication byte estimation, viewport geometry limits, primitive range checks,
full resync and retained asset resources consume the selected payload width.
SDL actually uploads compact indices and binds the corresponding16-bit format in
ordinary, masked, instanced and shadow passes. Odd triangle counts can have two
zero padding bytes in the native SDL copy region for four-byte alignment; this
does not add indices or change draw counts. Filament uses its native USHORT index
buffer for compact meshes and UINT for the existing path. No CPU accounting-only
substitution or hidden32-bit GPU re-expansion is used.

## Measured reason for the candidate

The preserved unchanged384m Hybrid workload denied `RenderBytes` with388 retained
fine chunks and33,512,900 admitted bytes against33,554,432. Native telemetry
observed446,255 render vertices occupying23,205,260 capacity bytes, and2,518,710
indices occupying10,074,840 capacity bytes. All retained indices fit uint16.
Their payload width alone offers5,037,420 bytes of lossless savings, approximately
15.03% of that admission footprint. The larger `RenderMeshCreate` metadata is
still charged; savings are not inferred solely by relabeling the old count.

At denial the prepared admission after cohort removals was33,481,816 and the
rejected chunk had1471 vertices,8370 indices and110,572 legacy base bytes. These
are **measured values at that failed boundary**, not a full384m capacity pass.
The opt-in `GARGANTUAN_TERRAIN_FOOTPRINT=1` native diagnostic observes only denied
stages. Its subsequent compact-state reports distinguish already compact indices
and remaining eligible32-bit payload. No public gameplay counter or admission
override is added.

Raw acquisition identities live in the campaign's `Terrain384` evidence records.
The unchanged workload must run again against this implementation before a scale
pass or performance improvement is claimed. This source candidate has not yet
qualified GPU output or full-world384m completion.

## Focused qualification targets

- Renderer publication rejects both/neither/empty/malformed payloads atomically,
  checks the65535 index boundary and retains compact assets through full resync.
- Terrain render checks exact index/topology preservation,32-bit fallback, mixed
  material ranges, painting and the unchanged fine byte-floor denial. A bounded
  synthetic resident topology fits by genuine index storage savings while its
  legacy32-bit footprint would exceed the same32MiB limit.
- Existing visual-density tests still exercise fine restoration at exhausted
  admission, retained fine/reduced identities, resync and material changes.
- SDL tests inspect actual compact buffer metadata and compare ordinary/masked,
  range-offset, instanced and shadow pixels against32-bit controls. Filament
  compares native compact output against the same32-bit scene.

These tests are prepared source until the native build/run receipts are recorded.
