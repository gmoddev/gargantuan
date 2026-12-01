# Source-backed spatial residency campaign

This is the isolated November30,2026 campaign based on accepted adjacent
retirement candidate`f6dfb69fac39965aecc9d4fd3c2cca6df0accb58`. Its original
two-commit history, evidence and private delivery remain unchanged. No merge,
push or publication is authorized. Source, tests, qualification and product
limitations are distinct dispositions.

## Implementation and review

Implementation commit`ade6ea38c19db0991e55feefa32697dd27723247` adds logical
RegionSource ownership separate from resident Field, GTS1 complete capture,
authored-map conversion, Main Luau generation requests, bounded native admission
and retirement, native CAS overrides, existing session-drain integration and
character demand. Focused independent source review preceded that contract
commit. It found and resolved lifetime, capacity, deferred-reader ownership,
post-commit override preservation, retired-writer progress and movement-coverage
issues. Ordinary unanchored rigid simulation, moving grids and deformables are
explicitly unsupported in source worlds until their actual swept forces/motion
contribute native demand. Accepted backend anchoring is checked before stepping.

The real Groundwork travel workload then demonstrated a numerical readiness
defect: exact held Y bounds64..95.99 became63.999996..95.98999 through float
center/extents, requiring an unheld lower leaf. Focused review accepted the
exact-bound correction in`6598ddf21b42aa452e1b1e8f2081bc435012700a`.
It preserves original area bounds; ordinary conservative query bounds and legacy
network admission remain. The regression verifies both ready held coverage and
unavailable retired lower content, rather than retaining the phantom leaf.

[Current architecture](../CurrentArchitecture/SourceBackedTerrain.md),
[accepted decision](../../docs/adr/SourceBackedSpatialResidency.md), and
[GTS1 representation](../../docs/protocols/Terrain-Source-GTS1.md) define the
actual boundary. Public methods are declared in`assets/classes/Terrain.luau`
and the generated [Terrain reference](../../docs/src/content/docs/reference/classes/terrain.md).

## Executed focused native checks

Raw receipts remain under the campaign's Work/Evidence and private worker
artifact root. Numbered failed attempts are retained; subsequent success does
not rewrite them. Four Windows compilation jobs and two Linux sanitizer jobs
were the respective bounds, run under host-local worker lease generation739.

| Gate | Executed disposition |
| --- | --- |
| Source model, coordinator, legacy persistence | Windows SourceCore03 passed3/3 in2.65s; includes complete capture, strict binding/budget and source model semantics. |
| Source residency/durability | Windows Focused05 passed this gate in6.58s; authored partial loading, nonresident edits/reopen, canonical air, cancellation/stale results, reversal, multipart records, lost acknowledgement, post-CAS reclamation and retired writer progress/replacement. |
| Public Main Luau bindings | Windows Focused08 passed14.76s on the exact-bound runtime; real default controller at0.5m spacing, bounded reversal/jump coverage, retained-velocity fast fall, generation tokens, overlap, semantic revisions, retirement and exact Y-plane regression. |
| Authored creator/package/runtime | Windows Focused08 passed5.11s;513-leaf map, metadata-only conversion, separate GAS export preserving the original project, complete package admission, lazy installed reader, distant native collision and missing artifact denial. |
| Native physics, stock player, spatial holder regressions | Windows Focused08 passed0.83s,0.31s and0.03s respectively; all five focused gates passed21.05s. |
| Linux ASan/UBSan/LSan | Linux Focused02 passed6/6 in10.34s after64.22s build/test; production Field, coordinator, source model, persistence codecs, active registry and surface sources. No Linux Engine/Luau/SQLite/physics/GPU integration claim. |
| Public declarations/document integrity | Final check: 560 documents, 85 class/service declarations, zero errors; all 147 generated reference outputs have zero drift. |

