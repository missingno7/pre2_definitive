# App-layer tests: settings, overlay, touch models (no game files), and the pause (game files).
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
