> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `93480af9e051659a375bf6644a84c7654b28745b4ffd3454d3e1ca11fd2804fa`.

# Rendering Foundation 6: frozen Groundwork visual workload recovery

Recovered read-only on December 2, 2026. No game, build, save, worker session or
acceptance workload was launched or modified. This is a capture handoff, not a
new Groundwork acceptance result.

## Frozen identities and compatibility

Use the corrected authored **Witness47Auth/Hybrid** stage on qualification worker:

`[retained private locator]`

Do not use the similarly named `Witness47/Hybrid` stage. Its old serialized
Config omitted `VisualResources`, causing the retained Journey26 setup failure.
The Auth stage was rebuilt through supported author/save/reopen; its 58
serialized production modules match the retained Game files. The historical
author/reopen control passed in 1.328 seconds. The one-worker Auth stage is the
proper source for this baseline; HybridTwoVm is a separate experimental arm.

| Input | SHA-256 or identity |
| --- | --- |
| Game production source | `667f462ebd0f195b8d30ffb033494747b03ea7c2` |
| Authored scene `.gargantuan/project.instance.json` | `50ff1c444fc1aa7e43bee1bd514c4a1fdcfb76d0519fe0b5460874dd93f779ca` |
| Project identity | `ddaa4a38ee9c0d688ec497b503e6cb2e` |
| `.gargantuan/project.json` | `8b67c3b3be4d786fb71bbf427d2882c9b220ca43c3aa453e71748538c7440e74` |
| `Game/Shared/Infinite/Config.luau` | `6a402db1794ed259b733db9ecc90f2bd761a0642ae3f9165f9f166088dcfefb4` |
| `Game/Shared/WorldContract.luau` | `580672b9a23dae6636a87ff4909179fd219e60c2798474cff284f24d3ff70b12` |
| Frozen harness `Tests/InfiniteNative.py` | `5be822ed626708563cac95818c8c69174453143e0dd2b48cb6b3a2496e3ab96d` |
| Frozen protocol client `Tools/EditorHost.py` | `c5aa31592fda9ae3ecb29ccbf3efaf0cd31200d5ac3bdaf5412e96a89f2f465a` |

The matching frozen native closure is:

`[retained private locator]`

| Input | SHA-256 |
| --- | --- |
| `Runtime/gargantuan.exe` | `e836149e4a7cb773c27e9e4de823a3f4e358ed4ecf5e7620bced538e3f23d96c` |
| `SHA256.json` runtime closure manifest | `285c9af84cf6a39f9d6b62cb4e427f7773e124ec131bee5ea67edc966f50ce44` |
| `NativeSourceInputs.json` | `7f4ff729e7d3d47f83bc7ae271e2804f9e577c42d9de8e4eca1b7875a2c2745f` |
| `Source.tar.gz` retained source archive | `672c2afaddc32430d3d6a649d1868a4735ff779e51a50c329df0b405ce4d25ac` |

The native source manifest has 1,191 production inputs. The completion ledger
records their equality with Rendering6 baseline `9139dec79`; its subsequent
change at that checkpoint is evidence documentation. This makes Native47 the
compatible frozen baseline for the rendering candidate, including its Terrain
material/publication contracts. It does not qualify active Terrain work or the
complete game. Native48 changes the external-token ceiling and belongs to a
later independent campaign checkpoint; do not silently replace this baseline.

The scene and native manifest/executable hashes above were re-read on qualification worker
during this recovery. The source archive hash is retained ledger evidence, not
a newly extracted/rebuilt source comparison. The scene contains no literal
`C:/Groundwork` or `C:/Sandbox` path. Preserve the complete project asset catalog
and artifacts when copying; copying only Game sources is insufficient.

## Smallest reusable scene startup

The frozen `Tests/InfiniteNative.py` already provides a bounded near-spawn
capture mode without the long journey. Reuse that frozen harness from an
isolated task-owned copy rather than importing the active campaign's Work
wrappers or current Game tools.

1. Under the supervisor's existing worker lease, copy the complete Auth Hybrid
   stage into a new Rendering6-owned source directory. Verify its scene hash.
2. Copy the complete frozen `CompletionNative47/Runtime` directory into a new
   Rendering6-owned runtime directory. Verify the executable and closure
   manifest. Use a separate copied composed runtime for the candidate arm.
3. Give each run a fresh, nonexistent output directory. Do not pass
   `--reuse-project` or `--reuse-data`. The harness copies its supplied source
   project into `Output/Project`, creates `Output/PlayData`, and directs
   `GARGANTUAN_STUDIO_PLAY_DATA_ROOT` there before starting the owned host.
4. Run only the startup mode below. Do not add `--journey`,
   `--integrated-visuals`, `--far-edits`, `--turns` or `--controls` for this small
   renderer slice. Those select separate game acceptance workloads.

```text
[retained private locator]
  <Rendering6-owned-source>\Tests\InfiniteNative.py
  --project <Rendering6-owned-source>
  --engine <Rendering6-owned-runtime>\gargantuan.exe
  --output <new-Rendering6-owned-output>
  --seed 871904 --preset Compact --prefetch On --settle 2
```

