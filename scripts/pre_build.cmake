if (WIN32)
  set(SCRIPT_EXT .cmd)
else()
  set(SCRIPT_EXT .sh)
endif()

add_dependencies(${PROJECT_NAME} update_build_number)

set_target_properties(${PROJECT_NAME} PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${BIN_DIR}/$<CONFIG>"
)

target_compile_definitions(${PROJECT_NAME} PUBLIC WIN32 _CONSOLE _MBCS)

if (WIN32)

  if (DEFINED CICD)
    message("===== BUILDING FOR GITHUB ACTIONS =====")

    if (NOT DEFINED DXSDK_DIR)
      message(FATAL_ERROR "DXSDK_DIR needs to be set to the nuget location, this can be done with -DDXSDK_DIR=")
    endif()

    message("DXSDK_DIR: ${DXSDK_DIR}")

    set(DXSDK_INC_DIR ${DXSDK_DIR}/include)
    set(DXSDK_LIB_DIR ${DXSDK_DIR}/${CMAKE_BUILD_TYPE}/lib/${SUQOS_ARCH})
    message("DXSDK_LIB_DIR: ${DXSDK_LIB_DIR}")
  else()
    message("===== BUILDING FOR LOCAL DXSDK =====")
    set(DXSDK_DIR $ENV{DXSDK_DIR})
    set(DXSDK_INC_DIR ${DXSDK_DIR}/include)
    set(DXSDK_LIB_DIR ${DXSDK_DIR}/lib/${SUQOS_ARCH})
  endif()

endif()

target_include_directories(${PROJECT_NAME} PUBLIC ${SRC_DIR})
target_include_directories(${PROJECT_NAME} PUBLIC ${DEPS_DIR})

target_include_directories(${PROJECT_NAME} PUBLIC ${DXSDK_INC_DIR})

target_link_directories(${PROJECT_NAME} PUBLIC ${DXSDK_LIB_DIR})

if(SUQOS_RELEASE_ASSERTS)
  target_compile_definitions(${PROJECT_NAME} PRIVATE RELEASE_ASSERTS)
endif()

target_link_options(${PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:/DEBUG>")
target_link_options(${PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:/OPT:REF>")
target_link_options(${PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:/OPT:ICF>")

target_link_options(${PROJECT_NAME} PRIVATE /machine:${SUQOS_ARCH})

target_link_options(${PROJECT_NAME} PRIVATE /STACK:8388608)
set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)

# System libraries only from System32: in the game folder lies the d3d9.dll of the Client mod.
target_link_options(${PROJECT_NAME} PRIVATE /DEPENDENTLOADFLAG:0x800)

target_link_directories(${PROJECT_NAME} PUBLIC "${DEPS_DIR}/bink2")

target_link_options(${PROJECT_NAME} PRIVATE /DELAYLOAD:bink2w64.dll)
target_link_libraries(${PROJECT_NAME} PUBLIC delayimp.lib)

target_link_libraries(${PROJECT_NAME} PUBLIC
        winmm.lib
        imm32.lib
        wsock32.lib
        bink2w64.lib
        hid.lib
        setupapi.lib
        bcrypt.lib
        d3d9.lib
        powrprof.lib
        ws2_32.lib
        kernel32.lib
        user32.lib
        gdi32.lib
        advapi32.lib
        shell32.lib
        ole32.lib
        ddraw.lib
        winspool.lib
        comdlg32.lib
        oleaut32.lib
        uuid.lib
        odbc32.lib
        odbccp32.lib
)

set_property(TARGET ${PROJECT_NAME} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
