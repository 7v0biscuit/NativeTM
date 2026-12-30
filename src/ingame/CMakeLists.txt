# The menu shown over a running game (Escape, the Home button, or Start and
# Select together): its state, its drawing, and a C face for main_game.c.
add_library(nativetm_ingame STATIC menu.cpp menu_draw.cpp ingame.cpp)
target_include_directories(nativetm_ingame PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nativetm_ingame PUBLIC nativetm_launcher)
