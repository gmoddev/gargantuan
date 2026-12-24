if(GARGANTUAN_WITH_GNS)
	add_test(NAME gargantuan_real_transport COMMAND gargantuan_real_transport_tests)
	add_test(NAME gargantuan_gns_failed_send_retry_safety COMMAND gargantuan_real_transport_tests --ack-retry-safety)
	set_tests_properties(gargantuan_gns_failed_send_retry_safety
		PROPERTIES LABELS "networking;optional;sanitizer-safety" TIMEOUT 45 RUN_SERIAL TRUE)
	add_test(NAME gargantuan_gns_funded_ack COMMAND gargantuan_real_transport_tests --ack-cycle-funded-hybrid 1348 --non-realtime)
	add_test(NAME gargantuan_gns_funded_ack_compatibility COMMAND gargantuan_real_transport_tests --ack-funded-compatibility-hybrid --non-realtime)
	add_test(NAME gargantuan_gns_funded_ack_four_grant_hybrid COMMAND gargantuan_real_transport_tests --ack-funded-four-grant-hybrid --non-realtime)
	set_tests_properties(gargantuan_gns_funded_ack gargantuan_gns_funded_ack_compatibility
		gargantuan_gns_funded_ack_four_grant_hybrid PROPERTIES LABELS "networking;optional;f1;funded-ack" TIMEOUT 60 RUN_SERIAL TRUE)

	add_test(NAME gargantuan_four_grant_contract COMMAND gargantuan_real_transport_tests --four-grant-contract)
	set_tests_properties(gargantuan_four_grant_contract PROPERTIES LABELS "networking;optional;contract" TIMEOUT 10)
	# Actual pinned 5/20-second control paths: one control/funded pair, not
	# repeated in each workload fixture or the sanitizer timing matrix.
	add_test(NAME gargantuan_gns_funded_ack_stats COMMAND gargantuan_real_transport_tests --ack-stats-boundary --non-realtime)
	set_tests_properties(gargantuan_gns_funded_ack_stats
		PROPERTIES LABELS "networking;optional;funded-ack" TIMEOUT 100 RUN_SERIAL TRUE)
	add_test(NAME gargantuan_hybrid_packet_tail COMMAND gargantuan_real_transport_tests --packet-tail-hybrid --non-realtime)
	# Standard releases qualify D03; --four-grant remains an explicit legacy probe.
	add_test(NAME gargantuan_hybrid_four_grant COMMAND gargantuan_real_transport_tests --four-grant-hybrid --non-realtime)
	add_test(NAME gargantuan_f1_four_grant_sanitizer_safety
		COMMAND gargantuan_real_transport_tests --four-grant-sanitizer-safety)
	add_test(NAME gargantuan_hybrid_mixed_traffic COMMAND gargantuan_real_transport_tests --mixed-traffic-hybrid --non-realtime)
	set_tests_properties(gargantuan_hybrid_packet_tail gargantuan_hybrid_four_grant
		gargantuan_f1_four_grant_sanitizer_safety gargantuan_hybrid_mixed_traffic
		PROPERTIES LABELS "networking;optional;f1" TIMEOUT 30 RUN_SERIAL TRUE)

	add_test(NAME gargantuan_pooled_service_source_contract
		COMMAND ${CMAKE_COMMAND}
			"-DGnsRoot=${gamenetworkingsockets_SOURCE_DIR}"
			"-DGargantuanRoot=${CMAKE_CURRENT_SOURCE_DIR}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/PooledServiceSourceChecks.cmake")
	set_tests_properties(gargantuan_pooled_service_source_contract
		PROPERTIES LABELS "networking;optional" TIMEOUT 10)
	add_test(NAME gargantuan_gns_observe_source_contract
		COMMAND ${CMAKE_COMMAND}
			"-DGargantuanRoot=${CMAKE_CURRENT_SOURCE_DIR}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/GnsObserveSourceChecks.cmake")
	set_tests_properties(gargantuan_gns_observe_source_contract
		PROPERTIES LABELS "networking;optional;f1" TIMEOUT 10)

	add_test(NAME gargantuan_remote_real_transport COMMAND gargantuan_remote_real_transport_tests)
	add_test(NAME gargantuan_character_real_transport COMMAND gargantuan_character_real_transport_tests)
	add_test(NAME gargantuan_game_session_real_transport COMMAND gargantuan_game_session_real_transport_tests)
	if(WIN32)
		add_test(NAME gargantuan_gns_server_identity
			COMMAND powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass
				-File "${CMAKE_CURRENT_SOURCE_DIR}/tests/GnsServerIdentityTests.ps1"
				-Executable "$<TARGET_FILE:gargantuan_gns_server_identity_tests>")
		set_tests_properties(gargantuan_gns_server_identity PROPERTIES
			LABELS "networking;transport;identity" TIMEOUT 60 RUN_SERIAL TRUE)
	endif()

	add_test(NAME gargantuan_pooled_feedback_refresh
		COMMAND gargantuan_game_session_real_transport_tests --pooled-feedback-refresh)
	set_tests_properties(gargantuan_pooled_feedback_refresh PROPERTIES
		LABELS "networking;transport;optional;pooled;feedback" TIMEOUT 180 RUN_SERIAL TRUE)
	add_test(NAME gargantuan_physical_gns_probe_self_test COMMAND gargantuan_physical_gns_funding_probe --self-test)
	add_test(NAME gargantuan_physical_gns_probe_invalid_arguments COMMAND gargantuan_physical_gns_funding_probe server 10.253.3.2 39450 3)
	set_tests_properties(gargantuan_physical_gns_probe_self_test gargantuan_physical_gns_probe_invalid_arguments
		PROPERTIES LABELS "networking;headless;optional" TIMEOUT 10)
	set_tests_properties(gargantuan_physical_gns_probe_invalid_arguments PROPERTIES WILL_FAIL TRUE)

	if(WIN32)
		add_executable(gargantuan_managed_server_host_tests "tests/ManagedServerHostTests.cpp")
		target_compile_features(gargantuan_managed_server_host_tests PRIVATE cxx_std_23)
		target_include_directories(gargantuan_managed_server_host_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_link_libraries(gargantuan_managed_server_host_tests PRIVATE
			gargantuan_server_host gargantuan_core ${CMAKE_DL_LIBS})
		add_dependencies(gargantuan_managed_server_host_tests gargantuan_server_runtime_distribution)
		add_test(NAME gargantuan_managed_server_host
			COMMAND powershell.exe -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass
				-File "${CMAKE_CURRENT_SOURCE_DIR}/tests/ManagedServerHostTests.ps1"
				-Packager "$<TARGET_FILE:gargantuan_packager>"
				-ServerRuntimeDistribution "$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution"
				-ProjectRoot "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
				-ManagedHostTests "$<TARGET_FILE:gargantuan_managed_server_host_tests>"
		)
		set_tests_properties(gargantuan_managed_server_host PROPERTIES
			LABELS "networking;transport;packaging;managed;optional" TIMEOUT 120 RUN_SERIAL TRUE)
		add_test(NAME gargantuan_packaged_game_session
			COMMAND powershell.exe -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass
				-File "${CMAKE_CURRENT_SOURCE_DIR}/tests/PackagedGameSession.ps1"
				-Packager "$<TARGET_FILE:gargantuan_packager>"
				-PlayerRuntimeDistribution "$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution"
				-ServerRuntimeDistribution "$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution"
				-ProjectRoot "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
				-GraphicalClient $<IF:$<BOOL:${GARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE}>,ON,OFF>
		)
		set_tests_properties(gargantuan_packaged_game_session PROPERTIES
			LABELS "networking;transport;packaging;optional" TIMEOUT 60 RUN_SERIAL TRUE
		)
	endif()
	set_tests_properties(gargantuan_real_transport gargantuan_remote_real_transport
		gargantuan_character_real_transport gargantuan_game_session_real_transport PROPERTIES
		LABELS "networking;transport;optional" TIMEOUT 180
	)
endif()
