# pre2-headless: the native runner and trace dumper of the offline oracle, and a picture dumper
# (verification/README.md, docs/VERIFICATION.md). Tooling: nothing depends on it.
add_executable(pre2-headless main.cpp scenario.cpp labels.cpp ds_image.cpp trace.cpp)
set_target_properties(pre2-headless PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(pre2-headless PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PRE2_SRC})
target_link_libraries(pre2-headless PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-headless)
