# pre2-app: the playable session (game + presenter + audio output stage), the settings, the
# overlay and pause dialog, the level select and its progress file, the touch-control models and
# the host that routes input. SDL is used for the shared system menu.
find_package(SDL3 CONFIG REQUIRED)
add_library(pre2-app STATIC
    audio_pipe.cpp
    controls.cpp
    display_layout.cpp
    enhanced_pipe.cpp
    game_session.cpp
    host.cpp
    host_ui.cpp
    level_select.cpp
    menu_settings.cpp
    progress.cpp
    settings.cpp
    touch_controls.cpp
)
target_include_directories(pre2-app PUBLIC ${PRE2_SRC})
target_link_libraries(pre2-app PUBLIC def::engine pre2-runtime pre2-render pre2-audio SDL3::SDL3)
pre2_warnings(pre2-app)
