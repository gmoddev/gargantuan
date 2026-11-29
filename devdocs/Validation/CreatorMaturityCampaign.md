# Standalone and creator maturity campaign

Status: implementation and qualification in progress, 2026-11-29 UTC. This is a work register, not a
qualification receipt. No changes may be merged or published by this campaign.

## Source and ownership

The accepted published baseline is Engine
`b350fd5406776353d680af05ef1bd811bed4ef46`, Studio
`56d4ef04270da0445a2ee4933cdc50f18f67f39e`, Node
`bc9add3c4b982a732db750485e12bee7a8603217`. The Engine runtime tree was
published at `b054ecfbf`; the follow-up only fixes a benchmark signature.
`PromotionCandidates/StandaloneLifecycle-20261128/Publication.md` records the
published receipts. The historical working checkout is older and contains
unrelated edits; all implementation uses isolated worktrees.

The companion world supervisor owns `campaign/world-scalability-20261128`:
BlockGrid page mesh publication, Terrain materials and resource diagnostics,
queries/collision, and shipped locomotion. This campaign owns application
lifecycle, saves, profile preferences, native settings/pacing, Steam and remote
admission integration, Studio documents, distribution integration and docs.
Renderer overlap is limited to configuration/present-mode setup here versus
cache invalidation and pass enumeration in the world lane.

## Work packages

| Lane | Owner | Current work |
| --- | --- | --- |
| A: compatibility/recovery | Supervisor | Trace exact fingerprints; explicit persistent data contract and safe predecessor adoption |
| B: world slots/preferences | world_slots_preferences | CAS catalog mutations, bounded profile preference storage and lifecycle access |
| C: display/audio/pacing | native_settings | Native capabilities/effective settings, presentation pacing and concrete application mixer |
| D: Steam/platform | Supervisor, then independent worker | Recover existing provider/auth paths before extending supported capabilities |
| E: authenticated spatial | Supervisor, world coordination | Recover version/readiness restrictions; preserve admission and disclosure |
| F: Studio | studio_maturity | Compose existing document editor candidate; qualify remaining interaction defects |
| G: distribution/docs | Supervisor | Installed update acceptance, canonical metadata and promotion receipts |

Heavy jobs require the host-local dockerbox worker lease. There is no sustained
local fallback. Worker evidence must name exact sources, artifacts and scope.

## Deficiency dispositions

| ID | Recovered classification | Disposition |
| --- | --- | --- |
| GW-CREATOR-001 | Intentional application/gameplay DataModel and VM separation | Preserve; document shared source and lifecycle ownership |
| GW-CREATOR-002 | Missing catalog management APIs | Stable-ID rename, retained deletion/restore, metadata, preview and last-played APIs implemented; native catalog and installed profile gates passed |
| GW-CREATOR-003 | Missing application profile preferences | Bounded project/profile scalar preferences with schema/revision CAS implemented; installed fresh-process retention passed |
| GW-CREATOR-004 | Missing Steam discovery/Workshop creator surface | Provider implemented; actual lobby discovery/membership passed. Trusted broker and compatible Workshop item download/read remain unqualified |
| GW-CREATOR-005 | Missing native player settings | Public native controls implemented; headless/private-desktop gates passed. Separate foreground native checks pass Exclusive, other modes, restart and cadence; outer wrapper post-native ownership failure remains separate. Presented FPS/GPU duration are unmeasured |
| GW-CREATOR-006 | Retained authenticated non-loopback spatial qualification gap | Authenticated spatial integration, installed Release loopback and long-profile launch passed. Approved physical LAN experiments pass all native spatial/reconnect/replay/disclosure checks and retire native jobs, but aggregate SSH retirement fails. Explicit terminal reader join passes actual SSH dummy qualification; full controller confirmation remains open |
| GW-CREATOR-007 | Observed fullscreen Explorer loss at older installed source | Actual Groundwork maximize/restore and cold Studio reopen retained hierarchy; genuine fullscreen and mixed-DPI transitions remain unmeasured |
| GW-CREATOR-008 | Game integration error: unbound Remotes in offline graph | Improve examples; no native workaround |
| GW-CREATOR-011 | Observed fullscreen/layout corruption at older installed source | Central document geometry and safe layout reset passed on a private desktop while retaining a dirty buffer; foreground/fullscreen limits remain |
| GW-CREATOR-014 | Confirmed missing concrete application mixer wiring | Concrete service now attached before application bootstrap; installed SDL PCM gate passed actual public master/music controls and independent graph lifetimes |
| GW-CREATOR-015 | Game integration error: retained native document arrays | Document explicit owned copies across lifetimes |
| GW-CREATOR-019 | Observed source switching latency; no complete foreground timing | Warm cached handler p50/p95/p99 28.743/40.034/40.249 ms over 20 actual Groundwork switches; UIA overhead and physical click-to-present are separate |
| GW-CREATOR-020 | Existing unintegrated Studio correction | Existing central Workspace document implementation composed and qualified with independent source tabs, retained drafts and cold restoration |
| GW-CREATOR-026 | Confirmed overbroad compatibility fingerprint | Explicit baseline/predecessor adoption and typed migration implemented; generic and actual Groundwork GH1 installed compatible-update gates passed within their recorded scope |
| GW-CREATOR-028 | Confirmed hardcoded VSync plus host sleep | Presentation/cap controls and independent simulation cadence implemented; scoped timing checks passed; foreground presentation FPS remains unmeasured |

