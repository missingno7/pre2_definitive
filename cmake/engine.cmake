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
        URL https://codeload.github.com/missingno7/definitive_engine/tar.gz/9770a0d7f503a0f69183b0a091fbf8ac95a1e31f
        URL_HASH SHA256=7d5eb0688dd33e4c63360e71b56f333a8f7d91a801cd8489dc322218c0acd4c5
        TLS_VERIFY ON)
    FetchContent_MakeAvailable(definitive_engine)
    set(DEF_ENGINE "${definitive_engine_SOURCE_DIR}")
endif()
if(PRE2_CONSOLE)
    set_target_properties(definitive PROPERTIES CXX_EXTENSIONS ON)
endif()
message(STATUS "Definitive Engine: ${DEF_ENGINE}")
