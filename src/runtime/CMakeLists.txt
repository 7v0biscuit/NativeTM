add_library(nativetm_runtime STATIC
  memory.c
  io.c
  dma.c
  irq.c
  timing.c
  result.c
  own_view.c
  stats.c
  imports.c
  show.c
  bios.c
  bios_libc.c
  bios_card.c
  cop.c
  precise.c
  cdrom.c
  sio.c
  spu.c
  mdec.c
  wav.c
  input_script.c
  menu_script.c
  dispatch.c
  capture.c
  resample.c
  log.c
)
target_include_directories(nativetm_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_runtime PUBLIC nativetm_gte nativetm_gpu nativetm_disc nativetm_net nativetm_online)
if(NOT MSVC)
  target_link_libraries(nativetm_runtime PUBLIC m)
endif()
if(NATIVETM_VULKAN)
  # The game launcher (main_game.c, built into each game) offers --renderer vulkan.
  target_link_libraries(nativetm_runtime PUBLIC nativetm_gpu_vulkan)
  target_compile_definitions(nativetm_runtime PUBLIC NATIVETM_HAVE_VULKAN=1)
endif()
if(NATIVETM_WINDOW)
  target_link_libraries(nativetm_runtime PUBLIC nativetm_window nativetm_ingame)
  target_compile_definitions(nativetm_runtime PUBLIC NATIVETM_HAVE_WINDOW=1)
endif()
if(NATIVETM_D3D12)
  # ... and --renderer dx12, the first choice on Windows.
  target_link_libraries(nativetm_runtime PUBLIC nativetm_gpu_d3d12)
  target_compile_definitions(nativetm_runtime PUBLIC NATIVETM_HAVE_D3D12=1)
endif()