The remaining register entries stay with their actual owners; their presence in
this campaign is not a claim that all world changes have been qualified:

| ID | Classification and disposition |
| --- | --- |
| GW-CREATOR-009 | Preview shadow artifact; game disables preview CastShadow. Wider visual reproduction remains distinct from native settings. |
| GW-CREATOR-010 | Cell-size authoring limit; world candidate adds bounded 3/4-unit sizes. |
| GW-CREATOR-012, GW-CREATOR-016 | Native primitive face material/UV authoring; world candidate owns codec, asset closure and render tests. |
| GW-CREATOR-013 | Finite game residency policy; no claim of infinite streaming or arbitrary game-scale admission. |
| GW-CREATOR-017 | Leaf adjacency report; world candidate owns opacity/adjacency evidence. |
| GW-CREATOR-018 | Independent-grid seam ownership; game halos differ from native page-local culling. |
| GW-CREATOR-021 | Collision proxy scaling; world candidate retains the original-piece budget while grouping providers. |
| GW-CREATOR-022 | Query/filter capacity; world candidate owns provider/category filtering. |
| GW-CREATOR-023 | Whole-field textured publication; world candidate owns page-local mesh invalidation/upload. |
| GW-CREATOR-024 | Terrain texture projection; world candidate owns the shader/material path. |
| GW-CREATOR-025 | Terrain admission diagnostics; world candidate exposes the exhausted resource without raising budgets. |
| GW-CREATOR-027 | Shipped step assist; world candidate owns the native locomotion regression. |

## Recovered limits

Prior qualification does not establish authenticated non-loopback spatial play,
long Windows profile-root support, or a repeated-session memory plateau. Prior
audio, ENOSPC recovery, signed packages, physical non-spatial multiplayer and
installed lifecycle evidence remains scoped to its exact unchanged source.
The published baseline does not claim Steam discovery or Workshop from its
authentication implementation.

## Executed standalone checkpoint, 2026-11-29 UTC

This checkpoint is not a final promotion approval. Native builds use dockerbox,
MSVC Release, four compile jobs and serial tests under the host-local worker
lease. Source/build/cache directories remain task-owned beneath
`C:/Sandbox/Codex`. The existing SQLite/GNS/vendor caches were reused.
Rows describe separately pinned runs, not a complete pass of one final source
tree. That checkpoint's affected native matrix passed nine tests. No final promotion,
physical spatial or foreground Exclusive pass is claimed.

