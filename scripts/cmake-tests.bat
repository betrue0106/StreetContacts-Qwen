@echo off
rem Compile avec CMake (plugin + tests) et lance ctest. Options : cmake-tests.bat [ -DSC_TESTS_ONLY=ON ]
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0.."
cmake -S . -B build\cmake -G Ninja -DCMAKE_BUILD_TYPE=Release %* || exit /b 1
cmake --build build\cmake || exit /b 2
ctest --test-dir build\cmake --output-on-failure || exit /b 3
echo OK : tests CMake
