add_library(nativetm_recomp_lib STATIC
  exe.cpp
  mips.cpp
  disc.cpp
  config.cpp
  analysis.cpp
  emit.cpp
)
target_include_directories(nativetm_recomp_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(nativetm-recomp main.cpp)
target_link_libraries(nativetm-recomp PRIVATE nativetm_recomp_lib)
