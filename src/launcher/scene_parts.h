// Small drawing pieces the scene's files share: the palette, the ways things
// move, glass, keys and buttons. Not for use outside src/launcher.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "canvas.h"
#include "model.h"

namespace nativetm::launcher {

constexpr float kPi = 3.14159265358979f;

// The palette: smoke, steel and fire.
inline const Color kInk = rgb(246, 242, 240);       // main text
inline const Color kWarm = rgb(214, 204, 202);      // details
inline const Color kMuted = rgb(178, 168, 168);     // hints
inline const Color kAccent = rgb(196, 20, 30);      // selection, focus: blood red
inline const Color kEmber = rgb(214, 48, 52);
inline const Color kHot = rgb(255, 190, 188);
inline const Color kBlood = rgb(92, 4, 8);

inline uint32_t hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
inline float hash01(uint32_t x) { return float(hash(x) & 0xFFFFFF) / float(0xFFFFFF); }

inline float ease(float t) {
    t = clamp01(t);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

// Like ease, but it runs a little past the end and comes back, as a thing
// set down by hand does.
inline float ease_back(float t) {
    t = clamp01(t);
    const float k = 1.25f, u = t - 1.f;
    return 1.f + (k + 1.f) * u * u * u + k * u * u;
}

// A breath, from 0 to 1: a slow rise and an easier fall. Its pace drifts a
// little from one breath to the next, so a pulse never ticks like a clock.
inline float breath(double t, float per_second, uint32_t seed) {
    const float s = float(seed % 97u);
    const float wander = 0.16f * std::sin(float(t) * 0.21f + s) + 0.09f * std::sin(float(t) * 0.53f + s * 1.7f);
    const float ph = float(std::fmod(t * double(per_second) + double(wander) + double(s) * 0.37, 1.0));
    const float q = ph < 0 ? ph + 1.f : ph;
    if (q < 0.42f) {
        const float k = q / 0.42f;
        return k * k * (3 - 2 * k);
    }
    const float k = (q - 0.42f) / 0.58f;
    return 1.f - k * k * (3 - 2 * k);
}

// A damped spring: 0 at rest, swinging either side for a moment after age 0.
inline float punch(float age) {
    if (age < 0 || age > 0.9f) return 0;
    return std::exp(-age * 7.f) * std::sin(age * 26.f);
}

inline const Color kAmber = rgb(236, 160, 52);  // a disc that has gone missing, a changed number

// What sets each game apart, wherever it is shown.
struct GameLook {
    const char* year;
    Color colour, bright;
    float tint;  // how strongly it colours the room while picked
};
const GameLook& look_of(int game);
int game_index(const std::string& id);  // its place in the games list; 0 for others

// Where the card beside the list is; everything the picked row opens is there
// too. wide: the Mods page, where vehicles need the room.
Rect stage_place(float w, float h, float u, bool wide = false);

void key_cap(Canvas& c, Rect cap, float u, float alpha);
// A controller face button. kind: 1 cross, 2 circle, 3 square, 4 triangle.
void pad_button(Canvas& c, int kind, float x, float y, float r, float u, float alpha);
// The face button a line of a controls page is about, or 0.
int pad_kind(const std::string& label);
void glass_panel(Canvas& c, Rect panel, float radius, float u, float alpha, Color edge);

}  // namespace nativetm::launcher
