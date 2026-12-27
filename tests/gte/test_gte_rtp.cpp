// Perspective transformation and the depth commands, with values worked out
// by hand from the documented formulas.
#include <cstdlib>
#include <cstring>

#include "../testing.h"
#include "gte.h"

namespace {
const uint32_t RTPS = 0x4A180001;    // sf=1
const uint32_t RTPS_SF0 = 0x4A100001;
const uint32_t RTPS_LM = 0x4A180401; // sf=1, lm=1
const uint32_t RTPT = 0x4A280030;    // sf=1
const uint32_t NCLIP = 0x4B400006;
const uint32_t AVSZ3 = 0x4B58002D;
const uint32_t AVSZ4 = 0x4B68002E;

uint32_t pair(int lo, int hi) { return (uint32_t(uint16_t(lo))) | (uint32_t(uint16_t(hi)) << 16); }

// Identity rotation (1.0 = 0x1000), no translation, H = 1000, no offset.
Gte setup() {
    Gte g;
    std::memset(&g, 0, sizeof(g));
    gte_write_ctrl(&g, 0, pair(0x1000, 0));
    gte_write_ctrl(&g, 1, pair(0, 0));
    gte_write_ctrl(&g, 2, pair(0x1000, 0));
    gte_write_ctrl(&g, 3, pair(0, 0));
    gte_write_ctrl(&g, 4, 0x1000);
    gte_write_ctrl(&g, 26, 1000);
    return g;
}

void vertex(Gte* g, int n, int x, int y, int z) {
    gte_write_data(g, 2 * n, pair(x, y));
    gte_write_data(g, 2 * n + 1, uint32_t(uint16_t(z)));
}

uint32_t flag(const Gte& g) { return gte_read_ctrl(&g, 31); }
}  // namespace

TEST(rtps_projects_a_point_at_distance_h) {
    Gte g = setup();
    vertex(&g, 0, 100, 50, 1000);
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 25), 100u);  // MAC1-3
    CHECK_EQ(gte_read_data(&g, 26), 50u);
    CHECK_EQ(gte_read_data(&g, 27), 1000u);
    CHECK_EQ(gte_read_data(&g, 9), 100u);   // IR1-3
    CHECK_EQ(gte_read_data(&g, 11), 1000u);
    CHECK_EQ(gte_read_data(&g, 19), 1000u); // SZ3
    CHECK_EQ(gte_read_data(&g, 14), pair(100, 50));
    CHECK_EQ(flag(g), 0u);
}

TEST(rtps_adds_the_screen_offset) {
    Gte g = setup();
    gte_write_ctrl(&g, 24, 160u << 16);
    gte_write_ctrl(&g, 25, 120u << 16);
    vertex(&g, 0, 100, 50, 1000);
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 14), pair(260, 170));
}

TEST(widescreen_narrows_screen_x_by_three_quarters) {
    Gte g = setup();
    gte_write_ctrl(&g, 24, 160u << 16);
    gte_write_ctrl(&g, 25, 120u << 16);
    vertex(&g, 0, 100, 50, 1000);
    gte_set_widescreen(1);
    gte_command(&g, RTPS);
    gte_set_widescreen(0);
    CHECK_EQ(gte_read_data(&g, 14), pair(235, 170));  // 160 + 100 * 3/4; y unchanged
    int32_t x16, y16;
    CHECK(gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK_EQ(x16, 235 * 16);
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 14), pair(260, 170));  // off again
}

TEST(rtps_split_squash) {
    Gte g = setup();
    gte_write_ctrl(&g, 24, 160u << 16);
    gte_write_ctrl(&g, 25, 120u << 16);
    vertex(&g, 0, 100, 50, 1000);
    int32_t x16, y16;
    gte_set_split_squash(1);  // heights halved around OFY
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 14), pair(260, 145));
    CHECK(gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK_EQ(x16, 260 * 16);
    CHECK_EQ(y16, 145 * 16);
    gte_set_split_squash(2);  // widths halved around OFX
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 14), pair(210, 170));
    CHECK(gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK_EQ(x16, 210 * 16);
    gte_set_widescreen(1);  // both: 160 + 100 * 3/4 / 2
    gte_command(&g, RTPS);
    gte_set_widescreen(0);
    CHECK_EQ(gte_read_data(&g, 14), pair(197, 170));
    gte_set_split_squash(0);
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 14), pair(260, 170));  // off again
}

