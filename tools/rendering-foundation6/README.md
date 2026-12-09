> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `ac6f8dd8f6d17f704a836ea8c5521c95c098165f2b27579fcccfc02b83f6fd37`.

# Rendering Foundation 6 qualification tools

These tools prepare a review candidate; they do not publish or merge it. Use the
controlled Python on the Windows worker, hold its host-local heavy-worker lease
for native builds, qualification and measurement, and keep outputs under a fresh
task-owned `C:\Sandbox\Codex` directory. Preserve failed attempts alongside
successful ones. The command examples below omit the common sandbox prefix.

`BuildNative.py` recompiles every production core translation unit and the
selected official hosts against the declared immutable dependency graph. Supply
`--source`, `--base-source`, `--base-build`, `--output`, `--chat-id` and a bounded
`--jobs` (maximum four). A separate `--baseline` arm consumes the frozen source;
the same workload source is copied into both arms. Its dependency/hash cache
reuses unchanged task-owned objects. It never executes the base graph's post-link
deployment commands. This replay is not a fresh CMake configure or a full CI gate.

```text
python RunQualification.py --build Builds/Candidate --output Evidence/Qualification
python RunPerformance.py --machine-binding BINDING_JSON --machine-binding-sha256 BINDING_SHA256 --baseline Builds/Baseline --candidate Builds/Candidate
  --output Evidence/Performance --chat-id CURRENT_CHAT_ID --frames 120
python CaptureProject.py --machine-binding BINDING_JSON --machine-binding-sha256 BINDING_SHA256 --engine Builds/Candidate/gargantuan.exe
  --project Scenes/LandscapeDetailed --cameras LandscapeCameras.json
  --output Evidence/LandscapeCombined --candidate --effects combined --frames 60 --motion
```

`RunQualification.py` runs native settings/schema/publication/GUI controls and
actual-device atmosphere, occlusion, post-processing, ordering, IBL, probe and
shadow fixtures. `--case` selects one affected check during development. Final
composition qualification runs the full listed suite on the frozen closure.

`RunPerformance.py` runs 58 cases at 1280x720 and 1920x1080, retaining raw frame
CSV, native images, binary identities, distributions, logical intermediate bytes,
pass counts, warm allocation counts and sampled process private memory. Outdoor
disabled comparisons run A/B/B/A; interior and foliage include matched A/B.
Disabled images must match the frozen renderer exactly. Individual effects,
combined rendering and computational quality presets are separate cases. The
native fixture applies the existing immutable application camera/light/shadow
overlay as well as the new effect policy, so preset comparisons include their
actual existing presentation budgets. EditorHost's narrower EffectsQuality
captures change effect budgets only.
The atmosphere-update case changes density with fixed camera and sun to measure
lookup rebuilds; its shadow-pass counter exposes confounding invalidation.
Separate Runtime FXAA baseline/candidate and combined-FXAA cases measure the
interaction with fused bloom/grading/exposure resolve, with actual AA pass
counters. Auxiliary EditorViewport PPMs have AA Off, explicitly labeled in
metrics; they do not prove Runtime FXAA pixel parity. Exact disabled pixel
comparison uses the AA-Off cases.

Clocks distinguish CPU projection, inclusive pass command recording/submission,
and serialized whole-frame fence completion. The measured native loop includes
neither presentation nor image readback. The pinned SDL API exposes no native
GPU timestamp query; none of these clocks is an isolated GPU pass time. Logical
texel bytes exclude driver heap overhead, and process private bytes are not GPU
memory. These deterministic fixtures attribute costs; they do not establish
representative gameplay throughput.

`CaptureProject.py` opens an isolated authored project through public EditorHost
APIs without saving. It retains the actual handshake, camera poses, pixels and
presentation diagnostics. Use the same immutable project and cameras for both
renderer arms. `--without-sky` removes Sky only from the in-memory document to
demonstrate the independently enabled atmospheric background. Capture wall
clocks include readback/base64/IPC and must not be called gameplay FPS. Optional
motion starts the copied gameplay scene with fresh disabled persistence; its
scripts may own the runtime camera, so motion frames are not automatically a
strict matched-camera comparison. The wrapper suppresses platform error dialogs.

## Groundwork renderer capture slice

`CaptureGroundwork.py` stages the frozen, corrected Witness47Auth/Hybrid game
and a supplied native runtime into a new task-owned worker output directory.
It runs the frozen near-spawn `InfiniteNative.py` workflow through public
EditorHost calls, with fresh copied project data and fresh PlayData. It does
not run a journey, edit the world, move an actor, reuse a user's save, launch a
visible window or modify any input tree.

Run under the supervisor's existing worker lease. Use the worker's controlled
Python and a new output path under a RenderingFoundation6/Rendering6 namespace
inside `C:\Sandbox\Codex`. For example, after transferring this script:

```text
[retained private locator] CaptureGroundwork.py
  --engine [retained private locator]
  --output [retained private locator]
  --effects off
```

Run a separate candidate arm with its composed Engine executable and
`--effects combined`. `--source` defaults to the immutable corrected stage
identified in [the recovery handoff](../../devdocs/Validation/Rendering6GroundworkRecovery.md).
An exact copied source directory is also accepted. Four critical frozen input
hashes must match before staging. Full project and selected runtime closure
hashes are recorded and verified after copying. Runtime staging selects the
editor, DLLs, standard runtime/shader directories and optional packaged runtime
closures, avoiding unrelated build output.

