# The runtime: logical clocks and the whole lifecycle as explicit state machines.
file(GLOB PRE2_RUNTIME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
add_library(pre2-runtime STATIC ${PRE2_RUNTIME_SOURCES})
target_link_libraries(pre2-runtime PUBLIC pre2-game pre2-audio)
pre2_warnings(pre2-runtime)
