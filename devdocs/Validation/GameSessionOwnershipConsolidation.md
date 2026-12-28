---
status: validation
owner: networking
date: 2026-12-28
source_base: b36abd32dbd9eb2240a9ddba0cb128855307d7a0
source_candidate: 6129f498abb6b62790de777c07a0fadbb95b0507
---

# GameSession ownership consolidation checkpoint

## Scope

The isolated `refactor/game-session-ownership` branch groups the existing peer
registration release order in `RetirePeerRegistrations`. It leaves the order,
transport policy, scheduler semantics, wire formats, and Step orchestration
unchanged. The [current ownership contract](../CurrentArchitecture/CharacterNetworkingFoundation3E1.md#resource-ownership-table)
requires registration removal before the potentially reentrant
`PlayerRemoving` callback. The [core invariants](../../docs/invariants/Core.md)
require terminal sessions to release callbacks and peers, and peer failures
to preserve unrelated server peers.

The added [GameSession tests](../../tests/GameSessionTests.cpp) check:

- A 100-lifetime churn sequence observes exactly one `PlayerRemoving` per
  accepted peer, with the retired peer absent from session lookup and
  scheduler registration before each callback.
- A partial authenticated admission releases the original generation's
  scheduler registration and peer even when a replacement connection exists.
- Every client bootstrap failure in the existing matrix releases its peer,
  exact scheduler registration and trusted LocalPlayer. A new private failure
  point exercises rollback after provisional Ready state and before client
  ordinary policy registration.

These are regression assertions for the existing contract. They did not
establish a pre-change engine defect.

## Remote validation

The remote worker was `dockerbox`, Ubuntu 24.04 Docker image
`codex-gargantuan-3l-toolchain:clang19-cmake331` (image ID prefix
`4eeae3071534`), Clang 19.1.1, with 4 Ninja jobs and a 5 CPU / 11 GiB
container limit. The normal worker lease was generation 2663 and was released
after owned jobs finished. The task-owned volume
`codex-gamesession-main-clang19-v1` copied the prior main-equivalent build
cache, then overlaid the three changed native files from the candidate Git
commit. Remote `git hash-object` matched the candidate blobs:

| File | Blob |
| --- | --- |
| `src/network/GameSession.cpp` | `3fa97e4819b9fe288762d0c928648698f27c014d` |
| `src/network/GameSessionTestAccess.hpp` | `446545cd2fe5430354a7116f54c70f639e1861be` |
| `tests/GameSessionTests.cpp` | `2b1daab69c40b9447b06d22ceccfd605dd330a87` |

`cmake --build /work/MainBuild --target gargantuan_game_session_tests gargantuan_game_session_benchmark --parallel 4`
rebuilt and linked both targets successfully. The compiler emitted two
unrelated switch-enum warnings in `FarmAdmissionEvidence.hpp`.

| Remote test | Result | Log SHA-256 |
| --- | --- | --- |
| `ctest -R GameSessionTests` | 1/1 passed, 3.72 s | `79713D85C1AB838AD6CE4CD510D79E6E5974539FF0AEDD9C4B25C848AF2E90FB` |
| `ctest -R gargantuan_authenticated_spatial_protocol` | 1/1 passed, 0.04 s | `EAEDA141CD670DF44F749FC2AB62A4611752B8DC4D644993C75BA80B0896C060` |

The build log SHA-256 is
`8B9C287D3AC026944DB9B2FB580E80FFA4CDB097C817C9E2512DE10D6A781C64`.
Raw logs are under
`C:\Sandbox\Codex\Artifacts\GameSessionOwnership` on `dockerbox`.
No code was compiled on the controlling PC.

## Step service diagnostic

Before any Step orchestration change, the candidate binary ran
`gargantuan_game_session_tests --replica-graph` three times on the worker.
Each run produced 720 tick records, 129 paired callbacks, 313 handled
Character messages, and zero stale states. Across 360 samples per mode,
nearest-rank percentiles were:

| Mode | Server Step p50 / p99 ms | Graph sync p99 ms | Paired Advance p99 ms |
| --- | ---: | ---: | ---: |
| Steady | 0.0089 / 0.0296 | 0.0011 | 0.0376 |
| Property | 0.0258 / 0.0718 | 0.0011 | 0.6580 |
| Churn | 0.0104 / 0.1462 | 0.0012 | 0.6107 |
| Bulk | 0.2185 / 0.2965 | 0.0013 | 1.0394 |
| Movement | 0.0137 / 0.0322 | 0.0011 | 0.0649 |
| Mixed | 0.2268 / 0.3105 | 0.0012 | 0.9944 |

`Advance` includes both sessions and simulated exchange. The allocation
counter reported zero in this build and is not used as an allocation
measurement. This is one Linux container topology and no pre-change graph
binary was available in the read-only seed volume, so the samples establish a
diagnostic baseline, not a performance improvement or physical service claim.
No Step ordering change was made. The three raw graph logs have SHA-256
`8845CB7077FC15A41F91C63FEB6B852A67F50E147A69DEFEEF3F1ED0E76895A4`,
`8747BB3249A20E8C4558881B5CD65826B09E06B0B7BB23169F06606D43394209`,
and `077113B28626CBF7E819DBD1CECA17470808422F5286443F55ED3CFEDD5A56C9`.

## Remaining qualification

The focused run uses a simulated transport and GNS-disabled Linux build.
Windows native and GNS sanitizer CI, physical network behavior, and
concurrent-peer `PlayerRemoving` reentrancy are separate checks. The current
change does not attempt a new Step scheduling policy or an ownership-model ADR.
