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
add_executable(pre2-platforms-in-view-test platforms_in_view_test.cpp)
target_link_libraries(pre2-platforms-in-view-test PRIVATE pre2-game)
pre2_warnings(pre2-platforms-in-view-test)
if(PRE2_GAME_DATA)
  add_test(NAME game_ceiling_push_cell COMMAND pre2-level-segment-test "${PRE2_GAME_DATA}")
  add_test(NAME game_platforms_in_view COMMAND pre2-platforms-in-view-test "${PRE2_GAME_DATA}")
endif()

add_executable(pre2-sprite-pass-test sprite_pass_test.cpp)
target_link_libraries(pre2-sprite-pass-test PRIVATE pre2-game)
pre2_warnings(pre2-sprite-pass-test)
add_test(NAME game_sprite_pass COMMAND pre2-sprite-pass-test)

add_executable(pre2-tree-branch-test tree_branch_test.cpp)
target_link_libraries(pre2-tree-branch-test PRIVATE pre2-game)
pre2_warnings(pre2-tree-branch-test)
add_test(NAME game_tree_branch COMMAND pre2-tree-branch-test)

add_executable(pre2-score-popup-test score_popup_test.cpp)
target_link_libraries(pre2-score-popup-test PRIVATE pre2-game)
pre2_warnings(pre2-score-popup-test)
add_test(NAME game_score_popup COMMAND pre2-score-popup-test)

add_executable(pre2-camera-step-test camera_step_test.cpp)
target_link_libraries(pre2-camera-step-test PRIVATE pre2-game)
pre2_warnings(pre2-camera-step-test)
add_test(NAME game_camera_step COMMAND pre2-camera-step-test)

add_executable(pre2-unused-cave-test unused_cave_test.cpp)
target_link_libraries(pre2-unused-cave-test PRIVATE pre2-game)
pre2_warnings(pre2-unused-cave-test)
add_test(NAME game_unused_cave COMMAND pre2-unused-cave-test)

add_executable(pre2-rising-block-test rising_block_test.cpp)
target_link_libraries(pre2-rising-block-test PRIVATE pre2-game)
pre2_warnings(pre2-rising-block-test)
add_test(NAME game_rising_block COMMAND pre2-rising-block-test)

add_executable(pre2-hitbox-test hitbox_test.cpp)
target_link_libraries(pre2-hitbox-test PRIVATE pre2-game)
pre2_warnings(pre2-hitbox-test)
add_test(NAME game_hitbox COMMAND pre2-hitbox-test)

# Every authored gorilla op, mirrored state and lowered variant through the production pose solver.
add_executable(pre2-gorilla-pose-test gorilla_pose_manifest_test.cpp)
target_link_libraries(pre2-gorilla-pose-test PRIVATE pre2-game def::engine)
pre2_warnings(pre2-gorilla-pose-test)
add_test(NAME game_gorilla_pose COMMAND pre2-gorilla-pose-test)
