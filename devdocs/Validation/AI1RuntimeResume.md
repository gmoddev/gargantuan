> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `862a4233f017df9329d8f157a059f026eb426ae9b29c7bc7e130baa0fa3570a5`.

# AI Foundation 1 — resumed runtime qualification

Date: 2026-12-05 UTC. Source base: `3cccb2d34`, plus the consequential
qualification fixture and runtime benchmark corrections in this follow-up.
The earlier native Release/ASan qualification remains evidence; it was not
repeated to obtain these runtime results.

## Verdict and scope

**Passed for the headless Engine/embedded Server Luau scope described here.**
The actual production Engine compiled and linked, the Engine qualification
executable exited zero, and all 75 fresh-process benchmark cases exited zero.
The runtime benchmark binary was unchanged before and after all measurements.
This qualifies scheduling, definitions and abstract records against the existing
Engine foundation. It does not qualify graphical Studio interaction, networking,
animation, navigation, or automatic physical promotion/demotion.

The independent review and Studio supervisor handoff remain separate evidence.
In particular, disk persistence below uses the production `Project` persistence
boundary; it does not claim a Studio Save button or new virtual Explorer adapter.

## Worker, inputs and build

All sustained compilation and execution ran on `qualification worker`/qualification worker over the
established 10 Gbps fiber link. Ordinary LAN SSH timed out; bound SSH to
`10.253.3.2`, source `10.253.3.1`, using `HostKeyAlias=worker LAN endpoint` succeeded.
Public-key SSH and the existing absolute OpenSSH SFTP server were used.
No sustained local compilation, machine-wide configuration change, merge, push
or publication was performed.

The exclusive worker-heavy lease was acquired, renewed during work, and released
only after an owned-process inspection found no remaining AI1 build/test process.
Release receipt: generation 895, Free, `2026-12-05T00:56:35.616694Z`.
Lease tokens are excluded from reports.

Worker: AMD Ryzen 9 5900X, 12 cores/24 logical processors,
34,282,344,448 bytes physical memory. Build parallelism: 8.
Toolchain: VS 2026 BuildTools 18.10.2, MSVC 19.51.36260
(tool directory 14.51.36231), Windows SDK 10.0.26100.0,
CMake 3.31.10, Ninja, Lute 1.0.0, clang-format 21.1.8,
and genuine cached shaderc/glslc 2026.2.

Task-owned paths:

- Source: `[retained private locator]`.
- Build: `[retained private locator]`.
- Logs: `[retained private locator]`.
- Reports: `[retained private locator]`.

The base source was transferred as an exact Git archive (SHA256
`D33716F237B3591F90F4B86EF37F49387288DB4B835209DF1D01F6C7209E25FF`).
Vendor and nested SDL Gitlink dependencies were archived from their exact pinned
Git objects. No moving dependency revision was substituted. Stable build and
dependency caches were preserved.

After loading the VS development environment and explicitly supplying the
installed SDK INCLUDE/LIB paths and RC/MT executables, configuration was:

```powershell
cmake -S [retained private locator] `
  -B [retained private locator] -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON `
  -DBUILD_TESTING=ON -DGARGANTUAN_TRACY=OFF `
  -DGARGANTUAN_WITH_GNS=OFF -DGARGANTUAN_WITH_STEAMWORKS=OFF `
  -DGARGANTUAN_WITH_LOCAL_SQLITE=OFF `
  -DGARGANTUAN_GLSLC_EXECUTABLE=[retained private locator] `
  -DCMAKE_MAKE_PROGRAM=C:/Strawberry/c/bin/ninja.exe `
  '-DCMAKE_RC_COMPILER=C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/rc.exe' `
  '-DCMAKE_MT=C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/mt.exe'
cmake --build [retained private locator] `
  --target gargantuan gargantuan_population_engine_tests `
    gargantuan_population_runtime_benchmark --parallel 8
```

The complete production core, generated classes, actual shaders and normal
`gargantuan.exe` linked successfully. Optional GNS, Steamworks and SQLite were
disabled for this profile. No graphical executable was launched. The selected
CMake cache and actual Ninja command tail are retained alongside the full
production-core and target-link logs.

Build preparation exposed installed-SDK discovery gaps (RC/MT and kernel32.lib)
and an SDL/MSVC deterministic-path PCH failure. Process-local SDK paths and
`CMAKE_DISABLE_PRECOMPILE_HEADERS=ON` resolved these without source changes.
The benchmark needed an explicit private `nlohmann_json::nlohmann_json` link
dependency. The failed PCH log and subsequent real build logs remain available.

## Executed qualification and demonstrated fixture corrections

`gargantuan_population_engine_tests.exe` exited **0**. SHA256:
`F273EF3A6892E9022B8979CC2003B13971B2905CE5961BAEC0E23D69B503949F`.

Its actual embedded Luau execution covers:

- Stable identities, world uniqueness and generation handles; abstract records
  without physical Character references; bounded queries and stale cursors.
- Box/sphere zone membership, mixed fidelity updates, partition movement and
  exact finite completion; duplicate completion rejection.
- Paused simulation time and acquisition refusal; policy error/yield handling
  with explicit retained claims; authority and capability denial.
- Four live population owners under repeated immediate rescheduling; aggregate
  per-turn service stays at or below 256, reentrant acquisition is denied and
  every owner receives service. Stopping the producer drains exactly 64 distinct
  activities/handles with zero pending or claimed work, then retires all owners.
- The existing gameplay VM deadline interrupts a deliberately infinite policy;
  the resulting claim remains explicitly recoverable. Disabling a managed Script
  retires its population owner.
- The authored settlement loads through `Project`, is captured and atomically
  persisted to a fresh task-owned disk destination, then the original world is
  destroyed. A newly reopened Project DataModel is the world actually executed.
