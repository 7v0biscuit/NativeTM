# NativeTM: the one-click player shipped in releases (see tools/player/player.cpp),
# with the XMB menu it opens when started without a disc (launcher_app.cpp).
add_executable(nativetm-player
  player.cpp
  launcher_app.cpp
  build_game.cpp
  ${PROJECT_SOURCE_DIR}/src/runtime/main_game.c)
set_target_properties(nativetm-player PROPERTIES OUTPUT_NAME NativeTM)
target_compile_definitions(nativetm-player PRIVATE NATIVETM_PLAYER=1)
target_link_libraries(nativetm-player PRIVATE nativetm_recomp_lib nativetm_plugin_host nativetm_launcher SDL3::SDL3-static)

# What the player reads next to itself: the files a game plugin is compiled
# with, and each game's recompiler settings.
set(sdk_headers
  ${PROJECT_SOURCE_DIR}/src/runtime/psx_runtime.h
  ${PROJECT_SOURCE_DIR}/src/runtime/psx_cpu_ops.h
  ${PROJECT_SOURCE_DIR}/src/gte/gte.h
  ${PROJECT_SOURCE_DIR}/src/plugin/plugin_api.h)
add_custom_command(TARGET nativetm-player POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:nativetm-player>/sdk/include
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${sdk_headers} $<TARGET_FILE_DIR:nativetm-player>/sdk/include
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PROJECT_SOURCE_DIR}/src/plugin/plugin_stub.c
          $<TARGET_FILE_DIR:nativetm-player>/sdk
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/games $<TARGET_FILE_DIR:nativetm-player>/games
  VERBATIM)
