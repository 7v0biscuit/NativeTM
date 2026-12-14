find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME check_no_game_data_tests
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_check_no_game_data.py)
endif()

add_executable(test_testing testing_selftest.cpp)
add_test(NAME testing_selftest COMMAND test_testing)

foreach(t exe mips disc config analysis emit)
  add_executable(test_recomp_${t} recomp/test_${t}.cpp)
  target_link_libraries(test_recomp_${t} PRIVATE nativetm_recomp_lib)
  add_test(NAME recomp_${t} COMMAND test_recomp_${t})
endforeach()

add_executable(test_runtime runtime/test_runtime.cpp)
target_link_libraries(test_runtime PRIVATE nativetm_runtime)
add_test(NAME runtime COMMAND test_runtime)

add_library(nativetm_ref_interp STATIC ref_interp/interp.c)
target_include_directories(nativetm_ref_interp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ref_interp)
target_link_libraries(nativetm_ref_interp PUBLIC nativetm_runtime)

add_executable(test_interp ref_interp/test_interp.cpp)
target_link_libraries(test_interp PRIVATE nativetm_ref_interp)
add_test(NAME ref_interp COMMAND test_interp)

add_test(NAME cli_without_arguments_fails COMMAND nativetm-recomp)
set_tests_properties(cli_without_arguments_fails PROPERTIES WILL_FAIL TRUE)
add_test(NAME cli_missing_exe_fails COMMAND nativetm-recomp recompile --exe does-not-exist --out ${CMAKE_CURRENT_BINARY_DIR}/cli_out)
set_tests_properties(cli_missing_exe_fails PROPERTIES WILL_FAIL TRUE)

# End-to-end: build each synthetic program, recompile it, and compare the
# recompiled code against the reference interpreter.
add_executable(make_test_exes programs/make_test_exes.cpp programs/programs.cpp)

set(NATIVETM_E2E_PROGRAMS alu branches memory calls indirect bios)
foreach(prog ${NATIVETM_E2E_PROGRAMS})
  set(exe ${CMAKE_CURRENT_BINARY_DIR}/e2e/${prog}.exe)
  set(gen ${CMAKE_CURRENT_BINARY_DIR}/e2e/${prog}_gen)
  add_custom_command(
    OUTPUT ${exe}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/e2e
    COMMAND make_test_exes ${prog} ${exe}
    DEPENDS make_test_exes
    COMMENT "Building test program ${prog}")
  add_custom_command(
    OUTPUT ${gen}/recomp_all.c
    BYPRODUCTS ${gen}/recomp.h ${gen}/recomp_funcs.c ${gen}/recomp_code_000.c
    COMMAND nativetm-recomp recompile --exe ${exe} --out ${gen}
    DEPENDS nativetm-recomp ${exe}
    COMMENT "Recompiling test program ${prog}")
  add_executable(e2e_${prog} e2e/compare_main.c ${gen}/recomp_all.c)
  target_include_directories(e2e_${prog} PRIVATE ${gen})
  target_link_libraries(e2e_${prog} PRIVATE nativetm_ref_interp nativetm_runtime)
  if(NOT MSVC)
    target_compile_options(e2e_${prog} PRIVATE -Wno-unused-label)
  endif()
  add_test(NAME e2e_${prog} COMMAND e2e_${prog} ${exe})
endforeach()
