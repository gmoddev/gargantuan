# Ember Basin

A first-person survival and construction sample for the native Gargantuan runtime on Windows. The map, buildings, materials, pixel lettering and gameplay are generated locally. The seed is 491731. This is a separate opt-in test executable with no account, telemetry, network service or downloaded assets.

The playable area is 2,000 by 2,000 metres at one metre per world unit. A fixed world recipe splits it into 1,024 sectors of up to 64 by 64 metres. The generator places 4,080 pines and deciduous trees on the ridges, 40 around the center and a harvest tree beside the kiln. Eight destructible cottages have doorways, windows, pitched roofs, furniture and two exterior wall colors. The walkable, branching galleries run below the western hill. Seven moving or fixed lights supplement the changing sun.

The middle four sectors use a continuous Terrain field, including a one-metre apron at their perimeter. Beyond the valley, two-metre BlockGrid terraces provide editable ground. Trees and buildings use metre cells, the kiln and orange tree use half-metre cells, and the 12 by 8 relay is an XY PixelGrid over its own half-metre BlockGrid. A streaming window retains up to 25 sectors with a four-metre boundary margin. At most one sector enters and one leaves per step. The center has priority. Town and Terrain stay mounted. The visual policy uses a 48 m detailed distance, 57 / 75 m LOD thresholds, a 192 m maximum and fog between 78 and 127 m.

[Measured results and limits](Validation.md) cover the two physical GPUs, paced and uncapped trials, save and reload, and four simulated clients.

## Play

Unpack the worker-built kit into a folder named `Kit13`. Start PowerShell in its writable parent directory and set `$Kit = (Resolve-Path .\Kit13).Path`. Only the play commands create a window.

```powershell
& "$Kit\ember_basin.exe" --play
& "$Kit\ember_basin.exe" --continue
```

Use one command per session. Append `auto` to enable the offline grid calibration controller. It starts fresh each time. Fixed settings are the default.

You wake beside the copper kiln in Copper Crossing. Aim at three different gold or copper cells and mine them. The crossed picks on the PixelGrid relay show your progress. Spend three ore and three timber near the kiln to light the beacon. Its glow marks home after dark. Each lighting restores heat and grants two charges. Nightfall and underground travel cost heat. Recover near the lit kiln, or return to daylight.

| Action | Control |
| --- | --- |
| Walk, sprint and jump | WASD, Shift, Space |
| Aim | Mouse |
| Harvest, excavate or remove | Left click |
| Build on the target face | Right click |
| Blast the targeted layer | B |
| Light the kiln | F |
| Return to camp, lose half your stock with a minimum of 3 | R |
| Save to EmberBasin.sav in the current directory | F5 |
| Quit without automatic saving | Escape |

Walk west along the lane to X −34, Z 8. Turn north toward decreasing Z to descend the old workings. At the fork, go left toward the blue crystal vault or right toward the gold seam. Above ground, look for the striped relay tower and the two rows of cottages. Doors open to the lane. The orange tree beside the kiln is a quick felling target. Outside the valley, jump to climb the two-metre terraces.

The tool ray reaches seven metres. A charge cuts one grid or the Terrain field per press. Construction on Terrain uses a separate one-metre grid. Within a grid, building follows its own cell size. A placement that overlaps solid content, the player or an unloaded sector is refused. The relay can be damaged and the progress row can be repainted by gameplay. Trees and roof sections have no structural simulation. Interior cells, furniture and roofs are destructible.

Wait for the save confirmation before exiting. F5 waits for an outstanding Terrain edit. A new game refuses to overwrite an existing save. The version 2 format preserves the seed, inventory, pose, vertical speed, heat, time, up to 32,768 changed grid cells and up to 32,768 changed Terrain samples. Move the file aside for a fresh run. Saves store bounded changes and player state over the original recipe. Keep them with the matching version of this sample. A leftover `.next` is an incomplete write and needs review before saving again.

## Build and package on the remote worker

Use the repository Windows MSVC Release prerequisites, shared SDL3, shader compiler, submodules and native generation tools. From the worker checkout set `$Build` to an isolated build directory and `$Bundle` to an unused zip file in a separate artifact directory.

```powershell
cmake -S . -B $Build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE=ON -DBUILD_TESTING=ON -DGARGANTUAN_GRID_HARDWARE_PROFILE=ON -DGARGANTUAN_WITH_LOCAL_SQLITE=OFF -DGARGANTUAN_TRACY=OFF
cmake --build $Build --target ember_basin --parallel 4
python -B samples/EmberBasin/Pack.py $Build $Bundle
```

This uses the same opt-in Vulkan timing build as [GridHardware](../../tests/blockgrid/hardware/Profile.cmake). The generated copy of the pinned SDL backend instruments command buffers. It has no effect on a normal engine build. Do not deploy a qualification kit.

## Reproduce

Extract into a fresh `$Kit` directory. Set `$Device` to `Nvidia` for GTX 1650 SUPER or `Amd` for RX 7900 XT. Use a different empty output path for every invocation, including interrupted trials. Start with quiet hardware and the probe. Never run competing benchmarks. The runner refuses a different adapter or a modified kit. It samples thermal, host and video memory guards and hides child processes.

