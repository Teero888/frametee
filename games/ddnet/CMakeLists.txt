# DDNet game module, and the one of Unique Race, a mod of DDNet.
#
# A shared library built against the ABI header. It links ddnet_physics because
# that is this game's physics, cglm for its own maths and stb for image decoding;
# the engine neither knows nor cares what a module links.
#
# The sources are built twice: as DDNet (ddnet.so, the DDNet backend of the
# physics) and as Unique Race (unique.so, its Unique backend, a library of its
# own: unique_physics), a backend of DDNet (ft_game_info::backend_of).

cmake_minimum_required(VERSION 3.14)

# The physics is ddnet_physics: its optimized backend, with its event build
# (ddnet_ev_*) for the worlds whose effects are shown, heard or exported.
#
# One copy of it at runtime rather than one per binary: game modules are
# dlopened privately, so anything that wants this game's physics would link its
# own static copy, with its own count of worlds that ddnet_world_copy relies on.
# A shared library gives the module and every plugin written for this game the
# same one. It exports only its own functions (ddnet_*).
#
# Windows keeps the static arrangement.
set(FRAMETEE_DDNET_PHYSICS_DIR "${CMAKE_SOURCE_DIR}/libs/ddnet_physics" CACHE PATH
    "The ddnet_physics checkout the DDNet game is built with")
