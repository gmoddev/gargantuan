# PopulationSimulation

AI Foundation 1 creator fixture: four overlapping authored settlement zones,
1,000 individual records, four exclusive partitions, and up to 100 people
travelling logically, waiting, going dormant and waking on scheduled activities.
There are zero physical Characters. Travel is a game-authored logical model,
not navigation or a collision-clearance claim.

Open this directory as a project and Play on the AI1 Engine candidate. The
population definition and four zone Folders are ordinary saved Instances.
Generated people are native records, not Explorer Instance children. `Server.luau`
is the readable source mirrored in the saved Script by `RefreshScene.py`.
Run that tool after editing the source, and review the scene diff. No native
behavior, infection, faction or narrative system is built into the example.

The global `Population` library is authoritative Server-context only. This
sample deliberately does not bind physical Characters or invoke persistence.
Studio's virtual individual rows are an explicit integration handoff, not
implemented by this fixture. See the AI1 qualification ledger for which actual
Engine, Luau, storage, and Studio proofs have run.

Activities are finite discrete events. After a failed policy, inspect
`GetOutstanding()` and explicitly Complete/Retry/Cancel its tokens. Updating game
state and acknowledging an event are not one transaction; production policies
should use the ActivityId for idempotent side effects. No automatic retry of a
partially applied policy is performed.
