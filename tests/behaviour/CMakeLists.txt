# The behaviour corpus: gameplay facts recorded from the reference, replayed on the native game
# (verification/behaviour/README.md). One test per family.
add_executable(pre2-behaviour-test replay_test.cpp)
target_link_libraries(pre2-behaviour-test PRIVATE pre2-runtime)
pre2_warnings(pre2-behaviour-test)
if(PRE2_GAME_DATA)
  file(GLOB corpus CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/corpus/*.txt")
  foreach(f ${corpus})
    get_filename_component(family "${f}" NAME_WE)
    add_test(NAME behaviour_${family} COMMAND pre2-behaviour-test "${PRE2_GAME_DATA}" "${f}")
    set_tests_properties(behaviour_${family} PROPERTIES SKIP_RETURN_CODE 77 LABELS behaviour)
  endforeach()
endif()
