---
status: current
owner: runtime
last_verified: 2026-08-21
related_code:
  - include/gargantuan/scripting/ScriptSecurity.hpp
  - src/classes/Script.cpp
  - src/datatypes/Signal.cpp
  - src/scripting/ScriptSecurity.cpp
  - src/scripting/ThreadEngine.cpp
  - src/scripting/TaskScheduler.cpp
  - src/scripting/ScriptScheduler.cpp
  - src/Engine.cpp
  - src/services/ProcessService.cpp
related_adrs: []
---

# Script execution domains and capabilities

The large-world candidate adds [isolated buffer computation](ComputeRuntime.md)
under the [accepted campaign decision](../../docs/adr/IsolatedBufferCompute.md).
Its worker states receive explicit zero capabilities and no gameplay VM,
DataModel or native Engine userdata. Focused native security/lifetime checks
passed in the candidate; complete gameplay qualification remains pending.
The isolated workers use native-owned GC pacing under their unchanged heap
quota: goal 125 percent and one protected requested 64 KiB step after successful
calls, after clearing per-call Lua roots. Maintenance is charged to the same
job deadline and worker, never retries allocator failure, and grants no worker
collector control. Native calls and atomic GC phases remain soft timing bounds.

## Implemented now

Tween handles capture the creating execution's identity and generation, including
creation through inherited task/signal contexts. Script retirement disconnects
their completion callbacks and retires native playback; ordinary successful
coroutine return keeps that execution live. Play/Resume captures the invoking
context's existing capabilities for deferred checked writes, while handle
lifetime remains with the creator. No tween grants authority from its native
implementation or from an ambient Core frame callback. See
[TweenRuntime.md](TweenRuntime.md).

Gargantuan represents five script execution contexts: `Core`, `PreRun`,
`Studio`, `Server`, and `Client`. A domain identifies where code is executing; it is not
a numeric trust level. Authorization is an explicit capability-set test, so a
Client context granted one operation can perform it while a Core context
without that capability cannot.

The initial capabilities are `ReadDataModel`, `MutateDataModel`,
`EditorCommands`, `SelectionAccess`, `ViewportControl`, `FilesystemRead`,
`FilesystemWrite`, `ProcessControl`, `NetworkSend`, `NetworkReceive`, and
`DefineSchema`.
`CoreTrusted()` currently grants the complete set for existing engine-internal
execution. EditorHost uses `StudioCoreUi()`, which grants only
`ReadDataModel`, `MutateDataModel`, `EditorCommands`, `SelectionAccess`, and
`ViewportControl`. Every viewport transport, configuration, camera, capture,
and picking request enforces `ViewportControl` at EditorHost dispatch. The
grant does not expose renderer or shared-memory implementation handles to Luau.

Regular Scripts enter `ServerRuntime()` or `ClientRuntime()` according to their
`RunContext`. Both profiles grant gameplay DataModel read/mutation and the
existing bounded network send/receive capabilities. They do not grant Studio,
viewport, editor, selection, filesystem, process, or schema-definition
authority. Engine-shipped player modules run as an ordinary client-context
Script and receive no privilege solely from their shipped location.

`InstanceProperty` metadata carries readable domains, writable domains, and
required read/write capabilities. Native Luau property dispatch enforces that
metadata. `MutationGateway` also captures and enforces the submitting security
context, including when a worker command is later drained on Main. Studio
mutation remains an EditorHost command applied by the gateway; Studio never
receives an authoritative `Instance` pointer.

Generated native method metadata can require a script capability. Luau method
dispatch enforces it for inherited methods as well as methods declared on the
concrete class. `Instance:Destroy()` and `Instance:ClearAllChildren()` require
`MutateDataModel`; network-only inbound handler contexts cannot invoke either.
Ordinary Server and Client runtime profiles already grant that capability.

