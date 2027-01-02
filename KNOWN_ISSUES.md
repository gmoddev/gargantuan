# Known issues

## Large worlds / positions near a distant reference

**Partially mitigated in an opt-in native profile.** A compact character at
100 km can accept a 1 mm move without changing position. An absolute float32
mining ray can select an adjacent cell. At 10,000 km the translated Ember
Basin control accepted every tool call and still saved the wrong edit set.

Use the [coordinate profile](devdocs/CurrentArchitecture/WorldCoordinates.md)
only for qualified local interactions. Its reference stays fixed for each
live DataModel. A camera or solver query can select a different observation
window without moving a body. The general renderer, controller, networking
and scene writers do not follow rolling gameplay windows. An authored scene
is not a checkpoint of the running physics solver. Old clients and ordinary
project readers cannot load a precision session or scene. Keep the original
compact project and executable together while testing.

## Ember Basin / coverage and admission during traversal

**Open.** The sample admits one sector per measured step. A four-metre
margin lets the streaming anchor trail the camera. A completed ring around
that anchor can omit an outer sector in the camera's window. Check current
sector readiness, camera coverage and rendered attachments independently.
Sector replacement can also exceed the frame budget. Replacing a client
still interrupts the other views. See the [original measurements](samples/EmberBasin/Validation.md)
and [counter definitions](samples/EmberBasin/README.md).

## Replication / cost of validating small increments

**Partially mitigated.** Selected Attribute-only increments can reuse a
validated snapshot. A rename or mixed edit can still require native
construction of the entire projected graph. Payload size alone is a poor
estimate of receiver cost. Keep the [eligibility and rollback rules](devdocs/CurrentArchitecture/BasicClientReplication.md)
and `TestReplicaAttributePreflight` together when extending this path.

## GUI / deferred roots under sustained invalidation

**Corrected.** Continuous invalidation could starve later GUI roots.
Deferred work resumes across passes while paint order stays fixed.
See [the layout contract](devdocs/CurrentArchitecture/GuiFoundation1.md)
and `TestDeferredLayoutProgress` in [the GUI tests](tests/GuiFoundationTests.cpp).

## Terrain / inconsistent source length in ordered delivery

**Corrected.** A retained leaf must match its declared extent before the
session can expose a slice. An inconsistent leaf yields no fragment.
Earlier complete ranges remain available. [Game session tests](tests/GameSessionTests.cpp)
cover both shorter and longer sources.

## EditorHost Play could omit the default interaction prompt

**Corrected for configured launches.** Play deferred rendering to the
viewport, so a displayed game could inherit headless interaction settings.
Keyboard collection worked while clicks and touches had no prompt to hit.
Play now records whether the viewport was configured at launch and keeps
that choice across application world changes. An unconfigured launch keeps the
headless UI policy. Restart Play to adopt a later viewport configuration.
The [lifecycle test](tests/StandaloneLifecycleStudio.py) checks the policy
and the actual GUI in both cases. [Interaction](devdocs/CurrentArchitecture/InteractionFoundation1.md)
describes the launch boundary. Play and Player still have distinct clocks.

## Direct SDR could omit nested viewport content

**Corrected in both SDL consumers.** Omitting scene resolve shortened the
pass list. Looking up the phase in the original list could skip the nested
viewports before GUI composition. Each active pass now carries its own
phase. The [viewport smoke test](tests/EditorViewportSmoke.cpp) checks
composition with resolve disabled as well as the normal configuration.
See the [pass order](devdocs/CurrentArchitecture/RenderingFoundation6PostProcessing.md).

## Offscreen terrain observer could fail on compact indices

**Corrected in the test fixture.** The [terrain LOD observer](tests/terrain/lod/TerrainLodOffscreen.cpp)
assumed every new mesh had a wide index vector and could abort before
validating the rendered terrain. It now checks for vertices and one valid
index payload, then counts bytes using the selected index width. Camera,
geometry, collision and residency checks are unchanged.

## Grid admission can exceed a frame budget

