# CMakeLists.txt for Gargantuan Engine:
# https://github.com/teamfireworks/gargantuan/

cmake_minimum_required(VERSION 3.25)
project(gargantuan CXX)

option(GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION
	"Configure focused native geometry/asset/physics tests without shader tooling; graphical/package targets fail closed"
	OFF)

# On Windows, vcpkg appends z-applocal to each Ninja link rule. Those commands
# copy dependencies into the same output directory, so parallel links can race
# on a DLL even when the link inputs themselves are independent. Keep compile
# jobs parallel while serializing the combined link and app-local copy rules.
if(WIN32 AND CMAKE_GENERATOR MATCHES "^Ninja" AND VCPKG_APPLOCAL_DEPS)
	set_property(GLOBAL APPEND PROPERTY JOB_POOLS GargantuanVcpkgApplocalLink=1)
	set(CMAKE_JOB_POOL_LINK GargantuanVcpkgApplocalLink)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(GARGANTUAN_REQUIRED_DEPENDENCY_FILES
	"vendor/argparse/CMakeLists.txt"
	"vendor/box3d/CMakeLists.txt"
	"vendor/glaze/CMakeLists.txt"
	"vendor/glm/CMakeLists.txt"
	"vendor/json/CMakeLists.txt"
	"vendor/luau/CMakeLists.txt"
	"vendor/magicenum/include/magic_enum/magic_enum.hpp"
	"vendor/sdl/CMakeLists.txt"
	"vendor/sdl_image/CMakeLists.txt"
	"vendor/sdl_ttf/CMakeLists.txt"
	"vendor/tracy/CMakeLists.txt"
)
set(GARGANTUAN_MISSING_DEPENDENCY_FILES "")
foreach(GARGANTUAN_REQUIRED_DEPENDENCY_FILE IN LISTS GARGANTUAN_REQUIRED_DEPENDENCY_FILES)
	if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${GARGANTUAN_REQUIRED_DEPENDENCY_FILE}")
		list(APPEND GARGANTUAN_MISSING_DEPENDENCY_FILES "${GARGANTUAN_REQUIRED_DEPENDENCY_FILE}")
	endif()
endforeach()

if(GARGANTUAN_MISSING_DEPENDENCY_FILES)
	list(JOIN GARGANTUAN_MISSING_DEPENDENCY_FILES ", " GARGANTUAN_MISSING_DEPENDENCY_DIAGNOSTIC)
	message(FATAL_ERROR
		"Required dependency content is missing: ${GARGANTUAN_MISSING_DEPENDENCY_DIAGNOSTIC}. "
		"Clone with --recursive or run 'git submodule update --init --recursive', then configure again."
	)
endif()

