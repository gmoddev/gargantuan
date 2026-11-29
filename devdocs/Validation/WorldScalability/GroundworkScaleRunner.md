# Actual Groundwork scale trials — candidate harness

`tests/WorldScalabilityGroundwork.py` prepares or executes actual authored acceptance
scenes. It does not construct substitute geometry or rewrite a canonical project.
Default operation performs preflight only. Default sizes are the unchanged
256 m Hybrid and 384 m Classic baselines. An explicit `--sizes` list is required
for larger scenarios; execution additionally requires `--execute`.

```powershell
python tests/WorldScalabilityGroundwork.py --kind Hybrid `
  --project C:/Groundwork/Acceptance/Hybrid `
  --output C:/Groundwork/Validation/ScalePlan-Hybrid
```

After the owner admits a native worker, an execution command supplies the exact
candidate executable, its source revision and preferably its build receipt:

```powershell
python tests/WorldScalabilityGroundwork.py --kind Hybrid `
  --project C:/Groundwork/Acceptance/Hybrid `
  --output C:/Groundwork/Validation/ScaleNative-Hybrid `
  --engine C:/Groundwork/CreatorCandidate/gargantuan.exe `
  --engine-revision <exact-40-character-build-source-commit> `
  --build-receipt <candidate-build-receipt.json> --execute
```

Use `--sizes 256 384` to include the original Hybrid denial scale, or explicitly
request 512/1024 after earlier evidence justifies the workload. Classic accepts
384/512/1024. Trials are sequential and stop after the first non-ready result;
remaining requested sizes are recorded as unexecuted. A new output directory is
required every time. No command was executed as native qualification when this
harness was prepared.

## Preflight and scenario policy

The source scene, its complete `.gargantuan` file closure, authored source modules,
helper, harness, executable and optional build receipt are hashed. Executable/source
association is explicitly operator supplied; a revision label is not build
attestation. Every authored runtime source with a matching `Game` file must match
that file. The adapter requires the one-grid acceptance generator, two-metre
BlockGrid cells and 32-cell durable regions. All source replacement anchors have
exact expected counts; changed sources require matching live readback hashes.

Preflight on the acceptance trees at Engine `811cf6165` found older embedded
`RegionGenerationManager` sources than the current one-grid `Game` files in both
projects. It returned **PreflightFailure**, with no engine launch. The supported
authoring builder must refresh those isolated acceptance scenes before measurement.
This is not native scale denial and says nothing about achieved scale.

Offline checks exercised all seven supported kind/size transforms using temporary
source-matching scene representations, compiled all 31 changed Luau module variants,
and checked ready/resource/game-budget classification. These are harness/source
checks; no EditorHost or native world was launched. The actual acceptance scenes
still failed the authored/source match gate at this checkpoint.

Baseline sources remain unchanged except Hybrid ticket error text enriched with
the native `Resource`/`Diagnostic` and the cloned Application bootstrap disabled
through `SetProperty`, as in `Tools/QualifyWorld.py`. Larger cloned scenarios change
only explicit spatial envelopes: WorldConfig radius, region iteration and journal
bounds, foliage tile lattice bounds, finite-world recovery boundary/status text,
Hybrid 16 m sample-packet X/Z bounds/progress, and Classic mineral/cave lattice
bounds. Native limits, game occupied-cell preflight limit, seed, profile, vertical
samples, density bands, noise, probabilities, materials, slopes, foliage shapes,
and cave dimensions remain unchanged. Classic's obsolete halo **accounting** bounds
are updated coherently; no halo geometry is introduced.

Both settlement planners retain their original finite four macro candidates.
The larger scenario is therefore named **extended terrain/vegetation/mineral/cave
envelopes with original finite settlement policy**. Settlement density is not
constant. It is not a new repeated-settlement generator or an assertion of equal
content counts per square metre. Classic cave iteration stays anchored to the
original 24-cell lattice with its original minimum 24-cell outer margin.

## Execution, bounds and receipts

Each trial calls public `CreateProject`, retains its fresh project identity, copies
only the authored `.gargantuan` closure into that new project, then opens it through
EditorHost. Scale and diagnostic changes use `SetScriptSource` with exact source
versions and verified readback. It saves the clone and uses actual Persistent Play
and normal Stop; it never opens the canonical source project for mutation.

The Play readiness budget is bounded to 1–600 s. Setup allowance is 1–180 s, plus
20 s for Stop/host cleanup. A supervising Python process enforces the aggregate
deadline and terminates only its owned Windows worker process tree or fresh POSIX
worker session when exhausted. POSIX cleanup does not depend on optional psutil.
Host protocol calls retain the existing helper's 30 s response bound. No console
window is created. `psutil`, when available, samples owned processes whose exact
executable matches the candidate, sums their RSS, and records the observed maximum
and sample count at 100 ms intervals. It excludes harness RSS. This is sampled
RSS, not an OS peak counter or a plateau qualification. Missing `psutil` records
null memory and its reason rather than an estimate.

Results distinguish:

- `NotExecuted` / `NotExecutedAfterPriorFailure`: no native measurement.
- `PreflightFailure` / `HarnessFailure`: input mismatch, protocol/client or cleanup
  error; no inferred native capacity cause. A prior native outcome is retained
  if cleanup subsequently fails.
- `NativeResourceFailure`: an actual native Terrain resource category was emitted;
  raw diagnostics retain its exact spelling. No assumed “512 chunks” cause.
- `ScenarioBudgetDenial`: the unchanged game's occupied-cell upper-bound preflight
  rejected the scenario. This is not a native allocator failure.
- `NativeGameplayFailure` / `NativeHostFailure`: native execution failed without a
  resource-specific attribution.
- `NativeReadinessTimeout` / `TrialTimeout`: a bounded wait expired; no resource
  cause or completed scale is inferred.
- `ReadinessExtentMismatch`: a ready marker's actual region/column counts differ
  from the requested envelope.
- `NativeReady`: actual final world-ready diagnostics, expected region/column
  counts and successful Stop/host exit. Observed trees/houses, generation/collision
  seconds, wall time, diagnostics, source edits and process RSS are retained.

The receipt scope is full generation and the game's final native collision-ready
marker. It does not prove foreground fidelity, frame pacing, edit latency, memory
plateau, durable replay, multiplayer readiness or an independently verified engine
build. Those campaign gates remain separate and unexecuted here.
