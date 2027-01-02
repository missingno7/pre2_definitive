# Render tests: the enhanced presenter against the faithful renderer on scenes of a real Game.
add_executable(pre2-presenter-test presenter_test.cpp)
target_link_libraries(pre2-presenter-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-presenter-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_presenter COMMAND pre2-presenter-test "${PRE2_GAME_DATA}")
endif()

add_executable(pre2-sprite-test sprite_test.cpp)
target_link_libraries(pre2-sprite-test PRIVATE pre2-render)
pre2_warnings(pre2-sprite-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_indexed_sprites COMMAND pre2-sprite-test "${PRE2_GAME_DATA}")
endif()

# The foreground tiles of an interpolating presentation: one rule in every picture, always on top.
add_executable(pre2-foreground-test foreground_test.cpp)
target_link_libraries(pre2-foreground-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-foreground-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_foreground COMMAND pre2-foreground-test "${PRE2_GAME_DATA}")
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


add_executable(pre2-frame-history-test frame_history_test.cpp)
target_link_libraries(pre2-frame-history-test PRIVATE pre2-render)
add_test(NAME render_frame_history COMMAND pre2-frame-history-test)

# Painted art of a pack in the dark room and in fades to black.
add_executable(pre2-painted-light-test painted_light_test.cpp)
target_link_libraries(pre2-painted-light-test PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-painted-light-test)
if(PRE2_GAME_DATA)
  add_test(NAME render_painted_light COMMAND pre2-painted-light-test "${PRE2_GAME_DATA}")
endif()
