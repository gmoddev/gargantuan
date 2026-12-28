---
status: validation
owner: engine-tests
date: 2026-12-28
source_base: b1b1d1224f72bd91add0ec2cf82e621be4fc2fdb
---

# Foundation Terrain Workspace fixture extraction

This is the matched AFTER comparison for the [Foundation test baseline](FoundationTestBaseline.md) and the four Terrain Workspace tests in [`FoundationTests.cpp`](../../tests/FoundationTests.cpp). The candidate moves those four test bodies to [`FoundationTerrainWorkspaceTests.cpp`](../../tests/FoundationTerrainWorkspaceTests.cpp) in the **same** `gargantuan_foundation_tests` executable. One test-owned [`FoundationTestShared.hpp`](../../tests/FoundationTestShared.hpp) declares the single `WorldRootTestAccess` friend type and the shared assertion sink. The original translation unit retains the three body/joint friend methods; the fixture owns the three Terrain-specific friend methods. `main` retains its byte-identical body and default call order. No production code, selector, deadline, assertion, CTest label or timeout changed.

## Frozen parity and behavior

The outside-repository `TerrainFixtureParity.py` checker used its frozen `TerrainFixtureParityBaseline.json`, pinned to Foundation blob `779ca2c26b7c0223ec6a3555d5378c3cb4ab8d83`, against the isolated candidate. It matched all four function-body hashes, the 27 C++ `Check`, seven `CheckThrows`, and 41 textual Luau `assert` sites, assertion helper bodies, one failure-counter and friend-type definition, `main` body/order, and CTest labels/300-second timeout. These are static checks, not a substitute for execution.

The candidate built and linked remotely. In the matched warm configuration, `ctest -N -R ^gargantuan_foundation$` still listed exactly test #157. Three default CTest runs passed 1/1 with wrapper wall times 1.548, 1.530 and 1.548 s, versus 1.543, 1.527 and 1.528 s in the baseline. The separate `--play-step-failure` path passed with its original `[Editor:PlaySession] Native step failure and explicit retirement passed` line (0.019 s versus 0.018 s before). After restoring temporary probes, default CTest again passed and a subsequent target build reported `ninja: no work to do.` The separately configured clean builds both list the same selected case as #188; the index difference from the warm builds reflects configuration, not a changed test selector.

Two temporary **remote-only** probes inserted the same forced failures as the BEFORE control immediately inside `TestTerrainWorkspaceOwnership`. `Check(false, "[Foundation:Parity] sentinel")` and `CheckThrows<std::runtime_error>([] {}, "[Foundation:Parity] throws sentinel")` each built and ran separately. Each returned exit 1, printed exactly one intended `FAIL:` line, printed no other `FAIL:` line and omitted the success line. The fixture source was restored byte-for-byte afterward. Neither probe is committed.

The full probe logs also contain live transaction and EditorHost timing values, so their bytes differ between runs. The specified failure status, intended line count and absence of any other failure or success line match the BEFORE control.

## Matched rebuild and dependency reach

The worker used the same `codex-gargantuan-3l-toolchain:clang19-cmake331` image, Release/Ninja/Clang 19 configuration, `/work/MainSrc` and `/work/MainBuild` layout, `--network none`, two CPU/four GiB focused container limits and `--parallel 1` as the BEFORE control. At admission it had 24 logical CPUs, 17.5 GiB free memory, and only idle persistent containers. Normal worker-heavy lease generation 2680 was acquired, renewed and released; no competing build container ran during the samples. The source came from a new isolated volume copied from the exact-main warm control. Its four changed file hashes matched the local candidate at the time of the paired measurements (SHA-256, LF-normalized source):

| Measured file | SHA-256 |
| --- | --- |
| `tests/FoundationTests.cpp` | `2f3b984ca2134c0efdd0e57dfb23a1980f42fe53f0c522c68d5141aca5cc61ab` |
| `tests/FoundationTerrainWorkspaceTests.cpp` | `e11858bade0a826c7d470292fef9779caa6731949c301cca0beb36dd192b57d9` |
| `tests/FoundationTestShared.hpp` | `c474bff772efbcadce43130d1d959fae1598bc57ccecc994c08952aa994abf26` |
| `tests/cmake/registration/FoundationAndPopulation.cmake` | `a54f497d55722e85cea8ae13890b3a1f6bb37d9cbfa93e210033607899c9d6e3` |

