cmake_minimum_required(VERSION 3.16)
project(NativeTM LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(MSVC)
  add_compile_options(/W3 /utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra)
endif()

add_subdirectory(tools/recomp)
add_subdirectory(src/runtime)
list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(NativeTMGame)
add_subdirectory(games/tm1)
add_subdirectory(games/tm2)
add_subdirectory(games/tm3)
add_subdirectory(games/tm4)

option(NATIVETM_BUILD_TESTS "Build NativeTM tests" ON)

if(NATIVETM_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
