#include "model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace nativetm::launcher {

namespace {

// Each setting gets its own small picture, the way the XMB gives each row one.
Icon setting_icon(const char* key) {
    struct Pair { const char* key; Icon icon; };
    static const Pair pairs[] = {
        {"renderer", Icon::monitor},     {"scale", Icon::resolution},   {"widescreen", Icon::widescreen},
        {"filter", Icon::pixels},        {"fullscreen", Icon::fullscreen}, {"frame-limit", Icon::gauge},
        {"smoothing", Icon::motion},     {"late-input", Icon::gauge},
        {"cpu-speed", Icon::chip},       {"true-colour", Icon::colour}, {"precise-vertices", Icon::vertices},
        {"motion", Icon::motion},
    };
    for (const Pair& p : pairs)
        if (std::strcmp(key, p.key) == 0) return p.icon;
    return Icon::option;
}

std::string file_name(const std::string& path) {
    const size_t cut = path.find_last_of("/\\");
    return cut == std::string::npos ? path : path.substr(cut + 1);
}

bool same_text(const std::string& a, const char* b) {
    const size_t n = std::strlen(b);
    if (a.size() != n) return false;
    for (size_t i = 0; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x = char(x - 32);
        if (y >= 'a' && y <= 'z') y = char(y - 32);
        if (x != y) return false;
    }
    return true;
}

float approach(float at, float target, double dt, bool snap, float rate = 13.f) {
    if (snap) return target;
    const float k = 1.f - float(std::exp(-dt * rate));
    const float next = at + (target - at) * k;
    return std::fabs(target - next) < 0.0005f ? target : next;
}

// A spring with a little give, for things that move from place to place.
// It starts off quickly (a target change gives it a push, so a key press shows
// on the very next frame), carries its speed into the next press, overshoots
// a touch and settles, the way a hand moves rather than a machine.
void spring(float& at, float& vel, float& aim, float target, double dt, bool snap, float stiff = 22.f,
            float damping = 0.70f, float push = 7.5f) {
    if (snap) {
        at = aim = target;
        vel = 0;
        return;
    }
    if (target != aim) {
        vel += (target - aim) * push;
        aim = target;
    }
    // A few small steps keep it steady when a frame runs long.
    const float step = float(std::min(dt, 0.1)) / 4.f;
    for (int i = 0; i < 4; ++i) {
        const float acc = stiff * stiff * (target - at) - 2.f * damping * stiff * vel;
        vel += acc * step;
        at += vel * step;
    }
    if (std::fabs(target - at) < 0.0005f && std::fabs(vel) < 0.01f) {
        at = target;
        vel = 0;
    }
}

}  // namespace

Model::Model(bool windows) {
    categories_ = {{Icon::wheel, "Games"}, {Icon::sliders, "Settings"}, {Icon::gauge, "Mods"},
                   {Icon::memcard, "Saves"}, {Icon::globe, "Online"}, {Icon::gear, "System"}};
    games_ = {
        {"SCUS_943.04", "tm1", "Twisted Metal", "1", "", false},
        {"SCUS_943.06", "tm2", "Twisted Metal 2", "2", "", false},
        {"SCUS_942.49", "tm3", "Twisted Metal III", "III", "", false},
        {"SCUS_945.60", "tm4", "Twisted Metal 4", "4", "", false},
        {"SCUS_946.42", "smallbrawl", "Twisted Metal: Small Brawl", "SB", "", false},
    };
    const std::vector<std::pair<std::string, std::string>> on_off = {{"Off", "off"}, {"On", "on"}};
    std::vector<std::pair<std::string, std::string>> renderers = {{"Automatic", "auto"}};
    if (windows) renderers.push_back({"Direct3D 12", "dx12"});
    renderers.push_back({"Vulkan", "vulkan"});
    renderers.push_back({"Software", "software"});
    std::vector<std::pair<std::string, std::string>> scales, speeds;
    for (int i = 1; i <= 8; ++i) {
        scales.push_back({std::to_string(i) + "\xC3\x97  (" + std::to_string(320 * i) + "\xC3\x97" +
                              std::to_string(240 * i) + ")",
                          std::to_string(i)});
        speeds.push_back({std::to_string(i) + "\xC3\x97 the console", std::to_string(i)});
    }
    const std::vector<std::pair<std::string, std::string>> tri = {{"Automatic", "auto"}, {"On", "on"}, {"Off", "off"}};
    options_ = {
        {"renderer", "Renderer", "What draws the game. Automatic picks the first that works.", "--renderer",
         renderers, 0, 0, false},
        {"scale", "Resolution", "Internal resolution as a multiple of the console's.", "--scale", scales, 3, 3, false},
        {"widescreen", "Widescreen", "The 3D view at a true 16:9, with more of the arena on both sides.",
         "--widescreen", on_off, 0, 0, false},
        {"filter", "Picture scaling", "How the picture is stretched to fit the window.", "--filter",
         {{"Sharp pixels", "nearest"}, {"Smooth", "bilinear"}}, 0, 0, false},
        {"fullscreen", "Full screen", "Open the game full screen.", "--fullscreen", on_off, 0, 0, true},
        {"frame-limit", "Frame limit", "Run at the console's 60 frames a second.", "--frame-limit",
         {{"On", "on"}, {"Off, as fast as possible", "off"}}, 0, 0, false},
        {"smoothing", "Frame smoothing",
         "Fills the frames between game updates for smooth motion on high refresh screens, with no added delay.",
         "--smoothing", {{"Predict ahead", "predict"}, {"Off", "off"}}, 0, 0, false},
        {"late-input", "Low-latency input",
         "Reads the controller as late as possible, just before the game needs it, so presses show up sooner.",
         "--late-input", {{"On", "on"}, {"Off", "off"}}, 0, 0, false},
        {"cpu-speed", "CPU speed", "Runs busy scenes faster so they keep up. Waits keep their timing.",
         "--cpu-speed", speeds, 3, 3, false},
        {"true-colour", "True colour", "Full 8-bit colour instead of the console's 5 bits.", "--true-colour", tri,
         0, 0, false},
        {"precise-vertices", "Precise vertices", "Stops polygons wobbling as they move.", "--precise-vertices",
         tri, 0, 0, false},
        {"motion", "Background motion", "How much the launcher's background moves.", "",
         {{"Full", "full"}, {"Reduced", "reduced"}}, 0, 0, false},
        {"rebuild", "Rebuild games", "Recompile a game from its disc the next time it starts.", "",
         {{"Only when needed", "auto"}, {"On next start", "next"}}, 0, 0, false},
        {"updates", "Updates", "Checks GitHub for a newer NativeTM each time the menu opens.", "",
         {{"Ask first", "ask"}, {"Install automatically", "auto"}, {"Off", "off"}}, 0, 0, false},
    };
    tab_.assign(categories_.size(), 0);
    item_.assign(categories_.size(), 0);
    item_at_.assign(categories_.size(), 0.f);
    item_vel_.assign(categories_.size(), 0.f);
    item_aim_.assign(categories_.size(), 0.f);
}

