# Super Mario Bros. game module.
#
# A shared library built against the ABI header around libs/smb_physics, the
# NES game as a library. It runs with the user's ROM.
cmake_minimum_required(VERSION 3.18)

option(FRAMETEE_BUILD_SMB "Build the Super Mario Bros. game module" ON)
if(NOT FRAMETEE_BUILD_SMB)
    return()
endif()

if(NOT EXISTS "${CMAKE_SOURCE_DIR}/libs/smb_physics/CMakeLists.txt")
    message(WARNING "FRAMETEE_BUILD_SMB is ON but libs/smb_physics is missing. "
                    "Run: git submodule update --init --recursive")
    return()
endif()

if(NOT TARGET smb_physics)
    set(SMB_PHYSICS_BACKEND optimized CACHE STRING "" FORCE)
    set(SMB_PHYSICS_TOOLS OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_SOURCE_DIR}/libs/smb_physics ${CMAKE_BINARY_DIR}/libs/smb_physics)
endif()
set_target_properties(smb_physics PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

add_library(smb_game MODULE smb_game.c smb_world.c smb_draw.c smb_sound.c smb_movie.c smb_screen.c)
set_target_properties(smb_game PROPERTIES
    PREFIX ""
    OUTPUT_NAME "smb"
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_VISIBILITY_PRESET hidden
)
target_include_directories(smb_game PRIVATE
    ${FRAMETEE_ABI_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/libs/stb
    # Only the headers: the ig* symbols are the host's.
    ${CMAKE_SOURCE_DIR}/libs/cimgui
    ${CMAKE_SOURCE_DIR}/libs/cimgui/imgui
)
target_compile_definitions(smb_game PRIVATE CIMGUI_DEFINE_ENUMS_AND_STRUCTS)
target_link_libraries(smb_game PRIVATE smb_physics)
if(NOT MSVC)
    target_link_libraries(smb_game PRIVATE m)
    target_compile_options(smb_game PRIVATE -Wall -Wextra)
    # stb_image, for its inflate alone.
    set_source_files_properties(smb_movie.c PROPERTIES COMPILE_OPTIONS "-Wno-unused-function;-Wno-sign-compare")
endif()

# Windows resolves every symbol at link time.
if(WIN32 AND TARGET frametee)
    target_link_libraries(smb_game PRIVATE frametee)
endif()
