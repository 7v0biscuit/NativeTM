# nativetm-server: the self-hosted server for ranked online play.
add_library(nativetm_server_core STATIC rank.cpp store.cpp config.cpp home.cpp server.cpp accounts.cpp auth.cpp unlocks.cpp lobby.cpp social.cpp people.cpp)
target_include_directories(nativetm_server_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# The unlock list, built in (a server can still load an edited copy).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/unlocks.txt)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/unlocks.txt NATIVETM_UNLOCKS_TEXT)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/unlocks_data.h
  "// Generated from unlocks.txt at configure time.\n#pragma once\nstatic const char* const kBuiltInUnlocks = R\"NTMUNLOCKS(${NATIVETM_UNLOCKS_TEXT})NTMUNLOCKS\";\n")
target_include_directories(nativetm_server_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(nativetm_server_core PUBLIC cxx_std_17)
target_link_libraries(nativetm_server_core PUBLIC nativetm_online nativetm_pictures)

add_executable(nativetm-server main.cpp tunnel.cpp)
find_package(Threads REQUIRED)
target_link_libraries(nativetm-server PRIVATE nativetm_server_core Threads::Threads)
