---
status: implemented; focused native and exact numerical checks passed; game qualification incomplete
owner: runtime
last_verified: 2026-12-02
---

# Isolated numerical Luau execution

## Integration 1 applicability

The selected final Legacy source uses the later bounded eight-slot/512 MiB
process heap ledger in `ComputeRuntime.hpp`; Workers remains opt-in with default
one, eight admitted jobs per runtime and unchanged per-VM/payload bounds. Existing
historical one/two/four-worker and numerical observations below retain their
original source identities. Native threads and stacks are outside VM heap charges.
Checked-builtin execution remains an independently selected default-off path.
Progressive Terrain dispatch and physical-busy admission are excluded; no Compute
permit grants Terrain, graph mutation or physical readiness. See the maintained
[resource register](../../docs/architecture/ResourceLimits.md) and
[composed ownership](EngineIntegration1.md) for current selection and pending gates.

See [the accepted campaign decision](../../docs/adr/IsolatedBufferCompute.md)
for ownership, security and explicit resource envelopes. The initial source
checkpoint was independently reviewed; qualification scopes are recorded below.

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
game acceptance remain owner-controlled. Opt-in bounded Terrain work tracing also
records `ComputeExecution` elapsed and current-thread CPU clocks around actual
worker execution. These spans include setup/result bookkeeping, can overlap Main
and preparation work, and do not measure GPU execution. Small Windows CPU deltas
are quantized by `GetThreadTimes`; nested stage totals must not be added.

## Persistent worker heap maintenance

Protected VM initialization selects a 125 percent automatic GC goal. The pinned
step multiplier and step size remain unchanged. After each successful entry call
has copied its result into the separate native transfer reservation, the same
exclusive worker clears per-call Lua stack roots and performs one protected
`LUA_GCSTEP,64`. Failure, cancellation and deadline are checked before maintenance
and again before Done. Maintenance counts in ExecutionSeconds and PeakVmBytes.
The 64 KiB argument requests allocation-equivalent collector work; it is not a
hard visitation or elapsed-time bound. Atomic GC phases retain the existing soft
native-call timing limitation.

No collection occurs in the allocator or after a failed call, and no quota
failure is retried or unlatched. Actual VM allocations, retained numerical
caches and temporary objects still share the unchanged 4–64 MiB quota. A true
live-set overflow remains MemoryLimitExceeded and discards the VM. Worker code
receives no collector control, new capability or public configuration option.

The owner-controlled isolated Study03 replay failed with the stock goal at
request 1120 (1,119 exact results; peak 67,104,504 bytes under 64 MiB). Its
post-success full-GC diagnostic completed 2,699 reconstructed actual-address
requests and all 612,936,186 packed bytes exactly, at peak 28,922,953 bytes.
The matched paced Study04 arm also completed all bytes exactly at peak
51,190,863 bytes, with 44.9382 seconds execution versus 49.7114 for full GC.
Both drained actual reservations. Those results justify the policy. The composed
production checkpoint passes its affected native checks, exact replay and scoped
Compute ASan refresh; the failed Journey03 gameplay path remains under test.
The trace prefix is reconstructed
and truncated, not the exact Journey03 failing input sequence. The original
baseline and Journey03 failures remain retained.

`gargantuan_compute_runtime_tests` is the focused native target. Its authored controls
cover host/library isolation, copied input/output, immutable and packaged module
snapshots, defining-module relative require, missing/cyclic import denial,
same-map/different-entry identities, VM/snapshot admission before capture,
eight-job IO bounds, retained closed-handle tracking churn, one-shot results,
uncatchable deadlines, queue expiry, allocator-failure latching, cancellation,
invalid output, observation-time issuer retirement and actual shutdown drain.
The pacing follow-up adds 256 sequential calls retaining a 2 MiB numerical cache
and repeatedly allocating temporary buffers/tuples under a 4 MiB heap. Exact
monotonic results prove the same VM survives; quota peaks and actual final drain
remain required. Root's composed `CompletionCompute04` passes the new and existing
controls in 4.687 seconds, executable SHA256
`3c4c87bc68f419869a25679c6e707c10b989c2227606bf6d022a8c027080df93`.
`CompletionComputeAsan01` recompiles only the changed Runtime and test objects,
hash-verifies unchanged ASan06 inputs and passes the same controls. The remaining
Engine/vendor objects are uninstrumented; this is not full Engine ASan or UBSan.
`CompletionSourceComputeReplay03` matches all 597 historical requests and
149,030,100 packed bytes (10.8449 seconds native numerical execution,
33,677,647 peak VM bytes). These do not establish sustained-gameplay recovery.

