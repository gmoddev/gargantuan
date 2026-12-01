---
status: implemented candidate; focused and full-game acceptance pending
owner: Terrain rendering
last_verified: 2026-12-01 (source contract only)
---

# Cold visual mesh publication

The private logical Terrain candidate supports either an immutable SurfaceMesh
or a PackedVisualMesh, never both. Packing is derived process-local storage,
not a source/save format or collision representation. The source owner retains
and charges each unique packed allocation. It does not hide decoded geometry
or material halos beneath a cold pin.

RenderStage decodes one packed candidate at a time, converts it using the same
Tint/PrimitivePbr/BlendedPbr path, then drops that decoded scratch. All old draws
remain owned until the whole candidate installs atomically. Malformed input,
denied preparation or resident admission discards the candidate; it grants no
empty proof and changes no previous publication. Packed draws retain no weak
decoded SurfaceMesh wrapper. Raw physical and visual candidates retain their
existing source identity behavior.

The final source-plus-converted selected Terrain reservation and combined
Terrain renderer cap remain enforced. The historical half split is only the
legacy default; explicit partitions use WorldVisualPolicy's bounded reservations.
New converted buffers may occupy actual unused resident space;
this headroom is calculated against the complete old converted inventory,
including resources being replaced. It never credits a removal before commit.
Metadata, remaining transferred raw inputs, one decoded mesh and converter
scratch plus all new converted buffers must fit that headroom and the existing
optional preparation allowance. A packed transaction cannot overlap active
optional preparation. Uniquely held derived inputs can enter the existing typed
consumption transaction: their complete cold allocation stays charged through
decode/conversion, then releases in candidate order. Remaining input bytes are
included in every prefix peak, so freed-source headroom is never counted twice.
Partial failure preserves old draws and regenerates consumed derived caches
from canonical packed bases. Actual decoder output ceilings are checked before
allocation.

Actual seed871904 full-game discovery exceeded the historical8192-vertex /
24576-index optional extraction allowance on a canonical level0 tile. The
private codec now bounds each mesh at16384 vertices and49152 indices; its
complete decoded output ceiling remains below2MiB and conservative pack work
below3MiB. These larger numerical envelopes change neither density nor exact
field/vertex/index representation. The independent whole-source worker charge,
remaining-input accounting, transient publication and resident admission guards
still apply; larger mesh validity never grants unbounded worker allocation.

This first seam is synchronous, within existing Main-owned publication. It adds
distinct decode trace spans so actual gameplay can establish whether detached
preparation is necessary. Its existence does not establish frame-time acceptance,
complete distance coverage, GPU execution duration or physical foreground play.
