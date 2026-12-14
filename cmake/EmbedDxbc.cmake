# Compiles one HLSL entry point to DXBC with the Windows SDK's fxc at build
# time and writes a header holding it as `const BYTE <name>[]`.
#   nativetm_embed_dxbc(<list var> <hlsl> <profile> <entry> <name>)
if(NOT NATIVETM_FXC)
  set(_fxc_hints "")
  if(CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
    list(APPEND _fxc_hints
         "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64")
  endif()
  file(GLOB _fxc_dirs "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/10.*/x64")
  list(SORT _fxc_dirs ORDER DESCENDING)
  find_program(NATIVETM_FXC fxc HINTS ${_fxc_hints} ${_fxc_dirs})
endif()

function(nativetm_embed_dxbc list_var hlsl profile entry name)
  set(dir ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  set(hdr ${dir}/${name}.h)
  add_custom_command(
    OUTPUT ${hdr}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${dir}
    COMMAND ${NATIVETM_FXC} /nologo /O3 /T ${profile} /E ${entry} /DNATIVETM_DXBC=1 /Vn ${name} /Fh ${hdr} ${hlsl}
    DEPENDS ${hlsl} ${PROJECT_SOURCE_DIR}/src/gpu/hw/shaders/bindings.hlsli
    COMMENT "Compiling shader ${name} (DXBC)")
  set(${list_var} ${${list_var}} ${hdr} PARENT_SCOPE)
endfunction()
