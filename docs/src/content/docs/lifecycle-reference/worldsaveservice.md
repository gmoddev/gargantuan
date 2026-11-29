---
title: WorldSaveService lifecycle reference
description: Generated lifecycle reference for WorldSaveService.
---

Declaration source: `WORKTREE`. Check host capabilities and distribution qualification.

Manages world slots in the local project profile.

[Lifecycle usage guide](../../guides/standalone-application.mdx)

## WorldSaveService.AdoptCompatibility

Adopts the current baseline only when the trusted package explicitly accepts the exact previous baseline. Does not transform saved data.

```json
{
  "Name": "AdoptCompatibility",
  "AsLuau": true,
  "Description": "Adopts the current baseline only when the trusted package explicitly accepts the exact previous baseline. Does not transform saved data.",
  "LuauSignature": "(self: WorldSaveService, Options: {SaveId: string, ExpectedBaseline: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.Create

Commits a world slot with an optional seed.

```json
{
  "Name": "Create",
  "AsLuau": true,
  "Description": "Commits a world slot with an optional seed.",
  "LuauSignature": "(self: WorldSaveService, Options: {Name: string, Seed: string?}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.Delete

Marks an inactive world deleted while retaining its recoverable data. Does not reclaim disk space.

```json
{
  "Name": "Delete",
  "AsLuau": true,
  "Description": "Marks an inactive world deleted while retaining its recoverable data. Does not reclaim disk space.",
  "LuauSignature": "(self: WorldSaveService, Options: {SaveId: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.GetCurrentWorld

Reads the selected save in authoritative gameplay.

```json
{
  "Name": "GetCurrentWorld",
  "AsLuau": true,
  "Description": "Reads the selected save in authoritative gameplay.",
  "LuauSignature": "(self: WorldSaveService) -> { Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string }"
}
```

## WorldSaveService.List

Lists saved worlds, compatibility and recovery state. Migrating slots expose an opaque RecoveryId and cannot start until native maintenance resolves them.

```json
{
  "Name": "List",
  "AsLuau": true,
  "Description": "Lists saved worlds, compatibility and recovery state. Migrating slots expose an opaque RecoveryId and cannot start until native maintenance resolves them.",
  "LuauSignature": "(self: WorldSaveService, Cursor: string?) -> { Await: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.ListDeleted

Lists recoverable deleted worlds by their original identities.

```json
{
  "Name": "ListDeleted",
  "AsLuau": true,
  "Description": "Lists recoverable deleted worlds by their original identities.",
  "LuauSignature": "(self: WorldSaveService, Cursor: string?) -> { Await: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.Rename

Atomically renames a stable world slot.

```json
{
  "Name": "Rename",
  "AsLuau": true,
  "Description": "Atomically renames a stable world slot.",
  "LuauSignature": "(self: WorldSaveService, Options: {SaveId: string, Name: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.ResolveCreate

Reads a world slot after an uncertain create outcome.

```json
{
  "Name": "ResolveCreate",
  "AsLuau": true,
  "Description": "Reads a world slot after an uncertain create outcome.",
  "LuauSignature": "(self: WorldSaveService, RecoveryId: string) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.Restore

Restores a deleted slot by its original identity.

```json
{
  "Name": "Restore",
  "AsLuau": true,
  "Description": "Restores a deleted slot by its original identity.",
  "LuauSignature": "(self: WorldSaveService, Options: {SaveId: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

## WorldSaveService.UpdateMetadata

Atomically replaces up to 16 scalar metadata fields and an optional preview asset reference.

```json
{
  "Name": "UpdateMetadata",
  "AsLuau": true,
  "Description": "Atomically replaces up to 16 scalar metadata fields and an optional preview asset reference.",
  "LuauSignature": "(self: WorldSaveService, Options: {SaveId: string, Metadata: {[string]: boolean | number | string}, Preview: string?}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }"
}
```

