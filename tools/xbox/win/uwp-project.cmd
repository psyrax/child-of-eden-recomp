@echo off
rem Assemble C:\eden-xbox\project (public repo game\ + recompiled code generated on the desktop) and
rem configure/build eden for the UWP app partition into C:\eden-xbox\build-uwp.
rem Usage: uwp-project.cmd [sync|config|build]   (no argument: all three)
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64 store 10.0.26100.0 >nul 2>&1
if errorlevel 1 (echo ERROR: vcvarsall x64 store failed & exit /b 1)
set "PATH=C:\Program Files\LLVM\bin;%PATH%"
set P=C:\eden-xbox\project
set B=C:\eden-xbox\build-uwp
set L=C:\eden-xbox\logs
if "%1"=="config" goto config
if "%1"=="build" goto build
:sync
if not exist %P% mkdir %P%
robocopy C:\eden-xbox\src\game %P% /E /NFL /NDL /NJH /NJS /XD generated >nul
rem Recompiled code: taken from the desktop Windows build in C:\eden (same SDK 0.11.0 codegen), copied only on this machine.
if not exist %P%\generated robocopy C:\eden\project\generated %P%\generated /E /NFL /NDL /NJH /NJS >nul
echo sync done
if not "%1"=="" exit /b 0
:config
cmake -S %P% -B %B% -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=C:/eden-xbox/tools/uwp-toolchain.cmake -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ "-DCMAKE_C_FLAGS=-march=x86-64-v2 -D_CRT_SECURE_NO_WARNINGS" "-DCMAKE_CXX_FLAGS=-march=x86-64-v2 -D_CRT_SECURE_NO_WARNINGS" -DREXSDK_DIR=C:/eden-xbox/rexglue-sdk -DREXGLUE_UWP=ON -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_PERF_COUNTERS=ON > %L%\uwp-project-config.log 2>&1
echo config rc=%ERRORLEVEL%
if errorlevel 1 exit /b 1
if not "%1"=="" exit /b 0
:build
cmake --build %B% -- -k 0 > %L%\uwp-project-build.log 2>&1
echo build rc=%ERRORLEVEL%
