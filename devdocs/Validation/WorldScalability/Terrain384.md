# Preserved 384 m Hybrid resource denial

The original Hybrid generator reproduces a specific **RenderBytes** denial.
The candidate diagnostic says `Terrain render resources exceed the render-state
byte budget.` Its last completed row marker is row160,1849packets,47.496seconds;
the complete harness receipt spans47.696seconds. The failed candidate is retained,
with no world-ready marker. This is a capacity reproduction, not a scale pass.

[Raw diagnostic receipt](Terrain384/Hybrid384.DiagnosticCandidate.Receipt.json)
records the editor executable SHA256
`d37a555a3ed2a4c1899fd4aeea5c55098221e6b7fdc512482dcafc99e47fb261` and the
unchanged source scene SHA256
`e7ffce91496f7cde7a79aab04a118f2923ff14a1199d553819a5bef531f3a5b8`.
Source is runtime `811cf6165` plus the explicit
[diagnostic overlay](Terrain384/TerrainDiagnosticOverlay.json), including its
recorded fixture corrections; it is not an immutable-811 executable. The final
locomotion fallback was not part of this phase. The diagnostic overlay's
Foundation/Terrain-render/visual-density/physics-stage regressions passed4/4
before replay ([native results](Terrain384/TerrainDiagnosticOverlay.Attempt2.xml)).

The preserved scene contains the same 384 m extent, two-metre BlockGrid cells,
density spacing, seed, packet lattice and natural terrain algorithm. Public
CreateProject supplies an isolated save identity. Public authoring disables only
the cloned Application bootstrap, matching the historical creator-Play setup,
and enriches the existing error with Resource/Diagnostic. Native resource limits,
density, admission, terrain packet generation and collision policy are unchanged.
No canonical scene or save is modified. Observer/fixture input hashes are retained
in [the input record](Terrain384/Hybrid384.Inputs.sha256).

The original report had only generic LimitExceeded, at the same1849packet
progress marker. The new reproduction identifies the equivalent preserved
workload's limiting resource rather than guessing from another ceiling. Source
inspection locates a32MiB renderer-neutral Terrain render-state admission budget
in RenderStage. The receipt does not expose its precise occupied/remaining byte
count at denial;32MiB is the configured ceiling, not measured live usage. Nothing
here establishes that the active-chunk, field or collision ceilings are exhausted.

The next implementation must address useful bounded native render capacity or
residency without discarding density ownership, weakening collision safety or
simply relabelling the failed world as qualified. Foreground fidelity, subsequent
edits, save/reopen and larger world ladders remain separate acceptance facts.
