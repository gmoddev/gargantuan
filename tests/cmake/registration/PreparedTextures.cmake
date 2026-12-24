foreach(PreparedTextureTest IN ITEMS Artifact Publisher Asset)
	string(TOLOWER "${PreparedTextureTest}" PreparedTextureTestName)
	add_executable(gargantuan_prepared_texture_${PreparedTextureTestName}_tests
		"tests/PreparedTexture${PreparedTextureTest}Tests.cpp")
	target_link_libraries(gargantuan_prepared_texture_${PreparedTextureTestName}_tests PRIVATE gargantuan_core nlohmann_json)
	target_include_directories(gargantuan_prepared_texture_${PreparedTextureTestName}_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	add_test(NAME gargantuan_prepared_texture_${PreparedTextureTestName}
		COMMAND gargantuan_prepared_texture_${PreparedTextureTestName}_tests)
	set_tests_properties(gargantuan_prepared_texture_${PreparedTextureTestName}
		PROPERTIES LABELS "assets;rendering;prepared-textures" TIMEOUT 30)
endforeach()

foreach(PreparedTextureTest IN ITEMS Tests CodecTests GpuTests)
	if(PreparedTextureTest STREQUAL "GpuTests" AND NOT GARGANTUAN_BUILD_RENDERER_BENCHMARKS)
		continue()
	endif()
	string(TOLOWER "${PreparedTextureTest}" PreparedTextureTestName)
	add_executable(gargantuan_renderer_prepared_texture_${PreparedTextureTestName}
		"tests/RendererPreparedTexture${PreparedTextureTest}.cpp")
	target_link_libraries(gargantuan_renderer_prepared_texture_${PreparedTextureTestName} PRIVATE gargantuan_core)
	add_test(NAME gargantuan_renderer_prepared_texture_${PreparedTextureTestName}
		COMMAND gargantuan_renderer_prepared_texture_${PreparedTextureTestName})
	set_tests_properties(gargantuan_renderer_prepared_texture_${PreparedTextureTestName}
		PROPERTIES LABELS "assets;rendering;prepared-textures" TIMEOUT 60)
	if(PreparedTextureTest STREQUAL "GpuTests")
		set_tests_properties(gargantuan_renderer_prepared_texture_${PreparedTextureTestName}
			PROPERTIES LABELS "assets;rendering;gpu;prepared-textures")
	endif()
endforeach()
target_sources(gargantuan_renderer_prepared_texture_codectests PRIVATE "tests/third_party/bc7decomp/bc7decomp.cpp")

if(TARGET gargantuan_renderer_prepared_texture_gputests)
	target_sources(gargantuan_renderer_prepared_texture_gputests PRIVATE "tests/third_party/bc7decomp/bc7decomp.cpp")
	find_program(GARGANTUAN_PREPARED_TEST_SHADER_PYTHON NAMES python3 python REQUIRED)
	set(PreparedTestSource "${CMAKE_CURRENT_SOURCE_DIR}/tests/PreparedTextureTestShaders")
	set(PreparedTestBuild "${CMAKE_CURRENT_BINARY_DIR}/PreparedTextureTestShaders")
	set(PreparedTestHeader "${PreparedTestBuild}/PreparedTextureTestShaders.hpp")
	add_custom_command(OUTPUT "${PreparedTestHeader}"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${PreparedTestBuild}"
		COMMAND "${GARGANTUAN_GLSLC_EXECUTABLE}" --target-env=vulkan1.0 -fshader-stage=vert
			"${PreparedTestSource}/Sample.vert" -o "${PreparedTestBuild}/Sample.vert.spv"
		COMMAND "${GARGANTUAN_GLSLC_EXECUTABLE}" --target-env=vulkan1.0 -fshader-stage=frag
			"${PreparedTestSource}/Sample.frag" -o "${PreparedTestBuild}/Sample.frag.spv"
		COMMAND "${GARGANTUAN_PREPARED_TEST_SHADER_PYTHON}" "${PreparedTestSource}/Embed.py"
			"${PreparedTestBuild}/Sample.vert.spv" "${PreparedTestBuild}/Sample.frag.spv" "${PreparedTestHeader}"
		DEPENDS "${PreparedTestSource}/Sample.vert" "${PreparedTestSource}/Sample.frag" "${PreparedTestSource}/Embed.py"
		BYPRODUCTS "${PreparedTestBuild}/Sample.vert.spv" "${PreparedTestBuild}/Sample.frag.spv"
		COMMENT "Compiling and embedding test-only prepared texture sampling shaders" VERBATIM)
	target_sources(gargantuan_renderer_prepared_texture_gputests PRIVATE "${PreparedTestHeader}")
	target_include_directories(gargantuan_renderer_prepared_texture_gputests PRIVATE "${PreparedTestBuild}")
endif()

if(GARGANTUAN_BUILD_RENDERER_BENCHMARKS)
	# Manual explicit-input CPU assessment; never an implicit CTest workload.
	add_executable(gargantuan_renderer_texture_corpus_assessment
		"tests/RendererTextureCorpusAssessment.cpp" "tests/third_party/bc7decomp/bc7decomp.cpp")
	target_link_libraries(gargantuan_renderer_texture_corpus_assessment PRIVATE
		gargantuan_core nlohmann_json SDL3_image-static)
	target_include_directories(gargantuan_renderer_texture_corpus_assessment PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
endif()
