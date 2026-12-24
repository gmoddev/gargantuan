add_executable(gargantuan_prepared_property_tests "tests/PreparedPropertyTests.cpp")

GargantuanAddCoreTest(physics_editorhost "tests/PhysicsEditorHostTests.cpp"
	"physics;editorhost;schema;persistence;headless" TIMEOUT 120 LIBRARIES nlohmann_json)

add_executable(gargantuan_concrete_property_default_tests "tests/ConcretePropertyDefaultTests.cpp")
target_link_libraries(gargantuan_concrete_property_default_tests PRIVATE gargantuan_core nlohmann_json)
GargantuanAddProjectSchemaTest(gargantuan_concrete_property_defaults gargantuan_concrete_property_default_tests)
set_tests_properties(gargantuan_concrete_property_defaults PROPERTIES LABELS "schema;construction;persistence;editorhost")

target_link_libraries(gargantuan_prepared_property_tests PRIVATE gargantuan_core nlohmann_json)
add_test(NAME gargantuan_prepared_property COMMAND gargantuan_prepared_property_tests)
set_tests_properties(gargantuan_prepared_property PROPERTIES LABELS "runtime;property;history;journal;editorhost")

add_executable(gargantuan_asset_foundation_tests "tests/AssetFoundationTests.cpp")

GargantuanAddCoreTest(solid_geometry "tests/SolidGeometryTests.cpp"
	"geometry;assets;headless" TIMEOUT 120 LIBRARIES nlohmann_json)

add_executable(gargantuan_solid_geometry_benchmark "tests/SolidGeometryBenchmark.cpp")
target_link_libraries(gargantuan_solid_geometry_benchmark PRIVATE gargantuan_core nlohmann_json)
add_executable(gargantuan_mesh_collision_benchmark "tests/MeshCollisionBenchmark.cpp")
target_link_libraries(gargantuan_mesh_collision_benchmark PRIVATE gargantuan_core nlohmann_json)
add_executable(gargantuan_solid_allocation_probe "tests/SolidGeometryAllocationProbe.cpp")
target_link_libraries(gargantuan_solid_allocation_probe PRIVATE gargantuan_core)
add_test(NAME gargantuan_solid_allocation_probe COMMAND gargantuan_solid_allocation_probe --scenario simple)
set_tests_properties(gargantuan_solid_allocation_probe PROPERTIES LABELS "geometry;allocation;headless" TIMEOUT 30)

add_executable(gargantuan_box3d_compatibility_tests "tests/Box3DCompatibilityTests.c")
target_compile_features(gargantuan_box3d_compatibility_tests PRIVATE c_std_17)
target_include_directories(gargantuan_box3d_compatibility_tests PRIVATE
	"${GARGANTUAN_BOX3D_SOURCE_DIR}/src" "${GARGANTUAN_BOX3D_SOURCE_DIR}/include")
target_link_libraries(gargantuan_box3d_compatibility_tests PRIVATE box3d::box3d)
add_test(NAME gargantuan_box3d_compatibility COMMAND gargantuan_box3d_compatibility_tests)
add_executable(gargantuan_box3d_mesh_chunk_tests "tests/Box3DMeshChunkTests.cpp")
target_link_libraries(gargantuan_box3d_mesh_chunk_tests PRIVATE box3d::box3d)
add_test(NAME gargantuan_box3d_mesh_chunks COMMAND gargantuan_box3d_mesh_chunk_tests)
set_tests_properties(gargantuan_box3d_mesh_chunks PROPERTIES LABELS "physics;geometry;dependency;headless" TIMEOUT 60)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-guard-test")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-smoke-test")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-incremental-test")
add_test(NAME gargantuan_box3d_source_guard COMMAND ${CMAKE_COMMAND}
	"-DGARGANTUAN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
	-P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/Box3DCompatibilityGuard.cmake")
add_test(NAME gargantuan_box3d_source_smoke COMMAND ${CMAKE_COMMAND}
	"-DGARGANTUAN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
	"-DBOX3D_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/vendor/box3d"
	-P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/Box3DCompatibilitySmoke.cmake")
add_test(NAME gargantuan_box3d_incremental_guard COMMAND ${CMAKE_COMMAND}
	"-DGARGANTUAN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
	"-DBOX3D_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/vendor/box3d"
	"-DTEST_GENERATOR=${CMAKE_GENERATOR}"
	"-DTEST_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
	-P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/Box3DCompatibilityIncremental.cmake")
set_tests_properties(gargantuan_box3d_source_guard PROPERTIES
	WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-guard-test")
set_tests_properties(gargantuan_box3d_source_smoke PROPERTIES
	WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-smoke-test")
set_tests_properties(gargantuan_box3d_incremental_guard PROPERTIES
	WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-incremental-test")
set_tests_properties(gargantuan_box3d_compatibility gargantuan_box3d_source_guard gargantuan_box3d_source_smoke
	gargantuan_box3d_incremental_guard
	PROPERTIES LABELS "physics;dependency;headless" TIMEOUT 30)
if(WIN32)
	target_link_libraries(gargantuan_solid_geometry_benchmark PRIVATE Psapi)
	target_link_libraries(gargantuan_mesh_collision_benchmark PRIVATE Psapi)
endif()

target_link_libraries(gargantuan_asset_foundation_tests PRIVATE gargantuan_core nlohmann_json)
target_compile_definitions(gargantuan_asset_foundation_tests PRIVATE
	GARGANTUAN_ASSET_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/vendor/sdl_ttf/external/harfbuzz/perf/fonts/Roboto-Regular.ttf"
	GARGANTUAN_ASSET_TEST_PNG_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/github/ross.png"
)
add_custom_command(TARGET gargantuan_asset_foundation_tests POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:gargantuan_asset_foundation_tests>/test-fixtures"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		"${CMAKE_CURRENT_SOURCE_DIR}/vendor/sdl_ttf/external/harfbuzz/perf/fonts/Roboto-Regular.ttf"
		"$<TARGET_FILE_DIR:gargantuan_asset_foundation_tests>/test-fixtures/Roboto-Regular.ttf"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/assets/github/ross.png"
		"$<TARGET_FILE_DIR:gargantuan_asset_foundation_tests>/test-fixtures/ross.png"
)
add_executable(gargantuan_asset_foundation_benchmark "tests/AssetFoundationBenchmark.cpp")
target_link_libraries(gargantuan_asset_foundation_benchmark PRIVATE gargantuan_core nlohmann_json)
target_compile_definitions(gargantuan_asset_foundation_benchmark PRIVATE
	GARGANTUAN_ASSET_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/vendor/sdl_ttf/external/harfbuzz/perf/fonts/Roboto-Regular.ttf"
)
