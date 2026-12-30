// Frame blending in the front end: recording frames and drawing pictures
// between the last two.
#include <cmath>
#include <cstring>

#include "../testing.h"
#include "gpu.h"
#include "predict.h"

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
    gpu_gp0_write((10u << 16) | ((uint32_t)square_x & 0xFFFFu));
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
    for (int k = -1; k < 3; ++k) {  // 10 pixels a frame
        draw_frame(k & 1 ? 256 : 0, 10 * k);
        flip_to(k & 1 ? 256 : 0);
        for (int i = 0; i < (k < 2 ? 3 : 1); ++i) gpu_predict_vblank();
    }
}

TEST(the_shown_frame_is_blended_then_put_back) {
    two_frames();  // the square was at 10, now at 20 (20 to 27)
    CHECK_EQ(px(24, 12), kRed);
    CHECK_EQ(px(16, 12), 0);
    CHECK_EQ(gpu_predict_begin(0.5f), 0);  // half way from 10 to 20: 15 to 22
    CHECK_EQ(px(16, 12), kRed);
    CHECK_EQ(px(24, 12), 0);
    gpu_predict_end();
    CHECK_EQ(px(24, 12), kRed);
    CHECK_EQ(px(16, 12), 0);
    // The other buffer was never touched.
    CHECK_EQ(px(11, 266), kRed);
    gpu_predict_enable(0);
}

static int s_reads;
static void count_read(void*, int, int, int, int) { ++s_reads; }

TEST(the_first_picture_after_a_frame_shows_the_one_before) {
    two_frames();
    CHECK_EQ(gpu_predict_begin(0.0f), 0);  // where it was: 10 to 17
    CHECK_EQ(px(12, 12), kRed);
    CHECK_EQ(px(21, 12), 0);
    gpu_predict_end();
    CHECK_EQ(gpu_predict_begin(1.0f), -1);  // all the way: the frame as it is
    gpu_predict_enable(0);
}

TEST(blending_never_waits_for_the_graphics_card) {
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

static void upload(int x, int y, int w, int h) {
    gpu_gp0_write(0xA0000000u);
    gpu_gp0_write((uint32_t)(y << 16 | x));
    gpu_gp0_write((uint32_t)(h << 16 | w));
    for (int i = 0; i < w * h / 2; ++i) gpu_gp0_write(0x001F001Fu);
}

TEST(a_frame_with_an_upload_on_screen_is_not_blended) {
    two_frames();
    draw_frame(256, 30);
    upload(0, 256, 16, 32);  // part of a movie
    flip_to(256);
    gpu_predict_vblank();
    CHECK_EQ(gpu_predict_begin(0.5f), -1);
    gpu_predict_enable(0);
}

TEST(two_pixels_in_the_corner_do_not_stop_the_blending) {
    // Three of the games write them every frame, into one of their two buffers.
    two_frames();
    draw_frame(256, 30);
    upload(4, 260, 2, 1);
    flip_to(256);
    gpu_predict_vblank();
    CHECK_EQ(gpu_predict_begin(0.5f), 0);
    CHECK_EQ(px(26, 268), kRed);  // half way from 20 to 30: 25 to 32
    CHECK_EQ(px(34, 268), 0);
    gpu_predict_end();
    gpu_predict_enable(0);
}

TEST(a_change_of_course_shows_only_places_the_game_drew) {
    two_frames();  // 10, then 20
    draw_frame(256, 22);  // then it slowed down: 22 to 29
    flip_to(256);
    gpu_predict_vblank();
    CHECK_EQ(gpu_predict_begin(0.0f), 0);  // where it was: 20 to 27
    CHECK_EQ(px(21, 268), kRed);
    CHECK_EQ(px(28, 268), 0);
    gpu_predict_end();
    CHECK_EQ(gpu_predict_begin(0.99f), 0);  // nearly there, and never past 29
    CHECK_EQ(px(29, 268), kRed);
    CHECK_EQ(px(30, 268), 0);
    gpu_predict_end();
    CHECK_EQ(px(22, 268), kRed);  // the game's own picture is as it was
    CHECK_EQ(px(29, 268), kRed);
    gpu_predict_enable(0);
}

TEST(off_means_nothing_is_blended) {
    two_frames();
    gpu_predict_enable(0);
    CHECK_EQ(gpu_predict_begin(0.5f), -1);
}

int main() { return run_all_tests(); }
