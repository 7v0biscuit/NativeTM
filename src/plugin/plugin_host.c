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

#ifdef _WIN32
typedef HMODULE Library;
#define CLOSE_LIBRARY FreeLibrary
#else
typedef void* Library;
#define CLOSE_LIBRARY dlclose
#endif

static int open_plugin(const char* path, Library* out, NativeTMGame* game, NativeTMApi* api, char* err, size_t cap) {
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
        CLOSE_LIBRARY(lib);
        return 1;
    }
    *out = lib;
    *api = make_api();
    memset(game, 0, sizeof *game);
    if (init(api, game) != 0 || !game->lookup) {
        snprintf(err, cap, "%s was built for a different NativeTM version; it will be rebuilt", path);
        CLOSE_LIBRARY(lib);
        return 1;
    }
    return 0;
}

int plugin_load(const char* path, char* err, size_t cap) {
    static NativeTMApi api;
    static Library loaded; /* closed once another takes its place */
    Library lib;
    NativeTMGame game;
    if (open_plugin(path, &lib, &game, &api, err, cap) != 0) return 1;
    s_game = game;
    if (loaded) CLOSE_LIBRARY(loaded);
    loaded = lib;
    return 0;
}

int plugin_check(const char* path, char* err, size_t cap) {
    NativeTMApi api;
    Library lib;
    NativeTMGame game;
    if (open_plugin(path, &lib, &game, &api, err, cap) != 0) return 1;
    CLOSE_LIBRARY(lib);
    return 0;
}

uint32_t plugin_entry_pc(void) { return s_game.entry_pc; }

uint32_t plugin_cpu_speed(void) { return s_game.cpu_speed; }
const RecompResultReader* plugin_result_reader(void) { return &s_game.result; }
const RecompOnlineView* plugin_online_view(void) { return &s_game.online; }
const RecompShow* plugin_show(void) { return &s_game.show; }
const RecompStat* plugin_stats(void) { return s_game.stats; }
uint32_t plugin_stat_count(void) { return s_game.stat_count; }
uint32_t plugin_code_mods(void) { return s_game.code_mods; }

RecompFunc recomp_lookup(uint32_t addr) { return s_game.lookup ? s_game.lookup(addr) : NULL; }