| Gate | Observed result and scope |
| --- | --- |
| Native build | Initial integrated build passed 1,200 steps. The final composed SDK-enabled build passed in 558.49 seconds after locating the existing relocated dependency cache; the tests-only step-boundary overlay then rebuilt successfully. |
| Catalog/preferences | Native world catalog passed, including confirmed StorageFull, uncertain writes, ownership, corrupt-data preservation and predecessor adoption. |
| Native migration | Actual SQLite tests passed typed copy/mutation/delete, original preservation, quota denial, interruption/resume receipts, abort, repeated committed request and ownership cases. |
| Installed migration | Old/update/new relocated packages passed all functional checks, explicit abort, retained original hash, same identities, two fresh-process reads and downgrade rejection. SQLite fixture readers now close before cleanup. |
| Harmless update | Generic installed update passed. Actual Groundwork GH1 then passed old-published package creation, strict rejection, explicit predecessor adoption and two fresh ordinary reopens in 20.85 seconds, retaining SaveId/WorldId/data. Canonical source was unchanged. HistoricalSlotReproduced=false: this is a new witnessed slot, not recovery of the user's original missing slot. |
| Long Windows profile | Provider test passed over 300 characters with competing CAS; installed profile creation and second-process reopen passed. Extended path spelling is used at IO boundaries and SQLite retains its locking win32-longpath VFS. No registry setting was changed. |
| Native settings | CPU settings/cadence and immutable graphics-overlay tests passed. GUI bindings passed. Installed headless capability denial/preferences/replacement/restart passed. |
| GPU graphics | Combined native Depth/primitive and IBL executions both returned 0 (CombinedGraphics.json, 02:10:30 UTC). Block/Ball/Cylinder, shadow Off/resumption and retained structural deltas passed their native graphics checks. This is not foreground presentation timing. |
| Private-desktop settings | Attempt02 passed both installed processes (21.25 and 6.75 seconds): Windowed/Borderless, supported presentation controls and explicit unsupported outcomes, quality/shadow/distance, gain state, preferences, replacement/restart and timing checks. Advertised Exclusive is explicitly NotMeasured/PrivateNonInputDesktop; Attempt01's WindowTransitionFailed is retained. No foreground Exclusive or measured display-FPS claim. |
| Installed rendered audio | Attempt02 passed all eight strict SDL disk PCM stages after the bounded adaptive queue correction: menu-only, both, world-only, master silence, .5/.25 music gains, pause, resume and retirement. Measured menu/gameplay ratios were .500/.25409; resumed gameplay was .25310. Each stage required five consecutive 10 ms blocks. Physical speakers and perceptual latency were not measured. |
| Creator provider | Parser, runtime and production adapter lifecycle/deadline tests passed. Adapter tests use a named deterministic SDK stand-in; they are not live Steam recovery evidence. |
| Live Steam | Actual SDK initialized for private AppID 5765390. Filtered discovery found the created lobby on attempt 2 in 549 ms with exact metadata/membership; duplicate join returned Busy, leave/repeated leave passed, closed join returned JoinFailed. Workshop and subscription queries succeeded with zero items. Node authentication/ownership also passed. Trusted session brokerage, second-account join and compatible item download/import remain unqualified. |
| Spatial | Corrected Release closure and rooted audience-policy capture passed packaging gates. Final installed GNS passed in 14.29 seconds: both guest generations, public material/grid/channel/query/edit, Terrain collision, GUI, authority beats, fresh grants, replay denial, withdrawal and durable replay. All three role exits were 0; the remaining exited job member retired naturally in 15 ms, before forced cleanup. Physical Attempt01 failed before Publish with NotAuthorized; both endpoint cleanup receipts confirmed empty ownership. |
| World regressions | The final nine-test matrix passed BlockGridBinding, PhysicsBackend, PlayerRuntime, Foundation, TerrainPhysicsStage, TerrainVisualDensity, installed GNS and both controller checks. The original useful-step assertion is preserved, with added actual committed-motion cases for query-disabled collision, selected spatial domains and angled-roof lift refusal. Earlier failures remain in Combined-Test-Test.log. |
| Studio | Final candidate 048a7b3 retains the qualified central Workspace document model and refreshes its catalog to 35 exact signatures and 231 methods, byte-equivalent to current Engine declarations. Native handler timing is separate from physical click-to-present; fullscreen/foreground limits remain in its Studio report. |

Audio Attempt02's exact receipt is
`C:/Sandbox/Codex/Artifacts/CreatorMaturityPackageAudio-20261128/Attempt02/Qualification/Evidence.json`.
The bounded non-input desktop run returned 0 in 8.01 seconds; the actual Vulkan
and SDL F32LE stereo/48 kHz path produced 2,220,032 bytes. Both completed audio
tasks were removed, no matching owned processes remained, and artifacts were
retained. Attempt01's underruns failed this same analyzer; Attempt02 used the
adaptive queue correction without relaxing its acceptance rules. SHA-256 pins:

