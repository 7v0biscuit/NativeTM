// Where each corner of a frame was a step earlier, and carrying it on.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "../testing.h"
#include "gpu.h"
#include "motion.h"

namespace {
PredShape tri(int x, int y, uint16_t texpage = 0x10, uint8_t u = 0) {
    PredShape p;
    std::memset(&p, 0, sizeof p);
    p.kind = PRED_TRI;
    p.s.texpage = texpage;
    p.s.flags = GPU_TEXTURED;
    for (int i = 0; i < 3; ++i) {
        p.v[i].x = p.v[i].exact_x = (x + 10 * i) * 16;
        p.v[i].y = p.v[i].exact_y = y * 16;
        p.v[i].u = uint8_t(u + i);
    }
    return p;
}

struct Found {
    std::vector<PredMotion> m;
    PredCamera camera;
};

Found find(const std::vector<PredShape>& prev, const std::vector<PredShape>& cur, const Found* before = nullptr, float shown = -1.0f) {
    Found f;
    f.m.resize(cur.size());
    PredFrame p{};
    p.shapes = prev.data();
    p.count = int(prev.size());
    if (before) p.motion = before->m.data(), p.camera = before->camera;
    motion_find(&p, cur.data(), int(cur.size()), shown, f.m.data(), &f.camera);
    return f;
}

PredShape moved(const PredShape& s, const PredMotion& m, float t) {
    PredShape out;
    motion_move(&s, &m, t, &out);
    return out;
}

// A model point seen by a camera at (cx, 100, cz) looking along z, turned by
// `turn` to the side. Screen centre 160, 120; 300 pixels from the eye.
struct Eye {
    double cx, cz, turn;
};
uint32_t point_of(double x, double y, double z) { return uint32_t(int(x) * 73856093 ^ int(y) * 19349663 ^ int(z) * 83492791) | 0x80000000u; }

GpuVertex seen(const Eye& e, double x, double y, double z, uint32_t point) {
    const double dx = x - e.cx, dz = z - e.cz, c = std::cos(e.turn), s = std::sin(e.turn);
    const double vx = dx * c - dz * s, vz = dx * s + dz * c, vy = y - 100;
    GpuVertex v;
    std::memset(&v, 0, sizeof v);
    v.exact_x = v.x = int(std::lround((160 + vx * 300 / vz) * 16));
    v.exact_y = v.y = int(std::lround((120 + vy * 300 / vz) * 16));
    v.depth = float(vz);
    v.point = point;
    return v;
}

PredShape face(const Eye& e, const double at[3][3], uint8_t u, bool own_points = true) {
    PredShape p;
    std::memset(&p, 0, sizeof p);
    p.kind = PRED_TRI;
    p.s.texpage = 0x10;
    p.s.flags = GPU_TEXTURED;
    for (int i = 0; i < 3; ++i) {
        p.v[i] = seen(e, at[i][0], at[i][1], at[i][2], own_points ? point_of(at[i][0], at[i][1], at[i][2]) : 0x80000001u + uint32_t(i));
        p.v[i].u = uint8_t(u + i);
    }
    return p;
}

// Walls of different looks to both sides, and a floor of 20 equal tiles that
// are one model drawn over and over: the same texture and the same points.
std::vector<PredShape> street(const Eye& e) {
    std::vector<PredShape> s;
    for (int i = 0; i < 24; ++i) {
        const double x = i % 2 ? 900 : -900, z = 400 + 150 * i;
        const double at[3][3] = {{x, 100, z}, {x, -200, z}, {x, 100, z + 150}};
        s.push_back(face(e, at, uint8_t(10 * i)));
    }
    for (int i = 0; i < 20; ++i) {
        const double z = 300 + 60 * i;
        const double at[3][3] = {{-100, 180, z}, {100, 180, z}, {-100, 180, z + 60}};
        s.push_back(face(e, at, 250, false));
    }
    return s;
}

double furthest(const PredShape& a, const PredShape& b) {
    double d = 0;
    for (int i = 0; i < 3; ++i) d = std::fmax(d, std::hypot(a.v[i].x - b.v[i].x, a.v[i].y - b.v[i].y) / 16);
    return d;
}
}  // namespace

