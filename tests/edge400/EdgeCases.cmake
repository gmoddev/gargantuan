# Opt in explicitly. Reproductions of open findings must stay out of the default CI run.
option(GARGANTUAN_EDGE_CASES "Register isolated, individually runnable Engine probes" OFF)
if(GARGANTUAN_EDGE_CASES)
	add_executable(gargantuan_edge_cases
		tests/edge400/Host.cpp
		tests/edge400/Peers.cpp
		tests/edge400/Local.cpp)
	target_link_libraries(gargantuan_edge_cases PRIVATE gargantuan_core)
	if(WIN32)
		add_dependencies(gargantuan_edge_cases gargantuan_stage_sdl_runtime)
	endif()
	file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/tests/edge400/Plan.tsv" EdgePlan REGEX "^[0-9][0-9][0-9]")
	list(LENGTH EdgePlan EdgePlanCount)
	if(NOT EdgePlanCount EQUAL 400)
		message(FATAL_ERROR "Expected 400 entries in the frozen Engine plan")
	endif()
	foreach(Entry IN LISTS EdgePlan)
		string(REGEX MATCH "^([0-9]+)[\t]([A-Za-z]+)" Match "${Entry}")
		set(CaseName "edge_${CMAKE_MATCH_1}")
		add_test(NAME "${CaseName}" COMMAND gargantuan_edge_cases "${CMAKE_MATCH_1}")
		set_tests_properties("${CaseName}" PROPERTIES
			WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
			ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
			LABELS "edge400;${CMAKE_MATCH_2};headless" TIMEOUT 60)
	endforeach()
endif()
