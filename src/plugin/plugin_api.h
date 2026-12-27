/* The interface between the NativeTM player and a game plugin.

   A game plugin is the recompiled code of one game, compiled on the player's
   own machine into a shared library (.dll, .so or .dylib). It reaches the
   runtime only through the function table below, so the same player works
   with a plugin built by any C compiler. */
#ifndef NATIVETM_PLUGIN_API_H
#define NATIVETM_PLUGIN_API_H

#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bumped whenever the table below changes. */
#define NATIVETM_PLUGIN_API_VERSION 21u

/* Runtime functions recompiled code calls that return a value:
   R(return type, name, parameters, arguments). */
#define NATIVETM_PLUGIN_VALUE_FUNCS(R)                                     \
    R(uint8_t, mem_read8, (uint32_t addr), (addr))                         \
    R(uint16_t, mem_read16, (uint32_t addr), (addr))                       \
    R(uint32_t, mem_read32, (uint32_t addr), (addr))                       \
    R(uint32_t, rt_stat, (uint32_t index, uint32_t value), (index, value)) \
    R(uint32_t, rt_logic_rate, (void), ())                                 \
    R(int, rt_import, (CPUContext * ctx, uint32_t t, uint32_t ct, uint32_t m, uint32_t cm), (ctx, t, ct, m, cm)) \
    R(uint32_t, rt_import_special, (uint32_t driver, uint32_t car), (driver, car)) \
    R(uint32_t, rt_import_listed, (uint32_t addr), (addr))                 \
    R(uint32_t, rt_import_file, (uint32_t addr), (addr))                   \
    R(uint32_t, rt_import_record, (uint32_t addr), (addr))                 \
    R(uint32_t, rt_import_name, (uint32_t addr, uint32_t names), (addr, names)) \
    R(int, rt_import_show, (uint32_t packets, uint32_t list), (packets, list)) \
    R(uint32_t, rt_import_shown_name, (uint32_t name), (name))             \
    R(int, rt_import_find, (CPUContext * ctx, uint32_t name, uint32_t to), (ctx, name, to)) \
    R(uint32_t, rt_mfc0, (CPUContext * ctx, int reg), (ctx, reg))          \
    R(uint32_t, rt_mfc2, (CPUContext * ctx, int reg), (ctx, reg))          \
    R(uint32_t, rt_cfc2, (CPUContext * ctx, int reg), (ctx, reg))

