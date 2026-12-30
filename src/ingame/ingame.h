/* The in-game menu for the game loop (main_game.c), in C. See menu.h. */
#ifndef NATIVETM_INGAME_H
#define NATIVETM_INGAME_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { INGAME_UP, INGAME_DOWN, INGAME_LEFT, INGAME_RIGHT, INGAME_CONFIRM, INGAME_BACK };
enum { INGAME_NONE, INGAME_CLOSED, INGAME_CHANGED, INGAME_QUIT };

/* online: the match keeps going while the menu is open. */
void ingame_start(int online);
/* A setting's current value, as the launcher writes it ("on", "40"). */
void ingame_set(const char* key, const char* value);
void ingame_open(void);
int ingame_is_open(void);
/* One press. Returns INGAME_NONE, INGAME_CLOSED, INGAME_QUIT, or
   INGAME_CHANGED with the setting's key and new value written out. */
int ingame_input(int in, char* key, size_t key_cap, char* value, size_t value_cap);
/* Changes with everything the menu shows. */
uint32_t ingame_serial(void);
/* w x h ARGB pixels: see Menu::draw. */
void ingame_draw(uint32_t* argb, int w, int h);

#ifdef __cplusplus
}
#endif
#endif
