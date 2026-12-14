add_library(nativetm_runtime STATIC
  memory.c
  io.c
  dma.c
  irq.c
  timing.c
  bios.c
  cop.c
  dispatch.c
  log.c
)
target_include_directories(nativetm_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_runtime PUBLIC nativetm_gpu)
