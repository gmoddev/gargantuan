---
status: accepted
owner: networking
last_verified: 2026-11-30
---

# Bounded vertical and mode requests in the existing Character command

Groundwork stabilization requires vertical motion through the replaceable movement
policy, not a second client-authoritative controller. Extend the existing command
with normalized VerticalIntent and an opaque uint8 MovementMode. Neither grants
permission: authority selects movement using its own policy and world state.
Native code contains no flight mode, speed or permission convention.

The existing connection, control epoch, sequence, freshness, admission and bounded
prediction history govern both fields. Freshness expiration neutralizes all input.
Reconciliation replays the original extended commands. Existing five-argument
Luau movement callbacks ignore appended arguments and preserve their behavior.

The independently decoded GCHR input version5 is the legacy input body followed
by float32 VerticalIntent, uint8 MovementMode, uint8 zero and uint16 zero, all
little endian. VerticalIntent must be finite in [-1,1]. Mode is creator-defined.
Version5 accepts Input only; reserved/truncated/oversized/trailing data reject.
Zero vertical/mode emits the unchanged legacy version1 input. State frames remain
version4. Matching updated endpoints are required to use extended commands; older
decoders reject version5, with no silent horizontal-only downgrade. This is not
a new transport or cross-version negotiation guarantee.

SubmitMoveIntent appends two optional numbers, default0. It retains client role,
PreSimulation, local-control and transport-admission checks. Missing extended
runtime attachment rejects extended requests. SetMovementPolicy receives the
appended values during authority and supported prediction/replay.

Spatial-content GameSession prediction remains disabled. This change does not
qualify infinite-world multiplayer hosting or bypass Terrain readiness fences.
Groundwork's current managed infinite variant remains singleplayer; shared policy
and simulated network proof have separately stated scopes.
