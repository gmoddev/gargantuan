---
status: current
owner: editor-runtime
last_verified: 2026-12-23
related_code:
  - src/editor/EditorPlayCommands.cpp
  - src/editor/EditorPlayInput.cpp
  - src/editor/EditorPlayLaunch.cpp
  - src/editor/EditorPlayPersistence.cpp
  - src/editor/PlaySession.cpp
  - src/Engine.cpp
  - src/services/Players.cpp
  - tests/FoundationTests.cpp
  - tests/StandaloneLifecycleStudio.py
  - tests/PlayerRuntimeTests.cpp
related_adrs: []
---

# Minimal local Play session

## Accepted ownership model

EditorHost owns at most one `PlaySession`. Start captures the current authoritative
in-memory project state through the project serializer, including committed unsaved
changes, and deserializes it into a new `DataModel`. The runtime graph, `Engine`,
`ScriptEngine`, scheduler, `ProcessService`, and headless renderer are session-owned.
No authoring `Instance`, service, transaction, history entry, revision counter, or
dirty-state field is shared with the runtime graph.

This is an isolated in-process runtime, not a child process. That choice reuses the
existing Engine lifecycle and offscreen viewport while keeping a single local VM and
avoiding a premature process/game-server protocol. Consequently there is no runtime
child process to orphan or forcibly terminate. Studio bounds Start requests to 15
seconds and Stop requests to 3 seconds; EOF or host destruction synchronously stops
and destroys the owned session.

[Play commands](../../src/editor/EditorPlayCommands.cpp) keep the session checks,
debugger, diagnostic queues and Stop handling together. The scheduled pump and
synchronous viewport capture share one step path. If a step ends the session,
both invalidate the old viewport generation and release its renderer. The host
keeps the session until Stop. The owner loop still decides when a step is due.

[Launch](../../src/editor/EditorPlayLaunch.cpp) captures the project, assets,
terrain, grid segments and optional script bindings. Application world creation
can outlive the request, so its factory captures owned launch data. A complete
world data and generator declaration uses the declared compatibility fingerprint.
An undeclared Play world retains the three hashes of the captured gameplay
project, asset catalog and active PreRun source. A partial declaration fails
launch and leaves the authoring world available.

[Play storage](../../src/editor/EditorPlayPersistence.cpp) checks the local or
private development binding before launch and keeps record inspection and
conditional reset outside active Play and Preview. Explicit Stop waits for the
active application child's writes up to the persistence deadline. A non-OK
result returns `PlaySaveIncomplete` with the writer and session still owned.
Only a successful Stop releases the session and restores Edit authority.

## Protocol and lifecycle

`StartPlaySession`, `StopPlaySession`, `GetPlaySessionState`,
`PollPlayDiagnostics`, `GetPlayInputSnapshot`, and `SendPlayInput` require the token-bound EditorHost session.
Start also requires `EditorCommands` and `ReadDataModel`; input requires
`ViewportControl`. IDs are engine-issued canonical nonzero decimal strings, and every
session-scoped request must carry the exact active ID. A stale ID fails closed.
Input inspection additionally requires `ReadDataModel`, the advertised
`PlayInputInspection` capability and a running session. Its independently
versioned [bounded owning DTO](PlayInputInspection.md) never exposes authoring IDs
or advances authoring history.

The states are `Stopped`, `Starting`, `Running`, `Stopping`, and `Failed`. Start is
rejected when no project is open, an authoring transaction is open, or another
session exists. All authoritative project/session/edit methods are rejected while a
play session is retained. Stop is idempotent at the Studio service boundary and exact
at the host boundary. Natural runtime exit and step exceptions become a controlled
`PlaySessionExited` path so Studio can perform normal cleanup.

