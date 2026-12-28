cmake_minimum_required(VERSION 3.20)
project(p4fm_standalone CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
  add_compile_options(/MP /utf-8 /W4 /permissive- /EHsc)
  add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

if(NOT WIN32)
  message(FATAL_ERROR "P4U2 Frame Meter Standalone is a Windows-only D3D9 proxy.")
endif()

add_library(p4fm_core STATIC
  src/core/config.cpp
  src/core/defaults.cpp
  src/core/display_meter.cpp
  src/core/frame_meter.cpp
  src/core/game_layout.cpp
  src/core/hitbox.cpp
  src/core/i18n.cpp
  src/core/i18n_table.cpp
  src/core/mode_gate.cpp
  src/core/sigscan.cpp
)
target_include_directories(p4fm_core PUBLIC src/core)

add_library(p4fm_standalone SHARED
  src/standalone/proxy.cpp
  src/standalone/hooks.cpp
  src/standalone/host.cpp
  src/win/overlay.cpp
  src/win/memory.cpp
  src/win/log.cpp
  src/win/d3d9.def
)
target_link_libraries(p4fm_standalone PRIVATE p4fm_core gdi32 user32)
set_target_properties(p4fm_standalone PROPERTIES
  OUTPUT_NAME d3d9
  PREFIX ""
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/standalone"
)

include(CTest)
if(BUILD_TESTING)
  add_executable(p4fm_smoke_test tests/smoke_test.cpp)
  target_link_libraries(p4fm_smoke_test PRIVATE p4fm_core)
  add_test(NAME p4fm_smoke COMMAND p4fm_smoke_test)
endif()
