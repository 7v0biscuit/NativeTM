#include <set>
#include <cstring>
#include <string>

#include "../recomp/exe_builder.h"
#include "../testing.h"
#include "psx_cpu_ops.h"
#include "gpu.h"
#include "psx_runtime.h"

// The runtime looks up recompiled functions through recomp_lookup, which the
// generated code normally provides. Tests provide their own.
static void set_v0_99(CPUContext* ctx) { ctx->r[2] = 99; }
extern "C" RecompFunc recomp_lookup(uint32_t addr) { return addr == 0x80010000 ? set_v0_99 : nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

static void put_string(uint32_t addr, const char* s) {
    for (size_t i = 0; i <= std::strlen(s); ++i) mem_write8(addr + static_cast<uint32_t>(i), static_cast<uint8_t>(s[i]));
}

TEST(state_hash_is_stable) {
    mem_reset();
    mem_write32(0x80010000u, 0x12345678u);
    CHECK_EQ(rt_state_hash(), rt_state_hash());
}

TEST(state_hash_sees_one_byte) {
    mem_reset();
    const uint64_t before = rt_state_hash();
    const uint8_t x = mem_read8(0x80001234u);
    mem_write8(0x80001234u, uint8_t(x ^ 1));
    CHECK(rt_state_hash() != before);
    mem_write8(0x80001234u, x);
    CHECK_EQ(rt_state_hash(), before);
    mem_write8(0x1F800010u, 7);  // the scratchpad counts too
    CHECK(rt_state_hash() != before);
}

TEST(div_by_zero_matches_r3000) {
    CPUContext c{};
    rt_div(&c, 7, 0);
    CHECK_EQ(c.lo, 0xFFFFFFFFu);
    CHECK_EQ(c.hi, 7u);
    rt_div(&c, 0xFFFFFFF9u, 0);  // -7 / 0
    CHECK_EQ(c.lo, 1u);
    CHECK_EQ(c.hi, 0xFFFFFFF9u);
    rt_divu(&c, 5, 0);
    CHECK_EQ(c.lo, 0xFFFFFFFFu);
    CHECK_EQ(c.hi, 5u);
}

TEST(div_overflow_and_signs) {
    CPUContext c{};
    rt_div(&c, 0x80000000u, 0xFFFFFFFFu);
    CHECK_EQ(c.lo, 0x80000000u);
    CHECK_EQ(c.hi, 0u);
    rt_div(&c, 0xFFFFFFF9u, 2);  // -7 / 2
    CHECK_EQ(c.lo, 0xFFFFFFFDu);
    CHECK_EQ(c.hi, 0xFFFFFFFFu);
    rt_divu(&c, 0xFFFFFFFFu, 16);
    CHECK_EQ(c.lo, 0x0FFFFFFFu);
    CHECK_EQ(c.hi, 15u);
}

TEST(lwl_lwr_read_unaligned_words) {
    mem_reset();
    for (uint32_t i = 0; i < 8; ++i) mem_write8(0x80000100 + i, static_cast<uint8_t>(i * 0x11));
    CHECK_EQ(rt_lwr(0xAABBCCDDu, 0x80000101), 0xAA332211u);
    CHECK_EQ(rt_lwl(0xAABBCCDDu, 0x80000101), 0x1100CCDDu);
    uint32_t v = rt_lwl(0, 0x80000104);  // lwl rt, 3(base) with base = 0x80000101
    v = rt_lwr(v, 0x80000101);
    CHECK_EQ(v, 0x44332211u);
    CHECK_EQ(rt_lwr(0xAABBCCDDu, 0x80000100), 0x33221100u);
    CHECK_EQ(rt_lwl(0xAABBCCDDu, 0x80000103), 0x33221100u);
}

TEST(swl_swr_write_unaligned_words) {
    mem_reset();
    for (uint32_t i = 0; i < 8; ++i) mem_write8(0x80000200 + i, 0x55);
    rt_swr(0xDEADBEEFu, 0x80000201);
    rt_swl(0xDEADBEEFu, 0x80000204);
    const uint8_t expect[8] = {0x55, 0xEF, 0xBE, 0xAD, 0xDE, 0x55, 0x55, 0x55};
    for (uint32_t i = 0; i < 8; ++i) CHECK_EQ(int(mem_read8(0x80000200 + i)), int(expect[i]));
}

TEST(ram_is_mirrored_across_segments) {
    mem_reset();
    mem_write32(0x80000010, 0x12345678);
    CHECK_EQ(mem_read32(0x00000010), 0x12345678u);
    CHECK_EQ(mem_read32(0xA0000010), 0x12345678u);
    CHECK_EQ(mem_read32(0x80200010), 0x12345678u);
    CHECK_EQ(mem_read16(0x80000012), 0x1234u);
    CHECK_EQ(int(mem_read8(0x80000010)), 0x78);
    CHECK_EQ(mem_ram()[0x10], 0x78);
}

// Imported vehicles have memory where a console has none, so games that use the
// repeats of the 2 MB still can.
TEST(imported_vehicles_have_memory_of_their_own) {
    mem_reset();
    mem_use_imports(1);
    mem_write32(0x80000010, 0x11111111);
    mem_write32(0x80800010, 0x22222222);
    CHECK_EQ(mem_read32(0x80200010), 0x11111111u);
    CHECK_EQ(mem_read32(0x80800010), 0x22222222u);
    CHECK(mem_dma(0x800010)[0] == 0x22 && mem_dma(0x200010)[0] == 0x11);
    mem_use_imports(0);
    CHECK_EQ(mem_read32(0x80800010), 0u);
    mem_reset();
}

// Mods can have more memory than the console did, above the game's own.
TEST(extra_memory_is_there_only_when_asked_for) {
    mem_reset();
    const uint64_t plain = rt_state_hash();
    CHECK_EQ(mem_ram_size(), 0x200000u);
    mem_use_extra(1);
    CHECK_EQ(mem_ram_size(), 0x800000u);
    mem_write32(0x80000010, 0x11111111);
    mem_write32(0x80200010, 0x22222222);
    mem_write32(0x807FFFFC, 0x33333333);
    CHECK_EQ(mem_read32(0x80000010), 0x11111111u);
    CHECK_EQ(mem_read32(0xA0200010), 0x22222222u);
    CHECK_EQ(mem_read32(0x807FFFFC), 0x33333333u);
    CHECK_EQ(mem_ram()[0x200010], 0x22);
    const uint64_t with = rt_state_hash();
    mem_write32(0x80300000, 1);
    CHECK(rt_state_hash() != with);  // two PCs must agree about it too
    mem_use_extra(0);
    CHECK_EQ(mem_read32(0x80200010), 0x11111111u);  // the console's mirror again
    mem_reset();
    CHECK(rt_state_hash() == plain);
}

TEST(scratchpad_is_separate_memory) {
    mem_reset();
    mem_write32(0x1F800004, 0xCAFEBABE);
    CHECK_EQ(mem_read32(0x1F800004), 0xCAFEBABEu);
    CHECK_EQ(mem_read32(0x00000004), 0u);
}

TEST(gpustat_reports_ready) {
    mem_reset();
    CHECK_EQ(mem_read32(0x1F801814) & 0x14000000u, 0x14000000u);  // ready for commands and DMA
}

TEST(loads_exe_into_ram) {
    mem_reset();
    mem_write32(0x80030000, 0xFFFFFFFF);  // BSS must be cleared
    ExeSpec s;
    s.pc0 = 0x80010004;
    s.gp0 = 0x80040000;
    s.b_addr = 0x80030000;
    s.b_size = 16;
    s.words = {0x11111111, 0x22222222};
    auto f = build_exe(s);
    CPUContext c{};
    CHECK_EQ(mem_load_exe(f.data(), f.size(), &c), 0);
    CHECK_EQ(mem_read32(0x80010004), 0x22222222u);
    CHECK_EQ(mem_read32(0x80030000), 0u);
    CHECK_EQ(c.pc, 0x80010004u);
    CHECK_EQ(c.r[28], 0x80040000u);
    CHECK_EQ(c.r[29], 0x801FFF00u);
    CHECK_EQ(c.r[30], 0x801FFF00u);
}

TEST(exe_without_stack_uses_default) {
    ExeSpec s;
    s.s_addr = 0;
    s.words = {0};
    auto f = build_exe(s);
    CPUContext c{};
    CHECK_EQ(mem_load_exe(f.data(), f.size(), &c), 0);
    CHECK_EQ(c.r[29], 0x801FFFF0u);
}

TEST(rejects_invalid_exe) {
    std::vector<uint8_t> junk(0x900, 0);
    CPUContext c{};
    CHECK(mem_load_exe(junk.data(), junk.size(), &c) != 0);
}

TEST(bios_strlen_and_memcpy) {
    mem_reset();
    CPUContext c{};
    put_string(0x80001000, "twisted");
    c.r[4] = 0x80001000;
    c.r[9] = 0x1B;
    rt_bios_call(&c, 0xA0);
    CHECK_EQ(c.r[2], 7u);
    c.r[4] = 0x80002000;
    c.r[5] = 0x80001000;
    c.r[6] = 8;
    c.r[9] = 0x2A;
    rt_bios_call(&c, 0xA0);
    CHECK_EQ(c.r[2], 0x80002000u);
    CHECK_EQ(int(mem_read8(0x80002006)), int('d'));
}

TEST(bios_printf_formats_guest_arguments) {
    mem_reset();
    CPUContext c{};
    put_string(0x80001000, "%d|%5x|%s|%c|%%|%-3d|%08X");
    put_string(0x80001100, "hi");
    c.r[29] = 0x80003000;
    c.r[4] = 0x80001000;
    c.r[5] = static_cast<uint32_t>(-42);
    c.r[6] = 0xBEEF;
    c.r[7] = 0x80001100;
    mem_write32(0x80003010, 'Z');
    mem_write32(0x80003014, 7);
    mem_write32(0x80003018, 0xABC);
    char out[128];
    rt_bios_format(&c, out, sizeof(out));
    CHECK_EQ(std::string(out), std::string("-42| beef|hi|Z|%|7  |00000ABC"));
}

TEST(unimplemented_bios_call_returns_zero) {
    CPUContext c{};
    c.r[2] = 5;
    c.r[9] = 0x7F;
    rt_bios_call(&c, 0xB0);
    CHECK_EQ(c.r[2], 0u);
}

TEST(indirect_calls_dispatch_to_functions_and_bios) {
    mem_reset();
    CPUContext c{};
    rt_call_indirect(&c, 0x80010000);
    CHECK_EQ(c.r[2], 99u);
    put_string(0x80001000, "abc");
    c.r[4] = 0x80001000;
    c.r[9] = 0x1B;
    rt_call_indirect(&c, 0xA0);
    CHECK_EQ(c.r[2], 3u);
}

TEST(external_jr_calls_known_targets_and_returns_otherwise) {
    CPUContext c{};
    rt_jr_external(&c, 0x80010000);
    CHECK_EQ(c.r[2], 99u);
    c.r[2] = 0;
    rt_jr_external(&c, 0x80123450);  // unknown: treated as a return, no abort
    CHECK_EQ(c.r[2], 0u);
}

// A switch case the recompiler missed is not a return: the code is saved so
// the player can recompile it, unless the target is a call in progress.
TEST(external_jr_to_an_unknown_switch_case_is_captured) {
    mem_reset();
    mem_write32(0x80123450, 0x24020001);
    CPUContext c{};
    rt_calls->depth = rt_calls->base = 0;
    CHECK_EQ(rt_jr_is_return(&c, 0x80123450), 0);
    rt_push(0x80123450);
    rt_push(0x80100000);
    CHECK_EQ(rt_jr_is_return(&c, 0x80123450), 1);
    CHECK_EQ(rt_jr_is_return(&c, 0x80123454), 0);
    c.ra = 0x80123454;
    CHECK_EQ(rt_jr_is_return(&c, 0x80123454), 1);
    rt_calls->depth = 0;
}

TEST(coprocessor_registers_round_trip) {
    CPUContext c{};
    rt_mtc0(&c, 12, 0x40000401);
    CHECK_EQ(rt_mfc0(&c, 12), 0x40000401u);
    rt_mtc2(&c, 9, 0x1234);
    CHECK_EQ(rt_mfc2(&c, 9), 0x1234u);
    rt_ctc2(&c, 24, 0x5678);
    CHECK_EQ(rt_cfc2(&c, 24), 0x5678u);
    c.cop0[12] = 0x0000003C;  // rfe pops the interrupt/mode stack
    rt_rfe(&c);
    CHECK_EQ(c.cop0[12], 0x0000003Fu);
}

TEST(swc2_of_screen_xy_records_precise_position) {
    mem_reset();
    rt_precise_reset();
    CPUContext c{};
    gte_write_data(&c.gte, 14, 0x00140010);   // SXY2 = (16, 20), exact pixels
    // As a projection would leave it: the unrounded position of SXY2.
    c.gte.precise_x16[2] = 16 * 16 + 5;
    c.gte.precise_y16[2] = 20 * 16 - 4;
    c.gte.precise_valid[2] = 1;
    rt_swc2(&c, 14, 0x80003004);
    CHECK_EQ(mem_read32(0x80003004), 0x00140010u);
    int32_t x = 0, y = 0;
    CHECK(rt_precise_lookup(0x3004, 0x00140010, &x, &y));
    CHECK_EQ(x, 16 * 16 + 5);
    CHECK_EQ(y, 20 * 16 - 4);
    // A changed word means the game rewrote it: no precise position.
    CHECK(!rt_precise_lookup(0x3004, 0x00140011, &x, &y));
    // Other registers are stored as usual and record nothing.
    gte_write_data(&c.gte, 9, 0x00000123);
    rt_swc2(&c, 9, 0x80003008);
    CHECK_EQ(mem_read32(0x80003008), 0x00000123u);
    CHECK(!rt_precise_lookup(0x3008, 0x00000123, &x, &y));
}

TEST(a_projected_position_is_found_again_by_its_value) {
    rt_precise_reset();
    CPUContext c{};
    const auto store = [&](uint32_t xy, uint32_t point) {
        c.gte.data[14] = xy;
        c.gte.precise_x16[2] = int32_t(xy & 0xFFFF) * 16 + 5;
        c.gte.precise_y16[2] = int32_t(xy >> 16) * 16;
        c.gte.precise_valid[2] = 1;
        c.gte.point[2] = point;
        c.gte.depth[2] = 900.0f;
        rt_swc2(&c, 14, 0x80003004u);
    };
    c.gte.ctrl[24] = 280u << 16;  // OFX
    GpuProjected p{};
    CHECK(!rt_copied_lookup(0x00140010, &p));
    store(0x00140010, 0x80000007u);
    CHECK(rt_copied_lookup(0x00140010, &p));
    CHECK_EQ(p.point, 0x80000007u);
    CHECK_EQ(p.x16, 16 * 16 + 5);
    CHECK_EQ(p.precise, 1);
    CHECK_EQ(p.middle16, 280 * 16);
    int32_t middle = 0;
    CHECK(rt_vertex_middle(0x80003004u, 0x00140010, &middle));
    CHECK_EQ(middle, 280 * 16);
    CHECK(!rt_vertex_middle(0x80003004u, 0x00140011, &middle));
    CHECK(!rt_copied_lookup(0x00140011, &p));
    // Read into a register, and stored by the game much later or not at all.
    c.gte.data[14] = 0x00200030;
    rt_precise_note_read(&c, 14, 0x00200030);
    CHECK(rt_copied_lookup(0x00200030, &p));
    CHECK_EQ(p.point, 0x80000007u);
    for (uint32_t i = 0; i < 70000; ++i) store(0x00500000 + i % 200, 0x80000001u);
    CHECK(!rt_copied_lookup(0x00140010, &p));  // long ago
}

TEST(a_point_off_the_screen_is_still_known) {
    // The screen position is clamped, so it has no unrounded one; where the
    // point really is still counts for how it moves.
    rt_precise_reset();
    CPUContext c{};
    c.gte.data[14] = 0x001403FF;
    c.gte.precise_x16[2] = 1500 * 16;
    c.gte.precise_y16[2] = 20 * 16;
    c.gte.precise_valid[2] = 0;
    c.gte.point[2] = 0x80000007u;
    c.gte.depth[2] = 90.0f;
    rt_swc2(&c, 14, 0x80003004u);
    int32_t x = 0, y = 0;
    float depth = 0;
    CHECK(!rt_precise_lookup(0x3004, 0x001403FF, &x, &y));
    CHECK_EQ(rt_point_lookup(0x3004, 0x001403FF, &depth, &x, &y), 0x80000007u);
    CHECK_EQ(x, 1500 * 16);
}

TEST(a_screen_xy_loaded_back_keeps_its_precise_position) {
    // Projected once into a table, then loaded for each polygon that uses it
    // and stored from there into the drawing command.
    for (const uint32_t table : {0x80003004u, 0x1F800010u}) {
        rt_precise_reset();
        CPUContext c{};
        c.gte.data[14] = 0x00140010;
        c.gte.precise_x16[2] = 16 * 16 + 5;
        c.gte.precise_y16[2] = 20 * 16 - 4;
        c.gte.precise_valid[2] = 1;
        c.gte.point[2] = 0x80000007u;
        c.gte.depth[2] = 900.0f;
        rt_swc2(&c, 14, table);
        c.gte.precise_valid[2] = 0;
        rt_lwc2(&c, 12, table);
        CHECK_EQ(c.gte.data[12], 0x00140010u);
        rt_swc2(&c, 12, 0x80104008);  // the drawing command, 1 MB further
        int32_t x = 0, y = 0;
        CHECK(rt_precise_lookup(0x104008, 0x00140010, &x, &y));
        CHECK_EQ(x, 16 * 16 + 5);
        CHECK_EQ(y, 20 * 16 - 4);
        float depth = 0;
        CHECK_EQ(rt_point_lookup(0x104008, 0x00140010, &depth, &x, &y), 0x80000007u);
        CHECK(depth == 900.0f);
        // Rewritten since: a plain number.
        mem_write32(table, 0x00150010);
        rt_lwc2(&c, 13, table);
        CHECK_EQ(c.gte.data[13], 0x00150010u);
        CHECK(!c.gte.precise_valid[1]);
        // Any other register is only loaded.
        mem_write32(table, 0x00001234);
        rt_lwc2(&c, 0, table);
        CHECK_EQ(c.gte.data[0], 0x00001234u);
    }
}

TEST(swc2_of_screen_xy_marks_the_word_as_projected_even_without_a_precise_value) {
    mem_reset();
    rt_precise_reset();
    CPUContext c{};
    gte_write_data(&c.gte, 14, 0x00140010);  // SXY2, no unrounded value
    c.gte.precise_valid[2] = 0;
    rt_swc2(&c, 14, 0x80003004);
    CHECK(rt_vertex_from_gte(0x3004, 0x00140010));
    int32_t x = 0, y = 0;
    CHECK(!rt_precise_lookup(0x3004, 0x00140010, &x, &y));
    CHECK(!rt_vertex_from_gte(0x3004, 0x00140011));  // rewritten by the game
    CHECK(!rt_vertex_from_gte(0x3008, 0x00140010));  // never stored by the GTE
}

TEST(screen_xy_read_into_a_register_and_stored_counts_as_projected) {
    // Hand-written renderers read SXY with MFC2 and store it with SW.
    mem_reset();
    rt_precise_reset();
    CPUContext c{};
    gte_write_data(&c.gte, 14, 0x00140010);
    c.gte.precise_valid[2] = 0;
    const uint32_t v = rt_mfc2(&c, 14);
    mem_write32(0x80003004, v);
    CHECK(rt_vertex_from_gte(0x3004, 0x00140010));
    mem_write32(0x80003008, 0x00140011);       // a word the game made itself
    CHECK(!rt_vertex_from_gte(0x3008, 0x00140011));
    gte_write_data(&c.gte, 9, 0x00000123);     // not a screen position
    mem_write32(0x8000300C, rt_mfc2(&c, 9));
    CHECK(!rt_vertex_from_gte(0x300C, 0x00000123));
}

namespace {
void project_to(CPUContext& c, uint32_t addr, uint32_t word, uint32_t point, float depth, int32_t x16, int32_t y16) {
    gte_write_data(&c.gte, 14, word);
    c.gte.precise_valid[2] = 1;
    c.gte.precise_x16[2] = x16;
    c.gte.precise_y16[2] = y16;
    c.gte.point[2] = point;
    c.gte.depth[2] = depth;
    rt_swc2(&c, 14, addr);
}
}  // namespace

TEST(no_corner_is_forgotten_among_the_thousands_of_a_frame) {
    mem_reset();
    rt_precise_reset();
    CPUContext c{};
    const auto word = [](uint32_t i) { return (i * 7 % 320) | (i * 13 / 320 % 240) << 16 | (i / 4000) << 9; };
    std::set<uint32_t> all;
    for (uint32_t i = 0; i < 6000; ++i) {
        all.insert(word(i));
        project_to(c, 0x80003000 + (i & 1023) * 4, word(i), 0x80000001u, 100.0f, 0, 0);
    }
    uint32_t lost = 0;
    GpuProjected p;
    for (uint32_t w : all) lost += !rt_copied_lookup(w, &p);
    CHECK(all.size() > 3000);
    CHECK_EQ(lost, 0u);
}

TEST(half_way_between_two_corners_is_half_way_in_space) {
    // The first game halves its ground where the middle is on the screen.
    mem_reset();
    rt_precise_reset();
    CPUContext c{};
    const uint32_t at[4] = {0x80004000, 0x80004004, 0x80004008, 0x8000400C}, mid = 0x80005000, list = 0x80006000;
    const auto xy = [](int x, int y) { return uint32_t(x & 0xFFFF) | uint32_t(y) << 16; };
    // Two near corners and, three times as far, two others.
    project_to(c, at[0], xy(0, 200), 0x80000011u, 100.0f, 0, 200 * 16);
    project_to(c, at[1], xy(300, 200), 0x80000012u, 100.0f, 300 * 16, 200 * 16);
    project_to(c, at[2], xy(100, 100), 0x80000013u, 300.0f, 100 * 16, 100 * 16);
    project_to(c, at[3], xy(200, 100), 0x80000014u, 300.0f, 200 * 16, 100 * 16);
    for (uint32_t i = 0; i < 4; ++i) mem_write32(list + i * 4, at[i]);
    const uint32_t words[5] = {xy(50, 150), xy(150, 200), xy(250, 150), xy(150, 100), xy(150, 150)};
    for (uint32_t i = 0; i < 5; ++i) mem_write32(mid + i * 4, words[i]);
    rt_halved(list, mid);
    GpuProjected p{};
    CHECK(rt_copied_lookup(words[0], &p));
    CHECK(p.depth == 200.0f);
    CHECK_EQ(p.x16, 75 * 16);   // the further one counts for more
    CHECK_EQ(p.y16, 125 * 16);
    const uint32_t point = p.point;
    CHECK(rt_copied_lookup(words[1], &p));
    CHECK(p.depth == 100.0f);
    CHECK_EQ(p.x16, 150 * 16);  // equally far: where the game put it
    CHECK(p.point != point && p.point != 0);
    CHECK(rt_copied_lookup(words[4], &p));
    CHECK(p.depth == 200.0f);
    CHECK_EQ(p.y16, 125 * 16);
    // Words that aren't those corners' middles are left alone.
    mem_write32(mid, xy(77, 20));
    rt_halved(list, mid);
    CHECK(!rt_copied_lookup(xy(77, 20), &p));
}

int main() { return run_all_tests(); }
