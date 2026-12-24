add_executable(gargantuan_qualified_scale_package "tests/QualifiedScalePackage.cpp")
add_executable(gargantuan_workload_timing_evidence_tests "tests/WorkloadTimingEvidenceTests.cpp")
target_compile_features(gargantuan_workload_timing_evidence_tests PRIVATE cxx_std_20)
add_test(NAME gargantuan_workload_timing_evidence COMMAND gargantuan_workload_timing_evidence_tests)
target_link_libraries(gargantuan_qualified_scale_package PRIVATE gargantuan_core nlohmann_json)
target_compile_definitions(gargantuan_qualified_scale_package PRIVATE
	GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
	GARGANTUAN_QUALIFIED_SCALE_FIXTURE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/Foundation3LQualifiedScale"
)
add_dependencies(gargantuan_qualified_scale_package
	gargantuan_runtime_distribution gargantuan_server_runtime_distribution)
add_test(NAME gargantuan_qualified_scale_fixture
	COMMAND gargantuan_qualified_scale_package --verify-fixture)
set_tests_properties(gargantuan_qualified_scale_fixture PROPERTIES
	LABELS "content;package;foundation3l" TIMEOUT 120)

if(WIN32)
	find_program(GARGANTUAN_PWSH_EXECUTABLE NAMES pwsh)
	find_program(GARGANTUAN_GO_EXECUTABLE NAMES go)
	if(GARGANTUAN_PWSH_EXECUTABLE)
		add_test(NAME gargantuan_physical_game_session_farm_pipe_drain
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalFarmPipeDrainTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_evidence
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_cleanup
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmCleanupTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_endpoint
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmEndpointTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_manifest
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/NewPhysicalGameSessionFarmManifestTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_reconciliation
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmReconcileTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_acceptance_observation
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmAcceptanceTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_logical_lifecycle
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmLifecycleTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_f1_evidence
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmF1Tests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_remote_ownership
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmRemoteOwnershipTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_analysis_inventory
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalFarmAnalysisInventoryTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_fairness_evidence
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/AdmissionFairnessEvidenceTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_recovery_evidence
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmRecoveryTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_causal_replay
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/RecoveryCausalEvidenceTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_preflight
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmPreflightTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_node_evidence
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmNodeEvidenceTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_node_resources
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalFarmNodeResourcesTests.ps1")
		add_test(NAME gargantuan_physical_game_session_farm_node_tls_generation
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tests/NewPhysicalGameSessionFarmNodeTlsTests.ps1")
		if(GARGANTUAN_GO_EXECUTABLE)
			add_test(NAME gargantuan_physical_game_session_farm_node
				COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/PhysicalGameSessionFarmNodeTests.ps1"
				-GoExecutable "${GARGANTUAN_GO_EXECUTABLE}")
		endif()
		add_test(NAME gargantuan_farm32_worker_capture_hook
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tools/physical-qualifier/tests/TestCaptureHooks.ps1"
			-HookPath "${CMAKE_CURRENT_SOURCE_DIR}/tools/physical-qualifier/worker/PktMonFarm32Capture.ps1"
			-Farm32)
		add_test(NAME gargantuan_farm32_client_capture_source
			COMMAND "${GARGANTUAN_PWSH_EXECUTABLE}" -NoProfile -File
			"${CMAKE_CURRENT_SOURCE_DIR}/tools/physical-qualifier/tests/TestDumpcapFarm32Capture.ps1")
	endif()
endif()