int Model::option_index(const char* key) const {
    for (size_t i = 0; i < options_.size(); ++i)
        if (std::strcmp(options_[i].key, key) == 0) return int(i);
    return 0;
}

void Model::set_option(const char* key, int value) {
    Option& o = options_[size_t(option_index(key))];
    value = std::clamp(value, 0, int(o.choices.size()) - 1);
    if (o.value != value) dirty_ = true;
    o.value = value;
}

std::vector<Item> Model::items(int category) const {
    std::vector<Item> out;
    auto option_item = [&](int index, Icon icon) {
        const Option& o = options_[size_t(index)];
        out.push_back({icon, o.title, o.choices[size_t(o.value)].first + "  \xC2\xB7  " + o.about, Action::option,
                       index});
    };
    switch (category) {
    case 0:
        for (size_t g = 0; g < games_.size(); ++g) {
            const GameSlot& s = games_[g];
            std::string detail = s.disc.empty()   ? "Needs your disc image before it can play"
                                 : s.disc_found ? "Ready  \xC2\xB7  " + file_name(s.disc)
                                                : "Can't find the disc image  \xC2\xB7  choose it again";
            out.push_back({Icon::play, s.title, detail, Action::play, int(g)});
        }
        if (const int ready = ready_count(); ready >= 2)
            out.push_back({Icon::dice, "Surprise me",
                           "Can't decide? Let NativeTM pick one of your " + std::to_string(ready) + " ready games",
                           Action::surprise, 0});
        out.push_back({Icon::disc, "Add a disc image", "Pick a .cue, .bin or .iso and NativeTM works out which game it is",
                       Action::add_disc, 0});
        break;
    case kSettings: {
        static const std::vector<const char*> keys[] = {
            {"renderer", "scale", "widescreen", "filter", "fullscreen", "true-colour", "precise-vertices"},
            {"frame-limit", "smoothing", "late-input", "cpu-speed"},
            {},
            {"motion", "updates", "rebuild"}};
        const int t = tab_[kSettings];
        for (const char* key : keys[t]) option_item(option_index(key), setting_icon(key));
        if (t == 2) {
            out.push_back({Icon::keyboard, "Keyboard", "Arrow keys drive  \xC2\xB7  Z X A S for the face buttons",
                           Action::info, int(InfoKind::keyboard)});
            out.push_back({Icon::gamepad, "Gamepad", "Any controller SDL knows, matched by button position", Action::info,
                           int(InfoKind::gamepad)});
        } else if (t == 3) {
            const int n = changed_count();
            out.push_back({Icon::reset, "Reset all settings",
                           n == 0   ? std::string("Everything is as it came")
                           : n == 1 ? std::string("1 setting is changed from its default")
                                    : std::to_string(n) + " settings are changed from their defaults",
                           Action::reset_settings, 0});
        }
        break;
    }
    case kMods: {
        const int g = tab_[kMods];
        const GameSlot& slot = games_[size_t(g)];
        if (garage_game() < 0) {
            out.push_back({Icon::disc, "Add this game's disc", std::string(slot.title) + " is read from your own disc image",
                           Action::change_disc, g});
            break;
        }
        const bool read = garage_.game == g;
        const auto count = [&](size_t n, const char* one, const char* many, const char* none) {
            return !read ? std::string("Reading") : n == 0 ? std::string(none) : n == 1 ? std::string("1 ") + one
                                                                                      : std::to_string(n) + " " + many;
        };
        out.push_back({Icon::sliders, "Numbers", count(size_t(garage_.numbers_changed), "changed", "changed", "All as on the disc"),
                       Action::edit_stats, g});
        out.push_back({Icon::folder, "Replaced files", count(garage_.files.size(), "file", "files", "None"), Action::open_mods,
                       g * 2 + 1});
        out.push_back({Icon::chip, "Code mods", count(garage_.code.size(), "mod", "mods", "None"), Action::open_mods, g * 2});
        if (!read) break;
        if (garage_.imports) {
            size_t n = 0;
            for (const GarageRow& r : garage_.rows) n += !r.from.empty();
            out.push_back({Icon::disc, "Import vehicles", n == 0 ? std::string("From the other games, as many as you like")
                                                                 : count(n, "from another game", "from the other games", ""),
                           Action::show_mods, -1});
        }
        static const char* const drives[] = {"nobody drives it", "player 1 drives it", "player 2 drives it", "the computer drives it"};
        for (const GarageRow& r : garage_.rows)
            if (!r.from.empty())
                out.push_back({Icon::wheel, r.name, "From " + r.from + " \xC2\xB7 " + drives[r.driver & 3] +
                                                (r.changed ? " \xC2\xB7 " + std::to_string(r.changed) + (r.changed == 1 ? " number changed" : " numbers changed") : std::string()),
                               Action::vehicle, g});
            else
            out.push_back({Icon::wheel, r.name,
                           std::string(slot.title) + (r.changed == 0   ? std::string(" \xC2\xB7 as on the disc")
                                                      : r.changed == 1 ? std::string(" \xC2\xB7 1 number changed")
                                                                       : " \xC2\xB7 " + std::to_string(r.changed) + " numbers changed"),
                           Action::vehicle, g});
        break;
    }
    case 3: {
        // One row per game that has a disc or a save, the way the XMB lists saved data.
        bool any = false;
        for (size_t g = 0; g < games_.size(); ++g) {
            const GameSlot& s = games_[g];
            if (s.disc.empty() && s.cards == 0) continue;
            any = true;
            out.push_back({Icon::memcard, s.title, saves_text(int(g)), Action::open_folder, int(Folder::memcards)});
        }
        if (!any)
            out.push_back({Icon::memcard, "Memory cards", "Nothing saved yet. Each game gets two memory cards of its own.",
                           Action::open_folder, int(Folder::memcards)});
        out.push_back({Icon::folder, "Game data", "Built games, captured code and the compiler's cache",
                       Action::open_folder, int(Folder::data)});
        break;
    }
    case 4: {
        if (!online_.available) {
            out.push_back({Icon::globe, "Online isn't available in this build",
                           "Official releases come with the NativeTM server set up", Action::none, 0});
            break;
        }
        const auto open = [&](size_t g) { return g < online_.ranked_open.size() && online_.ranked_open[g]; };
        const int t = tab_[kOnline];
        if (t < 2 && !online_.signed_in) {
            out.push_back({Icon::person, "Sign in with Discord", "Opens your browser; NativeTM never sees your password",
                           Action::online_sign_in, 0});
            out.push_back({Icon::person, "Sign in with GitHub", "Opens your browser; NativeTM never sees your password",
                           Action::online_sign_in, 1});
            break;
        }
        if (t == 0) {
            int can = 0, all = 0;
            for (size_t g = 0; g < games_.size(); ++g) {
                all += open(g);
                can += open(g) && !games_[g].disc.empty() && games_[g].disc_found;
            }
            Item it{Icon::play, "Find a ranked match", "", Action::none, 0};
            if (!all) it.detail = "Ranked isn't open yet";
            else if (!can) it.detail = "Needs the disc image of at least one game";
            else {
                it.detail = "A random game on a random level; you pick the car";
                it.action = Action::online_ranked;
            }
            out.push_back(it);
        } else if (t == 1) {
            out.push_back({Icon::person, "Profile",
                           online_.summary.empty() ? std::string("Your level, ratings, badges and recent matches")
                                                   : online_.summary,
                           Action::online_profile, 0});
            out.push_back({Icon::power, "Sign out", "Your account stays; sign in again any time", Action::online_sign_out, 0});
        } else {
            out.push_back({Icon::trophy, "Level", "Everyone by XP", Action::online_leaderboard, -1});
            out.push_back({Icon::trophy, "Ranked", "This season's ratings", Action::online_leaderboard, 0});
        }
        break;
    }
    default:
        if (!update_tag_.empty()) {
            const long long mb = (update_bytes_ + (1 << 19)) >> 20;
            out.push_back({Icon::reset, "Update to " + update_tag_,
                           (mb > 0 ? "Downloads " + std::to_string(mb) + " MB, then restarts. "
                                   : std::string("Downloads it, then restarts. ")) +
                               "Games and saves stay as they are",
                           Action::update, 0});
        }
        out.push_back({Icon::chip, "Check the compiler", "Builds a tiny test program to make sure games will build",
                       Action::self_test, 0});
        out.push_back({Icon::info, "About NativeTM", "Twisted Metal, recompiled to run natively", Action::info,
                       int(InfoKind::about)});
        out.push_back({Icon::power, "Quit", "Close NativeTM for now", Action::quit, 0});
        break;
    }
    return out;
}

