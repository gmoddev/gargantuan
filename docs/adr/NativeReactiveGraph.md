# Native reactive graph: RX1

Status: accepted implementation direction for RX1, subject to scoped qualification.

## Shared graph and ownership contract

One native graph belongs to a lazily allocated runtime per ScriptEngine. Native
records own generation-safe state, scope, dependency, invalidation and observer
identities. Arbitrary values and callback functions remain managed references in
the existing Luau VM. Handles do not own the graph or keep the VM alive. No new
scripting runtime, GC, thread or task scheduler is introduced.

Adapt Fusion's explicit tracking, lazy computed evaluation, equality-based
suppression, dynamic dependencies and reverse cleanup. Replace clock comparison
with monotonic revisions and deduplicated native invalidation worklists. Candidate
dependency edges are committed after successful evaluation; failed evaluation
retains prior and attempted dependencies for recovery. Failure is distinct from
a successful nil result. Preserve prior successful output internally; reads of
a currently failed computation report its error rather than pretending it is nil.

Value writes invalidate synchronously. Peek and the supplied Use pull current
dependencies. Observers are delivered at the existing Main script safe point,
never as arbitrary effects inside a setter. Explicit OnBind requests an initial
protected synchronous call. Batch nests and coalesces sink delivery; reads inside
it see prior writes, and it supplies no DataModel rollback transaction. Observer
writes become later bounded waves. Evaluation and propagation safeguards bound
work/depth/feedback, not the total size of an otherwise inactive graph. No graph
node has a per-frame task, coroutine or subscription merely by existing.

First-release Computed callbacks are pure. They cannot create resources, register
effects, mutate state or authoritative objects, or yield. They have no implicit
inner resource scope; a later resource-producing computed API needs a separate
admission/ownership design. Existing gameplay callback interruption budgets apply.
Cleanup/effect callbacks run under captured authority, never ambient trusted Core.

Root scopes capture a Script execution owner and domain. Child scopes inherit it.
Only that execution registers new owned callbacks/resources through the scope;
ordinary live state reads/writes can be shared within the same VM/domain. Cross-VM
and cross-domain handles are rejected even in an offline VM containing different
contexts. Script and VM retirement cancel callbacks and release native/Lua roots.
Explicit Destroy runs registered cleanup in reverse order, each protected;
implicit owner/VM retirement suppresses user callbacks while releasing resources.

Plain mutable Luau tables deliberately invalidate on repeated Set of the same
table. Primitive equality and NaN similarity suppress equivalent assignments;
reference-like equality is protected and non-yielding. Arbitrary table mutation
without Set is not observed. Mutable payloads remain owned by Luau, not WireValue.

## Public surface and exclusions

Frozen Reactive exposes Scope, Peek, Use and Batch. Scope offers Value,
Computed(function(Use)), Observer(State), Scope (child), OnCleanup and Destroy.
Writable state offers Set. Observer offers OnChange/OnBind with a disconnect
function. No property-binding, declarative construction, collection or animation
API is introduced. Existing Instances without consumers acquire no graph nodes.

RX2 will adapt property notifications and checked mutations with explicit alias,
authority, schema-generation, external-write and Tween ownership contracts. RX4
must reuse the native interpolation/easing facilities and separately implement
spring dynamics and retarget continuity. Graphs remain transient and are neither
serialized nor replicated. RX3 collections and RX5 inspection remain separate.
