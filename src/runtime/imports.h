/* Vehicles imported from another game, given to drivers of a match. */
#ifndef NATIVETM_IMPORTS_H
#define NATIVETM_IMPORTS_H

#include "disc_c.h"
#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IMPORT_PLAYERS 2
#define IMPORT_COMPUTERS 8

/* text is "WHO=FOLDER": WHO is 1 or 2 for a player, or c1 to c8 for the kinds
   of car the computer drives. The folder has a model and textures for each of
   the game's own vehicles, under the names of its files (AX.DMD, AX.TMS): the
   one the driver picked is the one loaded. Turns the extra memory on.
   Returns 0, or -1 and fills err. "files=FOLDER" is a folder of files that
   take the place of the disc's, for what a game must know about all of them. */
int imports_add(const char* text, char* err, int err_len);
/* The game's stats, so that numbers.txt in a driver's folder ("armor = 120")
   can set those of the car they are in. */
void imports_use_stats(const RecompStat* stats, uint32_t count);
/* While an imported vehicle is being set up: whether it has its own number for
   this stat, and the number. */
int imports_number(uint32_t index, uint32_t* value);
/* Puts the files a game loads by name on the disc, past its end. */
void imports_use_disc(PsxDisc* disc);
/* Forgets them all. */
void imports_clear(void);

#ifdef __cplusplus
}
#endif
#endif