void Model::clamp_items() {
    for (size_t c = 0; c < categories_.size(); ++c) {
        const int n = int(items(int(c)).size());
        item_[c] = std::clamp(item_[c], 0, std::max(0, n - 1));
    }
}

Request Model::activate(const Item& it) {
    switch (it.action) {
    case Action::option:
        panel_ = Panel::options;
        panel_option_ = it.arg;
        panel_choice_ = options_[size_t(it.arg)].value;
        panel_choice_at_ = panel_choice_aim_ = float(panel_choice_);
        panel_choice_vel_ = 0;
        panel_open_ = 0;
        return {};
    case Action::reset_settings:
        open_reset_menu();
        return {};
    case Action::surprise: {
        const int g = surprise_pick();
        if (g < 0) return {};
        return {Action::surprise, g};
    }
    case Action::info:
        open_info(InfoKind(it.arg));
        return {};
    case Action::vehicle:
    case Action::show_mods:
        open_menu(it);
        return {};
    default:
        return {it.action, it.arg};
    }
}

bool Model::has_menu() const {
    if (panel_ != Panel::none) return false;
    const std::vector<Item> list = items(category_);
    const int it = item_[size_t(category_)];
    if (it < 0 || it >= int(list.size())) return false;
    return list[size_t(it)].action == Action::play || list[size_t(it)].action == Action::option ||
           list[size_t(it)].action == Action::vehicle;
}

