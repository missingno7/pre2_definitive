# Asset layer: the original file formats decoded into typed data (docs/ARCHITECTURE.md).
add_library(pre2-assets STATIC
    sqz.c
    codec.cpp
    integrity.cpp
    music.cpp
    source.cpp
    types.cpp
    pictures.cpp
    font.cpp
    sprites.cpp
    tiles.cpp
    level.cpp
    level_state.cpp
    store.cpp
    exe_tables.cpp)
target_include_directories(pre2-assets PUBLIC ${PRE2_SRC})
target_compile_features(pre2-assets PUBLIC cxx_std_20)
set_target_properties(pre2-assets PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                                             CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(pre2-assets PUBLIC pre2-core def::engine)
pre2_warnings(pre2-assets)
