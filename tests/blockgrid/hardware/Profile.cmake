# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0

# Explicitly opt in using a disposable Windows benchmark build tree. No CTest
# entry: unattended stress on an arbitrary desktop is never a default test.
if(NOT WIN32 OR NOT MSVC OR NOT TARGET SDL3-shared)
	message(FATAL_ERROR "The physical grid probe requires Windows, MSVC and the pinned shared SDL")
endif()

function(GridHardwareProfile)
	set(SourceDir "${CMAKE_CURRENT_SOURCE_DIR}/vendor/sdl/src/gpu/vulkan")
	set(Backend "${SourceDir}/SDL_gpu_vulkan.c")
	set(Profiled "${CMAKE_CURRENT_BINARY_DIR}/GridHardwareVulkan.c")
	set(PropertyDirectory "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${Backend}")
	file(READ "${Backend}" Code)
	string(SHA256 Digest "${Code}")
	# file(READ) normalizes the vendor checkout's CRLF line endings to LF.
	if(NOT Digest STREQUAL "c1bd7422338abac65a32290e9a235d3484716385eb6e0927f4d87adae0250a0c")
		message(FATAL_ERROR "Recheck the Vulkan query scope and SDL entry points after updating SDL")
	endif()
	# Use the existing backend and its command buffer, pipeline and submit path.
	# The pinned originals in the source checkout are never written.
	string(REPLACE "// Command Buffers\n\nstatic bool VULKAN_INTERNAL_BeginCommandBuffer("
		"#include \"GridStamps.inl\"\nstatic bool VULKAN_INTERNAL_BeginCommandBuffer(" Code "${Code}")
	string(REPLACE "    renderer->vkCmdBeginRenderPass("
		"    GridPass(renderer, vulkanCommandBuffer);\n    renderer->vkCmdBeginRenderPass(" Code "${Code}")
	string(REPLACE "    bufferCopy.size = destination->size;\n\n    renderer->vkCmdCopyBuffer("
		"    bufferCopy.size = destination->size;\n    GridCopy(renderer, vulkanCommandBuffer, vulkanBuffer, bufferCopy.size);\n\n    renderer->vkCmdCopyBuffer(" Code "${Code}")
	string(REPLACE "    VkResult result = renderer->vkEndCommandBuffer("
		"    GridEnd(renderer, commandBuffer);\n    VkResult result = renderer->vkEndCommandBuffer(" Code "${Code}")
	string(REPLACE "    renderer->vkDestroyDevice(renderer->logicalDevice, NULL);"
		"    GridRelease(renderer);\n    renderer->vkDestroyDevice(renderer->logicalDevice, NULL);" Code "${Code}")
	file(CONFIGURE OUTPUT "${Profiled}" CONTENT "@Code@" @ONLY NEWLINE_STYLE LF)
	get_target_property(Sources SDL3-shared SOURCES)
	list(LENGTH Sources Original)
	list(FILTER Sources EXCLUDE REGEX "SDL_gpu_vulkan[.]c$")
	list(LENGTH Sources Retained)
	math(EXPR Expected "${Original}-1")
	if(NOT Expected EQUAL Retained)
		message(FATAL_ERROR "Expected one SDL Vulkan source file")
	endif()
	set_property(TARGET SDL3-shared PROPERTY SOURCES "${Sources};${Profiled}")
	set_source_files_properties("${Profiled}" TARGET_DIRECTORY SDL3-shared PROPERTIES
		INCLUDE_DIRECTORIES "${SourceDir};${PropertyDirectory}")
endfunction()

GridHardwareProfile()
add_executable(gargantuan_grid_hardware_tests EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/GridHardware.cpp"
	"src/host/calibration/GridSession.cpp" ${GARGANTUAN_TELEMETRY_HOST_SOURCES})
target_include_directories(gargantuan_grid_hardware_tests PRIVATE "src")
add_dependencies(gargantuan_grid_hardware_tests gargantuan_shaders)
target_link_libraries(gargantuan_grid_hardware_tests PRIVATE gargantuan_core gargantuan_grid_calibration
	SDL3::SDL3-shared dxgi user32 psapi)
add_custom_command(TARGET gargantuan_grid_hardware_tests POST_BUILD
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3-shared>"
		"$<TARGET_FILE_DIR:gargantuan_grid_hardware_tests>" VERBATIM)
