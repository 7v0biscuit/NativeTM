#include "pad_map.h"

#include <math.h>

#define TRIGGER_PRESS 10923 /* a third of the way down */

static const struct { int key; uint16_t button; } k_keys[] = {
    {PAD_KEY_UP, PAD_UP},      {PAD_KEY_DOWN, PAD_DOWN},         {PAD_KEY_LEFT, PAD_LEFT},
    {PAD_KEY_RIGHT, PAD_RIGHT}, {PAD_KEY_Z, PAD_CROSS},           {PAD_KEY_X, PAD_CIRCLE},
    {PAD_KEY_A, PAD_SQUARE},   {PAD_KEY_S, PAD_TRIANGLE},        {PAD_KEY_Q, PAD_L1},
    {PAD_KEY_W, PAD_R1},       {PAD_KEY_1, PAD_L2},              {PAD_KEY_2, PAD_R2},
    {PAD_KEY_RETURN, PAD_START}, {PAD_KEY_RSHIFT, PAD_SELECT},
};

static const uint16_t k_gamepad[PAD_GP_COUNT] = {
    [PAD_GP_SOUTH] = PAD_CROSS,          [PAD_GP_EAST] = PAD_CIRCLE,
    [PAD_GP_WEST] = PAD_SQUARE,          [PAD_GP_NORTH] = PAD_TRIANGLE,
    [PAD_GP_BACK] = PAD_SELECT,          [PAD_GP_START] = PAD_START,
    [PAD_GP_LEFT_STICK] = PAD_L3,        [PAD_GP_RIGHT_STICK] = PAD_R3,
    [PAD_GP_LEFT_SHOULDER] = PAD_L1,     [PAD_GP_RIGHT_SHOULDER] = PAD_R1,
    [PAD_GP_DPAD_UP] = PAD_UP,           [PAD_GP_DPAD_DOWN] = PAD_DOWN,
    [PAD_GP_DPAD_LEFT] = PAD_LEFT,       [PAD_GP_DPAD_RIGHT] = PAD_RIGHT,
};

uint16_t pad_buttons_from_keys(const uint8_t* keys) {
    uint16_t b = 0;
    for (unsigned i = 0; i < sizeof(k_keys) / sizeof(k_keys[0]); ++i)
        if (keys[k_keys[i].key]) b |= k_keys[i].button;
    return b;
}

uint16_t pad_buttons_from_gamepad(const uint8_t* buttons, int16_t left_trigger, int16_t right_trigger) {
    uint16_t b = 0;
    for (int i = 0; i < PAD_GP_COUNT; ++i)
        if (buttons[i]) b |= k_gamepad[i];
    if (left_trigger >= TRIGGER_PRESS) b |= PAD_L2;
    if (right_trigger >= TRIGGER_PRESS) b |= PAD_R2;
    return b;
}

uint8_t pad_axis_byte(int16_t v) { return (uint8_t)(((int32_t)v + 32768) >> 8); }

void pad_stick_deadzone(int16_t* x, int16_t* y, int percent) {
    if (percent <= 0) return;
    if (percent > 90) percent = 90;
    const double fx = *x / 32767.0, fy = *y / 32767.0;
    const double m = sqrt(fx * fx + fy * fy), dz = percent / 100.0;
    if (m <= dz) {
        *x = *y = 0;
        return;
    }
    double k = (m - dz) / (1.0 - dz);
    if (k > 1.0) k = 1.0;
    const double sx = fx / m * k * 32767.0, sy = fy / m * k * 32767.0;
    *x = (int16_t)lround(sx < -32768.0 ? -32768.0 : sx > 32767.0 ? 32767.0 : sx);
    *y = (int16_t)lround(sy < -32768.0 ? -32768.0 : sy > 32767.0 ? 32767.0 : sy);
}
