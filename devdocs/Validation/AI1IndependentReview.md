---
status: partially-qualified-candidate
owner: independent-population-review
reviewed_on: 2026-12-04
base_revision: 6aa752a1470620ec50fed10d62a64916eb598747
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `435cddb00007a0fa89f8467a54e1d3c6a7bd993c0ac807a5876301905f564011`.


# AI Foundation 1 independent review

## Verdict and source scope

The compact native population, scheduling and semantic-zone candidate has
meaningful standalone native evidence and corrected architectural boundaries.
The complete AI Foundation 1 campaign is **partially qualified**, not accepted
as a complete Engine/Luau/Studio product. Source corrections, test source,
syntax-only checks, actual execution and installed-product qualification remain
different evidence classes.

Review occurred independently of implementation in isolated worktree
`[retained private locator]`, branch
`foundation/AI1-Population-20261204`, at base `6aa752a14` plus the working patch.
No main merge, active-campaign edit, push or publication is part of this review.
The final campaign owner must bind the committed source/input manifest to its
execution receipts; a later commit does not retroactively qualify changed bytes.

Reviewed implementation: `PopulationRuntime.hpp/.cpp`, `GameplayZones.hpp/.cpp`,
`src/scripting/LibPopulation.cpp`, `PopulationBindings.hpp`, Engine and
ScriptEngine composition, Userdata registration, CMake targets, native tests,
benchmark, authored scene generator, game Luau example and Engine test source.
Also inspected existing script execution budgets, owner generations, pause
timeline, serialization wire codec and scoped qualification records.

## Findings and source dispositions

“Corrected in source” below means the reviewer reread the change. It does not
mean an unexecuted binding/Engine test passed.