The authored fixture contains513 distinct native leaves across65.536km, exceeding
legacy simultaneous startup capacity. It visits distant landmarks with a small
resident set, changes a nonresident-to-be landmark and fills authored canonical
air, captures a complete source snapshot, then reopens beginning at a different
distant region. The native consumer verifies modified values and complete source
closure rather than accepting an empty resident Field as an empty saved map.
Observed peak resident pages were2 and preparation reservation1,704,036 bytes in
that sparse fixture. This is not a dense65km interactive-world performance claim.

Provider tests use instrumented disposable memory storage to prove protocol and
failure semantics. Actual managed Groundwork uses durable selected-world SQLite
storage and is recorded separately. Provider acknowledgement does not turn a
memory provider into disk durability.

## Retained failures and corrections

- Initial worker staging/configuration and incremental compilation failures are
  retained. Missing generated output/tool paths, fixture link/include/signature
  errors and a loader DLL path were corrected narrowly.
- The131km sparse landmark was outside existing physical admission limits. It
  was changed to a65.5km fixture; no coordinate limit was relaxed.
- A new source/Field constructor guard dereferenced its moved-from argument and
  crashed. The production guard now reads its member; the failing Windows
  Focused04 and SourceCrash01 debugger trace remain retained.
- Authored test output initially exceeded the existing Windows package path
  ceiling. Only its temporary fixture path was shortened; package admission was
  unchanged.
- A half-metre test initially asserted that every future movement sweep was
  ready as soon as the current capsule was ready. It now waits within a deadline
  for the actual requested coverage, and separately rejects budget failure.
- Linux Focused01 did not execute tests: its staging bundle omitted GLM headers.
  Focused02 used existing pinned dependency mounts and passed sanitizers.
- Groundwork Startup01 reached safe spawn, then its cross-Script game wrapper
  borrowed the generator Script's collision holder. Native ownership denial was
  correct; readiness is now cached by its owner callback.
- Groundwork Journey01 walked5.742m and reached survey height, then failed at
  the genuine float-bound readiness defect. This failure motivated6598ddf21.
- Groundwork Journey02 reached512.385m outbound with no runtime warnings/errors,
  then exhausted a shared180s travel deadline during return. It remains failed;
  the bounded correction gives each leg the same180s allowance, matching the
  retained earlier Balanced comparison. Product/executable identity is unchanged.

Some early draft binaries were overwritten by normal incremental rebuilds before
a complete executable manifest was captured. Their raw logs and source draft
archives remain; they do not support exact-binary evidence carry-forward. The
final exact-bound runtime and native source comparison are pinned below.

## Groundwork acceptance and performance comparison

The isolated game is`C:/Groundwork/Development/Hybrid-SourceBacked-20261130`,
branch`groundwork/source-backed-residency-20261130`, with fresh project ID
`ed7ddac8a977ef169d98f661b04af6af`, data version`Groundwork-SourceBacked-1`
and seed envelope`GWIS1`. Old GWI1, finite Hybrid and Classic remain separate.
Creator Luau retains the same geography and discrete reconstruction, but no
longer writes generated Terrain or clears Terrain for eviction. Native source
overrides replace its Terrain shards/WAL. Construction documents remain game
owned. Actor and nearby ground-view holders use the existing native coordinator.

| Measurement | Retained corrected creator-managed Compact01 | Source-backed observation |
| --- | ---: | ---: |
| Safe spawn |11.484s |25.593s in Journey02;25.810s in successful Startup02 |
| Ordinary walk |5.673m |5.877m in Journey02 |
| Outbound survey travel |512.118m |512.385m in Journey02 |
| Construction request/save sample |See original raw receipt |6.560/6.412ms in Journey02;5.564/5.448ms in Startup02; not latency percentiles |
| Settled startup source state |Creator-generated/cleared Field |75/75 ready; about3.81MB Field; source logical/durable revision3 after two modified leaves |

