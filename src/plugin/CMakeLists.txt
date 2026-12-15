# Loading recompiled game code that was compiled on the player's machine.
add_library(nativetm_plugin_host STATIC plugin_host.c)
target_include_directories(nativetm_plugin_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_plugin_host PUBLIC nativetm_runtime ${CMAKE_DL_LIBS})
