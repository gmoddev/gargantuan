if(GARGANTUAN_WORK_TRACE)
	add_executable(gargantuan_work_trace_tests "tests/RuntimeWorkTraceTests.cpp")
	target_link_libraries(gargantuan_work_trace_tests PRIVATE gargantuan_core)
	add_test(NAME gargantuan_work_trace COMMAND gargantuan_work_trace_tests)
	add_executable(gargantuan_terrain_throughput_trace_tests "tests/terrain/TerrainThroughputTraceTests.cpp")
	target_include_directories(gargantuan_terrain_throughput_trace_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	target_link_libraries(gargantuan_terrain_throughput_trace_tests PRIVATE gargantuan_core)
	add_test(NAME gargantuan_terrain_throughput_trace COMMAND gargantuan_terrain_throughput_trace_tests)
endif()

add_test(NAME gargantuan_runtime_host_roles
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_PLAYER=$<TARGET_FILE:gargantuan_player>
		-DGARGANTUAN_SERVER=$<TARGET_FILE:gargantuan_server>
		-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/RuntimeHostRoleTests.cmake
)
set_tests_properties(gargantuan_runtime_host_roles PROPERTIES
	LABELS "runtime;host;cli;security" TIMEOUT 60
)

add_test(NAME gargantuan_shader_tool_validation
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
		-DGARGANTUAN_GLSLC_EXECUTABLE=${GARGANTUAN_GLSLC_EXECUTABLE}
		-P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/ShaderToolValidationTests.cmake
)
set_tests_properties(gargantuan_shader_tool_validation PROPERTIES LABELS "build;shader" TIMEOUT 60)

add_test(NAME gargantuan_packaged_shaders
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_SHADER_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders
		-DGARGANTUAN_SHADER_RUNTIME_DIR=$<TARGET_FILE_DIR:gargantuan>/shaders
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyRuntimeShaders.cmake
)
set_tests_properties(gargantuan_packaged_shaders PROPERTIES LABELS "build;shader;packaging")
add_test(NAME gargantuan_distribution_shaders
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_SHADER_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders
		-DGARGANTUAN_SHADER_RUNTIME_DIR=$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution/shaders
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyRuntimeShaders.cmake
)
set_tests_properties(gargantuan_distribution_shaders PROPERTIES LABELS "build;shader;packaging")
add_test(NAME gargantuan_server_distribution_shaders
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_SHADER_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders
		-DGARGANTUAN_SHADER_RUNTIME_DIR=$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution/shaders
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyRuntimeShaders.cmake
)
set_tests_properties(gargantuan_server_distribution_shaders PROPERTIES LABELS "build;shader;packaging")

if(GARGANTUAN_BUILD_GLAZE_SERIALIZATION_PROTOTYPE)
	if(MSVC AND MSVC_VERSION LESS 1950)
		message(FATAL_ERROR "The pinned Glaze prototype requires MSVC 19.50 or newer")
	endif()
	add_library(gargantuan_glaze_serialization_prototype STATIC
		"src/serialization/GlazePrototype.cpp"
	)
	target_compile_features(gargantuan_glaze_serialization_prototype PRIVATE cxx_std_23)
	target_include_directories(gargantuan_glaze_serialization_prototype PRIVATE "src" "include")
	target_link_libraries(gargantuan_glaze_serialization_prototype PRIVATE gargantuan_core glaze::glaze)
	if(MSVC)
		target_compile_options(gargantuan_glaze_serialization_prototype PRIVATE /EHsc)
	endif()
	add_executable(gargantuan_glaze_serialization_tests "tests/GlazeSerializationTests.cpp")
	target_link_libraries(gargantuan_glaze_serialization_tests PRIVATE
		gargantuan_core
		gargantuan_glaze_serialization_prototype
	)
	add_test(NAME GlazeSerializationTests COMMAND gargantuan_glaze_serialization_tests)
	set_tests_properties(GlazeSerializationTests PROPERTIES LABELS "serialization;experimental" TIMEOUT 180)
endif()
