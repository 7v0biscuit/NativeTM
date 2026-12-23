add_library(nativetm_recomp_lib STATIC
  exe.cpp
  mips.cpp
  config.cpp
  analysis.cpp
  emit.cpp
  recompile.cpp
  modules.cpp
)
target_include_directories(nativetm_recomp_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_recomp_lib PUBLIC nativetm_disc nativetm_vehicles)

add_executable(nativetm-recomp main.cpp)
target_link_libraries(nativetm-recomp PRIVATE nativetm_recomp_lib)