Startup is slower in these observations; no speedup is claimed. Native source
halo/vertical-view working sets differ from the old creator-managed policy, so
these are real game-path comparisons, not an isolated optimization benchmark.
No long-term CPU, GPU or process-memory plateau follows from them. Native
publication remains packetized under existing limits and can materially consume
frame time.

The game records cooperative generation and source/collision wait wall time,
feature work, replay and storage reads, plus public Field/render/collision/source
reservations. Native readiness includes retrieval, decode/composition,
materialization, geometry, collision and publication. Those native phases are
not separately timed by the current product counters; a combined readiness wait
must not be presented as a measured attribution to one phase. Logical revision
preservation and absence of semantic unload writes are directly verified.

Fresh-process ReopenJourney03 passed in 323.547 s on the pinned exact-bound
runtime. It reused Journey02's exact project and durable data, verified saved
construction orientation and boundary Terrain paint, walked 6.413 m, flew
514.832 m outbound, returned and verified edited content after retirement and
re-admission. The controller received 1,338 state samples, observed 90 game
feature retirements, and exited with host code 0 after a stopped play session.
There were no runtime warnings or errors. Each travel leg retained a 180 s bound;
the original shared-deadline failure is preserved. The correction changed
controller timing, not production identity or safety/readiness criteria.

Approximate sampled public peaks/final values in that successful run:

| Counter | Peak | Final sampled value |
| --- | ---: | ---: |
| Field bytes | 3,715,490 | 1,373,770 |
| Field directory entries / pages | 75 / 74 | 55 / 43 |
| Active / collision chunks | 73 / 72 | 32 / 32 |
| Render admission bytes | 9,903,970 | 3,786,280 |
| Pending / reclaimable / retained version entries | 1 / 0 / 13 | 0 / 0 / 12 |
| Source required records / preparation reservation | 100 / 4,325,480 bytes | 93 / 0 bytes |
| Source failed records | 0 | 0 |
| Encoded modified-leaf bytes / modified leaves | 91,603 / 2 | 91,603 / 2 |
| Logical / durable revision | 3 / 3 | 3 / 3, not dirty |
| Sampled host private bytes | 410,492,928 | 377,081,856 |

The final source sample had 93 ready records, no loading/admitting/retiring work,
427 completed materializations and 704 record retirements. These counters are
not paired allocations: retirement includes empty/canceled records, while
materialization counts completed physical packet sequences. They cannot be
subtracted to infer a live-page count. The 101.18 ms maximum observed callback
interval means this is not a hitch-free result. Counters and callback intervals
are not GPU fence timings. Peaks use six-significant-digit public print samples;
bounded reuse does not prove an indefinite memory/storage plateau.

The actual authored CLI exported the 513-leaf source variant in 1.297 s, built
its package in 1.844 s and validated it in 0.750 s. The original authored scene
SHA-256 remained
`95c45613b9ce91e892a4f524990ab07b775ba557162f0028bcde8ad2e07492bd`.
The uninstrumented Hybrid package also built/validated. Both packages validated
after relocation, and the assembled EditorHost opened the relocated Hybrid
project with a PATH containing its own runtime and Windows only. The 150-file
runtime manifest SHA-256 is
`cfc25deaaa8d85563548c59ef2a6ce7b2a4323cb27578b44118ea75e560c0143`.

The authored map is a creator/runtime fixture, not a direct-start standalone
game: source activation requires a configured host key/value provider. The
native Engine consumer used an explicit disposable provider; production games
can use the ordinary managed world-slot lifecycle. No implicit memory fallback
was introduced. Installed Player gameplay remains a separate manual gate.

Retained spawn/far captures confirm native presentation, but the survey image
still shows fog and a finite resident visual footprint/exposed edge. Distant
presentation and complete visual-quality acceptance remain open.

