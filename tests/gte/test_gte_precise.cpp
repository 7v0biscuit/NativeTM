// The GTE keeps an unrounded screen position next to each SXY it pushes.
#include <cstring>

#include "../testing.h"
#include "gte.h"

namespace {
const uint32_t RTPS = 0x4A180001;
uint32_t pair(int lo, int hi) { return (uint32_t(uint16_t(lo))) | (uint32_t(uint16_t(hi)) << 16); }

Gte setup() {
    Gte g;
    std::memset(&g, 0, sizeof(g));
    gte_write_ctrl(&g, 0, pair(0x1000, 0));
    gte_write_ctrl(&g, 2, pair(0x1000, 0));
    gte_write_ctrl(&g, 4, 0x1000);
    gte_write_ctrl(&g, 26, 1000);
    return g;
}

void project(Gte* g, int x, int y, int z) {
    gte_write_data(g, 0, pair(x, y));
    gte_write_data(g, 1, uint32_t(uint16_t(z)));
    gte_command(g, RTPS);
}
}  // namespace

TEST(rtps_records_the_unrounded_position) {
    Gte g = setup();
    gte_write_ctrl(&g, 24, 160u << 16);
    project(&g, 100, 50, 3000);  // 33.33, 16.67 before the offset
    CHECK_EQ(gte_read_data(&g, 14), pair(193, 16));
    int32_t x16 = 0, y16 = 0;
    CHECK(gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK_EQ(x16, (160 * 16) + 533);  // 33.333 * 16 = 533.3
    CHECK_EQ(y16, 267);               // 16.667 * 16 = 266.7
}

TEST(precise_positions_move_through_the_fifo) {
    Gte g = setup();
    project(&g, 100, 0, 3000);
    project(&g, 200, 0, 3000);
    int32_t x16 = 0, y16 = 0;
    CHECK(gte_precise_sxy(&g, 1, &x16, &y16));
    CHECK_EQ(x16, 533);
    CHECK(gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK_EQ(x16, 1067);  // 66.67 * 16
}

TEST(writing_sxy_drops_the_precise_value) {
    Gte g = setup();
    project(&g, 100, 0, 3000);
    int32_t x16, y16;
    gte_write_data(&g, 15, pair(5, 5));  // SXYP push
    CHECK(!gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK(gte_precise_sxy(&g, 1, &x16, &y16));  // the projected one moved down
    gte_write_data(&g, 13, pair(5, 5));
    CHECK(!gte_precise_sxy(&g, 1, &x16, &y16));
}

TEST(a_point_too_near_to_divide_has_a_precise_value_too) {
    Gte g = setup();
    project(&g, 101, 0, 400);  // drawn as if at H / 2 = 500
    int32_t x16 = 0, y16 = 0;
    CHECK(gte_precise_sxy(&g, 2, &x16, &y16));
    CHECK(x16 > 201 * 16 && x16 <= 202 * 16);
}

TEST(saturated_positions_have_no_precise_value) {
    Gte g = setup();
    project(&g, 2000, 0, 1000);
    int32_t x16, y16;
    CHECK(!gte_precise_sxy(&g, 2, &x16, &y16));
}

int main() { return run_all_tests(); }
