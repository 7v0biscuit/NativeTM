// Host input to controller buttons: keyboard and gamepad defaults.
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "../testing.h"
#include "pad_map.h"

TEST(keyboard_defaults) {
    uint8_t keys[PAD_KEY_COUNT] = {};
    CHECK_EQ(int(pad_buttons_from_keys(keys)), 0);
    keys[PAD_KEY_Z] = keys[PAD_KEY_UP] = keys[PAD_KEY_RETURN] = 1;
    CHECK_EQ(int(pad_buttons_from_keys(keys)), int(PAD_CROSS | PAD_UP | PAD_START));
    std::memset(keys, 0, sizeof(keys));
    keys[PAD_KEY_X] = keys[PAD_KEY_A] = keys[PAD_KEY_S] = keys[PAD_KEY_RSHIFT] = 1;
    CHECK_EQ(int(pad_buttons_from_keys(keys)), int(PAD_CIRCLE | PAD_SQUARE | PAD_TRIANGLE | PAD_SELECT));
    std::memset(keys, 0, sizeof(keys));
    keys[PAD_KEY_Q] = keys[PAD_KEY_W] = keys[PAD_KEY_1] = keys[PAD_KEY_2] = 1;
    CHECK_EQ(int(pad_buttons_from_keys(keys)), int(PAD_L1 | PAD_R1 | PAD_L2 | PAD_R2));
}

TEST(gamepad_buttons_by_position) {
    uint8_t b[PAD_GP_COUNT] = {};
    b[PAD_GP_SOUTH] = b[PAD_GP_NORTH] = b[PAD_GP_DPAD_LEFT] = b[PAD_GP_BACK] = 1;
    CHECK_EQ(int(pad_buttons_from_gamepad(b, 0, 0)), int(PAD_CROSS | PAD_TRIANGLE | PAD_LEFT | PAD_SELECT));
    std::memset(b, 0, sizeof(b));
    b[PAD_GP_EAST] = b[PAD_GP_WEST] = b[PAD_GP_LEFT_SHOULDER] = b[PAD_GP_RIGHT_STICK] = 1;
    CHECK_EQ(int(pad_buttons_from_gamepad(b, 0, 0)), int(PAD_CIRCLE | PAD_SQUARE | PAD_L1 | PAD_R3));
}

TEST(triggers_press_past_a_third) {
    uint8_t b[PAD_GP_COUNT] = {};
    CHECK_EQ(int(pad_buttons_from_gamepad(b, 10000, 0)), 0);
    CHECK_EQ(int(pad_buttons_from_gamepad(b, 12000, 32767)), int(PAD_L2 | PAD_R2));
}

TEST(stick_axes_to_bytes) {
    CHECK_EQ(int(pad_axis_byte(-32768)), 0x00);
    CHECK_EQ(int(pad_axis_byte(0)), 0x80);
    CHECK_EQ(int(pad_axis_byte(32767)), 0xFF);
}

TEST(no_deadzone_leaves_the_stick_alone) {
    int16_t x = 1200, y = -800;
    pad_stick_deadzone(&x, &y, 0);
    CHECK_EQ(int(x), 1200);
    CHECK_EQ(int(y), -800);
}

TEST(a_stick_inside_the_deadzone_reads_centred) {
    // 10%: a drifting stick a little off centre, in any direction.
    int16_t x = 2000, y = -2000;  // about 8.6% of full tilt
    pad_stick_deadzone(&x, &y, 10);
    CHECK_EQ(int(x), 0);
    CHECK_EQ(int(y), 0);
    x = 0; y = 3000;  // about 9.2%
    pad_stick_deadzone(&x, &y, 10);
    CHECK_EQ(int(x), 0);
    CHECK_EQ(int(y), 0);
}

TEST(outside_the_deadzone_the_stick_still_reaches_full_tilt) {
    int16_t x = 32767, y = 0;
    pad_stick_deadzone(&x, &y, 20);
    CHECK_EQ(int(x), 32767);
    CHECK_EQ(int(y), 0);
    x = -32768; y = 0;
    pad_stick_deadzone(&x, &y, 20);
    CHECK(x <= -32767);
    // Just outside the edge starts near zero, not with a jump.
    x = int16_t(0.21 * 32767); y = 0;
    pad_stick_deadzone(&x, &y, 20);
    CHECK(x > 0 && x < 1000);
}

TEST(the_deadzone_keeps_the_direction) {
    // Radial: a diagonal stays diagonal (an axis-by-axis deadzone would bend it).
    int16_t x = 12000, y = 12000;
    pad_stick_deadzone(&x, &y, 25);
    CHECK(x > 0);
    CHECK(std::abs(int(x) - int(y)) <= 1);
    int16_t a = 30000, b = 3000;  // mostly right, a little down
    pad_stick_deadzone(&a, &b, 25);
    CHECK(b > 0);  // the small part is kept, not cut to zero
    CHECK(std::fabs(std::atan2(double(b), double(a)) - std::atan2(3000.0, 30000.0)) < 0.01);
}

int main() { return run_all_tests(); }
