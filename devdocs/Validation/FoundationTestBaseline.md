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

Pending normal worker lease. At 2026-12-28 12:52 UTC, the worker ledger reported `worker-heavy` generation 2673 held and actively renewed by an unrelated build campaign; its task container was running. No build or benchmark from this campaign was started, and no local compilation is permitted. The reproducible measurement record will pin the toolchain image, source and build volume paths, CMake options, worker load, compiler jobs, command, wall time, process peak RSS, dependency inputs and test duration. A held lease is a measurement blocker, not evidence of a compile result. The documented stage remains incomplete until those measurements are recorded.

## Proposed next slice and acceptance

After independent review, move only the four Terrain Workspace tests and their terrain-specific friend-access calls into one internal fixture translation unit linked into the existing `gargantuan_foundation_tests` executable. Keep `Check`/`CheckThrows` accounting shared with `main`; avoid copying the friend type into two translation units. Leave all default calls and their order, the failure count/message behavior, `--play-step-failure`, CTest name/labels/timeout, and production APIs untouched. If a terrain-only selector is added, it must not change default selection.

Measure a matched source edit in that fixture before/after, from the same warm remote build state, plus clean target build, dependency count, peak RSS, and full/default and selected test times. Accept an isolation benefit only if the original Foundation translation unit does not rebuild on fixture-only edits and test/assertion parity holds; a claimed total clean-build improvement requires measured evidence. Revert the bounded fixture PR on parity, lifetime, build-reach or timing regressions that outweigh isolation. The merged [#44 source-visual roadmap](../FutureArchitecture/Performance/SourceVisualHierarchyRoadmap.md#0-capture-behavior-before-factoring) governs terrain Step characterization before any source extraction; this fixture proposal changes no Terrain production owner.
