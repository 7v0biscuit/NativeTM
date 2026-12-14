# Vulkan backend. Vulkan is loaded at run time through volk, so neither the
# Vulkan SDK nor a Vulkan library is needed to build.
include(FetchContent)
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 OLD) # FetchContent_Populate: sources only, no add_subdirectory
endif()

set(NATIVETM_VULKAN_SDK_TAG vulkan-sdk-1.3.296.0)
FetchContent_Declare(vulkan_headers
  GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
  GIT_TAG ${NATIVETM_VULKAN_SDK_TAG}
  GIT_SHALLOW TRUE)
FetchContent_Declare(volk
  GIT_REPOSITORY https://github.com/zeux/volk.git
  GIT_TAG ${NATIVETM_VULKAN_SDK_TAG}
  GIT_SHALLOW TRUE)
foreach(dep vulkan_headers volk)
  FetchContent_GetProperties(${dep})
  if(NOT ${dep}_POPULATED)
    FetchContent_Populate(${dep})
  endif()
endforeach()

include(EmbedSpirv)
set(NATIVETM_HW_SHADERS ${PROJECT_SOURCE_DIR}/src/gpu/hw/shaders)
set(shaders "")
nativetm_embed_spirv(shaders ${NATIVETM_HW_SHADERS}/fullscreen.hlsl vert vs_main fullscreen_vs)
nativetm_embed_spirv(shaders ${NATIVETM_HW_SHADERS}/upload.hlsl frag ps_main upload_ps)
nativetm_embed_spirv(shaders ${NATIVETM_HW_SHADERS}/downscale.hlsl frag ps_main downscale_ps)
nativetm_embed_spirv(shaders ${NATIVETM_HW_SHADERS}/draw.hlsl vert vs_main draw_vs)
nativetm_embed_spirv(shaders ${NATIVETM_HW_SHADERS}/draw.hlsl frag ps_main draw_ps)

add_library(nativetm_gpu_vulkan STATIC
  vk_renderer.c
  vk_context.c
  vk_vram.c
  vk_draw.c
  ${shaders}
  ${volk_SOURCE_DIR}/volk.c)
target_include_directories(nativetm_gpu_vulkan
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${vulkan_headers_SOURCE_DIR}/include ${volk_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/shaders)
target_compile_definitions(nativetm_gpu_vulkan PRIVATE VK_NO_PROTOTYPES)
target_link_libraries(nativetm_gpu_vulkan PUBLIC nativetm_gpu nativetm_gpu_hw PRIVATE ${CMAKE_DL_LIBS})
if(NOT MSVC)
  # Vulkan structs are set up as {sType} with the rest zeroed.
  target_compile_options(nativetm_gpu_vulkan PRIVATE -Wno-missing-field-initializers)
endif()
