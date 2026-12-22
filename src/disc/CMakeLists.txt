# Reading the user's own disc images; shared by the recompiler and the runtime.
add_library(nativetm_disc STATIC disc.cpp disc_c.cpp file_mods.cpp)
target_include_directories(nativetm_disc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(nativetm_disc PUBLIC cxx_std_17)
