# nativetm_embed_spirv(<list-var> <hlsl> <stage> <entry> <name>)
#
# Compiles one HLSL entry point to SPIR-V with glslang at build time and
# generates <name>.h holding `static const uint32_t <name>[]`. Appends the
# header to <list-var> so the target can depend on it.
if(NOT NATIVETM_GLSLANG)
  find_program(NATIVETM_GLSLANG_FOUND NAMES glslangValidator glslang)
  if(NATIVETM_GLSLANG_FOUND)
    set(NATIVETM_GLSLANG ${NATIVETM_GLSLANG_FOUND})
    set(NATIVETM_GLSLANG_DEP "")
  else()
    # No installed compiler: build glslang's command-line tool.
    include(FetchContent)
    set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
    set(ENABLE_GLSLANG_BINARIES ON CACHE BOOL "" FORCE)
    set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
    set(ENABLE_CTEST OFF CACHE BOOL "" FORCE)
    set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(glslang
      GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
      GIT_TAG vulkan-sdk-1.3.296.0
      GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(glslang)
    set(NATIVETM_GLSLANG $<TARGET_FILE:glslang-standalone>)
    set(NATIVETM_GLSLANG_DEP glslang-standalone)
  endif()
endif()
set(NATIVETM_EMBED_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/EmbedSpirvScript.cmake)

function(nativetm_embed_spirv list_var hlsl stage entry name)
  set(dir ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  set(spv ${dir}/${name}.spv)
  set(hdr ${dir}/${name}.h)
  add_custom_command(
    OUTPUT ${hdr}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${dir}
    COMMAND ${NATIVETM_GLSLANG} -D -DNATIVETM_SPIRV -V -S ${stage} -e ${entry} -o ${spv} ${hlsl}
    COMMAND ${CMAKE_COMMAND} -DIN=${spv} -DOUT=${hdr} -DNAME=${name} -P ${NATIVETM_EMBED_SCRIPT}
    DEPENDS ${hlsl} ${CMAKE_CURRENT_LIST_DIR}/../src/gpu/hw/shaders/bindings.hlsli ${NATIVETM_EMBED_SCRIPT} ${NATIVETM_GLSLANG_DEP}
    COMMENT "Compiling shader ${name}")
  set(${list_var} ${${list_var}} ${hdr} PARENT_SCOPE)
endfunction()
