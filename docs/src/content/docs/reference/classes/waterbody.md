---
title: WaterBody
description: Public creator reference for WaterBody.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

A rectangular water surface in its WorldRoot with an optional fixed or terrain bed. A still lake by default. Two independently directed waves can drive the visible surface and buoyancy.

Kind `Class`. Abstract `False`. Service policy `Default`.

Abstract status describes the declaration. Constructibility can also depend on native restrictions and capabilities.

Inherited members from [Instance](./instance.md).

## Properties

### WaterBody.Center

World center of the rectangle. Y is the mean water level.

```json
{
  "Type": "t.Vector3",
  "Unmodified": "glm::vec3(0.0f)",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = -30000, maximum = 30000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ChopAmplitude

Secondary wave amplitude in world units, from the mean level to a crest.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = 0, maximum = 4 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ChopDirection

Direction of travel in degrees from +X toward +Z.

```json
{
  "Type": "t.Float",
  "Unmodified": "65.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = -360, maximum = 360 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ChopLength

Distance in world units between successive crests.

```json
{
  "Type": "t.Float",
  "Unmodified": "24.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = 8, maximum = 2048 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ChopPhase

Initial phase in degrees at the center. Zero places a crest there at time zero.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = -360, maximum = 360 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.CurrentX

Uniform current along world X in units per simulation second.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = -100, maximum = 100 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.CurrentZ

Uniform current along world Z in units per simulation second.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = -100, maximum = 100 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.Density

Mass per unit volume used for displacement.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = 0.000001, maximum = 1000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.DepthMode

Selects no floor, a fixed distance below mean level, or a single exposed bed from committed Workspace terrain.

```json
{
  "Type": "t.EnumItem(\"WaterDepthMode\")",
  "Unmodified": "Enums::WaterDepthMode::Unbounded",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.Enabled

Enables this body for sampling, visible geometry and buoyancy. Disabled bodies still reserve a body slot.

```json
{
  "Type": "t.Bool",
  "Unmodified": "true",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.FixedDepth

Distance below Center.Y in Fixed mode. This limits displacement and creates no solid collider.

```json
{
  "Type": "t.Float",
  "Unmodified": "4.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = 0.01, maximum = 4096 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.Length

Full extent along world Z.

```json
{
  "Type": "t.Float",
  "Unmodified": "128.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = 1, maximum = 4096 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.RippleStrength

Strength of small lighting ripples. Zero leaves only the sampled surface normal.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.25f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ShallowColor

Linear RGB scattering color near the bed in finite water.

```json
{
  "Type": "t.Color3",
  "Unmodified": "gargantuan::Color3(0.065f, 0.44f, 0.405f)",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ShallowDepth

Depth over which shallow color transitions to WaterColor. Zero disables the tint.

```json
{
  "Type": "t.Float",
  "Unmodified": "6.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 128 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.ShoreFoam

Intensity of cosmetic foam near the shoreline in finite water.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.45f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.TerrainDepthLimit

Search distance below mean level in Terrain mode. A missing floor or ambiguous column is unavailable.

```json
{
  "Type": "t.Float",
  "Unmodified": "32.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = 1, maximum = 128 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.Transparency

Visible transmission at normal incidence. Grazing reflections reduce transmission.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.18f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 0.9 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WakeStrength

Buoyant box contact shading and trailing foam intensity. Zero disables both and retains no wake history.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WaterColor

Linear RGB scattering color of the surface.

```json
{
  "Type": "t.Color3",
  "Unmodified": "gargantuan::Color3(0.018f, 0.19f, 0.245f)",
  "Serializable": true,
  "Replicated": true,
  "Category": "Appearance",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WaveAmplitude

Swell amplitude in world units, from the mean level to a crest.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = 0, maximum = 16 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WaveAttenuationDepth

Fade resolved waves toward shore below this reference depth. Zero disables attenuation.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = 0, maximum = 128 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WaveDirection

Direction of travel in degrees from +X toward +Z.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = -360, maximum = 360 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WaveLength

Distance in world units between successive crests.

```json
{
  "Type": "t.Float",
  "Unmodified": "80.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = 8, maximum = 2048 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WavePhase

Initial phase in degrees at the center. Zero places a crest there at time zero.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = -360, maximum = 360 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.WaveSpread

Distributes part of each wave into two oblique components. All components contribute to queries and buoyancy.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Waves",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### WaterBody.Width

Full extent along world X.

```json
{
  "Type": "t.Float",
  "Unmodified": "128.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Water",
  "Range": "{ minimum = 1, maximum = 4096 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Methods

## Signals

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
