---
status: validation
owner: engine-tests
date: 2026-12-28
source_base: 21ffd12168c1250fe7f49874325cbf29704987ca
---

# Foundation test baseline before fixture extraction

This report is stage 1 of the [reviewed oversized-file roadmap](../FutureArchitecture/OversizedFileAuditRoadmap.md). It records the original source and selection behavior before any fixture moves. Source tree `21ffd12168c1250fe7f49874325cbf29704987ca`; no production or test source changed in this PR. The remote measurements below are a baseline, **not** evidence that a later extraction is faster.

## Source, registration and assertions

| Observation | Baseline evidence |
| --- | --- |
| Source blob | `tests/FoundationTests.cpp` blob `779ca2c26b7c0223ec6a3555d5378c3cb4ab8d83`, 551,386 repository bytes, 10,083 LF lines, 82 direct `#include` directives. The file names 58 `Test*` functions. Working-tree CRLF byte size is intentionally excluded. |
| Build registration | `tests/cmake/registration/FoundationAndPopulation.cmake:16–21` builds `gargantuan_foundation_tests` from this single source with `gargantuan_core` and `nlohmann_json`; optional Glaze prototype changes its definitions/link. Registration blob `8d57c1678c6d9b176174b77deca366afc5a83990`. |
| Test registration | `tests/cmake/registration/NativeCases.cmake:1–4` registers `gargantuan_foundation`, labels `foundation;runtime;serialization;editorhost;protocol;renderer`, timeout 300 seconds. Registration blob `a97be97f847b8dee516f13319fbd5fa909912075`. |
| Selection | `tests/FoundationTests.cpp:10010–10078`: only `--play-step-failure` selects a subset; normal invocation runs the terrain group first and then the remaining named suites. The proposed extraction must preserve both existing invocations, ordering, return status and failure text. A new terrain-only selector would be additive and separately reviewed. |
| Whole-file assertion sites | Static text count: 1,120 `Check(` call sites excluding the helper definition and 103 `CheckThrows<` call sites. Luau `assert` and other check forms are not included; this is an inventory aid, not a runtime executed-assertion count. |
| Terrain Workspace group | Four adjacent tests: `TestTerrainWorkspaceOwnership` :300–418, `TestTerrainColliderQueryProjection` :419–500, `TestTerrainGatewayOutstandingEditLimit` :501–554, `TestTerrainRuntimeLuau` :555–663. Across these 364 lines: 27 `Check(`, 7 `CheckThrows<`, and 41 textual Luau `assert(` occurrences. They check canonical Terrain identity, projection/persistence, native collision queries, bounded gateway admission and cancellation, and headless Luau editing/collision. |
| Shared helper obstacle | `WorldRootTestAccess` :88–106 is a single friend-access type: terrain methods are used at :440, :506, :542 and :546, while body/joint methods are also used at :991–1051 and later. A separate translation unit cannot duplicate this definition. Any fixture extraction needs one owned declaration/definition or narrow wrapper, without extending authority or weakening assertions. |

Textual use inspection after line 663 finds no remaining `terrain::PhysicsStage`, `terrain::TerrainMutation` or `terrain::Field` references; the headers are included directly at lines 57 and 61–62, and the friend helper at lines 88–106 uses `PhysicsStage`. This suggests a possible header-reach reduction in the original translation unit if the helper is separated correctly. It does not establish a transitive compile saving; the remote dependency baseline below is the check.

The four tests form a coherent **Terrain Workspace boundary**, but size alone predicts no clean-build saving. A separate translation unit in the same executable could isolate future edits to these tests from the 10,083-line Foundation translation unit. The added translation unit might increase clean build time and transitive header reach. The next slice must measure both before claiming a gain. Keeping all four default calls in the original order and the existing `--play-step-failure` path is mandatory.

## Remote build and test baseline

The remote worker later became idle. This campaign acquired a normal `worker-heavy` lease (generation 2674), then measured in its own Docker volume. The earlier held lease did not affect these samples. The source was the exact main commit and Foundation blob listed above. The container image was `codex-gargantuan-3l-toolchain:clang19-cmake331` (image ID `4eeae3071534`); source and build paths were `/work/MainSrc` and `/work/MainBuild` in volume `codex-oversized-foundation-baseline-clang19-v1`. Its Ninja configuration was Release, Clang 19 C/C++, `BUILD_TESTING=ON`, `GARGANTUAN_EDGE_CASES=ON`, and Glaze prototype off. Focused measured containers used `--network none --cpus 2 --memory 4g`; the targeted build used `--parallel 1`. The remote host had 24 logical CPUs, and load checks found only the idle persistent `drycreek-bot` and `directus-db` containers, each at 0% CPU. No competing build container was running during the recorded focused samples.

The existing compatible build cache required a one-time source alignment to main. `cmake --build /work/MainBuild --target gargantuan_foundation_tests --parallel 3` executed 503 Ninja actions in 854.37 seconds with a 2,260.9 MiB container memory peak. This was **cache preparation**, not a clean target baseline. A following no-op target build reported `ninja: no work to do.` The focused cold samples remove only the compiled output for `tests/FoundationTests.cpp` from the build tree before running `cmake --build /work/MainBuild --target gargantuan_foundation_tests --parallel 1`; the warmed core remains built. Each cold sample executes the Foundation object compile and executable link, two Ninja actions. Incremental samples `touch` the source without changing its bytes, then run the same command, again executing object compile and link. Thus these timings measure the present translation unit's rebuild cost and link, **not** a full clean engine build or an extracted-fixture candidate.

