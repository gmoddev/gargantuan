# Verified Terrain draw-count admission

Journey19 (Native43/Engine8873c7924, prepared Terrain24/BlockGrid8MiB) still
fails its original Elevated60s held-coverage criterion. Its zero-drop trace has
437 packed candidates and437 decode spans. The final converted-byte check
passes; the worker then returns RenderChunksExceeded (status15), before its
successful peak-output event. Exact full converted bytes are not emitted by
that historical trace. Raw final79 physical chunks are consistent with an
over512 joint count, but the captured raw and verified visible counts were not
recorded there; prior nine-draw captures are not substituted as Journey19 data.
The earlier local-envelope failure remains separately retained.

The old hierarchical policy conservatively counted raw support against the
shared512 quota, while actual CaptureRender/RenderProjection present only
verified physical draws. That amendment initially kept each primary map512,
with up to1024 CURRENT entries and512 actual draws. The subsequent measured
[Journey20 display calibration](TerrainDisplayCountCalibration.md) keeps
physical512 and permits optional/composed1024 (up to1536 CURRENT entries).
It still reserves optional count against verified physical presentation.
All raw converted bytes and source material/input
graphs remain charged; old/prepared/canceled snapshots and variants retain
their separate bounds. The initial verified-count amendment raised no shared
constant or renderer cap; the later calibration changes the display count only,
without raising any byte policy or physical limit.

Hierarchical synchronous publication, detached reserve and final admission use
the same private verified-count helper. Nonempty raw state with failed/null
filtered capture returns Unavailable. A valid empty verified mask is a nonnull
empty snapshot. Changed counts stale the detached token; Source PendingCurrent
independently compares every physical key/mesh, including absent-to-new peers.
Newly visible fine overflowing the actual combined count retains CaptureRender's
fine-first fallback. Critical raw RuntimePublisher admission still evicts the
optional stage and retries physical admission. Legacy sparse maps retain512
entries with conservative joint counting against the shared display ceiling.

Two bounded existing-trace events preserve missing quantities:

| Event | related | x | y | z | units |
| --- | --- | --- | --- | --- | --- |
| SourceHierarchyDetachedCounts | raw physical count | verified physical count | old optional count | candidate changes | current shared display cap |
| DetachedVisualTileCountDenied | other physical count | candidate physical count | candidate optional count | complete prepared bytes | current shared display cap |

`gargantuan_sourceresidencytests --visual-presented-count` uses an actually
admitted flat source under stable physical demand. Its verified subset must be
nonempty and smaller than raw support. Real triangle resources fill the current
display cap (initially512, now1024)
presented records while crossing the previous raw joint bound. The control
checks detached and synchronous admission, actual combined draw count,
one-over denial/no partial output, changed-count stale result, fine-first
fallback after restoring ONLY already-verified keys, retained raw snapshot/bytes,
pages/bodies/source revision and critical physical-edit eviction. Its temporary
mask only hides certified keys; it never exposes raw unverified support.

The fixture does not inject filtered-capture allocation failure, force a
same-count changed-identity source race, or qualify GPU pixels. The null branch
is source-reviewed; existing source closure/currentness and renderer count controls
remain applicable. Focused native and actual Journey validation are parent-owned
and pending. No historical verdict, held-renderer gate, contour/material/error
criterion, authority or deadline changes.
