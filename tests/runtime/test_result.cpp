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

int main() { return run_all_tests(); }