The existing safe-spawn deadline stays 120 seconds, with a 180-second outer
process deadline. Original diagnostic-error assertions, READY requirement,
StopPlaySession and owned-job cleanup remain in the copied harness. The test
wrapper additionally requires acknowledgement from an actual client PreRender
camera observer before captures can complete. The observer holds a 70-degree
camera relative to the initial safe-spawn position; it never changes actor
transforms. Applied camera position/target/yaw/pitch/FOV are logged. Both arms
retain seed `871904`, Compact physical residency and prefetch On.

The server observer mutates only the isolated gameplay DataModel's ordinary
Lighting properties. Off resets supported Foundation6 controls to identity and
disables expensive effects, tolerating their absence in Native47 while logging
the supported count. Combined requires every requested Foundation6 property and
asserts the actual enabled states. It enables atmosphere, low analytic height
fog, modest bloom, AO, directional contact shadows and automatic exposure with
bounded adaptation. Existing authored sun, ambient, legacy fog and materials
are retained. The source game and generation/streaming policies are unchanged.

The output contains:

- `InputIdentity.json`: original frozen project and native closure hashes.
- `Source`, `Runtime`: task-owned staging copies, including the prepared harness.
- `Run/Project`, `Run/PlayData`: isolated authored project and fresh save storage.
- `Run/Spawn.rgb`, `Run/Settled.rgb` and lossless PPM wrappers: actual Engine
  RGB8 frames at 960x640, never generated artwork.
- `Run/Receipt.json`, stderr, `EditorHostExit.json` and `Startup.log`: original
  startup, readiness and cleanup evidence.
- `Rendering6Receipt.json`: frame hashes, camera/effects acknowledgement, native
  identity and exact per-capture public presentation/visual diagnostics. A
  bounded history retains the most recent 128 capture states.

`CaptureCompleted` means this bounded startup/capture workflow completed.
`AcceptanceClaim` is always false. `MatchedGeometryProven` is always false:
asynchronous source preparation can differ across independent fresh sessions,
and the current public diagnostics expose counts/readiness rather than a full
geometry identity hash. Compare applied camera poses and copied cohort evidence
before describing two images as matched. Prior Native47 full-game failures are
preserved; this slice does not close them. Native GPU fixtures supply the exact
geometry controls for individual rendering features.

Preparation checks compiled the wrapper and both modified Python harness arms
against the exact frozen `InfiniteNative.py` bytes. No Engine workload was
launched while authoring this wrapper. Runtime capture and visual review must
be recorded by the executing supervisor. Submission/readback fields remain
host-observed intervals, not isolated GPU execution timings.

## Explicit renderer replay bindings

**Not configured:** source includes no approved machine/tool/project binding. Each of the four binding-aware tools requires `--machine-binding PATH --machine-binding-sha256 LOWERCASE_SHA256` in addition to all its original arguments. Use a separate closed `Rendering6MachineBinding1` file for each `Harness` name; null roles and false approval below deliberately refuse execution. Review actual existing ordinary paths and immutable inputs, set the original producer commit and review reason, then pin the exact manifest bytes. No tool installs dependencies or discovers a frozen source.

```json
{
  "Schema": "Rendering6MachineBinding1",
  "Harness": "CaptureProject.py",
  "RootApproved": false,
  "ReviewReason": null,
  "OriginalProducerCommit": null,
  "Roles": {
    "ProjectRoots": [
      null
    ]
  }
}
```

Replace `Harness` and the **entire** `Roles` object with the exact corresponding set:

| Harness | Required roles |
| --- | --- |
| `BuildNative.py` | `SandboxRoot`: existing non-drive directory; `Python`, `LeaseTool`, `Ninja`, `Glslc`: each `{ "Path": null, "Sha256": null }` until supplied and reviewed |
| `RunPerformance.py` | `Python`, `LeaseTool`: exact path/SHA256 tool objects |
| `CaptureProject.py` | `ProjectRoots`: 1–16 distinct existing non-drive project parent directories |
| `CaptureGroundwork.py` | `SandboxRoot`, `FrozenSourceRoot`: existing ordinary non-drive directories |

Example selector forms (continue with the existing workload arguments):

```text
python BuildNative.py --machine-binding C:/Qualification/Bindings/build-native.json --machine-binding-sha256 SHA256_OF_BUILD_BINDING --source SOURCE --base-source BASE_SOURCE --base-build BASE_BUILD --output OUTPUT --chat-id CHAT_ID --jobs 4
python RunPerformance.py --machine-binding C:/Qualification/Bindings/performance.json --machine-binding-sha256 SHA256_OF_PERFORMANCE_BINDING --baseline BASELINE --candidate CANDIDATE --output OUTPUT --chat-id CHAT_ID --frames 120
python CaptureProject.py --machine-binding C:/Qualification/Bindings/project.json --machine-binding-sha256 SHA256_OF_PROJECT_BINDING --engine ENGINE --project PROJECT --cameras CAMERAS --output OUTPUT
```

`CaptureGroundwork.py` uses `FrozenSourceRoot` when `--source` is omitted; its original four frozen helper hashes still must match. BuildNative retains its original declared compiler/SDK and dependency/compilation graph requirements; this adapter does not make another compiler ABI compatible. Preserve the controlled Python, native artifacts, authored fixtures/cameras, normal worker admission and all original oracles. RunQualification is unchanged and does not take these new selectors. The original clocks/visual scope limitations below still apply.