- The reopened Engine runs 600 steps, holds gameplay while ten one-hour wall-clock
  jumps occur, and resumes for 600 steps. Held population time and completion
  counts remain unchanged. After resume: exactly 1001 identities, 900 untouched
  revision-one Dormant records, 100 moved records, one explicit individual,
  correct template/group/partition positions, and preserved authored PopulationKey.
- Bounded native inspection enumerates each durable identity once; shutdown
  performs normal Engine/Script retirement.

The first real runs exposed test-fixture defects rather than a population
production defect. Raw deserialization had left the authored graph nonarchivable,
so the attempted save contained no children. The corrected test loads via the
real `Project::DeserializeGame()` authoring path, preserves the stable-key gate,
uses `CaptureGame`/`PersistGameAtomically`, and executes the disk-reopened world.
The test also had to activate the host's `ProcessService::Alive`; otherwise Engine
steps were inert and the bootstrap assertion correctly failed. The same guard
and activation corrected the benchmark before measurement. Reusing a fixed save
destination then correctly triggered the project-identity protection; the test
now uses a fresh unique destination. Failure logs are preserved.
No production `LibPopulation.cpp` change was necessary in this resumed run.

Every owned test process inherited `SEM_FAILCRITICALERRORS |
SEM_NOGPFAULTERRORBOX` (SetErrorMode 3), used hidden process launch and redirected
stdout/stderr, and had a 120-second timeout. Dummy SDL video/audio drivers were
selected. No focus-stealing error dialog or GUI launch was required.

## Matched runtime measurements

One sealed Release executable ran all cases:
`4333AC6B1B794654C807FE65E28EF69A867D97D7197963659370565CE6A4AC8C`.
Its source SHA256 is
`AF224D6C0E0F1D3A48DD333DE87A25106107FA922EC5A24A729EFE5A50A621F6`.
`runtime-input-seal.json` also records the actual Engine/test binaries, relevant
source hashes, hardware and flags. `runtime-output-seal.json` confirms the same
benchmark hash after all 75 cases.

Invocation: `gargantuan_population_runtime_benchmark.exe Records Active Characters Trial`.
Each fresh process warms up 120 steps, then records 600 steps at 0.016666667
simulation seconds. Compilation was complete before these measurements. Dormant
record handles are not retained in a Lua table; post-creation GC removes transient
creation allocations. Population records add zero scene Instances.

The matched matrix contains three trials of:

- Zero population/active work, physical Characters 0/10/50/100/250/500.
- Records 1000/10000/100000, active scheduled individuals 0/100,
  physical Characters 0/100/500 (54 cases).
- An additional three demand cases: 10000 records, 1000 active, no Characters.

Record order varies by trial. Physical actors are real KinematicCharacters with
RootParts, capsule movement against a static floor, accepted horizontal movement
and floor-contact guards. This is a physical baseline, not animation/crowd AI.

For zero physical Characters, median of three run p95 EngineStep values:

| Records | Active 0 | Active 100 | Native owned capacity, active 0 |
| ---: | ---: | ---: | ---: |
| 1000 | 7.3 us | 153.2 us | 210752 bytes |
| 10000 | 6.4 us | 153.8 us | 2352032 bytes |
| 100000 | 6.7 us | 152.0 us | 21897056 bytes |

These observations show no material dormant-count execution increase at constant
active demand in this matrix. Native allocation and process private memory do
increase: active-zero process-private memory after record creation is about
10.51/12.85/32.48 MB; Lua heap is 81 KiB for all three sizes. Owned-capacity bytes
are native container capacity accounting, not a complete allocator/OS attribution.
Process-private deltas include allocator retention and runtime overhead; they are
not interchangeable with native-owned accounting.

Median physical-only p95 EngineStep is 4.8/56.4/327.2/507.7/1311.5/2627.9 us for
0/10/50/100/250/500 Characters respectively. The paired analysis retains all
three trials, percentiles and ranges instead of inferring a universal capacity
limit from one fast headless run.

The 1000-active demand runs complete 76800 activities per measured ten simulation
seconds (7680/s), equally split 19200 per partition, in all three trials. Their
p95 service lateness is 0.03333334 simulation seconds and final oldest pending
overdue age 0.01666667 seconds. They reschedule from actual service time plus
0.1 seconds; this is self-throttled demand, not a fixed external arrival stream.
Finite-producer overload recovery is proved separately by the Engine controls.

Raw reports include EngineStep and Luau service duration distributions/samples,
queue age, delivered lateness, four-partition fairness, native counters,
process-private bytes, Lua heap, Instance counts, creation/shutdown times and
throughput per simulation second, measured Engine wall second and whole observed
window wall second. Luau service duration includes binding/native policy work;
it is not pure VM CPU attribution. The O(active) due-state observer is timed
separately after EngineStep and excluded from that distribution. All 75 runs
report zero population owners after shutdown. Allocator-retained process memory
after shutdown is reported without calling it a population leak.

## Retained evidence and limits

Local reports: `.validation/population-runtime/reports/`.
The reports-only package includes `runtime-matched.jsonl`, `runtime-demand.jsonl`,
the binary/source seals, per-process exit receipts and stdout/stderr, selected
build cache/commands, production build logs and preserved failure logs.
No lease token, binary, vendor archive or build tree belongs in the package.

The matched data supports this workload on this worker: persistent records are
memory-resident, while steady-state cost follows active service and physical
Characters rather than dormant record count. It does not establish an arbitrary
population ceiling, off-thread simulation, unbounded authored policy safety,
or AI Foundation 2 pathfinding. Graphics, general Character promotion/demotion,
network distribution and a virtual population Studio adapter remain outside this
qualification. Studio representation work must continue through its supervisor.
