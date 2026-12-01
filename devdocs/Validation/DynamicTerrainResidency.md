# Dynamic Terrain residency correction

Private implementation campaign, based on published Engine
`2d6a87917e1d2fb6e4486eb614c7c914fe4e21f1`. No merge or publication is authorized.
The [architecture decision](../../docs/adr/TerrainResidencySeparation.md) separates
the implemented adjacent-clear correction from proposed source-backed streaming.

## Recovered failure and root cause

Groundwork source `c1461fcdaecbb11b713c1a87a7fe8f437f30ad6a` preserves
GW-CREATOR-037 and the failed Adjacent01, Balanced Journey02 and Compact Journey03
receipts. Its older 96 isolated-site probe passed; that does not cover adjacent
retirement. The stopped-frontier owner screenshot and input-recovery receipts
remain unchanged. Historical runtime source was `6d16db6c9`, manifest
`8f179ac637e0ffd9bc328193ab7abf005a626ed2352631cc0d4ebc1c717ef297`.

The exact packet order also fails in a focused native coordinator executable
built from the new campaign's published base, with diagnostic observation only:

```text
[Terrain:RetirementTrace] Key=0,-1,0 ActiveVersion=56,56 FieldVersion=0,0 Pending=0
[Terrain:Adjacent] Submission=Clear Min=16,0,16 Status=3 Active=8 FieldEntries=5
```

That executable's SHA256 is
`a0460d1d3aba17d8f8377a18d164faa3e2a6021d2d5aeb549e91c4275ca46a5d`.
The retained neighbor leaves a live derived boundary owner in a cleared source
chunk. Field empty-entry reclamation discarded its dependency version before
the active owner retired. Registry admission correctly refused the resulting
version mismatch; the caller mislabeled it a generic capacity failure.

The correction retains only empty version records needed by bounded active
owners, still releases their data pages, and reclaims the records after actual
owner retirement and snapshot release. A bounded rotating cursor prevents
starvation by retained records. Settled boundary metadata does not cause idle
polling. Unexpected activity/version conflicts return `Stale`. No limit changes,
noncanonical-air workaround, revision rebasing or boundary-preparation bypass.

## Executed native gates

| Gate | Result and scope |
| --- | --- |
| Windows Release build | Passed; four jobs, existing pinned vendor/dependency sources, isolated build |
| Focused Windows CTest | 9/9 passed in 35.875 s; Field, Coordinator, Render, Runtime, Residency, PhysicsStage, registry, persistence and Foundation public bindings |
| Exact original public-API probe | Passed unchanged in 2.625 s through the rebuilt EditorHost; both regions, clear and re-admission |
| Linux Clang 19.1.1 ASan/UBSan | 4/4 passed in 7.37 s; actual Field, Coordinator, registry and Surface source, including both storage modes; no Linux physics/GPU/product claim |
| Moving-window native providers | Passed 10,360 edits across 256 steps / 8,192 m cumulative travel in 178.359 s |

Boundary qualification uses eight retained neighbors, flat and sloping fields,
a continuous cave with a roof, different material identities, partial corner
clearing and three complete clear/readmit cycles. Every retained neighbor sample
is checked, alongside native boundary rays, absence of collision in cleared
interiors, and incremental renderer-neutral draw/mesh retirement. Final teardown
asserts zero current field storage, active owners, pending edits, current render
bindings and native collision resources. Coordinator/Field regressions cover
dense-palette and lossless-column storage, snapshot ABA protection, fairness,
idle polling, denial, cancellation and completed preparation accounting.

`Terrain:GetResourceInfo()` is verified through the real Luau binding: actual
ceilings, nonzero installed resources, read-only results, pre-runtime omissions
and network-client accounting denial. Source review ensures quarantined owners
remain inspectable with `CollisionHealthy` separate from accounting availability;
public-binding provider-failure injection was not executed.

## Measurements