| Finding | Observed failure / risk | Disposition |
| --- | --- | --- |
| R01: Cursor/filter mismatch | A continued Query could change partition/group/fidelity/Character/Zone filter yet retain the old slot position, silently omitting matching individuals. | Corrected in source. Native QueryCursor captures exact filter; Lua cursor appends exact normalized filter plus zone revision. Changed filters reject CursorStale. Native regression source covers filter changes; binding controls are prepared. |
| R02: Small-population construction | Default MaximumDeliveries256 exceeded MaximumActivities when a caller requested fewer than256 activities. | Corrected in source. Lua composition uses min(256,MaximumActivities). Small-population replacement controls are prepared. |
| R03: Closed-owner reservation retention | Close/owner retirement retained one of four owner slots and its record reservation indefinitely. | Corrected in source. Stopped owners retire bounded record slices, then erase/release their native owner and refund reservation. Weak userdata cannot prolong the owner. Repeated replacement is in prepared Engine tests. |
| R04: Retired issuing Script | Bound methods could use an old owner between Script retirement and the next Engine population pump. | Corrected in source. Every Bound admission revalidates the original Script ObjectId/run generation before operation. Immediate disable/destroy/run-replacement integration remains to be executed. |
| R05: Scope reuse | Default native Scope1 could alias independently constructed owners; fetch_add could wrap after exhaustion. | Corrected in source. Native construction requires an explicitly unique scope; Lua allocation uses a nonwrapping CAS loop. Trusted native composition remains responsible for unique scope allocation. |
| R06: Read authority | A Server context with MutateDataModel but no ReadDataModel could inspect records. | Corrected in source. Binding Access requires both capabilities, Main, live Server context and non-client runtime. Prepared tests include missing-read, missing-mutation and client denial. |
| R07: Aggregate service | Repeated Acquire/Process calls could each reset a nominal allowance within one Engine turn. | Corrected in source. The Engine pump resets shared event/selection/elapsed allowances once per turn. Calls consume the remaining allowance; no population worker runtime was added. Actual whole-Engine behavior remains unqualified. |
| R08: Multi-population sparse-partition starvation | Shared selection visits could be exhausted by the first population despite per-owner event/time reservations. | Corrected in source. Events, selection visits and cooperative elapsed allowances each have per-owner equal shares in addition to aggregate caps. A multi-population sparse-partition runtime proof remains required. |
| R09: Closed-zone mutation | PutZone/RemoveZone could mutate a closed population during its multi-turn retirement. | Corrected in source. Normal Bound calls reject stopped state; diagnostics/Close intentionally allow that state while the owner remains retained. Prepared tests include immediate closed-zone denial. |
| R10: Lease projection failure | Acquire claimed a complete batch, but row-by-row map registration could lose access to later claims after projection allocation failed. | Corrected in source. Register all native deliveries before Lua row allocation; registration failure explicitly retries retained activities. Runtime allocator-failure injection has not qualified this path. |
| R11: Replacement cancellation | Cancel by kind alone could cancel an activity replacing the operation a delayed caller intended to cancel. | Corrected in source. Public Lua cancellation requires expected ActivityId; exact stale replacement cancellation is rejected. Trusted native current-kind cancellation uses an explicit zero sentinel. |
| R12: Token/identity canonicalization | Noncanonical uppercase identity text was accepted despite the documented lowercase form; cross-owner operation tokens needed full owner identity. | Corrected in source. Hex parser checks lowercase characters/exact widths; delivery tokens include full handle, activity ID and attempt. |
| R13: Exactly-once overclaim | Lease deduplication could be mistaken for atomic/exactly-once arbitrary Lua side effects. | Documentation corrected. Complete deduplicates claim disposition; policy Update followed by error is not a transaction. Games require ActivityId idempotency or explicit recovery. No automatic policy replay is claimed. |
| R14: Scene attribute wire encoding | The first generator used legacy reflected-property encoding for Attributes, which DecodeWireValue rejects. | Corrected in source. Attributes use Type/Value; Source retains the supported legacy reflected Properties encoding for scene Version4. Four class SchemaIds match existing saved scenes. Actual native deserialize/reopen remains part of the unexecuted Engine target. |
| R15: One-call timed test assumption | A test demanded all50 events from one elapsed-limited service call; two error cases shared one potentially exhausted turn. | Test source corrected. Up to100 admitted turns drain the exact50-event set; error and yield controls reset the turn. Running callbacks are still required acceptance facts, not inferred from Ok alone. |
| R16: Sample aggregate-only progress | No-errors plus completion count could pass without proving travel or preserving the intended individuals. | Test source strengthened. Native bounded pages inspect1001 records,900 untouched dormant people,100 moved generated people, explicit authored identity, template/group and location/partition agreement; more than300 completions and100 pending activities are required. Actual execution remains blocked/unqualified. |
| R17: Authored template/individual proof | The sample initially ignored the saved template key and contained no explicit authored individual. | Sample source corrected. It imports unique authored template/group keys, validates references and creates one explicit stable individual alongside1000 generated people. This is a bounded example convention, not a new native schema registry or general importer certification. |
| R18: Partial generated-source edits | A partial classgen invocation left Animator.hpp modified and Animator.cpp deleted, outside AI1 scope. | Latest status reread no longer contained those unrelated generated changes. Final diff/source manifest must continue to exclude accidental classgen drift. |
| R19: Durable namespace exclusivity | Distinct live Lua population owners could otherwise independently create people in the same durable World namespace, bypassing single-owner expectations. | Corrected in source. The first successful Create binds that owner's durable World; subsequent mixed-World creation rejects, and another non-stopped owner cannot claim that World. This is a deliberate narrow composition constraint, not cross-host ownership or a universal durable identity registry. Its new binding controls remain unexecuted. |

Userdata declarations now live directly in namespace `gargantuan`, avoiding an
invalid template specialization inside an anonymous namespace. Method helpers
and existing protected native dispatch retain their owners. Engine::Step retains
its ScriptRuntime shared owner across callbacks; ScriptEngine shutdown stops
population bindings. No obvious additional C++ registration issue was found by
source inspection. Linking and executing the complete Engine remain separate.

## Executed evidence inspected

The reviewer inspected retained result logs; this review lane did not independently
rerun the binaries. Both compile logs name PopulationFoundationTests.cpp,
PopulationRuntime.cpp and GameplayZones.cpp. Those logs alone do not carry a
complete compiler command or source-input manifest. The subsequently supplied
native receipt (original private evidence retained outside this public source snapshot) records MSVC19.50.35728,
Release `/std:c++latest /EHsc /W4 /O2`, ASan `/std:c++latest /EHsc /W4 /Od /Zi
/fsanitize=address`, exit codes and exact tested source hashes. The reviewer
compared its PopulationRuntime.cpp, GameplayZones.cpp and
PopulationFoundationTests.cpp hashes with the live source; all three match.
The [campaign ledger](AI1PopulationQualification.md) preserves measured scope.

