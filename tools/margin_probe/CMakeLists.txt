# pre2-margin-probe: pop-in, duplicate, handoff and content checks of the widescreen margin
# sources over scripted runs of every level (docs/WIDESCREEN.md).
add_executable(pre2-margin-probe main.cpp)
set_target_properties(pre2-margin-probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(pre2-margin-probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../headless)
target_link_libraries(pre2-margin-probe PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-margin-probe)

if(PRE2_BUILD_TESTS AND PRE2_GAME_DATA)
  add_test(NAME margin_probe_all_levels
           COMMAND pre2-margin-probe "${PRE2_GAME_DATA}" "${CMAKE_CURRENT_BINARY_DIR}" --quiet)
endif()
