---
status: partial-validation
owner: population-runtime
reviewed_on: 2026-12-04
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `f92a0744e07d1251103580145a95d267e76ee3e0509717f62ee376aa8c539c55`.


# AI Foundation 1 qualification ledger

## Resumed execution — 2026-12-04 client date

The [resumed qualification](AI1ResumeSummary.md) and
[runtime execution report](AI1RuntimeResume.md) close the previously unexecuted
headless Engine/Server-Luau, disk-authored save/reopen, lifecycle and matched
Character-baseline gates in their stated scope. The Studio supervisor separately
proved real authored Folder accessibility; virtual record UI remains unqualified.
The historical source-specific native evidence and limitations below are retained
without replacing them with results from a different executable or host.

## Verdict and source

The standalone native population and logical-zone mechanisms pass the focused
Windows tests and MSVC AddressSanitizer control below. Foundation 1 as a complete
Engine/creator product is **not yet qualified**. Actual EngineStep, embedded
Luau behavior, authored project reopen, physical Character baselines, Studio,
and networking controls require execution; syntax checking does not establish
those facts. No supported population capacity is declared here.

The isolated branch is `foundation/AI1-Population-20261204`, based on pinned
Engine `6aa752a14` from `promotion/gameplay-stabilization-final-20261130`.
The native receipt (original private evidence retained outside this public source snapshot) pins tested working-tree
source hashes, compiler flags, counts, and selected measurements. Subsequent
commits do not retroactively qualify changed bytes. Moving Regional Execution,
Rendering, and Studio worktrees were not modified or imported for these tests.

## Native correctness and integrated convergence

Executed on Windows 11 Pro 10.0.26300, AMD Ryzen 9 7950X3D (16 cores / 32 logical
processors), approximately 30.9 GiB visible memory. Compiler: MSVC
19.50.35728 x64, Visual Studio 2026 Community. This is a shared interactive host,
not an isolated performance machine.

| Control | Flags / result | Scope |
| --- | --- | --- |
| Native Release | `/std:c++latest /EHsc /W4 /O2`, exit 0, **35,242 checks / zero failures** | Production PopulationRuntime.cpp and GameplayZones.cpp, standalone native test executable. |
| Native ASan | `/std:c++latest /EHsc /W4 /Od /Zi /fsanitize=address`, exit 0, **35,242 checks / zero failures** | Same native mechanisms; no sanitizer report. MSVC ASan is not UBSan or a Linux CI run. |
| Resettable native measurement matrix | Optimized executable, 15 configurations, exit 0 | 100 / 1,000 / 10,000 / 50,000 / 100,000 records crossed with 0 / 10 / 100 active logical activities, no Characters or Engine execution. |

Tests exercise:

- durable identity versus scope/slot/generation runtime handles, reuse rejection,
  optimistic mutation, invalid geometry, Character association and fidelity;
- bounded sparse game data, per-record and aggregate admission, returned capacity;
- absolute simulation due times, pause/resume, variable deltas, rejected invalid
  and excessive deltas, explicit retry attempts, and single completion;
- nonreplaceable event rejection, replaceable event coalescing, stale targeted
  cancellation, bounded outstanding deliveries, and recycled-owner rejection;
- four-partition fairness and ordinary progress during urgent backlog, finite
  overload recovery to the exact admitted ActivityId set;
- bounded query results and scan work, exact filter-bound cursors, mutation
  invalidation, and dormant records without a full-population service scan;
- 2,048 unique create/remove churn operations while preserving twelve surviving
  identity lookups; an empty identity table requires one probe after churn;
- overlapping boxes/spheres, inclusive boundaries, logical point membership
  without Characters, zone edit/remove/reuse resync, invalid input, and the
  64-zone bound including bit 63;
- shutdown admission closure, bounded retirement, and a dead-slot prefix that
  cannot be mistaken for completed cleanup from a zero return count.

The integrated scenario combines 32 identities, four simulation partitions,
overlapping zones, all four fidelity levels, 24 initial scheduled activities,
logical travel, explicit removal/cancellation, pause/resume, service limited to
four deliveries per turn, partition transfer and stale old-owner completion,
and recurring bounded shutdown. It converges to exactly 22 committed arrival
ActivityIds, 44 zone exits, 31 surviving records before shutdown, and zero live
records/activities after retirement. Eight initially unscheduled individuals
remain present throughout. Causal identities are checked, not only totals.
This scenario runs native game-policy-like operations; the separate authored
Luau fixture still requires an actual Engine execution.

## Storage and service measurements

Each row creates a fresh runtime with a deterministic identity range, four
partitions, a record-capacity reservation equal to the population, and an
activity-capacity reservation of `max(64, Active * 8)`. Game-specific byte
payloads are empty. External benchmark handle/sample vectors are reserved before
the runtime allocation baseline. Each scenario then measures sequential and
durable/random lookup, up to 1,000 mutations/transfers/schedule-cancellations,
bounded paging, zone operations, 300 population service turns, removal, and
bounded retirement.

