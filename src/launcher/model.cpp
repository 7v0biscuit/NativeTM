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
        {"renderer", Icon::monitor},     {"scale", Icon::resolution},   {"anti-aliasing", Icon::pixels},   {"widescreen", Icon::widescreen},
        {"filter", Icon::pixels},        {"fullscreen", Icon::fullscreen},
        {"smoothing", Icon::motion},     {"vsync", Icon::motion},     {"late-input", Icon::bolt},     {"volume", Icon::sound},       {"music", Icon::sound},         {"effects", Icon::sound},       {"vibration", Icon::gamepad},   {"deadzone", Icon::gamepad},
        {"look", Icon::colour},          {"game-logic", Icon::gauge},
        {"motion", Icon::monitor},       {"updates", Icon::import},     {"rebuild", Icon::wrench},        {"online-vehicles", Icon::car},
    };
    for (const Pair& p : pairs)
        if (std::strcmp(key, p.key) == 0) return p.icon;
    return Icon::option;
}

std::string file_name(const std::string& path) {
    const size_t cut = path.find_last_of("/\\");
    return cut == std::string::npos ? path : path.substr(cut + 1);
}

std::string capital(std::string s) {
    if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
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

// The Keyboard and Gamepad pages' rows, as PlayStation button bits (see
// pad_map.h): the d-pad, the face buttons, the shoulders, Start, Select, the
// stick clicks. A Reset row follows them.
static const int kBindOrder[16] = {4, 6, 7, 5, 14, 13, 15, 12, 10, 11, 8, 9, 3, 0, 1, 2};
static const int kResetRow = 16;

Model::Model(bool windows) {
    pad_bindings_default(&binds_);
    categories_ = {{Icon::wheel, "Games"}, {Icon::sliders, "Settings"}, {Icon::tools, "Mods"},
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
    std::vector<std::pair<std::string, std::string>> scales;
    for (int i = 1; i <= 8; ++i) {
        scales.push_back({std::to_string(i) + "\xC3\x97 (" + std::to_string(320 * i) + "\xC3\x97" +
                              std::to_string(240 * i) + ")",
                          std::to_string(i)});
    }
    options_ = {
        {"renderer", "Renderer", "How your PC draws the game. Leave this on Automatic unless something looks wrong.", "--renderer",
         renderers, 0, 0, false},
        {"scale", "Resolution", "How sharp the 3D looks. 4\xC3\x97 is four times the PlayStation's size each way.", "--scale", scales, 3, 3, false},
        {"anti-aliasing", "Anti-aliasing",
         "Smooths jagged edges: the game is drawn at twice the resolution and each pixel shown is the average of four. "
         "Works with a resolution of 4\xC3\x97 or less, and asks more of your graphics card.",
         "--anti-aliasing", on_off, 0, 0, false},
        {"widescreen", "Widescreen", "Shows more of the arena on both sides, without stretching anything.",
         "--widescreen", on_off, 0, 0, false},
        {"filter", "Picture scaling", "How the picture is stretched to fit the window.", "--filter",
         {{"Sharp pixels", "nearest"}, {"Smooth", "bilinear"}}, 0, 0, false},
        {"fullscreen", "Full screen", "Open the game full screen.", "--fullscreen", on_off, 0, 0, true},
        {"smoothing", "Frame blending",
         "On a screen faster than the game, adds pictures that blend the game's last two, so motion looks smooth. "
         "Everything shown is somewhere the game really put it, one game update later.",
         "--smoothing", {{"Off", "off"}, {"On", "blend"}}, 0, 0, false},
        {"vsync", "Vertical sync", "Stops the picture tearing in two on fast turns. It can add a little delay.", "--vsync", on_off, 0, 0, false},
        {"vibration", "Vibration", "Lets the game shake your controller, as a DualShock did, in the games that use it.",
         "--vibration", on_off, 1, 1, false},
        {"deadzone", "Stick deadzone",
         "Ignores small movements near the centre of the sticks, for a controller that drifts. Full tilt stays full tilt.",
         "--deadzone", {{"Off", "0"}, {"5%", "5"}, {"10%", "10"}, {"15%", "15"}, {"20%", "20"}, {"25%", "25"}}, 0, 0, false},
        {"volume", "Volume", "How loud the game is: its music, engines and weapons.", "--volume",
         {{"Off", "0"}, {"10%", "10"}, {"20%", "20"}, {"30%", "30"}, {"40%", "40"}, {"50%", "50"},
          {"60%", "60"}, {"70%", "70"}, {"80%", "80"}, {"90%", "90"}, {"100%", "100"}}, 10, 10, false},
        {"music", "Music", "The music and the film scenes, which come from the disc, on their own.", "--music",
         {{"Off", "0"}, {"10%", "10"}, {"20%", "20"}, {"30%", "30"}, {"40%", "40"}, {"50%", "50"},
          {"60%", "60"}, {"70%", "70"}, {"80%", "80"}, {"90%", "90"}, {"100%", "100"}}, 10, 10, false},
        {"effects", "Effects", "Everything else: engines, weapons, explosions and voices.", "--effects",
         {{"Off", "0"}, {"10%", "10"}, {"20%", "20"}, {"30%", "30"}, {"40%", "40"}, {"50%", "50"},
          {"60%", "60"}, {"70%", "70"}, {"80%", "80"}, {"90%", "90"}, {"100%", "100"}}, 10, 10, false},
        {"late-input", "Low-latency input",
         "Checks your controller at the last moment, so what you press shows up sooner.",
         "--late-input", {{"On", "on"}, {"Off", "off"}}, 0, 0, false},
        {"look", "Look",
         "Modern smooths the shading, stops the wobble PlayStation 3D is known for and keeps textures straight on roads, walls "
         "and cars. Smooth also blends textures where they are stretched, instead of showing square texels. PlayStation shows "
         "the games as the console drew them.",
         "", {{"Modern", "modern"}, {"Smooth", "smooth"}, {"PlayStation", "playstation"}}, 0, 0, false},
        {"game-logic", "Game logic",
         "How often the game works out what happens. 60 a second makes cars and controls respond sooner. All five games, "
         "still being tuned. Online matches always use the original pace.",
         "--game-logic", {{"Original pace", "original"}, {"60 a second", "60"}}, 0, 0, false},
        {"online-vehicles", "Imported vehicles online",
         "Lets you and the other player each bring an imported vehicle. You both need the disc of the game it comes from.",
         "--online-vehicles", {{"On", "on"}, {"Off", "off"}}, 0, 0, false},
        {"motion", "Background motion", "How much the launcher's background moves.", "",
         {{"Full", "full"}, {"Reduced", "reduced"}}, 0, 0, false},
        {"rebuild", "Rebuild games", "Builds a game from its disc again the next time you start it. Worth a try if one stops working.", "",
         {{"Only when needed", "auto"}, {"On next start", "next"}}, 0, 0, false},
        {"updates", "Updates", "Checks GitHub for a newer NativeTM when the menu opens and every hour after.", "",
         {{"Ask first", "ask"}, {"Install automatically", "auto"}, {"Off", "off"}}, 1, 1, false},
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
    std::string section;
    const auto add = [&](Icon icon, const std::string& title, const std::string& detail, Action action, int arg,
                         const std::string& value = {}) {
        out.push_back({icon, title, detail, action, arg, value, section});
    };
    switch (category) {
    case kGames:
        section = "Your games";
        for (size_t g = 0; g < games_.size(); ++g) {
            const GameSlot& s = games_[g];
            const char* const value = s.disc.empty() ? "Add disc" : s.disc_found ? "Ready" : "Disc missing";
            add(Icon::play, s.title,
                s.disc.empty() ? "Needs your disc image" : s.disc_found ? played_text(int(g)) : "Its disc image has moved", Action::play,
                int(g), value);
        }
        section = "More";
        if (const int ready = ready_count(); ready >= 2)
            add(Icon::dice, "Surprise me", "Plays one of your " + std::to_string(ready) + " ready games", Action::surprise, 0);
        add(Icon::disc, "Add a disc image", "NativeTM works out which game it is", Action::add_disc, 0);
        break;
    case kSettings: {
        struct Group {
            const char* name;
            std::vector<const char*> keys;
        };
        static const std::vector<Group> tabs_of[] = {
            // The same groups as the in-game menu: the picture, then playing.
            {{"Screen", {"renderer", "fullscreen", "widescreen", "filter"}},
             {"Detail", {"scale", "anti-aliasing", "look"}},
             {"Motion", {"smoothing", "vsync"}}},
            {{"Response", {"late-input", "game-logic"}}, {"Sound", {"volume", "music", "effects"}}, {"Online", {"online-vehicles"}}, {"Your controls", {"vibration", "deadzone"}}},
            {{"This menu", {"motion", "updates"}}, {"Games", {"rebuild"}}}};
        const int t = tab_[kSettings];
        for (const Group& group : tabs_of[t]) {
            section = group.name;
            for (const char* key : group.keys) {
                const int index = option_index(key);
                const Option& o = options_[size_t(index)];
                add(setting_icon(key), o.title, o.about, Action::option, index, o.choices[size_t(o.value)].first);
            }
        }
        if (t == 1) {
            section = "Your controls";
            add(Icon::gamepad, "Gamepad", "Works with nearly any controller", Action::info, int(InfoKind::gamepad));
            add(Icon::keyboard, "Keyboard", "Arrow keys drive, Z X A S act", Action::info, int(InfoKind::keyboard));
        } else if (t == 2) {
            const int n = changed_count();
            section = "Start over";
            add(Icon::reset, "Reset all settings", n == 0 ? "Everything is as it came" : "Puts every setting back to its default",
                Action::reset_settings, 0, n == 0 ? std::string() : std::to_string(n) + " changed");
        }
        break;
    }
    case kMods: {
        const int g = tab_[kMods];
        section = "Tools";
        if (garage_game() < 0) {
            add(Icon::disc, "Add this game's disc", "Its vehicles and files come from your own disc image", Action::change_disc, g);
            break;
        }
        const bool read = garage_.game == g;
        const auto count = [&](size_t n, const char* one, const char* many, const char* none) {
            return !read ? std::string("Reading") : n == 0 ? std::string(none) : n == 1 ? std::string("1 ") + one
                                                                                      : std::to_string(n) + " " + many;
        };
        add(Icon::stats, "All numbers", "Every stat, in one text file", Action::edit_stats, g,
            count(size_t(garage_.numbers_changed), "changed", "changed", "None changed"));
        add(Icon::files, "Replaced files", "Your own textures, models, sounds and music", Action::open_mods, g * 2 + 1,
            count(garage_.files.size(), "file", "files", "None"));
        add(Icon::code, "Code mods", "C files that change how the game works", Action::open_mods, g * 2,
            count(garage_.code.size(), "mod", "mods", "None"));
        if (!read) break;
        if (garage_.imports) {
            size_t n = 0;
            for (const GarageRow& r : garage_.rows) n += !r.from.empty();
            add(Icon::chip, "Any rival", garage_.any ? "The computer drives anything from any game" : "Let the computer drive anything from any game",
                Action::any_vehicle, g, garage_.any ? "On" : "Off");
            add(Icon::import, "Import vehicles", "As many as you like, from the other games", Action::show_mods, -1,
                n == 0 ? std::string("None") : std::to_string(n) + " added");
        }
        static const char* const drives[] = {"Parked", "Player 1", "Player 2", "Computer"};
        for (const GarageRow& r : garage_.rows) {
            const std::string changed = r.changed == 0 ? std::string() : std::to_string(r.changed) + " changed";
            section = r.from.empty() ? "Vehicles" : "Imported vehicles";
            if (r.from.empty()) add(Icon::car, r.name, r.changed ? "With your numbers" : "As on the disc", Action::vehicle, g, changed);
            else add(Icon::car, r.name, "From " + r.from, Action::vehicle, g, r.driver == 3 && r.boss ? "Bosses" : drives[r.driver & 3]);
        }
        break;
    }
    case kSaves: {
        // One row per game that has a disc or a save, the way the XMB lists saved data.
        section = "Memory cards";
        bool any = false;
        for (size_t g = 0; g < games_.size(); ++g) {
            const GameSlot& s = games_[g];
            if (s.disc.empty() && s.cards == 0) continue;
            any = true;
            add(Icon::memcard, s.title, saves_text(int(g)), Action::open_folder, int(Folder::memcards));
        }
        if (!any) add(Icon::memcard, "Memory cards", "Nothing saved yet", Action::open_folder, int(Folder::memcards));
        section = "Folders";
        add(Icon::folder, "Game data", "Built games and everything NativeTM keeps", Action::open_folder, int(Folder::data));
        break;
    }
    case kOnline: {
        if (!online_.available) {
            section = "Online";
            add(Icon::globe, "Online isn't available in this build", "The downloads on GitHub have it", Action::none, 0);
            break;
        }
        const auto open = [&](size_t g) { return g < online_.ranked_open.size() && online_.ranked_open[g]; };
        const int t = tab_[kOnline];
        if (t < 3 && !online_.signed_in) {
            const auto way = [&](bool has, Icon icon, const char* title, const char* about, int arg) {
                add(icon, title, has ? about : "The server doesn't offer this yet", has ? Action::online_sign_in : Action::none, arg, has ? "" : "Not yet");
            };
            if (online_.silent) {
                section = "Online";
                add(Icon::globe, "The server isn't answering", "NativeTM keeps trying", Action::none, 0);
            }
            section = "New here";
            way(online_.by_name, Icon::person, "Create an account", "Just a name and a password", kSignUp);
            section = "Sign in";
            way(online_.by_name, Icon::card, "Sign in", "With your name and password", kSignInName);
            way(online_.by_discord, Icon::globe, "Sign in with Discord", "Opens in your browser", kSignInDiscord);
            way(online_.by_github, Icon::globe, "Sign in with GitHub", "Opens in your browser", kSignInGitHub);
            way(online_.by_name, Icon::reset, "Forgot your password?", "Your recovery code gets you back in", kRecover);
            break;
        }
        if (t == 0) {
            section = "Ranked";
            int can = 0, all = 0;
            for (size_t g = 0; g < games_.size(); ++g) {
                all += open(g);
                can += open(g) && !games_[g].disc.empty() && games_[g].disc_found;
            }
            if (!all) add(Icon::target, "Find a ranked match", "Ranked isn't open yet", Action::none, 0);
            else if (!can) add(Icon::target, "Find a ranked match", "Needs the disc of at least one game", Action::none, 0);
            else add(Icon::target, "Find a ranked match", "Any game, any level, your pick of car", Action::online_ranked, 0,
                     can == all ? std::string() : std::to_string(can) + " of " + std::to_string(all) + " games");
        } else if (t == 1) {
            const People& p = people_;
            const auto person = [&](const Person& q, const std::string& detail, const std::string& value) {
                add(Icon::person, q.name, detail, Action::person, 0, value);
                out.back().who = q.name;
            };
            const auto new_ones = [](const Person& q) { return q.unread ? std::to_string(q.unread) + " new" : std::string(); };
            for (const std::string& n : p.invites) {
                section = "Invitations";
                add(Icon::bolt, n, "Wants to play a match with you", Action::person, 0, "Answer");
                out.back().who = n;
            }
            section = "Find";
            add(Icon::search, "Find a player", "Search by name", Action::find_player, 0, p.searching ? "Searching" : "");
            if (p.offline) add(Icon::globe, "The server isn't answering", "NativeTM keeps trying", Action::none, 0);
            if (!p.searched.empty() && !p.searching) {
                section = "Players called \"" + p.searched + "\"";
                for (const Person& q : p.found) person(q, "Level " + std::to_string(q.level) + ", " + q.title, q.tie == Person::Tie::friends ? "Friend" : q.tie == Person::Tie::you ? "You" : "");
                if (p.found.empty()) add(Icon::search, "Nobody by that name", "Try part of it, two letters or more", Action::find_player, 0);
            }
            // Whoever wrote or is there comes first.
            std::vector<Person> all = p.all;
            const auto rank = [](const Person& q) { return q.unread ? 0 : q.presence == Person::Presence::playing || q.presence == Person::Presence::online ? 1 : 2; };
            std::stable_sort(all.begin(), all.end(), [&](const Person& a, const Person& b) { return rank(a) != rank(b) ? rank(a) < rank(b) : a.name < b.name; });
            const auto group = [&](const char* name, Person::Tie tie) {
                section = name;
                for (const Person& q : all) {
                    if (q.tie != tie) continue;
                    const std::string level = "Level " + std::to_string(q.level) + ", " + q.title;
                    if (tie == Person::Tie::asked) person(q, level, "Answer");
                    else if (tie == Person::Tie::friends) person(q, q.where().empty() ? level : q.where(), q.unread ? new_ones(q) : q.presence == Person::Presence::online ? "Online" : q.presence == Person::Presence::playing ? "Playing" : "");
                    else person(q, level, tie == Person::Tie::none ? new_ones(q) : "");
                }
            };
            group("Friend requests", Person::Tie::asked);
            group("Friends", Person::Tie::friends);
            group("Messages", Person::Tie::none);
            group("Requests you sent", Person::Tie::sent);
            group("Blocked", Person::Tie::blocked);
        } else if (t == 2) {
            section = "You";
            const OnlineProfile* const p = profile();
            add(Icon::person, "Profile", "Level, rating and recent matches", Action::online_profile, 0,
                p ? "Level " + std::to_string(p->level) : std::string());
            if (p) {
                add(Icon::pencil, "Name", "Can change once a season", Action::choose_name, 0, p->name);
                section = "Your look";
                add(Icon::picture, "Picture", picture_offered_ ? "Press to use this one" : "Any PNG, JPG or GIF", Action::choose_picture, 0,
                    picture_offered_ ? "Not saved yet" : people_.me.picture.empty() ? "None" : "Yours");
                add(Icon::colour, "Colour", "Levels unlock more", Action::choose_look, 1, p->colour);
                add(Icon::card, "Title", "Levels unlock more", Action::choose_look, 2, p->title);
            }
            section = "Account";
            add(Icon::power, "Sign out", "Your account stays; sign in again any time", Action::online_sign_out, 0);
        } else {
            section = "Leaderboards";
            add(Icon::stats, "Level", "Everyone, by experience", Action::online_leaderboard, -1);
            add(Icon::trophy, "Ranked", "This season's ratings", Action::online_leaderboard, 0);
        }
        break;
    }
    default:
        section = "NativeTM";
        if (!update_tag_.empty()) {
            const long long mb = (update_bytes_ + (1 << 19)) >> 20;
            add(Icon::import, "Update to " + update_tag_, mb > 0 ? std::to_string(mb) + " MB to download" : std::string("A quick download"),
                Action::update, 0, "New");
        }
        add(Icon::info, "About NativeTM", "Version, licence and how it works", Action::info, int(InfoKind::about));
        add(Icon::chip, "Check the compiler", "Makes sure games will build here", Action::self_test, 0);
        section = "Leave";
        add(Icon::power, "Quit", "Close NativeTM", Action::quit, 0);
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
    case Action::find_player:
        ask_text("Find a player", "Part of a name is enough, two letters or more.", "", 2, 16, Action::find_text);
        return {};
    case Action::person:
        open_person_menu(it.who);
        return {};
    case Action::vehicle:
    case Action::show_mods:
    case Action::choose_picture:
    case Action::choose_look:
        open_menu(it);
        return {};
    case Action::choose_name:
        ask_text("Change your name", "3 to 16 letters, digits, spaces, - and _. Once a season.", profile_.name, 3, 16,
                 Action::online_name);
        return {};
    case Action::online_leaderboard:
        if (const BoardPage& b = boards_[board_shown() == 1]; b.known && !b.board.rows.empty()) {
            board_row_ = 0;
            board_row_at_ = board_row_aim_ = board_row_vel_ = 0;
            page_over_board_ = false;
            open_info(InfoKind::leaderboard);
        }
        return {it.action, it.arg};  // and look again for newer standings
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
           list[size_t(it)].action == Action::vehicle || list[size_t(it)].action == Action::person;
}

void Model::open_menu(const Item& it) {
    menu_.clear();
    int first = 0;
    if (it.action == Action::choose_look) {
        static const char* const names[] = {"Your icon", "Your colour", "Your title"};
        menu_title_ = names[it.arg % 3];
        const std::string now = it.arg == 0 ? profile_.icon : it.arg == 1 ? profile_.colour : profile_.title;
        for (const OnlineState::Unlock& u : online_.unlocks) {
            if (u.kind != it.arg) continue;
            const bool locked = u.tier ? u.tier > profile_.best_tier : u.level > profile_.level;
            if (u.name == now) first = int(menu_.size());
            menu_.push_back({it.icon, u.name, {locked ? Action::none : Action::online_look, u.kind * 1000 + u.id}, false,
                             locked ? (u.tier ? "Reach " + std::string(tier_at(u.tier)) : "Level " + std::to_string(u.level)) : u.name == now ? std::string("In use") : std::string(), locked, u.kind});
        }
        if (menu_.empty()) return;
    } else if (it.action == Action::choose_picture) {
        menu_title_ = "Your picture";
        if (picture_offered_) {
            menu_.push_back({Icon::save, "Use this picture", {Action::choose_picture, 1}});
            menu_.push_back({Icon::picture, "Choose another one", {Action::choose_picture, 0}});
            menu_.push_back({Icon::back, "Leave it as it was", {Action::choose_picture, 2}});
        } else {
            menu_.push_back({Icon::picture, people_.me.picture.empty() ? "Choose a picture" : "Choose another picture", {Action::choose_picture, 0}});
            if (!people_.me.picture.empty()) menu_.push_back({Icon::remove, "Remove your picture", {Action::remove_picture, 0}, true});
        }
    } else if (it.action == Action::person) {
        open_person_menu(it.who);
        return;
    } else if (it.action == Action::play) {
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
                if (d != r.driver) menu_.push_back({d == 3 ? Icon::chip : d ? Icon::person : Icon::back, d == 3 && r.boss ? "The bosses drive it" : who[d], {Action::drive_import, d}});
        } else {
            for (const auto& [game, title] : garage_.imports_to)
                menu_.push_back({Icon::import, "Drive it in " + title, {Action::import_vehicle, game}});
        }
        if (!r.special.empty() && !garage_.specials.empty())
            menu_.push_back({Icon::burst, "Special: " + r.special, {Action::choose_special, it.arg}});
        if (r.numbers > 0) menu_.push_back({Icon::sliders, "Change its numbers", {Action::tune_vehicle, it.arg}});
        if (r.bio) menu_.push_back({Icon::card, "Read about the driver", {Action::vehicle_bio, it.arg}});
        if (r.sounds) menu_.push_back({Icon::sound, "Play its sounds", {Action::vehicle_sound, it.arg}});
        menu_.push_back({Icon::save, "Save its model, textures and sounds", {Action::save_vehicle, it.arg}});
        if (!r.from.empty()) menu_.push_back({Icon::remove, "Take it out of the game", {Action::remove_import, it.arg}, true});
    } else if (it.action == Action::choose_special) {
        const int v = garage_vehicle();
        if (v < 0) return;
        menu_title_ = "Its special";
        const GarageRow& r = garage_.rows[size_t(v)];
        for (size_t k = 0; k < garage_.specials.size(); ++k)
            if (garage_.specials[k] != r.special) menu_.push_back({Icon::burst, garage_.specials[k], {Action::import_special, int(k)}});
        if (r.special_chosen) menu_.push_back({Icon::reset, "Back to the nearest to its own", {Action::import_special, -1}});
    } else if (it.action == Action::show_mods) {
        menu_title_ = "Import from";
        for (size_t g = 0; g < games_.size(); ++g)
            if (int(g) != tab_[kMods] && games_[g].disc_found)
                menu_.push_back({Icon::car, games_[g].title, {Action::show_mods, int(g)}});
        if (menu_.empty()) menu_.push_back({Icon::back, "Add another game's disc first", {Action::none, 0}});
    } else {
        return;
    }
    show_menu(first);
}

void Model::show_menu(int first) {
    menu_over_page_ = false;
    panel_ = Panel::menu;
    menu_choice_ = first;
    menu_choice_at_ = menu_choice_aim_ = float(first);
    menu_choice_vel_ = 0;
    panel_open_ = 0;
}

void Model::open_person_menu(const std::string& name) {
    const Person* const p = people_.find(name);
    const bool over_page = panel_ == Panel::info && panel_info_ == InfoKind::person;
    if (name.empty()) return;
    about_ = name;
    menu_title_ = name;
    menu_.clear();
    const Person::Tie tie = p ? p->tie : Person::Tie::none;
    if (tie == Person::Tie::you) {
        menu_.push_back({Icon::person, "This is you", {Action::none, 0}});
        show_menu(0);
        menu_over_page_ = over_page;
        return;
    }
    const bool play = can_play();
    if (people_.invited_by(name)) {
        menu_.push_back({Icon::play, "Play", {Action::play_join, 0}, false, play ? "" : "Needs a disc", !play});
        menu_.push_back({Icon::back, "Not now", {Action::play_refuse, 0}});
    }
    if (tie == Person::Tie::asked) {
        menu_.push_back({Icon::person, "Accept the friend request", {Action::person_tie, kAccept}});
        menu_.push_back({Icon::back, "No thanks", {Action::person_tie, kRemove}});
    }
    if (tie != Person::Tie::blocked) {
        menu_.push_back({Icon::chat, "Message", {Action::open_talk, 0}, false, p && p->unread ? std::to_string(p->unread) + " new" : ""});
        if (!people_.invited_by(name)) menu_.push_back({Icon::target, "Invite to play", {Action::play_with, 0}, false, play ? "" : "Needs a disc", !play});
        if (tie == Person::Tie::none) menu_.push_back({Icon::person, "Add as a friend", {Action::person_tie, kAdd}});
        if (tie == Person::Tie::sent) menu_.push_back({Icon::back, "Take back the friend request", {Action::person_tie, kRemove}});
        if (tie == Person::Tie::friends) menu_.push_back({Icon::remove, "Remove from friends", {Action::person_tie, kRemove}, true});
        menu_.push_back({Icon::no_entry, "Block", {Action::person_tie, kBlock}, true});
    } else {
        menu_.push_back({Icon::person, "Unblock", {Action::person_tie, kUnblock}});
    }
    menu_.push_back({Icon::info, "Report to whoever runs the server", {Action::person_tie, kReport}, true});
    show_menu(0);
    menu_over_page_ = over_page;
}

bool Model::can_play() const {
    for (size_t g = 0; g < games_.size(); ++g)
        if (g < online_.ranked_open.size() && online_.ranked_open[g] && !games_[g].disc.empty() && games_[g].disc_found) return true;
    return false;
}

std::string Model::shown_person() const {
    if (category_ != kOnline || !online_.signed_in) return "";
    if (panel_ == Panel::info && (panel_info_ == InfoKind::person || panel_info_ == InfoKind::talk)) return about_;
    if (panel_ == Panel::menu && menu_over_page_) return about_;
    const std::vector<Item> list = items(kOnline);
    const int at = item_[kOnline];
    return at >= 0 && at < int(list.size()) ? list[size_t(at)].who : "";
}

PeopleNews Model::people_line(const std::string& line) {
    const std::vector<Item> before = items(kOnline);
    const size_t at = size_t(std::clamp(item_[kOnline], 0, std::max(0, int(before.size()) - 1)));
    const PeopleNews news = people_reader_.take(people_, line);
    if (!before.empty() && tab_[kOnline] == 1) {
        // The same row again: in its own group first, then wherever it went.
        const std::vector<Item> now = items(kOnline);
        int found = -1;
        for (size_t i = 0; i < now.size(); ++i) {
            if (now[i].title != before[at].title || now[i].who != before[at].who) continue;
            if (now[i].section == before[at].section) { found = int(i); break; }
            if (found < 0) found = int(i);
        }
        if (found >= 0 && found != item_[kOnline]) {
            item_[kOnline] = found;
            item_at_[kOnline] = item_aim_[kOnline] = float(found);
            item_vel_[kOnline] = 0;
        }
    }
    clamp_items();
    return news;
}

void Model::open_talk(const std::string& name) {
    about_ = name;
    if (people_.talk.with != name) {
        people_.talk = {};
        people_.talk.with = name;
    }
    talk_back_ = 0;
    talk_at_ = 0;
    open_info(InfoKind::talk);
}

void Model::ask_message(const std::string& draft) {
    ask_text("Message " + about_, "They get it right away, or when they next come online.", draft, 1, 400, Action::send_message, true);
}

void Model::offer_picture() {
    picture_offered_ = true;
    if (category_ != kOnline || tab_[kOnline] != 2 || panel_ != Panel::none) return;
    const std::vector<Item> list = items(kOnline);
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].action == Action::choose_picture) {
            item_[kOnline] = int(i);
            open_menu(list[i]);
            return;
        }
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
    if (menu_[size_t(menu_choice_)].locked) return {};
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
    case Action::open_talk:
        open_talk(about_);
        return r;
    case Action::choose_picture:
        if (r.arg) picture_offered_ = false;
        return r;
    case Action::none:
        if (menu_over_page_) open_info(InfoKind::person);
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
        else if (in == Input::back || in == Input::left || in == Input::options) {
            panel_ = Panel::none;
            if (menu_over_page_) open_info(InfoKind::person);
        }
        return {};
    }
    if (panel_ == Panel::text) {
        if (in == Input::confirm) return press_key(text_key_);
        if (in == Input::back) {
            panel_ = Panel::none;
            if (text_done_ == Action::send_message) open_talk(about_);
            return {Action::text_cancelled, 0};
        }
        text_input(in);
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
        if (panel_info_ == InfoKind::recovery) {
            // Shown this once, so only Back closes it.
            if (in == Input::confirm) return {Action::copy_recovery, 0};
            if (in == Input::back) {
                recovery_.clear();
                panel_ = Panel::none;
            }
            return {};
        }
        if (panel_info_ == InfoKind::leaderboard) {
            const std::vector<BoardRow>& rows = boards_[board_shown() == 1].board.rows;
            if (is_list_key(in)) {
                board_row_ = step_index(board_row_, int(rows.size()), in);
                return {};
            }
            // A player on the board: their page, for those who are signed in.
            if (in == Input::confirm && online_.signed_in && board_row_ < int(rows.size())) {
                about_ = rows[size_t(board_row_)].name;
                page_over_board_ = true;
                open_info(InfoKind::person);
                return {Action::see_person, 0};
            }
        }
        if (panel_info_ == InfoKind::person) {
            if (in == Input::confirm || in == Input::options) open_person_menu(about_);
            else if (in == Input::back && page_over_board_) open_info(InfoKind::leaderboard);
            else if (in == Input::back) panel_ = Panel::none;
            return {};
        }
        if (panel_info_ == InfoKind::talk) {
            if (is_list_key(in)) {
                const int by = in == Input::up ? 3 : in == Input::down ? -3 : in == Input::page_up ? 12 : in == Input::page_down ? -12 : in == Input::first ? 100000 : -100000;
                talk_back_ = std::clamp(talk_back_ + by, 0, int(std::ceil(talk_most_)));
            } else if (in == Input::confirm) {
                ask_message("");
            } else if (in == Input::back) {
                panel_ = Panel::none;
            }
            return {};
        }
        const bool trying = panel_info_ == InfoKind::keyboard || panel_info_ == InfoKind::gamepad;
        if (trying) {
            // Pick a row and press confirm to change it; Back cancels a wait.
            const int half = (kResetRow + 2) / 2;
            if (capturing_) {
                if (in == Input::back || in == Input::options) capturing_ = false;
            } else if (in == Input::up || in == Input::page_up) {
                bind_row_ = std::max(0, bind_row_ - 1);
            } else if (in == Input::down || in == Input::page_down) {
                bind_row_ = std::min(kResetRow, bind_row_ + 1);
            } else if (in == Input::first) {
                bind_row_ = 0;
            } else if (in == Input::last) {
                bind_row_ = kResetRow;
            } else if (in == Input::left && bind_row_ >= half) {
                bind_row_ -= half;
            } else if (in == Input::right && bind_row_ + half <= kResetRow) {
                bind_row_ += half;
            } else if (in == Input::confirm) {
                if (bind_row_ < kResetRow) {
                    capturing_ = true;
                } else {
                    PadBindings d;
                    pad_bindings_default(&d);
                    if (panel_info_ == InfoKind::keyboard) std::copy(std::begin(d.key), std::end(d.key), std::begin(binds_.key));
                    else std::copy(std::begin(d.pad), std::end(d.pad), std::begin(binds_.pad));
                    dirty_ = true;
                }
            } else if (in == Input::back || in == Input::options) {
                panel_ = Panel::none;
            }
            return {};
        }
        if (in == Input::back || in == Input::options || in == Input::confirm || in == Input::left) panel_ = Panel::none;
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
    if (panel_ == Panel::text) {
        if (choice < 0 || choice >= kTextKeys) return {};
        ++presses_;
        text_key_ = choice;
        return press_key(choice);
    }
    if (panel_ == Panel::info && panel_info_ == InfoKind::talk) return input(Input::confirm);
    if (panel_ == Panel::info && panel_info_ == InfoKind::leaderboard) {
        const bool same = choice == board_row_;
        board_row_ = step_index(choice, int(boards_[board_shown() == 1].board.rows.size()), Input::confirm);
        return same ? input(Input::confirm) : Request{};
    }
    if (panel_ == Panel::none && board_shown() >= 0) {
        // A row of the board on show: opens the board with that player picked.
        const Request r = activate(items(kOnline)[size_t(item_[kOnline])]);
        board_row_ = step_index(choice, int(boards_[board_shown() == 1].board.rows.size()), Input::confirm);
        return r;
    }
    if (panel_ == Panel::none) {
        // The choices are on show beside the list, so one can be clicked at once.
        const std::vector<Item> list = items(category_);
        const int at = item_[size_t(category_)];
        if (at < 0 || at >= int(list.size()) || list[size_t(at)].action != Action::option) return {};
        activate(list[size_t(at)]);
    }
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
    spring(board_row_at_, board_row_vel_, board_row_aim_, float(board_row_), dt, reduce, 24.f, 0.85f, 5.f);
    talk_at_ = approach(talk_at_, float(talk_back_), dt, reduce, 18.f);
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
    if (label == "Up") return {up};
    if (label == "Down") return {down};
    if (label == "Left") return {left};
    if (label == "Right") return {right};
    if (label == "L1") return {l1};
    if (label == "R1") return {r1};
    if (label == "L2") return {l2};
    if (label == "R2") return {r2};
    if (label == "L3") return {l3};
    if (label == "R3") return {r3};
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
    case InfoKind::recovery: return "Your recovery code";
    default: return "About NativeTM";
    }
}

