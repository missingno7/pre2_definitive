# pre2-audio tests. The output-stage test needs nothing; the others need the game files
# (PRE2_GAME_DATA); the parity test also needs the reconstruction (PRE2_RECON_DIR) to build its
# reference engine from native/audio*.c, unmodified.

add_executable(audio_output_stage_test output_stage_test.cpp)
target_link_libraries(audio_output_stage_test PRIVATE pre2-audio def::engine)
pre2_warnings(audio_output_stage_test)
add_test(NAME audio_output_stage COMMAND audio_output_stage_test)

add_executable(pre2-resampler-test resampler_test.cpp)
target_link_libraries(pre2-resampler-test PRIVATE pre2-audio def::engine)
add_test(NAME audio_resampler COMMAND pre2-resampler-test)

# Private copy of the SQZ decoder (the asset layer is not a dependency).
add_library(audio_test_sqz STATIC sqz.c)
target_include_directories(audio_test_sqz PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(audio_test_util STATIC test_util.cpp)
target_include_directories(audio_test_util PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(audio_test_util PUBLIC pre2-audio audio_test_sqz)
pre2_warnings(audio_test_util)

# The original's data segment, laid out from the engine's state.
add_library(audio_test_segment STATIC data_segment.cpp)
target_include_directories(audio_test_segment PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(audio_test_segment PUBLIC pre2-audio)
pre2_warnings(audio_test_segment)

# The enhanced engine on synthetic assets: needs no game files.
add_executable(audio_enhanced_render_test enhanced_render_test.cpp)
target_link_libraries(audio_enhanced_render_test PRIVATE audio_test_util def::engine)
pre2_warnings(audio_enhanced_render_test)
add_test(NAME audio_enhanced_render COMMAND audio_enhanced_render_test)

# Both engines on damaged modules: needs no game files. A hang is a failure.
add_executable(audio_damaged_module_test damaged_module_test.cpp)
target_link_libraries(audio_damaged_module_test PRIVATE pre2-audio)
pre2_warnings(audio_damaged_module_test)
add_test(NAME audio_damaged_module COMMAND audio_damaged_module_test)
set_tests_properties(audio_damaged_module PROPERTIES TIMEOUT 120)

# The faithful core's quirks against the original's memory layout: needs no game files.
add_executable(audio_faithful_quirks_test faithful_quirks_test.cpp)
target_link_libraries(audio_faithful_quirks_test PRIVATE audio_test_segment)
pre2_warnings(audio_faithful_quirks_test)
add_test(NAME audio_faithful_quirks COMMAND audio_faithful_quirks_test)

if(PRE2_GAME_DATA)
    add_executable(audio_enhanced_sequencer_test enhanced_sequencer_test.cpp)
    target_link_libraries(audio_enhanced_sequencer_test PRIVATE audio_test_util audio_test_segment)
    pre2_warnings(audio_enhanced_sequencer_test)
    add_test(NAME audio_enhanced_sequencer COMMAND audio_enhanced_sequencer_test ${PRE2_GAME_DATA})
    set_tests_properties(audio_enhanced_sequencer PROPERTIES TIMEOUT 900)

    add_executable(audio_enhanced_songs_test enhanced_songs_test.cpp)
    target_link_libraries(audio_enhanced_songs_test PRIVATE audio_test_util)
    pre2_warnings(audio_enhanced_songs_test)
    add_test(NAME audio_enhanced_songs COMMAND audio_enhanced_songs_test ${PRE2_GAME_DATA})
    set_tests_properties(audio_enhanced_songs PROPERTIES TIMEOUT 900)

    add_executable(audio_engine_test engine_test.cpp)
    target_link_libraries(audio_engine_test PRIVATE pre2-audio audio_test_sqz)
    pre2_warnings(audio_engine_test)
    add_test(NAME audio_engine COMMAND audio_engine_test ${PRE2_GAME_DATA})

    if(EXISTS "${PRE2_RECON_DIR}/native/audio.c")
        add_library(audio_recon_reference STATIC
            ref_shim.c
            ${PRE2_RECON_DIR}/native/audio.c
            ${PRE2_RECON_DIR}/native/audio_assets.c
            ${PRE2_RECON_DIR}/native/audio_tracker.c
            ${PRE2_RECON_DIR}/native/audio_mix.c
            ${PRE2_RECON_DIR}/native/assetfs.c)
        target_include_directories(audio_recon_reference PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${PRE2_RECON_DIR} ${PRE2_RECON_DIR}/native)
        target_link_libraries(audio_recon_reference PUBLIC audio_test_sqz)
        # the reference is not ours to lint; it is built as it builds in the reconstruction
        if(NOT MSVC)
            target_compile_options(audio_recon_reference PRIVATE -w -fwrapv)
        endif()

        add_executable(audio_parity parity_test.cpp)
        target_link_libraries(audio_parity PRIVATE audio_test_segment audio_recon_reference)
        pre2_warnings(audio_parity)
        add_test(NAME audio_parity COMMAND audio_parity ${PRE2_GAME_DATA})
        set_tests_properties(audio_parity PROPERTIES TIMEOUT 1200)
    endif()
endif()
