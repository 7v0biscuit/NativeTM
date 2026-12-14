add_library(nativetm_runtime STATIC
  memory.c
  bios.c
  cop.c
  dispatch.c
  log.c
)
target_include_directories(nativetm_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
