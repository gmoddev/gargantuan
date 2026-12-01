---
status: accepted focused correction; source-backed streaming remains proposed
owner: dynamic-terrain-residency campaign
---

# Terrain contents, derived residency and durable sources

## Decision

Correct adjacent semantic clearing without changing `ClearRegion` into an
unload operation. Preserve the world-owned Field and immutable preparation and
publication boundaries. Add local resource accounting. This correction adds
no streaming-mode enum, generator callback, provider protocol or second spatial
demand service.

The AI review identifies a real long-term gap: a premade or deterministic
procedural mountain must continue to exist logically while its native resources
are absent. The current Field has no unloaded-source state. An absent page
means canonical air, so `ClearRegion` changes authoritative contents. It cannot
be advertised as nondestructive unloading of an authored map. GWI1's versioned
seed and durable modifications live outside its transient Field; reconstruction,
save-before-retire and readiness-before-entry remain creator responsibilities.
Correcting adjacent retirement makes this compatibility path reusable, not a
complete native source-backed streaming system.

## Reproduced failure and correction

The exact creator-037 packet sequence fails on published main `2d6a87917e1d`
at `ClearRegion((16,0,16),(32,16,32))`. Native tracing finds active chunk
`(0,-1,0)` at version `(56,56)`, captured Field version `(0,0)`, no pending
edits and only eight active chunks. Empty-entry reclamation erased the version
while a live boundary surface still depended on it. Active identity validation
correctly rejected the mismatch; its caller reported a misleading generic limit.

A cleared source chunk can still own surface cells supplied by high-face samples
from an occupied neighbor. The coordinator now retains the exact Field version
for its bounded active keys. Their dense pages still disappear. Snapshot leases
also retain their existing protection. A rotating bounded reclamation cursor
skips retained keys without starving unrelated empty records. Releasing the
last derived owner permits ordinary record reclamation. Global revisions stay
monotonic; activity generations, stale-work checks and all ceilings are unchanged.
Settled boundary metadata does not keep idle Terrain polling. Reader-blocked
reclaimable entries do. An unexpected active/Field mismatch is `Stale`, not a
fabricated capacity diagnosis.

## External research and existing Engine seams

Primary sources checked November 29, 2026 (America/New_York):

* [Epic World Partition](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine)
  retains authored content and streams grid cells around multiple sources, with
  separate loaded/activated states. This supports separating existence, demand
  and materialization, without supplying a drop-in voxel storage implementation.
* [Voxel Tools streams](https://voxel-tools.readthedocs.io/en/latest/streams/)
  separate block storage access from resident voxel data. Saving may preserve
  modifications or every generated block. Pending asynchronous writes must
  retain the original world/storage owner through completion.
* [Voxel Tools generators](https://voxel-tools.readthedocs.io/en/latest/generators/)
  produce requested blocks from procedural sources. Its thread-safe native
  generator contract does not authorize Gargantuan DataModel Luau execution on
  arbitrary worker threads.
* [Minecraft Bedrock creator guidance](https://learn.microsoft.com/en-us/minecraft/creator/documents/simulationrenderdistanceguide)
  distinguishes simulation distance, render distance and explicitly retained
  ticking areas. The transferable lesson is separate reasons for residency,
  not copying Bedrock's distances, chunk dimensions or unverified internals.

Gargantuan already separates package availability (3L), trusted demand (3M),
peer interest (3E), structural materialization (3J), and checked spatial movement.
The [existing policy](../../devdocs/CurrentArchitecture/TrustedResidencyDemandFoundation3M.md)
initially addresses verified DefaultSpace package units. The
[movement contract](../../devdocs/CurrentArchitecture/SpatialMovementAdmission.md)
binds Terrain windows to admitted scopes. Neither is a general dynamic Terrain
source provider. Reuse these authority and demand boundaries rather than
claiming that all spatial formats already share a streaming implementation.

## Proposed source-backed architecture

| Independent axis | Choices |
| --- | --- |
| Content source | Authored archive, deterministic generator, checked custom source |
| Residency policy | Fully resident, trusted automatic demand, explicit bounded demand |
| Generation authority | Server generated, shared deterministic baseline, hybrid presentation |

A source-backed region must bind world/source lifetime, coordinate space,
lattice, baseline/generator version and durable edit revision. Distinguish
unknown, absent, loading, ready and failed source results. Unloaded content
must never silently become authoritative air. Known canonical air is a real
content result. Temporary mesh or collider ownership does not define existence.

Authored sources should read verified regional artifacts without restoring the
entire map and compose checked durable overrides. Procedural sources reconstruct
a versioned baseline and apply the same overrides before admission. Both feed
the existing field, halo, surface and collision machinery. Disk formats, source
ownership, cancellation and save compatibility require an accepted contract
before implementation. Renaming semantic clearing to `UnloadRegion` is insufficient.

One trusted demand/readiness coordinator can aggregate Terrain, BlockGrid and
Instance requirements while each provider retains its representation and
resource ownership. Page sizes need not match. Demand includes dependency halos
and prerequisites; releasing one request must preserve other players, physics
queries and pending preparations. Durable write completion and physical
retirement are separate facts. Backpressure and failure remain explicit.

The server needs the union of authoritative simulation requirements; each peer
needs its own admitted interest. Shared generation additionally requires a
versioned seed/material contract, deterministic arithmetic, cross-platform
checks, disclosure policy and reconciliation with authoritative edits. Client
geometry cannot grant movement or become trusted server collision. Distant
hybrid presentation remains nonauthoritative. These are future requirements,
not qualified multiplayer procedural functionality in this correction.

## Compatibility

The source-backed design also changes what a complete world snapshot means:
it must capture source identity/artifacts and durable overrides, including
nonresident regions. Serializing only currently materialized Field pages would
silently truncate an authored map. Reads, queries and movement into unresolved
regions must return unavailable/readiness denial, never a complete air result.
Logical content revisions and residency activity generations must stay
independent so eviction/reload cannot replay an old edit or an old worker result.

Future acceptance must separately prove an untouched premade map across
unload/reload, authored edits outside the resident set across save/reopen,
deterministic regeneration plus edits, overlapping demands from two players,
provider failure/cancellation and stale-source rejection. These requirements
describe the missing source-provider slice; they are not additional broad
qualification commissioned for this adjacent-clearing correction.

Small premade maps keep fully resident startup and authored persistence. Large
authored nondestructive streaming remains a gap. GWI1 keeps creator-managed
materialization, failure recovery and frontier guards. No persistence, package,
network, Terrain sample encoding or named-domain identity format changes here.
CPU publication tests do not establish pixels or GPU retirement; bounded travel
does not prove an indefinite memory plateau. Preserve historical failed receipts.
