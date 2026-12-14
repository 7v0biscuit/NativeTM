add_library(nativetm_gpu STATIC
  gpu.c
  gp0.c
)
target_include_directories(nativetm_gpu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
