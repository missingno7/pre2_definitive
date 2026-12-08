# Render tests: the enhanced presenter against the faithful renderer on scenes of a real Game.
add_executable(pre2-presenter-test presenter_test.cpp)
target_link_libraries(pre2-presenter-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-presenter-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_presenter COMMAND pre2-presenter-test "${PRE2_GAME_DATA}")
endif()

# The wide map / MODE screens, the identity of the player's overlay, interpolation of the exit sequence.
add_executable(pre2-wide-screens-test wide_screens_test.cpp)
target_link_libraries(pre2-wide-screens-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-wide-screens-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_wide_screens COMMAND pre2-wide-screens-test "${PRE2_GAME_DATA}")
endif()

# Smooth palette fades on the sequences of a real Game (sub-step sampling, properties, rates).
add_executable(pre2-fade-test fade_test.cpp)
target_link_libraries(pre2-fade-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-fade-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_fades COMMAND pre2-fade-test "${PRE2_GAME_DATA}")
endif()

# The follow camera against an integer model of the player's movement (no game data).
add_executable(pre2-follow-camera-test follow_camera_test.cpp)
target_link_libraries(pre2-follow-camera-test PRIVATE pre2-render)
pre2_warnings(pre2-follow-camera-test)
add_test(NAME render_follow_camera COMMAND pre2-follow-camera-test)

# The follow camera in real play: rate independence, drag exactness, coverage, object continuity.
add_executable(pre2-camera-play-test camera_play_test.cpp)
target_link_libraries(pre2-camera-play-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-camera-play-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_camera_play COMMAND pre2-camera-play-test "${PRE2_GAME_DATA}")
endif()
