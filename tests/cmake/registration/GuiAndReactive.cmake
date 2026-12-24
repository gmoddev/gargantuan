add_executable(gargantuan_gui_foundation_tests "tests/GuiFoundationTests.cpp" "tests/BenchmarkAllocationProbe.cpp")
target_link_libraries(gargantuan_gui_foundation_tests PRIVATE gargantuan_core)
target_compile_definitions(gargantuan_gui_foundation_tests PRIVATE
	GARGANTUAN_TWEEN_EXAMPLE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/docs/examples"
)
add_executable(gargantuan_easing_curves_tests "tests/EasingCurvesTests.cpp")
target_link_libraries(gargantuan_easing_curves_tests PRIVATE gargantuan_core)

add_executable(gargantuan_reactive_graph_tests "tests/ReactiveGraphTests.cpp" "src/reactive/Graph.cpp")
target_include_directories(gargantuan_reactive_graph_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(gargantuan_reactive_graph_tests PRIVATE cxx_std_20)
add_executable(gargantuan_reactive_memory_probe "tests/ReactiveMemoryProbe.cpp" "tests/BenchmarkAllocationProbe.cpp" "src/reactive/Graph.cpp")
target_include_directories(gargantuan_reactive_memory_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(gargantuan_reactive_memory_probe PRIVATE cxx_std_20)

add_executable(gargantuan_reactive_foundation_tests "tests/ReactiveFoundationTests.cpp")
add_executable(gargantuan_reactive_instance_tests "tests/ReactiveInstanceTests.cpp")
add_executable(gargantuan_reactive_collection_tests "tests/ReactiveCollectionTests.cpp")
add_executable(gargantuan_reactive_animation_tests "tests/ReactiveAnimationTests.cpp")
foreach(ReactiveSuite IN ITEMS foundation instance collection animation)
	target_link_libraries(gargantuan_reactive_${ReactiveSuite}_tests PRIVATE gargantuan_core)
	target_compile_definitions(gargantuan_reactive_${ReactiveSuite}_tests PRIVATE
		GARGANTUAN_REACTIVE_EXAMPLE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/docs/examples")
endforeach()
target_compile_definitions(gargantuan_reactive_foundation_tests PRIVATE
	GARGANTUAN_REACTIVE_FIXTURE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/reactive")

add_executable(gargantuan_reactive_benchmarks "tests/ReactiveBenchmark.cpp" "tests/BenchmarkAllocationProbe.cpp")
add_executable(gargantuan_reactive_interface_benchmarks "tests/ReactiveInterfaceBenchmark.cpp" "tests/BenchmarkAllocationProbe.cpp")
add_test(NAME gargantuan_reactive_creator_lifecycle
	COMMAND gargantuan_reactive_interface_benchmarks --creator-lifecycle)
set_tests_properties(gargantuan_reactive_creator_lifecycle PROPERTIES
	LABELS "reactive;gui;input;gameplay;lifecycle;headless" TIMEOUT 90)

add_executable(gargantuan_reactive_collection_benchmarks "tests/ReactiveCollectionBenchmark.cpp" "tests/BenchmarkAllocationProbe.cpp")
add_executable(gargantuan_reactive_animation_benchmarks "tests/ReactiveAnimationBenchmark.cpp" "tests/BenchmarkAllocationProbe.cpp")
foreach(ReactiveBenchmark IN ITEMS gargantuan_reactive_benchmarks gargantuan_reactive_interface_benchmarks
		gargantuan_reactive_collection_benchmarks gargantuan_reactive_animation_benchmarks)
	target_link_libraries(${ReactiveBenchmark} PRIVATE gargantuan_core nlohmann_json)
	target_compile_definitions(${ReactiveBenchmark} PRIVATE
		GARGANTUAN_REACTIVE_FIXTURE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/reactive")
endforeach()

add_executable(gargantuan_viewport_frame_tests "tests/ViewportFrameTests.cpp")
target_link_libraries(gargantuan_viewport_frame_tests PRIVATE gargantuan_core)
