# Toolchain for UWP builds with clang + Ninja from a "vcvarsall x64 store" environment.
# Link only WindowsApp.lib (the app-partition umbrella library), also inside CMake's try_compile checks.
set(CMAKE_C_STANDARD_LIBRARIES "-lWindowsApp -loldnames" CACHE STRING "Standard C libraries (UWP)")
set(CMAKE_CXX_STANDARD_LIBRARIES "-lWindowsApp -loldnames" CACHE STRING "Standard C++ libraries (UWP)")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CMAKE_C_STANDARD_LIBRARIES CMAKE_CXX_STANDARD_LIBRARIES)
