> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `2b161c79130526fa023841974b168e4979131ffd4a4e8814c125b3dd297b3b8e`.

# Practical game construction latency acceptance

`tests/WorldScalabilityConstruction.py` prepares the same measured workflow for
the already authored Classic and Hybrid scenes. Python syntax, helper anchors,
and source-preflight positive/negative cases are checked at this checkpoint.
The generated probe with each actual authored Classic/Hybrid baseline and
acceptance server bootstrap, and each corresponding measured field helper,
compiled through the standalone Luau compiler (eight source variants). Exact
entry resolution also rejected missing and ambiguous Server/Bootstrap fixtures.
These checks launch no Engine. **No full game run or latency improvement is
qualified yet.** Full generation and measurement require admission through the
native worker gate; do not overlap another task's worker lease.

The retained `C:/Groundwork/MeasureConstructionHitch.py` and
`C:/Groundwork/QualifyHaloHitch.py` provide useful historical diagnostic evidence,
but their timed loops write a separate timing document and mutate fields
directly. Their results do not measure the ordinary ConstructionManager.Request
transaction and cannot substitute for this acceptance check.

## Matched workflow

Every invocation creates a new exclusive output directory and an EditorHost
project with a fresh project identity, copies the existing authoring scene and
assets, and preserves canonical files. The source scene must already have its
intended game modules authored into `.gargantuan/project.instance.json`; the
runner does not rebuild a scene or silently replace its generator with disk
sources. Both authored source hashes and disk source hashes are retained to make
that distinction reviewable.

Before the world starts, public GetScriptSource results are compared against
every corresponding disk Game `.luau` module whose stem identifies one disk
file. Every authored instance of that name must match; old duplicate module
copies cannot hide a divergent live instance. CRLF is normalized to LF, with
no whitespace/content substitutions. RegionGenerationManager, ConstructionAim,
Blocks, WorldConfig, GameplayManager and WorldManager must each have at least
one authored instance and exactly one corresponding disk file. Missing or
ambiguous required mappings fail. Nonrequired modules without a unique disk
mapping are listed as unchecked, not guessed by hierarchy/name.

Source mismatches fail before StartPlaySession by default. Reauthor an isolated
candidate scene against the intended Engine before measuring it; a changed disk
generator plus an inherited old scene is not candidate acceptance. The explicit
--allow-scene-source-mismatch flag exists only for intentional historical
scene-only measurements where matching disk sources cannot be recovered. Its
receipt lists every mismatch, sets MeasurementSourceMode to
HistoricalSceneOnlyDivergentDisk and CandidateAcceptanceEligible to false even
when the retained scene's operations succeed. It does not waive missing required
module mappings or authorize claims about the divergent disk implementation.

Only the exact cloned `Server/Bootstrap` and `Application/Bootstrap` Script
entries are disabled. Missing or ambiguous root folders or bootstrap entries fail
closed. All other entries, including enabled gameplay client scripts, retain their
original source and enabled state, preserving normal controls, WalkingManager and
UI where those belong to the retained scene. The probe lives under the original
Server folder and invokes the **exact authored server bootstrap source**, inserted
once inside a local function after installing timing wrappers. Its `script.Parent`,
relative requires, character/controller startup and `script.Destroying` cleanup
therefore retain the normal entry's context. There is no invented replacement
startup or duplicate manual `WorldManager.Stop` call. The normal bootstrap
generates the scene, loads real persistence, establishes collision readiness and
starts construction. The probe then
uses Construction.Request with normal validation, visibility/reach checks,
undo/survey bookkeeping and acknowledged region persistence. The native default
player runtime remains active according to that scene's original startup policy.
It moves the test avatar within reach before each
request; it does not skip validation, seed target blocks, accelerate save polling,
or set GroundworkReady itself. Occupied targets and request denials fail with
retained diagnostics rather than changing fixtures to obtain timings.

The fixed cases address native 32-cell render-page boundaries:

| Case | Cell | Boundary |
| --- | --- | --- |
| Interior | (4, 20, 4) | Interior of populated page Y[0,32) |
| Edge | (0, 20, 4) | X face between populated pages; interior Y/Z |
| Corner | (0, 20, 0) | X/Z corner between populated face-neighbor pages |
| UpperCorner | (0, 32, 0) | X/Y/Z boundary; separate empty-to-occupied upper-page case |

