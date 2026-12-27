---
status: validation
owner: engine
date: 2026-12-27
source_base: 2bd2452882d0059017bfcfd93c502656637e3703
---

# Engine edge-case stabilization on current main

The independent 400-case plan and its original failing evidence remain on
`test/engine-edge-cases` at `2e0854b7d202a7901fb996c8443fe51cc2f39567`.
The plan SHA-256 is `DC3E3E13680904F5F46B0C64D724DA314CEDBB417C2720DB1B5BE6C302DC8727`.
That branch's `tests/edge400/Findings.md` records the baseline reductions,
contract references, and original 395/5/0 baseline and 396/4/0 integrated-main
full-suite results. No frozen expectation or original artifact was edited here.

## Change and per-case evidence

| ID | Baseline mismatch at `2adc8b5af` | Mechanism and correction | Fixed result | Contract and regression |
| --- | --- | --- | --- | --- |
| 034 | String `"0"` read back as a number; only two typed notifications. | `lua_isnumber` accepted a numeric-looking string. [Attribute conversion](../../src/classes/InstanceLuau.cpp) now checks the actual Luau number type. | Three typed notifications; stored `"0"` remains a string. Full case and three targeted repeats pass. | [Attribute contract](../../docs/src/content/docs/developing/instance-attributes.mdx); [Luau regression](../../tests/FoundationTests.cpp). |
| 127 | Sphere cast from inside one blocker raised `Shape cast failed or candidate bound reached`. | Box3D returns a fraction-zero initial overlap without a hit normal. [Adapter](../../src/physics/Box3DAdvancedQueries.inl) now skips that candidate using Box3D's skip return, leaving later hits eligible. | Initial-only cast misses; cast with a later body returns it at distance 6.505. Full case and three targeted repeats pass. | [Query contract](../CurrentArchitecture/PhysicsQueryFoundation1.md); [query regressions](../../tests/PhysicsBackendTests.cpp). |
| 152 | Floor contact limited position but returned inward velocity `-8` (reduction `-1`). | Box3D `b3ClipVector` ignores planes with zero positional push. [Mover adapter](../../src/physics/Box3DPhysicsBackend.cpp) marks collected final contact planes active for velocity clipping after position correction. | Floor height 0.995, normal Y 1, returned inward velocity 0. Full case and three targeted repeats pass. | [Physics backend](../CurrentArchitecture/PhysicsBackend.md); [mover regressions](../../tests/PhysicsBackendTests.cpp). |
| 153 | Oblique wall slide limited X travel but returned inward X velocity `3` (reduction `2`). | Same zero-push contact-plane behavior as 152. The final contact planes clip inward velocity while retaining tangent motion. | Tangential Z travel 1.5 and inward X velocity 0. Full case and three targeted repeats pass. | [Physics backend](../CurrentArchitecture/PhysicsBackend.md); [mover regressions](../../tests/PhysicsBackendTests.cpp). |

## Remote validation

The isolated local branch `fix/engine-edge-cases-034-127-152-153` began at
`origin/main` `2bd2452882d0059017bfcfd93c502656637e3703`. The prior
integrated-main revision `2adc8b5af` differs from that base only in four
documentation files (`git diff --name-status 2adc8b5af..2bd245288`).
The remote build cloned the already-built `2adc8b5af` source and cache into
task-owned volume `codex-edgefix-main-clang19-v1` and applied the exact five-file
production/test patch from this worktree. Thus compiled production and native
test files match this worktree; the four later documentation files were not
needed for the native build. The frozen edge suite was overlaid only in the
remote build source. The prior volume and its binaries were not changed.

- Worker: `dockerbox`, Ubuntu 24.04 container, Clang 19.1.1, Release, five CPU
  limit, 11 GiB memory limit, four Ninja build jobs, normal worker lease.
- Remote source and build: `/work/MainSrc` and `/work/MainBuild` in
  `codex-edgefix-main-clang19-v1`.
- Focused native CTest: `gargantuan_foundation` and
  `gargantuan_physics_backend`, 2 pass, 0 fail.
- Frozen IDs 034, 127, 152, 153: three independent runs each,
  12 pass, 0 fail, 0 blocked. `Results.tsv` SHA-256
  `5B9E21EDEB3E730F86904C0038A9FE098402E098137C3EF4D2C9A5E8E09DC9AB`.
- Complete corrected suite: 400 pass, 0 fail, 0 blocked.
  `Results.tsv` SHA-256
  `0A2778D22B5EEA12D5052356B03CF58C669813F712A579649076AED23F0B5EDD`.
- Edge test binary SHA-256:
  `fe89e1f7c21b081e46035650efa94a894c6af26bad3a1caedb0a76041cbb37c4`.

Logs, per-case raw outputs, run manifests, and result tables are under
`C:\Sandbox\Codex\Artifacts\EdgeFixes-Main\TargetEdge01`,
`C:\Sandbox\Codex\Artifacts\EdgeFixes-Main\Full400`, and the adjacent
`TargetNative.log`, `IncrementalConfigure.log`, and `IncrementalBuild.log`
on dockerbox. Generated outputs are not in the commit.

## Limits

This validates the ordinary Linux Clang 19 headless build and the selected
functional suite. It does not qualify Windows compilation, GPU behavior,
physical networking, or long-run performance. No local compilation was run.
