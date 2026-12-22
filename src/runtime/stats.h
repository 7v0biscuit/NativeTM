/* Stats mods: a text file that changes the game's numbers for vehicles and
   weapons, by the names its config gives them ([stats]).

     [sweet_tooth]
     armor = 150      # a comment

   Read at launch, so changing a number needs no rebuild. */
#ifndef NATIVETM_STATS_H
#define NATIVETM_STATS_H

#include "disc_c.h"
#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The same stats with the originals of those in disc files filled in. One the
   disc does not have is logged and has no effect. The result is kept here, for
   the other functions. disc may be NULL. */
const RecompStat* stats_read_originals(const RecompStat* stats, uint32_t count, PsxDisc* disc,
                                       void (*log)(const char*));

/* Reads path and remembers what it changes (forgetting any earlier file).
   log gets one line per change and per mistake. Returns how many stats
   change, or -1 when the file cannot be read. */
int stats_load(const RecompStat* stats, uint32_t count, const char* path, void (*log)(const char*));

/* Changes the stats kept in the program's data. Call once it is loaded. */
void stats_apply_memory(void);

/* Changes the stats kept in disc files, as the game will read them. */
void stats_apply_disc(PsxDisc* disc);

/* Writes a new file listing every stat with its original number, each line
   commented out. Returns 0 if path exists already or cannot be written. */
int stats_write_new(const RecompStat* stats, uint32_t count, const char* path);

#ifdef __cplusplus
}
#endif

#endif