Values below are observed after committed packets. Readiness includes worker
preparation, Main polling and staging; it is not a GPU fence. Main poll maxima
combine native publication work rather than attributing cost to one provider.

| Native case | Peak Field bytes | Peak render admission bytes | Peak active / collision chunks | Ready p50 / p95 / max ms | Max submit / Main commit poll ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Flat, eight neighbors | 650,524 | 2,005,376 | 32 / 32 | 15.844 / 31.063 / 33.514 | 0.108 / 13.173 |
| Slopes, eight neighbors | 649,024 | 2,103,968 | 32 / 32 | 16.256 / 31.241 / 36.111 | 0.200 / 15.724 |
| Cave, eight neighbors | 719,692 | 2,248,136 | 32 / 32 | 19.994 / 31.609 / 39.381 | 0.112 / 17.768 |
| Moving window | 289,280 | 1,119,216 | 20 / 20 | 15.290 / 30.483 / 33.738 | 0.126 / 11.911 |

The moving window retains three adjacent 32 m columns, briefly admitting a
fourth before clearing the distant column. It travels from zero to +2,048 m,
reverses to -2,048 m, and returns to zero: a 4,096 m explored span and 8,192 m
cumulative path. All eight checkpoints have 16 active and 16 collision chunks,
840,256 render admission bytes, zero pending edits and zero reclaimable entries.
Field usage is 216,840–217,000 bytes, with nine materialized pages and zero or
two settled boundary version records. Usage does not track total explored
distance in this run.

The external Windows process sampler took 712 samples. Sampled private bytes
peaked at 19,750,912; after 30 s they ranged from 13,393,920 to 19,750,912. The
first twenty late samples' median was 17,209,344 versus 17,616,896 for the final
twenty. This is bounded-run evidence, not an indefinite allocator plateau or
full-game/GPU memory measurement. Main publication can still consume a material
part of a frame; these results do not establish a hitch-free game or identify a
single provider bottleneck.

## Runtime and provenance

The 150-file private runtime manifest is
`99791ee531d0ef1fa1643b94548957b502ab8125dfc26f3c73c4923e2320c679`.

| Executable | SHA256 |
| --- | --- |
| Development / EditorHost | `6adb72012234466a80062e746134cad09e64c5e1c26620e02af49aa4a42ff1c5` |
| Player | `e59337b8dbb360cd9a830ef0f5d825b671a70e1748a04e204e8a8e401205381e` |
| Server | `5f85d668ef194bce5739b58aad7f91c9d9e2cf712c1682ae04a0fcc506de5d69` |
| Packager | `e62debdfb964394177d8cb694a73bba84e1c367df5530990f34eb3301f90bd19` |

1,056 selected Engine implementation, generated binding, declaration, runtime
module and CMake files matched the transferred source byte for byte. This list
does not claim to enumerate every external dependency/compiler input. Runtime
shaders and distribution closure were built through normal targets. A test-only
rebuild explicitly verified all four production executable hashes unchanged.

The worker uses MSVC 19.51, Windows SDK 10.0.26100.0, Release, GNS, Steamworks
and local SQLite enabled, Tracy/work tracing disabled. Existing dependency
sources and installed packages were reused; no toolchains or dependencies were
installed. Linux used the existing Clang 19 toolchain image, two jobs, ASan and
UBSan with leak detection and halt-on-error, and no network access.

Raw receipts are retained under the campaign's `Work/Evidence`, including the
failed pre-correction probe, build setup failures, successful native XML/logs,
memory samples, source hashes, unchanged public probe and package receipts.
The initial native evidence archive SHA256 is
`4402ec3d52d619d5f37f4fd0e7e5f7ff9c9a6204f5db3e6294a3c4711acde585`.
Later gameplay evidence is separate; it does not rewrite earlier failures.

## Groundwork acceptance and remaining scope

