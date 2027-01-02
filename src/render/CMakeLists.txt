# Renderer: Scene + decoded assets -> indexed picture (docs/ARCHITECTURE.md). Uses the Scene
# header of src/game (header-only types, no pre2-game link needed).
add_library(pre2-render STATIC
    frame.cpp
    assets.cpp
    pack.cpp
    painted_light.cpp
    blit.cpp
    faithful.cpp
    screens.cpp
    regions.cpp
    motion.cpp
    camera_debug.cpp
    scene_compare.cpp
    presenter.cpp)
target_include_directories(pre2-render PUBLIC ${PRE2_SRC})
target_compile_features(pre2-render PUBLIC cxx_std_20)
set_target_properties(pre2-render PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(pre2-render PUBLIC pre2-assets pre2-core)
pre2_warnings(pre2-render)