set(GARGANTUAN_REQUIRED_GENERATED_FILES "")
foreach(GARGANTUAN_GENERATED_KIND classes services)
	file(GLOB GARGANTUAN_GENERATED_DEFINITIONS CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/assets/${GARGANTUAN_GENERATED_KIND}/*.luau"
	)
	foreach(GARGANTUAN_GENERATED_DEFINITION IN LISTS GARGANTUAN_GENERATED_DEFINITIONS)
		get_filename_component(GARGANTUAN_GENERATED_NAME "${GARGANTUAN_GENERATED_DEFINITION}" NAME_WE)
		if(NOT GARGANTUAN_GENERATED_NAME OR GARGANTUAN_GENERATED_NAME STREQUAL ".config")
			continue()
		endif()
		list(APPEND GARGANTUAN_REQUIRED_GENERATED_FILES
			"include/gargantuan/${GARGANTUAN_GENERATED_KIND}/generated/${GARGANTUAN_GENERATED_NAME}.hpp"
			"src/${GARGANTUAN_GENERATED_KIND}/generated/${GARGANTUAN_GENERATED_NAME}.cpp"
		)
	endforeach()
endforeach()
set(GARGANTUAN_MISSING_GENERATED_FILES "")
foreach(GARGANTUAN_REQUIRED_GENERATED_FILE IN LISTS GARGANTUAN_REQUIRED_GENERATED_FILES)
	if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${GARGANTUAN_REQUIRED_GENERATED_FILE}")
		list(APPEND GARGANTUAN_MISSING_GENERATED_FILES "${GARGANTUAN_REQUIRED_GENERATED_FILE}")
	endif()
endforeach()
if(GARGANTUAN_MISSING_GENERATED_FILES)
	list(JOIN GARGANTUAN_MISSING_GENERATED_FILES ", " GARGANTUAN_MISSING_GENERATED_DIAGNOSTIC)
	message(FATAL_ERROR
		"Required generated class/reflection sources are missing: ${GARGANTUAN_MISSING_GENERATED_DIAGNOSTIC}. "
		"Install the pinned tools with 'rokit install', ensure clang-format is on PATH, run "
		"'lute tools/classgen', then configure again."
	)
endif()

set(GARGANTUAN_RUNTIME_LUAU_MODULES
    "ReactiveCollections.luau"
	"DefaultActionMap.luau"
	"DefaultInteractionRuntime.luau"
	"DefaultCharacterRuntime.luau"
	"DefaultCharacterAssembly.luau"
	"DefaultCharacterAnimation.luau"
	"DefaultLocomotion.luau"
	"DefaultNetworkLocomotion.luau"
	"DefaultNetworkCharacterRuntime.luau"
	"DefaultCamera.luau"
	"DefaultPlayerRuntime.luau"
	"DefaultNetworkClientRuntime.luau"
	"DefaultNetworkServerRuntime.luau"
	"PopulationLocomotion.luau"
	"PopulationEmbodimentPolicy.luau"
	"PopulationNavigation.luau"
	"PopulationNavigationDemand.luau"
)
foreach(GARGANTUAN_RUNTIME_LUAU_MODULE IN LISTS GARGANTUAN_RUNTIME_LUAU_MODULES)
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/assets/runtime/${GARGANTUAN_RUNTIME_LUAU_MODULE}"
		"${CMAKE_CURRENT_BINARY_DIR}/runtime/${GARGANTUAN_RUNTIME_LUAU_MODULE}"
		COPYONLY
	)
endforeach()

################################################################################
# Shaders
################################################################################

include(cmake/ShaderTools.cmake)
if(NOT GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION)
	GargantuanFindGlslc(GARGANTUAN_GLSLC_EXECUTABLE)
endif()
if(APPLE)
	find_program(SPIRV_CROSS spirv-cross)
	find_program(XCRUN xcrun)

	if(NOT SPIRV_CROSS)
		message(WARNING "Missing spirv-cross, install via `brew install spirv-cross` to compile Metal shaders.")
	endif()
endif()

if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Gargantuan requires a 64-bit toolchain. Please build from the x64 Native Tools Command Prompt.")
endif()

file(GLOB_RECURSE SHADER_SOURCES CONFIGURE_DEPENDS
	"assets/shaders/*.vert"
	"assets/shaders/*.frag"
)
file(GLOB_RECURSE SHADER_INCLUDE_SOURCES CONFIGURE_DEPENDS "assets/shaders/*.glsl")

set(SHADER_OUTPUTS "")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders")
foreach(SHADER IN LISTS SHADER_SOURCES)
	if(GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION)
		continue()
	endif()
	get_filename_component(SHADER_NAME ${SHADER} NAME)

	set(SPIRV_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.spv")
	add_custom_command(
		OUTPUT ${SPIRV_OUTPUT}
		COMMAND ${GARGANTUAN_GLSLC_EXECUTABLE} ${SHADER} -o ${SPIRV_OUTPUT}
		DEPENDS ${SHADER} ${SHADER_INCLUDE_SOURCES}
		COMMENT "Compiling SPIR-V ${SHADER_NAME}"
	)
	list(APPEND SHADER_OUTPUTS ${SPIRV_OUTPUT})

	if(APPLE AND SPIRV_CROSS AND XCRUN)
		set(METAL_SRC "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.metal")
		set(METAL_AIR "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.air")
		set(METALLIB_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.metallib")

		# SPIR-V -> MSL
		add_custom_command(
			OUTPUT ${METAL_SRC}
			COMMAND ${SPIRV_CROSS} ${SPIRV_OUTPUT} --msl --output ${METAL_SRC}
			DEPENDS ${SPIRV_OUTPUT}
			COMMENT "Cross-compiling SPIR-V to MSL: ${SHADER_NAME}"
		)

		# MSL -> AIR (.air) -> Metal Library
		add_custom_command(
			OUTPUT ${METALLIB_OUTPUT}
			COMMAND ${XCRUN} -sdk macosx metal -c ${METAL_SRC} -o ${METAL_AIR}
			COMMAND ${XCRUN} -sdk macosx metallib ${METAL_AIR} -o ${METALLIB_OUTPUT}
			DEPENDS ${METAL_SRC}
			COMMENT "Building Metal Library: ${SHADER_NAME}.metallib"
		)

		list(APPEND SHADER_OUTPUTS ${METALLIB_OUTPUT})
	endif()
endforeach()

if(GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION)
	add_custom_target(gargantuan_shaders
		COMMAND ${CMAKE_COMMAND} -E echo "[Build:HeadlessGeometry] Graphical and packaged targets require the normal shader-qualified build profile"
		COMMAND ${CMAKE_COMMAND} -E false
		VERBATIM)
else()
	add_custom_target(gargantuan_shaders DEPENDS ${SHADER_OUTPUTS})
endif()

################################################################################
# Vendors
################################################################################

set(GLM_ENABLE_CXX_20 ON CACHE BOOL "" FORCE)
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_RENDER ON CACHE BOOL "" FORCE)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_AVIF OFF CACHE BOOL "" FORCE) #was giving me compile issues (don't wnna install nasm for no reason)
# SDL_image's vendored zlib CMake renames its tracked source zconf.h during an
# out-of-source configure. The stb backend already provides the PNG support the
# engine uses, so keep that support without configuring the mutating libpng path.
set(SDLIMAGE_PNG_LIBPNG OFF CACHE BOOL "" FORCE)
set(SDLTTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDLTTF_HARFBUZZ ON CACHE BOOL "" FORCE)
set(SDLTTF_PLUTOSVG OFF CACHE BOOL "" FORCE)
# Keep the bundled static FreeType closure independent of whatever optional
# package-manager libraries happen to be visible to a host-support superbuild.
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

enable_language(C)
include(cmake/ClangSanitizerPaths.cmake)
add_subdirectory(vendor/argparse SYSTEM)
include(cmake/Box3DCompatibility.cmake)
GargantuanPrepareBox3DCompatibility("${CMAKE_CURRENT_SOURCE_DIR}/vendor/box3d" GARGANTUAN_BOX3D_SOURCE_DIR)
add_subdirectory("${GARGANTUAN_BOX3D_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/box3d-compat-build" SYSTEM)
# Only the private implementation header changes. Keep the identical public API
# include path stable for consumers and avoid recompiling unrelated core sources.
set_property(TARGET box3d PROPERTY INTERFACE_INCLUDE_DIRECTORIES
	"$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/vendor/box3d/include>;$<INSTALL_INTERFACE:include>")
add_subdirectory(vendor/glm SYSTEM)
# The optional codec prototype is outside focused headless geometry qualification.
# Its CMake 3.31 requirement must not become an unused native-test dependency.
if(NOT GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION OR GARGANTUAN_BUILD_GLAZE_SERIALIZATION_PROTOTYPE)
	add_subdirectory(vendor/glaze SYSTEM)
endif()
add_subdirectory(vendor/json SYSTEM)
add_subdirectory(vendor/luau SYSTEM)
add_subdirectory(vendor/sdl SYSTEM)
add_subdirectory(vendor/sdl_image SYSTEM)
# A parent superbuild may already have found a package-manager zlib for gRPC.
# Do not let that cached result change the bundled static FreeType ABI or leak a
# Node-only DLL into GargantuanPlayer.
if(FT_DISABLE_ZLIB)
	set(ZLIB_FOUND OFF)
endif()
add_subdirectory(vendor/sdl_ttf SYSTEM)

# Shipped runtime diagnostics retain source-relative file names.
function(GargantuanMapRuntimeSourcePaths Target)
	if(MSVC)
		target_compile_options(${Target} PRIVATE /experimental:deterministic)
		set(Prefix "/pathmap:")
	else()
		set(Prefix "-ffile-prefix-map=")
	endif()
	foreach(Mapping IN ITEMS "${CMAKE_CURRENT_SOURCE_DIR}=." "${CMAKE_CURRENT_BINARY_DIR}=." ${ARGN})
		target_compile_options(${Target} PRIVATE "${Prefix}${Mapping}")
	endforeach()
endfunction()
GargantuanMapRuntimeSourcePaths(SDL3-shared)
if(MSVC OR GargantuanSanitizerAliasDirectory)
	# Pinned SDL adds PCH unconditionally; SDL_DISABLE_PCH is not its option.
	# MSVC path mapping can redirect absolute PCH filenames into the source
	# tree. Clang sanitizer metadata also bypasses relative input mapping for
	# generated absolute includes. Keep the actual target's headers ordinary.
	set_property(TARGET SDL3-shared PROPERTY DISABLE_PRECOMPILE_HEADERS ON)
endif()

set(GARGANTUAN_GUI_RUNTIME_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/runtime")
file(MAKE_DIRECTORY "${GARGANTUAN_GUI_RUNTIME_DIRECTORY}")
set(GARGANTUAN_DEFAULT_GUI_FONT_PATH "${GARGANTUAN_GUI_RUNTIME_DIRECTORY}/GargantuanSans.ttf")
configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/vendor/sdl_ttf/external/harfbuzz/perf/fonts/Roboto-Regular.ttf"
	"${GARGANTUAN_DEFAULT_GUI_FONT_PATH}"
	COPYONLY
)
configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/GuiRuntimeConfig.hpp.in"
	"${CMAKE_CURRENT_BINARY_DIR}/generated/gargantuan/GuiRuntimeConfig.hpp"
	@ONLY
)

################################################################################
# Tracy
################################################################################

option(GARGANTUAN_TRACY "Compile in the Tracy client" OFF)
option(GARGANTUAN_WORK_TRACE "Enable bounded local Engine work traces" OFF)
option(GARGANTUAN_BUILD_RENDERER_BENCHMARKS "Build the manual renderer feasibility benchmark" ON)
option(GARGANTUAN_BUILD_SERIALIZATION_BENCHMARKS "Build the serialization baseline benchmark" ON)
option(GARGANTUAN_BUILD_GLAZE_SERIALIZATION_PROTOTYPE "Build the private Glaze codec evaluation targets" OFF)
option(GARGANTUAN_WITH_GNS "Build the optional GameNetworkingSockets transport adapter" OFF)
option(GARGANTUAN_WITH_NODE_CONTENT "Build the trusted GargantuanServer Node ContentStreaming adapter" OFF)
option(GARGANTUAN_WITH_NODE_PERSISTENCE "Build the trusted GargantuanServer Node DataStore adapter" OFF)
option(GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT "Compose the private Studio Node development provider" OFF)
if(GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT AND NOT GARGANTUAN_WITH_NODE_PERSISTENCE)
	message(FATAL_ERROR "Private Studio Node development requires the existing Node DataStore adapter")
endif()
option(GARGANTUAN_WITH_LOCAL_SQLITE "Build durable SQLite storage for local development profiles" OFF)
set(GARGANTUAN_NODE_PROTOCOL_ROOT "" CACHE PATH "Path to gargantuan-node/protocol/proto for official Server Node support")
option(GARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE "Run the packaged player smoke on a GPU-capable test host" OFF)
set(GARGANTUAN_FILAMENT_ROOT "" CACHE PATH "External Filament SDK root for the experimental renderer benchmark")
set(GARGANTUAN_WITH_FILAMENT OFF)
if(GARGANTUAN_FILAMENT_ROOT)
	if(NOT WIN32 OR NOT MSVC)
		message(FATAL_ERROR "The experimental Filament v1.71.5 benchmark integration currently supports only 64-bit MSVC Windows builds")
	endif()
	if(MSVC_VERSION LESS 1950)
		message(FATAL_ERROR "The official Filament v1.71.5 Windows SDK requires an MSVC 19.50-compatible standard library ABI")
	endif()
	if(NOT EXISTS "${GARGANTUAN_FILAMENT_ROOT}/include/filament/Engine.h")
		message(FATAL_ERROR "GARGANTUAN_FILAMENT_ROOT does not contain Filament headers")
	endif()
	if(NOT EXISTS "${GARGANTUAN_FILAMENT_ROOT}/bin/matc.exe")
		message(FATAL_ERROR "GARGANTUAN_FILAMENT_ROOT does not contain the matching matc tool")
	endif()
	set(GARGANTUAN_WITH_FILAMENT ON)
endif()
set(TRACY_ENABLE ${GARGANTUAN_TRACY} CACHE BOOL "" FORCE)
set(TRACY_ON_DEMAND ON CACHE BOOL "" FORCE)
set(TRACY_ONLY_LOCALHOST ON CACHE BOOL "" FORCE)
set(TRACY_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
add_subdirectory(vendor/tracy)

if(GARGANTUAN_WITH_GNS)
	include(cmake/GameNetworkingSockets.cmake)
endif()

if(GARGANTUAN_WITH_NODE_CONTENT OR GARGANTUAN_WITH_NODE_PERSISTENCE)
	find_package(Protobuf CONFIG QUIET)
	if(NOT Protobuf_FOUND)
		find_package(Protobuf REQUIRED)
	endif()
	find_package(gRPC CONFIG REQUIRED)
endif()

if(GARGANTUAN_WITH_NODE_CONTENT)
	if(NOT EXISTS "${GARGANTUAN_NODE_PROTOCOL_ROOT}/content/v1/content.proto")
		message(FATAL_ERROR
			"GARGANTUAN_WITH_NODE_CONTENT requires GARGANTUAN_NODE_PROTOCOL_ROOT to name the canonical gargantuan-node protocol/proto directory")
	endif()
	set(GARGANTUAN_NODE_CONTENT_PROTO "${GARGANTUAN_NODE_PROTOCOL_ROOT}/content/v1/content.proto")
	set(GARGANTUAN_NODE_CONTENT_GENERATED_ROOT "${CMAKE_CURRENT_BINARY_DIR}/generated/node-content")
	set(GARGANTUAN_NODE_CONTENT_GENERATED_SOURCES
		"${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}/content/v1/content.pb.cc"
		"${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}/content/v1/content.grpc.pb.cc")
	set(GARGANTUAN_NODE_CONTENT_GENERATED_HEADERS
		"${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}/content/v1/content.pb.h"
		"${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}/content/v1/content.grpc.pb.h")
	add_custom_command(
		OUTPUT ${GARGANTUAN_NODE_CONTENT_GENERATED_SOURCES} ${GARGANTUAN_NODE_CONTENT_GENERATED_HEADERS}
		COMMAND ${CMAKE_COMMAND} -E make_directory "${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}/content/v1"
		COMMAND protobuf::protoc
			--proto_path "${GARGANTUAN_NODE_PROTOCOL_ROOT}"
			--cpp_out "${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}"
			--grpc_out "${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}"
			--plugin=protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>
			"${GARGANTUAN_NODE_CONTENT_PROTO}"
		DEPENDS "${GARGANTUAN_NODE_CONTENT_PROTO}"
		VERBATIM
	)
endif()

if(GARGANTUAN_WITH_NODE_PERSISTENCE)
	set(GARGANTUAN_NODE_PERSISTENCE_PROTO "${GARGANTUAN_NODE_PROTOCOL_ROOT}/datastore/v1/datastore.proto")
	set(GARGANTUAN_NODE_COMMON_PROTO "${GARGANTUAN_NODE_PROTOCOL_ROOT}/common/v1/common.proto")
	if(NOT EXISTS "${GARGANTUAN_NODE_PERSISTENCE_PROTO}" OR NOT EXISTS "${GARGANTUAN_NODE_COMMON_PROTO}")
		message(FATAL_ERROR "Node persistence requires the canonical datastore/v1 and common/v1 protocols")
	endif()
	get_target_property(GARGANTUAN_PROTOBUF_INCLUDES protobuf::libprotobuf INTERFACE_INCLUDE_DIRECTORIES)
	find_path(GARGANTUAN_PROTOBUF_WELL_KNOWN_TYPES google/protobuf/struct.proto
		HINTS ${GARGANTUAN_PROTOBUF_INCLUDES} ${Protobuf_INCLUDE_DIRS} REQUIRED)
	set(GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT "${CMAKE_CURRENT_BINARY_DIR}/generated/node-persistence")
	set(GARGANTUAN_NODE_PERSISTENCE_GENERATED_SOURCES
		"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/v1/datastore.pb.cc"
		"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/v1/datastore.grpc.pb.cc"
		"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/common/v1/common.pb.cc")
	set(GARGANTUAN_NODE_PERSISTENCE_GENERATED_HEADERS
		"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/v1/datastore.pb.h"
		"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/v1/datastore.grpc.pb.h"
		"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/common/v1/common.pb.h")
	if(GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT)
		set(GARGANTUAN_STUDIO_NODE_DEVELOPMENT_PROTO
			"${GARGANTUAN_NODE_PROTOCOL_ROOT}/datastore/development/v1/admission.proto")
		if(NOT EXISTS "${GARGANTUAN_STUDIO_NODE_DEVELOPMENT_PROTO}")
			message(FATAL_ERROR "Private Studio Node development requires the canonical development admission v1 protocol")
		endif()
		list(APPEND GARGANTUAN_NODE_PERSISTENCE_GENERATED_SOURCES
			"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/development/v1/admission.pb.cc"
			"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/development/v1/admission.grpc.pb.cc")
		list(APPEND GARGANTUAN_NODE_PERSISTENCE_GENERATED_HEADERS
			"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/development/v1/admission.pb.h"
			"${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}/datastore/development/v1/admission.grpc.pb.h")
	endif()
	add_custom_command(
		OUTPUT ${GARGANTUAN_NODE_PERSISTENCE_GENERATED_SOURCES} ${GARGANTUAN_NODE_PERSISTENCE_GENERATED_HEADERS}
		COMMAND ${CMAKE_COMMAND} -E make_directory "${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}"
		COMMAND protobuf::protoc
			--proto_path "${GARGANTUAN_NODE_PROTOCOL_ROOT}"
			--proto_path "${GARGANTUAN_PROTOBUF_WELL_KNOWN_TYPES}"
			--cpp_out "${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}"
			"${GARGANTUAN_NODE_PERSISTENCE_PROTO}" "${GARGANTUAN_NODE_COMMON_PROTO}" ${GARGANTUAN_STUDIO_NODE_DEVELOPMENT_PROTO}
		COMMAND protobuf::protoc
			--proto_path "${GARGANTUAN_NODE_PROTOCOL_ROOT}"
			--proto_path "${GARGANTUAN_PROTOBUF_WELL_KNOWN_TYPES}"
			--grpc_out "${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}"
			--plugin=protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>
			"${GARGANTUAN_NODE_PERSISTENCE_PROTO}" ${GARGANTUAN_STUDIO_NODE_DEVELOPMENT_PROTO}
		DEPENDS "${GARGANTUAN_NODE_PERSISTENCE_PROTO}" "${GARGANTUAN_NODE_COMMON_PROTO}" ${GARGANTUAN_STUDIO_NODE_DEVELOPMENT_PROTO}
		VERBATIM
	)
endif()

if(GARGANTUAN_WITH_LOCAL_SQLITE)
	include(FetchContent)
	enable_language(C)
	FetchContent_Declare(gargantuan_sqlite_source
		URL https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip
		URL_HASH SHA3_256=92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30
		DOWNLOAD_EXTRACT_TIMESTAMP FALSE
		TLS_VERIFY TRUE)
	FetchContent_MakeAvailable(gargantuan_sqlite_source)
	GargantuanAddSanitizerSource(SQLite "${gargantuan_sqlite_source_SOURCE_DIR}")
	add_library(gargantuan_sqlite STATIC "${gargantuan_sqlite_source_SOURCE_DIR}/sqlite3.c")
	target_include_directories(gargantuan_sqlite PUBLIC "${gargantuan_sqlite_source_SOURCE_DIR}")
	target_compile_definitions(gargantuan_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION)
endif()

option(
	GARGANTUAN_TRACY_TOOLS
	"Build tracy-profiler, tracy-capture and tracy-csvexport"
	OFF
)
if(GARGANTUAN_TRACY_TOOLS)
	include(ExternalProject)

	if(NOT WIN32 AND NOT APPLE AND NOT DEFINED ENV{WAYLAND_DISPLAY})
		set(GARGANTUAN_TRACY_LEGACY ON)
	else()
		set(GARGANTUAN_TRACY_LEGACY OFF)
	endif()

	foreach(GARGANTUAN_TRACY_TOOL capture csvexport profiler)
		ExternalProject_Add(tracy-${GARGANTUAN_TRACY_TOOL}
			SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/tracy/${GARGANTUAN_TRACY_TOOL}"
			BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/tracy/${GARGANTUAN_TRACY_TOOL}"
			CMAKE_ARGS
				-DCMAKE_BUILD_TYPE=Release
				-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}
				-DLEGACY=${GARGANTUAN_TRACY_LEGACY}
		)
	endforeach()
endif()

################################################################################
# Linking
################################################################################

file(GLOB_RECURSE GARGANTUAN_SOURCES CONFIGURE_DEPENDS
	"src/*.cpp"
	"src/*.hpp"
)
list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp")
list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/player/PlayerMain.cpp")
list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/server/ServerMain.cpp")
list(FILTER GARGANTUAN_SOURCES EXCLUDE REGEX "/src/host/")
list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/serialization/GlazePrototype.cpp")
set(GARGANTUAN_TELEMETRY_HOST_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/src/telemetry/OptionalTelemetry.cpp"
)
list(REMOVE_ITEM GARGANTUAN_SOURCES ${GARGANTUAN_TELEMETRY_HOST_SOURCES})
if(NOT GARGANTUAN_WITH_FILAMENT)
	list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/render/FilamentRenderer.cpp")
endif()
list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/network/GameNetworkingSocketsTransport.cpp")
list(REMOVE_ITEM GARGANTUAN_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/SteamCreatorPlatform.cpp")

include(cmake/Manifold.cmake)
include(cmake/Meshoptimizer.cmake)
add_library(gargantuan_core OBJECT ${GARGANTUAN_SOURCES})
GargantuanMapRuntimeSourcePaths(gargantuan_core)
include(cmake/Steamworks.cmake)
target_link_libraries(gargantuan_core PUBLIC GargantuanManifold GargantuanMeshoptimizer)
if(WIN32)
	# Check that the export template is unsigned before populating its per-game release digest.
	target_link_libraries(gargantuan_core PRIVATE imagehlp)
endif()
find_package(OpenSSL 3.0...<4.0 QUIET COMPONENTS Crypto)
set(GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_VERSION "${OpenSSL_VERSION}")
if(NOT GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_VERSION)
	set(GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_VERSION "${OPENSSL_VERSION}")
endif()
set(GARGANTUAN_RUNTIME_PACKAGE_STAGE_ARGUMENTS)
if(GARGANTUAN_WITH_STEAMWORKS)
	set(GARGANTUAN_PLAYER_PLATFORM_STAGE_ARGUMENTS "-DGARGANTUAN_STEAMWORKS_RUNTIME=${GARGANTUAN_STEAMWORKS_RUNTIME}")
endif()
if(OpenSSL_FOUND AND TARGET OpenSSL::Crypto AND
	GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_VERSION VERSION_GREATER_EQUAL 3.0 AND
	GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_VERSION VERSION_LESS 4.0)
	target_link_libraries(gargantuan_core PUBLIC OpenSSL::Crypto)
	target_compile_definitions(gargantuan_core PRIVATE GARGANTUAN_RUNTIME_PACKAGE_OPENSSL=1)
	include(cmake/RuntimePackageOpenSSL.cmake)
	list(APPEND GARGANTUAN_RUNTIME_PACKAGE_STAGE_ARGUMENTS
		"-DGARGANTUAN_RUNTIME_PACKAGE_OPENSSL_NOTICE=${GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_NOTICE}"
		"-DGARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL=${GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL}")
endif()
if(GARGANTUAN_WITH_LOCAL_SQLITE)
	target_link_libraries(gargantuan_core PUBLIC gargantuan_sqlite)
	target_compile_definitions(gargantuan_core PUBLIC GARGANTUAN_WITH_LOCAL_SQLITE=1)
endif()
if(GARGANTUAN_WORK_TRACE)
	target_compile_definitions(gargantuan_core PUBLIC GARGANTUAN_WORK_TRACE=1)
endif()
# Standalone host only. EditorHost, player and server do not own a calibration worker.
add_library(gargantuan_grid_calibration STATIC
	"src/host/calibration/GridCalibration.cpp"
	"src/host/calibration/GridOptions.cpp"
	"src/host/calibration/LocalGridProfile.cpp"
	"src/host/calibration/PressureMonitor.cpp"
)
target_include_directories(gargantuan_grid_calibration PUBLIC "include" "src")
if(WIN32)
	target_link_libraries(gargantuan_grid_calibration PRIVATE pdh dxgi)
endif()
if(MSVC)
	target_compile_options(gargantuan_grid_calibration PRIVATE /EHsc)
endif()
add_executable(gargantuan "src/Main.cpp" "src/host/calibration/GridSession.cpp"
	${GARGANTUAN_TELEMETRY_HOST_SOURCES} ${SHADER_OUTPUTS})
target_link_libraries(gargantuan PRIVATE gargantuan_grid_calibration gargantuan_core ${CMAKE_DL_LIBS})
if(GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL)
	add_custom_target(gargantuan_stage_package_openssl
		COMMAND ${CMAKE_COMMAND}
			"-DGARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL=${GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL}"
			"-DGARGANTUAN_RUNTIME_PACKAGE_APP_LOCAL=$<TARGET_FILE_DIR:gargantuan>"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StageRuntimePackageLibrary.cmake"
		COMMENT "Staging OpenSSL Crypto next to Gargantuan executables"
		VERBATIM)
	add_dependencies(gargantuan_core gargantuan_stage_package_openssl)
endif()
add_library(gargantuan_runtime_host STATIC "src/host/common/PackagedHost.cpp")
target_link_libraries(gargantuan_runtime_host PUBLIC gargantuan_core)
target_include_directories(gargantuan_runtime_host PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>")
add_library(gargantuan_player_host STATIC "src/host/player/PlayerHost.cpp" "src/host/player/StandalonePlayer.cpp")
target_link_libraries(gargantuan_player_host PUBLIC gargantuan_runtime_host PRIVATE nlohmann_json)
if(GARGANTUAN_WITH_STEAMWORKS)
	target_link_libraries(gargantuan_player_host PRIVATE gargantuan_steamworks)
	target_compile_definitions(gargantuan_player_host PRIVATE GARGANTUAN_WITH_STEAMWORKS=1)
endif()
add_executable(gargantuan_player "src/player/PlayerMain.cpp")
set_target_properties(gargantuan_player PROPERTIES OUTPUT_NAME "GargantuanPlayer")
if(APPLE)
	set_target_properties(gargantuan_player PROPERTIES BUILD_RPATH "@loader_path" INSTALL_RPATH "@loader_path")
elseif(UNIX)
	# Prefer adjacent packaged libraries and keep CMake's extra build-tree lookup relative.
	set_target_properties(gargantuan_player PROPERTIES BUILD_RPATH "$ORIGIN" BUILD_RPATH_USE_ORIGIN TRUE INSTALL_RPATH "$ORIGIN")
endif()
target_link_libraries(gargantuan_player PRIVATE gargantuan_player_host gargantuan_core ${CMAKE_DL_LIBS})
add_library(gargantuan_server_host STATIC "src/host/server/ServerHost.cpp")
target_link_libraries(gargantuan_server_host PUBLIC gargantuan_runtime_host)
if(GARGANTUAN_WITH_NODE_CONTENT)
	add_library(gargantuan_node_content_provider STATIC
		"src/host/server/NodeContentProvider.cpp"
		${GARGANTUAN_NODE_CONTENT_GENERATED_SOURCES}
		${GARGANTUAN_NODE_CONTENT_GENERATED_HEADERS}
	)
	target_include_directories(gargantuan_node_content_provider
		PRIVATE "${GARGANTUAN_NODE_CONTENT_GENERATED_ROOT}")
	target_link_libraries(gargantuan_node_content_provider
		PUBLIC gargantuan_core
		PRIVATE gRPC::grpc++ protobuf::libprotobuf)
	target_link_libraries(gargantuan_server_host PRIVATE gargantuan_node_content_provider)
	target_compile_definitions(gargantuan_server_host PRIVATE GARGANTUAN_WITH_NODE_CONTENT=1)
endif()
if(GARGANTUAN_WITH_NODE_PERSISTENCE)
	add_library(gargantuan_node_persistence_provider STATIC
		"src/host/server/NodePersistenceProvider.cpp"
		${GARGANTUAN_NODE_PERSISTENCE_GENERATED_SOURCES}
		${GARGANTUAN_NODE_PERSISTENCE_GENERATED_HEADERS})
	target_include_directories(gargantuan_node_persistence_provider PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/src" "${GARGANTUAN_NODE_PERSISTENCE_GENERATED_ROOT}")
	target_link_libraries(gargantuan_node_persistence_provider PUBLIC gargantuan_core
		PRIVATE gRPC::grpc++ protobuf::libprotobuf)
	target_link_libraries(gargantuan_server_host PRIVATE gargantuan_node_persistence_provider)
	target_compile_definitions(gargantuan_server_host PRIVATE GARGANTUAN_WITH_NODE_PERSISTENCE=1)
	if(GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT)
		target_compile_definitions(gargantuan_node_persistence_provider PUBLIC GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT=1)
		target_link_libraries(gargantuan PRIVATE gargantuan_node_persistence_provider nlohmann_json)
		target_sources(gargantuan PRIVATE "src/host/editor/NodeDevelopmentProfile.cpp")
		target_include_directories(gargantuan PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
	endif()
endif()
add_executable(gargantuan_server "src/server/ServerMain.cpp")
set_target_properties(gargantuan_server PROPERTIES OUTPUT_NAME "GargantuanServer")
if(APPLE)
	set_target_properties(gargantuan_server PROPERTIES BUILD_RPATH "@loader_path" INSTALL_RPATH "@loader_path")
elseif(UNIX)
	set_target_properties(gargantuan_server PROPERTIES BUILD_RPATH "$ORIGIN" BUILD_RPATH_USE_ORIGIN TRUE INSTALL_RPATH "$ORIGIN")
endif()
target_link_libraries(gargantuan_server PRIVATE gargantuan_server_host gargantuan_core ${CMAKE_DL_LIBS})
add_executable(gargantuan_packager "tools/PackagerMain.cpp")
set_target_properties(gargantuan_packager PROPERTIES OUTPUT_NAME "gargantuan-packager")
target_link_libraries(gargantuan_packager PRIVATE gargantuan_core nlohmann_json ${CMAKE_DL_LIBS})
add_executable(gargantuan_probe_baker "tools/ProbeBakerMain.cpp")
set_target_properties(gargantuan_probe_baker PROPERTIES OUTPUT_NAME "gargantuan-probe-baker")
target_link_libraries(gargantuan_probe_baker PRIVATE gargantuan_core nlohmann_json::nlohmann_json)
add_dependencies(gargantuan_probe_baker gargantuan_shaders)
if(WIN32)
	add_custom_command(TARGET gargantuan_probe_baker POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:SDL3::SDL3>" "$<TARGET_FILE_DIR:gargantuan_probe_baker>"
		COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/runtime" "$<TARGET_FILE_DIR:gargantuan_probe_baker>/runtime"
		VERBATIM)
endif()

# Shader generation and executable-local staging are separate dependencies.
if(GARGANTUAN_HEADLESS_GEOMETRY_QUALIFICATION)
	foreach(GARGANTUAN_GRAPHICAL_TARGET IN ITEMS gargantuan gargantuan_player gargantuan_server)
		add_dependencies(${GARGANTUAN_GRAPHICAL_TARGET} gargantuan_shaders)
	endforeach()
endif()
# Keep staging in ALL so an incremental build that adds a shader refreshes the
# runtime directory even when the executable itself does not relink.
add_custom_target(gargantuan_stage_shaders ALL
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_CURRENT_BINARY_DIR}/shaders"
		"$<TARGET_FILE_DIR:gargantuan>/shaders"
	DEPENDS gargantuan gargantuan_shaders
	COMMENT "Staging shaders next to the Gargantuan executable"
	VERBATIM
)

# This is the one authoritative redistributable runtime input consumed by the
# CLI and EditorHost packaging paths. The manifest is deliberately closed: the
# packager copies only files named here and validates every staged byte.
set(GARGANTUAN_SDL_SONAME_ARGUMENT)
if(NOT WIN32)
	list(APPEND GARGANTUAN_SDL_SONAME_ARGUMENT
		-DGARGANTUAN_SDL_SONAME_FILE=$<TARGET_SONAME_FILE:SDL3::SDL3>)
endif()
set(GARGANTUAN_SYSTEM_RUNTIME_ARGUMENTS)
if(MSVC)
	# Microsoft supplies the centrally serviced prerequisite directly to recipients.
	if(CMAKE_CXX_COMPILER MATCHES "/[Tt]ools/MSVC/(14[.][0-9]+[.][0-9]+)/")
		set(GARGANTUAN_MSVC_RUNTIME_MINIMUM "${CMAKE_MATCH_1}")
	elseif(DEFINED ENV{VCToolsVersion} AND "$ENV{VCToolsVersion}" MATCHES "^(14[.][0-9]+[.][0-9]+)")
		set(GARGANTUAN_MSVC_RUNTIME_MINIMUM "${CMAKE_MATCH_1}")
	else()
		string(REGEX REPLACE "^19[.]" "14." GARGANTUAN_MSVC_RUNTIME_MINIMUM "${CMAKE_CXX_COMPILER_VERSION}")
	endif()
	list(APPEND GARGANTUAN_SYSTEM_RUNTIME_ARGUMENTS
		"-DGARGANTUAN_MSVC_RUNTIME_MINIMUM=${GARGANTUAN_MSVC_RUNTIME_MINIMUM}")
endif()
set(GARGANTUAN_NETWORK_RUNTIME_ARGUMENTS)
set(GARGANTUAN_IMAGE_NOTICE_CODECS)
foreach(Codec GIF QOI SVG BACKEND_STB JPG_SAVE)
	if(SDLIMAGE_${Codec})
		list(APPEND GARGANTUAN_IMAGE_NOTICE_CODECS "${Codec}")
	endif()
endforeach()
list(JOIN GARGANTUAN_IMAGE_NOTICE_CODECS "|" GARGANTUAN_IMAGE_NOTICE_CODECS)
set(GARGANTUAN_SDL_NOTICE_FEATURES)
foreach(Feature HIDAPI OPENGL OPENGLES VULKAN)
	if(SDL_${Feature})
		list(APPEND GARGANTUAN_SDL_NOTICE_FEATURES "${Feature}")
	endif()
endforeach()
list(JOIN GARGANTUAN_SDL_NOTICE_FEATURES "|" GARGANTUAN_SDL_NOTICE_FEATURES)
if(GARGANTUAN_WITH_GNS)
	list(APPEND GARGANTUAN_NETWORK_RUNTIME_ARGUMENTS
		-DGARGANTUAN_GNS_REFERENCE_DONNA=$<STREQUAL:${USE_CRYPTO25519},Reference>
		-DGARGANTUAN_GNS_LICENSE_FILE=${GameNetworkingSockets_SOURCE_DIR}/LICENSE
		-DGARGANTUAN_PROTOBUF_LICENSE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/notices/ProtocolBuffers.txt
	)
	if(TARGET protobuf::libprotobuf)
		list(APPEND GARGANTUAN_NETWORK_RUNTIME_ARGUMENTS
			-DGARGANTUAN_PROTOBUF_RUNTIME_FILE=$<TARGET_FILE:protobuf::libprotobuf>)
	elseif(WIN32 AND DEFINED Protobuf_DIR)
		get_filename_component(GARGANTUAN_PROTOBUF_PACKAGE_ROOT "${Protobuf_DIR}/../.." ABSOLUTE)
		if(CMAKE_BUILD_TYPE STREQUAL "Debug")
			set(GARGANTUAN_PROTOBUF_RUNTIME_FILE
				"${GARGANTUAN_PROTOBUF_PACKAGE_ROOT}/debug/bin/libprotobufd.dll")
		else()
			set(GARGANTUAN_PROTOBUF_RUNTIME_FILE
				"${GARGANTUAN_PROTOBUF_PACKAGE_ROOT}/bin/libprotobuf.dll")
		endif()
		if(NOT EXISTS "${GARGANTUAN_PROTOBUF_RUNTIME_FILE}")
			message(FATAL_ERROR "The GameNetworkingSockets Protocol Buffers runtime is unavailable")
		endif()
		list(APPEND GARGANTUAN_NETWORK_RUNTIME_ARGUMENTS
			-DGARGANTUAN_PROTOBUF_RUNTIME_FILE=${GARGANTUAN_PROTOBUF_RUNTIME_FILE})
	endif()
endif()
set(GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS)
if((GARGANTUAN_WITH_NODE_CONTENT OR GARGANTUAN_WITH_NODE_PERSISTENCE) AND WIN32)
	list(APPEND GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS
		"-DGARGANTUAN_OPTIONAL_RUNTIME_FILES=$<JOIN:$<TARGET_RUNTIME_DLLS:gargantuan_server>,|>")
	if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
		set(GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT 0)
		foreach(GARGANTUAN_NODE_RUNTIME_NAMES IN ITEMS
			"libcrypto-3-x64.dll|libcrypto-3-x64.dll"
			"libssl-3-x64.dll|libssl-3-x64.dll"
			"zlib1.dll|zlibd1.dll")
			string(REPLACE "|" ";" GARGANTUAN_NODE_RUNTIME_NAME_PAIR
				"${GARGANTUAN_NODE_RUNTIME_NAMES}")
			list(GET GARGANTUAN_NODE_RUNTIME_NAME_PAIR 0 GARGANTUAN_NODE_RELEASE_RUNTIME_NAME)
			list(GET GARGANTUAN_NODE_RUNTIME_NAME_PAIR 1 GARGANTUAN_NODE_DEBUG_RUNTIME_NAME)
			set(GARGANTUAN_NODE_RELEASE_RUNTIME_FILE
				"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/${GARGANTUAN_NODE_RELEASE_RUNTIME_NAME}")
			set(GARGANTUAN_NODE_DEBUG_RUNTIME_FILE
				"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin/${GARGANTUAN_NODE_DEBUG_RUNTIME_NAME}")
			if(NOT EXISTS "${GARGANTUAN_NODE_RELEASE_RUNTIME_FILE}" OR
				NOT EXISTS "${GARGANTUAN_NODE_DEBUG_RUNTIME_FILE}")
				message(FATAL_ERROR
					"A required Node provider runtime is unavailable: ${GARGANTUAN_NODE_RUNTIME_NAMES}")
			endif()
			list(APPEND GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS
				"-DGARGANTUAN_NODE_REQUIRED_RUNTIME_FILE_${GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT}=$<IF:$<CONFIG:Debug>,${GARGANTUAN_NODE_DEBUG_RUNTIME_FILE},${GARGANTUAN_NODE_RELEASE_RUNTIME_FILE}>")
			math(EXPR GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT
				"${GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT} + 1")
		endforeach()
		list(APPEND GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS
			-DGARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT=${GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT})
		set(GARGANTUAN_NODE_NOTICE_COUNT 0)
		foreach(GARGANTUAN_NODE_NOTICE_PACKAGE IN ITEMS abseil c-ares grpc openssl re2 upb zlib)
			set(GARGANTUAN_NODE_NOTICE_FILE
				"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${GARGANTUAN_NODE_NOTICE_PACKAGE}/copyright")
			if(EXISTS "${GARGANTUAN_NODE_NOTICE_FILE}")
				list(APPEND GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS
					"-DGARGANTUAN_OPTIONAL_NOTICE_FILE_${GARGANTUAN_NODE_NOTICE_COUNT}=${GARGANTUAN_NODE_NOTICE_FILE}"
					"-DGARGANTUAN_OPTIONAL_NOTICE_NAME_${GARGANTUAN_NODE_NOTICE_COUNT}=${GARGANTUAN_NODE_NOTICE_PACKAGE}.txt")
				math(EXPR GARGANTUAN_NODE_NOTICE_COUNT "${GARGANTUAN_NODE_NOTICE_COUNT} + 1")
			endif()
		endforeach()
		list(APPEND GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS
			-DGARGANTUAN_OPTIONAL_NOTICE_COUNT=${GARGANTUAN_NODE_NOTICE_COUNT})
	endif()
endif()
set(GARGANTUAN_COVERED_SOURCE_INSTRUCTIONS "" CACHE FILEPATH
    "Recipient instructions for the exact covered source, including local changes (optional for Git builds)")
set(GARGANTUAN_COVERED_SOURCE_ARCHIVE "" CACHE FILEPATH "Reviewed matching source ZIP to embed in each export")
set(GARGANTUAN_RUNTIME_SOURCE_REVISION "" CACHE STRING "Full Engine build revision recorded in the reviewed ZIP")
option(GARGANTUAN_EXTERNAL_DISTRIBUTION "Require a release-specific source route when staging runtimes" OFF)
if(GARGANTUAN_WITH_STUDIO_NODE_DEVELOPMENT AND GARGANTUAN_EXTERNAL_DISTRIBUTION)
	message(FATAL_ERROR "The private Studio Node development composition cannot be staged for external distribution")
endif()
add_custom_target(gargantuan_runtime_distribution ALL
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_RUNTIME_DISTRIBUTION_ROOT=$<TARGET_FILE_DIR:gargantuan_player>/RuntimeDistribution
		-DGARGANTUAN_PLAYER_FILE=$<TARGET_FILE:gargantuan_player>
		-DGARGANTUAN_STAGE_DISTRIBUTED_PLAYER=${GARGANTUAN_WITH_GNS}
		"-DGARGANTUAN_IMAGE_NOTICE_CODECS=${GARGANTUAN_IMAGE_NOTICE_CODECS}"
		"-DGARGANTUAN_SDL_NOTICE_FEATURES=${GARGANTUAN_SDL_NOTICE_FEATURES}"
		-DGARGANTUAN_EXTERNAL_DISTRIBUTION=${GARGANTUAN_EXTERNAL_DISTRIBUTION}
		-DGARGANTUAN_COVERED_SOURCE_INSTRUCTIONS=${GARGANTUAN_COVERED_SOURCE_INSTRUCTIONS}
		-DGARGANTUAN_COVERED_SOURCE_ARCHIVE=${GARGANTUAN_COVERED_SOURCE_ARCHIVE}
		-DGARGANTUAN_RUNTIME_SOURCE_REVISION=${GARGANTUAN_RUNTIME_SOURCE_REVISION}
		-DGARGANTUAN_SDL_FILE=$<TARGET_FILE:SDL3::SDL3>
		${GARGANTUAN_SDL_SONAME_ARGUMENT}
		${GARGANTUAN_SYSTEM_RUNTIME_ARGUMENTS}
		${GARGANTUAN_NETWORK_RUNTIME_ARGUMENTS}
		${GARGANTUAN_RUNTIME_PACKAGE_STAGE_ARGUMENTS}
		${GARGANTUAN_PLAYER_PLATFORM_STAGE_ARGUMENTS}
		-DGARGANTUAN_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}
		-DGARGANTUAN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
		-DGARGANTUAN_PLATFORM=${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/StageRuntimeDistribution.cmake
	DEPENDS gargantuan_player gargantuan_shaders
	COMMENT "Staging the canonical Gargantuan player runtime distribution"
	VERBATIM
)
add_dependencies(gargantuan_packager gargantuan_runtime_distribution)
add_custom_target(gargantuan_server_runtime_distribution ALL
	COMMAND ${CMAKE_COMMAND}
		-DGARGANTUAN_RUNTIME_DISTRIBUTION_ROOT=$<TARGET_FILE_DIR:gargantuan_server>/ServerRuntimeDistribution
		-DGARGANTUAN_PLAYER_FILE=$<TARGET_FILE:gargantuan_server>
		"-DGARGANTUAN_IMAGE_NOTICE_CODECS=${GARGANTUAN_IMAGE_NOTICE_CODECS}"
		"-DGARGANTUAN_SDL_NOTICE_FEATURES=${GARGANTUAN_SDL_NOTICE_FEATURES}"
		-DGARGANTUAN_EXTERNAL_DISTRIBUTION=${GARGANTUAN_EXTERNAL_DISTRIBUTION}
		-DGARGANTUAN_COVERED_SOURCE_INSTRUCTIONS=${GARGANTUAN_COVERED_SOURCE_INSTRUCTIONS}
		-DGARGANTUAN_COVERED_SOURCE_ARCHIVE=${GARGANTUAN_COVERED_SOURCE_ARCHIVE}
		-DGARGANTUAN_RUNTIME_SOURCE_REVISION=${GARGANTUAN_RUNTIME_SOURCE_REVISION}
		-DGARGANTUAN_SDL_FILE=$<TARGET_FILE:SDL3::SDL3>
		${GARGANTUAN_SDL_SONAME_ARGUMENT}
		${GARGANTUAN_SYSTEM_RUNTIME_ARGUMENTS}
		${GARGANTUAN_NETWORK_RUNTIME_ARGUMENTS}
		${GARGANTUAN_NODE_SERVER_RUNTIME_ARGUMENTS}
		${GARGANTUAN_RUNTIME_PACKAGE_STAGE_ARGUMENTS}
		-DGARGANTUAN_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}
		-DGARGANTUAN_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
		-DGARGANTUAN_PLATFORM=${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/StageRuntimeDistribution.cmake
	DEPENDS gargantuan_server gargantuan_shaders
	COMMENT "Staging the Gargantuan dedicated-server runtime distribution"
	VERBATIM
)
add_dependencies(gargantuan_packager gargantuan_server_runtime_distribution)

if(MSVC)
	target_compile_options(gargantuan_core PUBLIC /EHsc)
endif()

# GCC 13+ needs this option for Engine headers that expose established member names.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	target_compile_options(gargantuan_core PUBLIC -Wno-changes-meaning)
endif()

target_include_directories(gargantuan_core PUBLIC
	"src"
	"include"
	"${CMAKE_CURRENT_BINARY_DIR}/generated"
)
target_include_directories(gargantuan_core PRIVATE "src/assets/third_party/bc7enc")
target_compile_definitions(gargantuan_core PRIVATE GARGANTUAN_WITH_BC7_ENCODER=1)

if(GARGANTUAN_WITH_FILAMENT)
	set(FILAMENT_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/filament")
	file(MAKE_DIRECTORY "${FILAMENT_GENERATED_DIR}")
	function(gargantuan_filament_material FILAMENT_MATERIAL_NAME FILAMENT_BLEND_MODE)
		set(FILAMENT_PREMULTIPLY "")
		if(FILAMENT_BLEND_MODE STREQUAL "transparent")
			set(FILAMENT_PREMULTIPLY "material.baseColor.rgb *= material.baseColor.a;")
		endif()
		set(MaterialInput "${FILAMENT_GENERATED_DIR}/${FILAMENT_MATERIAL_NAME}.mat")
		set(MaterialHeader "${FILAMENT_GENERATED_DIR}/${FILAMENT_MATERIAL_NAME}.h")
		configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/filament/benchmark.mat.in" "${MaterialInput}" @ONLY)
		add_custom_command(
			OUTPUT "${MaterialHeader}"
			COMMAND "${GARGANTUAN_FILAMENT_ROOT}/bin/matc.exe"
				--platform desktop
				--api vulkan
				--variant-filter=dynamicLighting,skinning,vsm,fog,ssr,stereo
				--output-format header
				--output "${MaterialHeader}"
				"${MaterialInput}"
			DEPENDS "${MaterialInput}" "${GARGANTUAN_FILAMENT_ROOT}/bin/matc.exe"
			COMMENT "Compiling the experimental Filament ${FILAMENT_BLEND_MODE} material"
			VERBATIM
		)
		target_sources(gargantuan_core PRIVATE "${MaterialHeader}")
	endfunction()
	gargantuan_filament_material(GargantuanBenchmarkMaterial opaque)
	gargantuan_filament_material(GargantuanMaskedMaterial masked)
	gargantuan_filament_material(GargantuanTransparentMaterial transparent)
	target_include_directories(gargantuan_core SYSTEM PRIVATE
		"${GARGANTUAN_FILAMENT_ROOT}/include"
		"${FILAMENT_GENERATED_DIR}"
	)
	target_compile_definitions(gargantuan_core PUBLIC GARGANTUAN_WITH_FILAMENT=1)

	if(CMAKE_BUILD_TYPE STREQUAL "Debug")
		set(FILAMENT_RUNTIME_VARIANT mdd)
	else()
		set(FILAMENT_RUNTIME_VARIANT md)
	endif()
	set(FILAMENT_LIBRARY_DIR "${GARGANTUAN_FILAMENT_ROOT}/lib/x86_64/${FILAMENT_RUNTIME_VARIANT}")
	foreach(FILAMENT_LIBRARY filament backend filaflat filabridge utils zstd bluegl bluevk smol-v)
		if(NOT EXISTS "${FILAMENT_LIBRARY_DIR}/${FILAMENT_LIBRARY}.lib")
			message(FATAL_ERROR "Filament library is missing: ${FILAMENT_LIBRARY_DIR}/${FILAMENT_LIBRARY}.lib")
		endif()
		target_link_libraries(gargantuan_core PUBLIC "${FILAMENT_LIBRARY_DIR}/${FILAMENT_LIBRARY}.lib")
	endforeach()
	if(WIN32)
		target_link_libraries(gargantuan_core PUBLIC opengl32 gdi32 user32 shlwapi)
	endif()
endif()

target_include_directories(gargantuan_core SYSTEM PUBLIC
	"vendor/argparse/include"
	"vendor/box3d/include"
	"vendor/glm/glm"
	"vendor/luau/Ast/include"
	"vendor/luau/CodeGen/include"
	"vendor/luau/Common/include"
	"vendor/luau/Compiler/include"
	"vendor/luau/Config/include"
	"vendor/luau/Require/include"
	"vendor/luau/VM/include"
	"vendor/magicenum/include"
	"vendor/sdl/include"
	"vendor/sdl_image/include"
	"vendor/sdl_ttf/include"
)

if(APPLE)
	target_link_options(gargantuan PRIVATE "LINKER:-no_warn_duplicate_libraries")
endif()

target_link_libraries(gargantuan_core
	PUBLIC
		argparse::argparse
		SDL3::SDL3
		SDL3_ttf-static
		SDL3_image-static
		box3d::box3d
		glm
		Luau.Compiler
		Luau.CodeGen
		Luau.Ast
		Luau.VM
		Luau.Require
		Luau.Config
		Tracy::TracyClient
	PRIVATE
		Luau.VM.Internals
		nlohmann_json
)

if(GARGANTUAN_WITH_GNS)
	add_library(gargantuan_gns_transport STATIC
		"src/network/GameNetworkingSocketsTransport.cpp"
	)
	target_compile_features(gargantuan_gns_transport PUBLIC cxx_std_23)
	target_compile_definitions(gargantuan_gns_transport PUBLIC GARGANTUAN_WITH_GNS=1)
	if(GARGANTUAN_WORK_TRACE)
		target_compile_definitions(gargantuan_gns_transport PRIVATE GARGANTUAN_WORK_TRACE=1)
	endif()
	target_include_directories(gargantuan_gns_transport PUBLIC "include")
	target_include_directories(gargantuan_gns_transport PRIVATE "cmake/gns")
	target_link_libraries(gargantuan_gns_transport PUBLIC GameNetworkingSockets::static)
	target_link_libraries(gargantuan_player_host PUBLIC gargantuan_gns_transport)
	target_link_libraries(gargantuan_server_host PUBLIC gargantuan_gns_transport)
	if(MSVC)
		target_compile_options(gargantuan_gns_transport PRIVATE /EHsc)
	endif()
endif()

include(CTest)
if(BUILD_TESTING)
	include(tests/cmake/RegisterTests.cmake)
endif()

add_custom_command(TARGET gargantuan POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_CURRENT_BINARY_DIR}/runtime"
		"$<TARGET_FILE_DIR:gargantuan>/runtime"
	COMMENT "Copying engine-shipped Luau runtime modules next to Gargantuan"
)

if(WIN32 AND NOT BUILD_TESTING)
	add_custom_command(TARGET gargantuan POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"$<TARGET_FILE:SDL3::SDL3>"
			"$<TARGET_FILE_DIR:gargantuan>"
		COMMENT "Copying SDL3.dll next to gargantuan.exe"
	)

endif()
