# Runtime tests: a run is a function of its configuration and input schedule.
add_executable(pre2-determinism-test determinism_test.cpp)
target_link_libraries(pre2-determinism-test PRIVATE pre2-runtime)
pre2_warnings(pre2-determinism-test)
if(PRE2_GAME_DATA)
  add_test(NAME runtime_determinism COMMAND pre2-determinism-test "${PRE2_GAME_DATA}")
endif()
