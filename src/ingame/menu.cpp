#include "menu.h"

#include <algorithm>
#include <iterator>

namespace nativetm::ingame {

namespace {
const std::vector<const char*> kPicture = {"scale", "anti-aliasing", "look", "widescreen",
                                           "filter", "fullscreen", "vsync", "smoothing"};
const std::vector<const char*> kSound = {"volume", "music", "effects"};
const std::vector<const char*> kNone = {};
const std::vector<std::string> kMain = {"Resume", "Picture", "Sound", "Controls", "Quit to launcher"};
const std::vector<std::string> kQuit = {"Quit to launcher", "Keep playing"};
// The Controls page: the keyboard's keys in pairs of buttons (bit numbers,
// see pad_map.h), then the pad and the menu.
const int kPairs[][2] = {{4, 6}, {7, 5}, {14, 13}, {15, 12}, {10, 11}, {8, 9}, {3, 0}, {1, 2}};
std::vector<std::string> controls_rows(const PadBindings& b) {
    std::vector<std::string> out;
    PadBindings usual;
    pad_bindings_default(&usual);
    for (const auto& p : kPairs) {
        if (b.key[p[0]] < 0 && b.key[p[1]] < 0) continue;  // the stick clicks, unless given keys
        out.push_back(std::string(pad_button_title(p[0])) + ": " + pad_key_name(b.key[p[0]]) + "     " +
                      pad_button_title(p[1]) + ": " + pad_key_name(b.key[p[1]]));
    }
    const bool pad_usual = std::equal(std::begin(b.pad), std::end(b.pad), std::begin(usual.pad));
    out.push_back(pad_usual ? "A controller works as it is labelled" : "A controller uses the buttons you set in the launcher");
    out.push_back("Escape, the Home button, or Start and Select: this menu");
    return out;
}
}  // namespace

Menu::Menu(bool online) : online_(online), model_(false) {}

void Menu::set(const std::string& key, const std::string& value) {
    if (key == "keys" || key == "pad-buttons") model_.load(key + "=" + value + "\n");
    for (const auto* list : {&kPicture, &kSound})
        for (const char* k : *list) {
            if (key != k) continue;
            const auto& o = model_.option(k);
            for (size_t i = 0; i < o.choices.size(); ++i)
                if (o.choices[i].second == value) model_.set_option(k, int(i));
        }
    ++serial_;
}

void Menu::go(Page p, int row) {
    page_ = p;
    selected_ = row;
    ++serial_;
}

void Menu::open() {
    open_ = true;
    go(Page::main, 0);
}

void Menu::close() {
    open_ = false;
    ++serial_;
}

const std::vector<const char*>& Menu::keys() const {
    if (page_ == Page::picture) return kPicture;
    if (page_ == Page::sound) return kSound;
    return kNone;
}

std::string Menu::title() const {
    switch (page_) {
    case Page::picture: return "Picture";
    case Page::sound: return "Sound";
    case Page::controls: return "Controls";
    case Page::quit: return online_ ? "Leave the match?" : "Quit to the launcher?";
    default: return online_ ? "Menu" : "Paused";
    }
}

std::vector<std::string> Menu::rows() const {
    if (page_ == Page::main) return kMain;
    if (page_ == Page::quit) return kQuit;
    if (page_ == Page::controls) return controls_rows(model_.bindings());
    std::vector<std::string> out;
    for (const char* k : keys()) out.push_back(model_.option(k).title);
    return out;
}

std::string Menu::value_text(int row) const {
    const auto& k = keys();
    if (row < 0 || size_t(row) >= k.size()) return "";
    const auto& o = model_.option(k[size_t(row)]);
    return o.choices[size_t(o.value)].first;
}

std::vector<std::string> Menu::notes() const {
    std::vector<std::string> out;
    if (online_ && page_ == Page::main) out.push_back("Online: the match keeps going while this menu is open.");
    if (page_ == Page::quit)
        out.push_back(online_ ? "The match counts as left." : "Anything not saved in the game is lost.");
    if (page_ == Page::picture) out.push_back("Resolution, Anti-aliasing and Look take full effect next time you start the game.");
    return out;
}

std::string Menu::about() const {
    const auto& k = keys();
    if (size_t(selected_) >= k.size()) return "";
    return model_.option(k[size_t(selected_)]).about;
}

Event Menu::input(In in) {
    Event e;
    if (!open_) return e;
    const int n = int(rows().size());
    switch (in) {
    case In::up:
        if (selectable() && selected_ > 0) go(page_, selected_ - 1);
        break;
    case In::down:
        if (selectable() && selected_ + 1 < n) go(page_, selected_ + 1);
        break;
    case In::left:
    case In::right:
    case In::confirm: {
        if (page_ == Page::main) {
            if (in != In::confirm) break;
            if (selected_ == 0) {
                close();
                e.kind = Event::closed;
            } else if (selected_ == 1) {
                go(Page::picture, 0);
            } else if (selected_ == 2) {
                go(Page::sound, 0);
            } else if (selected_ == 3) {
                go(Page::controls, 0);
            } else {
                go(Page::quit, 1);
            }
            break;
        }
        if (page_ == Page::quit) {
            if (in != In::confirm) {
                go(page_, in == In::left ? 0 : 1);
            } else if (selected_ == 0) {
                close();
                e.kind = Event::quit;
            } else {
                go(Page::main, 4);
            }
            break;
        }
        const auto& k = keys();
        if (k.empty()) break;
        const char* key = k[size_t(selected_)];
        const auto& o = model_.option(key);
        const int count = int(o.choices.size());
        int v = o.value;
        if (in == In::left) v = std::max(0, v - 1);
        else if (in == In::right) v = std::min(count - 1, v + 1);
        else v = (v + 1) % count;
        if (v == o.value) break;
        model_.set_option(key, v);
        ++serial_;
        e.kind = Event::changed;
        e.key = key;
        e.value = model_.option(key).choices[size_t(v)].second;
        break;
    }
    case In::back:
        if (page_ == Page::main) {
            close();
            e.kind = Event::closed;
        } else {
            const int row = page_ == Page::picture ? 1 : page_ == Page::sound ? 2 : page_ == Page::controls ? 3 : 4;
            go(Page::main, row);
        }
        break;
    }
    return e;
}

}  // namespace nativetm::ingame