void Model::open_info(InfoKind kind) {
    panel_ = Panel::info;
    panel_info_ = kind;
    panel_open_ = 0;
    bind_row_ = 0;
    capturing_ = false;
}

bool Model::bind_key(int scancode) {
    if (!capturing_ || panel_info_ != InfoKind::keyboard || bind_row_ >= kResetRow) return false;
    if (pad_bind_key(&binds_, kBindOrder[bind_row_], scancode) != 0) return false;
    capturing_ = false;
    dirty_ = true;
    return true;
}

bool Model::bind_pad(int input) {
    if (!capturing_ || panel_info_ != InfoKind::gamepad || bind_row_ >= kResetRow) return false;
    if (pad_bind_pad(&binds_, kBindOrder[bind_row_], input) != 0) return false;
    capturing_ = false;
    dirty_ = true;
    return true;
}

bool Model::keys_default() const {
    PadBindings d;
    pad_bindings_default(&d);
    return std::equal(std::begin(d.key), std::end(d.key), std::begin(binds_.key));
}

bool Model::pads_default() const {
    PadBindings d;
    pad_bindings_default(&d);
    return std::equal(std::begin(d.pad), std::end(d.pad), std::begin(binds_.pad));
}

std::string Model::info_heading() const {
    if (panel_info_ == InfoKind::lobby) return lobby_.friendly ? "Friendly match" : "Ranked lobby";
    if (panel_info_ == InfoKind::person || panel_info_ == InfoKind::talk) return about_;
    if (panel_info_ == InfoKind::leaderboard) return board_shown() == 1 ? "Ranked" : "Level";
    return info_title(panel_info_);
}