void Model::open_menu(const Item& it) {
    menu_.clear();
    if (it.action == Action::play) {
        const GameSlot& g = games_[size_t(it.arg)];
        menu_title_ = g.title;
        menu_.push_back({Icon::play, g.disc_found ? "Play" : "Find its disc and play", {Action::play, it.arg}});
        menu_.push_back({Icon::disc, g.disc.empty() ? "Choose its disc image" : "Choose another disc image",
                         {Action::change_disc, it.arg}});
        if (g.disc_found) menu_.push_back({Icon::folder, "Show its disc in the folder", {Action::show_disc, it.arg}});
        menu_.push_back({Icon::memcard, "Memory cards", {Action::open_folder, int(Folder::memcards)}});
        if (!g.disc.empty())
            menu_.push_back({Icon::remove, "Remove its disc from the list", {Action::forget_disc, it.arg}, true});
    } else if (it.action == Action::option) {
        const Option& o = options_[size_t(it.arg)];
        menu_title_ = o.title;
        menu_.push_back({Icon::more, "Change", {Action::option, it.arg}});
        if (changed(o))
            menu_.push_back({Icon::reset, "Back to " + o.choices[size_t(o.def)].first, {Action::reset_option, it.arg},
                             true});
    } else if (it.action == Action::vehicle) {
        const int v = garage_vehicle();
        if (v < 0) return;
        const GarageRow& r = garage_.rows[size_t(v)];
        menu_title_ = it.title;
        if (!r.from.empty()) {
            static const char* const who[] = {"Nobody drives it", "Player 1 drives it", "Player 2 drives it", "The computer drives it"};
            for (int d : {1, 2, 3, 0})
                if (d != r.driver) menu_.push_back({d ? Icon::wheel : Icon::back, who[d], {Action::drive_import, d}});
        } else if (!garage_.imports_to.empty()) {
            menu_.push_back({Icon::play, "Drive it in " + garage_.imports_to, {Action::import_vehicle, it.arg}});
        }
        if (!r.special.empty() && !garage_.specials.empty())
            menu_.push_back({Icon::more, "Special: " + r.special, {Action::choose_special, it.arg}});
        if (r.numbers > 0) menu_.push_back({Icon::sliders, "Change its numbers", {Action::tune_vehicle, it.arg}});
        if (r.bio) menu_.push_back({Icon::person, "Read about the driver", {Action::vehicle_bio, it.arg}});
        if (r.sounds) menu_.push_back({Icon::play, "Play its sounds", {Action::vehicle_sound, it.arg}});
        menu_.push_back({Icon::folder, "Save its model, textures and sounds", {Action::save_vehicle, it.arg}});
        if (!r.from.empty()) menu_.push_back({Icon::remove, "Take it out of the game", {Action::remove_import, it.arg}, true});
    } else if (it.action == Action::choose_special) {
        const int v = garage_vehicle();
        if (v < 0) return;
        menu_title_ = "Its special";
        const GarageRow& r = garage_.rows[size_t(v)];
        for (size_t k = 0; k < garage_.specials.size(); ++k)
            if (garage_.specials[k] != r.special) menu_.push_back({Icon::more, garage_.specials[k], {Action::import_special, int(k)}});
        if (r.special_chosen) menu_.push_back({Icon::reset, "Back to the nearest to its own", {Action::import_special, -1}});
    } else if (it.action == Action::show_mods) {
        menu_title_ = "Import from";
        for (size_t g = 0; g < games_.size(); ++g)
            if (int(g) != tab_[kMods] && games_[g].disc_found)
                menu_.push_back({Icon::disc, games_[g].title, {Action::show_mods, int(g)}});
        if (menu_.empty()) menu_.push_back({Icon::back, "Add another game's disc first", {Action::none, 0}});
    } else {
        return;
    }
    panel_ = Panel::menu;
    menu_choice_ = 0;
    menu_choice_at_ = menu_choice_aim_ = menu_choice_vel_ = 0;
    panel_open_ = 0;
}

void Model::open_reset_menu() {
    const int n = changed_count();
    menu_title_ = "Reset all settings";
    menu_.clear();
    menu_.push_back({Icon::reset,
                     n == 0   ? std::string("Reset every setting")
                     : n == 1 ? std::string("Reset the 1 changed setting")
                              : "Reset the " + std::to_string(n) + " changed settings",
                     {Action::reset_settings, 0}, true});
    menu_.push_back({Icon::back, "Leave them as they are", {Action::none, 0}});
    panel_ = Panel::menu;
    menu_choice_ = n == 0 ? 1 : 0;
    menu_choice_at_ = menu_choice_aim_ = float(menu_choice_);
    menu_choice_vel_ = 0;
    panel_open_ = 0;
}

Request Model::menu_confirm() {
    if (menu_choice_ < 0 || menu_choice_ >= int(menu_.size())) {
        panel_ = Panel::none;
        return {};
    }
    const Request r = menu_[size_t(menu_choice_)].request;
    if (r.action == Action::vehicle_sound) return r;  // stays open, for the next one
    panel_ = Panel::none;
    switch (r.action) {
    case Action::option: return activate({Icon::option, "", "", Action::option, r.arg});
    case Action::tune_vehicle:
        panel_ = Panel::tune;
        tune_row_ = 0;
        return {};
    case Action::choose_special:
        open_menu({Icon::more, "", "", Action::choose_special, r.arg});
        return {};
    case Action::show_mods:
        set_tab(kMods, r.arg);
        return {};
    case Action::forget_disc: {
        GameSlot& g = games_[size_t(r.arg)];
        if (!g.disc.empty()) dirty_ = true;
        g.disc.clear();
        g.disc_found = false;
        return {};
    }
    case Action::reset_option: {
        Option& o = options_[size_t(r.arg)];
        set_option(o.key, o.def);
        return {};
    }
    case Action::reset_settings:
        for (Option& o : options_) set_option(o.key, o.def);
        return {};
    default: return r;
    }
}

int Model::changed_count() const {
    int n = 0;
    for (const Option& o : options_) n += changed(o) ? 1 : 0;
    return n;
}

namespace {

// Moves an index for the list keys, keeping it inside [0, n).
int step_index(int at, int n, Input in) {
    if (n <= 0) return 0;
    switch (in) {
    case Input::up: at -= 1; break;
    case Input::down: at += 1; break;
    case Input::page_up: at -= 5; break;
    case Input::page_down: at += 5; break;
    case Input::first: at = 0; break;
    case Input::last: at = n - 1; break;
    default: break;
    }
    return std::clamp(at, 0, n - 1);
}

bool is_list_key(Input in) {
    return in == Input::up || in == Input::down || in == Input::page_up || in == Input::page_down ||
           in == Input::first || in == Input::last;
}

}  // namespace