TEST(rtps_division_overflow) {
    Gte g = setup();
    vertex(&g, 0, 100, 0, 400);  // H >= 2 * SZ3
    gte_command(&g, RTPS);
    // 0x1FFFF * 100 >> 16 = 199
    CHECK_EQ(gte_read_data(&g, 14), pair(199, 0));
    CHECK_EQ(flag(g), (1u << 17) | (1u << 31));
}

TEST(what_is_too_near_counts_as_half_of_h_away) {
    // The chip draws it as if it were there, even from behind the eye.
    for (const int z : {900, 400, 1, -300}) {
        Gte g = setup();
        vertex(&g, 0, 101, -33, z);
        gte_command(&g, RTPS);
        float depth = 0;
        int32_t x = 0, y = 0;
        CHECK(gte_point(&g, 2, &depth, &x, &y) != 0);
        const float want = z == 900 ? 900.0f : 500.0f;
        CHECK(depth > want - 0.1f && depth < want + 0.1f);
        const uint32_t shown = gte_read_data(&g, 14);
        CHECK(std::abs(x - int16_t(shown) * 16) <= 32);
        CHECK(std::abs(y - int16_t(shown >> 16) * 16) <= 32);
        CHECK(gte_precise_sxy(&g, 2, &x, &y));
    }
}

TEST(a_near_point_keeps_its_place_though_the_chip_rounds_its_depth) {
    Gte g = setup();
    gte_write_ctrl(&g, 26, 100);
    gte_write_ctrl(&g, 7, 60);  // z + 60
    gte_write_ctrl(&g, 4, 0x0FC0);  // z a little short of whole
    vertex(&g, 0, 300, 0, 1);
    gte_command(&g, RTPS);
    float depth = 0;
    int32_t x = 0, y = 0;
    CHECK(gte_point(&g, 2, &depth, &x, &y) != 0);
    CHECK(depth > 60.9f && depth < 61.0f);
    CHECK(gte_precise_sxy(&g, 2, &x, &y));
    CHECK(x > 491 * 16 && x < 494 * 16);  // 300 * 100 / 60.98
}

TEST(rtps_screen_x_saturates) {
    Gte g = setup();
    vertex(&g, 0, 2000, 0, 1000);
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 14), pair(0x3FF, 0));
    CHECK_EQ(flag(g), (1u << 14) | (1u << 31));
}

TEST(rtps_negative_depth_saturates_sz3) {
    Gte g = setup();
    vertex(&g, 0, 0, 0, -100);
    gte_command(&g, RTPS);
    CHECK_EQ(gte_read_data(&g, 19), 0u);
    CHECK_EQ(gte_read_data(&g, 11), 0xFFFFFF9Cu);  // IR3 = -100
    CHECK_EQ(flag(g), (1u << 18) | (1u << 17) | (1u << 31));
}

TEST(rtps_depth_cue_ir0) {
    Gte g = setup();
    gte_write_ctrl(&g, 27, 0x10);      // DQA
    gte_write_ctrl(&g, 28, 0x100000);  // DQB
    vertex(&g, 0, 0, 0, 1000);
    gte_command(&g, RTPS);
    // MAC0 = 0x10000 * 0x10 + 0x100000 = 0x200000; IR0 = MAC0 >> 12
    CHECK_EQ(gte_read_data(&g, 24), 0x200000u);
    CHECK_EQ(gte_read_data(&g, 8), 0x200u);
}

TEST(rtps_lm_clamps_ir_at_zero) {
    Gte g = setup();
    vertex(&g, 0, -100, 0, 1000);
    gte_command(&g, RTPS_LM);
    CHECK_EQ(gte_read_data(&g, 9), 0u);
    CHECK_EQ(gte_read_data(&g, 25), 0xFFFFFF9Cu);  // MAC1 keeps -100
    CHECK_EQ(gte_read_data(&g, 14), pair(0, 0));   // projected from IR1
    CHECK_EQ(flag(g), (1u << 24) | (1u << 31));
}

