# pre2: the program. Options, data folder, the main loop around app::GameSession.

set(PRE2_SHELL_SOURCES
    main.cpp
    selftest.cpp
    options.cpp
    app_loop.cpp
    notice.cpp
    png.cpp
)

if(ANDROID)
    # SDLActivity loads libmain.so, which provides SDL_main.
    add_library(pre2 SHARED ${PRE2_SHELL_SOURCES})
    set_target_properties(pre2 PROPERTIES OUTPUT_NAME main)
    # The NDK's static libc++ archive has default-visible symbols of its own.
    # Only SDL_main (compiled directly into this target) needs to be public.
    target_link_options(pre2 PRIVATE "LINKER:--exclude-libs,ALL")
else()
    if(WIN32)
        # Windows subsystem: no console window when started from the desktop (the program
        # attaches to the parent console when there is one: platform::connect_terminal).
        # The resource file carries the version info and, when cmake/pre2.ico exists, the icon.
        set(PRE2_RC_VERSION "${PROJECT_VERSION}")
        string(REPLACE "." "," PRE2_RC_VERSION_COMMAS "${PROJECT_VERSION},0")
        if(EXISTS "${PROJECT_SOURCE_DIR}/cmake/pre2.ico")
            set(PRE2_RC_ICON "1 ICON \"${PROJECT_SOURCE_DIR}/cmake/pre2.ico\"")
        else()
            set(PRE2_RC_ICON "")
        endif()
        configure_file("${PROJECT_SOURCE_DIR}/cmake/pre2.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/pre2.rc" @ONLY)
        add_executable(pre2 WIN32 ${PRE2_SHELL_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/pre2.rc")
    else()
        add_executable(pre2 ${PRE2_SHELL_SOURCES})
    endif()
    # The file name of the program: pre2_definitive.exe / pre2_definitive. It must differ from the
    # original game's PRE2.EXE (Windows names are case-insensitive). The target stays `pre2`.
    set_target_properties(pre2 PROPERTIES OUTPUT_NAME pre2_definitive)
    if(MINGW)
        # Only SDL3.dll beside the executable: the compiler runtime and winpthreads are linked in.
        target_link_options(pre2 PRIVATE -static)
    endif()
    if(UNIX AND NOT APPLE AND NOT PRE2_CONSOLE)
        # A packaged libSDL3.so beside the executable is found without LD_LIBRARY_PATH.
        set_target_properties(pre2 PROPERTIES BUILD_WITH_INSTALL_RPATH OFF INSTALL_RPATH "$ORIGIN")
    elseif(APPLE)
        set_target_properties(pre2 PROPERTIES INSTALL_RPATH "@executable_path")
    endif()
endif()
target_link_libraries(pre2 PRIVATE pre2-app pre2-platform pre2-build-info)
if(COMMAND pre2_warnings)
    pre2_warnings(pre2)
endif()
if(PRE2_CONSOLE)
    include("${PROJECT_SOURCE_DIR}/cmake/consoles.cmake")
endif()

if(PRE2_TTF)
    include("${DEF_ENGINE}/cmake/Overlay.cmake")
    if(ANDROID)
        set(BUILD_SHARED_LIBS OFF)
    endif()
    def_overlay(pre2 INSTALL)
    target_compile_definitions(pre2-platform PUBLIC PRE2_TTF)
elseif(WIN32 AND TARGET SDL3::SDL3-shared)
    # SDL3.dll beside the executable, so it runs from the build tree.
    add_custom_command(TARGET pre2 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:pre2>
        VERBATIM)
endif()