TEST(matches_the_same_shapes_in_order) {
    const auto f = find({tri(0, 0, 0x10, 0), tri(50, 0, 0x10, 8), tri(90, 0, 0x11, 0)}, {tri(2, 0, 0x10, 0), tri(52, 0, 0x10, 8), tri(92, 0, 0x11, 0)});
    for (int i = 0; i < 3; ++i) CHECK_EQ(f.m[size_t(i)].match, i);
}

TEST(a_new_shape_has_no_match_and_the_rest_still_line_up) {
    const auto f = find({tri(0, 0, 0x10, 0), tri(90, 0, 0x11, 0)}, {tri(2, 0, 0x10, 0), tri(40, 40, 0x12, 4), tri(92, 0, 0x11, 0)});
    CHECK_EQ(f.m[0].match, 0);
    CHECK_EQ(f.m[1].match, -1);
    CHECK_EQ(f.m[2].match, 1);
    CHECK_EQ(moved(tri(40, 40), f.m[1], 0.5f).v[0].x, 40 * 16);  // it stays where it is
}

TEST(different_textures_never_match) {
    const auto f = find({tri(0, 0, 0x10, 0)}, {tri(0, 0, 0x14, 0), tri(0, 0, 0x10, 5)});
    CHECK_EQ(f.m[0].match, -1);
    CHECK_EQ(f.m[1].match, -1);
}

TEST(repeated_tiles_match_their_nearest_counterpart) {
    std::vector<PredShape> prev, cur;
    for (int i = 0; i < 6; ++i) prev.push_back(tri(40 * i, 0)), cur.push_back(tri(40 * i - 4, 0));
    const auto f = find(prev, cur);
    for (int i = 0; i < 6; ++i) CHECK_EQ(f.m[size_t(i)].match, i);
}

TEST(shapes_match_when_their_drawing_order_changes) {
    std::vector<PredShape> prev(200), cur(200);
    for (int i = 0; i < 200; ++i) {
        prev[size_t(i)] = tri(i, 0, uint16_t(0x10 + i % 8), uint8_t(i / 8 * 3));
        cur[size_t(199 - i)] = tri(i + 1, 0, uint16_t(0x10 + i % 8), uint8_t(i / 8 * 3));
    }
    const auto f = find(prev, cur);
    for (int i = 0; i < 200; ++i) CHECK_EQ(f.m[size_t(199 - i)].match, i);
}

TEST(flat_colour_shapes_match_even_when_their_shading_changes) {
    PredShape a = tri(0, 0), b = tri(4, 0);
    a.s.flags = b.s.flags = GPU_GOURAUD;
    b.v[0].r = 200;
    CHECK_EQ(find({a}, {b}).m[0].match, 0);
}

TEST(a_shape_moves_on_along_its_motion) {
    const PredShape cur = tri(20, 24);
    const auto f = find({tri(10, 20)}, {cur});  // +10, +4 pixels a step
    CHECK_EQ(moved(cur, f.m[0], 0.5f).v[0].x, 25 * 16);
    CHECK_EQ(moved(cur, f.m[0], 0.5f).v[0].y, 26 * 16);
    CHECK_EQ(moved(cur, f.m[0], 0.5f).v[2].x, 45 * 16);
    CHECK_EQ(moved(cur, f.m[0], 0.0f).v[0].x, 20 * 16);
    CHECK_EQ(moved(cur, f.m[0], 3.0f).v[0].x, 30 * 16);  // never more than one step ahead
}

TEST(a_jump_is_a_cut_not_motion) {
    const PredShape cur = tri(60, 0);
    CHECK_EQ(moved(cur, find({tri(0, 0)}, {cur}).m[0], 0.5f).v[0].x, 60 * 16);
}