TEST(rtps_sf0_ir3_flag_uses_the_shifted_value) {
    Gte g = setup();
    vertex(&g, 0, 0, 0, 8);  // MAC3 = 0x8000 with sf=0
    gte_command(&g, RTPS_SF0);
    CHECK_EQ(gte_read_data(&g, 27), 0x8000u);
    CHECK_EQ(gte_read_data(&g, 11), 0x7FFFu);  // saturated
    CHECK_EQ(gte_read_data(&g, 19), 8u);       // SZ3 = MAC3 >> 12
    CHECK((flag(g) & (1u << 22)) == 0);        // but 0x8000 >> 12 is in range
}

TEST(rtps_mac1_overflow_flag) {
    Gte g = setup();
    gte_write_ctrl(&g, 5, 0x7FFFFFFF);  // TRX
    vertex(&g, 0, 0x7FFF, 0, 1000);
    gte_command(&g, RTPS);
    CHECK(flag(g) & (1u << 30));
}

TEST(rtpt_projects_three_vertices) {
    Gte g = setup();
    vertex(&g, 0, 10, 0, 1000);
    vertex(&g, 1, 20, 0, 1000);
    vertex(&g, 2, 30, 0, 1000);
    gte_command(&g, RTPT);
    CHECK_EQ(gte_read_data(&g, 12), pair(10, 0));
    CHECK_EQ(gte_read_data(&g, 13), pair(20, 0));
    CHECK_EQ(gte_read_data(&g, 14), pair(30, 0));
    CHECK_EQ(gte_read_data(&g, 17), 1000u);
    CHECK_EQ(gte_read_data(&g, 18), 1000u);
    CHECK_EQ(gte_read_data(&g, 19), 1000u);
}

TEST(rtps_pushes_the_depth_fifo) {
    Gte g = setup();
    for (int z : {100, 200, 300, 400}) {
        vertex(&g, 0, 0, 0, z);
        gte_command(&g, RTPS);
    }
    CHECK_EQ(gte_read_data(&g, 16), 100u);
    CHECK_EQ(gte_read_data(&g, 17), 200u);
    CHECK_EQ(gte_read_data(&g, 18), 300u);
    CHECK_EQ(gte_read_data(&g, 19), 400u);
}

TEST(nclip_gives_the_winding) {
    Gte g = setup();
    gte_write_data(&g, 12, pair(0, 0));
    gte_write_data(&g, 13, pair(10, 0));
    gte_write_data(&g, 14, pair(0, 10));
    gte_command(&g, NCLIP);
    CHECK_EQ(gte_read_data(&g, 24), 100u);
    gte_write_data(&g, 13, pair(0, 10));
    gte_write_data(&g, 14, pair(10, 0));
    gte_command(&g, NCLIP);
    CHECK_EQ(gte_read_data(&g, 24), uint32_t(-100));
}

TEST(avsz3_and_avsz4_average_depths) {
    Gte g = setup();
    gte_write_ctrl(&g, 29, 0x555);
    gte_write_data(&g, 17, 300);
    gte_write_data(&g, 18, 300);
    gte_write_data(&g, 19, 300);
    gte_command(&g, AVSZ3);
    CHECK_EQ(gte_read_data(&g, 24), 1228500u);
    CHECK_EQ(gte_read_data(&g, 7), 299u);
    gte_write_ctrl(&g, 30, 0x400);
    gte_write_data(&g, 16, 100);
    gte_write_data(&g, 17, 200);
    gte_write_data(&g, 18, 300);
    gte_write_data(&g, 19, 400);
    gte_command(&g, AVSZ4);
    CHECK_EQ(gte_read_data(&g, 7), 250u);
    CHECK_EQ(flag(g), 0u);
}

TEST(avsz3_saturates_otz) {
    Gte g = setup();
    gte_write_ctrl(&g, 29, 0x1000);  // MAC0 = 3 * 0xFFFF << 12: fits, OTZ does not
    gte_write_data(&g, 17, 0xFFFF);
    gte_write_data(&g, 18, 0xFFFF);
    gte_write_data(&g, 19, 0xFFFF);
    gte_command(&g, AVSZ3);
    CHECK_EQ(gte_read_data(&g, 7), 0xFFFFu);
    CHECK_EQ(flag(g), (1u << 18) | (1u << 31));
}

int main() { return run_all_tests(); }
