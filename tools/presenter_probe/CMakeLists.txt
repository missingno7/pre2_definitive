# pre2-presenter-probe: runs a headless Game through the enhanced presenter and writes PNGs of
# chosen times and settings (development aid).
add_executable(pre2-presenter-probe main.cpp)
set_target_properties(pre2-presenter-probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(pre2-presenter-probe PRIVATE pre2-runtime pre2-render)
pre2_warnings(pre2-presenter-probe)
