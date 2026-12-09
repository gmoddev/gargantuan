# Physics and Mechanical Systems

Build an editable GASP project with the matching Engine executable:

```sh
python samples/PhysicsMechanicalSystems/BuildProject.py --engine /path/to/gargantuan --project /new/path/PhysicsLab
```

Open the project in Studio and press Play, or use the normal supported Offline
Player packaging workflow. The saved scripts author native bodies, attachments,
constraints, cloth and fluid response when Play begins. The builder saves and
reopens the project through production EditorHost; no private scene format is used.

The western station has a powered hinge, driven slider, distance spring and
position servo. The northern course has a four-wheel vehicle, curb, ramp and
dynamic obstacle. A segmented cable supports a hanging load with twelve rigid
links and thirteen ball sockets. The eastern flag uses native cloth with two rigid pins and a
single global gust policy. The southern pool contains a native floating platform
and displacement boxes. Its translucent marker shows a flat physical test surface.

Use **Up/Down** for throttle/reverse and **Left/Right** for steering. Releasing throttle
commands torque-limited wheel braking. The sample disables the shipped character
controller and orbit camera, then uses the native free camera with WASD to
inspect the stations. `Vehicle`, `Control` and `Input` are ordinary replaceable
Luau policies; the engine has no mandatory vehicle gameplay class. In multiplayer
the server accepts finite bounded control from one nearby player, expires the
lease after 0.4 seconds without input, and continues to own physical state.
This sample's networked driving still requires its own real multi-client
qualification; simulated configuration replication does not prove that workload.

All motion intended to demonstrate physics comes from native solving. The scripts
do not repeatedly assign mechanism transforms. The input lease is an example game
policy, not a universal possession system. Adapt the camera/input policy for a finished game.

See the current architecture documents for supported operating envelopes. Tires
use ball colliders; this is not a claim of production tire or drivetrain quality.
Cloth has one-way rigid coupling, no tearing or self-collision. Box buoyancy uses
eight volume cells, at most 128 opted-in boxes and 1,024 samples per fixed step.
The articulated cable is a rigid-link approximation, with no self tangling or
rope-material stretch/bend behavior. No ocean renderer or dedicated one-dimensional rope is supplied. Terrain and BlockGrid
physics keep their existing owners and acceptance limits.