Keep the existing outer process deadline (a reasonable upper bound for this
120-second safe-spawn control is 180 seconds) and retain failure/cleanup evidence.
The existing protocol client suppresses console/error windows, captures stderr,
and contains only its owned EditorHost in a Windows job. It closes input and
waits for normal host exit; a forced cleanup is reported as a failure. No
foreground launch is required. The copied harness imports only its copied
`Tools/EditorHost.py` and `Tools/OwnedJob.py` for this mode, so it has no runtime
dependency on an active campaign path.

The public startup sequence recovered from that harness is:

```text
OpenProject(Root=<copied project>)
GetSnapshot(); GetSchema()
GetScriptSource(Application/Bootstrap)
SetScriptSource(..., ExpectedSourceVersion=..., Source=<original + launcher>)
CreateInstance(Script, Parent=Server, RunContext=Server, InitialSource=<observer>)
SaveProject()
ConfigureViewport(Width=960, Height=640)
StartPlaySession(LaunchMode="Application", PersistenceMode="Persistent")
CaptureViewport(); PollPlayDiagnostics(PlaySessionId=...)
... wait for the actual GroundworkReady/READY marker, at most 120 seconds ...
CaptureViewport()  -> Spawn.rgb
... bounded two-second settle while continuing capture/diagnostics ...
CaptureViewport()  -> Settled.rgb
StopPlaySession(PlaySessionId=...)
```

The copied application launcher uses ordinary creator APIs:
`WorldSaveService:List():Await()`, bounded Busy retries, then
`WorldSaveService:Create({Name=..., Seed=WorldContract.Encode("Mixed","871904")})`
when no slot exists, followed by
`SessionService:StartLocal({SaveId=...}):Await()`. It hides the menu and enables
gameplay input. The exact seed envelope is
`GWIS1|1|Mixed|871904|Creative`. There is no reuse of an existing user's save.

The default actor camera supplies the near-spawn view. Save READY coordinates,
all diagnostics, the actual frame dimensions and byte hashes, project/native
input identities, stderr and `EditorHostExit.json`. `Spawn.rgb` and
`Settled.rgb` are raw RGB8; the dimensions are in `Receipt.json`. They are real
Engine output. Capture submission/readback/extraction fields are host-observed
stages, not isolated GPU pass timings.

## Authored policy and limits to preserve

The frozen Config selects HybridExterior, visual resource profile High, one
source Compute worker and pipeline depth two. Canonical dimensions remain
RegionSize32, CellSize2, TileSize16, SampleSpacing1, MinY-16, MaxY64. Physical
working-set Compact is Radius1/RetireRadius2/Maximum12. Source storage retains
the existing independent bounds. High visual resources reserve 256 MiB total
resident geometry, 32 MiB prepared, with Terrain192/24 MiB partitions; these are
authored reservations, not measured GPU memory.

The retained integrated journey arm additionally used 256m visual distance,
4px error, TerrainLod, HierarchicalTerrain, BlockGridLod and material blending,
with fog disabled for coverage diagnosis. Those are not automatically enabled
by the small startup mode above. Add the original public ConfigureVisuals
observer only if the desired visual comparison specifically needs that larger
workload and its convergence cost. Preserve its original High budgets and seed;
do not tune generation or streaming to make a rendering comparison pass.

Native47 Journeys27/28 failed Far60s. The ledger also identifies prior viewport
projection diagnostics that do not prove source-current complete presentation.
Near-spawn captures therefore demonstrate this actual game scene only; they do
not establish complete far Terrain coverage, sustained travel, current cohort
publication or overall Groundwork readiness.

## Matched-comparison boundary

Identical source, seed, camera settings and resolution do not by themselves
prove identical renderer geometry across two asynchronously preparing game
sessions. This startup slice recovers a real reproducible workload, but the
supervisor must retain both frames' readiness/cohort evidence and camera pose
before calling them matched geometry. The default near-spawn camera may also
settle with the actor and should be pinned through an ordinary test-only client
PreRender observer on the copied project for strict visual comparisons.

For camera pinning, the frozen harness's authored-view client observer already
shows the supported pattern: set CameraType to Scriptable and assign
Workspace.CurrentCamera.CFrame from copied Workspace position/target attributes
in PreRender. This changes presentation, not actor transforms or Terrain.
`SetViewportCamera` alone controls Edit capture and does not override the
active gameplay camera. Do not infer that it pins Application/Play frames.

The minimal source/cost controls for isolated effects remain the deterministic
native fixtures. Frozen Groundwork supplements them with real game materials,
GUI, Terrain, logical scenery and runtime publication; it does not replace
those controls or retroactively certify failed acceptance evidence.

## Recovery sources

- Active read-only `large-world-rendering-20261130/Work/CompletionLedger.md`,
  sections Native47 frozen, Auth correction and matched comparison.
- Retained `Evidence/Completion/Remote/CompletionAuthor47One.json`.
- Retained `CompletionSerializedGameWitness47OneUtf8.json`: all58 module match,
  scene hash and one-worker identity.
- Retained `CompletionIntegratedJourney27-Run.json`: exact native/runtime arm.
- Frozen stage `Tests/InfiniteNative.py`, `Tools/EditorHost.py`,
  `Game/Shared/WorldContract.luau`, `Game/Shared/Infinite/Config.luau` and
  `Tests/IntegratedExploration.server.luau`, read directly on qualification worker.
