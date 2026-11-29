---
title: RunService
description: Public creator reference for RunService.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Provides access to the runtime.

Kind `Service`. Abstract `False`. Service policy `Default`.

Access through `game:GetService("RunService")` subject to the service policy and runtime context.

Inherited members from [Instance](./instance.md).

## Properties

## Methods

### RunService.IsGameplayPaused

Returns the committed gameplay pause state.

```text
(self: RunService) -> boolean
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### RunService.PauseGameplay

Requests a pause at the next simulation boundary.

```text
(self: RunService) -> { Await: (self: any) -> ({ Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### RunService.ResumeGameplay

Releases the caller's gameplay pause.

```text
(self: RunService) -> { Await: (self: any) -> ({ Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string }), GetResult: (self: any) -> ({ Ok: true, Value: boolean } | { Ok: false, Code: string, Message: string })?, GetState: (self: any) -> string, GetProgress: (self: any) -> {Phase: string}?, ProgressChanged: Signal, Cancel: (self: any) -> boolean, Completed: Signal }
```

```json
{
  "AsLuau": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Signals

### RunService.GameplayPauseChanged

Fired in presentation when the effective gameplay hold changes.

```json
{
  "Args": "{ t.Bool }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### RunService.PostSimulation

Fired after simulating WorldRoots. Listeners receive the delta time

```json
{
  "Args": "{ t.Float }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### RunService.PreRender

Fired before rendering the scene. Listeners receive the delta time.

```json
{
  "Args": "{ t.Float }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### RunService.PreSimulation

Fired before simulating WorldRoots. Listeners receive the delta time

```json
{
  "Args": "{ t.Float }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