Service advances simulation by 1/60 second per turn. Active activities retry
at actual service time + 0.1 seconds; this deliberately does not replay missed
10-Hz ticks. Service admits at most 128 deliveries, 1,024 selection visits,
and a cooperative 1-ms elapsed allowance per turn (delivery limit is lowered
where the configured activity capacity requires it). Returned events are
explicitly retried. Quantiles sort 300 samples and use
`floor(Fraction * (Count - 1))`; values below a microsecond are coarse timings,
not precise timing guarantees.

Selected final-pass results, all with zero physical Characters:

| Records | Active | Runtime requested C++ bytes | Creation ms | Turn p50 / p95 / p99 / max, microseconds |
| ---: | ---: | ---: | ---: | --- |
| 100 | 0 | 28,077 | 0.012 | 0.2 / 0.3 / 0.4 / 3.0 |
| 1,000 | 0 | 211,485 | 0.109 | 0.2 / 0.4 / 0.5 / 9.5 |
| 10,000 | 0 | 2,352,804 | 1.235 | 0.2 / 0.3 / 0.3 / 1.1 |
| 50,000 | 0 | 10,952,100 | 8.886 | 0.2 / 0.3 / 0.3 / 6.5 |
| 100,000 | 0 | 21,897,828 | 20.194 | 0.2 / 0.3 / 0.3 / 10.6 |
| 100,000 | 10 | 21,899,172 | 16.416 | 0.2 / 0.7 / 0.8 / 11.0 |
| 100,000 | 100 | 21,959,652 | 19.191 | 0.2 / 5.2 / 5.9 / 14.4 |

The 100-active cases across all population sizes retain 100 pending activities
and serve 4,600 attempts over 300 turns. The zero-active cases have zero pending
activities and exactly 1,200 selection visits: four partition checks per turn,
independent of dormant record count. This establishes the tested mechanism's
absence of a routine per-individual dormant scan; it does not include Luau,
physics, animation, or any complete AI policy.

Native creation used ten C++ allocations in each scenario, rather than one
mandatory heap allocation per individual. Acquire currently reserves a returned
batch vector, causing 300 allocations across 300 turns even for zero active
records. Reusable result storage could reduce that fixed overhead later.
The 100,000-record / zero-active runtime requested approximately 20.88 MiB in
tracked C++ allocations. Its primary-array capacity counter reports 21,897,056
bytes; that counter intentionally excludes some object and allocator overhead
and optional sparse game-data containers.

`GetProcessMemoryInfo` reports process-private commit separately: the same
zero-active case measured 25,325,568 populated bytes, versus 2,994,176 before
construction. Process-private values include the executable/CRT, allocator
retention and instrumentation, and are not interchangeable with record bytes.
Every matrix row returned tracked requested C++ allocation bytes to its exact
pre-runtime baseline after destruction. OS private commit need not return
exactly to baseline because the allocator may retain pages.

Zone cost is independent of service cost: 100,000 point-membership queries
against 64 zones took 13.725 ms total in the zero-active scenario; 1,000 calls
materializing bounded zone IDs are measured separately in the raw dataset.
This deliberately scans all 64 configured zones per changed point. Repeating
the entire population's membership queries each frame would incur that cost;
the API does not require such polling. Zone edits require a revision resync.

Creation, full iteration, 100,000 membership queries, and complete retirement
are total workload timings, not individually frame-budgeted turns. The service
allowance is cooperative between native operations, with no hard real-time or
allocation-failure recovery guarantee. Native identity deletion may process an
affected finite collision cluster, which remains part of its measured cost.

## Reproduction

From the isolated worktree with an existing Visual Studio x64 toolchain:

```powershell
./tools/population/VerifyNative.ps1 -RunBenchmark
./tools/population/VerifyNative.ps1 -Sanitizer
```

The script compiles only the three-source focused targets and writes task-owned
outputs beneath `.validation/population-native/{release,asan}`. It makes no
machine-wide installation or configuration changes. Process-local Windows error
dialog suppression is inherited by child tools and restored afterward, so an
unexpected native fault reports through logs/exit status without a focus-stealing
system dialog. It is not a substitute for
the registered Engine CMake/CTest targets or production CI. The final short
standalone benchmark pass is `.validation/population-native/benchmark-final.jsonl`;
its SHA-256 and selected values are retained in the native receipt. The final
pass ran without another task-owned compiler concurrently.

## Exact-source syntax controls