While a stopped or failed session awaits explicit Stop, neither simulation
nor presentation may schedule work for that session. The owner continues
servicing commands, draining diagnostics and retiring outstanding fences.
A negotiated viewport can stay active without producing images. Capture
reports `PlaySessionExited` until Stop restores Edit authority. See the
[viewport scheduling contract](EditorViewportPresentation2.md#owner-loop-and-frame-identity).

The native `PlaySession::Step` boundary catches standard and unknown native
exceptions from the runtime or application step. It marks that session `Failed`,
records a bounded `Error / Runtime` diagnostic and prevents further steps. It
retains the owned graph for normal explicit Stop and applicable durable draining;
it does not acknowledge a failed publication or convert the failure into a
successful frame. An application child failure propagates after child retirement.
This keeps runtime-step failures from unwinding through the EditorHost protocol
reader, whose blocking input lifetime is unchanged. It is not a generic exception
guarantee for every host operation or allocation failure. The focused Foundation
selector `--play-step-failure` exercises real native PreRender exceptions,
bounded diagnostics, terminal failure, Stop and authoring isolation without a
production failure-injection hook.

Application Play retains the same exact `PlaySessionId` and authoring snapshot
boundary. Its application shell and menu outlive each isolated gameplay child;
starting, pausing, leaving, or replacing a child never changes the authoritative
authoring graph. A selected development world may write to its separate Play
persistence profile. Stop retires the active child and returns to the authoring
projection without saving the authored project. The shell synchronizes menu text
input on every event and does not forward input to a child while its menu has
consumed the event, gameplay input is disabled, gameplay is paused, or a leave is
in progress. Studio's Stop remains a synchronous bounded teardown request.

## Viewport, input, and diagnostics

The existing EditorHost viewport renderer consumes the exact immutable
`RenderPublication` produced by the runtime Engine while Running. The initial
full publication and later deltas carry the same mesh, material, texture, GUI,
and font-atlas residency used by the session's headless renderer; EditorHost
does not re-extract the runtime through its edit publisher. Each response is
labelled `Mode: Play` with the exact `PlaySessionId`; Studio drops a mismatched
or stale frame. Start and Stop replace the viewport projections, and after Stop
capture returns the authoring Workspace as `Mode: Edit`. Runtime selection and
authoring camera mutation are intentionally unavailable during Play.

[Input handling](../../src/editor/EditorPlayInput.cpp) validates focus and key
transitions, pointer motion and buttons, wheel, touch, committed text and IME
composition. Motion coordinates and deltas must be finite. Touch requires a
nonzero 32-bit contact ID. Committed UTF-8 text is limited to 63 bytes and
composition to 4,095 bytes. A rejected request delivers no event. A successful
reply acknowledges delivery to the session, which may suppress gameplay input.
Studio forwards input while the runtime viewport is focused and sends focus
release on blur.
Key IDs are validated against the complete declared physical and logical key
vocabularies before narrowing to their 16-bit storage. This admits arrows,
modifiers, and keypad/function keys while rejecting undefined gaps and high
integers that would alias a valid key after narrowing.
`PointerMoveEvent.Delta` is relative motion regardless of host implementation;
`PlaySession`, `Engine`, `UserInputService`, and gameplay never reconstruct it
from absolute cursor positions. EditorHost returns relative-pointer commands to
Studio, whose native host obtains physical relative motion and owns capture
cleanup on button-up, focus loss, Stop, runtime exit, or disconnect. Runtime diagnostics are sequence-ordered, timestamped,
severity/category/message records, capped at 256 records and 2,048 message bytes.
Luau `print` uses `Information / Luau`, `warn` uses `Warning / Luau`, and runtime
errors use `Error / Luau`. The bounded queue evicts its oldest record under
pressure and never waits for Studio consumption. Formatting is UTF-8 checked,
argument/message bounded, deterministic, and does not invoke user metamethods.
Luau diagnostics and lifecycle events use this sink and never become authoring
mutations.

The optional streaming diagnostics switch also enables a 60-step local
execution timing window. PlaySession owns the capture and its storage.
Engine's existing work scopes supply inclusive wall time for the Engine
step, PreSimulation, physics, animation and render publication. Disabled
sessions run their normal step path directly and allocate no capture window.
Stop retires the window before destroying the runtime. The [wire
contract](EditorHostProtocol.md#streaming-diagnostics-extension-version-1)
shares the existing exact-session authorization and flow for streaming
inspection.

Stop destroys the exact runtime Engine/VM/graph/renderer and discards all runtime
authoring mutation. It never saves or changes the authored project revision,
advances its authoritative revision, dirties the project, or adds Undo/Redo
history. Application Play may separately drain a selected world save in its
development persistence profile before retirement.

## Local development persistence

The owner can choose a development provider at Start. Existing callers get
`Disabled` when they omit the mode. `Disposable` gives each Play session a
fresh bounded in-memory provider. `Persistent` configures the optional local
SQLite provider for the authorized project's development profile. EditorHost
selects and injects the provider before the runtime starts. It accepts neither
provider credentials nor storage paths from the project or Studio RPCs.

Persistent data lives under the Studio user-data directory in
`PlayPersistence-v1`. Its identity combines the canonical project directory and
persisted `ProjectId`. Reopening the same project at the same location reuses
its data. Save As, a distinct copy, or moving the project selects a new profile.
The trusted launch environment may set `GARGANTUAN_STUDIO_PLAY_DATA_ROOT` to an
existing local directory for an isolated development fixture. That directory
cannot overlap the authored project through the `PlayPersistence-v1` path.

While Play and Preview are inactive, the owner can inspect an exact persistent
record and delete the revision it inspected. A concurrent change rejects the
delete. Inspection and reset never create a missing profile. The local provider
is independent of Node and is never selected for a production server by
Studio. Neither the provider configuration nor its records participate in
project Save, GASP, or GASM serialization. The [protocol](EditorHostProtocol.md#local-play-persistence-capability-version-1)
defines version negotiation and the bounded commands.

## Player runtime startup and teardown

The runtime Engine initializes the canonical Players service with exactly one
local Player, attaches ActionMap to the runtime UserInputService, and creates the
unarchivable shipped-Luau player module subtree. On the first Script step those
modules install default semantic bindings, assemble the Player character, and
connect controller/camera policy to `PreSimulation` and `PreRender`. The subtree
exists only in the deserialized runtime graph; it is never copied back to the
authoring graph.

Stop destroys the shipped modules first so their Luau cleanup releases pointer
capture, signal connections, ActionMap bindings, camera state, and character
Instances. Players then removes LocalPlayer, and Engine destroys the remaining
runtime world/VM. Focus loss and Stop both clear physical and semantic input.
Repeated Play/Stop tests verify that authoring descendants, revision, dirty
state, and history remain unchanged while runtime actions, Players, characters,
modules, and connections are recreated and discarded per session.

## Local root debugger

The optional local debugger parks the launch Script at its first executable
root instruction. A step pauses before the next different line in that
same root frame. Native and nested calls finish before a root step can park.
Ordinary yield, completion, or failure ends this debug pass. Continue
restores normal scheduling, and Stop discards the rooted coroutine with the
runtime. The debug pass uses the existing real execution deadline with one
remaining budget across all resume turns and excludes time spent parked.

The session suspends Engine simulation, queued task resumes, and gameplay
input while parked. Presentation reuses the current frame, or extracts a full
frame if the sink restarts or resizes. A resized presentation scales the
committed GUI display list without delivering input or relaying out the runtime
GUI. Only the latest resize event reaches gameplay when leaving the pause. A
failure in the resumed top-level Script retains its verified authored source
location. The Engine simulation
delta and native scheduled-task clock exclude the parked interval. Script
wall-clock APIs still report real time. No audio or persistence provider is
active on a root-debug launch. See the [wire contract](EditorHostProtocol.md#local-root-script-debugger-version-1).

## Deliberately deferred

Multiplayer, client/server topology, live-edit synchronization, arbitrary debugger attachment,
breakpoints, test sessions, device emulation, runtime object selection, runtime
changes applied back to authoring, plugin execution, source mounting, GASM behavior,
simulation ownership, and asset importing remain outside this foundation.
