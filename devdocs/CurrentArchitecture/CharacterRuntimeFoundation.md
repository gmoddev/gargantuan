---
status: current
owner: runtime
last_verified: 2026-09-02
related_code:
  - assets/classes/Character.luau
  - assets/classes/KinematicCharacter.luau
  - assets/classes/Player.luau
  - assets/runtime/DefaultCharacterRuntime.luau
  - assets/runtime/DefaultLocomotion.luau
  - include/gargantuan/classes/Character.hpp
  - src/classes/Character.cpp
  - src/classes/KinematicCharacter.cpp
  - include/gargantuan/network/CharacterNetwork.hpp
  - src/services/Players.cpp
  - tests/PlayerRuntimeTests.cpp
related_adrs: []
---

# Character runtime foundation

## Decision and scope

`Character` is Gargantuan's canonical native semantic for a movable gameplay
entity. It is a schema-backed `Folder`, not a body-layout aggregate, controller
state machine, or player identity. `KinematicCharacter : Character` installs
the current capsule movement specialization. `Player.Character` points to the
base `Character`; an NPC or AI-owned Character does not need a `Player`.

There is deliberately no native `Humanoid`. Health, locomotion modes, body-part
assumptions, animation graphs, combat, climbing, ragdoll, and game-specific
states remain composition and Luau policy. Adding them to one native object
would couple unrelated games to an irreversible aggregate before those
contracts exist.

## Public/schema model

| Member | Contract | Why native |
| --- | --- | --- |
| `CFrame` | Saved, structurally replicated authored transform. Authored writes use the normal mutation and journal path; realtime simulation uses a transient native commit. | Physics, render, semantic, persistence, and realtime Character networking need one canonical state. |
| `Position` | Non-persisted alias of `CFrame.Position`. | Preserves a small ergonomic read/write seam without duplicating state. |
| `RootPart` | Optional saved, future-replicated descendant `BasePart`; synchronized to accepted Character transforms. | A generation-safe reference is required to publish accepted spatial state. |
| `Move(Translation, Velocity?)` | Luau request for bounded collision-authoritative movement; returns accepted position, translation, velocity, contact/floor data, and truncation flags. | Luau cannot safely mutate the physics backend or serialize a main-thread controller query. |

`Move` is the only public motion admission method. It requires
`MutateDataModel`, accepts only finite vectors, and fails if the Character has
no supported native movement specialization. The C++-only
`CharacterMotionRequest` adds source, local-space translation, and bounded yaw
for Animation Foundation 3A. The C++-only result distinguishes requested and
applied motion and records controller/physics time. Those types are an internal
authority seam, not a second transform API.

Foundation 3B adds C++-only `ApplyRuntimeTransform` and
`ApplyRuntimeControllerFacts` for server state and client correction. They
validate live finite state, synchronize RootPart/runtime observers, and emit no
committed authoring property change. They are not Luau methods and do not accept
client authority.

Native `Character` is responsible only for:

- generation/lifecycle validation;
- finite and per-step translation/yaw limits;
- dispatch to the installed `KinematicCharacter` capsule primitive;
- committing the accepted transform through one simulation path;
- synchronizing the optional RootPart and its physics/render listeners;
- keeping authored property edits distinct from transient Play simulation; and
- returning requested-versus-accepted motion for diagnostics and future
  intentional motion warping.

Accepted simulation movement does not construct an authoring ChangeJournal
record. It updates the runtime clone's authoritative transform, fires already
registered property listeners, marks RootPart transform dirtiness, and lets the
world synchronize its collider at the next safe point. Authored `CFrame` writes
retain normal persistence, history, and future-replication journaling. This
separation prevents Play movement from dirtying or revising the authoring
world and removes a per-Character per-frame heap payload.

## Engine-shipped Luau policy

The shipped Luau layer owns all replaceable default behavior:

