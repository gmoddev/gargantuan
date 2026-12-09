---
status: measured-control
owner: runtime
measured_on: 2026-12-04
baseline_revision: 6aa752a14
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `b4c3454cfb83cfac4e579bff8d038a77ab3549c5b18be1dcdf04063652901bc8`.


# AI1 storage alternatives: measured standalone controls

## Scope

The [storage control](../../tools/population/StorageBaseline.luau) compares
ordinary Luau tables per record with sixteen parallel Luau columns. It is a
standalone CLI experiment, separate from the Engine-integrated population
fixture and native population benchmark. These results do not establish
EngineStep cost, native-to-Luau boundary cost, GC pause distributions, durable
persistence, or complete AI capacity.

Execution host: Windows x64, AMD Ryzen 9 7950X3D. Command:

```text
[retained private locator] -O2 tools/population/StorageBaseline.luau -a Records 100000
[retained private locator] -O2 tools/population/StorageBaseline.luau -a Columns 100000
```

The installed CLI executable's SHA-256 is
`d56a374e5e3b607b5d0d7e6e93417bef6b0a19b75204dd100206f3ca9489a005`.
The script uses the interpreter, without `--codegen`. Each case ran in a fresh
process, three times, with deterministic matching checksums. Counts were 100,
1,000, 10,000, 50,000, and 100,000. The raw thirty-row receipt is retained locally
as `.validation/population-native/storage-luau.tsv`; the medians below are the
recorded artifact for this standalone control. Rerun on the intended host and
its Engine-pinned VM before treating the relative performance as a product fact.

Each Lua representation contains only sixteen scalar fields: small numeric
world/individual/slot/generation/revision/owner identifiers, template, group,
partition, schema version, XYZ, fidelity, and optional Character slot/generation.
The small fixture identifiers are exactly representable numbers. Real arbitrary
64-bit identity must use exact strings/typed values; the cost of doing so is
not included. Neither alternative implements a durable lookup index, scheduler,
claims, per-kind activity metadata, authority, query-cursor validation, or zone
ownership. No individual receives a coroutine or physical representation.

## Creation and VM memory

All times are median microseconds. `GcDeltaBytes` is the difference in the
CLI's `gcinfo()` accounting immediately before/after populated storage. It is
not process-private memory, allocator metadata, or a measurement after complete
garbage collection. Small shared control allocations are included.

| Records | Table creation µs | Column creation µs | Table GC delta bytes | Column GC delta bytes |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 37.6 | 28.4 | 58,368 | 27,648 |
| 1,000 | 342.6 | 196.1 | 575,488 | 258,048 |
| 10,000 | 3,551.5 | 1,632.6 | 5,760,000 | 2,562,048 |
| 50,000 | 19,126.1 | 7,448.5 | 28,800,000 | 12,802,048 |
| 100,000 | 41,525.6 | 15,677.2 | 57,600,000 | 25,602,048 |

In this fixture, large table-per-record populations account for about
576 bytes/record versus about 256 bytes/record in columns. Those are empirical
VM-accounted values for these fields and CLI, not a universal Luau object size.
Column arrays avoid a separately allocated field table for each person. Native
packed fields can also avoid a full tagged Lua value for every scalar.

## Lookup, iteration, mutation, and root retirement

Random reads execute `max(10,000, Population)` accesses with the same seeded
index generator. The sequential, mutation, and removal loops visit Population
records once. Mutation changes X and Revision. Table removal drops each record
reference; column removal clears all sixteen field values. Neither measures a
complete GC cycle or proves memory was returned to the OS.

| Records | Model | Random reads µs | Sequential µs | Mutation µs | Removal µs |
| ---: | --- | ---: | ---: | ---: | ---: |
| 100 | Tables | 348.9 | 0.8 | 1.9 | 0.7 |
| 100 | Columns | 318.0 | 0.6 | 1.5 | 9.0 |
| 1,000 | Tables | 400.7 | 7.4 | 18.5 | 6.0 |
| 1,000 | Columns | 307.2 | 4.8 | 13.2 | 90.2 |
| 10,000 | Tables | 1,055.2 | 204.0 | 876.7 | 58.4 |
| 10,000 | Columns | 325.4 | 45.1 | 125.5 | 890.9 |
| 50,000 | Tables | 10,929.3 | 1,408.1 | 5,722.5 | 303.4 |
| 50,000 | Columns | 1,823.6 | 223.6 | 624.8 | 4,462.6 |
| 100,000 | Tables | 33,865.8 | 3,136.3 | 12,674.6 | 599.5 |
| 100,000 | Columns | 4,250.0 | 447.2 | 1,265.1 | 8,950.3 |

The controls show a meaningful cost for per-record table traversal at larger
counts. They also show that column cleanup is not free: clearing sixteen
arrays touches more Lua values than discarding one root reference. They do
not justify running a whole-population loop in a frame. The native due-work
driver avoids that loop when only a small subset is active.

## Selection and compatibility

Select the hybrid candidate: native compact identity/lifecycle/scheduling
metadata, with game Luau owning behavior and optional bounded game data. The
native primitive provides generation checks, exact IDs, ownership epochs,
optimistic revisions, sparse activities, bounded claims, partition fairness,
and query cursors in one owner. Reimplementing all of those in the smaller Lua
control would add storage, policy complexity, and verification obligations.

The native benchmark separately measures real requested C++ allocation bytes,
process-private memory, lookup, mutation, retirement, and scheduling at fixed
active counts. Its record model includes identity indexing, eight activity
indexes per slot, free lists, revisions, and scheduler capacity that the Lua
control omits. Conversely, Lua creation timing includes column allocation,
while native creation timing reports record insertion separately from owner
construction. Absolute creation-speed or byte-for-byte equivalence claims
would therefore be misleading. Use the native qualification receipt for exact
source-scoped figures and workload limits.

The selected core does not require native changes for an infection field,
personality, relationships, or a new activity policy. Store sparse optional
game state through the bounded data interface or game-owned compact structures;
do not mirror every scalar into a second authoritative population table.
Frequently processed homogeneous game fields may later use a game-owned column
layout if its measured benefit warrants the additional coordination. This is
not a mandate for component registration, a universal ECS, or one userdata per
individual.

This control does not select a complete persistent schema, establish Lua/native
batch crossover, or qualify physical Character cost. Those require the actual
Engine fixture, existing VM execution allowances, and independent Character
measurements. Production population capacity remains workload-specific.
