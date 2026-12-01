# Terrain source envelope GTS1

This candidate format reuses the existing typed Terrain artifact store. It does
not change GTMF v1 directories or GTCH v1 leaves. The implementation is
`src/terrain/RegionSource.cpp`; qualification is independent of this format
description. [Architecture](../../devdocs/CurrentArchitecture/SourceBackedTerrain.md).

## Document artifact

The manifest artifact is four ASCII bytes `GTS1`, immediately followed by UTF-8
JSON, with a total limit of 131,072 bytes. Its digest covers the complete stored
bytes. Exactly eight object members are required:

| Member | Type and interpretation |
| --- | --- |
| `Schema` | Unsigned integer `1`. |
| `Project` | Exact valid document ProjectId spelling. |
| `DatasetHigh`, `DatasetLow` | Exact unsigned 64-bit dataset identity halves. |
| `Definition` | Object described below. |
| `Baseline` | Authored GTMF digest string, or empty string for Procedural. |
| `Overrides` | Complete root object described below. |
| `AutomaticDemand` | Boolean local automatic-demand policy. |

`Definition` has exactly seven members: `Kind` (`Authored` or `Procedural`),
`Spacing` (existing valid signed lattice shift), `Slot`, `Version`, `Seed`,
`Configuration`, and `Materials`. Strings are valid UTF-8. Slot and Version are
nonempty, at most 64 bytes each; Seed is at most 128 bytes, Configuration 4,096,
and nonempty Materials 128. Materials identifies the resolved material contract.
The envelope project/dataset and the baseline GTMF project/dataset/lattice must
match. Missing, oversized, corrupt or incorrectly bound artifacts are rejected.

Binding is SHA-256 of the implementation's compact, key-sorted JSON definition.
Authored bindings add `BaselineContent`, SHA-256 of compact JSON rows
`[X,Y,Z,Digest,ByteCount]` in the validated baseline directory order. Project and
dataset namespace rebinding therefore does not change logical baseline content
identity. Automatic-demand policy is not content identity.

## Override root

The root is UTF-8 JSON, at most 65,536 bytes, with exactly four members:
`Schema` (unsigned `1`), `Binding` (exact source binding), `Revision` (nonzero
unsigned 64-bit logical revision), and `Regions` (array). At most 512 region rows
and 16 MiB of encoded modified-leaf bytes are permitted. Each row is
`[X,Y,Z,Digest,ByteCount]`, with a valid unique native ChunkKey. Writer order is
the native ordered map's X/Y/Z order. A nonempty digest names a verified GTCH v1
leaf of the exact declared size, key and lattice. Empty digest with zero bytes
is explicit canonical air; absence of the row means untouched baseline.

Revision one cannot contain overrides. Restore rejects a revision below the
current logical revision and rejects a different complete root at the same
already-edited revision. Restore validates a detached candidate before replacing
the current map. Snapshot closure contains every nonresident baseline leaf and
every override leaf, with the source envelope and authored directory as needed.
The existing aggregate 256 MiB document closure limit remains in force.

## Gameplay provider records

Native durability uses the host-selected key/value store `TerrainSourcesV1`.
The root key is `root/<SHA256(UTF8 Slot)>`. Immutable leaf-part keys are
`leaf/<SlotHash>/<LeafDigest>/<Part>`, where Part is a zero-based decimal index.
Parts are at most 65,536 bytes and are concatenated before exact digest/length
validation. The slot namespace prevents one source's reclamation from deleting
another source's referenced content.

Write missing immutable parts with create-only CAS. A conflicting existing part
must be read and match exactly. Publish the complete root using its previously
observed provider revision. Provider revision and logical Revision are separate.
Only successful root CAS acknowledges its captured logical revision. Conflict,
unknown outcome and failed reads do not acknowledge, overwrite unconditionally,
or become successful air. Newer in-memory edits remain dirty after an older
write succeeds. Dirty or uncertain source state participates in the existing
session drain even after its Terrain owner retires.

After successful CAS, superseded parts can be removed. A crash before root CAS
can leave unindexed immutable parts; this foundation has no crash-orphan journal.
Memory-provider acknowledgement is disposable; the format cannot upgrade a
provider's durability or choose the authoritative world slot.