if(NOT TARGET ddnet_physics)
    # (its map loader is a submodule of its own, which a checkout made before
    # the physics was switched does not have yet)
    if(NOT EXISTS "${FRAMETEE_DDNET_PHYSICS_DIR}/libs/ddnet_map_loader/CMakeLists.txt")
        message(FATAL_ERROR "ddnet_physics at ${FRAMETEE_DDNET_PHYSICS_DIR} has no map loader: "
                            "run `git submodule update --init --recursive`")
    endif()
    set(DDNET_PHYSICS_BACKEND ddnet_optimized CACHE STRING "" FORCE)
    set(DDNET_PHYSICS_EVENTS ON CACHE BOOL "" FORCE)
    set(DDNET_PHYSICS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(DDNET_PHYSICS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    if(NOT WIN32)
        set(DDNET_PHYSICS_SHARED ON CACHE BOOL "" FORCE)
    endif()
    # Build for whatever CPU is doing the build: maximum optimization, always
    # correct. (-march=native picks up AVX2 on modern hardware, SSE4 on older.)
    if(NOT MSVC)
        set(DDNET_PHYSICS_NATIVE ON CACHE BOOL "" FORCE)
        set(DDNET_PHYSICS_ARCH "" CACHE STRING "" FORCE)
    endif()
    add_subdirectory(${FRAMETEE_DDNET_PHYSICS_DIR} ${CMAKE_BINARY_DIR}/libs/ddnet_physics)
endif()
# The physics of Unique Race: the same checkout and settings, its backend, under
# another name.
if(NOT TARGET unique_physics)
    set(DDNET_PHYSICS_TARGET unique_physics)
    set(DDNET_PHYSICS_BACKEND unique_optimized)
    add_subdirectory(${FRAMETEE_DDNET_PHYSICS_DIR} ${CMAKE_BINARY_DIR}/libs/unique_physics)
    unset(DDNET_PHYSICS_TARGET)
    unset(DDNET_PHYSICS_BACKEND)
endif()

if(NOT TARGET ddnet_ghost)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(SAVED_SHARED_LIB ${SHARED_LIB})
    set(SHARED_LIB OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_SOURCE_DIR}/libs/ddnet_ghost ${CMAKE_BINARY_DIR}/libs/ddnet_ghost)
    set(SHARED_LIB ${SAVED_SHARED_LIB} CACHE BOOL "" FORCE)
endif()
if(TARGET ddnet_ghost)
    set_target_properties(ddnet_ghost PROPERTIES
        POSITION_INDEPENDENT_CODE ON
    )
endif()

# The map loader is a static library that the module links too (it loads the
# maps it hands the physics), so it has to be usable inside a shared object.
set_target_properties(ddnet_physics unique_physics PROPERTIES BUILD_RPATH_USE_ORIGIN ON)
if(TARGET ddnet_map_loader)
    set_target_properties(ddnet_map_loader PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# The sources of both modules. Unique Race plays and writes DDNet's demos too
# (recordings replayed on the timeline, the demo export).
set(DD_COMMON_SOURCES
    ddnet_game.c
    dd_input_effects.c
    dd_gfx.c
    dd_text.c
    dd_render.c
    dd_overlays.c
    dd_particles.c
    dd_anim_data.c
    dd_anim_system.c
    dd_map.c
    dd_map_design.c
    dd_map_math.c
    dd_maps.c
    dd_imgui.c
    dd_skin_browser.c
    dd_player_panel.c
    dd_race_hud.c
    dd_speed_hud.c
    dd_assets.c
    dd_assets_window.c
    dd_profile.c
    dd_events.c
    dd_audio.c
    dd_map_sounds.c
    dd_ghost.c
    dd_export.c
    dd_demo.c
    dd_recording.c
    dd_recording_impl.c
    # cJSON is compiled straight in; it is one file and the editor's copy is not
    # a library a module can link against.
    ${CMAKE_SOURCE_DIR}/libs/cjson/cJSON.c
)

# The demo library is header-only; its reconstruction replays DDNet's physics bit for bit, so its
# file must never be built with anything that changes float results.
if(NOT MSVC)
    set_source_files_properties(dd_recording_impl.c PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-fno-fast-math")
endif()

find_package(CURL REQUIRED)
find_package(Freetype REQUIRED)

# Map sounds are Ogg Opus (dd_map_sounds.c), decoded with opusfile as DDNet
# does. Opus builds with its own CMake; ogg and opusfile are a few files each.
include(FetchContent)
FetchContent_Declare(dd_ogg
    URL https://downloads.xiph.org/releases/ogg/libogg-1.3.5.tar.gz
    URL_HASH SHA256=0eb4b4b9420a0f51db142ba3f9c64b333f826532dc0f48c6410ae51f4799b664
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
FetchContent_Declare(dd_opus
    URL https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz
    URL_HASH SHA256=65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)
FetchContent_Declare(dd_opusfile
    URL https://downloads.xiph.org/releases/opus/opusfile-0.12.tar.gz
    URL_HASH SHA256=118d8601c12dd6a44f52423e68ca9083cc9f2bfe72da7a8c1acb22a80ae3550b
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(dd_ogg dd_opus dd_opusfile)
set_target_properties(opus PROPERTIES POSITION_INDEPENDENT_CODE ON)

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ogg/include/ogg/config_types.h
    "#ifndef __CONFIG_TYPES_H__\n#define __CONFIG_TYPES_H__\n#include <stdint.h>\n"
    "typedef int16_t ogg_int16_t;\ntypedef uint16_t ogg_uint16_t;\ntypedef int32_t ogg_int32_t;\n"
    "typedef uint32_t ogg_uint32_t;\ntypedef int64_t ogg_int64_t;\ntypedef uint64_t ogg_uint64_t;\n#endif\n")
add_library(dd_opusfile STATIC
    ${dd_ogg_SOURCE_DIR}/src/bitwise.c
    ${dd_ogg_SOURCE_DIR}/src/framing.c
    ${dd_opusfile_SOURCE_DIR}/src/info.c
    ${dd_opusfile_SOURCE_DIR}/src/internal.c
    ${dd_opusfile_SOURCE_DIR}/src/opusfile.c
    ${dd_opusfile_SOURCE_DIR}/src/stream.c)
target_include_directories(dd_opusfile SYSTEM PUBLIC
    ${CMAKE_CURRENT_BINARY_DIR}/ogg/include
    ${dd_ogg_SOURCE_DIR}/include
    ${dd_opusfile_SOURCE_DIR}/include)
target_link_libraries(dd_opusfile PUBLIC opus)
set_target_properties(dd_opusfile PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    target_compile_options(dd_opusfile PRIVATE -w)
endif()

foreach(game ddnet unique)
    set(physics ${game}_physics)
    add_library(${game}_game MODULE ${DD_COMMON_SOURCES})

    set_target_properties(${game}_game PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${game}"
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        C_VISIBILITY_PRESET hidden
    )
    if(UNIX AND NOT APPLE)
        set_target_properties(${game}_game PROPERTIES
            INSTALL_RPATH "$ORIGIN/../libs/${physics}:$ORIGIN/../libs/ddnet_physics/libs/ddnet_map_loader"
        )
    endif()

    target_include_directories(${game}_game PRIVATE
        ${FRAMETEE_ABI_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/libs/stb
        ${CMAKE_SOURCE_DIR}/libs/cjson
        ${CMAKE_SOURCE_DIR}/libs
        ${CMAKE_SOURCE_DIR}/libs/ddnet_ghost/include
        # This game draws its own panels with the editor's ImGui. Only the headers
        # are needed: the ig* symbols resolve against the host executable at load
        # time, exactly as the bundled plugins do.
        ${CMAKE_SOURCE_DIR}/libs/cimgui
        ${CMAKE_SOURCE_DIR}/libs/cimgui/imgui
    )

    target_compile_definitions(${game}_game PRIVATE CIMGUI_DEFINE_ENUMS_AND_STRUCTS)

    target_link_libraries(${game}_game PRIVATE ${physics} ddnet_ghost cglm CURL::libcurl Freetype::Freetype dd_opusfile)

    if(NOT MSVC)
        target_compile_options(${game}_game PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()

    # Windows resolves every symbol at link time, so the ig* calls above cannot be
    # left dangling for the loader the way they are on ELF. The module links the
    # host executable's import library instead, exactly as the bundled plugins do.
    if(WIN32 AND TARGET frametee)
        target_link_libraries(${game}_game PRIVATE frametee)
    endif()
endforeach()
