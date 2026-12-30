if (DEFINED GIT_DIR AND NOT DEFINED BUILD_NUMBER)
    execute_process(
      COMMAND git rev-list --count HEAD
      WORKING_DIRECTORY ${GIT_DIR}
      OUTPUT_VARIABLE BUILD_NUMBER
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
    )
endif()

set(BUILD_FILE "${SRC_DIR}/qcommon/buildnumber.txt")
set(HEADER_FILE "${SRC_DIR}/qcommon/buildnumber.h")

if (NOT DEFINED BUILD_NUMBER OR BUILD_NUMBER STREQUAL "")

    set(BUILD_NUMBER 0)
    if (EXISTS "${BUILD_FILE}")
        file(READ "${BUILD_FILE}" BUILD_NUMBER)
        string(STRIP "${BUILD_NUMBER}" BUILD_NUMBER)
    endif()
    math(EXPR BUILD_NUMBER "${BUILD_NUMBER} + 1")
endif()

set(HEADER_CONTENT "#pragma once
#define BUILD_NUMBER ${BUILD_NUMBER}

#ifdef __cplusplus
extern \"C\" {
#endif
char *getBuildNumber(void);
int getBuildNumberAsInt(void);
#ifdef __cplusplus
}
#endif
")

set(OLD_CONTENT "")
if (EXISTS "${HEADER_FILE}")
    file(READ "${HEADER_FILE}" OLD_CONTENT)
endif()

if (NOT OLD_CONTENT STREQUAL HEADER_CONTENT)
    file(WRITE "${BUILD_FILE}" "${BUILD_NUMBER}\n")
    file(WRITE "${HEADER_FILE}" "${HEADER_CONTENT}")
    message(STATUS "Updated build number to ${BUILD_NUMBER}")
endif()
