if(GARGANTUAN_BUILD_RENDERER_BENCHMARKS)
	add_executable(gargantuan_renderer_benchmark "tests/RendererBenchmark.cpp")
	target_link_libraries(gargantuan_renderer_benchmark PRIVATE gargantuan_core)
	option(GARGANTUAN_BUILD_RENDERER_ALLOCATION_PROBE "Build opt-in renderer C++ allocation attribution executable" OFF)
	if(GARGANTUAN_BUILD_RENDERER_ALLOCATION_PROBE)
		add_executable(gargantuan_renderer_allocation_benchmark
			"tests/RendererBenchmark.cpp" "tests/BenchmarkAllocationProbe.cpp")
		target_compile_definitions(gargantuan_renderer_allocation_benchmark PRIVATE
			GARGANTUAN_BENCHMARK_ALLOCATION_PROBE=1)
		target_link_libraries(gargantuan_renderer_allocation_benchmark PRIVATE gargantuan_core)
		add_executable(gargantuan_runtime6_allocation_benchmark
			"tests/RendererFoundation2Benchmark.cpp" "tests/BenchmarkAllocationProbe.cpp")
		target_compile_definitions(gargantuan_runtime6_allocation_benchmark PRIVATE GARGANTUAN_RUNTIME6_ALLOCATION_PROBE=1)
		target_link_libraries(gargantuan_runtime6_allocation_benchmark PRIVATE gargantuan_core)
		add_executable(gargantuan_renderer_allocation_probe_tests
			"tests/BenchmarkAllocationProbe.cpp" "tests/BenchmarkAllocationProbeTests.cpp")
		target_compile_features(gargantuan_renderer_allocation_probe_tests PRIVATE cxx_std_17)
		add_test(NAME gargantuan_renderer_allocation_probe
			COMMAND gargantuan_renderer_allocation_probe_tests)
	endif()

	add_executable(gargantuan_renderer_foundation2_benchmark "tests/RendererFoundation2Benchmark.cpp")
	target_link_libraries(gargantuan_renderer_foundation2_benchmark PRIVATE gargantuan_core)
	add_executable(gargantuan_runtime_foundation6_benchmark "tests/RendererFoundation2Benchmark.cpp")
	target_link_libraries(gargantuan_runtime_foundation6_benchmark PRIVATE gargantuan_core)
	add_dependencies(gargantuan_runtime_foundation6_benchmark gargantuan_shaders)
	add_test(NAME gargantuan_runtime_foundation6_smoke COMMAND gargantuan_runtime_foundation6_benchmark
		1 --count=1000 --density-matrix --group-width=256 --split-construction --diagnostic-marks)
	add_test(NAME gargantuan_runtime6_live_render_headless_smoke
		COMMAND gargantuan_runtime_foundation6_benchmark
			3 --count=1000 --changes=1000 --draw-backend=headless)
	set_tests_properties(gargantuan_runtime6_live_render_headless_smoke PROPERTIES
		LABELS "renderer;runtime;headless" TIMEOUT 120)
	add_test(NAME gargantuan_runtime6_live_render_invalid_backend
		COMMAND gargantuan_runtime_foundation6_benchmark 1 --count=1 --draw-backend=invalid)
	add_test(NAME gargantuan_runtime6_live_render_missing_backend
		COMMAND gargantuan_runtime_foundation6_benchmark 1 --count=1 --draw-backend=)
	add_test(NAME gargantuan_runtime6_live_render_invalid_instancing
		COMMAND gargantuan_runtime_foundation6_benchmark 1 --count=1 --draw-instancing=contiguous)
	set_tests_properties(gargantuan_runtime6_live_render_invalid_backend
		gargantuan_runtime6_live_render_missing_backend
		gargantuan_runtime6_live_render_invalid_instancing PROPERTIES
		WILL_FAIL TRUE LABELS "renderer;runtime;argument-rejection" TIMEOUT 20)

	add_executable(gargantuan_runtime6_extraction_alternatives "tests/Runtime6ExtractionAlternativesProbe.cpp")
	target_link_libraries(gargantuan_runtime6_extraction_alternatives PRIVATE gargantuan_core)
	add_test(NAME gargantuan_runtime6_extraction_alternatives COMMAND gargantuan_runtime6_extraction_alternatives
		128 32 2 random 1)
	add_executable(gargantuan_runtime6_physics_sync_benchmark "tests/Runtime6PhysicsSyncBenchmark.cpp")
	target_link_libraries(gargantuan_runtime6_physics_sync_benchmark PRIVATE gargantuan_core)
	add_test(NAME gargantuan_runtime6_physics_sync_smoke COMMAND gargantuan_runtime6_physics_sync_benchmark
		--static-count 128 --dynamic-count 16 --frames 3 --warmup 1 --control-density 0.25 --lifecycle-per-frame 1 --publication)
	add_executable(gargantuan_runtime6_realistic_publication_probe
		"tests/Runtime6RealisticPublicationProbe.cpp")
	target_link_libraries(gargantuan_runtime6_realistic_publication_probe PRIVATE gargantuan_core)
	add_test(NAME gargantuan_runtime6_realistic_publication_probe_smoke
		COMMAND gargantuan_runtime6_realistic_publication_probe
			--count=16 --changed=4 --frames=2 --mode=both)
	set_tests_properties(gargantuan_runtime6_realistic_publication_probe_smoke PROPERTIES
		LABELS "renderer;runtime;headless" TIMEOUT 120)
	add_test(NAME gargantuan_runtime6_realistic_publication_probe_quiet_smoke
		COMMAND gargantuan_runtime6_realistic_publication_probe
			--count=16 --changed=0 --frames=2 --mode=both)
	set_tests_properties(gargantuan_runtime6_realistic_publication_probe_quiet_smoke PROPERTIES
		LABELS "renderer;runtime;headless" TIMEOUT 120)

	add_executable(gargantuan_renderer_foundation2_gpu_benchmark "tests/RendererFoundation2GpuBenchmark.cpp")
	target_link_libraries(gargantuan_renderer_foundation2_gpu_benchmark PRIVATE gargantuan_core)
	add_dependencies(gargantuan_renderer_foundation2_gpu_benchmark gargantuan_shaders)
	add_executable(gargantuan_first_complete_game_gpu_tests "tests/FirstCompleteGameGpuTests.cpp")
	target_link_libraries(gargantuan_first_complete_game_gpu_tests PRIVATE gargantuan_core)
	target_compile_definitions(gargantuan_first_complete_game_gpu_tests PRIVATE
		GARGANTUAN_FIRST_COMPLETE_GAME_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame"
		GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT="$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution"
	)
	add_dependencies(gargantuan_first_complete_game_gpu_tests
		gargantuan_shaders gargantuan_packager gargantuan_runtime_distribution)

	add_executable(gargantuan_editor_viewport_smoke "tests/EditorViewportSmoke.cpp")
	add_executable(gargantuan_surface_variation_gpu_tests "tests/SurfaceVariationGpuTests.cpp")
	target_link_libraries(gargantuan_surface_variation_gpu_tests PRIVATE gargantuan_core)
	target_include_directories(gargantuan_surface_variation_gpu_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	add_dependencies(gargantuan_surface_variation_gpu_tests gargantuan_shaders)
	add_test(NAME gargantuan_surface_variation_gpu COMMAND gargantuan_surface_variation_gpu_tests)
	set_tests_properties(gargantuan_surface_variation_gpu PROPERTIES LABELS "renderer;materials;gpu" TIMEOUT 120)
	add_executable(gargantuan_water_surface_gpu_tests "tests/WaterSurfaceGpuTests.cpp")
	target_link_libraries(gargantuan_water_surface_gpu_tests PRIVATE gargantuan_core)
	target_compile_definitions(gargantuan_water_surface_gpu_tests PRIVATE
		GARGANTUAN_WATER_EXAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/assets/examples/water-harbor.luau")
	add_dependencies(gargantuan_water_surface_gpu_tests gargantuan_shaders)
	add_test(NAME gargantuan_water_surface_gpu COMMAND gargantuan_water_surface_gpu_tests)
	set_tests_properties(gargantuan_water_surface_gpu PROPERTIES LABELS "renderer;fluid;gpu" TIMEOUT 120)
	add_executable(gargantuan_renderer_alpha_coverage_cache_gpu_tests
		"tests/RendererAlphaCoverageCacheGpuTests.cpp" "tests/BenchmarkAllocationProbe.cpp")
	target_link_libraries(gargantuan_renderer_alpha_coverage_cache_gpu_tests PRIVATE gargantuan_core)
	target_include_directories(gargantuan_renderer_alpha_coverage_cache_gpu_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	add_test(NAME gargantuan_renderer_alpha_coverage_cache_gpu COMMAND gargantuan_renderer_alpha_coverage_cache_gpu_tests)
	set_tests_properties(gargantuan_renderer_alpha_coverage_cache_gpu PROPERTIES LABELS "renderer;assets;gpu" TIMEOUT 120)

	add_executable(gargantuan_ibl_gpu_tests "tests/ImageBasedLightingGpuTests.cpp")
	add_executable(gargantuan_reflection_probe_gpu_tests "tests/ReflectionProbeGpuTests.cpp")
	target_link_libraries(gargantuan_reflection_probe_gpu_tests PRIVATE gargantuan_core)
	add_dependencies(gargantuan_reflection_probe_gpu_tests gargantuan_shaders)
	add_executable(gargantuan_shadow_foundation5_gpu_tests "tests/ShadowFoundation5GpuTests.cpp")
	GargantuanAddCoreTest(shadow_visibility "tests/SDLShadowVisibilityTests.cpp"
		"renderer;shadow;cpu" TIMEOUT 120)
	target_link_libraries(gargantuan_shadow_foundation5_gpu_tests PRIVATE gargantuan_core)
	add_dependencies(gargantuan_shadow_foundation5_gpu_tests gargantuan_shaders)
	target_link_libraries(gargantuan_ibl_gpu_tests PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
	add_dependencies(gargantuan_ibl_gpu_tests gargantuan_shaders)

	add_executable(gargantuan_renderer_depth_tests "tests/RendererDepthTests.cpp")
	add_executable(gargantuan_renderer_geometry_lod_tests "tests/RendererGeometryLodTests.cpp")
	add_executable(gargantuan_renderer_temporal_state_tests "tests/RendererTemporalStateTests.cpp")
	target_include_directories(gargantuan_renderer_temporal_state_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	target_link_libraries(gargantuan_renderer_temporal_state_tests PRIVATE gargantuan_core)
	add_test(NAME gargantuan_renderer_temporal_state COMMAND gargantuan_renderer_temporal_state_tests)
	set_tests_properties(gargantuan_renderer_temporal_state PROPERTIES LABELS "renderer;temporal;cpu;lifecycle" TIMEOUT 60)
	add_executable(gargantuan_temporal_reconstruction_tests "tests/TemporalReconstructionTests.cpp")
	target_link_libraries(gargantuan_temporal_reconstruction_tests PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
	add_dependencies(gargantuan_temporal_reconstruction_tests gargantuan_shaders)
	add_executable(gargantuan_temporal_viewport_lifecycle_tests "tests/TemporalViewportLifecycleTests.cpp")
	target_link_libraries(gargantuan_temporal_viewport_lifecycle_tests PRIVATE gargantuan_core)
	add_dependencies(gargantuan_temporal_viewport_lifecycle_tests gargantuan_shaders)
	add_executable(gargantuan_temporal_representation_tests "tests/TemporalRepresentationTests.cpp")
	target_link_libraries(gargantuan_temporal_representation_tests PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
	add_dependencies(gargantuan_temporal_representation_tests gargantuan_shaders)

	add_executable(gargantuan_prepared_mesh_asset_tests "tests/PreparedMeshAssetTests.cpp")
	add_executable(gargantuan_prepared_mesh_workload "tests/PreparedMeshWorkload.cpp")
	target_link_libraries(gargantuan_prepared_mesh_workload PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
	add_dependencies(gargantuan_prepared_mesh_workload gargantuan_shaders)
	target_include_directories(gargantuan_prepared_mesh_asset_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	target_link_libraries(gargantuan_prepared_mesh_asset_tests PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
	add_executable(gargantuan_prepared_mesh_cooker_tests "tests/PreparedMeshCookerTests.cpp"
		"src/assets/PreparedMeshCooker.cpp" "src/assets/PreparedMeshArtifact.cpp" "src/assets/AssetTypes.cpp")
	target_include_directories(gargantuan_prepared_mesh_cooker_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
	target_link_libraries(gargantuan_prepared_mesh_cooker_tests PRIVATE GargantuanMeshoptimizer glm::glm)
	add_test(NAME gargantuan_prepared_mesh_cooker COMMAND gargantuan_prepared_mesh_cooker_tests)
	set_tests_properties(gargantuan_prepared_mesh_cooker PROPERTIES LABELS "renderer;assets;cpu" TIMEOUT 60)
	add_test(NAME gargantuan_prepared_mesh_asset COMMAND gargantuan_prepared_mesh_asset_tests)
	set_tests_properties(gargantuan_prepared_mesh_asset PROPERTIES LABELS "renderer;assets;cpu" TIMEOUT 120)
	add_test(NAME gargantuan_renderer_geometry_lod_cpu COMMAND gargantuan_renderer_geometry_lod_tests --cpu-only)
	set_tests_properties(gargantuan_renderer_geometry_lod_cpu PROPERTIES LABELS "renderer;cpu" TIMEOUT 60)
	add_test(NAME gargantuan_renderer_geometry_lod_gpu COMMAND gargantuan_renderer_geometry_lod_tests)
	set_tests_properties(gargantuan_renderer_geometry_lod_gpu PROPERTIES LABELS "renderer;gpu" TIMEOUT 120)
	target_link_libraries(gargantuan_renderer_geometry_lod_tests PRIVATE gargantuan_core)
	add_dependencies(gargantuan_renderer_geometry_lod_tests gargantuan_shaders)

	add_executable(gargantuan_project_workload "tools/rendering-foundation6/ProjectWorkload.cpp")
	target_link_libraries(gargantuan_project_workload PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
	add_dependencies(gargantuan_project_workload gargantuan_shaders)
	foreach(EffectTarget IN ITEMS atmosphere screen_occlusion post_processing rendering_foundation6)
		if(EffectTarget STREQUAL "atmosphere")
			set(EffectSource "AtmosphereGpuTests")
		elseif(EffectTarget STREQUAL "screen_occlusion")
			set(EffectSource "ScreenOcclusionGpuTests")
		elseif(EffectTarget STREQUAL "post_processing")
			set(EffectSource "PostProcessingGpuTests")
		else()
			set(EffectSource "RenderingFoundation6Workload")
		endif()
		add_executable(gargantuan_${EffectTarget}_gpu_tests "tests/${EffectSource}.cpp")
		target_link_libraries(gargantuan_${EffectTarget}_gpu_tests PRIVATE gargantuan_core)
		target_include_directories(gargantuan_${EffectTarget}_gpu_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
		add_dependencies(gargantuan_${EffectTarget}_gpu_tests gargantuan_shaders)
	endforeach()
	target_link_libraries(gargantuan_renderer_depth_tests PRIVATE gargantuan_core)
	add_dependencies(gargantuan_renderer_depth_tests gargantuan_shaders)
	add_test(NAME gargantuan_renderer_mesh_staging_gpu COMMAND gargantuan_renderer_depth_tests --mesh-backing)
	add_test(NAME gargantuan_renderer_instance_upload_gpu COMMAND gargantuan_renderer_depth_tests --instance-uploads)
	set_tests_properties(gargantuan_renderer_mesh_staging_gpu gargantuan_renderer_instance_upload_gpu
		PROPERTIES LABELS "renderer;gpu;resources" TIMEOUT 120)
	target_link_libraries(gargantuan_editor_viewport_smoke PRIVATE gargantuan_core)
	target_include_directories(gargantuan_editor_viewport_smoke PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	add_dependencies(gargantuan_editor_viewport_smoke gargantuan_shaders)

	add_executable(gargantuan_editor_viewport_presentation_benchmark
		"tests/EditorViewportPresentationBenchmark.cpp")
	target_link_libraries(gargantuan_editor_viewport_presentation_benchmark PRIVATE gargantuan_core)
	add_dependencies(gargantuan_editor_viewport_presentation_benchmark gargantuan_shaders)
	add_test(NAME gargantuan_renderer_projection_headless
		COMMAND gargantuan_renderer_benchmark
			--backend=projection --scenario=mixed --count=3 --frames=2 --warmup=1
			--width=320 --height=180 --shadows=off
	)
	add_test(NAME gargantuan_renderer_backend_headless
		COMMAND gargantuan_renderer_benchmark
			--backend=headless --scenario=mixed --count=3 --frames=2 --warmup=1
			--width=320 --height=180 --shadows=off
	)
	set_tests_properties(gargantuan_renderer_projection_headless gargantuan_renderer_backend_headless PROPERTIES
		LABELS "renderer;headless" TIMEOUT 120
	)
endif()