TEST(rectangles_move_by_their_corner) {
    PredShape prev;
    std::memset(&prev, 0, sizeof prev);
    prev.kind = PRED_RECT;
    prev.x = 100;
    prev.y = 50;
    prev.w = prev.h = 16;
    PredShape cur = prev;
    cur.x = 104;
    cur.y = 48;
    const PredShape out = moved(cur, find({prev}, {cur}).m[0], 0.5f);
    CHECK_EQ(out.x, 106);
    CHECK_EQ(out.y, 47);
    CHECK_EQ(out.w, 16);
}

TEST(equal_tiles_pair_up_at_any_speed) {
    // 45 a step over tiles 60 long: each is nearer to where its neighbour was.
    const auto prev = street({0, 0, 0}), cur = street({0, 45, 0});
    const auto f = find(prev, cur);
    CHECK(f.camera.ok);
    for (size_t i = 0; i < cur.size(); ++i) CHECK_EQ(f.m[i].match, int(i));
}

TEST(scenery_is_carried_on_through_space) {
    // Forward and slightly turning. What is near moves far more than 48 pixels
    // a step, and what is right at the camera a little off its curve.
    const Eye a{0, 0, 0}, b{0, 100, 0.01}, c{0, 200, 0.02};
    const auto prev = street(a), cur = street(b), next = street(c);
    const auto f = find(prev, cur);
    double most = 0, went = 0;
    for (size_t i = 0; i < cur.size(); ++i) {
        most = std::fmax(most, furthest(moved(cur[i], f.m[i], 1.0f), next[i]));
        went = std::fmax(went, furthest(cur[i], next[i]));
    }
    CHECK(went > 100);
    CHECK(most < 8);
}

TEST(what_comes_into_view_moves_with_the_scenery) {
    const Eye a{0, 0, 0}, b{0, 40, 0}, c{0, 80, 0};
    const double at[3][3] = {{200, 100, 700}, {200, -50, 700}, {350, 100, 700}};
    auto cur = street(b);
    cur.push_back(face(b, at, 77));
    const auto f = find(street(a), cur);
    CHECK_EQ(f.m.back().match, -1);
    CHECK(furthest(moved(cur.back(), f.m.back(), 1.0f), face(c, at, 77)) < 1);
}

TEST(a_new_face_of_a_moving_car_moves_with_the_car) {
    // The camera stands still; the car drives to the right, 30 a step.
    const Eye e{0, 0, 0};
    const auto car = [&](double x, bool door) {
        auto s = street(e);
        const double side[3][3] = {{x, 100, 600}, {x + 80, 100, 600}, {x, 40, 600}}, door_at[3][3] = {{x + 80, 100, 600}, {x + 80, 40, 600}, {x, 40, 600}};
        PredShape p = face(e, side, 60), q = face(e, door_at, 90);
        for (int i = 0; i < 3; ++i) p.v[i].point = 0x80000100u + uint32_t(i), q.v[i].point = i == 0 ? 0x80000101u : i == 2 ? 0x80000102u : 0x80000103u;
        s.push_back(p);
        if (door) s.push_back(q);
        return s;
    };
    const auto cur = car(30, true), next = car(60, true);
    const auto f = find(car(0, false), cur);
    CHECK_EQ(f.m.back().match, -1);
    CHECK(furthest(moved(cur.back(), f.m.back(), 1.0f), next.back()) < 1);
}

TEST(joined_corners_stay_joined) {
    // The same place and the same model point: one answer, whichever shape asks.
    const Eye a{0, 0, 0}, b{5, 60, 0.02};
    auto cur = street(b);
    const double at[3][3] = {{-900, 100, 400}, {-900, -200, 400}, {-1200, 100, 400}};  // on the edge of the first wall
    cur.push_back(face(b, at, 200));
    const auto f = find(street(a), cur);
    for (const float t : {0.3f, 1.0f}) {
        const PredShape wall = moved(cur[0], f.m[0], t), fresh = moved(cur.back(), f.m.back(), t);
        for (int i = 0; i < 2; ++i) CHECK(std::abs(wall.v[i].x - fresh.v[i].x) <= 1 && std::abs(wall.v[i].y - fresh.v[i].y) <= 1);
    }
}

