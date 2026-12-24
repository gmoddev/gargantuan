add_executable(gargantuan_player_join_proof_tests "tests/PlayerJoinProofTests.cpp")
target_compile_features(gargantuan_player_join_proof_tests PRIVATE cxx_std_23)
target_include_directories(gargantuan_player_join_proof_tests PRIVATE "include" "src")
add_test(NAME gargantuan_player_join_proof COMMAND gargantuan_player_join_proof_tests)
set_tests_properties(gargantuan_player_join_proof PROPERTIES LABELS "runtime;host;admission;security" TIMEOUT 10)
if(GargantuanSanitizerAliasDirectory AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	add_test(NAME gargantuan_clang_sanitizer_paths COMMAND "${GargantuanSanitizerPython}"
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/ClangSanitizerPaths.py"
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/ClangSanitizerPaths.cmake" "${CMAKE_CXX_COMPILER}" "${CMAKE_GENERATOR}")
	set_tests_properties(gargantuan_clang_sanitizer_paths PROPERTIES LABELS "build;sanitizer-safety" TIMEOUT 90)
endif()
