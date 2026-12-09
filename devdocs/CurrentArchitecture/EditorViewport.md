# Editor viewport capture and picking

> Live Studio presentation is now defined by
> [Editor Viewport Presentation Foundation 2](EditorViewportPresentation2.md).
> This document retains the explicit version-1 capture/screenshot fallback and
> picking contract; it is no longer the production presentation cadence.

## Implemented now

Edit terrain previews resolve the existing Workspace `TerrainMaterialBindings`
only after the candidate project's AssetService has hydrated. The detached
preview retains that immutable palette: positive `TextureScale` selects the
existing scalar-field primitive PBR ranges, while zero-scale bindings remain
project tint. Missing or invalid bindings log the existing terrain-material
fallback diagnostic and keep the compatible built-in tint preview. No new
terrain material model, blend policy, GPU path or serialization is introduced.

OpenProject preserves its early tint/capacity preflight before changing schema
or replacing the current document. A nonnull hydrated palette replaces that
candidate after retiring its tint mesh payload, using the same render and reopen
limits. OpenGasPlace prepares its palette-aware candidate before replacing the
old world. Edit brush and domain runtime initialization carry the same project
palette so subsequent edits retain the mapped appearance. Palette resolution is
a startup snapshot; this does not add live binding or asset-reimport refresh.
Default/empty palettes preserve the original preview path and payload.

