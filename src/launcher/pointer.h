// What the mouse does in the menu.
//
// Only the wheel scrolls: up and down move one row, like the arrow keys.
// Moving the mouse never moves the selection, so a pointer resting on or
// passing over the bar, a list or a side panel doesn't scroll anything.
// Clicks still work: a left click on a row picks it and a second click
// presses it; a right click opens the row's options menu, or goes back.
#pragma once

#include "model.h"
#include "scene.h"

namespace nativetm::launcher {

enum class Pointer { move, left, right, wheel_up, wheel_down };

// The topmost hit area under (x, y): choices and items are drawn over the
// open panel's own area, so they win.
inline const Hit* hit_at(const std::vector<Hit>& hits, float x, float y) {
    const Hit* hit = nullptr;
    for (const Hit& h : hits)
        if (x >= h.area.x && y >= h.area.y && x < h.area.x + h.area.w && y < h.area.y + h.area.h) {
            if (!hit || h.choice >= 0 || h.number >= 0 || (hit->panel && hit->choice < 0 && !h.panel)) hit = &h;
        }
    return hit;
}

// Hands one mouse event to the menu. hit is what is under the pointer
// (nullptr for nothing, and ignored for the wheel and for moves).
inline Request pointer(Model& m, Pointer p, const Hit* hit) {
    switch (p) {
    case Pointer::move: return {};
    case Pointer::wheel_up: return m.input(Input::up);
    case Pointer::wheel_down: return m.input(Input::down);
    case Pointer::right:
        // A right click on an item opens its options menu, as the triangle
        // button does; anywhere else it goes back.
        if (m.panel() == Model::Panel::none && hit && !hit->panel && hit->item >= 0) {
            m.point(hit->category, hit->item);
            if (m.has_menu()) return m.input(Input::options);
            return {};
        }
        return m.input(Input::back);
    case Pointer::left:
        if (hit && hit->choice >= 0 && m.panel() == Model::Panel::menu) return m.press_menu(hit->choice);
        if (hit && hit->choice >= 0) return m.press_choice(hit->choice);
        if (hit && hit->number >= 0) return m.press_number(hit->number, hit->steps);
        if (hit && hit->panel) return {};
        if (m.panel() != Model::Panel::none) return m.input(Input::back);
        if (hit && hit->tab >= 0) {
            m.set_tab(hit->category, hit->tab);
            return {};
        }
        if (hit) return m.press(hit->category, hit->item);
        return {};
    }
    return {};
}

}  // namespace nativetm::launcher
