# The widescreen margin capture is presentation only (docs/WIDESCREEN.md): a scenario run with
# every margin class, with the reconstruction's allowlist and with no margin records at all must
# write the same full trace (the whole DATA image per tick, the semantic groups and their hashes),
# the same faithful 320x200 frame hashes and the same PCM hashes.
#
#   cmake -DHEADLESS=<pre2-headless> -DDATA=<game folder> -DSCENARIOS=<dir> -DOUT=<dir>
#         -DNAMES=level00;level01;... -P margin_state_test.cmake
foreach(var HEADLESS DATA SCENARIOS OUT NAMES)
  if(NOT DEFINED ${var})
    message(FATAL_ERROR "margin_state_test: ${var} is not set")
  endif()
endforeach()
file(MAKE_DIRECTORY "${OUT}")
foreach(name IN LISTS NAMES)
  foreach(mode none terrain all)
    execute_process(
      COMMAND "${HEADLESS}" --data "${DATA}" --scenario "${SCENARIOS}/${name}.scn"
              --trace "${OUT}/${name}_${mode}.trace" --trace-level full --frames --pcm-hash
              --margin-sources ${mode}
      RESULT_VARIABLE rc OUTPUT_QUIET)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "${name} --margin-sources ${mode}: pre2-headless exited with ${rc}")
    endif()
  endforeach()
  foreach(mode terrain all)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${OUT}/${name}_none.trace" "${OUT}/${name}_${mode}.trace"
                    RESULT_VARIABLE diff)
    if(NOT diff EQUAL 0)
      message(FATAL_ERROR "${name}: the trace with --margin-sources ${mode} differs from the trace without margin records")
    endif()
  endforeach()
  file(REMOVE "${OUT}/${name}_none.trace" "${OUT}/${name}_terrain.trace" "${OUT}/${name}_all.trace")
  message(STATUS "${name}: state, frames and PCM independent of the margin capture")
endforeach()
