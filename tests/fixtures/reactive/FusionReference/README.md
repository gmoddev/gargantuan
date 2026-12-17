# Pinned Fusion reference for RX1

This test-only module closure is from `dphfox/Fusion` commit
`2790f7b6272bdf7cd0bbfee259a2f9d79ea20810`, recovered from the research ZIP
comment and independently matched against the GitHub tree. `Manifest.json`
records every original byte hash and adapted canonical-LF file hash (normalize
checkout CRLF to LF before verifying the latter). `LICENSE.txt` contains the complete
upstream MIT notice. These modules are not a production dependency.

The only upstream-source transformations remove `local Package = script.Parent...`
and replace static `require(Package.X.Y)` with the Engine's normal string-path
ModuleScript require, `require("@game/FusionReference/X/Y")`. Final newlines are
normalized when materializing the source files. The benchmark loads these files
as ordinary ModuleScripts in the same Engine VM, execution domain,
security context, allocator and execution budget as the native fixture. It does
not use the upstream Roblox initializer, animations, instances or another VM.

`Adapter.luau` supplies the existing External interface: synchronous immediate
callbacks, an explicit deferred queue, no animation scheduler, and diagnostic
failures visible to the fixture. Method casing and scope destruction are adapted
by the harness, outside the imported implementations. No graph/state algorithm
is edited. Both lanes yield after each 500-value construction chunk.

The directly comparable timed path is unobserved Set plus demanded Peek over
the same 16 active values, 32-node deep chain and 32-way fan-out while retaining
100, 1,000, 10,000 or 100,000 values. Seven 500-update samples are retained.
One hundred short two-node scope lifecycles are measured separately. Native
Batch/deferred observer semantics differ from Fusion's synchronous effects and
are verified separately; they must not be presented as equivalent timing ratios.

Memory reports distinguish Lua heap bytes, native graph's estimated capacity
bytes, process private bytes and successful C++ allocation-request traffic. The
native capacity estimate omits general allocator/shared_ptr overhead and is not
an exact heap total. Process-private deltas are noisy process measurements.
Inactive steps compare native graph counter deltas and C++ allocation requests;
they do not infer zero Engine-wide work merely from an unchanged graph.