Request Model::input(Input in) {
    garage_hover_ = -1;  // keys take over from the mouse
    if (in == Input::confirm) ++presses_;
    if (panel_ == Panel::menu) {
        if (is_list_key(in)) menu_choice_ = step_index(menu_choice_, int(menu_.size()), in);
        else if (in == Input::confirm) return menu_confirm();
        else if (in == Input::back || in == Input::left || in == Input::options) panel_ = Panel::none;
        return {};
    }
    if (panel_ == Panel::tune) {
        const int v = garage_vehicle(), n = v < 0 ? 0 : garage_.rows[size_t(v)].numbers;
        switch (in) {
        case Input::left: return {Action::change_number, -1};
        case Input::right: return {Action::change_number, 1};
        case Input::prev_tab: return {Action::change_number, -10};
        case Input::next_tab: return {Action::change_number, 10};
        case Input::options: return {Action::reset_number, 0};
        case Input::back:
        case Input::confirm: panel_ = Panel::none; break;
        default: tune_row_ = step_index(tune_row_, n, in); break;
        }
        return {};
    }
    if (panel_ == Panel::options) {
        const Option& o = options_[size_t(panel_option_)];
        const int n = int(o.choices.size());
        if (is_list_key(in)) {
            panel_choice_ = step_index(panel_choice_, n, in);
            return {};
        }
        switch (in) {
        case Input::confirm:
            set_option(o.key, panel_choice_);
            panel_ = Panel::none;
            break;
        case Input::back:
        case Input::options:
        case Input::left: panel_ = Panel::none; break;
        default: break;
        }
        return {};
    }
    if (panel_ == Panel::info) {
        // The Keyboard and Gamepad pages let the player try their keys and
        // buttons, so only Back or the options button closes them.
        if (panel_info_ == InfoKind::lobby) {
            // Leaving a lobby is a real step, so only Back does it.
            if (in != Input::back) return {};
            panel_ = Panel::none;
            return {Action::online_leave, 0};
        }
        const bool trying = panel_info_ == InfoKind::keyboard || panel_info_ == InfoKind::gamepad;
        if (in == Input::back || in == Input::options || (!trying && (in == Input::confirm || in == Input::left)))
            panel_ = Panel::none;
        return {};
    }
    const int nc = int(categories_.size());
    const std::vector<Item> list = items(category_);
    int& it = item_[size_t(category_)];
    if (is_list_key(in)) {
        it = step_index(it, int(list.size()), in);
        return {};
    }
    switch (in) {
    case Input::left: category_ = std::max(0, category_ - 1); break;
    case Input::right: category_ = std::min(nc - 1, category_ + 1); break;
    case Input::confirm:
        if (it >= 0 && it < int(list.size())) return activate(list[size_t(it)]);
        break;
    case Input::options:
        if (it >= 0 && it < int(list.size())) open_menu(list[size_t(it)]);
        break;
    case Input::prev_tab:
    case Input::next_tab:
        if (tabs(category_).empty()) it = step_index(it, int(list.size()), in == Input::prev_tab ? Input::page_up : Input::page_down);
        else set_tab(category_, tab_[size_t(category_)] + (in == Input::next_tab ? 1 : -1));
        break;
    case Input::back: it = 0; break;
    default: break;
    }
    return {};
}

void Model::point(int category, int item) {
    if (panel_ != Panel::none) return;
    if (category < 0 || category >= int(categories_.size())) return;
    category_ = category;
    if (item >= 0) item_[size_t(category)] = std::clamp(item, 0, int(items(category).size()) - 1);
}

Request Model::press(int category, int item) {
    if (panel_ != Panel::none) return {};
    if (category < 0 || category >= int(categories_.size())) return {};
    const bool same = category == category_ && (item < 0 || item == item_[size_t(category)]);
    point(category, item);
    if (item < 0 || !same) return {};
    ++presses_;
    const std::vector<Item> list = items(category);
    return activate(list[size_t(item_[size_t(category)])]);
}

Request Model::press_number(int row, int steps) {
    const int v = garage_vehicle();
    if (panel_ == Panel::none && v >= 0 && row >= 0 && row < garage_.rows[size_t(v)].numbers) {
        item_[size_t(kMods)] = v + mod_rows();  // the one shown is the one changed
        garage_hover_ = -1;
        panel_ = Panel::tune;
        tune_row_ = row;
        return {};
    }
    if (panel_ != Panel::tune || v < 0 || row < 0 || row >= garage_.rows[size_t(v)].numbers) return {};
    const bool same = row == tune_row_;
    tune_row_ = row;
    return same ? Request{Action::change_number, steps} : Request{};
}

void Model::point_choice(int choice) {
    if (panel_ != Panel::options) return;
    const int n = int(options_[size_t(panel_option_)].choices.size());
    if (choice >= 0 && choice < n) panel_choice_ = choice;
}

void Model::point_menu(int entry) {
    if (panel_ == Panel::menu && entry >= 0 && entry < int(menu_.size())) menu_choice_ = entry;
}

Request Model::press_menu(int entry) {
    ++presses_;
    if (panel_ != Panel::menu) return {};
    point_menu(entry);
    return input(Input::confirm);
}

Request Model::press_choice(int choice) {
    ++presses_;
    if (panel_ != Panel::options) return {};
    point_choice(choice);
    return input(Input::confirm);
}

void Model::update(double dt, bool reduce) {
    if (!mods_tab_set_)
        for (int g = 0; g < int(games_.size()); ++g)
            if (games_[size_t(g)].disc_found) { set_tab(kMods, g); break; }
    clamp_items();
    spring(category_at_, category_vel_, category_aim_, float(category_), dt, reduce, 20.f, 0.72f);
    for (size_t c = 0; c < categories_.size(); ++c)
        spring(item_at_[c], item_vel_[c], item_aim_[c], float(item_[c]), dt, reduce);
    // The side panel's choices are short hops: stiffer, with less give.
    spring(panel_choice_at_, panel_choice_vel_, panel_choice_aim_, float(panel_choice_), dt, reduce, 26.f, 0.8f, 5.f);
    spring(menu_choice_at_, menu_choice_vel_, menu_choice_aim_, float(menu_choice_), dt, reduce, 26.f, 0.8f, 5.f);
    // The panel swings in on a spring, just past its place and back; it
    // closes with a plain quick fade.
    if (panel_ == Panel::none || panel_ == Panel::tune) {  // tuning happens on the card itself
        panel_open_ = approach(panel_open_, 0.f, dt, reduce, 16.f);
        panel_open_vel_ = 0;
        panel_open_aim_ = panel_open_;
    } else {
        spring(panel_open_, panel_open_vel_, panel_open_aim_, 1.f, dt, reduce, 30.f, 0.62f, 4.f);
    }
}

void Model::record_play(int game, long long seconds) {
    if (game < 0 || game >= int(games_.size())) return;
    GameSlot& g = games_[size_t(game)];
    g.last_played = now_;
    g.play_secs += std::max(0LL, seconds);
    dirty_ = true;
    session_game_ = game;
    session_secs_ = std::max(0LL, seconds);
    ++sessions_;
}

