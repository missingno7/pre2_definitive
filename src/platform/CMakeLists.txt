# pre2-platform: everything that calls SDL3 (window, presentation, input, audio output, user
# folders, log). Plain-data interfaces; SDL types stay in the .cpp files and platform_impl.hpp.

# SDL3 on Windows: -DSDL3_DIR=<...>/lib/cmake/SDL3, or the environment variable PRE2_SDL3_DIR.
# On Linux and macOS the system's (or a prefix's) SDL3 package is found normally; on Android the
# SDL3 build of the android/ project provides the package.
if(NOT SDL3_DIR AND DEFINED ENV{PRE2_SDL3_DIR})
    set(SDL3_DIR "$ENV{PRE2_SDL3_DIR}" CACHE PATH "Directory of SDL3Config.cmake")
endif()
find_package(SDL3 CONFIG REQUIRED)

# The program links SDL3 dynamically (SDL3.dll beside the executable on Windows, the app's
# libSDL3.so on Android) unless only a static SDL3 is installed.
if(TARGET SDL3::SDL3)
    set(PRE2_SDL3_TARGET SDL3::SDL3)
else()
    set(PRE2_SDL3_TARGET SDL3::SDL3-shared)
endif()

# Imported targets are directory-scoped; src/shell needs SDL3::SDL3-shared (to copy the DLL).
foreach(_t SDL3::SDL3 SDL3::SDL3-shared SDL3::Headers)
    if(TARGET ${_t})
        get_target_property(_real ${_t} ALIASED_TARGET)
        if(NOT _real)
            set(_real ${_t})
        endif()
        get_target_property(_imported ${_real} IMPORTED)
        if(_imported)
            set_target_properties(${_real} PROPERTIES IMPORTED_GLOBAL TRUE)
        endif()
    endif()
endforeach()

add_library(pre2-platform STATIC
    messages.cpp
    platform.cpp
    platform_input.cpp
    platform_opening.cpp
    platform_present.cpp
    user_folders.cpp
)
target_include_directories(pre2-platform PUBLIC ${PRE2_SRC})
def_audio(pre2-platform)
def_run_log(pre2-platform)
target_link_libraries(pre2-platform PUBLIC def::engine pre2-core ${PRE2_SDL3_TARGET})
if(COMMAND pre2_warnings)
    pre2_warnings(pre2-platform)
endif()
