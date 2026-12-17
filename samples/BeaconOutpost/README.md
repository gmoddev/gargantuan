# Beacon Outpost — Field Terminal

Find three amber cells, use E at the mint field station to rest and inspect
your supplies, then repair the north gate. Use WASD to move and E to interact.
T or **Terminal** opens or closes the console anywhere. Choose Pack, Objective
or Settings. Select a row on the left and use the action under the illustration.
Confirming consumes the single tonic, even at full health. B and P open the
original backpack and settings while the terminal is closed. Inventory, motion
preferences and mission state survive **Rebuild interface**.

## Try an edit

Open this saved project in Studio. Expand StarterGui, FieldTerminal and Shell.
Select Console and toggle GUI preview in Properties. Click a control or use
Explorer to select a covered layer. Move from the top left and resize from the
bottom right. Dragging the body selects. Use Shift for eight-pixel steps.
Turn on Multi and pick Gear, Mission and Options. Match size and Space X
use the measured template bounds. Try the same with the three buttons
inside Console and Space Y. Try Portrait, Landscape and 480². Change a caption in Properties, apply and
save, then stop and restart Play. For example, change Heading.Text. The script
owns the dynamic equipment captions during Play. Keep the object names used by
the script. Confirm.Visible is intentionally false until a tonic is selected.

The 338 × 340 panel fits all four preview presets. Use at least 480 × 480
for the full world journey. Narrower and shorter previews exercise the terminal.
This is a local, single-player sample with the paired private Windows runtime.

## How it works

StarterGui provisions FieldTerminal into the local player's PlayerGui. Outpost
hides that template and clones its authored Shell under a scope-owned ScreenGui.
The scoped display and its input handlers retire together. Gameplay state lives
one level higher. Toggling the interface or rebuilding the HUD never changes
the saved layout. The original pixel art uses project asset IDs. Vital.png supplies the tonic
illustration. The starter's Tonic.png is also in the catalog. Switch Artwork
in Properties to change the tonic in both the preview and Play. Outpost
reads the image before installing the state-driven bindings. Use the first
and second row colors to style selected and inactive states. In Output,
[Terminal:Display] identifies each mount. [Terminal:Selection] identifies
which display handled a tab or row after replacement.

In Studio, open the Outpost Script to change the behavior. Save the project
after the editor applies the draft. Packaging reads the saved Script. The
Game/Outpost.server.luau file is a readable mirror and must be refreshed
separately when sharing source edits. The project catalog and artifacts
belong with the project.

Reactive event handlers must return without yielding. In MountTerminal the
button sets Feedback and a deadline. The existing RunService.PreSimulation
handler advances Elapsed and clears Feedback after 1.5 seconds. Keep the
clock and callbacks in the owning lifetime. Pure computations only read state.
Use the pack, confirm a tonic, or rebuild the HUD to see the pattern in Play.
