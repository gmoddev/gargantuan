---
title: ApplicationService
description: Public creator reference for ApplicationService.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Controls the enclosing standalone application.

Kind `Service`. Abstract `False`. Service policy `Default`.

Access through `game:GetService("ApplicationService")` subject to the service policy and runtime context.

Inherited members from [Instance](./instance.md).

## Properties

## Methods

### ApplicationService.CreatePlatformLobby

Creates a bounded public project lobby. A lobby advertises a session identity, but does not create or authenticate an authoritative game server.

```text
(self: ApplicationService, Options: {Name: string, SessionId: string, Capacity: number?}) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.DownloadPlatformContent

Requests a validated current-application content download and waits for the native provider completion callback. Cancellation does not roll back a Steam-owned download.

```text
(self: ApplicationService, Id: string) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.FindPlatformLobbies

Queries up to 32 actual provider lobbies matching the project and discovery protocol. Metadata is untrusted and is never an admission grant.

```text
(self: ApplicationService) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.GetPlatformCapabilities

Returns actual optional platform availability and individually supported capabilities. Discovery does not establish authenticated game admission.

```text
(self: ApplicationService) -> {Provider: string, ApplicationId: string, Available: boolean, Error: string, Lobbies: boolean, Content: boolean, StructureData: boolean, TrustedSessionBroker: boolean, IdentityTickets: boolean, Entitlements: boolean, Achievements: boolean, Statistics: boolean, CloudSaves: boolean, WorkshopPublishing: boolean, Invitations: boolean, Overlay: boolean}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.GetPlayerSettings

Returns effective native window settings, profile audio controls, frame cap and previous host opportunity timings. GPU work is not inferred from CPU clocks.

```text
(self: ApplicationService) -> {Ok: true, Value: {WindowMode: "Windowed" | "Borderless" | "Exclusive", Width: number, Height: number, DisplayId: number, PresentationMode: "VSync" | "Immediate" | "Mailbox", Pending: boolean, FrameRateLimit: number, MasterVolume: number, MenuMusicVolume: number, GameplayMusicVolume: number, EffectsVolume: number, RenderQuality: "Off" | "Low" | "Medium" | "High" | "Ultra" | "Custom", ShadowQuality: "Authored" | "Off" | "Low" | "Medium" | "High", BloomQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", AmbientOcclusionQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", AtmosphereQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", ContactShadowQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", ReflectionQuality: "Authored" | "Off", AutoExposure: "Authored" | "Off", SurfaceVariation: "Off" | "High", FoliageFiltering: "Authored" | "Off", EffectiveShadowQuality: string, RenderDistance: number, Fog: "Authored" | "Light" | "Off", Antialiasing: "Off" | "FXAA" | "TAA", EffectiveAntialiasing: "Off" | "FXAA" | "TAA", EffectiveRenderDistance: number, RenderDistanceMaximum: number, VisualDistanceAvailable: boolean, VisualDistanceMode: "Unavailable" | "CameraOnly" | "NativeVisualDemand", VisualTerrainDiagnosticsAvailable: boolean, VisualCapacityLimited: boolean, VisualPreparationUnsupported: boolean, VisualTargets: number, VisualReadyTargets: number, VisualLeaves: number, VisualJobs: number, VisualBytes: number, VisualFailures: number}, Timing: {FrameIntervalNanoseconds: number, CpuWorkNanoseconds: number, SimulationNanoseconds: number, PresentationWaitNanoseconds: number, PacingWaitNanoseconds: number, SimulationSteps: number, GpuMeasurementAvailable: boolean}} | {Ok: false, Code: string, Message: string}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.GetPlayerSettingsCapabilities

Returns native display and presentation capabilities and bounded display information for the local application.

```text
(self: ApplicationService) -> {Ok: true, Value: {Available: boolean, Windowed: boolean, Borderless: boolean, Exclusive: boolean, VSync: boolean, Immediate: boolean, Mailbox: boolean, ShadowQuality: boolean, RenderDistance: boolean, RenderQuality: boolean, Antialiasing: boolean, Fog: boolean, RenderingEffects: boolean, Displays: {{Id: number, Name: string, Width: number, Height: number, RefreshRate: number}}}} | {Ok: false, Code: string, Message: string}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.GetPreferences

