---
status: implemented
evidence: branch-local
production_commit: 1a461f65d9c6499ebc91f9e16eb7364e920b9392
owner: runtime
source_base: d402e06b034a817c7d552829cb9b68a4f16eb565
---

# Instance implementation split

[Roadmap and dependency audit](../FutureArchitecture/InstanceDecoupling.md) ·
[Current runtime contract](../CurrentArchitecture/FoundationRuntime.md) ·
[Characterization](../../tests/InstanceTests.cpp) ·
[Comparison workload](../../tests/InstanceBenchmark.cpp)

## Findings

- The lifetime unit fell from 1,887 to 124 lines. Its project headers fell from
  130 to 37. The whole production change added 455 lines across the split files
  and shared attribute validator. A single Instance edit rebuilt faster, but
  rebuilding all eleven files took 5.52 times the aggregate object build time.
- The original engine passed the initial characterization. A later guarded test
  exposed a missing signal owner during reentrant retirement. A separate fix keeps
  the firing attribute signal alive. All [61 tests](InstanceDecouplingTests.csv)
  passed in Windows Release and in a Linux build with AddressSanitizer,
  UndefinedBehaviorSanitizer and leak detection.
- Against the original engine, the final paired median fell 90.9% for a long
  recursive name search, 9.4% for reparenting an eight-object tree, 12.3% for
  observed wire writes and 7.6% for a frame of 1,000 Luau CFrame writes with two
  listeners. Clone time was within noise. The early slowdown in changed attributes
  reversed after removing a duplicate encoding. Most of these gains came after the
  mechanical split.
- Headless publication and physics showed mixed results. A full-density
  10,000-part update was 0.9% slower over twelve frames in the final comparison
  and within 0.05% of a tie over 120. The operation benchmarks do not predict a
  frame-wide speedup.

