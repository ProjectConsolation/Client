# Offline checkers: no engine, no window. Each is one system with its own main.
file(GLOB ZONE_LIB_SRC CONFIGURE_DEPENDS "${SRC_DIR}/database/zone/*.cpp" "${SRC_DIR}/database/zone/*.h")
list(FILTER ZONE_LIB_SRC EXCLUDE REGEX "zone_check\\.cpp$")

# The zone loader and asset registry that every checker uses.
add_library(suqos_zone STATIC ${ZONE_LIB_SRC}
    zlib_alloc.cpp
    ${DEPS_DIR}/zlib/adler32.c
    ${DEPS_DIR}/zlib/inflate.c
    ${DEPS_DIR}/zlib/infblock.c
    ${DEPS_DIR}/zlib/infcodes.c
    ${DEPS_DIR}/zlib/inffast.c
    ${DEPS_DIR}/zlib/inftrees.c
    ${DEPS_DIR}/zlib/infutil.c
    ${DEPS_DIR}/zlib/uncompr.c
    ${DEPS_DIR}/zlib/zutil.c
)
target_include_directories(suqos_zone PUBLIC ${SRC_DIR} ${DEPS_DIR})
target_compile_options(suqos_zone PUBLIC /W3)

# What joins the systems into SUQOS.exe needs all of them at once: the checkers leave it out.
set(PROGRAM_ONLY_REGEX "(_connect|/cl_keys|/cl_events|/cl_scrn|/cl_console|/cl_mapview|/cl_message|/cl_overlay|/cl_cinematic|/cl_progression|/cl_party|/cl_leaderboards|/cl_gameconsole|/con_channels|/com_main|/com_commands|/com_base|/com_dvarwatch|/com_dvar_rest|/bg_animtree|/r_screenshot|/r_perf|/ui_ingame_settings|/ui_playlists)\\.(cpp|h)$")

function(suqos_checker name)
    set(sources ${ARGN})
    list(FILTER sources EXCLUDE REGEX "${PROGRAM_ONLY_REGEX}")
    add_executable(${name} ${sources})
    target_link_libraries(${name} PRIVATE suqos_zone)
endfunction()

suqos_checker(suqos_zonecheck "${SRC_DIR}/database/zone/zone_check.cpp")

file(GLOB SOUND_SRC CONFIGURE_DEPENDS "${SRC_DIR}/sound/*.cpp" "${SRC_DIR}/sound/*.h")
list(FILTER SOUND_SRC EXCLUDE REGEX "snd_voice_mixer\\.cpp$")
suqos_checker(suqos_soundcheck ${SOUND_SRC} "${SRC_DIR}/win32/snd_decoders.cpp")
set_source_files_properties("${SRC_DIR}/win32/snd_decoders.cpp" PROPERTIES
    COMPILE_DEFINITIONS "MINIMP3_IMPLEMENTATION;MINIMP3_ONLY_MP3")

file(GLOB XANIM_SRC CONFIGURE_DEPENDS "${SRC_DIR}/xanim/*.cpp" "${SRC_DIR}/xanim/*.h")
suqos_checker(suqos_animcheck ${XANIM_SRC} "${SRC_DIR}/qcommon/cm_tracebox.cpp")

file(GLOB CM_SRC CONFIGURE_DEPENDS "${SRC_DIR}/qcommon/cm_*.cpp" "${SRC_DIR}/qcommon/cm_*.h")
suqos_checker(suqos_cmcheck ${CM_SRC})

file(GLOB UI_SRC CONFIGURE_DEPENDS "${SRC_DIR}/ui/*.cpp" "${SRC_DIR}/ui/*.h")
suqos_checker(suqos_menucheck ${UI_SRC})

file(GLOB FX_SRC CONFIGURE_DEPENDS "${SRC_DIR}/EffectsCore/*.cpp" "${SRC_DIR}/EffectsCore/*.h")
suqos_checker(suqos_fxcheck ${FX_SRC})

