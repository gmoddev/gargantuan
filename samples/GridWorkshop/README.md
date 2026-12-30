# Grid Workshop

Create a fresh Engine project with the matching built EditorHost. Use an
isolated directory and the executable from this branch.

```sh
python -B samples/GridWorkshop/BuildProject.py --engine /path/to/gargantuan --project /path/to/Workshop
```

Open that project and press Play. Start facing the stone wall. The view looks
over the character's shoulder. Turn the **character** to aim. The gold brackets
mark the target, and the label below shows its material, wear, hardness and
local cell. Press and release each key. Allow 120 ms between actions.

| Key | Effect |
| --- | --- |
| E | Mine one step. Two hits break Stone. One breaks Brick. |
| B | Place Brick on the targeted face if the adjacent cell is clear. |
| R | Replace the target with Brick. |

Try **E, E, B** at spawn. The first hit changes the stone reading from 0/2
to 1/2. The second exposes the layer behind it. B places a brick in the
opening. The brass-framed PixelGrid at the right shows the last successful
action from any player. Each hit fills half the meter, and placing a brick
empties it. A miss leaves the previous reading visible. The wall, sight and
meter may update on different frames during streaming.

[Workshop](Workshop.luau) supplies the server-owned avatar, reach, permission,
bounds and hardness table. A server-owned `CanUsePickaxe` Player Attribute of
false disables the tool. The client submits an action and sequence and confirms
one server ticket. The server repeats the world query before mutation. The
[tool](Mining.luau) uses the same decision for offline input. It accepts no hit
coordinates, material, damage or player identity from a client. The [local
sight](Controls.luau) reads replicated hints and predicts from the visible
scene. It cannot authorize a hit. The demo uses
a stationary quarry and the default world. A game with other worlds, item
ownership or moving mining platforms must supply the corresponding policy.

Wear is a public persistent cell channel. The engine saves the underlying grid
in authored projects. Runtime changes belong to the Play world. When a host
supplies document persistence, [WorkshopSave](WorkshopSave.luau) saves one
versioned 440-cell snapshot with a conditional write. It supports this sample's
unrotated Stone, Brick and air. Stop and reload after a storage conflict or
unknown result. There is no transaction across a runtime change and disk.
A confirmed save preserves in-progress damage across sessions. A disabled
provider gives a session-only game. The meter is transient.

The [Play test](../../tests/blockgrid/GridWorkshopPlay.py) builds an isolated
project, drives seven ordinary key events, checks actual cells and the meter,
and verifies Stop restores the document. Use `--durable` with the SQLite-enabled
build to reopen the same save in a second EditorHost process. With a Vulkan
device and display, `--viewport` also measures the rendered pixels under
the sight before mining, after the first chip and after placement. The
[competition fixture](../../tests/blockgrid/gameplay/MiningCompetition.luau)
uses controlled server poses and a clock to deterministically interleave swings.

The [session test](../../tests/blockgrid/GridWorkshopSessionTests.cpp) runs
the generated project with a real server and client runtimes on the in-process
simulated transport. It holds the second client's incoming stream during a
chip, races two E inputs from the default spawn against the same damaged cell,
revokes then restores permission, builds and replaces, and joins with a fresh
identity. It checks the public bytes and coverage of both grids at each
settled step. Run it after building `gargantuan` and
`gargantuan_grid_workshop_session_tests` on the worker.

```sh
ctest --test-dir /path/to/build -R '^gargantuan_grid_workshop(_session|_durable|_vulkan)?$' --output-on-failure
```
