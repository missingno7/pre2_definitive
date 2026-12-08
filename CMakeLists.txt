cmake_minimum_required(VERSION 3.20)

project(pre2_definitive VERSION 0.1.0 LANGUAGES C CXX)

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
    set(PRE2_BUILD_TOOLS OFF)
    set(PRE2_BUILD_TESTS OFF)
    set(PRE2_BUILD_VERIFICATION OFF)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(PRE2_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")

function(pre2_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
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