- `DefaultCharacterRuntime.luau` assembles one `KinematicCharacter`, creates a
  non-colliding visual RootPart, handles the Player spawn signal, and owns
  teardown;
- `DefaultLocomotion.luau` maps semantic actions to camera-relative movement,
  integrates gravity, decides jump/ground/slope state, previews bounded steps in
  `Character:GetMotionWorld()`, and commits each segment through `Character:Move`.
  The preview resolves the spatial root's current effective world independently of
  the camera. A missing live world skips the preview;
- `DefaultActionMap.luau` names the default physical bindings; and
- `DefaultCamera.luau` follows `Player.Character` and owns orbit policy.

Offline step assist's ordinary path previews only the horizontal displacement
left after the initial accepted movement. Its candidate, including the downward segment's
slide, must fit the original horizontal tick budget and improve forward
progress before any step segments commit. If that path fails against an actual
unwalkable blocking face, a bounded fallback uses up to four further neutral
capsule previews to find higher support, validate the exact lift and validate
the unspent request from that lift's actual position. The lift must reach the
requested rise, and any horizontal lift projection enters the total tick budget.
The radius-sized support search never becomes committed horizontal travel;
walkable slope contacts cannot enter this fallback. Actual final movement still
supplies Grounded and floor facts, including brief unsupported ledge intervals.
It adds no fixed forward inset and
does not step during a newly requested grounded jump. This corrects repeated
uphill contacts accelerating actual travel independently of reported velocity.
The 30/60/120Hz native slope regression measures each accepted displacement;
existing low-obstacle, flat speed and jump tests remain applicable. The exact
one-metre ledge regression and policy-only evidence are retained in
`devdocs/Validation/WorldScalability/LocomotionLowStep.md`. Network
command policy does not run this offline step-assist route.

Network roles preserve the same ownership split. `DefaultCharacterAssembly`
is the headless-safe server assembler, `DefaultNetworkLocomotion` is the shared
client/server command-to-motion policy, and the small client/server runtime
modules attach them through `CharacterControlService`. The client device map
produces semantic intent; the server consumes already-authorized intent. See
`CharacterNetworkingFoundation3D.md` for the production session ordering and
replacement contract.

Walk speed, gravity integration, jump speed, walkable-floor threshold, step
height, air-jump policy, camera behavior, and future clip selection are not
native Character state. A game can set `Players.DefaultControllerEnabled =
false` before Engine startup and install an ordinary project Script. The player
runtime test does exactly that, assembles a Character, calls `Character:Move`,
and proves no native default movement continues underneath it.

The shipped offline controller uses the `Run` semantic action, bound to Left
Shift when the project has no binding of its own. It reads optional Character
attributes `WalkSpeed`, `RunSpeed`, and `JumpSpeed`, with defaults 16, 24,
and 50. The values must be numbers between 0 and 100. Network play keeps the
usual walk and jump without extra per-command attribute reads. Projects set
the saved Players attribute `DefaultMovementTuning` before startup to
enable tuning on that path. The server's Character `Sprinting` attribute
selects the run speed.

To play project-authored locomotion clips, set the saved Players attribute
`DefaultCharacterAnimations` to true. A stock or custom Character with a
skinned MeshPart RootPart and a direct Animator can use its Animator
attributes `IdleAnimation`, `MoveAnimation`, `JumpAnimation`, and
`FallAnimation` as clip references. Client Luau selects a track from grounded
status and velocity. This presentation makes no root-motion request or
authoritative action. Missing clips fall back to the available idle track
or leave the rig at rest. Games can install their own animation controller.

## Bootstrap order and replacement

Gargantuan's literal `.gargantuan/prerun.luau` phase is schema-only. It runs
before DataModel construction with `DefineSchema` authority and therefore
cannot create Players, Characters, runtime modules, or signal connections.
Character's native schema is registered during native schema bootstrap.

