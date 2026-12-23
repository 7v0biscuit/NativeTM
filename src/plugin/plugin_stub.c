/* Compiled into every game plugin next to the recompiled code. Gives the
   recompiled code the runtime functions it calls, forwarding each one to the
   player through the table handed over at load time. */
#include "plugin_api.h"

#if defined(_WIN32)
#define NATIVETM_EXPORT __declspec(dllexport)
#else
#define NATIVETM_EXPORT __attribute__((visibility("default")))
#endif

static const NativeTMApi* s_api;
uint32_t* rt_plugin_loop_cycles;
uint32_t* rt_plugin_loop_step;
uint32_t* rt_plugin_cpu_speed;
RtCalls* rt_calls;

#define STUB_VALUE(ret, name, params, args) \
    ret name params { return s_api->name args; }
#define STUB_VOID(name, params, args) \
    void name params { s_api->name args; }
NATIVETM_PLUGIN_VALUE_FUNCS(STUB_VALUE)
NATIVETM_PLUGIN_VOID_FUNCS(STUB_VOID)

NATIVETM_EXPORT int nativetm_plugin_init(const NativeTMApi* api, NativeTMGame* out) {
    if (!api || !out || api->version != NATIVETM_PLUGIN_API_VERSION) return 1;
    s_api = api;
    rt_plugin_loop_cycles = api->loop_cycles;
    rt_plugin_loop_step = api->loop_step;
    rt_plugin_cpu_speed = api->cpu_speed;
    rt_calls = api->calls;
    out->entry_pc = recomp_entry_pc;
    out->lookup = recomp_lookup;
    out->cpu_speed = recomp_cpu_speed;
    out->result = recomp_result;
    out->online = recomp_online;
    out->show = recomp_show;
    out->stats = recomp_stats;
    out->stat_count = recomp_stat_count;
    out->code_mods = recomp_code_mods;
    return 0;
}