Reads bounded project/profile preferences from the local application, independently of world saves. Missing data returns schema zero, revision zero and empty values.

```text
(self: ApplicationService) -> {Await: (self: any) -> {Ok: boolean, Value: {SchemaVersion: number, Revision: string, Values: {[string]: boolean | number | string}}?, Code: string?, Message: string?}}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.GetState

Returns the state of the local presentation, when available.

```text
(self: ApplicationService) -> ("Starting" | "Running" | "Closing")?
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.GetSubscribedPlatformContent

Returns metadata and installed/download state for up to 64 current-application subscriptions.

```text
(self: ApplicationService) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.JoinPlatformLobby

Requests lobby membership. Gameplay joining still uses SessionService and its trusted one-use grant handoff.

```text
(self: ApplicationService, Id: string) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.LeavePlatformLobby

Leaves the current platform lobby without changing gameplay authority.

```text
(self: ApplicationService) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.QueryPlatformContent

Queries a bounded page of provider content for this platform application. Provider results are metadata, not executable assets.

```text
(self: ApplicationService, Page: number?) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.Quit

Requests application shutdown after the current callback.

```text
(self: ApplicationService) -> { Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.ReadPlatformStructure

Returns an immutable validated version-1 data-only structure from installed, current, subscribed provider content. No paths, executable code or arbitrary assets are exposed.

```text
(self: ApplicationService, Id: string) -> {Await: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string}), GetResult: (self: any) -> ({Ok: true, Value: {LobbyId: string?, Lobbies: {{Id: string, Name: string, SessionId: string, OwnerId: string, Members: number, Capacity: number}}, Items: {{Id: string, Name: string, Subscribed: boolean, Installed: boolean, NeedsUpdate: boolean, Downloading: boolean, DownloadedBytes: number, TotalBytes: number}}, NextPage: number?, Structure: {ContentId: string, ProjectId: string, Version: number, SchemaVersion: number, Cells: {{X: number, Y: number, Z: number, Block: string, Rotation: number}}}?}} | {Ok: false, Code: string, Message: string})?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, Cancel: (self: any) -> boolean, Completed: Signal, ProgressChanged: Signal}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.SetPlayerSettings

Applies bounded local player options. Unknown or unsupported options fail explicitly. Effective state is returned even after a partial native platform failure; Pending reports asynchronous window transitions. Persist accepted preferences through the application preference store.

