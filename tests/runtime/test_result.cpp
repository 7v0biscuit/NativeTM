// Reading a match's result from game memory (the [result] reader in a game's
// config), for ranked play.
#include "../testing.h"
#include "psx_runtime.h"
#include "result.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
RecompResultReader reader(uint32_t bytes) {
    RecompResultReader r{};
    r.over_bytes = bytes;
    r.over_addr = 0x801F0000;
    r.over_value = 1;
    r.winner_bytes = bytes;
    r.winner_addr = 0x801F0004;
    return r;
}
void write(uint32_t bytes, uint32_t addr, uint32_t v) {
    if (bytes == 1) mem_write8(addr, (uint8_t)v);
    else if (bytes == 2) mem_write16(addr, (uint16_t)v);
    else mem_write32(addr, v);
}
}  // namespace

TEST(reads_each_width) {
    for (uint32_t bytes : {1u, 2u, 4u}) {
        mem_reset();
        RecompResultReader r = reader(bytes);
        rt_result_set_reader(&r);
        CHECK(rt_result_has_reader());
        CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);  // not over yet
        write(bytes, 0x801F0004, 2);
        CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);  // a winner, but not over
        write(bytes, 0x801F0000, 1);
        CHECK_EQ(rt_result_poll(), RT_RESULT_P2);
        write(bytes, 0x801F0004, 1);
        CHECK_EQ(rt_result_poll(), RT_RESULT_P1);
    }
}

TEST(signed_comparisons) {
    // TM2: a car is destroyed when its health drops below zero.
    mem_reset();
    RecompResultReader r{};
    r.over_bytes = 1 | (RECOMP_COND_NE << RECOMP_COND_OP_SHIFT);
    r.over_addr = 0x801F0000;
    r.over_value = 0;
    r.p1_bytes = 2 | RECOMP_COND_SIGNED | (RECOMP_COND_LT << RECOMP_COND_OP_SHIFT);
    r.p1_addr = 0x801F0012;  // controller 2's health: controller 1 wins below 0
    r.p1_value = 0;
    r.p2_bytes = 2 | RECOMP_COND_SIGNED | (RECOMP_COND_LT << RECOMP_COND_OP_SHIFT);
    r.p2_addr = 0x801F0010;
    r.p2_value = 0;
    rt_result_set_reader(&r);
    mem_write8(0x801F0000, 1);  // in a match
    mem_write16(0x801F0010, 120);
    mem_write16(0x801F0012, 95);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    mem_write16(0x801F0012, 0);  // zero is not below zero
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    mem_write16(0x801F0012, (uint16_t)-6);
    CHECK_EQ(rt_result_poll(), RT_RESULT_P1);
    mem_write8(0x801F0000, 0);  // not in a match: nothing counts
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    // Unsigned comparisons treat the same bits as a large number.
    r.p1_bytes = 2 | (RECOMP_COND_GT << RECOMP_COND_OP_SHIFT);
    r.p1_value = 1000;
    rt_result_set_reader(&r);
    mem_write8(0x801F0000, 1);
    mem_write16(0x801F0012, 95);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    mem_write16(0x801F0012, (uint16_t)-6);
    CHECK_EQ(rt_result_poll(), RT_RESULT_P1);
}

TEST(wide_reads_use_the_whole_value) {
    mem_reset();
    RecompResultReader r = reader(4);
    r.over_value = 0x00010001;
    rt_result_set_reader(&r);
    mem_write32(0x801F0004, 1);
    mem_write32(0x801F0000, 0x00000001);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    mem_write32(0x801F0000, 0x00010001);
    CHECK_EQ(rt_result_poll(), RT_RESULT_P1);
}

TEST(a_winner_other_than_1_or_2_is_no_result) {
    mem_reset();
    RecompResultReader r = reader(1);
    rt_result_set_reader(&r);
    mem_write8(0x801F0000, 1);
    mem_write8(0x801F0004, 0);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    mem_write8(0x801F0004, 3);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
}

