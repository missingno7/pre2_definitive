# pre2-app: the playable session (game + renderer + audio output stage) for the shell. No SDL.
add_library(pre2-app STATIC
    audio_pipe.cpp
    game_session.cpp
)
target_include_directories(pre2-app PUBLIC ${PRE2_SRC})
target_link_libraries(pre2-app PUBLIC pre2-runtime pre2-render pre2-audio)
pre2_warnings(pre2-app)
