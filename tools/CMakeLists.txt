# Development and verification tools (PRE2_BUILD_TOOLS).
foreach(dir render_probe screen_probe presenter_probe audio_render headless margin_probe)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/CMakeLists.txt")
    add_subdirectory(${dir})
  endif()
endforeach()