The clean BEFORE volume and its logs were left intact.

| Fixture-only source edit, object plus link | BEFORE in `FoundationTests.cpp` | AFTER in extracted fixture |
| --- | ---: | ---: |
| Sample 1 wall / peak child RSS | 77.824 s / 2,024,884 KiB | 13.030 s / 751,284 KiB |
| Sample 2 wall / peak child RSS | 80.058 s / 2,025,184 KiB | 12.836 s / 750,700 KiB |

The AFTER logs each show only the new fixture object compile and executable link. The original Foundation object did not rebuild. The two-sample midpoint falls from 78.941 to 12.933 s, about 83.6% less wall time for a fixture-only edit under these conditions. This is an edit-isolation result, **not** a whole-target build speedup.

`ninja -t deps` reports 1,033 raw inputs for the remaining Foundation object (1,040 before) and 923 for the new fixture object. Its records can repeat paths; the unique union across both candidate objects is 935 paths versus 933 unique paths before. `ninja -t inputs gargantuan_foundation_tests` reports 2,046 target inputs (2,044 before), and `ninja -t commands` reports 1,022 reachable commands (1,021 before). These are dependency graph reach counts, not executed actions for a warm edit. The original file shrank from 10,083 to 9,704 lines and 82 to 80 direct includes. The final new fixture has 411 lines/31 direct includes and the shared header 39 lines/two direct includes. Combined source grows 71 lines and 31 direct includes. The extra translation unit and shared linkage are real maintenance costs; the focused edit gain does not make the total program simpler by itself.

## Clean target and limits

The candidate clean build used a separate empty build volume with the same source, compiler, options, `--cpus 4 --memory 10g` and `--parallel 3` as the baseline. Configure took 24.347 s (25.219 s before) and is excluded from the target comparison. The clean target passed with **1,022 Ninja actions, 864.369 s wall, 1,999,608 KiB peak child RSS**, and 2,197,213,184 bytes cgroup memory peak. BEFORE was 1,021 actions, 860.424 s, 2,025,288 KiB peak child RSS, and 2,297,835,520 bytes cgroup memory peak. The extra object adds one reachable action. The 3.945 s / 0.46% wall difference is below the resolution of one clean-build pair; this does **not** establish a total build speedup or a material regression. The lower observed RSS is also one sample, not a guaranteed memory saving. The clean candidate's default CTest passed 1/1 in 1.537 s wrapper wall (1.541 s before), and its `ctest -N` selected the same one case and labels as the clean baseline.

Final source review removed one blank line after the last fixture body. The clean target above used the otherwise identical source before that terminal whitespace correction. The exact final fixture source has SHA-256 `474e307612379041c79230ab49d4be00a07fbb3314c11eac8eb68491c3579590`; the frozen body/order/assertion checker still passes. Under a fresh normal lease (generation 2681, released afterward), a focused remote rebuild of that exact source compiled only the fixture object and linked in 14.970 s, then default CTest passed 1/1 in 1.582 s and `--play-step-failure` passed in 0.021 s. The clean-build comparison remains representative for code and dependency reach, but it is one byte short of exact final-source identity.

All measurements are remote; no local compilation occurred. The retained task artifacts are under `C:\Sandbox\Codex\Artifacts\FoundationTerrainFixtureSplitB1b1\` and its isolated warm/clean Docker volumes. `WarmBuild`, `FixtureEdit1/2`, `SentinelCheck/ThrowsBuild`, `RestoreBuild`, `NoopBuild`, `Test1/2/3`, `PlayStepFailure`, `CleanConfigure`, `CleanTarget`, `CleanTest`, `FinalBuild`, and `FinalTest` each have command/result JSON and captured logs. `ArtifactHashes.json` lists SHA-256 and sizes for 53 retained non-secret artifacts. The BEFORE controls remain at `C:\Sandbox\Codex\Artifacts\FoundationTerrainBeforeB1b1\` and `C:\Sandbox\Codex\Artifacts\OversizedFoundationBaseline\`. The measured benefit applies to this fixture-only edit and this worker/toolchain. Windows CI, sanitizer execution and unrelated Foundation behavior remain PR validation gates. Terrain production Step factoring remains subject to the separate #44 stage-0 trace requirements.