The saved ordinary bool `TerrainMaterialBlending` additionally opts a WorldRoot
into its existing continuous material path at initialization. Preview preparation
then captures halo material samples as well as selecting BlendedPbr. An existing
runtime visual policy overrides the attribute through its Enabled and
MaterialBlending flags; absent/false/non-bool attributes preserve default behavior.
Full and incremental Edit publications also request the existing bounded visual
preparation when that strict saved bool is true and no explicit policy exists.
This lets queued blend palettes become ready without creating TerrainRuntime or
installing a policy. It adds no visual distance limit; an explicit policy keeps
precedence for preparation and distance. Existing upload/resource/mip limits apply.
Runtime admission seeds the normal blending policy only when no explicit policy
exists and admission succeeds, so subsequent local visual-distance changes keep
the material mode. This is not a live attribute refresh or a way to bypass the
existing post-admission ConfigureVisuals restriction. See
[Terrain texture projection](TerrainTextureProjection.md#initialization-only-continuous-material-opt-in)
for precedence, per-owner scope and qualification limits.

Optional `ViewportGraphicsQualityV1` capture selects the seven player effect
qualities plus AA and shadow quality through `ConfigureViewport.GraphicsQuality`.
The exact bounded object, null-clear/omission semantics, errors and effective
state reporting are specified in
[EditorHost protocol](EditorHostProtocol.md#optional-viewport-graphics-capture-quality-v1).
The original capture default remains AA Off and authored shadows; legacy
EffectsQualityV1 never acquires shadow/AA overrides. Native
`SetGraphicsQuality(optional<PlayerGraphicsSettings>)` rejects nondefault fog or
render distance and unsupported FXAA. A changed policy invalidates shadow caches
and requires a full source publication; EditorHost requests it through the
existing viewport generation transition. Native callers must likewise supply
full state after changing or clearing the policy. The overlay touches a copied
frame, preserving the caller's camera, authored environment and resource stream.
The native API and protocol consume the same player-quality predicates and
actual SDL pass flags. CaptureGraphics reports effective policy, not completion
of an isolated GPU pass. Source denial/default and GPU pixel/pass tests cover
the new controls; adding tests alone is not native execution evidence.

Explicit `CaptureViewport` also updates the existing presentation-state
`RenderSubmissionUs`, `GpuReadbackUs` and `CpuExtractionUs` fields. Previously
these were only updated by continuous presentation and remained zero during
explicit capture. Extraction includes RGB conversion. Submission and fence/readback
elapsed time are CPU-observed stages, not GPU execution timestamps; transport and
Base64 serialization are outside these three counters.

`GetViewportPresentationState` additionally reports `VisualDiagnostics` version1:
the actual copied-frame `BoundedPreparation` flag, Terrain blend palettes ready,
palette bytes, unsupported palettes, cumulative typed blend draws and current
material-preparation bytes. Values are scalar snapshots of the current viewport
renderer; absent renderers report false/zero. They grant no resource handles,
new authority or preparation controls. Counts reset with renderer recreation.
Readiness and typed draw counts distinguish complete five-channel rendering from
its tint fallback; neither is a GPU-duration or foreground-quality measurement.

EditorHost owns an offscreen renderer whose current private implementation uses
SDL GPU. `EditorViewport.hpp` exposes no SDL or GPU type, and Studio never
receives a GPU handle or links against renderer internals. The viewport interface exposes six
bounded protocol methods:

| Method | Contract |
| --- | --- |
| `ConfigureViewport` | Negotiates an RGB8 surface up to 1024 x 1024 and one million pixels. |
| `SetViewportCamera` | Sets a finite absolute position, target, and optional 1-120 degree vertical field of view. |
| `OpenViewportTransport` | Explicitly opens the advertised version-1 RGB8 shared-memory ring. |
| `CloseViewportTransport` | Releases the host's mapping handle. |
| `CaptureViewport` | Renders the authoring Workspace in Edit or the exact active runtime Workspace in Play and publishes to the open ring, or returns bounded Base64 fallback data. |
| `PickViewport` | Casts a camera ray through a pixel and returns the nearest live BasePart `ObjectId`. |

The renderer reuses the normal shadow and opaque passes against engine-owned
color/depth textures, downloads only after a GPU fence, and contains GPU/setup
failures as structured `ViewportUnavailable` errors. Capture remains on the
serialized EditorHost domain. In Edit it never executes scripts. In Play it steps
only the isolated session Engine, then consumes that Engine's exact
`RenderPublication` rather than re-extracting the runtime Workspace through the
resource-empty edit publisher. Mesh, texture, material, font-atlas, and UI
residency therefore cross the viewport boundary as one coherent stream. Responses
carry `Mode` and an exact `PlaySessionId`; Studio rejects stale runtime frames.
Capture never permits Studio to mutate project source outside existing validated commands.
The Play runtime's `GuiRuntime` publishes through the same `RenderPublication`
and `RenderUiFrame` consumed by the normal GUI pass, so game GUI is visible in
the captured viewport without a Studio-only widget renderer. Studio forwards
wheel, touch, committed text, and preedit through `SendPlayInput`; it never calls
widget callbacks directly.
All six viewport methods require the explicit `ViewportControl` capability at
EditorHost dispatch. The private Studio service may expose camera, size, copied
frame metadata, and picked ObjectIds, but never the shared mapping name, native
handle, renderer pointer, SDL/Vulkan object, or IPC stream to Luau.

Camera pose, field of view, and viewport size belong to an EditorHost-owned
session camera. They are not persisted in the project or published to the
document change journal. The viewport owns one `RenderPublisher` consumer and
two disposable projections of the same publication: an EditorHost CPU
projection for picking and the offscreen renderer's GPU-resource projection.
Edit capture uses the EditorHost publisher. Play capture uses the isolated
runtime publisher and replaces both projections at Start/Stop so publication
identities and residency cannot cross modes or sessions. Construction/recreation
requests full resync, normal committed changes are incremental, and resize
updates frame-global publication while replacing only offscreen targets.
Picking therefore uses the same semantic publication as capture without
initializing SDL video or a GPU device; this preserves the headless CI contract.

## Shared-memory frame ring v1

The handshake advertises `SharedMemoryRing` only when the platform
implementation is available. Studio must select version 1 and `RGB8` through
`OpenViewportTransport`; it may not infer support. Windows is the implemented
platform in this pass. Other platforms retain the Base64 version-1 fallback
until an equivalent named mapping implementation exists.

EditorHost creates and owns a random, session-scoped named mapping. Its fixed
9,437,440-byte allocation contains a 64-byte ring header followed by three
fixed-capacity slots. Each slot has a 64-byte header and space for at most
1024 x 1024 x 3 RGB8 bytes. Headers describe the ring/frame version, sequence,
timestamp, dimensions, format, payload byte count, and slot state. Neither
mapping size nor slot offsets are supplied by Studio.

Publication changes a selected slot from `Writing` to `Complete` only after its
metadata and payload are copied. Sequence numbers increase monotonically within
an open transport. The producer selects slots modulo three and never waits for
the consumer, so allocation cannot grow and a slow Studio causes old frames to
be overwritten. Studio scans for the newest complete sequence, copies it, then
rechecks state and sequence; an incomplete or concurrently overwritten copy is
discarded. Intermediate frames are explicitly ephemeral.

On normal shutdown Studio closes its view and requests
`CloseViewportTransport`; EditorHost then closes its mapping handle. EOF or a
process crash also releases that process's operating-system handles. Windows
removes the named mapping when the last handle closes, so normal sessions leave
no persistent mapping resource. Failed validation closes any partially opened
client view and asks the host to close its mapping.

The mapping contains CPU RGB pixels, never GPU memory, pointers, or renderer
objects. Its random name is disclosed only through the token-bound EditorHost
session and uses the process token's default mapping access control. Consumers
still validate every fixed header field, slot state, dimension, format,
sequence, and payload size before use.

Picking currently intersects BasePart-oriented bounding boxes. This is
deterministic and sufficient to prove selection identity, but it is not yet
mesh-accurate and does not include GUI or editor gizmos.

## Luau Studio UI boundary

The protocol is UI-toolkit independent. The private Studio's current Python
shell is only an integration adapter. The intended split is:

```text
Native Studio bootstrap
|- process / IPC / window / viewport presentation
`- Luau editor runtime
   |- DocumentService
   |- SelectionService
   |- ViewportService
   `- CommandService
```

Explorer, Properties, toolbars, selection behavior, settings, and most editor
workflows should be Luau-authored consumers of those explicit services. Luau
must not receive arbitrary native or operating-system access. The private
Studio adapts these methods through a restricted `ViewportService` and resolves
picked `ObjectId` values through the Studio document model. Frame bytes remain
in the C# presentation layer; Luau receives only bounded dimensions and
sequence metadata.

## Remaining capture/picking work

- implement the same named-ring contract on non-Windows platforms;
- add camera orbit/pan helpers above the absolute-pose command;
- define mesh-accurate picking and editor-gizmo precedence;
- make explicit-capture renderer lifetime/device-loss tests part of automated GPU CI; and
- add camera orbit/pan policy in the Luau editor layer without widening the native service.
