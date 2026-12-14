# Runs 60 frames in a window (SDL's offscreen driver) with and without the
# frame limit: limited, they can't finish in under about a second (the
# console's 60 frames a second). Variables: LAUNCHER, EXE.
set(ENV{SDL_VIDEODRIVER} offscreen)
set(ENV{SDL_RENDER_DRIVER} software)
set(ENV{SDL_AUDIODRIVER} dummy)
foreach(limit on off)
  execute_process(
    COMMAND ${LAUNCHER} --renderer software --frames 60 --frame-limit ${limit} ${EXE}
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
  message("${out}${err}")
  if(out MATCHES "cannot open a window")
    message("cannot open a window: skipped")
    return()
  endif()
  if(NOT rc EQUAL 0 OR NOT out MATCHES "60 frames in ([0-9]+)\\.([0-9]+) s")
    message(FATAL_ERROR "the windowed run with --frame-limit ${limit} failed (exit ${rc})")
  endif()
  math(EXPR ms "${CMAKE_MATCH_1} * 1000 + ${CMAKE_MATCH_2}")
  # Only a lower bound: a slow machine may take longer either way.
  if(limit STREQUAL "on" AND ms LESS 950)
    message(FATAL_ERROR "60 limited frames took only ${ms} ms, not about 1000")
  endif()
endforeach()