For the separately measured clean target, an empty volume `codex-oversized-foundation-clean-clang19-v1` was mounted at `/work/MainBuild` over the read-only baseline source volume. Configuration used `cmake -S /work/MainSrc -B /work/MainBuild -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=/usr/bin/clang-19 -DCMAKE_CXX_COMPILER=/usr/bin/clang++-19 -DBUILD_TESTING=ON -DGARGANTUAN_EDGE_CASES=ON`; it passed in 25.219 seconds. The clean `gargantuan_foundation_tests` target was then built with `--parallel 3`, `--cpus 4`, `--memory 10g` and no network. This includes the core dependencies and is a different workload from the focused object measurements.

| Remote observation | Reproducible baseline |
| --- | --- |
| Source dependency reach | `ninja -t deps` for the Foundation object lists 1,040 inputs including source: 237 first-party project paths, 396 vendored paths, 407 system paths. `ninja -t inputs gargantuan_foundation_tests` lists 2,044 target inputs; `ninja -t commands` lists 1,021 reachable commands, 1,000 of them compile commands. These are graph reach, not actions executed by a focused rebuild. |
| CTest selection | `ctest --test-dir /work/MainBuild -N -R ^gargantuan_foundation$` lists exactly one case, `#157: gargantuan_foundation`. The binary exists and the normal test path runs the default selection. |
| Clean target from empty build volume | 1,021 Ninja actions; 860.424 seconds wall; 2,025,288 KiB peak child RSS; 2,297,835,520 bytes container memory peak; exit 0. The separate clean configure took 25.219 seconds and is excluded from this build timing. |
| Cold object and link, sample 1 | 79.420 seconds wall; 2,025,256 KiB peak child RSS; 2,021,249,024 bytes container memory peak; exit 0. |
| Touched source and link, sample 1 | 77.541 seconds wall; 2,024,948 KiB peak child RSS; 2,021,433,344 bytes container memory peak; exit 0. Source bytes and assertions unchanged. |
| Cold object and link, sample 2 | 80.093 seconds wall; 2,025,368 KiB peak child RSS; 2,297,675,776 bytes container memory peak; exit 0. |
| Touched source and link, sample 2 | 77.754 seconds wall; 2,025,972 KiB peak child RSS; 2,021,642,240 bytes container memory peak; exit 0. Source bytes and assertions unchanged. |
| Default CTest, three runs | Wall 1.543, 1.527, 1.528 seconds; all 1/1 passed. CTest reported 1.41 seconds test execution on each run. |
| Default CTest after clean target | Wall 1.541 seconds; 1/1 passed; 69,580 KiB peak child RSS. CTest reported 1.41 seconds total. |

The wrapper records monotonic wall time around each command, `resource.getrusage(RUSAGE_CHILDREN).ru_maxrss` as peak child RSS in KiB, and cgroup `memory.peak` in bytes. The cgroup figure covers the container, including file cache, and is not interchangeable with child RSS; the second cold sample's higher cgroup peak did not recur in child RSS. Logs and JSON records are task-owned remote artifacts at `C:\Sandbox\Codex\Artifacts\OversizedFoundationBaseline\{SyncBuild,CleanConfigure,CleanTarget,CleanTest,Cold1,Touch1,Cold2,Touch2,Test1,Test2,Test3}.*`; dependency and selection logs are there as `FixtureDepsAfter.txt`, `TargetInputsAfter.txt`, `TargetCommandsAfter.txt`, and `TestInventoryAfter.txt`. The source compile emitted one pre-existing deprecated `u8path` warning at line 5507 but exited successfully. No local compilation occurred.

## Proposed next slice and acceptance

After independent review, move only the four Terrain Workspace tests and their terrain-specific friend-access calls into one internal fixture translation unit linked into the existing `gargantuan_foundation_tests` executable. Keep `Check`/`CheckThrows` accounting shared with `main`; avoid copying the friend type into two translation units. Leave all default calls and their order, the failure count/message behavior, `--play-step-failure`, CTest name/labels/timeout, and production APIs untouched. If a terrain-only selector is added, it must not change default selection.

Measure a matched source edit in that fixture before/after, from the same warm remote build state, plus clean target build, dependency count, peak RSS, and full/default and selected test times. Accept an isolation benefit only if the original Foundation translation unit does not rebuild on fixture-only edits and test/assertion parity holds; a claimed total clean-build improvement requires measured evidence. Revert the bounded fixture PR on parity, lifetime, build-reach or timing regressions that outweigh isolation. The merged [#44 source-visual roadmap](../FutureArchitecture/Performance/SourceVisualHierarchyRoadmap.md#0-capture-behavior-before-factoring) governs terrain Step characterization before any source extraction; this fixture proposal changes no Terrain production owner.
