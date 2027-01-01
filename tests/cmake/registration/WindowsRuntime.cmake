if(WIN32)
	add_custom_target(gargantuan_stage_sdl_runtime
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"$<TARGET_FILE:SDL3::SDL3>"
			"$<TARGET_FILE_DIR:gargantuan>"
		COMMAND ${CMAKE_COMMAND} -E copy_directory
			"${CMAKE_CURRENT_BINARY_DIR}/runtime"
			"$<TARGET_FILE_DIR:gargantuan>/runtime"
		COMMENT "Staging the shared SDL3 and Luau runtimes once for Windows executables"
		VERBATIM
	)

	set(GARGANTUAN_SDL_RUNTIME_TARGETS
		gargantuan
		gargantuan_prepared_texture_artifact_tests
		gargantuan_prepared_texture_publisher_tests
		gargantuan_prepared_texture_asset_tests
		gargantuan_renderer_prepared_texture_tests
		gargantuan_renderer_prepared_texture_codectests
		gargantuan_spatial_construction_integration_tests
		gargantuan_world_coordinates_tests
		gargantuan_ember_coordinates_tests
		gargantuan_foundation_tests
		gargantuan_instance_tests
		gargantuan_instance_benchmark
		gargantuan_instance_allocation_benchmark
		gargantuan_runtime_package_crypto_tests
		gargantuan_gas_document_tests
		gargantuan_gas_authoring_tests
		gargantuan_prepared_property_tests
		gargantuan_concrete_property_default_tests
		gargantuan_asset_foundation_tests
		gargantuan_asset_foundation_benchmark
		gargantuan_animation_foundation_tests
		gargantuan_animation_preview_editorhost_tests
		gargantuan_character_composition_inspection_tests
		gargantuan_attachment_mesh_tests
		gargantuan_character_authoring_editorhost_tests
		gargantuan_animation_foundation_benchmark
		gargantuan_audio_foundation_tests
		gargantuan_audio_foundation_benchmark
		gargantuan_renderer_publication_tests
		gargantuan_environment_lighting_benchmark
		gargantuan_prerun_bootstrap_tests
		gargantuan_prerun_editor_host_tests
		gargantuan_replicated_storage_tests
		gargantuan_replicated_storage_editor_host_tests
		gargantuan_replicated_storage_session_tests
		gargantuan_attributes_tags_profile
		gargantuan_physics_backend_tests
		gargantuan_fluid_forces_tests
		gargantuan_water_surface_tests
		gargantuan_physics_quality_tests
		gargantuan_mechanical_vehicle_tests
		gargantuan_mechanical_replication_tests
		gargantuan_sample_control_lifecycle_tests
		gargantuan_articulated_cable_tests
		gargantuan_runtime6_readback_fault_tests
		gargantuan_runtime6_dirty_insert_fault_tests
		gargantuan_runtime6_physics_listener_probe
		gargantuan_physics_query_benchmark
		gargantuan_physics_activation_benchmark
		gargantuan_soft_body_physics_tests
		gargantuan_soft_body_physics_benchmark
		gargantuan_engine_frame_tests
		gargantuan_runtime_scheduling_tests
		gargantuan_platform_input_boundary_tests
		gargantuan_player_runtime_tests
		gargantuan_input_action_tests
		gargantuan_script_document_binding_tests
		gargantuan_root_debug_vm_tests
		gargantuan_input_action_benchmark
		gargantuan_interaction_foundation_tests
		gargantuan_interaction_foundation_benchmark
		gargantuan_entitlement_service_tests
		gargantuan_persistence_runtime_tests
		gargantuan_local_persistence_provider_tests
		gargantuan_entitlement_provider_benchmark
		gargantuan_gui_foundation_tests
		gargantuan_reactive_foundation_tests
		gargantuan_reactive_instance_tests
		gargantuan_reactive_collection_tests
		gargantuan_reactive_animation_tests
		gargantuan_reactive_animation_benchmarks
		gargantuan_reactive_collection_benchmarks
		gargantuan_reactive_interface_benchmarks
		gargantuan_reactive_benchmarks
		gargantuan_easing_curves_tests
		gargantuan_viewport_frame_tests
		gargantuan_first_complete_game_tests
		gargantuan_packaging_tests
		gargantuan_packaging_editor_host_tests
		gargantuan_packaging_benchmark
		gargantuan_qualified_scale_package
		gargantuan_gui_foundation_benchmark
		gargantuan_networking_contract_tests
		gargantuan_simulated_transport_tests
		gargantuan_scheduler_contract_tests
		gargantuan_replication_tests
		gargantuan_remote_tests
		gargantuan_remote_luau_tests
		gargantuan_runtime6_luau_mutation_benchmark
		gargantuan_character_networking_tests
		gargantuan_game_session_tests
		gargantuan_gameplay_allocation_workload
		gargantuan_gameplay_sample_tests
		gargantuan_gameplay_input_tests
		gargantuan_gameplay_pose_tests
		gargantuan_character_networking_benchmark
		gargantuan_content_availability_tests
		gargantuan_content_coarse_policy_tests
		gargantuan_residency_demand_policy_tests
		gargantuan_residency_demand_integration_tests
		gargantuan_residency_demand_benchmark
		gargantuan_residency_demand_startup_tests
		gargantuan_residency_streaming_scenario_tests
		gargantuan_residency_spatial_metadata_tests
		gargantuan_streaming_diagnostics_tests
		gargantuan_package_spatial_metadata_tests
		gargantuan_cross_foundation_streaming_tests
		gargantuan_cross_foundation_independent_bounds_tests
		gargantuan_cross_foundation_independent_consumer_tests
		gargantuan_cross_foundation_independent_performance_tests
		gargantuan_cross_foundation_independent_lifecycle_tests
		gargantuan_cross_foundation_independent_authoring_tests
		gargantuan_mesh_geometry_relevance_tests
		gargantuan_content_ownership_tests
		gargantuan_content_availability_benchmark
		gargantuan_game_session_benchmark
		gargantuan_replication_benchmark
		gargantuan_remote_benchmark
	)
	if(GARGANTUAN_BUILD_SERIALIZATION_BENCHMARKS)
		list(APPEND GARGANTUAN_SDL_RUNTIME_TARGETS gargantuan_serialization_benchmark gargantuan_gas_benchmark_profile)
	endif()
	if(GARGANTUAN_WITH_GNS)
		list(APPEND GARGANTUAN_SDL_RUNTIME_TARGETS
			gargantuan_real_transport_tests
			gargantuan_remote_real_transport_tests
			gargantuan_character_real_transport_tests
			gargantuan_game_session_real_transport_tests
			gargantuan_gns_server_identity_tests
			gargantuan_physical_gns_funding_probe
		)
		set(GARGANTUAN_PROTOBUF_RUNTIMES "")
		if(TARGET protobuf::libprotobuf)
			list(APPEND GARGANTUAN_PROTOBUF_RUNTIMES "$<TARGET_FILE:protobuf::libprotobuf>")
		elseif(DEFINED Protobuf_DIR)
			get_filename_component(GARGANTUAN_PROTOBUF_PACKAGE_ROOT "${Protobuf_DIR}/../.." ABSOLUTE)
			if(EXISTS "${GARGANTUAN_PROTOBUF_PACKAGE_ROOT}/bin/libprotobuf.dll")
				list(APPEND GARGANTUAN_PROTOBUF_RUNTIMES "${GARGANTUAN_PROTOBUF_PACKAGE_ROOT}/bin/libprotobuf.dll")
			endif()
			if(EXISTS "${GARGANTUAN_PROTOBUF_PACKAGE_ROOT}/debug/bin/libprotobufd.dll")
				list(APPEND GARGANTUAN_PROTOBUF_RUNTIMES "${GARGANTUAN_PROTOBUF_PACKAGE_ROOT}/debug/bin/libprotobufd.dll")
			endif()
		endif()
		foreach(GARGANTUAN_PROTOBUF_RUNTIME IN LISTS GARGANTUAN_PROTOBUF_RUNTIMES)
			add_custom_command(TARGET gargantuan_gameplay_sample_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_gameplay_sample_tests>"
			)
			add_custom_command(TARGET gargantuan_game_session_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_game_session_tests>"
			)
			add_custom_command(TARGET gargantuan_gns_capacity_benchmark POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_gns_capacity_benchmark>"
			)
			add_custom_command(TARGET gargantuan_game_session_real_transport_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_game_session_real_transport_tests>"
			)
			add_custom_command(TARGET gargantuan_gns_server_identity_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_gns_server_identity_tests>"
			)
			add_custom_command(TARGET gargantuan_physical_gns_funding_probe POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_physical_gns_funding_probe>"
			)
			add_custom_command(TARGET gargantuan_real_transport_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_real_transport_tests>"
			)
			add_custom_command(TARGET gargantuan_remote_real_transport_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_remote_real_transport_tests>"
			)
			add_custom_command(TARGET gargantuan_character_real_transport_tests POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${GARGANTUAN_PROTOBUF_RUNTIME}"
					"$<TARGET_FILE_DIR:gargantuan_character_real_transport_tests>"
			)
		endforeach()
	endif()
	if(GARGANTUAN_BUILD_RENDERER_BENCHMARKS)
		list(APPEND GARGANTUAN_SDL_RUNTIME_TARGETS
			gargantuan_renderer_texture_corpus_assessment
			gargantuan_renderer_prepared_texture_gputests
			gargantuan_renderer_alpha_coverage_cache_gpu_tests
			gargantuan_surface_variation_gpu_tests
			gargantuan_water_surface_gpu_tests
			gargantuan_renderer_benchmark
			gargantuan_renderer_foundation2_benchmark
			gargantuan_runtime_foundation6_benchmark
			gargantuan_renderer_foundation2_gpu_benchmark
			gargantuan_first_complete_game_gpu_tests
			gargantuan_editor_viewport_smoke
			gargantuan_ibl_gpu_tests
			gargantuan_renderer_depth_tests
			gargantuan_editor_viewport_presentation_benchmark
		)
	endif()
	if(GARGANTUAN_WITH_FILAMENT)
		list(APPEND GARGANTUAN_SDL_RUNTIME_TARGETS gargantuan_filament_renderer_tests)
	endif()

	foreach(GARGANTUAN_SDL_RUNTIME_TARGET IN LISTS GARGANTUAN_SDL_RUNTIME_TARGETS)
		add_dependencies(${GARGANTUAN_SDL_RUNTIME_TARGET} gargantuan_stage_sdl_runtime)
	endforeach()
endif()