std::vector<std::string> Model::welcome_back() const {
    if (session_game_ < 0) return {};
    const GameSlot& g = games_[size_t(session_game_)];
    const std::string title = g.title;
    if (session_secs_ < 60) return {"Back already?", title + " closed after less than a minute"};
    std::vector<std::string> out{"Welcome back", duration(session_secs_) + " of " + title + " this time"};
    if (g.play_secs >= session_secs_ + 60) out.back() += "  \xC2\xB7  " + duration(g.play_secs) + " in all";
    if (session_secs_ >= 2 * 3600) out.push_back("That was a long one. Good moment to stretch.");
    return out;
}

int Model::ready_count() const {
    int n = 0;
    for (const GameSlot& g : games_) n += g.disc_found ? 1 : 0;
    return n;
}

int Model::surprise_pick() const {
    std::vector<int> ready;
    const int recent = recent_game();
    for (size_t g = 0; g < games_.size(); ++g)
        if (games_[g].disc_found && (int(g) != recent || ready_count() == 1)) ready.push_back(int(g));
    if (ready.empty()) return -1;
    uint64_t h = uint64_t(now_) * 0x9E3779B97F4A7C15ull + uint64_t(presses_) * 0xBF58476D1CE4E5B9ull;
    h ^= h >> 31;
    h *= 0x94D049BB133111EBull;
    h ^= h >> 29;
    return ready[size_t(h % ready.size())];
}

std::vector<unsigned> line_buttons(const std::string& label) {
    using namespace button;
    if (label == "D-pad") return {left, up, down, right};
    if (label == "Cross") return {cross};
    if (label == "Circle") return {circle};
    if (label == "Square") return {square};
    if (label == "Triangle") return {triangle};
    if (label == "L1  /  R1") return {l1, r1};
    if (label == "L2  /  R2") return {l2, r2};
    if (label == "L3  /  R3") return {l3, r3};
    if (label == "Start") return {start};
    if (label == "Select") return {select};
    return {};
}

std::string Model::ago(long long now, long long then) {
    const long long d = std::max(0LL, now - then);
    auto n = [](long long v, const char* one, const char* many) {
        return v == 1 ? std::string("1 ") + one + " ago" : std::to_string(v) + " " + many + " ago";
    };
    if (d < 90) return "just now";
    if (d < 3600) return n(std::max(1LL, d / 60), "minute", "minutes");
    if (d < 86400) return n(d / 3600, "hour", "hours");
    if (d < 2 * 86400) return "yesterday";
    if (d < 30 * 86400) return n(d / 86400, "day", "days");
    if (d < 365 * 86400) return n(d / (30 * 86400), "month", "months");
    return n(d / (365 * 86400), "year", "years");
}

std::string Model::duration(long long secs) {
    secs = std::max(0LL, secs);
    const long long h = secs / 3600, m = (secs % 3600) / 60;
    if (h == 0) return std::to_string(std::max(1LL, m)) + " min";
    return m == 0 ? std::to_string(h) + " h" : std::to_string(h) + " h " + std::to_string(m) + " min";
}

std::string Model::played_text(int game) const {
    const GameSlot& g = games_[size_t(game)];
    if (g.last_played == 0) return "Not played yet";
    std::string out = "Played " + ago(now_, g.last_played);
    if (g.play_secs >= 60) out += "  \xC2\xB7  " + duration(g.play_secs) + " in all";
    return out;
}

int Model::recent_game() const {
    int best = -1;
    for (size_t g = 0; g < games_.size(); ++g)
        if (games_[g].last_played > 0 && (best < 0 || games_[g].last_played > games_[size_t(best)].last_played))
            best = int(g);
    return best;
}

void Model::select_recent() {
    const int g = recent_game();
    if (g < 0) return;
    category_ = 0;
    item_[0] = g;
    // Start there rather than sliding down to it.
    item_at_[0] = item_aim_[0] = float(g);
    item_vel_[0] = 0;
    category_at_ = category_aim_ = 0;
    category_vel_ = 0;
}

std::string Model::welcome(float hour) const {
    std::string hello;
    if (hour >= 0) {
        hello = hour < 4.5f    ? "Still up? "
                : hour < 12.f  ? "Good morning. "
                : hour < 17.f  ? "Good afternoon. "
                : hour < 22.5f ? "Good evening. "
                               : "Late one tonight? ";
    }
    const int g = recent_game();
    if (g >= 0) {
        const GameSlot& s = games_[size_t(g)];
        if (!s.disc.empty() && !s.disc_found)
            return hello + s.title + " can't find its disc. Choose it again to keep playing.";
        const long long d = std::max(0LL, now_ - s.last_played);
        if (d < 90) return hello + "You were just playing " + s.title + ".";
        return hello + "You last played " + s.title + " " + ago(now_, s.last_played) + ".";
    }
    int ready = 0, first = -1;
    for (size_t i = 0; i < games_.size(); ++i)
        if (games_[i].disc_found) {
            ++ready;
            if (first < 0) first = int(i);
        }
    if (ready == 1) return hello + games_[size_t(first)].title + " is set up and ready to go.";
    if (ready > 1) return hello + std::to_string(ready) + " games are set up and ready to go.";
    return hello + "Add one of your Twisted Metal discs to start playing.";
}

std::vector<std::string> Model::footer_lines(float hour) const {
    std::vector<std::string> out{welcome(hour)};
    const int g = recent_game();
    if (g >= 0 && games_[size_t(g)].disc_found) {
        const GameSlot& s = games_[size_t(g)];
        if (s.play_secs >= 600) out.push_back(duration(s.play_secs) + " in " + s.title + " so far.");
        if (s.saved_at > 0) out.push_back(std::string(s.title) + " last saved its progress " + ago(now_, s.saved_at) + ".");
    }
    // A game that is set up but has never been played gets a mention.
    for (const GameSlot& s : games_)
        if (g >= 0 && s.disc_found && s.last_played == 0) {
            out.push_back(std::string(s.title) + " is set up and hasn't been played yet.");
            break;
        }
    return out;
}

std::string Model::saves_text(int game) const {
    const GameSlot& g = games_[size_t(game)];
    if (g.cards == 0) return "No saves yet";
    std::string out = g.cards == 1 ? "1 memory card" : std::to_string(g.cards) + " memory cards";
    if (g.saved_at > 0) out += "  \xC2\xB7  saved " + ago(now_, g.saved_at);
    return out;
}

