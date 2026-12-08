# pre2-audio tests. The output-stage test needs nothing; the others need the game files
# (PRE2_GAME_DATA); the parity test also needs the reconstruction (PRE2_RECON_DIR) to build its
# reference engine from native/audio*.c, unmodified.

add_executable(audio_output_stage_test output_stage_test.cpp)
target_link_libraries(audio_output_stage_test PRIVATE pre2-audio)
pre2_warnings(audio_output_stage_test)
add_test(NAME audio_output_stage COMMAND audio_output_stage_test)

# Private copy of the SQZ decoder (the asset layer is not a dependency).
add_library(audio_test_sqz STATIC sqz.c)
target_include_directories(audio_test_sqz PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(PRE2_GAME_DATA)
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
        target_link_libraries(audio_parity PRIVATE pre2-audio audio_recon_reference)
        pre2_warnings(audio_parity)
        add_test(NAME audio_parity COMMAND audio_parity ${PRE2_GAME_DATA})
        set_tests_properties(audio_parity PROPERTIES TIMEOUT 1200)
    endif()
endif()