The raw private delivery ZIP SHA-256 is
`742a70faf2824aabba9d3c052420ade996ccb8f8e27ab1b74dd42d0d8bf66450`;
the raw campaign evidence archive SHA-256 is
`1a0357fe09d36fe8230403f82d6b647f7bb79f8333a6b3de46f82232b382c332`.
The final delivery adds instructions and source/evidence pointers without
changing runtime files; its hash belongs in the external promotion receipt.
Delivery assembly initially missed the root protobuf DLL because it was staged
inside the canonical Player distribution. Copying that exact dependency fixed
assembly; no executable changed. Default SCP transfer was unavailable, so the
existing authenticated SSH byte stream transferred the verified archives.
Local evidence extraction used a native Windows long-path prefix; no machine
policy or acceptance criterion changed.

## Original Groundwork finding dispositions

| Finding | Current disposition |
| --- | --- |
| Destructive unload/adjacent retirement | Accepted f6dfb69fac correction retained; source retirement preserves logical contents/revision. Actual travel/reopen verifies edited content. |
| Premade map capacity | 513 unique baseline leaves persist without simultaneous Field materialization; distant native collision and complete closure verified. Dense full-map/foreground scalability is not inferred. |
| Procedural residency | Main generation plus bounded native retrieval/admission/retirement implemented; actual Compact travel, overlapping holders and reopen passed. Existing coordinate/override/resource limits remain. |
| Construction responsiveness | Real request/save samples recorded above; no latency distribution, physical LMB/RMB or hitch-free claim. Maximum observed callback gap 101.18 ms remains material. |
| Native page-local publication | Existing immutable Field/cohort/render/collision publication reused; no limit increase. Packetized source admission keeps query/collision readiness closed until covered; partial visual preparation is not atomic whole-region presentation. |
| Collision/query scalability | Existing providers and active bounds retained. Unknown contents fail closed; partial loading, overlap and movement/query regressions passed. No new dense-world throughput or authenticated streaming claim. |
| Material behavior | Stable material/content binding, typed leaf identity and actual textured Hybrid reopen verified. Earlier blending, texture/meshing and transparent-neighbor findings remain unresolved here. |
| Shipped locomotion | Native anchored-character demand, 0.5 m initialization, bounded reversal/jump sweeps, fast-fall progress and actual walk/flight passed. Existing slope drift and unsupported rigid/soft/deformable source-world simulation remain explicit. |
| Studio/menu/physical presentation findings | Unchanged/outside this campaign. Managed offscreen play does not close foreground/manual-input requirements. |

## Runtime identity and qualification limits

The exact-bound candidate's1114 owned native/generated input files matched the
worker with zero raw-content mismatches. Final executable SHA-256 values:

| Artifact | SHA-256 |
| --- | --- |
| EditorHost`gargantuan.exe` |`0ff061fc790dba21a8f99697385b31da9cba546564e3eedf90c86be82e294c50` |
| Packager |`e6de075f831945a37ddd778f2fffc4f9bb7d9fe284062ba372ef9ac3b27a827e` |
| Player |`18cc62341c0a37eb5c34aa26b425c640174dc9a5c5ef6a45433c3c0959562d39` |
| Server |`f8f19120a860403e0f22ada125b98ff676ad64b2bbfe935175714ea786340ca2` |

The native source, shader/runtime distribution, private game package and complete
promotion tree are identified by the final external promotion receipt. Evidence
must retain these executable identities when carrying forward focused results.

Outstanding axes remain general BlockGrid logical sources, arbitrary unanchored
rigid/soft/deformable source-world simulation, source-domain cloning with distinct
slots, custom deferred filesystem implementations, crash-orphan storage cleanup,
shared deterministic client generation, distant visual presentation and actual
authenticated multiplayer streaming. Physical foreground/input and installed
Player gameplay are not established by EditorHost Application Play. Existing
slope, blending/texture, floating-object and Studio findings remain outside this
campaign. No mathematical infinity, unlimited edits or hitch-free claim is made.
