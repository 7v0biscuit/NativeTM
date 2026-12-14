find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME check_no_game_data_tests
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_check_no_game_data.py)
endif()

add_executable(test_testing testing_selftest.cpp)
add_test(NAME testing_selftest COMMAND test_testing)

foreach(t exe mips disc config analysis)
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