The isolated worktree recovered local shared, detached vendor checkouts at the
base commit's exact gitlinks: Luau `3fc82b1071ab387531175869afc4fb528464afa4`,
GLM `8d1fd52e5ab5590e2c81768ace50c72bae28f2ed`, JSON
`2e23687092840a66876b4bea48060bd79595ea4b`, magic_enum
`61173726dbdfb0ea2ce87f0c474e89dea2690a5a`, SDL
`f87239e71e42da91ca317a12eefb82cfbf3393eb`, and Box3D
`8441b4a06d6d09dcfb0b0f704df4d847d1437b92`.
Original vendor checkouts and active campaign worktrees were not changed.

Pinned Lute 1.0.0 generated the native definitions. Installed clang-format
18.1.8 cannot read the repository's clang-format-21 `BinPackParameters:
OnePerLine` value. A task-local executable shim invoked the genuine formatter
with a task-local copy of that style changed to the supported `false` value.
The tracked generator and formatting policy were not altered; task-generated
formatting-only changes to tracked Animator files were restored to the base.
This is a formatting compatibility workaround for syntax controls, not full
standard-toolchain generation qualification.

MSVC `/Zs` with those exact dependencies and generated headers passes the new
population binding and ScriptEngine translation unit. The Engine and Engine-test
translation units were also checked with an explicit `AI1_SOURCE_ROOT` path;
their execution remains unqualified. Existing header warnings are not treated
as new population runtime failures. Syntax checking caught and corrected the
binding's ambiguous MutationResult, Update, and Diagnostics names before this
receipt. Linking and runtime behavior require the complete build.

## Remaining gates

The configured Windows build worker `qualification worker` (worker LAN endpoint:22) timed out
during admission checks. No worker lease was acquired or sustained local Engine
build substituted. There was no complete Engine link, CTest, Linux UBSan/ASan,
physical Character count matrix, or actual EngineStep percentile run.

The authored `PopulationSimulation` fixture, embedded Luau policy error/yield/
allowance tests, pause and standalone lifecycle controls, project persistence
round trip, and hidden client-state control must be executed through their
real Engine paths. Native protocols and syntax tests do not qualify Studio UI;
Studio Foundation 13 requires the explicit bounded inspection/authoring handoff.
Full durable population checkpoints and their crash/migration guarantees remain
later scope. Keep those gates unchecked on both roadmaps.

## Exporting original AI1 report evidence

`tools/population/PackageReports.py` requires original private evidence as explicit external input. Public documentation derivatives and the current reconstructed Git HEAD must not be substituted for original native receipts or qualification sources. **Not configured:** no real evidence root or approved input manifest is distributed here.

```text
python tools/population/PackageReports.py --evidence-root C:/Qualification/OriginalAI1 --input-manifest C:/Qualification/Bindings/ai1-original-inputs.json --input-manifest-sha256 SHA256_OF_EXACT_INPUT_MANIFEST --output C:/Qualification/Exports/AI1Reports.zip
```

The closed `AI1OriginalReportInputs1` JSON has `Schema`, the original 40-hex `SourceCommit`, and `Files`. `Files` maps each original relative path to exactly `{ "Bytes": null, "Sha256": null }` until its actual original size/digest is supplied. Include these 13 original document/native-receipt paths and four raw inputs. Optional actual runtime reports must be explicitly declared below `.validation/population-runtime/reports/`; other role paths are refused. Null values deliberately refuse execution. Preserve the original directory layout under the external evidence root, use a new ZIP outside it, and retain the exact original manifest digest. The text-only/secret/no-reparse/hash checks remain mandatory; packaging does not rerun or upgrade qualification.

```json
{
  "Schema": "AI1OriginalReportInputs1",
  "SourceCommit": null,
  "Files": {
    "devdocs/CurrentArchitecture/AI1CapabilityReconciliation.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/CurrentArchitecture/AI1PopulationFoundation.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/CurrentArchitecture/AI1LuauAPI.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/CurrentArchitecture/AI1StudioAndPersistenceContract.md": {
      "Bytes": null,
      "Sha256": null
    },
    "docs/adr/AI1-population-storage-and-service.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/FutureArchitecture/AI1ComparativeAssessment.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/Validation/AI1PopulationQualification.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/Validation/AI1StorageComparison.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/Validation/AI1IndependentReview.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/Validation/AI1RuntimeResume.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/Validation/AI1ResumeIndependentReview.md": {
      "Bytes": null,
      "Sha256": null
    },
    "devdocs/Validation/AI1ResumeSummary.md": {
      "Bytes": null,
      "Sha256": null
    },
    "tests/AI1NativeReceipt.json": {
      "Bytes": null,
      "Sha256": null
    },
    ".validation/population-native/benchmark-final.jsonl": {
      "Bytes": null,
      "Sha256": null
    },
    ".validation/population-native/storage-luau.tsv": {
      "Bytes": null,
      "Sha256": null
    },
    ".validation/population-native/release/PopulationFoundationTests-result.log": {
      "Bytes": null,
      "Sha256": null
    },
    ".validation/population-native/asan/PopulationFoundationTests-result.log": {
      "Bytes": null,
      "Sha256": null
    }
  }
}
```
