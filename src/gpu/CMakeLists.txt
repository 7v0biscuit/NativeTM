add_library(nativetm_gpu STATIC
  gpu.c
  gp0.c
  soft/soft_renderer.c
  frame.c
  bmp.c
  predict.c
  motion.c
  texkey.c
  texdump.cpp
  texpack.cpp
)
target_include_directories(nativetm_gpu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(nativetm_gpu PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
