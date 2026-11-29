---
title: DataModel lifecycle reference
description: Generated lifecycle reference for DataModel.
---

Declaration source: `WORKTREE`. Check host capabilities and distribution qualification.

Class that provides the root hierachy and services

[Lifecycle usage guide](../../guides/standalone-application.mdx)

## DataModel.ApplicationEntry

Project-local durable SourceId of the standalone client entry. Empty uses direct startup.

```json
{
  "Name": "ApplicationEntry",
  "Description": "Project-local durable SourceId of the standalone client entry. Empty uses direct startup.",
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

## DataModel.WorldCompatibleBaselines

JSON array of at most 16 exact predecessor world fingerprints explicitly declared compatible by the creator. This declares data compatibility; it does not transform world records.

```json
{
  "Name": "WorldCompatibleBaselines",
  "Description": "JSON array of at most 16 exact predecessor world fingerprints explicitly declared compatible by the creator. This declares data compatibility; it does not transform world records.",
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

## DataModel.WorldDataVersion

Creator-owned persistent world data format. Set with WorldGeneratorVersion to declare compatibility across package updates; empty retains strict legacy fingerprint matching.

```json
{
  "Name": "WorldDataVersion",
  "Description": "Creator-owned persistent world data format. Set with WorldGeneratorVersion to declare compatibility across package updates; empty retains strict legacy fingerprint matching.",
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

## DataModel.WorldGeneratorVersion

Creator-owned persistent baseline and generator contract. Change when existing world records cannot safely replay over a new generator or baseline.

```json
{
  "Name": "WorldGeneratorVersion",
  "Description": "Creator-owned persistent baseline and generator contract. Change when existing world records cannot safely replay over a new generator or baseline.",
  "Type": "t.String",
  "Unmodified": "std::string()",
  "Serializable": true,
  "Replicated": false,
  "AuthoringOnly": true,
  "Category": "Application"
}
```

## DataModel.IsMainMenuVisible

Reads the current application's menu visibility.

```json
{
  "Name": "IsMainMenuVisible",
  "Description": "Reads the current application's menu visibility.",
  "AsLuau": true,
  "LuauSignature": "(self: DataModel) -> boolean"
}
```

## DataModel.SetGameplayInputEnabled

Controls local input delivery to the active gameplay session.

```json
{
  "Name": "SetGameplayInputEnabled",
  "Description": "Controls local input delivery to the active gameplay session.",
  "AsLuau": true,
  "LuauSignature": "(self: DataModel, Enabled: boolean) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }"
}
```

## DataModel.SetMainMenu

Registers the application's ScreenGui. Pass nil to clear the selection.

```json
{
  "Name": "SetMainMenu",
  "Description": "Registers the application's ScreenGui. Pass nil to clear the selection.",
  "AsLuau": true,
  "LuauSignature": "(self: DataModel, Menu: ScreenGui?) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }"
}
```

## DataModel.SetMainMenuVisible

Shows or hides the registered application menu.

```json
{
  "Name": "SetMainMenuVisible",
  "Description": "Shows or hides the registered application menu.",
  "AsLuau": true,
  "LuauSignature": "(self: DataModel, Visible: boolean) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }"
}
```

