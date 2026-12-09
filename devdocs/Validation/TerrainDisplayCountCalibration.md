# Measured Terrain display count calibration

Native44 Journey20 retains its failed RapidTurn60.437s verdict after passing
Ground59.797s and Elevated40.703s. The exact retained zero-drop trace
`Evidence/Completion/Remote/CompletionIntegratedJourney20-Terrain.jsonl`, SHA256
`4d2970d0b61df97c6c84a2f64f4a1630edfe280bbfe67bd5102756f1286262c1`,
records DetachedVisualTileCountDenied at211.8294021s: verified physical9,
candidate physical0, candidate optional538, complete newly prepared
converted bytes34,669,896, former display limit512. Thus actual required draws
are547, exceeding the former cap by35. This is no longer raw support ambiguity:
the captured raw count was80 and verified presented count9. The source identity
is `c380f59aa6dad7c2c4163516b3b71550b57d8cf80c800848ba18bc069d12a8a8`.
The prepared byte scalar is the NEW converted prefix, including replacement
work, not the entire retained+new resource allocation or global GPU memory.

The owner-authorized finite display calibration is1024 shared Terrain records.
The same constant bounds optional input/publication, combined CaptureRender,
legacy joint display admission and RenderProjection. Field/EditCoordinator
active physical chunks stay512. RenderStage now explicitly retains512 physical
input and cumulative Chunk-map admission; verified source masks stay512 too.
Physical/sparse Chunk maps512 plus optional VisualTiles1024 permit at most1536
CURRENT primary entries across the two stages. Visual variants, earlier frames,
old/canceled/prepared snapshots and native GPU retirement retain separate
ownership/byte limits; this is not a global memory bound. No byte budgets,
source leaf/record/certificate caps, work sizes, material/geometry limits,
collision/durability authority, deadline or readiness criteria increase.

All map/draw/candidate metadata is already charged from actual counts/capacities.
Doubling the optional/display maximum can increase those bounded allocations;
admission still checks selected source/converted/prepared bytes before work and
the process-local4-permit/256MiB detached ledger before dispatch. No storage or
wire format changes: count fields and vectors already use bounded size_t paths.
Fine priority still evicts optional resources on admission pressure. Actual
pixel/collision/currentness and stale source guards remain unchanged.

Focused controls, parent-owned and not run by the author:

* `gargantuan_terrainrendertests --terrain-display-count`: actual547 and1024
  native detached display resources pass RenderProjection; a separately valid
  1025th record rejects atomically without replacing the prior projection or
  adding its resource.1024 optional plus one other draw denies in both detached
  and synchronous paths. Physical512 succeeds; cumulative513 and513-input
  physical admission deny without changing its current snapshot.
* `gargantuan_sourceresidencytests --visual-presented-count`: actual admitted
  source support/verified subset, exact1024 composed cap, one-over rejection,
  changed-count stale result, fine-first fallback and critical physical-edit
  eviction, preserving raw bytes/pages/collision/source revision before edit.
* Existing logical BlockGrid projection and renderer-instance cache controls
  now prove1024 display while their own caps/byte policies remain unchanged.

These are numerical/renderer-neutral native controls, not GPU pixel or actual
journey success. New native and unchanged held-gameplay qualification remain
pending; Journey20's failed receipt and all prior failures are preserved.
