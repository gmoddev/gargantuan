if(GARGANTUAN_WITH_GNS)
	add_executable(gargantuan_real_transport_tests "tests/GameNetworkingSocketsTransportTests.cpp")
	add_executable(gargantuan_gns_service_fairness_tests "tests/GnsServiceFairnessTests.cpp")
	# Investigation-only executable: retain the explicit target, not an ALL build.
	add_executable(gargantuan_gns_service_reproducer EXCLUDE_FROM_ALL "tests/GnsServiceStarvationReproducer.cpp")
	target_compile_features(gargantuan_gns_service_reproducer PRIVATE cxx_std_17)
	target_link_libraries(gargantuan_gns_service_reproducer PRIVATE GameNetworkingSockets::static)
	target_compile_features(gargantuan_gns_service_fairness_tests PRIVATE cxx_std_17)
	target_link_libraries(gargantuan_gns_service_fairness_tests PRIVATE GameNetworkingSockets::static)
	target_include_directories(gargantuan_gns_service_fairness_tests PRIVATE
		"${CMAKE_CURRENT_BINARY_DIR}"
		"${gamenetworkingsockets_SOURCE_DIR}/src/steamnetworkingsockets"
		$<TARGET_PROPERTY:GameNetworkingSockets_s,INCLUDE_DIRECTORIES>)
	target_compile_definitions(gargantuan_gns_service_fairness_tests PRIVATE
		$<TARGET_PROPERTY:GameNetworkingSockets_s,COMPILE_DEFINITIONS>)
	if(MSVC)
		target_compile_options(gargantuan_gns_service_fairness_tests PRIVATE $<IF:$<CONFIG:Debug>,/GR,/GR->)
	endif()
	add_test(NAME gargantuan_gns_service_fairness COMMAND gargantuan_gns_service_fairness_tests)
	if(GARGANTUAN_NATIVE_EGRESS_TEST_HOOKS AND WIN32)
		add_executable(gargantuan_gns_native_pending_ownership_tests "tests/GnsNativePendingOwnershipTests.cpp")
		target_compile_features(gargantuan_gns_native_pending_ownership_tests PRIVATE cxx_std_17)
		target_link_libraries(gargantuan_gns_native_pending_ownership_tests PRIVATE GameNetworkingSockets::static)
		target_include_directories(gargantuan_gns_native_pending_ownership_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/cmake/gns"
			"${gamenetworkingsockets_SOURCE_DIR}/src/steamnetworkingsockets"
			$<TARGET_PROPERTY:GameNetworkingSockets_s,INCLUDE_DIRECTORIES>)
		target_compile_definitions(gargantuan_gns_native_pending_ownership_tests PRIVATE
			$<TARGET_PROPERTY:GameNetworkingSockets_s,COMPILE_DEFINITIONS>)
		if(MSVC)
			target_compile_options(gargantuan_gns_native_pending_ownership_tests PRIVATE $<IF:$<CONFIG:Debug>,/GR,/GR->)
		endif()
		add_test(NAME gargantuan_gns_native_pending_ownership COMMAND gargantuan_gns_native_pending_ownership_tests)
		set_tests_properties(gargantuan_gns_native_pending_ownership PROPERTIES TIMEOUT 30 LABELS "network;qualification;native-egress")
		add_executable(gargantuan_gns_native_egress_worker_tests "tests/GnsNativeEgressWorkerTests.cpp")
		target_compile_features(gargantuan_gns_native_egress_worker_tests PRIVATE cxx_std_17)
		target_link_libraries(gargantuan_gns_native_egress_worker_tests PRIVATE GameNetworkingSockets::static)
		target_include_directories(gargantuan_gns_native_egress_worker_tests PRIVATE
			"${CMAKE_CURRENT_BINARY_DIR}"
			"${CMAKE_CURRENT_SOURCE_DIR}/cmake/gns"
			"${gamenetworkingsockets_SOURCE_DIR}/src/steamnetworkingsockets"
			$<TARGET_PROPERTY:GameNetworkingSockets_s,INCLUDE_DIRECTORIES>)
		target_compile_definitions(gargantuan_gns_native_egress_worker_tests PRIVATE
			$<TARGET_PROPERTY:GameNetworkingSockets_s,COMPILE_DEFINITIONS>)
		if(MSVC)
			target_compile_options(gargantuan_gns_native_egress_worker_tests PRIVATE $<IF:$<CONFIG:Debug>,/GR,/GR->)
		endif()
		add_test(NAME gargantuan_gns_native_egress_worker COMMAND gargantuan_gns_native_egress_worker_tests)
		set_tests_properties(gargantuan_gns_native_egress_worker PROPERTIES TIMEOUT 30 LABELS "network;qualification;native-egress")
	endif()

	add_executable(gargantuan_gns_capacity_benchmark "tests/GnsCapacityBenchmark.cpp")
	target_compile_features(gargantuan_gns_capacity_benchmark PRIVATE cxx_std_23)
	target_link_libraries(gargantuan_gns_capacity_benchmark PRIVATE gargantuan_core GameNetworkingSockets::static)
	target_link_libraries(gargantuan_real_transport_tests PRIVATE
		gargantuan_core
		gargantuan_gns_transport
	)

	add_executable(gargantuan_remote_real_transport_tests "tests/RemoteGnsTests.cpp")
	target_link_libraries(gargantuan_remote_real_transport_tests PRIVATE
		gargantuan_core
		gargantuan_gns_transport
	)
	add_executable(gargantuan_character_real_transport_tests "tests/CharacterNetworkGnsTests.cpp")
	target_link_libraries(gargantuan_character_real_transport_tests PRIVATE
		gargantuan_core
		gargantuan_gns_transport
	)
	add_executable(gargantuan_game_session_real_transport_tests "tests/GameSessionGnsTests.cpp")
	add_executable(gargantuan_gns_server_identity_tests "tests/GnsServerIdentityTests.cpp")
	target_link_libraries(gargantuan_gns_server_identity_tests PRIVATE
		gargantuan_core gargantuan_gns_transport)
	# Manual physical Phase 1 probe. Only its socket-free self-test is CTest.

	add_executable(gargantuan_physical_gns_funding_probe "tests/PhysicalGnsFundingProbe.cpp")
	target_link_libraries(gargantuan_physical_gns_funding_probe PRIVATE gargantuan_core gargantuan_gns_transport)
	set(GARGANTUAN_PROBE_SOURCE "unlabelled-source-see-external-manifest" CACHE STRING
		"Physical probe source identity, confirmed by the staging manifest")
	target_compile_definitions(gargantuan_physical_gns_funding_probe PRIVATE
		GARGANTUAN_PROBE_SOURCE="${GARGANTUAN_PROBE_SOURCE}")
	foreach(GARGANTUAN_PROBE_MODULE IN LISTS GARGANTUAN_RUNTIME_LUAU_MODULES)
		add_custom_command(TARGET gargantuan_physical_gns_funding_probe POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:gargantuan_physical_gns_funding_probe>/runtime"
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/runtime/${GARGANTUAN_PROBE_MODULE}"
				"$<TARGET_FILE_DIR:gargantuan_physical_gns_funding_probe>/runtime/${GARGANTUAN_PROBE_MODULE}"
		)
	endforeach()
	target_link_libraries(gargantuan_game_session_real_transport_tests PRIVATE
		gargantuan_core
		gargantuan_gns_transport
	)
	target_compile_definitions(gargantuan_game_session_real_transport_tests PRIVATE
		GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
	)
endif()
