# The API-independent half of the hardware renderers (Vulkan, Direct3D 12).
add_library(nativetm_gpu_hw STATIC hw_batch.c hw_pixels.c hw_layers.c)
target_include_directories(nativetm_gpu_hw PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_gpu_hw PUBLIC nativetm_gpu)
if(NOT MSVC)
  target_link_libraries(nativetm_gpu_hw PUBLIC m)
endif()
