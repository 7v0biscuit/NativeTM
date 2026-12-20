# nativetm-server: the self-hosted server for ranked online play.
add_library(nativetm_server_core STATIC rank.cpp)
target_include_directories(nativetm_server_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(nativetm_server_core PUBLIC cxx_std_17)
