# Rendering Foundation 6 demonstrations

This is a candidate workflow, not a released package. Run
`assets/examples/rendering-foundation6.luau` with the candidate development
runtime to create an ordinary authored primitive scene. The native
`gargantuan_rendering_foundation6_gpu_tests` workload supplies repeatable PBR,
emissive, interior, masked foliage and camera-motion fixtures. Real imported
vegetation, architecture, Terrain, animation and cloth are demonstrated by an
isolated copy of Landscape01; its source/distribution remain untouched.

Copy `GraphicsSettings.luau` into an Application entry/menu ModuleScript and
require it from that Application. Call `ApplyPreset("Low")` or
`ApplyCustom({BloomQuality = "High", AmbientOcclusionQuality = "Off"})`, inspect
the returned structured result, and call `Save()` after acceptance. `Load()`
restores local preferences on application startup. The existing application
preference revision contract detects conflicts. No world-save Lighting, account,
network service or central configuration is required. Gameplay Scripts and
headless hosts correctly return `Unavailable` for application-only settings.

For native reproducible captures, use a fresh output directory:

```text
gargantuan_rendering_foundation6_gpu_tests Evidence/OutdoorOff 1280 720 120 off outdoor
gargantuan_rendering_foundation6_gpu_tests Evidence/OutdoorHigh 1280 720 120 combined outdoor
gargantuan_rendering_foundation6_gpu_tests Evidence/InteriorAO 1280 720 120 ao interior
gargantuan_rendering_foundation6_gpu_tests Evidence/FoliageLow 1280 720 120 low foliage
```

Modes include off, bloom, grading, exposure, atmosphere, atmosphere-update, height-fog, ao,
contacts, combined, low, medium, ultra, fxaa and combined-fxaa. The FXAA modes
measure Runtime AA; auxiliary EditorViewport PPMs retain AA Off. Retain identical dimensions, cameras
and geometry for comparisons. PPM captures are actual Engine pixels. Motion
frames are emitted by combined mode. Raw clocks are CPU/whole-frame completion
boundaries, not isolated GPU execution times. See the
[architecture and scope](../../devdocs/CurrentArchitecture/RenderingFoundation6.md).
