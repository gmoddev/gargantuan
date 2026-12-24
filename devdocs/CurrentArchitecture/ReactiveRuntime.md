---
status: current
owner: runtime
related_code:
  - src/reactive/Graph.cpp
  - src/reactive/ReactiveRuntime.cpp
  - src/scripting/ScriptEngine.cpp
  - src/scripting/ScriptScheduler.cpp
---

# Native reactive state

The [native graph](../../docs/adr/NativeReactiveGraph.md) owns reactive state. [Property bindings](../../docs/adr/NativePropertyBindings.md) connect it to Instances. The shipped ReactiveCollections module implements [scoped collections](../../docs/adr/ReactiveCollections.md).

## Public API

The frozen `Reactive` global supplies `Scope()`, `Peek(StateOrConstant)`,
`Use(StateOrConstant)` and `Batch(Function)`. A scope supplies `Value(Initial)`,
`Computed(function(Use) ... end)`, `Observer(State)`, `Scope()` for a child,
`OnCleanup(Function)` and idempotent `Destroy()`. Only mutable state accepts `Set`.
Calling Set on a computed is an error. Use is valid during a computation; retaining
its supplied closure and invoking it later or inside another computation is an error.

Computed construction is lazy. Peek pulls a current result without registering
a dependency; Use pulls and registers one. Observer construction establishes an
initial current value, but allocates no recurring subscription without a listener.
`Observer:OnChange(Function)` and `:OnBind(Function)` return a disconnect function.
Callbacks receive no arguments and read state explicitly. OnBind also requests
one immediate protected call. Subsequent delivery happens at the end of the
existing Main ScriptEngine scheduler turn. An unchanged computed result suppresses
delivery. Observers whose callbacks fail are suspended; reconnect explicitly.

Primitive and immutable/reference equality suppress equivalent writes. NaN is
similar to NaN. A plain mutable table always invalidates when assigned, including
the same table; changing a table field without Set is not observable. Frozen plain
tables use identity. Tables with metatables and userdata use protected equality;
Instance identity and destroyed-object behavior remain their existing userdata
contracts. Equality errors reject the write without committing its new value.

## Graph and consistency

The engine-free Graph owns generation-checked slot records, forward/reverse
dependencies, cached results, monotonic revisions, pending observer identities
and scope cleanup entries. The adapter retains arbitrary Luau values directly in
the existing VM registry. No WireValue conversion, VM, thread, per-node coroutine
or separate task scheduler is added. Dependency containers are lazy: unused
nodes do not construct three empty hash containers. Containers retain capacity
after use until their node retires; allocator traffic is not a live-byte estimate.

Set commits synchronously and invalidates the reachable dependent closure.
Reads demand current values. Successful computation replaces dependency edges;
failed computation keeps the union of previous and attempted dependencies so
a later relevant write can recover it. The last successful result remains owned
internally, but reads of a failed node report an error. Direct/indirect/dynamic
cycles and excessive evaluation depth unwind without leaving a node evaluating.
Private evaluation outcomes finish exception handlers before a caller raises a
failure again. This avoids recursive Windows SEH dispatch growth during deep
rejection while preserving failed-edge recovery and pending budget retries.

Batch nests, permits immediate reads of earlier writes, and coalesces deferred
observer delivery. It is neither rollback nor a transaction over the DataModel:
prior writes survive an error. Ordinary reads can observe intermediate states
between separate writes. Within a sink delivery, pulled dependencies are current;
observer writes may create later delivery waves. No global total-node cap is used.

Flush uses defaults of 65,536 charged work units, 64 deliveries per feedback
observer and configured native evaluation depth 512. Effective native evaluation
and reentrant effect depth is capped at 64 on Windows and 512 elsewhere to
protect the native stack; callers can request a lower allowance. These are safety allowances rather
than a frame-time promise. A single invalidation closure completes atomically and
may exceed the work allowance; Flush stops at its next safe boundary. Pending
ordinary work survives to the next turn; repeated feedback suspends its observer.
The VM's own stack and callback interruption limits can reject a deep authored
chain before the native depth allowance. Reads/Set and cleanup are synchronous
and do not promise a hard elapsed-time budget for arbitrarily large graphs.

## Authority and lifetime

Each ScriptEngine creates its runtime lazily. Unused VMs pay a null pointer check
at the existing safe point. Inactive graphs have no timer, invalidation scan or
per-node scheduled work. Only pending effects and queued GC retirements are drained.
Server/client/editor/Compute graphs are never implicitly shared, serialized,
persisted or replicated. RX1 supports Main VM execution in the original domain.

