# Grid Workshop

Create a fresh Engine project with the matching built EditorHost. Use an
isolated directory and the executable from this branch.

```sh
python -B samples/GridWorkshop/BuildProject.py --engine /path/to/gargantuan --project /path/to/Workshop
```

Open that project and press Play. Start facing the stone wall. Aim with the
character's facing direction, then press and release the keys. Allow 120 ms
between actions.

| Key | Effect |
| --- | --- |
| E | Mine one step. Two hits break Stone. One breaks Brick. |
| B | Place Brick on the targeted face if the adjacent cell is clear. |
| R | Replace the target with Brick. |

The small brass-framed PixelGrid at the right shows the last successful
action. Two E presses fill it halfway and then fully. Press B to put a brick
back in the opening. A pending swing, an old target and an out-of-reach block
can all be refused. A miss leaves the previous reading visible.

[Workshop](Workshop.luau) supplies the server-owned avatar, reach, permission,
bounds and hardness table. A server-owned `CanUsePickaxe` Player Attribute of
false disables the tool. The client submits an action and sequence and confirms
one server ticket. The server repeats the world query before mutation. The
[tool](Mining.luau) uses the same decision for offline input. It accepts no hit
coordinates, material, damage or player identity from a client. The demo uses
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
build to reopen the same save in a second EditorHost process. The
[competition fixture](../../tests/blockgrid/gameplay/MiningCompetition.luau)
uses controlled server poses and a clock to deterministically interleave swings.
