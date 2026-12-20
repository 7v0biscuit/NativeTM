# nativetm-server: the self-hosted server for ranked online play.
add_library(nativetm_server_core STATIC rank.cpp store.cpp config.cpp server.cpp auth.cpp unlocks.cpp lobby.cpp)
target_include_directories(nativetm_server_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(nativetm_server_core PUBLIC cxx_std_17)
target_link_libraries(nativetm_server_core PUBLIC nativetm_online)

add_executable(nativetm-server main.cpp)
target_link_libraries(nativetm-server PRIVATE nativetm_server_core)
