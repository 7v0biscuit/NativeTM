# Shared by the launcher and nativetm-server: messages, encrypted sessions and
# reliable requests over UDP.
include(FetchContent)
FetchContent_Declare(monocypher
  GIT_REPOSITORY https://github.com/LoupVaillant/Monocypher.git
  GIT_TAG 4.0.2
  GIT_SHALLOW TRUE)
FetchContent_GetProperties(monocypher)
if(NOT monocypher_POPULATED)
  FetchContent_Populate(monocypher)
endif()
add_library(monocypher STATIC ${monocypher_SOURCE_DIR}/src/monocypher.c)
target_include_directories(monocypher PUBLIC ${monocypher_SOURCE_DIR}/src)
set_target_properties(monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(nativetm_online STATIC wire.c session.c request.c signin.c cli.c proc.c)
# The server release builds talk to comes from GitHub secrets, never from the
# repository; builds from source have none unless --server is given.
set(NATIVETM_SERVER "" CACHE STRING "HOST:PORT of the NativeTM server (release builds)")
set(NATIVETM_SERVER_KEY "" CACHE STRING "The NativeTM server's public key, 64 hex digits (release builds)")
set_source_files_properties(cli.c PROPERTIES COMPILE_DEFINITIONS
  "NATIVETM_SERVER=\"${NATIVETM_SERVER}\";NATIVETM_SERVER_KEY=\"${NATIVETM_SERVER_KEY}\"")
target_include_directories(nativetm_online PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_online PUBLIC monocypher nativetm_net)
if(WIN32)
  target_link_libraries(nativetm_online PUBLIC bcrypt)
endif()
