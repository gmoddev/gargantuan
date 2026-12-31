---
status: planned
authority: non-normative
---

# Luau compiler and production AOT investigation

Start after Independent Review and Unified Runtime Hosting both finish. Use their final engine revision, host lifecycle findings and packaged gameplay fixtures. This is a deferred investigation. No build defaults have changed.

## Preferred build profiles to test

| Profile | Desired behavior |
| --- | --- |
| Studio Play and development tests | Compile changed scripts to bytecode for fast iteration. Verify hot reload across module dependencies, live callbacks and failed edits without restarting Studio. |
| Production Player and Server | Prefer target-specific native ahead-of-time (AOT) compilation at export. Record platform support and whether any function still requires bytecode or runtime compilation. |
| Release verification | Run the actual production artifacts through the same gameplay tests as Studio. Give creators a way to reproduce release-only behavior before publishing. |

## Questions to resolve

1. Trace the [runtime compiler](../../src/scripting/RuntimeScriptCode.cpp) and [package policy](../../docs/protocols/Runtime-Distribution-Package-v4.md) from Studio and the CLI. At revision a8e72e848 the runtime profile pins optimization and type information to zero. Establish why, then compare Luau optimization levels 0, 1 and 2. Version compiler identities and invalidate incompatible cached artifacts in experiments.
2. Compare interpreted bytecode, runtime native generation (JIT), true build-time AOT and hybrid execution. Identify what the pinned Luau toolchain supports, what would require maintenance, and what happens on unsupported targets. Make any fallback visible to creators.
3. Verify equivalent script results, event order, yielding, module loading, garbage collection, reflection, diagnostics and capability enforcement across hosts. Exercise both cold starts and live edits. Measure edit-to-play latency, export time, package size, startup, memory, frame-time tails and script throughput.
4. Inspect exported files for authored source, retained bytecode, source paths and debug data. Keep private symbols separate and server-only logic off clients. Native code can still be inspected. Do not promise confidentiality from compilation alone.

Return a per-platform recommendation with measured tradeoffs, compatibility and rollback plans, and explicit criteria for enabling AOT by default. Keep the [world coordinate precision review](WorldCoordinatePrecision.md) as a separate follow-up.
