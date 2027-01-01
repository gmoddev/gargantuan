---
status: accepted
date: 2026-11-28
supersedes: null
superseded_by: null
---

# Persistent world compatibility across game updates

## Problem and ownership

The original standalone catalog equates compatibility with hashes of the whole
gameplay JSON, runtime asset catalog, content manifest and PreRun source. The
application template is separate, but a source shared by both graphs also
changes the gameplay JSON. Camera defaults and arrival text embedded in that
source therefore invalidate saves. A package revision or menu change is not a
persistent data format change.

`ProjectId` remains the stable game/profile identity. `SaveId` is a stable slot
identity and `WorldId` its stable world identity. Package digests authenticate
installation bytes and still undergo their full independent admission checks.
Provider profile identity remains `ProjectId/WorldId`; a package update never
renames a provider or grants filesystem access to scripts.

## Explicit creator contract

An authored DataModel may set both `WorldDataVersion` and
`WorldGeneratorVersion`, each a nonempty UTF-8 string of at most 96 bytes with
no control bytes. Setting only one rejects packaging/admission. With neither,
legacy strict fingerprint matching remains in force.

The versioned `world-v2/` fingerprint hashes the game identity, Engine runtime
compatibility version, exact PreRun schema source, and those two declarations.
It deliberately excludes application/package revision, presentation defaults,
script bytes and the replaceable asset catalog. The creator promises that the
declared data format, generator, baseline object identities and referenced
asset identities remain compatible. A change to record meaning, generated
coordinates, stable grid IDs, removed referenced assets or baseline identity
requires a changed version unless a separately validated compatibility
operation exists. Merely incrementing an application release does not.

This is an explicit promise by the game author, not inference from a runtime
script. Engine continues to validate serialized records, asset references,
schema and spatial data at their native boundaries. The declaration cannot
admit corrupt records, a different provider profile, or an invalid package.

## Compiled releases and undeclared worlds

Legacy comparison covers the complete serialized gameplay graph, including its
authored script bodies. The application graph has already been extracted.
The [Standard Release](Standard-Release-1.md) exporter uses the existing project
digest from this point in capture. A trusted Release with compiled or protected
scripts and no explicit contract carries that digest as
`RuntimeDistribution.LegacyWorldProjectSha256`. Admission checks the pinned
installation as usual. This value is the first of the four legacy fingerprint
components for the local owner, the paired private server reader and the server
itself. The other three components are unchanged.

Hashing just the stripped gameplay file would miss a gameplay script update.
Hashing the release ID would invalidate saves on menu, template, diagnostic or
signing changes. The pre-strip digest keeps script-only changes visible and
keeps the same gameplay fingerprint when switching from a legacy snapshot
with identical captured bytes. This is one digest of the complete gameplay
graph. No per-script hashes or source files are needed for save comparison.
Distributed clients never receive this field.

Older managed packages without this field retain their original fingerprint.
A stored fingerprint from a stripped snapshot cannot establish which gameplay
code ran. Do not infer compatibility from it or silently accept both forms.
Use the exact prior fingerprint and the explicit adoption or migration procedure
after checking the original build and world data. New declared worlds still use
`world-v2/` without a legacy override.

## Predecessor adoption

`WorldCompatibleBaselines` is an authored JSON array containing at most sixteen
exact earlier generated fingerprints. The empty string means no predecessors.
It requires an explicit data/generator declaration. Entries must be unique,
bounded and use a recognized fingerprint spelling. No prefixes, wildcards or
client-supplied arbitrary compatibility strings are accepted.

A trusted host reads declarations from the admitted package. It may recognize
an exact listed predecessor without changing world data. The catalog's explicit
adoption operation compares the caller's expected fingerprint and the catalog
revision before committing the new fingerprint, retaining its predecessor.
Creator callbacks cannot rewrite arbitrary files. Slot ownership, initialization
and deletion checks remain applicable. Unknown outcomes require rereading the
same stable slot; they never authorize destructive retry or a replacement ID.

This operation changes compatibility metadata only. It is suitable for a
creator-verified compatible legacy package, including a harmless bootstrap
camera/text change. It does not convert an incompatible data schema. If a game
needs a transformation, retain the original package and world until a bounded,
validated copy-and-promote migration is implemented and qualified for that
format. Unsupported conversions fail closed; ordinary gameplay must not open
the filesystem or reinterpret incompatible records.

## Failure and downgrade

Catalog changes use the existing provider's compare-and-swap transaction.
Interruption, storage exhaustion, cancellation and uncertain writes retain the
provider's confirmed/failed/unknown distinction. Compatibility adoption has no
world-record writes, so failure cannot replace the last valid world contents.
Concurrent changes conflict instead of silently overwriting another slot.

A new package need not list an older incompatible generator/schema. A downgrade
only opens a world if its own contract matches, or its own trusted declarations
explicitly accept that predecessor. A v1 catalog reader must reject newer
catalog formats rather than overlook tombstones or recovery metadata.

## Qualification boundary

Tests must distinguish fingerprint behavior, provider CAS/failure behavior and
actual installed old-to-new package retention. Passing one does not establish
the others. The Groundwork reproduction requires an isolated project variant,
the original old fingerprint, a separately installed compatible update and
fresh-process replay of committed world state. Arbitrary data-transforming
migrations, Steam Cloud conflict handling and cross-provider import/export are
separate contracts and are not established by metadata adoption.
