# Editor Viewport Presentation Foundation 2

The [Foundation 7B continuation](RenderingFoundation7B.md) now services one queued
owner request before pumping optional presentation and admits one outstanding
Edit image by default, coalescing Edit extraction before native admission. Play
keeps its three-slot semantic-delta/recovery policy. The fixed three native slots,
completion ownership, exact captured identities and explicit capture contracts
below remain; the original three-image routine Edit policy is historical.

## Owner loop and frame identity

The December 22 scheduling candidate keeps one authority thread and the
same wire protocol. The August 25 measurements below describe the original
transport. The current code separates four decisions.

| Owner | Responsibility | Regression boundary |
| --- | --- | --- |
| [EditorHost](../../src/editor/EditorHost.cpp) and [viewport commands](../../src/editor/EditorViewportCommands.cpp) | The host owns the document, camera, Play session and renderer lifetime. Viewport commands validate inputs and delegate [presentation transport](../../src/editor/EditorViewportTransport.cpp) and [Edit publication](../../src/editor/EditorEditViewport.cpp). | Only an accepted request changes eligibility. A frame cannot authorize a document mutation. |
| [Request loop](../../src/editor/EditorHostLoop.cpp) | Reads bounded lines, signals the owner and dispatches one FIFO request per service turn. | Only the owner touches project state. It flushes the reply, then services Play, optional frames, terrain and the observer. |
| [Deadline policy](../../src/editor/EditorHostSchedule.hpp) | Chooses the earliest eligible wake and admits at most one due step per lane from supplied monotonic times. | No renderer, pipe, OS waits or clock reads. [Clock tests](../../tests/EditorHostScheduleTests.cpp) cover the origin, rejected starts, missed periods, bursts and retirement. |
| [Frame producer](../../src/editor/EditorViewportPresentation.cpp) and [frame records](../../src/editor/EditorViewportPresentation.hpp) | Poll completions, prepare Edit or Play state, submit an image, match its ticket and publish to the current mailbox. | Three fixed records match both native slot and sequence. A replay cannot consume a slot's replacement. Keep 32 Edit pick records and eight GUI layouts. |

The reader can hold one bounded line while waiting for space in the 64-entry
queue. It drains invalid or oversized lines through their terminator, discards
their payload and preserves reply order. A clean EOF drains queued requests,
including a final unterminated line. Read and write failures return failure.
The process host can exit on a broken output pipe while standard input is
still open. An embedding caller that supplies a borrowed stream must
ensure a blocked read can finish. The loop joins that reader before
returning so it cannot outlive the stream.
An interruptible Windows timer is used during presentation when available.
The fallback uses the same predicate and deadline on a condition variable.

Viewport authority has three states. With no Play session the surface is
Edit. A running session supplies the exact Play identity. A retained session
that stopped or failed has no renderable surface until explicit Stop.
`GetViewportPresentationState.Active` can still be true because transport
negotiation survives the pause. No new images are submitted or accepted,
and `CaptureViewport` returns `PlaySessionExited`. Existing fences can
retire. Stop releases the graph and advances the generation before another
Edit image can appear.

| Work | Next eligibility |
| --- | --- |
| Viewport | `Adaptive` and `144` use 6,944 µs, `120` uses 8,333 µs, `60` uses 16,667 µs, `30` uses 33,333 µs and `Uncapped` uses 1,000 µs. These are submission intervals. Display refresh is independent. |
| Camera or generation change | Eligible immediately while active. Missed intervals advance to the next phase without a catch-up burst. An inadmissible Edit image retries after 1 ms without consuming a semantic delta. |
| Native readback | Poll after at most 1 ms of scheduled sleep even after Stop while fences are outstanding. Commands can wake the owner sooner. |
| Play | Only a running session schedules a step, 8,333 µs after its last admission. A retained terminal session awaits explicit cleanup without contributing an expired deadline. |
| Terrain and observation | Pending terrain limits sleep to 16 ms. Otherwise an idle owner wakes within a scheduled 100 ms. Synchronous work can take longer. |

