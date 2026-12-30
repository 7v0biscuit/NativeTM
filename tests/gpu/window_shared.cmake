# As window_frame.cmake, with the window and the renderer on one graphics
# device: the picture never passes through memory. It must look the same, and
# go on when the graphics card is lost. Skips where such a window can't open,
# unless REQUIRE is 1.
# Variables: LAUNCHER, EXE, CHECK, SHOT, RENDERER, DRIVER (SDL's video driver,
# empty for the usual one), REQUIRE (name of the variable that says so).
unset(ENV{SDL_RENDER_DRIVER})
if(DRIVER)
  set(ENV{SDL_VIDEODRIVER} ${DRIVER})
else()
  unset(ENV{SDL_VIDEODRIVER})
endif()
foreach(lose 0 12)
  file(REMOVE ${SHOT})
  set(pace)
  if(lose)
    set(ENV{NATIVETM_TEST_LOSE_GPU} ${lose})
    # The card is lost after so many pictures reach it. On a slow device the
    # frame limit leaves pictures out to keep the game's speed, and fewer than
    # that might arrive: with it off, every one of the 30 does.
    set(pace --frame-limit off)
  endif()
  execute_process(
    COMMAND ${LAUNCHER} --renderer ${RENDERER} --scale 2 --true-colour off --frames 30 ${pace} --screenshot ${SHOT} ${EXE}
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
  message("${out}${err}")
  if(NOT out MATCHES "straight from the graphics card")
    if(REQUIRE AND "$ENV{${REQUIRE}}" STREQUAL "1")
      message(FATAL_ERROR "the ${RENDERER} window does not share the graphics card (exit ${rc})")
    endif()
    message("no shared window here: skipped")
    return()
  endif()
  if(NOT rc EQUAL 0 OR NOT out MATCHES "stopped after 30 frames")
    message(FATAL_ERROR "the shared ${RENDERER} run failed (exit ${rc})")
  endif()
  if(lose AND NOT out MATCHES "starting the renderer again")
    message(FATAL_ERROR "the graphics card was never lost")
  endif()
  execute_process(
    COMMAND ${CHECK} ${SHOT} 360 285 00FF00 301 241 00FF00 418 328 00FF00
            296 285 000000 360 236 000000 10 10 000000
    RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "the shared ${RENDERER} window does not show the rectangle (lost after: ${lose})")
  endif()
endforeach()
