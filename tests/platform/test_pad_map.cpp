// Host input to controller buttons: keyboard and gamepad defaults.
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

int main() { return run_all_tests(); }