After an offline runtime DataModel exists, Engine initializes `LocalPlayer`,
mounts the bounded engine-shipped modules, and executes `DefaultPlayerRuntime`
as the engine bootstrap before the ordinary project Script queue. A network
server creates Players only after GSES acceptance and runs the server runtime;
a network client starts project scripts only after the structural baseline and
trusted exact `LocalPlayer` association. This is the
runtime-module equivalent of character pre-run, while preserving the security
boundary of the true schema PreRun. It initializes once; the unarchivable
`PlayerRuntimeModules` subtree and all connections are destroyed before VM and
world teardown. Ten Play/Stop cycles and a pre-existing project Script verify
ordering, no duplicated bindings, and cleanup.

Replacement mechanisms are intentionally simple:

- `DefaultControllerEnabled = false` disables assembly and locomotion;
- `DefaultCameraEnabled = false` disables the shipped camera independently;
- `CharacterAutoLoads = false` retains the spawn contract but suppresses the
  automatic first load; and
- project Luau may use `CharacterSpawnRequested`, set `Player.Character`, or
  manage NPC Characters without native engine changes.

## Authority, collision, gravity, and lifecycle

Each Character has exactly one transform owner: Character admission. Animator
submits a root-motion request; default or custom Luau submits a `Move` request;
neither writes the MeshPart world transform as an alternative authority. The
current specialization calls the existing bounded multi-plane kinematic
capsule solver. Collision may fully accept, clip, block, or slide a request.
Rejected displacement is discarded for that interval and is never accumulated
as hidden debt.

Root-motion translation includes its authored vertical component. Gravity is
not implicitly added by Animator; the default locomotion module continues to
integrate gravity and supplies the current velocity. Foundation 3A supports
world-up yaw only. The capsule is rotationally symmetric, so yaw cannot rotate
an oriented collider through geometry. Arbitrary root pitch/roll remains in
the visual residual pose.

`Player` replacement and destruction operate on `Character`, not
`KinematicCharacter`. Character destruction clears `Player.Character` if one
exists; NPC destruction needs no Player coordination. RootPart must be a live
Character descendant. ObjectId plus generation/liveness checks reject stale
animation work, and teardown invalidates tracks and connections before their
VM or DataModel disappears.

## Persistence, packaging, headless, and realtime networking

Characters are ordinary schema Instances. Their authored hierarchy, CFrame,
RootPart reference, Mesh assets, Animator, and project scripts pass through the
existing save, clone, and package systems; there is no Character asset type.
Engine-shipped modules are staged in `runtime/` and included in the package
closure. They are resolved relative to the executable, so relocated packages
do not depend on the source tree.

Headless/server execution owns the same Character admission path and requires
no renderer. `AuthoritativeCharacterNetwork` now publishes accepted Character
state plus animation AssetId/content revision, action identity/start tick,
control epoch, and acknowledged input. `PredictedCharacterNetwork` restores
that state and replays at most 64 still-pending semantic inputs. Client messages
contain no CFrame, velocity, or root-motion delta. See
`CharacterNetworkingFoundation.md` for protocol, delivery, bounds, and evidence.
The same boundary can later hand accepted motion to region/portal transfer
without teaching Animator about global topology.

## Bounds and explicit deferrals

One request is limited to 16 metres of translation and 90 degrees of yaw.
Motion, velocity, transforms, capsule dimensions, sampled keys, and results
must be finite. Physics contact iteration and planes retain their existing
bounds. Root-motion request storage is capped by the 4,096-Animator runtime
bound and reused after warmup.

Foundations 3A-3D do not add Humanoid, health, a native locomotion graph, IK,
retargeting, motion warping, ragdoll, climbing/vaulting/combat systems,
distributed physics ownership, remote presentation interpolation, portal
transfer, a Character editor, or an animation graph/timeline UI. Humanoid is a
permanent architectural exclusion, not a milestone deferral; `Character` plus
narrow native primitives and replaceable Luau composition is the supported
direction.
