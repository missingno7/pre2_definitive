# App-layer tests: settings, overlay, touch, progress and level-select models (no game files), the
# pause and the level select with the real game (game files).
if(PRE2_GAME_DATA)
  add_executable(pre2-hd-test hd_test.cpp)
  target_link_libraries(pre2-hd-test PRIVATE pre2-app)
  pre2_warnings(pre2-hd-test)
  add_test(NAME engine_tiles COMMAND pre2-hd-test "${PRE2_GAME_DATA}")
endif()
add_executable(pre2-app-model-test app_model_test.cpp)
target_link_libraries(pre2-app-model-test PRIVATE pre2-app)
pre2_warnings(pre2-app-model-test)
add_test(NAME app_models COMMAND pre2-app-model-test "${CMAKE_CURRENT_BINARY_DIR}/scratch")

add_executable(pre2-app-pause-test pause_test.cpp)
target_link_libraries(pre2-app-pause-test PRIVATE pre2-app)
pre2_warnings(pre2-app-pause-test)
if(PRE2_GAME_DATA)
  add_test(NAME app_pause COMMAND pre2-app-pause-test "${PRE2_GAME_DATA}")
endif()

add_executable(pre2-app-continue-test continue_test.cpp)
target_link_libraries(pre2-app-continue-test PRIVATE pre2-app)
pre2_warnings(pre2-app-continue-test)
if(PRE2_GAME_DATA)
  add_test(NAME app_continue COMMAND pre2-app-continue-test "${PRE2_GAME_DATA}")
endif()

add_executable(pre2-app-gamepad-test gamepad_test.cpp)
target_link_libraries(pre2-app-gamepad-test PRIVATE pre2-app)
pre2_warnings(pre2-app-gamepad-test)
if(PRE2_GAME_DATA)
  add_test(NAME app_gamepad COMMAND pre2-app-gamepad-test "${PRE2_GAME_DATA}")
endif()

# The enhanced audio path: queue control on synthetic assets; with the game files also the session
# with both paths, switched during play.
add_executable(pre2-app-enhanced-pipe-test enhanced_pipe_test.cpp)
target_link_libraries(pre2-app-enhanced-pipe-test PRIVATE pre2-app audio_test_util)
pre2_warnings(pre2-app-enhanced-pipe-test)
add_test(NAME app_enhanced_pipe COMMAND pre2-app-enhanced-pipe-test ${PRE2_GAME_DATA})

# Run-ahead: the picture looked ahead to is the game's own next one, run-ahead shows the delayed
# presentation's pictures one delay earlier, and the next picture reacts to a key.
add_executable(pre2-app-run-ahead-test run_ahead_test.cpp)
target_link_libraries(pre2-app-run-ahead-test PRIVATE pre2-app)
pre2_warnings(pre2-app-run-ahead-test)
if(PRE2_GAME_DATA)
  add_test(NAME run_ahead_exact_0_5 COMMAND pre2-app-run-ahead-test "${PRE2_GAME_DATA}" exact 0 5)
  add_test(NAME run_ahead_exact_6_10 COMMAND pre2-app-run-ahead-test "${PRE2_GAME_DATA}" exact 6 10)
  add_test(NAME run_ahead_exact_11_15 COMMAND pre2-app-run-ahead-test "${PRE2_GAME_DATA}" exact 11 15)
  add_test(NAME run_ahead_pictures COMMAND pre2-app-run-ahead-test "${PRE2_GAME_DATA}" pictures)
  add_test(NAME run_ahead_response COMMAND pre2-app-run-ahead-test "${PRE2_GAME_DATA}" response)
endif()
