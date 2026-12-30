# The launcher's drawing, text and menus. It needs no window library, so the
# tests can draw it without a display; the player adds the window (SDL3).
set(fonts
  "display|${PROJECT_SOURCE_DIR}/third_party/fonts/Bangers-Regular.ttf"
  "ui|${PROJECT_SOURCE_DIR}/third_party/fonts/Inter-SemiBold.ttf"
  "body|${PROJECT_SOURCE_DIR}/third_party/fonts/Inter-Regular.ttf")
set(font_sources)
foreach(entry ${fonts})
  string(REPLACE "|" ";" entry "${entry}")
  list(GET entry 0 name)
  list(GET entry 1 file)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/font_${name}.c)
  add_custom_command(
    OUTPUT ${out}
    COMMAND nativetm-embed ${file} ${out} nativetm_font_${name}
    DEPENDS nativetm-embed ${file}
    VERBATIM)
  list(APPEND font_sources ${out})
endforeach()

add_library(nativetm_launcher STATIC canvas.cpp text.cpp model.cpp online_data.cpp people_data.cpp scene.cpp scene_parts.cpp icons.cpp list.cpp stage.cpp setting_art.cpp update.cpp ${font_sources})
target_include_directories(nativetm_launcher PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
                           PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
find_package(Threads REQUIRED)
target_link_libraries(nativetm_launcher PUBLIC Threads::Threads nativetm_window_fit)
target_include_directories(nativetm_launcher PRIVATE ${PROJECT_SOURCE_DIR}/src/util)
