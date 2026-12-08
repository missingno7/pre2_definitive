# pre2-screen-probe: runs the screen machines and renders their scenes to PNG (development aid).
add_executable(pre2-screen-probe main.cpp)
set_target_properties(pre2-screen-probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(pre2-screen-probe PRIVATE ${PRE2_SRC})
target_link_libraries(pre2-screen-probe PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-screen-probe)
