cmake_minimum_required(VERSION 3.25)

foreach(GARGANTUAN_REQUIRED_VARIABLE
	GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT
	GARGANTUAN_PLAYER_FILE
	GARGANTUAN_SDL_FILE
	GARGANTUAN_BINARY_DIR
	GARGANTUAN_SOURCE_DIR
	GARGANTUAN_PLATFORM
)
	if(NOT DEFINED ${GARGANTUAN_REQUIRED_VARIABLE} OR "${${GARGANTUAN_REQUIRED_VARIABLE}}" STREQUAL "")
		message(FATAL_ERROR "Missing ${GARGANTUAN_REQUIRED_VARIABLE}")
	endif()
endforeach()

if(NOT EXISTS "${GARGANTUAN_PLAYER_FILE}" OR NOT EXISTS "${GARGANTUAN_SDL_FILE}")
	message(FATAL_ERROR "The player or SDL runtime is unavailable")
endif()

file(MAKE_DIRECTORY "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}")
include("${CMAKE_CURRENT_LIST_DIR}/CreatorMicrosoftRuntime.cmake")
if(GARGANTUAN_SYSTEM_RUNTIME_COUNT)
	message(FATAL_ERROR "App-local MSVC runtime staging is obsolete. Supply the minimum prerequisite version.")
endif()
if(GARGANTUAN_MSVC_RUNTIME_MINIMUM)
	if(NOT GARGANTUAN_MSVC_RUNTIME_MINIMUM MATCHES "^14[.][0-9]+[.][0-9]+$")
		message(FATAL_ERROR "Unsupported MSVC runtime family: ${GARGANTUAN_MSVC_RUNTIME_MINIMUM}")
	endif()
	# CMake owns the old role manifest and the Runtime entries it generated.
	# A separately supplied file must survive a failed attempted migration.
	set(PreviousManifest "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/runtime-distribution.json")
	file(GLOB Children LIST_DIRECTORIES false "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/*")
	set(OldRuntimeFiles "")
	foreach(Child IN LISTS Children)
		get_filename_component(Name "${Child}" NAME)
		string(TOLOWER "${Name}" LowerName)
		if(NOT LowerName MATCHES "${GargantuanMicrosoftRuntimePattern}")
			continue()
		endif()
		if(NOT DEFINED PreviousRuntimePaths AND EXISTS "${PreviousManifest}")
			file(READ "${PreviousManifest}" Previous)
			string(JSON Format GET "${Previous}" Format)
			if(NOT Format STREQUAL "GargantuanRuntimeDistribution")
				message(FATAL_ERROR "Unrecognized previous runtime distribution in ${PreviousManifest}")
			endif()
			set(PreviousRuntimePaths "")
			string(JSON Count LENGTH "${Previous}" Files)
			if(Count GREATER 0)
				math(EXPR Last "${Count} - 1")
				foreach(Index RANGE 0 ${Last})
					string(JSON Category GET "${Previous}" Files ${Index} Category)
					if(Category STREQUAL "Runtime")
						string(JSON OldPath GET "${Previous}" Files ${Index} Path)
						list(APPEND PreviousRuntimePaths "${OldPath}")
					endif()
				endforeach()
			endif()
		endif()
		if(IS_SYMLINK "${Child}" OR NOT Name IN_LIST PreviousRuntimePaths)
			message(FATAL_ERROR "Unowned Microsoft runtime in ${Child}. Use a clean role staging directory.")
		endif()
		list(APPEND OldRuntimeFiles "${Child}")
	endforeach()
endif()

