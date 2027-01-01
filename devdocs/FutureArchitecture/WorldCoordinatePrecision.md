---
status: planned
authority: non-normative
---

# World coordinate precision across spatial regions

The original investigation used the combined core and hosting baseline. The
[native qualification branch](../CurrentArchitecture/WorldCoordinates.md)
now implements an opt-in profile under a
[proposed decision](../../docs/adr/WorldCoordinatePrecision.md). This note
retains the broader questions. A production range and automatic migration
remain undecided.

Can a player cross a large continuous world and still place, collide with and replicate small objects accurately? Decide the supported range and smallest interaction first. Separate that requirement from independent spaces such as interiors, which can reuse the same coordinates.

## What exists at Engine revision 20177c44c

- [CFrame translation](../../include/gargantuan/datatypes/CFrame.hpp) uses glm::vec3. The [Luau Vector3 bridge](../../include/gargantuan/datatypes/Vector3.hpp) passes three floats. Check script read-modify-write paths even if native positions become wider.
- [SpatialRegion domains](../../docs/src/content/docs/developing/block-construction.mdx) can overlap numerically. Each WorldRoot has local physics and terrain. Changing the camera's region and [transferring a physical participant](../CurrentArchitecture/SpatialMovementAdmission.md) are separate operations. These features do not automatically recenter a long journey within one domain.
- [Spatial cells](../../include/gargantuan/runtime/SpatialTypes.hpp) use signed 64-bit indices. The [index](../../include/gargantuan/runtime/SpatialRegionIndex.hpp) computes addresses in double precision with a default cell width of 128 units. [Replication relevance](../../src/network/ReplicationRelevance.cpp) derives bounds from existing poses and uses one internal projection space with separate domain filtering. Cell addresses are disposable lookup data. They cannot restore detail lost in the original pose or stand in for stable region identity.
- The [character transform codec](../../src/network/CharacterProtocol.cpp) writes three absolute float32 position components. The [network design record](../CurrentArchitecture/CharacterNetworkingFoundation3C.md) leaves room for future local coordinates. Its older description of missing regions predates the domain implementation. No evidence here establishes why float32 was originally chosen across the engine.
- [Shadow rendering](../CurrentArchitecture/RendererFoundation5Shadows.md) documents the same limit. Subtracting the camera origin after positions have rounded cannot recover the lost detail.

For a positive coordinate x, adjacent normal float32 values are spaced by 2^(floor(log2(x)) − 23) units. This predicts storage resolution along one axis. It does not measure total gameplay error or guarantee the engine admits that coordinate.

| Axis magnitude in engine units | Float32 spacing in units |
| ---: | ---: |
| 10,000 | 0.0009765625 |
| 100,000 | 0.0078125 |
| 1,000,000 | 0.0625 |
| 10,000,000 | 1 |

## Evidence to bring back from the two campaigns

**Independent Review.** Reuse the merged Ember Basin route, terrain edits, movement delivery and reconnect traces. Record the first precision loss at each transition from script input through authoritative state, collision, publication and client reconstruction. Include a paused render reader and changes across region transfers. The five-object recovery stress test deliberately exhausts history. Measure ordinary rebuild frequency separately before attributing a hitch to precision.

**Unified Runtime Hosting.** Reuse the matched Studio Play, packaged Player and server fixtures. The preliminary stalled replay produced 107 versus 119 physics steps. Align tick counts and inputs before comparing spatial error. Integer timing can address time accumulation while positions still round. Compare world state before rasterization, then compare images at the same camera-relative pose. Keep offscreen throughput separate from displayed frame timing.

## Compare on the same workload

| Candidate | Main question |
| --- | --- |
| Existing float32 positions and independent domains | What range already meets the interaction requirements? |
| Full float64 CPU transforms | What accuracy survives scripting, physics, saving, replication and GPU conversion? |
| Float64 authoritative translation with float32 local computation | Can subtracting a precise origin before narrowing preserve accuracy at acceptable cost? |
| Stable integer sectors with float32 local offsets | Can movement, queries and contact remain continuous across boundaries without exposing internal index keys? |

Treat the hybrid approach as a hypothesis. Test camera-relative rendering and controlled origin shifts separately. Keep independent interiors distinct from contiguous sectors. Doubling component width does not establish the whole-engine cost.

## Reproduction and decision checklist

1. Replay the same scene near zero and at positive and negative offsets of 10,000, 100,000, 1,000,000 and 10,000,000 units on each axis and diagonally. Record unit scale and rejected ranges. Include cell edges, sector crossings, two overlapping domains and round trips between them.
2. Measure small movements, resting contacts, ray hits, camera jitter, animation, terrain seams, mining, audio placement and script round trips. Compare with a high-precision reference and the near-origin control. Verify save/reload and reconnect with multiple clients.
3. Compare memory, allocations, CPU and GPU timings, tail frame times and wire bytes. Keep simulation, fidelity and visibility equivalent. Reject candidates that lose edits, leak across domains or silently weaken bounds checks.
4. Return a range and error budget per subsystem, first failing boundary, measured costs and a recommendation including keeping current behavior if adequate. Before implementation, document compatibility for Luau, saved projects, wire versions and old clients, plus migration and rollback tests.

Campaign references for retrieving final evidence are Independent Review (01a2c93a-e6d4-7cf3-b51d-f6cce53b518e) and Unified Runtime Hosting (01a2caf9-09d0-7943-83a4-28fa1d0e8dd0).