Scopes belong to a creating Script execution and domain. Another live Script
in that same VM/domain can read/write shared state, but cannot register resources
or callbacks into the first Script's scope. Each registered callback captures its
actual registration authority. Computed/equality callbacks have read-only Engine
capabilities and cannot mutate native reactive state, construct Instances, connect
signals, schedule tasks, dispose resources or yield. Ordinary mutable Luau tables
and globals are not transactionally sandboxed: authors must keep processors pure.
Observers, initial binds and explicit cleanup retain captured authority, with
yielding prohibited. No propagation grants ambient Core authority.

Explicit Destroy runs reverse registration cleanup, protecting each callback
independently. Script retirement/disable/restart, VM replacement and shutdown
retire native resources and registry roots without running arbitrary user cleanup.
External handles become stale; they never bind a reused slot. Retained handles
keep their scope lease, but not the runtime alive. GC is a fallback; it does not
replace explicit and owner retirement. Deferred GC retirement during computation
drains at a safe boundary. Native and lease cleanup of nested scopes is iterative.

Detached bootstrap task/signal callbacks with no published issuing Script cannot
register a new scope when their weak owner cannot be recovered. Create scopes
at the managed Script root instead. Native bootstrap with execution generation
zero is intentionally ownerless. Ordinary published Scripts and callbacks
dispatched by Reactive retain their existing owner identity.

## Native property sources and bindings (RX2)

`Scope:FromProperty(Target, Name)` returns a read-only state over an eligible
reflected property. Initial admission checks readability; reads enforce current
caller authority even for a cached source. Native commits dirty adapters without
running Luau, and demand reads pull the current getter. Same scope, target,
property and captured capability mask share a source. Other scopes own separate
subscriptions. No polling or broad graph census occurs on a frame.

An Instance gains one empty native observer pointer (8 bytes on qualified x64),
with no registry allocation until observation. Only ReactiveRuntime can subscribe
to this private native channel. Generated/checked/custom commits and Parent,
simulation poses, semantic attachment publication, runtime audio facts and GUI
geometry/interaction/editing/content commits invalidate their consumed adapters.
Canonical Tween groups supply actual alias notification names. Camera FOV/ratio
sources additionally consume viewport size. Read-only geometry changes are
visible at their layout commit, rather than before layout has run. Native
invalidation adds no public Lua signal or authoritative journal change.

`Scope:Bind(Target, Name, State)` validates and applies the initial output
synchronously and returns an idempotent `Binding:Disconnect()` handle. Later
outputs use RX1's deferred safe point. Type, enum identity, range/reference,
hierarchy, target identity, schema generation and captured write authority are
checked before every write through ordinary checked property mutation. Hidden
or unreadable properties, signals and nonwritable sinks are ineligible. Invalid
later outputs preserve the previous valid property and suspend that effect;
disconnect and bind afresh to recover. Destroying a target releases its sources
and sinks. Schema replacement rejects cached downstream reads and retires the
old reactive runtime at its next safe point; use the replacement VM.

Binding claims are exclusive per ObjectId and semantic property group. A second
binding or active/paused Tween claim is rejected; Tween Play rejects a live
binding before cancelling other playbacks. Disconnect releases the claim.
Authorized imperative writes remain legal. The bound expression reasserts only
after its next changed output, not on every frame or equal Set. DataModel remains
authoritative; replication and persistence receive ordinary committed values,
without serializing a reactive graph.

## Declarative Instances (RX2)

`Scope:New(ClassName, Properties)` creates and owns an ordinary Instance.
`Scope:Apply(Target, Properties)` hydrates and borrows an existing target. Both
return the Instance. The direct two-argument API follows the retained research;
ordinary setters do not accept state wrappers. Literal properties create no
binding; readable states create scoped sinks. Alias duplicates, malformed plans,
invalid initial outputs and unavailable events fail preflight. Properties apply
in deterministic order, publishing Parent last. New failure destroys its target;
Apply failure preserves its borrowed target and retires installed resources.
Unexpected native setter failure can leave an accepted prefix of literal writes;
hydration does not promise transactional rollback of arbitrary setters.

`[Reactive.OnEvent(Name)] = Callback` connects the native event, forwards its
ordinary arguments, and invokes the callback under its actual registration
authority with yielding prohibited. A failed callback diagnoses and disconnects.
Owner/scope/target/VM retirement disconnects it without firing user cleanup.

`[Reactive.Children]` accepts Instances, nil and nested static tables, or one
readable state producing that form. Duplicate children, table/hierarchy cycles,
depth over 64, more than 4096 children and more than 16384 traversed table-storage
slots are rejected. Repeated shared tables count again against the traversal
allowance, preventing exponential empty-list expansion. Readables nested inside
the list are unsupported; map to one whole-slot state instead. Adopted children
require an already adopted target in the same DataModel. A detached newly owned
child can be attached during New. Replaced children are detached, not implicitly
destroyed. Cleanup detaches still-owned relations; independently owned child
scopes decide lifetime. External target Destroy retains ordinary descendant
destruction. Each composition has a hidden child scope, retired immediately on
target destruction; parent scope/Script retirement cleans it even if no returned
handle is retained. Borrowed targets survive scope cleanup.

