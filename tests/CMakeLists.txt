find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME check_no_game_data_tests
           COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_check_no_game_data.py)
endif()

add_executable(test_testing testing_selftest.cpp)
add_test(NAME testing_selftest COMMAND test_testing)
