# Runs the display program with a hardware renderer, then checks the dumped
# frame. Prints the launcher's "not available" line (which the test treats as
# a skip) when there is no device for it.
# Variables: LAUNCHER, EXE, CHECK, DIR, RENDERER (vulkan or dx12).
set(frames 2)
if(LOSE)
  set(frames 4)
endif()
file(REMOVE_RECURSE ${DIR})
execute_process(
  COMMAND ${LAUNCHER} --headless --renderer ${RENDERER} --scale 2 --frames ${frames} --dump ${DIR} ${EXE}
  OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
message("${out}${err}")
if(out MATCHES "is not available on this machine")
  return()
endif()
if(NOT rc EQUAL 0 OR NOT out MATCHES "stopped after ${frames} frames")
  message(FATAL_ERROR "the ${RENDERER} run failed (exit ${rc})")
endif()
if(LOSE AND NOT out MATCHES "starting the renderer again")
  message(FATAL_ERROR "the card was not lost")
endif()
execute_process(
  COMMAND ${CHECK} ${DIR}/frame_000${frames}.bmp 120 95 00FF00 100 80 00FF00 139 109 00FF00
          99 80 000000 140 95 000000 10 10 000000
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the ${RENDERER} frame does not show the rectangle")
endif()