**Mitigated for automatic calibration.** In the [original re-entry trials](devdocs/Validation/GridCalibration.md#re-entry-and-interruptions),
17 of 24 automatic compact re-entries on the RX exceeded 16.67 ms.
All 24 controls using 32-cell pages met that deadline. The smaller pages
helped later edits but admitted 34 meshes at once. Automatic requests now
use a [shared admission allowance](devdocs/CurrentArchitecture/RendererBackendBoundary.md)
on first visibility. Large owners stay at 32 cells. Explicit 16-cell
requests can still incur the full cost. Even the 32-cell controls missed
8.33 ms at re-entry. In the [new automatic comparison](devdocs/Validation/GridCalibrationRelease.md),
all 96 automatic re-entries met 60 Hz and missed 120 Hz. The manual
controls still had long frames. There is no hard deadline guarantee.

## Late render repair could miss a later object change

**Corrected at the accumulator boundary.** With multiple consumers in one
world, a full repair can be captured before a different reader releases
a newer transform. Acknowledging that old repair previously allowed an
empty incremental result. The recovery boundary now includes the latest
discarded change. `TestDelayedRecoveryReceipt` covers local and global loss,
another world, a receipt exactly at the boundary and later UI work. The
interleaving is a direct accumulator test. Its frequency during ordinary
synchronous publication has not been established.

## Intermittent CPU delays while editing grids on the RX test PC

**Open.** Very long frames occurred with both the previous range uploader
and the shared staging path on the RX 7900 XT PC. In a 90 Hz mixed run,
a 91 ms frame spent 55 ms in publication and 30 ms handling meshes.
The GPU took 0.31 ms. The same brush, camera and copy pattern finished
in 5.87 ms in another round. All 12,288 focused follow-up slots met
their deadlines. The [matched traces](devdocs/Validation/GridSharedStaging.md#rx-recurrences-across-two-workloads)
show why the delay can affect many later frames. They do not establish
a driver, scheduler or allocation cause. Keep missed slots and interrupted
runs when testing any proposed remedy.

The [release controls](devdocs/Validation/GridCalibrationRelease.md)
still saw long CPU delays, including 18 slow mixed frames before any
observation in one RX process. Its 77.650 ms frame spent 40.159 ms
publishing and 29.680 ms on mesh handling. GPU execution measured
0.209 ms. Separately, the reference build had a 420.843 ms gap between
frames. These events have different timing signatures. Neither has
an established cause. Keep calibration and sharing opt-in.

## Grid shadows after admitting more pages

**Resolved locally in `a59080aa0`.** A grid can introduce shadow casters
without retiring an existing mesh or changing an ordinary scene object.
A cached directional or spot depth map could then omit the new geometry
until a later edit. A staged 16-panel test on both a GTX 1650 SUPER and an
RX 7900 XT retained a 27-pixel difference after mining and replacing
the same cells. Rebuilding the map restored the original image. The [grid shadow checks](devdocs/CurrentArchitecture/RenderingFoundation7Shadows.md#grid-shadow-reuse)
now cover changes to both the old and new caster lists and deformation
of a retained mesh. This issue is independent of the calibration settings.

## Grid Workshop viewport test could observe the wrong row while falling

**Resolved locally in the test at `6b5c44354`.** The Windows observer
remembered row 3 during spawn. The first landed hit damaged row 2, so
the test timed out waiting for wear on the wrong cell. Waiting for the
miner to land before acquiring the initial target passed three reopened
projects with the original assertions and deadline. The
[hardware qualification](devdocs/Validation/GridHardwareQualification.md#what-changed-on-screen)
separates this fixture error from delivery delay and frame-time spikes.

## Resolved on the local stabilization branch: edge cases 034, 127, 152, 153

The independent edge suite at `2adc8b5af` found numeric-looking Attribute
strings changing type, fraction-zero initial shape overlaps aborting casts, and
inward capsule velocity surviving floor or wall contact. The isolated branch
`fix/engine-edge-cases-034-127-152-153` corrects those four behaviors. Its
remote Linux Clang 19 run passed all 400 frozen cases, with 0 failures and 0
blocked cases. The original failing evidence remains unchanged. See the
[per-case stabilization evidence](devdocs/Validation/EngineEdgeCaseStabilization.md)
for the baseline, mechanism, tests, source scope, and qualification limits.

## Networking / Character state delay when a peer also receives bulk grid edits

**Partially mitigated locally at `c74fc14dc`. Accelerated service remains open.**
The [final local comparison](devdocs/Validation/RuntimeNetworkIntegration.md#motion-during-edits)
measured main after #42 against both refactors at `0a757c3d1`. Shared
60 Hz callback p99 fell 84.24 → 31.29 ms. Both peers saw all 24 edits.
The mover's slowest edit was 148.77 → 148.36 ms. An
[earlier integrated run](devdocs/Validation/RuntimeNetworkIntegration.md#ordinary-motion-and-shared-bulk-traffic)
had a worse maximum, 149 → 165 ms. With accelerated service the final
comparison gave 95.50 → 96.75 ms at shared p99. The mover saw 22 → 23
of 24 edits.

The [earlier networking comparison](devdocs/FutureArchitecture/NetworkingAndSecurity.md#shared-connection-grid-admission)
includes the separate mapped-controller correction from #42 in both
builds. Across eight Windows GNS loopback pairs at 60 Hz, sizing literal
fragments by service capacity reduced shared Character callback p99 from
83.67 to 33.34 ms. Both clients observed all 24 edits. The moving
client's median time to see an edit stayed near 134 ms. Median grid
framing increased by 708 bytes over the shared window and its drain.

During fast catch-up the sender retains 16 KiB fragments. Smaller
submissions can extend transfers across a change of authorized coverage.
A final fragment and a subsequent revocation can also arrive in the
same client poll. The receiver must discard a revoked view. At a 3 ms
sleep plus work, shared p99 remained 96.84 → 96.61 ms. Intermediate
edits can still be superseded before display even though the final
field converges. In two ordinary accelerated series the mover observed
49/54 → 42/54 edits. Separate traced and pre-drain series measured
36/48 → 41/48. The independent peer remained responsive. There is no
general workaround or evidence that this explains PixelGrid.

**Earlier evidence.**
[The mixed service fixture](tests/blockgrid/BlockGridSessionTests.cpp)
compares a moving client outside the bulk edit audience with the same
client receiving the edit. On `08c8c6a12` and the local Stage 2 branch,
server transport acceptance to that client's Character state callback
reached 22 test ticks with bulk fragments, versus at most three without.
Across 12 matched pairs, shared p99 was 95.90 → 96.05 ms. The workload
uses local pacing and a second client that polls every fourth tick.
These measurements do not identify the cause of a PixelGrid stall or
establish Internet latency.

[The adapter](src/network/GameNetworkingSocketsTransport.cpp) now avoids a
second payload copy and limits reads to available output slots on
`refactor/network-stage-two`. Those changes helped a quiet peer behind
a burst on a different connection. They did not remove the delay on the
connection receiving the bulk data. On `refactor/network-stage-three`, eight
paired runs traced 183 shared-connection states. The p99 from accepted
send to estimated native receive was 93.917 ms, compared with 6.925 ms
outside the bulk audience. In the ten slowest shared callbacks the sender
reported at least 21,643 pending reliable bytes. At most 5.09 ms elapsed
from estimated native receive through callback entry. The earlier interval
includes sender service and transfer time. Packet transit was not timed
separately.

Sharing identical grid manifests reduced server work in a separate
four-observer fixture. In the mixed simulation the moving player and
the slow receiver had no identical manifests to reuse. With GNS the
moving player's shared callback p99 was still 96.117 ms at the original
cadence and 83.765 ms in the 60 Hz test. No general workaround is established.

For closure, shorten the accelerated shared tail without increasing
edit starvation, delaying revocation or moving the backlog into a new
queue. Repeat the same paired tests, including verified bulk completion,
headroom, slow readers, ordered installation, controller movement,
hard caps and rejoin. KI-006 retains its own physical requirements.

## Networking / fresh possession inputs during poll catch-up

**Open, reproduced on main at `516bcad13` and locally at `0a757c3d1`.**
Moderate impact in the [controlled 40-client fixture](devdocs/Validation/RuntimeNetworkIntegration.md#controlled-input-burst).
After three missed server polls, 160 queued inputs can exceed the
[128-event session poll](src/network/GameSession.cpp). In four matched
GNS loopback pairs, 32 peers consumed a fresh input on return. The eight
remaining peers each exceeded the [per-tick input allowance](src/network/GameplayInput.cpp)
on the next poll. Both versions rate-limited eight inputs per burst.
The simulated transport delivered a different ordering and limited none.
Across four [unforced deadline runs](devdocs/Validation/RuntimeNetworkIntegration.md#serial-tail-on-the-retained-build)
per build, main limited zero and the candidate limited 16. The frequency
in independently paced games is unknown.

Keep polling regularly and distinguish fresh input from continued movement
in telemetry. [N3](devdocs/FutureArchitecture/Performance/Network.md#n3-protect-gameplay-service-under-mixed-traffic)
should measure time to the newest command under delayed service. Preserve
the per-peer attempt limit, sequencing, expiry and bounded poll work.
This case uses generic possession and is separate from Character delay
behind grid traffic and the mapped controller receipt fix in #42.

## Networking / reentrant replica application

**Corrected locally in `3540b09ce`, included in `98287bd32`, pending main.**
High impact, reproduced against `0c1e68602` in native callbacks. A synchronous
property observer could apply a second incremental at the same reliable
sequence. Both returned success for sequence 2 and the cursor reached 3.
After a later failed write, rollback lost the accepted inner Transparency
value (0.5 became 0). A second reproduction reset and reinstalled the
baseline inside the observer. The obsolete outer frame advanced the new
cursor from 2 to 3 without applying its value to the replacement. These
were isolated native reproductions. No production incident is established.

On affected builds, queue follow-up frames and resets until the current
application returns. [ReplicaApplier](src/network/ReplicaApplier.cpp)
now rejects a nested increment on the dispatching root and guards both
commit and recovery against receiver replacement. Post-commit observers
can still apply the next frame. [ReplicationTests](tests/ReplicationTests.cpp)
covers both failures, late rollback, retry and post-commit delivery. The
[networking qualification](devdocs/FutureArchitecture/NetworkingAndSecurity.md#networking-decoupling-qualification-record)
records the branch qualification. The
[integration test](devdocs/Validation/RuntimeNetworkIntegration.md#what-changed)
also covers a mixed attribute rollback and retry. The cost of
[full-world preflight](devdocs/Validation/RuntimeNetworkIntegration.md#replica-apply)
remains open.

## Networking / Remote possession under stream pressure

**Under review.** Above 16 eligible moving possessions, selecting the same
ordered prefix leaves some visible replicas frozen while each owner's
authority advances normally. The server now rotates a bounded subset of
the remote streams. It retains the owner, receiver cap, phase, structural
checks and epoch rules. This adds reliable control traffic and longer gaps
between updates on previously favoured bodies. A blocked connection can
still defer rotation. See [player runtime](devdocs/CurrentArchitecture/PlayerRuntime.md#network-possession-input-and-pose)
and the multi-client regression in `gargantuan_gameplay_possession_session`.

## Networking / Remote retirement and temporary loss of visibility

**Corrected locally in `00971886c`, included in `98287bd32`, pending main.**
High impact, reproduced on `d402e06b0`. Destroying a dynamically published Remote
could disconnect an otherwise healthy session. Both the Instance and the
session tried to unregister it. Reparenting could also break delivery or
leave a binding on a retained client Instance after a move to a private
service. Existing builds should keep a stable shared Remote and validate
the intended audience in gameplay code. This is separate from KI-006.

[GameSession](src/network/GameSession.cpp) and
[RemoteBase](src/classes/RemoteBase.cpp) now share one release path.
[RemoteManager](src/network/RemoteManager.cpp) retains a bounded publication
number across Unpublish so a returning Remote cannot reuse a stale lifetime.
The networking campaign verifies actual delivery, reparenting, destruction
with and without retained references, and private-service denial and re-entry.
Branch testing also caught lifetime mismatches on detached reattachment
and visibility changes during join. The same fix covers those cases, including
delayed client attachment. See [GameSessionTests](tests/GameSessionTests.cpp) and
[ReplicatedStorageSessionTests](tests/ReplicatedStorageSessionTests.cpp).

## Networking / cyclic removal during replica preparation

**Corrected locally in `e4ea1c95c`, included in `98287bd32`, pending main.**
Code inspection of `d402e06b0` found that a cyclic intermediate reparent followed
by removal could revisit descendants without a termination check before
snapshot validation. The server is the structural sender. No production
incident or measured exhaustion is claimed. [ReplicaTransaction](src/network/ReplicaTransaction.cpp)
rejects a repeated identity before live commit. The bounded
[layout regression](tests/ReplicationTests.cpp) verifies unchanged identity
and sequence followed by a valid retry.

## Multiplayer / movement stalls during BlockGrid edits

**Fixed for mapped controller coverage in `37ff62945`, merged through #42.** At
`d402e06b0`, a movement attempt before grid service could discard a valid
controller receipt after an unrelated edit. When cells really changed,
the host could wait several more ticks after installation before issuing
the motion challenge. Repeated edits could interrupt every recovery.

The host now checks the exact installed rectangle and can queue a motion
challenge behind an eligible replacement. Both receipts and the live
collision check remain mandatory. A missing collider, changed grant or
unconfirmed installation can still delay movement. The
[controller stream](tests/blockgrid/ControllerGridStream.inl) and
[session transfer](tests/SpatialSessionTransferTests.cpp) regressions
cover unrelated edits and recovery before the next change. Recovery
time on a wide-area network still depends on delivery and service.

## Runtime / nested frames and incomplete native shutdown

**Fixed in `d402e06b0` (#40), merged into main.** At
`3045aefcb`, calling [Engine::Step](src/Engine.cpp) from a native
`PreSimulation` listener ran a second frame inside the first. A host must
drive frames from its outer loop. Engine now ignores nested frame entry
and entry during an active task or Script scheduler turn. The same guard
also blocks early scheduler entry during a frame. Without it, a native
listener calling both standalone Step methods could run two deferrals
before draw despite a one-entry turn allowance.

Separately, a native listener stopping Engine during a gameplay property
write could inherit the caller's restricted context. Workspace retirement
then threw, leaving the VM retained after shutdown. On affected builds,
defer native shutdown until the callback returns. Engine now scopes native
authority to retiring its Workspace after script shutdown. Gameplay cannot
destroy that Workspace directly.

[Frame tests](tests/EngineFrameTests.cpp) cover both paths, caller context
restoration, VM release, phase order and recovery after a failed draw.

## Runtime / linked scripts missed startup activation

**Fixed in `d402e06b0` (#40), merged into main.** At `2a9903c11`,
a FileLink in the initial world could import a Script that never ran. The
[Engine](src/Engine.cpp) walked a snapshot before subscribing to additions.
Siblings created during that walk escaped both paths. On affected builds,
attach the link after Engine construction if the native host controls startup.

Engine now owns both subscriptions before synchronizing initial links.
[Regression tests](tests/RuntimeSchedulingTests.cpp) cover startup and late
attachment, nested sources, replacement, removal, failed import and server
eligibility after project reload. The [mount policy](devdocs/CurrentArchitecture/SourceMount.md)
and ordinary Script eligibility checks still apply.

## Physics / incomplete rigid Part listener registration

**Corrected in `54328f4f5`.** At `a6681c368`, an allocation failure
during `WorldRoot::TrackPart` could leave a tracked Part with an incomplete
listener set. A later admission could then skip registration. Growing the
connection vector after connecting a listener could also lose its handle.

[WorldRoot](src/classes/WorldRoot.cpp) now reserves the handles before
connecting, removes its own partial connections on failure and publishes
tracking only after registration succeeds. The
[allocation fault test](tests/Runtime6DirtyInsertFaultTests.cpp) injects
failures during both Part and MeshPart registration, checks an existing
subscriber and retries on the same object. The guarantee covers listener
registration. Parent changes and backend body creation have separate
failure handling.

## Physics / inactive listeners on reused Parts

**Corrected in `71857e50f` and `b027ce469`.** Moving the same Part repeatedly
appended native physics listeners to signals that might never fire.
Earlier entries were disconnected, but each retained its callback until
dispatch or destruction. Rebinding now removes those inactive physics
entries before adding the next set. A detached Part can retain the last
set until reattachment, dispatch or destruction. The
[observer tests](tests/PhysicsBackendTests.cpp) cover Part and MeshPart
moves, including a move during nested dispatch and unrelated subscribers.

Normal dispatch skips disconnected listeners. A native caller that copied
the callback before disconnection could still invoke it directly after
reattachment. On `02c6770f1`, the stale callback could mark the new
registration dirty and temporarily prevent a valid physics pose read.
Each callback now checks its own connection. The
[lifetime test](tests/Runtime6DirtyInsertFaultTests.cpp) exercises retained
callbacks across detach, a change of world, reattachment and shutdown.

## Runtime / receiver retirement during attribute delivery

**Corrected locally in `a0d1b49e6`, included in `98287bd32`, pending main.**
At `d402e06b0`, a listener could destroy its receiver during an attribute
change. Retirement cleared the attribute signal map, which could release
the last signal owner while dispatch was still using its callback snapshot.
On affected builds, native callers can keep the signal handle alive until
the write returns.

[Attribute delivery](src/classes/InstanceDynamicState.cpp) now holds the
selected signal until dispatch returns or unwinds. It creates no signal
on an unobserved write. [Instance tests](tests/InstanceTests.cpp) exercise
retirement, release of the last external handle, the rest of the snapshot
and final signal release. The
[combined qualification](devdocs/Validation/RuntimeNetworkIntegration.md#correctness-and-registration)
includes a guarded reproduction on main and the networking branch.

## EditorHost / inconsistent package completion

**Fixed on the command separation candidate, pending integration.**
[PackageBuilder](src/packaging/PackageBuilder.cpp) can announce the end of
its work before the caller stores the result. The original host exposed that
phase and read a separate completion flag. A poll could return
`Phase = Complete` while final diagnostics were still unavailable. On older
builds, poll until the `Complete` flag is true and check the result's `Ok`
and `Cancelled` fields.

The [package job](src/editor/EditorPackaging.cpp) now publishes completion
only after the worker stores the result. A poll reads one phase value.
[Host tests](tests/PackagingEditorHostTests.cpp) check that terminal fields
appear together and remain stable across repeated polls, including when
cancellation races completion. The publication order was verified in source.
The tests do not force the old interleaving.

## EditorHost / idle CPU after an application quits

**Fixed on the scheduling candidate, pending integration.** A local
`ApplicationService:Quit()` can stop Play while the session remains available
for inspection. The old owner loop continued waiting on its expired step
deadline even though no simulation step could run. On the Windows control
this used roughly one logical CPU until explicit Stop. For affected builds,
send `StopPlaySession` with the retained session ID after inspecting it.

The [owner loop](src/editor/EditorHostLoop.cpp) now supplies only runnable
work to the [deadline policy](src/editor/EditorHostSchedule.hpp). A second
issue affected the open viewport. The old producer sent Edit images while
the stopped session still owned the surface. The [producer](src/editor/EditorViewportPresentation.cpp)
now waits for Stop and explicit capture reports `PlaySessionExited`.

The [process check](tests/EditorHostLoopChecks.py) observed median process
CPU of 750 ms before and 0 ms after the change in three 750 ms retained-state
windows per build without a viewport. With an open mailbox, the final
comparison counted 46 Edit frames on the control and zero frames on the
candidate during that interval. Both resumed Edit after explicit Stop.
See the [scheduling contract](devdocs/CurrentArchitecture/EditorViewportPresentation2.md#owner-loop-and-frame-identity).

## CE-043 / unsupported characters in interface-only projects

Older offline controllers can repeatedly exceed the native movement limit
after falling in an empty Workspace. CE11 bounds each oversized sweep in
the shipped DefaultLocomotion module. Repackage older Players to pick up
the change. This does not supply a floor or a respawn policy. With no support
a character keeps falling, with frame-dependent travel at extreme speeds
and eventual coordinate precision loss. Add support for playable characters
or disable Players.CharacterAutoLoads before startup for a UI-only project.
See [Player runtime](devdocs/CurrentArchitecture/PlayerRuntime.md).

# Known issues

## KI-INTEGRATION-003: Pending private-child hold can select a stale simulation deadline

- Status: Source pacing guard corrected; installed candidate qualification pending.
- Area: Standalone Player private pause acknowledgement and host pacing.
- Relevant code: `src/host/player/StandalonePlayer.cpp`.

A private-child Pause parks the gameplay clock while its acknowledgement is
pending, before the broker commits its paused state. Simulation stepping and
source preparation already exclude this `ChangingHold` phase; simulation-deadline
selection previously did not. A due deadline on the parked clock can replace the
ordinary host wait, rapidly consuming host opportunities and the requested frame
limit without admitted simulation work. This is a source-level pacing defect.

The retained installed failure reaches a fresh Player's second private Pause and
reports `Retired` and the requested frame limit. That is consistent with this
path; no retained frame/clock trace proves the exact interleaving dynamically.
The correction excludes `ChangingHold` from simulation-deadline selection, keeping
the existing host cadence. It does not alter child acknowledgement, pause
ownership, logical or monotonic clocks, frame limits, admission deadlines,
write/drain status or fixture assertions. The complete installed multiplayer
fixture, timing/timeline controls and new-Player GNS qualification remain required.
See `devdocs/CurrentArchitecture/EngineIntegration2.md`.

## KI-INTEGRATION-002: Standalone lifecycle fixtures violate current admission contracts

- Status: Fixture corrections implemented; corrected native cases await qualification.
- Area: GNS-enabled standalone test fixtures.
- Relevant code: `tests/StandaloneMultiplayer.py`, `tests/StandaloneSpatialSession.py`.

The host fixture aborts on a legitimate catalog `Busy` result while session
last-played maintenance is pending. It now uses the existing bounded, Busy-only
catalog read pattern and still requires the guest completion record before Leave.
The spatial fixture erased the generator's explicit public material/image audience,
preventing verified grid delivery. It now preserves that policy and validates the
paired shared-asset pins. Runtime authority, private-asset exclusion, native time
limits, spatial verification and normal retirement checks are unchanged.

Original failed runs remain evidence. These test-input corrections do not change
Engine runtime semantics or establish general multiplayer/hosting readiness. See
`devdocs/CurrentArchitecture/EngineIntegration2.md`.

## KI-INTEGRATION-001: Population movement callback can retire its borrowed binding

- Status: Corrected and verified in composed native and focused instrumented runtime controls; broader product qualification is tracked separately.
- Priority: High.
- Area: Population callback lifetime / Engine shutdown.
- Relevant code: `src/scripting/LibPopulation.cpp::ProcessEmbodiments`.

A supported Server movement callback can call `game:Destroy()`. Engine shutdown
resets `ScriptEngine::Populations` while the caller still holds a borrowed binding
reference for its elapsed-work debit. Pinning only the VM or population does not
keep that binding alive. This is an integration acceptance blocker in the inherited
AI implementation, not a performance limitation.

The integration correction pins the exact binding across the callback and checks
VM, binding and population retirement before quota debit or diagnostics. Retired
callbacks return `Stopped`; an error left by a retired callback is removed from
the Lua stack. The live regression admits one real body and destroys the game
inside the movement callback while retaining only the VM. The composed Windows
native callback/lifecycle controls passed at `84fce4fa6`. The corresponding
Linux ASan/UBSan/LSan controls passed against the same production runtime source,
including the full traced source-residency run with zero dropped records. This
closes the callback lifetime defect within the selected composition; it does
not establish whole-Engine or product coverage. See
`devdocs/CurrentArchitecture/EngineIntegration1.md`.

## Rendering Foundation 12 isolated composed qualification (2026-12-08)

F12 preserves accepted F10 defaults and F11 rejection. It consolidates inactive
legacy shadow-image ownership, with native runtime/editor lifecycle and five
pixel-exact default comparisons, and documents Performance/Balanced/High Quality
recipes through existing settings. These are explicit FXAA configurations;
TAA and geometry LOD remain optional. No default promotion is authorized.

Gallery's chosen LOD triangles fall21.09% while fine/coarse device and staging
payload coexist. Woodland still has no useful prepared coarse geometry and
retains bounded cooking fallbacks. TAA retains canopy stippling/detail softening.
F9 camera tails and F10's unattributed Woodland resize adverse remain scoped
controls; F12's16mailbox runs do not establish their causes or elimination.
GPU timestamps, physical VRAM/retirement, complete nested-owner accounting,
production humanoid art, installed Studio interaction and arbitrary Terrain/AI
pairings remain unqualified. Static recipes do not imply automatic hardware
selection; adaptive quality is deferred. See the
[composed record](devdocs/Validation/RenderingFoundation12.md).

## Rendering Foundation 11 screen-diffuse research was rejected (2026-12-08)

Two bounded current-frame estimators failed locked native transport energy/error
gates. The final correction improved spatial correlation but retained roughly41%
of the independent reference energy and adverse mottled darkening in authored
motion. All experimental production code, settings, shaders and tests were
restored to accepted F10; this is a preserved research failure, not a new enabled
renderer capability or defect attributed to the F10 checkpoint. Conditional SSR
and adoption qualification were deferred. See
[the negative-result record](devdocs/Research/Rendering11/README.md).

## Rendering Foundation 10 native TAA is opt-in (2026-12-07)

The isolated continuation from `5d0d73e37` adds submitted-frame history and
native-resolution TAA. Off/FXAA and Foundation 9 mesh LOD defaults remain
unchanged. Camera reprojection is supported for unchanged surfaces; changed
rigid, skinned, deformed, transparent and variant-bearing surfaces use explicit
conservative rejection. Full dynamic velocity and prior skin palettes are open.

Matched native motion and a linear-HDR reference demonstrate useful stability,
with visible fine-detail softening and remaining thin-geometry dashes. The
silhouette depth anchor is a proxy, not exact geometry. History is 24 B/pixel
plus mask/staging and bounded CPU capacity; sampled scene depth replacement and
deferred retirement have separate costs. Physical VRAM, bandwidth and GPU
timestamps are not established. Temporal upscaling is deferred.

The 24-run host cohort retains adverse Woodland resize medians: matched F9
81.9852 ms, current FXAA with TAA disabled 93.81635 ms, TAA 109.5764 ms. Ranges
overlap, four runs per arm/place do not establish a cause, and the focused
independent source review found no substantial unintended ongoing disabled-path
temporal work. This finding does not close historical F9 HostOff21/Host18.
The F10 package verifier requires the new 31-shader closure; unchanged numeric
compatibility fields do not make an F9 30-shader package compatible with it.
See [the temporal architecture and qualification scope](devdocs/CurrentArchitecture/RendererFoundation10.md).

## Rendering Foundation 9 remains opt-in with latency and compatibility limits (2026-12-05)

The isolated geometry continuation from qualified `461d90896` adds bounded
ordinary static MeshPart LOD, with focused ownership/publication/native/package
qualification. Default Off avoids optional snapshots, candidate traversal and
local hash-container construction. The final affected host cohort still has
adverse camera tails: median-of-run P95 is 36.06115 ms base versus 39.96635 ms
candidate, with all four candidate P95 runs above the base run range. Earlier
adverse resize observations remain historical evidence. No causal allocator
latency fix or universal timing preservation is established.

The authored gallery reduces camera/depth triangles 39,596 to 31,244 with 828
draw calls unchanged; repeated central Draw time is effectively unchanged and
four other scenes have no effective LOD benefit. Optional fine/coarse backing
adds upload and residency costs. Packages declaring prepared mesh records require
the matching Foundation 9 verifier/runtime; RuntimeCompatibility value 1 does
not negotiate that capability. See
[the current geometry foundation record](devdocs/CurrentArchitecture/RendererFoundation9.md).
Default promotion, broader hardware and general performance acceleration remain
unqualified. The prior Foundation 8B resize-recovery gate stays closed only within
its original retained scope; this continuation does not rewrite its receipts.

## Foundation 8B prepared resize gate closed in qualified scope (2026-12-05)

The continuation from sealed `39f6d65a2` corrects redundant Play full recovery:
resize's queued current-sized full is admitted before another source full is
requested. Both admission and final recovery submission guard current dimensions;
ordered CPU deltas, slot policy and captured-frame retirement remain intact.
Independent native traces verify two distinct full projections becoming one full
plus incremental. The following Play step remains incremental in the regression
fixture. All 52 native controls, two focused retained-source ASan controls and
original/relocated offline package checks pass; both fresh native Gallery image
pairs are RGB-exact.

The main six-run-per-arm prepared comparison is 95.2004→75.9068 ms; a predefined
confirmation is 73.57905→64.6944 ms with all six pairs favoring the correction.
All 48 qualification host runs have zero unmatched images. The original camera
median-of-P95 adverse (+4.07315 ms), original placement association, combined
camera adverse (+1.26675 ms) and prepared Draw adverse (+0.1642 ms) remain explicit.
The initial camera adverse does not repeat in confirmation. There is no universal
per-run improvement, GPU/codec diagnosis or physical display latency claim.

Independent review supports closing the specific Foundation 9 advancement gate
within RX 7900 XT/Vulkan qualification. Secondary hardware remains unavailable;
creator limits, compression capabilities, resource ownership and other handoffs
retain their established scopes. See
[resize recovery qualification](devdocs/Validation/RenderingFoundation8BResizeRecovery.md).
The earlier source/reports/archives and adverse observations remain historical.

## Historical 39f6d65 resource closure and retained latency gate (2026-12-05)

The isolated continuation from `0544cc296` qualifies useful material-root
preparation, quota-free warm reuse, finite default-batch tail progress, weak
unchanged-admission denial witnesses, current-source reservations, and coalesced
undrained full image replacements. Current-record and pending prepared backings
are included in the existing ledger. Whole prepared bundles that fit final UI
input retain the existing 32 MiB/64 MiB bounds; Gallery no longer loses all
optional chains to slight aggregate overflow. F8's historical register is intact.

All 52 composed native controls, two focused current-header ASan controls,
five ordinary pixel-preservation comparisons, Industrial Night repeats and
closed relocated offline package controls pass within their recorded scope.
The eight-texture benefit under the existing 4 MiB allowance remains available.
Small measured categorical duplication does not justify a new sharing owner;
creator image limits and normal/MASK/HDR/Terrain compression remain unchanged.

**At sealed 39f6d65, Foundation 9 promotion was held.** Its six-run-per-arm host cohort has
prepared F8B resize median 101.554 ms versus frozen prepared F8 74.004 ms, with
zero unmatched images. Ordinary medians overlap. Crossed runtime/input controls
and traces identify request service/dispatch and observed completion spans but
do not establish an exact codec/runtime cause or a safe causal correction.
The original historical adverse observations remain valid. Neither an isolated
GPU-time claim nor universal latency preservation follows. See
[the scoped closure](devdocs/Validation/RenderingFoundation8BClosure.md).

Physical evidence remains RX 7900 XT/Vulkan. The secondary SSH route timed out;
independent Terrain Visual hardware evidence does not qualify this pairing.

## Foundation 8 prepared resource checkpoint (2026-12-04)

The isolated resource continuation adds optional complete prepared texture views,
scalar BC7 color/data cooking through existing asset workers/store, strict native
layout/publication bounds, package closure, shared immutable backend indices and
the existing ledger's extended attribution. All 14 focused and 38 inherited
native controls pass on Resources08. The 48-run matched scene matrix preserves
20 exact default comparisons and all same-arm repeats; positive compressed views
reduce actual optional payload/upload. Four native held-camera routes and closed
relocated headless packaging pass within their recorded scope.

The latency-preservation criterion is mixed. Twelve host ABBA runs plus one
independently requested unchanged Woodland720 ABBA repeat have no unmatched
camera images and pass functional gates. Camera tails vary; the repeat retains
adverse resize-to-first-current latency (F8 about 115–127 ms versus old 86–94 ms).
Uncooked frame tails also include adverse observations. No source cause or
universal equal responsiveness is claimed; no speculative pipeline/default tuning
was introduced. This remains a P2 integration risk in the scoped local acceptance.

Preparation is a bounded optional subset. Warm entries consume sorted selection
quota; repeated default calls do not guarantee fair whole-catalog drain. Gallery
cooks/stores optional content but selects no compressed view in the actual study.
Cold CPU and extra encoded/payload storage are explicit costs. Normal/MASK/HDR
and Terrain compression remain withheld; creator import stays at 1024/4 MiB.
Direct 4096 backend sampling does not enlarge ordinary source/publication limits.
Partial upload is not sparse physical residency. Logical payload, capacity,
process samples and driver allocation/residency remain separate measurements.

Physical authored coverage is RX 7900 XT/Vulkan. Lower-end/cross-vendor hardware,
isolated GPU timing, full physical VRAM/retirement, installed Studio interaction
and visible packaged Player remain unqualified. See the
[resource architecture](devdocs/CurrentArchitecture/RenderingFoundation8Resources.md)
and [qualification record](devdocs/Validation/RenderingFoundation8Qualification.md).

## Foundation 7B execution stabilization checkpoint (2026-12-04)

The isolated continuation accepts conservative fixed-anchor translation maintenance,
current-value validation of optional contiguous instance groups, earlier queued
request service and one-image Edit admission. All 38 final native controls, 69
actual Engine ABBA groups, 42 CPU crossover processes/1,176 rows, focused ASan,
60 exact authored image comparisons, paired Studio bitmap/protocol controls,
current-source private held-orbit checks and bounded packaged startup pass within
their recorded scope. Frozen F6/F7 sources, assets, evidence and deliveries remain.

Linear visibility remains default. Current Indexed still loses for fully moving
10K/50K and all-visible controls, although it improves against F7's indexed dynamic
path. Small/mild-dynamic version results include adverse observations. Structural
ordinal refresh remains O(N); unknown geometry, deformation and reinsertion retain
full fallback. No adaptive threshold or actual 100K Engine support is claimed.

Instance validation saves preparation under stable camera/structure/compatibility,
with additional bounded CPU metadata and unchanged instance upload traffic.
Camera/pose publications still broadly invalidate groups: composed Relay missions
exercise indexing/instanced draws but record zero revalidations. Small-scene
shadow-index queries remain skipped by existing policy. Shadow elapsed results
do not justify a new grouping/backend or default promotion.

Woodland command-to-matching-mailbox latency improves materially at 720p/4K;
smaller scenes, readiness, resize and refresh can regress under reduced overlap.
Two final camera requests are shutdown-censored. Native storage remains three
fenced slots plus a separate explicit slot; Play keeps its existing semantic
delta/recovery policy. Exact captured identity, completion ownership and stale
pick denial remain. Bitmap publication is not physical display latency.

Physical coverage remains RX 7900 XT/Vulkan. Isolated GPU timing, full VRAM,
cross-vendor/backend qualification, physical input/display and a complete creator
pointer/manipulation workflow remain unavailable. Original harness/path failures
and unsuitable optional fixture profiles are retained separately from renderer
regressions. See the [current contract](devdocs/CurrentArchitecture/RenderingFoundation7B.md)
and [qualification record](devdocs/Validation/RenderingFoundation7BQualification.md).

## Foundation 7 execution checkpoint (2026-12-04)

The isolated Foundation 7 composition retains Linear visibility by default and
opt-in instancing/shadow indexing. Its incremental AABB tree preserves the exact
local-frustum oracle, legacy order and conservative unknown bounds. Native,
sanitizer, actual-Engine and exact still controls qualify the optional paths;
sparse/static benefits coexist with all-visible and fully dynamic regressions.
Structural ordering refresh remains O(N). Automatic's size-only threshold is
not a generally qualified policy. Actual 100,000-added-object admission hit the
existing DataModel cap; the independent CPU index fixture's 100k pass is separate.

Routine editor images use three bounded asynchronous fence/transfer slots.
Busy images skip native uploads while CPU semantic deltas continue, followed by
fresh complete recovery. Exact weak immutable mesh witnesses preserve unchanged
residency across that recovery. This corrects the actual Woodland preparation
timeout/upload amplification. Healthy explicit HDR setup failures retire their
own proven-complete fence and permit exact HDR/BGRA retries. Device-loss recovery
and aggregate SDL/driver retirement memory remain unqualified.

The corrected native corpus passes 33 commands and actual Woodland Edit/Play
mailbox controls pass eight matched 720p/4K runs. Request/resize timing improves,
while camera-command to observed-image latency regresses; one final request is
unobserved at shutdown. No Studio display, true Play input-to-visible-pose,
isolated GPU timing or universal frame-rate improvement is claimed. CPU worker
experiments do not justify a production render thread or frame pipeline.

See [execution architecture](devdocs/CurrentArchitecture/RenderingFoundation7.md),
[mesh recovery](devdocs/CurrentArchitecture/RenderingFoundation7MeshRecovery.md)
and [explicit capture recovery](devdocs/CurrentArchitecture/RenderingFoundation7ExplicitCaptureRecovery.md).
Terrain/Physics ownership and all original Foundation 6 evidence remain intact.

## Renderer architecture audit continuation (historical 2026-12-03 scope)

The isolated `Foundation/Rendering6-Audit-20261203` preserves qualified2307247c/
Native09 and its five authored projects/evidence. Eight independent audit lanes
completed before source remediation. Bounded candidate corrections address
near-plane animation overvisibility, unused transparent-depth preparation,
irrelevant spotlight depth invalidation, optional compact-cache rebuilds,
empty deferred scratch allocation, unused shader calculations and exact
zero-spread bloom levels; actual-project device identity is recorded separately
from host/fence clocks. Independent review and native qualification belong to
the [audit record](devdocs/Validation/RendererArchitectureAudit20261203.md).
Source implementation alone does not establish native or visual acceptance.

Remaining limits include single-machine current timing, no public pinned-SDL
GPU timestamps/full VRAM accounting, serial owner render preparation and linear
generic visibility, capped lights/fixed shadow capacity, no generic ordinary
foliage LOD/temporal history, uncompressed base texture publications and fixed
upper cache budgets. Existing fine foliage shimmer, small contact fringes and
residual rock motifs remain bounded visual limitations. This does not amend
Groundwork's independently active coverage/generation/residency checkpoint or
the separately qualified Physics candidate.

Q-01 was a pre-existing IndustrialNight fresh-process repeatability limit in
Native09 and the Foundation 6 correction runtime. Foundation 7 actual-device
A/B captures localized six empty Probe0 irradiance-array faces in the darker
state, while both live source cubes were correct. The exact same-format
cube-to-array copy path replaces nearest blits. Six corrected diagnostic cold
processes have 3,690 raw parts bit-exact to the source-correct state; two ordinary
processes and four baseline/trial reflection-Off controls agree under unchanged
warmup, lighting and shader policy. This qualifies a bounded correction on
RX 7900 XT/Vulkan; the underlying old-blit mechanism and other vendor/backend
coverage remain unknown. No driver/compiler defect is diagnosed. Original
failures and all Foundation 6 evidence remain preserved. See the
[copy protocol and scoped qualification](devdocs/CurrentArchitecture/RenderingFoundation7ProbeCopies.md).

## Active large-world completion checkpoint (2026-12-02)

This checkpoint supersedes overlapping status statements in the dated historical
campaign entries below; their failures and original qualification limits remain
retained. The campaign is active, Computer Use is off, and nothing is merged or
published by this continuation.

Latest completed Native46 Journey25 FAILS Far after413.0s, with natural host exit0.
Outbound2052.355m/109.109s reaches18.81m/s versus32 requested; far edits, return
and reopen are unreached. Ground has420 actual Terrain draws. Elevated's raw
PASS is visually invalid: only9 fine draws remain and distant scenery floats.
Exact requested publication71,106,340B exceeds64MiB; physical fallback succeeds
but omits the distant closure. Whole-run CPU EngineStep p99/max68.596/151.480ms
and private peak2,284,961,792B remain adverse evidence. This is a product visual
and throughput failure, not a Computer Use limitation.

Reviewed2d3ddd2c0 adds immutable requested/chosen draw-value coherence to existing
frame diagnostics and reuses the explicit profile's converted allowance, capped
at96MiB above unchanged64MiB base. Nonterrain base hard bound, later BlockGrid
original remaining budget and final pre-ACK guard are preserved. Native and
corrected actual-game qualification are pending. Far continues unique numerical
acquisition/refinement; measured isolated execution39.406s CPU/40.601s elapsed
does not establish whole-process utilization or a two-VM speedup.

The following frozen sourcee8789d841 is Native45 with1191 verified inputs and current
runtime closures. Focused optional/composed display1024, physical512, projection,
instance and mixed lifecycle controls pass. Actual edited Journey22 nevertheless
FAILS179.625s with unforced native exit3221226505 (0xC0000409), after Ground57.844s
and short movement pass. Elevated and later gates do not pass. Stderr is empty;
the primary host-response loss precedes CloseInput OSError22 cleanup. This is a
demonstrated native failure, not an infrastructure-only limitation. No
buffer-overrun or count-specific cause is asserted. The unchanged executable's
headless diagnostic24 captures subcode7 FAST_FAIL_FATAL_APP_EXIT: original-image
throw message/type identify std::length_error at the incremental publication
byte gate, followed by joinable EditorHost reader destruction during unwind.
Its legacy fallback misses hierarchical VisualTiles; the explicit-current-
physical fallback and exact budget measurement correction are in progress.
Journey21 remains unclassified due to missing exit evidence. Fresh ASan08 passes12
affected mixed-object controls;
remaining Engine/vendor objects and container annotations are not covered. One
unchanged-executable headless diagnostic completes with an owned dump and natural
debugger retirement. Engine0a7a5f2b8 contains managed step exceptions as Failed
sessions with bounded diagnostics and explicit Stop. Test-only3419c9249 corrects
the Workspace lifetime expectation; affected native control and existing
Foundation pass0.157s/2.719s. No product symbols, whole diagnostic-map equivalence
or successful composed full journey is claimed.

The following Native43 paragraphs retain their original checkpoint scope.
Source8873c7924 is frozen as Native43 with1191 verified inputs.
Build187, actual ordering and combined procedural/baked mixed lifecycle gates
pass. The typed completion guard corrects the demonstrated Plan/generic collector
race; the later512-M run has no Ready/missing-height event. That run still FAILS
90s coverage at source-plus-planner-scratch headroom, not a new worker expiry.

Edited Journey19/Native43 with Game preparation24/8MiB passes Ground56.344s and
short movement, then FAILS Elevated60s. Its previous byte-envelope barrier is
removed, exposing status15 RenderChunksExceeded at437optional+79rawfine records.
The old joint512 check is deliberately conservative; the exact presented fine
count is unrecorded. A bounded correction is under review, preserving per-stage
and actual renderer limits, raw resource accounting and critical fine fallback.
No complete journey, return/reopen or supported512/1024m claim follows. The new
High resident256/Terrain192/scenery64 profile is a measured configuration trial
within existing native ceilings; its next complete-world acceptance is pending.

The following Native41 paragraphs are retained checkpoint evidence.

Current Native41/Engine b4a162fa8 has1191 verified native inputs. Procedural
withdrawal/recovery and combined procedural/baked mixed-owner checks pass.
Journey17 FAILS Ground60.078s on the unchanged edited stage. Its only complete
world sample arrives at the boundary; the final host Step crosses it before the
required display witness is collected. The failure is retained, with no
retroactive pass or relaxed deadline. No native source-work expiry or derived
reprepare event occurs in this run. Complete edited travel,
larger-distance convergence and matched Hybrid/Volume costs are still open.
Native40 Journey16 passed Ground world gates after35s pause, then failed
Elevated60s because dependency-valid geometry had neither CPU output nor an
admitted draw and was not reconstructed. The reviewed correction separates
validity from availability and uses exact retained base input; its actual-game
recovery is not yet qualified. Eight-view/GVM5 GPU controls, fresh affected
eight-ABI ASan02 and Native39 unedited forest256 held-renderer coverage pass in
their exact recorded scopes. Affected ASan06 also passes helper, strict surface,
deadline and mixed lifecycle controls, recompiling only four named TUs with37
original instrumented objects verified; no whole-Engine sanitizer claim.

A bounded lifecycle architecture audit found no additional concrete defect or
false-ready grant. It identifies the demonstrated combined Tile-state hotspot
and the missing matched representation comparison; it does not justify another
renderer rewrite. Scope/independence and full receipt are retained in Groundwork
Docs/TerrainArchitectureReview.md. Successive unedited p99 improvements are
across checkpoints, not proof of a hybrid cost advantage or displayed smoothness.

Retained Native37 checkpoint:1190 native inputs and passing
affected procedural/baked mixed-owner, query and pure-helper controls. Actual
seed871904 Journey13 still fails Ground coverage after60s, before travel, despite
successful controls,35s pause/resume, flight/landing and initial edits. The trace
identifies25 level-zero rejections at the four-material-master reservation and
eight boundary-capture NeedsVolume rejections. These are product convergence
failures under investigation, without resource-capacity denial. Compared with
matched Journey12, CPU EngineStep p95/p99/max improves12.971/23.565/34.164ms to
9.166/11.324/30.322ms; TerrainPoll maximum27.129ms to7.355ms. Unequal convergence
and run lengths preclude a universal frame-performance claim.

Native35's separate unedited forest-seed Hybrid256 two-pose coverage check passes
the unchanged35s gates with complete roots/collars/scenery and matching renderer
counts after a held-pose capture correction. That does not close the edited-route
failure,512/1024m coverage or sustained travel. A game-side bounded original-claim
drain/retry correction passes seven scheduler cases; complete native pause
recovery is not established. Current statuses below retain earlier measurements
and are superseded where they overlap this paragraph.

Continuous categorical material reconstruction corrects the reproduced871904
path boundary mechanism with unchanged density/geometry. Native real-library
canopy entry/interior/exit controls also correct the identified coplanar-face
mechanism. These do not universally close every historical protrusion, mixed
LOD appearance or physical-motion report.

Procedural/authored logical BlockGrid sources and hierarchical Terrain visuals
are implemented under the shared bounded owner; they are no longer only a
distant-source handoff. Actual whole-scene coverage remains a product limitation.
The latest frozen Native31 Journey10 reaches 2.05 km outbound at 22.105 m/s,
then fails Far coverage at 25/27 roots despite 33/33 collars and 18/18 scenery.
Construction acknowledgement samples of 491 ms and the retained CPU tail remain
adverse evidence; remote edits, return and reopen are not reached. Earlier
Native30 one-VM and private two-VM failures remain retained. Extra workers are
not adopted as a demonstrated solution.
Exact source/runtime identities and all failed receipts remain in the Groundwork
acceptance register and campaign evidence ledger.

The complete Journey09 trace shows active newly discovered refinement cohorts,
not a stopped stream or repeated extraction of one address. An exact preflight
now requests the same disappearing-component refinement earlier from current
face certificates; focused native topology, canonical collar, two-request and
public binding checks and six affected scoped sanitizer controls pass. Native31's
actual-game result does not satisfy complete coverage or travel acceptance.
No contour, authority, collision or resource criterion is
relaxed. See [the precise mechanism](devdocs/Validation/VisualTransitionPreflight.md).

The retained playable package still uses volumetric distant extraction. The typed
direct heightfield source and complete mixed heightfield/volume publication now
pass procedural/baked native admission, exact interfaces, paint/durable replay,
reuse and lifecycle controls. Focused scoped sanitizer checks pass as well;
the instrumented source test needed a separately retained test-only wait
correction. The development game source selects HybridExterior, while preserved
installed launchers remain unchanged. This does not establish whole-game success:
Native32 Hybrid256 prepares resources but never publishes a complete mixed cover
in the bounded two-pose acceptance. Its worst107.409ms CPU step includes100.362ms
Terrain polling. Repeated exact-currentness evaluation inside Poll is under
correction. The matched Volume256/512/1024 controls also retain missed coverage
deadlines; at1024m native scenery draw-closure assembly causes a separate37ms
spike. No capacity denial was reported in these cases. Numerical budget increases
cannot substitute for correcting these measured computation/convergence defects.
No general near-height authority switch is implemented.
The first direct-top mesh is faster on15eligible recorded tiles but nearly
doubles their geometry, so it is not adopted. Compiler-header optimization also
preserves exact samples but shows no gain and remains unadopted.

Earlier frozen root runtime closures retained an old DefaultLocomotion script
despite current nested distributions. Native30 corrects all three copies and
pins their hashes. Earlier observations remain scoped to their actual closure;
they do not qualify the corrected shipped root script. The1440p compatibility
capture rejection is a separate test-infrastructure limitation; physical
foreground, temporal AA and long irregular/moving-support motion remain manual.

## Continuous Terrain material reconstruction candidate (2026-12-01)

Immutable categorical halos and fragment reconstruction now correct the reproduced
triangulation-dependent path material boundary at seed string871904. The exact
junction(-137.24507,29.744005,-96.67523) has a continuous boundary in the new
matched LOD-off capture, with density/geometry fixed. This closes that reproduced
material mechanism, not every historical035geometric protrusion or mixed-LOD
appearance report. `QueuedBlendAfter05` passes native rolling/cave, five-channel
PBR, negative-boundary, repaint and superseded texture-revision assertions.
Default-off capture preserves ordinary Terrain's allocation path; density,
collision and saved samples do not change.

The first continuous shader had a measured rendering-path cost regression.
The exact27tap/all64-ID optimization passes the focused GPU probe and matched
full-game96m near-only `FrameProbe05`. Compared with `FrameProbe04`, CPU-observed
submission p95 is11.395→10.166ms and fence/readback elapsed p95 is39.653→11.682ms;
EngineStep p95 is10.560→10.041ms. These are not GPU timestamps or a hitch-free
foreground claim. Both the original regression and residual timing tails remain
retained. Mixed coarse/fine material appearance and physical foreground motion
remain separately unqualified.
See [the material decision](docs/adr/TerrainMaterialBlending.md#continuous-categorical-reconstruction--december-1-2026).

## Queued Terrain texture preparation and visibility continuation (2026-11-30)

Managed Hybrid exposed a confirmed integration defect: typed CPU blend meshes
could remain on fallback forever because multiple publications between draws
aged out their still-needed palette preparation. Both SDL rendering paths now
renew demand from visible immutable projected meshes before texture preparation.
The failing queued-publication GPU reproduction and corrected rolling/cave,
repaint and texture-revision results are retained. Final managed gameplay confirms
completed palettes and typed draws. Earlier full-game captures labelled blended
established the configured policy, not completed GPU array readiness; their
timings and images retain that fallback limitation.

Bounded known-surface frontier discovery fixes a separate ray-only blind spot,
but fixed-camera distance captures still show sparse coverage. Path material
wedges, complete distant Terrain/BlockGrid sources and residual loading hitches
remain open. See [continuation evidence](devdocs/Validation/GroundworkRenderingContinuation.md).

## Groundwork visual follow-up (2026-11-30)

The real-library canopy reproduction is corrected by targeted game foliage
MASK/two-sided materials; native culling remains unchanged. Seed871904 path wedges
are reproduced as categorical material-boundary artifacts, not proven geometry
spikes at that junction, and remain open. Source-preview extraction no longer
borrows the reducer's tighter allowance, successful empty targets release slots,
and fine previews may fill nonresident inner-radius gaps. Focused native tests
pass, but actual512/1024m captures remain sparse. No complete distant-scenery claim.
Further blend conversion CPU reduction is measured with higher observed memory;
hitches remain. See [scoped results and concrete distant-source handoff](devdocs/Validation/GroundworkVisualFollowup.md).

## AI2D navigation projection qualification (2026-12-05)

AI2C's recurring game policy projected full records, body userdata and route paths.
AI2D adds targeted current dependencies and a route summary without full Points or
Character userdata. Eight native/authored/package controls and 109 same-binary/
independent-factor cases pass. At R100k/A100/C100/Q100 continuous demand, median
Step p95 falls 2079.2→1828.6 µs and total ready p95 248.8→214.3 ms with matched
delivered work. C500 full/summary movement admissions vary; its timing changes do
not establish equal-work improvement. See `devdocs/Validation/AI2DQualification.md`.
General latency/capacity, a new Studio consumer, broader geometry, independent
review and new sanitizer coverage remain unqualified.

The prior AI1/AI2A/AI2B/AI2C evidence and adverse measurements retain their original
identities. Existing subsystem ownership and budgets remain unchanged.

## AI2C bounded route demand qualification (2026-12-05)

AI2B's observed C500/Q100 native queue p95 of325.71ms motivated explicit bounded
demand admission. AI2C adds replaceable game-owned priorities/deadlines/coalescing,
dependency-gated retry and full demand-to-ready observations. Final seven native/
authored/package controls and89 selected cases pass. The policy adds CPU and total
latency over bare raw admission in these fixtures; smaller native queues do not
establish an overall latency win. Tables/verdict are in `devdocs/Validation/AI2CQualification.md`.

Corrections close queued-intent supersession, simultaneous geometry/intent masking,
changed-geometry recovery locking, map-end completion deferral with unused visit
budget, and idle worker retention past binding teardown with a pinned VM/owner.
Actual delayed worker/completion and retained-owner worker-count2→0 controls pass.

Source Terrain, general walkability, crowds, hard real-time behavior and the
existing-owner Studio consumer remain separate unqualified boundaries. No new
Explorer, Properties or native controller is introduced to close those gaps.

## AI2B resident navigation boundary (2026-12-05)

The authored save/reopen and compiled-package controls exposed actor removal
notifications arriving after Parent detachment. AI2B now retains bounded exact
actor membership so ordinary body retirement does not invalidate other routes;
separate static membership preserves invalidation on static-to-actor reparenting.
Focused regressions and both repeated settlement executions pass. This closes that
demonstrated defect within the new resident navigation slice.

Navigation remains limited to one finite flat grid/capsule profile per population,
fully resident unrotated anchored Box Parts and conservative four-neighbor travel.
Terrain/source residency, crowds, slopes, general walkability, runtime Studio
consumers and hard real-time service remain unqualified. See
`devdocs/Validation/AI2BQualification.md` for measured costs and precise limits.

## Groundwork stabilization limits (2026-11-30)

Vertical/mode requests now use the ordinary authority/prediction command path;
spatial-content sessions still deliberately disable prediction. Groundwork's
infinite package remains managed singleplayer. No infinite multiplayer claim.
Native scroll translation and blend-conversion corrections have focused evidence.
Loading interruptions remain despite lower measured preparation/publication cost.
Inside opaque noncolliding canopies, exposed wood/foliage and Terrain path artifacts
remain unresolved owner observations. Complete distant scenery/source residency
and coordinated Terrain/BlockGrid publication remain architectural handoffs.
See devdocs/Validation/GroundworkStabilization.md for scoped evidence and limitations.

## Large-world visual candidate qualification (2026-11-30)

Native distance policy, sparse source-only Terrain previews, resident BlockGrid
aggregation, derived PBR blending, world FXAA and coherent sky fog are opt-in.
They do not establish a complete distant ring, nonresident BlockGrid source,
radius-complete readiness, temporal antialiasing or measured GPU frame-time wins.
See `devdocs/CurrentArchitecture/SourceVisualResidency.md`,
`devdocs/Validation/BlockGridVisualAggregationCandidate.md` and
`docs/adr/TerrainMaterialBlending.md` for exact caps and qualification boundaries.

GW-CREATOR-017's latest wood/Terrain overlap and035 surface bands remain
unresolved observations. Earlier foliage tests and the alpha-zero camera guard
do not close these separate reproductions. Foreground/motion acceptance is
currently disabled by owner instruction; offscreen/native results retain their
own scope. Both initial intermediate-alpha GPU failures remain recorded.
The affected alpha/blend/LOD GPU reruns and focused Windows CPU regressions now
pass. Matched managed Hybrid Main publication p95 improves25.25→13.50ms, but
new grouped mesh/material preparation costs13.26ms p95 and loading hitches remain.
GPU duration, final foreground/motion and sanitizer coverage remain unqualified.

Detached collision cooking retains the pinned Box3D builder's nonpreemptible
single-call boundary and pre-existing native allocation-failure limitations.
It is not hard wall-clock cancellation or allocator-failure recovery. Optional
GPU material work has bounded per-opportunity budgets; required base texture and
fine mesh publication are separate paths. A higher average throughput is not
proof of smooth loading frames. Preserve unresolved measured hitch findings.

## Idle walkable slope support candidate

GW-CREATOR-033's continued idle drift has a source-backed causal path: the shipped
offline Luau controller requests world-down gravity each idle tick, and the
neutral capsule mover projects it along the floor. The large-world candidate
uses a normal support load only for already-grounded, no-input walkable support,
retaining native movement authority and ordinary gravity in air/steep/moving/jump
cases. Focused native displacement/support-loss regressions pass; the actual
Hybrid offline Walking module also measured zero displacement on native Terrain
over five simulated seconds at30/60/120Hz. This is not a released or complete
foreground locomotion qualification. Network policy, moving-support carry and
full installed input/flight transitions remain separately scoped. See the
PlayerRuntime contract.

The isolated [World Scalability campaign](devdocs/Validation/WorldScalabilityCampaign.md)
tracks the Groundwork spatial/rendering findings and their implementation and
qualification states. Candidate code is not a released resolution; historical
accepted performance, safety and lifecycle gates remain in force.

This file tracks verified current defects and engineering gaps that are useful
to contributors but do not belong in the feature roadmap. An entry remains
open until its resolution criteria are implemented and verified.

## Standalone save migration candidate

The creator maturity candidate implements trusted native local-save migration
through checked SQLite backup, bounded typed record CAS transformations and an
atomic catalog StorageId/baseline switch. The original database and prior pointer
remain available; incomplete/uncertain attempts block startup until same-plan
reconciliation or explicit abort. Older catalog readers reject migration format
3 rather than selecting the original database after promotion. This is distinct
from compatible-baseline adoption, which changes no data. Native migration and
installed old-to-new, interruption/reconciliation, abort and downgrade checks
passed on the isolated candidate. The actual Groundwork GH1 harmless-update
fixture also passed predecessor adoption and two fresh-process reopens. These
are candidate results, not a published resolution. See the
[executed campaign record](devdocs/Validation/CreatorMaturityCampaign.md) and
[application profiles and migration](devdocs/CurrentArchitecture/ApplicationProfiles.md).

## Terrain campaign development entries

The isolated [procedural throughput candidate](devdocs/Validation/ProceduralThroughput.md)
reduces repeated halo/surface/collision work and per-packet frame waits, with
ordinary creator limits unchanged. Its improved hosted travel is not an installed
foreground smoothness certification. Main-thread collision publication hitches,
distant source visuals and coordinated BlockGrid source residency remain explicit
gaps; consult exact runtime/configuration receipts before carrying any result.

The source-backed Terrain foundation is an isolated candidate, described in
[Source-backed Terrain](devdocs/CurrentArchitecture/SourceBackedTerrain.md).
Native source retirement preserves logical contents and durable overrides, but
general BlockGrid source storage, authenticated network streaming, custom deferred
filesystem readers and crash-orphan storage reclamation remain explicit gaps.
The new candidate's test and workload receipts must be consulted separately from
the accepted adjacent-clearing evidence below.

GW-CREATOR-037's exact adjacent canonical-air clear fails at published main
`2d6a87917e1d`: empty Field version reclamation outruns a live derived boundary
owner. The isolated correction retains only that owner's version metadata,
reclaims it after owner retirement, and adds creator accounting without raising
limits. The unchanged public reproduction, nine focused Windows gates, four
Linux ASan/UBSan gates and the 8.192 km cumulative native reuse workload pass.
Compact and Balanced GWI1 EditorHost travel/revisit and fresh Compact durable
reopen pass. Installed-player gameplay remains unqualified after bounded
automatic-launch fixture failures; see the
[executed correction record](devdocs/Validation/DynamicTerrainResidency.md). Historical failed
receipts remain valid. Correct semantic clearing does not implement large
authored nondestructive streaming; see the
[source/residency decision](docs/adr/TerrainResidencySeparation.md).

The authenticated spatial packaging correction admits complete Terrain closures
only for trusted managed Dedicated Server spatial packages in Development or
Release, including exact Workspace manifest/spacing agreement. Distributed
Players retain only public pins and eligible client data. Focused packaging
regressions cover missing/tampered chunks and pins, audience rejection and
unchanged Development-only client deferral. Native packaging regressions passed.
Installed authenticated Release loopback passed spatial/material, reconnect,
durable replay and natural process-tree retirement. The first physical attempt
exposed private snapshot MAX_PATH handling, followed by a child-working-directory
limit. Both are corrected and covered by native admission/owned-launch tests
beyond 300 characters. Initial physical guests timed out while counters restricted
to the owned listener and peer pair observed TCP/IP Inspection drops and no
outbound packets. Two subsequent explicitly approved, peer/port/interface-scoped
temporary firewall experiments passed every native host/guest spatial assertion,
including reconnect, private disclosure denial and durable replay. Both native
jobs retired naturally and both temporary rules/tasks were removed. Their aggregate
controllers still failed at SSH retirement: the second records guest exit 0 and
SSH exit 3221225477. Actual SSH dummy qualification reproduces the buffered-reader
failure and verifies an explicit terminal-frame/reader-join correction, including
premature-frame denial. Full physical controller acceptance awaits confirmation;
no internet or Steam-broker session is established by these observations.

Optional Steam creator provider source adds real SDK-backed lobby discovery,
membership and bounded data-only Workshop queries/download/read. Steam browser
and hosting require the existing trusted proof broker, with Source=Steam;
metadata cannot grant admission. The actual linked adapter initialized against
the authorized private AppID, created and discovered its exact lobby, and left
membership. Cross-account broker and compatible Workshop item qualification
remain open; successful empty queries do not establish content hydration. See the
[provider candidate scope](devdocs/CurrentArchitecture/CreatorPlatformProvider.md).
The retirement correction lets synchronous leave bypass full/offline admission,
reclaims ordinary cancelled/timed-out UGC ownership, and bounds lobby option
storage. An unresolved late membership ticket explicitly disables lobby
capabilities with RecoveringLobby until consumed or normal shutdown; content
remains available. Deterministic adapter lifecycle/deadline and GUI regressions
passed; those tests do not establish live SDK recovery behavior.

Standalone creator maturity candidate: `ApplicationService` exposes bounded
native display, presentation, frame-cap and profile-audio controls, and application
bootstrap now attaches the concrete AudioMixService. Host simulation cadence is
independent from capped presentation. Native quality and render-distance overrides
layer closed light/shadow budgets and a camera-depth clamp onto copied presentation
state. Native settings/cadence, immutable quality and actual GPU checks passed.
The installed private-desktop journey passed with exclusive fullscreen explicitly
excluded after a reported transition denial. A separate observed-foreground native
fixture subsequently passed both normal process exits, exclusive/borderless/windowed
transitions, preference restart and independent simulation cadence. Its outer
wrapper failed a post-native ownership check without recording the exact member;
the native results and that aggregate failure remain separate. Presented display
FPS and GPU duration were not measured. Actual rendered stereo PCM passed gain,
silence, pause, resume and retirement checks; physical speaker output remains
unmeasured. See
[candidate architecture and verification scope](devdocs/CurrentArchitecture/NativePlayerSettings.md).

| Issue | Disposition |
| --- | --- |
| Native provider failure after terrain field commit | Normal validation and provider denial retain the old revision. If a provider violates owned-body retirement during final installation, the field revision may already have advanced. Terrain edit readiness fails and physics stepping pauses. A neutral staged provider interface and fault recovery remain open. |
| CPU render readiness precedes GPU installation | Native collision and immutable render values can be ready before a frame uploads and draws the resource. Vulkan fixtures cover normal publication, retention and retirement. GPU reset recovery and many-view frame budgets remain open. |
| Multiplayer profile remains bounded | Windows and Linux loopback Development packages cover revisioned regions, bilateral collision readiness, live edits, late join and reconnect. Multihost audience policy, faster or larger possessed actors beyond the measured envelope, and sustained world-scale edit churn remain open. |
| Mixed visual LOD and Studio interaction need wider qualification | The guarded opt-in path passed native Windows Vulkan camera sweeps and a bounded fine restore. EditorHost brush authority and headless Studio controls passed. The full pinned WinUI workflow and simultaneous multi-view performance remain open. |

[Terrain campaign ledger](devdocs/Validation/TerrainCampaign.md)

The native Offline Player could report walking speed while making almost no
progress across flat terrain or a Part on very short frames. The unified
candidate applies the first collision-tested capsule step at those frame
durations. The physics regression covers accumulated travel and wall blocking.

## Foundation 10B development entries

The November 24 strategic reconciliation at `0195d658d` records the original
observations. These dispositions apply to the 10B development branch.
[Qualification record](devdocs/Validation/Foundation10BDeveloperRuntime.md)
[Independent promotion review](devdocs/Validation/Foundation10BIndependentReview.md)

| Review issue | Implementation and qualification |
| --- | --- |
| KI-LUAU-001, Instance keys | The development branch interns wrappers. The independent review candidate also makes detached equality side-effect free. Windows Foundation tests cover both, and GameSession tests at `0ea0b4a04` verified the replicated Player as a dictionary key across callbacks. |
| KI-NET-001, Player addressing | Implemented and covered on the development branch. Player targeting and explicit submission outcomes use the server's current session mapping. The two-client session and real-GNS Relay cases passed at `0ea0b4a04`. |
| KI-LUAU-002, execution budget | Outer gameplay expiry stays latched at VM safepoints. On the runtime scheduling branch, [task service](src/scripting/TaskScheduler.cpp) bounds due and deferred queue examinations together. A self-replenishing chain previously ran 70,000 callbacks in one turn with only one entry pending. [Tests](tests/RuntimeSchedulingTests.cpp) cover spillover and progress of roots and effects. Whole-frame work including roots and signals, native interruption, VM allocation limits and general continuation retirement remain open. |
| Reliable remote callback order | Resolved on the independent 10B candidate at `39b747402`. Per-peer FIFOs keep their ordering across pump exhaustion and the outbound dependency queue preserves same-stream event and request order. Permanent regressions cover reentry, retirement, sustained saturation, simulated delivery and two-client GNS. |

Public multiplayer package confidentiality remains a separate release gate.
The accepted older unified private candidate uses a dedicated Terrain handshake.
The creator candidate adds authenticated spatial admission and a narrow managed
Dedicated Server package path with complete audience-checked Terrain closures;
its installed and physical qualification scope is recorded above.

## Team Create Foundation 1

- The private loopback candidate uses bounded journal delivery and a fresh
  Studio snapshot when edits arrive. Large graphs, sustained collaborative
  editing, and physical multi-host recovery require qualification. The
  two-window WinUI fixture passed private loopback reconnect and draft recovery.
- The project lease covers Team Create brokers. Keep the project closed in
  independent offline editors during the experiment to avoid overlapping
  saves.
- Coordinated schema reconstruction, resource publication, remote viewport,
  per-editor Play, and hosted admission remain future work. See the
  [Team Create authority decision](docs/adr/D05-private-team-authoring.md).

## Runtime Distribution 1 development entries

Format 4 adds mixed representations, publisher signing and provisioned key
access on the development candidate. Native Windows and Linux package
qualification, measured gameplay overhead and the combined Foundation 10A
public delivery gate remain open. Exact Studio pairing is also pending.
[Native qualification record](devdocs/Validation/RuntimeDistributionFoundation1.md)

### Standard Release requires matching tools and runtime templates

**Migration required.** [Standard Release](devdocs/Validation/StandardRelease.md)
now compiles eligible game scripts at O0 with minimal diagnostics even in
older projects. Install the matching SDK and Studio. Projects that require
readable PreRun, legacy snapshots or readable policy rules need an explicit
Source export or a project update. Save and reopen legacy projects before
exporting a network pair. Keep the entire installation together during updates
and rollback. Unsigned Windows x64 templates are the current qualification
target. Post-export executable signing and macOS Standard are pending.
An internal SDK can build for local testing. Follow the [distribution requirements](devdocs/Validation/RuntimeReleaseLicensing.md)
before sharing any package.

**Existing saves.** An older managed package could base strict compatibility
on a snapshot that omitted compiled gameplay code. New undeclared compiled
worlds use the full gameplay digest captured before stripping. Recheck the
original and updated package with the [world compatibility procedure](docs/adr/WorldSaveCompatibility.md).
An old stripped fingerprint alone cannot prove a safe upgrade.

### Packaging fixture on longer Windows temporary paths

**Resolved locally in the test.** The prepared texture case in
`gargantuan_packaging` could exceed the native 240-character staging limit
before it reached the asset assertions. The same Windows Release binary
failed under a 39-character temporary root and passed under a 26-character
root. Compacting the test workspace name let the full test pass under the
original root. Production path limits and collision checks remain intact.

## Foundation 11 persistence entries

| Issue | Disposition |
| --- | --- |
| Game scripts lack access to Node DataStore | The Foundation 11 candidate adds a server-only Engine API, a native Node adapter, and local development providers. The qualification record tracks separate Engine, Node and Studio evidence. |
| A write can commit before its acknowledgement is lost | The public outcome is `UnknownOutcome`. The sample reconciles a record-local reward marker without retrying an uncertain mutation. General mutation idempotency remains open. |
| DocumentStore query scans and decodes candidates | Open. PostgreSQL caps candidate collections. Engine's bounded pages constrain the reply. Indexed query pushdown requires proven result, order and cursor parity. |
| A GameSession Player lacks a production authenticated profile key | Open. Runtime and transport IDs are unsuitable for persistent accounts. Verified provider identity must be bound before gameplay admission, then exposed as an opaque server-side profile key. |

See the [Foundation 11 qualification and handoffs](devdocs/Validation/Foundation11Persistence.md).

## KI-ANIM-001: Preview capture can reject a resized frame

- Status: Resolved on the Advanced Creator branch; headless, native GPU and Studio resize-stage verification passed 2026-11-16.
- Area: Disposable Animation Preview publication and offscreen renderer resize.
- Evidence: The E3 Studio GUI captured at 790x251, then received `RequestRejected`
  after requesting 790x471. `EditorViewportRenderer::Resize` recreates targets
  and clears its RenderProjection, while the preview previously continued
  publishing an incremental frame based on the retired projection identity.

The correction requests a complete publication whenever preview
dimensions change and records the dimensions only after publication succeeds.
A headless publication regression and public GPU 320x240→320x420→320x240
capture regression cover the specific contract. The public E3 probe reports
`Render projection rejects a stale or out-of-order publication`; the test-only
`a02382b0` GPU run fails there and corrected `eb66ea51` passes both directions.
Studio E5 with runtime code `189b74fe` also passes repeated reads, camera change,
resize and restoration while preserving the saved project. Its later reload
readiness check fails separately because it expects the old revision 3 instead
of the correctly reopened revision 1. That failed overall run remains retained;
complete campaign and final paired GUI qualification are separate gates.

## KI-CHR-001: Replicated Character templates can desynchronize GCHR epochs

- Status: Resolved on the Advanced Creator branch; focused native and packaged-runtime verification passed 2026-11-16.
- Area: Client Character materialization and authoritative action presentation.
- Evidence: Packaged Wisp runs accepted `CreatorLunge` and applied server root
  motion, but had no client presentation or `ActionEnded`. The bounded
  `ACND25d0000000` diagnostic received an active state for Character `51:1` at
  server epoch 2 while the client expected epoch 3 after also materializing the
  saved `ReplicatedStorage` Character template `21:1`; the entire frame was
  dropped. The first failed run `ACNET25c5000000` remains historical evidence.

The earlier registration correction retains every bounded client definition for
authoritative validation and gates only speculative preaccept prediction on
`Predictable`. The materialization correction applies the server relevance
policy to client GCHR membership: replicated-service templates remain in the
structural graph but do not advance the runtime Character epoch.

The test-only `06abcbc6` reproduces the epoch mismatch and missing semantic end.
Fixed runtime source `62022dc5` passes that template case and eight focused
native checks, including the ordinary predictable/nonpredictable session
coverage. Its fresh packaged Wisp run `ACND25d5000000` completes three accepted
and ended actions, reports three presentations and stops, rejects the denied
action, and clips the third server-admitted lunge to X=2.505. Player and server
exit zero; the checked Job retires normally with zero active processes. The
existing network proof parser validates the retained source/content and ordered
markers. This resolves the defect; complete campaign CI, final paired Studio
GUI and performance qualification remain separate gates. Original failures and
diagnostic receipts remain immutable.

## KI-RND-002: Invalid asset-mesh change tails can leave publisher work pending

- Status: Open; pre-existing on main before Renderer Foundation 3.
- Area: Non-authoritative RenderPublisher asset-mesh change validation/recovery.
- Source: `src/render/RenderPublisher.cpp`, `SetAssetMeshChanges`.

The method validates and mutates its mesh map and pending lists in one loop.
A valid mesh followed by an out-of-range mesh index throws after the first
mesh has already entered both structures. A corrected immediate retry then
hits the one-coherent-change-set guard; a full publication can expose the
accepted prefix of the rejected set. Main's DataModel authority is unaffected,
but the consumer's failure/retry behavior is not atomic. AssetService callers
normally supply validated data; no malformed production input is demonstrated
by this static review. The affected code predates this integration (August 23
and August 29 commits) and is not a squash regression.

Resolution requires staging/validating the complete replacement before a
nonthrowing commit, with invalid-tail, retry, allocation-failure and full-resync
tests. Keep this separate from the source-preserving foundation consolidation.

## KI-RUN-001: Dense authoritative mutation remains a CPU scalability ceiling

- Status: Verified measured limitation; bounded Runtime 6 integration qualified.
- Area: Ordinary Part mutation, synchronous signals, journal and publication.
- Evidence: [Runtime Foundation 6 qualification](devdocs/Validation/RuntimeFoundation6Qualification.md).

The measured core reduces 50K dense publication from 84.203 to 53.352 ms and
the setter/publication/projection stage sum from 192.806 to 166.031 ms on its
host, while setter time regresses 98.797 to 103.150 ms. This does not qualify
50K independently moving objects at a game frame budget. Typed CFrame encoding
alone has no broad stage or allocation win. Signal fast-path and registration
dirty-cache experiments are rejected after complete-path comparisons. The full
compact physics representation is rejected on control/lifecycle cost; the
selective readback alternative has consistent large-sparse Windows/Linux gains
and is included pending final combined-source qualification. Its density-limit
case is neutral and it does not improve every full-frame tail. Retain exact
synchronous observer/journal semantics and
conservative fallbacks while resolving these measured costs. Full integrated
Windows, Linux/sanitizer and applicable physical GPU gates remain separate from
the completed focused Windows comparisons. Physical RX 7900 XT ordinary drawing
also shows a dense ceiling: publication improves from 48.436 to 40.892 ms, but
50K dense mutation-to-completion wall time changes from 153.801 to 156.665 ms.
The 10K dense and 50K sparse fixtures improve; this is not a universal frame win.

The rooted 512-object, 32-simulated-peer gameplay replay also exposes a shared
load/reload service ceiling: five of eight processes per arm miss the existing
250 ms Event-ACK gap target. Content, Remote completion and service accounting
remain correct. Atomic admission, server selection and client replica apply
produce large Main intervals on both sources. This does not establish an R6
regression or qualify gameplay timing; activation and replica-apply bursts must
remain part of complete-path capacity evaluation.

## KI-RND-001: Optional instancing has workload-dependent CPU and frame tails

- Status: Verified experimental limitation; ordinary drawing remains default.
- Area: `src/render/passes/OpaquePass.cpp`, instance record/update preparation.
- Evidence: [Foundation 5 qualification](devdocs/Validation/RendererFoundation5Qualification.md).

Final same-binary physical A/B/B/A controls reduce static 50K resident-mesh fixture draws to 98
and improve submission on both adapters. Fully dynamic 50K frame P95 worsens on
both; AMD half-culled and several fallback cases also regress. Neither draw
reduction nor an isolated cache microprobe establishes universal performance.
Keep native instancing opt-in with conservative fallback. Default promotion
requires a revised candidate/update path that preserves exact ordering and
lifetime gates and independently improves the affected native frame tails.

The Runtime 6 real-Part probe exposed an additional eligibility gap: built-in
GPU meshes lacked immutable position bounds, so ordinary Parts could not enter
the optional instance path. The correction derives bounds from uploaded vertices.
The combined 544e physical RX 7900 XT run passes real Block/Ball/Cylinder draw,
pixel parity and per-Part visible-update gates, plus all 16 mode-comparison
processes. The 10K dense path regresses and 50K dense draw/wait P99 rises from
44.661 to 53.456 ms. Its 50K scene still has 50,100 total draws, including
50,000 individual shadow casters and 98 instanced opaque batches. Keep this
mode opt-in; GTX real-Part coverage remains unavailable under the shared
worker's other active lease. The historical resident-mesh fixture does not
establish this real-Part coverage or total live-scene draw count.

## KI-PHY-001: Legacy WeldConstraint does not capture endpoint offsets

- Status: Verified inherited limitation; unchanged by the physics expansion.
- Area: `WeldConstraint::GetPhysicsConstraint` and the native Weld creation path.

The legacy Weld supplies identity local frames rather than the relative authored
endpoint frames. It consequently joins centers and does not preserve initial
separation, despite the older class description. The campaign's equal-source
baseline uses a noncolliding coincident weld assembly and verifies its actual
behavior. Use `JointConstraint` with explicit Attachment frames for new authored
mechanisms. Correcting legacy Weld requires a separate compatibility decision,
offset-preservation fixtures and persistence/lifecycle qualification.

## KI-PHY-002: Native break thresholds exclude axial servo spring load

- Status: Verified pinned-backend measurement limitation.
- Area: Box3D `joint.c::b3GetJointReaction`, native JointConstraint threshold events.

The pinned backend omits `springImpulse` from a slider's axial reaction force
and a hinge's axial reaction torque. BreakForce/BreakTorque use those native
reported reactions, so they are not total position-servo overload fuses. A
spring-only regression records motion without threshold events; ordinary loaded
distance, weld and motor/support breakage remain separate mandatory fixtures.
No vendor solver or reaction correction is claimed. See
[the constraint contract](devdocs/CurrentArchitecture/PhysicsFoundationConstraints.md).

## KI-PHY-003: Advanced physical workloads retain explicit qualification limits

The mechanical foundation adds native servo tuning, reaction-threshold breakage,
rigid cloth targets, area-based wind and Box buoyancy. Dedicated ropes,
self-collision, tearing, two-way soft/rigid feedback, arbitrary-shape displaced
volume, fluid sleep optimization, dedicated Studio force/limit visualization and
real networked vehicle driving remain outside the implemented/qualified scope.
The fluid path admits 128 boxes and 1,024 samples per step. A level box uses
four distinct X/Z stations by default. `UseBuoyancyColumns` gives a hull
eight stations and integrates submerged depth and moments. Short waves,
clipping and partial coverage at a shore remain approximate even with exact
point heights. [Water](devdocs/CurrentArchitecture/WaterSurface.md) supports
bounded rectangles with an optional fixed or single exposed terrain floor.
Ambiguous columns and missing coverage suppress local water and withhold
fluid support for affected hulls. Terrain scans are bounded and synchronous.
Underground connectivity, synchronized network phase and large-ship
displacement remain unqualified. The existing SDL Cylinder render
provider still selects Block geometry despite corrected native cylinder collision.
Simulated structural/pose transport does not establish physical GNS, prediction,
internet latency or cross-platform vehicle behavior. See
[the source-backed inventory](devdocs/CurrentArchitecture/AdvancedPhysicsMechanicalFoundation.md)
and the campaign's exact-source validation receipt for what was actually run.

## KI-3M-001: Packaged mesh coarse bounds need conservative geometry metadata

- Status: Fix implemented in integration PR16; exact-source qualification is recorded in the cross-foundation report.
- Area: Package partition bounds / trusted spatial demand.
- Relevant code: `src/packaging/PackageBuilder.cpp::InspectSerializedSubtree` and
  `src/render/RenderPublisher.cpp::ExtractMeshPart`.

At the pinned PR15 source, package partition inspection derives a transformed
`abs(Size) * 0.5` box.
MeshPart rendering uses canonical mesh positions transformed by `CFrame * Size`;
Size is a scale and does not normalize mesh coordinates into that box. Mesh
coordinates outside +/-0.5 can therefore extend beyond the generated package
CoarseBounds. A focus near that extended geometry can miss the content unit in
an indexed demand query. This is independent of collision artifact/shape semantics.

The required integration contract is a conservative per-unit PackageCoarseBounds
covering actual transformed geometry, derived from verified asset-local bounds
when the writer has mesh metadata. Until that metadata is available, affected
units need trusted critical demand or fully resident composition. Foundation 3M
consumes authored bounds and cannot infer missing geometry by scanning payloads,
changing Asset 2B collision contracts, or injecting ghost runtime projections.

The isolated `ResidencySpatialMetadata` v1 native consumer can compare a supplied
sorted package/key/digest/space/AABB proof with a validated manifest and report
missing or underbounded units. It does not provide the geometry calculation,
package-writer integration or qualified metadata producer. The supplied unit
aggregate must already be transformed into manifest package-space coordinates;
a mesh-local bound cannot replace it. At the pinned PR15 source, the issue
remained open even when a detached compatibility fixture passed.

Closure required a separately scoped package/asset metadata correction and a
non-normalized imported/generated mesh regression; PR15's scale receipt does
not certify this integration.

The [cross-foundation candidate](devdocs/CurrentArchitecture/CrossFoundationPackageSpatialIntegration.md)
now derives supported static unit aggregates from exact canonical Mesh and
Collision artifacts plus inherited Box coverage, retaining unsupported whole
subtrees in bootstrap. Build and full Validate/Load rederive and bind the proof
to verified bytes; a consistently rehashed historical underbound is a regression
case. Geometry-aware standalone MeshPart relevance is separately included.
Actual Windows package/provider/physics/render/peer fixtures now exercise this
correction, including offset imported/generated geometry and consistently
rehashed historical underbounds. The [qualification report](devdocs/Validation/CrossFoundationQualification.md)
and [draft PR16](https://github.com/gmoddev/gargantuan/pull/16) record exact-source
results and closure status. This entry continues to describe the pinned PR15
defect; earlier PR13/PR15 qualification is not promoted to the integration.

## KI-2B-001: Dense mesh rigid contacts can reach Box3D's candidate cap

- Status: Corrected in PR14's bounded native chunk policy; exact local evidence
  and final-head hosted qualification are tracked in the follow-up report.
- Area: Native rigid-contact projection for admitted static triangle meshes.
- Relevant code: pinned Box3D `src/mesh_contact.c`,
  `src/physics/Box3DPhysicsBackend.cpp`.
- Evidence: [KI-2B-001 correction and qualification](devdocs/Validation/DenseMeshContactKI2B001.md).

The pinned backend gathers at most 256 triangles per local rigid-contact query
and processes that subset. Reaching the cap emits a warning once per process;
it is not a per-asset admission rejection or a neutral truncation diagnostic.
The prior single-shape projection could therefore omit rigid contacts. The Source13
2048-triangle Windows stress fixture reaches the cap and produces contacts, but
does not prove a missed contact or complete coverage. Rays and mover queries have
separate paths and evidence. Canonical collision artifacts remain valid,
backend-neutral data; their triangle limit is not this local query limit.

The 300-decoy/one-support regression reproduces the miss on the old Windows and
Linux runtimes, while the corrected runtime contacts the support. Each native
shape now contains at most 255 triangles, retaining global edge adjacency.
Per-world native shape and byte bounds, staged rollback, shared residency and
neutral seam events are tested. The allocator alignment defect exposed by this
path is corrected in a hash-checked private vendor build copy. This closes the
candidate-omission mechanism within the qualified policy; it does not remove
the independent solver, event/query bounds or dynamic-concave limitation.

## KI-011: Soft-body stale-work fixture used an unproven in-flight premise

- Status: Corrected with deterministic admission/pre-merge barriers; targeted
  serial and concurrent Windows qualification passes. No production identity
  defect established. Subsequent hosted qualification remains independently required.
- Area: `tests/SoftBodyPhysicsTests.cpp`, destroy/reuse while work is in flight.
- Evidence: [LUI input composition qualification](devdocs/CurrentArchitecture/LuiInputIntegration.md).
  Follow-up: [deterministic lifecycle qualification](devdocs/Validation/ki011-20261103/README.md).

The Windows MSVC 19.44 integrated 82-test run failed the stale-in-flight
destroy/reuse assertion. One isolated repetition of the identical binary passed.
The original fixture spins up to 1000 yields, then sleeps 2 ms without asserting
that an in-flight step was observed before mutation. A missed premise is a
source-backed hypothesis, not an excuse to waive the generation-safety assertion.
The recorded failure did not capture its exact internal interleaving.

The controlled reproduction now holds Step immediately after admission and proves
that `HasInFlightStep=true` can coexist with no captured old body. Destroy/reuse
then correctly produces zero stale results while retaining generation safety;
the original stale-count assertion would falsely fail. The corrected lifecycle
cases instead hold completed real solver jobs before merge, mutate the captured
body, and retain the stale-result assertion plus empty-publication and unchanged
replacement-state checks. Serial and two concurrent processes pass. Bounded
barriers release and join on failure. The ordinary factory installs no hooks;
solver arithmetic and generation/revision validation are unchanged. This
correction does not turn the original full-suite result into a clean 82/82 run.

## KI-010: PreRun deadline interrupt can recurse during GC error construction

- Status: Corrected in the PreRun authoring candidate; focused validation and
  required hosted CI are tracked with that candidate.
- Area: PreRun VM deadline enforcement.

The old callback called `lua_break` from GC safepoints. Pinned Luau rejects a
break across that C boundary; constructing the error can allocate, enter GC and
re-enter the same expired interrupt until native stack overflow. A Release
debugger trace and link map established the repeated Interrupt → lua_break →
luaG_runerrorL → pusherror → lua_pushstring → luaC_step cycle.

The callback now skips GC callbacks and aborts at an ordinary VM safepoint using
an allocation-free native cancellation tag. Pinned Luau does not catch this tag
as a script error; the outer native boundary discards the disposable VM and emits
the bounded diagnostic. `pcall`, `xpcall` and metamethods cannot catch the deadline
and continue. Source, time
(250 ms) and memory (16 MiB) bounds remain unchanged. Allocation-churn timeout
regressions require a diagnostic with no active-schema publication. See
[PreRun authoring](devdocs/CurrentArchitecture/PreRunAuthoring.md).

## Originating Studio KI-008: camera-dependent geometry slicing

- Status: Corrected for the reproduced Engine fixture; native Studio requalification remains separate.
- Area: SDL scene depth and camera projection
- Evidence: [Engine depth qualification](devdocs/Validation/RendererDepthKI008.md)

D16 scene depth collapsed separated surface depths into equal bins. The scene
attachment/pipeline now use checked D32, and camera producers explicitly map
near/far to zero/one to match SDL. The 36-case raw-frame fixture and saved-project
EditorHost probe have zero missing interior pixels. This does not claim arbitrary
distant sub-unit separation or resolve separate viewport input-latency reports.
See the receipt and final-source CI checks before merging; Studio is unchanged.

## KI-009: Concrete inherited defaults and authoritative reset

- Status: Resolved on 2026-09-18 for the supported native reset surface;
  concrete defaults and production reset are implemented and qualified.
- Priority: Medium.
- Area: Runtime schema / native class construction / EditorHost Properties defaults.
- Relevant code: `tools/classgen.luau`, `src/classes/TextLabel.cpp`,
  `src/classes/ImageLabel.cpp`, `src/classes/TextBox.cpp`,
  `src/classes/TextButton.cpp`, `src/classes/ScrollingFrame.cpp`,
  `src/classes/InstanceProperties.cpp::ResetPropertyToDefault`,
  `src/editor/EditorSchemaDiscovery.cpp::GetEditorSchema`.
- Architecture:
  [Concrete-class property defaults](devdocs/FutureArchitecture/ConcreteClassPropertyDefaults.md).

At the property-batch baseline, several concrete GUI classes directly assigned inherited generated backing members
during construction. Those authored initial values can differ from the declaring
`InstanceProperty::Unmodified` value that EditorHost currently exposes as
`Default`. For example, a fresh `TextLabel` has
`BackgroundTransparency = 1` while `GuiObject` declares `0`;
the baseline `Instance::ResetPropertyToDefault` restored `0`.

The baseline mismatch also affected TextBox, TextButton, ImageLabel and
ScrollingFrame constructor assignments. Those persistent defaults now use
generated initialization and matching sparse schema overrides.
Transient/read-only initialization such as `GuiState` and
`Workspace.CurrentCamera` is a separate construction concern. Native
persistence currently serializes all saved writable values, so this is not a
save/reopen loss defect.

`ResetPropertyToDefault` now consumes the effective concrete default through
ordinary wire mutation. Editor single reset uses SetProperty and multi-reset
uses one existing SetPropertyBatch with per-target defaults. See the
[reset contract](devdocs/CurrentArchitecture/AuthoritativePropertyResetToDefault.md)
and [qualification receipt](devdocs/Validation/AuthoritativePropertyResetToDefault.md).

The concrete-default foundation now moves the 16 persistent GUI assignments into
one typed classgen declaration, generates construction and sparse schema
overrides, and exposes effective resolution in schema discovery v7. See the
[qualification receipt](devdocs/Validation/ConcreteClassPropertyDefaults.md).
The foundation passed 179 construction/schema property cases and 15
persistence/Clone scenarios on MSVC Release and Linux ASan/UBSan/LSan. Reset
qualification now also passes 20 native cases, single authoring history/replay,
four selection modes, 256 per-target resets and 257-write rejection, with normal
journal/replication and atomic prepared Undo/Redo. Full hosted Windows 60/60 and
Linux sanitizer 52/52 gates pass on the implementation revision recorded in the
reset receipt. Explicit v7 discovery preserves parameterless v6 ordinary editing.
Contextual, custom and other unsupported cases remain excluded as documented;
Studio reset controls are the next separate task.

## KI-008: JSON tree cleanup can allocate during memory-exhaustion unwinding

- Status: Open outside the prepared-property primitive; avoided by that primitive.
- Priority: Medium.
- Area: Serialization under sustained allocation failure.
- Relevant code: `src/runtime/WireCodec.cpp::MeasureWireValueJsonBytes`,
  `vendor/json/include/nlohmann/json.hpp::json_value::destroy`.

Prepared-property qualification on MSVC Release exposed process termination at
preparation allocation index 7 when JSON-based byte measurement ran with all
subsequent allocations rejected. The vendored JSON tree destructor builds a
heap-backed traversal stack, so cleanup can itself allocate while unwinding.
This happened before the authoritative boundary; no prepared batch committed.

The prepared primitive now uses allocation-free conservative closed-WireValue
size accounting and passes sustained preparation-failure sweeps. General JSON
serialization remains unchanged in this task. Resolving this broader issue
requires a separate allocation-failure contract and qualification of JSON
construction, cleanup, and error formatting; ordinary exception catches alone
do not establish recovery under sustained exhaustion. See the
[prepared-property evidence](devdocs/CurrentArchitecture/PreparedPropertyCommitValidation.md).

## KI-002: Box3D diagnostics are not integrated with engine logging

- Status: Open
- Priority: Low
- Area: Physics observability
- Upstream reference: [teamfireworks/gargantuan commit `7a38dd9`](https://github.com/teamfireworks/gargantuan/commit/7a38dd9e188d25f784264ff0000e69dd4c7e63b1)
- Relevant code:
  - `include/gargantuan/Log.hpp`
  - `src/Log.cpp`
  - `src/Main.cpp`

Box3D warnings currently bypass Gargantuan's structured logging categories.
This makes physics failures and performance warnings harder to diagnose.

Resolution requires forwarding `b3SetLogFcn` through a clearly named
Physics/Box3D logging category, preserving pretty and JSON output behavior, and
verifying that representative Box3D warnings are emitted once at the intended
severity. The upstream abbreviated `B3D` category should be adapted to the
repository's subsystem-oriented logging convention rather than copied verbatim.

## KI-005: Instance has no pre-removal DescendantRemoving lifecycle signal

- Status: Open
- Priority: Low
- Area: Luau Instance lifecycle API
- Relevant code:
  - `assets/classes/Instance.luau`
  - `include/gargantuan/classes/generated/Instance.hpp`
  - `src/classes/InstanceHierarchy.cpp`

The current hierarchy API exposes `DescendantRemoved` after removal, but no
`DescendantRemoving` signal for observers that need to inspect the prior
hierarchy state. This is an API-completeness gap, not a correctness defect: the
engine does not currently promise the missing signal.

Resolution requires deciding whether both pre- and post-removal descendant
signals belong in the supported lifecycle surface. If adopted, define exact
ordering, parent/hierarchy visibility during the callback, reparent versus
Destroy behavior, subtree ordering, and reentrancy rules before adding the
schema declaration, native signal, and tests.

## KI-007: Soft-reference replacement can invalidate a structural removal frame

- Status: Resolved and validated (2026-09-11); published on `foundation/3l-content-availability` in `36d4eb668` (not merged).
- Priority: High.
- Area: Server replication reference-fixup completeness / journal ordering.
- Relevant code: `src/network/ReplicationCoordinator.cpp`,
  `tests/ReplicationRelevanceTests.cpp::TestSoftReferenceReplacementBeforeLeave`.
- Evidence: [3L.3 validation ledger](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md).

A client has accepted Character.RootPart -> A. The server destroys A and changes
RootPart to fresh B, which is not Known or Desired for this peer. Servicing the
pending structural removal before the property journal emits no nil update:
the current-value predicate tests B against Leaving, overlooking the client's
old edge to A. Client snapshot preflight rejects the frame with
`Snapshot reference is outside the receiving scope`. The failure reproduces
with the original full-property loops, not only the withdrawn reference-index
candidate. The original failing checkpoint is retained as historical evidence.
No client validation was weakened.

The correction records accepted native reference values alongside existing
accepted ancestry. Structural removal derives required clear/replacement work
from those old edges, including Known referrers no longer Desired. A complete
clear/removal group is charged to the existing 3J allowance; incomplete groups
defer and genuinely oversized groups follow the existing failure policy. Soft
referrers that are themselves leaving may progress independently. Only accepted
frames update metadata/Known, and full identities preserve lifecycle safety.

Correctness-only v5 passes MSVC 6/6 and Clang 19 ASan/UBSan/LSan 7/7 with leak
detection, plus the original regression, ten-scenario matrix, 90 physics cases
and unchanged 500-peer convergence/acquisition/admission/8,192-cap checks.
Unknown/known replacement, nil, same-progression Enter, multiple reference fields,
destroy during preparation, fresh identity, disconnect and byte-budget rejection
are covered. Deliberately dangling frames remain rejected by client preflight.
This closes the ordering defect, not general planning work or Foundation health.

<a id="ki-006-content-coupled-gameplay-latency-exceeds-the-3l2-readiness-envelope"></a>
<a id="ki-006-remaining-real-client-and-physical-recipient-service-qualification"></a>

## KI-006: Remaining physical pooled-service qualification

- Status: **CLOSED for core correctness (2026-10-21); physical/provider certification DEFERRED.**

**2026-10-21 — Revised mandatory predicates qualified; core closure recorded.**
D03 now adopts `POOLED_CORRECTNESS_V1`: timing thresholds remain visible nonfatal
targets. Exact native/ACK/reference ownership, FIFO, bounded resources, wire/credit
conservation, safe backpressure, security, causal recovery and algorithmic fairness
stay mandatory. The four native leases, independent retention and21/3-under24
DATA arbitration are retained. Physical/provider deployment certification is
deferred and explicitly unqualified, rather than a core-completion prerequisite.
The [current acceptance scope](tests/Foundation3LFinalAcceptance.md#current-core-contract--2026-10-20)
requires correctness preflights and all three exact-source CI jobs/five complete
Release workloads. The [final receipt](tests/Foundation3LCoreAcceptance20261021.json)
is PASS on execution source `b420a7fd1567632b376760e65fc71386c9bddcf4`, replayed
by analyzer `70088e119e5f4f68cb030035d025d5068da63240`: Windows97/97,
Linux53/53, GNS11/11 and all five workloads complete with zero correctness
failures. The standard pooled composition is qualified, including exact
bootstrap native-lease return before independent ACK retirement.
**KI-006 CLOSED / core Foundation3L COMPLETE.** No remaining mandatory core
correctness blocker or impossible core invariant is demonstrated.
Historical failures below are unchanged; no latency-outlier attribution or
physical performance campaign is required by this core closeout.

### Historical KI-006 checkpoints — original verdicts and source scopes retained

**2026-10-20 — Native DATA arbitration implemented; qualification pending.**
The trusted default-off native candidate now selects protected unique ordinary
DATA separately from positive retained retry DATA in the pinned GNS collector.
It subdivides the existing24-MiB/s residual wire allocation into21+3MiB/s beneath
the original parent rate and one-packet burst,
preserves reliable FIFO/reference ownership, and bounds eligible retry selection
by a seven-protected-packet quantum. The worker preserves partial positive bytes
for charging without certifying packet/unique completion. The deterministic
split/parent example is38462us; the original66646-us failure remains unchanged.
Focused Windows native selection, worker and pending-owner tests now pass,
including31 retained producers (38819us with synthetic actor opportunities),
all31 retry service opportunities, two protected origins, FIFO, partial-positive
charging and terminal generations. Pending/native-rate-blocked requests suspend
without losing age; the paused-native-result regression proves they cannot hold
other peers' ready turns. These do not qualify actual actor/OS service;
hosted qualification and execution attribution remain required.
The original Windows267649-us preceding client poll is unattributed. A scoped
Main-poll observer retains the first fault's callsites without enabling broad
native tracing. No deadline, profile or reader migration is made. See the
[implementation and attribution scope](docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md#native-data-arbitration-implementation--2026-10-20-qualification-pending).
**Activation BLOCKED; KI-006 OPEN; Foundation3L NOT_COMPLETE; PR6 draft.**

**2026-10-20 — Capacity/ACK implementation retained; activation BLOCKED on ordinary DATA service.**
The opt-in native candidate separates four send leases and their funding from
G/peer,32G global exact ACK retention. Production admission/feedback regressions
cover all32 groups before any ACK, ninth-group admission, repeated healthy work
beside31 holders, incomplete receipts, exact boundaries and lifecycle/resource
conservation. The standard factory remains V1; the candidate reports not latency
compatible and is rejected when latency compatibility is required.

A new deterministic counterexample through the actual shared24-MiB/s wire
pacer finishes a protected20480B ordinary message at66646us against50000us,
after a legal37324-us structural prefix and fair rotation with31 retained retry
flows. Positive packet charges conserve and retry bytes stay below31G. This is
a permitted-service model, not a measured GNS/OS trace or a universal platform
limit. Simply retaining DATA pacing between waves does not preserve ordinary
first-send service; leaving it off does not preserve candidate retry funding.
The missing correction is native protected-first-send/retained-retry arbitration
with reliability/ordering, reference and eventual-retry proofs. No speculative
transport scheduling rewrite or deadline/rate adjustment follows.
See [the implementation and exact blocker](docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md#capacity-separation-implementation-checkpoint--2026-10-20-partial--blocked).
V1 health/readers, historical recovery and the original164.511-ms Local32 FAIL
remain unchanged. No new physical campaign, release or merge occurs.
**KI-006 OPEN; Foundation3L BLOCKED/NOT_COMPLETE; PR6 draft.**

**2026-10-19 — Authorized D03 revision BLOCKED on shared ACK-owned resources.**
Removing the150-ms turnover failure cannot preserve independent healthy-peer
progress: four exact ACK-owned grants can indefinitely exclude28 otherwise
ready peers. The existing production regression already covers that schedule.
Returning only a hypothetical native-send slot would also be insufficient:
`FundedRoom` continues charging outstanding ACK debt; after eight maximum
unretired groups, only190054B remains, below another524288B group. This is
source-backed arithmetic, not a new physical observation.

The smallest complete architecture path separates native-send capacity and
funding from exact ACK-retained resources, with ownership/conservation and
healthy-peer fairness proofs. The existing synchronous terminal path's250-ms
wait/fail-stop outcome is not a bounded healthy-progress substitute for
Main100ms. No replacement timeout or fairness number is justified or adopted.
See [the bounded revision review](docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md#authorized-revision-review--2026-10-19-blocked-on-healthy-peer-progress).
Current HYBRID V1 health/readers and the original Local32 FAIL remain unchanged.
No production correction, new physical campaign or qualifier layer is added.
**KI-006 OPEN; Foundation3L BLOCKED/NOT_COMPLETE; PR6 draft.**

**2026-10-16 — Final bounded Local32 FAIL: exact turnover, architecture decision.**
Native source `f30e80bacda8d06fa5969c4ac0bfc527cea91aff` and qualifier
`cf45f55a88ca8bc124a90b979962939abfa02817` pass their eight and six original
hosted jobs respectively. Fresh same-source four-client prerequisite
`5c94df6a-3836-47d3-8a99-5bb80fcf0d6a` passes whole replay. The one fresh
Local32 run `7efff6f1-8d59-4fa8-8cef-c1f27cfa9b80` fails before full acceptance.
Its persistent first fault is peer15:1/token2545:442850B, turnover164.511ms
against150ms. Native first-send is193us and BODY completion24.319ms; Main
opportunity15.738ms passes. Invalid/backward flags are clear. Independent OS
analysis finds no long runnable Main/actor starvation; the remaining140.192ms
after native completion cannot be assigned among ACK delivery/processing,
reference retention and feedback reconciliation. No production correction or
unavoidable platform limit is demonstrated. Observer overhead is unmeasured.

**Recommendation: REVISE D03; classification NOT DEMONSTRABLY GUARANTEED.**
This is a recommendation, not an adopted relaxation: all hard gates remain
fatal. Replacing combined turnover requires independent fairness/liveness and
resource proofs, including re-establishing1181.25ms admission if its seven
turnovers premise changes. Failed evidence is hash-closed and owned cleanup is
verified. No retry or Node32 follows. See [final attribution and ranked
decision](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#32-final-bounded-local32-attribution-and-architecture-decision-2026-10-16).
**KI-006 OPEN; Foundation3L NOT_COMPLETE; PR6 draft; no3M or merge.**

**2026-10-15 — First-fault native preflight PASS; physical qualification pending.**
The authorized continuation adds one persistent pre-rejection execution record
and bounded correlation through the existing GNS/scheduler diagnostics. It
does not change D03, admission, gameplay, ownership or recovery. Exact predicate,
obligation, clocks and host stage must be measured in one fresh Local32 attempt
after deterministic/native/CI preflights. Existing failures are not relabeled.
Execution source `f30e80bacda8d06fa5969c4ac0bfc527cea91aff` passes all23
affected native tests,45 scheduler tests, actual endpoint tests, both recovery
script cases, execution capture and aggregate32 preflight. One synthetic
recorder control passes READY/owned stop with zero reported loss; it launches
no gameplay and validates no fault certificate. Hosted CI, fresh four-client
prerequisite and the authorized Local32 attempt remain pending. See
[ownership section31](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#31-first-d03-fault-persistence-and-bounded-scheduling-correlation).
Both archived native/quote trees are restored to their identical C: paths with
full byte/metadata verification; original D: archives remain intact (restore
receipt `801403baf77f783004a3b44ddef884cb0ffb6145998287f00157a6157c9f9007`).
The earlier dormant-state prohibition is discharged for those verified trees.
**KI-006 OPEN; Foundation3L NOT_COMPLETE; PR6 draft.**

**2026-10-15 — Local32 execution-health FAIL; first causal interval unmeasured.**
Controller RAM recovered; no agent stopped user applications. Native source3182,
official package961f and tooling head `bdef7003828553fee2fb2c41f368fb0c60886f8b`
remain distinct; bdef's six original hosted jobs pass97/53/97/53/11/11.
Local `73f40b17-edf1-4ea4-98ca-6488a77e0eac` fails before native gameplay:
worker free disk falls2499641344B after preflight and the unchanged34GiB
capture-start reserve rejects correctly. The new task roots explain19384326B;
the remaining decline is unattributed. Original FAIL and cleanup are preserved.

After verified archival of five additional complete task build trees,
including the inseparable native/quote build pair, fresh Local32
`ab0df092-fe93-4e6e-918a-2ae448479b3e` passes preparation/staging and fails
during gameplay. First retained complete server rejection is peer13:1 at
stderr line627;29 complete peer rejection lines invoke compound D03 execution
guards. No first-fault flags, elapsed interval or ownership snapshot survives;
shutdown-only native summaries/work-tick evidence are absent. Main100ms,
turnover150ms and invalid-state causes cannot be distinguished. Independent
bounded reviews find no demonstrated production correction or platform limit.
No deadline change, identical retry or Node32 launch follows.

Both archived build trees must return to their identical C: paths before any
native build/test/cache-dependent probe; all cache bytes remain on D:.
Prior native32/recovery and corrected four-client PASS remain source-specific.
[Full attempts, custody and next discriminator](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#actual-local32-attempts-and-execution-evidence-blocker-2026-10-15).
**KI-006 OPEN; 3L NOT_COMPLETE; Local32 FAIL, Node32/final acceptance unqualified;
PR6 draft; no3M or merge.**

**2026-10-15 — Worker disk remediated; actual-client RAM remains external.**
The autonomous Full32 continuation preserves native source3182's qualified
native32/official package and the corrected four-client PASS. It archives24
closed task-owned diagnostic builds (56634files/23206846575B) to worker
`[retained private locator]`, verifies full
contents/closed inventories/creation and write times/attributes, then retires
only the verified C: duplicates after fresh process and path checks. Raw
evidence, current source/build and persistent dependency caches remain intact.
Actual worker C: free38653771776B exceeds the unchanged36507222016B floor;
retirement receipt `0657658695a071405dadad76d62fd30b171995dead408aee118263a04b928436`.
Controller05:28:52UTC free RAM5595303936B remains2994630656B (2.79GiB) short
of8589934592B; no idle task-owned process can supply that headroom. Fixed
fiber/capture/security roles exclude an unqualified role swap or Linux host
substitution, and sampled native memory does not prove a lower safe floor.
User-managed application headroom is required before Local32. Inert Local/Node
templates retain source/package identities and defer identities/secrets/live
preflights until readiness; actual capture collection/retention capacity must
also be checked before collection and Node32.

Original later documentation-head b629 push CI `38637417269` remains FAIL:
96/97 Windows tests, sampler initialization deadline exceeded in injected
`Throw` setup; dependent Linux skipped. Retained phases reach verified counter
load completion at5058.023ms against5000ms. No production D03 failure or
correctable implementation defect is established; no deadline change/rerun is
made. This does not relabel earlier qualified source3182 evidence or establish
all-current-head CI PASS. [Full resource/CI checkpoint](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#autonomous-full32-resource-remediation-2026-10-15).
**KI-006 OPEN; Local32/real-TLS Node32/final acceptance unqualified; PR6 draft.**

**2026-10-14 — Native32 and corrected four-client PASS; full32 resource blocked.**
Native execution source3182, qualifier24bfd and offline analyzerdd394 retain
separate provenance. All eight native-source hosted jobs/package, both six-job
qualifier/analyzer regressions and independent raw replay pass. Corrected whole
four-client replay of original run `a9f5e41e-78f3-414f-a742-3115243a5891` is
`MEASURED_PASS`, SHA256
`da7b1b93a985bc1c06432efe1b5aca5e845174e34687fbb02c2f1a53d76259da`.
All128 maximum grants, exact accounting, gameplay/captures/lifecycle and cleanup
pass; maximum native completion28.962ms. Original reader rejection remains
preserved; no physical retry occurred. Both endpoint baselines are restored.
Latest20:57UTC client free RAM4235452416B is below8589934592B; worker20:59UTC
free disk29550948352B is below the unchanged Farm32 reserve36507222016B.
The bounded disk audit establishes no safely deletable6.48GiB set with complete
verified controller copies. No user apps, caches or unverified evidence are
removed. Local32, real-TLS Node32, provider parity and independent final
acceptance remain unqualified. **KI-006 OPEN; 3L NOT_COMPLETE; PR6 draft.**

**2026-10-14 — Corrected physical run completed; offline nonce-order fix pending replay.**
Physical `a9f5e41e-78f3-414f-a742-3115243a5891` completes94.224s/exit0,
native128-grant V2 subset PASS and both endpoint cleanup PASS. Original whole
replay rejects an unsupported launch-order==GNS-slot-order premise despite the
same four nonce identities/producer. The focused offline correction retains
exact four-identity, native full-connection, producer and all other bindings;
32 tests and independent review pass. Replay of the SAME raw evidence remains
pending; original rejection and captures remain immutable. No native retry.
Client free RAM5.30GiB remains below the full32 client8GiB floor. See the
[physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#fresh-corrected-physical-execution-completed-nonce-order-reader-correction).
**KI-006 OPEN; Local32/real-TLS Node32/final acceptance unqualified; PR6 draft.**

**2026-10-14 — Corrected observer source3182: native subset PASS; physical pending.**
Source `3182a164d5bf87f5051e11ecbd1c749b73c282dc` passes all eight original
hosted jobs97/53/97/53/11/11/97/53 and independent canonical CI/package replay,
receipt `bf7ba58d06e38c8052f0ee628156ea05231398c872f25de341a41a6d9ff39e00`.
Sole native32 run `3102a9ac-ec36-4190-b690-c827957e3441` completes289.156s,
exit0. Strict conjunction is `MEASURED_SUBSET_PASS`, failures[], SHA256
`933d74cb4a547251ef707a49fd4d34aa1d77133d86b23669cb901d294ebb6700`.
All32 D03 peers pass: Main63.152ms, turnover95.252ms, ordinaryFIFO9.148ms.
Accepted=first-sent=ACKed=retired2145891493B; terminal/debt/open grants0.
All7424 eligible episodes complete, max240.452ms. All three fixed service and
causal recovery cases pass; structural810016035B converges18.154337s within
33.458343s. No source-empty episode occurs; focused regressions cover that path.
The corrected four-client observer has not yet run physically. A7's failed
physical attempt below remains FAIL. Native source3182 and the later qualifier
pin child retain separate identities. Current-source four-client, Local32,
real-TLS Node32 and final acceptance remain unqualified; controller5.40GiB at
03:28:24Z remains below the full32 client8GiB floor. **KI-006 OPEN; PR6 draft.**

**2026-10-14 — Control PASS; A7 four-client FAIL on observer classification.**
Fresh control-only run `3f1df06a-2e89-4db8-8809-91cb6dad7df9` passes actual
endpoint preflights and lifecycle/tunnel checks. Fresh physical run
`237be7c6-2c47-42d2-96cc-0f06664116b9` remains FAIL: the first invalid row is
valid accounting without native feedback, before the first maximum grants.
The Phase1 observer incorrectly treats every demand-time record as a native
snapshot. Production ordinary-accounting records deliberately omit snapshots;
missing evidence cannot certify completion. No native timing/platform cause is
established before this fixture abort. Strict replay still rejects the run;
all raw captures/logs and original verdicts are preserved. Both endpoints and
all33 worker originals are restored; owned ports/processes/capture are clear.
See the [physical continuation receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#d03-a7-four-client-continuation-2026-10-14).
The focused fixture correction requires fresh qualification. Controller free
RAM5089472512B at01:58:58Z remains below the full32 floor8589934592B.
Four-client, Local32, real-TLS Node32 and final acceptance remain unqualified.
**KI-006 OPEN; PR6 draft; no3L closure,3M or merge.**

**2026-10-13 — A7 native D03 subset PASS; physical closeout remains open.**
Exact source `5a2e735c96dd2a7983681a090a4610b90772d368` passes all eight
original hosted CI jobs and canonical CI/package replay. Sole native32 run
`6aa1c66f-35e2-45c9-8f92-1c7761705641` completes284.656s/exit0; strict
whole replay is `MEASURED_SUBSET_PASS`, failures[]. Main63.671ms,
turnover112.213ms and FIFO8.636ms pass unchanged D03. Accepted, first-sent,
ACKed and retired all equal2092432666B, with0 terminal release/debt/open grants.
All7302 eligible episodes complete, maximum96.729ms. The broad1.346241s
request-wait counter includes pre-eligibility time; it is not that deadline.
No source-empty ending or replacement occurs in this run; focused regressions
qualify those branches separately.

All96 recovery service receipts pass the unchanged server20s limit: maxima
5.449543s gameplay,2.620571s structural,5.420156s mixed. Structural causal
first complete prefix758425155B converges17.143725s within32.848300s.
Original A5 FAIL and unknown disposal remain unchanged. See ownership section28
for sealed evidence, actual rejected initial cohorts and measurement limits.
Incoming qualifier-only pin/analyzer child does not change A7's native identity
or prove physical results. Same-source four-client, Local32, real-TLS Node32 and
final acceptance remain UNQUALIFIED; controller RAM around4.97GiB is below
the full32 client8GiB floor. **KI-006 OPEN; PR6 draft; no3L closure or3M.**

**2026-10-13 — A5 FAIL: service enrollment waits behind structural convergence.**
Source `19f9f57a11dd7627b20bf4d5f42e0358618eabeb`, native32 run
`541d1719-2a70-4655-b9f4-afce45e15521`, remains FAIL (270.25544s/exit1), sealed
by index `2c41f505808ea7fd9826836208d35ef759d242a598dca10bdd415acf6b03063a`.
All32 structural receipts exceed20s. First peer12:1 starts its cohort20.5930431s
after cessation because the replicated `recover_*` marker waits at the journal
tail; full receipt22.895943s. Its frame is first prepared20.548006s, accepted
385us later and fully ACKed at observed feedback29.275ms later. Ten healthy
probes take2.2793538s; final Event-to-end15.2786ms confirms no final200ms wait.
Earlier service is unmeasured. Exact1000421668B causal convergence takes
22.079024s within its independent36.109713s reference bound. This remaining
work differs from A4; it does not alone establish a production regression.

Select one case-bound ordinary cessation notice on existing ScalePhaseControl,
preserving server20s, all ten probes, ownership, Names/source identities and
C3/C5. No GRPL fallback, clock reset or partial-broadcast replay is allowed.
Actual client/server pinned-Luau regressions pass locally; fresh source/native/
CI qualification remains pending. Native HYBRID/FIFO and five-phase subsets
pass, but fairness is independently INCONCLUSIVE: one generic `no_work`
disposal cannot prove demand ended. Prospective generation-safe source-empty
evidence V3 distinguishes it from budget/planning refusal and counts endings
separately from actual grants; A5's old unknown disposal remains unproven.
Pre-publication audit of unqualified A6 `751e4eeaa` also finds that retained
`GlobalWait` can block ready peers during unfinished planning. The selected
source deferral yields only that funding turn while retaining exact demand,
eligibility and credit; an actual two-peer/planner regression must qualify it.
A6 was not pushed or used for native32; its23-test preflight is not a campaign.
The follow-up additionally samples fresh time for source-empty disposal and
checks the committed raw journal frontier, not cached lag0. Missing/backward
time or invalid/newer source cannot forgive eligibility; frozen quotes keep
their immutable frontier. Changed-source preflight/CI/native32 remain required.
See ownership decision section27. **KI-006 OPEN; PR6 draft; no physical PASS
or3L completion.**

**2026-10-13 — HYBRID scope CI passes; native32 exposes a final-probe idle wait.**
Source `4a2e8d6112a5720f8908f26dd61ee79adf9f487e` passes all eight original
Windows/Linux/GNS hosted jobs, including all three Windows reliable timing
steps. Independent canonical CI/package receipt SHA256 is
`99aec9db0cbe74490729310167aa7ab340130c17c831b87679c6021b779046d8`.
The sole fresh native32 run `edddd44d-a99c-465a-93ff-eee38950eedd` remains
**FAIL**, exit1 after264.627s, with no outer timeout or remaining owned
process/UDP39450 owner. Its107 original files/150991968 bytes are sealed by
index `eb23c28096b51b0b6541ed386e2c21c511e04a8d6a02073e3cb1fd9aef1d14fe`.

Structural peer16:1's correctly versioned recovery ACK arrives20.149647s
after cessation, violating the unchanged20s gate. All ten RPC/Event results
were complete by19.928129s; final Event-to-cohort-end takes200.9425ms, then
server acknowledgment takes20.5756ms. The actual Luau loop sleeps200ms after
index10 despite having no further probe to schedule. The selected correction
retains200ms between indices1–9 and still awaits every final Event result,
preserving counts, errors, clocks, attempt ownership and all deadlines.
Delayed structural enrollment at17.6601934s leaves a narrow real margin;
removing fixture withholding is not proof of renewed qualification.

Independent strict replay also reports incomplete exact fairness-demand
episode coverage, despite32/32 granted peers and passing accepted-grant wait
and lifecycle checks. Source legitimately replans one unaccepted candidate,
resetting its diagnostic identity. The selected HYBRID proof carries the
original peer eligibility through the source's atomic replacement until actual
grant (252182us here), preserves distinct candidate bytes, and rejects repeated
replacement starvation or unproven bridges. Legacy exact-candidate coverage is
unchanged; this is not a measured deadline breach or a waiver. Whole native32, Local32,
real-TLS Node32 and final acceptance remain unqualified; KI-006 OPEN.

**2026-10-13 — Official CI exposes live aggregate diagnostic reporting interference.**
Source `5a45570b7bb8b43315b477b2977d339847be9883` passes the21-test affected
native preflight and its original Windows CTest97/97, but official manual
`38428841813` fails the subsequent qualified aggregate32 structural workload;
dependent Linux is SKIPPED and no official package is uploaded. Peers11–14
reject on the retained execution-budget path. No native32 run is launched on
this source; staged identity qualification remains gated.

The fixture ends its measured drain without proving native ACK/retirement and
execution ownership quiescence, then prints13.2MB of diagnostics before
destroying pressure objects and running120 live service Steps. Zero-loss ETW
records266.0179ms scheduled running,0.0290ms ready and0 blocked immediately
after the overload END anchor. The larger478.0237ms interval has468.0300ms
running. Published75.3948ms maximum service gap excludes these report/cleanup
operations. Exact first Main100ms versus turnover150ms bit, token and rejection
timestamp are not retained; the source path proves rejection before Stop.
The failure is fatal and is not exempted as post-terminal teardown.

The source-supported correction being qualified services final verification
and destruction, proves exact post-pass ownership quiescence, and defers cold
formatting/output until sessions stop. Existing scalar first-fault capture is
reused across the complete aggregate lifecycle. No deadline, production health
or workload is relaxed. Original failure and trace stay sealed; KI-006 OPEN.

**2026-10-13 — Corrected V2 publication PASS; client identity witness defect found.**
Source `f2b1e800872783cf1d769daf49c5507ba65772f5` passes all eight original
hosted jobs and independent canonical CI/package verification. Its sole fresh
native32 run `df023fb3-7998-4c95-9f95-e2cf3b6ae1f3` remains **FAIL**, exit1
after269.937s. Original107 files/150320877 bytes are sealed; cleanup has no
owned host processes or UDP39450 owner. Strict V2 publication replay passes,
including211479 accepted/client-handled states and zero unresolved obligations.
Independent subsets pass all32 peers/7177 grants, Main74774us, turnover107068us,
eligible admission28247us and all64 ordinary FIFO certificates (maximum9180us).
Accepted=first-sent=ACKed=retired2063858720 bytes; no terminal debt remains.
These results cannot replace the missing client identity witness.

The first rejection compares server source ObjectId607:1 against client local
Instance ObjectId1265:1. All2048 structural/mixed observations have correct
final Name, length and tuple, but the producer records a different identity
domain. Canonical replication deliberately maps source IDs to separate local
Instances. Existing server causal/ACK evidence does not capture that live
client binding; duplicate final Names make index/Name substitution unsafe.
The original run cannot establish exact target identity and is not relabeled.

The focused correction reads the existing live replica map through the private
Main-only qualification seam, validates at most32 observed Instances and emits
`source_replica_v1` source/local full identities plus current replica epoch.
Missing, stale, foreign, destroyed, duplicate or ambiguous bindings fail closed.
Exact authoritative identity and final Name checks remain fatal; production
replication, D03 health and scheduling are unchanged. Preflight and fresh
exact-source qualification are required. KI-006 remains OPEN; no provider or
final acceptance gate is closed.

**2026-10-13 — Contract-aware CI PASS; fresh native32 evidence corrections pending.**
Candidate `29884da787589cbe4bd2c10fd9d284c841ed97e1` passes all six original
Windows/Linux/GNS hosted jobs and both official package jobs. Independent
contract-aware CI and package verification pass. Native32 run
`78110202-a5a3-4336-bb67-a6d67b0042ab` remains **FAIL**, exit1 after272.558s;
owned host processes and port39450 are absent after cleanup.

Its first reader rejection compares sparse printed retention samples with
all-tick native extrema as though their minima must be equal. The first
structural sample reports native minimum15153 versus sampled minimum15154;
current margin15169, retained16384 and journal failures0. All366 recovery
samples preserve actual coverage, arithmetic and resource bounds. The focused
reader correction checks native extrema envelopes and monotonicity, retaining
fatal missing/negative values, actual coverage loss, cap excess and failures.

The independent publication join still rejects Character38:1 due184 changing
to243 for connection1:1. The original V1 trace records GRPL object retirement,
but not successful removal of its dependent GCHR materialization. It cannot
establish that particular owner transition and is not relabeled PASS. V2 adds
a bounded, generation-specific relationship retirement record at successful
owner removal, preserving confirmed due obligations and client-delivery joins.
The record remains80 bytes with unchanged caps; no protocol, scheduling or
production health predicate changes. V1 evidence remains strict. New source
requires affected native preflight, exact-source CI and fresh native32 evidence.
KI-006 remains OPEN; no physical provider or final acceptance gate is closed.

**2026-10-13 — D03 standard-profile qualification scope resolved; fresh qualification pending.**
The explicit product decision supersedes the earlier exception that required
raw D01 packet-scale running service for standard `HYBRID_F1_V1` release.
Contract-aware raw and funded four-grant fixtures keep their curves diagnostic
only under HYBRID; explicit legacy modes retain strict semantics. Native
completion, attribution, chronology, packet/reserve accounting, reliability,
order, lifecycle and exact retirement stay fatal. CI/package/four-client/final
readers require matching explicit contract identity; historical failures remain
unchanged. All D03 product bounds and independent provider/recovery gates remain
mandatory. The migration is being qualified; this decision alone closes no
evidence gate. **KI-006 OPEN; PR6 draft; Foundation3L B — PARTIALLY READY.**

The first exact-source migration CI at `6b4d464fe638` fails before CTest:
`test_scheduler_trace.py` searches for the superseded literal legacy-failure
condition rather than the new selected-contract predicate. Engine compilation
passes; no native timing, package or provider result is inferred. The narrow
test correction retains failure-diagnostic ordering and explicitly checks the
selected fatal predicate. Original failure log/ZIP and skipped Linux evidence
remain sealed; fresh corrected-source CI is required.

**2026-10-13 — Required raw four-grant CI fails; final attribution does not reproduce.**
Execution candidate `e792482e8a9f326bb0f2861576e87e163d0c7537` preserves
D03's100/150ms limits and qualifies the focused publication/recovery enrollment
corrections through deterministic and affected native preflights. Original
mandatory manual CI `38346195711` fails `gargantuan_f1_four_grant` (95/96
Windows tests). Three peers exceed the explicitly retained stronger raw
running-service bound; all four finite completions and exact retirement pass.
This is not a measured D03 Main/turnover failure. No qualified official package
is available from that original run.

The one final diagnostic identity `5d659665-b2b9-436e-9f28-a326dfdbe94e`
passes strict four-grant checks but does not reproduce the target. Its bounded
history overwrites1219 records, losing the first4.314ms after activation;
observer overhead and early API/lock waits remain unmeasured. The original
failure remains FAIL and unattributed. Original source is restored, owned
processes/ports are absent, and staged native32 binaries are unchanged.

Further attribution attempts stop. The unresolved decision concerns the
explicitly retained raw D01 supplementary execution/qualification scope, not
permission to relax D03 or a proof that the platform cannot satisfy it.
See [ownership decision section21](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#21-final-required-raw-service-attribution-and-qualification-boundary-2026-10-13).
Native32, current-source four-client, Local32, real-TLS Node32 and final
acceptance remain unqualified. **KI-006 OPEN; Foundation3L B — PARTIALLY READY;
PR6 draft; no3M or merge.**

**2026-10-13 — Retained D03 passes current native32 subsets; recovery/publication FAIL.**
Candidate `b65c3528e83e` passes all six original hosted jobs and official
package verification. Fresh run `9196af39-8da8-4200-95da-a07e604a92a2`
passes native F1 for all32 peers/7089 completed grants, with Main61208us,
turnover106758us and no hard failure flags. All64 nonzero ordinary certificates
pass; maximum9075us. Acceptance=retirement2040720733B, exact fairness and all960
versioned cadence records pass. These are subsets, not full qualification.

The full reader rejects client0's gameplay recovery probes. Every client's
first gameplay/mixed RPC exceeds500ms. Client0 measures618219/549290us;
GNS API handoff to server RPC receipt accounts for604891/536267us. Client
scheduler wait is below11us, handoff below740us, and server frames continue.
Native-positive sending, retry/reassembly and receive-queue residence are not
separated by this evidence. Cessation `native_queued=0` covers pending reliable
bytes only, excluding neither unacknowledged bytes nor receive-event debt.

The publication join separately rejects duplicate `StateBuilt` identities:
compact-invalid candidates are recorded before rejection and repeatedly rebuilt
without a prepared snapshot or accepted packet. A focused diagnostic correction
preserves existing rejection/requeue behavior and records only encodable builds.
One bounded receive diagnostic is being qualified to split complete native
receive, GNS dequeue and GameSession dispatch. No deadline, health, FIFO, credit,
ownership or recovery change is justified yet. Original107-member evidence and
cleanup remain sealed. See ownership decision section20. **KI-006 OPEN; PR6
draft; no Local32/Node32 PASS or3L completion.**

Subsequent source review identifies a qualifier enrollment mismatch, not a
demonstrated native defect. The canonical20s service-recovery contract and
already qualified integration fixture allow bounded fresh attempts while service
is unproven. The farm instead requires its first immediate10-probe cohort to
be healthy. A prospective versioned correction retains every attempt, permits
one bounded cohort in flight and requires a complete qualified10-RPC/10-Event
cohort by the original server20s deadline. Latency constants, invocation clocks,
pending ownership and all actual errors remain hard gates; old rows retain their
strict old reader semantics and b65 remains FAIL. Qualification of the corrected
fixture and receive discriminator is pending.

**2026-10-12 — Retained D03 native32 service subsets pass; fixture conjunction FAIL.**
Candidate `00239d940527` passes all original Windows96/Linux53/GNS11 hosted
jobs and official package verification. Its single fresh32-peer run retains
no server F1/Main100/turnover150 breach (max73064/123475us), with exact
1903937081-B acceptance/retirement and zero debt/terminal release. Overall
qualification remains failed: completion-time logs cannot prove the paced
opportunity-start interval, and several clients have zero originating normal
ordinary demand, so required all-client H2 coverage is absent. Source-supported
fixture corrections are under qualification; no deadline or ownership change
is made. The original run and107-member index remain immutable. See ownership
decision section19. **KI-006 OPEN; PR6 draft; no physical PASS or3L completion.**

**2026-10-12 — Authorized D03 execution-gate reassessment in progress.**
All six original hosted jobs at `0571f3b210028` pass; this does not qualify
later source changes. A fresh first-fault/whole-lifetime scheduler capture
passes eight PooledFull cases, with no D03 breach, a 24.101-ms maximum mixed
step interval and exact 38693126-B acceptance/retirement. The original E8
initiating predicate remains unknown: the shared rejection can also follow
invalid accounting, not only the two timing predicates. Its 214.799-ms
terminal poll can include teardown. No historical failure is relabeled.

**Selected A: retain D03 V1 and continue bounded production qualification.**
[D03](docs/adr/D03-hybrid-pooled-service-and-permit-ownership.md#execution-gate-review--2026-10-12)
keeps the 100/150-ms predicates, declared-source fairness and all other hard
outcomes unchanged. Deterministic schedules show that the timers are stronger
than the remaining player deadlines, but deleting them without independently
owned first-ready source coverage can conceal slot-induced starvation.
Overload funding/FIFO denial also needs a truthful class boundary.

The larger V2 source-watch/credit prototype is archived outside the candidate,
including fifteen source cases plus the later oldest-unit correction and exact
cold-credit tests (1057 B: 504 us insufficient, 505 us sufficient). Supporting
passes do not qualify a new contract. No production health replacement is enabled.

The current corrected source and bounded first-fault diagnostic now proceed
through required final-source preflights/CI and one native32 qualification.
No original failure is claimed corrected by non-reproduction. Native32 and
physical acceptance remain unexecuted for this candidate. **KI-006 remains
OPEN; Foundation 3L remains B — PARTIALLY READY; PR #6 remains draft.**
No 3M or merge.

**2026-10-12 — Original e8 PR CI FAIL; stats predicate migration.**
At `e8c89f4a`, funded ACK stats token 34 conserves and retires 393652 BODY
bytes, with zero retries. Its 347 positive-native events sum exactly; native
completion is 21.794 ms, within D03's exact uniform completion budget.
The fixture instead fails a 27.737-billion byte-us legacy running deficit
against 18.025 billion. The separate hard completion flags are not printed
in the failed log; no full D03 PASS is inferred. Original Windows failure
and skipped dependent Linux job remain FAIL/SKIPPED evidence. Native32 has
not launched. The fixture correction uses the existing native completion
curve with exact identity, chronology, complete BODY and hard evidence flags,
retains legacy diagnostic traces, and preserves funding, prompts, coverage
and exact retirement. Focused regressions and fresh CI are required.
Production code and contract constants are unchanged. **KI-006 remains OPEN.**

The same original e8 manual package workflow passes 96/96 native tests but
fails POOLED mixed-overload with a production execution-budget rejection
(Main 100 ms or turnover 150 ms; the log omits the distinguishing bits).
The terminal client-poll span is 214.799 ms and may include teardown;
lock/scheduling/native cause is unresolved. Dependent Linux skips and no
package exists. A bounded preflight retains the existing first-failure result
and repairs independently missing ordinary source declarations without
excluding normal gameplay under structural overload or changing any deadline.
The stats correction separately passes its native preflight in 64.30 s.
These results do not qualify or relabel the original failed candidate.

The one corrected POOLED preflight passes eight cases in 125.828 s but does
not reproduce the execution failure. Independent replay of the original
loss-free ETW trace measures the terminal poll as 4.8864 ms Running,
129.0823 ms Blocked and 80.8307 ms Ready. The wait owner and original first
Main/turnover breach remain unmeasured; the span may include teardown.
No demonstrated production fix is available. Further native32/physical
campaigns stop for [execution architecture review](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#17-hybrid-execution-opportunity-qualification-decision-2026-10-12).
All contract constants, failed CI and historical recovery qualification remain.

**2026-10-12 — Sink-independent candidate CI FAIL, bounded correction.**
At `7f30ed986`, GNS push/PR pass 11/11 each. Native PR/manual pass 96/96,
then fail two obsolete textual assertions about successful submission and
client phase scope; their focused correction passes 28/28. Native push passes
95/96 but funded ACK stats rejects a 79-byte retry despite exact accepted,
first-send, ACK and retirement equality. ACK prepared 75.892 ms after receipt
against its native 50-ms target; exact scheduling/lock cause is unknown.
Canonical funding explicitly counts retries as cost and does not make a retry
alone a conservation failure. The fixture correction retains independent
wire funding, unique delivery, retirement, control coverage and service gates.
All three dependent Linux jobs are skipped; no official package or native32
result is claimed. Original failed logs, whole JUnit and indexes are preserved.
The correction passes all 279 Farm32 tests (197.120 s) and the unchanged
real native stats observation (64.29 s), including both 48-grant arms and
existing wire ceilings now checked at every completed prefix. This run has
zero retries; it does not attribute the prior late ACK. Production code,
timers, rates and acceptance constants are unchanged.
**KI-006 OPEN; fresh exact-source qualification required; PR #6 draft.**

**2026-10-12 — Sink-independent H2 correction under qualification.** All six
original hosted jobs passed at `561baba1d7e948bedc52430d40123fdd657226bc`
after the endpoint pipe correction (Windows 96/96, native Linux 53/53 and
GNS sanitizer 11/11 in each event). Before native32, independent source review
found an H2 gap: no publication observer meant no ordinary diagnostic tag,
so a late normal message could escape production FIFO health. A separate
prospective policy now carries immutable acceptance time/class on existing
messages and observes remaining native BODY independently of the certificate
table. Queued diagnostic lateness and native table overflow are excluded from
runtime health. Eight affected Windows suites PASS in 71.88 s, and both separate
native pending/worker race suites PASS in 0.39 s. The retained preflight compile
and link failures were missing test include/accessor integration defects.
Fresh exact-source CI is required before measurement; earlier CI remains
baseline evidence only.
Native32, fresh Local32 and real-TLS Node32 remain unrun on this candidate.
**KI-006 OPEN; Foundation 3L partially ready; PR #6 draft.**

**2026-10-11 — First hybrid committed-source CI: partial; endpoint drain correction.**
At `7c1be009fdbfcbe0857824393f8615a9c01a4225`, both original GNS sanitizer
workflows passed. Windows push `38192457355` passed 95/96 CTests but failed the
harmless endpoint fixture's redirected-output teardown; its dependent Linux
job was skipped. A bounded real anonymous-pipe counterexample establishes
that the endpoint's remaining `CopyToAsync` readers can miss the unchanged
5-second shutdown wait under shared-worker starvation. Reusing the existing
dedicated drain corrects that mechanism; exact CI saturation was unmeasured.
The helper is included in endpoint staging and analyzer custody. Fresh
exact-source CI remains required; native32 has not launched. No timer, native
health, resource or product bound is changed by this supervisor correction.
**KI-006 OPEN; Foundation 3L partially ready; PR #6 draft.**

**2026-10-11 — D03 hybrid implementation, qualification pending.** The task
reconciled the two local unpushed deterministic commits with remote PR #6.
Exact retired structural permits now return independently of ordinary ACK
debt after fresh complete feedback; ordinary funding remains charged. A native
BODY frontier guards prospective peer FIFO without recreating ACK coupling.
Independent grant/journal cursors fix the deterministic repeated-four-peer
starvation schedule. D01 explicitly adopts D03's product conjunction; old F1
curves/readers remain strict historical evidence and diagnostic under the new
version. New native/adapter/GameSession health and versioned 33-process FIFO
coverage are implemented.

Affected Windows preflight: eight suites PASS (71.48 s), including pinned GNS,
GameSession, feedback refresh and frozen recovery. An earlier compact-state
memory regression is retained and corrected without changing the resource
bound. The following are still required: final-source native/sanitizer CI,
one bounded native32 under HYBRID_F1_V1, fresh Local32/real-TLS Node32 and final
independent acceptance. No new physical PASS or unchanged-source recovery claim
is inferred. Prior recovery remains qualified at its recorded revision.
**KI-006 OPEN; Foundation 3L partially ready; PR #6 draft; no 3M or merge.**

2026-10-11 [structural requirements reassessment](docs/adr/D02-pooled-service-product-contract-review.md#10-structural-requirements-reassessment-2026-10-11)
recommends B/C: retain 64-MiB/s funding and define source-shaped count/slot service,
not a rounded delivered floor. No independent product need for universal 64-MiB/s
delivery was found, but current gates remain. A direct accountant regression
shows continuous in-envelope ordinary debt can retain four already structurally
retired slots and block 28 eligible peers. A lower scalar cannot fix that fairness
coupling. Complete-slot/path/Main premises and finite follower ownership require
review before numeric replacement. Deterministic CTest passes with 11 candidate
cases and four recovery discriminators; no contract qualification, production
change or native32/physical run. **KI-006 OPEN; 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 [D02 deterministic capacity follow-up](docs/adr/D02-pooled-service-product-contract-review.md#9-deterministic-capacity-qualification--blocked-2026-10-11)
returns **HYBRID F1 — CAPACITY/ARCHITECTURE DECISION REQUIRED**. Existing fixtures
detect a nominal 16,667-us Main/four-ACK-slot contradiction: even favorable
18-MiB/s unique-payload service with zero ACK cost requires two steps per G slot,
at most 59.9988 MiB/s and 233.338-ms eligible wait against 64 MiB/s and 220.5 ms.
Candidate H1/H2 arithmetic and ten schedule negatives pass as regressions; this
does not qualify the contract. Causal recovery tests and prior native32 recovery
remain valid. No runtime-health change, native32/physical run or GNS redesign.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 [D02 product-contract review](docs/adr/D02-pooled-service-product-contract-review.md)
recommends **HYBRID F1**: hard completed-grant, protected gameplay, capacity,
fairness and causal recovery gates, with packet-scale curves diagnostic. This is
not adopted or implemented; strict D01/F1 and every historical verdict remain.
The proposal explicitly requalifies ACK-owned slot capacity and distinguishes
2-MiB/s credit from delivered service for arbitrarily tiny grants. No new campaign
or simplification is performed. **KI-006 OPEN; 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 final authorized initial-service attempt is complete and stops for
**ARCHITECTURE/PLATFORM REVIEW**. Corrected diagnostic source `76f03b7c5`
passes Release build and eight affected tests; zero-first retention uses the
strict canonical 6,075 µs integer breach and freezes during native reconciliation,
independently of earlier running failures. The one fresh run
`3d955b61-ae2a-4844-a4f2-53e6ddae1433` retains no target: all 32 initial rows
are unmeasured and no native freeze occurs. All 7,190 observed F1 grants pass,
but the sealed harness FAILS structural-offer cadence (three intervals below
16,667 µs), with unmeasured observer cost. It is not capacity qualification and
does not erase the original 7.070 ms miss. Recovery correction remains qualified
by its earlier evidence. All 107 indexed files verify; runtimes and port are
clear. No causal production correction or further retry follows. See the
[final assessment](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#16-final-bounded-zero-first-send-attribution-attempt-2026-10-11).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft; Local32/Node32
and final acceptance withheld.**

2026-10-11 initial-service follow-up returns **INITIAL F1 SERVICE — ARCHITECTURE
DECISION REQUIRED**. One bounded diagnostic at `67d3772a4` passes its Release
build and eight affected tests, but obtains no covered delayed-initial witness:
all nine retained failed grants start native service in 180–685 µs, then fail
during later drain. The covered first witness has 0.4 µs native Send-lock wait
and 32 µs payload allocation/copy. This does not attribute the original 7,070 µs
initial miss or justify a command owner. Full callback observer overhead is
unmeasured; history freezes on the first running failure, so no universal initial
PASS follows. All 107 indexed files verify and cleanup is clear. No production
correction or additional blind run is selected. Recovery qualification remains
intact. See [initial-service assessment](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#15-initial-service-causal-investigation-2026-10-11).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 parallel blocker follow-up: independent Track A source review finds
no credible actor-service bound in the existing dedicated high-priority thread,
manual polling or global/connection-lock work. Track A stops without a new
speculative patch or pipeline rewrite. Track B independently identifies costly
incremental preparation before admission: early busy steps take 94–103 ms,
including 25 geometric retries. One bounded fallback diagnostic at `348430c42`
shows every first blocker in its first six busy samples is an emitted Attribute,
with no filtered/Name-state/invalid blocker. The diagnostic remains FAIL; all
106 indexed files verify and cleanup is clear. The first selected correction
extends the existing Name-only size lower bound to validate selected Attributes,
preserving exact frames, errors, read charges and publication. Its new mixed
regression fails against old behavior (six encodes) and passes the candidate
(one encode with identical bytes/outcomes). Release build and affected native
CTest pass 5/5 (83.32 s); all six required hosted jobs pass at `5de6135c8`.
Its single fresh native32 run `1f48c4dd-2a7b-4f3d-a578-63720bc16602`
qualifies all three measured recovery cases: structural live convergence is
28.178837 s against 40.767221 s allowed, with exact 1,239,317,970-byte causal
conservation and independent replay. The run remains FAIL for one peer's
finite F1 phase: a 1,057-byte grant takes 7,070 µs from activation to its sole
native-positive send; finite shortfall is 1,057,000,000 byte-µs. Every running
deficit is below the unchanged bound (maximum 13,052,674,048). This failure
does not demonstrate an inter-packet reconciliation cause or justify a pipeline.
All 107 indexed files verify; cleanup leaves zero runtime processes and test-port
sockets. Recovery is resolved for this native campaign; actor execution capacity
remains unqualified. Local32, real-TLS Node32 and final acceptance are withheld.
See [parallel investigations](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#14-parallel-native-service-and-recovery-investigations-2026-10-11).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 latest actor candidate `600912ed5` passes all six required exact-head
hosted jobs, linked ownership/worker/fairness preflights 3/3, production affected
CTest 13/13, and the follow-up GameSession/frozen-quote CTest 2/2. Causal replay
passes 41 cases and the farm mocks pass. One fresh bounded native32 campaign
`9c2c6261-e750-44bd-a147-6dbc4895d067` nevertheless fails F1 for 5/32 peers:
maximum running deficit 38,574,670,272 >18,025,216,000 byte-µs. Retained native
first-send gaps are 1,182–2,254 µs; the current uninstrumented evidence does not
separate OS/worker, actor scheduling and lock contention. Initial structural
cessation capture is now complete and truthful (27,730 µs to native baseline),
but live recovery converges at 42.197 s against 34.092 s allowed; a large fixed
source/journal backlog remains near the deadline. The later reference PASS
does not repair this miss. All 106 indexed files verify; cleanup finds zero
owned runtime processes and zero test-port sockets. Independent reviews find
no demonstrated implementation defect supporting another retry. Stop before
the substantial unqualified multi-packet ownership redesign; no universal
one-packet impossibility or minimum pipeline depth is proved. See the
[current architecture decision](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#13-reconciliation-qualification-and-architecture-decision-2026-10-11).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft; Local32/Node32
and final acceptance withheld.** Earlier entries below preserve their revisions.

2026-10-11 the bounded Windows OS-only GNS egress candidate passes linked
ownership/race regressions and all six exact-head hosted jobs at `ae805bf8c`,
but fails the unchanged native32 capacity gate. The predeclared `e5605c495`
A/B has 21/32 synchronous peer F1 failures and 4/32 worker peer F1 failures;
both arms fail overall. A separately labeled detailed-timing run materially
perturbs service and is not used for attribution. After correcting a pending
native causal-delivery event, exact-head worker requalification
`0e7c4916-4204-43a0-9334-ea7bf8e244cb` still has 8/32 peer F1 failures,
maximum running deficit 506,835,571,968 >18,025,216,000 byte-µs, and a
finite shortfall. It also finds a distinct recovery source-validation error:
the source-only check requests complete native feedback while a send is
pending. The 106-member sealed evidence index verifies; cleanup leaves zero
task-owned processes and no occupied farm port. See the
[ownership decision and stop assessment](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#11-architecture-stop-decision-for-the-os-only-worker-candidate).
The current one-unresolved-packet-per-peer actor boundary cannot safely
cover measured service pauses with a small timing change. No native32 PASS,
new Local32/Node32 measurement, F1 revision, 3M step or merge is inferred.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 renewed actor investigation implements bounded ready-result
checkpoints before socket draining, between receive callbacks and after thinker
callbacks. Source proves the former receive-drain and fixed-cutoff batch waits;
it does not attribute every historical failure. The candidate retains one
unresolved numbered packet per peer and all F1 constants. Initial recovery
capture separately freezes source/debt identities, resolves native feedback
against one shared deadline and records the actual later baseline, rejecting
incomplete or backdated evidence. Causal replay regressions pass 41 cases.
At `81f65d048`, the new callback dispatch regression fails on the old source
and passes on the checkpoint candidate. Linked ownership/worker/fairness
preflights pass 3/3; production hooks are disabled. The affected production
CTest selection passes 13/13, and GameSession plus the seven-case frozen quote
executable pass. CI and fresh native32 capacity were outstanding at that
preflight revision; the latest entry above records their outcomes. These
preflights do not prove host scheduling bounds or F1 capacity.
See [the actor decision](devdocs/FutureArchitecture/Foundation3LNativeEgressOwnershipDecision.md#12-bounded-actor-reconciliation-investigation-2026-10-11).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-11 follow-up: `0ad686ab0` separates recovery source validation
from transiently incomplete native feedback while retaining the initial
full-conservation quote check. A bounded failure-only stage trace located
755–2,200 µs native-completion-to-actor reconciliation delays in failed
grants, versus 8–24 µs worker queue and 23–129 µs OS-call maxima in those
grants. This traced build failed F1 for 9/32 peers. The uninstrumented
exact-head B requalification `448d75d1-2e64-49d0-9bd0-0855b95b4bce`
still failed F1 for 3/32 peers (largest deficit 20,535,312,384 versus
18,025,216,000 byte-µs) and stopped because the initial structural causal
capture encountered pending native feedback. Its 105-file evidence index
verifies; all owned processes and the port were clear. The trace is diagnostic,
and neither run qualifies capacity. A multi-packet actor pipeline or stronger
measured execution boundary is an architecture change, not a timer adjustment.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; PR #6 draft.**

2026-10-10 the authorized [execution-environment study](devdocs/FutureArchitecture/Foundation3LNetworkingCapacityReview.md#11-execution-environment-feasibility-study-october-9-local--october-10-utc)
returns **OPTION 2 INSUFFICIENT — REVIEW BOUNDED EGRESS OWNERSHIP**, limited to
the declared instrumented qualification worker pin19 candidate. Exactly six baseline and six
service-thread-affinity runs are retained: baseline fails 328/34,364 grants and
30/3,883 pool cohorts; pin19 fails 127/34,214 and 3/4,072. Every run conserves
bytes and has zero finite shortfall; those successes do not erase running F1.
A covered B04 pool failure is fully scheduled on LP19 with 95.9% of its
3,811-us interval inside SNP sender spans. Conservative interrupt/endpoint
charging still leaves 93,761,009,792 >72,100,864,000 byte-us. Placement alone
does not qualify this profile. Critical observer/component cost and a separate
receive-path delay remain uncertain; no blanket hardware limit or qualified
offload is inferred. No third variant, production redesign or physical retry.
All owned trees are reaped, ports/logger clear and original raw evidence
preserved. Next is source-level bounded-egress transaction design review,
including receive/global-to-connection locking; no implementation is adopted.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; Node32 unrun.**

2026-10-09 the user-bounded two-strategy investigation ends with
**FOUNDATION 3L — NETWORKING ARCHITECTURE REVIEW REQUIRED**. Deadline selection
and egress offload both fail the preimplementation correctness review as narrow
patches; neither is presented as a corrected native32 trial. Retained native
certificates also reconstruct two failing common-four pool intervals. The
[review report](devdocs/FutureArchitecture/Foundation3LNetworkingCapacityReview.md)
compares source-backed networking techniques and ranks three unimplemented
architecture options. Implementation/physical retries stop for human review;
no larger redesign, F1 change or third strategy is adopted. All b56/968 original
CI jobs are terminal/retained; counterpart success cannot replace their distinct
F1 failures. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY.**

2026-10-09 the independently challenged [post-wake capacity decision](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#post-wake-decision-a-retain-strict-f1-measured-profile-unavailable)
retains strict F1 and refuses qualification of the failed actual Local32 profile.
A contained loss-free native failure-observer sample shows negligible off-CPU
time and substantial serial packet-processing cost; production WCET and blanket
platform incapacity are not inferred. A private Windows UDP API comparison
preserves packet/reserve behavior but establishes no useful correction and is
not adopted. The next canonical slice is bounded aggregate native service
capacity with a coherent scheduler/IO design and execution feasibility, before
a qualified correction and fresh Local32/Node32. Source `b56ae4372` also retains
a distinct original hosted funded-ACK F1 failure, so it is not CI-qualified.
No constants, admission/reserves, physical gates or historical failures change.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; no new physical attempt.**

2026-10-08 corrected-wake source `c916b7d4f` reaches a fresh actual Local32
measurement in run `9953fd84-0d6f-444a-93eb-ff8efa1d96ce`. Of 7,133 completed
Ready grants, 21 fail running F1 across 16 peers; maximum
96,951,490,816 >18,025,216,000 byte-us, with zero finite shortfall. All
1,994,813,588 B first-send/ACK/retirement conservation and three recovery gates
pass. First-failure chronology/cause is NOT MEASURED, so this reopens the
post-wake architecture decision without changing F1 or attributing jitter.
Cleanup passes; failure evidence is retained. See the
[fresh receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#fresh-corrected-wake-local32-f1-production-service-failure-2026-10-08).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; Node32 unrun.**

2026-10-06 native `c916b7d4f` qualifies both known wake defects: source
regressions, native 13/13, fixed clean 14/14 and all six original hosted jobs
pass (Windows 96+382 each, Linux 53 each, GNS 11 each; zero failures/skips).
The independently challenged [post-wake decision](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#post-wake-decision-a--keep-f1-strict-2026-10-06)
retains strict F1 unchanged, without a universal OS dispatch promise or
retrospective attribution of the old gap. The exact-source package verifies;
fresh Local32/Node32 and final gates remain required. **KI-006 OPEN; Foundation
3L B — PARTIALLY READY.**

2026-10-06 the actual pinned wake branches independently reproduce a two-clock
deadline shift on Windows/Linux and an unnecessary timer-handle requirement
for Windows' existing short spin. Minimal corrected source branches and the
actual worker native fairness target pass, with unchanged F1/admission/reserves.
Hosted `b66ceb649` diagnostic `37530178397` is a non-reproduction with 48,896
bounded control-phase records; the original `da16d5aba` gap remains unexplained.
[Wake correction receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#absolute-sender-wake-correction-source-regression-qualified-2026-10-06).
All 13 selected native compatibility tests and applied-source checks pass.
**New CI/package and fresh Local32/Node32 evidence remain required;
KI-006 OPEN, Foundation 3L B — PARTIALLY READY.**

2026-10-06 `da16d5aba` original push Windows job `112458311111` fails ACK
statistics F1 (95/96 native tests pass): control token 24, 393,652 B, has a
1,109-us zero-first-send gap, exact running deficit 18,605,932,544 byte-us over
18,025,216,000. Finite shortfall is zero and ACK/retirement conserve exactly.
The original gap's cause is NOT MEASURED. Existing bounded wake observation
is reused for the exact statistics diagnostic; no timer/F1/acceptance change.
[Original receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#original-hosted-ack-statistics-fails-exact-wake-attribution-pending-2026-10-06).
**Correction not CI-qualified; no fresh physical run; KI-006 OPEN.**

2026-10-06 native development checkpoint: scoped pooled ordinary-DATA pacing
and ASAP timestamp normalization give v8 2,397/2,397 qualified grants across
32 peers, maximum running deficit 9,652,408,000 byte-us and exact common-four
pool deficit 20,591,981,888 over 7,419 us. All 285,820,072 B retire with zero
terminal release. Corrected ordinary-profile control v9 qualifies 2,415/2,415
grants but its active-eight identity is refused by the old active-32 coverage
parser. Worker development evidence does not establish original CI, package
or physical PASS. Local `2ca` remains F1 FAIL; Node32 is unrun.
[Native checkpoint](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#pooled-ordinary-data-pacing-native-correction-checkpoint-2026-10-06).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; no 3M or merge.**

2026-10-06 execution A `ed09e7126` retains three fresh failed Local attempts:
`d326` capture/export reserve and `3a5` PackageRoot-case projection mismatch stop
before native launch; corrected inputs let `2ca` run 32 native clients. All three
causal recovery cases pass within their unchanged bounds and whole-run
1,486,393,002 B conserves with zero terminal debt/grants/release, but all 32 F1
running maxima 21,984,479,872–44,012,964,480 byte-us exceed 18,025,216,000
(finite shortfall zero). Earliest failing token/first-send gap is NOT MEASURED.
All six controls are retired and final full census passes (`3890bc06`); failed
raw is preserved. Historical four-client F1 PASS keeps its original scope.
[Current receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#fresh-local32-recovery-passes-f1-running-service-fails-2026-10-06).
**KI-006 OPEN; Local32 FAIL, Node32 not run; no 3M or merge claim.**

CI-only candidate `9ecc96619` push Windows job `112265212600` fails the unchanged
funded ACK cycle (CTest 80), despite the new immediate pre-CTest Appraiser-zero
observation. Exact payload/ACK/retirement checks pass, but the second
393,652-byte grant at 16,667-us Main polling has a latched F1 failure. The old
throw omits its completed segment/deficit ledger, so the exact violating gap
and blocked/ready/native-wake cause remain NOT MEASURED. Preserve the original
failed job; neither a host-preparation change nor another host's PASS replaces
it. The minimal failure dump and separate fixed ACK-cycle diagnostic reuse the
existing bounded tracing path without changing clocks, gates or native service.
No new physical PASS or Foundation 3L completion is claimed.

2026-10-06 analyzer B `8c5a22327` PR Windows `112239065328` fails the
unchanged funded ACK statistics running-service gate at token 36, despite
exact byte/ACK/retirement conservation. Maximum running deficit is
45,011,623,360 byte-us >18,025,216,000; finite shortfall is zero. Blocking,
descheduling and Appraiser presence during this CTest are NOT MEASURED.
Native and fixture blobs are unchanged from execution A `ed09e7126`. The
initial host-zero census is over 42 minutes old, and the existing late
quiescence follows CTest. The minimal CI correction reuses the exact closed
host preparation immediately before CTest while retaining the later guard.
No F1 limit, workload, timer, priority or native behavior changes. The B
failure remains failed; this closes a host-evidence gap, not a proven cause.
See [CI evidence and scope](devdocs/CurrentArchitecture/ContinuousIntegration.md#hosted-scheduled-telemetry-preparation-2026-10-06).
**KI-006 OPEN; no new provider PASS, 3M or merge is inferred.**

2026-10-06 execution candidate `ed09e7126` passes all six original CI jobs
and official dispatch. An offline archive-reader limit rejects aggregate
expanded bytes of unread diagnostics after retention grows to five trace sets.
The focused analyzer-only correction preserves original ZIP bytes and all
actual-read/provenance bounds; the existing A/B procedure keeps native/live
execution and packages pinned to ed09. [Qualified-source checkpoint](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#qualified-execution-source-and-offline-archive-bound-correction-2026-10-06)
does not establish Local32/Node32. Exact package verification and fresh
physical measurement remain required. **KI-006 OPEN; 3L B — PARTIALLY READY**.

2026-10-06 `92e3c9b9` PR Windows refuses setup because Appraiser count is
one despite no exact registered task. This is a real resource-precondition
failure before production measurement. Bounded hosted cleanup now permits
only the checked System32 Appraiser image, with captured handle and fresh
PID/birth/name/path identity; final actual absence remains mandatory.
Unknown identity, API errors and reappearance fail without arbitrary targets
or retries. [Original refusal](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#active-hosted-telemetry-without-a-registered-task-2026-10-06)
is preserved. User hosts and all five workload/latency gates are unchanged.
Fresh original CI/package/preflight/Local32 remain required. **KI-006 OPEN;
3L B — PARTIALLY READY; Node32 not run**.

2026-10-06 `0dd022697` stops at hosted task lookup on push, PR and official
dispatch before any native build/test/workload. The image lacks the exact
registered Appraiser task. The minimal correction requires successful task
enumeration and actual process absence; missing target permits no mutation
and is truthfully NOT_REGISTERED. Active process, duplicate target and API
error remain failures, and a present target still requires Disabled readback.
A fresh process census precedes the five unchanged timing workloads.
[Historical setup failure](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#hosted-task-absence-is-a-resource-fact-not-a-setup-defect-2026-10-06)
is preserved; no physical result is inferred. New original CI and packaging,
then fresh Local32, remain required. **KI-006 OPEN; 3L B — PARTIALLY READY**.

2026-10-06 candidate `be949192c` remains CI-disqualified: PR Full/mixed
RPC p95 232.4581 ms exceeds 150 ms; its loss-free ETL measures scheduled
compatibility telemetry consuming CPU during main-thread ready waits.
The blocking API/owner remains **NOT MEASURED**. Official dispatch also fails
first pooled mixed Event/action latency with a 1.645-second client poll;
that command lacks a failing-window scheduler trace. Only ephemeral hosted
VM telemetry preparation and the existing first-command trace/Normal launch
are corrected; production, workload and latency gates remain unchanged.
[Both original failures](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#hosted-telemetry-contention-and-pooled-observation-gap-2026-10-06)
remain failed. Fresh original CI, package and Local32 are still required.
Client memory now exceeds 8 GiB; no physical run is inferred. **KI-006 OPEN;
3L B — PARTIALLY READY; Node32 not run; no 3M or merge**.

2026-10-05 source `09aa075ad` passes focused native, GNS and PR Windows
checks, but original push Windows job `112045140196` fails pooled aggregate
recovery RPC p95: 170.268 ms >150 ms for peer 0, with 48/48 completed and
zero errors. All scheduler wrappers were downstream and never reached.
Exact wait/scheduler cause and original API priority are **NOT MEASURED**;
successful same-source checks do not replace the failed original. Only that
second logical command is now routed through the existing bounded trace and
verified Normal launcher, preserving flags, clocks, gates and one execution.
[Raw failed evidence](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#pooled-aggregate-hosted-timing-failure-before-scheduler-capture-2026-10-05)
remains historical failure. Focused helper and new original hosted checks,
then fresh resource preflight and Local32, remain required. **KI-006 OPEN;
Foundation 3L B — PARTIALLY READY; Node32 not run; no 3M or merge**.

2026-10-05 qualified Name candidate `b9f8ded29` reaches 32 actual clients
in fresh run `1072bd82-e3b6-4956-b919-778caa5dcaab` and still fails recovery.
All 32 cursors are below fence 23,246 at the unchanged 35,112,557-us bound;
reference sealing at 65,080,874 us only delays reporting. Completed Main
recovery ticks average 55.28 ms. The reference worker's exclusive interference
and stale-feedback incidence are **NOT MEASURED**. A narrow execution correction
separates live convergence measurement from frozen replay and refreshes current
native feedback before eligibility, preserving the original clock, exact work,
50-ms freshness, admission, ACK/retirement and F1 semantics. That candidate
passes four focused native CTest entries, including a real-GNS old-path
failure and corrected admission/denial/conservation. New hosted CI is required
before another actual Local32 run. [Failed evidence and cleanup](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#corrected-name-candidate-actual-local32-still-fails-recovery-2026-10-05)
remain preserved. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY; Node32 not
run; no 3M.**

2026-10-05 actual Local32 run `441c7f4c-870f-4e8f-92c9-66674adc86ff`
reaches production on native `9ae8f68c2` after all six original tooling
`999d3b0f` hosted jobs pass. It fails recovery convergence at the unchanged
31,088,518-us workload-derived bound: all 32 cursors are still below cessation
fence 23,240 at that deadline, and 29 remain incomplete at terminal shutdown.
All 1,466 post-cessation accepted frames match the frozen per-peer prefix
exactly. The 644 completed recovery ticks have median 59.519-ms work dominated
by preparation. Name size-preflight rejects already represented history and
unselected trailing records, causing avoidable discarded candidate work;
its exclusive physical contribution is **NOT MEASURED**. Qualify a narrow
exact-output correction and new native CI before retrying. Do not change
admission, freshness, recovery deadlines or F1 constants. Failed diagnostic
captures and shutdown-induced client disconnects do not establish provider
acceptance. See the [actual receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#actual-local32-recovery-convergence-failure-2026-10-05).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; Node32 not run; no 3M.**

2026-10-05 tooling `d66444f3` passes the corrected sampler and all 95 native
CTest entries plus 371 Python checks. Its original push `37275013641` then
fails five unchanged 150-ms RPC p95 gates in FULL_RESERVATION aggregate
recovery; observed p95 values are 162.058, 165.997, 163.524, 165.514 and
166.892 ms. All accepted requests complete without errors. The failed fourth
command `--reliable-workload-32` has no overlapping scheduler trace or measured
child priority; CPU/wall/sleep observations alone do not establish its cause.
The passing PR and GNS jobs cannot replace the failed push. Extend the existing
bounded fixed-case diagnostic to that exact command once, preserving its
arguments, order, latency gates and original exit; new CI is required before
Local32. No production/F1/admission change or physical retry is justified by
this evidence. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY.**

2026-10-05 original tooling `a4baec83` native push `37267234328` fails
the five-second resource-sampler startup gate (Windows 94/95; dependent Linux
skipped). Parent counter preparation is outside the timed startup; exclusive
child phases are **NOT MEASURED**. The child recompiles fixed C# already
prepared in its parent, and the workflow omitted the failed fixture's retained
raw directory. Qualify bounded counter-code preparation/loading and retain
phase diagnostics without extending startup/query/stop limits. New original
hosted CI remains mandatory before physical launch; a green PR job cannot
replace the failed push. Retained F1 PASS is unchanged. **KI-006 OPEN;
Foundation 3L B — PARTIALLY READY; no 3M.**

2026-10-05 Local attempt `78b900ef-4784-4cc2-8704-ce5c37edf332`
failed before its host listener or role launch. A separate harmless worker
ownership witness reproduced `ModuleNotFoundError: dependency`: the fixed helper
directory contains only the adapter and ACL module, while the verified per-run
stage owns the pinned dependency and Coordinator exports. The correction loads
and rechecks those stage-owned sources explicitly and preserves bounded startup
diagnostics plus the original launch error when cleanup is also unproven.
The original failed attempt remains failed; source and new original CI
qualification precede any new physical attempt. **KI-006 OPEN; Foundation 3L
B — PARTIALLY READY; no 3M.**

2026-10-04 Local32 bootstrap infrastructure failure: all six original hosted
jobs pass for tooling `929da7d0`; the previous `1aeb7221` failed run is
separately closed. Fresh run `68bfec9e-1335-4f45-b7ad-9ea502bd2592` proves
the projected Server UDP correction with 28 actual Ready clients, then fails
`clients_or_manifest_not_ready` at tick 1,201 before workload clock records.
The client launch loop synchronously samples process and adapter/CIM resources
between starts; retained same-host native timestamps include 6.357-second and
5.614-second launch gaps. The exact blocking OS call is **NOT MEASURED**.
Decouple bounded sampling from launch while preserving startup resource
coverage, process identity, the bootstrap bound and every acceptance limit.
The worker's original FAILED/false-reap terminals and missing capture index are
separate failure-path defects: cleanup truth needs persistent containment
independent of exit success, and stopped failure captures need explicit
diagnostic export that strict acceptance still rejects. Preserve the failed
receipts; separately prove current idle and retire this run's exact secrets.
See the [physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#local32-bootstrap-launchsampling-failure-2026-10-04).
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; no 3M.**

2026-10-04 Local32 game-UDP prerequisite: tooling `7a3e7ea8` passes its six
original hosted checks and the preceding `f0c18bed` failed run is independently
closed. Fresh run `1aeb7221-8c47-4ccd-98c1-389d486e1c4c` starts the unchanged
native Server from its exact compact projection, then slot 0 bootstrap times
out before Ready. Retained captures match 21 incoming requests and zero
responses. Current compiled firewall policy restricts apparently broad UWP
exceptions to package identities; the exact original WFP drop decision is
**NOT MEASURED**. The launcher had established coordinator TCP permission
without verifying game UDP permission for the new Server executable path.

The bounded correction verifies the sealed projection and a run-owned inbound
UDP 39450 rule restricted to both fiber addresses and the Private interface,
and reconciles only that unchanged rule on every launch exit. Stale names,
changed ownership/scope, explicit matching Blocks or differing effective
filters fail closed. Production transport/admission/F1 and installed services
are unchanged. The 240 farm and 47 optimized outer tests pass without skips,
with ROOT separately replaying the 12 focused game-rule cases. Current CI,
exact fresh failed-run cleanup,
Local32/real-TLS Node32 and final acceptance remain required. Original failed
terminals and incomplete captures are preserved. **KI-006 OPEN; Foundation 3L
B — PARTIALLY READY; no 3M.**

2026-10-04 second Local32 startup attribution: tooling `578edaa4` has all six
original push/PR Windows, Linux and GNS jobs green. The prior failed run's
six control secrets were separately retired with independently replayed
cleanup evidence. Fresh Local run `f0c18bed-722e-4820-86f6-20be1e6f60c1`
passes staged imports and capture configuration, then exits with native package
integrity failure before readiness. Its closed runtime contains the same 58
files and hashes as the passing startup diagnostic, but eight absolute asset
paths are 270 characters rather than 229. The pinned executable lacks the
Windows long-path opt-in. A startup-only native regression reproduces exit 3
with identical bytes at 270 characters and exit 0 for the unchanged Server and
Player from shorter roots. The exact syscall in the physical failure remains
**NOT MEASURED**; the native catch reports generic integrity failure.

The qualifier now rejects runtime member/ancestor paths beyond the native
package builder's existing 240-character limit before publication and during
prepared validation. Eighteen new boundary/role/helper regressions and the
existing 23 projection cases pass locally. No native production, admission,
F1 constant, transport policy, or installed-service change is made. Current
correction CI, this fresh failed run's exact secret retirement, corrected
Local32/Node32 provider qualification, and final acceptance remain required.
Neither historical failure is relabeled PASS. **KI-006 OPEN; Foundation 3L
B — PARTIALLY READY; no 3M.**

2026-10-04 hosted scheduling attribution: source `3e030710` Native PR
`37173701281`, Windows job `111351799079`, passes 95 CTest cases but fails
standalone command 3, FULL `upper` action 17 at 1892.3673 ms against 250 ms.
Commands 4/5 never start and dependent PR Linux is skipped. The retained,
loss-free scheduler trace measures 1889.0000 ms off CPU and 3.3673 ms scheduled
inside that action. Its largest 750.7253-ms ready/preemption gap coincides with
Compatibility Appraiser and its PowerShell child consuming approximately 93%
of four-core running time. Independent Windows Performance Toolkit decoding
joins every original CSwitch row, identifies the SYSTEM appraiser command and
records base-6 workload/launcher threads versus base-8/9 competitors. Original
API priority classes remain **NOT MEASURED**.

The fixed trace launcher now requests ordinary Normal class and verifies actual
class/main relative priority before resuming its owned child. A bounded API
regression reproduces unspecified Below Normal/Idle inheritance and verifies
explicit Normal under all three parent classes. All 33 helper tests pass in
normal and optimized modes without skips. No background task, service, workload
or latency limit changes. This corrects launch-policy dependence, not the
historical failed result; fresh original hosted CI remains required before any
new candidate adoption. Failed-run cleanup and both provider matrices remain
outstanding. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY; no 3M.**

2026-10-04 Local32 startup attribution: tooling `2537f4517` has successful
original push/PR Windows, Linux and GNS checks. Fresh Local run
`cf89463c-cd4a-4d18-849a-cb66b51ba97e` passes staged imports and strict capture
configuration, but the native server exits 3 before readiness. The official
NativeA ZIP and deployed Server both contain one undeclared native-package
member, `deployment-sha256.json`; every declared content size/hash matches.
CI appended this qualifier inventory after native package validation. The
qualifier had verified deployment bytes without establishing native runtime
closure. A source-owned clean runtime projection must preserve the original
envelope/pins and keep inventory evidence outside the executable package.
Original failed terminals remain failed; supplemental cleanup must prove idle
and retire the six exact secrets separately. Local service, Node32 and final
acceptance remain **NOT MEASURED**. Retained F1 PASS is unchanged.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY; no 3M.**

The clean-projection implementation is now locally qualified: 23 projection
cases, 228 farm Python tests, 32 acceptance tests, and actual bounded NativeA
Server/Player startup from unchanged declared content pass. No bind/connect or
provider measurement occurs. Required current-source CI, exact failed-run
secret retirement and fresh Local32/Node32/final acceptance remain outstanding.

2026-10-04 decoder continuation: the development Full native child passes all
eight cases, but its original diagnostic fails at the obsolete five-million-row
cutoff with only 309,432,716 CSV bytes. Removing that independent cutoff retains
the existing 512-MiB byte and 180-second time bounds. The corrected SDK helper
passes 31 tests in both normal and optimized Python modes without skips. A
separate read-only replay decodes the unchanged ETL into 7,731,540 rows and
478,326,842 bytes in 16,609 ms without reported loss or truncation. The original
diagnostic remains failed; no workload or capture is rerun. New original hosted
CI and independent candidate qualification still precede physical adoption.
**KI-006 OPEN; 3L B — PARTIALLY READY**.

2026-10-03 c33 original CI continuation: Native PR `37158397178` fails logical
command 3, FULL_RESERVATION `--reliable-workload`, upper case. RPC p95 is
218.8903 ms against 150 ms; action 17 is 556.5228 ms against 250 ms. Native
95/95, helper 20 and hosted tooling 295 pass; dependent Linux is skipped.
Fourth/fifth commands never start, so no scheduler trace measures this failed
invocation. Request-linked runtime overlaps are known; their OS/blocking cause
remains **NOT MEASURED**. The next correction instruments that original command
using the existing bounded Full helper exactly once, preserving all gates and
arguments. Dormant V5 stays unadopted with null pins. No physical attempt or
production-policy change occurred. **KI-006 OPEN; 3L B — PARTIALLY READY**.

2026-10-03 aggregate diagnostic continuation: source `8854feecf` adds complete
bounded request/resource evidence and preserves unsigned native failures through
signed process exits and all five CI guards. A fresh development trace passes all
three phases with 7,424 paired records, no loss and verified cleanup; 20 noncapture
tests pass without skips. The original CI p99 failure remains unexplained, and
all earlier failed development/physical receipts remain failed. New original
hosted CI and a separately reviewed launcher must qualify before physical work.
No production or acceptance invariant changes. **KI-006 OPEN; 3L B — PARTIALLY READY**.

2026-10-03 continuation after capture-root qualification: source `3c8f65d39`
passes 315 local tooling tests and its original PR Windows 95-case CTest/tooling
steps, but Native PR `37151679339` fails three FULL_RESERVATION aggregate RPC
p99 gates in the fifth standalone's normal phase. All requests complete and
no pooled F1 first-send failure is measured. Aggregate request endpoints were
absent, so the exact cause remains **NOT MEASURED**. Request-linked bounded
timing/scheduler evidence must qualify before another physical launch; no
threshold or workload is weakened. Dormant V4 is not adopted or executed.
The failed Local `b52d6e7b` separately has all six secrets retired and idle
closure, with original failed receipts preserved. Retained F1 PASS remains
valid; **KI-006 OPEN; Foundation 3L B — PARTIALLY READY**.

2026-10-03 20:30 UTC continuation: the client resource gate passed with 19.177
GiB available at 19:52 UTC. Fresh Local run
`b52d6e7b-6ebb-44e2-b12c-a2b4fb88bbc0` reached its control barrier, then both
capture controllers failed before capture readiness because staging had not
created their sealed per-run capture parent directories. Complete bounded
stderr proves `WinError 2` at strict configuration validation. Neither native
farm nor production service was measured. Historical failed role terminals
retain their unproven child-tree cleanup state; subsequent cleanup requires a
separate exact-run closure. The correction provisions only the verified sealed
capture parent under its actual endpoint identity and exercises the strict
consumer before role launch. Full qualification and a fresh candidate are
required before another attempt. Local32, real-TLS Node32 and final acceptance
remain unqualified; **KI-006 OPEN; Foundation 3L B — PARTIALLY READY**.

The following 15:10 UTC checkpoint is historical:

2026-10-03 15:10 UTC checkpoint: current tooling source `1ccefb336` passes both
original Native workflows (95 Windows / 53 Linux cases each, tooling and five
standalones) and both original GNS sanitizer workflows (10 cases each). Original
artifacts and executed checkout identities are independently reconciled. The
controlled worker's complete 95-case/five-workload attempt `da348bc1` also passes
after a prospectively qualified short-TEMP environment correction. Historical
hosted timing/F1 failures and earlier controlled failures remain failed; new
passing observations do not attribute their unmeasured causes. See the
[current qualification receipt](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md#current-tooling-and-controlled-capacity-qualification-2026-10-03-1510-utc).
The physical native candidate and acceptance gates are unchanged. Client free
memory is 7.781 GiB against the required 8 GiB at 15:09:45 UTC. Fresh Local32,
real-TLS Node32, parity and final acceptance/audit remain unmeasured. **KI-006
remains OPEN; Foundation 3L remains B — PARTIALLY READY.**

The original `138510b02` push/PR Native runs are both terminal failures,
with both corresponding GNS sanitizer runs successful. Push run `37115422832`
passed all 95 CTest cases, then failed FULL_RESERVATION mixed Event 238 at
435.3776 ms. Its exact interval does not intersect any retained maximum-phase
span; the 3399.7984 ms client-poll maximum begins 177.4484 ms **after** that
Event completed. It cannot explain the failed Event. PR run `37115424856`
passed 94 of 95 tests and failed the statistics-boundary fixture's unchanged
F1 predicate after successful byte/ACK/retirement conservation. The original
log lacks that failing grant's exact first-send timeline. The fixture now
prints its original bounded completed-grant snapshot and segment records on
F1 failure as well as conservation failure, without changing either predicate.
Neither historical failure is classified as an infrastructure failure, and
neither is replaced by a passing diagnostic or a different host's result.

The retained manual scheduler diagnostic from hosted run `37115431988` passed
its unchanged workload but its original decoder classified 299,065 CSwitch
version 5/28-byte events as unsupported, leaving diagnostic coverage
`INCOMPLETE` and the hosted job failed. Offline native replay identified one
exact observed version 5 layout and reproduced the original 160,537 accepted
CSV rows byte-for-byte. The decoder now recognizes only its four proven common
scheduler fields; this implementation correction does not change the original
run's result or qualify the cause of prior RPC/Event timing failures. A fresh
hosted execution and causal analysis remain necessary.

2026-10-03 causal-diagnostic continuation: head `457d9be28` push Windows
passes 95 CTest cases and the standalone workloads, but PR Native run
`37110761630` fails FULL_RESERVATION recovery RPC p99 (491.791 ms) and
Event RTT (491.774 ms). Recovery step 50 spans 423.31 ms across sequential
runtime/session calls with zero measured, quantized thread/process CPU
increments. This does not distinguish a subordinate wait from descheduling;
the exact slow Remote identity and kernel thread states were not measured.
Fixture-only bounded chronology now retains those identities, original
submission/callback timestamps, native thread IDs, QPC anchors and paired
maximum phase intervals for a causal scheduler diagnostic. The failed run
remains failed. No latency threshold, workload, native candidate or provider
gate changes; fresh Local32 remains unlaunched.
One controlled worker execution of the chronology fixture passes all original
FULL workload gates and verifies 745 Remote records, 71 actions, 16 clock
anchors and 72 paired phase spans. Recovery RPC p99/max is 36.7056 ms and Event
maximum is 36.6985 ms. This validates the observer on that host, not the cause
of the hosted failure or a replacement for required CI.

2026-10-03 08:43 UTC continuation: fresh Local32 remains unlaunched after the
staging correction. Later hosted qualification exposes distinct failures:
Native `37106409866` fails recovery RPC/Event timing with nonexecuting host
time; `37107293083` fails the ACK statistics-boundary combined assertion and
strict four-grant F1; `37107296441` fails recovery RPC/Event/action timing.
The four-grant peer-0 native timeline independently reproduces a running
deficit of 86,063,889,408 byte-us while finite completion passes at 35,210 us.
The exact ACK predicate and native sender cause remain NOT MEASURED in those
historical logs. Failure-only diagnostics retain all predicates and all four
peer timelines. One controlled-worker execution of each updated fixture passes
at `018cc2883`; that does not erase or explain the hosted failures. Required
hosted qualification and the full provider gates remain outstanding.

2026-10-03 UTC fresh funded-ACK F1 checkpoint: execution source `9ae8f68c2`
passes physical run `454bf4f8-c8f2-4c18-9866-1b61218da514`, lifecycle
`7a48260b-6911-4394-bbb5-65a65e17bac0`. Independent raw replay verifies
128 maximum grants, four peer service curves, 32 common drain intervals,
complete zero-loss bidirectional captures, gameplay, exact retirement,
successful lifecycle and restored endpoints. An offline-only verifier fix
correctly binds preassignment request UUIDs to the later assigned lifecycle;
physical evidence and production behavior did not change. See the
[fresh physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#funded-ack-candidate-f1-physical-phase-1-passed-2026-10-03-utc).
Farm32 near-capacity recorder evidence now passes with separately measured
cleanup in `6e9b80d8-671c-4870-9566-63f67b803a4b`: a 15,050,735,616-byte ETL,
all 9,669,000 marked packets in both captures and zero recorder loss. The raw
outer cleanup failure and 668 synthetic client receive gaps remain unchanged;
the hash-bound supplemental closure records later exact ownership/socket
checks. See [capture receipt](tools/physical-qualifier/docs/FARM32_ETL_NATIVE_STOP.md).
The 07:12 UTC client preflight now passes with 11,806,433,280 B available.
Local run `d05185d7-b2dc-4c3c-8a78-1ad4c782faed` then stopped before capture or
workload because the staged controller's `farm_capture_directions` dependency
was omitted; isolated worker Python also needs explicit sibling import setup.
Both-host import-only reproduction confirms this infrastructure defect. Failed
receipts are preserved; later cleanup verifies processes/ports/capture clear
and run secrets retired. Both 32-client provider matrices and final acceptance
remain unmeasured; corrected staging must qualify before a fresh attempt.
Historical synthetic socket-loss attribution is not a new pooled-service gate.
**KI-006 OPEN; Foundation 3L B — PARTIALLY READY.**

2026-10-03 UTC diagnostic checkpoint: candidate `9ae8f68c2` passes the
exact-source hosted Windows Release, Linux ASan/UBSan and GNS sanitizer jobs.
Original JUnit artifacts independently verify 95 Windows, 53 Linux and 10 GNS
tests; source-owned CI and official package verification both pass. The installed native-stop diagnostic
`a17d3e70-d5c7-428e-afa2-2277ab550e3a` preserved every marked packet in both
captures, but the client application missed 629 valid captured datagrams.
The precise Windows receive-path loss remains **NOT MEASURED**. A subsequent
manually elevated drop-diagnostic setup failed before capture because Windows
ellipsized its filter name. Fixed-input, ownership-checked Administrator cleanup
has now removed its exact retained filter. The corrected short-name helper
completed fresh run `ccd6f159-acd1-4b43-bb69-b58947e4970f`: both applications
received every DATA packet, both full captures contain all 3,460,300 marked
packets with zero reported capture loss, and endpoint/filter cleanup passed.
Its result is **DIAGNOSTIC_ONLY_NOT_NEAR_CAP**. The drop-only observer contains
no drops and all-zero flow counters, so positive observer coverage is
**NOT MEASURED**. The historical 629-packet loss remains unexplained; its failed
receipt and both failed/incomplete setup receipts remain unchanged.
See the [complete native-stop checkpoint](tools/physical-qualifier/docs/FARM32_ETL_NATIVE_STOP.md).
The client briefly reported 8.54 GiB available, then fell below 1 GiB; the latest
post-diagnostic reading is 4.36 GiB. The unchanged 8-GiB provider preflight is
not currently cleared. No fresh F1,
Local/Node provider or final acceptance PASS is claimed. **KI-006 OPEN;
Foundation 3L B — PARTIALLY READY; no 3M or merge.**

Capture-infrastructure implementation checkpoint: the Farm32
[exact-session native ETW Stop candidate](tools/physical-qualifier/docs/FARM32_ETL_NATIVE_STOP.md)
has bounded ownership, partial-Start/expired-lease cleanup, retained native-loss
evidence, and UTF-8-without-BOM marker tests. A separate 5-GiB diagnostic
preserved the previously affected ETL band and both captures independently
contain every marked packet, but that run still failed with 290 client
application receive gaps. Neither it nor source/mock validation qualifies the
full near-capacity profile. Fresh capture qualification and subsequent
provider gates remain outstanding; **KI-006 OPEN; Foundation 3L B — PARTIALLY
READY**. Historical F1 physical PASS is unchanged.

2026-10-02 causal recovery implementation checkpoint: the
[C3/C5 cessation-fence amendment](devdocs/CurrentArchitecture/PooledReliableServiceRecoveryContract3L.md#causal-cessation-fence-amendment--2026-10-02)
now has generation-safe source evidence, a finite accepted-prefix verifier and
an independent offline reconciler. The immutable frozen reference includes
captured pending/in-flight relevance planning; continuing motion remains live.
Thirty-two tracker cases, 37 offline causal cases and the actual production
source R1–R10 regressions pass. These are deterministic results, not a fresh
Local or real-TLS Node 32-client provider qualification. The source tests also
exposed and corrected missing preparation evidence and zero fingerprints in
the planned-frame path; accepted bytes are now joined to their exact prepared
candidate before payload ownership moves.

A separate controlled old/new regression proves speculative, unaccepted Leave
could retire server Character materialization while the client received no
structural bytes, diverge materialization epochs and suspend owner actions.
Retaining committed materialization until accepted structural removal fixes
that reproduction, including repeated reversals and accepted Leave/reentry.
The exact local-refusal branch in historical run
`43af4af0-06de-49b6-917d-f0557816b9ab` remains **NOT MEASURED**; this new
reproduction does not retroactively supply missing evidence. See the
[current validation ledger](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md#causal-recovery-and-materialization-corrections-deterministically-validated-2026-10-02).

Final execution-changing candidate CI and fresh provider qualification remain
outstanding. The client `client workstation` has approximately 1.27 GiB available
against the unchanged 8-GiB preflight minimum; the worker `qualification worker` has
approximately 19.5 GiB, which does not waive the client gate. Provider execution
still requires all existing preflights. The established F1 physical Phase
1 PASS below remains valid. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY;
no 3M.**

The entries below are historical checkpoints at their recorded revisions.

2026-10-01 corrected F1 Phase 1 checkpoint: [fresh physical run](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#corrected-f1-physical-phase-1-passed-2026-10-01)
`e120a1f0-47ae-45e0-869f-9d0450795bc4` passed with four real clients,
128 exact 512-KiB grants, all finite/running F1 peer curves, 29 common
four-grant first-send episodes, and the derived pool bound. Accepted and
retired both reached 67,134,512 B; captures were bidirectional for all four
tuples with zero reported loss, and the physical coordinator, outer lifecycle,
and cleanup all passed. This resolves the F1 Phase 1 transport-service blocker
recorded below without changing any F1 constant or the 2 MiB/s admission
model. The distinct 32-actual-client Local and real-TLS Node matrix, then the
final Foundation 3L acceptance sweep, remain **NOT MEASURED**. The current
benchmark still needs a qualified 32-actual-client farm rather than protocol
observers. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY; no 3M.**

2026-09-30 final F1 Phase 1 checkpoint: the [second and last authorized fresh
attempt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#f1-phase-1-reached-native-drain-and-failed-its-running-bound-2026-09-30)
passed the corrected control and server-readiness barriers, connected four
actual GNS clients, and captured all four tuples in both directions. Two
legal 1,258-byte structural grants delayed their final 123 unique first-send
bytes and exceeded the unchanged 18,025,216,000 byte-µs within-grant bound
under valid/current native feedback. This is an **F1 PRODUCTION SERVICE
FAILURE**, even though the separate finite completion envelope passed.
No common four-peer interval or maximum-grant qualification occurred.
The bounded retry budget is exhausted; accepted bytes converged and both
endpoints were restored. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY.**
The next task is native transport/packetization timing attribution and an
explicit architecture decision before further physical authorization.

2026-09-30 post-control-correction F1 checkpoint: a fresh attempt reached the
real worker child, launched capture and the pinned F1 server probe, then
stopped because the qualifier required a `event=listening` text marker absent
from the F1 binary. A worker-local no-client loopback diagnostic verified that
the probe owned the correct UDP port throughout the six-second timeout while
the marker remained absent. No client probe or F1 grant began, so physical
F1 service is **NOT MEASURED**. [Receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#f1-phase-1-stopped-at-an-impossible-server-live-marker-2026-09-30).
The corrective qualifier uses live PID-owned socket state; its deterministic,
package, CI and fresh physical preflights are required before the one remaining
bounded attempt. **KI-006 OPEN; Foundation 3L B — PARTIALLY READY.**

2026-09-30 F1 physical checkpoint: the [single F1 Phase 1 attempt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#f1-physical-phase-1-stopped-at-the-worker-control-barrier-2026-09-30)
stopped before GNS or capture when the actual worker endpoint timed out
connecting to the client control barrier. Interactive normal-LAN preflight
had passed, but did not qualify that exact execution path. The staged files
and worker candidate payload were rolled back; no F1 physical service metric
was measured. **KI-006 remains OPEN; Foundation 3L remains B — PARTIALLY
READY.** The next gate is control-connect diagnosis and deterministic
qualification before a separately authorized fresh F1 Phase 1 attempt.

2026-09-29 F1 architecture correction: [D01's F1 amendment](docs/adr/D01-pooled-service-curve.md#f1-amendment--finite-active-grant-drain-capacity-2026-09-29)
defines 16 MiB/s as finite accepted-grant first-send drain capacity, with a
separate within-grant running-rate proof. It supersedes generation-persistent,
semantic-busy and sustained post-credit-offer service interpretations without
changing 2 MiB/s peer admission or ACK-gated grant ownership. Deterministic
tests obtain four exact 512 KiB grants through production admission, verify
their finite and common running curves with controlled first-send events, and
retire all four receipts. Native attribution, deliberately slow service,
asymmetric grants and credit/ACK gaps pass separate deterministic checks.
Physical Phase 1 remains pending; KI-006 stays OPEN and Foundation 3L stays
B — PARTIALLY READY. Older entries
below record their original checkpoint and are not F1 evidence.

The [D01 service-curve decision](docs/adr/D01-pooled-service-curve.md)
supersedes the short ACK-positive window rule discussed in the 2026-09-28
receipt below. That receipt remains historical; no D01 physical Phase 1 has
run and this issue remains open.

2026-09-29 D01 implementation checkpoint: native and qualifier regression
suites pass, and a D01 candidate probe and exact-source manifest are staged
separately from the installed readiness probe. A worker-local four-process
loopback preflight failed the new per-peer curve during its first full grant:
the native maximum deficit reached 772,421,812,288 byte-µs against the exact
101,911,296,000 byte-µs bound. This is a charged service gap, not an added
handoff exemption or a physical Phase 1 result. The next physical Phase 1
attempt remains unexecuted and KI-006 remains open.

Current 2026-09-28 preflight: the worker's updated 30-second capture service
passed installed-runtime and 26.656-second ETL export qualification. The
32-wave four-peer workload candidate remains unqualified. Bounded loopback
variants accepted and retired over 67 MiB aggregate with four-grant high
water, but the corrected latest run formed zero all-peer eligible windows and
retained a real feedable below-floor interval. ACK-positive samples were
interrupted by ACK-empty samples; 17 synthetic evaluator cases pass, including
an idempotency regression for an earlier double-counted diagnostic summary. The
apparent terminal GNS limit result was misclassified: native result `3` is
`k_EResultNoConnection`, after the qualifier producer exhausted its
512-sample cap and shut down. This is now an architecture decision about the
existing queue/grant and per-window ACK-positive measurement contract. No
fresh physical Phase 1 attempt was launched and the physical probe pin was
unchanged. The 16-MiB/s floor, POOLED_SERVICE profile, and all later
acceptance gates remain unchanged. [Current receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#local-four-peer-contract-remains-blocked-after-bounded-demand-correction-2026-09-28).
KI-006 remains OPEN; Foundation 3L remains B — PARTIALLY READY.

Single diagnostic Phase 1 attempt, 2026-09-28: **OPEN / UNDERFED QUALIFICATION
WINDOW; CAPTURE EXPORT FAILED AS RUN.** Four real clients reached Ready and
four grants activated, but 4,449 sampled journal-demand rows yielded only
two four-grant attributed-backlog rows and no eligible service-floor interval
or qualified batch. The producer completed 83 RPC and 82 Event samples
without a terminal scheduler rejection; the worker failed the sustained
overlap proof and the clients then lost the server. The old 6.714-ms under-floor
row remains indeterminate. A complete client pcap was finalized, while the
worker service's fixed 15-second hook deadline interrupted an export later
measured at 19.262 seconds. Post-run raw-ETL recovery proved all four
bidirectional tuples and cleared the owned service state, but did not change
the failed capture gate. A bounded 30-second helper source correction and
45-second endpoint acknowledgement wait have local regression coverage;
the installed service is unchanged. The temporary worker probe was rolled
back, and the one permitted physical attempt was not retried. Canonical
per-peer/aggregate service, later 3L gates and 32 actual clients remain
**not measured**. [Detailed receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#one-diagnostic-phase-1-attempt-no-sustained-four-grant-window-2026-09-28).
KI-006 stays OPEN; Foundation 3L remains B — PARTIALLY READY; no 3M or merge.

Post-run attribution, 2026-09-28: the corrected Phase 1 under-floor row is
**INDETERMINATE** as a canonical service test. The 16-MiB/s arithmetic is
correct, but continuous feedable four-peer backlog and the ordering of the
producer's terminal transport rejection were not recorded. The producer's
bounded gameplay cadence does not establish a flood defect. Local abort
capture finalization and service-stop acknowledgement are corrected with
regression coverage; neither the new instrumentation nor these adapter
changes had been deployed to the physical endpoints at that checkpoint. The
single later diagnostic run is recorded above.
See the [attribution receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md#post-run-attribution-of-the-corrected-phase-1-stop-2026-09-28).
KI-006 stays OPEN and Foundation 3L remains B — PARTIALLY READY.


Corrected strengthened four-client Phase 1, 2026-09-28: **OPEN / FAILED
SERVICE-FEEDBACK GATE; CAUSE NOT YET ISOLATED**. The qualifier now launched
exactly one producer and three non-producers. The runner-owned tunnel proof
passed, four actual GNS clients connected and wave 1 began. Pinned native
feedback observed four active grants with journal demand, then one peer
first-sent 38,995 B in 6,714 microseconds against the unchanged 112,643-B
floor. The worker recorded `floor_failure=1` and zero qualified four-grant
batches. The producer client also saw `Transport rejected scheduler
submission`; the evidence does not establish its causal order with the floor
failure. Client abort capture was incomplete and worker capture stop timed
out at the endpoint, so the full capture gate also failed. Both endpoint and
outer lifecycle verdicts were FAIL. The single corrected attempt was not
retried; temporary state was cleaned and evidence retained in the
[current physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md).
Phase 2 Local/Node, 32 actual clients and final acceptance are not measured.
Next: attribute the GNS submission status, native feedback interval and abort
capture finalization before a correction or separately authorized physical
attempt. Preserve the service targets. KI-006 remains OPEN; Foundation 3L is
B — PARTIALLY READY; no 3M or merge. Historical updates below retain their
original scope.

Production-GNS Phase 1 on direct static fiber, 2026-09-24: **OPEN / STOPPED ON
INCOMPLETE FOUR-GRANT PROOF**. Four actual GameSession clients applied eight
512-KiB waves. Native feedback recorded exact accepted=retired 16,802,660 B,
first sent=ACKed 16,833,199 B and zero retransmission, with no below-floor
interval. Qualified four-grant overlap occurred in only three of eight waves;
the prescribed probe exited 1. This demonstrates no path-loss budget failure,
but does not establish repeatable required service. The 32-actual-client Local
and Node matrix, action/recovery and final Foundation sweep are not measured.
KI-006 remains OPEN; [physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md).
The later one-client physical readiness retry PASSED with bidirectional
captures. One separately authorized four-client readiness attempt then reached
four distinct GNS connections, server Ready/active 4/4 for the canonical
interval, and four clean client closes. It failed the capture gate: the client
raw pcapng ended mid-block and the worker miniport missed inbound traffic for
two of four source ports. A single later run independently qualified corrected
client finalization, worker NDIS capture and four-client coordinator labeling
before launching. Its physical results passed: four actual GameSession Ready
clients, four clean closes, both complete captures with every tuple in both
directions, and `FOUR_CLIENT_READINESS_ONLY` success at both endpoints and the
physical coordinator. The outer lifecycle adapter nevertheless returned FAIL
after its server agent ended `NEEDS_USER/MISSING_CAPABILITY` despite a successful
host result. The run was not retried; cleanup passed. Four-client physical
readiness evidence is recorded, while lifecycle wrapper completion and
strengthened Phase 1 funding remain open; see the
[physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md).
Next: reconcile the lifecycle wrapper status before treating the physical
prerequisite as fully closed. The bounded actual-GNS structural workload still
requires separate authorization and sustained qualified four-grant backlog with
complete host measurements; the unchanged
32-client matrix remains gated on Phase 1. The pre-existing static `/30` plan is retained as a
candidate deployment configuration; temporary scoped rules were removed.

Current funding review 2026-09-23: **OPEN / REAL-GNS PHYSICAL QUALIFICATION**.
The accepted [decision B](devdocs/CurrentArchitecture/PhysicalFundingGateReview3L.md)
establishes raw capacity and supersedes the synthetic zero-loss/NDIS-attribution
prerequisite in historical updates below. Preserve the fixed POOLED_SERVICE
profile; measure real transport cost, unique service and exact retirement under
static dedicated-link addressing. A healthy bounded four-grant actual-client
probe must precede both canonical 32-actual-client Local/Node runs. Those runs
remain required before closure. No merge, final 3L acceptance or 3M is implied.

Approved receive-handoff retry 2026-09-23: **OPEN / INSTRUMENTATION STOP**.
Expanded NBL/NDIS/TCPIP/WFP tracing reproduces 167 missing sequences after
the last observed filter edge and before TCP/IP. The verified retained suffix
contains 323,058 packets at each pre-TCPIP edge versus 322,891 at TCP/IP/application.
No native drop reason or distinct NBL metadata joins the loss. NDIS throttling
ends 120.6 ms before the burst and does not identify its owner. Two clean
three-second controls without a correction do not establish funding repeatability.
No supported correction was selected; DHCP, rules and captures were restored.
Next: Windows/NDIS or vendor-assisted indication/return ownership and queue
telemetry, then a justified correction and the unchanged funding matrix.

Direct fiber update 2026-09-23: **OPEN / PHYSICAL FUNDING NOT ESTABLISHED**.
The [10 GbE receipt](devdocs/CurrentArchitecture/FiberPhysicalPreflight3L.md)
confirms the installed direct Mellanox path and 9.246–9.471-Gbit/s TCP. WFP
tracing identifies WSH Default Inbound Block filter 147332 at IPv4 ALE
receive/accept on a local/raw path. Matched DHCP → static same-address → DHCP
profiles give 140.840 → 900.001 → 145.683 Mbit/s, NETIO shares
64.646% → 2.745% → 66.549%, and FindCacheMatch shares 44.356% → 0% → 46.308%.
AFD tracing directly observes DHCP service PID 2984 creating a raw UDP socket.
The default WSH block is not bypassed; static remains a reverted diagnostic
configuration pending a qualified physical profile and accepted address plan.
Elevated receiver tracing now localizes the final 2,244 missing sequences
after the last filter upper edge and before TCP/IP's capture point. Every
sequence observed at TCP/IP reaches the application. Removing Npcap's fiber
binding does not eliminate loss and is reverted. A 29.657-ms receiver gap is
29.644 ms blocked, then 6 microseconds runnable before scheduling: receiver
affinity/priority tuning is not supported. The exact upstream handoff queue
and drop reason remain unobserved; loss is intermittent and not causally bounded.
The requested stop applies; the final funding matrix was not run. No Engine
defect or hard fiber ceiling is established. Original DHCP, addresses, bindings,
NIC settings and cleanup are verified. Instrument that receive handoff's
queue/indication ownership, establish a supported correction, then demonstrate
repeatable
UDP funding against the unchanged 805.306368-Mbit/s
envelope, then qualify 32 actual clients through both Local and Node. Those
service/resource/cleanup gates remain **not measured**. Foundation 3L remains
**B — PARTIALLY READY**, final acceptance is deferred, and 3M remains blocked.
The September 15 deferred-cable statement below is historical.

Physical resumption update 2026-09-15: **OPEN / PREFLIGHT INCONCLUSIVE**.
The [current physical receipt](devdocs/CurrentArchitecture/PooledPhysicalQualification3L.md)
now records three independent TCP trials each way and sequence-accounted UDP
on the current 7950X3D/5900X LAN against the unchanged 96-MiB/s envelope.
Clean trials exceed the envelope, but reverse UDP loss, pacing variation and
one playback-window failure remain unattributed. Missing completed frames in
that failure are not exact network packet loss. The conservative gate is not
passed; no hard 1-GbE limit or Engine defect is established. The earlier local
firewall privilege blocker was avoided with client-initiated pull connections.
All four temporary worker rules and all benchmark processes are gone.

The operator confirms **no direct cable yet**; the planned **25 Gb fiber cable
is deferred until delivery**. Current intermediate hardware is unidentified;
future fiber capacity is not measured. Identify the installed path and repeat
attributable preflight, then, if it passes, implement the smallest missing
actual-client harness and run the unchanged Local/Node workload in the same
task. Both 32-actual-client runs and all their service/resource/cleanup metrics
remain **not measured**. Production Engine/loopback qualification is retained;
3L remains **B — PARTIALLY READY**, not ready to close, with no 3M or merge.

Name correction update 2026-09-14: **OPEN / WORKER PRODUCTION QUALIFICATION COMPLETE**. The
[integration receipt](devdocs/CurrentArchitecture/PooledReliableServiceIntegration3L.md#known-object-name-correction-2026-09-14)
records the acceptance-safe Name suffix correction at `555354bb5`, with recovery
measurement corrected at `ab3f0d61d`. MSVC, Clang sanitizers, the established full
GNS scope and qualified Local/Node 32/200 simulated-peer regressions pass.
Structural/mixed convergence is 1.638/1.682 seconds on MSVC and 1.980/1.986 seconds
under sanitizers; service recovery is separately below 1.12 seconds, with exact
debt conservation and zero raw journal remainder at 20 seconds. The accepted
profile, gameplay guarantees and barrier/acceptance semantics are unchanged.

The receipt requires terminal-green hosted checks for the executable source and
consuming publication before final qualification handoff. Once those gates pass,
the exact next task is the **separate funded 32-actual-client Local/Node physical
qualification**; that evidence is **not measured** here. Production code and
loopback results do not close this physical gate. Foundation 3L remains
**B — PARTIALLY READY**, and 3M remains **BLOCKED / NOT STARTED**.

Historical production integration stop 2026-09-14: The isolated
checkpoint based on `222c5beb3` implements pooled credit/grants, exact native
retirement and generation cleanup, but its canonical structural and mixed
overload cases each retain 7,248 journal records after the fixed 20-second
recovery deadline. The [historical stop receipt](devdocs/CurrentArchitecture/PooledReliableServiceIntegration3L.md#production-recovery-conflict-2026-09-14)
records the 180-MiB workload versus 2-MiB/s peer-credit conflict, exact debt
conservation and limited passing gameplay evidence. The model's one pending
group does not cover the retained authoritative history. Reconcile that
contract before continuing integration or physical qualification; do not
retune the profile or discard history to obtain a PASS. This source is not
qualified by prior CI. Foundation 3L remains **B** and 3M remains blocked.

Retirement-attribution update 2026-09-14: **OPEN**. The
[current qualification receipt](devdocs/CurrentArchitecture/ReliableTransportFeedbackProof3LValidation.md#retirement-attribution-qualification-2026-09-14)
records exact sender-local native message retirement at `a5a182ff9`, 12/12 mixed
cases and the real-GNS identity proof on MSVC and Clang sanitizers. Native CI
passes 58/58 MSVC and 50/50 Linux sanitizer tests; GNS CI passes its five transport
tests and full established scope. Native attribution is **READY FOR POOLED-SERVICE
INTEGRATION**. The attribution blocker is closed; the
[historical integration stop](devdocs/CurrentArchitecture/PooledReliableServiceIntegration3L.md)
remains evidence that aggregate ACKs cannot identify structural retirement.
Production receipt propagation and `POOLED_SERVICE` admission are not implemented;
physical 32-client qualification remains not measured. Foundation 3L remains
**B — PARTIALLY READY**; 3M remains blocked.

Native feedback update 2026-09-14: **OPEN**. The narrow pinned-GNS feedback
boundary is implemented; its [receipt](devdocs/CurrentArchitecture/ReliableTransportFeedbackProof3LValidation.md)
records native ACK/payload semantics, generation/teardown, checked overflow,
real-GNS fixtures and sanitizer gates. This supplies observations for the next
separately authorized pooled-admission task. It does not implement
`POOLED_SERVICE`, fund a physical path or qualify 32 actual clients. Foundation
3L remains **B — PARTIALLY READY** and 3M remains blocked.

Update 2026-09-14: **OPEN**. The selected Option C design/model now passes all
33 existing model and nine registered hardening cases (**42/42**) in the
networking-contract test. The [proof receipt](devdocs/CurrentArchitecture/PooledReliableServiceProof3LValidation.md)
records debt conservation, the unchanged FIFO gameplay bound, feedback freshness,
slow-peer regrant protection and the corrected pending-versus-committed test
expectation. No model/profile retuning or production networking change occurred.
The production pooled-service implementation remains **NOT IMPLEMENTED**;
actual 32-client physical qualification remains **NOT MEASURED**. A model-target
1 GbE envelope is not measured/funded service. Implementation readiness also
requires matching docs validation and required current-source terminal-green CI.
Foundation 3L remains **B — PARTIALLY READY**; no 3M. Earlier receipts below
retain their source/profile scope and do not close these remaining gates.

Update 2026-09-13, physical preflight: **OPEN** for the intended 32-actual-client
profile. The [hardware receipt](devdocs/CurrentArchitecture/PhysicalDeploymentPreflight3L.md)
finds a 1 Gbps active link on the inspected worker, below the accepted 32-peer
2.147 Gbps application reservation / 4.295 Gbps aggregate backend ceilings.
The task stops before client execution; this is a physical funding shortfall,
not an attributed engine defect. No new physical scale or headroom is measured.
A 10 Gbps dedicated host/path is only a candidate. Hypothetical 200/500-client
support is not a product requirement or the reason this issue remains open.

Update 2026-09-13, disposition **B — narrowed, OPEN**:
[qualified recipient-service evidence](devdocs/CurrentArchitecture/ContentClientScaleQualification3L.md#recipient-service-qualification-2026-09-13)
passes Local and Node with 32 and 200 protocol peers, eight root-motion
Characters/eight recipients each and a contract-compliant Remote/action mix.
All qualified due/accepted states are observed, with zero unresolved due work,
lateness or scheduler rejection. RPC/Event/action targets, structural
convergence, all-interval message/byte budgets and measured shutdown ownership
pass. Due→observation maxima are 72.5193/72.2049 ms at 32 and 76.4958/65.6693
at 200 (Local/Node); the 200-peer raw cadence guard can still exceed 250 ms.
No production correction or historical guard relaxation is retained.

This has one actual gameplay client per case. New Character-fanout service with
32 actual GameSession clients and a funded physical deployment's actual-path
capacity remain not measured. Historical 200/50 remains over-limit;
its later reload also leaves 199 unresolved forecast records, without missing
produced/accepted observations. Do not claim whole-stress-trial cadence closure
from the passing load join. These limitations are explicit, not a new renderer
latency requirement. KI-006 is not resolved and Foundation 3L is not Ready.

Update 2026-09-13, joined attribution: [per-state evidence](devdocs/CurrentArchitecture/ContentClientScaleQualification3L.md#joined-recipient-attribution-2026-09-13)
classifies the ~650-ms 200/50 gap as mixed cadence/shared-fixture timing. The
next due state reaches observation in 52.2210/50.1847 ms Local/Node; the raw
656.3057/649.8674-ms interval includes 12 correctly scheduled ticks and
250.5823/245.2356 ms of serial observer work. All 45,120 recipient-state keys
match through acceptance and observation. Complete forced-fanout accounting
also fails this diagnostic's peer/global reliable message-count envelope.
No single production owner is established; no production optimization or guard
relaxation is retained. Qualified real-client scale remains open, not disproved
or closed by this unqualified shared-harness result. See diagnostic `7b299ab61`.

Update 2026-09-13: the [current-source client/scale receipt](devdocs/CurrentArchitecture/ContentClientScaleQualification3L.md)
at `543cc0de0` passes official single-Player Local/Node RPC and lifecycle service,
but reproduces the retained 200/50 streaming diagnostic failure: Local/Node
Character/root observation gaps 662.822/642.989 ms, versus 202.476 ms control.
Those fixture guards are not a universal product contract. Complete high-scale
real-client/fanout and physical-capacity qualification remains not measured;
no conclusively attributed production correction is retained. KI-006 stays open.

The current [SEC-3L-001 closure](devdocs/CurrentArchitecture/ContentAvailabilitySecurityClosure3L.md)
passes the reviewed Foundation 3L security gate after a generation-safe package
ownership correction. Client/scale, aggregate Event/action fanout, physical-link
capacity and rendered-client qualification remain open; KI-006 is not closed.
Earlier security-gate statements below are historical checkpoints.

The former KI-008 combined aggregate failure is corrected; its
[attribution and scoped overload/recovery evidence](devdocs/CurrentArchitecture/GnsPacketSequenceAttribution3L.md)
does not close the independent KI-006 qualification gates.

The September 13 [workload contract](devdocs/CurrentArchitecture/ReliableGameplayWorkloadContract3L.md)
selects conservative engine-owned defaults and implements canonical real
GameSession/GNS qualification fixtures. The missing-number stop is superseded.
The sustained fixture demonstrated accumulated grounded downward velocity in
the shared locomotion policy, eventually preventing compact Character state
encoding; the policy now resets downward velocity while grounded before
applying gravity. The [validation ledger](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md)
separates measured workload results from remaining client, scale, journal and
security gates. KI-006 remains open; a passing subset does not close it.

The [overload qualification Part A review](devdocs/CurrentArchitecture/ReliableOverloadQualification3L.md)
at `5ada43a5773a96b1f0a97e9e6299baa6f420b762` stops at the missing qualified
gameplay payload/arrival envelope. Codec maxima and reserve arithmetic do not
define supported ordinary large requests, responses or Events. Overload,
recovery and production journal margin remain unmeasured in that checkpoint;
no production defect is attributed. Native and complete GNS sanitizer CI are
verified green at that HEAD. The contract gap and independent client/scale and
security gates keep Foundation 3L partially ready.

The [profiled GNS sanitizer attribution](devdocs/CurrentArchitecture/GameSessionReliableAdmissionAttribution.md)
closes the previously blocked GNS sanitizer progression at code revision
`8fa332416`: four base fixtures, profiled GameSession, and the executed 12-case
production byte-admission matrix all pass with ASan/UBSan/LSan enabled. The
mandatory-deferral assertion was a test-contract error; production admission is
unchanged. This does not close the gameplay/client, overload, journal, scale or
security qualification requirements of KI-006.

Update 2026-09-12: the user approved RPC p95/p99/max 150/250/500 ms and
Event/action max 250 ms, >=25% gameplay reserve, no large-group exception and
unqualified low-rate compatibility. Hierarchical reliable-byte admission is now
implemented and targeted-validated: elapsed-time per-peer/global
credit, finite backlog feedback, exact pre-acceptance sizing, encoded reuse and
generation-safe cleanup. The candidate 8 MiB/s application / 16 MiB/s backend
profile passes official near-max Local/Node 100-RPC cases at p99/max
72.058/73.316 and 74.723/75.801 ms with no timeout/error. This does **not** close
KI-006: full gameplay burst/request-path and client qualification, overload,
production journal margin, security and current-source CI remain open until
measured. The statements below that admission is absent describe the earlier
published checkpoints, not this implementation. See the
[current implementation contract](devdocs/CurrentArchitecture/NetworkingReliableDeploymentContract.md).

The published envelope assessment (`108200d07`) now has a
[deployment/atomic-group contract follow-up](devdocs/CurrentArchitecture/NetworkingReliableDeploymentContract.md).
One actual dependency group can occupy all 524,256 GRPL application bytes of
the 512 KiB GNS complete-message ceiling. At 256 KiB/s that necessarily means
two seconds of ideal FIFO serialization. The proposed finite-credit compatibility
class cannot be called a subsecond gameplay guarantee; reject an impossible rate/
latency profile rather than silently changing content or ordering. Production
admission remains unimplemented, and KI-006 remains open.

- Status: Open; Foundation 3M remains gated.
- Priority: High
- Area: Structural materialization and gameplay latency under peer scale.
- Evidence: [Foundation 3L.2 measured validation](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_2Validation.md).
- Relevant code: `src/network/ReplicationCoordinator.cpp`,
  `src/network/ReplicaApplier.cpp`, `tests/GameSessionBenchmark.cpp`.

The reliable-service envelope follow-up is diagnostic/design only. At the current
256 KiB/s backend rate, 50/75% byte pacing reduces controlled RPC maxima to about
53 ms while 1.45 MB of structure takes 10.97/7.32 s to converge. This is not an
official-path fix. Valid planned hard-reference work can encode to 123,183 bytes
in two operations; a universal small burst cap needs an explicit oversized-group
policy. Production implementation stops for the trusted deployment/aggregate rate
and compatibility decision. See
[NetworkingReliableServiceEnvelope.md](devdocs/CurrentArchitecture/NetworkingReliableServiceEnvelope.md).
No rates, lanes, wire, buffers or semantic bounds changed; KI-006 remains open.

Latest post-publication latency attribution (`latency-v3`) distinguishes due-tick
cadence from accepted-packet delay. Healthy Local/Node p99 is 31.00/33.88 ms;
raw Character/root observer gaps are 645.85/658.24 ms, throughput loss 9.02%/9.56%,
and all sampled ordinary publications are produced on their due tick. The worst
Local root sample spans 12 dilated shared-fixture iterations, not scheduler
rejection. The observer precedes real-client application; it is not a presentation
guarantee. A 512-operation client callback costs 24.03 ms including 8.89-ms native
preflight and 9.18-ms live application. Those figures predate the Stage 1 transaction
work on `refactor/network-stage-one`. Focused replica and session timings do
not requalify this workload or close the rate and backlog issues below.

The official reliable service follow-up (2026-09-12) identifies fixed GNS
capacity plus same-lane FIFO backlog: configured minimum/maximum/effective send
rate are all 262,144 bytes/s. The fuller capture peaks at 1,449,887/1,449,885
pending reliable bytes, dominated by four large GRPL frames. Correlated RPC 6
has a 5.32–5.34-second estimated backend wait, microsecond engine handoff, and
5.52–5.54 seconds of client-local request-to-response availability; Player polling
and callbacks add milliseconds, not seconds. Smaller messages with identical
queued bytes do not help; test-only 1/4 MiB/s rates reduce backend drain by about
4x/16x. No production rate/buffer/lane/order/wire change is retained. The next owner
is **Networking Reliable Service Envelope**: supported rate/capacity policy,
dependency-complete/KI-007 atomic-group byte bound and bounded backlog admission,
before considering separate lanes. See the
[transport attribution ledger](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md#official-reliable-service-attribution-2026-09-12).

The preceding official near-max GNS test FAILS for both Local and Node: one RPC
times out at approximately five seconds; Remote receive gaps reach 5.544/5.529 s
while Player event-loop gaps remain below 54 ms. Sampled pending reliable bytes
reach 1,420,323; GRPL and reliable application use the same backend connection
stream. Backend rate/capacity versus head-of-line service is the next dedicated
owner; precise per-RPC backend wait remains unmeasured. No lane, wire, budget or
priority change is justified here. See the
[post-publication ledger](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md#post-publication-due-to-recipient-attribution-2026-09-11).
Client preflight, official transport guarantees, overload/recovery, the 170-entry
startup journal margin, current-source security and terminal CI remain open.

The preceding attribution/lookup checkpoint (`derive-lookup-v3`) preserves bounded
planning and reduces healthy Local/Node tick p99 to 30.82/30.74 ms by making
existing 3E examinations cheaper. Recipient maximum gaps remain 652.59/649.24 ms,
and throughput losses remain 9.15%/9.05%. 500-peer reload p99/max is 43.27/52.41 ms,
convergence 4.257 s / 158 ticks; load still has an 846.56-ms recipient gap.
3E dominates average derivation, but saturated structural publication and
client/observer service dominate the recorded gap windows. No jobified phase
was added: current spatial queries lack a safe pinned/read-only contract.
The [assessment](devdocs/CurrentArchitecture/ReplicationDerivationAssessment3L.md)
defines the proposed boundary and measured scaling ceiling. MSVC 6/6 and targeted
Clang 19 ASan/UBSan/LSan 7/7 pass; health, official delivery, client preflight,
overload, startup journal, security and CI remain open.

The preceding dependency-complete checkpoint (`planning-boundary-v13`) bounds private
planning at 65,536 charged steps/tick, rotates after at most 2,048 peer steps,
and exposes only complete, revision-valid, costed batches to unchanged 3J.
Maximum measured 500-peer discovery examinations are 56,007; global planning
reservations peak at 4,574,325 credits under an 8,388,608 ceiling. Reload tick
p99/max improves from 95.95/178.46 to 48.89/56.29 ms and Character/root max gap
from 1,147.77 to 459.61 ms, but convergence slows from 3.233 s / 33 ticks to
4.743 s / 158 ticks. Healthy 200-peer Local/Node recipient gaps worsen to
686.79/703.88 ms, despite lower maximum ticks and RPC tails. Streaming health
still fails. Recurring 3E query/hysteresis and post-selection publication/apply
cadence remain measurable owners; the new work cap is not an end-to-end latency
guarantee. One acquisition/initial admission, exact 8,192 cap and KI-007 semantics
are preserved. Startup journal observed margin improves to 170 entries but
remains unproved as a production bound. Client preflight, official reliable
transport, overload, current-source security and CI remain open. See the
[current validation ledger](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3Validation.md)
for exact final validation and unfavorable results as well as improvements.

The following paragraphs retain **historical checkpoints**. Statements that
general planning was unbounded describe those older sources, not v13.

The original 2026-09-11 attribution reproduces a 488.404-ms reload tick: three
whole-peer fixup passes examine 8,517,714 properties in 433.633 ms. The first
pass alone has 2,840,760 examinations, 90.36% scalar; encode retries are zero.
After the separately validated KI-007 correction, a canonical immutable
reference-property index reduces worst-tick examinations to 99,692 and combined
fixup CPU to 170.473 ms. Reload tick maximum is 221.427 ms and Character/root
gap is 1,200.67 ms; convergence remains 33 ticks (3,312.04 ms). Healthy Local/Node
load p99 remains 40.079/40.327 ms, with 404.849/397.816-ms recipient gaps and
approximately 11.47% throughput loss. Streaming health still fails. General
planning remains unbounded by a narrow per-tick work cap: 138,752 discovery
examinations and over half a million referrer visits occur in measured ticks.
The measured index is not the previously discarded, unvalidated candidate;
exact source and validation checkpoints are separated in the 3L.3 ledger.

The next instrumented attribution separates 138.570 ms of Desired/referrer work
(133.467 ms outside reference-cost construction), 6.628 ms accepted-edge work and
31.194 ms restoration. A call-local ordered map join reduces combined fixup work
from 176.494 to 128.261 ms with the same scopes/counts. Reload maximum becomes
178.456 ms, recipient gap 1,147.77 ms and convergence 3,233.36 ms / 33 ticks.
It retains no frontier and does not bound the 138,752 discovery examinations or
536,510 Desired referrer visits. KI-007 semantics and the exact cap are unchanged.
Dependency-complete resumable planning requires a larger reviewed completeness/
revision barrier; adding a partial scan cap is not a safe closure of this issue.

The [3L.3 diagnostic checkpoint](devdocs/CurrentArchitecture/ContentAvailabilityFoundation3L_3.md)
now retains the settled-static physics, typed Character-inspection and bounded
retired-catalog reclamation corrections. Retirement formerly made 143,447,770
peer-Known probes in the instrumented 500-peer eviction; private prepared/accepted
identity leases now permit at most 4,096 ownership checks/tick without peer
searches. Retirement CPU is 8.569 ms total / 0.604 ms maximum, and the previous
1.055-second eviction Character/root gap falls to 449.639 ms. Eviction converges
in 1.457 seconds / 32 ticks; load remains 2.690 seconds / 33 ticks.
The first new 200-peer control/Local/TLS Node load p99 is
4.571/39.901/42.373 ms, with Local/Node recipient gaps 621.101/680.095 ms.
General pre-3J discovery still reaches 68,258 examinations (106,176 at 500 peers)
and is not covered by the retirement cap. Complete Desired/Known/dependency/
fixup planning and recurring 3E query/hysteresis work remain the owning paths;
the general bounded-discovery objective is not completed. The historical
26-entry journal margin is startup-cumulative, not
the observed eviction margin; its whole-session bound remains unproved.
The separately rebuilt official Player keeps polling while RPC handlers return
promptly and replies wait behind reliable structural backlog: Remote service
gaps historically reach 3.785/3.796 seconds. That official transport path was not
rerun by the loopback correction. No new discovery queue, selection-cap increase,
wire change or legal content-limit change was made. The new retired-catalog
cardinality ceiling and ownership memory cost are explicit in the ledger;
full overload/security/CI closure, B and the 3M gate remain unchanged.
The 2026-09-11 reviewed-owner slice confirms that scalar payload changes already
avoid dependency-plan invalidation and retains only a shared per-step send
allowance to service late Character/Remote production after drained structural
work. Actual recording-transport Send now occurs in the production step, but
Local/Node load p99 remains 40.42/41.89 ms. Their max recipient gaps are
398.41/403.00 ms; the unchanged completion-driven RPC fixture now runs 301 rather
than 401 ticks, so raw cumulative measurements are not equal-duration comparisons.
500-peer reload still exposes a 478.171 ms server tick dominated by structural
selection/fixup work, 138,752 discovery examinations and a 1.508-second recipient
gap. The exact 8,192 selection cap and convergence remain intact, but surrounding
work is not bounded by it. One changed client property at 8,193 identities still
preflights the entire candidate world (roughly 89--101 ms total across retained
runs); localizing that requires an accepted transaction-validation design.
Official transport, client, overload, security and CI gates remain open. See the
current ledger for unfavorable 500-peer eviction/reload tails as well as the
isolated handoff improvement. No general frontier or readiness upgrade is claimed.
Historical measurements follow.

The candidate 32-peer 512-object workload converges within the existing 3J cap,
but RemoteFunction p99 rises from about 26 ms without the streamed region to
about 382 ms with it Resident. A 100-peer run similarly converges but records
one owner-action submission failure during reload. The first grouped 500-peer
fixture missed client-code hydration before the workload Script materialized;
that attempt produced zero RPC samples and is not an RPC failure. Establishing
the gameplay client first exposed a separate full-rate receive overload:
500 input commands/tick exceed the official host's one 128-event Poll call/tick,
and reliable gameplay traffic is disconnected when the simulated queue fills.
An explicitly staggered 12 Hz input profile converges without raising the host,
transport, or 3J limits, but the 500-peer baseline already has roughly one-second
RPC latency and streaming raises p99 to about 1.9 seconds; owner-action submission
failures remain. These are measured
performance/availability failures, not evidence that the previously fixed
RemoteFunction access violation has returned. Concurrent bounded build activity
is recorded and isolated confirmation is still required.

Resolution requires attributed baseline/resident/streaming measurements, healthy
owner/action/root-motion and Remote traffic, and clean 32/100/500 convergence
without raising limits, bypassing 3E/3J, or weakening replica validation. Full
semantic snapshot validation during incremental replica application is an
inspection lead, not a proven exclusive root cause.

The original 512-object / 1,048,197-byte official network-first Player case exceeded
its three-minute deadline with both Local and TLS Node providers. A non-invasive
main-thread stack, symbolized against an identical executable text section,
passes through string allocation, property/subtree encoding, SetParent,
LoadSnapshot, ReplicaApplier::ApplyFrame and GameSession::Poll. The Server reaches
Resident/reload while Player does not finish. Async output drainage excludes the
previous redirected-pipe explanation. Preserve this as a client materialization
regression target; do not bypass semantic validation to make it pass.

The final-correctness candidate removes discarded validation-world journal work
and reuses native preflight for exact repeats of already validated native
properties, while retaining live setters and changed-state preflight. The
isolated official Local/TLS Node maximum-content runs now have maximum frame
intervals of 35.193/35.911 ms and event-loop gaps of 44.184/45.566 ms. Both fully
materialize, evict and reload the 512-object hierarchy, but their 100-call RPC
gates still fail with two/one timeouts. Server handler traces show prompt
execution and replies queued behind large reliable structural messages. This is
a remaining transport-service problem, not evidence of a multi-second client
CPU freeze or a RemoteFunction access violation.

The 500-connected / 100-Character spectator baseline is also unhealthy before
streaming (tick p99 322.706 ms; RPC p99 691.378 ms). The fixture broadcasts a
diagnostic Attribute update to all 500 peers for every RemoteEvent. A controlled
follow-up uses the existing accepted-ACK counter instead of that diagnostic
broadcast; no Character, Remote, relevance, transport or 3J limits are raised.
The broadcast-heavy results remain capacity evidence, not an isolated
Character-only or content-streaming attribution.

The final-correctness follow-up now has an isolated, healthy deterministic
200-connected / 50-active-Character control (five Characters per spatial
neighborhood, 12 Hz staggered owner input). Correcting Windows relative-sleep
overshoot and keeping root-motion crossings on the fixture ground makes all
four no-streaming phases pass their health gates. Local/TLS Node baselines also
pass, but their load, eviction and reload phases fail. During load, Character
wall throughput falls from 8,218 states/s in the equivalent no-streaming phase
to 2,778/2,707; maximum publication gaps rise from 205.696 ms to
1,075.46/1,133.61 ms. RPC p99 rises from 52.780 ms to 424.622/430.907 ms.
This is now a genuine streaming differential failure, distinct from dense
500-Character baseline saturation.

A separate 3J correctness regression reproduced replay of pre-publication
Attribute history after an accepted complete Enter, rolling a replica backward.
Per-object prepare-time journal watermarks prevent that replay while retaining
post-prepare mutations and the existing structural cap. Load selections in the
200-peer fixture fall from approximately 1.26 million to 104,840 operations;
the remaining gameplay degradation is not thereby resolved.

After that correction, all four near-maximum/property-heavy official Player
Local/TLS Node profiles complete load/evict/reload and 100 RPCs without timeout,
error or crash. Maximum frame intervals are 46.783/46.567 ms for the near-limit
payload and 95.473/88.960 ms for property-heavy content; event-loop maxima are
57.888/60.417 and 108.894/101.981 ms respectively. Nevertheless continuous
Character/Remote handler service has 3.49–3.81 second maximum gaps and RPC p99
is 3.56–3.68 seconds. CPU responsiveness improvement does not close reliable
transport/service latency. These are headless official Windows hosts, not a
graphical GPU-present latency proof. See the final-correctness closure report
linked from the measured validation document for exact revisions and remaining
gates. Foundation 3M remains blocked.

## Maintenance rules

- Record only issues verified against the current branch.
- Include evidence, affected paths, and concrete resolution criteria.
- Link an upstream issue or commit when it contributed evidence, but verify the
  local implementation independently.
- Remove resolved entries in the same commit as the verified fix, relying on
  Git history for the completed record.
- Keep planned features in the roadmap and security findings in their security
  workflow rather than duplicating them here.

## Compute persistent-heap pacing qualification (2026-12-02)

The actual large-world Journey03 exhausted its 64 MiB Compute VM quota after
about 1.37 km of flight. Its retained trace was truncated before the warning;
the exact failing input sequence is unavailable. A reconstructed 2,699-request
address corpus reproduced quota exhaustion at request 1120 with the stock GC
goal. Native-owned paced GC completed that corpus exactly without a quota
increase in an isolated measurement arm. The production implementation and
long-lived heap regression pass affected native Compute controls, exact
597-request numerical replay and a scoped Compute ASan refresh. Actual gameplay
recovery remains open. Do not treat the
isolated replay as closure of the failed gameplay journey. See
[Compute runtime](devdocs/CurrentArchitecture/ComputeRuntime.md).

## Application profile maturity candidate (2026-11-28)

The isolated creator-maturity candidate adds bounded application preferences and
world rename, metadata, recoverable delete/restore and compatibility adoption.
These APIs require affected-scope native and installed-package qualification
before promotion. Delete retains data and catalog capacity; physical purge,
backup/import/export and incompatible data transformation are not implemented.
See [application profiles](devdocs/CurrentArchitecture/ApplicationProfiles.md).

## Authenticated spatial candidate qualification (2026-11-28)

The creator-maturity candidate composes provider admission and spatial content
using GSES versions 21/22. Component fixtures cover hybrid Terrain/BlockGrid,
identity and disclosure boundaries; execution evidence is recorded separately.
Spatial pooled ReliableService remains rejected. Separately installed packages,
the current world-candidate codecs, physical non-loopback traffic and internet
deployment remain independent qualification gates. See the
[authenticated spatial architecture](devdocs/CurrentArchitecture/AuthenticatedSpatialSessions.md).

## Rendering Foundation 6 candidate limitations

### Visual Maturity continuation (2026-12-03)

The isolated five-place continuation preserves the original 601 native images.
It adds bounded alpha-coverage mip prefixes and optional world-projected surface
variation, corrects nonuniform Terrain texture derivatives, and improves
screen-contact gap coverage. Native fixture/regression passes do not establish
universal visual maturity. Thin foliage cards/subpixel geometry still alias;
whole-atlas coverage does not guarantee every UV island. Contact edges remain
  scalloped or thick. The small wedge-face patch has a valid neighboring-box
  caster; the earlier description of it as false was unsupported. No
history, motion-vector contract or temporal AA is introduced.

The subsequent shader-only Native09 refinement removes the large Gallery comb
and reviewed grazing-strip hatching, preserves the real neighboring shadow,
modestly smooths foliage and reduces aligned High-mode rock striation. Fine
foliage aliasing, one-to-two-pixel shadow fringes and simple geometry remain.
Contact quality adds measured work, particularly at Ultra. See
[refinement qualification](devdocs/Validation/RenderingFoundation6Refinement.md)
for matched native evidence, strict false-floor controls and physical scope.

The offline scene-radiance producer reuses existing probes. Its room trial
improves selected ceiling bounce but retains strong shadows, single-point
visibility and manual source/preset validity. It provides no dynamic GI, diffuse
grid, automatic bake dependency tracking or general leakage prevention. Invalid
below-Terrain Woodland captures are rejected rather than used as evidence.
Optional surface variation can soften contrast/double motifs, doubles eligible
map samples, and defaults Off. Imported MeshPart hard material ranges and simple
rock geometry remain asset/authoring limits, without a Terrain-infrastructure
diagnosis. See the indirect-lighting and surface-variation current architecture
documents and the final Visual Maturity evidence manifest for exact scope.

Actual Architecture motion exposed a one-frame loss of room probe lighting.
A fixed-camera consumer-pause control and native two-ready-probe fixture reproduce
it: full texture resync changed the global residency generation, leaving only
one probe eligible on the first preparation draw. Exact full-set byte-proven
texture reuse corrects that reproduced mechanism without raising the one-source
preprocessing budget or changing source/volume identities. Missing witnesses or
genuinely changed source data retain normal recreation and preparation latency;
seamless arbitrary scene/source replacement is not promised. The failed Native05
route/control and corrected Native06 evidence remain separately retained.

The isolated Foundation 6 candidate extends frozen Terrain integration source
`9139dec79`; it does not close that campaign's Terrain coverage or exploration
acceptance gaps. See [composition and evidence scope](devdocs/CurrentArchitecture/RenderingFoundation6.md).
GUI ViewportFrame continues its opaque SDR path and does not run bloom, grading
or automatic exposure. Screen AO/contact visibility cannot recover offscreen
occluders and needs application-specific foliage/thin-geometry motion review.
Atmospheric sky is a bounded single-scatter LUT; geometry aerial perspective is
analytic, without atmosphere-derived IBL or genuine shadowed volumetric lighting.
The pinned SDL public API exposes no isolated GPU timestamps. These limits must
remain visible alongside measured candidate qualification, not be described as
released universal behavior.

Final native/physical qualification and 58-case measurement are recorded in
[the candidate receipt](devdocs/Validation/RenderingFoundation6Qualification.md).
Disabled optional targets/passes are zero, but pooled median frame latency still
exceeds the frozen renderer by 0.026 ms at 720p and 0.014 ms at 1080p in the small
outdoor fixture. Do not advertise zero disabled overhead. Editor captures use
AA Off; runtime FXAA is measured separately. The Landscape retains foliage
aliasing, visible texture repetition and shadow-pattern observations. Imported
MeshPart material boundaries are not a native Terrain blending diagnosis.
