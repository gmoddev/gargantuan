# EditorHost v0 protocol and Studio boundary

## Release exports

`StandardReleaseV1` changes the Release default. In `StartPackageBuild`,
`Configuration: "Release"` with no `ReleaseMode` or `RuntimeDistribution`
selects Standard, Compiled O0 and Minimal. No policy file or preview is needed.
`InspectPackagePolicy` accepts the same selection and defaults to Release.
`Target` defaults to `OfflinePlayer` unless an explicit request or audience
selects another role. Conflicting role, audience or mode selections fail.
An explicit v1 `CommercialCandidate` remains a Strict Commercial request.

A paired Studio must check the capability before sending a Release request.
Never retry without fields after a failure. `Source` is the explicit way to send
readable code. `Advanced` and `StrictCommercial` require distribution requests.
A Strict receipt is a review candidate and grants no launch or publication.
Development must omit `ReleaseMode`. The policy preview, when requested,
and a successful Release result report `ReleaseMode` and `Target`. Verify
the terminal result against the original request. See [Standard Release](../Validation/StandardRelease.md)
for roles, limitations, launch and recovery.

The [Runtime Distribution 1 candidate](../../docs/protocols/Runtime-Distribution-Package-v4.md)
adds the optional `RuntimeDistributionPolicy` packaging capability, stateless
revision-bound policy inspection, and a completion receipt for the exact
published package. Signing and content keys are native provider inputs.

