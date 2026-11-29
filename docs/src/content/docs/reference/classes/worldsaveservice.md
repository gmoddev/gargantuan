---
title: WorldSaveService
description: Public creator reference for WorldSaveService.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Manages world slots in the local project profile.

Kind `Service`. Abstract `False`. Service policy `Default`.

Access through `game:GetService("WorldSaveService")` subject to the service policy and runtime context.

Inherited members from [Instance](./instance.md).

## Properties

## Methods

### WorldSaveService.AdoptCompatibility

Adopts the current baseline only when the trusted package explicitly accepts the exact previous baseline. Does not transform saved data.

```text
(self: WorldSaveService, Options: {SaveId: string, ExpectedBaseline: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.Create

Commits a world slot with an optional seed.

```text
(self: WorldSaveService, Options: {Name: string, Seed: string?}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.Delete

Marks an inactive world deleted while retaining its recoverable data. Does not reclaim disk space.

```text
(self: WorldSaveService, Options: {SaveId: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.GetCurrentWorld

Reads the selected save in authoritative gameplay.

```text
(self: WorldSaveService) -> { Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.List

Lists saved worlds, compatibility and recovery state. Migrating slots expose an opaque RecoveryId and cannot start until native maintenance resolves them.

```text
(self: WorldSaveService, Cursor: string?) -> { Await: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.ListDeleted

Lists recoverable deleted worlds by their original identities.

```text
(self: WorldSaveService, Cursor: string?) -> { Await: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { Items: {{ SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? }}, NextCursor: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.Rename

Atomically renames a stable world slot.

```text
(self: WorldSaveService, Options: {SaveId: string, Name: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.ResolveCreate

Reads a world slot after an uncertain create outcome.

```text
(self: WorldSaveService, RecoveryId: string) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.Restore

Restores a deleted slot by its original identity.

```text
(self: WorldSaveService, Options: {SaveId: string}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WorldSaveService.UpdateMetadata

Atomically replaces up to 16 scalar metadata fields and an optional preview asset reference.

```text
(self: WorldSaveService, Options: {SaveId: string, Metadata: {[string]: boolean | number | string}, Preview: string?}) -> { Await: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? }), GetResult: (self: any) -> ({ Ok: true, Value: { SaveId: string, WorldId: string, Name: string, Seed: string?, Revision: string, Compatibility: string, CompatibilityFingerprint: string, PreviousCompatibilityFingerprint: string?, RecoveryState: string, RecoveryId: string?, LastPlayed: number, Metadata: {[string]: boolean | number | string}, Preview: string? } } | { Ok: false, Code: string, Message: string, RecoveryId: string? })?, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Signals

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
