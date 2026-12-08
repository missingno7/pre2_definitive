# pre2: the program. For now a platform bring-up (test picture, test tone, key print-out); the
# real game loop replaces test_content in main.cpp, keeping app_loop and options.

set(PRE2_SHELL_SOURCES
    main.cpp
    options.cpp
    app_loop.cpp
    test_content.cpp
)

if(ANDROID)
    # SDLActivity loads libmain.so, which provides SDL_main.
    add_library(pre2 SHARED ${PRE2_SHELL_SOURCES})
    set_target_properties(pre2 PROPERTIES OUTPUT_NAME main)
else()
    add_executable(pre2 ${PRE2_SHELL_SOURCES})
endif()
target_link_libraries(pre2 PRIVATE pre2-platform)
if(COMMAND pre2_warnings)
    pre2_warnings(pre2)
endif()

if(WIN32 AND TARGET SDL3::SDL3-shared)
    # SDL3.dll beside the executable, so it runs from the build tree.
    add_custom_command(TARGET pre2 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:pre2>
        VERBATIM)
endif()
