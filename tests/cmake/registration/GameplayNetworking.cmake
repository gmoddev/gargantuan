add_executable(gargantuan_remote_tests "tests/RemoteTests.cpp")
target_link_libraries(gargantuan_remote_tests PRIVATE gargantuan_core)
add_executable(gargantuan_remote_luau_tests "tests/RemoteLuauTests.cpp")
target_link_libraries(gargantuan_remote_luau_tests PRIVATE gargantuan_core)

add_executable(gargantuan_compute_runtime_tests "tests/ComputeRuntimeTests.cpp")
target_link_libraries(gargantuan_compute_runtime_tests PRIVATE gargantuan_core)
target_include_directories(gargantuan_compute_runtime_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/luau/VM/src")
add_test(NAME gargantuan_compute_runtime COMMAND gargantuan_compute_runtime_tests)
set_tests_properties(gargantuan_compute_runtime PROPERTIES LABELS "scripting;security;headless" TIMEOUT 30)

add_executable(gargantuan_runtime6_luau_mutation_benchmark "tests/Runtime6LuauMutationBenchmark.cpp")
target_link_libraries(gargantuan_runtime6_luau_mutation_benchmark PRIVATE gargantuan_core)

add_executable(gargantuan_character_networking_tests "tests/CharacterNetworkingTests.cpp")
target_link_libraries(gargantuan_character_networking_tests PRIVATE gargantuan_core nlohmann_json)
add_executable(gargantuan_game_session_tests "tests/GameSessionTests.cpp")
target_link_libraries(gargantuan_game_session_tests PRIVATE gargantuan_core)

GargantuanAddCoreTest(authenticated_spatial "tests/AuthenticatedSpatialSessionTests.cpp"
	"spatial;network;security;headless" TIMEOUT 45)
add_test(NAME gargantuan_authenticated_spatial_protocol COMMAND gargantuan_game_session_tests --authenticated-spatial-protocol)
set_tests_properties(gargantuan_authenticated_spatial_protocol PROPERTIES LABELS "spatial;network;security;protocol" TIMEOUT 45)

GargantuanAddCoreTest(blockgrid_session "tests/blockgrid/BlockGridSessionTests.cpp"
	"spatial;network;headless" TIMEOUT 30)
add_test(NAME gargantuan_blockgrid_service COMMAND gargantuan_blockgrid_session_tests --service)
set_tests_properties(gargantuan_blockgrid_service PROPERTIES LABELS "spatial;network;headless" TIMEOUT 30)
target_compile_definitions(gargantuan_game_session_tests PRIVATE
	GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
)
add_test(NAME GameSessionTests COMMAND gargantuan_game_session_tests)
add_test(NAME gargantuan_coordinate_session COMMAND gargantuan_game_session_tests --coordinates)
set_tests_properties(gargantuan_coordinate_session PROPERTIES LABELS "spatial;network;headless;protocol" TIMEOUT 90)

# Use an isolated Release executable so allocation instrumentation is absent from the gates.
add_executable(gargantuan_gameplay_allocation_workload EXCLUDE_FROM_ALL "tests/GameSessionTests.cpp")
target_link_libraries(gargantuan_gameplay_allocation_workload PRIVATE gargantuan_core)
target_compile_definitions(gargantuan_gameplay_allocation_workload PRIVATE
	GARGANTUAN_GAMEPLAY_WORKLOAD_ALLOCATIONS=1
	GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")

add_test(NAME gargantuan_gameplay_possession_session COMMAND gargantuan_game_session_tests --generic-possession)
set_tests_properties(gargantuan_gameplay_possession_session PROPERTIES LABELS "networking;runtime;security" TIMEOUT 45)

add_executable(gargantuan_gameplay_sample_tests "tests/GameplaySampleTests.cpp")
target_link_libraries(gargantuan_gameplay_sample_tests PRIVATE gargantuan_core)
target_compile_definitions(gargantuan_gameplay_sample_tests PRIVATE
	GARGANTUAN_GAMEPLAY_SAMPLE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/GameplayFoundation7")
add_test(NAME gargantuan_gameplay_relay_sample COMMAND gargantuan_gameplay_sample_tests)
set_tests_properties(gargantuan_gameplay_relay_sample PROPERTIES LABELS "networking;runtime;sample" TIMEOUT 45)
add_test(NAME gargantuan_gameplay_relay_custom_character COMMAND gargantuan_gameplay_sample_tests --custom-character)
set_tests_properties(gargantuan_gameplay_relay_custom_character PROPERTIES LABELS "networking;runtime;sample" TIMEOUT 45)
add_test(NAME gargantuan_gas_relay_rescue
	COMMAND ${CMAKE_COMMAND}
		-DPACKAGER=$<TARGET_FILE:gargantuan_packager>
		-DMODEL_TEST=$<TARGET_FILE:gargantuan_gas_authoring_tests>
		-DMISSION=$<TARGET_FILE:gargantuan_gameplay_sample_tests>
		-DPLAYER_DISTRIBUTION=$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
		-DSERVER_DISTRIBUTION=$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution
		-DSOURCE_PROJECT=${CMAKE_CURRENT_SOURCE_DIR}/samples/GameplayFoundation7
		-DWORKSPACE_ROOT=${CMAKE_CURRENT_BINARY_DIR}
		-DGNS=$<BOOL:${GARGANTUAN_WITH_GNS}>
		-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/GasRelayRescueQualification.cmake)
set_tests_properties(gargantuan_gas_relay_rescue PROPERTIES
	LABELS "persistence;packaging;networking;sample" RUN_SERIAL TRUE TIMEOUT 360)

if(GARGANTUAN_WITH_GNS)
	target_link_libraries(gargantuan_game_session_tests PRIVATE gargantuan_gns_transport)
	target_link_libraries(gargantuan_authenticated_spatial_tests PRIVATE gargantuan_gns_transport)
	target_compile_definitions(gargantuan_authenticated_spatial_tests PRIVATE GARGANTUAN_WITH_GNS=1)
	# Native GNS is process-exclusive. Its authenticated spatial gate is
	# registered below through separately installed Player/Server processes.
	target_link_libraries(gargantuan_spatial_session_transfer_tests PRIVATE gargantuan_gns_transport)
	target_compile_definitions(gargantuan_spatial_session_transfer_tests PRIVATE GARGANTUAN_WITH_GNS=1)
	add_test(NAME gargantuan_spatial_session_transfer_gns COMMAND gargantuan_spatial_session_transfer_tests --gns)
	set_tests_properties(gargantuan_spatial_session_transfer_gns PROPERTIES LABELS "spatial;physics;network;headless" TIMEOUT 45)
	target_link_libraries(gargantuan_blockgrid_session_tests PRIVATE gargantuan_gns_transport)
	target_link_libraries(gargantuan_mixed_grid_session_tests PRIVATE gargantuan_gns_transport)
	target_compile_definitions(gargantuan_blockgrid_session_tests PRIVATE GARGANTUAN_WITH_GNS=1)
	add_test(NAME gargantuan_blockgrid_session_gns COMMAND gargantuan_blockgrid_session_tests --gns)
	set_tests_properties(gargantuan_blockgrid_session_gns PROPERTIES LABELS "spatial;network;headless" TIMEOUT 45)
	target_link_libraries(gargantuan_gameplay_allocation_workload PRIVATE gargantuan_gns_transport)
	target_link_libraries(gargantuan_gameplay_sample_tests PRIVATE gargantuan_gns_transport)
	add_test(NAME gargantuan_gameplay_possession_gns COMMAND gargantuan_game_session_tests --generic-possession-gns)
	add_test(NAME gargantuan_terrain_session_gns COMMAND gargantuan_game_session_tests --terrain-gns)
	set_tests_properties(gargantuan_terrain_session_gns PROPERTIES LABELS "terrain;networking;transport" TIMEOUT 20 RUN_SERIAL TRUE)
	set_tests_properties(gargantuan_gameplay_possession_gns PROPERTIES LABELS "networking;runtime;security;gns" TIMEOUT 45)
	add_test(NAME gargantuan_gameplay_relay_sample_gns COMMAND gargantuan_gameplay_sample_tests --gns)
	set_tests_properties(gargantuan_gameplay_relay_sample_gns PROPERTIES LABELS "networking;runtime;sample;gns" TIMEOUT 45)
endif()

GargantuanAddCoreTest(gameplay_input "tests/GameplayInputTests.cpp"
	"networking;runtime;security" TIMEOUT 180)

GargantuanAddCoreTest(gameplay_pose "tests/GameplayPoseTests.cpp"
	"networking;runtime;security" TIMEOUT 180)

add_executable(gargantuan_frozen_recovery_quote_tests "tests/FrozenRecoveryQuoteTests.cpp")
target_link_libraries(gargantuan_frozen_recovery_quote_tests PRIVATE gargantuan_core)
add_test(NAME FrozenRecoveryQuoteTests COMMAND gargantuan_frozen_recovery_quote_tests)
set_tests_properties(FrozenRecoveryQuoteTests PROPERTIES TIMEOUT 420 LABELS "network;qualification;lifecycle")

add_executable(gargantuan_game_session_benchmark "tests/GameSessionBenchmark.cpp")
target_link_libraries(gargantuan_game_session_benchmark PRIVATE gargantuan_core)
target_compile_definitions(gargantuan_game_session_benchmark PRIVATE
	GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
add_test(NAME ContentScaleUnwindTests COMMAND ${CMAKE_COMMAND}
	-DGARGANTUAN_BENCHMARK=$<TARGET_FILE:gargantuan_game_session_benchmark>
	-DGARGANTUAN_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}
	-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/ContentScaleUnwindTests.cmake)
set_tests_properties(ContentScaleUnwindTests PROPERTIES TIMEOUT 360 LABELS "content;lifecycle")

add_executable(gargantuan_spatial_region_index_benchmark "tests/SpatialRegionIndexBenchmark.cpp")
target_link_libraries(gargantuan_spatial_region_index_benchmark PRIVATE gargantuan_core)
target_compile_definitions(gargantuan_character_networking_tests PRIVATE
	GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
)
add_executable(gargantuan_character_networking_benchmark "tests/CharacterNetworkingBenchmark.cpp")
target_link_libraries(gargantuan_character_networking_benchmark PRIVATE gargantuan_core)
add_executable(gargantuan_replication_benchmark "tests/ReplicationBenchmark.cpp")
target_link_libraries(gargantuan_replication_benchmark PRIVATE gargantuan_core)
add_executable(gargantuan_remote_benchmark "tests/RemoteBenchmark.cpp")
target_link_libraries(gargantuan_remote_benchmark PRIVATE gargantuan_core)