const char* Model::info_title(InfoKind kind) {
    switch (kind) {
    case InfoKind::keyboard: return "Keyboard";
    case InfoKind::gamepad: return "Gamepad";
    default: return "About NativeTM";
    }
}

std::vector<InfoLine> online_lines(const std::vector<std::string>& printed) {
    std::vector<InfoLine> out;
    for (const std::string& p : printed) {
        if (p.size() < 3 || p.compare(0, 2, "  ") != 0) continue;
        const std::string text = p.substr(2);
        const size_t colon = text.find(": ");
        if (colon != std::string::npos && colon > 0 && colon <= 16)
            out.push_back({text.substr(0, colon), text.substr(colon + 2)});
        else
            out.push_back({"", text});
    }
    return out;
}

static std::string after(const std::string& s, const char* prefix) {
    const size_t n = std::strlen(prefix);
    return s.compare(0, n, prefix) == 0 ? s.substr(n) : std::string();
}

std::string ranked_text(const std::string& printed) { return after(printed, "[nativetm] ranked: "); }

std::string online_error(const std::string& printed) {
    std::string e = after(printed, "[nativetm] online: ");
    if (!e.empty()) e[0] = char(std::toupper(static_cast<unsigned char>(e[0])));
    return e;
}

void Model::open_info(InfoKind kind) {
    panel_ = Panel::info;
    panel_info_ = kind;
    panel_open_ = 0;
}

static int page_slot(InfoKind k) { return k == InfoKind::profile ? 0 : k == InfoKind::leaderboard ? 1 : 2; }

std::string Model::info_heading() const {
    return online_page(panel_info_) ? page_title_[page_slot(panel_info_)] : info_title(panel_info_);
}

void Model::set_online(const OnlineState& o) {
    online_ = o;
    clamp_items();
}

void Model::set_online_page(InfoKind kind, const std::string& title, std::vector<InfoLine> lines) {
    if (!online_page(kind)) return;
    page_title_[page_slot(kind)] = title;
    page_lines_[page_slot(kind)] = std::move(lines);
}

std::vector<InfoLine> Model::info(InfoKind kind) const {
    if (online_page(kind)) return page_lines_[page_slot(kind)];
    switch (kind) {
    case InfoKind::keyboard:
        return {{"D-pad", "Arrow keys"}, {"Cross", "Z"},       {"Circle", "X"},      {"Square", "A"},
                {"Triangle", "S"},       {"L1  /  R1", "Q  /  W"}, {"L2  /  R2", "1  /  2"}, {"Start", "Enter"},
                {"Select", "Right Shift"}};
    case InfoKind::gamepad:
        return {{"Cross", "Bottom face button"},
                {"Circle", "Right face button"},
                {"Square", "Left face button"},
                {"Triangle", "Top face button"},
                {"L1  /  R1", "Shoulder buttons"},
                {"L2  /  R2", "Triggers"},
                {"Start", "Start / Menu"},
                {"Select", "Back / View"},
                {"L3  /  R3", "Stick clicks"},
                {"Players", "First pad port 1, second port 2"}};
    default:
        return {{"Version", version_ == "dev" ? std::string("Development build") : version_},
                {"Games", "Twisted Metal, 2, III, 4 and Small Brawl (USA)"},
                {"How", "Your disc's code is recompiled to C and built on this PC"},
                {"Game data", "Never included: everything comes from your own disc"},
                {"Licence", "MIT for NativeTM's code; fonts under the SIL OFL"},
                {"Note", "An independent fan project, not affiliated with Sony"}};
    }
}

std::vector<std::string> Model::game_args() const {
    std::vector<std::string> out;
    for (const Option& o : options_) {
        if (!o.flag[0]) continue;
        const std::string& v = o.choices[size_t(o.value)].second;
        if (o.flag_only) {
            if (v == "on") out.push_back(o.flag);
            continue;
        }
        if (o.value == o.def || v == "auto") continue;
        out.push_back(o.flag);
        out.push_back(v);
    }
    return out;
}

bool Model::reduce_motion() const { return option("motion").value == 1; }
bool Model::rebuild_next() const { return option("rebuild").value == 1; }

bool Model::updates_automatic() const { return option("updates").value == 1; }

bool Model::updates_off() const { return option("updates").value == 2; }

void Model::set_update(const std::string& tag, long long bytes) {
    update_tag_ = tag;
    update_bytes_ = bytes;
    clamp_items();
}

void Model::set_window_place(const WindowPlace& w) {
    if (w.w < 320 || w.h < 180) return;
    if (window_.known && w.x == window_.x && w.y == window_.y && w.w == window_.w && w.h == window_.h &&
        w.full == window_.full)
        return;
    window_ = w;
    window_.known = true;
    dirty_ = true;
}

std::string Model::save() const {
    std::ostringstream out;
    out << "# NativeTM launcher settings\n";
    for (const Option& o : options_) out << o.key << '=' << o.choices[size_t(o.value)].second << '\n';
    for (const GameSlot& g : games_)
        if (!g.disc.empty()) out << "disc." << g.id << '=' << g.disc << '\n';
    for (const GameSlot& g : games_)
        if (g.last_played > 0) out << "played." << g.id << '=' << g.last_played << ',' << g.play_secs << '\n';
    if (window_.known)
        out << "window=" << window_.x << ',' << window_.y << ',' << window_.w << ',' << window_.h << ','
            << (window_.full ? 1 : 0) << '\n';
    return out.str();
}

void Model::load(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key.rfind("played.", 0) == 0) {
            for (GameSlot& g : games_) {
                if (key.substr(7) != g.id) continue;
                const size_t comma = value.find(',');
                g.last_played = std::atoll(value.substr(0, comma).c_str());
                g.play_secs = comma == std::string::npos ? 0 : std::atoll(value.substr(comma + 1).c_str());
            }
            continue;
        }
        if (key == "window") {
            int v[5] = {0, 0, 0, 0, 0};
            if (std::sscanf(value.c_str(), "%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5 && v[2] >= 320 &&
                v[3] >= 180) {
                window_.known = true;
                window_.x = v[0];
                window_.y = v[1];
                window_.w = v[2];
                window_.h = v[3];
                window_.full = v[4] != 0;
            }
            continue;
        }
        if (key.rfind("disc.", 0) == 0) {
            for (GameSlot& g : games_)
                if (key.substr(5) == g.id) g.disc = value;
            continue;
        }
        for (Option& o : options_) {
            if (key != o.key) continue;
            for (size_t c = 0; c < o.choices.size(); ++c)
                if (o.choices[c].second == value) o.value = int(c);
        }
    }
    dirty_ = false;
}