| Evidence | Observed fact | Scope |
| --- | --- | --- |
| `.validation/population-native/release/PopulationFoundationTests-result.log` | `[AI:Qualification] 35242 checks, 0 failures` | Standalone native records, scheduling, cancellation, identity churn, partitions, query filters, zones, overload recovery and retirement exercised by the test source. No Engine/VM/Studio. |
| `.validation/population-native/asan/PopulationFoundationTests-result.log` | Same35242 checks,0 failures; source/flags pinned in native receipt | Native core/zone memory-safety control. Not a whole-Engine sanitizer, leak, Linux UBSan or installed-product receipt. |
| Native benchmark JSONL |15 configurations:100/1000/10000/50000/100000 records crossed with0/10/100 active; zero physical Characters; population-turn durations, requested allocations and process-private readings | A population turn is not EngineStep. Does not establish complete AI or physical Character capacity. |
| Integrated native scenario | Receipt/source check22 unique committed arrivals,44 zone exits,31 surviving records and zero live records/activities after retirement | Native record/zone/partition/fidelity/pause/cancellation/overload convergence; does not execute a VM, Engine or authored Script. |
| [Storage alternatives](AI1StorageComparison.md) | Standalone CLI table/column controls, recorded timing/GC-accounted bytes | A different VM control without Engine/native-boundary integration or complete scheduler metadata. |
| Four-translation-unit syntax control | Inspected `.validation/population-native/syntax-final-receipt.json`: exit0, SourceStable true for LibPopulation.cpp, ScriptEngine.cpp, Engine.cpp and PopulationEngineTests.cpp | MSVC `/Zs` only; not linked executable behavior, callback execution, convergence, pause or retirement proof. |

Observed artifact SHA-256 values:

- Release native result log:
  `8ef300a79be63d54948efcd73a4f4317ef1dd4e47ee33c5badc7de7372ba09cf`.
- ASan native result log: identical bytes and SHA-256 to the Release result log.
- Release native test executable:
  `a29d275162433f304c4903ce33d45446a370239800073433a6ce3752d3ce21a5`.
- ASan native test executable:
  `aadb037fec18be1f226cb7f26ad365e008fa7cb5ec4b1a4f4fbef1965207d5e7`.

An equal final log string does not mean equal compiler/runtime configuration.
Keep the distinct binaries/commands and source-input proof in the campaign
receipt. Hashes bind the inspected artifacts, not later source changes.

The syntax lane reports MSVC19.50.35728 with `/nologo /std:c++latest /EHsc /W3
/Zs /DGLM_ENABLE_EXPERIMENTAL`, task-local include paths to the exact vendor
trees, and a forced task header defining only AI1_SOURCE_ROOT. It compiled the
four translation units without linking or executing an Engine. The receipt
captures before/after stable source hashes. Later binding/fixture corrections
require a fresh corresponding syntax receipt and still do not become execution.

## Review source snapshot

These hashes identify bytes read during the independent review, not a claim
that each was compiled into an executable. Final changes require a new input
manifest or explicit unchanged-byte comparison.

| File | SHA-256 |
| --- | --- |
| `src/population/PopulationRuntime.cpp` | `6fdad974d41320fc34907508c3b6763cad5304ff91328cdc1f07ffad58154c7d` |
| `src/population/GameplayZones.cpp` | `850e118722eafc8999b7b7fa1c4f6d520f11985bc0ee7e1de0c2c0a49c688d59` |
| `src/scripting/LibPopulation.cpp` | `ab2fd96f8fe2175d58f2d81635a0f4082efdeb475f5e543e77d7831dcd5e8847` |
| `tests/PopulationFoundationTests.cpp` | `4ac66ba0ec958b4056eaa381c3b1e3d3cc7ff92ebd104c3b95876235bb60f4a3` |
| `tests/PopulationEngineTests.cpp` | `64ad2f282a4ddb6560bea98d534b4d4364edcb6284c3b38b129bbe871e2ca4bb` |
| `samples/PopulationSimulation/Server.luau` | `217f4771722240634deee889902a112bb7cde917340439b194356a3652d88bf9` |

## Required acceptance facts still unqualified

1. Link and run `gargantuan_population_engine_tests` against actual current
   Engine sources/generated files, with input and executable identity. Execute
   native deserialization/save/reopen, ordinary Script ownership, global Lua
   registration and the full1200-turn authored fixture. Prepared test source is
   not evidence that1001 people progressed.
