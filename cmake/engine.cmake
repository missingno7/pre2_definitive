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
        URL https://codeload.github.com/missingno7/definitive_engine/tar.gz/aaf042a0c5127590a4e88249d848bd7c57fbc2e1
        URL_HASH SHA256=31f73166dba45dbb70fcfed6d691b3fa1b6262486f6f888d5355e4121fc4025c
        TLS_VERIFY ON)
    FetchContent_MakeAvailable(definitive_engine)
    set(DEF_ENGINE "${definitive_engine_SOURCE_DIR}")
endif()
if(PRE2_CONSOLE)
    set_target_properties(definitive PROPERTIES CXX_EXTENSIONS ON)
endif()
message(STATUS "Definitive Engine: ${DEF_ENGINE}")