/* ...and those that do not: V(name, parameters, arguments). */
#define NATIVETM_PLUGIN_VOID_FUNCS(V)                                                  \
    V(mem_write8, (uint32_t addr, uint8_t value), (addr, value))                       \
    V(mem_write16, (uint32_t addr, uint16_t value), (addr, value))                     \
    V(mem_write32, (uint32_t addr, uint32_t value), (addr, value))                     \
    V(mem_use_extra, (int on), (on))                                                   \
    V(rt_import_setup, (CPUContext * ctx, uint32_t p, uint32_t c, uint32_t d), (ctx, p, c, d)) \
    V(rt_import_list, (uint32_t r, uint32_t p, uint32_t k, uint32_t m, uint32_t v), (r, p, k, m, v)) \
    V(rt_import_loaded, (CPUContext * ctx, uint32_t table, uint32_t count), (ctx, table, count)) \
    V(rt_import_driver, (CPUContext * ctx), (ctx))                                     \
    V(rt_import_shown, (void), ())                                                    \
    V(rt_import_engine, (uint32_t car), (car))                                        \
    V(rt_halved, (uint32_t corners, uint32_t middles), (corners, middles))             \
    V(rt_import_lookup, (CPUContext * ctx), (ctx))                                     \
    V(rt_import_cars, (uint32_t names, uint32_t players, uint32_t count), (names, players, count)) \
    V(rt_import_match, (CPUContext * ctx, uint32_t p, uint32_t c, uint32_t n, uint32_t b), (ctx, p, c, n, b)) \
    V(rt_import_numbers, (CPUContext * ctx, uint32_t first, uint32_t size), (ctx, first, size)) \
    V(rt_import_body, (CPUContext * ctx, uint32_t p, uint32_t o, uint32_t l, uint32_t f, uint32_t s), (ctx, p, o, l, f, s)) \
    V(rt_import_take, (CPUContext * ctx, uint32_t f, uint32_t s, uint32_t c, int o), (ctx, f, s, c, o)) \
    V(rt_call_indirect, (CPUContext * ctx, uint32_t target), (ctx, target))            \
    V(rt_jr_external, (CPUContext * ctx, uint32_t target), (ctx, target))              \
    V(rt_syscall, (CPUContext * ctx, uint32_t pc), (ctx, pc))                          \
    V(rt_break, (CPUContext * ctx, uint32_t pc, uint32_t code), (ctx, pc, code))       \
    V(rt_invalid, (CPUContext * ctx, uint32_t pc, uint32_t raw), (ctx, pc, raw))       \
    V(rt_mtc0, (CPUContext * ctx, int reg, uint32_t value), (ctx, reg, value))         \
    V(rt_rfe, (CPUContext * ctx), (ctx))                                               \
    V(rt_mtc2, (CPUContext * ctx, int reg, uint32_t value), (ctx, reg, value))         \
    V(rt_ctc2, (CPUContext * ctx, int reg, uint32_t value), (ctx, reg, value))         \
    V(rt_gte_command, (CPUContext * ctx, uint32_t raw), (ctx, raw))                    \
    V(rt_swc2, (CPUContext * ctx, int reg, uint32_t addr), (ctx, reg, addr))           \
    V(rt_lwc2, (CPUContext * ctx, int reg, uint32_t addr), (ctx, reg, addr))           \
    V(rt_safe_point, (void), ())                                                       \
    V(rt_log_once, (const char* fmt, uint32_t value), (fmt, value))                    \
    V(rt_return_far, (uint32_t ra), (ra))

typedef struct NativeTMApi {
    uint32_t version; /* NATIVETM_PLUGIN_API_VERSION */
    /* The loop-timing counters recompiled loops update inline. */
    uint32_t* loop_cycles;
    uint32_t* loop_step;
    uint32_t* cpu_speed;
    RtCalls* calls; /* the call stack recompiled calls push and pop inline */
#define NATIVETM_API_VALUE_FIELD(ret, name, params, args) ret(*name) params;
#define NATIVETM_API_VOID_FIELD(name, params, args) void(*name) params;
    NATIVETM_PLUGIN_VALUE_FUNCS(NATIVETM_API_VALUE_FIELD)
    NATIVETM_PLUGIN_VOID_FUNCS(NATIVETM_API_VOID_FIELD)
#undef NATIVETM_API_VALUE_FIELD
#undef NATIVETM_API_VOID_FIELD
} NativeTMApi;

/* What a plugin hands back: where its game starts, and its function table. */
typedef struct NativeTMGame {
    uint32_t entry_pc;
    RecompFunc (*lookup)(uint32_t addr);
    uint32_t cpu_speed; /* the game's default --cpu-speed, 0 = runtime default */
    RecompResultReader result; /* where the game keeps a match's result; all zero for none */
    RecompOnlineView online;   /* how the game splits the screen; all zero for none */
    RecompShow show;           /* how its car select shows a car; all zero when an import can't be shown */
    const RecompStat* stats;   /* what a stats mod can change */
    uint32_t stat_count;
    uint32_t code_mods; /* how many were built in */
} NativeTMGame;

/* Every plugin exports this. Returns 0 on success, nonzero when the plugin
   was built for a different API version. */
typedef int (*NativeTMPluginInit)(const NativeTMApi* api, NativeTMGame* out);
#define NATIVETM_PLUGIN_INIT_SYMBOL "nativetm_plugin_init"

#ifdef __cplusplus
}
#endif

#endif