```powershell
python -B "$Kit\Run.py" $Device probe 640 "$Results\Probe"
python -B "$Kit\Run.py" $Device verify 1920 "$Results\Functional"
python -B "$Kit\Run.py" $Device peers 1920 "$Results\Players"
python -B "$Kit\Run.py" $Device coop 1920 "$Results\Joint"
python -B "$Kit\Run.py" $Device capture 1920 "$Results\Views"
python -B "$Kit\Run.py" $Device benchmark 1920 "$Results\Fixed"
python -B "$Kit\Run.py" $Device benchmark 1920 "$Results\Auto" --auto
python -B "$Kit\Run.py" $Device benchmark 1920 "$Results\Free" --uncapped
python -B "$Kit\Run.py" $Device benchmark 1920 "$Results\FreeAuto" --uncapped --auto
python -B samples/EmberBasin/Report.py "$Results\Stats.json" "$Results\Fixed" "$Results\Auto" "$Results\Free" "$Results\FreeAuto" "$Results\Players" "$Results\Joint"
```

Run one at a time and inspect each result before increasing the benchmark width to 2560 or 3840. Height is always 9/16 of width. For RX only, `--attended` permits ordinary input and `--background` additionally permits ambient utilization with explicit permission. Separate these results from idle runs. A game, competing application on the GPU, unsuitable temperatures, memory pressure, or a timeout stops the test. Stopped tests preserve partial records. Neither the script nor CTest schedules any further runs.

For the [native precision profile](../../devdocs/CurrentArchitecture/WorldCoordinates.md), append `--reference 0`, `--reference 10000000` or `--reference -10000000` to a probe, capture or benchmark. Omitting the option keeps the original compact profile. The reference applies the same signed metre offset to all three axes. The runner records it in `Result.json` and checks the executable's acknowledgment. Compare the compact route, zero reference and both signs at the same resolution and timing policy. This covers the original 2 km map in each location. The reference does not move during a run. Network, interactive and ordinary save verification modes keep their existing contracts.

These native modes defer Luau startup. The sample supplies its own game rules, input and camera. Automatic mode is opt-in. The kit omits the optional telemetry library.

## What is measured

- `--verify` exercises edits, collision, cottage and cave traversal, cold respawn, opposite world corners, streamed ownership, writing twice, and a fresh reload in an unused directory. It uses a headless renderer.
- `--peers` runs one authority and four native GameSession clients in the same process. The seeded simulated transport advances 16,667 microseconds per exchange with 4 ms base latency. All four clients send reliable actions in each of 16 waves. The server owns scripted poses and a shared inventory. Initial delivery, edit convergence, a tree, a terrain crater and a replacement client exercise the replication paths. This is a scripted session test. Interactive play is single player.
- The simulated server retains the central district. The four central forest sectors share one shell in this mode to fit the eight-grid cap. The three interaction grids have complete coverage. Other geometry follows the trusted interest window. The test compares actual definitions and orientations after palette remapping and checks the crater samples and collider on all clients. `Receipts.csv` records 264 active observations. `Rejoin.csv` times the additional mining action during re-entry on all four clients. Replacement readiness is an independent check.
- `coop` renders the first client's actual publications offscreen while the server and all four clients step together. Its 60 Hz simulated session includes client CPU and transfer processing. It has no replay HUD. Initial connection and warmup are excluded from `PeerFrames.csv`. The 19th round includes the rejoin. Both multiplayer modes use simulated transport. There is no socket or LAN traffic.
- `--capture` performs independent viewport readback at selected keyframes. Images are direct RGB bytes in a lossless PNG wrapper. Readbacks use full publications and are excluded from timing.
- `--benchmark` runs 192 warm frames then 2,400 input steps. Each simulation step advances by 1/120 second. By default a private timer paces the workload to at most 120 steps per wall second without catching up. With `--uncapped` the host omits this wait. GPU completion, sensors and real elapsed time for the controller stay active. All throughput is offscreen. A spectator camera can see the server's scripted tool poses from an independent angle. The same play code applies tool rays. Warm-up, camera poses and edits are fixed across cards.
- Service time includes automatic admission, streaming, inputs, Engine step, HUD, draw and GPU completion. CPU is elapsed time less the measured completion wait. It includes scheduling pauses. GPU timestamps describe the render command, with the separate mesh copy command measured independently. These intervals can overlap. Upload counters include the HUD. Mesh transfer bytes and HUD bytes are also recorded separately.
- Completion intervals include pacing and logging overhead. The 1% low is 1,000 divided by the mean of the slowest one percent of intervals in milliseconds, rounded up to a whole number of frames. Misses use strict 1,000 / Hz deadlines. Percentiles use nearest rank. `Completion.Fps` uses the elapsed completion intervals. `Service.Fps` is the reciprocal mean service cost. The separate capture and multiplayer paths add no work to the solo benchmark. No display, window compositor or input latency is measured.
- Sector bytes are the encoded logical size of incoming procedural grid fields. Session payloads are measured independently on the simulated transport.
- `Ring` records whether `World::Stream` completed work around its retained anchor. To avoid churn on small reversals, the anchor follows the camera across a sector boundary only after a four-metre margin. A complete ring can therefore miss an outer sector around the current camera. `Center` checks the camera's actual sector. A pending outer ring does not prove a visible hole. Check center residency, missing attachments, active draws, geometry, captures and peer availability together.
