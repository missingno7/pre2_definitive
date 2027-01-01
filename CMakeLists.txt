cmake_minimum_required(VERSION 3.20)

project(pre2_definitive VERSION 0.1.2 LANGUAGES C CXX)

# Prehistorik 2 Definitive (docs/ARCHITECTURE.md).
#
# Engine targets, each depending only on those above it; none needs SDL:
#   pre2-core     integer helpers, logical time
#   pre2-assets   original file formats decoded into typed data
#   pre2-game     the game state, tables and simulation routines
#   pre2-audio    the original tracker and mixer
#   pre2-runtime  Game: clocks and the complete lifecycle
#   pre2-render   faithful software renderer and the enhanced presenter
#   pre2-app      settings and overlay models
#   pre2          the SDL3 program (PRE2_BUILD_APP)
# Each directory owns its CMakeLists.txt.

option(PRE2_BUILD_APP "Build the game itself (needs SDL3)" ON)
option(PRE2_BUILD_TOOLS "Build the headless tools" ON)
option(PRE2_BUILD_TESTS "Build the tests" ON)
option(PRE2_BUILD_VERIFICATION "Build the offline oracle (needs a pre2_recon checkout)" OFF)
option(PRE2_WERROR "Treat warnings as errors" OFF)
set(PRE2_RECON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../pre2_recon" CACHE PATH "pre2_recon checkout (verification and table generation only)")
set(PRE2_GAME_DATA "" CACHE PATH "Folder with the original game files (tests that need them are skipped when empty)")

if(ANDROID)
    # SDL exports SDL_main explicitly. Keep the engine's own calls local to
    # libmain.so, including code compiled into the static libraries below.
    set(CMAKE_C_VISIBILITY_PRESET hidden)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
    set(PRE2_BUILD_TOOLS OFF)
    set(PRE2_BUILD_TESTS OFF)
    set(PRE2_BUILD_VERIFICATION OFF)
endif()

# Homebrew consoles (cmake/consoles.cmake): the program alone, as one file.
if(NINTENDO_SWITCH OR VITA)
    set(PRE2_CONSOLE ON)
    set(PRE2_BUILD_TOOLS OFF)
    set(PRE2_BUILD_TESTS OFF)
    set(PRE2_BUILD_VERIFICATION OFF)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(PRE2_CONSOLE)
    set(CMAKE_CXX_EXTENSIONS ON)   # the kits' C library hides POSIX names from strict C++
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(PRE2_TTF "Render UI text at output resolution with SDL3_ttf and the engine font" OFF)
include(cmake/engine.cmake)
set(PRE2_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# Windows resources (version info, optional icon) of the program: needs the RC language.
if(WIN32 AND PRE2_BUILD_APP)
    enable_language(RC)
endif()

# Version stamp: <build>/generated/pre2_build_info.hpp with PRE2_VERSION, PRE2_GIT_DESCRIBE and
# PRE2_VERSION_FULL (cmake/build_info.cmake). Written at configure time and refreshed at every
# build; a target that includes it links pre2-build-info (include directory plus the ordering).
set(PRE2_BUILD_INFO_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(PRE2_BUILD_INFO_HEADER "${PRE2_BUILD_INFO_DIR}/pre2_build_info.hpp")
set(PRE2_BUILD_INFO_ARGS
    -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
    -DVERSION=${PROJECT_VERSION}
    -DCOMMIT=${DEF_PLAYER_COMMIT}
    -DOUT=${PRE2_BUILD_INFO_HEADER}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_info.cmake)
execute_process(COMMAND ${CMAKE_COMMAND} ${PRE2_BUILD_INFO_ARGS})
add_custom_target(pre2-build-info-gen
    COMMAND ${CMAKE_COMMAND} ${PRE2_BUILD_INFO_ARGS}
    BYPRODUCTS ${PRE2_BUILD_INFO_HEADER}
    COMMENT "Version stamp"
    VERBATIM)
add_library(pre2-build-info INTERFACE)
target_include_directories(pre2-build-info INTERFACE "${PRE2_BUILD_INFO_DIR}")
add_dependencies(pre2-build-info pre2-build-info-gen)

function(pre2_warnings target)
    if(MSVC)
        # C4127 (constant condition) fires on deliberate compile-time tests; the CRT's
        # "secure" replacements for fopen and getenv are not portable.
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /wd4127)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        if(PRE2_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -pedantic)
        if(PRE2_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

if(PRE2_BUILD_TESTS)
    enable_testing()
endif()

# A directory joins the build once it has a CMakeLists.txt.
foreach(dir core assets game audio runtime render app)
    if(EXISTS "${PRE2_SRC}/${dir}/CMakeLists.txt")
        add_subdirectory(src/${dir})
    endif()
endforeach()

if(PRE2_BUILD_APP)
    foreach(dir platform shell)
        if(EXISTS "${PRE2_SRC}/${dir}/CMakeLists.txt")
            add_subdirectory(src/${dir})
        endif()
    endforeach()
endif()

if(PRE2_BUILD_TOOLS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/CMakeLists.txt")
    add_subdirectory(tools)
endif()

if(PRE2_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()

if(PRE2_BUILD_VERIFICATION AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/verification/CMakeLists.txt")
    add_subdirectory(verification)
endif()

# ---- install: `cmake --install <build> --prefix <dir>` gives a runnable folder -------------------
# The program, SDL3.dll (Windows), the player's README, the notices and an empty gamedata/ folder.
# Never any game file: gamedata/ gets only PUT_GAME_FILES_HERE.txt (docs/release/).
if(TARGET pre2 AND NOT ANDROID AND NOT PRE2_CONSOLE)
    set(PRE2_RELEASE_DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs/release")
    set(PRE2_VERSION_TEXT "${PROJECT_VERSION}")
    if(WIN32)
        set(PRE2_README_SOURCE "${PRE2_RELEASE_DOCS}/README_windows.txt")
    else()
        set(PRE2_README_SOURCE "${PRE2_RELEASE_DOCS}/README_linux.txt")
    endif()
    # Names that cannot clash with the original game's files when the folder is unpacked into it.
    configure_file("${PRE2_README_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/generated/pre2_definitive.txt" @ONLY)

    install(TARGETS pre2 RUNTIME DESTINATION .)
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/generated/pre2_definitive.txt"
        DESTINATION .)
    install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY.md"
        DESTINATION pre2_definitive_licenses)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" DESTINATION pre2_definitive_licenses RENAME LICENSE.txt)
    install(FILES "${PRE2_RELEASE_DOCS}/PUT_GAME_FILES_HERE.txt" DESTINATION gamedata)
    if(NOT WIN32)
        # Windows has the icon inside the .exe; elsewhere the icon and a launcher entry to adapt.
        install(FILES "${PRE2_RELEASE_DOCS}/pre2_definitive.png" "${PRE2_RELEASE_DOCS}/pre2_definitive.desktop"
            DESTINATION .)
    endif()

    # SDL3 runtime library and its licence (the zlib licence asks for the notice).
    if(TARGET SDL3::SDL3-shared)
        get_target_property(_pre2_sdl_real SDL3::SDL3-shared ALIASED_TARGET)
        if(NOT _pre2_sdl_real)
            set(_pre2_sdl_real SDL3::SDL3-shared)
        endif()
        if(WIN32)
            install(FILES $<TARGET_FILE:${_pre2_sdl_real}> DESTINATION .)
        endif()
        get_filename_component(_pre2_sdl_prefix "${SDL3_DIR}/../../.." ABSOLUTE)
        foreach(_lic "${_pre2_sdl_prefix}/share/licenses/SDL3/LICENSE.txt"
                     "${SDL3_DIR}/../../../LICENSE.txt")
            if(EXISTS "${_lic}")
                install(FILES "${_lic}" DESTINATION pre2_definitive_licenses RENAME SDL3.txt)
                break()
            endif()
        endforeach()
    endif()
endif()
