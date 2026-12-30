// The stage: the card beside the list. It is always in the same place and
// always full height; what is on it follows the picked row, and anything a
// row opens (a setting's choices, a controls page, the lobby) opens on it.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "scene.h"
#include "scene_parts.h"

namespace nativetm::launcher {

namespace {

const Color kGood = rgb(134, 214, 138);
const Color kBad = rgb(255, 128, 128);

struct TierLook {
    Color colour;
    int step;  // 0 unplaced to 6 champion
};
TierLook tier_look(const std::string& tier) {
    static const Color colours[] = {rgb(196, 122, 70), rgb(190, 198, 208), rgb(240, 192, 70), rgb(110, 214, 200), rgb(120, 170, 255), rgb(255, 84, 96)};
    if (const int step = tier_step(tier)) return {colours[step - 1], step};
    return {rgb(130, 120, 122), 0};
}

// The colours profiles unlock (tools/server/unlocks.txt), by name.
Color named_colour(const std::string& n) {
    struct Named { const char* name; Color c; };
    static const Named all[] = {
        {"White", rgb(240, 236, 236)},  {"Red", rgb(226, 40, 46)},      {"Orange", rgb(250, 130, 40)}, {"Yellow", rgb(250, 214, 60)},
        {"Lime", rgb(180, 230, 60)},    {"Green", rgb(70, 184, 84)},    {"Teal", rgb(36, 166, 156)},   {"Cyan", rgb(70, 214, 236)},
        {"Sky", rgb(120, 190, 250)},    {"Blue", rgb(56, 110, 236)},    {"Indigo", rgb(88, 80, 210)},  {"Violet", rgb(150, 90, 240)},
        {"Purple", rgb(150, 50, 190)},  {"Magenta", rgb(226, 50, 190)}, {"Pink", rgb(255, 140, 190)},  {"Rose", rgb(240, 90, 130)},
        {"Crimson", rgb(170, 16, 40)},  {"Amber", rgb(250, 170, 40)},   {"Gold", rgb(226, 182, 60)},   {"Bronze", rgb(190, 120, 70)},
        {"Silver", rgb(192, 198, 206)}, {"Steel", rgb(120, 136, 152)},  {"Slate", rgb(96, 108, 124)},  {"Charcoal", rgb(74, 72, 78)},
        {"Ivory", rgb(244, 234, 208)},  {"Mint", rgb(150, 236, 196)},   {"Ocean", rgb(20, 100, 160)},  {"Midnight", rgb(40, 44, 110)},
        {"Trophy", rgb(255, 200, 40)},   {"Aurora", rgb(90, 240, 190)},  {"Frost", rgb(170, 222, 255)}, {"Flare", rgb(255, 72, 64)},
        {"Ember", rgb(230, 80, 40)},    {"Neon", rgb(120, 255, 90)}};
    for (const Named& c : all)
        if (n == c.name) return c.c;
    return all[0].c;
}

std::string grouped(long long n) {
    std::string s = std::to_string(n);
    for (int i = int(s.size()) - 3; i > (n < 0 ? 1 : 0); i -= 3) s.insert(size_t(i), ",");
    return s;
}

}  // namespace

// How far a part of the stage has come in: parts follow one another.
float Scene::arrive(int order) const {
    return still_ ? 1.f : ease(clamp01((float(now_ - stage_at_) - 0.03f - 0.04f * float(order)) / 0.32f));
}

float Scene::stage_title(Canvas& c, Rect r, const std::string& title, float px, float alpha, float room) {
    const float in = arrive(0);
    px = std::min(px, px * room / std::max(1.f, fonts_.title.width(upper(title), px, 0.6f * u_)));
    const float base = r.y + 26 * u_ + fonts_.title.ascent(px);
    display_text(c, fonts_.title, ellipsize(fonts_.title, upper(title), px, room), px, r.x + 26 * u_ - (1.f - in) * 14 * u_, base, 0.6f * u_, 0.f,
                 alpha * in, kInk, rgb(214, 204, 204));
    return base;
}

float Scene::stage_words(Canvas& c, const std::string& text, float x, float y, float room, int order, float alpha, int most) {
    const float px = 15.5f * u_, in = arrive(order);
    std::vector<std::string> lines = wrap(fonts_.body, text, px, room);
    if (int(lines.size()) > most) {
        for (size_t i = size_t(most); i < lines.size(); ++i) lines[size_t(most - 1)] += " " + lines[i];
        lines.resize(size_t(most));
        lines.back() = ellipsize(fonts_.body, lines.back(), px, room);
    }
    for (const std::string& l : lines) {
        fonts_.body.draw(c, l, px, x, y + (1.f - in) * 8 * u_, kWarm, alpha * in);
        y += 22 * u_;
    }
    return y;
}

// A small tile: what it is, and its value under it.
void Scene::stage_tile(Canvas& c, Rect r, const std::string& label, const std::string& value, int order, float alpha, Color edge) {
    const float in = arrive(order), a = alpha * in;
    r.y += (1.f - in) * 12 * u_;
    fill_round_rect(c, r, 9 * u_, rgb(255, 240, 240), 0.05f * a);
    fill_round_rect(c, {r.x, r.y + 10 * u_, 3 * u_, r.h - 20 * u_}, 1.5f * u_, edge, 0.95f * a);
    fonts_.body.draw(c, label, 12.5f * u_, r.x + 14 * u_, r.y + 21 * u_, kMuted, a);
    float px = 17 * u_;
    const float w = fonts_.ui.width(value, px), room = r.w - 24 * u_;
    if (w > room) px = std::max(12.5f * u_, px * room / w);
    fonts_.ui.draw(c, ellipsize(fonts_.ui, value, px, room), px, r.x + 14 * u_, r.y + r.h - 14 * u_, kInk, a);
}

// Two columns: what, and how it stands.
float Scene::stage_lines(Canvas& c, const std::vector<InfoLine>& lines, float x, float y, float room, float end, int order, float alpha) {
    float label = 0;
    for (const InfoLine& l : lines) label = std::max(label, fonts_.body.width(l.label, 14 * u_));
    if (label > 0) label = std::min(label + 26 * u_, room * 0.5f);
    for (const InfoLine& l : lines) {
        const float in = arrive(order++), a = alpha * in, vx = x + (l.label.empty() ? 0.f : label);
        const std::vector<std::string> text = wrap(fonts_.ui, l.value, 15 * u_, x + room - vx);
        const float h = 16 * u_ + 21 * u_ * float(std::max<size_t>(1, text.size()));
        if (y + h > end) break;
        fonts_.body.draw(c, l.label, 14 * u_, x, y + 23 * u_, kMuted, a);
        float ty = y + 23 * u_;
        for (const std::string& t : text) {
            fonts_.ui.draw(c, t, 15 * u_, vx + (1.f - in) * 10 * u_, ty, kInk, a);
            ty += 21 * u_;
        }
        y += h;
        line(c, x, y, x + room * in, y, std::max(1.f, 0.8f * u_), rgb(236, 220, 222), 0.09f * a);
    }
    return y;
}

void Scene::draw_stage(Canvas& c, const Model& m, const SceneState& s, float shown) {
    const Rect card = stage_place(float(c.width()), float(c.height()), u_, m.category() == Model::kMods);
    const Model::Panel panel = m.panel() != Model::Panel::none ? m.panel() : last_panel_;
    // A menu or the text keys open over it, so it steps back.
    const bool under = panel == Model::Panel::menu;
    const float alpha = shown * (under ? 1.f - 0.62f * clamp01(m.panel_open()) : 1.f);
    if (alpha <= 0.01f) return;
    glass_panel(c, card, 16 * u_, u_, shown * 0.88f, accent_);
    const Model::Panel open = m.panel();
    if (open == Model::Panel::options || open == Model::Panel::info || open == Model::Panel::text || open == Model::Panel::tune)
        add_hit({card, -1, -1, -1, true});
    c.set_clip(card);
    if (open == Model::Panel::text) {
        stage_text(c, m, s, card, alpha);
    } else if (open == Model::Panel::info && m.panel_info() == InfoKind::recovery) {
        stage_recovery(c, m, card, alpha);
    } else if (open == Model::Panel::info && m.panel_info() == InfoKind::lobby) {
        stage_lobby(c, m, s, card, alpha);
    } else if (open == Model::Panel::info && m.panel_info() == InfoKind::talk) {
        stage_talk(c, m, s, card, alpha);
    } else if ((open == Model::Panel::info && m.panel_info() == InfoKind::person) || (open == Model::Panel::menu && !m.shown_person().empty())) {
        stage_profile(c, m, s, card, alpha);
    } else if (s.vehicle && m.category() == Model::kMods) {
        stage_vehicle(c, m, s, card, alpha);
    } else {
        const std::vector<Item> list = m.items(m.category());
        const int at = m.item(m.category());
        const Item it = at >= 0 && at < int(list.size()) ? list[size_t(at)] : Item{};
        const Model::Detail d = m.detail();
        if (it.action == Action::play) stage_game(c, m, s, it.arg, d, card, alpha);
        else if (it.action == Action::option) stage_setting(c, m, s, m.options()[size_t(it.arg)], card, alpha);
        else if (it.action == Action::info) stage_info(c, m, s, InfoKind(it.arg), card, alpha);
        else if (it.action == Action::online_profile || it.action == Action::choose_look || it.action == Action::choose_name || it.action == Action::choose_picture ||
                 it.action == Action::person)
            stage_profile(c, m, s, card, alpha);
        else if (it.action == Action::online_leaderboard) stage_board(c, m, s, card, alpha);
        else stage_plain(c, m, s, it, d, card, alpha);
    }
    c.reset_clip();
}

// Most rows: what it is in a few words, a picture of it, and the facts.
void Scene::stage_plain(Canvas& c, const Model& m, const SceneState& s, const Item& it, const Model::Detail& d, Rect card, float alpha) {
    if (it.action == Action::online_ranked || (it.action == Action::none && it.icon == Icon::target)) return stage_ranked(c, m, card, alpha);
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, in = arrive(0);
    // Its icon, large and quiet, in the corner.
    const float R = 56 * u_, ix = card.x + card.w - 30 * u_ - R, iy = card.y + 30 * u_ + R;
    glow(c, ix, iy, R * 1.5f, accent_, 0.28f * alpha * in);
    fill_circle(c, ix, iy, R, rgb(255, 240, 240), 0.05f * alpha * in);
    stroke_circle(c, ix, iy, R * (1.12f - 0.12f * in), std::max(1.f, 1.2f * u_), accent_, 0.8f * alpha * in);
    const float turn = it.action == Action::surprise && !still_ ? std::sin(float(std::fmod(s.time, 6283.0)) * 2.2f) * 4 * u_ : 0.f;
    draw_icon(c, it.icon, ix, iy + turn, R * 0.95f, kInk, alpha * in);
    const float words = room - 2 * R - 18 * u_;
    float y = stage_title(c, card, d.title, 36 * u_, alpha, words) + 32 * u_;
    y = stage_words(c, d.about, x, y, words, 1, alpha, 6);
    y = std::max(y, iy + R) + 10 * u_;
    if (it.action == Action::open_folder && Folder(it.arg) == Folder::memcards) {
        // The two memory cards, as they are plugged in.
        for (const GameSlot& g : m.games()) {
            if (it.title != g.title) continue;
            const GameLook& look = look_of(game_index(g.id));
            const float cw = 116 * u_, ch = 138 * u_;
            for (int k = 0; k < 2; ++k) {
                const float kin = arrive(2 + k), a = alpha * kin;
                const bool used = k < g.cards;
                const Rect r{x + float(k) * (cw + 20 * u_), y + (1 - kin) * 22 * u_, cw, ch};
                if (used) glow(c, r.x + cw * 0.5f, r.y + ch * 0.5f, cw * 0.9f, look.colour, 0.35f * a);
                fill_round_rect(c, r, 10 * u_, used ? scale(look.colour, 0.85f) : rgb(52, 46, 48), (used ? 0.95f : 0.5f) * a);
                fill_round_rect(c, {r.x + 12 * u_, r.y + 34 * u_, cw - 24 * u_, ch - 62 * u_}, 5 * u_, used ? rgb(244, 236, 234) : rgb(90, 82, 84), (used ? 0.92f : 0.4f) * a);
                stroke_round_rect(c, r, 10 * u_, std::max(1.f, 1.4f * u_), kInk, (used ? 0.55f : 0.3f) * a);
                for (int n = 0; n < 5; ++n)
                    fill_round_rect(c, {r.x + (18.f + 17.f * float(n)) * u_, r.y + 10 * u_, 10 * u_, 12 * u_}, 2 * u_, rgb(20, 14, 16), 0.5f * a);
                const std::string mark = used ? g.badge : "", label = used ? "Card " + std::to_string(k + 1) : "Empty";
                fonts_.title.draw(c, mark, 40 * u_, r.x + (cw - fonts_.title.width(mark, 40 * u_)) * 0.5f, r.y + 86 * u_, scale(look.colour, 0.8f), a);
                fonts_.ui.draw(c, label, 12.5f * u_, r.x + (cw - fonts_.ui.width(label, 12.5f * u_)) * 0.5f, r.y + ch - 10 * u_, kInk, (used ? 0.95f : 0.6f) * a);
            }
            y += ch + 16 * u_;
        }
    }
    y = stage_lines(c, d.lines, x, y, room, card.y + card.h - 14 * u_, 3, alpha);
    const Rect left{x, y + 12 * u_, room, card.y + card.h - 18 * u_ - y - 12 * u_};
    if (it.action == Action::edit_stats) stage_wall(c, m, s, left, false, 5, alpha);
    if (it.action == Action::show_mods) stage_slots(c, m, s, left, 5, alpha);
}

void Scene::stage_slots(Canvas& c, const Model& m, const SceneState& s, Rect area, int order, float alpha) {
    if (area.h < 90 * u_ || m.garage().game != m.garage_game()) return;
    static const char* const who[] = {"Player 1", "Player 2", "The computer"};
    const std::vector<GarageRow>& rows = m.garage().rows;
    const float gap = 10 * u_, w = (area.w - 2 * gap) / 3.f, h = std::min(area.h, 210 * u_);
    for (int d = 0; d < 3; ++d) {
        const float k = arrive(order + d), a = alpha * k;
        const Rect t{area.x + float(d) * (w + gap), area.y + (1 - k) * 14 * u_, w, h};
        std::vector<int> cars;
        for (int i = 0; i < int(rows.size()); ++i)
            if (!rows[size_t(i)].from.empty() && rows[size_t(i)].driver == d + 1 && !(d == 2 && m.garage().any)) cars.push_back(i);
        fill_round_rect(c, t, 10 * u_, cars.empty() ? rgb(255, 240, 240) : accent_, (cars.empty() ? 0.04f : 0.16f) * a);
        stroke_round_rect(c, t, 10 * u_, std::max(1.f, 1.2f * u_), cars.empty() ? kMuted : accent_, (cars.empty() ? 0.4f : 0.8f) * a);
        fonts_.ui.draw(c, who[d], 14 * u_, t.x + 14 * u_, t.y + 24 * u_, kWarm, a);
        if (cars.empty()) {
            const float px = 15 * u_, mid = t.y + h * 0.5f;
            const std::string none = "No vehicle selected", hint = d == 2 ? m.garage().any ? "It picks from every game" : "It drives the game's own" : "You get the car you pick";
            fonts_.ui.draw(c, none, px, t.x + (w - fonts_.ui.width(none, px)) * 0.5f, mid + 4 * u_, kInk, a);
            const std::string small = ellipsize(fonts_.body, hint, 12.5f * u_, w - 16 * u_);
            fonts_.body.draw(c, small, 12.5f * u_, t.x + (w - fonts_.body.width(small, 12.5f * u_)) * 0.5f, mid + 24 * u_, kWarm, 0.85f * a);
            continue;
        }
        // One fills the slot; the computer's several share it, and take turns if they don't all fit.
        const int n = int(cars.size()), shown = std::min(n, 4), cols = shown > 1 ? 2 : 1, lines = (shown + cols - 1) / cols;
        const float top = t.y + 32 * u_, room = h - 66 * u_, cell = std::min((w - 16 * u_) / float(cols), room / float(lines));
        for (int i = 0; i < shown; ++i) {
            const int row = cars[size_t(i)];
            const std::vector<uint32_t>* photo = s.thumbs && size_t(row) < s.thumbs->size() ? &(*s.thumbs)[size_t(row)] : nullptr;
            const Rect p{t.x + w * 0.5f + (float(i % cols) - float(cols) * 0.5f) * cell, top + (room - cell * float(lines)) * 0.5f + float(i / cols) * cell, cell, cell};
            Hit hit{p, Model::kMods, m.mod_rows() + row, -1, false};
            hit.tile = true;
            add_hit(hit);
            if (photo && !photo->empty()) draw_picture(c, photo, s.thumb_size, s.thumb_size, p, a);
        }
        const std::string name = n == 1 ? rows[size_t(cars[0])].name : std::to_string(n) + " vehicles";
        const std::string line = ellipsize(fonts_.ui, name, 14.5f * u_, w - 20 * u_);
        fonts_.ui.draw(c, line, 14.5f * u_, t.x + (w - fonts_.ui.width(line, 14.5f * u_)) * 0.5f, t.y + h - 14 * u_, kInk, a);
    }
}

// A rank and how far it is to the next one.
void Scene::stage_rank(Canvas& c, const OnlineProfile::Rating& r, Rect box, float alpha) {
    fill_round_rect(c, box, 10 * u_, rgb(255, 240, 240), 0.05f * alpha);
    const bool placed = r.matches >= 10;
    const Rank rank = rank_of(r.rating);
    const float x = box.x + 88 * u_, room = box.w - 104 * u_, by = box.y + 62 * u_;
    draw_tier(c, placed ? rank.tier : "Unplaced", box.x + 44 * u_, box.y + box.h * 0.5f, 30 * u_, alpha);
    const std::string name = placed ? upper(rank.name) : "UNPLACED", rating = r.matches ? std::to_string(r.rating) : std::string();
    const float rw = fonts_.ui.width(rating, 17 * u_);
    fonts_.title.draw(c, ellipsize(fonts_.title, name, 28 * u_, room - rw - 10 * u_), 28 * u_, x, box.y + 40 * u_, kInk, alpha, 0.4f * u_);
    fonts_.ui.draw(c, rating, 17 * u_, x + room - rw, box.y + 38 * u_, kWarm, alpha);
    rank_bar(c, r.rating, r.matches, {x, by - 4 * u_, room, 8 * u_}, alpha);
    std::string next;
    if (!placed) next = r.matches ? std::to_string(10 - r.matches) + (r.matches == 9 ? " match" : " matches") + " until you get your rank" : "Ten matches give you a rank";
    else next = rank.next.empty() ? "The top. Defend it" : std::to_string(rank.next_at - r.rating) + " points to " + rank.next;
    fonts_.body.draw(c, ellipsize(fonts_.body, next, 13 * u_, room), 13 * u_, x, box.y + 87 * u_, kWarm, alpha);
}

// How far through its division a rating is; before placement, a mark for each match.
void Scene::rank_bar(Canvas& c, int rating, int matches, Rect r, float alpha) {
    if (matches < 10) {
        const float gap = 3 * u_, w = (r.w - 9 * gap) / 10.f;
        for (int i = 0; i < 10; ++i) fill_round_rect(c, {r.x + float(i) * (w + gap), r.y, w, r.h}, r.h * 0.5f, i < matches ? accent_ : kInk, (i < matches ? 1.f : 0.13f) * alpha);
        return;
    }
    const Rank rank = rank_of(rating);
    fill_round_rect(c, r, r.h * 0.5f, kInk, 0.13f * alpha);
    fill_round_rect(c, {r.x, r.y, std::max(r.h, r.w * std::clamp(rank.share, 0.f, 1.f)), r.h}, r.h * 0.5f, tier_look(rank.tier).colour, alpha);
}

void Scene::stage_ranked(Canvas& c, const Model& m, Rect card, float alpha) {
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, end = card.y + card.h - 22 * u_;
    float y = stage_title(c, card, "Find a ranked match", 38 * u_, alpha, room) + 28 * u_;
    y = stage_words(c, "One on one, in a bracket of 4 to 8 players. The game and the level are drawn for you; all you pick is your car.", x, y, room, 1, alpha, 2);
    // Where this player stands, and what is worth playing for today.
    if (const OnlineProfile* const p = m.profile()) {
        const OnlineProfile::Rating none, *const r = p->ranked() ? p->ranked() : &none;
        const bool goals = p->today >= 0;
        const float gap = 12 * u_, h = 104 * u_, w = goals ? (room - gap) * 0.56f : room;
        stage_rank(c, *r, {x, y, w, h}, alpha * arrive(2));
        if (goals) {
            const float gx = x + w + gap, gw = room - w - gap, a = alpha * arrive(3);
            fill_round_rect(c, {gx, y, gw, h}, 10 * u_, rgb(255, 240, 240), 0.05f * a);
            fonts_.ui.draw(c, "TODAY", 12 * u_, gx + 14 * u_, y + 21 * u_, kMuted, a, 1.4f * u_);
            const auto goal = [&](int row, const std::string& what, const std::string& worth, bool done) {
                const float ly = y + (44 + 22 * float(row)) * u_, cx = gx + 20 * u_, cy = ly - 5 * u_, px = 13 * u_;
                if (done) {
                    fill_circle(c, cx, cy, 6.5f * u_, kGood, a);
                    line(c, cx - 3 * u_, cy, cx - 0.8f * u_, cy + 2.6f * u_, 1.6f * u_, rgb(20, 30, 20), a);
                    line(c, cx - 0.8f * u_, cy + 2.6f * u_, cx + 3.2f * u_, cy - 2.6f * u_, 1.6f * u_, rgb(20, 30, 20), a);
                } else {
                    stroke_round_rect(c, {cx - 6 * u_, cy - 6 * u_, 12 * u_, 12 * u_}, 6 * u_, std::max(1.f, 1.3f * u_), kMuted, 0.9f * a);
                }
                const float ww = fonts_.ui.width(worth, px);
                fonts_.ui.draw(c, worth, px, gx + gw - 14 * u_ - ww, ly, done ? kGood : rgb(250, 208, 100), a);
                fonts_.body.draw(c, ellipsize(fonts_.body, what, px, gw - 60 * u_ - ww), px, gx + 34 * u_, ly, kInk, (done ? 0.7f : 1.f) * a);
            };
            goal(0, "First win", "+150 XP", p->first_win);
            goal(1, p->today >= 3 ? "Three matches" : "Three matches (" + std::to_string(p->today) + "/3)", "+100 XP", p->today >= 3);
            // What the next tier gives.
            for (const OnlineState::Unlock& u : m.online().unlocks)
                if (u.tier > p->best_tier && u.kind == 2) {
                    const std::string t = std::string(tier_at(u.tier)) + " title: " + u.name;
                    fonts_.body.draw(c, ellipsize(fonts_.body, t, 12.5f * u_, gw - 26 * u_), 12.5f * u_, gx + 14 * u_, y + 91 * u_, tier_look(tier_at(u.tier)).colour, a);
                    break;
                }
        }
        y += h + 26 * u_;
    } else {
        y += 14 * u_;
    }
    // The games, by name.
    fonts_.ui.draw(c, "GAMES YOU CAN DRAW", 12 * u_, x, y, kMuted, alpha * arrive(4), 1.4f * u_);
    y += 10 * u_;
    const float button = 50 * u_, rh = std::min(40 * u_, (end - button - 16 * u_ - y) / float(std::max<size_t>(1, m.games().size())));
    for (size_t g = 0; g < m.games().size(); ++g) {
        const float k = arrive(5 + int(g)), a = alpha * k, dx = (1 - k) * 18 * u_;
        const bool open = g < m.online().ranked_open.size() && m.online().ranked_open[g], mine = open && m.games()[g].disc_found;
        const GameLook& look = look_of(int(g));
        const Rect row{x + dx, y + float(g) * rh, room, rh - 4 * u_};
        fill_round_rect(c, row, 7 * u_, mine ? look.colour : rgb(255, 240, 240), (mine ? 0.3f : 0.04f) * a);
        fill_round_rect(c, {row.x, row.y, 4 * u_, row.h}, 2 * u_, mine ? look.bright : kMuted, (mine ? 1.f : 0.5f) * a);
        const float px = std::min(20 * u_, rh * 0.56f), cy = row.y + row.h * 0.5f;
        fonts_.title.draw(c, upper(m.games()[g].title), px, row.x + 18 * u_, cy + fonts_.title.ascent(px) * 0.4f, kInk, (mine ? 1.f : 0.5f) * a, 0.4f * u_);
        const std::string how = mine ? "Ready" : open ? "Needs its disc" : "Closed for now";
        const float hp = 13.5f * u_;
        fonts_.ui.draw(c, how, hp, row.x + row.w - fonts_.ui.width(how, hp) - 14 * u_, cy + fonts_.ui.ascent(hp) * 0.38f, mine ? kInk : kWarm, (mine ? 0.95f : 0.7f) * a);
    }
    // The way in.
    const float in = arrive(9);
    const Rect go{x, end - button, room, button};
    bool any = false;
    for (size_t g = 0; g < m.games().size(); ++g) any = any || (g < m.online().ranked_open.size() && m.online().ranked_open[g] && m.games()[g].disc_found);
    if (any) add_hit({go, Model::kOnline, m.item(Model::kOnline), -1, false});
    if (any) glow(c, go.x + go.w * 0.5f, go.y + go.h * 0.5f, go.w * 0.4f, accent_, 0.18f * alpha * in);
    fill_round_rect(c, go, 10 * u_, any ? accent_ : rgb(255, 240, 240), (any ? 0.85f : 0.07f) * alpha * in);
    const std::string word = any ? "Find a match" : "Add a game's disc under Games first";
    fonts_.ui.draw(c, word, 18 * u_, go.x + (go.w - fonts_.ui.width(word, 18 * u_)) * 0.5f, go.y + go.h * 0.5f + fonts_.ui.ascent(18 * u_) * 0.38f, kInk, alpha * in);
}

void Scene::stage_earned(Canvas& c, const Model& m, const SceneState& s, Rect r, float alpha) {
    const Lobby::Earned& e = m.lobby().earned;
    const float t = still_ ? 9.f : float(s.time - earned_at_), in = ease(clamp01(t / 0.35f)), count = ease(clamp01((t - 0.25f) / 1.3f));
    alpha *= in;
    r.y += (1 - in) * 14 * u_;
    fill_round_rect(c, r, 10 * u_, rgb(255, 240, 240), 0.055f * alpha);
    const float half = r.w * 0.6f, x = r.x + 16 * u_, rx = r.x + half + 18 * u_;
    // XP: the sum, what it was for, and the level filling.
    const std::string sum = "+" + std::to_string(int(std::lround(float(e.xp) * count))) + " XP";
    fonts_.title.draw(c, sum, 28 * u_, x, r.y + 32 * u_, rgb(250, 208, 100), alpha);
    std::string why;
    for (const auto& p : e.parts) {
        // Each part stays on one line.
        why += why.empty() ? "" : "  \xC2\xB7  ";
        for (const char ch : p.first + " " + std::to_string(p.second)) why += ch == ' ' ? std::string("\xC2\xA0") : std::string(1, ch);
    }
    const std::vector<std::string> lines = wrap(fonts_.body, why.empty() ? "Leaving a match earns nothing" : why, 12.5f * u_, half - 20 * u_);
    for (size_t i = 0; i < lines.size() && i < 2; ++i) fonts_.body.draw(c, lines[i], 12.5f * u_, x, r.y + (52 + 16 * float(i)) * u_, kWarm, alpha);
    const long long now = e.total - (long long)(std::lround(double(e.xp) * (1.0 - double(count))));
    int level = e.level_from;
    while (level < e.level_to && share_of_level(level, now) >= 1.f) ++level;
    const float by = r.y + r.h - 13 * u_, lw = fonts_.ui.width("Level " + std::to_string(level), 13 * u_) + 12 * u_;
    fonts_.ui.draw(c, "Level " + std::to_string(level), 13 * u_, x, by + 3 * u_, kInk, alpha);
    const float bw = half - 22 * u_ - lw;
    fill_round_rect(c, {x + lw, by - 5 * u_, bw, 7 * u_}, 3.5f * u_, kInk, 0.13f * alpha);
    fill_round_rect(c, {x + lw, by - 5 * u_, std::max(7 * u_, bw * share_of_level(level, now)), 7 * u_}, 3.5f * u_, rgb(250, 208, 100), alpha);
    if (e.friendly) {
        // No rating at stake.
        line(c, r.x + half, r.y + 14 * u_, r.x + half, r.y + r.h - 14 * u_, std::max(1.f, u_), kInk, 0.12f * alpha);
        fonts_.title.draw(c, "FRIENDLY", 24 * u_, rx, r.y + 34 * u_, kInk, alpha);
        fonts_.body.draw(c, ellipsize(fonts_.body, "Ratings stay as they were", 12.5f * u_, r.x + r.w - rx - 10 * u_), 12.5f * u_, rx, r.y + 56 * u_, kWarm, alpha);
        return;
    }
    // The rating, from what it was to what it is.
    line(c, r.x + half, r.y + 14 * u_, r.x + half, r.y + r.h - 14 * u_, std::max(1.f, u_), kInk, 0.12f * alpha);
    const int moved = e.rating_to - e.rating_from;
    const std::string rating = std::to_string(e.rating_from + int(std::lround(float(moved) * count))), by_much = (moved >= 0 ? "+" : "") + std::to_string(moved);
    fonts_.title.draw(c, rating, 28 * u_, rx, r.y + 32 * u_, kInk, alpha);
    fonts_.ui.draw(c, by_much, 15 * u_, rx + fonts_.title.width(rating, 28 * u_) + 10 * u_, r.y + 31 * u_, moved >= 0 ? kGood : kBad, alpha);
    const bool placed = e.matches >= 10;
    const int counted = e.rating_from + int(std::lround(float(moved) * count));
    const Rank was = rank_of(e.rating_from), is = rank_of(e.rating_to);
    const bool first = e.matches == 10, up = placed && (first || is.step > was.step), down = placed && !first && is.step < was.step;
    const float edge = r.x + r.w - 14 * u_, sx = edge - 22 * u_, sy = r.y + 25 * u_;
    if (placed) {
        // The new rank lands: the shield drops in and a ring runs out from it.
        const float land = still_ ? 1.f : ease(clamp01((t - 1.55f) / 0.35f)), ring = clamp01((t - 1.75f) / 0.9f);
        const std::string shown = up && land <= 0.f ? (first ? "Unplaced" : was.tier) : is.tier;
        if (up && !still_ && ring > 0.f && ring < 1.f) {
            const float rr = (20 + 60 * ease(ring)) * u_;
            stroke_round_rect(c, {sx - rr, sy - rr, rr * 2, rr * 2}, rr, 2.5f * u_, tier_look(is.tier).colour, (1 - ring) * alpha);
            fill_round_rect(c, r, 10 * u_, tier_look(is.tier).colour, 0.22f * (1 - ring) * alpha);
        }
        draw_tier(c, shown, sx, sy, 18 * u_ * (up && !still_ && land > 0.f ? 1.f + 0.7f * (1 - land) : 1.f), alpha);
    }
    const bool told = up && (still_ || t > 1.55f);
    const std::string name = !placed ? std::string("Placement") : told ? (first ? "You're " : "Promoted to ") + is.name : up ? (first ? std::string("Placement") : was.name) : is.name;
    fonts_.ui.draw(c, ellipsize(fonts_.ui, name, 13.5f * u_, edge - rx), 13.5f * u_, rx, r.y + 56 * u_, placed ? tier_look(up && !told ? was.tier : is.tier).colour : kInk, alpha);
    rank_bar(c, told || !up ? counted : std::min(counted, was.next_at - 1), first && !told ? 9 : e.matches, {rx, r.y + 62 * u_, edge - rx, 6 * u_}, alpha);
    std::string next = !placed ? std::to_string(10 - e.matches) + " more to get your rank"
                       : up && !told ? std::string()
                       : is.next.empty() ? "The top. Defend it"
                       : (down ? "Down from " + was.name + ". " : std::string()) + std::to_string(is.next_at - e.rating_to) + " to " + is.next;
    const OnlineProfile* const mine = m.profile();
    const int tier = tier_step(is.tier);
    if (told && mine && tier > mine->best_tier)
        for (const OnlineState::Unlock& u : m.online().unlocks)
            if (u.tier == tier && u.kind == 2) next = "New title: " + u.name;
    fonts_.body.draw(c, ellipsize(fonts_.body, next, 12.5f * u_, edge - rx), 12.5f * u_, rx, r.y + 84 * u_, told ? rgb(250, 208, 100) : kWarm, alpha);
    // A new level, beside the XP that gave it.
    if (e.level_to > e.level_from) {
        std::string news = "Level " + std::to_string(e.level_to) + "!";
        for (const OnlineState::Unlock& u : m.online().unlocks)
            if (u.kind != 0 && !u.tier && u.level > e.level_from && u.level <= e.level_to) news = "New " + std::string(u.kind == 1 ? "colour: " : "title: ") + u.name;
        const float nx = x + fonts_.title.width(sum, 28 * u_) + 12 * u_;
        fonts_.ui.draw(c, ellipsize(fonts_.ui, news, 13 * u_, r.x + half - nx - 8 * u_), 13 * u_, nx, r.y + 30 * u_, rgb(250, 208, 100), alpha * count);
    }
}

void Scene::stage_wall(Canvas& c, const Model& m, const SceneState& s, Rect area, bool imported, int order, float alpha) {
    const std::vector<GarageRow>& rows = m.garage().rows;
    std::vector<int> show;
    for (int i = 0; i < int(rows.size()); ++i)
        if (!imported || !rows[size_t(i)].from.empty()) show.push_back(i);
    if (show.empty() || area.h < 60 * u_ || m.garage().game != m.garage_game()) return;
    // The fewest columns, so there is room for the names, with pictures not much
    // smaller than the largest that would all fit.
    const float gap = 8 * u_;
    const auto side = [&](int k) {
        const int lines = (int(show.size()) + k - 1) / k;
        return std::min((area.w - gap * float(k - 1)) / float(k), (area.h - gap * float(lines - 1)) / float(lines) - 18 * u_);
    };
    float largest = 0;
    for (int k = 3; k <= 12; ++k) largest = std::max(largest, side(k));
    int cols = 3;
    while (cols < 12 && side(cols) < 0.7f * largest) ++cols;
    float best = side(cols);
    best = std::min(best, 104 * u_);
    const float tw = (area.w - gap * float(cols - 1)) / float(cols), th = best + 18 * u_;
    const Color own = accent_;
    if (best < 24 * u_) return;
    for (size_t n = 0; n < show.size(); ++n) {
        const GarageRow& row = rows[size_t(show[n])];
        const float k = arrive(order + int(n) / 2), a = alpha * k;
        const Rect t{area.x + float(int(n) % cols) * (tw + gap), area.y + float(int(n) / cols) * (th + gap) + (1 - k) * 12 * u_, tw, th};
        if (t.y + th > area.y + area.h + gap) break;
        Hit hit{t, Model::kMods, m.mod_rows() + show[n], -1, false};
        hit.tile = true;
        add_hit(hit);
        // Imported ones stand out from the game's own.
        if (row.from.empty()) fill_round_rect(c, t, 8 * u_, rgb(255, 240, 240), 0.05f * a);
        else fill_round_rect(c, t, 8 * u_, own, 0.20f * a);
        if (row.changed) stroke_round_rect(c, t, 8 * u_, std::max(1.f, 1.3f * u_), rgb(255, 196, 84), 0.75f * a);
        const std::vector<uint32_t>* photo = s.thumbs && size_t(show[n]) < s.thumbs->size() ? &(*s.thumbs)[size_t(show[n])] : nullptr;
        if (photo && !photo->empty()) draw_picture(c, photo, s.thumb_size, s.thumb_size, {t.x + (tw - best) * 0.5f, t.y, best, best}, a);
        const float px = std::clamp(11.5f * u_ * (tw - 6 * u_) / std::max(1.f, fonts_.ui.width(row.name, 11.5f * u_)), 9.f * u_, 11.5f * u_);
        const std::string name = ellipsize(fonts_.ui, row.name, px, tw - 5 * u_);
        fonts_.ui.draw(c, name, px, t.x + (tw - fonts_.ui.width(name, px)) * 0.5f, t.y + th - 7 * u_, kWarm, a);
    }
}

void Scene::stage_game(Canvas& c, const Model& m, const SceneState& s, int game, const Model::Detail& d, Rect card, float alpha) {
    const GameSlot& g = m.games()[size_t(game)];
    const GameLook& look = look_of(game);
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, in = arrive(0);
    // Its number, huge, behind everything.
    {
        const float px = card.h * 0.74f, w = fonts_.title.width(g.badge, px);
        const float k = std::min(1.f, card.w * 0.8f / std::max(1.f, w));
        fonts_.title.draw(c, g.badge, px * k, card.x + card.w - w * k - 40 * u_ + (1.f - in) * 40 * u_, card.y + card.h * 0.04f + fonts_.title.ascent(px) * (0.5f + 0.5f * k),
                          look.colour, 0.17f * alpha * in);
    }
    const float tiles = g.disc.empty() ? 0.f : 66 * u_;
    const float floor_y = card.y + card.h - tiles - 26 * u_ - 126 * u_;
    const bool steps = g.disc.empty();
    if (!steps) {
        const bool hero = s.hero && s.hero->game == game && s.hero->width > 0;
        const float cx = card.x + card.w * 0.5f;
        if (hero) {
            // One of the game's own vehicles, turning, straight from the disc.
            const float side = std::min(floor_y - card.y - 8 * u_, room), fh = side * 0.36f;
            draw_floor(c, {cx - side * 0.56f, card.y + 8 * u_ + side * s.hero->ground.at - fh / 2, side * 1.12f, fh}, game, s.hero->ground,
                       alpha * s.hero->shown);
            draw_picture(c, s.hero->pixels, s.hero->width, s.hero->height, {cx - side * 0.5f, card.y + 8 * u_, side, side}, alpha * s.hero->shown);
            if (!s.hero->name.empty()) {
                const float px = 13 * u_, w = fonts_.ui.width(s.hero->name, px) + 20 * u_;
                const Rect tag{card.x + card.w - 22 * u_ - w, card.y + 20 * u_, w, 26 * u_};
                fill_round_rect(c, tag, 13 * u_, rgb(12, 8, 10), 0.6f * alpha * s.hero->shown);
                stroke_round_rect(c, tag, 13 * u_, std::max(1.f, u_), look.bright, 0.5f * alpha * s.hero->shown);
                fonts_.ui.draw(c, s.hero->name, px, tag.x + 10 * u_, tag.y + 17.5f * u_, kInk, alpha * s.hero->shown);
            }
        }
        const float disc = hero ? 1.f - s.hero->shown : 1.f;
        if (disc > 0.01f) {
            const float R = std::min(floor_y - card.y - 60 * u_, 230 * u_);
            draw_badge(c, g, cx, card.y + (floor_y - card.y) * 0.52f, R * (0.92f + 0.08f * in), alpha * in * disc, 0.f, 1.f);
        }
    }
    // Name, year and a line about it.
    const float px = 42 * u_, top = steps ? card.y + 6 * u_ : floor_y - 8 * u_;
    float y = stage_title(c, {card.x, top, card.w, card.h}, g.title, px, alpha, room) + 28 * u_;
    y = stage_words(c, d.about, x, y, room, 1, alpha, 2);
    if (steps) {
        y += 14 * u_;
        for (size_t i = 0; i < d.lines.size(); ++i) {
            const float k = arrive(2 + int(i)), a = alpha * k, cy = y + 30 * u_;
            fill_circle(c, x + 18 * u_, cy, 18 * u_, i == 0 ? look.colour : rgb(70, 62, 64), 0.9f * a);
            const float nw = fonts_.title.width(d.lines[i].label, 20 * u_);
            fonts_.title.draw(c, d.lines[i].label, 20 * u_, x + 18 * u_ - nw * 0.5f, cy + 7 * u_, kInk, a);
            if (i + 1 < d.lines.size()) line(c, x + 18 * u_, cy + 22 * u_, x + 18 * u_, cy + 58 * u_, 2 * u_, kInk, 0.18f * a);
            const std::vector<std::string> text = wrap(fonts_.ui, d.lines[i].value, 15 * u_, room - 60 * u_);
            float ty = cy + 5 * u_ - float(text.size() - 1) * 10 * u_;
            for (const std::string& t : text) {
                fonts_.ui.draw(c, t, 15 * u_, x + 54 * u_ + (1 - k) * 12 * u_, ty, i == 0 ? kInk : kWarm, a);
                ty += 21 * u_;
            }
            y += 80 * u_;
        }
        return;
    }
    const float ty = card.y + card.h - tiles - 20 * u_;
    if (!g.disc_found) {
        stage_tile(c, {x, ty, room, tiles}, d.lines[0].label, d.lines[0].value, 2, alpha, kAmber);
        return;
    }
    const float gap = 10 * u_, w = (room - 2 * gap) / 3.f;
    for (size_t i = 0; i < d.lines.size() && i < 3; ++i)
        stage_tile(c, {x + float(i) * (w + gap), ty, w, tiles}, d.lines[i].label, d.lines[i].value, 2 + int(i), alpha, look.bright);
}

void Scene::stage_setting(Canvas& c, const Model& m, const SceneState& s, const Option& o, Rect card, float alpha) {
    const bool open = m.panel() == Model::Panel::options;
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, end = card.y + card.h - 14 * u_;
    float y = stage_title(c, card, o.title, 36 * u_, alpha, room) + 30 * u_;
    y = stage_words(c, o.about, x, y, room, 1, alpha, 3);
    const float n = float(o.choices.size());
    float rh = 40 * u_;
    if (has_setting_art(o.key)) {
        const float in = arrive(2);
        const float art = std::clamp(end - y - n * rh - 14 * u_, 116 * u_, 230 * u_);
        draw_setting_art(c, {x, y + (1 - in) * 12 * u_, room, art}, o, std::max(0.f, art_at_), s.time, alpha * in);
        y += art + 14 * u_;
    } else {
        y += 10 * u_;
    }
    rh = std::min(rh, (end - y) / n);
    if (open) {
        const float at = m.panel_choice_at();
        draw_selection(c, {x - 12 * u_, y + at * rh + 1.5f * u_, room + 24 * u_, rh - 3 * u_}, alpha, s.time, still_, 10.f, press_amount(true));
    }
    const float px = std::min(16 * u_, rh * 0.5f);
    for (int i = 0; i < int(o.choices.size()); ++i) {
        const float in = arrive(3 + i), a = alpha * in, ry = y + float(i) * rh, cy = ry + rh * 0.5f, base = cy + fonts_.ui.ascent(px) * 0.36f;
        const bool on = i == o.value;
        const float focus = open ? std::max(0.f, 1.f - std::fabs(float(i) - m.panel_choice_at())) : on ? 1.f : 0.f;
        Hit hit{{x - 12 * u_, ry, room + 24 * u_, rh}, -1, -1, i, open};
        add_hit(hit);
        if (!open && on) fill_round_rect(c, {x - 12 * u_, ry + 2 * u_, room + 24 * u_, rh - 4 * u_}, 8 * u_, accent_, 0.3f * a);
        const float R = std::min(7 * u_, rh * 0.22f);
        stroke_circle(c, x + 8 * u_, cy, R, std::max(1.f, 1.5f * u_), on ? kInk : kMuted, 0.9f * a);
        if (on) {
            const float since = still_ ? 1.f : ease_back(clamp01(float(s.time - value_changed_) / 0.3f));
            fill_circle(c, x + 8 * u_, cy, R * 0.55f * since, kHot, a);
        }
        fonts_.ui.draw(c, ellipsize(fonts_.ui, o.choices[size_t(i)].first, px, room - 120 * u_), px, x + 30 * u_ + (1 - in) * 10 * u_, base, kInk,
                       a * (0.78f + 0.22f * focus));
        if (i == o.def) {
            const float w = fonts_.body.width("Default", 13 * u_);
            fonts_.body.draw(c, "Default", 13 * u_, x + room - w, base, kMuted, 0.9f * a);
        }
    }
}

// A pad, with the buttons being held lit.
void Scene::draw_pad(Canvas& c, Rect r, float alpha) {
    const float k = std::min(r.w / 300.f, r.h / 150.f), ox = r.x + r.w * 0.5f, oy = r.y + r.h * 0.5f;
    const auto X = [&](float v) { return ox + v * k; };
    const auto Y = [&](float v) { return oy + v * k; };
    const Color body = rgb(66, 60, 64);
    const auto lit = [&](int bit) { return button_lit_[bit]; };
    // Shoulders, behind the body.
    for (int side = 0; side < 2; ++side) {
        const float sx = side ? 1.f : -1.f;
        for (int row = 0; row < 2; ++row) {
            const int bit = row ? (side ? 11 : 10) : (side ? 9 : 8);
            const Rect b{X(sx * 78) - 27 * k, Y(row ? -74.f : -60.f), 54 * k, 16 * k};
            fill_round_rect(c, b, 6 * k, mix(rgb(88, 80, 84), accent_, lit(bit)), alpha);
            stroke_round_rect(c, b, 6 * k, std::max(1.f, 1.1f * k), kInk, (0.35f + 0.6f * lit(bit)) * alpha);
        }
    }
    // Grips and body.
    for (float sx : {-1.f, 1.f})
        c.shade({X(sx * 92) - 52 * k, Y(-40), 104 * k, 120 * k},
                [&](float px, float py) { return sd_segment(px, py, X(sx * 86), Y(-8), X(sx * 112), Y(46)) - 32 * k; },
                [&](float, float, float& a) { a *= alpha; return body; });
    fill_round_rect(c, {X(-108), Y(-46), 216 * k, 76 * k}, 34 * k, body, alpha);
    line(c, X(-76), Y(-44.5f), X(76), Y(-44.5f), std::max(1.f, 1.2f * k), kInk, 0.35f * alpha);
    // The d-pad.
    const float dx = X(-74), dy = Y(-10);
    static const float way[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    for (int i = 0; i < 4; ++i) {
        const float w = way[i][0] != 0 ? 17.f : 13.f, h = way[i][0] != 0 ? 13.f : 17.f;
        const float px = dx + way[i][0] * 13 * k, py = dy + way[i][1] * 13 * k;
        fill_round_rect(c, {px - w * 0.5f * k, py - h * 0.5f * k, w * k, h * k}, 3 * k, mix(rgb(24, 20, 22), accent_, lit(i)), alpha);
        if (lit(i) > 0) glow(c, px, py, 16 * k, accent_, 0.8f * lit(i) * alpha);
    }
    // The face buttons: cross, circle, square, triangle.
    const float fx = X(74), fy = Y(-10);
    static const float spot[4][2] = {{0, 1}, {1, 0}, {-1, 0}, {0, -1}};
    for (int i = 0; i < 4; ++i) {
        const float px = fx + spot[i][0] * 18 * k, py = fy + spot[i][1] * 18 * k, on = lit(4 + i);
        if (on > 0) glow(c, px, py, 22 * k, accent_, 0.9f * on * alpha);
        pad_button(c, i + 1, px, py, (9.5f + on) * k, k, alpha);
    }
    // Select, Start and the sticks.
    for (int side = 0; side < 2; ++side) {
        const int bit = side ? 12 : 13, stick = side ? 15 : 14;
        fill_round_rect(c, {X(side ? 8.f : -26.f), Y(-14), 18 * k, 8 * k}, 4 * k, mix(rgb(24, 20, 22), accent_, lit(bit)), alpha);
        const float px = X(side ? 36.f : -36.f), py = Y(22);
        fill_circle(c, px, py, 17 * k, rgb(28, 24, 26), alpha);
        fill_circle(c, px, py, 11 * k, mix(rgb(84, 76, 80), accent_, lit(stick)), alpha);
        stroke_circle(c, px, py, 17 * k, std::max(1.f, 1.1f * k), kInk, 0.3f * alpha);
    }
}

void Scene::stage_info(Canvas& c, const Model& m, const SceneState& s, InfoKind kind, Rect card, float alpha) {
    const bool live = m.panel() == Model::Panel::info;
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, end = card.y + card.h - 14 * u_;
    const std::vector<InfoLine> lines = m.info(kind);
    float y = stage_title(c, card, Model::info_title(kind), 36 * u_, alpha, room) + 30 * u_;
    if (kind == InfoKind::about) {
        y = stage_words(c, "Twisted Metal, recompiled from your own discs to run natively on this PC.", x, y, room, 1, alpha, 2) + 4 * u_;
        for (size_t g = 0; g < m.games().size(); ++g) {
            const GameSlot& slot = m.games()[g];
            const float k = arrive(2 + int(g)), w = 46 * u_, gx = x + float(g) * (w + 8 * u_);
            fill_round_rect(c, {gx, y, w, 32 * u_}, 8 * u_, slot.disc_found ? look_of(int(g)).colour : rgb(60, 54, 56), 0.9f * k * alpha);
            fonts_.title.draw(c, slot.badge, 19 * u_, gx + (w - fonts_.title.width(slot.badge, 19 * u_)) * 0.5f, y + 23 * u_, kInk, (slot.disc_found ? 1.f : 0.5f) * k * alpha);
        }
        const std::string ready = std::to_string(m.ready_count()) + " of 5 ready";
        fonts_.body.draw(c, ready, 14 * u_, x + 5 * 54 * u_ + 10 * u_, y + 21 * u_, kWarm, alpha * arrive(7));
        y += 42 * u_;
        std::vector<InfoLine> rest;
        for (const InfoLine& l : lines)
            if (l.label != "Games") rest.push_back(l);
        stage_lines(c, rest, x, y, room, end, 5, alpha);
        return;
    }
    const bool pad = kind == InfoKind::gamepad;
    const bool waiting = live && m.capturing() && m.bind_row() < int(lines.size()) - 1;
    const std::string now_on = waiting ? lines[size_t(m.bind_row())].label : std::string();
    y = stage_words(c, waiting ? (pad ? "Press the new button for " + now_on + ". Wait a few seconds to keep the old one."
                                      : "Press the new key for " + now_on + ". Esc keeps the old one.")
                       : !live ? std::string(pad ? "Plug one in and it works. Press to try its buttons." : "Press to try the keys.")
                       : pad ? std::string("Try your buttons: each one lights up. To change one, pick it and press Cross.")
                             : std::string("Try your keys: each one lights up. To change one, pick it and press Enter."),
                    x, y, room, 1, alpha, 2);
    if (pad) {
        const float ph = card.h * 0.3f, in = arrive(2);
        draw_pad(c, {x, y + (1 - in) * 14 * u_, room, ph}, alpha * in);
        y += ph + 6 * u_;
    }
    // Two columns of buttons, Reset last.
    const int cols = 2, rows = (int(lines.size()) + cols - 1) / cols;
    const float gap = 26 * u_, cw = (room - gap * float(cols - 1)) / float(cols), rh = std::min(38 * u_, (end - y) / float(std::max(1, rows)));
    for (int i = 0; i < int(lines.size()); ++i) {
        const InfoLine& l = lines[size_t(i)];
        const float rx = x + float(i / rows) * (cw + gap), ry = y + float(i % rows) * rh, cy = ry + rh * 0.5f;
        const float in = arrive(3 + i % rows), a = alpha * in;
        float lit = 0;
        double done = 0;
        const std::vector<unsigned> bits = line_buttons(l.label);
        for (unsigned b : bits)
            for (int q = 0; q < 16; ++q)
                if (b == (1u << q)) {
                    lit = std::max(lit, button_lit_[q]);
                    done = first_tried_[q] < 0 || done < 0 ? -1 : std::max(done, first_tried_[q]);
                }
        if (lit > 0.01f) fill_round_rect(c, {rx - 8 * u_, ry + 2 * u_, cw + 16 * u_, rh - 4 * u_}, 8 * u_, accent_, 0.45f * lit * a);
        const bool picked = live && i == m.bind_row();
        if (picked) {
            // The chosen row, outlined; it pulses while waiting for a press.
            const float beat = waiting && !still_ ? 0.55f + 0.45f * std::sin(float(s.time) * 6.f) : 1.f;
            stroke_round_rect(c, {rx - 8 * u_, ry + 2 * u_, cw + 16 * u_, rh - 4 * u_}, 8 * u_, 1.5f * u_, accent_, beat * a);
        }
        float lx = rx;
        if (const int k = pad_kind(l.label)) {
            pad_button(c, k, lx + 9 * u_, cy, 9 * u_, u_, a);
            lx += 26 * u_;
        }
        const float px = 14 * u_, base = cy + fonts_.ui.ascent(px) * 0.36f, label_w = (pad ? 96.f : 92.f) * u_;
        fonts_.body.draw(c, l.label, px, lx, base, kWarm, a);
        if (picked && waiting) {
            fonts_.ui.draw(c, pad ? "Press a button" : "Press a key", px, rx + label_w, base, accent_, a);
        } else if (pad || l.label == "Reset") {
            fonts_.ui.draw(c, ellipsize(fonts_.ui, l.value, px, cw - label_w - 16 * u_), px, rx + label_w, base, kInk, a);
        } else {
            // Keys drawn as keys.
            float kx = rx + label_w;
            const float ch = std::min(26 * u_, rh - 6 * u_), kpx = 13 * u_;
            size_t from = 0;
            for (size_t n = 0;; ++n) {
                const size_t to = l.value.find("  /  ", from);
                const std::string name = l.value.substr(from, to == std::string::npos ? to : to - from);
                const float held = n < bits.size() && name != "Arrow keys" ? [&] {
                    for (int q = 0; q < 16; ++q)
                        if (bits[n] == (1u << q)) return button_lit_[q];
                    return 0.f;
                }() : lit;
                const float kw = std::max(ch, fonts_.ui.width(name, kpx) + 16 * u_);
                const Rect cap{kx, cy - ch * 0.5f + held * 2 * u_, kw, ch};
                key_cap(c, cap, u_, a);
                if (held > 0) fill_round_rect(c, cap, 6 * u_, accent_, 0.6f * held * a, Blend::screen);
                fonts_.ui.draw(c, name, kpx, kx + (kw - fonts_.ui.width(name, kpx)) * 0.5f, cap.y + ch * 0.5f + fonts_.ui.ascent(kpx) * 0.37f, kInk, a);
                kx += kw + 8 * u_;
                if (to == std::string::npos) break;
                from = to + 5;
            }
        }
        if (!bits.empty() && done >= 0 && live) {
            // Tried: a tick, drawn as if by pen.
            const float since = still_ ? 1.f : float(s.time - done) - 0.1f, k1 = ease(clamp01(since / 0.09f)), k2 = ease(clamp01((since - 0.09f) / 0.16f));
            const float mx = rx + cw - 12 * u_;
            if (k1 > 0) line(c, mx - 6 * u_, cy, mx - 6 * u_ + 4 * u_ * k1, cy + 4 * u_ * k1, 2 * u_, kGood, a);
            if (k2 > 0) line(c, mx - 2 * u_, cy + 4 * u_, mx - 2 * u_ + 8 * u_ * k2, cy + 4 * u_ - 9 * u_ * k2, 2 * u_, kGood, a);
        }
        if (i % rows + 1 < rows) line(c, rx, ry + rh, rx + cw, ry + rh, std::max(1.f, 0.8f * u_), rgb(236, 220, 222), 0.08f * a);
    }
}

// The tier's shield, with a bar for each step above Unplaced.
void Scene::draw_tier(Canvas& c, const std::string& tier, float cx, float cy, float r, float alpha) {
    const TierLook t = tier_look(tier);
    const float shape[10] = {cx - r * 0.8f, cy - r * 0.8f, cx + r * 0.8f, cy - r * 0.8f, cx + r * 0.8f, cy + r * 0.25f, cx, cy + r, cx - r * 0.8f, cy + r * 0.25f};
    glow(c, cx, cy, r * 1.6f, t.colour, 0.35f * alpha);
    fill_convex(c, shape, 5, scale(t.colour, 0.42f), alpha);
    for (int i = 0; i < 5; ++i) {
        const int j = (i + 1) % 5;
        line(c, shape[i * 2], shape[i * 2 + 1], shape[j * 2], shape[j * 2 + 1], std::max(1.f, r * 0.09f), t.colour, alpha);
    }
    for (int i = 0; i < 3; ++i) {
        // Chevrons: one step each, brighter for the upper three tiers.
        const float y = cy + r * (0.36f - 0.36f * float(i)), on = t.step > i ? (t.step > 3 + i ? 1.f : 0.75f) : 0.14f;
        const Color col = t.step > 3 + i ? kInk : t.colour;
        line(c, cx - r * 0.42f, y, cx, y - r * 0.26f, r * 0.13f, col, on * alpha);
        line(c, cx, y - r * 0.26f, cx + r * 0.42f, y, r * 0.13f, col, on * alpha);
    }
}

void Scene::stage_profile(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha) {
    const float x = card.x + 26 * u_, room = card.w - 52 * u_;
    if (const std::string name = m.shown_person(); !name.empty()) {
        const auto page = m.people().pages.find(name);
        if (page != m.people().pages.end() && page->second.known) {
            const Person* const now = m.people().find(name);
            stage_person(c, m, s, page->second.profile, now ? now : &page->second.who, card, alpha);
            return;
        }
        const float y = stage_title(c, card, name, 36 * u_, alpha, room) + 32 * u_;
        stage_wait(c, s, s.person_note.empty() ? "Getting their profile" : s.person_note, s.person_note.empty(), x, y, room, alpha);
        return;
    }
    const OnlineProfile* const p = m.profile();
    if (!p) {
        const float y = stage_title(c, card, "Profile", 36 * u_, alpha, room) + 32 * u_;
        stage_wait(c, s, s.profile_note.empty() ? "Getting your profile" : s.profile_note + ". Press to try again.", s.profile_note.empty(), x, y, room, alpha);
        return;
    }
    stage_person(c, m, s, *p, nullptr, card, alpha);
}

int Scene::portrait_size(int w, int h) {
    const float u = std::max(0.45f, std::min(float(w) / 1280.f, float(h) / 720.f));
    return std::max(32, int(std::lround(100 * u)));
}

const Face* Scene::face_of(const SceneState& s, const Person* p) const {
    if (!s.faces || !p || p->picture.empty()) return nullptr;
    const auto at = s.faces->find(p->picture);
    return at == s.faces->end() || at->second.pixels.empty() ? nullptr : &at->second;
}

void Scene::draw_face(Canvas& c, const Face* face, const std::string& name, const std::string& colour, float cx, float cy, float r, float alpha) {
    const Color own = named_colour(colour);
    if (!face || face->side <= 0 || face->pixels.size() < size_t(face->side) * size_t(face->side)) {
        fill_circle(c, cx, cy, r, scale(own, 0.35f), alpha);
        stroke_circle(c, cx, cy, r, std::max(1.f, r * 0.08f), own, alpha);
        const std::string letter = upper(name.substr(0, 1));
        const float px = r * 1.15f;
        fonts_.title.draw(c, letter, px, cx - fonts_.title.width(letter, px) * 0.5f, cy + px * 0.37f, kInk, alpha);
        return;
    }
    const int side = face->side;
    const float k = float(side) / (2 * r);
    const auto at = [&](int x, int y) { return face->pixels[size_t(std::clamp(y, 0, side - 1)) * size_t(side) + size_t(std::clamp(x, 0, side - 1))]; };
    fill_circle(c, cx, cy, r, scale(own, 0.25f), alpha);  // behind the clear parts of it
    for (int y = std::max(c.clip_y0(), int(cy - r)); y < std::min(c.clip_y1(), int(cy + r) + 1); ++y)
        for (int x = std::max(c.clip_x0(), int(cx - r)); x < std::min(c.clip_x1(), int(cx + r) + 1); ++x) {
            const float dx = float(x) + 0.5f - cx, dy = float(y) + 0.5f - cy, edge = clamp01(r - std::hypot(dx, dy) + 0.5f);
            if (edge <= 0) continue;
            const float fx = (dx + r) * k - 0.5f, fy = (dy + r) * k - 0.5f;
            const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
            const float tx = fx - float(ix), ty = fy - float(iy);
            float red = 0, green = 0, blue = 0, a = 0;
            for (int q = 0; q < 4; ++q) {
                const uint32_t p = at(ix + (q & 1), iy + (q >> 1));
                const float f = (q & 1 ? tx : 1 - tx) * (q >> 1 ? ty : 1 - ty) * float(p >> 24) / 255.f;
                red += f * float(p & 255);
                green += f * float(p >> 8 & 255);
                blue += f * float(p >> 16 & 255);
                a += f;
            }
            if (a > 0.004f) c.put(x, y, {red / a / 255.f, green / a / 255.f, blue / a / 255.f}, a * alpha * edge);
        }
    stroke_circle(c, cx, cy, r, std::max(1.f, r * 0.06f), own, alpha);
}

// A player: their picture, name and title, how far they have got, and how they
// have been doing. who: for someone else.
void Scene::stage_person(Canvas& c, const Model& m, const SceneState& s, const OnlineProfile& profile, const Person* who, Rect card, float alpha) {
    const OnlineProfile* const p = &profile;
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, end = card.y + card.h - 14 * u_;
    const Color own = named_colour(p->colour);
    const float R = 50 * u_, cx = x + R, cy = card.y + 22 * u_ + R, in = arrive(0);
    glow(c, cx, cy, R * 1.6f, own, 0.35f * alpha * in);
    const Person* const face = who ? who : &m.people().me;
    draw_face(c, s.portrait ? s.portrait : face_of(s, face), p->name, p->colour, cx, cy, R * (0.6f + 0.4f * in), alpha * in);
    if (!who && s.sending >= 0) {
        // The new picture on its way up.
        fill_circle(c, cx, cy, R, rgb(0, 0, 0), 0.55f * alpha);
        stroke_arc(c, cx, cy, R * 0.8f, 5 * u_, -1.5707963f, -1.5707963f + 6.2831853f * float(s.sending) / 100.f, kHot, alpha);
        const std::string t = std::to_string(s.sending) + "%";
        fonts_.ui.draw(c, t, 16 * u_, cx - fonts_.ui.width(t, 16 * u_) * 0.5f, cy + 6 * u_, kInk, alpha);
    }
    const float tx = x + 2 * R + 20 * u_, tw = room - 2 * R - 20 * u_;
    display_text(c, fonts_.title, ellipsize(fonts_.title, upper(p->name), 34 * u_, tw), 34 * u_, tx, card.y + 60 * u_, 0.6f * u_, 0, alpha * in, kInk, rgb(214, 204, 204));
    fonts_.ui.draw(c, ellipsize(fonts_.ui, p->title, 14 * u_, tw), 14 * u_, tx, card.y + 82 * u_, own, alpha * in);
    if (!who && m.picture_offered()) {
        const std::string t = "Not saved yet";
        fonts_.ui.draw(c, t, 14 * u_, x + room - fonts_.ui.width(t, 14 * u_), card.y + 82 * u_, kAmber, alpha * in);
    }
    if (who) {
        // Whether they are there, and what they are to this player.
        static const char* const ties[] = {"", "Friend request sent", "Wants to be friends", "Friend", "Blocked", "You"};
        std::string t = ties[int(who->tie)];
        const std::string where = who->tie == Person::Tie::friends ? who->where() : "";
        if (!where.empty()) t = where;
        const float w = fonts_.ui.width(t, 14 * u_), at = x + room - w;
        const bool there = who->presence == Person::Presence::online || who->presence == Person::Presence::playing;
        if (there && !where.empty()) fill_circle(c, at - 11 * u_, card.y + 77 * u_, 4 * u_, who->presence == Person::Presence::online ? kGood : kAmber, alpha * in);
        fonts_.ui.draw(c, t, 14 * u_, at, card.y + 82 * u_, there && !where.empty() ? kInk : kWarm, alpha * in);
    }
    // The level, filling as it comes in.
    const float grow = arrive(3), by = card.y + 112 * u_;
    const std::string level = "Level " + std::to_string(p->level), next = grouped(p->to_next()) + " XP to level " + std::to_string(p->level + 1);
    fonts_.ui.draw(c, level, 14 * u_, tx, by - 7 * u_, kInk, alpha * arrive(1));
    fonts_.body.draw(c, next, 13 * u_, tx + tw - fonts_.body.width(next, 13 * u_), by - 7 * u_, kWarm, alpha * arrive(1));
    fill_round_rect(c, {tx, by, tw, 8 * u_}, 4 * u_, kInk, 0.12f * alpha);
    fill_round_rect(c, {tx, by, std::max(8 * u_, tw * p->level_share() * grow), 8 * u_}, 4 * u_, own, alpha);
    float y = card.y + 140 * u_;
    line(c, x, y, x + room, y, std::max(1.f, u_), kInk, 0.1f * alpha);
    y += 12 * u_;
    // Ranked: the tier, the rating counting up, and this season.
    const OnlineProfile::Rating none, *r = p->ranked() ? p->ranked() : &none;
    const bool placed = r->matches >= 10;
    const std::string tier = placed ? r->tier : "Unplaced";
    draw_tier(c, tier, x + 38 * u_, y + 46 * u_, 34 * u_ * (0.7f + 0.3f * arrive(3)), alpha * arrive(3));
    const float rx = x + 94 * u_;
    if (r->matches) {
        const std::string rating = std::to_string(int(std::lround(float(r->rating) * grow)));
        display_text(c, fonts_.title, rating, 44 * u_, rx, y + 48 * u_, 0.6f * u_, 0, alpha * arrive(3), kInk, rgb(214, 204, 204));
        fonts_.ui.draw(c, placed ? rank_of(r->rating).name : tier, 15 * u_, rx, y + 70 * u_, tier_look(tier).colour, alpha * arrive(4));
        std::string form = p->peak ? "Best " + std::to_string(p->peak) : std::string();
        if (p->streak > 1) form += (form.empty() ? "" : "  \xC2\xB7  ") + std::to_string(p->streak) + " wins in a row";
        else if (p->best_streak > 1) form += (form.empty() ? "" : "  \xC2\xB7  ") + std::string("Best run ") + std::to_string(p->best_streak) + " wins";
        fonts_.body.draw(c, ellipsize(fonts_.body, form, 13 * u_, room - 94 * u_ - 3 * 100 * u_), 13 * u_, rx, y + 88 * u_, kWarm, alpha * arrive(5));
    } else {
        fonts_.title.draw(c, "UNPLACED", 30 * u_, rx, y + 42 * u_, kInk, alpha * arrive(3));
        fonts_.ui.draw(c, who ? "They haven't played ranked yet" : "Play a ranked match to get a rating", 14 * u_, rx, y + 68 * u_, kWarm, alpha * arrive(4));
    }
    if (r->matches) {
        const float w = 92 * u_, gap = 8 * u_, x0 = x + room - 3 * w - 2 * gap;
        const int rate = r->won + r->lost ? int(std::lround(100.0 * r->won / (r->won + r->lost))) : 0;
        stage_tile(c, {x0, y + 14 * u_, w, 60 * u_}, "Won", std::to_string(r->won), 4, alpha, kGood);
        stage_tile(c, {x0 + w + gap, y + 14 * u_, w, 60 * u_}, "Lost", std::to_string(r->lost), 5, alpha, kBad);
        if (placed) stage_tile(c, {x0 + 2 * (w + gap), y + 14 * u_, w, 60 * u_}, "Win rate", std::to_string(rate) + "%", 6, alpha, own);
        else stage_tile(c, {x0 + 2 * (w + gap), y + 14 * u_, w, 60 * u_}, "To place", std::to_string(10 - r->matches) + " more", 6, alpha, own);
    }
    y += 98 * u_;
    fonts_.ui.draw(c, "RECENT MATCHES", 12 * u_, x, y + 12 * u_, kMuted, alpha * arrive(5), 1.4f * u_);
    // Lobbies won and season badges, at the right of that line.
    float bx = x + room;
    if (p->lobbies_won) {
        const std::string t = std::to_string(p->lobbies_won) + (p->lobbies_won == 1 ? " lobby won" : " lobbies won");
        const float w = fonts_.ui.width(t, 12 * u_) + 34 * u_;
        bx -= w;
        fill_round_rect(c, {bx, y - 3 * u_, w, 21 * u_}, 10 * u_, rgb(120, 92, 30), alpha * arrive(6));
        draw_icon(c, Icon::trophy, bx + 14 * u_, y + 7.5f * u_, 13 * u_, rgb(250, 208, 100), alpha * arrive(6));
        fonts_.ui.draw(c, t, 12 * u_, bx + 25 * u_, y + 12 * u_, kInk, alpha * arrive(6));
        bx -= 6 * u_;
    }
    for (auto b = p->badges.rbegin(); b != p->badges.rend() && bx > x + room * 0.5f; ++b) {
        const std::string t = "S" + std::to_string(b->season) + " " + b->tier;
        const float w = fonts_.ui.width(t, 12 * u_) + 16 * u_;
        bx -= w;
        fill_round_rect(c, {bx, y - 3 * u_, w, 21 * u_}, 10 * u_, scale(tier_look(b->tier).colour, 0.5f), alpha * arrive(6));
        fonts_.ui.draw(c, t, 12 * u_, bx + 8 * u_, y + 12 * u_, kInk, alpha * arrive(6));
        bx -= 6 * u_;
    }
    y += 22 * u_;
    if (p->matches.empty()) stage_words(c, who ? "None yet." : "None yet. Find a ranked match on the Play tab.", x, y + 16 * u_, room, 6, alpha, 2);
    int n = 6;
    for (const OnlineProfile::Match& g : p->matches) {
        if (y + 30 * u_ > end) break;
        const float k = arrive(n++), a = alpha * k, base = y + 20 * u_;
        fill_round_rect(c, {x, y + 5 * u_, 44 * u_, 20 * u_}, 5 * u_, g.won ? rgb(44, 120, 60) : rgb(140, 34, 38), 0.9f * a);
        const char* const how = g.won ? "WON" : "LOST";
        fonts_.ui.draw(c, how, 11.5f * u_, x + 22 * u_ - fonts_.ui.width(how, 11.5f * u_) * 0.5f, y + 19 * u_, kInk, a);
        const std::string rating = std::to_string(g.rating);
        const float gx = x + room * 0.52f;
        fonts_.ui.draw(c, ellipsize(fonts_.ui, g.opponent, 14.5f * u_, gx - x - 66 * u_), 14.5f * u_, x + 56 * u_, base, kInk, a);
        fonts_.body.draw(c, game_title(g.game), 14 * u_, gx, base, kWarm, a);
        fonts_.ui.draw(c, rating, 14 * u_, x + room - fonts_.ui.width(rating, 14 * u_), base, kInk, a);
        y += 30 * u_;
    }
}

// Waiting for the server, or why there is nothing to show.
void Scene::stage_wait(Canvas& c, const SceneState& s, const std::string& text, bool turning, float x, float y, float room, float alpha) {
    if (turning) {
        const float t = still_ ? 0.f : float(std::fmod(s.time * 5.0, 6.2831853));
        stroke_circle(c, x + 11 * u_, y - 5 * u_, 9 * u_, 2.4f * u_, kInk, 0.15f * alpha);
        stroke_arc(c, x + 11 * u_, y - 5 * u_, 9 * u_, 2.4f * u_, t, t + 2.f, kEmber, alpha);
        x += 32 * u_;
        room -= 32 * u_;
    }
    stage_words(c, text, x, y, room, 1, alpha, 3);
}

void Scene::stage_board(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha) {
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, end = card.y + card.h - 12 * u_;
    const int which = m.board_shown() == 1 ? 1 : 0;
    const Model::BoardPage& page = m.board(which);
    const bool open = m.panel() == Model::Panel::info;
    float y = stage_title(c, card, which ? "Ranked" : "Level", 36 * u_, alpha, room * 0.6f);
    if (page.known) {
        const std::string season = page.board.season;
        fonts_.ui.draw(c, season, 14 * u_, x + room - fonts_.ui.width(season, 14 * u_), y, kWarm, alpha * arrive(1));
    }
    y += 26 * u_;
    if (!page.known) {
        stage_wait(c, s, page.note.empty() ? "Getting the leaderboard" : page.note + ". Press to try again.", page.note.empty(), x, y + 10 * u_, room, alpha);
        return;
    }
    if (page.board.rows.empty()) {
        stage_words(c, which ? "Nobody is placed yet this season. It takes ten ranked matches to get on this board."
                             : "Nobody is here yet. Every ranked match earns XP, win or lose.",
                    x, y + 10 * u_, room, 1, alpha, 3);
        return;
    }
    const std::string me = m.profile() ? m.profile()->name : std::string();
    fonts_.body.draw(c, "Player", 12.5f * u_, x + 52 * u_, y + 6 * u_, kMuted, alpha);
    const char* const score = which ? "Rating" : "Level";
    const float sx = x + room - 150 * u_;
    fonts_.body.draw(c, score, 12.5f * u_, sx - fonts_.body.width(score, 12.5f * u_), y + 6 * u_, kMuted, alpha);
    y += 14 * u_;
    const float rh = 36 * u_, view = end - y, content = rh * float(page.board.rows.size());
    const float scroll = std::clamp(m.board_row_at() * rh - (view - rh) * 0.5f, 0.f, std::max(0.f, content - view));
    c.set_clip({card.x, y, card.w, view});
    if (open) draw_selection(c, {x - 12 * u_, y + m.board_row_at() * rh - scroll + 1 * u_, room + 24 * u_, rh - 2 * u_}, alpha, s.time, still_, 10.f, 1.f);
    for (size_t i = 0; i < page.board.rows.size(); ++i) {
        const float ry = y + float(i) * rh - scroll;
        if (ry + rh < y || ry > end) continue;
        const BoardRow& r = page.board.rows[i];
        const float t0 = std::max(ry, y), t1 = std::min(ry + rh, end);
        if (t1 - t0 > 4 * u_) add_hit({{x - 12 * u_, t0, room + 24 * u_, t1 - t0}, -1, -1, int(i), true});
        const float in = arrive(2 + std::min(int(i), 12)), a = alpha * in, base = ry + rh * 0.5f + 5.5f * u_;
        const bool mine = !me.empty() && r.name == me;
        if (mine) fill_round_rect(c, {x - 12 * u_, ry + 2 * u_, room + 24 * u_, rh - 4 * u_}, 7 * u_, accent_, 0.32f * a);
        static const Color medals[3] = {rgb(240, 192, 70), rgb(196, 202, 210), rgb(200, 128, 76)};
        const std::string place = std::to_string(r.place);
        const float cx = x + 16 * u_, pw = fonts_.ui.width(place, 13.5f * u_);
        if (r.place <= 3) fill_circle(c, cx, ry + rh * 0.5f, 13 * u_, medals[std::max(0, r.place - 1)], a);
        fonts_.ui.draw(c, place, 13.5f * u_, cx - pw * 0.5f, base - 0.5f * u_, r.place <= 3 ? rgb(24, 14, 12) : kWarm, a);
        fonts_.ui.draw(c, ellipsize(fonts_.ui, r.name + (mine ? "  (you)" : ""), 15 * u_, sx - x - 110 * u_), 15 * u_, x + 52 * u_ + (1 - in) * 10 * u_, base, kInk, a);
        const std::string n = std::to_string(r.score);
        fonts_.ui.draw(c, n, 15 * u_, sx - fonts_.ui.width(n, 15 * u_), base, kInk, a);
        const std::string side = which ? r.rank : grouped(std::atoll(r.detail.c_str())) + " XP";
        fonts_.ui.draw(c, side, 13.5f * u_, x + room - fonts_.ui.width(side, 13.5f * u_), base, which ? tier_look(r.rank).colour : kWarm, a);
        line(c, x, ry + rh, x + room, ry + rh, std::max(1.f, 0.8f * u_), kInk, 0.06f * a);
    }
    c.set_clip(card);
    if (content > view + 1) {
        const float len = view * view / content;
        fill_round_rect(c, {card.x + card.w - 9 * u_, y + scroll / content * view, 3 * u_, len}, 1.5f * u_, kInk, 0.3f * alpha);
    }
}

// The lobby: this player's match on top, the whole bracket under it.
void Scene::stage_lobby(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha) {
    const Lobby& l = m.lobby();
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, end = card.y + card.h - 16 * u_;
    const std::string what = l.stage == Lobby::Stage::preparing ? "Getting your games ready"
                             : l.stage == Lobby::Stage::waiting ? (l.friendly ? "Friendly match" : "Finding players")
                             : l.friendly && l.stage != Lobby::Stage::playing ? "Friendly match"
                             : l.stage == Lobby::Stage::playing ? "Your match"
                             : l.stage == Lobby::Stage::finished ? "Lobby finished"
                                                                 : "Between rounds";
    float y = stage_title(c, card, what, 34 * u_, alpha, room) + 30 * u_;
    const Lobby::Player* me = nullptr;
    for (const Lobby::Player& p : l.players)
        if (!l.me.empty() && p.name == l.me) me = &p;
    if (l.stage == Lobby::Stage::preparing) {
        stage_wait(c, s, s.status.empty() ? "Checking your discs" : s.status, true, x, y, room, alpha);
        stage_words(c, "The first time, some games run through every level once so nothing has to load mid-match. That can take a while; after this it's quick.",
                    x, y + 62 * u_, room, 2, alpha, 4);
        return;
    }
    if (l.stage == Lobby::Stage::waiting && l.friendly) {
        // The two of them, and what happens next.
        stage_wait(c, s, l.waiting_for.empty() ? "Starting the match" : "Waiting for " + l.waiting_for + " to answer. They have a minute and a half.", true, x, y, room, alpha);
        const float w = (room - 60 * u_) * 0.5f, h = 200 * u_, top = y + 50 * u_;
        for (int i = 0; i < 2; ++i) {
            const std::string name = i ? l.waiting_for : l.me;
            const float in = arrive(2 + i), beat = still_ || i == 0 ? 1.f : 0.6f + 0.4f * breath(s.time, 0.5f, 7u);
            const Rect r{x + float(i) * (w + 60 * u_), top, w, h};
            fill_round_rect(c, r, 12 * u_, i ? rgb(255, 240, 240) : accent_, (i ? 0.05f : 0.25f) * alpha * in);
            const Person* const p = i ? m.people().find(name) : &m.people().me;
            draw_face(c, face_of(s, p), name.empty() ? "?" : name, p ? p->colour : "", r.x + w * 0.5f, r.y + 82 * u_, 52 * u_, alpha * in * beat);
            const std::string t = ellipsize(fonts_.ui, name.empty() ? "You" : name, 18 * u_, w - 20 * u_);
            fonts_.ui.draw(c, t, 18 * u_, r.x + (w - fonts_.ui.width(t, 18 * u_)) * 0.5f, r.y + 168 * u_, kInk, alpha * in);
        }
        const std::string vs = "VS";
        fonts_.title.draw(c, vs, 26 * u_, x + room * 0.5f - fonts_.title.width(vs, 26 * u_) * 0.5f, top + h * 0.5f + 9 * u_, kWarm, alpha * arrive(4));
        stage_words(c, "The game and the level are drawn for you. You both earn some XP, and nobody's rating changes.", x, top + h + 30 * u_, room, 5, alpha, 2);
        return;
    }
    if (l.stage == Lobby::Stage::waiting) {
        const std::string others = l.in_range == 1 ? "1 other player fits" : std::to_string(l.in_range) + " other players fit";
        stage_wait(c, s, l.looking.empty() ? "A lobby starts once at least 4 players are in the queue. Keep this open."
                         : l.looking == "any" ? "Looking for anyone, whatever their rating. " + others + " so far."
                                              : "Looking for players rated " + l.looking + ". " + others + " so far.", true, x, y, room, alpha);
        // Eight seats, this player's taken.
        const float gap = 12 * u_, w = (room - 3 * gap) / 4.f, h = 88 * u_, top = y + 66 * u_;
        for (int i = 0; i < 8; ++i) {
            const float in = arrive(2 + i), beat = still_ || i == 0 ? 0.f : breath(s.time - double(i) * 0.22, 0.4f, 7u);
            const Rect r{x + float(i % 4) * (w + gap), top + float(i / 4) * (h + gap), w, h};
            const bool here = i > 0 && i <= l.in_range;
            fill_round_rect(c, r, 10 * u_, i && !here ? rgb(255, 240, 240) : accent_, (here ? 0.18f : i ? 0.04f + 0.05f * beat : 0.4f) * alpha * in);
            stroke_round_rect(c, r, 10 * u_, std::max(1.f, 1.2f * u_), i ? kMuted : kHot, (i ? 0.35f : 0.9f) * alpha * in);
            draw_icon(c, Icon::person, r.x + w * 0.5f, r.y + h * 0.4f, 28 * u_, kInk, (i ? 0.3f + 0.3f * beat : 1.f) * alpha * in);
            const std::string t = here ? "In range" : i ? "Open" : ellipsize(fonts_.ui, l.me.empty() ? "You" : l.me, 13 * u_, w - 12 * u_);
            fonts_.ui.draw(c, t, 13 * u_, r.x + (w - fonts_.ui.width(t, 13 * u_)) * 0.5f, r.y + h - 13 * u_, kInk, (i ? 0.45f : 1.f) * alpha * in);
        }
        stage_words(c, "You're matched with players close to your rating. The longer you wait, the wider it looks, and a lobby starts with 4 to 8.", x, top + 2 * h + gap + 28 * u_, room, 9, alpha, 2);
        return;
    }
    if (l.stage == Lobby::Stage::playing) {
        fonts_.ui.draw(c, ellipsize(fonts_.ui, "Against " + l.opponent + (l.replay ? ", played again" : ""), 18 * u_, room), 18 * u_, x, y, kInk, alpha);
        y = stage_words(c, l.game.empty() ? "Drawing the game and the level" : l.game + "  \xC2\xB7  " + l.level + "  \xC2\xB7  Pick your car when the game opens", x, y + 24 * u_, room, 1, alpha, 2);
    } else if (l.friendly) {
        y = stage_words(c, l.stage != Lobby::Stage::finished || !me ? "Drawing the game and the level" : me->wins ? "You won. Press Back when you're done here." : "You lost this one. Press Back when you're done here.", x, y, room, 1, alpha, 2);
    } else if (l.stage == Lobby::Stage::finished && me && me->place) {
        static const char* const nth[] = {"1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th"};
        const std::string t = (me->place == 1 ? "You won the lobby! Rating " : "You came " + std::string(nth[std::clamp(me->place, 1, 8) - 1]) + ", rating ") + std::to_string(me->rating) + " (" +
                              (me->change >= 0 ? "+" : "") + std::to_string(me->change) + ")";
        y = stage_words(c, t, x, y, room, 1, alpha, 2);
    } else {
        y = stage_words(c, me && me->out ? "You're out of this bracket. Back leaves, or stay to see how it ends." : "Your next match starts when the others finish theirs.", x, y, room, 1, alpha, 2);
    }
    y += 6 * u_;
    // The bracket: everyone at the left in their pairs, winners moving right.
    const std::vector<int> order = l.bracket();
    if (order.empty()) return;
    const float news = l.earned.known ? 104 * u_ : l.news.empty() ? 0.f : 30 * u_;
    int rounds = 0;
    while ((size_t(1) << rounds) < order.size()) ++rounds;
    const float first = room * 0.36f, rest = rounds ? (room - first) / float(rounds) : 0.f;
    const float h = std::min(44 * u_, (end - news - y) / float(order.size())), top = y;
    const auto slot_y = [&](int round, int i) {
        const float span = float(1 << round);
        return top + h * (float(i) * span + span * 0.5f);
    };
    for (int round = 0; round <= rounds; ++round) {
        const int n = int(order.size()) >> round;
        for (int i = 0; i < n; ++i) {
            const float cy = slot_y(round, i), bh = std::min(h - 6 * u_, 30 * u_), in = arrive(2 + round * 2 + std::min(i, 4));
            const Rect r{round ? x + first + rest * float(round - 1) + 18 * u_ : x, cy - bh * 0.5f, (round ? rest - 18 * u_ : first), bh};
            // Whoever of the players under this place has won this many rounds.
            const Lobby::Player* who = nullptr;
            bool bye = round == 0 && order[size_t(i)] < 0;
            for (int k = i << round; k < (i + 1) << round; ++k) {
                if (order[size_t(k)] < 0) continue;
                const Lobby::Player& p = l.players[size_t(order[size_t(k)])];
                int reached = p.wins;
                for (int q = 0, at = k; q < rounds; ++q, at >>= 1) {
                    // A bye carries its player on without a win.
                    bool alone = true;
                    for (int z = (at ^ 1) << q; z < ((at ^ 1) + 1) << q; ++z) alone = alone && order[size_t(z)] < 0;
                    if (alone && reached >= q) ++reached;
                }
                if (reached >= round) who = &p;
            }
            const bool mine = who && who == me, out = who && who->out && who->wins <= round;
            const float a = alpha * in * (who ? (out ? 0.55f : 1.f) : 0.5f);
            if (round) {
                const float px = r.x - 9 * u_, y0 = slot_y(round - 1, i * 2), y1 = slot_y(round - 1, i * 2 + 1);
                line(c, px, y0, px, y1, 1.4f * u_, kInk, 0.25f * alpha * in);
                line(c, px, cy, r.x, cy, 1.4f * u_, kInk, 0.25f * alpha * in);
                line(c, px - 9 * u_, y0, px, y0, 1.4f * u_, kInk, 0.25f * alpha * in);
                line(c, px - 9 * u_, y1, px, y1, 1.4f * u_, kInk, 0.25f * alpha * in);
            }
            fill_round_rect(c, r, 6 * u_, mine ? accent_ : rgb(255, 240, 240), (mine ? 0.5f : who ? 0.09f : 0.03f) * a);
            stroke_round_rect(c, r, 6 * u_, std::max(1.f, u_), mine ? kHot : kMuted, (mine ? 0.9f : 0.35f) * a);
            const float px = 13.5f * u_, base = cy + fonts_.ui.ascent(px) * 0.36f;
            if (!who) {
                fonts_.body.draw(c, bye ? "Bye" : "", px, r.x + 10 * u_, base, kMuted, a);
                continue;
            }
            float name_room = r.w - 18 * u_;
            if (round == 0) {
                const std::string rating = std::to_string(who->rating);
                const float w = fonts_.body.width(rating, 12.5f * u_);
                fonts_.body.draw(c, rating, 12.5f * u_, r.x + r.w - w - 9 * u_, base, who->change > 0 ? kGood : who->change < 0 ? kBad : kWarm, a);
                name_room -= w + 8 * u_;
            }
            float nx = r.x + 10 * u_;
            if (round == 0)
                if (const Face* const face = face_of(s, m.people().find(who->name))) {
                    const float fr = bh * 0.40f;
                    draw_face(c, face, who->name, "", r.x + fr + 5 * u_, cy, fr, a);
                    nx += 2 * fr + 2 * u_;
                    name_room -= 2 * fr + 2 * u_;
                }
            const float np = std::clamp(px * name_room / std::max(1.f, fonts_.ui.width(who->name, px)), 10.f * u_, px);
            fonts_.ui.draw(c, ellipsize(fonts_.ui, who->name, np, name_room), np, nx, base, round == rounds ? rgb(250, 208, 100) : kInk, a);
        }
    }
    if (l.earned.known) stage_earned(c, m, s, {x, end - 94 * u_, room, 94 * u_}, alpha);
    else if (!l.news.empty())
        fonts_.body.draw(c, ellipsize(fonts_.body, l.news.back(), 14 * u_, room), 14 * u_, x, end - 4 * u_, kWarm, 0.95f * alpha);
}

void Scene::draw_picture(Canvas& c, const std::vector<uint32_t>* pixels, int w, int h, Rect box, float alpha) {
    if (!pixels || w <= 0 || h <= 0 || pixels->size() < size_t(w) * size_t(h) || alpha <= 0.01f) return;
    const float k = std::min(box.w / float(w), box.h / float(h));
    const float pw = float(w) * k, ph = float(h) * k, x0 = std::floor(box.x + (box.w - pw) / 2), y0 = std::floor(box.y + (box.h - ph) / 2);
    const auto at = [&](int x, int y) { return (*pixels)[size_t(std::clamp(y, 0, h - 1)) * size_t(w) + size_t(std::clamp(x, 0, w - 1))]; };
    const bool exact = std::fabs(k - 1.f) < 0.004f;
    for (int y = std::max(c.clip_y0(), int(y0)); y < std::min(c.clip_y1(), int(y0 + ph)); ++y)
        for (int x = std::max(c.clip_x0(), int(x0)); x < std::min(c.clip_x1(), int(x0 + pw)); ++x) {
            if (exact) {
                const uint32_t p = at(x - int(x0), y - int(y0));
                if (p >> 24) c.put(x, y, rgb(int(p & 255), int(p >> 8 & 255), int(p >> 16 & 255)), alpha * float(p >> 24) / 255.f);
                continue;
            }
            // Between the picture's own pixels, weighted by how solid each is.
            const float fx = (float(x) + 0.5f - x0) / k - 0.5f, fy = (float(y) + 0.5f - y0) / k - 0.5f;
            const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
            const float tx = fx - float(ix), ty = fy - float(iy);
            float r = 0, g = 0, b = 0, a = 0;
            for (int q = 0; q < 4; ++q) {
                const uint32_t p = at(ix + (q & 1), iy + (q >> 1));
                const float f = (q & 1 ? tx : 1 - tx) * (q >> 1 ? ty : 1 - ty) * float(p >> 24) / 255.f;
                r += f * float(p & 255);
                g += f * float(p >> 8 & 255);
                b += f * float(p >> 16 & 255);
                a += f;
            }
            if (a > 0.004f) c.put(x, y, {r / a / 255.f, g / a / 255.f, b / a / 255.f}, a * alpha);
        }
}

// The ground each game's vehicles stand on: a road, a city from above, a ring
// of light, a checkered floor, a playroom rug.
void Scene::draw_floor(Canvas& c, Rect f, int game, const Ground& ground, float alpha) {
    const GameLook& look = look_of(game);
    const float cx = f.x + f.w * 0.5f, rx = f.w * 0.5f, ry = f.h * 0.5f, cy = f.y + ry;
    const float passed = std::fmod(std::max(0.f, ground.rolled) * 0.15f, 2.f);  // every pattern repeats in 2
    for (int y = std::max(c.clip_y0(), int(f.y)); y < std::min(c.clip_y1(), int(f.y + f.h)); ++y)
        for (int x = std::max(c.clip_x0(), int(f.x)); x < std::min(c.clip_x1(), int(f.x + f.w)); ++x) {
            // Where this point is on a round floor seen from low down.
            const float px = (float(x) + 0.5f - cx) / rx, py = (float(y) + 0.5f - cy) / ry, dd = px * px + py * py;
            if (dd >= 1.f) continue;
            const GroundPoint on = ground_point(px, py, ground.turn);
            const float d = std::sqrt(dd), u = on.across, v = on.along + passed;
            const float edge = clamp01((1.f - d) * 5.f);
            float a = 0.10f, lit = 0;
            switch (game) {
            case 0: a = std::fabs(u) < 0.42f ? 0.26f : 0.08f;
                lit = std::fabs(u) < 0.03f && std::fmod(v + 2.f, 0.4f) < 0.24f ? 1.f : 0.f; break;
            case 1: lit = std::min(std::fmod(u + 2.f, 0.25f), std::fmod(v + 2.f, 0.25f)) < 0.03f ? 0.55f : 0.f; break;
            case 2: lit = std::fabs(d - 0.9f) < 0.035f || std::fabs(d - 0.62f) < 0.012f ? 0.9f : 0.f; break;
            case 3: lit = (int(std::floor(u * 5.f)) + int(std::floor(v * 5.f))) & 1 ? 0.34f : 0.f; break;
            default: {
                const float gx = std::fmod(u + 2.f, 0.25f) - 0.125f, gy = std::fmod(v + 2.f, 0.25f) - 0.125f;
                lit = gx * gx + gy * gy < 0.0022f ? 0.8f : 0.f;
            }
            }
            // The car's own shadow, soft, in the middle.
            const float shade = clamp01(1.f - d * 1.9f);
            c.put(x, y, mix(mix(look.colour, look.bright, lit), rgb(0, 0, 0), shade * 0.85f), alpha * edge * std::max(std::max(a, lit * 0.5f), shade * 0.6f));
        }
}

// How high a number is among the game's vehicles, drawn the way that game
// would: a bar, blocks, bullets, diamonds or beads.
void Scene::draw_meter(Canvas& c, Rect bar, int game, float share, bool changed, float alpha) {
    const GameLook& look = look_of(game);
    const Color on = changed ? rgb(255, 196, 84) : mix(look.colour, look.bright, 0.35f);
    if (game == 0) {
        fill_round_rect(c, bar, bar.h / 2, kInk, alpha * 0.13f);
        if (share > 0) fill_round_rect(c, {bar.x, bar.y, std::max(bar.h, bar.w * share), bar.h}, bar.h / 2, on, alpha * 0.95f);
        return;
    }
    const int n = game == 1 ? 14 : game == 2 ? 22 : 16;
    const float step = bar.w / float(n), mid = bar.y + bar.h / 2;
    for (int i = 0; i < n; ++i) {
        const float fill = clamp01(share * float(n) - float(i)), x = bar.x + step * float(i);
        const Color ink = mix(kInk, on, fill > 0 ? 1.f : 0.f);
        const float a = alpha * (0.13f + 0.82f * fill);
        if (game == 1) {
            fill_round_rect(c, {x, bar.y, step - 2 * u_, bar.h}, 1.f * u_, ink, a);
        } else if (game == 2) {
            fill_round_rect(c, {x, mid - bar.h * 0.9f, step * 0.55f, bar.h * 1.8f}, step * 0.27f, ink, a);
        } else {
            const float r = std::min(step * 0.42f, bar.h * 0.95f);
            if (game == 4) fill_circle(c, x + step / 2, mid, r, ink, a);
            else
                c.shade({x, mid - r, step, 2 * r},
                        [&](float px, float py) { return (std::fabs(px - x - step / 2) + std::fabs(py - mid) - r) * 0.7f; },
                        [&](float, float, float& k) { k *= a; return ink; });
        }
    }
}

// Where the parts of a vehicle's card go; the app draws its picture to fit.
struct VehicleParts {
    float stats_w, facts_h;
    Rect picture;
};
static VehicleParts vehicle_parts(Rect card, float u) {
    VehicleParts p;
    p.stats_w = std::clamp(card.w * 0.38f, 210 * u, 286 * u);
    p.facts_h = 62 * u;
    const float top = card.y + 74 * u, w = card.w - p.stats_w - 62 * u, h = card.y + card.h - 34 * u - p.facts_h - top;
    p.picture = {card.x + 16 * u, top, w, h};
    return p;
}

int Scene::vehicle_size(int w, int h) {
    const float u = std::max(0.45f, std::min(float(w) / 1280.f, float(h) / 720.f));
    const Rect r = vehicle_parts(stage_place(float(w), float(h), u, true), u).picture;
    return std::max(64, int(std::min(r.w, r.h)));
}

int Scene::hero_size(int w, int h) {
    const float u = std::max(0.45f, std::min(float(w) / 1280.f, float(h) / 720.f));
    const Rect card = stage_place(float(w), float(h), u);
    return std::max(64, int(std::min(card.h - (66 + 26 + 126 + 8) * u, card.w - 52 * u)));
}

void Scene::stage_vehicle(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha) {
    const VehicleCard& v = *s.vehicle;
    const GameLook& look = look_of(v.game);
    const float x = card.x + 26 * u_, room = card.w - 52 * u_;
    if (v.page) {
        const float k = arrive(0);
        draw_picture(c, &v.pixels, v.width, v.height, {card.x + 10 * u_, card.y + 10 * u_, card.w - 20 * u_, card.h - 20 * u_}, alpha * k);
        return;
    }
    const VehicleParts part = vehicle_parts(card, u_);
    // The game it is from, over its numbers.
    const std::string from = v.game >= 0 && v.game < int(m.games().size()) ? upper(m.tabs(Model::kMods)[size_t(v.game)]) : "";
    const Rect tag{card.x + card.w - 26 * u_ - part.stats_w, card.y + 26 * u_, part.stats_w, 32 * u_};
    fill_round_rect(c, tag, 7 * u_, look.colour, alpha * 0.92f * arrive(0));
    const float tp = 13.5f * u_, yw = fonts_.ui.width(look.year, tp);
    fonts_.ui.draw(c, ellipsize(fonts_.ui, from, tp, tag.w - yw - 34 * u_), tp, tag.x + 12 * u_, tag.y + 21 * u_, kInk, alpha * arrive(0));
    fonts_.ui.draw(c, look.year, tp, tag.x + tag.w - yw - 12 * u_, tag.y + 21 * u_, kInk, alpha * 0.8f * arrive(0));
    stage_title(c, card, v.name, 38 * u_, alpha, room - part.stats_w - 18 * u_);
    // The vehicle, turning on its game's own ground.
    const Rect pic = part.picture;
    const float in = arrive(1);
    if (v.pixels.empty() || v.width <= 0 || v.height <= 0) {
        stage_words(c, v.note.empty() ? "Loading it from your disc" : v.note, x, pic.y + pic.h * 0.5f, pic.w - 20 * u_, 1, alpha, 5);
    } else {
        const float side = std::min(pic.w, pic.h), fh = side * 0.38f, cx = pic.x + pic.w * 0.5f, py = pic.y + (pic.h - side) * 0.5f;
        glow(c, cx, py + side * 0.6f, side * 0.62f, look.colour, 0.2f * alpha * in);
        draw_floor(c, {cx - side * 0.56f, py + side * v.ground.at - fh / 2, side * 1.12f, fh}, v.game, v.ground, alpha * in);
        draw_picture(c, &v.pixels, v.width, v.height, {cx - side * 0.5f, py, side, side}, alpha * in);
    }
    // Its numbers, down the right side.
    const float sx = tag.x, top = tag.y + tag.h + 14 * u_, room_y = card.y + card.h - 34 * u_ - part.facts_h - top;
    const float lh = std::min(42 * u_, room_y / float(std::max<size_t>(1, v.stats.size())));
    if (v.stats.empty()) stage_words(c, "No numbers of its own", sx, top + 16 * u_, part.stats_w, 2, alpha, 2);
    const int tuning = m.tune_row();
    float y = top;
    for (size_t row = 0; row < v.stats.size(); ++row) {
        const VehicleCard::Stat& t = v.stats[row];
        const float k = arrive(2 + int(row)), a = alpha * k;
        const Rect all{sx - 12 * u_, y, part.stats_w + 24 * u_, lh - 2 * u_};
        for (int side = 0; side < 2; ++side) {  // left half: less, right half: more
            Hit hit{{all.x + float(side) * all.w / 2, all.y, all.w / 2, all.h}, -1, -1, -1, false};
            hit.number = int(row);
            hit.steps = side ? 1 : -1;
            add_hit(hit);
        }
        const bool on = int(row) == tuning;
        if (on) {
            fill_round_rect(c, all, 7 * u_, look.colour, a * 0.5f);
            stroke_round_rect(c, all, 7 * u_, std::max(1.f, 1.2f * u_), look.bright, a * 0.9f);
            for (int side = 0; side < 2; ++side) {
                const float ax = side ? all.x + all.w - 4 * u_ : all.x + 4 * u_, ay = all.y + all.h / 2, dir = side ? -1.f : 1.f;
                for (int i = -1; i <= 1; i += 2) line(c, ax, ay, ax + dir * 4 * u_, ay + float(i) * 5 * u_, 1.8f * u_, kInk, a);
            }
        }
        const float px = std::min(14.5f * u_, lh * 0.42f), base = y + lh * 0.12f + px;
        const float vw = fonts_.ui.width(t.value, px);
        fonts_.body.draw(c, ellipsize(fonts_.body, t.label, px, part.stats_w - vw - 10 * u_), px, sx, base, on ? kInk : kWarm, a);
        fonts_.ui.draw(c, t.value, px, sx + part.stats_w - vw, base, t.changed ? rgb(255, 196, 84) : kInk, a);
        draw_meter(c, {sx, base + lh * 0.16f, part.stats_w, std::max(2.f, std::min(6 * u_, lh * 0.14f))}, v.game, t.share * k, t.changed, a);
        y += lh;
    }
    // What else there is to know about it, along the bottom.
    if (!v.facts.empty()) {
        const float gap = 10 * u_, w = (room - gap * float(v.facts.size() - 1)) / float(v.facts.size()), fy = card.y + card.h - 20 * u_ - part.facts_h;
        for (size_t i = 0; i < v.facts.size(); ++i)
            stage_tile(c, {x + float(i) * (w + gap), fy, w, part.facts_h}, v.facts[i].label, v.facts[i].value, 5 + int(i), alpha, look.bright);
    }
}

void Scene::stage_recovery(Canvas& c, const Model& m, Rect card, float alpha) {
    const float x = card.x + 26 * u_, room = card.w - 52 * u_;
    float y = stage_title(c, card, Model::info_title(InfoKind::recovery), 36 * u_, alpha, room) + 30 * u_;
    y = stage_words(c, "Write this down or save it somewhere. If you ever lose your password, it is the only way back into your account.", x, y, room, 1, alpha, 4) + 10 * u_;
    const Rect box{x, y, room, 96 * u_};
    fill_round_rect(c, box, 12 * u_, rgb(6, 4, 5), 0.7f * alpha);
    stroke_round_rect(c, box, 12 * u_, 1.6f * u_, accent_, 0.9f * alpha);
    glow(c, box.x + box.w * 0.5f, box.y + box.h * 0.5f, box.w * 0.4f, accent_, 0.18f * alpha);
    // In the plain letters: a 0 and a D have to look different.
    float px = 32 * u_;
    while (px > 12 * u_ && fonts_.ui.width(m.recovery(), px) > room - 40 * u_) px -= u_;
    fonts_.ui.draw(c, m.recovery(), px, x + (room - fonts_.ui.width(m.recovery(), px)) * 0.5f, box.y + box.h * 0.5f + fonts_.ui.ascent(px) * 0.36f, kInk, alpha);
    y += box.h + 34 * u_;
    y = stage_words(c, "It isn't shown again. The server only keeps a scrambled copy, so nobody can look it up for you.", x, y, room, 2, alpha, 3);
    stage_words(c, "A new password comes with a new code, and this one stops working.", x, y + 4 * u_, room, 3, alpha, 3);
}

void Scene::stage_text(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha) {
    const float x = card.x + 26 * u_, room = card.w - 52 * u_;
    float y = stage_title(c, card, m.text_title(), 36 * u_, alpha, room) + 30 * u_;
    y = stage_words(c, m.text_about(), x, y, room, 1, alpha, 2) + 4 * u_;
    // What is being typed, with room left and a blinking caret. A message can
    // take several lines; the last ones show.
    const bool letter = m.text_anything() && !m.text_secret();
    const Rect box{x, y, room, (letter ? 104 : 54) * u_};
    fill_round_rect(c, box, 10 * u_, rgb(6, 4, 5), 0.7f * alpha);
    stroke_round_rect(c, box, 10 * u_, 1.6f * u_, m.text_note().empty() ? accent_ : kAmber, 0.9f * alpha);
    const float px = (letter ? 17 : 27) * u_, step = 23 * u_, base = box.y + (letter ? 88 : 36) * u_;
    std::vector<std::string> shown = letter ? wrap(fonts_.ui, m.text(), px, room - 40 * u_) : std::vector<std::string>{m.text_shown()};
    if (shown.empty()) shown.push_back("");
    const size_t most = letter ? 3 : 1, from = shown.size() > most ? shown.size() - most : 0;
    float at = letter ? box.y + 28 * u_ : base;
    for (size_t i = from; i < shown.size(); ++i, at += step) fonts_.ui.draw(c, shown[i], px, x + 16 * u_, at, kInk, alpha);
    at -= step;
    const float tw = fonts_.ui.width(shown.back(), px);
    if (still_ || std::fmod(s.time, 1.0) < 0.55) fill_rect(c, {x + 19 * u_ + tw, at - px * 0.86f, 2.5f * u_, px * 1.05f}, kHot, alpha);
    const std::string left = m.text_secret() ? std::string() : std::to_string(m.text().size()) + " / " + std::to_string(m.text_limit());
    fonts_.body.draw(c, left, 13 * u_, box.x + box.w - 14 * u_ - fonts_.body.width(left, 13 * u_), base - 4 * u_, kMuted, alpha);
    y += box.h + 22 * u_;
    fonts_.ui.draw(c, m.text_note(), 14 * u_, x, y, kAmber, alpha);
    y += 10 * u_;
    // The keys, for a pad or the mouse.
    const float gap = 6 * u_, kh = std::min(48 * u_, (card.y + card.h - 18 * u_ - y - 4 * gap) / 5.f), kw = (room - 9 * gap) / 10.f;
    for (int k = 0; k < Model::kTextKeys; ++k) {
        if (k == 39) continue;  // Space is two keys wide
        const int row = k / 10, col = k % 10;
        Rect r{x + float(col) * (kw + gap), y + float(row) * (kh + gap), kw, kh};
        if (k == 38) r.w = 2 * kw + gap;
        if (row == 4) {
            const float w = (room - 2 * gap) / 3.f;
            r.x = x + float(col) * (w + gap);
            r.w = w;
        }
        const bool on = m.text_key() == k;
        add_hit({r, -1, -1, k, true});
        fill_round_rect(c, r, 7 * u_, on ? accent_ : rgb(255, 240, 240), (on ? 0.9f : k == 42 ? 0.16f : 0.07f) * alpha);
        if (on) stroke_round_rect(c, r, 7 * u_, 1.6f * u_, kHot, alpha * (1.f - 0.4f * (1.f - press_amount(true))));
        const std::string name = m.key_label(k);
        const float lp = (name.size() > 1 ? 15.f : 19.f) * u_;
        fonts_.ui.draw(c, name, lp, r.x + (r.w - fonts_.ui.width(name, lp)) * 0.5f, r.y + kh * 0.5f + fonts_.ui.ascent(lp) * 0.36f, kInk, alpha);
    }
}

// The conversation, worked out once a frame: the bubbles, and how far back they go.
void Scene::lay_out_talk(const Model& m, float w, float h) {
    if (m.panel() != Model::Panel::info || m.panel_info() != InfoKind::talk) return;
    const Rect card = stage_place(w, h, u_);
    const float room = card.w - 52 * u_, widest = room * 0.72f, px = 15 * u_;
    bubbles_.clear();
    float y = 0;
    long long last = 0;
    for (const Talk::Line& l : m.people().talk.lines) {
        Bubble b;
        b.mine = l.mine;
        b.lines = wrap(fonts_.ui, l.text, px, widest - 28 * u_);
        if (b.lines.empty()) b.lines.push_back("");
        if (l.when - last > 3600) b.when = Model::ago(m.now(), l.when);
        last = l.when;
        for (const std::string& t : b.lines) b.width = std::max(b.width, fonts_.ui.width(t, px));
        b.width += 28 * u_;
        b.height = float(b.lines.size()) * 20 * u_ + 14 * u_;
        if (!b.when.empty()) y += 26 * u_;
        b.top = y;
        y += b.height + 7 * u_;
        bubbles_.push_back(std::move(b));
    }
    talk_height_ = y;
    const float view = card.h - (78 + 70) * u_;
    talk_reach_ = std::max(0.f, (y - view) / (20 * u_));
}

void Scene::stage_talk(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha) {
    const float x = card.x + 26 * u_, room = card.w - 52 * u_, top = card.y + 78 * u_, view = card.h - (78 + 70) * u_;
    const Person* const who = m.people().find(m.about());
    draw_face(c, s.portrait ? s.portrait : face_of(s, who), m.about(), who ? who->colour : "", x + 22 * u_, card.y + 40 * u_, 22 * u_, alpha);
    const float tx = x + 58 * u_;
    fonts_.title.draw(c, ellipsize(fonts_.title, upper(m.about()), 28 * u_, room - 60 * u_), 28 * u_, tx, card.y + (who && !who->where().empty() ? 42 : 50) * u_, kInk, alpha, 0.5f * u_);
    if (who) fonts_.body.draw(c, who->where(), 13 * u_, tx, card.y + 60 * u_, kWarm, alpha);
    line(c, x, top - 6 * u_, x + room, top - 6 * u_, std::max(1.f, u_), kInk, 0.10f * alpha);
    if (!m.people().talk.known) stage_wait(c, s, s.person_note.empty() ? "Getting your messages" : s.person_note, s.person_note.empty(), x, top + 34 * u_, room, alpha);
    else if (bubbles_.empty()) stage_words(c, "No messages yet. Say hello.", x, top + 30 * u_, room, 1, alpha, 2);
    const float shift = top + view - talk_height_ + std::min(m.talk_scroll(), talk_reach_) * 20 * u_;
    const float lift = talk_height_ < view ? view - talk_height_ : 0.f;  // a short one starts at the top
    c.set_clip({card.x, top, card.w, view});
    for (const Bubble& b : bubbles_) {
        const float y = b.top + shift - lift;
        if (y + b.height < top || y - 26 * u_ > top + view) continue;
        if (!b.when.empty()) fonts_.body.draw(c, b.when, 12 * u_, x + (room - fonts_.body.width(b.when, 12 * u_)) * 0.5f, y - 9 * u_, kMuted, alpha);
        const Rect r{b.mine ? x + room - b.width : x, y, b.width, b.height};
        fill_round_rect(c, r, 12 * u_, b.mine ? accent_ : rgb(255, 240, 240), (b.mine ? 0.75f : 0.10f) * alpha);
        for (size_t i = 0; i < b.lines.size(); ++i) fonts_.ui.draw(c, b.lines[i], 15 * u_, r.x + 14 * u_, y + (22 + 20 * float(i)) * u_, kInk, alpha);
    }
    c.set_clip(card);
    if (talk_reach_ > 0) {
        const float len = view * view / talk_height_, back = std::min(m.talk_scroll(), talk_reach_) / talk_reach_;
        fill_round_rect(c, {card.x + card.w - 9 * u_, top + (view - len) * (1 - back), 3 * u_, len}, 1.5f * u_, kInk, 0.3f * alpha);
    }
    // Where to write.
    const Rect box{x, card.y + card.h - 58 * u_, room, 42 * u_};
    add_hit({box, -1, -1, 0, true});
    fill_round_rect(c, box, 10 * u_, rgb(6, 4, 5), 0.7f * alpha);
    stroke_round_rect(c, box, 10 * u_, 1.4f * u_, accent_, 0.8f * alpha);
    draw_icon(c, Icon::pencil, box.x + 22 * u_, box.y + box.h * 0.5f, 18 * u_, kWarm, alpha);
    fonts_.ui.draw(c, "Write a message", 15 * u_, box.x + 42 * u_, box.y + 27 * u_, kWarm, alpha);
}

// The menu a row's Options button opens, over the stage.
void Scene::draw_menu(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const Model::Panel kind = m.panel() != Model::Panel::none ? m.panel() : last_panel_;
    const float open = m.panel_open();
    if (kind != Model::Panel::menu || open <= 0.01f || m.menu().empty()) return;
    const Rect place = stage_place(float(c.width()), float(c.height()), u_, m.category() == Model::kMods);
    const float alpha = ease(open) * enter, pw = std::min(440 * u_, place.w), rowH = 44 * u_, header = 70 * u_;
    const int rows = int(m.menu().size());
    const float ph = std::min(header + float(rows) * rowH + 14 * u_, place.h);
    const Rect panel{place.x + place.w - pw + (1.f - (open < 1.f ? ease(open) : open)) * 60.f * u_, place.y, pw, ph};
    add_hit({panel, -1, -1, -1, true});
    fill_round_rect(c, panel, 16 * u_, rgb(10, 7, 8), 0.9f * alpha);
    glass_panel(c, panel, 16 * u_, u_, alpha, accent_);
    const float opened = still_ ? 10.f : float(s.time - panel_opened_);
    const float x = panel.x + 24 * u_, tpx = 26 * u_;
    cascade_text(c, fonts_.title, ellipsize(fonts_.title, upper(m.menu_title()), tpx, pw - 48 * u_), tpx, x, panel.y + 24 * u_ + fonts_.title.ascent(tpx), 0.6f * u_, 0,
                 alpha, kInk, rgb(208, 200, 200), opened - 0.04f);
    line(c, x, panel.y + header - 8 * u_, x + (pw - 48 * u_) * ease(clamp01(opened / 0.4f)), panel.y + header - 8 * u_, 1.6f * u_, accent_, 0.8f * alpha);
    const float top = panel.y + header, view = ph - header - 8 * u_, content = float(rows) * rowH;
    const float scroll = std::clamp(m.menu_choice_at() * rowH - (view - rowH) * 0.5f, 0.f, std::max(0.f, content - view));
    c.set_clip({panel.x, top, pw, view});
    draw_selection(c, {panel.x + 10 * u_, top + m.menu_choice_at() * rowH - scroll + 2 * u_, pw - 20 * u_, rowH - 4 * u_}, alpha, s.time, still_, 10.f, press_amount(true));
    for (int i = 0; i < rows; ++i) {
        const float ry = top + float(i) * rowH - scroll;
        const float t0 = std::max(ry, top), t1 = std::min(ry + rowH, top + view);
        if (t1 <= t0) continue;
        add_hit({{panel.x, t0, pw, t1 - t0}, -1, -1, i, true});
        const MenuEntry& e = m.menu()[size_t(i)];
        const float focus = std::max(0.f, 1.f - std::fabs(float(i) - m.menu_choice_at()));
        const float deal = still_ ? 1.f : clamp01((opened - 0.05f - 0.035f * float(std::min(i, 12))) / 0.26f), rx = (1.f - ease_back(deal)) * 26.f * u_;
        const Color col = e.danger ? rgb(255, 150, 152) : kInk;
        const float a = alpha * ease(deal) * (e.locked ? 0.45f : 0.82f + 0.18f * focus), base = ry + rowH * 0.5f + fonts_.ui.ascent(16 * u_) * 0.36f;
        if (e.look == 1) fill_circle(c, x + 12 * u_ + rx, ry + rowH * 0.5f, 9 * u_, named_colour(e.label), a);
        else draw_icon(c, e.icon, x + 12 * u_ + rx, ry + rowH * 0.5f, 21 * u_, col, a);
        float room = pw - 48 * u_ - 38 * u_;
        if (!e.value.empty()) {
            const float w = fonts_.body.width(e.value, 13.5f * u_);
            fonts_.body.draw(c, e.value, 13.5f * u_, panel.x + pw - 24 * u_ - w, base, kWarm, a);
            room -= w + 12 * u_;
        }
        fonts_.ui.draw(c, ellipsize(fonts_.ui, e.label, 16 * u_, room), 16 * u_, x + 38 * u_ + rx, base, col, a);
    }
    c.reset_clip();
    if (content > view + 1) {
        const float len = view * view / content;
        fill_round_rect(c, {panel.x + pw - 8 * u_, top + scroll / content * view, 3 * u_, len}, 1.5f * u_, kInk, 0.3f * alpha);
    }
}

}  // namespace nativetm::launcher