| Audio artifact | SHA-256 |
| --- | --- |
| Evidence.json receipt | `db121f057c59288bc5f7f6e01ba95fcc941f2c1333b18251bd57773c8cde2b0b` |
| Installed Player | `a5ee893349e2cbd2d7bdb4dd3e75c7552a69147f32a19311d6b1a3dfae36e7e0` |
| Package manifest | `e64539fad348450e50a7c58e153dc6051cd17767bc5cd1e99f1f38ce93434ff3` |
| Fixture/analyzer (unchanged between attempts) | `4a8aeb4c6817a08e704dfbaee51fbc127922abf24b98587de19b6a9e74fda9eb` |
| Actual rendered PCM | `506bb2705399b6047cc998baca369b829d6c72a45f666ecbcbd2c7e604541bae` |

Private settings Attempt02 is independently pinned by
`C:/Sandbox/Codex/Artifacts/CreatorMaturity-20261128/InstalledSettingsPrivate2-Settings/GraphicalReceipt.json`;
its earlier Player SHA-256 is
`9ed9fb0f02a5b709eb274ac2f56302e259cb45dea26958b8405013d330a8ac0c`.
Steam's actual probe SHA-256 is
`b8bd3e424a6ff3d5680bad482e36a32a02c40c2e4b7c047504fb2e03d4dad4f2`;
the [provider receipt](../CurrentArchitecture/CreatorPlatformProvider.md#live-development-receipt-2026-11-29-utc)
records its SDK runtime and scope. No lobby/account IDs or credentials are recorded here.

The earlier failing spatial controller receipt is
`C:/Sandbox/Codex/T/CM1128/gas/3a5070d4984a4fb69bb1a3d1a84fb815/Evidence.json`.
Its adjacent HostProfile/Result.json and GuestProfile/Result.json record the
successful functional checks; overall Succeeded remains false at NativeTeardown
with CleanupEmpty=true and role exits [0,0,0]. The corrected controller's successful
receipt is `C:/Sandbox/Codex/T/CM1128/gas/eced852878bd485197e3ef79228a7647/Evidence.json`;
`WorldSpatialFinal-Test-Test.log` records nine of nine passing tests. Its source
capture is Engine `19367a30bef2d17df42e51084f7495b224f55d56`. A direct comparison
checked 1,222 native input files at the earlier 19367 checkpoint: zero content mismatches, with the two generated
Animator files' CRLF/LF spelling differences and both raw hashes explicitly
recorded in local Evidence/FinalNativeInputs.json.

Groundwork GH1's passing receipt is
`C:/Sandbox/Codex/Artifacts/CreatorMaturity-20261128/GW1-Groundwork/Receipt.json`,
also retained as local Evidence/GroundworkCompatibleUpdate.json. Its previous
accepted Player SHA-256 is
`e1eefebe354ae46218229b914d57a2c315b4e90db20ba980de2f45ade1a2b7b8`;
the new Player matches the audio artifact above. GPU results are retained in
local Evidence/CombinedGraphics.json and remote CombinedGraphics-Depth.log and
CombinedGraphics-IBL.log. These paths identify measured runs; later source edits
require their corresponding reruns.

The resource fixture ran two fresh headless installed Player processes through
500 replacements each. Private-byte medians at replacements 250/500 were
31,203,328/29,929,472 and 30,674,944/30,044,160. Handles stayed 138 and 132 within
the respective runs. Seven quiescent samples were taken per checkpoint; the
250-point ranges show allocator/collection variation. Late private growth was
negative in both runs. This establishes bounded behavior over this measured
sample, not a universal plateau for graphical Groundwork or arbitrary streamed
content. Player SHA-256:
`670b8f1e1dccc75797073eb20ad740b1d689d39552fa14b8e20f4588ab04bb06`.

## Composed world9 and remaining environment gates

World checkpoints `f74a1dc587f32cb278c97205af60cb51668908eb` and
`21ac3df3dc0903f162d5f047acef88454575070a` are composed in the Windows candidate.
Lossless optional 16-bit render indices retain wide fallback and the existing
32 MiB/fine-rollback budget. Static collision providers are bounded by their
unchanged shared original-piece budget; the moving-provider limit remains 4,096.
Failed body retirement closes queries/movement and prevents accumulating another
generation. The separate world campaign retains its Linux full-world and
construction evidence; those timings do not imply a corresponding native frame
stall or an ordinary Workspace performance pass.

Source capture `6d16db6c9c47c1a4b6854839656eac5e2c3e16e3` built in 297.54 seconds.
`World9Combined-Test-Test.log` passed all 15 selected tests in 45.86 seconds,
including provider/binding, physics, step policy, Foundation, Terrain, publication,
GUI, packaging, installed GNS, long-profile snapshot and controller checks.
Actual Vulkan depth/primitive/compact-index and IBL executions both returned 0.
The retained local 150-file closure is
`C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/Delivery/Windows-World9`;
its SHA256.json digest is
`8f179ac637e0ffd9bc328193ab7abf005a626ed2352631cc0d4ebc1c717ef297`.
The earlier Windows-19367 closure remains unchanged. These GPU checks do not
establish foreground FPS or the separately prescribed Workspace comparison.

Physical Attempt01's pre-network failure was attributable to raw snapshot paths
at 260/263 characters. Extended, normalized snapshot IO fixed copy/admission;
the >300-character regression then exposed Win32 ERROR_DIRECTORY 267 from a long
child CWD. The owned channel now uses the trusted parent's executable directory
as child CWD, without changing the logical profile, snapshot executable/package
roots, parent CWD or trust checks. The native long-profile regression passes,
including forged-manifest denial, exact validation, owned child launch and cleanup.
Installed GNS was rerun after the real Player rebuild and passed again.

Physical Attempts02 onward reach owner readiness/Publish but fail before the
guest's fresh-grant phase. The safe native diagnostic reports
DisconnectReason=2 (Timeout), without raw backend strings or private identifiers.
Attempt05's counters-only monitor selected the actual owned Server PID/listener
port and both normal-LAN peer addresses. It observed TCP/IP Inspection drops and
zero outbound packets; counts are component observations, not unique packets.
No packet contents were logged. Its receipt confirms monitoring stopped and the
owned filter was removed. Every physical attempt confirms both owned jobs empty.
This is kernel-filtering evidence, not a completed physical or internet session.

The actual immutable GH1 acceptance game (`5cc9452`, with tools/evidence retained
through `243215d`) packages, validates, relocates and headless-smokes successfully.
Its private-desktop journey on Player
`389ad1fc2a784929e58d39fab3f2f125a2b8318c31f3b97b8cfcd27687f7e97a`
measured cap30, TextScale1.1, Master0, creation and Favorite persistence. Rename
and later assertions remain unqualified: private HWND character posting did not
edit the field. A focused native regression independently passed the real Lua
TextBox factory, acknowledged pointer focus, rendered caret, native text-input
activation and exact Host text insertion. The pinned SDL Windows backend also
requires the actual foreground HWND for keyboard text, beyond Win32 thread focus.
An explicitly guarded worker-foreground journey is prepared; its first census
stopped before launching a Player because the broad Steamapps heuristic included
Wallpaper Engine. No main-controller desktop or user input was altered.

Public receipts and logs are retained locally under
`C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/Evidence`; remote
build/test logs are under `C:/Sandbox/Codex/Logs/CreatorMaturity-20261128`.
Steam ticket material and publisher credentials are absent from these receipts.
Repeated active Web API ticket verification succeeded live; one-use Node flows
and server-bound session grants have different replay contracts.

## Final composed game and foreground settings observations

The immutable World9 closure above packaged the unchanged actual game source
`5cc9452f6c695c41e43fdd0a2a71b746f5cb357c`. All 265 frozen game inputs and all
150 retained runtime payload files matched before packaging. Build, validation,
inspection and headless smoke passed. The new package manifest SHA-256 is
`208ce25584f5e03c482f8a946c244001d08e355769021fdef8c50f3ddc371ec7`, with Player
`865e5f752c40495ba27c72016366fabca9233353983a7e5c7384d6241bf91cba`.

World9 foreground Attempt02 passed both ordinary Player processes and every
original GUI assertion. Phase1 persisted cap30/Master0/TextScale1.1; Phase2
restored that profile and persisted cap60/Master0.25. Stable SaveId/WorldId,
rename, Favorite, retained deletion/restore, actual GH1 readiness (70.3994 seconds),
held writer, active-world deletion refusal, Leave/drain, restart and Quit passed.
The two phases recorded 62/22 fresh pointer events and zero stale events, with
1,517 observed foreground samples and no user takeover/global input/desktop switch.
The controller exited 0, its job emptied and its completed task was removed.
The original failed attempts remain retained. SQLite readback had preceded an
async callback's page rebuild; bounded harness settling was added after mutations,
without changing any of the 24 original assertions or product/game code. The writer
probe now requests real read access and recognizes only sharing violation 32;
attributes-only access had incorrectly bypassed the writer's sharing restriction.

Public local evidence is
`C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/ForegroundWorld9Settled/Attempt02Evidence`.
Controller/journey/GUI receipt hashes respectively are
`292edda3d6c3e9a67601db90274be0ed80634a0d882979832e0b91abae1072b6`,
`157e6b59bfbea163b25249fc350cc2906ba717aa89664298f6afc1c473bd698e`, and
`d761dbc04940752bcc56456d18a6f0f8759685b6a3f82bbe319c9fbc34238428`.
This is an actual targeted-message foreground journey; physical input hardware,
complete visual fidelity, graphical memory plateau and presented FPS were not
established by it. The older 75c85 foreground Attempt04 also passed separately.

Foreground native settings Attempt02 used the same World9 Player with a separate
public-API acceptance fixture (manifest
`d34dc0671f048fe0963818da51eb6a84c48965512e9c226416a2767bda68de70`). Both native
processes exited normally, passing every original mode/effective-state, preference,
restart/replacement and 60 +/- 6 Hz gameplay-cadence assertion. Exclusive
2560x1440/VSync/cap60 settled Pending=false and returned to Windowed800x450;
Borderless also settled. The wrapper observed 1,079 foreground samples with no
takeover, then failed an additional post-native ownership check. It did not record
the exact failing member/count, so that aggregate failure is not reclassified.
Its job cleanup and completed-task removal succeeded; the scoped process census
was empty. Retain the original native receipt and failed wrapper separately:
`C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/ForegroundSettings02/Attempt02.md`.

The preceding instrumented settings run serialized GPU completion/readback on
every frame through `--sample-presented-pixel` and failed a cadence assertion.
The normal settings run disables that diagnostic; it does not report a fake zero
stale count. Actual public Continue acknowledgment and continuous foreground
monitoring remain. Its native settings assertions are unchanged. Host/simulation
timing values are not presented display FPS or GPU duration, and no cause is
assigned to presentation wait without the corresponding measurement.

## Physical LAN native observations and control shutdown correction

With each experiment separately approved, physical Attempts06/07 used one
temporary HOSTPC rule: inbound UDP192.168.0.108:57653 solely from192.168.0.68,
Public/Ethernet 3, edge traversal blocked, plus an owned scheduled cleanup task.
Both runs passed actual native Terrain collision, public per-face asset hydration,
grid queries/edits, private disclosure denial, authority advancement, fresh reconnect,
spent-grant rejection, withdrawal and durable replay. Host times were11.734/11.641
seconds. Both native jobs retired naturally; worker drain was31 milliseconds.
Exact persistent/effective rules and cleanup tasks were absent afterward.

Both original aggregate receipts remain failed. Attempt07 independently records
Guest=0 and RemoteSsh=3221225477. Actual Windows SSH dummy qualification reproduces
the old EOF-only `_enter_buffered_busy` shutdown failure, then exits0 with stdin
still open after an explicit terminal frame and joined reader; premature and
unexpected retirement frames are denied. The controller correction preserves
native acceptance and cleanup gates and passes 13 no-network tests. Public dummy
evidence is under `PhysicalAcceptance/ControllerTerminalQualification`; its
SshDummyEvidence.json SHA-256 is
`7849bcfbe09ac8c31b6ffae4ee32b3b2fbc19af6e8a1d5a5f0368cadfbe9635e`.
This corrects the control boundary without retroactively changing either failed
receipt. A fresh full physical confirmation remains separately admitted work.
