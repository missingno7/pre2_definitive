# pre2-audio-render: renders a song slot (and effect triggers) to a WAV file in either audio mode
# (development aid, not part of the program).
add_executable(pre2-audio-render main.cpp)
set_target_properties(pre2-audio-render PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(pre2-audio-render PRIVATE pre2-audio pre2-assets def::engine)
pre2_warnings(pre2-audio-render)
