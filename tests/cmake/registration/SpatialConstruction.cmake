add_executable(gargantuan_blockgrid_field_tests "tests/blockgrid/BlockGridFieldTests.cpp"
	"src/blockgrid/Field.cpp" "src/blockgrid/Codec.cpp" "src/blockgrid/Picking.cpp" "src/blockgrid/Edit.cpp"
	"src/blockgrid/Geometry.cpp" "src/blockgrid/Definitions.cpp" "src/blockgrid/State.cpp" "src/blockgrid/Traversal.cpp"
	"src/blockgrid/Transfer.cpp" "src/blockgrid/ReplicaPages.cpp" "src/assets/AssetTypes.cpp")
target_include_directories(gargantuan_blockgrid_field_tests PRIVATE "include")
target_link_libraries(gargantuan_blockgrid_field_tests PRIVATE glm::glm)
add_test(NAME gargantuan_blockgrid_field COMMAND gargantuan_blockgrid_field_tests)

GargantuanAddCoreTest(blockgrid_regional_stream "tests/blockgrid/BlockGridStreamTests.cpp"
	"blockgrid;network;streaming")
set_tests_properties(gargantuan_blockgrid_field PROPERTIES LABELS "blockgrid;storage;persistence")

GargantuanAddCoreTest(pixel_grid "tests/blockgrid/PixelGridTests.cpp"
	"blockgrid;pixelgrid;runtime;luau;network;headless")
GargantuanAddCoreTest(pixel_grid_raster "tests/blockgrid/PixelGridRasterTests.cpp"
	"blockgrid;pixelgrid;storage;headless")
GargantuanAddCoreTest(mixed_grid "tests/blockgrid/MixedGridTests.cpp"
	"blockgrid;pixelgrid;runtime;luau;network;render;persistence;headless")