void Model::set_online(const OnlineState& o) {
    online_ = o;
    clamp_items();
}

void Model::set_profile(const OnlineProfile* p) {
    profile_known_ = p != nullptr;
    profile_ = p ? *p : OnlineProfile{};
    clamp_items();
}

void Model::set_board(int which, const BoardPage& page) {
    boards_[which == 1] = page;
    board_row_ = std::clamp(board_row_, 0, std::max(0, int(boards_[board_shown() == 1].board.rows.size()) - 1));
}

int Model::board_shown() const {
    if (category_ != kOnline) return -1;
    const std::vector<Item> list = items(kOnline);
    const int at = item_[size_t(kOnline)];
    if (at < 0 || at >= int(list.size()) || list[size_t(at)].action != Action::online_leaderboard) return -1;
    return list[size_t(at)].arg < 0 ? 0 : 1;
}

void Model::ask_text(const std::string& title, const std::string& about, const std::string& start, int at_least, int at_most,
                     Action done, bool anything) {
    text_any_ = anything;
    text_secret_ = false;
    text_ = start;
    text_title_ = title;
    text_about_ = about;
    text_note_.clear();
    text_least_ = at_least;
    text_most_ = at_most;
    text_done_ = done;
    text_key_ = 10;
    text_shift_ = start.empty();
    panel_ = Panel::text;
    panel_open_ = 0;
}

