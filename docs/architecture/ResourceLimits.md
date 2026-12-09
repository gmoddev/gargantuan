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
| World visual policy | Resident 1–1024 MiB; prepared 1–192 MiB; Terrain prepared at most 128 MiB | Validated per-world policy ceilings, not default allocations. Defaults remain 32/8 MiB, with explicit Terrain/BlockGrid partitions and at least 1 MiB left for each. `WorldVisualPolicy.hpp`. |
| Terrain source physical demand | Default 128 regions; maximum selected profile 256; two jobs; 16 MiB preparation | Physical demand unions, retirement and edit-created air remain included. These counts are not visual coverage. `SourceResidency.hpp`. |
| Terrain visual source | Converted ceiling 512 MiB; optional preparation 128 MiB | Independently validated limits and actual selected partitions still bound admission; canceled/draining owners retain their charges. Source, converted and renderer payloads are distinct. |
| Terrain retained source payload | Absolute ceiling 1024 MiB; selected 80+16 MiB profile remains 96 MiB | Accepted higher-resident exterior profiles use the later ceiling; this is separate from converted geometry, physical pages and GPU bytes. `SourceVisualWork.hpp` and selected budget calculation. |
| Render publication | Terrain display maximum 4096; BlockGrid pages maximum 4096 | Distinct display admission ceilings. Physical primary/source limits remain independent. Atomic over-cap rejection remains required. `RenderPublication.hpp`. |
| Compute process ledger | Eight VM slots and 512 MiB aggregate reserved VM heap | Shared across all Compute runtime owners; a per-pool worker limit is not eight new process permits. Each VM remains at most 64 MiB; pool default remains one worker. |
| Compute jobs | Eight admitted jobs per runtime, 1 MiB input/output payload limits | Transfer payloads, snapshots, VM heaps and pending result retention are distinct charges. Cancellation does not free work still executing. `ComputeRuntime.hpp` and ComputeRuntime implementation. |
| Navigation | Two shared workers per ScriptEngine binding, four admitted jobs, 128 retained request slots | Resident flat tier only. Workers receive immutable values; Main validates currentness before adoption. No scan of dormant records is added. |
| Physics fluid | 128 eligible dynamic Boxes, eight samples each, at most 1024 samples per fixed step | Hard bounded workload envelope; extra bodies are explicitly deferred. Provider batches validate before forces. Not a whole-physics work cap. |
| Rigid simulation | Fixed 60 Hz; at most four catch-up steps; authored 1–16 rigid subdivisions, default four | Simulation work, independent of graphical quality. XPBD retains its separate existing policy. |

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
