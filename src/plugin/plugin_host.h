/* Loading a game plugin into the player (see plugin_api.h). */
#ifndef NATIVETM_PLUGIN_HOST_H
#define NATIVETM_PLUGIN_HOST_H

#include <stddef.h>
#include <stdint.h>

#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Loads the plugin at path and makes it the code recomp_lookup() finds.
   Returns 0 on success; otherwise writes the reason to err. */
int plugin_load(const char* path, char* err, size_t cap);

/* Whether the plugin at path would load, without using it. */
int plugin_check(const char* path, char* err, size_t cap);

/* Where the loaded game starts (0 before a plugin is loaded). */
uint32_t plugin_entry_pc(void);
/* The game's default --cpu-speed, or 0 for the runtime default. */
uint32_t plugin_cpu_speed(void);
/* Where the game keeps a match's result (all zero for none). */
const RecompResultReader* plugin_result_reader(void);
/* How the game splits the screen between two players (all zero for none). */
const RecompOnlineView* plugin_online_view(void);
const RecompShow* plugin_show(void);
/* What a stats mod can change in the game. */
const RecompStat* plugin_stats(void);
uint32_t plugin_stat_count(void);
/* How many code mods were built into it. */
uint32_t plugin_code_mods(void);

#ifdef __cplusplus
}
#endif

#endif
