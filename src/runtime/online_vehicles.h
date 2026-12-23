/* Imported vehicles in online matches, provided by the program around the
   game (NativeTM; the plain game launchers have none). */
#ifndef NATIVETM_ONLINE_VEHICLES_H
#define NATIVETM_ONLINE_VEHICLES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RtOnlineVehicles {
    /* What this player brings, in a line for the other player's copy. */
    void (*offer)(char* line, size_t cap);
    /* Makes what both agreed on, given player 1's and player 2's lines, and
       hands over each --vehicle setting. Returns a fingerprint of it all, or 0
       when there is nothing to bring. */
    uint64_t (*make)(const char* const lines[2], int rivals, void (*give)(const char* setting));
} RtOnlineVehicles;

/* NULL: none. */
extern const RtOnlineVehicles* rt_online_vehicles;

#ifdef __cplusplus
}
#endif

#endif
