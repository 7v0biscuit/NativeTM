// GTE register behaviour: what reads and writes do beyond plain storage.
#include <cstring>

#include "../testing.h"
#include "gte.h"

namespace {
Gte fresh() {
    Gte g;
    std::memset(&g, 0, sizeof(g));
    return g;
}
}  // namespace

TEST(vz_and_ir_read_sign_extended) {
    Gte g = fresh();
    for (int reg : {1, 3, 5, 8, 9, 10, 11}) {
        gte_write_data(&g, reg, 0x1234FFFE);
        CHECK_EQ(gte_read_data(&g, reg), 0xFFFFFFFEu);
    }
}

TEST(otz_and_sz_read_zero_extended) {
    Gte g = fresh();
    for (int reg : {7, 16, 17, 18, 19}) {
        gte_write_data(&g, reg, 0x1234FFFE);
        CHECK_EQ(gte_read_data(&g, reg), 0x0000FFFEu);
    }
}

TEST(sxyp_write_pushes_the_screen_fifo) {
    Gte g = fresh();
    gte_write_data(&g, 12, 0x00010001);
    gte_write_data(&g, 13, 0x00020002);
    gte_write_data(&g, 14, 0x00030003);
    gte_write_data(&g, 15, 0x00040004);
    CHECK_EQ(gte_read_data(&g, 12), 0x00020002u);
    CHECK_EQ(gte_read_data(&g, 13), 0x00030003u);
    CHECK_EQ(gte_read_data(&g, 14), 0x00040004u);
    CHECK_EQ(gte_read_data(&g, 15), 0x00040004u);  // reads SXY2
}

TEST(irgb_write_sets_ir_and_orgb_reads_them_back) {
    Gte g = fresh();
    gte_write_data(&g, 28, (31u << 10) | (16u << 5) | 1u);
    CHECK_EQ(gte_read_data(&g, 9), 1u << 7);
    CHECK_EQ(gte_read_data(&g, 10), 16u << 7);
    CHECK_EQ(gte_read_data(&g, 11), 31u << 7);
    CHECK_EQ(gte_read_data(&g, 29), (31u << 10) | (16u << 5) | 1u);
    CHECK_EQ(gte_read_data(&g, 28), (31u << 10) | (16u << 5) | 1u);
}

TEST(orgb_saturates_each_channel) {
    Gte g = fresh();
    gte_write_data(&g, 9, 0xFFFF8000);  // IR1 negative -> 0
    gte_write_data(&g, 10, 0x7FFF);     // IR2 huge -> 0x1F
    gte_write_data(&g, 11, 0x0F80);     // IR3 -> 0x1F
    CHECK_EQ(gte_read_data(&g, 29), (0x1Fu << 10) | (0x1Fu << 5));
}

TEST(lzcs_counts_leading_sign_bits) {
    Gte g = fresh();
    struct { uint32_t in, out; } cases[] = {
        {0x00000000, 32}, {0xFFFFFFFF, 32}, {0x00000001, 31}, {0x80000000, 1},
        {0x7FFFFFFF, 1},  {0xFFFF0000, 16}, {0x0000FFFF, 16},
    };
    for (auto c : cases) {
        gte_write_data(&g, 30, c.in);
        CHECK_EQ(gte_read_data(&g, 31), c.out);
        CHECK_EQ(gte_read_data(&g, 30), c.in);
    }
    gte_write_data(&g, 31, 5);  // LZCR is read-only
    CHECK_EQ(gte_read_data(&g, 31), 16u);
}

TEST(control_halfword_registers_read_sign_extended) {
    Gte g = fresh();
    for (int reg : {4, 12, 20, 26, 27, 29, 30}) {
        gte_write_ctrl(&g, reg, 0x0000FFF0);
        CHECK_EQ(gte_read_ctrl(&g, reg), 0xFFFFFFF0u);
    }
    gte_write_ctrl(&g, 0, 0x12345678);
    CHECK_EQ(gte_read_ctrl(&g, 0), 0x12345678u);
}

TEST(flag_keeps_writable_bits_and_summarises_errors) {
    Gte g = fresh();
    gte_write_ctrl(&g, 31, 0xFFFFFFFF);
    CHECK_EQ(gte_read_ctrl(&g, 31), 0xFFFFF000u);
    gte_write_ctrl(&g, 31, 1u << 24);  // IR1 saturated: an error bit
    CHECK_EQ(gte_read_ctrl(&g, 31), (1u << 24) | 0x80000000u);
    gte_write_ctrl(&g, 31, 1u << 22);  // IR3 saturated: left out of the summary
    CHECK_EQ(gte_read_ctrl(&g, 31), 1u << 22);
    gte_write_ctrl(&g, 31, 1u << 13);  // SY2 saturated: an error bit
    CHECK_EQ(gte_read_ctrl(&g, 31), (1u << 13) | 0x80000000u);
}

int main() { return run_all_tests(); }
