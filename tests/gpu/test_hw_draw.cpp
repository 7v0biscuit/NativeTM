// Untextured drawing on Vulkan must match the software renderer.
#include "../testing.h"
#include "hw_scenes.h"

namespace {
void tri(uint32_t cmd, std::initializer_list<int> xy) {
    gpu_gp0_write(cmd);
    auto it = xy.begin();
    while (it != xy.end()) {
        int x = *it++, y = *it++;
        gpu_gp0_write(gp_xy(x, y));
    }
}
void shaded(int n, const uint32_t* colours, const int* xy) {
    gpu_gp0_write((n == 4 ? 0x38000000u : 0x30000000u) | colours[0]);
    for (int i = 0; i < n; ++i) {
        if (i) gpu_gp0_write(colours[i]);
        gpu_gp0_write(gp_xy(xy[2 * i], xy[2 * i + 1]));
    }
}
}  // namespace

TEST(flat_and_gouraud_triangles_match) {
    check_matches_soft([] {
        full_area();
        tri(0x200000F8, {0, 0, 4, 0, 0, 4});
        tri(0x20F80000, {10, 10, 60, 25, 20, 70});      // clockwise
        tri(0x2000F800, {80, 10, 90, 70, 130, 20});     // counter-clockwise
        tri(0x20123456, {200, 5, 201, 90, 199, 60});    // thin
        const uint32_t c[3] = {0x0000F8, 0x00F800, 0xF80000};
        const int p[6] = {150, 100, 300, 120, 180, 250};
        shaded(3, c, p);
        const uint32_t c4[4] = {0x102030, 0xF0E0D0, 0x808080, 0x00FF00};
        const int p4[8] = {320, 10, 450, 30, 330, 140, 470, 160};
        shaded(4, c4, p4);
    });
}

TEST(rects_and_sprites_match) {
    check_matches_soft([] {
        full_area();
        gpu_gp0_write(0x680000F8); gpu_gp0_write(gp_xy(3, 3));
        gpu_gp0_write(0x7000F800); gpu_gp0_write(gp_xy(10, 3));
        gpu_gp0_write(0x78F80000); gpu_gp0_write(gp_xy(30, 3));
        gpu_gp0_write(0x60808080); gpu_gp0_write(gp_xy(60, 3)); gpu_gp0_write(gp_xy(37, 21));
    });
}

TEST(lines_match) {
    check_matches_soft([] {
        full_area();
        tri(0x400000F8, {2, 3, 90, 3});
        tri(0x400000F8, {5, 5, 5, 80});
        tri(0x4000F800, {10, 10, 60, 30});
        tri(0x40F80000, {100, 100, 70, 10});
        gpu_gp0_write(0x58FF0000);  // shaded polyline
        gpu_gp0_write(gp_xy(200, 10));
        gpu_gp0_write(0x0000FF00);
        gpu_gp0_write(gp_xy(260, 60));
        gpu_gp0_write(0x000000FF);
        gpu_gp0_write(gp_xy(210, 90));
        gpu_gp0_write(0x55555555);
    });
}

TEST(dither_matches) {
    check_matches_soft([] {
        full_area();
        gpu_gp0_write(0xE1000200);
        const uint32_t c[4] = {0x000000, 0x40C0F0, 0x8080FF, 0xFFFFFF};
        const int p[8] = {0, 0, 200, 0, 0, 150, 200, 150};
        shaded(4, c, p);
    });
}

TEST(draw_area_clips_at_4x) {
    check_matches_soft([] {
        full_area();
        gpu_gp0_write(0xE3000000 | (20u << 10) | 30u);
        gpu_gp0_write(0xE4000000 | (100u << 10) | 120u);
        tri(0x280000F8, {0, 0, 200, 0, 0, 200, 200, 200});    // quad over the whole area
        gpu_gp0_write(0x6000F800); gpu_gp0_write(gp_xy(110, 90)); gpu_gp0_write(gp_xy(40, 40));
        tri(0x40F80000, {0, 50, 300, 60});
        gpu_gp0_write(0xE3000000 | (300u << 10) | 300u);      // empty area: x1 < x0
        gpu_gp0_write(0xE4000000 | (200u << 10) | 200u);
        tri(0x20FFFFFF, {250, 250, 400, 260, 260, 400});
    });
}

TEST(quads_split_and_offset_match) {
    check_matches_soft([] {
        full_area();
        gpu_gp0_write(0xE5000000 | ((uint32_t(-20) & 0x7FF) << 11) | 300u);
        tri(0x28F8F800, {0, 30, 100, 40, 10, 120, 110, 130});
        const uint32_t c[4] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF};
        const int p[8] = {150, 30, 250, 20, 140, 140, 260, 150};
        shaded(4, c, p);
    });
}

namespace {
int s_subpixel = 0;  // in 1/16 pixel, added to both left-edge vertices
int left_edge_lookup(uint32_t addr, uint32_t word, int32_t* x16, int32_t* y16) {
    if (addr != 0x1004 && addr != 0x100C) return 0;
    *x16 = int32_t(word & 0xFFFF) * 16 + s_subpixel;
    *y16 = int32_t(word >> 16) * 16;
    return 1;
}
// First lit pixel of scaled row y, or -1.
int first_lit(GpuBackend* b, int y) {
    std::vector<uint8_t> row(400 * 4);
    if (HW_READ_SCALED(b, 0, y, 400, 1, row.data()) != 0) return -2;
    for (int x = 0; x < 400; ++x)
        if (row[size_t(x) * 4] | row[size_t(x) * 4 + 1] | row[size_t(x) * 4 + 2]) return x;
    return -1;
}
}  // namespace

TEST(precise_vertices_move_edges_by_subpixel_steps) {
    // At 4x, moving the left edge by half a console pixel moves it by two
    // drawn pixels; whole-pixel vertices could only move it by four.
    GpuBackend* b = hw_or_skip(4);
    gpu_init(b);
    gpu_set_precise_lookup(left_edge_lookup);
    int edge[3];
    for (int i = 0; i < 3; ++i) {
        s_subpixel = i * 8;
        full_area();
        gpu_gp0_write(0x02000000); gpu_gp0_write(0); gpu_gp0_write(gp_xy(256, 128));  // clear
        gpu_gp0_write_from(0x20F8F8F8, 0x1000);
        gpu_gp0_write_from(gp_xy(20, 10), 0x1004);
        gpu_gp0_write_from(gp_xy(60, 10), 0x1008);
        gpu_gp0_write_from(gp_xy(20, 60), 0x100C);
        edge[i] = first_lit(b, 30 * 4 + 1);
    }
    gpu_set_precise_lookup(nullptr);
    CHECK_EQ(edge[0], 80);
    CHECK_EQ(edge[1], 82);
    CHECK_EQ(edge[2], 84);
    gpu_init(nullptr);
    HW_DESTROY(b);
}

int main() { return run_all_tests(); }
