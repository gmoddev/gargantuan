---
title: ApplicationService lifecycle reference
description: Generated lifecycle reference for ApplicationService.
---

Declaration source: `WORKTREE`. Check host capabilities and distribution qualification.

Controls the enclosing standalone application.

[Lifecycle usage guide](../../guides/standalone-application.mdx)

## ApplicationService.CreatePlatformLobby

Creates a bounded public project lobby. A lobby advertises a session identity, but does not create or authenticate an authoritative game server.

```json
{
  "Name": "CreatePlatformLobby",
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel",
  "Description": "Creates a bounded public project lobby. A lobby advertises a session identity, but does not create or authenticate an authoritative game server.",
  "LuauSignature": "(self: ApplicationService, Options: {Name: string, SessionId: string, Capacity: number?}) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.DownloadPlatformContent

Requests a validated current-application content download and waits for the native provider completion callback. Cancellation does not roll back a Steam-owned download.

```json
{
  "Name": "DownloadPlatformContent",
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel",
  "Description": "Requests a validated current-application content download and waits for the native provider completion callback. Cancellation does not roll back a Steam-owned download.",
  "LuauSignature": "(self: ApplicationService, Id: string) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.FindPlatformLobbies

Queries up to 32 actual provider lobbies matching the project and discovery protocol. Metadata is untrusted and is never an admission grant.

```json
{
  "Name": "FindPlatformLobbies",
  "AsLuau": true,
  "Description": "Queries up to 32 actual provider lobbies matching the project and discovery protocol. Metadata is untrusted and is never an admission grant.",
  "LuauSignature": "(self: ApplicationService) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.GetPlatformCapabilities

Returns actual optional platform availability and individually supported capabilities. Discovery does not establish authenticated game admission.

```json
{
  "Name": "GetPlatformCapabilities",
  "AsLuau": true,
  "Description": "Returns actual optional platform availability and individually supported capabilities. Discovery does not establish authenticated game admission.",
  "LuauSignature": "(self: ApplicationService) -> {Provider: string, ApplicationId: string, Available: boolean, Error: string, Lobbies: boolean, Content: boolean, StructureData: boolean, TrustedSessionBroker: boolean, IdentityTickets: boolean, Entitlements: boolean, Achievements: boolean, Statistics: boolean, CloudSaves: boolean, WorkshopPublishing: boolean, Invitations: boolean, Overlay: boolean}"
}
```

## ApplicationService.GetPlayerSettings

Returns effective native window settings, profile audio controls, frame cap and previous host opportunity timings. GPU work is not inferred from CPU clocks.

```json
{
  "Name": "GetPlayerSettings",
  "AsLuau": true,
  "Description": "Returns effective native window settings, profile audio controls, frame cap and previous host opportunity timings. GPU work is not inferred from CPU clocks.",
  "LuauSignature": "(self: ApplicationService) -> {Ok: true, Value: {WindowMode: \"Windowed\" | \"Borderless\" | \"Exclusive\", Width: number, Height: number, DisplayId: number, PresentationMode: \"VSync\" | \"Immediate\" | \"Mailbox\", Pending: boolean, FrameRateLimit: number, MasterVolume: number, MenuMusicVolume: number, GameplayMusicVolume: number, EffectsVolume: number, RenderQuality: \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\" | \"Custom\", ShadowQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\", BloomQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", AmbientOcclusionQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", AtmosphereQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", ContactShadowQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", ReflectionQuality: \"Authored\" | \"Off\", AutoExposure: \"Authored\" | \"Off\", SurfaceVariation: \"Off\" | \"High\", FoliageFiltering: \"Authored\" | \"Off\", EffectiveShadowQuality: string, RenderDistance: number, Fog: \"Authored\" | \"Light\" | \"Off\", Antialiasing: \"Off\" | \"FXAA\" | \"TAA\", EffectiveAntialiasing: \"Off\" | \"FXAA\" | \"TAA\", EffectiveRenderDistance: number, RenderDistanceMaximum: number, VisualDistanceAvailable: boolean, VisualDistanceMode: \"Unavailable\" | \"CameraOnly\" | \"NativeVisualDemand\", VisualTerrainDiagnosticsAvailable: boolean, VisualCapacityLimited: boolean, VisualPreparationUnsupported: boolean, VisualTargets: number, VisualReadyTargets: number, VisualLeaves: number, VisualJobs: number, VisualBytes: number, VisualFailures: number}, Timing: {FrameIntervalNanoseconds: number, CpuWorkNanoseconds: number, SimulationNanoseconds: number, PresentationWaitNanoseconds: number, PacingWaitNanoseconds: number, SimulationSteps: number, GpuMeasurementAvailable: boolean}} | {Ok: false, Code: string, Message: string}"
}
```

## ApplicationService.GetPlayerSettingsCapabilities

Returns native display and presentation capabilities and bounded display information for the local application.

```json
{
  "Name": "GetPlayerSettingsCapabilities",
  "AsLuau": true,
  "Description": "Returns native display and presentation capabilities and bounded display information for the local application.",
  "LuauSignature": "(self: ApplicationService) -> {Ok: true, Value: {Available: boolean, Windowed: boolean, Borderless: boolean, Exclusive: boolean, VSync: boolean, Immediate: boolean, Mailbox: boolean, ShadowQuality: boolean, RenderDistance: boolean, RenderQuality: boolean, Antialiasing: boolean, Fog: boolean, RenderingEffects: boolean, Displays: {{Id: number, Name: string, Width: number, Height: number, RefreshRate: number}}}} | {Ok: false, Code: string, Message: string}"
}
```

## ApplicationService.GetPreferences

Reads bounded project/profile preferences from the local application, independently of world saves. Missing data returns schema zero, revision zero and empty values.

```json
{
  "Name": "GetPreferences",
  "AsLuau": true,
  "Description": "Reads bounded project/profile preferences from the local application, independently of world saves. Missing data returns schema zero, revision zero and empty values.",
  "LuauSignature": "(self: ApplicationService) -> {Await: (self: any) -> {Ok: boolean, Value: {SchemaVersion: number, Revision: string, Values: {[string]: boolean | number | string}}?, Code: string?, Message: string?}}"
}
```

## ApplicationService.GetState

Returns the state of the local presentation, when available.

```json
{
  "Name": "GetState",
  "AsLuau": true,
  "Description": "Returns the state of the local presentation, when available.",
  "LuauSignature": "(self: ApplicationService) -> (\"Starting\" | \"Running\" | \"Closing\")?"
}
```

## ApplicationService.GetSubscribedPlatformContent

Returns metadata and installed/download state for up to 64 current-application subscriptions.

```json
{
  "Name": "GetSubscribedPlatformContent",
  "AsLuau": true,
  "Description": "Returns metadata and installed/download state for up to 64 current-application subscriptions.",
  "LuauSignature": "(self: ApplicationService) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.JoinPlatformLobby

Requests lobby membership. Gameplay joining still uses SessionService and its trusted one-use grant handoff.

```json
{
  "Name": "JoinPlatformLobby",
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel",
  "Description": "Requests lobby membership. Gameplay joining still uses SessionService and its trusted one-use grant handoff.",
  "LuauSignature": "(self: ApplicationService, Id: string) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.LeavePlatformLobby

Leaves the current platform lobby without changing gameplay authority.

```json
{
  "Name": "LeavePlatformLobby",
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel",
  "Description": "Leaves the current platform lobby without changing gameplay authority.",
  "LuauSignature": "(self: ApplicationService) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.QueryPlatformContent

Queries a bounded page of provider content for this platform application. Provider results are metadata, not executable assets.

```json
{
  "Name": "QueryPlatformContent",
  "AsLuau": true,
  "Description": "Queries a bounded page of provider content for this platform application. Provider results are metadata, not executable assets.",
  "LuauSignature": "(self: ApplicationService, Page: number?) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.Quit

Requests application shutdown after the current callback.

```json
{
  "Name": "Quit",
  "AsLuau": true,
  "Description": "Requests application shutdown after the current callback.",
  "LuauSignature": "(self: ApplicationService) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }"
}
```

## ApplicationService.ReadPlatformStructure

Returns an immutable validated version-1 data-only structure from installed, current, subscribed provider content. No paths, executable code or arbitrary assets are exposed.

```json
{
  "Name": "ReadPlatformStructure",
  "AsLuau": true,
  "Description": "Returns an immutable validated version-1 data-only structure from installed, current, subscribed provider content. No paths, executable code or arbitrary assets are exposed.",
  "LuauSignature": "(self: ApplicationService, Id: string) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}"
}
```

## ApplicationService.SetPlayerSettings

Applies bounded local player options. Unknown or unsupported options fail explicitly. Effective state is returned even after a partial native platform failure; Pending reports asynchronous window transitions. Persist accepted preferences through the application preference store.

```json
{
  "Name": "SetPlayerSettings",
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel",
  "Description": "Applies bounded local player options. Unknown or unsupported options fail explicitly. Effective state is returned even after a partial native platform failure; Pending reports asynchronous window transitions. Persist accepted preferences through the application preference store.",
  "LuauSignature": "(self: ApplicationService, Options: {WindowMode: (\"Windowed\" | \"Borderless\" | \"Exclusive\")?, Width: number?, Height: number?, DisplayId: number?, PresentationMode: (\"VSync\" | \"Immediate\" | \"Mailbox\")?, FrameRateLimit: number?, MasterVolume: number?, MenuMusicVolume: number?, GameplayMusicVolume: number?, EffectsVolume: number?, RenderQuality: (\"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\" | \"Custom\")?, ShadowQuality: (\"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\")?, RenderDistance: number?, Antialiasing: (\"Off\" | \"FXAA\" | \"TAA\")?, Fog: (\"Authored\" | \"Light\" | \"Off\")?, BloomQuality: (\"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\")?, AmbientOcclusionQuality: (\"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\")?, AtmosphereQuality: (\"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\")?, ContactShadowQuality: (\"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\")?, ReflectionQuality: (\"Authored\" | \"Off\")?, AutoExposure: (\"Authored\" | \"Off\")?, SurfaceVariation: (\"Off\" | \"High\")?, FoliageFiltering: (\"Authored\" | \"Off\")?}) -> {Ok: true, Value: {WindowMode: \"Windowed\" | \"Borderless\" | \"Exclusive\", Width: number, Height: number, DisplayId: number, PresentationMode: \"VSync\" | \"Immediate\" | \"Mailbox\", Pending: boolean, FrameRateLimit: number, MasterVolume: number, MenuMusicVolume: number, GameplayMusicVolume: number, EffectsVolume: number, RenderQuality: \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\" | \"Custom\", ShadowQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\", BloomQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", AmbientOcclusionQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", AtmosphereQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", ContactShadowQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", ReflectionQuality: \"Authored\" | \"Off\", AutoExposure: \"Authored\" | \"Off\", SurfaceVariation: \"Off\" | \"High\", FoliageFiltering: \"Authored\" | \"Off\", EffectiveShadowQuality: string, RenderDistance: number, Fog: \"Authored\" | \"Light\" | \"Off\", Antialiasing: \"Off\" | \"FXAA\" | \"TAA\", EffectiveAntialiasing: \"Off\" | \"FXAA\" | \"TAA\", EffectiveRenderDistance: number, RenderDistanceMaximum: number, VisualDistanceAvailable: boolean, VisualDistanceMode: \"Unavailable\" | \"CameraOnly\" | \"NativeVisualDemand\", VisualTerrainDiagnosticsAvailable: boolean, VisualCapacityLimited: boolean, VisualPreparationUnsupported: boolean, VisualTargets: number, VisualReadyTargets: number, VisualLeaves: number, VisualJobs: number, VisualBytes: number, VisualFailures: number}} | {Ok: false, Code: string, Message: string, Effective: {WindowMode: \"Windowed\" | \"Borderless\" | \"Exclusive\", Width: number, Height: number, DisplayId: number, PresentationMode: \"VSync\" | \"Immediate\" | \"Mailbox\", Pending: boolean, FrameRateLimit: number, MasterVolume: number, MenuMusicVolume: number, GameplayMusicVolume: number, EffectsVolume: number, RenderQuality: \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\" | \"Custom\", ShadowQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\", BloomQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", AmbientOcclusionQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", AtmosphereQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", ContactShadowQuality: \"Authored\" | \"Off\" | \"Low\" | \"Medium\" | \"High\" | \"Ultra\", ReflectionQuality: \"Authored\" | \"Off\", AutoExposure: \"Authored\" | \"Off\", SurfaceVariation: \"Off\" | \"High\", FoliageFiltering: \"Authored\" | \"Off\", EffectiveShadowQuality: string, RenderDistance: number, Fog: \"Authored\" | \"Light\" | \"Off\", Antialiasing: \"Off\" | \"FXAA\" | \"TAA\", EffectiveAntialiasing: \"Off\" | \"FXAA\" | \"TAA\", EffectiveRenderDistance: number, RenderDistanceMaximum: number, VisualDistanceAvailable: boolean, VisualDistanceMode: \"Unavailable\" | \"CameraOnly\" | \"NativeVisualDemand\", VisualTerrainDiagnosticsAvailable: boolean, VisualCapacityLimited: boolean, VisualPreparationUnsupported: boolean, VisualTargets: number, VisualReadyTargets: number, VisualLeaves: number, VisualJobs: number, VisualBytes: number, VisualFailures: number}?}"
}
```

## ApplicationService.SetPreferences

Atomically replaces up to 64 scalar settings using the exact read revision. Schema downgrades fail. Unknown outcomes require read-back before retry.

```json
{
  "Name": "SetPreferences",
  "AsLuau": true,
  "Description": "Atomically replaces up to 64 scalar settings using the exact read revision. Schema downgrades fail. Unknown outcomes require read-back before retry.",
  "LuauSignature": "(self: ApplicationService, Options: {SchemaVersion: number, ExpectedRevision: string, Values: {[string]: boolean | number | string}}) -> {Await: (self: any) -> {Ok: boolean, Value: {SchemaVersion: number, Revision: string, Values: {[string]: boolean | number | string}}?, Code: string?, Message: string?}}"
}
```

## ApplicationService.Closing

Fires once when the local host commits to closing the application.

```json
{
  "Name": "Closing",
  "Description": "Fires once when the local host commits to closing the application.",
  "Args": "{t.Bool}"
}
```