The unchanged GWI1 game source was authored, packaged and validated with this
runtime into a separate private package. Existing packages and profiles remain
untouched. Gameplay below ran through the real EditorHost managed-session path,
with public creator APIs and editor input injection, rather than foreground OS
input. Instrumentation asserts no streaming-failure flag and samples the
player's current region as ready. Production game source is unchanged.

| Gate | Disposition |
| --- | --- |
| Compact01 | Passed; startup 11.484 s, ordinary walk 5.673 m, flight 512.118 m outbound, return/revisit; 844 state samples, host exit zero |
| Balanced01 | Failed the original shared 180 s travel deadline during return; outbound 512.052 m, about 396.6 m returned; retained unchanged |
| Balanced02 | Passed with the same 180 s allowance independently applied to each leg; startup 11.297 s, walk 6 m, outbound 512.726 m, return/revisit; 1,000 state samples, host exit zero; total controller time 228.937 s |
| Compact fresh host / Reopen01 | Passed in 12.547 s using Compact01's exact project and durable data; startup 10.922 s; construction orientation and Terrain paint verified after reopening; host exit zero |
| Installed package build/validation | Passed for the separate uninstrumented private package |
| Installed Player managed-session gameplay | **Unqualified**: both bounded automatic-launch fixtures failed to establish session readiness; manual package qualification remains outstanding |

Both successful journeys include initial storage, place/remove/undo and Terrain
paint acknowledgement. They retire regions, return to a previously retired
origin, regenerate its baseline and verify durable edits. Compact observed at
most 12 resident regions against its cap of 12, with 86 retirements; Balanced
observed at most 21 against its cap of 36, with 103 retirements. They do not
substitute ever-growing residency for reuse. Combined game travel exceeds
2 km including returns; the separate native window supplies the 8.192 km
reuse measurement. Wide remains unqualified; GWI1's existing coordinate guard
of +/-16,384 m remains unchanged.

Approximate peaks below are sampled public counters printed by Luau with six
significant digits, not exact allocation totals. Native admission counters
exclude retained GPU work and unrelated objects.

| Successful game case | Field bytes / entries / pages | Active / collision chunks | Render admission bytes | Pending / reclaimable / retained version entries | Sampled host private peak / final bytes |
| --- | --- | --- | ---: | --- | --- |
| Compact01 | 2,022,360 / 42 / 36 | 48 / 40 | 5,434,060 | 1 / 0 / 8 | 385,429,504 / 379,478,016 |
| Balanced02 | 3,474,650 / 70 / 63 | 70 / 66 | 8,725,310 | 1 / 0 / 12 | 412,499,968 / 410,304,512 |

These are component-wise peaks, not one simultaneous state. The host samples
include the editor and game. They establish bounds for these runs, not a long
allocator plateau or full standalone memory behavior.

The game's final cumulative wall-time counters were:

| Case | Planning / density / packed-buffer s | Submit / Terrain wait s | Block replay work / storage read / retirement s |
| --- | --- | --- | --- |
| Compact01 | 19.45 / 7.06 / 0.80 | 0.32 / 126.47 | 2.73 / 3.24 / 58.06 |
| Balanced02 | 25.06 / 10.17 / 1.04 | 0.40 / 162.30 | 3.50 / 4.19 / 72.93 |

These creator counters overlap, include coroutine scheduling opportunities and
are not additive CPU profiles. Terrain wait includes asynchronous preparation,
publication, collision readiness and observation; retirement also waits on the
native path. They cannot isolate collision, renderer submission or durable I/O
cost. In Compact, the observed construction request acknowledgement was
28.5961 ms and save acknowledgement 28.503 ms; one sample is not a percentile
or a hitch-free guarantee. Native Main publication maxima above and roughly
5 m/s effective frontier travel are remaining performance limitations. The
Balanced01 deadline failure is retained alongside the focused per-leg fixture
correction, rather than relabeled as a product pass. No native suite was rerun
for that test-only correction.

