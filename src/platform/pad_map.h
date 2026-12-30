/* Host input to PlayStation controller buttons (default bindings). Key and
   gamepad numbers match SDL3's scancodes and gamepad button order, so the
   window passes SDL's state straight in; nothing here needs SDL. */
#ifndef NATIVETM_PAD_MAP_H
#define NATIVETM_PAD_MAP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Controller buttons, 1 = pressed, in the console's bit order. */
enum {
    PAD_SELECT = 0x0001, PAD_L3 = 0x0002, PAD_R3 = 0x0004, PAD_START = 0x0008,
    PAD_UP = 0x0010, PAD_RIGHT = 0x0020, PAD_DOWN = 0x0040, PAD_LEFT = 0x0080,
    PAD_L2 = 0x0100, PAD_R2 = 0x0200, PAD_L1 = 0x0400, PAD_R1 = 0x0800,
    PAD_TRIANGLE = 0x1000, PAD_CIRCLE = 0x2000, PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000
};

/* Keyboard scancodes (USB usage numbers, as SDL uses). */
enum {
    PAD_KEY_A = 4, PAD_KEY_Q = 20, PAD_KEY_S = 22, PAD_KEY_W = 26, PAD_KEY_X = 27, PAD_KEY_Z = 29,
    PAD_KEY_1 = 30, PAD_KEY_2 = 31, PAD_KEY_RETURN = 40,
    PAD_KEY_RIGHT = 79, PAD_KEY_LEFT = 80, PAD_KEY_DOWN = 81, PAD_KEY_UP = 82,
    PAD_KEY_RSHIFT = 229,
    PAD_KEY_COUNT = 512
};

/* Gamepad buttons (SDL's order). */
enum {
    PAD_GP_SOUTH, PAD_GP_EAST, PAD_GP_WEST, PAD_GP_NORTH, PAD_GP_BACK, PAD_GP_GUIDE, PAD_GP_START,
    PAD_GP_LEFT_STICK, PAD_GP_RIGHT_STICK, PAD_GP_LEFT_SHOULDER, PAD_GP_RIGHT_SHOULDER,
    PAD_GP_DPAD_UP, PAD_GP_DPAD_DOWN, PAD_GP_DPAD_LEFT, PAD_GP_DPAD_RIGHT,
    PAD_GP_COUNT
};

/* keys: PAD_KEY_COUNT entries, non-zero = held. */
uint16_t pad_buttons_from_keys(const uint8_t* keys);
/* buttons: PAD_GP_COUNT entries; triggers 0..32767. */
uint16_t pad_buttons_from_gamepad(const uint8_t* buttons, int16_t left_trigger, int16_t right_trigger);
/* A stick axis (-32768..32767) as the controller's byte (0x80 = centre). */
uint8_t pad_axis_byte(int16_t v);
/* A scaled radial deadzone on one stick (SDL axis values): a stick within
   percent of full tilt from the centre, in any direction, reads as centred;
   past it the distance is stretched so full tilt is still full tilt, and the
   direction is kept. 0 leaves the stick alone. */
void pad_stick_deadzone(int16_t* x, int16_t* y, int percent);

#ifdef __cplusplus
}
#endif

#endif
