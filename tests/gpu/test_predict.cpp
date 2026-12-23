// Predicted frames: matching shapes between two game frames and carrying
// them forward along their motion.
#include <cmath>
#include <cstring>

#include "../testing.h"
#include "gpu.h"
#include "predict.h"

static PredShape tri(int x, int y, uint16_t texpage = 0x10, uint8_t u = 0) {
    PredShape p;
    std::memset(&p, 0, sizeof p);
    p.kind = PRED_TRI;
    p.s.texpage = texpage;
    p.s.flags = GPU_TEXTURED;
    for (int i = 0; i < 3; ++i) {
        p.v[i].x = (x + 10 * i) * 16;
        p.v[i].y = y * 16;
        p.v[i].u = uint8_t(u + i);
    }
    return p;
}

TEST(matches_the_same_shapes_in_order) {
    const PredShape prev[3] = {tri(0, 0, 0x10, 0), tri(50, 0, 0x10, 8), tri(90, 0, 0x11, 0)};
    const PredShape cur[3] = {tri(2, 0, 0x10, 0), tri(52, 0, 0x10, 8), tri(92, 0, 0x11, 0)};
    int match[3];
    pred_match(prev, 3, cur, 3, match);
    CHECK_EQ(match[0], 0);
    CHECK_EQ(match[1], 1);
    CHECK_EQ(match[2], 2);
}

TEST(a_new_shape_has_no_match_and_the_rest_still_line_up) {
    const PredShape prev[2] = {tri(0, 0, 0x10, 0), tri(90, 0, 0x11, 0)};
    const PredShape cur[3] = {tri(2, 0, 0x10, 0), tri(40, 40, 0x12, 4), tri(92, 0, 0x11, 0)};
    int match[3];
    pred_match(prev, 2, cur, 3, match);
    CHECK_EQ(match[0], 0);
    CHECK_EQ(match[1], -1);
    CHECK_EQ(match[2], 1);
}

TEST(different_textures_never_match) {
    const PredShape prev[1] = {tri(0, 0, 0x10, 0)};
    const PredShape cur[2] = {tri(0, 0, 0x14, 0), tri(0, 0, 0x10, 5)};
    int match[2];
    pred_match(prev, 1, cur, 2, match);
    CHECK_EQ(match[0], -1);
    CHECK_EQ(match[1], -1);
}

TEST(repeated_tiles_match_their_nearest_counterpart) {
    // A row of identical ground tiles that all slid 4 pixels left: each one
    // pairs with the tile it came from, not the first look-alike.
    PredShape prev[6], cur[6];
    for (int i = 0; i < 6; ++i) {
        prev[i] = tri(40 * i, 0);
        cur[i] = tri(40 * i - 4, 0);
    }
    int match[6];
    pred_match(prev, 6, cur, 6, match);
    for (int i = 0; i < 6; ++i) CHECK_EQ(match[i], i);
}

TEST(shapes_match_when_their_drawing_order_changes) {
    // Depth sorting reorders shapes between frames, far beyond a few places.
    PredShape prev[200], cur[200];
    for (int i = 0; i < 200; ++i) {
        prev[i] = tri(i, 0, uint16_t(0x10 + i % 8), uint8_t(i / 8 * 3));
        cur[199 - i] = tri(i + 1, 0, uint16_t(0x10 + i % 8), uint8_t(i / 8 * 3));
    }
    int match[200];
    pred_match(prev, 200, cur, 200, match);
    for (int i = 0; i < 200; ++i) CHECK_EQ(match[199 - i], i);
}

TEST(flat_colour_shapes_match_even_when_their_shading_changes) {
    PredShape a = tri(0, 0), b = tri(4, 0);
    a.s.flags = b.s.flags = GPU_GOURAUD;
    a.v[0].r = 10;
    b.v[0].r = 200;
    int match[1];
    pred_match(&a, 1, &b, 1, match);
    CHECK_EQ(match[0], 0);
}

TEST(a_shape_moves_on_along_its_motion) {
    const PredShape prev = tri(10, 20), cur = tri(20, 24);  // +10, +4 pixels a step
    PredShape out;
    pred_move(&prev, &cur, 0.5f, &out);
    CHECK_EQ(out.v[0].x, 25 * 16);
    CHECK_EQ(out.v[0].y, 26 * 16);
    CHECK_EQ(out.v[2].x, 45 * 16);
    pred_move(&prev, &cur, 0.0f, &out);
    CHECK_EQ(out.v[0].x, 20 * 16);
    pred_move(&prev, &cur, 3.0f, &out);  // never more than one step ahead
    CHECK_EQ(out.v[0].x, 30 * 16);
}

TEST(a_jump_is_a_cut_not_motion) {
    const PredShape prev = tri(0, 0), cur = tri(60, 0);  // 60 pixels: a cut
    PredShape out;
    pred_move(&prev, &cur, 0.5f, &out);
    CHECK_EQ(out.v[0].x, 60 * 16);
}

