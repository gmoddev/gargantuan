---
status: implementation candidate; native qualification pending
owner: runtime
last_verified: 2026-12-01
---

# Isolated numerical Luau execution

See [the accepted campaign decision](../../docs/adr/IsolatedBufferCompute.md)
for ownership, security and explicit resource envelopes. The initial source
checkpoint is for independent review, not a native or performance pass.

```lua
local Pool, Why = Compute.CreatePool({
    ["Math/Kernel"] = KernelModule,
    ["Math/Constants"] = ConstantsModule,
}, "Math/Kernel", {Workers = 1, MemoryBytes = 64*1024*1024, DeadlineMilliseconds = 250})
assert(Pool, Why)
local Job, Failure = Pool:Submit(InputBuffer)
assert(Job, Failure)
local Result = Job:Poll()
-- Pending: poll later; Ok: consume Result.Buffer exactly once.
-- Main remains responsible for authority, revisions and admission.
Pool:Close()
```

An entry ModuleScript returns a function accepting and returning a buffer. The
closed module map uses canonical relative logical paths, not filesystem paths.
Worker-local module state can retain bounded numerical caches; code must itself
preserve deterministic output if it relies on multiple VM slots. Inputs and
outputs are copied, and no Main Lua closure or mutable table crosses the seam.

Result fields are Status, ProgramIdentity, QueueSeconds, ExecutionSeconds,
PeakVmBytes, optional Diagnostic and optional Buffer. Status values are Pending,
Ok, Consumed, Unavailable, InvalidInput, Canceled, Retired, DeadlineExceeded,
MemoryLimitExceeded, ModuleError, RuntimeError and InvalidOutput. Admission
denials return nil and a bounded status. Unknown pool options are rejected.
Output diagnostics are bounded and not emitted as GUI/OS error dialogs.

Native ComputeRuntimeInfo distinguishes tracked pools/jobs, reserved transfer
bytes and process-wide VM/heap/snapshot reservations. These are explicit
reservation counts; they are not observed process/GPU memory. Native tests and
game acceptance remain owner-controlled; no run is claimed here.

`gargantuan_compute_runtime` is the focused native target. Its authored controls
cover host/library isolation, copied input/output, immutable and packaged module
snapshots, defining-module relative require, missing/cyclic import denial,
same-map/different-entry identities, VM/snapshot admission before capture,
eight-job IO bounds, retained closed-handle tracking churn, one-shot results,
uncatchable deadlines, queue expiry, allocator-failure latching, cancellation,
invalid output, observation-time issuer retirement and actual shutdown drain.
These controls were not executed by the implementation lane.