void Model::set_text_secret() {
    text_secret_ = true;
    text_shift_ = false;
}

std::string Model::text_shown() const {
    if (!text_secret_) return text_;
    std::string dots;
    for (const char c : text_)
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) dots += "\xE2\x80\xA2";
    return dots;
}

void Model::show_recovery(const std::string& code) {
    recovery_ = code;
    open_info(InfoKind::recovery);
}

std::string Model::key_label(int key) const {
    static const char keys[] = "1234567890qwertyuiopasdfghjkl-zxcvbnm_";
    if (key == 40) return "Shift";
    if (key == 41) return "Delete";
    if (key == 42) return "Done";
    if (key == 38 || key == 39) return "Space";
    if (key < 0 || key >= kTextKeys) return "";
    static const char marks[] = "!?.,'\":()/";
    if (text_any_ && text_shift_ && key < 10) return std::string(1, marks[key]);
    const char c = keys[key];
    return std::string(1, text_shift_ ? char(std::toupper(static_cast<unsigned char>(c))) : c);
}

void Model::type_text(const std::string& utf8) {
    if (panel_ != Panel::text) return;
    if (text_any_) {
        // Any letters at all, whole ones only.
        for (size_t i = 0; i < utf8.size();) {
            const unsigned char u = static_cast<unsigned char>(utf8[i]);
            const size_t n = std::min(utf8.size() - i, size_t(u < 0x80 ? 1 : u >= 0xF0 ? 4 : u >= 0xE0 ? 3 : 2));
            if (int(text_.size() + n) > text_most_) return;
            if (u == '\n' || u == '\r' || u == '\t') text_ += ' ';
            else if (u >= 0x20 && u != 0x7F) text_.append(utf8, i, n);
            i += n;
            text_shift_ = false;
            text_note_.clear();
        }
        return;
    }
    for (const char c : utf8) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (int(text_.size()) >= text_most_) break;
        if (u >= 128 || !(std::isalnum(u) || c == ' ' || c == '-' || c == '_') || (c == ' ' && text_.empty())) continue;
        text_ += c;
        text_shift_ = false;
        text_note_.clear();
    }
}

