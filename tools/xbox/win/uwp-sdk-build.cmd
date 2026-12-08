@echo off
rem Configure and build rexglue-sdk for the UWP app partition (probe build of the SDK alone).
rem Usage: uwp-sdk-build.cmd [config|build] [target]   (no argument: both)
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64 store 10.0.26100.0 >nul 2>&1
if errorlevel 1 (echo ERROR: vcvarsall x64 store failed & exit /b 1)
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
set B=C:\eden-xbox\build-sdk-uwp
set L=C:\eden-xbox\logs
if not exist %L% mkdir %L%
if "%1"=="build" goto build
cmake -S C:\eden-xbox\rexglue-sdk -B %B% -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ "-DCMAKE_C_FLAGS=-march=x86-64-v2 -D_CRT_SECURE_NO_WARNINGS" "-DCMAKE_CXX_FLAGS=-march=x86-64-v2 -D_CRT_SECURE_NO_WARNINGS" -DREXGLUE_UWP=ON -DCMAKE_TOOLCHAIN_FILE=C:/eden-xbox/tools/uwp-toolchain.cmake -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_PERF_COUNTERS=ON > %L%\uwp-sdk-config.log 2>&1
echo config rc=%ERRORLEVEL%
if errorlevel 1 exit /b 1
if "%1"=="config" exit /b 0
:build
set T=
if not "%2"=="" set T=--target %2
cmake --build %B% %T% -- -k 0 > %L%\uwp-sdk-build.log 2>&1
echo build rc=%ERRORLEVEL%
