# pre2-audio: the original tracker and mixer driven by semantic commands, plus the separate
# non-faithful output stage. Depends on pre2-core only; the engine owns no clock, thread or device.
add_library(pre2-audio STATIC
    engine.cpp
    module.cpp
    sequencer.cpp
    enhanced_engine.cpp
    output_stage.cpp
    core/audio_core.c
    core/audio_assets.c
    core/audio_tracker.c
    core/audio_mix.c
    core/audio_reference.c)
target_include_directories(pre2-audio PUBLIC ${PRE2_SRC})
target_link_libraries(pre2-audio PUBLIC pre2-core)
target_compile_features(pre2-audio PUBLIC cxx_std_20)
pre2_warnings(pre2-audio)