int Model::game_for_boot(const std::string& boot_file) const {
    for (size_t g = 0; g < games_.size(); ++g)
        if (same_text(boot_file, games_[g].boot)) return int(g);
    return -1;
}

}  // namespace nativetm::launcher

namespace nativetm::launcher {

std::vector<std::string> Model::tabs(int category) const {
    if (category == kSettings) return {"Picture", "Performance", "Controls", "Launcher"};
    if (category == kMods) return {"Twisted Metal", "Twisted Metal 2", "Twisted Metal III", "Twisted Metal 4", "Small Brawl"};
    if (category == kOnline && online_.available) return {"Play", "Profile", "Leaderboards"};
    return {};
}

void Model::set_tab(int category, int tab) {
    if (panel_ != Panel::none) return;
    const int n = int(tabs(category).size());
    if (n == 0) return;
    tab = std::clamp(tab, 0, n - 1);
    const size_t c = size_t(category);
    if (category == kMods) mods_tab_set_ = true;
    if (tab == tab_[c]) return;
    garage_hover_ = -1;
    tab_item_[{category, tab_[c]}] = item_[c];
    tab_[c] = tab;
    const auto left = tab_item_.find({category, tab});
    item_[c] = std::clamp(left == tab_item_.end() ? 0 : left->second, 0, std::max(0, int(items(category).size()) - 1));
    item_at_[c] = item_aim_[c] = float(item_[c]);
    item_vel_[c] = 0;
}

int Model::garage_game() const {
    const int g = tab_[kMods];
    const GameSlot& s = games_[size_t(g)];
    return !s.disc.empty() && s.disc_found ? g : -1;
}

int Model::garage_vehicle() const {
    if (category_ != kMods || garage_.game < 0 || garage_.game != garage_game()) return -1;
    const int row = (garage_hover_ >= 0 ? garage_hover_ : item(kMods)) - mod_rows();
    return row >= 0 && row < int(garage_.rows.size()) ? row : -1;
}

void Model::set_garage(const Garage& g) {
    garage_ = g;
    clamp_items();
}

Model::Detail Model::detail() const {
    Detail d;
    const std::vector<Item> list = items(category_);
    const int at = item_[size_t(category_)];
    if (at < 0 || at >= int(list.size())) return d;
    const Item& it = list[size_t(at)];
    d.title = it.title;
    d.about = it.detail;
    const auto names = [&](const std::vector<std::string>& from) {
        for (size_t i = 0; i < from.size() && i < 7; ++i) d.lines.push_back({"", from[i]});
        if (from.size() > 7) d.lines.push_back({"", "and " + std::to_string(from.size() - 7) + " more"});
    };
    switch (it.action) {
    case Action::play: {
        const GameSlot& g = games_[size_t(it.arg)];
        d.about = g.disc.empty()   ? "Press to choose its disc image. The first start builds the game, which takes a few minutes."
                  : g.disc_found ? "Press to play."
                                 : "The disc image has moved. Press to choose it again.";
        d.lines.push_back({"Disc", g.disc.empty() ? "Not added" : file_name(g.disc)});
        d.lines.push_back({"Played", played_text(it.arg)});
        d.lines.push_back({"Saves", saves_text(it.arg)});
        break;
    }
    case Action::option: {
        const Option& o = options_[size_t(it.arg)];
        d.about = o.about;
        for (const auto& c : o.choices) d.choices.push_back(c.first);
        d.current = o.value;
        d.usual = o.def;
        break;
    }
    case Action::info: d.lines = info(InfoKind(it.arg)); break;
    case Action::add_disc: d.about = "NativeTM needs the USA release of each game, as a .cue, .bin or .iso made from your own disc."; break;
    case Action::edit_stats:
        d.about = "Armor, speed, weapon damage and more, in one text file. Press to open it. Save it and this page follows.";
        d.lines.push_back({"Now", it.detail});
        d.lines.push_back({"Online", "Matches always use the disc's own numbers"});
        break;
    case Action::open_mods:
        d.about = it.arg % 2 ? "Put a file here under its name on the disc to replace it: textures, models, sounds, music. Press to open the folder."
                             : "C files that replace parts of the game's code. Press to open the folder.";
        if (garage_.game == it.arg / 2) names(it.arg % 2 ? garage_.files : garage_.code);
        break;
    case Action::online_ranked:
        d.about = "Press to join the queue. For every match the server draws one of the games both players have, and a level. "
                  "NativeTM goes through the game's menus by itself; you pick your car and play.";
        for (size_t g = 0; g < games_.size(); ++g)
            if (g < online_.ranked_open.size() && online_.ranked_open[g])
                d.lines.push_back({games_[g].title, !games_[g].disc.empty() && games_[g].disc_found ? "In your draw" : "Needs its disc"});
        for (const InfoLine& l : std::vector<InfoLine>{{"Lobby", "Up to 8 players"}, {"Matches", "1v1 bracket, seeded by rating"},
                   {"Screen", "Only your own view, full screen"}, {"Mods", "Off, so every match is fair"}})
            d.lines.push_back(l);
        break;
    case Action::none:
        if (category_ == kOnline && online_.available)
            d.about = it.detail + (it.detail.rfind("Needs", 0) == 0 ? ". Add it under Games first." : ".");
        break;
    case Action::online_sign_in:
        d.lines = {{"Ranked", "One rating and tier across all the games"}, {"Progress", "XP, levels, icons, colours and titles"},
                   {"Seasons", "A new one every three months"}};
        break;
    case Action::online_leaderboard: d.about = it.detail + ". Open to everyone, signed in or not. Press to see it."; break;
    default: break;
    }
    return d;
}

}  // namespace nativetm::launcher
