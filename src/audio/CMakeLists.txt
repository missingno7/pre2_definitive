# pre2-audio: the original tracker and mixer driven by semantic commands.
add_library(pre2-audio STATIC
    engine.cpp
    resampler.cpp
    module.cpp
    sequencer.cpp
    enhanced_engine.cpp
    pack.cpp
    core/data_segment.cpp
    core/loader.cpp
    core/mixer.cpp
    core/quirks.cpp
    core/tracker.cpp)
target_include_directories(pre2-audio PUBLIC ${PRE2_SRC})
target_link_libraries(pre2-audio PUBLIC pre2-core PRIVATE def::engine)
target_compile_features(pre2-audio PUBLIC cxx_std_20)
pre2_warnings(pre2-audio)
