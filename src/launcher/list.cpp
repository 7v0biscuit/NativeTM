// The page's heading, its tabs, and the list down the left side.
#include <algorithm>
#include <cmath>

#include "scene.h"
#include "scene_parts.h"

namespace nativetm::launcher {

void Scene::draw_heading(Canvas& c, const Model& m, int shown, float alpha) {
    const float age = still_ ? 10.f : float(now_ - category_moved_);
    const std::string name = upper(m.categories()[size_t(shown)].name);
    const float px = 36 * u_, tr = 0.8f * u_, base = 136 * u_, x = 56 * u_;
    cascade_text(c, fonts_.title, name, px, x, base, tr, 0.f, alpha, kInk, rgb(214, 204, 204), age);
    const std::vector<std::string> tabs = m.tabs(shown);
    if (tabs.empty()) return;
    // The tabs follow on the same line, with one bar that slides between them.
    const float tpx = 15 * u_, tb = base - 3 * u_;
    float tx = x + fonts_.title.width(name, px, tr) + 40 * u_;
    std::vector<Rect> at;
    for (int t = 0; t < int(tabs.size()); ++t) {
        const float w = fonts_.ui.width(tabs[size_t(t)], tpx);
        const float focus = std::max(0.f, 1.f - std::fabs(float(t) - tab_at_));
        const Rect r{tx - 13 * u_, tb - 26 * u_, w + 26 * u_, 40 * u_};
        at.push_back({tx, 0, w, 0});
        Hit hit{r, shown, -1, -1, false};
        hit.tab = t;
        add_hit(hit);
        const Color own = shown == Model::kMods ? look_of(t).bright : kInk;
        fonts_.ui.draw(c, tabs[size_t(t)], tpx, tx, tb, mix(kWarm, own, focus), alpha * (0.72f + 0.28f * focus));
        tx += w + 28 * u_;
    }
    const int lo = std::clamp(int(std::floor(tab_at_)), 0, int(tabs.size()) - 1), hi = std::min(lo + 1, int(tabs.size()) - 1);
    const float k = clamp01(tab_at_ - float(lo));
    const float bx = at[size_t(lo)].x + (at[size_t(hi)].x - at[size_t(lo)].x) * k, bw = at[size_t(lo)].w + (at[size_t(hi)].w - at[size_t(lo)].w) * k;
    glow(c, bx + bw * 0.5f, tb + 11 * u_, bw * 0.6f, accent_, 0.3f * alpha);
    fill_round_rect(c, {bx, tb + 9 * u_, bw, 3 * u_}, 1.5f * u_, mix(accent_, kHot, 0.3f), alpha);
}

void Scene::draw_list(Canvas& c, const Model& m, const SceneState& s, int shown, float slide, float alpha) {
    const float W = float(c.width()), H = float(c.height());
    const std::vector<Item> items = m.items(shown);
    if (items.empty()) return;
    const float at = m.item_at(shown);
    const bool mods = shown == Model::kMods, opened = m.panel() != Model::Panel::none;
    const float left = 44 * u_ + slide, right = stage_place(W, H, u_, mods).x - 22 * u_, top = 152 * u_, view = H - 72 * u_ - top;
    // Where every row is: the picked one is taller, and a group's name sits
    // above its first row.
    const float label = 30 * u_, tall = 66 * u_;
    const auto low_of = [&](size_t j) { return (items[j].action == Action::vehicle ? 54 : 46) * u_; };
    std::vector<float> y(items.size());
    float content = 0, picked_y = 0, weight = 0;
    for (size_t j = 0; j < items.size(); ++j) {
        const float focus = std::max(0.f, 1.f - std::fabs(float(j) - at));
        if (!items[j].section.empty() && (j == 0 || items[j - 1].section != items[j].section)) content += label + (j ? 6 * u_ : 0.f);
        const float h = low_of(j) + (tall - low_of(j)) * focus;
        y[j] = content + h * 0.5f;
        content += h;
        picked_y += focus * y[j];
        weight += focus;
    }
    picked_y /= std::max(0.001f, weight);
    const float scroll = std::clamp(picked_y - view * 0.5f, 0.f, std::max(0.f, content - view));
    const float moved = still_ ? 10.f : float(now_ - std::max(item_moved_, category_moved_));
    // One pane of glass glides between the rows.
    const float speed = still_ ? 0.f : std::min(1.f, std::fabs(m.item_speed(shown)) * 0.08f);
    c.set_clip({0, top - 2 * u_, right + 12 * u_, view + 4 * u_});
    const Rect pane{left, top + picked_y - scroll - tall * 0.5f * (1.f + 0.1f * speed), right - left, tall * (1.f + 0.1f * speed)};
    draw_selection(c, pane, alpha * (opened ? 0.45f : 1.f), s.time, still_, moved, press_amount(false));
    for (size_t j = 0; j < items.size(); ++j) {
        const Item& it = items[j];
        const bool current = int(j) == m.item(shown);
        const float focus = std::max(0.f, 1.f - std::fabs(float(j) - at)), low = low_of(j), h = low + (tall - low) * focus;
        const float cy = top + y[j] - scroll;
        if (cy + h < top - label || cy - h > top + view) continue;
        // Rows deal in one after another when a page opens.
        const float order = std::max(0.f, (cy - top) / low);
        const float dealt = still_ ? 1.f : clamp01((float(now_ - category_moved_) - 0.022f * order - 0.012f * hash01(uint32_t(j) * 977u + moves_ * 7u)) / 0.28f);
        const float dx = (1.f - ease_back(dealt)) * -34 * u_;
        const float edge = clamp01((cy - top + 14 * u_) / (30 * u_)) * clamp01((top + view - cy + 14 * u_) / (30 * u_));
        const float rest = current ? 1.f : (1.f - 0.4f * rest_) * (opened ? 0.45f : 1.f);
        const float a = alpha * ease(dealt) * edge * rest * (0.84f + 0.16f * focus);
        if (!it.section.empty() && (j == 0 || items[j - 1].section != it.section)) {
            const float ly = cy - h * 0.5f - 9 * u_, px = 12.5f * u_;
            const std::string name = upper(it.section);
            fonts_.ui.draw(c, name, px, left + 14 * u_ + dx, ly, mods ? look_of(m.tab(shown)).bright : kWarm, a * 0.85f, 1.3f * u_);
            const float lx = left + 26 * u_ + fonts_.ui.width(name, px, 1.3f * u_) + dx;
            line(c, lx, ly - 4 * u_, right, ly - 4 * u_, std::max(1.f, 0.8f * u_), kInk, 0.10f * a);
        }
        if (a < 0.02f) continue;
        const float y0 = std::max(top, cy - h * 0.5f), y1 = std::min(top + view, cy + h * 0.5f);
        if (y1 - y0 > 6 * u_) add_hit({{left, y0, right - left, y1 - y0}, shown, int(j), -1, false});
        // The icon, or the game's disc.
        const bool game = it.action == Action::play;
        const GameSlot* const slot = game ? &m.games()[size_t(it.arg)] : nullptr;
        const std::vector<uint32_t>* photo = nullptr;  // the vehicle itself, from the disc
        if (it.action == Action::vehicle && s.thumbs && int(j) >= m.mod_rows() && j - size_t(m.mod_rows()) < s.thumbs->size())
            photo = &(*s.thumbs)[j - size_t(m.mod_rows())];
        if (photo && photo->empty()) photo = nullptr;
        const bool bare = it.action == Action::vehicle && !photo;  // no picture of it: its name says enough
        const float ix = left + (photo ? 42 : 37) * u_ + dx;
        const float bob = current && float_ > 0.f ? float_ * 2.4f * u_ * (breath(now_, 0.2f, 23u) - 0.5f) : 0.f;
        if (game) {
            const float lit = current ? clamp01(1.f - moved / 0.6f) : 0.f;
            draw_badge(c, *slot, ix, cy + bob, (38 + 20 * focus) * u_, a, lit * lit, focus);
        } else if (photo) {
            const float size = (52 + 14 * focus) * u_;
            draw_picture(c, photo, s.thumb_size, s.thumb_size, {ix - size * 0.5f, cy + bob - size * 0.5f, size, size}, a);
        } else if (it.action == Action::person) {
            const Person* const who = m.people().find(it.who);
            draw_face(c, face_of(s, who), it.who, who ? who->colour : "", ix, cy + bob, (15 + 7 * focus) * u_, a);
            if (who && (who->presence == Person::Presence::online || who->presence == Person::Presence::playing)) {
                const float d = (11 + 5 * focus) * u_;
                fill_circle(c, ix + d, cy + bob + d, 5.5f * u_, rgb(18, 12, 14), a);
                fill_circle(c, ix + d, cy + bob + d, 3.8f * u_, who->presence == Person::Presence::online ? rgb(96, 208, 112) : kAmber, a);
            }
        } else if (!bare) {
            const float hop = it.action == Action::surprise && current && moved < 0.55f ? std::sin(moved / 0.55f * kPi) * 7 * u_ : 0.f;
            Color ink = mix(kWarm, kInk, focus);
            if (it.action == Action::vehicle) ink = mix(look_of(m.tab(shown)).bright, kInk, focus);
            draw_icon(c, it.icon, ix, cy + bob - hop, (22 + 7 * focus) * u_, ink, a);
        }
        // The value at the right: a setting's choice, a count, a state.
        const float tx = left + (bare ? 24 : it.action == Action::vehicle ? 82 : 70) * u_ + dx;
        float room = right - 16 * u_ - tx;
        const bool setting = it.action == Action::option;
        const bool noted = setting ? Model::changed(m.options()[size_t(it.arg)])
                                   : it.value.find("changed") != std::string::npos && it.value != "None changed";
        const Color note = rgb(255, 196, 84);
        if (!it.value.empty()) {
            const float vpx = (14.f + 0.8f * focus) * u_, vw = fonts_.ui.width(it.value, vpx), vx = right - 16 * u_ - vw + dx;
            const float vb = cy + fonts_.ui.ascent(vpx) * 0.36f;
            // A new choice rolls into place.
            const float roll = current && setting && !still_ ? ease(clamp01(float(now_ - value_changed_) / 0.3f)) : 1.f;
            Color ink = noted ? note : mix(kWarm, kInk, focus);
            if (slot) {
                const Color own = slot->disc.empty() ? kMuted : slot->disc_found ? look_of(it.arg).bright : kAmber;
                if (slot->disc.empty()) stroke_circle(c, vx - 11 * u_, cy, 3.4f * u_, std::max(1.f, 1.2f * u_), own, a);
                else fill_circle(c, vx - 11 * u_, cy, 3.6f * u_, own, a);
                if (!slot->disc_found && !slot->disc.empty()) ink = kAmber;
            }
            fonts_.ui.draw(c, it.value, vpx, vx, vb + (1 - roll) * 9 * u_, ink, a * roll);
            room -= vw + (slot ? 34 : 18) * u_;
        }
        // The name, larger on the picked row with a line about it beneath.
        const float px = (21.f + 6.f * focus) * u_, tr = 0.5f * u_;
        std::string detail = it.detail;
        if (setting) {
            const Option& o = m.options()[size_t(it.arg)];
            detail = noted ? "Default: " + o.choices[size_t(o.def)].first : "Default setting";
        }
        const std::string title = ellipsize(fonts_.title, upper(it.title), px, room);
        const float up = 10 * u_ * focus, base = cy + fonts_.title.ascent(px) * 0.38f - up;
        const Color low_ink = slot && slot->disc.empty() ? kWarm : rgb(238, 230, 230);
        if (current) {
            cascade_text(c, fonts_.title, title, px, tx, base, tr, clamp01(1.f - moved / 0.4f) * 0.8f, a, kInk, rgb(214, 204, 204), moved);
        } else {
            fonts_.title.draw(c, title, px, tx + 0.8f * u_, base + 1.4f * u_, rgb(0, 0, 0), 0.5f * a, tr);
            fonts_.title.draw(c, title, px, tx, base, low_ink, a, tr);
        }
        if (focus > 0.02f && !detail.empty()) {
            const float settle = current && !still_ ? ease(clamp01((moved - 0.05f) / 0.28f)) : 1.f, dpx = 14 * u_;
            fonts_.body.draw(c, ellipsize(fonts_.body, detail, dpx, right - 16 * u_ - tx), dpx, tx, cy + 21 * u_ + (1 - settle) * 5 * u_, kWarm,
                             a * focus * focus * settle);
        }
        if (current && !still_ && moved < 1.f) draw_sparks(c, tx - 8 * u_, cy, moved, moves_ * 131u + 3u, 10, 0.f, kPi * 0.9f, 320.f);
    }
    c.reset_clip();
    if (content > view + 1) {
        const float len = view * view / content;
        fill_round_rect(c, {30 * u_, top + scroll / content * view, 3 * u_, len}, 1.5f * u_, kInk, 0.28f * alpha);
    }
}

}  // namespace nativetm::launcher