Dedicated script Source reads require EditorCommands plus ReadDataModel;
Source writes require EditorCommands plus MutateDataModel and pass through the
MutationGateway with project scope, stable identity, UTF-8/size validation, and
the expected SourceVersion. `Source` itself is Engine-only reflection state and
generic `SetProperty` rejects it. Server/Client code and ordinary project
scripts do not receive the EditorHost session token or source operations, so
Studio authoring does not create a gameplay source-disclosure path.

Minimal Play startup also requires EditorCommands plus ReadDataModel. The host
serializes the current authoritative state into a distinct runtime DataModel and
constructs the normal Script VM against that graph. Runtime code receives no
EditorHost token, project transaction/history object, Studio-domain grant,
filesystem, process, viewport, or schema capability. `SendPlayInput` is a native closed HostEvent adapter
guarded by ViewportControl; it is not a general IPC or capability delegation surface.

Task scheduling and Luau signal connections capture the current context and
restore it whenever a continuation or callback resumes. A native event fired
later from ambient Core therefore cannot upgrade the callback that an ordinary
runtime Script registered. Signal Wait uses the same rule. `task.cancel`
uses the live thread handle within its own VM and releases only pending
scheduler roots. The scheduler retains ownership of every pending deferred
entry while its peers run, so cancellation and shutdown can reach later
callbacks in the same step. Running continuations, independently rooted waits
and requests, and the captured contexts of surviving tasks retain their own
lifetimes. `ProcessService`
checks `ProcessControl` for exit and stdout operations; ordinary player/runtime
profiles do not receive it.

Activation and enablement are independent. Engine binds existing and newly
added DataModel descendants into the Script queue. A disabled turn consumes
the queue entry. Returning from the top level also removes it. Setting
Enabled true changes a disabled Script to Idle without inserting a queue
entry. A still-queued Script that disables and enables itself during its
initial resume returns Idle and remains eligible on the following Step.
This differs from toggling after completion. Re-entry as a descendant can
admit an idle Script again. Removal drops pending admission, and destruction
prevents a new run. See `ScriptActivationBoundary` in ReactiveInstanceTests.
These are ordinary queued turns. Direct native bootstrap is a separate path.

The Script activation queue snapshots its members after the ready-task pass
in `ScriptEngine::Step`. A Script added before this snapshot can run in the
same step. A Script added by another root during dispatch waits until at least
the next step. Removing a pending Script skips it unless it has been requeued
before its turn. Destroying it prevents requeueing.
The engine retains one weak cleanup entry per Script across restarts and
removes expired entries incrementally during registration and ordinary steps.
Shutdown cleans the remaining live Scripts in first-registration order before
closing the VM. Tracking a detached bootstrap Script does not publish its
ObjectId or add a journal record.
Each Script binds its `script` global in its own sandbox before loading source.
Yielded Script coroutines and their deferred tasks keep that binding when
another Script starts; starting a Script does not overwrite the main VM global.
After a finish or error, Script releases its own coroutine root after the
current `lua_resume` returns. Task, signal, Remote and entitlement completion
paths notify the owning Script when its yielded original thread terminates.
The bounded managed-Script pruning pass also retires threads completed or
closed through Luau's own coroutine functions after their terminal state is
observed on an engine Step.
Deferred tasks, signal callbacks and Remote requests retain their separate Lua
roots; completing the initial Script does not cancel them. A still-yielded
Script keeps its own root until completion or explicit cleanup.

Engine destruction stops new Script activation, scheduled/deferred task
admission and tracked Lua handlers before destroying services or descendants.
Active Lua calls keep the native VM alive through their return/error boundary;
this lifetime pin grants no capability and does not replace their captured
security context. A stopped runtime cannot begin another queued callback just
because its physical VM is still temporarily alive.
Current native call sites enter `Script::Step` through `ScriptEngine`, which
registers the Script for VM cleanup first. An external native host calling
`Script::Step` directly must keep the Script and VM alive through that call.

