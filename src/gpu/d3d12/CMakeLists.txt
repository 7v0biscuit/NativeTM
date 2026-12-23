# Direct3D 12 backend (Windows only). Needs nothing beyond the Windows SDK:
# d3d12.lib, dxgi.lib and fxc.exe for the shaders.
include(EmbedDxbc)
if(NOT NATIVETM_FXC)
  message(WARNING "fxc.exe (Windows SDK) not found: the Direct3D 12 renderer is not built")
  set(NATIVETM_D3D12 OFF PARENT_SCOPE)
  return()
endif()
set(NATIVETM_HW_SHADERS ${PROJECT_SOURCE_DIR}/src/gpu/hw/shaders)
set(shaders "")
nativetm_embed_dxbc(shaders ${NATIVETM_HW_SHADERS}/fullscreen.hlsl vs_5_1 vs_main dx_fullscreen_vs)
nativetm_embed_dxbc(shaders ${NATIVETM_HW_SHADERS}/upload.hlsl ps_5_1 ps_main dx_upload_ps)
nativetm_embed_dxbc(shaders ${NATIVETM_HW_SHADERS}/downscale.hlsl ps_5_1 ps_main dx_downscale_ps)
nativetm_embed_dxbc(shaders ${NATIVETM_HW_SHADERS}/show.hlsl ps_5_1 ps_main dx_show_ps)
nativetm_embed_dxbc(shaders ${NATIVETM_HW_SHADERS}/draw.hlsl vs_5_1 vs_main dx_draw_vs)
nativetm_embed_dxbc(shaders ${NATIVETM_HW_SHADERS}/draw.hlsl ps_5_1 ps_main dx_draw_ps)

add_library(nativetm_gpu_d3d12 STATIC
  dx_context.cpp
  dx_renderer.cpp
  dx_vram.cpp
  dx_draw.cpp
  ${shaders}
)
target_include_directories(nativetm_gpu_d3d12
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/shaders)
target_compile_definitions(nativetm_gpu_d3d12 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(nativetm_gpu_d3d12 PUBLIC nativetm_gpu nativetm_gpu_hw PRIVATE d3d12 dxgi)
