# Resident navigation settlement

This retained Engine-authored serialization fixture extends the AI2A settlement
without editing it. Run RefreshScene.py after changing the saved Server policy or
runtime modules. It creates1001 individuals,48 independent scheduled activities,
four overlapping gameplay zones/partitions and six temporary physical bodies.
People repeatedly route around the wall, arrive, capture game state, retire and
reembody under the same durable identity. Dormant people have no body or coroutine.

NavigationRegion is an ordinary saved Folder with game-owned configuration
attributes. ResidentCharacter uses the existing actual RootPart reference codec.
These conventions survive native Project save/reopen and the compiled-package
control. They are not claims of authoring through Studio controls: the frozen
Studio has no generic Attributes or runtime population/navigation consumer.

Route preparation is conservative flat-grid planning, not collision authority.
The ordinary PopulationNavigation and PopulationLocomotion modules retain distinct
following and actual Character:Move ownership. Terrain, crowd avoidance, arbitrary
walkability and durable population checkpoints are excluded. Consult the AI2B
qualification ledger for actual execution evidence and limitations.
