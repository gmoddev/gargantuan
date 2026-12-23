---
status: current
owner: editor-host
last_verified: 2026-08-23
related_code:
  - include/gargantuan/classes/DataModel.hpp
  - include/gargantuan/filesystem/Project.hpp
  - src/editor/EditorHost.cpp
  - src/editor/EditorProjectCommands.cpp
  - src/editor/EditorProjectTransfer.cpp
  - src/filesystem/Project.cpp
related_adrs: []
---

# Project revision and persistence

## Authority and revision

Each loaded `DataModel` owns an explicitly initialized unsigned 64-bit
`AuthoritativeRevision`. A successfully loaded existing project starts at 1.
The counter advances once when a committed authoring mutation changes state
represented by project serialization. Exhaustion throws and never wraps.

Initialization establishes the canonical `Workspace` and `AssetService` before
revision 1 becomes observable. Lazy service lookup after a new project is
published therefore cannot manufacture project state and advance a pristine
project to revision 2.

Current revision-bearing mutations are saved reflected properties (including
`Name`), Attributes, Tags, class-extension values, custom-class property state,
existing hierarchy/lifecycle changes, and committed asset import/reimport/delete
state. Rejected and detected no-op gateway
mutations do not advance it. Transient properties, viewport/camera state,
selection, diagnostics, networking, and Studio layout do not advance it.

The project revision is neither a transaction identifier nor an alias for
`ChangeJournal.Sequence`, network sequence state, or `ObjectId` generation.
Create, recursive Delete, subtree Duplicate, and changed Reparent use a narrow
revision batch so each logical structural operation advances this same counter
once even when lifecycle work emits multiple journal records. Rejected
structural operations and same-parent no-ops do not advance it. This revision
batch remains operation-level accounting for non-transactional internal callers.
Explicit and implicit Studio transactions provide their enclosing single
revision boundary and bounded semantic history.

## Persisted revision and dirty state

EditorHost owns the active project destination and `PersistedRevision` for its
loaded session. Successful Open initializes both revisions to 1. Dirty state is
derived only as `AuthoritativeRevision != PersistedRevision`.

A save serializes one coherent authoritative state into an in-memory
`Project::PersistenceSnapshot` carrying the exact captured revision. Only a
successful atomic persistence operation assigns that value to
`PersistedRevision`; failure leaves it unchanged.

The snapshot contains scene JSON plus Asset Foundation 1 catalog JSON and the
deduplicated canonical artifact set required by that catalog. Asset bytes do not
enter the scene document. Local Play consumes this same in-memory asset snapshot,
so unsaved authoring content is isolated at the exact launch revision.

If revision N is captured, a later mutation advances the live project to N+1,
and the write succeeds, the result remains persisted N, authoritative N+1, and
dirty. Synchronous EditorHost persistence currently runs at its authoritative
safe point; the snapshot contract preserves this rule if scheduling broadens.

## Document replacement

[Project commands](../../src/editor/EditorProjectCommands.cpp) run on the
EditorHost owner loop. Open and Create share one retirement path for the
old world, filesystem, camera, presentation configuration and journal cursors.
Open can stage a matching-schema world before retirement. A different schema
requires retirement before bootstrap. A failed load after that point cannot
restore the old session. Studio uses a candidate process when replacing a
document. Unadopted candidates are destroyed under journal suppression.

[PreRun and GAS transfer](../../src/editor/EditorProjectTransfer.cpp) use the
active project and schema. Opening a GAS place replaces the world, clears
authoring cursors and advances viewport generation, while retaining the
project destination and viewport configuration. It starts dirty. Importing a
model goes through the mutation gateway in the existing world.

## Save and Save As

`SaveProject` and `SaveProjectAs` accept an optional optimistic
`ExpectedRevision`; neither accepts caller-supplied dirty state. Save persists to
the engine-owned destination. Save As additionally requires one absolute local
project-root destination. EditorHost rejects a stale revision before capturing or
writing the authoritative snapshot, and rejects malformed, URI-like, non-absolute,
or file destinations after bounded normalization.

Save As constructs a candidate destination, preserves the existing instance
format, copies the PreRun schema file when present, and persists the snapshot.
The live destination and `DataModel` filesystem/root change only after success.
Failure or revision conflict leaves the target contents, old destination,
persisted revision, and dirty state intact. Studio supplies the revision it has
observed; Save As remains a Studio-only operation and is not exposed through MCP.

## Atomic persistence and errors

Persistence serializes before touching the target. Asset artifacts are installed
first, then `.gargantuan/assets/catalog.json`, then the scene document. Each file
uses a unique temporary file beside it, flushes and closes it, then atomically replaces the target
(`MoveFileExW` with replace/write-through on Windows, same-filesystem rename
elsewhere). A pre-replacement failure removes the temporary and preserves the
prior valid file. Foundation 1 does not yet provide one directory-wide atomic
transaction or garbage collection of artifacts made unreachable by a later save.

EditorHost normalizes missing project, invalid destination, serialization,
filesystem, and persistence failures into structured errors. The instance JSON
format remains version 4; no format or migration framework was added.

Save rejects while an explicit authoring transaction is open. Successful Save
does not clear transaction history; persistence revision and authoring history
remain separate.

## Protocol propagation

Open, snapshot, journal polling, Save, Save As, and `GetProjectState` expose
authoritative revision, persisted revision, derived dirty state, and current
destination. Journal sequence remains independent. Studio cannot choose a
revision or mark the project clean.
