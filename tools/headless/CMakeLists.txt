# pre2-headless: the native runner and trace dumper of the offline oracle, and a picture dumper
# (verification/README.md, docs/VERIFICATION.md). Tooling: nothing depends on it.
add_executable(pre2-headless main.cpp scenario.cpp labels.cpp ds_image.cpp trace.cpp)
set_target_properties(pre2-headless PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(pre2-headless PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PRE2_SRC})
target_link_libraries(pre2-headless PRIVATE def::engine pre2-runtime pre2-render)
pre2_warnings(pre2-headless)

# The game state does not depend on the widescreen margin capture (docs/WIDESCREEN.md).
if(PRE2_BUILD_TESTS AND PRE2_GAME_DATA)
  set(margin_scenarios level00 level01 level02 level03 level04 level05 level06 level07 level08 level09
      level0A level0B level0C level0D level0E level0F respawn checkpoint expert_new warp_bonus boss02)
  add_test(NAME headless_margin_state_independent
           COMMAND ${CMAKE_COMMAND} -DHEADLESS=$<TARGET_FILE:pre2-headless> -DDATA=${PRE2_GAME_DATA}
                   -DSCENARIOS=${CMAKE_CURRENT_SOURCE_DIR}/../../verification/scenarios
                   -DOUT=${CMAKE_CURRENT_BINARY_DIR}/margin_state "-DNAMES=${margin_scenarios}"
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/margin_state_test.cmake)
endif()
