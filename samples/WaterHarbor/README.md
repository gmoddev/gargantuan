# Water Harbor

A small sailboat floats under native buoyancy. The white band on the orange
marker follows the height returned by `Workspace:GetWaterHeight`. The sea
combines two crossing wave trains, directional spread and a uniform current.
The sailboat is passive. The sails and rigging move with the hull. There is
no steering or scripted hull positioning after launch.

For the quickest experiment, run [water-harbor.luau](../../assets/examples/water-harbor.luau)
once in an empty offline world. The script sets camera, lighting, gravity,
water and the boat. Change `WaveAmplitude`, `ChopAmplitude` and `WaveSpread`
to explore different seas. Set both amplitudes and `CurrentX` to zero for
still water. Set `RippleStrength` to zero to remove the small shading ripples.

## Live controls

Use the **Water** panel in the upper right. Teal marks the selected target
and any active options. The shortcuts also work while the panel is hidden.

| Button | Key | Effect |
| --- | --- | --- |
| Calm | Top-row **1** | Flatten the surface. The current continues. |
| Harbor | **2** | Return to the harbor swell and crossing chop. |
| Swell | **3** | Raise the main swell to 2.75 and chop to 0.44 world units. |
| Gauges | **P** | Show four yellow gauges just outside the hull. Their centers track one ordered batch of public surface samples. |
| Low view | **V** | Switch between the following camera and a low bow view. |
| Ripples | Click | Toggle fine surface shading. The override survives preset changes. Sampled height, normal, velocity and buoyancy stay the same. |
| Hide | Click | Collapse the panel. Click **Water / preset** to reopen it. |

Water height is the sampled world Y at the center of the hull's upper face.
Freeboard is the vertical gap from the water to that point, in world units.
A negative value puts the point underwater. Bow and corner clearances can
differ as the boat tilts. The panel refreshes about ten times per simulation
second and displays the query status if the surface is unavailable.

Presets ease over eight simulation seconds. They change amplitudes and
lighting ripples while retaining the wave directions, periods and current.
The progress bar and countdown track the blend. Selecting another target
starts from the current values. Selecting the same target keeps the current
timer. The reported instantaneous surface rate assumes fixed authored
parameters. It excludes the change in amplitude made by the script.

A compliant native distance joint connects the hull center to an invisible
submerged mooring. It allows pitch and roll while the current pushes the
boat around. The sea density of 1.35 and drag of 2.5 were tested with
this hull, gravity and welded load. They are example settings. Set
`Moored` to false for free drift. Left unmoored, the boat can eventually
leave the finite bay and lose support.

## Editable project and standalone player

On a Windows build worker with a complete Release build, run these commands
from the repository root. Substitute the actual build directory and choose
new output directories.

```powershell
python.exe -B samples/WaterHarbor/BuildProject.py --engine build/gargantuan.exe --project output/WaterHarbor
build/gargantuan-packager.exe build --project output/WaterHarbor --output output/HarborPlayer --configuration Release
build/gargantuan-packager.exe validate output/HarborPlayer
output/HarborPlayer/GargantuanPlayer.exe --headless --startup-smoke
```

Open the project in a compatible editor to change the Harbor server script.
Rebuild the package after editing. To see the scene in a standalone window,
launch `GargantuanPlayer.exe` from the intact player directory without flags.
Close the window to quit. It starts in the following view. The
optional recording in the [test harness](../../tests/WaterSurfaceGpuTests.cpp)
uses an orbit for `--sequence` and the script's two views for `--controls`.

## What to check

- Only the hull has buoyancy enabled. Its eight native columns support the
  boat. The four optional Luau gauges only visualize the batch API.
- Switch `Hull.UseBuoyancyColumns` to false to compare the original layout.
  The density, mass, gravity and water surface remain unchanged.
- The field is a 640 × 640 patch. It has no terrain mask, streaming or
  infinite continuation beyond the harbor.

See the [API](../../devdocs/CurrentArchitecture/WaterSurface.md),
[measured cases](../../devdocs/Validation/WaterSurface20261217.md)
and [panel, fleet and capture tests](../../devdocs/Validation/WaterHarborReview20261217.md).
