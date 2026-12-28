# Included from the root BUILD_TESTING guard. Keep the root directory scope:
# source paths, working directories and runtime staging all depend on it.
# Preserve registration order when moving an existing case between modules.
include(tests/cmake/registration/CoreTest.cmake)
include(tests/cmake/registration/HostAdmission.cmake)
include(tests/cmake/registration/PreparedTextures.cmake)
include(tests/cmake/registration/Terrain.cmake)
include(tests/cmake/registration/Gas.cmake)
include(tests/cmake/registration/RuntimeDistribution.cmake)
include(tests/cmake/registration/FoundationAndPopulation.cmake)
include(tests/cmake/registration/SpatialConstruction.cmake)
include(tests/cmake/registration/SchemaAndGeometry.cmake)
include(tests/cmake/registration/MediaAndPlatform.cmake)
include(tests/cmake/registration/RendererAndTelemetry.cmake)
include(tests/cmake/registration/Physics.cmake)
include(tests/cmake/registration/RuntimeServices.cmake)
include(tests/cmake/registration/GuiAndReactive.cmake)
include(tests/cmake/registration/Packaging.cmake)
include(tests/cmake/registration/PhysicalFarm.cmake)
include(tests/cmake/registration/PreRunAndReplication.cmake)
include(tests/cmake/registration/SpatialStreaming.cmake)
include(tests/cmake/registration/GameplayNetworking.cmake)
include(tests/cmake/registration/GnsTransport.cmake)
include(tests/cmake/registration/RendererBenchmarks.cmake)
include(tests/cmake/registration/SerializationBenchmarks.cmake)

if(GARGANTUAN_WITH_FILAMENT)
	add_executable(gargantuan_filament_renderer_tests "tests/FilamentRendererTests.cpp")
	target_link_libraries(gargantuan_filament_renderer_tests PRIVATE gargantuan_core)
endif()

# Stage shared runtimes after the consuming targets exist.
include(tests/cmake/registration/WindowsRuntime.cmake)

# The existing late registrations run in this order after target setup.
include(tests/cmake/registration/NativeCases.cmake)
include(tests/cmake/registration/LifecycleCases.cmake)
include(tests/cmake/registration/NetworkCases.cmake)
include(tests/cmake/registration/GnsCases.cmake)
include(tests/edge400/EdgeCases.cmake)

if(GARGANTUAN_WITH_FILAMENT)
	add_test(NAME gargantuan_filament_renderer COMMAND gargantuan_filament_renderer_tests)
	set_tests_properties(gargantuan_filament_renderer PROPERTIES LABELS "renderer;gpu;optional" TIMEOUT 180)
endif()
