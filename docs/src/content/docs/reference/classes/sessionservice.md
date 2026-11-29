---
title: SessionService
description: Public creator reference for SessionService.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Controls the gameplay session owned by a standalone application.

Kind `Service`. Abstract `False`. Service policy `Default`.

Access through `game:GetService("SessionService")` subject to the service policy and runtime context.

Inherited members from [Instance](./instance.md).

## Properties

## Methods

### SessionService.FindServers

Lists current sessions supplied by the native launcher for the selected source.

```text
(self: SessionService, Source: "LAN" | "Node" | "Steam", Cursor: string?) -> { Await: (self: any) -> ({ Ok: true, Value: {Items: {{Id: string, Name: string}}, NextCursor: string?} } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: {Items: {{Id: string, Name: string}}, NextCursor: string?} } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### SessionService.GetSession

Returns a session snapshot.

```text
(self: SessionService) -> { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### SessionService.Host

Opens an enrolled multiplayer Server and joins it as a player.

```text
(self: SessionService, Options: {SaveId: string?, MaxPlayers: number?, Discovery: ("LAN" | "Node" | "Steam")?}?) -> { Await: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### SessionService.Join

Connects to an admitted direct target.

```text
(self: SessionService, Target: ({Kind: "Direct", Address: string} | {Kind: "Listing", Id: string})) -> { Await: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### SessionService.Leave

Retires the current gameplay session.

```text
(self: SessionService) -> { Await: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### SessionService.Reconnect

Starts a fresh connection to the last remote session after leaving or disconnecting.

```text
(self: SessionService) -> { Await: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### SessionService.StartLocal

Starts an offline world or its provisioned private Server.

```text
(self: SessionService, Options: { SaveId: string?, PrivateServer: boolean? }?) -> { Await: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: { Generation: string, State: "Idle" | "Starting" | "Connecting" | "Active" | "Leaving", World: "Absent" | "Preparing" | "Ready" | "Retiring", Mode: ("Offline" | "PrivateHost" | "MultiplayerHost" | "Remote")?, SaveId: string?, WorldId: string?, LastError: {Ok: false, Code: string, Message: string, RecoveryId: string?}? } } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Signals

### SessionService.Changed

Fires with an immutable snapshot at each committed session transition.

```json
{
  "Args": "{{kind = \"c\", cType = \"gargantuan::SessionSnapshot\", luauType = Info, cIncludes = {'\"gargantuan/runtime/SessionSnapshot.hpp\"'}}}"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