// A corner put half way along an edge when a road is split near the camera: the
// game works it out on the screen, so it has a place and no model point.
void unpoint(GpuVertex& v) {
    v.x = v.exact_x = v.exact_x / 16 * 16;
    v.y = v.exact_y = v.exact_y / 16 * 16;
    v.point = 0;
    v.depth = 0;
}

TEST(a_corner_without_a_point_goes_with_the_one_it_sits_on) {
    const Eye a{0, 0, 0}, b{0, 60, 0};
    const double big[3][3] = {{0, 180, 300}, {200, 180, 300}, {0, 180, 600}}, part[3][3] = {{-200, 180, 300}, {0, 180, 300}, {-200, 180, 240}};
    const auto view = [&](const Eye& e) {
        auto s = street(e);
        s.push_back(face(e, big, 60));
        s.push_back(face(e, part, 90));
        unpoint(s.back().v[1]);
        return s;
    };
    const auto cur = view(b);
    const auto f = find(view(a), cur);
    const size_t n = cur.size();
    for (const float t : {0.5f, 1.0f}) {
        const PredShape whole = moved(cur[n - 2], f.m[n - 2], t), piece = moved(cur[n - 1], f.m[n - 1], t);
        CHECK(std::abs(whole.v[0].x - piece.v[1].x) <= 20 && std::abs(whole.v[0].y - piece.v[1].y) <= 20);  // a pixel, as now
    }
}

TEST(a_newly_split_piece_does_not_take_a_far_tile_for_its_own) {
    // The only piece that looked like it a step ago is another tile's.
    const Eye a{0, 0, 0}, b{0, 60, 0}, c{0, 120, 0};
    const double far[3][3] = {{-150, 180, 900}, {0, 180, 900}, {-150, 180, 960}}, near[3][3] = {{-150, 180, 400}, {0, 180, 400}, {-150, 180, 460}};
    auto prev = street(a), cur = street(b);
    prev.push_back(face(a, far, 90, false));
    cur.push_back(face(b, near, 90, false));
    unpoint(prev.back().v[1]);
    unpoint(cur.back().v[1]);
    const PredShape out = moved(cur.back(), find(prev, cur).m.back(), 1.0f), real = face(c, near, 90, false);
    for (int i = 0; i < 3; i += 2) CHECK(std::hypot(out.v[i].x - real.v[i].x, out.v[i].y - real.v[i].y) < 2 * 16);
    CHECK(out.v[1].y > cur.back().v[1].y + 5 * 16);  // and the one between them isn't left behind
}

// Ground tiles, some with corners the game worked out by itself.
std::vector<PredShape> ground(const Eye& e, double bump = 0) {
    std::vector<PredShape> s;
    for (int i = 0; i < 80; ++i) {
        const double x = -300 + 75 * (i % 8), z = 400 + 80 * (i / 8);
        const double at[3][3] = {{x, 180 - bump * (i % 5), z}, {x + 75, 180, z}, {x, 180, z + 80}};
        s.push_back(face(e, at, 33));
        s.back().s.texpage = 0x18;
        if (i % 3) for (auto& v : s.back().v) unpoint(v);
    }
    return s;
}

TEST(flat_ground_gives_its_unknown_corners_a_depth) {
    const Eye a{0, 0, 0}, b{0, 60, 0.01}, c{0, 120, 0.02};
    auto prev = street(a), cur = street(b), next = street(c);
    const size_t n = cur.size();
    for (const PredShape& s : ground(a)) prev.push_back(s);
    for (const PredShape& s : ground(b)) cur.push_back(s);
    for (const PredShape& s : ground(c)) next.push_back(s);
    PredShape hud = tri(150, 200);
    cur.push_back(hud);
    prev.push_back(hud);
    motion_flat_ground(prev.data(), int(prev.size()));
    motion_flat_ground(cur.data(), int(cur.size()));
    CHECK_EQ(cur.back().v[0].point, 0u);  // another texture: not of the ground
    const auto f = find(prev, cur);
    double most = 0;
    for (size_t i = n; i + 1 < cur.size(); ++i) most = std::fmax(most, furthest(moved(cur[i], f.m[i], 1.0f), next[i]));
    CHECK(most < 6);
    CHECK(furthest(moved(hud, f.m.back(), 1.0f), hud) < 0.1);
}

