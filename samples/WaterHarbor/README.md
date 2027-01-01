# Water Harbor

A small sailboat floats under native buoyancy. The white band on the orange
marker follows the height returned by `Workspace:GetWaterHeight`. The sea
combines two crossing wave trains, directional spread and a uniform current.
The sails and rigging move with the hull. A short optional impulse lets you
test the wake. The script never sets the hull pose after launch.

For all three depth modes, use the [saved project](#editable-project-and-standalone-player)
or the player built from it. Choose **Terrain**, switch to **Above** and
press **Nudge**. Watch the foam trail spread, fade and drift with the current.
Compare the shallow bands and dry islands with **Fixed** at the same preset.

To try water without authoring terrain, run [water-harbor.luau](../../assets/examples/water-harbor.luau)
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
| Unbounded | Click | No lower limit. The fixed and terrain beds are ignored. |
| Fixed | Click | Use a floor at Y = −4. This limits the wet volume without adding a collider. |
| Terrain | Click | Use the saved 64 × 64 cove, fade waves over the last six units of depth and show shallow color and shoreline foam. |
| Wakes | Click | Toggle the short hull reflection, contact shading and moving foam trail. |
| Nudge | Click | Give the hull a sideways impulse. This has a two-second cooldown. |
| Above | Click | Toggle the overhead view. |
| Hide | Click | Collapse the panel. Click **Water / preset** to reopen it. |

Water height is the sampled world Y at the center of the hull's upper face.
Freeboard is the vertical gap from the water to that point, in world units.
A negative value puts the point underwater. Bow and corner clearances can
differ as the boat tilts. The panel refreshes about ten times per simulation
second and displays the query status if the surface is unavailable.

**Bed Y** is the bottom elevation beneath the center of the keel.
**Depth** is the water column there, including the current wave. **Keel gap**
is the smallest vertical clearance across six probes on the hull. A negative
gap indicates a probe below the floor. A dash means no measured value.
These point samples cannot certify clearance along the entire hull.

Fixed water has a different wave period. To avoid a sudden change in height
when entering or leaving **Fixed**, the panel eases the waves down over two
simulation seconds, changes beds at zero amplitude and restores the selected
sea over two seconds. Shallow tint, transmission and shoreline foam fade
to the same deep-water appearance at the switch. The highlighted button
is the target. The numbers always follow the active bed. To cancel,
select the original bed during the fade. Calm water and direct
Unbounded ↔ Terrain changes switch immediately.

The panel checks all keel points and the channel marker before accepting
a change, then checks again at a delayed handoff. An unavailable sample
restores the last usable mode before the next physics step and shows a
warning. An empty place has no continuous floor. Its Terrain button
demonstrates this fallback.

Presets ease over eight simulation seconds. They change amplitudes and
lighting ripples while retaining the wave directions, periods and current.
Try **Calm**, wait until the panel says **Steady**, then click **Harbor**.
Watch the reflected sky beside the boat as the first wave arrives. Repeat in
reverse. Small ripples keep their 20° heading even when both amplitudes reach
zero. Only their strength changes with the preset.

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
if ($LASTEXITCODE -ne 0) { throw 'Project creation failed' }
$Log = & .\build/gargantuan-packager.exe build --project output/WaterHarbor --output output/HarborPlayer --configuration Release
if ($LASTEXITCODE -ne 0) { throw 'Export failed' }
$Log
$Receipt = $Log | Where-Object { $_.StartsWith('{') } | ConvertFrom-Json
if ($Receipt.Ok -ne $true -or $Receipt.ReleaseMode -cne 'Standard' -or $Receipt.Target -cne 'OfflinePlayer' -or
    $Receipt.ManifestSha256 -cnotmatch '^[0-9a-f]{64}$') { throw 'Expected the Standard Release build receipt' }
& .\build/gargantuan-packager.exe validate output/HarborPlayer --expected-manifest-sha256 $Receipt.ManifestSha256
if ($LASTEXITCODE -ne 0) { throw 'Package validation failed' }
output/HarborPlayer/GargantuanPlayer.exe --headless --startup-smoke
```

Keep the original build receipt outside the game for future verification.
See [Standard Release](../../devdocs/Validation/StandardRelease.md) for sharing and notice requirements.

The builder saves the sloping bed and islands as native terrain, reopens
the project and tests one submerged floor and two dry high points.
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
- The open and fixed modes use a 640 × 640 patch. Terrain mode uses the
  center 64 × 64 where the saved foundation spans the nine-unit scan.
  The underlying terrain remains physical in every mode. Only Terrain
  uses it to determine water coverage, depth and buoyancy limits.

See the [API](../../devdocs/CurrentArchitecture/WaterSurface.md),
[measured cases](../../devdocs/Validation/WaterSurface20261217.md),
[panel and capture tests](../../devdocs/Validation/WaterHarborReview20261217.md)
and [depth validation](../../devdocs/Validation/WaterDepth20261217.md).
