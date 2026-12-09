# Baked exterior-height archives

This optional derived source serves premade Terrain through the same exterior
request owner as procedural heights. It is not density, collision, empty-volume
proof or a replacement for the authoritative canonical source. Source admission,
observer eligibility, current overrides, palette and mixed boundaries remain
independently checked before visual publication.

The immutable GHM1 index has a76-byte header: little-endian magic/version,
canonical source binding, descriptor metadata binding and unsigned entry count.
At most8192 strictly sorted, unique keys follow. Each56-byte entry contains
signed64-bit X/Z, unsigned32-bit level and length, and a32-byte content digest.
Levels remain0..6. Every length is exactly15760 bytes. A missing key means
unavailable derived data and requires volume fallback; it never certifies air.

The GHP1 leaf is token-free: magic/version, signed X/Z and level, finite graph
error,1225 exact double-height/u32-material nodes and1024 eligibility flags.
Heights, errors, key and flags are validated. Common GEH1 admission subsequently
checks actual palette membership, finite-domain support and closed-shell rules.
Its current15880-byte runtime frame is reconstructed with the current source,
visual and override bindings plus current epoch/generation. Persisting live
GEH1 headers would preserve stale tokens and create a content-hash cycle.

The index binds canonical source identity and all descriptor metadata, with a
fixed domain marker replacing the final manifest digest for that metadata hash.
The ordinary runtime visual binding then includes the actual GHM1 digest.
There is no self-referential manifest/visual hash. Typed artifacts use confined
content-addressed paths under `.gargantuan/terrain/exterior/`: `.ghm` for the
index and `.ghp` for numerical leaves. Canonical GTCH/GTMF namespaces and bytes
stay unchanged. No filesystem path from a game script reaches the reader.

Configuration reads and validates the bounded index once and retains immutable
metadata. Regional leaves are read by the existing native worker owner, verified
against their exact hash/length and reframed; they are not loaded on the Luau
thread. Configuration/loading is a synchronous bounded metadata stage, not a
per-frame file scan. The index's resident vector capacity/object/control allowance
is exposed separately through GetExteriorArchiveResidentBytes. The existing
optional owner must charge it once, plus every queued/decoded/reframed leaf and
retiring publication; it is not a separate unaccounted resource pool.

Declared archive closure includes the entire index and all leaves, even when
nonresident. Admission keeps canonical artifacts, the complete future16MiB
override allowance and the128KiB source envelope within the existing256MiB
document ceiling. The8192 entry count is a bounded directory limit rather than
a render-distance guarantee. Actual persistent artifact de-duplication does not
reduce this conservative admission allowance.

GTS1 envelope schema1 remains byte-compatible when no exterior descriptor is
attached. Schema2 adds exactly one `Exterior` sidecar with13 fields, preserving
the canonical source/root/revision. Procedural descriptors have no archive.
Baked descriptors include their index digest. Capture traverses and verifies
all baked leaves and includes the complete closure; reopen reconstructs the
immutable descriptor/index and existing canonical overrides. Project persistence
and package inspection validate those artifacts. Source-backed network package
restrictions remain unchanged; this does not add replicated infinite terrain.

The authored ExteriorHeightArchiveTests cover token-free codecs, hash/source/
metadata identities, runtime high-word reframing, missing data, cancellation,
corrupt nonresident leaves, complete capture/reopen, procedural schema2 and legacy
schema1 behavior. The owner subsequently built the composed core and passed the
archive control in.171s, including8192 entries, exact declared256MiB admission,
one-byte-over denial and fullfuture16MiB override allowance. The declared-budget
fixture does not materialize a256MiB capture or write16MiB of overrides.

The separate normal Project/package control passes1.047s on two real authored
chunks and two baked records: normal capture/persist/reopen, relocation, retained
reader after payload destruction, and missing/corrupt project/package denial
followed by exact restoration. Original compile/setup failures remain retained.
The unchanged test executable
`4cea40b728aeff6dbfcb7297c33e15a24a7d33f68ab1db9e5a72c1d1f5fe0b94`
first rejected an excessively long fixture output path before package build;
using a short task-owned path passed without changing production or criteria.
Actual premade-world visual/gameplay qualification is still pending.
