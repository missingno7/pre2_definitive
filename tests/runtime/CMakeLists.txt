# Runtime tests: a run is a function of its configuration and input schedule.
add_executable(pre2-determinism-test determinism_test.cpp)
target_link_libraries(pre2-determinism-test PRIVATE pre2-runtime def::engine)
pre2_warnings(pre2-determinism-test)
if(PRE2_GAME_DATA)
  add_test(NAME runtime_determinism COMMAND pre2-determinism-test "${PRE2_GAME_DATA}")
endif()

# The TRUE WIDESCREEN SIMULATION (docs/WIDESCREEN_SIMULATION.md).
add_executable(pre2-wide-sim-test wide_sim_test.cpp)
target_link_libraries(pre2-wide-sim-test PRIVATE pre2-runtime)
pre2_warnings(pre2-wide-sim-test)
if(PRE2_GAME_DATA)
  add_test(NAME wide_sim_480 COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" sim 480)
  add_test(NAME wide_sim_640 COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" sim 640)
  add_test(NAME wide_pools COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" pools)
  add_test(NAME wide_geometry COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" geometry)
  add_test(NAME wide_regions COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" regions)
  add_test(NAME wide_progression_480 COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" progression 480)
  add_test(NAME wide_progression_640 COMMAND pre2-wide-sim-test "${PRE2_GAME_DATA}" progression 640)
endif()

# The start-up: the late-year credits page and the demo log, the skippable intro.
add_executable(pre2-startup-test startup_test.cpp)
target_link_libraries(pre2-startup-test PRIVATE pre2-runtime)
pre2_warnings(pre2-startup-test)
if(PRE2_GAME_DATA)
  add_test(NAME runtime_startup COMMAND pre2-startup-test "${PRE2_GAME_DATA}")
endif()

# Pickups taken while every score-popup record is in use.
add_executable(pre2-pickup-popups-test pickup_popups_test.cpp)
target_link_libraries(pre2-pickup-popups-test PRIVATE pre2-runtime)
pre2_warnings(pre2-pickup-popups-test)
if(PRE2_GAME_DATA)
  add_test(NAME runtime_pickup_popups COMMAND pre2-pickup-popups-test "${PRE2_GAME_DATA}")
endif()

# The Scene's lists are complete around the simulation's window (kMarginReach / kMarginReachY), classic and
# widescreen simulation, and the margin capture does not change the simulation.
add_executable(pre2-scene-coverage-test scene_coverage_test.cpp)
target_link_libraries(pre2-scene-coverage-test PRIVATE pre2-runtime)
pre2_warnings(pre2-scene-coverage-test)
if(PRE2_GAME_DATA)
  add_test(NAME scene_coverage COMMAND pre2-scene-coverage-test "${PRE2_GAME_DATA}")
endif()

# A locked cave plays the same in the widescreen simulation: the ride out of its right edge.
add_executable(pre2-cave-edge-test cave_edge_test.cpp)
target_link_libraries(pre2-cave-edge-test PRIVATE pre2-runtime)
pre2_warnings(pre2-cave-edge-test)
if(PRE2_GAME_DATA)
  add_test(NAME wide_cave_edge COMMAND pre2-cave-edge-test "${PRE2_GAME_DATA}")
endif()

# The modern camera in real play: limits, the player in the picture, bounded motion, caves,
# respawns, the exit, switching it in play, weapons and spawning objects at the window's edge.
add_executable(pre2-modern-camera-test modern_camera_test.cpp)
target_link_libraries(pre2-modern-camera-test PRIVATE pre2-runtime)
pre2_warnings(pre2-modern-camera-test)
if(PRE2_GAME_DATA)
  add_test(NAME runtime_modern_camera COMMAND pre2-modern-camera-test "${PRE2_GAME_DATA}")
endif()

# The responsive controls: taps, early presses, opposite directions, and nothing a player of the
# original could not do.
add_executable(pre2-controls-test controls_test.cpp)
target_link_libraries(pre2-controls-test PRIVATE pre2-runtime)
pre2_warnings(pre2-controls-test)
if(PRE2_GAME_DATA)
  add_test(NAME runtime_controls COMMAND pre2-controls-test "${PRE2_GAME_DATA}")
endif()