TEST(ground_that_is_not_flat_stays_as_it_is) {
    auto s = ground({0, 0, 0}, 25);
    motion_flat_ground(s.data(), int(s.size()));
    CHECK_EQ(s[1].v[0].point, 0u);
}

TEST(the_scenery_is_not_mistaken_for_the_players_car) {
    // The car has several times as many pieces as the scenery in view, and
    // stands still on the screen. The camera's movement is the scenery's.
    const auto view = [&](const Eye& e, bool fresh) {
        auto s = street(e);
        for (int i = 0; i < 160; ++i) {
            const double x = -50 + 10 * (i % 10), y = 60 + 6 * (i / 10), z = 260 + 3 * (i % 7);
            const double at[3][3] = {{x, y, e.cz + z}, {x + 10, y, e.cz + z}, {x, y + 6, e.cz + z}};
            s.push_back(face(e, at, uint8_t(i)));
            s.back().s.texpage = 0x20;
            for (int k = 0; k < 3; ++k) s.back().v[k].point = 0x90000000u + uint32_t(3 * i + k);
        }
        const double at[3][3] = {{300, 100, 500}, {300, -50, 500}, {400, 100, 500}};
        if (fresh) s.push_back(face(e, at, 77));
        return s;
    };
    const auto cur = view({0, 50, 0}, true), next = view({0, 100, 0}, true);
    const auto f = find(view({0, 0, 0}, false), cur);
    CHECK(f.camera.ok);
    CHECK(furthest(moved(cur.back(), f.m.back(), 1.0f), next.back()) < 1);
    CHECK(furthest(moved(cur[60], f.m[60], 1.0f), next[60]) < 1);
}

TEST(a_correction_is_spread_over_the_next_step) {
    const PredShape a = tri(0, 0), b = tri(10, 0), c = tri(14, 0);  // 20 was expected
    const auto first = find({a}, {b});
    const auto second = find({b}, {c}, &first, 1.0f);
    CHECK_EQ(moved(c, second.m[0], 0.0f).v[0].x, 20 * 16);  // no jolt
    CHECK_EQ(moved(c, second.m[0], 0.5f).v[0].x, 19 * 16);  // 14 + 2, with half the 6 left
    CHECK_EQ(moved(c, second.m[0], 1.0f).v[0].x, 18 * 16);
    // Shown as it was, there is nothing to ease.
    CHECK_EQ(moved(c, find({b}, {c}, &first, -1.0f).m[0], 0.0f).v[0].x, 14 * 16);
    // The step came early: it was only half way.
    CHECK_EQ(moved(c, find({b}, {c}, &first, 0.5f).m[0], 0.0f).v[0].x, 15 * 16);
}

TEST(a_new_face_on_the_players_car_is_not_eased_like_scenery) {
    // The camera follows the car, so on the screen it stands still while the
    // scenery comes past. A face of it turns up: nothing about it was shown wrong.
    const auto view = [&](const Eye& e, bool fresh) {
        auto s = street(e);
        const double at[3][3] = {{-60, 150, e.cz + 280}, {60, 150, e.cz + 280}, {-60, 60, e.cz + 280}}, more[3][3] = {{60, 150, e.cz + 280}, {60, 60, e.cz + 280}, {-60, 60, e.cz + 280}};
        PredShape p = face(e, at, 60), q = face(e, more, 90);
        for (int i = 0; i < 3; ++i) p.v[i].point = 0x80000200u + uint32_t(i), q.v[i].point = i == 0 ? 0x80000201u : i == 2 ? 0x80000202u : 0x80000203u;
        if (fresh) s.push_back(q);
        s.push_back(p);
        return s;
    };
    const auto s0 = view({0, 0, 0}, false), s1 = view({0, 50, 0}, false), s2 = view({0, 100, 0}, true);
    const auto f1 = find(s0, s1);
    const auto f2 = find(s1, s2, &f1, 1.0f);
    for (size_t i = s2.size() - 2; i < s2.size(); ++i) CHECK(furthest(moved(s2[i], f2.m[i], 0.0f), s2[i]) < 0.5);
}

