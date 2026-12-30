---
status: maintained-integration-register
owner: engine-integration
date: 2026-12-08
---

# Resource and execution assumptions

This register labels actual composed source limits. It does not establish an
aggregate memory reservation or guaranteed Engine capacity. Revalidate all affected
owners when changing these limits, source profiles or simultaneous eligible work.

| Owner | Limit or target | Meaning and evidence |
| --- | --- | --- |
| Gameplay VM | [Runtime limits](../../include/gargantuan/runtime/Limits.hpp) and [catalog](../../src/runtime/Limits.cpp) | Each VM shares one capacity across timers and deferrals. A full queue rejects admission. An optional warning threshold only reports pressure. A separate 4,096-entry default allowance carries excess ready work into later turns. The outer Luau deadline interrupts at execution safepoints. See [host configuration](../../devdocs/CurrentArchitecture/ScriptSecurity.md#host-runtime-limits). |
| World visual policy | Resident 1–1024 MiB; prepared 1–192 MiB; Terrain prepared at most 128 MiB | Validated per-world policy ceilings, not default allocations. Defaults remain 32/8 MiB, with explicit Terrain/BlockGrid partitions and at least 1 MiB left for each. `WorldVisualPolicy.hpp`. |
| Terrain source physical demand | Default 128 regions; maximum selected profile 256; two jobs; 16 MiB preparation | Physical demand unions, retirement and edit-created air remain included. These counts are not visual coverage. `SourceResidency.hpp`. |
| Terrain visual source | Converted ceiling 512 MiB; optional preparation 128 MiB | Independently validated limits and actual selected partitions still bound admission; canceled/draining owners retain their charges. Source, converted and renderer payloads are distinct. |
| Terrain retained source payload | Absolute ceiling 1024 MiB; selected 80+16 MiB profile remains 96 MiB | Accepted higher-resident exterior profiles use the later ceiling; this is separate from converted geometry, physical pages and GPU bytes. `SourceVisualWork.hpp` and selected budget calculation. |
| Render publication | Terrain display maximum 4096; BlockGrid pages maximum 4096 | Distinct display admission ceilings. Physical primary/source limits remain independent. Atomic over-cap rejection remains required. `RenderPublication.hpp`. |
| [Fine BlockGrid surface preparation](../../devdocs/CurrentArchitecture/BlockGridStorage.md#incremental-textured-render-pages) | Up to 32 KiB of temporary face masks per active mesh build | One byte per occupied cell for eligible built-in meshes of 512 through 32,768 cells. Vertex and index admission still uses the complete publication payload. |
| Compute process ledger | Eight VM slots and 512 MiB aggregate reserved VM heap | Shared across all Compute runtime owners; a per-pool worker limit is not eight new process permits. Each VM remains at most 64 MiB; pool default remains one worker. |
| Compute jobs | Eight admitted jobs per runtime, 1 MiB input/output payload limits | Transfer payloads, snapshots, VM heaps and pending result retention are distinct charges. Cancellation does not free work still executing. `ComputeRuntime.hpp` and ComputeRuntime implementation. |
| Navigation | Two shared workers per ScriptEngine binding, four admitted jobs, 128 retained request slots | Resident flat tier only. Workers receive immutable values; Main validates currentness before adoption. No scan of dormant records is added. |
| Physics fluid | 128 eligible dynamic Boxes, eight samples each, at most 1024 samples per fixed step | Hard bounded workload envelope; extra bodies are explicitly deferred. Provider batches validate before forces. Not a whole-physics work cap. |
| [Resident water](../../devdocs/CurrentArchitecture/WaterSurface.md) | 8 members per world including disabled bodies, 6 geometric modes per enabled member, 262,144 grid cells total, 1–128 points per Luau batch | Invalid or overlapping fields yield unavailable samples and no authored draw. A malformed batch raises an error. The request cap applies per call. |
| Rigid simulation | Fixed 60 Hz; at most four catch-up steps; authored 1–16 rigid subdivisions, default four | Simulation work, independent of graphical quality. XPBD retains its separate existing policy. |
| Persistent SDL instance records | 131072 slots, 224 bytes/record; maximum 29360128 logical destination bytes | Power-of-two destination capacity and upload transfer are separate allocations; visible-slot indirection adds up to524288 payload bytes plus staging. No sparse residency or physical VRAM claim. |
| Instance sparse publication | Current256 ranges/25%-dirty fallback; optional bounded2048 ranges | Above256 ranges the experimental policy requires at least8192 avoided record bytes per extra copy relative to one full copy. Density, capacity, generation/reuse and full-recovery rules remain. The crossover depends on workload and hardware. |
| Incremental SDL grid replacement | At most 32 creates and 32 removals per eligible packet, 32 MiB of retired destination capacity, at most 1/8 unused in either retained buffer | [Grid handoff](../../devdocs/CurrentArchitecture/RenderingFoundation7MeshRecovery.md#incremental-blockgrid-uploads) is local to a cache and one packet. Ordinary creation handles ineligible replacements. Publication payload, CPU shadows, staging and in-flight driver memory remain separate charges. |
| [Shared grid upload pages](../../devdocs/CurrentArchitecture/RenderingFoundation7MeshRecovery.md#shared-upload-pages) | 3 × 64 KiB per local mesh cache, 1 page per eligible packet, 32 KiB per mesh | Only incremental small grid uploads without dedicated staging qualify. A signaled fence permits reuse. Oversize ranges, exhausted pages and busy slots use the dedicated path. The 192 KiB ceiling covers shared staging only. |
| Initial mesh staging | Optional retirement after successful copy submission | SDL retains in-flight uses. Later vertex edits lazily retain vertex-only capacity in release mode. The default retains dedicated transfers for meshes outside the shared path. Logical release is separate from allocator backing and physical residency. |

Main owns mutation and adoption. Terrain, Compute, navigation and XPBD use their
existing bounded execution mechanisms; this composition creates no universal
scheduler. Private four-worker Terrain calibration is an explicit profile, not
a new Engine default or minimum.

Logical payload, pending scratch, immutable shared backing, upload traffic,
backend allocation, process-private memory and physical GPU residency cannot be
added indiscriminately. Shared backing is counted once at its owning boundary;
transient coexistence and retirement need separate observations. EngineStep,
nested service spans, host Draw, fence latency and GPU timestamps have different
measurement scopes. Focused tests establish neither a universal frame time nor
aggregate fairness under arbitrary concurrent demand.

Classification: authority, bounded admission and retained ownership are
**Invariant**; source limits above are **Observed** implementation contracts;
aggregate composed capacity and practical contention remain **Open** until
matching runtime measurements are sealed. Rejected Progressive/physical-busy
scheduling remains **Rejected**, not an available overload response.