function(GargantuanStageRuntimeFile Source RelativePath Category)
	string(TOLOWER "${RelativePath}" LowerPath)
	if(LowerPath MATCHES "${GargantuanMicrosoftRuntimePattern}")
		message(FATAL_ERROR "Creator runtimes use Microsoft's separately acquired prerequisite: ${RelativePath}")
	endif()
	if(NOT EXISTS "${Source}" OR IS_DIRECTORY "${Source}")
		message(FATAL_ERROR "Required runtime input is missing: ${Source}")
	endif()
	string(SHA256 GARGANTUAN_RUNTIME_PATH_KEY "${RelativePath}")
	get_property(GARGANTUAN_RUNTIME_CATEGORY_SET GLOBAL
		PROPERTY "GARGANTUAN_RUNTIME_CATEGORY_${GARGANTUAN_RUNTIME_PATH_KEY}" SET)
	if(GARGANTUAN_RUNTIME_CATEGORY_SET)
		file(SHA256 "${Source}" GARGANTUAN_DUPLICATE_SOURCE_DIGEST)
		file(SHA256 "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/${RelativePath}"
			GARGANTUAN_DUPLICATE_DESTINATION_DIGEST)
		get_property(GARGANTUAN_DUPLICATE_CATEGORY GLOBAL
			PROPERTY "GARGANTUAN_RUNTIME_CATEGORY_${GARGANTUAN_RUNTIME_PATH_KEY}")
		if(NOT GARGANTUAN_DUPLICATE_SOURCE_DIGEST STREQUAL GARGANTUAN_DUPLICATE_DESTINATION_DIGEST OR
			NOT GARGANTUAN_DUPLICATE_CATEGORY STREQUAL Category)
			message(FATAL_ERROR "Conflicting runtime distribution path: ${RelativePath}")
		endif()
		return()
	endif()
	get_filename_component(DestinationDirectory
		"${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/${RelativePath}" DIRECTORY)
	file(MAKE_DIRECTORY "${DestinationDirectory}")
	file(COPY_FILE "${Source}" "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/${RelativePath}" ONLY_IF_DIFFERENT)
	set_property(GLOBAL APPEND PROPERTY GARGANTUAN_RUNTIME_PATHS "${RelativePath}")
	set_property(GLOBAL PROPERTY "GARGANTUAN_RUNTIME_CATEGORY_${GARGANTUAN_RUNTIME_PATH_KEY}" "${Category}")
endfunction()

get_filename_component(GARGANTUAN_PLAYER_NAME "${GARGANTUAN_PLAYER_FILE}" NAME)
get_filename_component(GARGANTUAN_SDL_NAME "${GARGANTUAN_SDL_FILE}" NAME)
GargantuanStageRuntimeFile("${GARGANTUAN_PLAYER_FILE}" "${GARGANTUAN_PLAYER_NAME}" Runtime)
GargantuanStageRuntimeFile("${GARGANTUAN_SDL_FILE}" "${GARGANTUAN_SDL_NAME}" Runtime)
if(GARGANTUAN_STEAMWORKS_RUNTIME)
	get_filename_component(GargantuanSteamworksName "${GARGANTUAN_STEAMWORKS_RUNTIME}" NAME)
	GargantuanStageRuntimeFile("${GARGANTUAN_STEAMWORKS_RUNTIME}" "${GargantuanSteamworksName}" Runtime)
	GargantuanStageRuntimeFile("${CMAKE_CURRENT_LIST_DIR}/notices/Steamworks.txt" "notices/Steamworks.txt" Notice)
endif()
if(GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL)
	get_filename_component(GargantuanCryptoDllName "${GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL}" NAME)
	GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_DLL}" "${GargantuanCryptoDllName}" Runtime)
endif()
if(GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_NOTICE)
	GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_PACKAGE_OPENSSL_NOTICE}" "notices/openssl.txt" Notice)
endif()
if(DEFINED GARGANTUAN_SDL_SONAME_FILE AND NOT "${GARGANTUAN_SDL_SONAME_FILE}" STREQUAL "" AND
	EXISTS "${GARGANTUAN_SDL_SONAME_FILE}")
	get_filename_component(GARGANTUAN_SDL_SONAME "${GARGANTUAN_SDL_SONAME_FILE}" NAME)
	if(NOT GARGANTUAN_SDL_SONAME STREQUAL GARGANTUAN_SDL_NAME)
		GargantuanStageRuntimeFile("${GARGANTUAN_SDL_SONAME_FILE}" "${GARGANTUAN_SDL_SONAME}" Runtime)
	endif()
