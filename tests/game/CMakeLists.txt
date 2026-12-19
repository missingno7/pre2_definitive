# Game-logic unit tests that need no game files.
add_executable(pre2-password-test password_test.cpp)
target_link_libraries(pre2-password-test PRIVATE pre2-game)
pre2_warnings(pre2-password-test)
add_test(NAME game_password COMMAND pre2-password-test)

add_executable(pre2-tables-agree-test tables_agree_test.cpp)
target_link_libraries(pre2-tables-agree-test PRIVATE pre2-game)
pre2_warnings(pre2-tables-agree-test)
add_test(NAME game_tables_agree COMMAND pre2-tables-agree-test)

# The modern camera's controller (game/follow_camera.hpp) against an integer model of the
# player's movement.
add_executable(pre2-follow-camera-test follow_camera_test.cpp)
target_link_libraries(pre2-follow-camera-test PRIVATE pre2-game)
pre2_warnings(pre2-follow-camera-test)
add_test(NAME game_follow_camera COMMAND pre2-follow-camera-test)

# The level segment of a synthesised level whose file graphics outlast the backdrop.
add_executable(pre2-level-segment-test level_segment_test.cpp)
target_link_libraries(pre2-level-segment-test PRIVATE pre2-game)
pre2_warnings(pre2-level-segment-test)
add_test(NAME game_level_segment COMMAND pre2-level-segment-test)
