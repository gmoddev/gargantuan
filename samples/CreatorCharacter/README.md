# Clockwork Wisp creator fixture

`ClockworkWisp.gltf` is a compact, self-contained raw glTF import source for a visible nonhumanoid Character: a turquoise faceted body, coral fins, gold eyes, and an antenna. Its three-joint skinned Mesh has no external texture or buffer files. Importing the source should produce one Mesh, its three material records, and three Animation records. The importer assigns the project-specific `asset://` references; copy those from Studio's asset catalog instead of hardcoding IDs.

| Clip | Duration | Authored visual motion |
| --- | ---: | --- |
| `WispIdle` | 1 s | Gentle crown and antenna sway; loop. |
| `WispMove` | 1 s | Crown bob and fin movement; loop. |
| `WispAction` | 0.5 s | Crown lean and antenna stretch; one shot. |

All clips use the same canonical skeleton. Useful socket paths are `WispRoot`, `WispRoot/WispCrown`, and `WispRoot/WispCrown/WispAntenna`. `ClockworkCharm.obj` is a separate tiny rigid octahedral Mesh source. In the Engine creator feature branch, an `AttachmentMesh` under the Wisp's root `MeshPart` can use the Charm Mesh reference and `JointPath = "WispRoot/WispCrown/WispAntenna"`; it is visual only and does not create a second physics body. The base public `Attachment` can use the same path for semantic audio, prompts, or other consumers.

To make this the playable actor, follow [the Character template setup](../../docs/examples/README.md#play-as-an-authored-skinned-character): author a saved `KinematicCharacter` template in `ReplicatedStorage`, give it a root `MeshPart` using the imported Wisp Mesh, put `Animator` directly under that part, and set the template's typed `RootPart` reference to the part. Use the three imported clip references for the client animation policy's `IdleReference`, `MoveReference`, and `ActionReference` attributes. The server/client action scripts use the same `WispAction` reference and their own explicit `CreatorLunge` motion request. `WispAction` has no root translation keys, so visual playback does not add a second displacement on top of the native Character action path.

These are source assets only. Import, authored Instances, script Source, saved `Players` switches, and Play/Stop acceptance go through Studio's ordinary asset and source tools. No serialized project state is included here.

## Generation provenance and license

`ClockworkWisp.gltf` and `ClockworkCharm.obj` are locally authored Gargantuan
Character acceptance fixtures distributed under the project's existing
[Mozilla Public License 2.0](../../LICENSE.md).

Both were introduced by original development commit
`832568d373ed0f39b1f21f840b9df08b8b201c7a` and integrated by
`7d7d6ce7ad5cea88f90be93de4f0af2480d2ca73` on November 15, 2026. The recovered
original Wisp generator uses only Python's `base64`, `json`, `math`, and `struct`
modules with explicit geometry, joint weights, inverse-bind matrices, material
colors, and animation keys. It reads no external asset, file, or network input.
Its output reproduces the committed glTF exactly after the original recorded
CRLF-to-LF normalization. The glTF identifies its generator as
`Gargantuan ClockworkWisp creator acceptance fixture`; all 25 buffers are embedded.
The original Charm patch directly authors its six vertices and eight triangular
faces and reproduces the committed OBJ exactly.

The canonical Git blobs are `0118c2199337fd5a3fbb3cd9763a317f6bde6949` for Wisp
and `658f0ddfa4162ce087735354899cfd08d49dac5f` for Charm. Checkout line endings may
differ without changing these source identities. This provenance and license
statement covers these two project fixtures; other dependencies and assets keep
their own notices and terms. No asset bytes or existing license terms are changed.
