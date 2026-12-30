// Host input to controller buttons: keyboard and gamepad defaults.
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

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

// Remapping: a table of one key and one pad input per PlayStation button.
static int bit_of(uint16_t button) {
    for (int q = 0; q < 16; ++q)
        if (button == (1u << q)) return q;
    return -1;
}

TEST(default_bindings_match_the_fixed_mapping) {
    PadBindings b;
    pad_bindings_default(&b);
    uint8_t keys[PAD_KEY_COUNT] = {};
    keys[PAD_KEY_Z] = keys[PAD_KEY_UP] = keys[PAD_KEY_RETURN] = keys[PAD_KEY_1] = 1;
    CHECK_EQ(int(pad_buttons_bound_keys(keys, &b)), int(pad_buttons_from_keys(keys)));
    uint8_t pad[PAD_GP_COUNT] = {};
    pad[PAD_GP_SOUTH] = pad[PAD_GP_BACK] = pad[PAD_GP_RIGHT_STICK] = 1;
    CHECK_EQ(int(pad_buttons_bound_gamepad(pad, 0, 32767, &b)), int(pad_buttons_from_gamepad(pad, 0, 32767)));
    CHECK_EQ(b.key[bit_of(PAD_L3)], -1);  // no key for the stick clicks
    CHECK_EQ(b.pad[bit_of(PAD_L2)], PAD_GP_LEFT_TRIGGER);
}

TEST(binding_a_key_moves_it_and_swaps_on_a_clash) {
    PadBindings b;
    pad_bindings_default(&b);
    pad_bind_key(&b, bit_of(PAD_CROSS), PAD_KEY_X);  // X was Circle's
    CHECK_EQ(b.key[bit_of(PAD_CROSS)], PAD_KEY_X);
    CHECK_EQ(b.key[bit_of(PAD_CIRCLE)], PAD_KEY_Z);  // Circle takes Cross's old key
    uint8_t keys[PAD_KEY_COUNT] = {};
    keys[PAD_KEY_X] = 1;
    CHECK_EQ(int(pad_buttons_bound_keys(keys, &b)), int(PAD_CROSS));
    pad_bind_key(&b, bit_of(PAD_L3), 44);  // Space, a key nothing used
    CHECK_EQ(b.key[bit_of(PAD_L3)], 44);
}

TEST(binding_a_pad_input_swaps_too_and_triggers_count) {
    PadBindings b;
    pad_bindings_default(&b);
    pad_bind_pad(&b, bit_of(PAD_CROSS), PAD_GP_RIGHT_TRIGGER);  // R2's
    CHECK_EQ(b.pad[bit_of(PAD_R2)], PAD_GP_SOUTH);
    uint8_t pad[PAD_GP_COUNT] = {};
    CHECK_EQ(int(pad_buttons_bound_gamepad(pad, 0, 32767, &b)), int(PAD_CROSS));
    pad[PAD_GP_SOUTH] = 1;
    CHECK_EQ(int(pad_buttons_bound_gamepad(pad, 0, 0, &b)), int(PAD_R2));
}

TEST(the_menu_keys_cannot_be_bound) {
    PadBindings b;
    pad_bindings_default(&b);
    CHECK_EQ(pad_bind_key(&b, bit_of(PAD_CROSS), 41), -1);  // Escape opens the menu
    CHECK_EQ(pad_bind_pad(&b, bit_of(PAD_CROSS), PAD_GP_GUIDE), -1);
    CHECK_EQ(b.key[bit_of(PAD_CROSS)], PAD_KEY_Z);
    CHECK_EQ(pad_bind_key(&b, 99, PAD_KEY_Z), -1);
}

TEST(bindings_save_and_read_back) {
    PadBindings b, back;
    pad_bindings_default(&b);
    pad_bind_key(&b, bit_of(PAD_CROSS), 44);
    pad_bind_pad(&b, bit_of(PAD_SQUARE), PAD_GP_NORTH);
    char keys[512], pads[512];
    pad_bindings_format_keys(&b, keys, sizeof keys);
    pad_bindings_format_pad(&b, pads, sizeof pads);
    CHECK(std::string(keys).find("cross=44") != std::string::npos);
    pad_bindings_default(&back);
    CHECK_EQ(pad_bindings_parse_keys(&back, keys), 0);
    CHECK_EQ(pad_bindings_parse_pad(&back, pads), 0);
    CHECK(std::memcmp(&b, &back, sizeof b) == 0);
    CHECK(pad_bindings_is_default(&back) == 0);
    pad_bindings_default(&back);
    CHECK(pad_bindings_is_default(&back) == 1);
}

TEST(bad_binding_text_is_refused) {
    PadBindings b;
    pad_bindings_default(&b);
    CHECK_EQ(pad_bindings_parse_keys(&b, "cross=44 nonsense=3"), -1);
    CHECK_EQ(pad_bindings_parse_keys(&b, "cross=9999"), -1);
    CHECK_EQ(pad_bindings_parse_pad(&b, "cross=south"), -1);  // numbers only
    CHECK_EQ(pad_bindings_parse_pad(&b, "l3=-1"), 0);  // none is allowed
    CHECK_EQ(b.pad[bit_of(PAD_L3)], -1);
}

TEST(keys_and_pad_inputs_have_names) {
    CHECK_EQ(std::string(pad_key_name(PAD_KEY_Z)), std::string("Z"));
    CHECK_EQ(std::string(pad_key_name(PAD_KEY_RETURN)), std::string("Enter"));
    CHECK_EQ(std::string(pad_key_name(44)), std::string("Space"));
    CHECK_EQ(std::string(pad_key_name(PAD_KEY_UP)), std::string("Up arrow"));
    CHECK_EQ(std::string(pad_key_name(-1)), std::string("None"));
    CHECK(std::string(pad_key_name(300)).find("Key") == 0);
    CHECK_EQ(std::string(pad_input_name(PAD_GP_SOUTH)), std::string("Bottom face button"));
    CHECK_EQ(std::string(pad_input_name(PAD_GP_LEFT_TRIGGER)), std::string("Left trigger"));
    CHECK_EQ(std::string(pad_button_name(bit_of(PAD_CROSS))), std::string("cross"));
    CHECK_EQ(std::string(pad_button_title(bit_of(PAD_L3))), std::string("L3"));
}

int main() { return run_all_tests(); }
