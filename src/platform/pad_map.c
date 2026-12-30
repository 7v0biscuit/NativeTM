#include "pad_map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ---- Remapping ---- */

#define KEY_ESCAPE 41

static const char* const k_names[16] = {"select", "l3", "r3", "start", "up", "right", "down", "left",
                                        "l2", "r2", "l1", "r1", "triangle", "circle", "cross", "square"};
static const char* const k_titles[16] = {"Select", "L3", "R3", "Start", "Up", "Right", "Down", "Left",
                                         "L2", "R2", "L1", "R1", "Triangle", "Circle", "Cross", "Square"};

static int bit_index(uint16_t button) {
    for (int q = 0; q < 16; ++q)
        if (button == (1u << q)) return q;
    return -1;
}

void pad_bindings_default(PadBindings* b) {
    for (int q = 0; q < 16; ++q) b->key[q] = b->pad[q] = -1;
    for (unsigned i = 0; i < sizeof(k_keys) / sizeof(k_keys[0]); ++i) b->key[bit_index(k_keys[i].button)] = (int16_t)k_keys[i].key;
    for (int i = 0; i < PAD_GP_COUNT; ++i)
        if (k_gamepad[i]) b->pad[bit_index(k_gamepad[i])] = (int8_t)i;
    b->pad[bit_index(PAD_L2)] = PAD_GP_LEFT_TRIGGER;
    b->pad[bit_index(PAD_R2)] = PAD_GP_RIGHT_TRIGGER;
}

int pad_bindings_is_default(const PadBindings* b) {
    PadBindings d;
    pad_bindings_default(&d);
    return memcmp(&d, b, sizeof d) == 0;
}

int pad_bind_key(PadBindings* b, int q, int scancode) {
    if (q < 0 || q > 15 || scancode < 0 || scancode >= PAD_KEY_COUNT || scancode == KEY_ESCAPE) return -1;
    for (int o = 0; o < 16; ++o)
        if (o != q && b->key[o] == scancode) b->key[o] = b->key[q];
    b->key[q] = (int16_t)scancode;
    return 0;
}

int pad_bind_pad(PadBindings* b, int q, int input) {
    if (q < 0 || q > 15 || input < 0 || input >= PAD_GP_INPUTS || input == PAD_GP_GUIDE) return -1;
    for (int o = 0; o < 16; ++o)
        if (o != q && b->pad[o] == input) b->pad[o] = b->pad[q];
    b->pad[q] = (int8_t)input;
    return 0;
}

static void format(const int* codes, char* out, int size) {
    int n = 0;
    out[0] = 0;
    for (int q = 0; q < 16 && n < size; ++q) n += snprintf(out + n, (size_t)(size - n), "%s%s=%d", q ? " " : "", k_names[q], codes[q]);
}

void pad_bindings_format_keys(const PadBindings* b, char* out, int size) {
    int c[16];
    for (int q = 0; q < 16; ++q) c[q] = b->key[q];
    format(c, out, size);
}

void pad_bindings_format_pad(const PadBindings* b, char* out, int size) {
    int c[16];
    for (int q = 0; q < 16; ++q) c[q] = b->pad[q];
    format(c, out, size);
}

/* Reads "name=number" pairs into codes; every number in [-1, most). */
static int parse(const char* text, int* codes, int most) {
    const char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ',') ++p;
        if (!*p) break;
        const char* eq = strchr(p, '=');
        if (!eq) return -1;
        int q = -1;
        for (int i = 0; i < 16; ++i)
            if (strlen(k_names[i]) == (size_t)(eq - p) && strncmp(p, k_names[i], (size_t)(eq - p)) == 0) q = i;
        char* end = NULL;
        const long v = strtol(eq + 1, &end, 10);
        if (q < 0 || end == eq + 1 || (*end && *end != ' ' && *end != '\t' && *end != ',') || v < -1 || v >= most) return -1;
        codes[q] = (int)v;
        p = end;
    }
    return 0;
}

int pad_bindings_parse_keys(PadBindings* b, const char* text) {
    int c[16];
    for (int q = 0; q < 16; ++q) c[q] = b->key[q];
    if (parse(text, c, PAD_KEY_COUNT) != 0) return -1;
    for (int q = 0; q < 16; ++q) b->key[q] = (int16_t)(c[q] == KEY_ESCAPE ? -1 : c[q]);
    return 0;
}

