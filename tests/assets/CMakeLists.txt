# Asset layer tests. They need the original game files: set PRE2_GAME_DATA (or the environment
# variable of the same name); without them the test reports "skipped" (exit code 77).
add_executable(pre2-assets-tests test_assets.cpp)
target_link_libraries(pre2-assets-tests PRIVATE pre2-assets)
target_include_directories(pre2-assets-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
pre2_warnings(pre2-assets-tests)

add_test(NAME assets COMMAND pre2-assets-tests "${PRE2_GAME_DATA}")
set_tests_properties(assets PROPERTIES SKIP_RETURN_CODE 77)
