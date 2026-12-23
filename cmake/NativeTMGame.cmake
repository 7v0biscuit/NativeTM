# nativetm_add_game(<id> <title>)
#
# Adds the nativetm-<id> executable for one game, built from the code that
# `nativetm-recomp recompile games/<id>/config.toml` wrote to generated/<id>.
# Until that code exists the game is skipped with a note (see docs/building.md).
function(nativetm_add_game id title)
  string(TOUPPER "${id}" upper)
  set(NATIVETM_${upper}_GENERATED "${PROJECT_SOURCE_DIR}/generated/${id}" CACHE PATH
      "Folder holding the recompiled ${title} code")
  set(gen "${NATIVETM_${upper}_GENERATED}")

  if(NOT EXISTS "${gen}/recomp_funcs.c")
    message(STATUS "${title}: no recompiled code in ${gen}; "
                   "nativetm-${id} will not be built (see docs/building.md)")
    return()
  endif()

  # Plus code blocks the game unpacks at run time, once captured (see
  # docs/building.md), each in its own ovl_* folder.
  # And code mods (`nativetm-recomp recompile ... --mods <dir>`), copied in as mod_*.c.
  file(GLOB code CONFIGURE_DEPENDS "${gen}/recomp_code_*.c" "${gen}/ovl_*/recomp_funcs.c" "${gen}/ovl_*/recomp_code_*.c"
       "${gen}/unit_*/recomp_funcs.c" "${gen}/unit_*/recomp_code_*.c"
       "${gen}/mod_*.c")
  add_executable(nativetm-${id}
    ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c
    "${gen}/recomp_funcs.c"
    ${code})
  target_include_directories(nativetm-${id} PRIVATE "${gen}")
  target_link_libraries(nativetm-${id} PRIVATE nativetm_runtime)
  # Generated code is large and machine-written: keep the build output readable.
  set_source_files_properties("${gen}/recomp_funcs.c" ${code}
    PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>")
  message(STATUS "${title}: building nativetm-${id} from ${gen}")
endfunction()