target_compile_definitions(gargantuan_mixed_grid_tests PRIVATE
	GARGANTUAN_GRID_WORKSHOP="${CMAKE_CURRENT_SOURCE_DIR}/samples/GridWorkshop/"
	GARGANTUAN_MIXED_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/gameplay/")
GargantuanAddCoreTest(mixed_grid_session "tests/blockgrid/MixedGridSessionTests.cpp"
	"blockgrid;pixelgrid;runtime;luau;network;render;headless" TIMEOUT 60)
target_compile_definitions(gargantuan_mixed_grid_session_tests PRIVATE
	GARGANTUAN_MIXED_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/gameplay/")
GargantuanAddCoreTest(mixed_grid_lod "tests/blockgrid/MixedGridLodTests.cpp"
	"blockgrid;pixelgrid;render;headless")
target_include_directories(gargantuan_mixed_grid_lod_tests PRIVATE "src")
if(GARGANTUAN_GRID_HARDWARE_PROFILE)
	include("${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/hardware/Profile.cmake")
	include("${CMAKE_CURRENT_SOURCE_DIR}/samples/EmberBasin/Sample.cmake")
endif()
target_compile_definitions(gargantuan_pixel_grid_tests PRIVATE
	GARGANTUAN_PIXEL_SAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/samples/PixelGrid/Harbor.server.luau"
	GARGANTUAN_PIXEL_COST="${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/gameplay/PixelGridCost.luau"
	GARGANTUAN_PIXEL_FLOOD="${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/gameplay/PixelFlood.luau"
	GARGANTUAN_PIXEL_TEST="${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/gameplay/PixelGrid.luau")

add_executable(gargantuan_blockgrid_collision_catalog_tests "tests/blockgrid/BlockGridCollisionCatalogTests.cpp"
	"src/blockgrid/Geometry.cpp" "src/blockgrid/Momentum.cpp")
target_include_directories(gargantuan_blockgrid_collision_catalog_tests PRIVATE "include")
target_link_libraries(gargantuan_blockgrid_collision_catalog_tests PRIVATE box3d::box3d glm::glm)
add_test(NAME gargantuan_blockgrid_collision_catalog COMMAND gargantuan_blockgrid_collision_catalog_tests)
set_tests_properties(gargantuan_blockgrid_collision_catalog PROPERTIES LABELS "blockgrid;physics")

add_executable(gargantuan_blockgrid_render_edit_tests "tests/blockgrid/BlockGridRenderEditTests.cpp")
target_link_libraries(gargantuan_blockgrid_render_edit_tests PRIVATE gargantuan_core)
add_test(NAME gargantuan_blockgrid_render_edit COMMAND gargantuan_blockgrid_render_edit_tests)
add_executable(gargantuan_blockgrid_visual_aggregation_tests "tests/blockgrid/BlockGridVisualAggregationTests.cpp")
add_executable(gargantuan_logical_blockgrid_projection_tests "tests/blockgrid/LogicalBlockGridProjectionTests.cpp")
target_link_libraries(gargantuan_logical_blockgrid_projection_tests PRIVATE gargantuan_core)
add_test(NAME gargantuan_logical_blockgrid_projection COMMAND gargantuan_logical_blockgrid_projection_tests)
add_executable(gargantuan_logical_blockgrid_source_tests "tests/blockgrid/LogicalBlockGridSourceTests.cpp")
target_link_libraries(gargantuan_logical_blockgrid_source_tests PRIVATE gargantuan_core)
add_test(NAME gargantuan_logical_blockgrid_source COMMAND gargantuan_logical_blockgrid_source_tests)
add_executable(gargantuan_logical_visual_aggregation_tests "tests/blockgrid/LogicalVisualAggregationTests.cpp")
target_link_libraries(gargantuan_logical_visual_aggregation_tests PRIVATE gargantuan_core)
add_test(NAME gargantuan_logical_visual_aggregation COMMAND gargantuan_logical_visual_aggregation_tests)
target_include_directories(gargantuan_blockgrid_visual_aggregation_tests PRIVATE "src")
target_link_libraries(gargantuan_blockgrid_visual_aggregation_tests PRIVATE gargantuan_core)
add_test(NAME gargantuan_blockgrid_visual_aggregation COMMAND gargantuan_blockgrid_visual_aggregation_tests)
set_tests_properties(gargantuan_blockgrid_visual_aggregation PROPERTIES LABELS "blockgrid;render;lod")

add_executable(gargantuan_blockgrid_binding_tests "tests/blockgrid/BlockGridBindingTests.cpp")
target_compile_definitions(gargantuan_blockgrid_binding_tests PRIVATE GARGANTUAN_BLOCKGRID_EXAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/gameplay/PoweredGate.luau")
target_link_libraries(gargantuan_blockgrid_binding_tests PRIVATE gargantuan_core)
add_test(NAME gargantuan_blockgrid_binding COMMAND gargantuan_blockgrid_binding_tests)
set_tests_properties(gargantuan_blockgrid_binding PROPERTIES LABELS "blockgrid;runtime;schema;luau;editorhost")

GargantuanAddCoreTest(instance_reference_persistence "tests/InstanceReferencePersistenceTests.cpp"
	"persistence;identity;references" LIBRARIES nlohmann_json)

add_executable(gargantuan_spatial_construction_integration_tests "tests/SpatialConstructionIntegrationTests.cpp")
target_link_libraries(gargantuan_spatial_construction_integration_tests PRIVATE gargantuan_core nlohmann_json)
add_executable(gargantuan_spatial_construction_benchmark EXCLUDE_FROM_ALL "tests/SpatialConstructionPerformance.cpp")
target_link_libraries(gargantuan_spatial_construction_benchmark PRIVATE gargantuan_core nlohmann_json)
add_executable(gargantuan_spatial_construction_motion_benchmark EXCLUDE_FROM_ALL "tests/SpatialConstructionMotionPerformance.cpp")
target_link_libraries(gargantuan_spatial_construction_motion_benchmark PRIVATE gargantuan_core nlohmann_json box3d::box3d)
add_executable(gargantuan_spatial_construction_gpu_benchmark EXCLUDE_FROM_ALL "tests/SpatialConstructionGpuPerformance.cpp")
target_link_libraries(gargantuan_spatial_construction_gpu_benchmark PRIVATE gargantuan_core nlohmann_json)
if(GARGANTUAN_WITH_GNS)
	add_executable(gargantuan_spatial_construction_network_benchmark EXCLUDE_FROM_ALL "tests/SpatialConstructionNetworkPerformance.cpp")
	target_link_libraries(gargantuan_spatial_construction_network_benchmark PRIVATE gargantuan_core gargantuan_gns_transport nlohmann_json)
	if(WIN32)
		add_dependencies(gargantuan_spatial_construction_network_benchmark gargantuan_stage_sdl_runtime)
	endif()
endif()
if(WIN32)
	add_dependencies(gargantuan_spatial_construction_benchmark gargantuan_stage_sdl_runtime)
	add_dependencies(gargantuan_spatial_construction_motion_benchmark gargantuan_stage_sdl_runtime)
	add_dependencies(gargantuan_spatial_construction_gpu_benchmark gargantuan_stage_sdl_runtime)
	target_link_libraries(gargantuan_spatial_construction_benchmark PRIVATE Psapi)
endif()
add_test(NAME gargantuan_spatial_construction_integration COMMAND gargantuan_spatial_construction_integration_tests)
set_tests_properties(gargantuan_spatial_construction_integration PROPERTIES LABELS "spatial;blockgrid;integration")

find_program(GARGANTUAN_SPATIAL_TEST_PYTHON NAMES python3 python)
if(GARGANTUAN_SPATIAL_TEST_PYTHON)
	add_executable(gargantuan_grid_workshop_session_tests "tests/blockgrid/GridWorkshopSessionTests.cpp")
	target_link_libraries(gargantuan_grid_workshop_session_tests PRIVATE gargantuan_core)
	add_test(NAME gargantuan_grid_workshop_session
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/GridWorkshopPlay.py"
			--engine $<TARGET_FILE:gargantuan> --session $<TARGET_FILE:gargantuan_grid_workshop_session_tests>)
	set_tests_properties(gargantuan_grid_workshop_session PROPERTIES LABELS "pixelgrid;blockgrid;sample;network;headless" TIMEOUT 90)
	add_test(NAME gargantuan_grid_workshop
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/GridWorkshopPlay.py"
			--engine $<TARGET_FILE:gargantuan>)
	set_tests_properties(gargantuan_grid_workshop PROPERTIES LABELS "pixelgrid;blockgrid;sample;headless" TIMEOUT 90)
	if(GARGANTUAN_WITH_LOCAL_SQLITE)
		add_test(NAME gargantuan_grid_workshop_durable
			COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/GridWorkshopPlay.py"
				--engine $<TARGET_FILE:gargantuan> --durable)
		set_tests_properties(gargantuan_grid_workshop_durable PROPERTIES LABELS "pixelgrid;blockgrid;sample;persistence;headless" TIMEOUT 120)
	endif()
	add_test(NAME gargantuan_spatial_creator_play
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialCreatorTrial.py"
			--engine $<TARGET_FILE:gargantuan>)
	add_test(NAME gargantuan_spatial_creator_doors
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialCreatorTrial.py"
			--engine $<TARGET_FILE:gargantuan> --doors)
	add_test(NAME gargantuan_spatial_masonry_example
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialCreatorTrial.py"
			--engine $<TARGET_FILE:gargantuan> --masonry)
	set_tests_properties(gargantuan_spatial_creator_play gargantuan_spatial_creator_doors gargantuan_spatial_masonry_example PROPERTIES
		LABELS "spatial;blockgrid;creator;headless" TIMEOUT 65)
	add_test(NAME gargantuan_spatial_domain_authoring
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialDomainAuthoring.py"
			--engine $<TARGET_FILE:gargantuan>)
	set_tests_properties(gargantuan_spatial_domain_authoring PROPERTIES LABELS "spatial;editor;headless" TIMEOUT 65)
	add_test(NAME gargantuan_spatial_grid_clipboard
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialGridClipboardAuthoring.py"
			--engine $<TARGET_FILE:gargantuan>)
	set_tests_properties(gargantuan_spatial_grid_clipboard PROPERTIES LABELS "spatial;blockgrid;editor;headless" TIMEOUT 75)
	add_test(NAME gargantuan_spatial_construction_yard
		COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialConstructionYardInput.py"
			--engine $<TARGET_FILE:gargantuan>)
	set_tests_properties(gargantuan_spatial_construction_yard PROPERTIES LABELS "spatial;blockgrid;headless;sample" TIMEOUT 120)
	if(GARGANTUAN_WITH_GNS)
		add_test(NAME gargantuan_packaged_player_gui_lifecycle
			COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/PackagedPlayerGuiLifecycle.py"
				--packager "$<TARGET_FILE:gargantuan_packager>" --player-distribution "$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution"
				--server-distribution "$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution"
				--sample "${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame")
		set_tests_properties(gargantuan_packaged_player_gui_lifecycle PROPERTIES LABELS "packaging;network;gui" TIMEOUT 180)
		add_test(NAME gargantuan_spatial_creator_network
			COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialCreatorTrial.py"
				--network --engine $<TARGET_FILE:gargantuan> --packager $<TARGET_FILE:gargantuan_packager>
				--player-runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
				--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution)
		set_tests_properties(gargantuan_spatial_creator_network PROPERTIES LABELS "spatial;network;creator;headless" TIMEOUT 140)
		set(SpatialPackageTest "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialConstructionPackageSession.py"
				--fixture $<TARGET_FILE:gargantuan_spatial_construction_integration_tests>
				--packager $<TARGET_FILE:gargantuan_packager>
				--player-runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
				--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution)
		add_test(NAME gargantuan_spatial_construction_package_session COMMAND ${SpatialPackageTest})
		add_test(NAME gargantuan_spatial_construction_package_terrain_session COMMAND ${SpatialPackageTest} --workspace-terrain)
		set_tests_properties(gargantuan_spatial_construction_package_session gargantuan_spatial_construction_package_terrain_session
			PROPERTIES LABELS "spatial;blockgrid;packaging;network;headless" TIMEOUT 120)
	endif()
	if(GARGANTUAN_WITH_LOCAL_SQLITE)
		add_test(NAME gargantuan_spatial_construction_yard_restart
			COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialConstructionYardInput.py"
				--engine $<TARGET_FILE:gargantuan> --durable)
		set_tests_properties(gargantuan_spatial_construction_yard_restart PROPERTIES LABELS "spatial;blockgrid;persistence;headless;sample" TIMEOUT 150)
		if(GARGANTUAN_WITH_GNS AND TARGET gargantuan_server AND TARGET gargantuan_player AND TARGET gargantuan_packager)
			add_test(NAME gargantuan_spatial_construction_yard_multiplayer
				COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialConstructionYardMultiplayer.py"
					--engine $<TARGET_FILE:gargantuan> --packager $<TARGET_FILE:gargantuan_packager>
					--player-runtime $<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
					--server-runtime $<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution)
			set_tests_properties(gargantuan_spatial_construction_yard_multiplayer PROPERTIES LABELS "spatial;network;persistence;headless;sample" TIMEOUT 240)
		endif()
	endif()
endif()

if(NOT GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION)
	add_dependencies(gargantuan_spatial_construction_integration_tests gargantuan_shaders)
	add_dependencies(gargantuan_pixel_grid_tests gargantuan_shaders)
	add_dependencies(gargantuan_mixed_grid_lod_tests gargantuan_shaders)
	if(GARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE)
		add_test(NAME gargantuan_pixel_grid_vulkan COMMAND gargantuan_pixel_grid_tests --vulkan)
		set_tests_properties(gargantuan_pixel_grid_vulkan PROPERTIES LABELS "blockgrid;pixelgrid;graphical")
		add_test(NAME gargantuan_mixed_grid_lod_vulkan COMMAND gargantuan_mixed_grid_lod_tests --vulkan)
		set_tests_properties(gargantuan_mixed_grid_lod_vulkan PROPERTIES LABELS "blockgrid;pixelgrid;graphical")
		add_test(NAME gargantuan_spatial_construction_vulkan COMMAND gargantuan_spatial_construction_integration_tests --vulkan)
		set_tests_properties(gargantuan_spatial_construction_vulkan PROPERTIES LABELS "spatial;blockgrid;graphical")
		if(GARGANTUAN_SPATIAL_TEST_PYTHON)
			add_test(NAME gargantuan_grid_workshop_vulkan
				COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/blockgrid/GridWorkshopPlay.py"
					--engine $<TARGET_FILE:gargantuan> --viewport)
			set_tests_properties(gargantuan_grid_workshop_vulkan PROPERTIES LABELS "blockgrid;pixelgrid;graphical;sample" TIMEOUT 90)
			add_test(NAME gargantuan_spatial_domain_lighting
				COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialDomainLighting.py"
					--engine $<TARGET_FILE:gargantuan>)
			set_tests_properties(gargantuan_spatial_domain_lighting PROPERTIES LABELS "spatial;editor;graphical" TIMEOUT 65)
			add_test(NAME gargantuan_spatial_paused_domain_view
				COMMAND "${GARGANTUAN_SPATIAL_TEST_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpatialPausedDomainPresentation.py"
					--engine $<TARGET_FILE:gargantuan> --same-size)
			set_tests_properties(gargantuan_spatial_paused_domain_view PROPERTIES LABELS "spatial;editor;graphical" TIMEOUT 65)
		endif()
	endif()
endif()