endif()
if(DEFINED GARGANTUAN_OPTIONAL_RUNTIME_FILES AND
	NOT "${GARGANTUAN_OPTIONAL_RUNTIME_FILES}" STREQUAL "")
	string(REPLACE "|" ";" GARGANTUAN_OPTIONAL_RUNTIME_FILE_LIST
		"${GARGANTUAN_OPTIONAL_RUNTIME_FILES}")
	foreach(GARGANTUAN_OPTIONAL_RUNTIME_FILE IN LISTS GARGANTUAN_OPTIONAL_RUNTIME_FILE_LIST)
		get_filename_component(GARGANTUAN_OPTIONAL_RUNTIME_NAME "${GARGANTUAN_OPTIONAL_RUNTIME_FILE}" NAME)
		GargantuanStageRuntimeFile(
			"${GARGANTUAN_OPTIONAL_RUNTIME_FILE}"
			"${GARGANTUAN_OPTIONAL_RUNTIME_NAME}"
			Runtime
		)
	endforeach()
endif()
if(DEFINED GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT AND
	GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT GREATER 0)
	math(EXPR GARGANTUAN_NODE_REQUIRED_RUNTIME_LAST
		"${GARGANTUAN_NODE_REQUIRED_RUNTIME_COUNT} - 1")
	foreach(GARGANTUAN_NODE_REQUIRED_RUNTIME_INDEX RANGE 0 ${GARGANTUAN_NODE_REQUIRED_RUNTIME_LAST})
		set(GARGANTUAN_NODE_REQUIRED_RUNTIME_FILE
			"${GARGANTUAN_NODE_REQUIRED_RUNTIME_FILE_${GARGANTUAN_NODE_REQUIRED_RUNTIME_INDEX}}")
		get_filename_component(GARGANTUAN_NODE_REQUIRED_RUNTIME_NAME
			"${GARGANTUAN_NODE_REQUIRED_RUNTIME_FILE}" NAME)
		GargantuanStageRuntimeFile(
			"${GARGANTUAN_NODE_REQUIRED_RUNTIME_FILE}"
			"${GARGANTUAN_NODE_REQUIRED_RUNTIME_NAME}"
			Runtime
		)
	endforeach()
endif()
if(DEFINED GARGANTUAN_OPTIONAL_NOTICE_COUNT AND GARGANTUAN_OPTIONAL_NOTICE_COUNT GREATER 0)
	math(EXPR GARGANTUAN_OPTIONAL_NOTICE_LAST "${GARGANTUAN_OPTIONAL_NOTICE_COUNT} - 1")
	foreach(GARGANTUAN_OPTIONAL_NOTICE_INDEX RANGE 0 ${GARGANTUAN_OPTIONAL_NOTICE_LAST})
		GargantuanStageRuntimeFile(
			"${GARGANTUAN_OPTIONAL_NOTICE_FILE_${GARGANTUAN_OPTIONAL_NOTICE_INDEX}}"
			"notices/${GARGANTUAN_OPTIONAL_NOTICE_NAME_${GARGANTUAN_OPTIONAL_NOTICE_INDEX}}"
			Notice
		)
	endforeach()
endif()
if(DEFINED GARGANTUAN_PROTOBUF_RUNTIME_FILE AND NOT "${GARGANTUAN_PROTOBUF_RUNTIME_FILE}" STREQUAL "")
	get_filename_component(GARGANTUAN_PROTOBUF_RUNTIME_NAME "${GARGANTUAN_PROTOBUF_RUNTIME_FILE}" NAME)
	GargantuanStageRuntimeFile(
		"${GARGANTUAN_PROTOBUF_RUNTIME_FILE}"
		"${GARGANTUAN_PROTOBUF_RUNTIME_NAME}"
		Runtime
	)
endif()

