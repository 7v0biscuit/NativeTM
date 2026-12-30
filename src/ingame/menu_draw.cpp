// Drawing the in-game menu: a dimming veil over the whole game picture and a
// glass panel in the launcher's look, sized to the window (u = one unit of a
// 720-pixel-tall window).
#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

#include "canvas.h"
#include "menu.h"
#include "scene_parts.h"
#include "text.h"

namespace nativetm::ingame {

using namespace launcher;

namespace {

const Fonts& fonts() {
    static Fonts f;
    static std::once_flag once;
    std::call_once(once, [] { f.load_embedded(); });
    return f;
}

constexpr float kRowH = 46, kTitleH = 92, kNoteH = 26, kFootH = 96, kPanelW = 620;

struct Layout {
    float u;
    Rect panel;
    float first_row;  // middle of row 0
};

Layout layout(const Menu& m, int w, int h) {
    Layout l;
    l.u = std::min(float(h) / 720.f, float(w) / 1000.f);
    const float rows = float(m.rows().size()), notes = float(m.notes().size());
    const float ph = (kTitleH + notes * kNoteH + rows * kRowH + kFootH) * l.u;
    const float pw = kPanelW * l.u;
    l.panel = {(float(w) - pw) * 0.5f, (float(h) - ph) * 0.5f, pw, ph};
    l.first_row = l.panel.y + (kTitleH + notes * kNoteH + kRowH * 0.5f) * l.u;
    return l;
}

}  // namespace

float Menu::row_y(int row, int w, int h) const {
    const Layout l = layout(*this, w, h);
    return l.first_row + float(row) * kRowH * l.u;
}

void Menu::draw(uint32_t* argb, int w, int h) const {
    if (w <= 0 || h <= 0) return;
    if (!open_) {
        std::fill(argb, argb + size_t(w) * size_t(h), 0u);
        return;
    }
    const Fonts& f = fonts();
    const Layout l = layout(*this, w, h);
    const float u = l.u;
    const Rect p = l.panel;
    const float radius = 18 * u;
    Canvas c(w, h);
    glass_panel(c, p, radius, u, 1.f, kAccent);

    // Title and the lines under it.
    const float left = p.x + 34 * u, right = p.x + p.w - 34 * u;
    if (f.title.loaded()) f.title.draw(c, title(), 40 * u, left, p.y + 58 * u, kInk, 1.f, 0.5f * u);
    float y = p.y + kTitleH * u;
    for (const auto& note : notes()) {
        if (f.body.loaded()) f.body.draw(c, note, 15 * u, left, y + 4 * u, kAmber);
        y += kNoteH * u;
    }

    // The rows.
    const auto list = rows();
    const bool settings = page_ == Page::picture || page_ == Page::sound;
    for (size_t i = 0; i < list.size(); ++i) {
        const float mid = row_y(int(i), w, h);
        const bool picked = selectable() && int(i) == selected_;
        if (picked) {
            fill_round_rect(c, {p.x + 16 * u, mid - kRowH * 0.5f * u + 3 * u, p.w - 32 * u, kRowH * u - 6 * u}, 8 * u,
                            kAccent, 1.f);
        }
        const Font& face = page_ == Page::controls ? f.body : f.display;
        const float px = page_ == Page::controls ? 17 * u : 25 * u;
        if (face.loaded()) {
            const float base = mid + face.ascent(px) * 0.38f;
            face.draw(c, list[i], px, left, base, picked ? kInk : (page_ == Page::controls ? kWarm : kInk),
                      picked ? 1.f : 0.86f, page_ == Page::controls ? 0.f : 0.4f * u);
            if (settings && f.ui.loaded()) {
                const std::string v = value_text(int(i));
                const std::string shown = picked ? "\xE2\x80\xB9  " + v + "  \xE2\x80\xBA" : v;
                const float vpx = 17 * u;
                f.ui.draw(c, shown, vpx, right - f.ui.width(shown, vpx), mid + f.ui.ascent(vpx) * 0.38f,
                          picked ? kInk : kWarm);
            }
        }
    }

    // The selected setting's description, or how to move about.
    const float foot = p.y + p.h - kFootH * u;
    line(c, p.x + 24 * u, foot + 6 * u, p.x + p.w - 24 * u, foot + 6 * u, 1.f * u, kInk, 0.12f);
    if (f.body.loaded()) {
        std::string text = about();
        if (text.empty())
            text = page_ == Page::controls ? "Circle or Backspace goes back."
                                           : "Cross or Return chooses. Circle or Backspace goes back.";
        else
            text = "Left and right change it. " + text;
        // Up to three lines that fit the panel; a longer text ends in an ellipsis.
        const float bpx = 14 * u, room = p.w - 68 * u;
        std::vector<std::string> lines;
        std::string rest = text;
        while (!rest.empty() && lines.size() < 3) {
            size_t cut = rest.size();
            while (f.body.width(rest.substr(0, cut), bpx) > room) {
                const size_t sp = rest.rfind(' ', cut - 1);
                if (sp == std::string::npos || sp == 0) break;
                cut = sp;
            }
            lines.push_back(rest.substr(0, cut));
            rest = cut < rest.size() ? rest.substr(cut + 1) : "";
        }
        if (!rest.empty()) {
            std::string& last = lines.back();
            while (!last.empty() && f.body.width(last + "\xE2\x80\xA6", bpx) > room) {
                const size_t sp = last.rfind(' ');
                last.resize(sp == std::string::npos ? 0 : sp);
            }
            last += "\xE2\x80\xA6";
        }
        for (size_t i = 0; i < lines.size(); ++i)
            f.body.draw(c, lines[i], bpx, left, foot + (30 + 19 * float(i)) * u, kMuted);
    }

    // To ARGB: the panel nearly solid, everything else a dark veil.
    c.to_argb(argb, w);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            uint32_t& px = argb[size_t(j) * size_t(w) + size_t(i)];
            const float d = sd_round_rect(float(i) + 0.5f, float(j) + 0.5f, p, radius);
            const float a = 150.f + (242.f - 150.f) * coverage(d);
            px = (px & 0x00FFFFFFu) | (uint32_t(std::lround(a)) << 24);
        }
}

}  // namespace nativetm::ingame