```text
(self: ApplicationService, Options: {WindowMode: ("Windowed" | "Borderless" | "Exclusive")?, Width: number?, Height: number?, DisplayId: number?, PresentationMode: ("VSync" | "Immediate" | "Mailbox")?, FrameRateLimit: number?, MasterVolume: number?, MenuMusicVolume: number?, GameplayMusicVolume: number?, EffectsVolume: number?, RenderQuality: ("Off" | "Low" | "Medium" | "High" | "Ultra" | "Custom")?, ShadowQuality: ("Authored" | "Off" | "Low" | "Medium" | "High")?, RenderDistance: number?, Antialiasing: ("Off" | "FXAA" | "TAA")?, Fog: ("Authored" | "Light" | "Off")?, BloomQuality: ("Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra")?, AmbientOcclusionQuality: ("Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra")?, AtmosphereQuality: ("Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra")?, ContactShadowQuality: ("Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra")?, ReflectionQuality: ("Authored" | "Off")?, AutoExposure: ("Authored" | "Off")?, SurfaceVariation: ("Off" | "High")?, FoliageFiltering: ("Authored" | "Off")?}) -> {Ok: true, Value: {WindowMode: "Windowed" | "Borderless" | "Exclusive", Width: number, Height: number, DisplayId: number, PresentationMode: "VSync" | "Immediate" | "Mailbox", Pending: boolean, FrameRateLimit: number, MasterVolume: number, MenuMusicVolume: number, GameplayMusicVolume: number, EffectsVolume: number, RenderQuality: "Off" | "Low" | "Medium" | "High" | "Ultra" | "Custom", ShadowQuality: "Authored" | "Off" | "Low" | "Medium" | "High", BloomQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", AmbientOcclusionQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", AtmosphereQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", ContactShadowQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", ReflectionQuality: "Authored" | "Off", AutoExposure: "Authored" | "Off", SurfaceVariation: "Off" | "High", FoliageFiltering: "Authored" | "Off", EffectiveShadowQuality: string, RenderDistance: number, Fog: "Authored" | "Light" | "Off", Antialiasing: "Off" | "FXAA" | "TAA", EffectiveAntialiasing: "Off" | "FXAA" | "TAA", EffectiveRenderDistance: number, RenderDistanceMaximum: number, VisualDistanceAvailable: boolean, VisualDistanceMode: "Unavailable" | "CameraOnly" | "NativeVisualDemand", VisualTerrainDiagnosticsAvailable: boolean, VisualCapacityLimited: boolean, VisualPreparationUnsupported: boolean, VisualTargets: number, VisualReadyTargets: number, VisualLeaves: number, VisualJobs: number, VisualBytes: number, VisualFailures: number}} | {Ok: false, Code: string, Message: string, Effective: {WindowMode: "Windowed" | "Borderless" | "Exclusive", Width: number, Height: number, DisplayId: number, PresentationMode: "VSync" | "Immediate" | "Mailbox", Pending: boolean, FrameRateLimit: number, MasterVolume: number, MenuMusicVolume: number, GameplayMusicVolume: number, EffectsVolume: number, RenderQuality: "Off" | "Low" | "Medium" | "High" | "Ultra" | "Custom", ShadowQuality: "Authored" | "Off" | "Low" | "Medium" | "High", BloomQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", AmbientOcclusionQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", AtmosphereQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", ContactShadowQuality: "Authored" | "Off" | "Low" | "Medium" | "High" | "Ultra", ReflectionQuality: "Authored" | "Off", AutoExposure: "Authored" | "Off", SurfaceVariation: "Off" | "High", FoliageFiltering: "Authored" | "Off", EffectiveShadowQuality: string, RenderDistance: number, Fog: "Authored" | "Light" | "Off", Antialiasing: "Off" | "FXAA" | "TAA", EffectiveAntialiasing: "Off" | "FXAA" | "TAA", EffectiveRenderDistance: number, RenderDistanceMaximum: number, VisualDistanceAvailable: boolean, VisualDistanceMode: "Unavailable" | "CameraOnly" | "NativeVisualDemand", VisualTerrainDiagnosticsAvailable: boolean, VisualCapacityLimited: boolean, VisualPreparationUnsupported: boolean, VisualTargets: number, VisualReadyTargets: number, VisualLeaves: number, VisualJobs: number, VisualBytes: number, VisualFailures: number}?}
```

```json
{
  "AsLuau": true,
  "RequiredCapability": "MutateDataModel"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### ApplicationService.SetPreferences

Atomically replaces up to 64 scalar settings using the exact read revision. Schema downgrades fail. Unknown outcomes require read-back before retry.

```text
(self: ApplicationService, Options: {SchemaVersion: number, ExpectedRevision: string, Values: {[string]: boolean | number | string}}) -> {Await: (self: any) -> {Ok: boolean, Value: {SchemaVersion: number, Revision: string, Values: {[string]: boolean | number | string}}?, Code: string?, Message: string?}}
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Signals

### ApplicationService.Closing

Fires once when the local host commits to closing the application.

```json
{
  "Args": "{t.Bool}"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