InstalledAcceptance01 exited zero after 1,800 frames (30.516 s) with only the
application title registered: the deferred automatic launcher never produced
readiness. Inspection confirmed that its launcher and server probe were actually
packaged. InstalledAcceptance02's top-level yielding launcher exited 7 in
0.375 s: the application entry did not complete its startup turn. Neither proves
an adjacent Terrain failure, and neither proves normal installed menu gameplay.
The first fixture's scheduling boundary remains unexplained; the second is
incompatible with startup-turn completion. No production lifecycle change or
additional harness iteration was made. The uninstrumented package remains
available for manual installed-player acceptance. Spawn captures show actual
rendered content; the far capture is poorly framed and does not establish full
visual boundary quality, absence of floating objects or GPU retirement.

The Compact controller's local console encoder failed after its native receipt
had already recorded pass and host exit zero. That observation failure is
retained separately. Build setup/PCH failures and missing-runtime-dependency
preflight failures are also retained; the final runtime obtained every file
from the same build, including its own `libprotobuf.dll`.

Gameplay archive SHA256:
`148f124deba7b024920b63dd889a7c9297eb15941ccfbf3b81e92770c14c8907`.
Installed-attempt and final retirement evidence archive SHA256:
`f542a2edb328590ac7b781fcc1197be6d15802701eba805dd2d4220aa2058b14`.
The private delivery ZIP contains runtime, uninstrumented package and authored
project: 639 copied files verified against its manifest, zero hash mismatches;
ZIP SHA256 `a93f3beb373697440082e231fd7f6ddace1039456945ddf50206be5ac9c69870`.
Worker generation 738 was released after a census found no native runtime/build
processes, owned running container or owned scheduled task. Two unrelated
containers were preserved. No forced cleanup was needed.

## Focused source review and acceptance register

Review covered the final Field reclamation loop, coordinator activity/version
checks, pending-work publication ordering, diagnostics, declaration generation
and the tests. Retained keys are bounded by the unchanged 512-owner ceiling;
reclamation visits at most 128 indexed records and production requests 64.
Snapshot leases still prevent ABA reclamation. Diagnostic reads inspect worker
output only after its acquire/release completion publication. No new worker
Luau execution, permission, provider authority, persistence or network format
was introduced. This is the implementation owner's source review, not a claim
of an additional independent reviewer.

| Requirement | Final disposition |
| --- | --- |
| Exact adjacent failure and native cause | Reproduced before; unchanged public reproduction passes after correction |
| Neighbor samples, edge/corner, materials, slope/cave/roof, partial/full reuse | Focused native regressions passed; broad visual material quality remains outside scope |
| Field, activity, preparation, render and collision ownership | Current counters and native teardown assertions passed; retained boundary versions are intentional; GPU physical retirement unobserved |
| Creator diagnostics | `GetResourceInfo()` added; actual stale identity returns `Stale`; existing resource-specific rejection diagnostics preserved |
| Positive/negative coordinates, reversal and re-admission | Native moving window passed, including final zero current resources |
| GWI1 Compact/Balanced, walking/flight, saved edits/revisit | EditorHost managed-session gates passed within the recorded bounds |
| Fresh durable reopen | Compact fresh-host proof passed |
| Standalone installed gameplay / foreground controls | Outstanding manual qualification; automatic fixture failures retained |
| Premade and procedural sources | Fully resident premade path preserved; bounded creator-owned procedural reuse verified; generalized nondestructive authored streaming remains proposed |
| Promotion | Private candidate only; exact identities and tree comparison retained outside the source tree in the campaign promotion receipts; no merge or publication |

The old user-facing runtime still contains the failure until a corrected
candidate is selected. Slope drift, material blending/meshing findings and
unrelated Studio/standalone issues are not resolved by this campaign. Fully
resident premade maps retain their tested startup/persistence path; **large
authored nondestructive streaming remains proposed**, as do shared/client
procedural generation and a generalized source-provider contract. Current GWI1
is creator-managed materialization inside its existing coordinate and resource
limits. Neither this run nor the private package proves an unbounded world.