TEST(what_was_shown_standing_still_starts_from_there) {
    // New a step ago, so it stood still; now it's known to move.
    const PredShape b = tri(10, 0), c = tri(20, 0);
    const auto first = find({tri(200, 100, 0x33)}, {b});
    CHECK_EQ(first.m[0].match, -1);
    CHECK_EQ(moved(c, find({b}, {c}, &first, 1.0f).m[0], 0.0f).v[0].x, 10 * 16);
}

TEST(a_corner_drawn_at_the_limit_stays_on_its_side) {
    // The GTE can't say more than 1023: a corner further out is drawn there.
    const Eye a{0, 0, 0}, b{0, 40, 0};
    const double at[3][3] = {{100, 100, 400}, {100, -50, 400}, {800, 100, 160}};
    const auto view = [&](const Eye& e) {
        auto s = street(e);
        s.push_back(face(e, at, 60));
        for (auto& v : s.back().v) v.x = std::min(v.x, 1023 * 16);
        return s;
    };
    const auto cur = view(b);
    const auto f = find(view(a), cur);
    CHECK(cur.back().v[2].exact_x > 1500 * 16);
    for (const float t : {0.2f, 0.5f, 1.0f}) CHECK_EQ(moved(cur.back(), f.m.back(), t).v[2].x, 1023 * 16);
    // And what was shown there isn't taken for an error.
    const auto g = find(cur, view({0, 60, 0}), &f, 1.0f);
    CHECK(std::fabs(g.m.back().off_x[2]) < 16);
}

TEST(digits_do_not_slide_between_places) {
    const auto digit = [](int x, uint8_t glyph) {
        PredShape p;
        std::memset(&p, 0, sizeof p);
        p.kind = PRED_RECT;
        p.s.flags = GPU_TEXTURED;
        p.x = x, p.y = 200, p.w = 8, p.h = 12;
        p.v[0].u = uint8_t(glyph * 8);
        return p;
    };
    // 150, then 151: the new 1 isn't the old one on its way.
    const std::vector<PredShape> before = {digit(26, 0), digit(18, 5), digit(10, 1)}, now = {digit(26, 1), digit(18, 5), digit(10, 1)};
    const auto still = find(before, before), f = find(before, now, &still, 1.0f);
    for (size_t i = 0; i < 3; ++i) CHECK_EQ(moved(now[i], f.m[i], 0.9f).x, now[i].x);
    // 15, then 51.
    const std::vector<PredShape> swapped = {digit(18, 1), digit(10, 5)}, first = {digit(18, 5), digit(10, 1)};
    const auto rest = find(first, first), g = find(first, swapped, &rest, 1.0f);
    for (size_t i = 0; i < 2; ++i) CHECK_EQ(moved(swapped[i], g.m[i], 0.9f).x, swapped[i].x);
}

TEST(a_sprite_that_keeps_moving_moves) {
    PredShape a;
    std::memset(&a, 0, sizeof a);
    a.kind = PRED_RECT;
    a.x = 100, a.y = 50, a.w = a.h = 16;
    PredShape b = a, c = a;
    b.x = 120;
    c.x = 140;
    const auto f = find({a}, {b});
    const auto g = find({b}, {c}, &f, 1.0f);
    CHECK_EQ(moved(c, g.m[0], 1.0f).x, 160);
}

TEST(what_the_camera_passes_goes_off_at_the_side) {
    // A post to the left: a step from now it is beside the camera or behind.
    for (const double step : {30.0, 55.0, 80.0}) {
        const Eye a{0, 0, 0}, b{0, step, 0};
        const double at[3][3] = {{-60, 100, step + 70}, {-60, -50, step + 70}, {-60, 100, step + 95}};
        const auto view = [&](const Eye& e) {
            auto s = street(e);
            s.push_back(face(e, at, 60));
            return s;
        };
        const auto cur = view(b);
        const auto f = find(view(a), cur);
        int32_t last[3] = {cur.back().v[0].x, cur.back().v[1].x, cur.back().v[2].x};
        for (const float t : {0.25f, 0.5f, 0.75f, 1.0f}) {
            const PredShape m = moved(cur.back(), f.m.back(), t);
            for (int i = 0; i < 3; ++i) {
                CHECK(m.v[i].x <= last[i]);
                last[i] = m.v[i].x;
            }
        }
    }
}

