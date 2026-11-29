---
title: DataModel
description: Public creator reference for DataModel.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Class that provides the root hierachy and services

Kind `Class`. Abstract `False`. Service policy `Default`.

Abstract status describes the declaration. Constructibility can also depend on native restrictions and capabilities.

Inherited members from [ServiceProvider](./serviceprovider.md).

Inherited members from [Instance](./instance.md).

## Properties

### DataModel.ApplicationEntry

Project-local durable SourceId of the standalone client entry. Empty uses direct startup.

```json
{
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### DataModel.WorldCompatibleBaselines

JSON array of at most 16 exact predecessor world fingerprints explicitly declared compatible by the creator. This declares data compatibility; it does not transform world records.

```json
{
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### DataModel.WorldDataVersion

Creator-owned persistent world data format. Set with WorldGeneratorVersion to declare compatibility across package updates; empty retains strict legacy fingerprint matching.

```json
{
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### DataModel.WorldGeneratorVersion

Creator-owned persistent baseline and generator contract. Change when existing world records cannot safely replay over a new generator or baseline.

```json
{
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Methods

### DataModel.IsMainMenuVisible

Reads the current application's menu visibility.

```text
(self: DataModel) -> boolean
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### DataModel.SetGameplayInputEnabled

Controls local input delivery to the active gameplay session.

```text
(self: DataModel, Enabled: boolean) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### DataModel.SetMainMenu

Registers the application's ScreenGui. Pass nil to clear the selection.

```text
(self: DataModel, Menu: ScreenGui?) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### DataModel.SetMainMenuVisible

Shows or hides the registered application menu.

```text
(self: DataModel, Visible: boolean) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }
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