The existing Engine frame reconciles GUI before the final ScriptEngine safe
point. A source write is synchronously visible to demand reads; a deferred text
sink may reach the following frame's layout. RX2 does not move observer delivery
earlier. Complete-interface controls use two ordinary frames for every lane and
verify delivered text/geometry, without claiming compositor/pixel coverage.

## Collections and components (RX3)

Components are ordinary Luau functions accepting a scope and application props.
They use the same New/Apply/property/event APIs; no component class registry or
second scheduler is introduced. Collection factories are nonyielding effects
invoked once per admitted item lifetime under the original creating execution.

| Method | Factory arguments | Identity / output |
| --- | --- | --- |
| `Scope:ForValues(Input, Factory)` | `ItemScope, ValueState, KeyState, IndexState` | Raw value identity, duplicate occurrences and exact-key preference before roaming; input keys map to returned outputs |
| `Scope:ForKeys(Input, Factory)` | `ItemScope, Key, IndexState` | Input-key identity; returned key (literal or readable) maps to current input value |
| `Scope:ForPairs(Input, Factory)` | `ItemScope, Key, ValueState, IndexState` | Input-key identity; factory returns mapped key and value, each literal or readable |
| `Scope:Keyed(Input, Selector, Factory)` | `ItemScope, Id, ValueState, IndexState` | Dense input array; pure `Selector(Value, Index)` supplies unique ID; dense returned outputs |
| `Scope:When(Condition, Factory)` | `ItemScope` | Truthy condition owns one item; false/nil retires it; output has zero or one entry |

Methods return a native readable state containing a frozen output snapshot.
Input can be a table literal or readable. Nil mapped keys or values omit that
entry; Keyed factories should return nonnil values to retain a dense output.
IDs and map keys are finite numbers or strings up to 256 bytes. Input tables
must have no metatable, at most 4096 live entries and at most 16384 allocated
array/hash slots. A private native helper checks storage before iteration.
Dense Keyed matching is O(N); general mapping sorts numeric then string keys
(O(N log N)) to define stable Index values. Matching itself is linear.

Replacing a frozen record with the same explicit ID updates its ValueState,
preserving its scope, event connections and Instances. Reorder updates IndexState;
bind LayoutOrder to IndexState for GUI ordering. Retained children are not
unparented/reparented to reorder. Dense initial Children traversal is numeric;
nonarray Children map traversal retains RX2 compatibility. Membership application
uses linear pointer sets without making addresses public identities.

This is snapshot reconciliation with incremental item lifetimes and graph
invalidation, not an in-place table-delta protocol or implicit deep tracking.
Reassigning mutable records can invalidate every such row; freeze records and
replace the changed record for precise invalidation. No collection scan runs on
an idle frame. The mapper has one per-VM lazy cached methods table; it captures
no Script, instance, scope or elevated authority, and is outside per-graph roots.
Its source ships with Player runtime distributions and source kits.

Invalid initial input or a failed initial factory raises and destroys provisional
scopes. A later admission failure diagnoses and preserves the previous valid
entries/output; provisional items retire and a valid new input can recover.
Tentative existing item values are restored before returning from failure.
Arbitrary factory side effects and shared table mutations cannot be rolled back.
Independently failing mapped computeds still use RX1 failed reads and RX2 sink
suspension; collection admission recovery is not a general error boundary.
Explicit removal/disposal runs per-item cleanup; owner/VM/schema retirement
keeps the established suppression of arbitrary user cleanup.

An ordinary computed slice can window a large application inventory before
Keyed admission. The Client [inventory example](../../docs/examples/ReactiveInventory.client.luau)
materializes 50 of 5000 records and preserves overlapping item identities on
page changes. This is an explicit application policy, not automatic
virtualization. Installed Studio workflows and GPU/compositor claims remain
separate foundations.

## Native animation states (RX4)

`Scope:Tween(Goal, TweenInfo?)` and
`Scope:Spring(Goal, FrequencyHz?, DampingRatio?)` return read-only states usable
by Peek/Use, derived values and ordinary declarative properties. Goal and each
parameter can be a literal or same-domain readable state. The initial output is
the initial goal; construction schedules no movement. The
[animation ADR](../../docs/adr/ReactiveAnimation.md) records the decisions.

Goal/configuration observers run at existing graph safe points under captured
registration authority. Tween retargeting starts from the last published value
and resets its duration/delay. Spring retargeting preserves internal position
and velocity. A plain native value track publishes typed snapshots and invalidates
the graph without running goal processors or sinks in the animation phase.
Property delivery remains deferred; GUI layout may require the following frame.

