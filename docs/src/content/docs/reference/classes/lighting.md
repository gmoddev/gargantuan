---
title: Lighting
description: Public creator reference for Lighting.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Owns the authored global environment and lighting semantics for one DataModel.

Kind `Service`. Abstract `False`. Service policy `Default`.

Access through `game:GetService("Lighting")` subject to the service policy and runtime context.

Inherited members from [Instance](./instance.md).

## Properties

### Lighting.Ambient

Per-channel ambient contribution applied to lit world surfaces.

```json
{
  "Type": "t.Color3",
  "Unmodified": "gargantuan::Color3(0.2f, 0.2f, 0.2f)",
  "OverrideRead": "GetAmbient",
  "OverrideWrite": "SetAmbient",
  "Serializable": true,
  "Replicated": true,
  "Category": "Lighting",
  "EditorHint": "ColorComponents",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AmbientOcclusionBias

World-space self-occlusion bias.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.03f",
  "Range": "{ minimum = 0, maximum = 1 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Ambient occlusion"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AmbientOcclusionEnabled

Enables geometry-dependent screen-space indirect-light occlusion.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Ambient occlusion"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AmbientOcclusionRadius

Screen-space occlusion radius in world units.

```json
{
  "Type": "t.Float",
  "Unmodified": "2.0f",
  "Range": "{ minimum = 0.01, maximum = 32 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Ambient occlusion"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AmbientOcclusionStrength

Screen-space occlusion strength applied to indirect lighting.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 4 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Ambient occlusion"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AtmosphereAnisotropy

Forward scattering asymmetry of aerosols.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.8f",
  "Range": "{ minimum = 0, maximum = 0.95 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Atmosphere"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AtmosphereDensity

Atmospheric optical density multiplier.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 8 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Atmosphere"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AtmosphereEnabled

Enables atmospheric scattering and aerial perspective; an authored Sky keeps visible precedence.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Atmosphere"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AtmosphereMie

Aerosol scattering multiplier.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 8 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Atmosphere"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AtmosphereRayleigh

Molecular scattering multiplier.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 8 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Atmosphere"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AutoExposureAdaptation

Exponential adaptation rate per second; zero freezes initialized exposure.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 20 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AutoExposureEnabled

Enables GPU geometric-mean luminance metering and adaptation.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AutoExposureKey

Target middle-gray luminance for automatic exposure.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.18f",
  "Range": "{ minimum = 0.01, maximum = 1 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AutoExposureMaximum

Maximum automatic exposure multiplier, at least one and before manual compensation.

```json
{
  "Type": "t.Float",
  "Unmodified": "16.0f",
  "Range": "{ minimum = 1, maximum = 256 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.AutoExposureMinimum

Minimum automatic exposure multiplier, at most one and before manual compensation.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0625f",
  "Range": "{ minimum = 0.00390625, maximum = 1 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.BloomEnabled

Enables the optional HDR bloom pyramid.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Bloom"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.BloomIntensity

Linear HDR bloom contribution before exposure and tone mapping.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.1f",
  "Range": "{ minimum = 0, maximum = 8 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Bloom"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.BloomSpread

Weight of wider pyramid levels; local quality determines level count.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.7f",
  "Range": "{ minimum = 0, maximum = 1 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Bloom"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.BloomThreshold

Scene-linear highlight threshold, with a soft knee.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 64 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Bloom"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.Brightness

Bounded multiplier for direct sun irradiance; it does not scale Ambient or Sky pixels.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "OverrideRead": "GetBrightness",
  "OverrideWrite": "SetBrightness",
  "Serializable": true,
  "Replicated": true,
  "Category": "Lighting",
  "Range": "{ minimum = 0, maximum = 8 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ClockTime

Authored cyclic time in hours within the strict range 0 <= ClockTime < 24.

```json
{
  "Type": "t.Float",
  "Unmodified": "12.0f",
  "OverrideRead": "GetClockTime",
  "OverrideWrite": "SetClockTime",
  "Serializable": true,
  "Replicated": true,
  "Category": "Time",
  "Range": "{ minimum = 0, maximum = 24 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ColorBalance

Linear RGB gains before tone mapping; Vector3(1, 1, 1) preserves the image.

```json
{
  "Type": "t.Vector3",
  "Unmodified": "glm::vec3(1.0f)",
  "Range": "{ minimum = 0, maximum = 2 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Color grading"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ColorContrast

Display-linear contrast around middle gray; one preserves the image.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 2 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Color grading"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ColorSaturation

Display-linear saturation after tone mapping; one preserves the image.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 2 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Color grading"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ContactShadowDistance

Maximum contact-shadow ray length in world units.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.5f",
  "Range": "{ minimum = 0.01, maximum = 16 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Shadows"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ContactShadowStrength

Directional sunlight attenuation for detected screen-space contacts.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "Range": "{ minimum = 0, maximum = 1 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Shadows"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ContactShadowsEnabled

Enables bounded screen-space contact shadows for directional sunlight.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Shadows"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.EnvironmentColor

Visual fallback background color used when no coherent Sky is available.

```json
{
  "Type": "t.Color3",
  "Unmodified": "gargantuan::Color3(0.08f, 0.12f, 0.2f)",
  "OverrideRead": "GetEnvironmentColor",
  "OverrideWrite": "SetEnvironmentColor",
  "Serializable": true,
  "Replicated": true,
  "Category": "Environment",
  "EditorHint": "ColorComponents",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.EnvironmentRotation

Yaw in degrees around world +Y for the visible Sky and its image-based lighting.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "OverrideRead": "GetEnvironmentRotation",
  "OverrideWrite": "SetEnvironmentRotation",
  "Serializable": true,
  "Replicated": true,
  "Category": "Environment",
  "Range": "{ minimum = -180, maximum = 180 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ExposureCompensation

Photographic exposure compensation in stops; the renderer applies 2 raised to this value.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "OverrideRead": "GetExposureCompensation",
  "OverrideWrite": "SetExposureCompensation",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure",
  "Range": "{ minimum = -8, maximum = 8 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.FogColor

Color approached by world geometry at FogEnd.

```json
{
  "Type": "t.Color3",
  "Unmodified": "gargantuan::Color3(0.5f, 0.6f, 0.7f)",
  "OverrideRead": "GetFogColor",
  "OverrideWrite": "SetFogColor",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog",
  "EditorHint": "ColorComponents",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.FogEnabled

Whether simple camera-distance linear fog affects world geometry.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "OverrideRead": "GetFogEnabled",
  "OverrideWrite": "SetFogEnabled",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.FogEnd

Camera distance at or above which world geometry is fully FogColor.

```json
{
  "Type": "t.Float",
  "Unmodified": "1000.0f",
  "OverrideRead": "GetFogEnd",
  "OverrideWrite": "SetFogEnd",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog",
  "Range": "{ minimum = 0, maximum = 100000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.FogHorizonAngle

Angular width in degrees above the horizon over which sky fog smoothly fades out. The lower hemisphere fully approaches FogColor.

```json
{
  "Type": "t.Float",
  "Unmodified": "12.0f",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog",
  "Range": "{ minimum = 1, maximum = 45 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.FogSkyEnabled

Blends the background at and below the horizon into FogColor when fog is enabled. Does not change terrain availability or collision.

```json
{
  "Type": "t.Bool",
  "Unmodified": "false",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.FogStart

Camera distance at or below which no fog is applied.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "OverrideRead": "GetFogStart",
  "OverrideWrite": "SetFogStart",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog",
  "Range": "{ minimum = 0, maximum = 100000 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.HeightFogBase

Reference world height for analytic height fog.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Range": "{ minimum = -100000, maximum = 100000 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.HeightFogDensity

Analytic height fog density per world unit; zero disables height fog.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.0f",
  "Range": "{ minimum = 0, maximum = 1 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.HeightFogFalloff

Exponential density falloff per world unit above the base height.

```json
{
  "Type": "t.Float",
  "Unmodified": "0.1f",
  "Range": "{ minimum = 0, maximum = 10 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Fog"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.IblIntensity

Linear multiplier for diffuse and specular image-based lighting.

```json
{
  "Type": "t.Float",
  "Unmodified": "1.0f",
  "OverrideRead": "GetIblIntensity",
  "OverrideWrite": "SetIblIntensity",
  "Serializable": true,
  "Replicated": true,
  "Category": "Environment",
  "Range": "{ minimum = 0, maximum = 8 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ShadowCascadeCount

Camera-relative directional cascade count; zero retains the existing fixed shadow volume.

```json
{
  "Type": "t.Integer",
  "Unmodified": "0",
  "Range": "{ minimum = 0, maximum = 4 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Shadows"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ShadowDistance

Maximum camera-relative directional shadow coverage in world units.

```json
{
  "Type": "t.Float",
  "Unmodified": "250.0f",
  "Range": "{ minimum = 1, maximum = 4096 }",
  "Serializable": true,
  "Replicated": true,
  "Category": "Shadows"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.SunColor

Art-directable color of the global directional sun.

```json
{
  "Type": "t.Color3",
  "Unmodified": "gargantuan::Color3(1.0f, 1.0f, 1.0f)",
  "OverrideRead": "GetSunColor",
  "OverrideWrite": "SetSunColor",
  "Serializable": true,
  "Replicated": true,
  "Category": "Lighting",
  "EditorHint": "ColorComponents",
  "Range": "{ minimum = 0, maximum = 1 }"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

### Lighting.ToneMapping

Tone-mapping operator applied to exposed world color before GUI composition.

```json
{
  "Type": "t.EnumItem(\"ToneMappingMode\")",
  "Unmodified": "Enums::ToneMappingMode::Filmic",
  "OverrideRead": "GetToneMapping",
  "OverrideWrite": "SetToneMapping",
  "Serializable": true,
  "Replicated": true,
  "Category": "Exposure"
}
```

Metadata reproduces declaration expressions. Missing defaults, validation, permissions, yielding or lifecycle details require behavioral documentation. Omitted flags imply no documented guarantee.

## Methods

## Signals

## Behavioral guides

Use the [creator API guides](../../api/index.mdx) for lifecycle, authority and subsystem limits.