For a bounded diagnostic build, enable `GARGANTUAN_WORK_TRACE` and set
`GARGANTUAN_TERRAIN_TRACE_FILE` to an unused file. Use orderly input EOF
after the last reply to flush the trace. Match `HostRequestRead` and
`HostRequestDispatch` by input ordinal. Find `HostCameraAccepted` inside
that dispatch and join its camera revision and viewport generation to
`HostViewportPrepared`. Join source and camera to `HostViewportSubmitted`,
then use its native ticket for `ViewportFenceReady` and
`ViewportExtractReadback`. Join source and generation to
`HostMailboxPublished` for the mailbox sequence. Ticket and mailbox
sequences belong to different counters. Repeated cameras can have many
images. Correlate within the same renderer lifetime, preserving the first
matching frame and reporting unmatched revisions separately.

On Windows the mailbox timestamp is sampled before the slot copy. The
publication event follows signaling. Worker receipt, UI pickup, host return
and physical presentation are separate observations. Clock comparisons use
the recorded counter frequency and verify that Engine acceptance falls
inside each client's request interval. No command text or session token is
added to the trace. Ordinary builds omit this instrumentation.

## Foundation 7 asynchronous Engine readback (2026-12-03)

Foundation 7 replaces routine synchronous readback with three fixed
Engine-owned download/fence slots. The December scheduling run exercised
Vulkan rendering and temporal lifecycle on one Windows worker. The wider
[asynchronous readback validation plan](../Validation/EditorViewportAsyncReadback.md)
retains its own hardware and performance scope.
The mailbox layout/version, Studio bitmap leases and wire schema do not change.

EditorHost applies every ordered semantic publication to its CPU viewport
projection. `TrySubmitPresentation` skips both native publication/resource work
and the optional image when all three slots are occupied, marks the native chain
as requiring full resync, and returns normal backpressure status without waiting.
The host requests one fresh complete publication only after a slot becomes free,
then resumes native application from that full state. It drains all queued Play
deltas into the CPU projection before the existing Play full-resync request clears
that pending queue; no skipped native delta is replayed or stored in a new queue.
An explicit capture after a gap also requests full state. Successfully submitted commands commit renderer cache state immediately;
image delivery never controls cache commits. `TakeLatestPresentation` uses
`SDL_QueryGPUFence`, maps only completed storage, and returns the newest completed
sequence. Older completed images retire without extraction. An older outstanding
sequence cannot replace an image already delivered. No render thread or
unbounded command/publication queue is added.

EditorHost retains three capture-time records: generation, Edit/Play mode, exact
PlaySessionId, camera/publication revisions, edit-domain activation/revision and
the immutable GUI layout/placement witness. Completion publishes those values,
including the captured GUI layout, rather than borrowing newer owner state.
Existing live-registry, document, camera and displayed-frame picking checks still
apply. A changed editor-camera ray retires its pick epoch without cancelling
pending pixels: older-camera images may display with their exact capture metadata,
but receive no retired-epoch 3D pick receipt, including when a revision was reused
for a different ray. GUI/project/size/session/transport retirement still cancels
old images. The source-backed Studio compatibility evidence is recorded in the
validation plan; no client change is included.
The owner polls outstanding work at an interruptible one-millisecond deadline,
independently of the next submission deadline, and continues servicing requests
and nominal Play steps. This is a polling bound, not a display-latency guarantee.

Cancellation marks slots ineligible but retains their fence and download buffer
until actual GPU completion. Resize allocates replacement targets without a GPU
idle wait, then releases old targets through SDL's deferred-safe release API.
It keeps the same three slots across successive sizes; occupied old-size slots
apply backpressure to new-size images until completion. No ring is allocated per
generation. At most three async transfer buffers plus one separate, lazy explicit
capture buffer are owned, each bounded by accepted viewport dimensions. The
reused CPU BGRA buffer and unchanged two-slot shared mailbox are separate memory.
SDL may internally retain submitted target references until completion; staging
counters are owned transfer bytes, not complete device-memory/VRAM accounting.
The ring bounds optional image batches, not arbitrary external calls to native
`ApplyPublication` or all SDL-deferred resource backing. Native mesh and texture
application can submit separate upload command buffers; normal host backpressure
therefore suppresses those calls while the ring is full. Existing bounded
publication batches, asset/cache budgets and SDL retirement remain separate
resource bounds, not a new aggregate GPU-memory certification.

Explicit `CaptureBgra`/`CaptureViewport` still waits for its own capture using the
separate slot; that ordered submission can also complete preceding optional work.
`CaptureRadiance` remains an explicit synchronous diagnostic, but reuses the
production recorder without downloading/extracting a discarded SDR image. Its
ordered HDR/depth copy has one explicit fence wait. Final renderer
destruction/recovery still waits for device idle before releasing all slots and
device resources. These exceptional/explicit lifecycle boundaries are distinct
from the normal presentation path; device-loss recovery is not newly certified.

