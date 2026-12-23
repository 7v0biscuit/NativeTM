/* Stands in for recompiled game code in the plugin tests: the same shape the
   recompiler writes (entry pc, lookup table, functions taking a CPUContext). */
#include "psx_cpu_ops.h"
#include "psx_runtime.h"

const uint32_t recomp_entry_pc = 0x80010000u;
const uint32_t recomp_cpu_speed = 0u;
const RecompResultReader recomp_result = {1u, 0x801F0000u, 1u, 1u, 0x801F0001u, 0u, 0u, 0u, 0u, 0u, 0u};
const RecompOnlineView recomp_online = {1u, 1u, 0x801F0000u, 1u};
const RecompShow recomp_show = {0x801F0004u, 1u, 300, 0, 0u, 0u, 0u, 0u, 0u};
const RecompStat recomp_stats[] = {{"truck.armor", 0u, 0x80010008u, 115, 0, 0u}};
const uint32_t recomp_stat_count = 1u;
const uint32_t recomp_code_mods = 0u;

static void f_80010000(CPUContext* ctx) {
    /* Store a word, read it back through the runtime, count a loop pass. */
    mem_write32(0x80001000u, ctx->r[4] + 1u);
    ctx->r[2] = mem_read32(0x80001000u);
    rt_loop_tick(5u);
    rt_wait_tick(3u);
}

RecompFunc recomp_lookup(uint32_t addr) { return addr == 0x80010000u ? f_80010000 : NULL; }
