# Focused Groundwork stabilization — November 30, 2026

## Final implementation amendment

The historical first batch below retains its original executable scope. The final
candidate additionally extends Character semantic input with normalized vertical
and opaque mode requests ([decision and wire format](../../docs/adr/CharacterVerticalIntent.md)).
Focused network tests pass immediate prediction, authority, ascent/descent,
reconciliation, denied mode correction, malformed input and freshness neutralization.
Player runtime tests pass appended Luau policy argument delivery. No native flight
speed or permission is hardcoded; spatial-content prediction remains disabled.

Native player Fog Authored/Light/Off uses the existing immutable graphics overlay;
closed settings validation and restoration tests pass. Application profile CAS
persists the choice in Groundwork. Escape is offered once to admitted live gameplay
before outer application pause, only for Escape; existing stale-frame/focus/input
and session lifecycle guards remain. Managed gameplay acceptance is separately
recorded in the final game receipt. No physical installed-input claim is inferred.

The final package and exact source/runtime identities are in the retained campaign
Promotion/FinalStabilizationReview.json. Earlier promotion refs and failed receipts
remain immutable. Computer Use stays off. No merge or publication.

## Historical first-batch evidence

Two native corrections are qualified in focused scope: incremental scrolling
applies world translation once to nested/rotated text, and Terrain blend conversion
uses lookup-only hash containers while retaining source-corner output order.
No new renderer, dependency, source format or movement protocol was introduced.
Filament remains untouched. Computer Use is off. No merge or publication.

GUI Foundation tests pass including repeated scroll/reversal/rotation/clamping.
Two initial test receipts remain failed: the fixture used requested105px instead
of committed/clamped100px. Only that fixture comparison was corrected; assertions
were retained. Terrain render tests pass semantic material/topology, deterministic
ordering, repaint, stale payload and budget checks. No unrelated suite rerun.

One matched full-game walking pair uses the same game/seed/quality,96m out/return,
reversals, construction and retired-region revisit. Both passed. Before64m failed
the retained revisit assertion because the edited neighbouring region did not
reliably retire; changing to96m establishes the required workload. Original wrapper
Scope strings incorrectly say64m for the96m cases; StabilizationComparison.json
records the actual configuration. No original receipt was rewritten.

| CPU/host observation | Before | Candidate |
|---|---:|---:|
| Mesh/material preparation p95 |13.4519ms |7.6733ms |
| Publication p95 / maximum |13.3639 /17.3938ms |7.9223 /9.4214ms |
| Hosted callback p99 / whole-run peak |48.1303 /66.4597ms |44.2065 /56.3972ms |
| Peak private bytes |589,320,192 |652,263,424 |
| Safe arrival |3.41487s |3.17072s |

No dropped trace records. One sample per configuration, differing timing/resident
histories; no statistical or foreground/GPU claim. Loading hitches remain.

Runtime closure: StabilizationNative01 under the retained LargeWorldRendering20261130
artifacts. PlayerSHA2567ba0112d0a1c8db7b382dfbcdc672d7ada0eee9e023d3b48db3d1c12a071eb8b;
EditorSHA256d6f42aa1b4f8871dcd30c32f72374dc80c1987dda13d65f2d6504304edbecf91.
Full source archive and failed/passing logs retained. Owner manual confirmation
must cover scrolling idle/loading, filtering, input/pause recovery and art defects.

Remaining movement capability: CharacterControlService supports replaceable motion
policies and predicted registered actions, but SubmitMoveIntent carries only
Vector2/yaw/jump and the policy callback receives no vertical or movement-mode
intent. A general extension must integrate bounded vertical/mode input with command
serialization, server policy admission, prediction replay and reconciliation. An
attribute-only/client flight toggle is not that extension. Multiplayer flight
remains unimplemented; no offline workaround is presented as resolution.

Foliage interior visibility, Terrain path patches/protrusions, persistent profile
fog, cross-VM modal Escape, complete far coverage and coordinated scenery remain
open. Preserve the existing game-owned targeting/removal and50ms queue corrections.
