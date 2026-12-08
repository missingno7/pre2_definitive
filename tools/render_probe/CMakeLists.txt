# pre2-render-probe: renders a synthetic gameplay Scene of one level to a PNG (development aid).
add_executable(pre2-render-probe main.cpp)
set_target_properties(pre2-render-probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(pre2-render-probe PRIVATE pre2-render)
pre2_warnings(pre2-render-probe)