Request Model::finish_text() {
    if (panel_ != Panel::text) return {};
    std::string trimmed = text_;
    while (!text_secret_ && !trimmed.empty() && trimmed.back() == ' ') trimmed.pop_back();
    if (int(trimmed.size()) < text_least_) {
        text_note_ = text_least_ == 1 ? std::string("Write something first") : "At least " + std::to_string(text_least_) + " letters";
        return {};
    }
    text_ = trimmed;
    panel_ = Panel::none;
    return {text_done_, 0};
}

Request Model::press_key(int key) {
    if (key == 40) text_shift_ = !text_shift_;
    else if (key == 41) text_input(Input::options);
    else if (key == 42) return finish_text();
    else type_text(key == 38 || key == 39 ? " " : key_label(key));
    return {};
}

void Model::text_input(Input in) {
    int row = text_key_ / 10, col = text_key_ % 10;
    if (row == 4) col = col * 4;  // the wide keys start at 0, 4 and 8
    switch (in) {
    case Input::up: row = std::max(0, row - 1); break;
    case Input::down: row = std::min(4, row + 1); break;
    case Input::left: col = row == 4 ? std::max(0, col - 4) : row == 3 && col >= 8 ? 7 : std::max(0, col - 1); break;
    case Input::right: col = row == 4 ? std::min(8, col + 4) : std::min(9, col + 1); break;
    case Input::options:
        // A whole letter, however many bytes it takes.
        while (!text_.empty() && (static_cast<unsigned char>(text_.back()) & 0xC0) == 0x80) text_.pop_back();
        if (!text_.empty()) text_.pop_back();
        if (text_.empty()) text_shift_ = !text_secret_;
        return;
    case Input::prev_tab:
    case Input::next_tab: text_shift_ = !text_shift_; return;
    default: return;
    }
    text_key_ = row == 4 ? 40 + std::min(2, (col + 1) / 4) : row * 10 + (row == 3 && col == 9 ? 8 : col);
}