foreach(GARGANTUAN_RUNTIME_MODULE
	DefaultActionMap.luau
    ReactiveCollections.luau
	DefaultInteractionRuntime.luau
	DefaultCamera.luau
	DefaultCharacterRuntime.luau
	DefaultCharacterAssembly.luau
	DefaultCharacterAnimation.luau
	DefaultLocomotion.luau
	DefaultNetworkLocomotion.luau
	DefaultNetworkCharacterRuntime.luau
	DefaultPlayerRuntime.luau
	DefaultNetworkClientRuntime.luau
	DefaultNetworkServerRuntime.luau
	PopulationLocomotion.luau
	PopulationEmbodimentPolicy.luau
	PopulationNavigation.luau
	PopulationNavigationDemand.luau
	GargantuanSans.ttf
)
	GargantuanStageRuntimeFile(
		"${GARGANTUAN_BINARY_DIR}/runtime/${GARGANTUAN_RUNTIME_MODULE}"
		"runtime/${GARGANTUAN_RUNTIME_MODULE}"
		Runtime
	)
endforeach()

foreach(GARGANTUAN_SHADER
	atmosphere-lut.frag.spv
	gui.frag.spv
	gui.vert.spv
	ibl_brdf.frag.spv
	ibl_convolve.frag.spv
	ibl_fullscreen.vert.spv
	ibl_source.frag.spv
	occlusion-depth-terrain.frag.spv
	occlusion-depth.frag.spv
	opaque-instanced.vert.spv
	opaque-portable.frag.spv
	opaque.frag.spv
	opaque.vert.spv
	post-process.frag.spv
	scene-resolve-base.frag.spv
	scene-resolve.frag.spv
	scene-resolve.vert.spv
	screen-occlusion.frag.spv
	shadow-instanced.vert.spv
	shadow-opaque.frag.spv
	shadow.frag.spv
	shadow.vert.spv
	sky.frag.spv
	sky.vert.spv
	surface-opaque-portable.frag.spv
	surface-opaque.frag.spv
	surface-terrain-blend-portable.frag.spv
	surface-terrain-blend.frag.spv
	terrain-blend-portable.frag.spv
	terrain-blend.frag.spv
	temporal-resolve.frag.spv
	water.frag.spv
	water.vert.spv
)
	GargantuanStageRuntimeFile(
		"${GARGANTUAN_BINARY_DIR}/shaders/${GARGANTUAN_SHADER}"
		"shaders/${GARGANTUAN_SHADER}"
		Shader
	)
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/RuntimeLegalNotices.cmake")
GargantuanWriteRuntimeNotices("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs")
include("${CMAKE_CURRENT_LIST_DIR}/RuntimeComponentNotices.cmake")
GargantuanWriteComponentNotices("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs")
GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/Gargantuan.txt" "notices/Gargantuan.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/argparse/LICENSE" "notices/argparse.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/box3d/LICENSE" "notices/Box3D.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/manifold/LICENSE" "notices/Manifold.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/manifold/AUTHORS" "notices/Manifold-Authors.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/cmake/notices/MC33.txt" "notices/MC33.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/glm/copying.txt" "notices/GLM.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/json/LICENSE.MIT" "notices/nlohmann-json.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/luau/LICENSE.txt" "notices/Luau.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/magicenum/LICENSE" "notices/magic-enum.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/SDL3.txt" "notices/SDL3.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/SDL3_image.txt" "notices/SDL3_image.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/SDL3_ttf.txt" "notices/SDL3_ttf.txt" Notice)
GargantuanStageRuntimeFile("${GARGANTUAN_SOURCE_DIR}/vendor/tracy/LICENSE" "notices/Tracy.txt" Notice)
if(DEFINED GARGANTUAN_GNS_LICENSE_FILE AND NOT "${GARGANTUAN_GNS_LICENSE_FILE}" STREQUAL "")
	GargantuanStageRuntimeFile(
		"${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/GameNetworkingSockets.txt"
		"notices/GameNetworkingSockets.txt"
		Notice
	)
	GargantuanStageRuntimeFile(
		"${GARGANTUAN_PROTOBUF_LICENSE_FILE}"
		"notices/ProtocolBuffers.txt"
		Notice
	)
