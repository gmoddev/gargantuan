# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0

# Explicit Windows sample target only. Never start a window or GPU qualification from CTest.
set(BasinDir "${CMAKE_CURRENT_LIST_DIR}")
add_executable(ember_basin EXCLUDE_FROM_ALL
	"${BasinDir}/Landscape.cpp" "${BasinDir}/Settlement.cpp"
	"${BasinDir}/Actions.cpp" "${BasinDir}/Persistence.cpp"
	"${BasinDir}/Journey.cpp" "${BasinDir}/Expedition.cpp"
	"${BasinDir}/Interface.cpp" "${BasinDir}/Measurement.cpp"
	"${BasinDir}/Peers.cpp"
	"src/host/calibration/GridSession.cpp" ${GARGANTUAN_TELEMETRY_HOST_SOURCES})
target_include_directories(ember_basin PRIVATE "src" "tests/blockgrid/hardware" "tests/blockgrid")
target_link_libraries(ember_basin PRIVATE gargantuan_core gargantuan_grid_calibration
	SDL3::SDL3-shared dxgi user32 psapi)
add_dependencies(ember_basin gargantuan_shaders)
add_custom_command(TARGET ember_basin POST_BUILD
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3-shared>"
		"$<TARGET_FILE_DIR:ember_basin>" VERBATIM)
unset(BasinDir)
