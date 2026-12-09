# Population embodiment settlement

This composes AI1's authored settlement with a saved ordinary Character definition,
resident ground and replaceable ModuleScripts. Run `python RefreshScene.py` after
changing either shipped population policy module or `Server.luau`. The generated
Version 5 document contains document-local reference IDs for every node; RootPart
references the actual authored Part. The retained AI1 sample remains unchanged.

`PopulationAssets` is a saved Folder in ReplicatedStorage, outside Workspace.
It inherits the existing replicated-template service policy, so the definition does
not enter the runtime Character network catalog. It contains the shared
`ResidentCharacter` definition and the exact population policy
sources. Runtime Characters clone the definition, including independent mutable
Instance state. The saved template does not itself enter physical simulation.
Native template admission supports bounded resident Parts and a separately qualified
CPU-ready rig tier; this sample uses the minimal Part tier.

`CapsuleRadius` and `CapsuleHeight` are runtime policy fields; ordinary saved
Character documents do not persist them. Embodiment copies the validated current
template dimensions onto the detached clone before admission. A game that authors
nondefault dimensions must save its own configuration, then reapply it after
reopen; the qualification control uses ordinary `PopulationCapsuleRadius` and
`PopulationCapsuleHeight` attributes. This adds no native schema, save-format or
replication field. Custom-dimension networking is not established by that control.

The saved Script creates 1,000 generated people and the retained explicit authored
individual in four exclusive partitions and
four overlapping authored zones. Only 100 have scheduled periodic work, and 24 are
physical candidates. Their physical phases alternate every 120 ticks, with at most
four transition requests per Script tick. Preparation conflicts caused by newer
scheduled state are explicitly retried using the current record revision after
the native cooldown. A denial never deletes the person. The opaque `v1:resident`
state and durable identity survive repeated physical representations.

The game explicitly projects its illustrative, nonsecret `ResidentState` marker
onto the Character and captures it before retirement. Character attributes follow
normal structural publication. Real private state must stay in the native opaque
data or another server-owned store; projecting it onto a replicated Character is
an explicit game publication decision.

Movement is direct horizontal steering through `Character:Move`, with game Luau
gravity and accepted-motion progress. Abstract progression remains an explicit game
scheduling choice. No route, pathfinding or abstract traversability is implied.
The native lifecycle owns admission, final physical-pose capture, association and
retirement. Fidelity is independent of physical embodiment.

The API returns actual Instance identity only for a currently live Character.
Population handles remain opaque individual identities. Existing Studio can show
the authored Folders and Character definitions; virtual population selection and
inspection require the existing Studio owner's bounded consumer seam. This fixture
does not claim that its attributes are editable through current Studio Properties,
or that headless execution proves GPU upload or visible presentation.