file(GLOB GFX_SRC CONFIGURE_DEPENDS "${SRC_DIR}/gfx_d3d/*.cpp" "${SRC_DIR}/gfx_d3d/*.h")
# What the assets give back needs the scene.
set(GFX_ONLY_SRC ${GFX_SRC})
list(FILTER GFX_ONLY_SRC EXCLUDE REGEX "r_assets\\.cpp$")
suqos_checker(suqos_gfxcheck ${GFX_ONLY_SRC} zone_host.cpp)
target_compile_definitions(suqos_gfxcheck PRIVATE QOS_GFX_CHECK)
target_include_directories(suqos_gfxcheck PRIVATE "$ENV{DXSDK_DIR}/include")
target_link_directories(suqos_gfxcheck PRIVATE "$ENV{DXSDK_DIR}/lib/x64")
target_link_libraries(suqos_gfxcheck PRIVATE d3d9 user32 gdi32 shell32)

file(GLOB AVM1_SRC CONFIGURE_DEPENDS "${SRC_DIR}/ui/gfx/avm1/*.cpp" "${SRC_DIR}/ui/gfx/avm1/*.h"
    "${SRC_DIR}/ui/gfx/movie/*.cpp" "${SRC_DIR}/ui/gfx/movie/*.h")
suqos_checker(suqos_avm1check ${AVM1_SRC})
target_compile_definitions(suqos_avm1check PRIVATE AVM1_CHECK)

file(GLOB SF_SRC CONFIGURE_DEPENDS "${SRC_DIR}/ui/scaleform/*.cpp" "${SRC_DIR}/ui/scaleform/*.h")
suqos_checker(suqos_moviecheck ${SF_SRC} ${GFX_ONLY_SRC} ${AVM1_SRC} zone_host.cpp)
target_compile_definitions(suqos_moviecheck PRIVATE QOS_MOVIE_CHECK)
target_include_directories(suqos_moviecheck PRIVATE "$ENV{DXSDK_DIR}/include")
target_link_directories(suqos_moviecheck PRIVATE "$ENV{DXSDK_DIR}/lib/x64")
target_link_libraries(suqos_moviecheck PRIVATE d3d9 user32 gdi32 shell32)

# The moving objects of the maps, with the real collision. phys_check.cpp is the other checker: only the solver.
file(GLOB PHYS_MAP_SRC CONFIGURE_DEPENDS "${SRC_DIR}/physics/*.cpp" "${SRC_DIR}/physics/*.h"
    "${SRC_DIR}/DynEntity/*.cpp" "${SRC_DIR}/DynEntity/*.h")
list(APPEND PHYS_MAP_SRC ${CM_SRC} ${XANIM_SRC})
list(FILTER PHYS_MAP_SRC EXCLUDE REGEX "(phys_check|cm_check|anim_check)\\.cpp$")
suqos_checker(suqos_physmapcheck ${PHYS_MAP_SRC} zone_host.cpp)
# The same with a solver that does not stop early: what differs is the stop rule of the DLL.
suqos_checker(suqos_physmapcheckB ${PHYS_MAP_SRC} zone_host.cpp)
target_compile_definitions(suqos_physmapcheckB PRIVATE PHYS_CHECK_NO_TOLERANCE)
suqos_checker(suqos_physmapcheckC ${PHYS_MAP_SRC} zone_host.cpp)
target_compile_definitions(suqos_physmapcheckC PRIVATE PHYS_CHECK_NO_TOLERANCE PHYS_CHECK_MANY_ITERATIONS)

set(XANIM_LIB ${XANIM_SRC})
list(FILTER XANIM_LIB EXCLUDE REGEX "anim_check\\.cpp$")
# A whole map drawn without a window that shows.
file(GLOB SCENE_SRC CONFIGURE_DEPENDS "${SRC_DIR}/gfx_d3d/scene/*.cpp" "${SRC_DIR}/gfx_d3d/scene/*.h")
set(FX_LIB ${FX_SRC})
list(FILTER FX_LIB EXCLUDE REGEX "fx_check\\.cpp$")
suqos_checker(suqos_scenecheck ${SCENE_SRC} ${GFX_SRC} ${XANIM_LIB} ${FX_LIB} "${SRC_DIR}/qcommon/cm_tracebox.cpp" zone_host.cpp)
target_compile_definitions(suqos_scenecheck PRIVATE QOS_SCENE_CHECK)
target_include_directories(suqos_scenecheck PRIVATE "$ENV{DXSDK_DIR}/include")
target_link_directories(suqos_scenecheck PRIVATE "$ENV{DXSDK_DIR}/lib/x64")
target_link_libraries(suqos_scenecheck PRIVATE d3d9 user32 gdi32 shell32)

