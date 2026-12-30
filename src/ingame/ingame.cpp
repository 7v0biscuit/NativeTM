#include "ingame.h"

#include <cstring>
#include <memory>

#include "menu.h"

using nativetm::ingame::Event;
using nativetm::ingame::In;
using nativetm::ingame::Menu;

namespace {
std::unique_ptr<Menu> g_menu;

Menu& menu() {
    if (!g_menu) g_menu = std::make_unique<Menu>(false);
    return *g_menu;
}

void copy(char* out, size_t cap, const std::string& s) {
    if (!out || cap == 0) return;
    const size_t n = s.size() < cap - 1 ? s.size() : cap - 1;
    std::memcpy(out, s.data(), n);
    out[n] = 0;
}
}  // namespace

extern "C" {

void ingame_start(int online) { g_menu = std::make_unique<Menu>(online != 0); }
void ingame_set(const char* key, const char* value) { menu().set(key ? key : "", value ? value : ""); }
void ingame_open(void) { menu().open(); }
int ingame_is_open(void) { return menu().is_open() ? 1 : 0; }

int ingame_input(int in, char* key, size_t key_cap, char* value, size_t value_cap) {
    static const In map[] = {In::up, In::down, In::left, In::right, In::confirm, In::back};
    if (in < 0 || in > INGAME_BACK) return INGAME_NONE;
    const Event e = menu().input(map[in]);
    switch (e.kind) {
    case Event::closed: return INGAME_CLOSED;
    case Event::quit: return INGAME_QUIT;
    case Event::changed:
        copy(key, key_cap, e.key);
        copy(value, value_cap, e.value);
        return INGAME_CHANGED;
    default: return INGAME_NONE;
    }
}

uint32_t ingame_serial(void) { return menu().serial(); }
void ingame_draw(uint32_t* argb, int w, int h) { menu().draw(argb, w, h); }
}