TEST(a_wheel_is_not_mistaken_for_the_other) {
    // The same model twice on the player's car. The face of the left one goes
    // out of view as that of the right one comes into it.
    const auto view = [&](const Eye& e, double x) {
        auto s = street(e);
        const auto part = [&](double px, double py, uint8_t u, uint32_t point) {
            const double at[3][3] = {{px, py, e.cz + 280}, {px + 20, py, e.cz + 280}, {px, py + 20, e.cz + 280}};
            PredShape p = face(e, at, u);
            p.s.texpage = 0x30;
            for (int i = 0; i < 3; ++i) p.v[i].point = point + uint32_t(i);
            s.push_back(p);
        };
        part(-10, 90, 5, 0x80000500u);  // the body
        part(-10, 120, 8, 0x80000510u);
        part(x, 150, 11, 0x80000520u);
        return s;
    };
    const auto s1 = view({0, 0, 0}, -30), s2 = view({0, 50, 0}, 14);
    const auto f = find(s1, s2);
    CHECK_EQ(f.m.back().match, -1);
    CHECK(furthest(moved(s2.back(), f.m.back(), 1.0f), s2.back()) < 0.5);  // it goes with the body
}

TEST(an_unknown_corner_is_not_flung_across_the_screen) {
    // A wall beside a camera backing off: one corner is thousands of pixels out
    // to the left and rushing in, the other two are behind the eye and drawn at the
    // edge of what can be drawn.
    const double at[3][3] = {{-400, 100, 80}, {-400, -50, 60}, {-400, 100, 40}};
    const auto view = [&](const Eye& e) {
        auto s = street(e);
        s.push_back(face(e, at, 60));
        for (int i = 0; i < 3; ++i) {
            GpuVertex& v = s.back().v[i];
            v.x = -1024 * 16;
            if (i > 0) v.point = 0, v.depth = 0, v.exact_x = v.x, v.exact_y = v.y;
        }
        return s;
    };
    const auto cur = view({0, 0, 0});
    const auto f = find(view({0, 40, 0}), cur);
    for (const float t : {0.3f, 0.6f, 1.0f})
        for (int i = 1; i < 3; ++i) CHECK_EQ(moved(cur.back(), f.m.back(), t).v[i].x, -1024 * 16);
    CHECK(std::abs(moved(cur.back(), f.m.back(), 1.0f).v[0].x + 840 * 16) < 32);  // the known one is really there by then
}

// A wheel of eight triangles seen from the side, turned by `angle`.
std::vector<PredShape> with_wheel(const Eye& e, double x, double angle) {
    auto s = street(e);
    const double z = e.cz + 400;
    const auto rim = [&](int i) { return std::array<double, 2>{x + 30 * std::cos(angle + i * 0.785398), 150 + 30 * std::sin(angle + i * 0.785398)}; };
    for (int i = 0; i < 8; ++i) {
        const auto a = rim(i), b = rim(i + 1);
        const double at[3][3] = {{x, 150, z}, {a[0], a[1], z}, {b[0], b[1], z}};
        PredShape p = face(e, at, uint8_t(20 * i));
        p.s.texpage = 0x31;
        p.v[0].point = 0x80000700u;
        p.v[1].point = 0x80000701u + uint32_t(i);
        p.v[2].point = 0x80000701u + uint32_t((i + 1) % 8);
        s.push_back(p);
    }
    return s;
}
// The furthest its rim gets from its middle, and how far the middle moved.
std::array<double, 2> wheel_at(const std::vector<PredShape>& cur, const Found& f, float t) {
    double far = 0, moved_by = 0;
    for (size_t i = cur.size() - 8; i < cur.size(); ++i) {
        const PredShape m = moved(cur[i], f.m[i], t);
        for (int c = 1; c < 3; ++c) far = std::max(far, std::hypot(m.v[c].x - m.v[0].x, m.v[c].y - m.v[0].y) / 16.0);
        moved_by = (m.v[0].x - cur[i].v[0].x) / 16.0;
    }
    return {far, moved_by};
}

