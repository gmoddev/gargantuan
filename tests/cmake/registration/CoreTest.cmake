# Ordinary single-source suite with one default CTest entry. Specialized commands,
# target options and extra invocations stay explicit in the owning module.
function(GargantuanAddCoreTest Name Source Labels)
	cmake_parse_arguments(PARSE_ARGV 3 Test "" "TIMEOUT" "LIBRARIES")
	if(DEFINED Test_UNPARSED_ARGUMENTS OR DEFINED Test_KEYWORDS_MISSING_VALUES)
		message(FATAL_ERROR "Invalid test options for ${Name}: ${Test_UNPARSED_ARGUMENTS} ${Test_KEYWORDS_MISSING_VALUES}")
	endif()

	set(Case "gargantuan_${Name}")
	set(Target "${Case}_tests")
	add_executable(${Target} "${Source}")
	target_link_libraries(${Target} PRIVATE gargantuan_core ${Test_LIBRARIES})
	add_test(NAME ${Case} COMMAND ${Target})
	set_tests_properties(${Case} PROPERTIES LABELS "${Labels}")
	if(DEFINED Test_TIMEOUT)
		set_tests_properties(${Case} PROPERTIES TIMEOUT "${Test_TIMEOUT}")
	endif()
endfunction()

function(GargantuanAddProjectSchemaTest Name Target)
	if(GargantuanSanitizerAliasDirectory)
		# Read the instrumented executable sequentially before entering the
		# 250 ms PreRun budget. CTest still times the read and runs the test once.
		add_test(NAME "${Name}" COMMAND /bin/sh -c
			[=[cat "$1" >/dev/null && exec "$1"]=] sh "$<TARGET_FILE:${Target}>")
	else()
		add_test(NAME "${Name}" COMMAND "${Target}")
	endif()
endfunction()