The current context is thread-local and defaults to trusted Core for backwards
compatibility with engine-owned call paths. New untrusted script entry points
must establish a `ScriptSecurityScope` before dispatch. Treating the default as
an ambient permission for new code is prohibited.

`PreRunRegistration()` grants only `DefineSchema`. The native bootstrap selects
the project registration source and installs this context; being in the
`PreRun` domain, using a `Game` namespace, or having `Game` provenance does not
authorize registration. The callback also requires the lifecycle to be in its
hidden-candidate `PreRunRegistration` phase. Freeze remains authoritative even
if a context retains the capability. PreRun receives no DataModel mutation,
filesystem, process, network, Studio, or viewport capability.

`Schema:RegisterClass` follows the same rule as enum and extension registration:
it requires both the hidden `PreRunRegistration` lifecycle phase and the native
`DefineSchema` capability. The resulting class grants no construction or
mutation authority. Runtime construction and custom property writes continue
to require the ordinary DataModel mutation path after the registry is frozen.

### Ordinary signal lifetime

Ordinary gameplay `Connect`, `Once` and `Wait` registrations belong to the
signal and its VM. The captured Script context identifies the caller and
preserves its capabilities. It does not cancel these registrations when the
issuing execution finishes, is disabled, restarts or is destroyed. In
particular, a pending Wait can resume from its independent root after the
Script root has been released. Replacing authored source between Play
sessions starts a fresh runtime. Editing source alone does not transfer
registrations to a new execution.

Explicit disconnect releases the ordinary Lua reference. Once marks its
connection spent before invoking the callback. Destroying a publishing GUI
object disconnects its listeners, and VM shutdown disconnects the tracked
registrations before closing Luau. The application presentation host can
also retire its own tracked connections. None of these operations rewinds
an already running callback.

For non-yielding callbacks that must retire with their Script, use the
[reactive event binding](ReactiveRuntime.md) on a retained scope. This
consumes the existing owner and execution generation. It leaves unrelated
registrations on the same publisher intact. See `SignalExecutionLifetime`
and `SignalWaitAndShutdown` in `tests/ReactiveInstanceTests.cpp`.

### Native shutdown from a gameplay callback

A native listener can stop [Engine](../../src/Engine.cpp) while a Script
is changing a property. Engine shuts down script dispatch first. It scopes
`CoreTrusted` to its own Workspace destruction and restores the caller's
context when that scope exits. [Frame tests](../../tests/EngineFrameTests.cpp)
exercise both server and client Scripts, verify direct Workspace destruction
is denied and check that the native stop grants no process control to the caller.

## Host runtime limits

A trusted host supplies [RuntimeLimits](../../include/gargantuan/runtime/Limits.hpp)
through `EngineProviderConfiguration::Limits` or the final ScriptEngine
constructor argument. The host profile is checked before the VM opens.
Invalid settings throw `std::invalid_argument`. Each engine copies its own
settings. Projects, replicated data and gameplay Luau cannot set them.

```cpp
EngineProviderConfiguration Config;
Config.Limits.Tasks.Capacity = 8192;
Config.Limits.Tasks.WarningAt = 6144;
Engine Runtime{World, Renderer, {}, Config};
const auto &VM = *Runtime.Script;
const auto Catalog = VM.GetRuntimeLimits().Describe(VM.Mode);
const auto Pressure = VM.Threads.GetQueueMetrics();
```

The native catalog reports key, owner, unit, scope, action, default, permitted
range and effective value. Query metrics on Main. Queue and turn settings
are fixed at construction. The default and hard capacity is 65,536 pending
entries across `task.delay`, `task.wait` and `task.defer`. At capacity,
admission fails before retaining another thread or its arguments. Cancellation
returns space. `WarningAt` defaults to zero (off). A positive threshold up to
capacity sets `AtWarning` while occupancy reaches or exceeds it. The host can
also inspect peak occupancy and full-queue rejections without installing a
callback on the enqueue path. Protocol limits, negotiated network limits and
persistent storage settings remain with their owning subsystems.

