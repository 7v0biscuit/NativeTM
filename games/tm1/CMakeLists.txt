# Twisted Metal (1995). Built only after its code has been recompiled:
#   nativetm-recomp extract <your disc>.cue extracted/tm1
#   nativetm-recomp recompile games/tm1/config.toml
# See docs/building.md.
set(NATIVETM_TM1_GENERATED "${PROJECT_SOURCE_DIR}/generated/tm1" CACHE PATH
    "Folder holding the recompiled Twisted Metal code")

if(EXISTS "${NATIVETM_TM1_GENERATED}/recomp_funcs.c")
  file(GLOB tm1_code CONFIGURE_DEPENDS "${NATIVETM_TM1_GENERATED}/recomp_code_*.c")
  add_executable(nativetm-tm1
    ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c
    "${NATIVETM_TM1_GENERATED}/recomp_funcs.c"
    ${tm1_code})
  target_include_directories(nativetm-tm1 PRIVATE "${NATIVETM_TM1_GENERATED}")
  target_link_libraries(nativetm-tm1 PRIVATE nativetm_runtime)
  # Generated code is large and machine-written: keep the build output readable.
  set_source_files_properties("${NATIVETM_TM1_GENERATED}/recomp_funcs.c" ${tm1_code}
    PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>")
  message(STATUS "Twisted Metal: building nativetm-tm1 from ${NATIVETM_TM1_GENERATED}")
else()
  message(STATUS "Twisted Metal: no recompiled code in ${NATIVETM_TM1_GENERATED}; "
                 "nativetm-tm1 will not be built (see docs/building.md)")
endif()
