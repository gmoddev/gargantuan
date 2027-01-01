add_test(NAME gargantuan_packaging COMMAND gargantuan_packaging_tests)
set(GargantuanPackagingTestTimeout 240)
if(GargantuanSanitizerAliasDirectory)
	# The instrumented full package/privacy control took 348 seconds on the
	# qualified Linux worker. Keep the ordinary test deadline unchanged.
	set(GargantuanPackagingTestTimeout 480)
endif()
set_tests_properties(gargantuan_packaging PROPERTIES
	LABELS "packaging;runtime;assets;audio;security;headless" TIMEOUT ${GargantuanPackagingTestTimeout}
)
if(WIN32 AND GARGANTUAN_SPATIAL_TEST_PYTHON)
	add_test(NAME gargantuan_windows_package_replacement
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/WindowsPackageReplacement.py"
			--packager "$<TARGET_FILE:gargantuan_packager>" --runtime "$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution"
			--sample "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
	set_tests_properties(gargantuan_windows_package_replacement PROPERTIES LABELS "packaging;windows" TIMEOUT 120)
endif()

# Commercial v1 qualifies the Windows MSVC Release stage. Debug deployments
# can contain a different prerequisite and protobuf layout.
if(WIN32 AND MSVC AND GARGANTUAN_SPATIAL_TEST_PYTHON AND
	(CMAKE_CONFIGURATION_TYPES OR CMAKE_BUILD_TYPE STREQUAL "Release"))
	set(CommercialReleaseOptions)
	if(GARGANTUAN_WITH_GNS)
		list(APPEND CommercialReleaseOptions --network)
	endif()
	if(GARGANTUAN_COVERED_SOURCE_ARCHIVE)
		list(APPEND CommercialReleaseOptions --require-covered-source)
	endif()
	if(CMAKE_CONFIGURATION_TYPES)
		list(APPEND CommercialReleaseOptions CONFIGURATIONS Release)
	endif()
	add_test(NAME gargantuan_commercial_release
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/CommercialRelease.py"
			--tools "$<TARGET_FILE_DIR:gargantuan_packager>" ${CommercialReleaseOptions})
	add_test(NAME gargantuan_standard_release
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/StandardRelease.py"
			--tools "$<TARGET_FILE_DIR:gargantuan_packager>" ${CommercialReleaseOptions})
	set_tests_properties(gargantuan_commercial_release gargantuan_standard_release PROPERTIES
		LABELS "packaging;windows;editorhost;headless" TIMEOUT 300)
	unset(CommercialReleaseOptions)
endif()
add_test(NAME gargantuan_packaging_editor_host COMMAND gargantuan_packaging_editor_host_tests)
set_tests_properties(gargantuan_packaging_editor_host PROPERTIES
	LABELS "packaging;editorhost;protocol;studio;runtime;headless" TIMEOUT 120
)
add_test(NAME gargantuan_packaging_benchmark_smoke COMMAND gargantuan_packaging_benchmark --quick)
set_tests_properties(gargantuan_packaging_benchmark_smoke PROPERTIES
	LABELS "packaging;benchmark;runtime;headless" TIMEOUT 120
)

find_program(GARGANTUAN_LIFECYCLE_TEST_PYTHON NAMES python3 python)
if(GARGANTUAN_LIFECYCLE_TEST_PYTHON)
	set(LifecyclePlayerTest "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneLifecyclePlayer.py"
		--packager $<TARGET_FILE:gargantuan_packager> --runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
		--project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
	add_test(NAME gargantuan_lifecycle_offline_package COMMAND ${LifecyclePlayerTest})
	add_test(NAME gargantuan_application_profile_package COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneApplicationProfile.py" --packager $<TARGET_FILE:gargantuan_packager>
		--runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution --project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
	set_tests_properties(gargantuan_application_profile_package PROPERTIES LABELS "lifecycle;persistence;packaging" TIMEOUT 120)
	add_test(NAME gargantuan_compatible_update_package COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneCompatibleUpdate.py" --packager $<TARGET_FILE:gargantuan_packager>
		--runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution --project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
	set_tests_properties(gargantuan_compatible_update_package PROPERTIES LABELS "lifecycle;persistence;packaging" TIMEOUT 120)
	add_test(NAME gargantuan_world_migration_package COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneWorldMigration.py" --packager $<TARGET_FILE:gargantuan_packager>
		--runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution --project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
	set_tests_properties(gargantuan_world_migration_package PROPERTIES LABELS "lifecycle;persistence;packaging" TIMEOUT 180)
	add_test(NAME gargantuan_lifecycle_studio COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneLifecycleStudio.py" --engine $<TARGET_FILE:gargantuan>
		--project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
	set_tests_properties(gargantuan_lifecycle_studio PROPERTIES LABELS "lifecycle;editor" TIMEOUT 90)

	set(LifecycleInputTest "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneMenuInput.py"
		--project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame" --engine $<TARGET_FILE:gargantuan>
		--packager $<TARGET_FILE:gargantuan_packager> --runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution)
	add_test(NAME gargantuan_lifecycle_replacements COMMAND ${LifecyclePlayerTest} --cycles 100)
	set_tests_properties(gargantuan_lifecycle_replacements PROPERTIES LABELS "lifecycle;packaging" TIMEOUT 180)

	if(GARGANTUAN_WITH_GNS)
		add_test(NAME gargantuan_lifecycle_two_players COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneMultiplayer.py" --packager $<TARGET_FILE:gargantuan_packager>
			--runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
			--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution
			--project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
		set_tests_properties(gargantuan_lifecycle_two_players PROPERTIES LABELS "lifecycle;network;packaging" TIMEOUT 100)
		if(TARGET gargantuan_spatial_construction_integration_tests)
			add_test(NAME gargantuan_lifecycle_spatial_session COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneSpatialSession.py" --fixture $<TARGET_FILE:gargantuan_spatial_construction_integration_tests>
				--packager $<TARGET_FILE:gargantuan_packager> --player-runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
				--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution)
			set_tests_properties(gargantuan_lifecycle_spatial_session PROPERTIES LABELS "lifecycle;network;spatial;packaging" TIMEOUT 120)
			if(WIN32 AND GARGANTUAN_WITH_LOCAL_SQLITE)
				add_custom_target(gargantuan_authenticated_spatial_gns_fixture
					DEPENDS gargantuan_spatial_construction_integration_tests gargantuan_packager
						gargantuan_runtime_distribution gargantuan_server_runtime_distribution)
				add_test(NAME gargantuan_authenticated_spatial_gns COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
					"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneAuthenticatedSpatial.py" loopback
					--fixture $<TARGET_FILE:gargantuan_spatial_construction_integration_tests>
					--packager $<TARGET_FILE:gargantuan_packager>
					--player-runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
					--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution)
				set_tests_properties(gargantuan_authenticated_spatial_gns PROPERTIES
					LABELS "spatial;network;security;gns;packaging;installed" TIMEOUT 360 RUN_SERIAL TRUE)
				add_custom_target(gargantuan_private_server_snapshot_fixture
					DEPENDS gargantuan_authenticated_spatial_gns_fixture gargantuan_private_server_snapshot_tests)
				add_test(NAME gargantuan_private_server_snapshot_long_profile COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
					"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandalonePrivateServerSnapshot.py"
					--fixture $<TARGET_FILE:gargantuan_spatial_construction_integration_tests>
					--packager $<TARGET_FILE:gargantuan_packager>
					--player-runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
					--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution
					--probe $<TARGET_FILE:gargantuan_private_server_snapshot_tests>)
				set_tests_properties(gargantuan_private_server_snapshot_long_profile PROPERTIES
					LABELS "lifecycle;packaging;installed;longpath" TIMEOUT 180 RUN_SERIAL TRUE)
				add_test(NAME gargantuan_authenticated_spatial_controller COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
					-m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_authenticated_spatial_controller.py")
				set_tests_properties(gargantuan_authenticated_spatial_controller PROPERTIES LABELS "spatial;qualification;tooling" TIMEOUT 30)
				add_test(NAME gargantuan_installed_spatial_physical_controller COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
					"${CMAKE_CURRENT_SOURCE_DIR}/tests/ControllerTests.py" spatial)
				set_tests_properties(gargantuan_installed_spatial_physical_controller PROPERTIES LABELS "spatial;qualification;tooling" TIMEOUT 30)
			endif()
		endif()
	endif()
	if(GARGANTUAN_WITH_LOCAL_SQLITE)
		add_test(NAME gargantuan_lifecycle_construction_yard COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneConstructionYard.py" --packager $<TARGET_FILE:gargantuan_packager>
			--runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution --engine $<TARGET_FILE:gargantuan>)
		set_tests_properties(gargantuan_lifecycle_construction_yard PROPERTIES LABELS "lifecycle;spatial;persistence;packaging" TIMEOUT 180)
	endif()
	set_tests_properties(gargantuan_lifecycle_offline_package PROPERTIES LABELS "lifecycle;packaging;headless" TIMEOUT 240)

	if(GARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE)
		add_test(NAME gargantuan_lifecycle_packaged_audio COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandalonePackageAudio.py" --engine $<TARGET_FILE:gargantuan>
			--packager $<TARGET_FILE:gargantuan_packager> --runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
			--project "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
		set_tests_properties(gargantuan_lifecycle_packaged_audio PROPERTIES LABELS "lifecycle;audio;packaging" TIMEOUT 90)
		add_test(NAME gargantuan_lifecycle_viewport_input COMMAND ${LifecycleInputTest})
		set_tests_properties(gargantuan_lifecycle_viewport_input PROPERTIES LABELS "lifecycle;graphics;editor" TIMEOUT 90)
		if(WIN32)
			if(GARGANTUAN_WITH_LOCAL_SQLITE)
				add_test(NAME gargantuan_lifecycle_yard_menu COMMAND "${GARGANTUAN_LIFECYCLE_TEST_PYTHON}" -B
					"${CMAKE_CURRENT_SOURCE_DIR}/tests/StandaloneConstructionYard.py" --authored-menu --packager $<TARGET_FILE:gargantuan_packager>
					--runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution --engine $<TARGET_FILE:gargantuan>)
				set_tests_properties(gargantuan_lifecycle_yard_menu PROPERTIES LABELS "lifecycle;graphics;spatial;persistence;packaging" TIMEOUT 150)
			endif()
			add_test(NAME gargantuan_lifecycle_window_input COMMAND ${LifecycleInputTest} --installed)
			set_tests_properties(gargantuan_lifecycle_window_input PROPERTIES LABELS "lifecycle;graphics;packaging" TIMEOUT 90)
		endif()
		add_test(NAME gargantuan_lifecycle_graphical_package COMMAND ${LifecyclePlayerTest} --graphical)
		set_tests_properties(gargantuan_lifecycle_graphical_package PROPERTIES LABELS "lifecycle;packaging;graphical" TIMEOUT 240)
	endif()
endif()

add_test(NAME gargantuan_first_complete_game_package_smoke
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_PACKAGER=$<TARGET_FILE:gargantuan_packager>
		-DGARGANTUAN_PROJECT_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame
		-DGARGANTUAN_PACKAGE_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/package-tests
		-DGARGANTUAN_RUN_GRAPHICAL_SMOKE=$<BOOL:${GARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE}>
		-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/FirstCompleteGamePackageTests.cmake
)
set_tests_properties(gargantuan_first_complete_game_package_smoke PROPERTIES
	LABELS "packaging;game;runtime;interaction;relocation;headless" TIMEOUT 180
)
add_test(NAME gargantuan_dedicated_server_package_smoke
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_PACKAGER=$<TARGET_FILE:gargantuan_packager>
		-DGARGANTUAN_SERVER_RUNTIME_DISTRIBUTION=$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution
		-DGARGANTUAN_PROJECT_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame
		-DGARGANTUAN_PACKAGE_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/package-tests
		-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/DedicatedServerPackageTests.cmake
)
set_tests_properties(gargantuan_dedicated_server_package_smoke PROPERTIES
	LABELS "packaging;server;runtime;lifecycle;security;headless" TIMEOUT 180
)
add_test(NAME gargantuan_gas_package_input
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_PACKAGER=$<TARGET_FILE:gargantuan_packager>
		-DGARGANTUAN_RUNTIME_DISTRIBUTION=$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
		-DGARGANTUAN_SERVER_RUNTIME_DISTRIBUTION=$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution
		-DGARGANTUAN_PROJECT_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame
		-DGARGANTUAN_PACKAGE_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/package-tests
		-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/GasPackageInputTests.cmake
)
set_tests_properties(gargantuan_gas_package_input PROPERTIES LABELS "persistence;packaging" TIMEOUT 300)