Two additive capabilities cover [private commercial candidates](../../docs/protocols/Runtime-Distribution-Package-v4.md#private-commercial-candidates).
`PackagePolicyPaging` enables opt-in bounded continuation of the policy preview.
`CommercialCandidateV1` selects the shared saved Release checks and a review-only
receipt on success. A client must still check the terminal job result. A successful
start, a preview or a missing capability cannot authorize a release. Unsaved
development captures and package cancellation retain their contracts.

## Spatial domain inspection and editor views

`GetSpatialDomainState` accepts an edit DataModel Scope and Object identifying its attached Workspace or SpatialRegion. It reports the activation, tracked Parts, registered BlockGrids, terrain collision runtime presence and active collision-request counts grouped by observed readiness. Requesting this snapshot performs no capture or package loading. The separate Play form accepts only the active PlaySessionId and reports the live camera domain with its own runtime Scope. Stale or mixed identities fail.

`SetEditorSpatialView` takes the same edit Scope and Object, requires ViewportControl and selects that domain for both rendering and picking. Selecting Workspace restores the outdoor view. The selection uses the existing transient Workspace.CurrentSpatialRegion. Play and preview own their respective views and reject this edit command.

## Implemented boundary

### Command ownership

[EditorHost](../../src/editor/EditorHost.cpp) keeps the session token, Team admission,
transaction and revision context, Play and pending-terrain restrictions, and
the order of dispatch. Each handler runs synchronously on the existing
[owner loop](../../src/editor/EditorHostLoop.cpp). The private
[command view](../../src/editor/EditorCommand.hpp) borrows validated input and
the Studio security context for that call. The host and handlers use the same
[bounded response encoder](../../src/editor/EditorCommand.cpp). No request
references may survive the call.

| Private implementation | Responsibility and limits |
| --- | --- |
| [Schema discovery](../../src/editor/EditorSchemaDiscovery.cpp) | Projects the frozen registry before or after project open. The read-only world view excludes protected services from construction. Discovery and `SetPropertyBatch` share the same effective eligibility check. |
| [Animation and character commands](../../src/editor/EditorAnimationCommands.cpp) | One method predicate governs both dispatch and the exception to transaction expiry. The host retains one disposable preview and the next ID. Only its current ID controls that preview. Project replacement retires it. |
| [Package commands](../../src/editor/EditorPackaging.cpp) | Policy and payload capture use the live committed authoring revision. The single worker owns its captured inputs. A terminal phase publishes one immutable result. Only the retained job ID can poll or cancel it. |
| [BlockGrid commands](../../src/editor/EditorBlockGridCommands.cpp) | Copy and preview are scoped to the document. A successful paste consumes its preview. Replacing the document releases captured cells and pins while retaining the handle sequence. Edits use the [same Studio authority](../../src/editor/EditorAuthoring.cpp) as other mutations. |
| [Terrain authoring](../../src/editor/EditorTerrainAuthoring.cpp) | Validates the selected world or retained ticket scope, bounds brush and region work, and keeps one undo patch. The owner pumps tickets and publishes committed revisions. Pending edits still exclude conflicting project changes, Play and packaging. |
| [Project lifecycle](../../src/editor/EditorProjectCommands.cpp) and [transfer](../../src/editor/EditorProjectTransfer.cpp) | Open, Create, Save, Save As and state reads share project identity and revision handling. PreRun and GAS keep their own schema and transfer limits. [Replacement rules](ProjectRevisionAndPersistence.md#document-replacement) distinguish a project switch from a place import. |
| [Viewport commands](../../src/editor/EditorViewportCommands.cpp), [transport](../../src/editor/EditorViewportTransport.cpp) and [Edit and GUI publication](../../src/editor/EditorEditViewport.cpp) | Transport negotiation can run before opening a document. Camera, graphics, capture, picking and GUI preview require an active document. Edit picks and terrain operations share the presented-frame identity check. |
| [Object mutations](../../src/editor/EditorMutationCommands.cpp) and [authoring authority](../../src/editor/EditorAuthoring.cpp) | Script, property, transform, attribute, structure and tag changes borrow the active world and pass the session and author to the mutation gateway. The same edit classification drives dispatch and Play and terrain restrictions. Team admission has its own allowlist. |
| [Property batches](../../src/editor/EditorPropertyBatch.cpp) | Preflight validates the live scope, schema and writes. The success reply is reserved before commit. A batch cannot close an unrelated group by expiring it. |
| [History](../../src/editor/EditorHistoryCommands.cpp) | Begin and commit use the local transaction owner. Team history and undo/redo check the requesting author against the next action. The document owns the history. |
| [Play sessions](../../src/editor/EditorPlayCommands.cpp), [launch](../../src/editor/EditorPlayLaunch.cpp) and [storage](../../src/editor/EditorPlayPersistence.cpp) | Start captures the authoritative project. Scheduled and capture-driven steps share terminal handling. Stop retains ownership on an incomplete write drain. Debugger and diagnostic commands use the exact owned session. |
| [Play input and inspection](../../src/editor/EditorPlayInput.cpp) | Input delivery requires viewport control and a validated event. Snapshot reads require read access, a running session and its existing runtime evaluator. They preserve unrelated transaction state. |

### Optional viewport graphics capture quality v1

Discover `ViewportGraphicsQualityV1` in the handshake before sending
`ConfigureViewport.GraphicsQuality`. This transient, closed object accepts eleven
strings of at most 16 bytes: `RenderQuality`, `BloomQuality`,
`AmbientOcclusionQuality`, `AtmosphereQuality`, `ContactShadowQuality`,
`ReflectionQuality`, `AutoExposure`, `Antialiasing`, `ShadowQuality`,
`SurfaceVariation` and `FoliageFiltering`.
The latter two use `Off | High` (default Off) and `Authored | Off` (default
Authored), respectively. The retained EffectsQuality form accepts these same
two optional fields. Omitted fields retain their previous values; clients must
compare accepted normalized policy rather than partial request dictionaries.
The seven effect values use the existing public player-quality value sets.
`Antialiasing` is `Off` or `FXAA`; `ShadowQuality` is `Authored`, `Off`, `Low`,
`Medium`, or `High`. Effective shadows use the ordinary RenderQuality ceiling.
Fog and render distance are not accepted by this capture object; their native
capture values remain `Authored` and zero respectively. Platform/window/audio
settings are not part of the object.

Omission preserves the current override. An object partially updates the last
accepted override, beginning with the retained EffectsQualityV1 policy plus
AA Off and authored shadows when none exists. An AA-only update consequently
preserves the existing effect choices. An empty object preserves that starting policy.
`null` clears the override and restores the retained EffectsQualityV1 policy,
AA Off, and authored shadows. EffectsQuality and GraphicsQuality cannot both be
present in a request, including null. While a graphics override exists it takes
precedence over the retained legacy effect policy. The original seven
EffectsQualityV1 fields retain their omission behavior, errors and defaults;
the two surface controls extend the accepted closed field set.

Unknown fields, non-string/overlong entries and mixed objects reject with
`MalformedRequest`; unsupported values reject with `InvalidGraphicsQuality`,
before dimensions, policy or generation change. If an existing native renderer
lacks HDR resolve, FXAA rejects with `UnsupportedAntialiasing`. Configuration
does not create a GPU device. With lazy creation, unsupported FXAA is rejected
by the native renderer at capture as `ViewportUnavailable`; it is never silently
reported as enabled. The ordinary ViewportControl gate, dimension limits and
capture failure boundary still apply.

A changed or cleared graphics override advances the existing viewport generation,
retires presented edit frames and requests the existing full-publication resync.
No source ID is invented. `ConfigureViewport` and `GetViewportPresentationState`
return `GraphicsQuality` as the accepted eleven-field object or null. Presentation
state additionally returns `CaptureGraphics` as null until a native renderer
exists, otherwise `{OverrideActive, Antialiasing, ShadowQuality}` for the effective
native policy. Both explicit capture response forms return the same
`CaptureGraphics` for their actual frame. These policy values are not proof of
pass activity or GPU timing.

The native viewport copies immutable frame state through the existing
PlayerGraphicsOverlay and uses the actual SDL shadow admission and FXAA resolve
flags. No screenshot filter, shader substitute, new scene authority, serialized
preference, document revision/history edit or Play mutation is introduced.
GUI remains after world FXAA. Secondary GUI ViewportFrame remains ordinary SDR.

### Bounded Terrain sample authoring

`SubmitTerrainBrush` additionally accepts `Brush.Shape="Samples"` with exactly
`Min`, `MaxExclusive` (integer lattice coordinates) and `Values`. Values contains
one `[Density, Material]` pair per point, X fastest, then Y, then Z. The existing
4096-point footprint ceiling also bounds this replacement operation. Density is
an integer in -32767..32767; Material is uint32, nonzero exactly when Density is
negative. Invalid bounds, counts, tuples and extra fields reject before admission.
The path uses the same scoped Studio capabilities, expected terrain/project
revision, mutation gateway, asynchronous native collision/mesh commit, cancel,
single-edit undo/redo and native project/GASP persistence as primitive brushes.
It adds no filesystem access, runtime save-back or alternate terrain format.
This permits creator tools to author sampled geography without thousands of
overlapping primitive stamps. Primitive brush semantics and limits are unchanged.

### Native BlockGrid face authoring

`DefineBlockGridBlock` retains its scoped `Object`, current grid `Revision`,
definition key, shape and RGB color fields. It additionally accepts optional
`TopMaterial`, `BottomMaterial`, `SideMaterial`, `FaceMaterials` and `FaceUV`.
Face dictionaries admit only `Right`, `Left`, `Top`, `Bottom`, `Back` and `Front`
(local +X, -X, +Y, -Y, +Z and -Z). Individual face material entries override the
three convenience defaults; the existing whole `Material` is the fallback.
Material roles accept canonical project asset IDs or `asset://` project refs,
never built-in refs or `material:` placement aliases.

Each face UV entry is an object containing only optional `QuarterTurns`
(integer 0..3) and `Scale` (finite 1/16..16). Unknown keys, arrays, wrong scalar
types and values outside those bounds reject before a mutation command is
submitted. Asset resolution then verifies roles and the bounded transitive
content closure through the same canonical native descriptor as Luau authoring.
Imported Mesh definitions reject primitive face overrides. Successful definitions
retain the ordinary Studio capability, generation/scope, project/grid revision,
transaction, mutation gateway and undo/redo paths. Rejected requests preserve
the prior palette and authoritative revision. The existing command name and
envelope remain unchanged; no Studio UI or application settings are added here.

Gargantuan Studio is a separately authored private application. The public
Gargantuan repository owns the engine, protocol specification, wire schemas,
validation, and authoritative DataModel state. The private application must not
include Gargantuan's private C++ headers or copy implementation from the removed
legacy Studio prototype in Git history.

EditorHost v0 is a headless document host reached through standard input and
output. Opening does not construct `Engine`, initialize a runtime renderer, run
gameplay scripts, step simulation, or synchronize `FileLink` objects. Explicit
`StartPlaySession` is the sole minimal local execution path. Opening is therefore distinct
from executing a game. Project open may run only the bounded, capability-scoped
`.gargantuan/prerun.luau` schema-registration phase before constructing the
document. Protocol responses are lines prefixed with
`GARGANTUAN_EDITOR/1 `; requests are unprefixed single-line JSON documents.

Each launch requires a random token supplied with `--editor-token`. Every
request repeats that token. This is process association, not a claim of strong
authentication against a hostile local user.

Project persistence uses `SaveProject`, `SaveProjectAs`, and `GetProjectState`.
State contains `AuthoritativeRevision`, `PersistedRevision`, derived `Dirty`,
and `CurrentDestination`. Open and snapshot return it under `ProjectState`;
journal polling carries it beside the independent cursor and records. Save accepts
optional `ExpectedRevision` and no dirty input. Save As accepts `Destination` plus
optional `ExpectedRevision`, rejects a mismatch before snapshot/write, adopts its
destination only after successful atomic persistence, and preserves the instance
format. Studio supplies its observed revision for Save As; MCP exposes no Save As.

## Envelope and limits

### Experimental private Team Create

The [Team Create decision](../../docs/adr/D05-private-team-authoring.md)
extends the private stdin request envelope with optional `Team`, an object
containing exactly `Author` as an unsigned seat number in `1..8`. The
owning broker supplies this field and retains the EditorHost launch token.
Ordinary offline clients retain their five-field envelope. Tagged handshakes
advertise `TeamAuthoringVersion=1`. Tagged project state includes project and
schema generation identity and redacts the filesystem destination.

Each tagged `GetSnapshot` establishes that author's scoped journal cursor.
Tagged `PollChanges` reports `HasMore` and advances only across complete
commits. `ResnapshotRequired` requires a new successful snapshot before
continuing. A session replacement changes its authority identity and
requires fresh synchronization. `GetTeamHistory` returns bounded retained
`Entries` with transaction ID, author, label, starting and resulting
revision, and change count, plus caller-specific `CanUndo` and `CanRedo`.
Tags do not grant additional command authority.

Ordinary field commits can omit the project revision. Structural mutations,
prepared batches, transforms, Undo and Redo use exact revision admission.
Dedicated source commits retain exact `ExpectedSourceVersion`.
Explicit `BeginTransaction` and `CommitTransaction` stay unavailable over
the Team lane. Undo and redo traverse only the next global history entry
that the authenticated author owns.

### Common protocol

The optional version-1 `AnimationRig` / `AnimationPreview` extension is specified
in [Animation authoring preview](AnimationAuthoringPreview.md). It adds bounded
asset inspection and a disposable script-free preview without changing project
mutation, Play, schema, viewport transport or persistence formats.

Optional `PreRunSource` / `ValidatePreRun` operations are specified in
[PreRun authoring](PreRunAuthoring.md). They address one canonical project source
with an expected source revision and live project identity. They neither reuse a
Script ObjectId nor grant arbitrary filesystem or schema-publication authority.

The optional `ReplicatedStorage` and `CustomServiceDeclarations` handshake
capabilities expose the [frozen service declaration contract](ReplicatedStorage.md).
Native and custom roots use normal schema/snapshot records. Existing structural
commands author eligible descendants and reject replacement, duplication,
destruction or reparenting of protected service roots. No storage-specific editor
transport or arbitrary filesystem capability is introduced.

The optional `DistributedPlayerPackages` capability lets `StartPackageBuild`
accept `Audience` as `Trusted` or `DistributedPlayer`. The default is
`Trusted` unless the selected target requires `DistributedPlayer`. Distributed capture reads its bounded sharing policy on Main and
passes the immutable projection to the existing package job. Authoritative
revision, progress, cancellation and output replacement retain their existing
contracts. [Distributed package format](../../docs/protocols/Distributed-Player-Package-v3.md)

Requests have exactly these fields:

```json
{
  "Version": 1,
  "RequestId": "client-owned bounded string",
  "SessionToken": "random per-launch token",
  "Method": "Handshake",
  "Params": {}
}
```

Responses contain the same version and request ID, an `Ok` boolean, and exactly
one conceptual result or structured error. Unknown versions, methods, fields,
invalid IDs, and malformed values fail closed. Input is drained with a 1 MiB
limit before JSON parsing; responses are limited to 8 MiB. Journal batches are
limited to 256 records. Script Source is additionally limited to 65,536 valid
UTF-8 bytes with no NUL.

## v0 methods

| Method | Contract |
| --- | --- |
| `Handshake` | Returns engine identity, protocol version, and capabilities. |
| `OpenProject` | Canonicalizes and loads a project root without executing gameplay scripts. |
| `CreateProject` | Creates, initially persists, and adopts a minimum project without accepting serialized state or revision input. |
| `GetProjectState` | Returns authoritative/persisted revisions, derived dirty state, destination, and bounded history status. |
| `SaveProject` / `SaveProjectAs` | Optionally compare `ExpectedRevision`, then atomically persist an exact authoritative revision; Save As adopts its validated destination only after success. |
| `GetSchema` | Returns class compatibility metadata, native property semantics and the registry generation. Defaults to v6. Explicit v7 adds native enum tables and sparse concrete-class default overrides. |
| `GetSnapshot` | Returns snapshot v6 plus editor-property projection v1 and establishes the session cursor. |
| `PollChanges` | Returns scoped wire-journal v6 records after that cursor. |
| `SetProperty` | Applies a schema-identified closed native-property `WireValue` through `MutationGateway`; legacy Name remains compatible. |
| `SetPropertyBatch` | Applies 1–256 prepared-safe native property writes through the Engine prepared coordinator as one atomic history action; requires property-batch capability version 1, current scope and exact revision. |
| `SetTransform` | Atomically applies optional canonical `CFrame` and `Size` values to one `BasePart` through one implicit authoring transaction. |
| `SetAttribute` | Applies or removes a bounded attribute through `MutationGateway`. |
| `SetExtensionProperty` | Applies a schema-resolved extension property through `MutationGateway`. |
| `SetCustomProperty` | Applies a schema-resolved custom class property through `MutationGateway`. |
| `AddTag` / `RemoveTag` | Applies bounded tag membership through `MutationGateway`. |
| `CreateInstance` | Creates an editor-constructible active schema identity under a stable parent; optional `InitialSource` is accepted only for a `LuaSourceContainer` class and commits atomically with Name and parent publication. |
| `DestroyInstance` | Recursively destroys one generation-safe, non-protected project target. |
| `DuplicateInstance` | Engine-clones one persistent subtree beside its source with fresh identities. |
| `ReparentInstance` | Atomically moves one stable target beneath another after scope/cycle/protection validation. |
| `BeginTransaction` | Creates one engine-issued, session-owned commit-only authoring group with a bounded label. |
| `CommitTransaction` | Commits the exact owned open group, advances one revision, and releases its journal batch. |
| `Undo` / `Redo` | Traverses only the current engine history cursor entry and publishes ordinary authoritative journal state. |
| `GetScriptSource` | Reads exact bounded Source plus its conflict token for one live supported script ObjectId. |
| `GetScriptBinding` / `ResolveScriptBinding` | Optional `ScriptDocumentBinding`; obtains or resolves a version-1 project/SourceId/class binding to a fresh authoring ObjectId, without source or persistence mutation. See [Script document bindings](ScriptDocumentBindings.md). |
| `SetScriptSource` | Commits bounded UTF-8 Source through MutationGateway using the exact expected SourceVersion and optional project `ExpectedRevision`. |
| `StartPlaySession` / `StopPlaySession` | Starts or destroys the one isolated local runtime from current authoritative in-memory state using an exact engine-issued session identity. |
| `InspectPlayPersistenceRecord` / `ResetPlayPersistenceRecord` | Optional v1 exact-record inspection and revision-conditional reset of the owner project's local development profile while Play and Preview are inactive. |
| `GetPlaySessionState` / `PollPlayDiagnostics` | Observes bounded lifecycle and runtime diagnostics without granting mutation authority. |
| `ConfigureStreamingDiagnostics` / `GetStreamingDiagnostics` | Optional version-1, exact-Play-session opt-in collection and bounded read-only residency diagnostics. |
| `GetPlayInputSnapshot` | Optional `PlayInputInspection` capability; returns an owned input diagnostic snapshot v1 for the exact running `PlaySessionId`, requiring `ReadDataModel`. |
| `SendPlayInput` | Sends the closed focus/key/pointer/wheel/touch/committed-text/preedit `HostEvent` subset to the exact active runtime and returns any bounded relative-pointer or text-input host state, including secure/multiline/autocorrect policy without text contents. |
| `ConfigureViewport` | Negotiates a bounded engine-owned RGB8 viewport. |
| `SetViewportCamera` | Applies a finite absolute editor-camera pose and field of view. |
| `OpenViewportTransport` | Explicitly selects shared-memory ring v1 and returns its fixed layout contract. |
| `CloseViewportTransport` | Releases the host's shared-memory mapping. |
| `CaptureViewport` | Publishes RGB8 to the selected ring, or returns the versioned Base64 fallback. |
| `PickViewport` | Resolves a viewport pixel to the nearest live BasePart `ObjectId`. |

`SetProperty` accepts only live objects whose replication scope is the open
DataModel. The committed setter path remains responsible for journal emission.
`SetTransform` is the bounded editor-authoring compound operation used by
face-based resize. It accepts at least one and at most the canonical `CFrame`
and `Size` properties, preflights both values before mutation, enforces finite
components and the `0.01` minimum part extent, and either commits all supplied
values as one Undo entry or applies neither. Its journal may contain one record
per changed property, but all records share the one resulting project revision
and are released as one transaction batch.
The CFrame wire and project formats both encode the three rotation basis columns
contiguously as Right, Up, and Back. Decode, Undo/Redo, and save/reopen preserve
that orientation rather than transposing the matrix.
`SetAttribute` uses the same live-object and `MutateDataModel` checks and
honors the optional numeric `ExpectedRevision`. Every
mutation carries host-owned Studio authority scoped to the open
DataModel; decoded request data never grants capabilities or scope authority. Attribute
state is delivered by snapshot and dedicated `AttributeUpdate` records rather
than a second polling path. `AddTag` and `RemoveTag` use that same authority;
snapshot membership and `TagAdded`/`TagRemoved` carry committed tag state.
Native enum mutation uses canonical enum type and item identity. Object-reference
metadata carries stable class constraints and effective property access;
references are excluded from prepared batches. Source mounts and play sessions are otherwise deliberately outside
the native property contract. Script Source is intentionally excluded
from generic `SetProperty`; its dedicated token-checked operation is the only
Studio write path. Viewport methods
are a compatible capability extension with their own `ViewportVersion = 1`.
`Handshake.ViewportTransports` is authoritative: clients must negotiate rather
than assuming shared memory. The current Windows host advertises
`SharedMemoryRing` version 1 with RGB8; hosts without it advertise Base64 only.

The handshake also publishes `ScriptSecurityVersion`,
`StudioExecutionDomain`, and the exact `StudioCapabilities` grant. Version 1
uses the `Studio` domain with `ReadDataModel`, `MutateDataModel`,
`EditorCommands`, `SelectionAccess`, and `ViewportControl`. This grant is an
enforceable contract:
schema reads, snapshots, journal polling, reflected property dispatch, and the
mutation gateway check it at their native boundaries. Every viewport method
also checks `ViewportControl`. It does not grant
process, filesystem, network, or arbitrary engine-native access.

Schema discovery is read-only. `GetSchema` accepts only the optional
`SchemaDiscoveryVersion` field (unsigned 6 or 7); omission returns 6. Version 7
must be explicitly requested and adds the existing concrete-default overrides.
Unsupported versions reject with `UnsupportedCapabilityVersion`. This preserves
ordinary editing for strict v6 consumers. See the
[reset consumption contract](AuthoritativePropertyResetToDefault.md).
Version 6 returns stable class/enum/extension
identity, definition kind and version, provenance, class-base and extension-target
IDs, class construction/subclass policy and native host identity, ordered
custom-enum items, ordered declarative schema properties, and native property
datatype/access/category/range/hint/compound/enum/reference/nullability semantics. Studio
does not receive `DefineSchema`, the PreRun facade, candidate registry access,
or mutable native metadata. The top-level EditorHost protocol remains version
1; schema discovery is independently versioned.

Project roots and destinations are bounded UTF-8 strings. EditorHost decodes
them to native filesystem paths before canonicalization and rejects embedded
NUL. `CurrentDestination` returns canonical UTF-8 with forward separators.
The disk backend passes UTF-8 to SDL without converting through the Windows
ANSI code page.

`OpenProject` stages a replacement that uses the active frozen schema
generation and identical PreRun source, including a pair of absent sources.
The candidate must load and validate before the host retires the open
DataModel, cursor, history and viewport preview. A staging failure preserves
those resources and the schema generation. After successful staging, the host
retires both DataModels, publishes a fresh schema generation, and loads the
replacement again under that generation.

A different schema source receives project path, metadata and bounded JSON
syntax checks before the host retires the existing document. The old
DataModel and its projections are released before the new PreRun lifecycle
begins. After that transition, a PreRun or document load failure leaves the
host without an open document. The schema lifecycle retains its prior frozen
registry and generation when candidate schema registration fails.

## Authoring GUI preview, capability version 1

`GuiPreview` in the handshake identifies the following viewport-control
methods. They use the current authoring document and the same configured
frame transport as the editor scene.

| Method | Parameters | Result |
| --- | --- | --- |
| `SetGuiPreview` | `Enabled` boolean and optional positive unsigned `Width` and `Height` pair within editor viewport bounds | Current preview state, design size, fit rectangle, and transport generation |
| `GetGuiPreview` | Empty | Current preview state, design size, fit rectangle, and transport generation |
| `PickGuiPreview` | Finite capture-pixel `X`, `Y`, positive `FrameNumber`, and positive `Generation` | Scope-bound authoring `Object` ID and clipped physical `Bounds`, or null values |

The state contains `Enabled`, `Width`, `Height`, `X`, `Y`,
`DisplayWidth`, `DisplayHeight`, and `Generation`. Omitting the design
size uses the live capture dimensions. A fixed design runs the runtime GUI
layout at that exact size and centers an aspect-preserving fit inside the
captured frame. The 2D batch transform preserves the authored order and clips
it to the fit. Both the mailbox and compatibility capture report frame
generation. An active mailbox supplies preview pixels while presentation
is running.

Enable, disable, and preset changes discard previous GUI pick snapshots and
request the next frame. They preserve an active transport generation. The
host retains up to eight recent captured layouts and validates the selected
identity against the current authoring world. An expired frame or generation
returns `StaleFrame`. The ordinary viewport pick is reserved for scene
selection while the preview is inactive.

The edit preview consumes direct `ScreenGui` roots in authored
`StarterGui` through the runtime GUI pipeline in read-only mode. It owns no
script VM, simulation, network session, focus, pointer dispatch, or journal
cursor. Layout values stay in the preview projection and authored edits reach
it through existing observation. Shared project image and material resources
use the canonical asset stream. Preview-owned texture identities are retired
on disable or document replacement. Play uses its independent runtime
projection and suspends edit preview until the session ends.

## Local Play persistence capability, version 1

A supporting host advertises `PlayPersistence` in
`Handshake.Result.Capabilities` and returns `PlayPersistenceVersion: 1`.
`PlayPersistentStorage` is a boolean indicating durable local provider support
in the build. The token-bound owner must have `EditorCommands` and
`ReadDataModel` for each command.

`StartPlaySession.Params` accepts the optional field `PersistenceMode`,
with the closed values `Disabled`, `Disposable`, or `Persistent`. An omitted
mode defaults to `Disabled`. The start result echoes the accepted mode.
Unknown fields and modes return `MalformedRequest`. If the requested local
provider is unavailable at launch, the host returns
`PlayPersistenceUnavailable` and no session starts. A provider loss after
launch is reported through the runtime persistence operation status.

`InspectPlayPersistenceRecord.Params` has exactly `Kind`, `Store`, and
`Key`. Kind is `KeyValue` or `Document`. Store and key follow the provider's
validated UTF-8 bounds of 96 and 256 bytes. The response contains `Status`
and, on success, `Record` with a canonical nonzero unsigned decimal string
`Revision` and either `Document` (structured JSON) or `ByteCount` and
`BytesBase64` (native bytes). The local maximum value is 64 KiB.

`ResetPlayPersistenceRecord.Params` has the same identity fields and the
required inspected `Revision`. It returns the provider's conditional delete
`Status`. A newer revision returns `Conflict`. A missing profile yields
`Unavailable`. Both commands require a loaded project, return
`PlayPersistenceBusy` during Play or Animation Preview, and have a
150-millisecond provider deadline. They do not create a database, accept
storage locators, or advance the authoring revision or transaction history.

## Local Play script failure locations, version 1

Local `Handshake` advertises `PlayScriptFailureLocation` with
`PlayScriptFailureLocationVersion` 1. Set `IncludeScriptFailureLocations`
to true in `StartPlaySession` to request source locations. Authoring binding
and source version capture is limited to 4,096 persistent Script resources.
A snapshot exceeding the bound still launches with ordinary diagnostics.

An eligible Error row from Start, Poll or Stop has additive `Source` fields
`Binding` (the existing version-1 Script binding), `Scope`, `Object`,
`LaunchAuthoritativeRevision`, `SourceVersion`, and one-based `Line`.
The enclosing result supplies the exact `PlaySessionId`. The runtime
reports a line only when Luau's failing frame is the exact root closure
loaded for a launch-cloned Script whose source version remains unchanged.
Print output, runtime-created Scripts, nested closure failures and later
scheduled resumes retain ordinary diagnostic rows. Names and exception
strings are display text.

For navigation, call `ResolveScriptBinding` with the captured `Binding`
and the three fence fields `ExpectedScope`, `ExpectedObject`, and
`ExpectedSourceVersion`. An expired scope returns `StaleProject`. A replaced
live object returns `StaleObject`, including a restored resource binding. A changed source
returns `SourceVersionConflict`. A consumer still validates the resolved
authoritative source version after opening the document and before moving
the caret. The ordinary binding protocol and authoring permissions apply.

## Local root Script debugger, version 1

Local `Handshake` advertises `PlayRootDebug` with `PlayRootDebugVersion` 1.
Pass `DebugRoot` with `Object` and `SourceVersion` to `StartPlaySession`
for an enabled, persistent top-level Script owned by the current project.
This launch mode uses the local offline runtime with audio and persistence
disabled. Normal Play uses its existing configuration.

`StartPlaySession`, `GetPlayRootDebugState`, and `ResumePlayRootDebug`
return `DebugPause`, either null or a value with `Serial`, `CanResume`,
and the authored source location shape above. A read supplies the owned
`PlaySessionId`. A resume also supplies the exact `PauseSerial` and
`Action` of `NextLine` or `Continue`. An expired session ID returns
`StalePlaySession`. A stale pause serial or spent execution budget returns
`DebugPauseUnavailable`. The existing Stop command retires all ownership
for a paused runtime. An enabled Script with no executable entry continues
with a diagnostic and no pause.

## Streaming diagnostics extension, version 1

`Handshake.Result.Capabilities` contains `StreamingDiagnostics` and
`Handshake.Result.StreamingDiagnosticsVersion` is `1` on a supporting host.
This is an optional protocol-1 extension. Clients must check both before using
it. The launch `SessionToken` still applies to every call. The method further
requires `ReadDataModel`; configuration also requires `EditorCommands`. Neither
method accepts an object, content key, focus, provider, priority, acquisition
command or project mutation. There is no Studio-side implementation in this
repository.

`ConfigureStreamingDiagnostics.Params` has exactly `PlaySessionId` and
`Enabled`. `PlaySessionId` is the canonical decimal string issued by
`StartPlaySession`; it must name the currently active owned session. `Enabled`
is required boolean. The call opts a fixed native timing ring in or out and
returns the same bounded snapshot envelope as a read. Collection is disabled
by default; disabling drops its history. This operation does not edit the
authoritative document or journal. It and `GetStreamingDiagnostics` are exempt
from the ordinary legacy transaction-expiry check, so observation cannot
commit an unrelated expired authoring group.

`GetStreamingDiagnostics.Params` requires that exact `PlaySessionId` and accepts
only optional unsigned `StartIndex` (default `0`, maximum `65,536`),
`MaximumUnits` (default `64`, maximum `128`) and `MaximumTimingSamples`
(default `32`, maximum `128`). Zero is valid for either count. `StartIndex`
denotes a manifest index, not an offset into a materialized result. Returned
`Policy.Units` are ordered by manifest index, include only current demand
records at or after it, and contain at most `MaximumUnits` rows. `NextIndex`
is the next index or null; use it for the next page. `Policy.TimingSamples` is a
chronological tail of at most `MaximumTimingSamples` samples from a fixed
128-sample ring. A read never advances policy evaluation or simulation.

Both successes return `Result.PlaySessionId` and `Result.Diagnostics`. The
diagnostic object has `Version: 1`, `Enabled`, `Status`, `SimulationTick`,
`ContentConfigured`, `ManifestAvailable`, `LastContentStepNanoseconds`,
`Policy`, and `Content`. Status is one of `Disabled`, `NotConfigured`,
`AwaitingManifest`, `Preparing`, `Active`, `PreparationFailed`, or `Stopped`.
When disabled, the projection carries no policy rows or timing history. A Play
session without an on-demand server policy can report `NotConfigured`; the
extension does not create a streaming provider or policy.

An Editor Play response may additionally carry `Execution` while collection
is enabled. It contains `Accounting: "EditorPlayInclusiveWallTimeV1"`,
`Samples` (0–60) and `Phases`. The phase keys are `EngineStep`,
`PreSimulation`, `Physics`, `Animation` and `RenderPublication`. Each
has unsigned `TotalNanoseconds` and `MaximumNanoseconds` across the latest
sampled Play steps. Measurements reuse the Engine's existing scoped work
timers. Inclusive phases may overlap. These elapsed CPU-side wall times
exclude request serialization, frame-mailbox capture and GPU presentation.
An absent phase in a sampled step contributes zero. Collection starts empty,
and disabling it discards the window. Reads preserve execution and capture
state. A client can use the existing streaming results when an older
version-1 Engine omits this field.

`Policy` includes `Enabled`, `Stopped`, `Tick`, `Revision`, `ManifestUnits`,
`Focuses`, `PendingFocuses`, `UnhealthyFocuses`, `Candidates`, `DemandRecords`,
`FocusContributionRecords`, `DesiredUnits`, `GraceExpiryRecords`, `OwnedRequests`, `PendingDeltas`,
`Requests`, `Releases`, `RequestDeferrals`, `StaleDecisions`, `QueryFailures`,
`ServiceBindingFailures`, `BudgetLimitedTicks`, `MemoryAccounting`,
`TimingAccounting`, `PackageNamespace`, `BoundsAccounting`, the three
logical-byte fields, `Limits`, `Units`, `NextIndex`, and `TimingSamples`.
`MemoryAccounting` is `LogicalPayloadV1`; `PolicyStateLogicalBytes`,
`ReferencedManifestEntryBytes`, and `IndexMembershipPayloadBytes` omit
allocator, container-node, map-cell and separately allocated string overhead.
`FocusContributionRecords` counts attached committed focus contributions
through the bounded focus maps; the logical policy estimate includes their
demand-map and ranked-focus-set pair payloads. `TimingAccounting` is
`CorePhasesExcludeObservation`. `PackageNamespace` has nullable `ProjectId`
and unsigned `PackageVersion`; it is empty when there is no observed policy.
`BoundsAccounting` is `ManifestCoarseBoundsV1`, identifying the existing
immutable manifest representation rather than granting producer trust.
`Limits` contains `Focuses`, `CandidatesPerFocus`, `QueryPagesPerTick`,
`QueryCellsPerTick`, `MembershipVisitsPerTick`, `DemandDeltasPerTick`,
`CandidateRevalidationsPerTick`, and `RequestEligibilityVisitsPerTick`.

Each unit row contains `ManifestIndex`, `Key`, `Class` (`Critical`, `Gameplay`,
`Predictive`, `Presentation`, or `Speculative`), nullable `DeadlineTick`,
`Revision`, `DistanceSquared`, `CostBytes`, `Desired`, `PolicyRequestOwned`,
`InGrace`, nullable `AvailabilityState`, nullable `GraceUntilTick`, and
`PendingRelease`. Additive version-1 fields are nullable canonical hex
`ContentDigest`, `PackageSpaceKey`, and nullable `CoarseBounds` with finite
three-component `Minimum` and `Maximum` arrays. They copy exactly the unit's
manifest entry, share the existing 128-unit page limit and remain present only
for returned demand rows; they do not enumerate all package geometry or expose
provider paths. Availability states are the existing 3L states from
`Unavailable` through `Failed`; a policy-owned request does not imply a
resident unit or a peer Known state. Timing rows contain `Tick`,
`EvaluationNanoseconds`, `ReconciliationNanoseconds`, `MembershipVisits`,
`Requests`, `Releases`, and `BudgetFlags`. Set budget bits identify cells (1),
memberships (2), focus pages (4), demand deltas (16), and request eligibility
visits (32). Bit 8 is defined for candidate revalidation but this implementation
does not emit it. The phase durations end before observer aggregation and JSON
encoding.

`Content` has `Stopped`, `Requests`, `Acquisitions`, `Admissions`, `Evictions`, `Failures`,
`Cancellations`, `CacheHits`, `CompletionCapacityDeferrals`,
`AdmissionDeferrals`, `DecodedCapacityDeferrals`, `ReservedCompletionBytes`,
`CachedPayloadBytes`, `DecodedDocumentBytes`, and `RetainedRecords`. Its
`Timing` fields are `AcceptedToQueued`, `QueuedToProviderStart`,
`Provider`, `Verification`, `WorkerPreparation`, `PreparationToCommit`,
`Commit`, `EndToEnd`, and `Step`, each with `Samples`, `TotalMicroseconds`,
and `MaximumMicroseconds`. Provider duration includes the provider boundary;
these values do not include a remote client's materialization or presentation.
When `Content.Stopped` is true, Engine immediately reports `Status: "Stopped"`
and omits stale policy rows, even before its next simulation step.

Unknown fields, negative/nonintegral/oversized counts, a missing or invalid
`Enabled`, and the ordinary malformed envelope return `MalformedRequest`.
Wrong launch token or missing capability returns `Unauthorized`. An absent,
stopped or mismatched Play session returns `StalePlaySession`. The usual 1 MiB
request and 8 MiB response limits still apply. The response carries only
bounded value data; it exposes no provider credentials or raw engine pointer.

## Prepared native property batches, capability version 1

Property discovery also includes additive `Tweenable` and `TweenGroup` fields
in canonical Definitions and the inherited Classes adapter. Eligibility derives
from the frozen native declaration plus effective read/write access; the group
identifies mutually exclusive property aliases for script completion/hover.
These fields do not authorize writes or imply a visual tween editor. Existing
protocol/schema versions remain unchanged, and older clients may ignore them.

`Handshake.Result.Capabilities` includes `SetPropertyBatch`, and
`Handshake.Result.PropertyBatchVersion` is `1`. This version jointly covers the
method and the additive `AtomicBatchWritable` property metadata in both
`GetSchema.Result.Definitions[].Properties[]` and the inherited `Classes` adapter.
Protocol version 1 and property-batch version 1 remain unchanged. Schema
discovery version 7 adds sparse concrete-class default metadata; see the
[concrete-default contract](ConcreteClassPropertyDefaults.md). Clients
must check the capability and version before offering batch editing, then echo
`PropertyBatchVersion: 1` on each batch; no mutable handshake negotiation state
is needed. Old clients can ignore the additional capability and fields and keep
using existing single-property methods. Unknown batch versions fail closed.

The flag is derived from the coordinator's exact generated prepared-store
eligibility plus effective Studio read/write permissions and mutation capability.
It is discovery guidance, never authority or a promise that a particular value
will validate. Clients must not infer support from datatype. Ordinary generated
scalar, string, vector, color, UDim/UDim2, CFrame and native enum backing stores
can qualify. Handwritten/override setters, references, Source, custom/extension
maps, Attributes, Tags and hierarchy do not qualify. A custom class can still
inherit a supported native property such as `Instance.Name`.

The envelope remains the standard envelope above. `Params` has exactly:

```json
{
  "PropertyBatchVersion": 1,
  "Scope": { "Slot": 1, "Generation": 3 },
  "ExpectedRevision": 42,
  "Writes": [
    {
      "Object": { "Slot": 10, "Generation": 3 },
      "DeclaringClassSchemaId": "0123456789abcdef0123456789abcdef",
      "DeclaringDefinitionVersion": 1,
      "Property": "Name",
      "Value": { "Type": "String", "Value": "Renamed" }
    }
  ]
}
```

IDs in this example are illustrative. Take `Scope` from the current
`GetSnapshot.Result.Snapshot.Cursor.Scope`, object IDs from that snapshot, and
declaring schema ID/version from current discovery (following the class base
chain for inherited properties). Schema IDs are canonical 32-digit hexadecimal;
object slot/generation and positive definition versions fit uint32. Revision is
a required positive uint64, separate from cursor sequence and transaction ID.
No object names or hierarchy paths resolve identities. The launch token is
checked first; the scope is only an equality precondition against the host's
current DataModel. Thus even a delayed request with a coincidentally matching
reset revision cannot reach a replacement project. Full object generations,
declaring schema/version, active frozen registry and final revision are rechecked
by Engine. Request data cannot supply authority.

Admission requires `MutateDataModel`, an open project and established snapshot
cursor, effective reflected access, stopped Play, and no open ordinary authoring
group. `TransactionId` is not accepted. A batch does not expire or implicitly
commit an existing ordinary group, including on rejection. Other commands retain
their existing timeout/group behavior, and `SetTransform` is unchanged.

Bounds are 1–256 writes, 1 MiB for the entire encoded request before parsing,
256 UTF-8 bytes per property/identifier, and 64 KiB per string value. Existing
stricter RequestId (128 bytes) and method (64 bytes) limits, JSON depth/node,
UTF-8, NUL and finite-value validation also apply. The bounded
array count is checked before per-write reservation; IDs and versions are checked
before narrowing. The coordinator retains its conservative request accounting,
4 MiB aggregate old/new values, 2 MiB journal payload, 8 MiB history action, and
256 direct notifications/records. Its conservative estimate can reject an
envelope that fits the transport byte limit. See the
[resource accounting and proof](./PreparedPropertyCommitValidation.md).
Nothing silently splits or chunks a request. Every repeated object/property pair
is rejected, including identical assignments and conflicting schema identities.

Whole-batch success uses the ordinary `Ok: true` / `Result` envelope:

```json
{
  "StartingRevision": 42,
  "ResultingRevision": 43,
  "ChangedWriteCount": 1,
  "TransactionId": "123",
  "NotificationFailures": 0
}
```

`TransactionId` follows the existing canonical decimal-string convention. A
complete no-op returns equal revisions, zero changed writes and `null` transaction
ID; it creates no history or journal state. Mixed batches omit no-op writes from
the committed action. A nonempty changed set installs all values, one Engine
history action, normal property journal records and exactly one revision
advancement together. Prepared history Undo/Redo uses the same coordinator and
advances one revision per successful replay. Existing ordinary history semantics
are unchanged. Polling/replication consumes the normal journal; there is no
parallel publication or EditorHost-owned history. Reconcile through `PollChanges`
and authoritative project state, as for existing mutations.

The success response storage and escaping, and parsed request cleanup, are
completed before invoking the coordinator. After success, fixed numeric slots
are filled without allocation. Post-commit observer failures are counted in
`NotificationFailures` and remain success; they cannot undo a committed action
or be reported as a failed batch. Observers see the complete installed state and
may initiate later actions. `ResultingRevision` identifies this action's revision,
not any subsequent observer action. A lost transport response remains an unknown
delivery outcome: refresh authoritative state rather than blindly retrying.

Failures use `Ok: false` / `Error` with no per-write success array:

| Code | Meaning |
| --- | --- |
| `MalformedRequest` | Invalid envelope, count shape/empty array, malformed ID/version, unknown fields, or existing framing/JSON/string limits. An envelope over 1 MiB is rejected before parsing, with null RequestId and the existing byte-length diagnostic. |
| `UnsupportedCapabilityVersion` | Batch version is missing from the supported version set. A missing required field itself is malformed. |
| `Unauthorized` | Rejected launch token, missing authoring capability, or denied effective property access. |
| `ProjectRequired` / `SnapshotRequired` | No current project or no established snapshot cursor. |
| `StaleProject` | Scope identifies another project instance, even if revisions match. |
| `Conflict` | Expected authoritative revision differs. |
| `StaleObject` | Object is missing, destroyed, stale generation, or outside the current project. |
| `StaleSchema` | Unknown property or incompatible declaring schema/version. |
| `ReadOnly` | Property has no writer or its write permission is Never. |
| `UnsupportedProperty` | Reflected property lacks prepared-safe support. |
| `ValidationFailed` | Invalid WireValue or Engine type/range/enum/native-value rejection. |
| `DuplicateWrite` | Repeated object/property identity, even with equal values. |
| `ResourceLimit` | More than 256 writes or a coordinator preparation/resource budget failure. |
| `TransactionOpen` / `PlaySessionActive` | Authoring state does not admit a batch. |
| `RevisionExhausted` | Revision cannot advance. |
| `WrongExecutionDomain` / `Rejected` / `InternalError` | Engine admission or preparation failed. |

An authoritative batch failure contributes zero live writes, revision changes,
journal records or history actions. The adapter validates only transport,
identity, discovery eligibility and effective access; deep property preparation,
no-op normalization, atomic installation and replay remain exclusively in
`PreparedPropertyCommit`. General JSON allocator exhaustion before that primitive
retains the existing process-failure limitation documented as KI-008; it does
not imply partial batch installation.

This is Engine API exposure only. Studio multi-object Properties UX is a separate
task gated on the [final-source qualification receipt](./PreparedPropertyCommitValidation.md#editorhost-exposure-qualification).

## Asset-local geometry inspection, version 1

The existing `GetAssetCatalog` response retains `CatalogVersion: 2` and its
existing session token, `ReadDataModel` capability and catalog/resource limits.
Mesh and Collision records add `Metadata.GeometryInspectionVersion: 1` and
`LocalBounds`, containing `Space: AssetLocal`, three-component `Minimum` and
`Maximum` arrays, and `Coverage`. Coverage is `DeclaredMesh`,
`DeclaredBindPose` for skinned Meshes, or `DeclaredCollision`. These are stored
canonical asset declarations. They are not a package-space aggregate, animation
envelope, geometry-validation verdict or native readiness proof.

Mesh metadata additionally contains nullable `CollisionAssetId`, the declared
explicit dependency. The referenced Collision catalog row supplies its own
`ContentId` and `ContentRevision`; callers must not substitute the Mesh revision
for the Collision revision. Collision metadata includes
`Representation: StaticTriangles`, `VertexCount` and `IndexCount`. No vertices,
triangles, mutable asset pointers or native shape handles are returned. The
extension adds only fixed-size geometry values to each existing bounded record
and performs no resolver, filesystem or physics operation. All geometry
compilation/import commands and their existing capabilities remain unchanged.

## Advanced material catalog metadata

Handshake capability `AdvancedMaterialMetadata` advertises optional boolean
`GetAssetCatalog.Params.IncludeAdvancedMaterials`, default false. A true
request keeps `CatalogVersion: 2` and adds one `Metadata.AdvancedMaterial`
object to Material records with advanced inputs. Its fields are
`EmissiveFactor` (three linear unit RGB numbers), `EmissiveTexture` and
`OcclusionTexture` (Image AssetId strings or null), `OcclusionStrength`
(unit number), `NormalScale` (number in `[-64,64]`), and `TextureSamplers`
(object containing only nondefault slots).

Sampler slot keys are `BaseColor`, `Normal`, `MetallicRoughness`, `Emissive`,
and `Occlusion`. Each supplied slot contains `MinFilter` (`Default`,
`Nearest`, `Linear`, `NearestMipmapNearest`, `LinearMipmapNearest`,
`NearestMipmapLinear`, or `LinearMipmapLinear`), `MagFilter` (`Default`,
`Nearest` or `Linear`), `WrapU` and `WrapV` (`Repeat`, `MirroredRepeat`
or `ClampToEdge`). Omitted slots use the default filter and repeat wrapping.
The read uses existing session, capability, and response-size checks. The
standard catalog and asset mutation responses retain their existing metadata
shape. The image references refer to existing catalog dependencies.

## Licensing and repository contract

- Gargantuan and EditorHost remain public MPL-2.0 code.
- The protocol is public and may be implemented by independent tools.
- Gargantuan Studio lives in a private, separately licensed repository.
- The removed `gargantuan/studio/**` history remains MPL-covered legacy material
  and is prohibited source material for the new implementation.
- The private repository consumes a Gargantuan executable/release through this
  protocol; it does not duplicate engine implementation.

## Next interface increment

The bounded shared-memory viewport transport is implemented in
[EditorViewport.md](./EditorViewport.md). Authoritative scalar/structural/source
mutation, persistence, transactions, and Undo/Redo are implemented. Script
authoring uses the current project Instance format (v5) and a journaled SourceVersion invalidation
without exposing Source through ordinary snapshots or gameplay replication.
Minimal isolated Play/Stop is implemented in [PlaySession.md](./PlaySession.md).
The optional [Play input inspection contract](./PlayInputInspection.md) exposes
bounded latest-state diagnostics, separately scoped from authoring identity.
The next creator-loop increment may build a first playable vertical slice on that
boundary; project revision remains separate from play identity, transaction identity,
source version, and journal sequence.

## Private Node-backed Play persistence

Build with GARGANTUAN_WITH_NODE_PERSISTENCE and
GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT enabled against the opted-in Node
development protocol. The private build cannot enable external distribution.
The normal creator build uses its existing local storage modes.

A trusted owner launches an exact numeric loopback TLS Node service and one
disposable PostgreSQL tenant before starting EditorHost. It supplies
GARGANTUAN_STUDIO_NODE_DEVELOPMENT_PROFILE with an absolute local path to a
version 1 JSON profile outside the authored project. The required fields are
Version, ProjectId, ProjectRoot, Endpoint, RootCertificateFile,
RootCertificateSha256, WorkloadTokenFile, TenantId, Database,
DatabaseGeneration and NodeInstance. The certificate SHA-256 pins the
unique TLS root prepared by the launcher. The credential and certificate
remain in private local files outside the project.

The local owner handshake advertises PlayNodeDevelopmentPersistence
with PlayNodeDevelopmentPersistenceVersion 1 and the allowed
PlayNodeDevelopmentProjectId. StartPlaySession may select
PersistenceMode NodeDevelopment only when the loaded project UUID and its
local root match that binding. The native provider acquires a fresh opaque
admission on the same certificate-pinned channel that will carry DataStore v1.
It includes that grant on each call. Studio or project data cannot supply
the endpoint, credentials or grant. An unavailable or mismatched binding
returns PlayNodeDevelopmentUnavailable without selecting another provider.
Team Create and debugger launch remain outside this private composition.

The Play runtime owns the provider and its credential. Stop releases the
matching Node grant after cancelling and retiring local persistence work.
Failure to reach a stopped service during release leaves the server's
bounded idle expiry in effect. A credential change or authority denial
retires old local admission. Project replacement requires Stop and a
matching fresh admission before a subsequent Play run can use Node.