int pad_bindings_parse_pad(PadBindings* b, const char* text) {
    int c[16];
    for (int q = 0; q < 16; ++q) c[q] = b->pad[q];
    if (parse(text, c, PAD_GP_INPUTS) != 0) return -1;
    for (int q = 0; q < 16; ++q) b->pad[q] = (int8_t)(c[q] == PAD_GP_GUIDE ? -1 : c[q]);
    return 0;
}

uint16_t pad_buttons_bound_keys(const uint8_t* keys, const PadBindings* b) {
    uint16_t out = 0;
    for (int q = 0; q < 16; ++q)
        if (b->key[q] >= 0 && keys[b->key[q]]) out |= (uint16_t)(1u << q);
    return out;
}

uint16_t pad_buttons_bound_gamepad(const uint8_t* buttons, int16_t left_trigger, int16_t right_trigger,
                                   const PadBindings* b) {
    uint16_t out = 0;
    for (int q = 0; q < 16; ++q) {
        const int in = b->pad[q];
        const int held = in < 0                       ? 0
                         : in == PAD_GP_LEFT_TRIGGER  ? left_trigger >= TRIGGER_PRESS
                         : in == PAD_GP_RIGHT_TRIGGER ? right_trigger >= TRIGGER_PRESS
                                                      : buttons[in] != 0;
        if (held) out |= (uint16_t)(1u << q);
    }
    return out;
}

const char* pad_key_name(int sc) {
    static const char* const letters[26] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                                            "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
    static const char* const digits[10] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
    static const char* const fkeys[12] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
    static const char* const pad[16] = {"Keypad /", "Keypad *", "Keypad -", "Keypad +", "Keypad Enter",
                                        "Keypad 1", "Keypad 2", "Keypad 3", "Keypad 4", "Keypad 5",
                                        "Keypad 6", "Keypad 7", "Keypad 8", "Keypad 9", "Keypad 0", "Keypad ."};
    static char other[16];
    if (sc < 0) return "None";
    if (sc >= 4 && sc <= 29) return letters[sc - 4];
    if (sc >= 30 && sc <= 39) return digits[sc - 30];
    if (sc >= 58 && sc <= 69) return fkeys[sc - 58];
    if (sc >= 84 && sc <= 99) return pad[sc - 84];
    switch (sc) {
    case 40: return "Enter";
    case 42: return "Backspace";
    case 43: return "Tab";
    case 44: return "Space";
    case 45: return "-";
    case 46: return "=";
    case 47: return "[";
    case 48: return "]";
    case 49: return "\\";
    case 51: return ";";
    case 52: return "'";
    case 53: return "`";
    case 54: return ",";
    case 55: return ".";
    case 56: return "/";
    case 57: return "Caps Lock";
    case 73: return "Insert";
    case 74: return "Home";
    case 75: return "Page Up";
    case 76: return "Delete";
    case 77: return "End";
    case 78: return "Page Down";
    case 79: return "Right arrow";
    case 80: return "Left arrow";
    case 81: return "Down arrow";
    case 82: return "Up arrow";
    case 224: return "Left Ctrl";
    case 225: return "Left Shift";
    case 226: return "Left Alt";
    case 228: return "Right Ctrl";
    case 229: return "Right Shift";
    case 230: return "Right Alt";
    default: snprintf(other, sizeof other, "Key %d", sc); return other;
    }
}

const char* pad_input_name(int input) {
    static const char* const names[PAD_GP_INPUTS] = {
        "Bottom face button", "Right face button", "Left face button", "Top face button", "Back / View",
        "Home",               "Start / Menu",      "Left stick click", "Right stick click", "Left shoulder",
        "Right shoulder",     "D-pad up",          "D-pad down",       "D-pad left",        "D-pad right",
        "Left trigger",       "Right trigger"};
    return input >= 0 && input < PAD_GP_INPUTS ? names[input] : "None";
}

const char* pad_button_title(int q) { return q >= 0 && q < 16 ? k_titles[q] : ""; }
const char* pad_button_name(int q) { return q >= 0 && q < 16 ? k_names[q] : ""; }
