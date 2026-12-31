# pre2-headless: the native runner and trace dumper of the offline oracle, and a picture dumper
# (verification/README.md, docs/VERIFICATION.md). Tooling: nothing depends on it.
add_executable(pre2-headless main.cpp scenario.cpp labels.cpp ds_image.cpp trace.cpp)
set_target_properties(pre2-headless PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(pre2-headless PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PRE2_SRC})
target_link_libraries(pre2-headless PRIVATE def::engine pre2-runtime pre2-render)
pre2_warnings(pre2-headless)
if(TARGET pre2-platform)
  target_compile_definitions(pre2-headless PRIVATE PRE2_CLIENT_READBACK=1)
  target_link_libraries(pre2-headless PRIVATE pre2-app pre2-platform)
  if(WIN32 AND TARGET SDL3::SDL3-shared)
    add_custom_command(TARGET pre2-headless POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3-shared> $<TARGET_FILE_DIR:pre2-headless>)
  endif()
  if(PRE2_BUILD_TESTS AND PRE2_GAME_DATA)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
      set(PRE2_CLIENT_RGB_REFERENCES "${PROJECT_SOURCE_DIR}/build/ht/pref" CACHE PATH
        "Read-only original VGA traces used by the SDL picture test")
      foreach(path desktop touch)
        set(output "${CMAKE_CURRENT_BINARY_DIR}/client-rgb-${path}")
        file(MAKE_DIRECTORY "${output}")
        add_test(NAME client_rgb_${path} COMMAND ${Python3_EXECUTABLE} -B
          "${CMAKE_CURRENT_SOURCE_DIR}/client_rgb_test.py" --probe $<TARGET_FILE:pre2-headless>
          --data "${PRE2_GAME_DATA}" --references "${PRE2_CLIENT_RGB_REFERENCES}"
          --scenarios "${PROJECT_SOURCE_DIR}/verification/scenarios" --output "${output}" --path ${path})
        set_tests_properties(client_rgb_${path} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120
          ENVIRONMENT "SDL_RENDER_DRIVER=software")
      endforeach()
    endif()
  endif()
endif()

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
