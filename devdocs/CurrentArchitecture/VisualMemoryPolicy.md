# Explicit bounded world visual memory policy

`WorldRoot:ConfigureVisuals` remains a Main-owned authoritative offline server
Script operation. Its closed options table has fourteen known fields, including
`HierarchicalTerrain`, `BlockGridLodErrorPixels` and the two explicit Terrain byte
partitions. Policy values are immutable copies; rejected values do not mutate
the accepted policy or increase resource ownership.

`ResidentGeometryBudget` accepts whole bytes from1MiB through256MiB, and
`PreparedGeometryBudget` from1MiB through32MiB. Existing defaults are32MiB resident
and8MiB prepared. `TerrainResidentGeometryBudget` and
`TerrainPreparedGeometryBudget` default to zero, selecting the legacy total/2
Terrain share with the remainder assigned to BlockGrid. This preserves old odd
byte totals and the existing1MiB total minimum. A nonzero explicit share must be
at least1MiB and leave at least1MiB for BlockGrid in the same partition; it cannot
silently borrow from that guaranteed remainder. Finite integral type/range checks
precede mutation and reject unknown fields.

Native consumers use `GetTerrainResidentGeometryBudget`,
`GetBlockGridResidentGeometryBudget`, `GetTerrainPreparedGeometryBudget` and
`GetBlockGridPreparedGeometryBudget` instead of recreating a hardcoded half.
These are predictable explicit partitions, not elastic allocation or a second
budget authority. Dynamic borrowing remains an investigation requiring separate
lifetime, reclaim, backpressure and hardware evidence. Hard object, token,
source-input limits remain unchanged. Hierarchical planning metadata now uses
bounded reservation tiers:192/256/512 leaves/records/certificates below24MiB,
256/384/768 from24MiB, and320/512/1024 from40MiB. Geometry and payload admission
still independently constrain those counts. A hierarchy worker captures4MiB,
or8MiB when the selected Terrain preparation partition supplies at least8MiB;
the captured allowance remains charged through cancellation and actual drain.
Authored reader/decode/page/reconstruction overlap is preflighted before allocation.
Otherwise unused space may support bounded publication work. Fine/legacy Terrain
rendering retains its32MiB native cap. Explicit hierarchical profiles have a
combined converted ceiling of that unchanged32MiB fine guarantee plus their
selected Terrain reservation, capped by the separate128MiB optional-stage bound.
Legacy implicit partitions retain the historical combined32MiB ceiling. Optional
admission still independently subtracts its retained source geometry from the
Terrain reservation; the combined ceiling does not grant extra source bytes.

Initial native calibration profiles for matched exploration measurements are:

| Profile | Total optional resident/prepared | Terrain resident/prepared | Guaranteed BlockGrid resident/prepared | Combined Terrain conversion ceiling |
| --- | --- | --- | --- | --- |
| Legacy defaults |32/8MiB |16/4MiB |16/4MiB |32MiB |
| Compact |32/8MiB |24/4MiB |8/4MiB |56MiB |
| Balanced |64/16MiB |40/8MiB |24/8MiB |72MiB |
| High (current calibration) |192/32MiB |160/16MiB |32/16MiB |128MiB |

The original High profile was128/32MiB with Terrain80/16MiB and BlockGrid48/16MiB.
Its historical measurements below keep those exact settings. Subsequent long
convergence used128/32MiB with Terrain104/16MiB and BlockGrid24/16MiB: all28 collar
pieces completed without source/work/preparation denials, but one deterministic
resident denial left26/27 roots at240s. Retained source geometry was26,792,767bytes,
leaving82,259,137bytes for converted output in that104MiB Terrain partition.
The owner-authorized256MiB public maximum and192MiB High calibration allow the
independent128MiB converted Terrain ceiling alongside retained source geometry
and a guaranteed32MiB scenery partition. Source payload still clamps at128MiB,
fine Terrain at32MiB and physical/visual chunk count at512; preparation remains
32MiB total split16/16. No allocation is granted merely by raising the policy.
Complete coverage and resource/performance acceptance under the calibrated
profile remain pending actual measurement; the failed convergence receipt remains.

Groundwork's subsequent Balanced preparation calibration keeps the64MiB resident
split40/24 unchanged and selects32MiB total preparation split24/8 for Terrain and
BlockGrid. Native16 actual Hybrid exposed63 local preparation denials with the
initial8MiB Terrain allowance. The24MiB trial removed those denials but exposed
two resident denials and still failed coverage. The unchanged High profile then
removed all admission denials and increased actual Terrain draws to166, but
required-root scheduling still left25/27 roots and0/28 collar within35s per pose.
This separates numerical calibration from the remaining non-capacity defect.
Original native fixtures and failed actual receipts retain their initial numbers;
profile names alone are insufficient identities for a matched comparison.

Names identify measurement configurations rather than quality or hardware
recommendations. Parser/policy validation alone does not qualify any profile's
distant coverage, peak memory, gameplay speed or frame time. Acceptance must
compare actual source and converted renderer residency, transient preparation,
process/GPU memory and unchanged scene workloads under exact source/runtime
identities. A larger configured allowance is neither preallocated memory nor a
grant of authoritative density, collision, movement readiness or complete draws.

Matched native calibration retained the Legacy1024m admission failure, then
passed256/512/1024m exact converted contours with Compact under the same32MiB
optional total. Actual Hybrid measurements then exposed distinct metadata and
canonical mesh limits, followed by a pre-publication rejected-neighbor progress
gate. Compact and Balanced both remained incomplete without byte-admission
denials in those retained captures. The later root-progress correction exposed
the combined ceiling: actual Native15 retained14,408,528 fine bytes, leaving
19,145,904 converted optional bytes under32MiB despite31,773,354 bytes available
in its selected Terrain reservation after source retention. That demonstrated
RenderBytesExceeded justifies the explicit combined profile ceilings above.
It does not erase earlier non-capacity progress failures or qualify the new
envelope without another actual workload. Fine preemption and detail paths always
clamp their own allowance at32MiB even when distant geometry uses a larger ceiling.

The converted Terrain ceiling is not a process/GPU memory limit. Old extracted
frames, the bounded32-publication host queue, mesh upload staging and SDL/driver
retirement have additional ownership. The current general backend has no single
aggregate mesh/base-texture byte ledger. Cancellation paths release their owned
resources, but these source counters cannot prove an exact device-memory ceiling
or a retirement plateau. Acceptance records process memory and separately scoped
device telemetry; it must not sum overlapping reservations as actual allocation.
