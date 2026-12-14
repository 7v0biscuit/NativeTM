# Runs the display program with the Vulkan renderer, then checks the dumped
# frame. Prints the launcher's "not available" line (which the test treats as
# a skip) when there is no Vulkan device.
# Variables: LAUNCHER, EXE, CHECK, DIR.
file(REMOVE_RECURSE ${DIR})
execute_process(
  COMMAND ${LAUNCHER} --headless --renderer vulkan --scale 2 --frames 2 --dump ${DIR} ${EXE}
  OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
message("${out}${err}")
if(out MATCHES "Vulkan is not available on this machine")
  return()
endif()
if(NOT rc EQUAL 0 OR NOT out MATCHES "stopped after 2 frames")
  message(FATAL_ERROR "the Vulkan run failed (exit ${rc})")
endif()
execute_process(
  COMMAND ${CHECK} ${DIR}/frame_0002.bmp 120 95 00FF00 100 80 00FF00 139 109 00FF00
          99 80 000000 140 95 000000 10 10 000000
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the Vulkan frame does not show the rectangle")
endif()