endif()
if(GARGANTUAN_MSVC_RUNTIME_MINIMUM)
	configure_file("${CMAKE_CURRENT_LIST_DIR}/notices/MSVC-Runtime.txt"
		"${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/MSVC-Runtime.txt" @ONLY)
	GargantuanStageRuntimeFile("${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}.notice-inputs/MSVC-Runtime.txt"
		"notices/MSVC-Runtime.txt" Notice)
endif()

if(OldRuntimeFiles)
	file(REMOVE ${OldRuntimeFiles})
endif()
get_property(GARGANTUAN_RUNTIME_PATHS GLOBAL PROPERTY GARGANTUAN_RUNTIME_PATHS)
list(SORT GARGANTUAN_RUNTIME_PATHS)
set(GARGANTUAN_MANIFEST_FILES "")
# The exporter verifies the role SDK before writing a Standard template binding.
# This receipt stays with the SDK. No game inputs or user approvals belong here.
set(GARGANTUAN_RELEASE_FILES "")
set(GARGANTUAN_SEPARATOR "")
foreach(GARGANTUAN_RUNTIME_PATH IN LISTS GARGANTUAN_RUNTIME_PATHS)
	string(SHA256 GARGANTUAN_RUNTIME_PATH_KEY "${GARGANTUAN_RUNTIME_PATH}")
	get_property(GARGANTUAN_RUNTIME_CATEGORY GLOBAL
		PROPERTY "GARGANTUAN_RUNTIME_CATEGORY_${GARGANTUAN_RUNTIME_PATH_KEY}")
	string(APPEND GARGANTUAN_MANIFEST_FILES
		"${GARGANTUAN_SEPARATOR}    {\"Path\":\"${GARGANTUAN_RUNTIME_PATH}\",\"Category\":\"${GARGANTUAN_RUNTIME_CATEGORY}\"}")
	file(SHA256 "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/${GARGANTUAN_RUNTIME_PATH}" RuntimeDigest)
	string(APPEND GARGANTUAN_RELEASE_FILES
		"${GARGANTUAN_SEPARATOR}    \"${GARGANTUAN_RUNTIME_PATH}\":[\"${GARGANTUAN_RUNTIME_CATEGORY}\",\"${RuntimeDigest}\"]")
	set(GARGANTUAN_SEPARATOR ",\n")
endforeach()

file(WRITE "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/runtime-distribution.json"
"{\n  \"Format\": \"GargantuanRuntimeDistribution\",\n  \"Version\": 1,\n  \"RuntimeCompatibility\": 1,\n  \"Platform\": \"${GARGANTUAN_PLATFORM}\",\n  \"Player\": \"${GARGANTUAN_PLAYER_NAME}\",\n  \"Files\": [\n${GARGANTUAN_MANIFEST_FILES}\n  ]\n}\n")

file(WRITE "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/release-template.json"
"{\n  \"Version\": 1,\n  \"Player\": \"${GARGANTUAN_PLAYER_NAME}\",\n  \"Files\": {\n${GARGANTUAN_RELEASE_FILES}\n  }\n}\n")

file(SHA256 "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/${GARGANTUAN_PLAYER_NAME}" GARGANTUAN_PLAYER_DIGEST)
file(WRITE "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/runtime-distribution-capability.json"
	"{\"Version\":1,\"PackageFormatVersion\":4,\"ExecutableSha256\":\"${GARGANTUAN_PLAYER_DIGEST}\"}\n")
set(GARGANTUAN_DISTRIBUTED_PLAYER_CAPABILITY "${GARGANTUAN_RUNTIME_DISTRIBUTION_ROOT}/distributed-player-capability.json")
if(GARGANTUAN_STAGE_DISTRIBUTED_PLAYER)
	file(WRITE "${GARGANTUAN_DISTRIBUTED_PLAYER_CAPABILITY}"
		"{\"PackageFormatVersion\":3,\"PlayerSha256\":\"${GARGANTUAN_PLAYER_DIGEST}\"}\n")
else()
	file(REMOVE "${GARGANTUAN_DISTRIBUTED_PLAYER_CAPABILITY}")
endif()