# The server and the client against each other, without sockets.
file(GLOB CONNECT_SRC CONFIGURE_DEPENDS "${SRC_DIR}/server/*.cpp" "${SRC_DIR}/server/*.h"
    "${SRC_DIR}/client/*.cpp" "${SRC_DIR}/client/*.h")
suqos_checker(suqos_connectcheck ${CONNECT_SRC} "${SRC_DIR}/qcommon/msg_netfields.cpp")

# Movement and weapons of a player on the real maps.
file(GLOB BGAME_SRC CONFIGURE_DEPENDS "${SRC_DIR}/bgame/*.cpp" "${SRC_DIR}/bgame/*.h")
set(CM_LIB ${CM_SRC})
list(FILTER CM_LIB EXCLUDE REGEX "cm_check\\.cpp$")
suqos_checker(suqos_pmovecheck ${BGAME_SRC} ${CM_LIB} ${XANIM_LIB} zone_host.cpp)

# Inverse kinematics; its output goes to work/ik/compare.py, which runs the DLL on the same input.
file(GLOB IK_SRC CONFIGURE_DEPENDS "${SRC_DIR}/ik/*.cpp" "${SRC_DIR}/ik/*.h")
set(BGAME_LIB ${BGAME_SRC})
list(FILTER BGAME_LIB EXCLUDE REGEX "pmove_check\\.cpp$")
suqos_checker(suqos_ikcheck ${IK_SRC} ${BGAME_LIB} ${CM_LIB} ${XANIM_LIB} zone_host.cpp)

# The client game with a player who follows a script: what he sees of himself, frame by frame.
file(GLOB CGAME_SRC CONFIGURE_DEPENDS "${SRC_DIR}/cgame/*.cpp" "${SRC_DIR}/cgame/*.h")
list(FILTER CGAME_SRC EXCLUDE REGEX "cg_buyable_items\\.cpp$")
set(IK_LIB ${IK_SRC})
list(FILTER IK_LIB EXCLUDE REGEX "ik_check\\.cpp$")
suqos_checker(suqos_viewcheck ${CGAME_SRC} ${IK_LIB} ${BGAME_LIB} ${CM_LIB} ${XANIM_LIB} zone_host.cpp)
target_sources(suqos_viewcheck PRIVATE "${SRC_DIR}/ik/ik_connect.cpp" "${SRC_DIR}/bgame/bg_animtree.cpp")

# Needs work/agent_state/vectors.bin (made from the DLL by work/agent_state/make_vectors.py).
add_executable(suqos_netcheck "${SRC_DIR}/qcommon/msg_netfields_check.cpp" "${SRC_DIR}/qcommon/msg_netfields.cpp")
target_include_directories(suqos_netcheck PRIVATE ${SRC_DIR})

# The script engine still belongs to the base, so this one needs the engine's headers.
set(SCRIPT_CHECK_SRC "${SRC_DIR}/script/script_check.cpp" "${SRC_DIR}/universal/q_parse.cpp")
foreach(file animtree compiler host main memorytree parser parsetree stringlist tempmemory variable vm yacc)
    list(APPEND SCRIPT_CHECK_SRC "${SRC_DIR}/script/scr_${file}.cpp")
endforeach()
add_executable(suqos_scriptcheck ${SCRIPT_CHECK_SRC})
target_include_directories(suqos_scriptcheck PRIVATE ${SRC_DIR} ${DEPS_DIR} "$ENV{DXSDK_DIR}/include")
get_target_property(ENGINE_DEFINES SUQOS COMPILE_DEFINITIONS)
target_compile_definitions(suqos_scriptcheck PRIVATE SUQOS_SCRIPT_CHECK ${ENGINE_DEFINES})
target_link_options(suqos_scriptcheck PRIVATE /STACK:8388608)