TEST(an_unmatched_shape_stays_put) {
    const PredShape cur = tri(20, 24);
    PredShape out;
    pred_move(nullptr, &cur, 0.5f, &out);
    CHECK_EQ(out.v[1].x, 30 * 16);
    CHECK_EQ(out.v[1].y, 24 * 16);
}

TEST(rectangles_move_by_their_corner) {
    PredShape prev, cur, out;
    std::memset(&prev, 0, sizeof prev);
    prev.kind = PRED_RECT;
    prev.x = 100;
    prev.y = 50;
    prev.w = prev.h = 16;
    cur = prev;
    cur.x = 104;
    cur.y = 48;
    pred_move(&prev, &cur, 0.5f, &out);
    CHECK_EQ(out.x, 106);
    CHECK_EQ(out.y, 47);
    CHECK_EQ(out.w, 16);
}

// The front end with the software renderer: two frames of a red square
// moving right, double-buffered, the game updating every third refresh.
static uint16_t px(int x, int y) { return gpu_vram()[y * GPU_VRAM_WIDTH + x] & 0x7FFF; }
static const uint16_t kRed = 0x001F;

static void draw_frame(int buffer_y, int square_x) {
    gpu_gp0_write(0xE3000000u | (uint32_t)(buffer_y << 10));                // draw area top-left
    gpu_gp0_write(0xE4000000u | 319u | (uint32_t)((buffer_y + 239) << 10));  // bottom-right
    gpu_gp0_write(0xE5000000u | (uint32_t)(buffer_y << 11));                // offset
    gpu_gp0_write(0x02000000u);                                             // fill black
    gpu_gp0_write((uint32_t)(buffer_y << 16));
    gpu_gp0_write((240u << 16) | 320u);
    gpu_gp0_write(0x600000FFu);                                             // red 8x8 square
    gpu_gp0_write((10u << 16) | (uint32_t)square_x);
    gpu_gp0_write((8u << 16) | 8u);
}

static void flip_to(int buffer_y) {
    gpu_gp1_write(0x05000000u | (uint32_t)(buffer_y << 10));
}

static void two_frames() {
    gpu_init(soft_renderer_create(gpu_vram()));
    gpu_predict_enable(1);
    gpu_gp1_write(0x08000000u);  // 320x240
    gpu_gp1_write(0x03000000u);  // display on
    draw_frame(256, 10);
    flip_to(256);
    for (int i = 0; i < 3; ++i) gpu_predict_vblank();
    draw_frame(0, 20);
    flip_to(0);
    gpu_predict_vblank();
}

TEST(the_shown_frame_is_drawn_ahead_then_put_back) {
    two_frames();
    CHECK_EQ(px(21, 12), kRed);
    CHECK_EQ(px(30, 12), 0);
    CHECK_EQ(gpu_predict_begin(0.5f), 0);  // half a step ahead: 25 to 32
    CHECK_EQ(px(21, 12), 0);
    CHECK_EQ(px(30, 12), kRed);
    gpu_predict_end();
    CHECK_EQ(px(21, 12), kRed);
    CHECK_EQ(px(30, 12), 0);
    // The other buffer was never touched.
    CHECK_EQ(px(11, 266), kRed);
    gpu_predict_enable(0);
}

static int s_reads;
static void count_read(void*, int, int, int, int) { ++s_reads; }

TEST(drawing_ahead_never_waits_for_the_graphics_card) {
    // A read-back makes the game wait until the card has drawn everything.
    two_frames();
    gpu_backend()->sync_read = count_read;
    s_reads = 0;
    CHECK_EQ(gpu_predict_begin(0.5f), 0);
    gpu_predict_end();
    CHECK_EQ(s_reads, 0);
    CHECK_EQ(px(21, 12), kRed);
    gpu_predict_enable(0);
}

TEST(timing_follows_the_game_step) {
    two_frames();
    CHECK_EQ(gpu_predict_step(), 3);
    // First refresh after the new frame: the real frame, then a third of a step.
    CHECK(gpu_predict_t(0, 1) == 0.0f);
    gpu_predict_vblank();
    CHECK(std::abs(gpu_predict_t(0, 1) - 1.0f / 3.0f) < 1e-6f);
    CHECK(std::abs(gpu_predict_t(1, 2) - 0.5f) < 1e-6f);  // second of two pictures
    gpu_predict_enable(0);
}

TEST(a_frame_with_an_upload_on_screen_is_not_predicted) {
    two_frames();
    draw_frame(256, 30);
    gpu_gp0_write(0xA0000000u);  // upload 2x1 pixels into the frame being drawn
    gpu_gp0_write((260u << 16) | 4u);
    gpu_gp0_write((1u << 16) | 2u);
    gpu_gp0_write(0x001F001Fu);
    flip_to(256);
    gpu_predict_vblank();
    CHECK_EQ(gpu_predict_begin(0.5f), -1);
    gpu_predict_enable(0);
}

TEST(off_means_nothing_is_predicted) {
    two_frames();
    gpu_predict_enable(0);
    CHECK_EQ(gpu_predict_begin(0.5f), -1);
}

int main() { return run_all_tests(); }
