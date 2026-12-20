// The player loads recompiled game code from a plugin built separately.
#include "../testing.h"
#include "plugin_host.h"
#include "psx_runtime.h"

static const char* s_plugin_path;

TEST(loads_a_plugin_and_finds_its_entry) {
    char err[512] = "";
    CHECK(plugin_load(s_plugin_path, err, sizeof err) == 0);
    CHECK_EQ(plugin_entry_pc(), 0x80010000u);
    CHECK_EQ(plugin_result_reader()->over_bytes, 1u);  // the game's [result] reader comes across
    CHECK_EQ(plugin_result_reader()->winner_addr, 0x801F0001u);
    CHECK_EQ(plugin_online_view()->split, 1u);  // and its [online] split view
    CHECK_EQ(plugin_online_view()->when_addr, 0x801F0000u);
    CHECK(recomp_lookup(0x80010000u) != nullptr);
    CHECK(recomp_lookup(0x80020000u) == nullptr);
}

TEST(plugin_code_uses_the_players_memory_and_loop_timing) {
    char err[512] = "";
    CHECK(plugin_load(s_plugin_path, err, sizeof err) == 0);
    mem_reset();
    rt_set_cpu_speed(2);
    rt_loop_cycles = 0;
    CPUContext ctx = {};
    ctx.r[4] = 41;
    recomp_lookup(0x80010000u)(&ctx);
    CHECK_EQ(ctx.r[2], 42u);
    CHECK_EQ(mem_read32(0x80001000u), 42u);
    // A work pass of 5 plus a wait of 3 charged at the console's speed (x2).
    CHECK_EQ(rt_loop_cycles, 11u);
    rt_set_cpu_speed(1);
}

TEST(rejects_a_missing_plugin) {
    char err[512] = "";
    CHECK(plugin_load("no-such-plugin.bin", err, sizeof err) != 0);
    CHECK(err[0] != 0);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    s_plugin_path = argv[1];
    return run_all_tests();
}
