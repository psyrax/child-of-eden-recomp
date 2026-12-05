# eden - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(eden LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (REXSDK_DIR)
  add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
else ()
  find_package(rexglue 0.11.0 REQUIRED CONFIG)
endif ()
rexglue_project(eden OUTPUT_DIR generated/default)

# Host sources. src/main.cpp stays on the executable.
# Hooks, split by topic (shared declarations in src/eden_common.h, readable game function names in src/eden_names.h).
set(EDEN_HOST_SOURCES
  src/eden_vr.cpp
  src/eden_kinect.cpp
  src/eden_audio_xma.cpp
  src/eden_player.cpp
  src/eden_video.cpp
  src/eden_gpu.cpp
  src/eden_levels.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(eden_common OBJECT ${EDEN_HOST_SOURCES})
rexglue_setup_host_library(eden_common)

if (WIN32)
  add_executable(eden WIN32 src/main.cpp)
else ()
  add_executable(eden src/main.cpp)
endif ()

rexglue_setup_target(eden)
target_link_libraries(eden PRIVATE eden_common)
