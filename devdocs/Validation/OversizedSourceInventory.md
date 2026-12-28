---
status: validation
owner: repository
date: 2026-12-28
source_base: 21ffd12168c1250fe7f49874325cbf29704987ca
---

# Source inventory for oversized-file review

This is the executable-source triage slice of the [repository audit roadmap](../FutureArchitecture/OversizedFileAuditRoadmap.md), captured from tracked blobs at `21ffd12168c1250fe7f49874325cbf29704987ca`. The 50,000-byte threshold is a display filter, not an acceptance cap. Bytes are Git blob bytes; lines are LF counts. Churn is the number of commits naming the path since 2026-10-01, including creation; it is not changed-line count. Paths were classified by source extensions and manually checked for the listed exceptions. Reproduce sizes with `git ls-tree -r -l 21ffd12168c`, lines with `git cat-file blob <object-id>`, and churn with `git log 21ffd12168c --since=2026-10-01 --format= --name-only`.

The complete 3,615-blob audit includes 90 executable files in this view; 33 documentation/config, 58 validation data, 10 sample assets, 5 vendored, 2 generated indexes and 8 other files also exceed 50,000 bytes. Large non-source examples are the generated `devdocs/DocumentationReconstruction/Inventory.json` (670,552 bytes), `docs/src/data/PublicApi.json` (404,428), vendored `src/assets/third_party/stb_image.h` (283,975), and zipped validation receipts. They are not candidates for a source ownership split.

