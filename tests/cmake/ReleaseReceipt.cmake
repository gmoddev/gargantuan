# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

# Capture the producing process's receipt before relocating or opening package files.
function(GargantuanReleasePin OutputVariable BuildOutput)
	string(REGEX MATCH "\"ManifestSha256\":\"([a-f0-9]+)\"" Receipt "${BuildOutput}")
	set(Digest "${CMAKE_MATCH_1}")
	string(LENGTH "${Digest}" Count)
	if(NOT Count EQUAL 64 OR NOT BuildOutput MATCHES "\"ReleaseMode\":\"Standard\"")
		message(FATAL_ERROR "Missing Standard Release build digest")
	endif()
	set(${OutputVariable} "${Digest}" PARENT_SCOPE)
endfunction()