TEST(a_fast_wheel_is_not_flung_apart) {
    for (const double turn : {0.7, 1.2, 2.0, 3.0}) {
        const auto s1 = with_wheel({0, 0, 0}, 40, 0), s2 = with_wheel({0, 30, 0}, 50, turn);
        const auto f = find(s1, s2);
        const auto now = wheel_at(s2, f, 0), then = wheel_at(s2, f, 1);
        CHECK(then[0] < now[0] * 1.05);
        CHECK(std::fabs(then[1] - 7.5) < 0.5);  // it still goes with the car
    }
}

TEST(one_wrong_piece_does_not_carry_the_rest_away) {
    // The car's body: eight pieces that hardly turn, and one taken for a piece
    // of something else that looked the same, far behind it.
    auto s1 = with_wheel({0, 0, 0}, 40, 0);
    const auto s2 = with_wheel({0, 30, 0}, 40, 0.05), s3 = with_wheel({0, 60, 0}, 40, 0.10);
    for (auto& v : s1[s1.size() - 8].v) v.depth = 4000;
    const auto f = find(s1, s2);
    for (size_t i = s2.size() - 8; i < s2.size(); ++i) CHECK(furthest(moved(s2[i], f.m[i], 1.0f), s3[i]) < 1.5);
}

TEST(a_slow_wheel_turns) {
    const auto s1 = with_wheel({0, 0, 0}, 40, 0), s2 = with_wheel({0, 30, 0}, 40, 0.2), s3 = with_wheel({0, 60, 0}, 40, 0.4);
    CHECK(furthest(moved(s2.back(), find(s1, s2).m.back(), 1.0f), s3.back()) < 1.5);
}

TEST(flat_pieces_that_meet_stay_together) {
    // Two halves of a square on the screen: one is found again further away.
    PredShape a = tri(100, 100, 0x10, 5), b = tri(100, 100, 0x10, 60);
    b.v[2].x = b.v[2].exact_x = 130 * 16;
    b.v[2].y = b.v[2].exact_y = 130 * 16;
    PredShape was_a = a, was_b = b;
    for (int i = 0; i < 3; ++i) {
        was_a.v[i].x = was_a.v[i].exact_x -= 2 * 16;
        was_b.v[i].y = was_b.v[i].exact_y -= 4 * 16;
    }
    const auto f = find({was_a, was_b}, {a, b});
    const PredShape ma = moved(a, f.m[0], 1.0f), mb = moved(b, f.m[1], 1.0f);
    for (int i = 0; i < 2; ++i) {
        CHECK_EQ(ma.v[i].x, mb.v[i].x);
        CHECK_EQ(ma.v[i].y, mb.v[i].y);
    }
}

TEST(a_flat_piece_that_spins_is_not_flung) {
    // Part of a tyre the game drew itself, half a turn on.
    PredShape a = tri(100, 100), b = a;
    const int at[3][2] = {{0, 0}, {15, 0}, {0, 15}};
    for (int i = 0; i < 3; ++i) {
        a.v[i].x = a.v[i].exact_x = (100 - at[i][0]) * 16;
        a.v[i].y = a.v[i].exact_y = (100 - at[i][1]) * 16;
        b.v[i].x = b.v[i].exact_x = (100 + at[i][0]) * 16;
        b.v[i].y = b.v[i].exact_y = (100 + at[i][1]) * 16;
    }
    CHECK(furthest(moved(b, find({a}, {b}).m[0], 1.0f), b) < 0.5);
}

TEST(nothing_before_means_nothing_moves) {
    const PredShape cur = tri(20, 24);
    const auto f = find({}, {cur});
    CHECK_EQ(moved(cur, f.m[0], 1.0f).v[1].x, 30 * 16);
}

int main() { return run_all_tests(); }
