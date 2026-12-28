---
status: validation
owner: networking
date: 2026-12-28
source_base: 28a440cf11e2e947d77220d7c4118a7f4b15d599
source_candidate: a99f9bc5e11c2f64a727b54dff692951da7f1f23
---

# Concurrent peer retirement regression

## Contract and scope

The [failure atomicity contract](../CurrentArchitecture/CharacterNetworkingFoundation3E1.md#failure-atomicity)
requires `FailPeer` to release a peer's lookup, managers and scheduler before
`PlayerRemoving`, without failing unrelated server peers. The
[core invariants](../../docs/invariants/Core.md) require scoped callback and
peer ownership, peer failure isolation, and terminal cleanup. This follow-up
uses a three-client simulated network to exercise the synchronous callback
boundary left open by the [ownership checkpoint](GameSessionOwnershipConsolidation.md).

The first client closes its transport. Its server `PlayerRemoving` callback
retires the second peer through the private test access seam, then repeats
retirement of the first. The nested second callback repeats its own
retirement. Assertions verify callback order and count, exact live peer
lookups, Player associations and scheduler registrations at each callback,
and one surviving peer. A new `ReplicatedStorage` Folder then reaches that
survivor. The test is directly runnable with
`gargantuan_game_session_tests --reentrant-peer-retirement` and also runs in
the ordinary `GameSessionTests` executable.

The private seam calls the same `Implementation::FailPeer` used by ordinary
peer failures. It makes nested failure synchronous at the callback boundary;
transport delivery alone would defer another peer's close until a later poll.
This seam adds no production behavior.

## Fixture correction and finding

The initial fixture expected `ReadyPeers` to fall from three to one after
retirement. In [GameSession.cpp](../../src/network/GameSession.cpp), that metric
increments on admission and does not decrement on teardown. It is a cumulative
count. The committed test checks the live peer identity collection and the
authoritative Players collection instead. The original intended expectation,
one survivor, remains intact. This was a fixture mistake, not an engine defect
or a contract revision.

All observed assertions passed. No production defect was established, so this
follow-up contains only regression test code and this report.

## Remote evidence

The task-owned Docker volume `codex-gamesession-reentrant-clang19-v1` was
seeded read-only from the PR #47 Clang 19 build state, then overlaid the three
changed source files from candidate `a99f9bc5e`. The worker-host Git blob
hashes matched the candidate:

| File | Blob |
| --- | --- |
| `src/network/GameSession.cpp` | `720f6a65add06073910bef0df95e36f98aaca0cb` |
| `src/network/GameSessionTestAccess.hpp` | `eb2f86ab3d6d1a55a8b668927eb35cc33efbe00f` |
| `tests/GameSessionTests.cpp` | `bd1186edf83e837040483de9ad8c2e1a1b6bbae4` |

The remote Ubuntu 24.04 container used Clang 19.1.1, four Ninja jobs, and a
five CPU / 11 GiB limit. `cmake --build /work/MainBuild --target
gargantuan_game_session_tests --parallel 4` succeeded. Two existing
switch-enum warnings in `FarmAdmissionEvidence.hpp` remained. The normal
worker lease was acquired after an idle/load check and released after owned
containers exited. No code was compiled on the controlling PC.

| Run | Result | Evidence |
| --- | --- | --- |
| Direct `--reentrant-peer-retirement`, five sequential runs | 5 passed, 0 failed | `Focused-1.log` through `Focused-5.log`; each empty with exit 0 |
| `ctest -R GameSessionTests` | 1/1 passed, 3.68 s | SHA-256 `AB1EDF0D764707700FF6BE30541E8B7C179D7E19C5B6092D525568BF89C1C200` |
| `ctest -R gargantuan_authenticated_spatial_protocol` | 1/1 passed, 0.04 s | SHA-256 `A5A2F8A6E0BD8646E146AF7746BA5CDC55378FD997F55E9EC26D2B4C20E6DB90` |

The build log SHA-256 is
`188C40E9C312ABB9063D85896E3B2F3B2BFDE0CB3D1BD920F67A52B4BAAE6CA8`.
Raw logs are at `C:\Sandbox\Codex\Artifacts\GameSessionReentrancy` on
`dockerbox`. Counts for this follow-up: seven passing invocations, zero
failing, zero blocked.

## Remaining qualification

This evidence uses deterministic simulated transport and the GNS-disabled
Linux build. Native Windows and GNS sanitizer CI, physical network timing,
and other callback implementations remain outside this focused run. The
follow-up PR depends on PR #47; its branch is based on that PR's tip.
