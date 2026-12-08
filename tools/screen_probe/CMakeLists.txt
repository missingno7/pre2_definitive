# pre2-screen-probe: runs the screen machines and renders their scenes to PNG (development aid).
# The screens are compiled from src/runtime directly (there is no runtime library target yet);
# everything they call links from pre2-game.
add_executable(pre2-screen-probe
    main.cpp
    ${PRE2_SRC}/runtime/screens_common.cpp
    ${PRE2_SRC}/runtime/screens_credits.cpp
    ${PRE2_SRC}/runtime/screens_frontend.cpp
    ${PRE2_SRC}/runtime/screens_gameover.cpp
    ${PRE2_SRC}/runtime/screens_map.cpp
    ${PRE2_SRC}/runtime/screens_pictures.cpp)
set_target_properties(pre2-screen-probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(pre2-screen-probe PRIVATE ${PRE2_SRC})
target_link_libraries(pre2-screen-probe PRIVATE pre2-game pre2-render)
pre2_warnings(pre2-screen-probe)
