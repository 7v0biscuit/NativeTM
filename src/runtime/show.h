/* Car select shows an imported vehicle in place of the car it counts as. */
#ifndef NATIVETM_SHOW_H
#define NATIVETM_SHOW_H

#include <stdint.h>

#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

void show_clear(void);
void show_place(const RecompShow* place); /* how the game shows its cars */
/* A player's (0 or 1) vehicle; 0 when there is none to read. */
int show_read(int who, const char* path);
void show_called(int who, const char* name);
void show_vblank(void);
/* Who is picking (0 or 1) if theirs is an imported car, else -1. */
int show_who(void);

extern int g_show_watch; /* the game is drawing its car: show_note is called for every calculation */
void show_note(const Gte* g, uint32_t raw);

/* Whether the next list may hold a car; show_list then draws it. */
int show_waiting(void);
int show_list(uint32_t head, uint32_t mask, int most);

#define SHOW_ADDR 0xE0000000u /* + 0 to 3: the corners of what show_list draws */
int show_exact(uint32_t addr, int32_t* x16, int32_t* y16);

#ifdef __cplusplus
}
#endif
#endif