Tween states reuse TweenRuntime's exact timeline sampler, TweenInfo validation,
all 11 easing families/3 directions, repeat/reverse/delay semantics and native
Interpolation kernels. Supported values are number, Vector2, Vector3, Color3,
UDim, UDim2 and CFrame. Scalar numbers retain double representation. UDim offsets
use existing rounded integer kernels; CFrame uses shortest-arc rotation.
Booleans, strings, tables, enums, references and arbitrary userdata reject.
The native value type cannot change during an animation lifetime.

Springs solve `x'' + 2*zeta*omega*x' + omega^2*(x-goal) = 0` analytically, with
`omega = 2*pi*FrequencyHz`. Under-, critically and overdamped cases use stable
trigonometric/exponential forms, including limits near critical damping.
Frequency must be finite in 0.0001–1000 Hz, damping in 0–100. Zero damping permits
persistent oscillation. No loop integrates missed substeps. Spring supports the
component types above except CFrame; matrix-element interpolation does not define
a valid manifold/velocity spring. Internal positions/velocities remain doubles,
including UDim offsets; only publication rounds to the native representation.
Once each component's position error is at most `1e-5*max(1,abs(goal))` and speed
at most that tolerance times omega, the source snaps to the exact goal and zero
velocity. These tolerances are a settling policy, not a frame-time target.

Animation state methods are `Pause()`, `Resume()`, `Stop()`, `SetPosition(Value)`,
`IsAnimating()`, plus Spring's `GetVelocity()`, `SetVelocity(Value)` and
`AddVelocity(Value)`. Pause removes the track while retaining its trajectory;
Resume validates current inputs and continues it. Stop freezes, resets timing
and zeros velocity; a changed input or Resume can start motion again. SetPosition
publishes immediately and resets a tween's start/time; Spring keeps its velocity.
Velocity/position operations require the same native type. GetVelocity and
IsAnimating are nontracking snapshots, not separate reactive sources. Typed UDim
velocity accessors round offsets and can reject an unrepresentable derivative.
Controls require the creating scope's live execution and effect permission;
ordinary same-domain readers can query. Animation state does not accept Set.

Direct animation properties require the canonical reflected Tweenable opt-in,
and direct integer sinks round before native range/property validation. This
check also runs in New/Apply preflight. Binding alias claims, competing property
Tweens, authority, target/schema identity, bounds, checked setters and retirement
remain the RX2 mechanisms. Ordinary derived computed presentation states retain
RX2 binding semantics; Tweenable is animation API policy, not permission to bypass
checks or a prohibition on authorized imperative writes. An animation value is
owned by its scope, independently of any one target consuming it.

Value tracks share TweenRuntime's existing simulation-driven pre-PreSimulation
phase. They use no wall clock, hidden Instance, per-value task or separate timer.
At most 1024 value tracks are runnable per VM, separately from 1024 ordinary
property playbacks. New tracks registered during a step wait until its next step.
Paused, stopped and settled values have no scheduler membership or per-frame
graph traversal. Active tracks check only their bounded input identities. Invalid
or negative frame deltas do not advance either scheduler lane. Zero delta accrues
no time; a zero-duration tween whose delay has elapsed still completes at that
sampling boundary, matching TweenService. A paused track remains unscheduled.

Initial input/configuration failure rejects admission and releases provisional
nodes. An invalid later native goal/config/sample stops that trajectory, keeps
the last valid output, clears failed motion and emits a bounded diagnostic.
Valid input changes can recover; a failed goal computed still follows RX1's
failed-read/observer-suspension contract, requiring recreation/reconnection.
Sink failure keeps RX2's previous-value and suspension contract. No rollback of
arbitrary user effects is promised. Scope/Script/schema/VM retirement removes
native tracks and graph/registry roots, suppressing implicit user cleanup.
The graph's native-byte estimate excludes animation adapter records; Lua heap,
registry roots, native allocation traffic and process-private growth remain
distinct measures.

## Integration handoffs

Mutation within arbitrary Luau tables remains unobserved. Fixed-duration tweening
and stateful spring integration retain different contracts. RX5 creator tooling
uses the existing optional verified Studio language owner and the source-owned
`docs/types/Reactive.d.luau` definitions for free-library method discovery. Opaque
handle types distinguish supported operations; payload/property compatibility
and authority remain dynamically checked. No graph-inspection authority, native
pointers, registry references, component runtime or scheduler is exposed.

Fusion adaptation and the full MIT notice are retained in
[the provenance register](../../cmake/notices/FusionProvenance.md). Gargantuan
remains MPL-2.0; historical third-party notices remain applicable independently.
