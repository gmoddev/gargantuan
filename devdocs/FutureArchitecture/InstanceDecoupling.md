---
status: implemented
authority: non-normative
owner: runtime
source_base: d402e06b034a817c7d552829cb9b68a4f16eb565
---

# Instance decoupling roadmap

The starting [Instance.cpp](../../src/classes/Instance.cpp) had 1,887 lines.
This branch separates its implementation responsibilities. The handwritten
[public header](../../include/gargantuan/classes/Instance.hpp), generated
[declarations](../../assets/classes/Instance.luau), ownership model and
ordinary synchronous mutation contract stay fixed. The
[runtime contract](../CurrentArchitecture/FoundationRuntime.md),
[mutation gateway](../CurrentArchitecture/MutationGateway.md) and
[core invariants](../../docs/invariants/Core.md) govern each stage.

## Result on this branch

The [validation record](../Validation/InstanceDecoupling.md) links the
characterization suite, paired measurements, tradeoffs and outstanding
verification. The [implementation map](../CurrentArchitecture/FoundationRuntime.md#instance-implementation-boundaries)
describes the current files. This roadmap records the sequence and the
scope decisions on `refactor/instance-decoupling`. The
[combined qualification](../Validation/RuntimeNetworkIntegration.md)
rechecks this work with networking and #42 against the same main baseline.

The file moves came first. Helper extractions and optimization trials were
tested independently. Further separation put native descriptor construction
outside the Luau adapter, and moved GUI, service and spatial hierarchy
checks behind a source-private interface. Signal registration and
observation now have a separate implementation. The lifetime unit keeps
construction, identity, DataModel lookup and retirement. It separates
first publication from subsequent ID reads under one mutex and still
decides when to release observers.

One guarded regression test distinguished an attribute listener holding
a signal through retirement from a listener releasing its last external
handle during dispatch. Both the original engine and the extracted
implementation required that external owner. A separate correction now
holds the firing signal for the duration of delivery. The receiver still
retires synchronously and the active callbacks finish in the same order.

A follow-up after measuring changed attributes put validation and
candidate construction beside the existing attribute limits. The
private candidate owns only temporary data. Instance remains responsible
for the lifetime of the old map, the journal transaction, revision and
callbacks. The subsequent optimization reuses one size already measured
during input validation. The standalone collection validator still checks
every value.

## Dependency audit at the base

| Responsibility | Inputs and consumers | Boundary to preserve |
| --- | --- | --- |
| Lifetime and identity | DataModel counts, ObjectRegistry, service and GUI policy, Terrain, spatial protection, native reference cleanup | Main publishes identity lazily. Parent and owner are weak, children strong. Invalidate before callbacks. Retire edges synchronously even during signal deferral. Release the owning count exactly once. |
| Hierarchy | SetParentInternal, TagIndex, BlockGrid, world routing, MutationGateway and PreparedGridTransfer | Validate the proposed ancestry and entire bounded subtree. First adoption installs tags with rollback. Unparent keeps scope. Preserve terrain and GUI exceptions and deferred notification ownership. |
| Observation | Signal, ReactiveRuntime, generated setters and special derived properties | Native invalidation precedes public callbacks and never evaluates Luau. Keep the optional observer state complete at construction, destruction and reset. Ordinary unobserved writes allocate no signal. |
| Queries | ParentReference, Children, frozen class metadata, native and generated Luau calls | Preserve strict ancestry, nearest parent first, direct versus recursive matching, duplicate names, exact versus inherited class identity and missing results. |
| Clone and persistence | InstanceSerialization, BlockGrid segments, domain terrain, script code, object references | Preserve bounded semantic copy, journal suppression windows, internal remapping, external edges, archivable checks, detached results and failure cleanup. |
| Publication | ChangeJournal, schema, WireCodec, tag and sparse state, replica suppression | Preserve per-scope batch endpoints, creation before current values, parent before tags, child order and suppression. No transport changes. |
| Dynamic state | Attribute validation, extension and custom definitions, DataModel revision | Keep permissions, bounds, typed defaults, sparse erasure, no-ops, rollback and distinct journal payloads and signals. |
| Property mutation | Generated setters, reflection, TweenRuntime, prepared eligibility, spatial policy | Keep admission and error precedence, reference scope checks, enum normalization, concrete reset and distinction between ordinary and prepared writes. |
| Luau | Userdata registration, service resolution, native callbacks and schema-generated methods | Preserve dispatch precedence, caller capabilities, enum identity, checked conversions, destroyed diagnostics and allocation-local equality. |

**Ordering is observable.** The parent-change worklist pops the last
pushed child first. Descendant removal/addition uses that captured order,
including at common ancestors. Queries, publication and ancestry traversal
visit siblings in insertion order. Ancestry callbacks recheck both parent
edges and skip moved or destroyed children. Reparent commits the edge and
journal before synchronous notification, then advances the ordinary revision.
Ordinary property changes advance revision before notifying. A single shared
walk or transaction would change those distinctions.

## Stages and decision gates

1. Add native characterization for order, reentry, failure, ownership,
   retirement, clone and mutation. Measure the unchanged production code with
   an opt-in Release benchmark. Keep fixture setup and verification out of
   timed loops where applicable.
2. Isolate queries and bindings to existing children, then semantic cloning.
   Compare traversal, reference and persistence tests against the baseline.
3. Isolate Luau dispatch and conversions, bounded dynamic state, then ordinary
   property validation and publication. Preserve one definition of each
   conversion and registration. Exercise reflection, prepared commits, reactive
   observers and script integration.
4. Separate parenting from lifetime. Keep ownership and journal decisions in
   Instance members, with explicit private helpers for self-contained checks.
   Re-run callback, adoption, GUI, spatial and retirement coverage.
5. Evaluate any optimization separately against the extracted implementation
   and original binary. Retain it only with matching behavior and repeatable
   benefit. Re-run broader integration tests and matched timings on the final
   source. Report total lines across all units, new dependencies and unresolved
   limits alongside the size of Instance.cpp.

Use an isolated, leased remote build. Before each heavy run check for
independent builds and timings too. Preserve the baseline executable, use
the same toolchain, options and work per sample, alternate comparison order,
and report variability. Investigate adverse results with repeats and narrower
comparisons. A noisy timing is inconclusive. Do not use a timing threshold as
a correctness test. No new registries, public hooks, ownership paths,
pre-removal events (KI-005), protocol edits or changes to the compatibility
stub for IsPropertyModified are in scope.

## Remaining boundaries

- The optional native observer state stays complete at construction,
  reset and destruction via a source-private header. Keep its ownership
  with the Instance. Public signals can reenter, disconnect or retire
  the receiver. Native callbacks may only invalidate reactive state.
- Keep edge installation, DataModel charges, tag rollback and deferred
  notification handoff in the existing member. The world-owned terrain
  edge depends on private access. Avoid extending friendship just to
  shorten this method.
- The public declaration and generated base still pull in reflection,
  scripting, identity and journal definitions. Reducing those common
  headers is a separate compatibility and generator task.
- Preserve the independent walks for query preorder, saved clone nodes,
  descendant events, live ancestry delivery and publication. Any future
  shared implementation must preserve each walk's lifetime, bounds,
  order, callback and failure behavior.
