---
status: accepted campaign implementation candidate; qualification pending
owner: runtime
date: 2026-12-01
---

# Bounded isolated buffer computation

The owner authorized a general isolated Luau computation facility after actual
Groundwork Native18/256-20 recorded approximately 12.7 seconds of active column
and sampling work versus 44.3 seconds of cooperative suspension. Native Terrain
preparation was about 2.4 seconds and Main publication p95 about 0.590 ms. This
supports moving pure numerical execution away from the gameplay scheduler; it
does not establish a measured speedup for this candidate. The existing visual
source admits one generating token, so initial adoption uses one numerical VM.

The gameplay ScriptEngine and LibRequire operate on a live DataModel, shared Lua
state, native userdata and mutable module-navigation context. They cannot be
shared with worker threads. The selected design uses fresh isolated Luau states,
the existing JobSystem, and the quota allocator/protected-call/native-cancellation
pattern already used by disposable PreRun registration. It adds no dependency,
Groundwork-native generator, DataModel authority or private Terrain bypass.

Main captures an explicit canonical-path to ModuleScript map using normal require
scope checks. It reserves process permits before bytecode snapshot copies. Source
or arbitrary bytecode strings are not public inputs. Existing trusted packaged
bytecode is captured by a native Main-only LuaSourceContainer method. Immutable
program identity includes the exact compiler identity, selected entry path,
sorted module paths, SourceVersions and bytecode hashes. Jobs pin that identity.
An existing pool never silently hot-reloads a changed module.

The public global namespace is `Compute`. `CreatePool(Modules, Entry, Options)`
returns a pool or `nil, Status`; `Pool:Submit(buffer)` returns a job or denial.
`Job:Poll()` returns a readonly typed result. Successful output is copied into a
new Main VM buffer once; subsequent polls are `Consumed`. Cancel requests stop;
Close retires the pool and its unconsumed results. Only Main admits returned
bytes into Terrain or any other authoritative subsystem.

Each worker receives only a closed immutable module snapshot, copied buffer,
exclusive VM slot, native allocator/queue counters and atomic stop state. It
receives no ScriptEngine, DataModel, Instance, filesystem, renderer, service or
Main Lua reference. It runs with an explicit empty-capability security context.
Safe libraries use whitelists: scalar base functions, numeric math, bit32,
buffers, small table/string operations and UTF8. There is no task/coroutine,
host require, OS, IO, debug, environment escape, source loader, newproxy, arbitrary
userdata, pattern string operation, table sort, stdout or random generator.
Require resolves only the captured map; each module captures its own relative
require context, including deferred imports. Cycles and missing modules fail.

The fixed process ledger admits at most four VM slots and 256 MiB aggregate
reserved VM heap. A pool reserves at least one slot before capture, at most two
slots, each with 4–64 MiB heap. Source snapshots separately reserve at most 4 MiB
bytecode plus 256 KiB conservative native module/loading metadata per pool (at
most 17 MiB processwide). Each runtime owns two existing JobSystem workers and
at most eight queued/running/unconsumed jobs. Each job separately reserves two
1 MiB transfer payloads plus 4 KiB metadata. During execution native input and
output can overlap. Native input is released before Done becomes observable;
then native output and its Main Lua copy can overlap within the same two-payload
reservation. VM-local buffers and caches count against the VM heap, not transfer
allowance. These ledgers do not cap arbitrary caller allocations in the Main VM
or total process memory.

Cancellation and deadline/allocator failure latch for a job even if Lua catches
an ordinary error. A non-std native interruption tag escapes pcall/xpcall and
discards the VM at its disposable native boundary. No generic catch-all callback
wrapper is installed inside the worker. Setup and input creation are protected
with lua_cpcall. Failed VMs are discarded before slot reuse. Queued elapsed time
counts toward the 1–2000 ms configured deadline (default 250 ms). Checks occur at
VM execution safepoints: remaining native library calls, allocation and GC are
not hard realtime interruptible. Close/drain therefore has no hard elapsed-time
promise; shutdown retains and joins actual owned work rather than releasing a
reservation or claiming retirement early.

Main Submit, Pump and Poll enforce the creator execution fence. Poll rechecks
before copying a completed result even when the issuer retired before the next
Pump. Closed pool weak tracking is pruned even if callers retain closed handles;
slot/job owners independently retain in-flight work through real drain. A job's
Main Lua handle keeps its pool alive until terminal consumption, so collecting
the original pool variable cannot close it during the result copy.

No merge/publication or installed performance qualification is implied by this
ADR. Focused native security, quota, cancellation, lifetime and exact numerical
controls plus actual game measurements remain required and owner-controlled.
