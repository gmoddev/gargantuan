@echo off
rem Explicit arguments: CMake SourceRoot BuildRoot Glslc Ninja. Historical commands/options are otherwise unchanged.
if "%~5"=="" exit /b 2
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
"%~1" -S "%~2" -B "%~3" -G Ninja -DCMAKE_CXX_COMPILER=cl.exe -DCMAKE_C_COMPILER=cl.exe -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DGARGANTUAN_TRACY=OFF -DGARGANTUAN_WITH_GNS=OFF -DGARGANTUAN_BUILD_RENDERER_BENCHMARKS=ON -DGARGANTUAN_BUILD_SERIALIZATION_BENCHMARKS=ON -DGARGANTUAN_GLSLC_EXECUTABLE="%~4" -DCMAKE_MAKE_PROGRAM="%~5"
if errorlevel 1 exit /b 1
"%~1" --build "%~3" --parallel 8 --target gargantuan_input_action_tests gargantuan_input_action_benchmark gargantuan_player_runtime_tests gargantuan_platform_input_boundary_tests gargantuan_foundation_tests gargantuan_interaction_foundation_tests gargantuan_gui_foundation_tests
exit /b %errorlevel%
