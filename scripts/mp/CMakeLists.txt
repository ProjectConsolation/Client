message("----- SUQOS -----")

project(SUQOS)

set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /MT /O2 /Ot /MP /W3 /Zi /permissive-")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /MTd /Od /MP /W3 /Zi /permissive-")
add_compile_options(/we4700)

# Everything in src belongs to the program, but the *_check.cpp files: those are the offline checkers (scripts/zonecheck).
file(GLOB_RECURSE SUQOS_SRC CONFIGURE_DEPENDS
    "${SRC_DIR}/*.cpp" "${SRC_DIR}/*.c" "${SRC_DIR}/*.h" "${SRC_DIR}/*.inc" "${SRC_DIR}/*.rc")
list(FILTER SUQOS_SRC EXCLUDE REGEX "_check\\.cpp$")
file(GLOB ZLIB_SRC "${DEPS_DIR}/zlib/*.c" "${DEPS_DIR}/zlib/*.h")
source_group(TREE "${SRC_DIR}" FILES ${SUQOS_SRC})
source_group("zlib" FILES ${ZLIB_SRC})

add_executable(${PROJECT_NAME} ${SUQOS_SRC} ${ZLIB_SRC})

# winsock.h, which windows.h brings along otherwise, has a macro called s_host.
set_source_files_properties("${SRC_DIR}/gfx_d3d/r_cinematic.cpp" PROPERTIES COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN")
set_source_files_properties(${DEPS_DIR}/zlib/deflate.c PROPERTIES COMPILE_DEFINITIONS "FASTEST")
set_source_files_properties(${SRC_DIR}/win32/snd_decoders.cpp PROPERTIES
    COMPILE_DEFINITIONS "MINIMP3_IMPLEMENTATION;MINIMP3_ONLY_MP3")

include(${SCRIPTS_DIR}/pre_build.cmake)
include(${SCRIPTS_DIR}/post_build.cmake)

if (USE_ASAN)
    target_compile_options(${PROJECT_NAME} PRIVATE /fsanitize=address)
    target_link_options(${PROJECT_NAME} PRIVATE /fsanitize=address /LARGEADDRESSAWARE)
endif()