std::vector<InfoLine> Model::info(InfoKind kind) const {
    switch (kind) {
    case InfoKind::keyboard:
    case InfoKind::gamepad: {
        const bool keys = kind == InfoKind::keyboard;
        std::vector<InfoLine> out;
        for (int q : kBindOrder)
            out.push_back({pad_button_title(q), keys ? pad_key_name(binds_.key[q]) : pad_input_name(binds_.pad[q])});
        out.push_back({"Reset", keys ? "The usual keys" : "The usual buttons"});
        return out;
    }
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
    if (!keys_default()) {
        char text[512];
        pad_bindings_format_keys(&binds_, text, int(sizeof text));
        out.push_back("--keys");
        out.push_back(text);
    }
    if (!pads_default()) {
        char text[512];
        pad_bindings_format_pad(&binds_, text, int(sizeof text));
        out.push_back("--pad-buttons");
        out.push_back(text);
    }
    if (option("look").value == 1) {
        out.push_back("--smooth-textures");
        out.push_back("on");
    }
    if (option("look").value == 2)
        for (const char* flag : {"--true-colour", "--precise-vertices", "--true-textures"}) {
            out.push_back(flag);
            out.push_back("off");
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
    char text[512];
    if (!keys_default()) {
        pad_bindings_format_keys(&binds_, text, int(sizeof text));
        out << "keys=" << text << '\n';
    }
    if (!pads_default()) {
        pad_bindings_format_pad(&binds_, text, int(sizeof text));
        out << "pad-buttons=" << text << '\n';
    }
    // Marks a file saved since updates could install themselves by default.
    out << "updates.auto=1\n";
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
    bool auto_default_seen = false;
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
        if (key == "keys" || key == "pad-buttons") {
            PadBindings b = binds_;
            const int ok = key == "keys" ? pad_bindings_parse_keys(&b, value.c_str()) : pad_bindings_parse_pad(&b, value.c_str());
            if (ok == 0) binds_ = b;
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
        if (key == "updates.auto") {
            auto_default_seen = true;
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
    // Files saved before updates installed themselves hold the old default,
    // "Ask first"; those now update automatically. Off stays off.
    if (!auto_default_seen)
        for (Option& o : options_)
            if (std::string(o.key) == "updates" && o.choices[size_t(o.value)].second == "ask") o.value = 1;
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
    if (category == kSettings) return {"Picture", "Play", "Launcher"};
    if (category == kMods) return {"Twisted Metal", "Twisted Metal 2", "Twisted Metal III", "Twisted Metal 4", "Small Brawl"};
    if (category == kOnline && online_.available) {
        const int n = people_.waiting();
        return {"Play", n ? "Friends (" + std::to_string(n) + ")" : std::string("Friends"), "Profile", "Leaderboards"};
    }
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
        static const char* const words[] = {"1995. Twelve drivers, one wish, and the streets of Los Angeles.",
                                            "1996. The contest goes on a world tour, from Los Angeles to Hong Kong.",
                                            "1998. A new contest, from Hollywood to the North Pole.",
                                            "1999. Sweet Tooth takes the contest over.",
                                            "2001. The kids' own contest: toy cars, backyards and playgrounds."};
        const GameSlot& g = games_[size_t(it.arg)];
        d.about = words[std::clamp(it.arg, 0, 4)];
        if (g.disc.empty())
            d.lines = {{"1", "Press to choose the disc image you made from your own USA disc: .cue, .bin or .iso"},
                       {"2", "The first start builds the game for this PC, which takes a few minutes"},
                       {"3", "After that it starts right away"}};
        else if (!g.disc_found)
            d.lines = {{"Disc", file_name(g.disc) + " isn't where it was. Press to find it again."}};
        else
            d.lines = {{"Last played", g.last_played ? capital(ago(now_, g.last_played)) : std::string("Not yet")},
                       {"Time played", g.play_secs >= 60 ? duration(g.play_secs) : std::string("None yet")},
                       {"Saves", g.cards == 0 ? std::string("None yet") : g.saved_at > 0 ? capital(ago(now_, g.saved_at)) : std::to_string(g.cards)}};
        break;
    }
    case Action::surprise:
        d.about = "Can't decide? NativeTM will pick one of your ready games and start it. It won't be the one you just played.";
        for (const GameSlot& g : games_)
            if (g.disc_found) d.lines.push_back({g.title, g.last_played ? "Played " + ago(now_, g.last_played) : std::string("Not played yet")});
        break;
    case Action::option: {
        const Option& o = options_[size_t(it.arg)];
        d.about = o.about;
        for (const auto& c : o.choices) d.choices.push_back(c.first);
        d.current = o.value;
        d.usual = o.def;
        break;
    }
    case Action::reset_settings:
        d.about = changed_count() ? "These go back to their defaults. Discs, saves and mods stay as they are."
                                  : "Every setting is at its default, so there is nothing to put back.";
        for (const Option& o : options_)
            if (changed(o)) d.lines.push_back({o.title, o.choices[size_t(o.value)].first});
        break;
    case Action::info: d.lines = info(InfoKind(it.arg)); break;
    case Action::add_disc:
        d.about = "Pick a disc image, or drop one onto this window. NativeTM needs the USA release, as a .cue, .bin or .iso made from your own disc.";
        for (const GameSlot& g : games_) d.lines.push_back({g.title, g.disc_found ? "Added" : g.disc.empty() ? "Not added" : "Disc missing"});
        break;
    case Action::change_disc:
        d.about = "Add " + std::string(games_[size_t(it.arg)].title) + " to see its vehicles turn, change their numbers and bring them into other games.";
        break;
    case Action::edit_stats:
        d.about = "Armor, speed, weapon damage and everything else, for every vehicle at once. Press to open the file. Once you save it, the game uses your numbers.";
        d.lines.push_back({"One vehicle", "Pick it below, then Change its numbers"});
        d.lines.push_back({"Online", "Matches always use the disc's own numbers"});
        break;
    case Action::open_mods:
        d.about = it.arg % 2 ? "Put your own file here with the same name as one on the disc, and the game loads yours. Press to open the folder."
                             : "For programmers: each .c file you put here replaces part of the game's own code. Press to open the folder.";
        if (garage_.game == it.arg / 2) names(it.arg % 2 ? garage_.files : garage_.code);
        break;
    case Action::any_vehicle: {
        d.about = "Rivals can turn up in any vehicle from any Twisted Metal whose disc you've added. Bosses take each other's vehicles, and nobody else gets those. Press to turn it on or off.";
        d.lines.push_back({"New rivals", "Every time you start the game"});
        const auto have = std::count_if(games_.begin(), games_.end(), [](const GameSlot& g) { return g.disc_found; });
        d.lines.push_back({"Discs", have == long(games_.size()) ? std::string("All five games") : std::to_string(have) + " of 5 added"});
        d.lines.push_back({"Your imports", "Used for you; the computer picks its own"});
        break;
    }
    case Action::show_mods:
        d.about = "Drive a vehicle from another Twisted Metal in this one. It keeps its looks, gets a special of its own, and its numbers are scaled to fit. Press to choose a game.";
        d.lines = {{"How many", "As many as you like"}, {"Who drives", "You, a friend or the computer"},
                   {"Your disc", "Never changes; the original cars stay"}, {"Online", "Yours comes along if you both have its disc"}};
        break;
    case Action::open_folder:
        if (Folder(it.arg) == Folder::memcards) {
            d.about = "Each game has two memory cards of its own, kept as files. Copy them to back up your progress. Press to open the folder.";
            for (size_t g = 0; g < games_.size(); ++g)
                if (it.title == games_[g].title)
                    d.lines = {{"Cards used", std::to_string(games_[g].cards) + " of 2"},
                               {"Last saved", games_[g].saved_at > 0 ? capital(ago(now_, games_[g].saved_at)) : std::string("Not yet")}};
        } else {
            d.about = "Where NativeTM keeps everything it makes. Press to open the folder.";
            d.lines = {{"Built games", "Made again from your discs if you delete them"}, {"memcards", "Your saves. Keep these."},
                       {"mods", "Your numbers, files, code and imports"}};
        }
        break;
    case Action::online_ranked:
        d.about = "The server draws a game and a level for every match. You pick your car; NativeTM does the rest.";
        for (size_t g = 0; g < games_.size(); ++g)
            if (g < online_.ranked_open.size() && online_.ranked_open[g])
                d.lines.push_back({games_[g].title, !games_[g].disc.empty() && games_[g].disc_found ? "In your draw" : "Add its disc"});
        break;
    case Action::find_player:
        d.about = "Look someone up by name to see their profile, add them, send them a message or invite them to a match.";
        d.lines = {{"Friends", std::to_string(std::count_if(people_.all.begin(), people_.all.end(), [](const Person& p) { return p.tie == Person::Tie::friends; }))},
                   {"Friendly matches", "A random game and level, some XP, and no rating at stake"},
                   {"Messages", "Kept on the server, where whoever runs it could read them"}};
        break;
    case Action::none:
        if (category_ == kOnline && tab_[kOnline] == 1) {
            d.about = "Your friends and messages are kept on the server, so they show up again once it answers.";
            break;
        }
        if (category_ == kOnline && online_.available)
            d.about = it.detail + (it.detail.rfind("Needs", 0) == 0 ? ". Add one under Games first." : ".");
        break;
    case Action::online_sign_in:
        if (it.arg == kSignUp) d.about = "Pick a name nobody else has and a password. No e-mail, no browser. The name is what everyone online sees.";
        else if (it.arg == kSignInName) d.about = "For an account made in NativeTM. Your password stays on this PC: the server only gets a key made from it.";
        else if (it.arg == kRecover) d.about = "Type the recovery code you got with your account and choose a new password. Every PC signed in with the old one is signed out.";
        else d.about = "Your browser opens to sign you in, or to make your account if you're new. NativeTM never sees that password and only keeps your account's number.";
        d.lines = {{"Ranked", "One rating and tier across all five games"}, {"Progress", "XP and levels, with colours and titles to unlock"},
                   {"Seasons", "A new one every three months"}};
        break;
    case Action::online_sign_out: d.about = "Signs you out on this PC. Your level, rating and matches will be here when you come back."; break;
    case Action::update:
        d.about = "A newer NativeTM is out. It downloads, puts itself in place and restarts. Games, saves and mods stay as they are.";
        d.lines = {{"Now", version_ == "dev" ? std::string("Development build") : version_}, {"New", update_tag_}};
        if (update_bytes_ > 0) d.lines.push_back({"Download", std::to_string((update_bytes_ + (1 << 19)) >> 20) + " MB"});
        break;
    case Action::self_test:
        d.about = "Builds and runs a tiny program. If that works, your games will build too. It takes a few seconds.";
        break;
    case Action::quit: d.about = "Your settings are saved. See you next time."; break;
    default: break;
    }
    return d;
}

}  // namespace nativetm::launcher

namespace nativetm::launcher {

void Model::apply_changes(const std::string& text) {
    static const char* const kMenu[] = {"scale",  "anti-aliasing", "look",  "widescreen", "filter",
                                        "fullscreen", "vsync",     "smoothing", "volume", "music", "effects"};
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        for (const char* k : kMenu) {
            if (key != k) continue;
            const Option& o = option(k);
            for (size_t i = 0; i < o.choices.size(); ++i)
                if (o.choices[i].second == value) set_option(k, int(i));
        }
    }
}

}  // namespace nativetm::launcher
