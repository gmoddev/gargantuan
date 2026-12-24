foreach(TerrainTest IN ITEMS
	"tests/terrain/TerrainFieldTests.cpp"
	"tests/terrain/TerrainCoordinatorTests.cpp"
	"tests/terrain/TerrainRenderTests.cpp"
	"tests/terrain/TerrainRuntimeTests.cpp"
	"tests/terrain/TerrainResidencyTests.cpp"
	"tests/terrain/SourceResidencyTests.cpp"
	"tests/terrain/SourceBindingTests.cpp"
	"tests/terrain/ExteriorHeightSourceTests.cpp"
	"tests/terrain/ExteriorHeightArchiveTests.cpp"
	"tests/terrain/SourceAuthoringTests.cpp"
	"tests/terrain/lod/TerrainVisualDensityRender.cpp"
	"tests/terrain/storage/HeightColumnQualification.cpp"
	"tests/terrain/surface/TerrainSurfaceTests.cpp"
	"tests/terrain/physics/TerrainPhysicsStageTests.cpp"
	"tests/terrain/metadata/ActiveChunkRegistryTests.cpp"
	"tests/terrain/codec/ChunkCodecTests.cpp"
	"tests/terrain/codec/VisualMeshCodecTests.cpp"
	"tests/terrain/codec/TerrainManifestTests.cpp"
	"tests/terrain/codec/RegionSourceTests.cpp"
	"tests/terrain/codec/TerrainPersistenceTests.cpp")
	get_filename_component(TerrainName "${TerrainTest}" NAME_WE)
	string(TOLOWER "gargantuan_${TerrainName}" TerrainTarget)
	add_executable("${TerrainTarget}" "${TerrainTest}")
	target_include_directories("${TerrainTarget}" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	target_link_libraries("${TerrainTarget}" PRIVATE gargantuan_core)
	add_test(NAME "${TerrainTarget}" COMMAND "${TerrainTarget}")
	set_tests_properties("${TerrainTarget}" PROPERTIES LABELS "terrain;headless" TIMEOUT 60)
endforeach()

if(GargantuanSanitizerAliasDirectory)
	# The full residency workload reached the 60-second terrain limit on
	# hosted Linux. Allow sanitizer overhead without changing fixture deadlines.
	set_tests_properties(gargantuan_sourceresidencytests PROPERTIES TIMEOUT 180)
endif()
if(MSVC)
	# The large source-residency qualifier exceeds ordinary COFF section
	# limits under address instrumentation. Qualified with this exact flag.
	target_compile_options(gargantuan_sourceresidencytests PRIVATE /bigobj)
endif()

if(NOT GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION)
	add_dependencies(gargantuan_sourceresidencytests gargantuan_shaders)
	add_test(NAME gargantuan_renderer_source_terrain_economics COMMAND gargantuan_sourceresidencytests
		--render-resource-economics "${CMAKE_CURRENT_BINARY_DIR}/Testing/SourceTerrainResourceEconomics")
	set_tests_properties(gargantuan_renderer_source_terrain_economics
		PROPERTIES LABELS "terrain;gpu;resource-lifecycle" RUN_SERIAL TRUE TIMEOUT 120)
endif()
add_test(NAME gargantuan_terrain_legacy_startup_controls COMMAND gargantuan_sourceresidencytests --legacy-startup-controls)
set_tests_properties(gargantuan_terrain_legacy_startup_controls PROPERTIES LABELS "terrain;headless;authority;lifecycle" TIMEOUT 60)

if(GARGANTUAN_WORK_TRACE)
	add_test(NAME gargantuan_terrain_source_status
		COMMAND ${CMAKE_COMMAND}
			"-DGARGANTUAN_SOURCE_BINDING_TEST=$<TARGET_FILE:gargantuan_sourcebindingtests>"
			"-DGARGANTUAN_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/Testing/TerrainSourceStatus"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/TerrainSourceStatusTests.cmake")
	set_tests_properties(gargantuan_terrain_source_status PROPERTIES LABELS "terrain;headless;authority;source;work-trace" TIMEOUT 60)
endif()
add_test(NAME gargantuan_terrain_moving_residency COMMAND gargantuan_terrainresidencytests --moving-window)
target_link_libraries(gargantuan_regionsourcetests PRIVATE nlohmann_json)
target_link_libraries(gargantuan_exteriorheightarchivetests PRIVATE nlohmann_json)
add_dependencies(gargantuan_sourceauthoringtests gargantuan_packager)

add_executable(gargantuan_exterior_height_project_package_tests EXCLUDE_FROM_ALL "tests/terrain/ExteriorHeightProjectPackageTests.cpp")
target_include_directories(gargantuan_exterior_height_project_package_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_exterior_height_project_package_tests PRIVATE gargantuan_core)
add_dependencies(gargantuan_exterior_height_project_package_tests gargantuan_packager)
set_tests_properties(gargantuan_terrain_moving_residency PROPERTIES LABELS "terrain;headless;residency" TIMEOUT 300)

add_executable(gargantuan_terrainlodqualification "tests/terrain/lod/TerrainLodQualification.cpp")
add_executable(gargantuan_height_surface_tests EXCLUDE_FROM_ALL "tests/terrain/surface/HeightSurfaceTests.cpp")
target_include_directories(gargantuan_height_surface_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_height_surface_tests PRIVATE gargantuan_core)
add_executable(gargantuan_height_boundary_tests EXCLUDE_FROM_ALL "tests/terrain/surface/HeightBoundaryCaptureTests.cpp")
target_include_directories(gargantuan_height_boundary_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_height_boundary_tests PRIVATE gargantuan_core)
add_executable(gargantuan_exterior_height_cover_tests EXCLUDE_FROM_ALL "tests/terrain/surface/ExteriorHeightCoverTests.cpp")
target_include_directories(gargantuan_exterior_height_cover_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_exterior_height_cover_tests PRIVATE gargantuan_core)
add_executable(gargantuan_exterior_mixed_baked_fixture_tests EXCLUDE_FROM_ALL "tests/terrain/ExteriorMixedBakedFixtureTests.cpp")
target_include_directories(gargantuan_exterior_mixed_baked_fixture_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_exterior_mixed_baked_fixture_tests PRIVATE gargantuan_core)
add_executable(gargantuan_exterior_volume_plan_tests EXCLUDE_FROM_ALL "tests/terrain/ExteriorVolumePlanTests.cpp")
target_include_directories(gargantuan_exterior_volume_plan_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_exterior_volume_plan_tests PRIVATE gargantuan_core)
add_executable(gargantuan_source_visual_frontier_tests EXCLUDE_FROM_ALL "tests/terrain/SourceVisualFrontierTests.cpp")
target_include_directories(gargantuan_source_visual_frontier_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_source_visual_frontier_tests PRIVATE gargantuan_core)
add_executable(gargantuan_source_exterior_planning_tests EXCLUDE_FROM_ALL "tests/terrain/SourceExteriorPlanningTests.cpp")

add_executable(gargantuan_regional_visual_selection_tests EXCLUDE_FROM_ALL "tests/terrain/RegionalVisualSelectionTests.cpp")
target_include_directories(gargantuan_regional_visual_selection_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_regional_visual_selection_tests PRIVATE gargantuan_core)
target_include_directories(gargantuan_source_exterior_planning_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_source_exterior_planning_tests PRIVATE gargantuan_core)
add_executable(gargantuan_visual_payload_accounting_tests EXCLUDE_FROM_ALL "tests/terrain/VisualPayloadAccountingTests.cpp")
add_executable(gargantuan_regional_visual_reads_tests EXCLUDE_FROM_ALL "tests/terrain/RegionalVisualReadsTests.cpp")
add_executable(gargantuan_regional_numeric_wait_tests EXCLUDE_FROM_ALL "tests/terrain/RegionalNumericReadWaitTests.cpp")
add_executable(gargantuan_exterior_demand_retirement_tests EXCLUDE_FROM_ALL "tests/terrain/ExteriorDemandRetirementTests.cpp")
target_include_directories(gargantuan_exterior_demand_retirement_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_exterior_demand_retirement_tests PRIVATE gargantuan_core)
target_include_directories(gargantuan_regional_numeric_wait_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_regional_numeric_wait_tests PRIVATE gargantuan_core)
target_include_directories(gargantuan_regional_visual_reads_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_regional_visual_reads_tests PRIVATE gargantuan_core)
target_include_directories(gargantuan_visual_payload_accounting_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_visual_payload_accounting_tests PRIVATE gargantuan_core)

target_include_directories(gargantuan_terrainlodqualification PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_terrainlodqualification PRIVATE gargantuan_core)
add_test(NAME gargantuan_terrainlodqualification COMMAND gargantuan_terrainlodqualification --compare-indexed)
set_tests_properties(gargantuan_terrainlodqualification PROPERTIES LABELS "terrain;headless" TIMEOUT 60)

add_executable(gargantuan_terrain_lod_offscreen EXCLUDE_FROM_ALL "tests/terrain/lod/TerrainLodOffscreen.cpp")
target_include_directories(gargantuan_terrain_lod_offscreen PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gargantuan_terrain_lod_offscreen PRIVATE gargantuan_core)
add_dependencies(gargantuan_terrain_lod_offscreen gargantuan_shaders)
