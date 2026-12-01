---
status: current
owner: application-runtime
last_verified: 2026-11-28
---

# Local application profiles and world management

November30 input amendment: admitted active gameplay receives Escape before the
outer application's pause binding, so a consuming innermost gameplay input context
can close its modal. An unconsumed Escape reaches the application exactly once.
Other event precedence, focus/stale-frame guards, debug holds, takeover and session
retirement remain unchanged. The managed PlaySession and standalone host use the
same rule; physical installed input remains separately qualified.

ApplicationSession brokers profile operations on Main for the current application
entry and registered menu controllers. The presentation remains alive before,
during and after gameplay replacement. An unrelated gameplay VM, remote peer,
authoring script or plugin cannot acquire a profile through a service reference.
WorldSaveService.GetCurrentWorld retains its authoritative gameplay scope.
Application/gameplay graph and VM boundaries remain unchanged.

## Profile storage

The trusted Player host selects a per-user/project profile outside replaceable
installation files. Its world-catalog.sqlite provider binds the stable project
identity. Studio Persistent Play uses the accepted project-scoped Play profile;
Disposable Play uses memory without restart retention. Preferences remain
available when a distributed application has no provisioned local Server;
world creation then reports Unavailable.

Preferences and world catalog occupy distinct logical stores in this local
provider. They do not use world-authoritative DataStore, server identity,
account credentials or gameplay filesystem permissions. Operations use the
existing worker-backed persistence runtime and bounded deadlines. Luau sees
read-only operation/result tables; workers never run Luau. The broker admits one
operation at a time, returning Busy during another operation, world selection,
or internal last-played maintenance.

GetPreferences returns schema zero, revision "0" and empty Values when absent.
Game code supplies defaults and explicitly migrates its own settings after
reading SchemaVersion. SetPreferences replaces the whole record with an integer
SchemaVersion from 1 through 1,000,000, exact ExpectedRevision and Values.
Schema downgrades fail Incompatible. Revision comparison and write are atomic;
stale revisions fail Conflict. Read again before deciding whether to retry.

Values is a flat map of at most 64 UTF-8 keys and Boolean, finite number or
UTF-8 string values. Keys are 1–64 bytes; strings are at most 1,024 bytes.
Embedded NUL, metatables, unsupported types, nonfinite numbers, excessive table
capacity and more than 16 KiB of JSON-encoded Values return InvalidOptions.
Nested tables, executable values, host paths and implicit account information
are not exposed. Returned Values is frozen.

The local SQLite provider commits atomically with its existing journal,
storage bounds, identity checks and durability policy. A failed write retains
the previous record. UnknownOutcome requires GetPreferences and comparison with
the requested values. Corrupt/unsupported data returns RequiresRecovery and
cannot be overwritten by SetPreferences. Original bytes remain for trusted
recovery; no implicit reset conceals corruption. Unavailability, StorageFull,
cancellation and deadlines remain explicit failures.

Windows profile native attribute checks, writer handles and atomic publication
use extended absolute path spellings. SQLite selects its locking `win32-longpath`
VFS when available; this does not select the unsafe no-lock variant or change
provider formats. Fixed-drive, ancestor/reparse, identity and journal checks
still apply. Native provider and installed restart fixtures exercise profiles
over 300 characters. This does not broaden the separate package-staging path
policy or establish support for every Windows path form.

## World slots

SaveId and WorldId are immutable. Rename changes only the display name.
UpdateMetadata replaces up to 16 scalar fields, bounded to 2 KiB encoded with
the same key/value restrictions. Preview is an optional opaque UTF-8 reference
up to 256 bytes; the catalog never opens a path or trusts it as executable
content. Creators resolve and validate their own supported assets.

LastPlayed is Unix UTC seconds for the latest successfully admitted local/hosted
session. An independent metadata update follows Ready; failure can retain the
previous timestamp without invalidating gameplay. It is display metadata,
not an authority clock.

Delete is a reversible catalog tombstone, not filesystem deletion. The host
holds the existing stable SaveId world-writer lock while committing Delete,
Restore or AdoptCompatibility. The application also rejects its selected active
world with SaveInUse. Another process's already-owned world is protected by the
same OS lock. Stable writer files are never unlinked. A deleted slot cannot
start gameplay. ResolveCreate returns Deleted state for uncertain-result
read-back. List omits tombstones; ListDeleted pages them for a recovery menu.
Restore retains data, identity, seed and metadata. Creators confirm deletion
in their UI.

Player, private Server and Studio re-read the selected row under the acquired
writer before opening its provider or executing gameplay. A row selected before
a concurrent delete or compatibility adoption cannot pass using its stale copy.
The independent reader cannot initialize an unfinished world and is retired on
startup cancellation. World contents remain unopened when validation fails.

Deletion reclaims neither disk space nor the bounded 128-slot capacity. Purge,
duplication, backup, import and export need additional trusted host contracts.
The whole catalog is bounded to 64 KiB, so metadata-heavy catalogs can fill
before 128 slots. StorageFull preserves the previous root. Every mutation uses
revision CAS. Lost acknowledgement returns the original SaveId as RecoveryId.

Version-1 catalogs remain readable. Mutations publish version 2, understood by
readers that preserve deleted state. Version-1 runtimes reject version 2 rather
than silently reopening deleted slots on package downgrade. No destructive
conversion occurs.

## Compatibility adoption