// Games that keep no single winner value: one condition per controller.
TEST(per_controller_conditions) {
    mem_reset();
    RecompResultReader r{};
    r.over_bytes = 1; r.over_addr = 0x801F0000; r.over_value = 6;
    r.p1_bytes = 1; r.p1_addr = 0x801F0010; r.p1_value = 1;
    r.p2_bytes = 2; r.p2_addr = 0x801F0020; r.p2_value = 1;
    rt_result_set_reader(&r);
    CHECK(rt_result_has_reader());
    mem_write8(0x801F0000, 6);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);  // over, but nobody has won
    mem_write8(0x801F0000, 17);
    mem_write8(0x801F0010, 1);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);  // won, but not over
    mem_write8(0x801F0000, 6);
    CHECK_EQ(rt_result_poll(), RT_RESULT_P1);
    mem_write16(0x801F0020, 1);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);  // both at once: no result
    mem_write8(0x801F0010, 0);
    CHECK_EQ(rt_result_poll(), RT_RESULT_P2);
    // One condition without the other is no reader.
    r.p2_bytes = 0;
    rt_result_set_reader(&r);
    CHECK(!rt_result_has_reader());
}

TEST(a_car_that_isnt_there_yet_hasnt_lost) {
    // TM4 counts the cars in the arena before the second one is made, and
    // with an imported vehicle to load that lasts for many frames.
    mem_reset();
    RecompResultReader r{};
    r.over_bytes = 4 | (RECOMP_COND_NE << RECOMP_COND_OP_SHIFT); r.over_addr = 0x801F0000;
    r.p1_bytes = 4; r.p1_addr = 0x801F0010;  // controller 2's car is gone
    r.p2_bytes = 4; r.p2_addr = 0x801F0020;
    rt_result_set_reader(&r);
    mem_write32(0x801F0000, 1);
    mem_write32(0x801F0020, 0x80100000);
    for (int i = 0; i < 10; ++i) CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    CHECK(!rt_result_started());
    mem_write32(0x801F0010, 0x80110000);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);  // both there: the match is on
    CHECK(rt_result_started());
    mem_write32(0x801F0010, 0);
    CHECK_EQ(rt_result_poll(), RT_RESULT_P1);
    rt_result_set_reader(&r);  // another match
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
}

TEST(no_reader_never_reports) {
    mem_reset();
    RecompResultReader none{};
    rt_result_set_reader(&none);
    CHECK(!rt_result_has_reader());
    mem_write8(0x801F0000, 1);
    mem_write8(0x801F0001, 1);
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
    rt_result_set_reader(nullptr);
    CHECK(!rt_result_has_reader());
    CHECK_EQ(rt_result_poll(), RT_RESULT_NONE);
}

TEST(a_result_counts_once_it_holds_for_three_frames) {
    // TM3's two car pointers can be set a frame apart, which looks for that
    // one frame like a destroyed car; a real result holds for many frames.
    RecompResultReader r{};
    rt_result_set_reader(&r);  // also starts the count afresh
    CHECK_EQ(rt_result_settle(RT_RESULT_P1), RT_RESULT_NONE);
    CHECK_EQ(rt_result_settle(RT_RESULT_NONE), RT_RESULT_NONE);  // a glitch
    CHECK_EQ(rt_result_settle(RT_RESULT_P1), RT_RESULT_NONE);
    CHECK_EQ(rt_result_settle(RT_RESULT_P1), RT_RESULT_NONE);
    CHECK_EQ(rt_result_settle(RT_RESULT_P1), RT_RESULT_P1);
    CHECK_EQ(rt_result_settle(RT_RESULT_P1), RT_RESULT_P1);
    // A change of winner starts the count again.
    CHECK_EQ(rt_result_settle(RT_RESULT_P2), RT_RESULT_NONE);
    CHECK_EQ(rt_result_settle(RT_RESULT_P2), RT_RESULT_NONE);
    CHECK_EQ(rt_result_settle(RT_RESULT_P2), RT_RESULT_P2);
}

int main() { return run_all_tests(); }
