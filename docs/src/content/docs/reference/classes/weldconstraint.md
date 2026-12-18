---
title: WeldConstraint
description: Public creator reference for WeldConstraint.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

	Connects two BaseParts together such that their relative position and orientation remain the same.

Kind `Class`. Abstract `False`. Service policy `Default`.

Abstract status describes the declaration. Constructibility can also depend on native restrictions and capabilities.

Inherited members from [Constraint](./constraint.md).

Inherited members from [Instance](./instance.md).

## Properties

### WeldConstraint.Part0

First part of this constraint.

```json
{
  "OverrideRead": "GetPart0",
  "OverrideWrite": "SetPart0",
  "Type": "t.Optional(t.Instance(\"BasePart\"))",
  "Unmodified": "std::nullopt",
  "Serializable": true,
  "Replicated": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WeldConstraint.Part1

Second part of this constraint.

```json
{
  "OverrideRead": "GetPart1",
  "OverrideWrite": "SetPart1",
  "Type": "t.Optional(t.Instance(\"BasePart\"))",
  "Unmodified": "std::nullopt",
  "Serializable": true,
  "Replicated": true
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Methods

## Signals

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
