#include "plugin_host.h"

#include <stdio.h>
#include <string.h>

#include "plugin_api.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

static NativeTMGame s_game;

static NativeTMApi make_api(void) {
    NativeTMApi api;
    api.version = NATIVETM_PLUGIN_API_VERSION;
    api.loop_cycles = &rt_loop_cycles;
    api.loop_step = &rt_loop_step;
    api.cpu_speed = &rt_cpu_speed;
    api.calls = rt_calls;
#define FILL_VALUE(ret, name, params, args) api.name = name;
#define FILL_VOID(name, params, args) api.name = name;
    NATIVETM_PLUGIN_VALUE_FUNCS(FILL_VALUE)
    NATIVETM_PLUGIN_VOID_FUNCS(FILL_VOID)
#undef FILL_VALUE
#undef FILL_VOID
    return api;
}

int plugin_load(const char* path, char* err, size_t cap) {
    static NativeTMApi api;
    NativeTMPluginInit init = NULL;
#ifdef _WIN32
    HMODULE lib = LoadLibraryA(path);
    if (!lib) {
        snprintf(err, cap, "cannot load %s (error %lu)", path, (unsigned long)GetLastError());
        return 1;
    }
    init = (NativeTMPluginInit)(void*)GetProcAddress(lib, NATIVETM_PLUGIN_INIT_SYMBOL);
#else
    void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        snprintf(err, cap, "cannot load %s: %s", path, dlerror());
        return 1;
    }
    *(void**)(&init) = dlsym(lib, NATIVETM_PLUGIN_INIT_SYMBOL);
#endif
    if (!init) {
        snprintf(err, cap, "%s is not a NativeTM game plugin", path);
        return 1;
    }
    api = make_api();
    NativeTMGame game;
    memset(&game, 0, sizeof game);
    if (init(&api, &game) != 0 || !game.lookup) {
        snprintf(err, cap, "%s was built for a different NativeTM version; it will be rebuilt", path);
        return 1;
    }
    s_game = game;
    return 0;
}

uint32_t plugin_entry_pc(void) { return s_game.entry_pc; }

uint32_t plugin_cpu_speed(void) { return s_game.cpu_speed; }
const RecompResultReader* plugin_result_reader(void) { return &s_game.result; }
const RecompOnlineView* plugin_online_view(void) { return &s_game.online; }
const RecompStat* plugin_stats(void) { return s_game.stats; }
uint32_t plugin_stat_count(void) { return s_game.stat_count; }
uint32_t plugin_code_mods(void) { return s_game.code_mods; }

RecompFunc recomp_lookup(uint32_t addr) { return s_game.lookup ? s_game.lookup(addr) : NULL; }