## Scheduler turn

[ScriptScheduler](../../src/scripting/ScriptScheduler.cpp) and Engine pin
the VM before acquiring a shared turn guard. An Engine frame reserves its
turn before mutations and dispatches after draw. A native callback cannot
start a second frame or run an extra `ScriptEngine::Step` or
`ThreadEngine::Step` during any of those phases. Standalone calls outside
a frame still drive their own turns. A paused root stops normal scheduling.
Otherwise persistence and Compute completions precede
[task dispatch](../../src/scripting/TaskScheduler.cpp), followed by managed
Script pruning, queued roots and the reactive flush. Shutdown stops
admission and releases every pending entry. [ThreadEngine](../../src/scripting/ThreadEngine.cpp)
retains the coroutine references, private arguments and captured authority.
Queued resumes borrow the VM pinned by the active turn until the last
coroutine reference is released. Immediate `task.spawn` acquires its own
pin because it can run outside a turn.

`Tasks.PerTurn` defaults to 4,096 examined entries per VM turn. A trusted
host can set it to 1–65,536 independently of pending capacity. Even a stale
thread consumes an examination. The scheduler samples time once, services
due timers by wake time with enqueue order breaking ties, then drains
deferrals in FIFO order. At most half of the turn (rounded down) is reserved
for waiting deferrals. With one slot the queues alternate while both remain
ready. Timers can use all the slots when no deferral is waiting.

New deferrals can run in the same turn after earlier work. A timer submitted
during timer service must already be due at the sampled time to run that turn.
A timer added during deferral service waits for another turn. Carryover keeps
its original wake time, arguments and ownership. Cancellation and explicit
owner-generation retirement still see the live queues. `task.spawn` stays
synchronous. No automatic general Script cancellation is implied.

`GetQueueMetrics()` includes last-turn examinations by queue, attempted
resumes, limited turns and oldest pending age in scheduler turns (including
sleeping timers). Age scans the timer heap only when queried. A limit hit
means ready work was held back. Spending the exact allowance with no other
ready entry does not increment the counter. [Regression tests](../../tests/RuntimeSchedulingTests.cpp)
exercise timing, fairness, retirement, shutdown and debugger pause.

## Ordinary gameplay execution budget

Ordinary Engine-owned gameplay entry points share a native wall-clock budget
across nested calls in a VM. The default is 250 ms per outer entry. Trusted
hosts may set `ScriptEngine::GameplayExecutionBudget` to zero for cooperative
offline debugging. A fresh task, signal, invocation, entitlement completion
or Script resume starts a new interval. Character policy callbacks use the
same budget. Module execution inherits the caller's interval.

The construction profile accepts at most 24 hours and permits zero only
offline. The existing native field can still change between outer entries.
Values above the ceiling are capped. A nonpositive live override selects
cooperative execution offline and falls back to the default deadline in
network modes. Root debugging still requires a positive offline budget and
retains the remainder across pauses.

The interrupt samples elapsed time at VM execution safepoints, checking the
clock at the first visit and at most 512 execution safepoints apart after
that. Expiry remains latched for the current outer entry. If a protected
call handles the first error, the next execution safepoint raises it again.
The outer entry emits one bounded deadline diagnostic on unwind.

The bound is in VM safepoint visits. Native calls and GC can run until they
return to an execution safepoint, so wall time can exceed the configured
deadline. The task allowance bounds queue examinations only. Root activation,
native completions, effects, signals and other frame work have independent
costs. Whole-frame time, VM allocation quotas, hostile-code isolation and
general retirement of pending Script continuations remain separate concerns.

## Deferred

There is no plugin grant/consent system, persistent project trust, capability
delegation, public Luau capability API, or final per-experience/per-player grant
policy yet. Server/client network grants support the existing bounded Remote
surface but do not imply a final multiplayer authority or Player ownership
model. Studio is not granted filesystem, process, or network authority.