See [source size](#source-size-and-dependencies), [rebuilds](#rebuild-cost),
[behavior](#behavior-gates), [timings](#native-operations),
[allocations](#c-allocation-counts), [runtime consumers](#runtime-consumers) and
[reproduction](#reproduction).

## Scope and setup

The base was `d402e06b0` on `origin/main` when work started. The baseline uses
that engine with only the test, benchmark and registration overlay. The measured
production revision is `1a461f65d`. The original Windows checkout of
`src/classes/Instance.cpp` and its remote copy both hashed to
`0fdb3ac58a0e417b91b69bb43e1dde0dc6e42a9ad0941753972daf5262b263f3` (SHA-256,
CRLF).

The shared tracking ref advanced to `516bcad13` while this branch was in progress.
The five incoming commits were outside this comparison. The only overlapping path
was `KNOWN_ISSUES.md`. Both branches initially inserted an entry below the title.
I moved this branch's entry next to the other runtime issues to separate those
edits. I kept the prepared base fixed and did not merge or rebase.

All generation, compilation, executable checks and timings ran on the leased
dockerbox worker. Release measurements used the Windows x64 host. The worker had a
Ryzen 9 5900X, 24 logical processors and 32 GiB RAM. I checked the actual build
and benchmark processes separately from the worker lease. The unleased Networking
Stage 1 driver was active even when the lease reported free. The guard stopped
comparisons when other controllers appeared. I excluded an incomplete pair in
DirectPairs and discarded an interrupted Color series. Work resumed under a new
lease after checking the quiet interval and actual processes. No benchmark relies
on the lease alone to infer isolation.

The worker used an isolated, verified source archive, pinned vendor revisions and
per-stage file overlays. Under `C:\Sandbox\Codex`, the workspace was
`Workspaces\InstanceD402`, the incremental Ninja tree was
`Builds\InstanceD402\MSVC-Release`, and the transfer cache and scratch space were
in `Cache\InstanceD402`. Commands, stage hashes, logs and JUnit results are in
`Logs\InstanceD402`. Captured executables and DLLs are in
`Artifacts\InstanceD402`. These are worker-local paths.

Lute 1.0.0 and clang-format 21.1.8 generated the classes. The first SSH
environment failed to find the SDK and formatter. The Lute process even returned
zero with a spawn error in its log. The retry used an explicit process path and
regenerated the incomplete header. CMake checked for the expected generated
sources. The build used MSVC 19.51.36260, Windows SDK 10.0.26100.0 and CMake
4.3.1-msvc1. Release flags included `/O2 /Ob2 /DNDEBUG`. Testing and local SQLite
were enabled. GNS, Tracy and work tracing were off. Builds used eight jobs. CTest
ran serially.

## Source size and dependencies

| Implementation file | Base lines | Final lines | Direct includes | Instance methods | Project headers seen by MSVC |
| --- | ---: | ---: | ---: | ---: | ---: |
| `AttributeCandidate.hpp` | – | 21 | 5 | 0 | – |
| `AttributeValidation.cpp` | 66 | 102 | 7 | 0 | 8 |
| `Instance.cpp` | 1887 | 124 | 18 | 7 | 37 |
| `InstanceClone.cpp` | – | 187 | 26 | 2 | 89 |
| `InstanceDynamicState.cpp` | – | 322 | 21 | 10 | 37 |
| `InstanceHierarchy.cpp` | – | 290 | 26 | 6 | 78 |
| `InstanceHierarchy.hpp` | – | 23 | 2 | 0 | – |
| `InstanceHierarchyPolicy.cpp` | – | 117 | 22 | 0 | 109 |
| `InstanceLuau.cpp` | – | 356 | 35 | 10 | 36 |
| `InstanceProperties.cpp` | – | 256 | 23 | 9 | 55 |
| `InstancePublication.cpp` | – | 136 | 20 | 3 | 36 |
| `InstanceQueries.cpp` | – | 200 | 10 | 20 | 25 |
| `InstanceSchema.cpp` | – | 121 | 13 | 4 | 26 |
| `InstanceSchema.hpp` | – | 31 | 5 | 0 | – |
| `InstanceSignals.cpp` | – | 90 | 14 | 4 | 26 |
| `InstanceSignals.hpp` | – | 32 | 7 | 0 | – |
| **Total** | **1953** | **2408** | **254** | **75** | **134 distinct** |

The original `Instance.cpp` shrank by 1,763 lines (93.4%). The other work moved
into ten sibling translation units, three private headers and the attribute
validator. The Instance files alone have 2,285 lines. Including the private
attribute candidate header gives 2,306. Counting the entire existing validator on
both sides brings the comparison to 1,953 versus 2,408 lines, an increase of 455
(23.3%).

Of the added lines, 195 are include directives. The two original units had 59
includes (53 distinct). The new set has 254 (81 distinct). Excluding includes,
blank lines and full-line comments gives 1,726 and 1,882 lines respectively. The
same 75 Instance methods remain. Tests, documentation and CSV data are outside
these production totals.

### Source changes by step

Each row counts all of the affected production files present at that revision,
including headers and the full shared attribute validator. This separates file
moves, helper extractions and later decisions.

| Revision | Milestone | Production files | Instance.cpp | Combined lines |
| --- | --- | ---: | ---: | ---: |
| `d402e06b0` | Starting engine | 2 | 1887 | 1953 |
| `276b59f60` | Queries | 3 | 1710 | 1965 |
| `4de21d91c` | Clone | 4 | 1571 | 1990 |
| `1a06411db` | Luau and schema helpers | 6 | 1176 | 2034 |
| `9f2795d2e` | Dynamic state | 7 | 867 | 2058 |
| `5c963dbd9` | Property mutation | 8 | 624 | 2083 |
| `6e9828abf` | Publication | 9 | 511 | 2106 |
| `884296b47` | Hierarchy, mechanical split complete | 11 | 235 | 2153 |
| `8c4f0119d` | Initial helper extractions | 11 | 235 | 2206 |
| `9b616df4d` | Native schema separated | 12 | 212 | 2253 |
| `1cd9c50d2` | Hierarchy policy separated | 13 | 189 | 2315 |
| `383bffb76` | Snapshot checkpoint | 13 | 189 | 2316 |
| `773f384b1` | Signal registration separated | 15 | 134 | 2338 |
| `12beeb384` | Signal dispatch and identity split | 15 | 124 | 2360 |
| `a0d1b49e6` | Retirement during attribute dispatch | 15 | 124 | 2363 |
| `933705e6d` | Stage validated attributes | 16 | 124 | 2393 |
| `1a461f65d` | Avoid duplicate encoding | 16 | 124 | 2408 |

### Header reach

I traced the original and final translation units with their Release compile flags
plus `/Zs /showIncludes`. The [header matrix](InstanceDecouplingDependencies.csv)
records one entry per distinct project header seen by a translation unit,
including transitive dependencies. Original and OriginalAttributes stand for the
original Instance and the original attribute validator. Other columns use the
final source filename without the extension. Vendor and system headers are
excluded.

The two base files come from the original engine archive. Their digests matched
the base revision with Windows line endings. The archived files needed their
original directories on the include path for relative includes. The first trace
failed on `../runtime/PreparedPropertyCommit.hpp` and I repeated it with that
path. All twelve final source digests matched the worker inputs used for the
build.

- The original Instance unit reached 130 project headers. The lifetime unit
  reaches 37. Queries reach 25 and can compile without the DataModel definition.
  The Luau adapter, schema and signal units also avoid it.
- Player, PlayerGui, ViewportFrame and their generated headers occur only in
  hierarchy policy. Spatial transfer protection occurs there and in property
  admission. Instance serialization and the script source container are confined
  to cloning. Prepared property internals occur only in property admission.
- The two original translation units reached 130 distinct project headers in 137
  inclusions. The twelve final units reach the same headers plus the four
  source-private headers, in 562 inclusions. Of those, 554 are in the eleven
  Instance units. They still share 25 headers including reflection, scripting,
  change journal and mutation gateway. A public Instance header edit still
  rebuilds every one.

### Rebuild cost

I touched the named source on the worker and built the ordinary Instance benchmark
through linking, three times per row. Each measurement used the same warm Release
Ninja tree and allowed up to eight jobs. Each original build used one compile job.
The initial baseline and StockFull repeat linked the 17-case benchmark. The final
tree linked the 18-case benchmark. No benchmark source was rebuilt between
touches. The penultimate row touches all eleven Instance translation units. The
final row also touches the shared attribute validator.

Object work sums the start-to-finish durations in the Ninja log for the changed
objects. Jobs overlap, so the sum can exceed wall time. It is neither processor
time nor a clean-build measurement. Through link is wall time from starting the
build command to its return. Both columns show medians. The final column gives the
individual through-link times.

| Edited input | Object work, s | Through link, s | Three wall times, s |
| --- | ---: | ---: | --- |
| `Instance.cpp`, initial baseline | 9.879 | 13.719 | 14.438, 13.719, 13.640 |
| `Instance.cpp`, original repeat | 9.826 | 13.640 | 13.766, 13.547, 13.640 |
| Split `Instance.cpp` | 3.445 | 7.282 | 7.421, 7.282, 7.234 |
| `InstanceQueries.cpp` | 3.141 | 6.984 | 6.984, 7.047, 6.813 |
| `InstanceHierarchy.cpp` | 5.596 | 9.422 | 9.625, 9.422, 9.422 |
| `InstanceHierarchyPolicy.cpp` | 6.541 | 10.375 | 10.734, 10.375, 10.344 |
| `InstanceProperties.cpp` | 3.769 | 7.578 | 7.719, 7.578, 7.562 |
| `InstanceLuau.cpp` | 4.095 | 7.937 | 8.000, 7.937, 7.796 |
| `InstanceClone.cpp` | 5.769 | 9.578 | 9.718, 9.578, 9.578 |
| `InstanceSchema.cpp` | 3.280 | 7.094 | 7.454, 7.094, 7.078 |
| `InstanceDynamicState.cpp` | 3.550 | 7.375 | 7.531, 7.375, 7.343 |
| `InstancePublication.cpp` | 3.593 | 7.485 | 7.531, 7.485, 7.359 |
| `InstanceSignals.cpp` | 3.049 | 6.844 | 7.063, 6.844, 6.844 |
| `AttributeValidation.cpp` | 1.170 | 5.000 | 5.141, 4.953, 5.000 |
| All eleven split units | 54.258 | 12.015 | 12.078, 11.813, 12.015 |
| All twelve affected units | 56.271 | 12.062 | 12.172, 12.062, 12.031 |

A one-file Instance edit took 6.844 to 10.375 seconds through link. That is 24% to
50% less than the original repeat median of 13.640 seconds. Rebuilding all eleven
Instance files took 12.015 seconds on this worker. Their object jobs took 54.258
seconds in total, 5.52 times the original 9.826 seconds. Eight-way parallelism
hides that cost here. On a worker with fewer available cores or a busy full build,
repeated parsing can make the split more expensive.

### Executable sizes

Across the six measured executables the Windows Release image grew by 8 to 9.5
KiB. These are on-disk sizes for AllocStock and MeasureOnce. The same runtime DLL
accompanied each pair. The final native and Luau benchmark executables from the
replay matched the timed images byte for byte after excluding the Windows linker
and debug-directory timestamps. I checked the differing timestamps and hashed the
complete images with those two fields normalized in memory.

| Release executable | Original bytes | Final bytes | Increase |
| --- | ---: | ---: | ---: |
| `gargantuan_instance_allocation_benchmark.exe` | 12,727,296 | 12,735,488 | 8,192 |
| `gargantuan_instance_benchmark.exe` | 12,729,344 | 12,738,048 | 8,704 |
| `gargantuan_runtime6_luau_mutation_benchmark.exe` | 12,754,432 | 12,763,136 | 8,704 |
| `gargantuan_runtime6_physics_listener_probe.exe` | 13,286,912 | 13,295,104 | 8,192 |
| `gargantuan_runtime6_realistic_publication_probe.exe` | 13,732,352 | 13,742,080 | 9,728 |
| `gargantuan_runtime_foundation6_benchmark.exe` | 13,837,824 | 13,846,016 | 8,192 |

## Behavior gates

Across 55 Windows Release selections, 1,560 CTest executions passed. The ledger
contains 61 distinct entries across 53 targets. Counts below include repeats
across checkpoints, experiments and restorations. Each narrower set includes
Instance, foundation, reference persistence and pre-run bootstrap.
`InstanceTests.cpp` uses throwing checks in Release. It pins duplicate names and
traversal order, reentrant moves, journal and revision visibility, scope and tag
adoption, rollback after the ownership charge, reference remapping, denial,
traversal limits, both sides of the attribute commit, deferred cleanup, signal
lifetime, lazy identity publication and clear-by-snapshot. The bootstrap suite
exercises a custom class whose short name collides with a native class.

The source column names the revision for each stage, in order. A `base +` entry
uses the original engine with only the named revision's test overlay. Trials ran
in the private worker tree and were superseded before commit. The input archives
and recorded worker hashes match the retained source steps. The tests at
`f0f19a781` ran with the counter added in `7cba26167`.

| Worker stage | Source | Change | Passed |
| --- | --- | --- | ---: |
| Baseline | `83950b7e5` | Original engine plus tests and measurement code | 27 |
| Queries | `276b59f60` | Child and ancestor queries and bindings | 8 |
| Clone | `4de21d91c` | Semantic clone and eligibility | 11 |
| Luau | `1a06411db` | Userdata dispatch, conversions, schema callbacks | 14 |
| StateQuiet | `9f2795d2e` | Attributes, extensions and custom values | 13 |
| Properties | `5c963dbd9` | Ordinary and prepared admission, reset | 19 |
| Published | `6e9828abf` | Encoding, invalidation and publication | 16 |
| Split | `884296b47` | Parenting and GUI preflight, all file moves complete | 27 |
| Topology | `a188f35f4` | Capture, spatial and adoption checks | 16 |
| Copy | `64195d62f` | Clone validation, terrain budget and remapping | 11 |
| Dynamic | `6e2853d89` | Sparse state and exception rollback helpers | 13 |
| Extracted | `8c4f0119d` | Shared descriptor admission, before optimizations | 27 |
| Lookup, Direct | trial, `1fd91adf8` | Reuse each lookup key, then isolate the direct path | 13 each |
| Coverage | `4143e205b` | Two live parent edges and colliding names in creation records | 17 |
| ScriptCoverage | `230a51bf9` | Last owner release, stale identity and live Luau access | 13 |
| Meta, Schema | `c8d0aa8da`, `9b616df4d` | Share class naming and creation records, then isolate native schema work | 27 each |
| Access, SchemaChosen | trial, `9b616df4d` | Trial lookup relocation and restoration of the schema split | 15 each |
| Keys | `63c24875d` | Length-aware Luau keys and extension selection | 15 |
| Edge | `51f51b8d3` | GUI checks and explicit reentrant ancestry guards | 29 |
| Resolved | `6b1447f44` | Reuse the receiver's descriptor for one Luau write | 27 |
| Attributes | `05b3935c5` | Avoid staging a map for validated no-op writes | 27 |
| Bound | `4d05e779a` | Direct and nested overflow, exact 65,536-node move | 6 |
| Parent | `7da486af9` | Bound the initial allocation and avoid redundant worklist growth and shared ownership | 29 |
| Protection | `fccc8a95b` | Deny same-parent, equal-value and destruction attempts from a client under a replicated service | 7 |
| Retire, Policy | `f60188b01`, `1cd9c50d2` | Separate admission from retirement, then isolate service, GUI and spatial policy | 31 each |
| Wire | `271490951` | Reuse the ordinary descriptor for a decoded value | 27 |
| Notify, RestoredNotify | trial, `271490951` | Trial empty signal map check, then restoration | 27 each |
| Snapshot | `383bffb76` | Reserve initial space for a returned descendant snapshot | 27 |
| StockFull, Final | base + `383bffb76`, `383bffb76` | Original and snapshot checkpoint with expanded tests | 61 each |
| JournalKey, RestoredKey | trial, `383bffb76` | Trial descriptor name for journal and signal lookup, then restoration | 27 each |
| ReadKey, Reuse, Back | trial, trial, `383bffb76` | Shared lookup and key reuse trials, then restoration | 27 each |
| Dispatch | `daef6b5b7` | Retire from a Parent signal, including nested detachment and a later listener in the snapshot | 8 |
| StockReplay | base + `daef6b5b7` | Confirm dispatch behavior on the original engine | 61 |
| Signals | `773f384b1` | Property observation and registration separated from lifetime and validation | 31 |
| Pin | `62902ed77` | Non-creating signal lookup, pinned dispatch and retirement disconnection | 31 |
| IdentityCase | `241e6497c` | Main-only registration, off-domain reads and retired IDs | 8 |
| PublishOnce | `12beeb384` | Separate first publication from reading a registered ID under the same lock | 31 |
| StockChecked, FollowUp | base + `12beeb384`, `12beeb384` | Original and identity checkpoint with the same fixtures | 61 each |
| AllocStock, AllocBranch | base + `7cba26167`, `7cba26167` | Original and identity checkpoint with late tag rollback and externally held attribute signal | 61 each |
| AttributePin | `a0d1b49e6` | Dispatch with the last external handle released inside a listener | 61 |
| AttributeLimits | `25f1bb39f` | Check input denial precedence and exact encoded and aggregate byte bounds | 27 |
| Staging | `933705e6d` | Separate candidate validation and staging from commit and rollback | 27 |
| MeasureOnce | `1a461f65d` | Reuse one checked attribute size per changed value | 61 |
| FinalReplay | `1a461f65d` | Final Release relink and complete selection | 61 |

An early publication build exposed a missing direct include for
`AssertAuthoritativeMutation`. I added the execution-domain header and rebuilt
before running Published. StateQuiet repeats the State tests for the same engine.
Only the repeat contributes to the totals.

The [test ledger](InstanceDecouplingTests.csv) gives the target and CTest entry
for each passing selection. Stock and Final refer to AllocStock and FinalReplay.
The Stage columns give elapsed seconds for passing tests. Blanks mean unselected.
Earlier `Final` in the worker logs identifies the snapshot checkpoint at
`383bffb76`. It predates the signal and identity extractions, additional lifecycle
tests and attribute dispatch fix.

### Attribute retirement

The original and extracted code both passed with an external signal handle held
until the write returned. The first listener retired the receiver. The journal
contained the attribute change, the Destroyed update and the final destruction
record in that order. The second listener still ran on the active snapshot.

A stricter check released the external handle inside the first callback if
dispatch still owned the signal after retirement. Otherwise it kept the backup
handle until dispatch returned, then reported the missing owner. This failed
safely on the original source (GuardStock, focused MSVC AddressSanitizer build)
and on the split (AttributeGuard, Release). Both reported
`attribute dispatch required an external signal owner`. These were deliberate
pre-fix assertion failures, outside the passing ledger. Neither test required
dereferencing a released signal.

The [fix](../../src/classes/InstanceDynamicState.cpp) holds a local copy of the
selected signal across the call to Fire. Retirement still clears the signal map.
The test now releases the last external reference during dispatch and verifies
that the signal expires after the call. The registration, journal, revision and
listener order did not change.

## Instrumentation checks

The [spatial operation overlay](../../tests/PrepareSpatialOrdinaryOperations.py)
now selects the relevant unit by source layout. The script validated the original
and split injection sites with the worker's Release flags and MSVC `/Zs`. Both
layouts produced one ScriptWrite, one ModelWeakLock, two ModelFallbackParentLock
and one MutationModelWeakLock. This checks that the five sites remain
instrumentable. It does not rerun the historical spatial campaign.

### Windows AddressSanitizer

MSVC `/fsanitize=address /Z7` covered the original Instance unit or all eleven
split units and the updated attribute validator plus the test translation units
for Instance, reference persistence, pre-run bootstrap and reactive instances. All
four passed on both versions. No run reported an AddressSanitizer error. The
original suite used the externally held signal fixture. The final suite included
release inside the callback. GuardStock was a separate diagnostic with the
stricter check on the original.

Other engine and vendor objects used the Release build. The mixed link initially
rejected incompatible STL annotations. The rerun disabled vector, string and
optional annotations for the sanitized objects. The first reactive run lacked
runtime data. I staged the matching runtime files including DefaultActionMap next
to the test executables and reran the selection. The linker reported LNK4098 for a
static CRT dependency alongside the dynamic runtime. These runs do not give full
Windows instrumented coverage.

### Linux AddressSanitizer and UndefinedBehaviorSanitizer

The second toolchain used an isolated Ubuntu 24.04 x86-64 container on the same
worker, with networking disabled, six CPU equivalents, 11 GiB memory and four
Ninja jobs. It used the same generated files, vendor sources and SQLite inputs,
and verified the 22 edited source, test and registration files by SHA-256. The
cached image ID was
`sha256:4eeae307153445eff9e085c872580bc65ee05b43d80c9561ddd3e9a20d269f2d`.

CMake 3.31.10 and Clang 19.1.1 used the GCC 14 standard library and RelWithDebInfo
with `-O2 -gline-tables-only -DNDEBUG`. AddressSanitizer and
UndefinedBehaviorSanitizer were enabled in C, C++ and link flags. I checked the
compilation database for all eleven Instance units and the attribute validator.
CTest ran serially with SDL's dummy video driver, leak detection and
stop-on-first-error in each process. GNS was off. These were correctness checks. I
did not use the sanitized binaries for performance comparisons.

With optional renderer benchmarks disabled, all 56 selected entries registered in
this configuration passed in 47.84 seconds. I then enabled those targets for the
headless publication and physics probes and repeated the full selection. All 61
passed in 43.89 seconds with no sanitizer diagnostic. The ledger records the first
run under LinuxInitialSeconds, with five blanks for the optional entries, and the
complete run under LinuxAsanUbsan and LinuxSeconds.

## Comparing builds

- `Baseline` is the original engine with the first tests and benchmark. `Split`
  ends the mechanical moves at `884296b47`. `Extracted` ends the first four helper
  changes at `8c4f0119d`, before the lookup or attribute optimizations.
- Each native case does fixed work across builds. Each process does one warmup per
  case, then five timed samples with a steady clock. The operation counts are in
  the [paired results](InstanceDecouplingPairs.csv). The CSV covers 57 series and
  852 pairs. Adjacent rows give A and B for one case. Each pair column refers to
  the same comparison for both rows. Every process checks its results, including
  pointer identity, callback counts, journal deltas and owner counts. Fixture
  setup stays outside the timed loops. AdoptDestroy8 constructs a fresh group per
  operation, and Clone8 creates a fresh copy. NativeName includes a readback.
  ObservedWireName includes a listener. Each changed write is a real setter call.
- The query tree has 98 descendants. The direct targets come first. The long name
  and the Part are last. MissingName is a short absent key. Attribute cases start
  with 16 keys, and hierarchy cases use one root with seven direct children. The
  separate Luau workload writes 1,000 CFrames per frame, with two listeners and 12
  frames. Both listener counts, all 1,000 journal entries per frame and zero
  denials are checked.
- Each pair launched fresh processes in the same working directory. Even pairs ran
  A then B, odd pairs B then A. Each CSV row contains one median per process in
  ns/op or ms/frame. Absolute figures below are medians across processes from the
  final comparison. Deltas are medians of `100 × (B / A − 1)` within pairs.
  Quartiles use linear interpolation. A negative delta means less time. A single
  process after each edit helped identify the cases to repeat.

### Native operations

The main comparison uses 24 pairs of AllocStock and MeasureOnce. AllocStock is the
original engine with the expanded tests and 18-case benchmark from `7cba26167`.
MeasureOnce is the final change at `1a461f65d`. The time measurements use the
ordinary Release executable. The separate allocation target is described below.

Split and Extracted use 12 and 10 pairs against Baseline. Before staging compares
the signal fix at `a0d1b49e6` with AllocStock in 24 pairs. The first two
checkpoints predate the observed attribute benchmark. Only the final comparison
supplies the absolute times, middle 50% and faster count.

| Operation | Original ns/op | Split Δ | Extracted Δ | Before staging Δ | Final ns/op | Final Δ | Middle 50% | Faster / 24 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| DirectName | 8.43 | +3.3% | +4.2% | -2.3% | 8.21 | -2.5% | -2.8% to -1.5% | 22 |
| DirectClass | 101.22 | 0.0% | +0.1% | -7.2% | 95.44 | -6.1% | -6.4% to -4.8% | 24 |
| RecursiveName | 3,262.86 | +0.1% | +0.4% | -91.3% | 299.36 | -90.9% | -91.0% to -90.6% | 24 |
| MissingName | 618.37 | +1.8% | -1.9% | -60.9% | 256.48 | -58.7% | -58.8% to -57.4% | 24 |
| ExactClass | 8,414.58 | -0.3% | -0.4% | -48.0% | 4,335.03 | -48.4% | -48.7% to -48.2% | 24 |
| InheritedClass | 9,639.43 | +0.1% | -0.4% | -48.2% | 4,953.93 | -48.6% | -48.7% to -48.5% | 24 |
| AncestorMiss | 857.34 | +0.4% | +0.2% | -42.3% | 496.91 | -42.0% | -42.1% to -41.7% | 24 |
| Descendants | 1,374.46 | +2.4% | -1.4% | -16.3% | 1,144.84 | -16.6% | -18.1% to -14.9% | 24 |
| PublishedId | 10.17 | +2.0% | 0.0% | -14.6% | 8.68 | -14.6% | -14.7% to -14.5% | 24 |
| NativeName | 422.01 | +2.3% | -0.2% | -0.5% | 414.88 | -1.8% | -2.7% to -1.2% | 23 |
| ObservedWireName | 847.39 | -1.3% | -3.3% | -11.7% | 742.52 | -12.3% | -12.7% to -12.0% | 24 |
| EqualAttribute16 | 1,471.44 | +1.0% | -0.3% | -40.5% | 874.48 | -40.4% | -40.9% to -39.9% | 24 |
| MissingAttribute16 | 654.25 | -0.2% | -0.2% | -89.6% | 73.49 | -88.7% | -88.9% to -88.5% | 24 |
| ChangeAttribute16 | 14,394.15 | +0.1% | -1.2% | +1.5% | 13,826.35 | -3.9% | -4.9% to -3.0% | 22 |
| Reparent8 | 1,874.10 | +2.7% | +1.1% | -10.5% | 1,702.03 | -9.4% | -10.5% to -8.8% | 24 |
| AdoptDestroy8 | 25,676.80 | +0.9% | -1.5% | -5.0% | 24,355.60 | -5.3% | -6.1% to -4.6% | 24 |
| Clone8 | 117,040.00 | +0.5% | +0.6% | +0.1% | 116,447.00 | -0.3% | -0.8% to +0.2% | 16 |
| ObservedAttribute16 | 14,458.45 | — | — | +1.8% | 13,878.30 | -4.1% | -5.3% to -3.4% | 22 |

Every median in the main 24-pair comparison was lower. Clone8 was within repeat
variability. Small movements such as NativeName need caution. As a control, the
executable and runtime DLL in Parent and Protection were byte-identical. Sixteen
alternating pairs of those copies produced −0.9% for NativeName, −2.1% for
ObservedWireName and 0.0% for PublishedId. In the final comparison, splitting the
pairs by launch order gave −90.9% and −90.8% on RecursiveName, −12.3% and −12.2%
on ObservedWireName and −9.1% and −10.0% on Reparent8. Outliers remain in the CSV.

### Repeat after relinking

An unpaired check just after the final Windows relink put NativeName at 450.70 ns
versus an earlier 426.18 ns, 5.8% slower. I compared the executable sections and
confirmed only linker timestamps had changed. After the Linux run ended and the
worker was idle again, I compared AllocStock with FinalReplay in 24 new
alternating pairs. The CSV names this series ReplayNative. NativeName took 3.1%
less time in the repeat with a middle range of −4.3% to −1.5% and 22 faster pairs.
The isolated slowdown did not recur.

The repeat gave −90.8% for RecursiveName, −12.4% for ObservedWireName, −10.2% for
Reparent8 and −3.1% for ObservedAttribute16. Descendants moved from −16.6% to
−11.3%, faster in every pair in both sets. Clone8 moved from −0.3% to +0.1% with a
middle range of −0.8% to +1.3% on the repeat. These are two separate time windows.
I kept their results separate.

### C++ allocation counts

The [allocation samples](InstanceDecouplingAllocations.csv) come from a separate
opt-in target. It uses the same cases with the repository's
[allocation counter](../../tests/BenchmarkAllocationProbe.hpp) in place of the
clock. This counts successful C++ allocation requests on the entering thread. It
does not measure peak memory, retention, other threads, C allocation calls or
driver allocations.

Three fresh processes each ran one warmup and five recorded samples per operation.
The table reports the median of those 15 per-operation values. Calls and requested
bytes are sample totals divided by the operation count. Non-integer values include
occasional allocations spread over many operations. NativeName, Reparent8 and
AdoptDestroy8 varied between samples. The CSV retains those differences.

| Case | Original calls | Final calls | Original bytes | Final bytes |
| --- | ---: | ---: | ---: | ---: |
| DirectName | 0 | 0 | 0 | 0 |
| DirectClass | 0 | 0 | 0 | 0 |
| RecursiveName | 99 | 1 | 3,168 | 32 |
| MissingName | 0 | 0 | 0 | 0 |
| ExactClass | 0 | 0 | 0 | 0 |
| InheritedClass | 0 | 0 | 0 | 0 |
| AncestorMiss | 0 | 0 | 0 | 0 |
| Descendants | 13 | 7 | 6,800 | 6,400 |
| PublishedId | 0 | 0 | 0 | 0 |
| NativeName | 1 | 1 | 200 | 200 |
| ObservedWireName | 1 | 1 | 200 | 200 |
| EqualAttribute16 | 34 | 17 | 3,416 | 1,104 |
| MissingAttribute16 | 17 | 0 | 2,312 | 0 |
| ChangeAttribute16 | 307 | 290 | 21,280 | 20,176 |
| ObservedAttribute16 | 307 | 290 | 21,280 | 20,176 |
| Reparent8 | 10.0005 | 5.0005 | 1,072.4035 | 640.4035 |
| AdoptDestroy8 | 226.002 | 206.002 | 39,196.806 | 38,404.806 |
| Clone8 | 1,564 | 1,557 | 121,448 | 121,280 |

## Staging and performance decisions

The file moves kept the old implementation bodies first. Separate commits
introduced helpers, followed by isolated optimization trials. The
[paired data](InstanceDecouplingPairs.csv) includes both retained and discarded
alternatives. Intermediate rows select the operations under investigation. Full
native comparisons include every case.

- A missing-name lookup slowed by 10.9% across eight baseline comparisons after
  moving property code. Against the preceding build it slowed 17.2% across six
  pairs. The query object had not been rebuilt. That difference fell to +1.8% at
  Split and −1.9% at Extracted. The measurement cannot isolate a code layout
  effect from other causes.
- Resolving the requested class once and borrowing a name inside one search helped
  recursive queries. The first implementation cost 2.5% on direct names.
  Specializing the direct and recursive walks gave −5.5% on direct names, −6.7% on
  direct class queries and −90.9% on the long last-match name against Extracted.
  All six complete pairs agreed on each direction. An independent worker
  controller appeared during the next pair. The guard stopped the run, that pair
  was excluded and the lease was released.
- Moving the native schema code from the adapter initially coincided with a 2.4%
  longer Luau frame. Moving property lookup to InstanceProperties and method
  lookup to InstanceLuau gave no consistent Luau improvement (+0.7% against Schema
  over 16 pairs) and native name writes cost 3.3% more. The code returned to
  Schema. The 20-pair baseline control gave +0.5% with quartiles −0.3% to +1.9%.
- Passing the descriptor already selected on this receiver through the ordinary
  write checks after Luau conversion cut frame time 4.4% in the 16-pair comparison
  with Edge. All 16 pairs improved. The current caller, receiver, permission,
  value and reference rules are checked on every write.
- Checking for an equal attribute or absent deletion after admission and input
  validation saved a median 42.4% and 90.3% respectively. All 12 pairs improved on
  both cases. A changed attribute measured −0.1%. Native and observed wire name
  writes moved +3.6% and +2.1% against Resolved, yet measured −0.2% and −2.7%
  against the original engine in the ten-pair BoundControl.
- For moves, the root and all pending siblings count toward one budget. A leaf
  needs no worklist. A non-leaf reserves room for its direct children. The
  worklist transfers its strong references into the captured sequence, which
  remains alive through notification. Against Bound, reparenting took 11.2% less
  time in 12 pairs and adoption plus destruction took 4.0% less.
- Isolating destruction checks temporarily moved published identity lookup +2.0%
  and missing-name lookup +5.5%. With the complete policy split, the ten-pair
  control against Parent gave +0.1% and −0.9%. Native and observed wire name
  writes moved +1.5% and +2.7%. Adoption plus destruction moved +1.7%, so all
  three remained in the final checks.
- For values decoded to native types, the wire path can reuse the descriptor
  within the checked call. Observed wire name writes improved by a median 7.5%,
  faster in all 12 pairs against Policy.
- A trial returning early for an empty public signal map after native invalidation
  was removed. Native name writes showed 0.0% change and observed wire writes took
  1.1% longer over 16 pairs.
- Reserving just the direct child count for a descendant snapshot took 18.5% less
  time on the 98-object tree, faster in all 16 pairs. There is no extra sizing
  walk. Trees with other widths can grow the vector differently.
- At the snapshot checkpoint, native name writes cost 1.9% more than the first
  baseline across 24 pairs and 4.1% more than StockFull across 20. Reusing the
  descriptor's name for journal and signal lookup recovered 1.3% against this
  checkpoint but remained 3.0% slower than StockFull. Sharing the read lookup
  slowed native writes by 2.9%. Reusing that key then helped the read-lookup
  variant, yet the combination still cost 4.0% on native writes and 2.1% on
  identity reads against StockFull. Both alternatives were removed.
- Isolating signal registration reduced observed wire time by 3.1% against
  Dispatch. Snapshot time rose 3.0% against Dispatch but remained 16.7% below
  StockReplay. Centralizing non-creating signal lookup and final disconnection
  kept a strong reference until each callback returned. This build cost 2.0% on
  published ID reads against Signals and StockReplay and 1.8% against the first
  baseline. The identity source was unchanged in that step.
- Separating first-time registration from reading an existing ID improved the ID
  case by 14.4% against Pin across 16 pairs. Both native and observed wire writes
  improved by 2.3%. Against StockReplay the ID improvement was 12.8% and the
  native write improvement was 3.8%, each faster in all 16 pairs. The same mutex
  covers reads, registration, assignment and creation publication. There is no
  lock-free check or second owner.

### Changed attributes

The signal lifetime correction alone measured −0.4% against the preceding split on
observed attribute writes. All 270 allocation samples matched the preceding build
exactly in call and byte count. A comparison against the rebuilt original showed a
slowdown for changed values, both with and without a listener. I repeated it and
checked the preceding build.

| Comparison, A to B | Pairs | Changed Δ | Observed Δ |
| --- | ---: | ---: | ---: |
| AllocStock to AllocBranch, before signal fix | 16 | +1.9% | +1.8% |
| AllocStock to AttributePin | 24 | +1.5% | +1.8% |
| AllocStock to AttributePin, repeat | 20 | +1.8% | +2.1% |
| AttributePin to Staging, extraction alone | 12 | -2.3% | -2.0% |
| Staging to MeasureOnce, optimization alone | 16 | -3.7% | -3.2% |
| AllocStock to MeasureOnce | 24 | -3.9% | -4.1% |

The slowdown was also present without the lifetime correction. Checking the
mutation path showed a duplicate encoding. A changed input was measured once
during value validation and again when checking the map. I added cases for an
invalid input at capacity, exactly full encoded and aggregate budgets, a one-byte
overflow from an escaped quote, rejection order, and deletion followed by a
successful retry.

The [private candidate](../../src/runtime/AttributeCandidate.hpp) stages the
change beside the existing
[attribute validator](../../src/runtime/AttributeValidation.cpp). A second change
reuses the encoded size for that exact replacement in its own temporary map.
Unchanged entries and all standalone validation calls retain full checks. No size
is cached across calls. Both final cases were faster in 22 of 24 pairs. Each saved
17 C++ allocation requests and 1,104 requested bytes per write. These were the
only two cases whose allocation counts changed from AttributePin.

## Runtime consumers

The [runtime samples](InstanceDecouplingRuntime.csv) include the final comparison
of AllocStock and MeasureOnce, plus earlier checks of StockChecked and FollowUp,
the identity checkpoint. The controls are listed below. The two processes in a
pair ran sequentially with alternating order. Across 25 series, 254 pairs covered
31,680 frames. Each native cell is a process mean over twelve frames unless marked
as a longer run. The Luau cases use the median frame. Tables give medians of the
process results and the paired changes. One-off adoption times come from
construction before the frame loop.

### Native writes and headless drawing

[Runtime Foundation 6](../../tests/RendererFoundation2Benchmark.cpp) used 256-wide
groups, split construction, ordinary physics listeners, profiling off and the
headless renderer. Each matrix process ran six consecutive densities of transform
updates from zero to the full population. The separate mixed case wrote CFrame and
Transparency four times each to 500 parts per frame. Every frame had the expected
journal count, object count and projected updates.

The setter column measures dirty accumulation, including the current CFrame read.
Through draw includes mutation, publication and the headless draw. The harness
measures application to a separate projection afterward. That sample is in the CSV
and is outside the total. An empty update has no meaningful setter ratio. No GPU
was involved.

| Objects | Changed | Setter Δ | Publish Δ | Headless draw Δ | Baseline ms | Final ms | Through draw Δ | Middle 50% |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,000 | 0 | — | -3.9% | -2.2% | 0.003 | 0.003 | -3.7% | -15.4% to -2.0% |
| 1,000 | 1 | +10.2% | +1.1% | +2.6% | 0.005 | 0.005 | +5.3% | +3.3% to +7.3% |
| 1,000 | 10 | +3.4% | -4.2% | +2.6% | 0.018 | 0.018 | +2.3% | -2.6% to +7.4% |
| 1,000 | 100 | +0.2% | -0.1% | -0.2% | 0.133 | 0.133 | +0.4% | -3.2% to +1.0% |
| 1,000 | 500 | -0.8% | -0.8% | +0.6% | 0.578 | 0.573 | -0.7% | -1.7% to -0.1% |
| 1,000 | 1,000 | -0.6% | -3.6% | +0.7% | 1.119 | 1.104 | -1.3% | -4.2% to -0.6% |
| 10,000 | 0 | — | +5.9% | -3.8% | 0.004 | 0.004 | +0.6% | -1.3% to +2.7% |
| 10,000 | 10 | +2.5% | +0.5% | +3.1% | 0.027 | 0.028 | +2.5% | -1.5% to +6.9% |
| 10,000 | 100 | -0.4% | +2.6% | +6.4% | 0.219 | 0.220 | +0.5% | -1.3% to +2.9% |
| 10,000 | 1,000 | +0.6% | +0.1% | +1.8% | 2.106 | 2.127 | +0.4% | +0.1% to +3.2% |
| 10,000 | 5,000 | +0.8% | -0.2% | +0.5% | 11.112 | 11.045 | +0.6% | -2.0% to +3.8% |
| 10,000 | 10,000 | +0.8% | +1.4% | +0.8% | 23.186 | 23.306 | +0.9% | -1.3% to +3.5% |
| 50,000 | 0 | — | +0.9% | +1.1% | 0.005 | 0.005 | -6.2% | -10.6% to -4.2% |
| 50,000 | 50 | -2.0% | -0.3% | +3.0% | 0.136 | 0.134 | -1.4% | -2.8% to -0.3% |
| 50,000 | 500 | -0.1% | 0.0% | -1.7% | 1.167 | 1.156 | -0.4% | -1.7% to +0.6% |
| 50,000 | 5,000 | +0.9% | +1.4% | +0.4% | 12.360 | 12.420 | +1.1% | +0.5% to +1.4% |
| 50,000 | 25,000 | -0.6% | +0.2% | -0.2% | 64.829 | 64.619 | -0.3% | -0.9% to +0.3% |
| 50,000 | 50,000 | -0.1% | -0.3% | +0.3% | 130.596 | 130.042 | -0.2% | -1.0% to +1.2% |
| 10,000 | 500 mixed | +0.7% | +1.6% | +4.1% | 3.005 | 3.017 | +1.0% | -0.6% to +2.2% |

The 1,000 and 50,000 object matrices and the mixed case used eight pairs each. The
10,000 object matrix used twelve pairs.

### Longer runs

I repeated five cases with 120 frames per process at a single density to check
slowdowns in the twelve-frame runs. The short matrix measures an update after
earlier densities in the same process. These longer runs start each density in a
fresh process. They answer a related question about sustained work.

| Series | Objects | Changed | Pairs | Original ms | Final ms | Setter Δ | Publish Δ | Through draw Δ | Middle 50% | Faster |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Small1 | 1,000 | 1 | 16 | 0.00395 | 0.00399 | +0.3% | +0.3% | +0.4% | -2.2% to +3.7% | 7 |
| Normal1K | 10,000 | 1,000 | 12 | 2.03176 | 2.05722 | +0.8% | +1.8% | +0.4% | -0.3% to +1.8% | 5 |
| RepeatedMixed | 10,000 | 500 mixed | 12 | 2.76823 | 2.76278 | -0.4% | -0.3% | -0.3% | -2.9% to +1.3% | 6 |
| Broad5K | 50,000 | 5,000 | 12 | 12.31767 | 12.32960 | -0.2% | +0.3% | -0.3% | -0.8% to +1.2% | 7 |
| Dense10K | 10,000 | 10,000 | 12 | 23.29069 | 23.26304 | +0.1% | -0.5% | 0.0% | -1.1% to +0.6% | 6 |

The small positive changes in the twelve-frame set were inconsistent. Updating one
part in 1,000 went from +5.3% to +0.4%, with seven of 16 longer pairs faster.
Updating 5,000 of 50,000 went from +1.1% to −0.3%. Mixed writes moved from +1.0%
to −0.3%. The middle half of the longer runs included both faster and slower
results in each case.

### Investigating dense publication

At the identity checkpoint the first full-density 10,000-part result was 3.2%
slower. In the 16-pair repeat the setter was 0.4% faster, publication was 2.2%
slower and time through draw was 0.6% slower. The middle half of total changes
ranged from −1.5% to +2.2%. FullRepeat used the same settings as Matrix10K. The
control used two original-engine builds (StockReplay then StockChecked).
BeforeSignal compared the snapshot checkpoint with FollowUp. PublicationDetail
reran the original and branch with per-phase profiling, which increases the work
per frame.

In PublicationDetail the median time for final state extraction went from 5.141 to
5.326 ms (+4.8% paired, slower in eight of ten pairs). Dirty capture moved −1.2%,
construction +0.3% and reconciliation +2.4%. The
[publisher](../../src/render/RenderPublisher.cpp) looks up the existing object,
checks membership via [WorldRoot](../../src/classes/WorldRoot.cpp) and supplies
the expected ID to the primitive extractor. Those routines are unchanged. The
measurements locate time in this pass but cannot assign it to any specific
Instance change.

| Series | All changed | Pairs | Setter Δ | Publish Δ | Through draw Δ | Middle 50% | Faster |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Matrix10K | 10,000 | 8 | +2.1% | +6.2% | +3.2% | +1.0% to +3.6% | 2 |
| FullRepeat | 10,000 | 16 | -0.4% | +2.2% | +0.6% | -1.5% to +2.2% | 7 |
| ControlRepeat | 10,000 | 10 | -2.7% | +0.7% | -1.3% | -2.2% to -0.3% | 8 |
| PublicationDetail | 10,000 | 10 | +2.2% | +3.2% | +2.4% | -0.4% to +3.8% | 3 |
| BeforeSignal | 10,000 | 10 | +1.1% | +3.8% | +1.9% | -0.6% to +3.5% | 4 |
| Final10K | 10,000 | 12 | +0.8% | +1.4% | +0.9% | -1.3% to +3.5% | 5 |
| Dense10K | 10,000 | 12 | +0.1% | -0.5% | 0.0% | -1.1% to +0.6% | 6 |

In the final comparison, changing all 10,000 parts cost 0.9% more through draw in
the short run. In the 120-frame repeat, the paired median was within 0.05% of
zero. Each build won six pairs. There is no consistent end-to-end improvement
here. I left the renderer and physics paths alone.

### Adoption and physics

First adoption is the time between the detached-transform and adopted diagnostic
marks. The parts and groups already exist. The six rows in each density run share
this one per-process measurement.

The [listener probe](../../tests/Runtime6PhysicsListenerProbe.cpp) used 10,000
native bodies, profiling off and a zero-step physics drain. The listener was
enabled. Dirty counts, journal deltas and the backend match flag were checked on
every frame. Sum adds the setter and drain within each process before computing
paired changes.

| Objects | Operation | Pairs | Original ms | Final ms | Δ | Middle 50% |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 | First adoption | 8 | 19.827 | 19.661 | -1.5% | -2.2% to +0.3% |
| 10,000 | First adoption | 12 | 190.891 | 190.387 | -0.5% | -1.6% to +3.6% |
| 50,000 | First adoption | 8 | 990.074 | 980.632 | -0.6% | -1.8% to +0.7% |
| 10,000 | Physics with 500 changed, setters | 8 | 0.469 | 0.437 | -7.0% | -9.2% to +1.2% |
| 10,000 | Physics with 500 changed, drain | 8 | 0.221 | 0.218 | -1.5% | -2.2% to +1.5% |
| 10,000 | Physics with 500 changed, sum | 8 | 0.690 | 0.654 | -5.3% | -6.9% to +1.3% |
| 10,000 | Physics with 10,000 changed, setters | 8 | 14.457 | 14.459 | +0.3% | -1.7% to +2.1% |
| 10,000 | Physics with 10,000 changed, drain | 8 | 5.922 | 5.999 | +0.9% | -1.8% to +4.6% |
| 10,000 | Physics with 10,000 changed, sum | 8 | 20.379 | 20.455 | +0.5% | -1.9% to +2.9% |

Every first adoption and physics sum had a middle range spanning zero. Each build
had the lower dense physics sum in four of eight pairs.

### Synchronous Luau writes

Each process ran twelve frames of one write per part, including the listener work
where indicated. The harness checked the expected journal delta, notification
counts and zero denied writes per frame. The separate admission and reentry cases
also passed. Split compares the first seven file moves with the original engine.

| Case | Pairs | Baseline ms | Branch ms | Δ | Middle 50% | Faster |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1K CFrame, split only | 12 | 2.444 | 2.474 | -0.1% | -1.5% to +1.8% | 6 |
| 1K CFrame, identity checkpoint | 24 | 2.464 | 2.347 | -5.1% | -7.1% to -3.7% | 22 |
| 1K CFrame, signal correction | 24 | 2.529 | 2.317 | -8.1% | -9.0% to -7.5% | 24 |
| 1K CFrame, final | 24 | 2.538 | 2.356 | -7.6% | -9.0% to -6.4% | 22 |
| 10K CFrame, no listeners | 10 | 19.024 | 18.496 | -2.5% | -6.7% to -0.9% | 8 |
| 10K CFrame, two listeners | 10 | 41.238 | 39.769 | -4.2% | -4.6% to -3.1% | 9 |
| 10K Color, no listeners | 10 | 12.058 | 11.233 | -5.3% | -11.0% to -3.8% | 10 |
| 10K Color, two listeners | 10 | 36.575 | 35.226 | -4.1% | -5.1% to -2.3% | 10 |

The 1,000-part tests all used two listeners. At 10,000 parts, the final comparison
was faster in 8 of 10 pairs for CFrame without listeners, 9 of 10 with listeners,
and all 10 for both Color cases.

## Architecture impact and limits

- Ownership and lifecycle remain with Instance and DataModel. Strong children,
  weak parent and owner, lazy identity, scope, generation invalidation, tag
  rollback, retirement cleanup and deferred notifications stay on their existing
  paths. The local attribute signal handle guards the active dispatch. It adds no
  long-lived state to an Instance.
- API declarations, generated source inputs, VM boundaries, execution domains,
  security contexts, capabilities and permission requirements are unchanged.
  Native and wire entry checks retain their different denial precedence. No direct
  store or new authority path was introduced.
- Serialization, journal records, ordering, snapshots, protocols and networking
  code are unchanged. The public attribute collection entry still checks every
  value. The current
  [runtime contract](../CurrentArchitecture/FoundationRuntime.md) and tests reject
  moving an adopted object into a different DataModel. The description of a
  cross-DataModel move in
  [LoopbackReplication](../CurrentArchitecture/LoopbackReplication.md) conflicts
  with that rule. This branch leaves networking untouched.
- Four source-private headers share hierarchy checks, schema utilities,
  observation details and the attribute candidate. The split adds no library,
  public type or lifecycle owner. No ADR change is needed. See the
  [mutation gateway](../CurrentArchitecture/MutationGateway.md),
  [CI inventory](../CurrentArchitecture/ContinuousIntegration.md) and
  [remaining boundaries](../FutureArchitecture/InstanceDecoupling.md#remaining-boundaries).
  KI-005 and the compatibility stub for `IsPropertyModified` remain open.
  [Known issues](../../KNOWN_ISSUES.md) records the attribute lifetime correction
  as pending integration.
- Evidence covers the named Windows x64 Release fixtures and the selected Linux
  sanitizer checks. Full hosted CI, GPU presentation, GNS, end-to-end network load
  and deployment were outside this run. Synthetic timings are specific to this
  machine, data and compiler.

## Reproduction

Use an isolated Windows build worker with the toolchain above. Check actual
activity as well as the lease. Follow [Compiling](../Compiling.md) for class
generation and a Release Ninja tree. Use separate source archives of `d402e06b0`
and `1a461f65d`. For the original engine, overlay only these files from
`7cba26167`. That suite holds an external attribute signal through retirement. Use
`1a461f65d` for the final suite, including the stricter retirement assertion and
byte-limit checks. Benchmark inputs are identical across those two builds. To
reproduce the guarded failure, use `tests/InstanceTests.cpp` from `a0d1b49e6` with
the stock engine. The rest of the original test overlay stays unchanged.

- `tests/InstanceTests.cpp`
- `tests/PreRunBootstrapTests.cpp`
- `tests/InstanceBenchmark.cpp`
- `tests/PrepareSpatialOrdinaryOperations.py`
- `tests/cmake/registration/FoundationAndPopulation.cmake`
- `tests/cmake/registration/WindowsRuntime.cmake`

To repeat the earlier 17-case comparison, use `12beeb384` with its six files from
the list above on both engines. Omit the allocation target. The first baseline
used the tests and registrations from `83950b7e5` and only the cases marked
InitialBaseline. Use the [test manifest](InstanceDecouplingTests.csv) from the
final branch as `$Manifest`. Set `$Build` to the build directory. Copy each
build's benchmarks with their runtime DLLs into separate directories for the
alternating comparisons.

```powershell
$Cases = Import-Csv -LiteralPath $Manifest
$Targets = @($Cases.BuildTarget | Sort-Object -Unique) + 'gargantuan_instance_benchmark'
cmake --build $Build --parallel 8 --target $Targets
if ($LASTEXITCODE) { throw 'Build failed' }
$Pattern = '^(' + ($Cases.CTest -join '|') + ')$'
ctest --test-dir $Build -C Release --no-tests=error --output-on-failure --timeout 300 --parallel 1 -R $Pattern
if ($LASTEXITCODE) { throw 'CTest failed' }
# With the 18-case overlay on each engine
cmake --build $Build --parallel 8 --target gargantuan_instance_allocation_benchmark
if ($LASTEXITCODE) { throw 'Allocation probe build failed' }
```

Run each command in the configured build directory, calling the captured binary
for the selected arm. `$Arm` points to the directory for that build. Give each
renderer invocation a unique `$Samples` CSV path. Check each exit code. Preserve
the counts and run order described above. These are the 10,000-part examples.

```powershell
& "$Arm/gargantuan_instance_benchmark.exe"
& "$Arm/gargantuan_instance_allocation_benchmark.exe"
& "$Arm/gargantuan_runtime6_luau_mutation_benchmark.exe" --count=10000 --frames=12 --listeners=2 --property=cframe
& "$Arm/gargantuan_runtime6_physics_listener_probe.exe" --mode=native --count=10000 --changed=500 --frames=12 --drain-physics --profile=off
& "$Arm/gargantuan_runtime_foundation6_benchmark.exe" 12 --count=10000 --group-width=256 --split-construction --rigid-only --diagnostic-marks --draw-backend=headless "--samples=$Samples" --density-matrix
```

For the primary Luau comparison use `--count=1000`. Use `--count=1000` or
`--count=50000` for the other density runs. For the mixed case replace
`--density-matrix` with `--changes=500 --writes=4 --property=mixed`. The longer
runs use `120` in place of `12`, with
`--changes=N --writes=1 --property=transform` in place of the density matrix or
the same mixed options as above. Use `--profile` only for the separate detailed
renderer comparison. The dense physics run uses `--changed=10000`. For the script
variants select `--property=color` or `--property=cframe`, zero or two listeners
and the stated population.

The [operation probe](../../tests/PrepareSpatialOrdinaryOperations.py) accepts
`--unit Instance`, `--unit InstanceLuau` and `--unit InstanceProperties`. Generate
each separately for the split. The original needs only `--unit Instance`. Compile
these overlays with the unit's normal flags and include the test and `src/classes`
directories.

For the Linux sanitizer pass, supply the pre-generated classes and cached SQLite
source and use a fresh Ninja tree on the build worker. Select the compiler using
`-DCMAKE_C_COMPILER=clang-19` and `-DCMAKE_CXX_COMPILER=clang++-19`. Set the C and
C++ flags to
`--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/14 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all`
with the RelWithDebInfo flags above, and include `-fsanitize=address,undefined`
when linking. Set `GARGANTUAN_BUILD_RENDERER_BENCHMARKS=ON`,
`GARGANTUAN_BUILD_SERIALIZATION_BENCHMARKS=ON` and
`GARGANTUAN_BUILD_GLAZE_SERIALIZATION_PROTOTYPE=OFF`. Use the tests marked in the
Linux columns of the manifest. The first pass used the same configuration with the
optional renderer benchmarks disabled. The environment used
`ASAN_OPTIONS=detect_leaks=1:halt_on_error=1`,
`UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`,
`ASAN_SYMBOLIZER_PATH=/usr/bin/llvm-symbolizer-19` and `SDL_VIDEODRIVER=dummy`.
