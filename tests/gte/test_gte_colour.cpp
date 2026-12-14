// Matrix, lighting and colour commands, with values worked out by hand from
// the documented formulas.
#include <cstring>

#include "../testing.h"
#include "gte.h"

namespace {
uint32_t ins(uint32_t cmd, int sf, int lm = 0, int mx = 0, int v = 0, int cv = 0) {
    return 0x4A000000u | (uint32_t(sf) << 19) | (uint32_t(mx) << 17) | (uint32_t(v) << 15) | (uint32_t(cv) << 13) |
           (uint32_t(lm) << 10) | cmd;
}
uint32_t pair(int lo, int hi) { return (uint32_t(uint16_t(lo))) | (uint32_t(uint16_t(hi)) << 16); }

void identity(Gte* g, int base) {
    gte_write_ctrl(g, base + 0, pair(0x1000, 0));
    gte_write_ctrl(g, base + 1, pair(0, 0));
    gte_write_ctrl(g, base + 2, pair(0x1000, 0));
    gte_write_ctrl(g, base + 3, pair(0, 0));
    gte_write_ctrl(g, base + 4, 0x1000);
}

Gte setup() {
    Gte g;
    std::memset(&g, 0, sizeof(g));
    identity(&g, 0);   // RT
    identity(&g, 8);   // LLM
    identity(&g, 16);  // LCM
    return g;
}

void set_ir(Gte* g, int a, int b, int c) {
    gte_write_data(g, 9, uint32_t(a));
    gte_write_data(g, 10, uint32_t(b));
    gte_write_data(g, 11, uint32_t(c));
}

int32_t mac(const Gte& g, int i) { return int32_t(gte_read_data(&g, 24 + i)); }
uint32_t rgb2(const Gte& g) { return gte_read_data(&g, 22); }
uint32_t flag(const Gte& g) { return gte_read_ctrl(&g, 31); }
}  // namespace

TEST(sqr_squares_ir) {
    Gte g = setup();
    set_ir(&g, 3, 4, -5);
    gte_command(&g, ins(0x28, 0));
    CHECK_EQ(mac(g, 1), 9);
    CHECK_EQ(mac(g, 2), 16);
    CHECK_EQ(mac(g, 3), 25);
    CHECK_EQ(gte_read_data(&g, 11), 25u);
}

TEST(op_is_a_cross_product_with_the_diagonal) {
    Gte g = setup();
    set_ir(&g, 1, 2, 3);
    gte_command(&g, ins(0x0C, 1));
    CHECK_EQ(mac(g, 1), 1);
    CHECK_EQ(mac(g, 2), -2);
    CHECK_EQ(mac(g, 3), 1);
}

TEST(gpf_scales_ir_by_ir0_and_pushes_a_colour) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x55000000);  // code byte only
    gte_write_data(&g, 8, 0x800);
    set_ir(&g, 0x100, 0x200, 0x300);
    gte_command(&g, ins(0x3D, 1));
    CHECK_EQ(mac(g, 1), 0x80);
    CHECK_EQ(mac(g, 3), 0x180);
    CHECK_EQ(rgb2(g), 0x55181008u);
}

TEST(gpl_adds_to_the_accumulators) {
    Gte g = setup();
    gte_write_data(&g, 25, 0x10);
    gte_write_data(&g, 26, 0x20);
    gte_write_data(&g, 27, 0x30);
    gte_write_data(&g, 8, 0x800);
    set_ir(&g, 0x100, 0x100, 0x100);
    gte_command(&g, ins(0x3E, 1));
    CHECK_EQ(mac(g, 1), 0x90);
    CHECK_EQ(mac(g, 2), 0xA0);
    CHECK_EQ(mac(g, 3), 0xB0);
}

TEST(colour_fifo_saturates_and_flags) {
    Gte g = setup();
    gte_write_data(&g, 8, 0x1000);
    set_ir(&g, 0x1000, -16, 0x10);
    gte_command(&g, ins(0x3D, 1));
    CHECK_EQ(rgb2(g), 0x000100FFu);
    CHECK_EQ(flag(g), (1u << 21) | (1u << 20));
}

TEST(mvmva_rotation_plus_translation) {
    Gte g = setup();
    gte_write_ctrl(&g, 5, 1);
    gte_write_ctrl(&g, 6, 2);
    gte_write_ctrl(&g, 7, 3);
    gte_write_data(&g, 0, pair(10, 20));
    gte_write_data(&g, 1, 30);
    gte_command(&g, ins(0x12, 1, 0, 0, 0, 0));
    CHECK_EQ(mac(g, 1), 11);
    CHECK_EQ(mac(g, 2), 22);
    CHECK_EQ(mac(g, 3), 33);
}