Numerical fixture compiler correction: subsequent Groundwork replay arms use
`CompileRuntimeScript` with stripped diagnostics, matching production snapshot
compilation, including Luau's existing source header directives. Earlier native
fixture `Program` used `Luau::compile` defaults (optimization level one), whereas
the production wrapper defaults to level zero. Their exact-byte results remain
valid under their recorded compiler, but their execution durations must not be
described as a matched production-compiler performance baseline. The isolated
VM library whitelist and unsafe-environment fastcall fence are unchanged.

The earlier composed `CompletionCompute02` passed its then-current controls in0.687s with test
SHA256 `74d9b823faf0209995a63c1ed64e1bcbde453ff0f8d0fc044280e5c7d8d7ce0d`.
`CompletionSourceComputeReplay02` passed597 actual Groundwork inputs and all
149,030,100 density/material bytes against the unchanged Main algorithm. These
are native security/lifetime and numerical equivalence scopes, not a complete
scene, steady-state performance, physical foreground or GPU timing pass. The
subsequent diagnostic trace span and GC policy are included in the affected
production build and checks above.

## Focused two-VM numerical replay control

The test-only CLI
`gargantuan_compute_runtime_tests --groundwork-two-vm <GameRoot> <CorpusDirectory> <FreshOutputDirectory>`
uses the same snapshot loader and unchanged Requests.bin/Baseline.bin
format as `--groundwork`. The output directory must be absent or empty; it writes
NativeTwoVm.bin and Timings.csv without replacing the retained one-VM artifacts.
This mode is explicit only and does not join the default native suite.

It selects the existing Workers=2 facility, 64 MiB per VM and the same 1000 ms
deadline used by the one-VM corpus. Two queued/running/unconsumed jobs and two IO
reservations are the controller ceiling, including worker-tail retention. Results
may finish out of order but comparison and output remain in original request
order. All 597 requests and 149,030,100 density/material bytes must exactly match
the baseline; independent VM cache counters need not match one VM's cumulative
statistics. Program identity, individual heap limits and actual final process
VM/heap/snapshot and transfer drain remain checked.
The expected byte count is retained per request from its validated input Side
at offset 20 (32 or 35), not inferred from the returned result. The returned
length must equal Side cubed times six before the unframed baseline is read.
A small uniform-air control rejects swapped 32-cubed/35-cubed result lengths,
which otherwise could preserve the concatenated byte total and contents.

Each CSV row includes the Main clock bracket around Submit and the existing
QueueSeconds/ExecutionSeconds. Native job creation occurs within that bracket,
so it bounds each execution interval. A positive conservative intersection above
one microsecond between adjacent jobs establishes overlapping worker execution
intervals. The replay requires at least one such pair rather than inferring
parallelism from Pending handles. This does not establish CPU-core utilization.
Summary output distinguishes wall time, summed execution, queue time, maximum
individual VM heap, two-job bounds and the overlap lower bound. Native execution
and source/corpus identity receipts remain owner-controlled; this authored mode
claims no passing result, production API change, Terrain or gameplay throughput.

## Focused exterior numerical replay control

The explicit test-only CLI is
`gargantuan_compute_runtime_tests --groundwork-exterior <GameRoot> <CorpusDirectory> <FreshOutputDirectory>`.
The output directory must be absent or empty. It writes `Native.bin` and
`Timings.csv` there; the corpus is read-only. `Requests.bin` contains seven
little-endian u32 lengths followed by 160–288-byte immutable GEH1 numerical
inputs. `Baseline.bin` contains seven consecutive 15,880-byte GEH1 frames
(111,160 bytes), generated by the pinned Game `Tests/ExteriorHeightReplay.luau`.
Nonzero epoch and generation high words are required in this corpus.

The shared Groundwork snapshot loader still accepts the original seven-module
snapshots. If any exterior module is present, all three of ExteriorHeightCodec,
ExteriorHeightComputeCodec and ExteriorHeightSampler must be present. Each
module uses the existing production `CompileRuntimeScript` with stripped
diagnostics. The generic small native unit-test compiler is unchanged.

This arm uses one existing Compute VM, 64 MiB and a 1,000 ms deadline, with one
in-flight result and actual transfer drain before the next call. Every result
must be exactly 15,880 bytes and retain the input's identity/header bytes before
the unframed baseline is read. Finite bounded error and all numerical/material
bytes are then compared. Local malformed-length, high-word, binding and error
controls guard that oracle. The pool must actually drain VM, heap, snapshot and
transfer reservations. This is a numerical sandbox and byte-equivalence check;
it does not establish native source admission, geometry, throughput or gameplay.
Execution and source/corpus receipts remain owner-controlled; no passing native
result is claimed by this authored test mode.
