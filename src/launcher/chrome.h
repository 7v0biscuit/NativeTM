// Chrome lettering and emblems in the spirit of 90s console menus: polished
// metal that reflects a pale sky above a dark horizon and fire below, a heavy
// dark outline, a bevelled edge and a glint that runs across.
//
// Shapes come in as coverage masks, so text and icons share one look.
#pragma once
#include <string>
#include <vector>

#include "canvas.h"
#include "model.h"
#include "text.h"

namespace nativetm::launcher {

struct Mask {
    int x0 = 0, y0 = 0, w = 0, h = 0;  // where the mask sits on the canvas
    std::vector<float> a;              // coverage, row by row
    float at(int x, int y) const {     // canvas coordinates; 0 outside
        x -= x0;
        y -= y0;
        if (x < 0 || y < 0 || x >= w || y >= h) return 0.f;
        return a[size_t(y) * size_t(w) + size_t(x)];
    }
};

// A mask of the text with its baseline at y, with room around it for an
// outline and a shadow of up to pad pixels.
Mask text_mask(const Font& f, const std::string& text, float px, float x, float y, float tracking, int pad);
// A mask of a launcher icon.
Mask icon_mask(Icon icon, float cx, float cy, float size, int pad);

struct ChromeStyle {
    float top = 0, bottom = 1;  // the band the reflection spans (canvas y)
    float outline = 2;          // dark outline width in pixels
    float shadow = 3;           // drop shadow offset in pixels
    float bevel = 1.5f;         // bevel depth in pixels
    float glint = -1;           // where the glint is across the shape, 0..1; <0 for none
    float heat = 0;             // 0 polished chrome, 1 white hot
    float glow = 0;             // fire glow around the shape
    float alpha = 1;
};

void draw_chrome(Canvas& c, const Mask& m, const ChromeStyle& style);

// The colour of the chrome at height v (0 top of the band, 1 bottom).
Color chrome_colour(float v);

}  // namespace nativetm::launcher