TEST(mvmva_far_colour_translation_drops_the_first_column) {
    Gte g = setup();
    gte_write_ctrl(&g, 21, 100);
    gte_write_data(&g, 0, pair(10, 20));
    gte_write_data(&g, 1, 30);
    gte_command(&g, ins(0x12, 1, 0, 0, 0, 2));
    CHECK_EQ(mac(g, 1), 0);
    CHECK_EQ(mac(g, 2), 20);
    CHECK_EQ(mac(g, 3), 30);
}

TEST(mvmva_light_matrix_times_ir_without_translation) {
    Gte g = setup();
    gte_write_ctrl(&g, 8, pair(0x800, 0));  // L11 = 0.5
    set_ir(&g, 100, 200, 300);
    gte_command(&g, ins(0x12, 1, 0, 1, 3, 3));
    CHECK_EQ(mac(g, 1), 50);
    CHECK_EQ(mac(g, 2), 200);
    CHECK_EQ(mac(g, 3), 300);
}

TEST(ncs_lights_a_normal) {
    Gte g = setup();
    gte_write_data(&g, 0, pair(0x800, 0));
    gte_write_data(&g, 1, 0);
    gte_command(&g, ins(0x1E, 1, 1));
    CHECK_EQ(gte_read_data(&g, 9), 0x800u);
    CHECK_EQ(rgb2(g), 0x00000080u);
}

TEST(nccs_multiplies_by_the_colour) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x00204080);
    gte_write_data(&g, 0, pair(0x800, 0));
    gte_write_data(&g, 1, 0);
    gte_command(&g, ins(0x1B, 1, 1));
    CHECK_EQ(mac(g, 1), 0x400);
    CHECK_EQ(rgb2(g), 0x00000040u);
}

TEST(ncds_full_depth_cue_gives_the_far_colour) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x00204080);
    gte_write_data(&g, 0, pair(0x800, 0));
    gte_write_data(&g, 1, 0);
    gte_write_data(&g, 8, 0x1000);
    gte_write_ctrl(&g, 21, 0x10);
    gte_write_ctrl(&g, 22, 0x20);
    gte_write_ctrl(&g, 23, 0x30);
    gte_command(&g, ins(0x13, 1, 1));
    CHECK_EQ(mac(g, 1), 0x10);
    CHECK_EQ(mac(g, 2), 0x20);
    CHECK_EQ(mac(g, 3), 0x30);
    CHECK_EQ(rgb2(g), 0x00030201u);
}

TEST(nct_pushes_three_colours) {
    Gte g = setup();
    gte_write_data(&g, 0, pair(0x100, 0));
    gte_write_data(&g, 1, 0);
    gte_write_data(&g, 2, pair(0x200, 0));
    gte_write_data(&g, 3, 0);
    gte_write_data(&g, 4, pair(0x300, 0));
    gte_write_data(&g, 5, 0);
    gte_command(&g, ins(0x20, 1, 1));
    CHECK_EQ(gte_read_data(&g, 20), 0x10u);
    CHECK_EQ(gte_read_data(&g, 21), 0x20u);
    CHECK_EQ(gte_read_data(&g, 22), 0x30u);
}

TEST(cc_applies_background_and_colour) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x00FFFFFF);
    set_ir(&g, 0x800, 0x400, 0x200);
    gte_command(&g, ins(0x1C, 1, 1));
    CHECK_EQ(rgb2(g), 0x001F3F7Fu);
}

TEST(dpcs_without_depth_keeps_the_colour) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x30204080);
    gte_command(&g, ins(0x10, 1));
    CHECK_EQ(rgb2(g), 0x30204080u);
    CHECK_EQ(gte_read_data(&g, 9), 0x800u);
}

TEST(dpct_works_through_the_fifo) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x7F000000);
    gte_write_data(&g, 20, 0x00000011);
    gte_write_data(&g, 21, 0x00000022);
    gte_write_data(&g, 22, 0x00000033);
    gte_command(&g, ins(0x2A, 1));
    CHECK_EQ(gte_read_data(&g, 20), 0x7F000011u);
    CHECK_EQ(gte_read_data(&g, 21), 0x7F000022u);
    CHECK_EQ(gte_read_data(&g, 22), 0x7F000033u);
}

TEST(intpl_interpolates_ir_toward_far_colour) {
    Gte g = setup();
    set_ir(&g, 0x100, 0x200, 0x300);
    gte_command(&g, ins(0x11, 1));
    CHECK_EQ(rgb2(g), 0x00302010u);
    gte_write_data(&g, 8, 0x800);  // halfway to FC = 0
    set_ir(&g, 0x100, 0x200, 0x300);
    gte_command(&g, ins(0x11, 1));
    CHECK_EQ(rgb2(g), 0x00181008u);
}

TEST(dcpl_colour_times_ir) {
    Gte g = setup();
    gte_write_data(&g, 6, 0x00808080);
    set_ir(&g, 0x1000, 0x800, 0);
    gte_command(&g, ins(0x29, 1));
    CHECK_EQ(rgb2(g), 0x00004080u);
}

int main() { return run_all_tests(); }
