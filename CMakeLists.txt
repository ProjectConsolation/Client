cmake_minimum_required(VERSION 3.16)

project(SUQOS)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT SUQOS)

set(CMAKE_CXX_STANDARD 20)

add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)

set(USE_ASAN OFF)

option(SUQOS_RELEASE_ASSERTS "Keep the asserts in the Release build" ON)

if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "SUQOS is x64 only. Configure with -A x64 (see scripts/mksln.bat).")
endif()
set(SUQOS_ARCH x64)

set(SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(DEPS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps)

set(SUQOS_BIN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/bin" CACHE PATH "Output folder of the built exe")
set(BIN_DIR ${SUQOS_BIN_DIR})
set(SCRIPTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/scripts)

set(SUQOS_DEPLOY_DIR "" CACHE PATH "Game folder to copy SUQOS.exe into, none by default")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${BIN_DIR})

include(${SCRIPTS_DIR}/extern/increment_build.cmake)

add_subdirectory(${SCRIPTS_DIR}/mp)

add_subdirectory(${SCRIPTS_DIR}/zonecheck)