2. Exercise binding deadline interruption, policy reentry/nested acquisition,
   repeated immediate work, excessive admission, removal/transfer during service,
   owner disable/destroy/run replacement and full Engine teardown. Core lease
   tests cannot substitute for VM lifetime and callback safety.
3. Prove multi-population sparse-partition progress with one busy first caller
   and ordinary work in other owners. Validate actual remaining turn allowance
   consumption; do not claim hard2ms execution or finite service under arbitrary
   overload. A long callback retains the existing VM/native interruption limits.
4. Exercise the actual standalone/RunService pause/hold lifecycle and resume
   without accumulated wall-clock debt. Current binding tests directly inject
   zero delta; the adapter intentionally withholds work on zero delta, whereas
   the native primitive separately permits an unpaused zero-delta turn.
   A later prepared Engine test adds a held SimulationTimeline; it is not yet
   executed. The sample now explicitly accepts Paused/no-work when that harness
   calls Engine::Step while held. Production host suppression of gameplay steps
   retains its existing owner. Source correction and syntax checking cannot
   establish that the prepared pause/resume assertions succeed.
5. Run scoped sanitizer controls for changed binding/Engine lifecycle and the
   integrated fixture. The standalone MSVC ASan result is not that proof.
6. Measure actual EngineStep distributions, VM boundary/allocation/GC costs,
   physical Character baselines and representative integrated record/fidelity/
   zone/partition workloads. Zero-Character storage measurements cannot qualify
   the requested independently varied Character matrix.
7. Prove the selected authored/inspection contract at its implemented boundary;
   retain [Studio handoff](../CurrentArchitecture/AI1StudioAndPersistenceContract.md)
   status. No production virtual Explorer/Properties implementation or installed
   Studio qualification was performed. Future EditorHost DTO names are not
   existing ordinary Instance mutation endpoints.
8. Keep durable restoration/checkpoint claims limited to actual executed proof.
   Foundation11 compatibility and existing provider architecture do not establish
   population checkpoint atomicity, crash recovery or migration. No new provider
   or population-specific database is justified.

Active-world paging has an additional explicit limitation: the catalog revision
changes on schedule/complete as well as record mutation. A correctly rejected
stale cursor can therefore restart continually under continuous activity. The
bounded strict-revision query is coherent but does not guarantee eventual
complete enumeration of a continuously mutating population. Studio must use
bounded targeted inspection/restart policy; a future immutable read epoch or
other progress contract requires its own ownership and memory evidence.

The root reports remote native-worker SSH timeout during this campaign. That is
an environment blocker for the intended sustained Engine build/qualification;
it is not a source correctness PASS, permission to use an old Engine binary,
or permission to claim missing executions complete. Focused native controls and
source work remain useful, but the campaign acceptance gate stays open.

Final source reread additionally confirms the sample's Paused/no-work return and
the binding's durable namespace constraint. At that reread LibPopulation.cpp
was `11c6989af7b36ecbb66e13bf7240a34102e95d9266d4e7cec003b5a7c402b276`,
Server.luau was `7f816cd7dac1abe8dfbc65afd1617b06fa4a456f52c413dcc36dd2c4e0e8f654`,
and PopulationEngineTests.cpp was
`17cc044ecf710b9d992c2e259853ebc7ffe6039f86313f3092f6ab6583e65a21`.
Those changes postdate the first four-file syntax receipt inspected above. The
qualification lane is responsible for a matching final syntax receipt; no new
linked/runtime result is inferred.

## Independent architecture disposition

The selected direction preserves DataModel/Instance authority, existing native
Character motion, canonical authoring/history and provider boundaries. It avoids
per-generated-person Instances/coroutines and a universal ECS, new worker runtime,
replacement script scheduler or second Studio architecture. Static logical zones
are bounded and separate from exclusive simulation partitions and actual spatial
domains. Claims carry full identity/attempt/ownership, and dormant records need
no periodic work.

Proceed as a source-reviewed native candidate with scoped evidence. Do not mark
the complete AI Foundation1 acceptance criteria achieved until the missing
integrated execution and lifecycle facts above are established. AI Foundation2
can be scoped around physical embodiment/shared locomotion and bounded navigation
only after this foundation's remaining acceptance work is explicitly resolved
or accepted as a separately documented limitation by its owner.