`GetReadbackMetrics()` returns C++ scalar diagnostics: submissions, completions,
busy skips, dropped/cancelled images, pending/peak slots, owned/peak transfer bytes,
fence polls, explicit wait count/time, observed submission-to-extraction latency,
frame age at extraction, current age of the last extracted image, oldest pending
age and submitted SDR color-download bytes. The observed latency includes
owner polling/scheduling; it is not a GPU timestamp. Frame age starts at native
recording, not at a camera command or Studio display. Counts reset on renderer
recreation. The existing default-off `GARGANTUAN_RENDER_AUDIT_DIAGNOSTICS=1` query
also writes a bounded `[Renderer:Readback]` row to stderr, with no Draw-time logging
or response-schema changes. Existing wire `GpuReadbackUs` is zero for asynchronous images because
no GPU fence wait is performed; explicit capture retains its host fence-wait
duration. Studio consume/display metrics remain Studio-owned.

Historical Studio presentation receipt: the Avalonia observations and
recommendations below apply to the pinned pre-LUI Studio implementation at that
date. LUI is now Studio's primary UI framework; this document does not qualify
its native presentation, input, or display latency. Engine-owned EditorHost
viewport transport contracts remain separate. See the Studio-owned
[LUI migration decision](https://github.com/gmoddev/gargantuan-studio/blob/main/devdocs/AcceptedArchitecture/LuiPrimaryMigration.md).

## Decision and measured cause

The old production Studio path was capture-driven. An Avalonia
`DispatcherTimer` fired every 50 ms, optionally submitted the editor camera, and
then requested `CaptureViewport`. EditorHost rendered only because that request
arrived, synchronously read the GPU target back, converted BGRA to a newly
allocated RGB frame, copied it into the version-1 ring, and returned a command
response. Studio copied that frame into a new managed array, allocated a new
`WriteableBitmap`, converted RGB back to BGRA, and assigned the bitmap. The
50-ms timer was therefore an exact approximately 20-Hz presentation ceiling and
also coupled camera submission, Play stepping, rendering, readback, IPC, and UI
presentation.

Foundation 2 selects **Decision A: optimized CPU transport**, with a bounded
shared-memory latest-frame mailbox. This is the supported Windows primary path
and the cross-platform design direction; explicit capture remains the fallback.
The choice is evidence-based:

- pinned SDL 3.4.12 selects Vulkan on the tested AMD and NVIDIA systems and its
  public GPU API exposes opaque `SDL_GPUTexture` values. It has no supported
  shareable-texture creation flag or API for exporting a D3D/Vulkan native
  resource handle. Unsupported backend casts would violate renderer ownership;
- Avalonia 11.0.10 has public custom-rendering/GPU-interop seams, including D3D11
  shared-image import, but an importer does not solve SDL's missing supported
  exporter; and
- measured raw BGRA transport sustains 60 Hz at 1080p and scales materially above
  120 Hz at the normal editor size on the primary machine.

GPU sharing remains a future option behind the presentation boundary if SDL
adds an official export contract. It is not a correctness blocker in the
supported architecture.

## Producer and consumer ownership

The runtime renderer path remains:

```text
DataModel/runtime -> RenderPublisher -> RenderPublication
                  -> EditorViewportRenderer -> SDL GPU backend
```

`EditorHost` owns the renderer, readback buffer, `LatestFrameMailbox`, render
cadence, and generation. Studio owns only a read-only mapping view and its
presentation resources. No SDL, Avalonia, pointer, texture, or project-authority
type crosses the boundary.

`OpenViewportTransport` negotiates `LatestFrameMailbox`, version 2, `BGRA8`.
The fixed mapping has two slots, each with a 128-byte header and room for a
3840x2160 BGRA frame. The approximately 63.3-MiB mapping is bounded. A random
`Local\\GargantuanViewportMailbox-*` mapping and random
`Local\\GargantuanViewportFrame-*` auto-reset event are created under the
current process token. Studio validates the exact mapping size, names, protocol,
format, dimensions, checked payload size, sequence, generation, mode, and Play
identity before allocation or presentation.

Each slot records:

- monotonic transport sequence and completion timestamp;
- viewport generation and dimensions;
- Edit/Play mode and exact `PlaySessionId`;
- editor camera revision and informational render/publication revision; and
- render submission, GPU readback wait, and CPU extraction durations.

The producer marks one modulo-selected slot `Writing`, fills metadata/pixels,
publishes it as `Complete`, atomically advances the latest sequence, and signals
the event. It never waits for Studio. Studio revalidates state and sequence after
copying. There is no visual-frame queue: one slot may be consumed while the
other is replaced, and an unconsumed older completed frame is disposable.

## Cadence, backpressure, and Play

`StartViewportPresentation` advertises `Adaptive`, `30`, `60`, `120`, `144`,
and `Uncapped`. Adaptive currently uses a 144-Hz production interval; it is not a
display-vsync claim. The EditorHost request reader uses a bounded 64-request
queue while the owner loop independently pumps 120-Hz Play simulation and live
viewport production. A slow/minimized Studio stops presentation through the
session command; simulation does not wait for mapping slots or UI consumption.

Edit and Play use the same mailbox and offscreen renderer. Play presented an
additional issue exposed by the new independent cadences: `HeadlessRenderer`
formerly retained only the newest semantic publication. At a faster simulation
cadence, presentation could skip a required incremental base publication.
`PlaySession` retains a bounded queue of 32 semantic deltas. EditorHost applies
every ordered delta to its CPU projection. When native slots are saturated it
drains those deltas before requesting a full resync. A new or recovering native
renderer needs a current-size full publication before consuming further deltas.
Completed images remain replaceable independently of the semantic chain.

Camera commands carry a monotonic camera revision. Studio coalesces pointer
updates and EditorHost rejects older revisions. Camera transport is independent
of visual-frame notification. Simulation timing remains unchanged by
presentation frequency.

## Generation and lifecycle

Generation changes retire frames across resize, project replacement, Play
start, Play stop and transport replacement. A renderer can also be rebuilt
within a generation. Its pending records retire before reuse. Studio
rejects an older sequence, generation, size, Edit/Play mode, or Play session.
This prevents an Edit frame flashing after Play and a Play frame flashing after
Stop.

An unchanged size is idempotent. A changed size advances the generation
and makes old dimensions stale. Presentation faults retire pending tickets,
clear renderer and projection state, and request a full publication. The
host tracks the current failure and most recent failure separately. Recovery
can take multiple turns. Transport close, EOF or process death releases the
associated handles.

Explicit `CaptureViewport` remains separate for screenshots, compatibility,
tests, and unsupported transports. It may synchronously wait for one complete
CPU-readable frame. It no longer defines normal Studio cadence. Picking remains
publication-based and returns stable ObjectId identity; presentation sequencing
does not become project authority.

## Copy and allocation result

Old steady-state CPU path:

```text
GPU transfer -> mapped BGRA -> allocated RGB -> v1 ring
             -> allocated Studio byte[] -> allocated bitmap -> RGB/BGRA copy
```

Foundation 2 path:

```text
GPU transfer -> reused Engine BGRA -> latest mailbox
             -> reused Studio BGRA buffer -> reused locked WriteableBitmap
```

The bitmap is allocated once per size, not per frame. The Engine BGRA extraction
buffer and Studio acquisition buffer are also resized only when dimensions
change. Commands contain metadata only; live pixels no longer traverse JSON,
Base64, or the serialized request/response stream. At 844x565 the raw shared
memory payload is 1.82 MiB/frame (about 236 MiB/s at the measured 130 source FPS,
or 109 MiB/s when a 60-Hz compositor consumes it). The primary remaining costs
are GPU readback plus the bounded mailbox, managed-buffer, and bitmap copies.

## Baseline and result

Primary hardware: Ryzen 9 7950X3D, Radeon RX 7900 XT, Windows, Release, SDL
Vulkan. Old figures below are direct capture-path achieved FPS and p95 capture
milliseconds; they exclude Avalonia allocation/composition, whose timer still
capped visible Studio to approximately 20 FPS.

| Size | 20 | 30 | 60 | 120 | 144 | Unbounded |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 844x565 | 20.0 / 1.80 | 29.7 / 2.21 | 59.8 / 2.65 | 118.5 / 1.99 | 142.3 / 1.66 | 636.8 / 2.37 |
| 1280x720 | 19.9 / 2.44 | 29.9 / 12.29 | 59.6 / 4.17 | 118.7 / 2.72 | 142.6 / 5.21 | 397.4 / 3.53 |
| 1920x1080 | 19.7 / 4.97 | 29.5 / 6.10 | 59.9 / 5.35 | 118.9 / 4.99 | 143.7 / 5.19 | 233.6 / 5.24 |

The new end-to-end mailbox benchmark records source/consumer FPS and consumer
frame-age p50/p95/p99 milliseconds:

| Scenario | Size | 30 | 60 | 120 | 144 | Adaptive |
| --- | --- | --- | --- | --- | --- | --- |
| Edit | 844x565 | 29.6 / .55/.93/1.10 | 57.6 / .52/.77/.84 | 111.6 / .56/.93/1.12 | 130.3 / .80/1.27/1.67 | 130.1 / .89/1.55/1.73 |
| Edit | 1280x720 | 29.4 / 1.84/3.17/3.56 | 57.8 / 1.61/2.01/2.31 | 111.1 / 1.55/2.00/2.22 | 130.2 / 1.55/2.06/2.43 | 131.6 / 1.59/2.01/2.50 |
| Edit | 1920x1080 | 29.3 / 2.33/3.89/4.22 | 57.2 / 2.89/5.15/6.38 | 111.1 / 3.30/5.40/6.04 | 125.1 / 4.44/6.41/8.54 | 132.7 / 3.89/6.29/6.80 |
| Play | 844x565 | 29.4 / .85/1.16/1.26 | 57.2 / .82/1.12/1.35 | 110.3 / .83/1.39/1.51 | 129.7 / .83/1.32/1.50 | 129.6 / .55/.91/.98 |
| Play | 1280x720 | 29.5 / 1.42/1.90/1.96 | 57.6 / 1.52/1.96/2.38 | 111.0 / 1.47/1.99/2.60 | 130.4 / 1.60/2.09/3.04 | 130.5 / 1.63/2.32/2.61 |
| Play | 1920x1080 | 29.6 / 3.81/4.16/5.24 | 57.3 / 3.53/4.63/5.34 | 110.2 / 3.24/5.22/6.69 | 130.7 / 3.59/5.47/6.82 | 131.0 / 4.00/5.98/7.03 |

The first actual visible Studio acceptance at 844x565 showed Edit 127 FPS at
6.5 ms age, Play 117 FPS at 5.8 ms, and Edit after Stop 114 FPS at 5.3 ms. A
final display-paced rerun settled at 64/60/61 FPS with 12.9/10.0/9.3 ms age;
the variation is Avalonia/compositor scheduling rather than a restored Engine
capture cap. Camera
injection to consumed frame measured 18.10 ms total (6.88 ms command, 6.56 ms
acceptance-to-frame, 4.65 ms frame-to-consumer). Edit-to-first-Play-frame was
465.96 ms, dominated by Play snapshot/startup; Play-to-first-Edit-frame was
355.17 ms, dominated by cold Edit full-publication reconstruction. No stale
frame was presented.

## Diagnostics and validation

Bounded state exposes produced frames, latest sequence, failures, resize count,
mode/session/camera/source identity, and the most recent render/readback/extract
timings. Studio separately rolls at most 512 samples over five seconds for
present FPS, age, dropped frames, coalesced notifications, bitmap allocations,
and copy time. These metrics remain Studio-local and are not telemetry.

Deterministic tests cover protocol negotiation, malformed bounds, 1280x720,
idempotent configure/start/stop, resize generation, stale camera rejection,
monotonic production without capture requests, injected publish failure and
recovery, batched Play publications, and Play/Edit retirement. Explicit capture,
headless rendering, GUI, soft body, package/player, sequential and parallel
Release CTest remain separate gates.

The first hosted Windows run exposed a headless ownership regression. Consuming
Play render publications constructed an SDL GPU renderer whenever a viewport size
had been configured, even when live presentation was inactive, so a runner with
no usable GPU could not start Play. Publication consumption is now renderer-free;
renderer creation belongs only to explicit capture or active presentation. The
mailbox/state-machine test uses a deterministic injected CPU frame source, while
the separate GPU viewport tests continue to own real renderer/readback coverage.

The historical receipt's deferred nonblocking transfer work is addressed by the
Foundation 7 source candidate above; execution evidence is tracked separately.
Display-paced callbacks remain a Studio-owned LUI concern. Platform device-loss
fault injection and GPU sharing remain separate work, conditional on supported
SDL export and client import capabilities.