The catalog accepts the current baseline or exact predecessor hashes supplied
by trusted package/host declarations. Public results expose
CompatibilityFingerprint and PreviousCompatibilityFingerprint. Gameplay cannot
substitute a compatibility list. Initializing slots recover through ResolveCreate;
incompatible data is never initialized anew.

AdoptCompatibility requires SaveId, exact ExpectedBaseline, an inactive,
nondeleted/noninitializing slot and trusted compatibility acceptance. It records
previous/current baselines atomically without transforming data or identities.
A retry after acknowledgement loss succeeds when the current/previous hashes
prove the same transition; unrelated stale preconditions fail Conflict.
This declares unchanged data compatible. It does not transform incompatible
world records. Actual typed record transformations use the trusted native
migration path below.

## Native world migration

The installed non-distributed Player accepts `--headless --inspect-world-contract`
after ordinary package admission and reports that package's project identity and
world baseline. `--headless --migrate-world-plan <absolute-file>` admits a bounded
version-1 plan against the exact declared target package contract before creating
any reservation. A legacy package without explicit world data/generator versions
cannot be a transformation target. A distributed Player has no authoritative
world document and rejects this maintenance path. Node-managed storage is not
migrated by the local SQLite tool.

This is a trusted host operation, not a Luau service or filesystem capability.
It starts no application/gameplay scripts, network session, renderer or window.
The plan is at most 1 MiB and 64 distinct store/kind/key addresses. It contains
stable SaveId, random MigrationId, exact ExpectedBaseline and TargetBaseline,
and typed KeyValue byte-array or Document Put/Delete operations with explicit
ExpectedRevision. All normal persistence UTF-8, type, depth, node, size and quota
bounds apply. The reserved WorldAdmission store is denied. Native execution
re-admits the original plan bytes rather than trusting mutable parsed DTOs.

The tool acquires the same stable SaveId OS writer as gameplay, then reads the
catalog. One revision-CAS reservation records pending migration identity,
candidate StorageId, target baseline and exact plan hash. Ordinary startup and
catalog mutation reject that slot until completion or explicit abort. Menu
results show RecoveryState Migrating, Compatibility RequiresRecovery and the
opaque RecoveryId. A reservation whose acknowledgement is lost is reconciled by
repeating the same identity and plan; it never creates a new world.

An admitted SQLite online backup copies the verified original profile into a
new, confined `.sqlite.migration` sibling and publishes the verified copy without
replacing an existing destination. Source and candidate share the same stable
ProjectId/WorldId provider identity and limits. Each candidate mutation has a
deterministic operation RequestId. Existing local commit receipts and explicit
postcondition reads reconcile interrupted or uncertain operations. The 64-step
bound fits the provider's 64-receipt retention window. The original database
receives no migration writes.

After all mutations pass, the candidate is closed and reopened through the checked
provider, including SQLite integrity, schema, identity, usage and quota checks.
One final catalog CAS changes StorageId and Baseline together and retains
PreviousStorageId, PreviousBaseline, MigrationId and plan hash. SaveId and WorldId
never change. Player, Studio and private Server use StorageId, falling back to
SaveId for older rows; writer ownership always stays on SaveId. Selection
revalidation compares effective StorageId under that writer. The private child
argument envelope now includes StorageId and requires a matching role pair.

Completed same-ID/same-plan retries succeed by catalog readback. Another plan,
stale baseline, reused storage identity or different pending migration fails
without selecting a candidate. A concurrent catalog change can make final CAS
fail after candidate validation; the original pointer remains selected, and the
same plan can resume against the fresh catalog revision.

`--abort-world-migration` with the exact admitted plan clears only its pending
reservation through CAS. It preserves the original format/storage pointer and
all candidate/staging files. A new migration must choose a new MigrationId after
abort, since the original may have been played again. An interrupted incomplete
backup is retained and returns an explicit uncertain/recovery result rather than
being overwritten. StorageFull, provider failure, cancellation, unsupported
SQLite schemas and invalid output retain the original. Failed/uncertain final
publication requires catalog readback; callers never infer failure means rollback.
Aborting an already committed migration reports AlreadyCommitted and retains the
current selection; it never implies that a completed migration was rolled back.

Migration metadata publishes catalog version 3. Older catalog readers reject it
instead of opening SaveId's old database after promotion. Compatible nonmigration
updates continue to use version 2. Explicitly aborting an initial migration can
return its untouched version-2 row. Recovery data is retained until a separate
trusted retention/purge contract exists. No silent migration or downgrade is
performed. Creators remain responsible for the semantic correctness of their
chosen record transformations; the host verifies typed, bounded persistence
output and declared package identity, not arbitrary game rules.

## Qualification boundaries

The native gargantuan_world_catalog_tests covers memory-provider behavior,
ownership denial, bounds, failure, acknowledgement loss, adoption and downgrade.
The installed gargantuan_application_profile_package fixture covers process
restart, retained preferences and identity, rename, metadata, active-deletion
rejection and delete/restore. Source presence is not execution evidence; actual
runs and identities belong in the campaign qualification register.

The native `gargantuan_world_migration_tests` adds actual durable record copying,
typed transformation, deletion, unrelated-record preservation, failed CAS,
ownership, plan bounds, cancellation, quota exhaustion, restart and explicit-abort
checks. Its source does not itself establish execution or installed-package
acceptance; those receipts must identify the tested source and runtime.
