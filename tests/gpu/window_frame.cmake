# Runs the display program in a window (SDL's offscreen video driver, so no
# screen is needed) and checks the screenshot: the 320x240 picture fills the
# 960x720 window at three window pixels per console pixel. Prints the
# launcher's "not available" line (a skip) when the renderer has no device.
# Variables: LAUNCHER, EXE, CHECK, SHOT, RENDERER.
file(REMOVE ${SHOT})
set(ENV{SDL_VIDEODRIVER} offscreen)
# The offscreen driver has no GPU behind it; SDL's software drawing presents.
set(ENV{SDL_RENDER_DRIVER} software)
execute_process(
  COMMAND ${LAUNCHER} --renderer ${RENDERER} --scale 2 --true-colour off --frames 2 --screenshot ${SHOT} ${EXE}
  OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
message("${out}${err}")
if(out MATCHES "is not available on this machine")
  return()
endif()
if(NOT rc EQUAL 0 OR NOT out MATCHES "stopped after 2 frames")
  message(FATAL_ERROR "the windowed ${RENDERER} run failed (exit ${rc})")
endif()
# Rectangle (100..139, 80..109) -> window (300..419, 240..329).
execute_process(
  COMMAND ${CHECK} ${SHOT} 360 285 00FF00 301 241 00FF00 418 328 00FF00
          296 285 000000 360 236 000000 10 10 000000
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the ${RENDERER} window does not show the rectangle")
endif()