| Tracked source path | Bytes | Lines | Named commits since October |
| --- | ---: | ---: | ---: |
| `tests/FoundationTests.cpp` | 551386 | 10083 | 22 |
| `src/terrain/SourceVisualHierarchy.cpp` | 520098 | 6019 | 2 |
| `tests/terrain/SourceResidencyTests.cpp` | 512687 | 5583 | 4 |
| `tests/GameSessionTests.cpp` | 278779 | 5339 | 20 |
| `src/network/GameSession.cpp` | 210964 | 4065 | 21 |
| `tests/PhysicsBackendTests.cpp` | 192928 | 3634 | 11 |
| `src/packaging/PackageBuilder.cpp` | 177843 | 3271 | 14 |
| `tests/ReplicationRelevanceTests.cpp` | 172462 | 2872 | 4 |
| `src/network/ReplicationCoordinator.cpp` | 152575 | 2941 | 8 |
| `tests/CharacterNetworkingTests.cpp` | 150969 | 3373 | 5 |
| `tests/RendererPublicationTests.cpp` | 149608 | 2584 | 9 |
| `tests/terrain/TerrainRenderTests.cpp` | 146836 | 1893 | 4 |
| `src/services/AssetService.cpp` | 146193 | 2603 | 11 |
| `src/gui/GuiRuntime.cpp` | 136427 | 2666 | 9 |
| `tests/GuiFoundationTests.cpp` | 130788 | 2453 | 11 |
| `tests/AnimationFoundationTests.cpp` | 130607 | 2652 | 4 |
| `src/render/RenderPublisher.cpp` | 130459 | 2427 | 12 |
| `src/network/CharacterNetwork.cpp` | 128127 | 2904 | 5 |
| `tests/PooledReliableServiceProductionFixture.hpp` | 112379 | 1768 | 1 |
| `tests/ReliableGameplayWorkloadFixture.hpp` | 108338 | 1663 | 2 |
| `tests/PhysicalGameSessionFarmEndpoint.ps1` | 104172 | 1734 | 1 |
| `src/classes/WorldRoot.cpp` | 103366 | 2147 | 21 |
| `tests/GameSessionBenchmark.cpp` | 103147 | 1758 | 5 |
| `tests/test_scheduler_trace.py` | 100904 | 1357 | 3 |
| `tests/ReplicationTests.cpp` | 99455 | 1830 | 13 |
| `src/render/passes/OpaquePass.cpp` | 97337 | 1786 | 18 |
| `tests/blockgrid/BlockGridBindingTests.cpp` | 96820 | 1516 | 2 |
| `tools/rendering-foundation6/ProjectWorkload.cpp` | 95919 | 1207 | 1 |
| `src/assets/InstanceSerialization.cpp` | 95658 | 1909 | 22 |
| `tests/AssetFoundationTests.cpp` | 94095 | 1511 | 6 |
| `tests/PackagingTests.cpp` | 93320 | 1599 | 11 |
| `src/assets/GltfImporter.cpp` | 91135 | 1513 | 4 |
| `src/assets/AssetImporter.cpp` | 90795 | 1547 | 4 |
| `src/host/server/ServerHost.cpp` | 90206 | 1637 | 6 |
| `tools/physical-qualifier/farm_outer_campaign.py` | 87671 | 1434 | 1 |
| `src/render/RenderProjection.cpp` | 87281 | 1497 | 11 |
| `src/physics/Box3DPhysicsBackend.cpp` | 86175 | 1797 | 11 |
| `src/reactive/ReactiveRuntime.cpp` | 86079 | 1323 | 1 |
| `tests/RemoteTests.cpp` | 85398 | 1878 | 6 |
| `cmake/gns/ApplyReliableServiceFeedback.cmake` | 85085 | 1242 | 2 |
| `src/runtime/MutationGateway.cpp` | 84709 | 1675 | 15 |
| `tests/RendererBenchmark.cpp` | 84403 | 1512 | 4 |
| `tests/RendererDepthTests.cpp` | 83876 | 1384 | 6 |
| `tests/PhysicalGameSessionFarm.ps1` | 82610 | 1443 | 1 |
| `tests/ShadowFoundation5GpuTests.cpp` | 81956 | 1559 | 2 |
| `tests/PhysicalGameSessionFarmAcceptanceTests.ps1` | 80651 | 1174 | 1 |
| `src/render/BlockGridPublication.cpp` | 80237 | 1196 | 3 |
| `tests/AnimationFoundationBenchmark.cpp` | 79276 | 1735 | 2 |
| `src/content/ContentAvailability.cpp` | 77838 | 1664 | 4 |
| `src/network/GameNetworkingSocketsTransport.cpp` | 76550 | 1475 | 7 |
| `tests/PlayerRuntimeTests.cpp` | 74769 | 1509 | 9 |
| `tests/GasAuthoringTests.cpp` | 74756 | 1301 | 6 |
| `tests/SoftBodyPhysicsTests.cpp` | 74711 | 1587 | 4 |
| `src/terrain/RenderStage.cpp` | 74655 | 1097 | 5 |
| `tests/PhysicalGameSessionFarmAcceptance.ps1` | 74216 | 1150 | 1 |
| `tests/ContentAvailabilityTests.cpp` | 73888 | 1420 | 2 |
| `tools/ci/SchedulerTrace.cpp` | 70674 | 1107 | 1 |
| `src/network/RemoteManager.cpp` | 68894 | 1560 | 5 |
| `tools/physical-qualifier/tests/test_farm_outer_campaign.py` | 66802 | 1067 | 1 |
| `src/animation/AnimationRuntime.cpp` | 66120 | 1540 | 3 |
| `src/editor/EditorViewport.cpp` | 65721 | 1211 | 13 |
| `tests/EditorViewportSmoke.cpp` | 65041 | 1183 | 6 |
| `tests/ResidencyDemandBenchmark.cpp` | 64620 | 1203 | 1 |
| `src/physics/XpbdSoftBodyBackend.cpp` | 64322 | 1496 | 4 |
| `tests/blockgrid/BlockGridRenderEditTests.cpp` | 63843 | 663 | 3 |
| `src/host/player/PlayerHost.cpp` | 62835 | 1061 | 6 |
| `tests/ComputeRuntimeTests.cpp` | 61527 | 710 | 2 |
| `src/host/server/PhysicalScaleQualification.hpp` | 61350 | 1155 | 1 |
| `tests/ContentScaleGameplay.hpp` | 60589 | 1119 | 1 |
| `tests/WaterSurfaceGpuTests.cpp` | 59067 | 1165 | 4 |
| `src/terrain/ExteriorHeightCover.cpp` | 58238 | 1163 | 1 |
| `tools/physical-qualifier/farm_publication_join.py` | 56992 | 967 | 1 |
| `tools/physical-qualifier/tests/test_qualifier.py` | 56963 | 1073 | 1 |
| `tests/test_foundation3l_acceptance.py` | 56888 | 1003 | 1 |
| `tests/foundation3l_acceptance.py` | 56384 | 905 | 1 |
| `tests/SchedulerContractTests.cpp` | 56250 | 1063 | 3 |
| `tests/InputActionTests.cpp` | 55750 | 1161 | 2 |
| `tests/terrain/surface/ExteriorHeightCoverTests.cpp` | 55115 | 841 | 1 |
| `tests/terrain/RegionalConvergenceFixture.hpp` | 53754 | 660 | 1 |
| `src/render/Renderer.cpp` | 53706 | 1009 | 17 |
| `tests/ImageBasedLightingGpuTests.cpp` | 53453 | 893 | 4 |
| `src/network/ReplicationRelevance.cpp` | 53367 | 1166 | 7 |
| `src/scripting/LibPopulation.cpp` | 52796 | 833 | 1 |
| `src/editor/EditorHost.cpp` | 52700 | 936 | 21 |
| `tests/RendererPreparedTextureGpuTests.cpp` | 52160 | 591 | 1 |
| `tools/ci/SchedulerTraceValidate.py` | 51633 | 761 | 1 |
| `tests/RendererFoundation2GpuBenchmark.cpp` | 51345 | 1088 | 3 |
| `src/render/TextureProvider.cpp` | 51239 | 1135 | 5 |
| `tests/ReliableServiceFeedbackFixture.hpp` | 51150 | 765 | 3 |
| `tests/GameNetworkingSocketsTransportTests.cpp` | 50219 | 1008 | 4 |

The ranking uses ownership, coupling, defect evidence and testability as well as these measures. It is in the roadmap; this inventory alone prescribes no file split.
