# Private offline simplification subset, zeux/meshoptimizer v1.3, MIT.
# Commit9e1f07b159d3cb777f1c67ed31fc11fd117986f4; exact files in SourcePin.json.
set(GARGANTUAN_MESHOPTIMIZER_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/meshoptimizer")
add_library(GargantuanMeshoptimizer STATIC
	"${GARGANTUAN_MESHOPTIMIZER_ROOT}/src/allocator.cpp"
	"${GARGANTUAN_MESHOPTIMIZER_ROOT}/src/simplifier.cpp")
target_include_directories(GargantuanMeshoptimizer SYSTEM PUBLIC "${GARGANTUAN_MESHOPTIMIZER_ROOT}/src")
target_compile_features(GargantuanMeshoptimizer PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(GargantuanMeshoptimizer PRIVATE -ffp-contract=off)
endif()
