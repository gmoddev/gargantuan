cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED GARGANTUAN_SOURCE_BINDING_TEST OR NOT EXISTS "${GARGANTUAN_SOURCE_BINDING_TEST}"
	OR NOT DEFINED GARGANTUAN_TEST_ROOT OR NOT IS_ABSOLUTE "${GARGANTUAN_TEST_ROOT}")
	message(FATAL_ERROR "[Terrain:SourceStatus] Missing bounded test configuration")
endif()

# This process owns a fresh retained trace; it never overwrites another run and
# never changes the caller's environment. Registration requires a traced build.
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef Suffix)
set(RunRoot "${GARGANTUAN_TEST_ROOT}/SourceStatus-${Suffix}")
if(EXISTS "${RunRoot}")
	message(FATAL_ERROR "[Terrain:SourceStatus] Refusing an existing evidence owner")
endif()
file(MAKE_DIRECTORY "${RunRoot}")
set(TraceFile "${RunRoot}/Trace.jsonl")
set(Receipt "${RunRoot}/Receipt.txt")
get_filename_component(TestDirectory "${GARGANTUAN_SOURCE_BINDING_TEST}" DIRECTORY)
file(WRITE "${Receipt}" "Control=SourceStatus\nCapacity=131072\nStartSeconds=0\nStatus=Started\n")

function(GargantuanSourceStatusFail Reason)
	file(APPEND "${Receipt}" "Status=Failed\nFailure=${Reason}\n")
	message(FATAL_ERROR "[Terrain:SourceStatus] ${Reason}; retained evidence: ${RunRoot}")
endfunction()

# This is a dedicated cmake -P process, not an include in the configuring host.
# Change only this wrapper's inherited environment, then execute the native test
# directly so the bounded execute_process timeout owns that actual process.
set(ENV{GARGANTUAN_TERRAIN_TRACE_FILE} "${TraceFile}")
set(ENV{GARGANTUAN_TERRAIN_TRACE_START_SECONDS} "0")
set(ENV{GARGANTUAN_TERRAIN_TRACE_CAPACITY} "131072")
set(ENV{SDL_ASSERT} "abort")
set(ENV{SDL_AUDIODRIVER} "dummy")
set(ENV{SDL_VIDEODRIVER} "dummy")
execute_process(
	COMMAND "${GARGANTUAN_SOURCE_BINDING_TEST}" --source-status
	WORKING_DIRECTORY "${TestDirectory}"
	RESULT_VARIABLE Result
	OUTPUT_FILE "${RunRoot}/stdout.log"
	ERROR_FILE "${RunRoot}/stderr.log"
	TIMEOUT 50
)
file(APPEND "${Receipt}" "Exit=${Result}\n")
if(NOT "${Result}" STREQUAL "0")
	GargantuanSourceStatusFail("Native status control did not exit successfully")
endif()
file(READ "${RunRoot}/stdout.log" Output)
string(FIND "${Output}" "[Terrain:SourceStatusTests] Passed" PassedAt)
if(PassedAt EQUAL -1)
	GargantuanSourceStatusFail("Native status control omitted its actual success marker")
endif()
if(NOT EXISTS "${TraceFile}")
	GargantuanSourceStatusFail("Native status control did not export its trace")
endif()
file(STRINGS "${TraceFile}" Header LIMIT_COUNT 1 ENCODING UTF-8)
foreach(Field IN ITEMS schema records dropped start_delay_ns)
	string(JSON Value ERROR_VARIABLE ParseError GET "${Header}" "${Field}")
	if(NOT "${ParseError}" STREQUAL "NOTFOUND")
		GargantuanSourceStatusFail("Invalid exported trace header")
	endif()
	string(JSON ValueType TYPE "${Header}" "${Field}")
	if(NOT "${Field}" STREQUAL "schema" AND NOT "${ValueType}" STREQUAL "NUMBER")
		GargantuanSourceStatusFail("Trace counters must retain numeric wire types")
	endif()
	set(Header_${Field} "${Value}")
endforeach()
if(NOT "${Header_schema}" STREQUAL "TerrainThroughput1"
	OR NOT Header_dropped EQUAL 0 OR NOT Header_start_delay_ns EQUAL 0
	OR Header_records LESS 1 OR Header_records GREATER 131072)
	GargantuanSourceStatusFail("Trace must be immediate, bounded, nonempty and loss-free")
endif()
file(SHA256 "${TraceFile}" TraceSHA256)
file(SHA256 "${RunRoot}/stdout.log" StdoutSHA256)
file(SHA256 "${RunRoot}/stderr.log" StderrSHA256)
file(APPEND "${Receipt}" "Status=Passed\nRecords=${Header_records}\nDropped=${Header_dropped}\nTraceSHA256=${TraceSHA256}\nStdoutSHA256=${StdoutSHA256}\nStderrSHA256=${StderrSHA256}\n")
message(STATUS "[Terrain:SourceStatus] Actual native status/no-optional-query control passed; retained evidence: ${RunRoot}")