The first three cases require the unchanged Mixed/groundwork profile and seed.
Their target cells are air inside the populated lower page, protected from spawn
foliage and outside structure lots. Pure generation-source evaluation identifies
Classic ground witnesses and Hybrid structure-floor witnesses in the same and
neighboring pages. The native probe asserts those occupied witnesses before
timing. This prevents empty upper-page edits from standing in for the cost of
remeshing populated textured world pages. UpperCorner is reported separately;
its new upper page need not have pre-existing geometry. X/Z face visibility does
not require invalidating a diagonal page.

The X/Z boundaries also exercise existing game halo ownership where present.
The default run performs one warmup and three measured placement/removal pairs
per case, rotating case order across pairs. Use identical cells, pair counts,
scene profile/seed and limits in baseline and candidate runs. Each accepted edit
must reach every field actually mutated, including its saved rotation, and each
placement is paired with a removal of that same cell. A denied placement prevents
its removal and fails the matched distribution explicitly.

## Recorded boundaries

A narrow clone-only timing hook wraps the existing RegionGenerationManager.Apply
field helper. An incompatible helper fails closed. It retains the real native
SetBlock/RemoveBlock calls and records their summed elapsed time and field count.
A transparent wrapper around the original RegionPersistenceManager.Record
observes its original successful-save callback boundary; it does not replace the
document store, journal, polling interval, callback, failure/recovery behavior,
or mutation ordering.

Every edit records:

- Game-owned logical grid count and all Workspace logical BlockGrids, counted
  before timing; these are instances, not render pages or physics providers.
- Actual native field-call count and summed native field mutation seconds.
- Full Apply callback seconds, and Record entry to save-ack callback seconds.
  Save-ack time includes normal journal preparation/submission and polling.
- Whole normal Request seconds, including validation, save, apply and bookkeeping.
- The subsequent task.wait resume delay and total Request-start-to-resume seconds.
- Acceptance/denial reason, cell, case, pair and warmup/measured phase.

Native field calls and Apply are included within Request time; these values must
not be added as independent phases. Deferred-turn time is a headless scheduler
observation, not GPU presentation, render completion, or collision-ready latency.
Instrumentation and os.clock overhead are retained equally in matched runs and
are not subtracted or represented as native CPU profiler counters. Small default
sample counts provide a practical distribution, not a statistical tail guarantee.

Receipts retain min/p50/p95/p99/max per operation/case, all raw rows and diagnostics,
Engine binary hash, caller-declared Engine revision, runner/protocol helper hash,
input and cloned scene manifests, authored source hashes, and exact instrumented
sources/probe, plus exact retained server entry source/hash/version and the
disabled/unmodified Script entry identities. The binary hash is independently measured; the supplied revision
label must be reconciled against its build receipt before comparison. Input scene
and binary stability are checked again after measurement.

## Running after worker admission

For example, a preserved authored scene with the pinned historical Engine:

```powershell
python tests/WorldScalabilityConstruction.py --game-root [retained private locator] --engine C:/Groundwork/Creator/gargantuan.exe --revision b054ecfbf377796e03556078b82a2aadab9717ee --output C:/Groundwork/Validation/ClassicConstructionBaseline --pairs 3 --warmup-pairs 1
```

Run Hybrid independently with its corresponding authored root. Candidate runs
must point both --game-root and --engine at the intended isolated adapted scene
and candidate binary. Every EditorHost invocation uses that passed Engine; no
hardcoded binary or canonical authoring command is run.

Bounds are 1–20 measured pairs per case, 0–3 warmup pairs and a 30–600 second
measurement deadline. Optional --max-request-ms, --max-deferred-turn-ms and
--max-total-ms enforce explicitly selected positive per-edit latency ceilings.
Use --expected-game-grids 1 for an intended single-grid candidate; the probe
checks the actual generated game logical-grid count before submitting any edits.
The value must be 1–256 and counts Regions.GetGrids instances, including any
game-owned physical/visual companions, rather than native internal pages.
Without those arguments, Passed means complete accepted matched operations and
successful semantic checks, not a performance target. Compare raw matched
baseline/candidate distributions before claiming improvement; report denials or
generation/resource failures as failures instead of dropping samples.
