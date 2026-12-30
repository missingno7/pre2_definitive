# A local checkout is an explicit opt-in. The default does not search parent directories.
set(DEF_ENGINE "" CACHE PATH "Use a local Definitive Engine source directory instead of the pinned archive")
if(DEF_ENGINE)
    add_subdirectory("${DEF_ENGINE}" "${CMAKE_BINARY_DIR}/engine" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(definitive_engine
        URL https://codeload.github.com/missingno7/definitive_engine/tar.gz/48e32ef80b8a0c88877dbd20f8962882788bb0e6
        URL_HASH SHA256=1aee5dc92a17f647382cd20e1d0145d1648da89269758a843cac1f6d4f26c1bd
        TLS_VERIFY ON)
    FetchContent_MakeAvailable(definitive_engine)
    set(DEF_ENGINE "${definitive_engine_SOURCE_DIR}")
endif()
if(PRE2_CONSOLE)
    set_target_properties(definitive PROPERTIES CXX_EXTENSIONS ON)
endif()
message(STATUS "Definitive Engine: ${DEF_ENGINE}")
