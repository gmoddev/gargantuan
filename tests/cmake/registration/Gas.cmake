GargantuanAddCoreTest(runtime_package_crypto "tests/RuntimePackageCryptoTests.cpp"
	"runtime;packaging;security")

GargantuanAddCoreTest(gas_document "tests/GasDocumentTests.cpp"
	"persistence;serialization;sanitizer-safety")

GargantuanAddCoreTest(gas_authoring "tests/GasAuthoringTests.cpp"
	"persistence;editor;serialization" LIBRARIES nlohmann_json)

add_test(NAME gargantuan_gas_animated_model COMMAND gargantuan_gas_authoring_tests --model-fixture
	"${CMAKE_CURRENT_SOURCE_DIR}/samples/FirstCompleteGame" AnimatedBeacon)
set_tests_properties(gargantuan_gas_animated_model PROPERTIES LABELS "persistence;editor;assets")
