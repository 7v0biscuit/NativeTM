// What the launcher shows and how it moves: the categories along the top, the
// items under each, the settings and where each game's disc is. Nothing here
// touches the window, so all of it can be tested without one.
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "online_data.h"
#include "pad_map.h"
#include "people_data.h"

namespace nativetm::launcher {

enum class Icon {
    wheel, sliders, gamepad, memcard, gear,  // categories
    play, disc, option, keyboard, folder, info, wrench, power, monitor, chip, motion,
    resolution, widescreen, pixels, fullscreen, gauge, colour, vertices, floor,  // one per setting
    remove, reset, more, back,
    dice,  // "Surprise me"
    globe, trophy, person,  // Online: the category, leaderboards, a profile
    target, bolt, pencil,   // finding a match, quick input, a name
    car, tools, stats, files, code, import, save, card, sound, burst,  // the mod tools
    search, chat, picture, no_entry,  // other players
};

enum class Action {
    none, play, add_disc, option, info, open_folder, self_test, quit,
    change_disc,     // choose another disc image for a game, without starting it
    forget_disc,     // take a game's disc off the list (handled in the model)
    reset_option,    // put one setting back to its default (handled in the model)
    reset_settings,  // ask, then put every setting back (handled in the model)
    surprise,        // let the launcher pick one of the ready games and start it
    show_disc,       // open the folder a game's disc image is in
    update,          // download the newer NativeTM release and restart into it
    online_sign_in,      // arg: a SignIn
    copy_recovery,       // the recovery code on show, to the clipboard
    online_profile,      // fetch and show the player's own profile
    online_ranked,       // join the ranked queue
    online_leaderboard,  // arg -1: Level, 0: Ranked
    online_sign_out,
    online_leave,        // Back on the lobby: leave the queue or lobby
    online_name,         // the name typed in text() is the player's new one
    online_look,         // use unlock arg: kind * 1000 + id
    choose_look,         // list the unlocks of kind arg (handled in the model)
    choose_name,         // type a new name (handled in the model)
    text_cancelled,      // the text screen was closed without an answer
    open_mods,           // open a mods folder: game * 2, plus 1 for its files folder
    edit_stats,          // open the stats file of game arg
    vehicle,             // a vehicle's row: opens its menu (handled in the model)
    vehicle_bio,         // turn to the next page about the vehicle, then back to it
    tune_vehicle,        // change its numbers on its card (handled in the model)
    change_number,       // tuning: move the picked number by arg steps
    reset_number,        // tuning: put the picked number back as on the disc
    vehicle_sound,       // play the vehicle's next sound
    save_vehicle,        // write its model, textures, sounds and bio as plain files
    show_mods,           // turn the Mods page to game arg (handled in the model)
    import_vehicle,      // bring the vehicle shown into game arg
    drive_import,        // who drives the imported vehicle shown: 0 nobody, 1, 2, 3 the computer
    remove_import,
    any_vehicle,         // the computer picks from every vehicle of every game in game arg, or stops
    choose_special,      // list the specials the imported vehicle can fire (handled in the model)
    import_special,      // it fires number arg of Garage::specials; -1: the nearest to its own
    // Other players. Who it is about is Model::about().
    find_player,         // type a name to look for (handled in the model)
    find_text,           // look for the players text() names
    person,              // a player's row: opens their menu (handled in the model)
    see_person,          // open a player's page (handled in the model)
    person_tie,          // arg: a PersonTie
    open_talk,           // show the conversation; the app reads it from the server
    write_message,       // type a message (handled in the model)
    send_message,        // text() is the message
    play_with,           // invite them to a friendly match
    play_join,           // yes to their invitation
    play_refuse,         // no to it
    choose_picture,      // the profile picture: arg 0 picks a file, 1 uses the one on show, 2 drops it again
    remove_picture,
};

// The PlayStation buttons, as bits, for showing which ones are held down on
// the Keyboard and Gamepad pages.
namespace button {
enum : unsigned {
    up = 1u << 0, down = 1u << 1, left = 1u << 2, right = 1u << 3,
    cross = 1u << 4, circle = 1u << 5, square = 1u << 6, triangle = 1u << 7,
    l1 = 1u << 8, r1 = 1u << 9, l2 = 1u << 10, r2 = 1u << 11,
    start = 1u << 12, select = 1u << 13, l3 = 1u << 14, r3 = 1u << 15,
};
}  // namespace button
// The buttons an info line on the Keyboard or Gamepad page is about, in the
// order its keys are listed ("L1  /  R1" gives l1 then r1). Empty for others.
std::vector<unsigned> line_buttons(const std::string& label);
enum PersonTie { kAdd, kAccept, kRemove, kBlock, kUnblock, kReport };
enum class InfoKind { keyboard, gamepad, about, leaderboard, lobby, person, talk, recovery };
// The ways into an account: Action::online_sign_in's arg.
enum SignIn { kSignInDiscord, kSignInGitHub, kSignUp, kSignInName, kRecover };
// What the Online category knows, kept up to date by the app.
struct OnlineState {
    bool available = false;  // this build has a NativeTM server set up
    bool signed_in = false;
    // Which ways of signing in the server takes, and whether it isn't there.
    bool by_name = true, by_discord = true, by_github = true, silent = false;
    std::vector<bool> ranked_open;  // per game: it can be drawn in ranked play
    struct Unlock {
        int kind = 0, id = 0, level = 1;  // kind: 0 icon, 1 colour, 2 title
        std::string name;
        int tier = 0;  // given by reaching this tier in ranked play instead (1 Bronze to 6 Champion)
    };
    std::vector<Unlock> unlocks;  // what the levels give, in level order, then the ranks
};
// The Mods page: one game's mods and vehicles, kept up to date by the app.
struct GarageRow {
    std::string name;
    int changed = 0;  // how many of its numbers a mod changes
    bool bio = false;
    int numbers = 0;  // how many it has
    bool sounds = false;
    std::string from = {};  // brought in from this game; empty: the game's own
    int driver = 0;    // who drives one brought in: 0 nobody, 1, 2, 3 the computer
    std::string special = {};    // what one brought in fires
    bool special_chosen = false;  // by the player
    bool boss = false;  // only the game's bosses get it from the computer
};
struct Garage {
    int game = -1;  // -1: no game with a disc yet
    bool imports = false;       // vehicles from the other games can be brought in
    bool any = false;           // the computer picks from every vehicle of every game
    std::vector<std::pair<int, std::string>> imports_to;  // the games its own vehicles can go to: which, and its title
    std::vector<GarageRow> rows;  // those brought in, then its own; empty: this game's models can't be shown yet
    std::vector<std::string> specials;  // those a vehicle brought in can fire
    int numbers_changed = 0;
    std::vector<std::string> files, code;  // the mods it has
};
enum class Folder { memcards, data };

struct Item {
    Icon icon = Icon::option;
    std::string title, detail;
    Action action = Action::none;
    int arg = 0;  // game, option or info index, depending on the action
    std::string value = {};    // short, at the right of the row: a setting's choice, how many
    std::string section = {};  // the group it is in; the first of each shows its name
    std::string who = {};      // the player it is about
};

struct Category {
    Icon icon;
    const char* name;
};

struct GameSlot {
    const char* boot;   // boot executable named by SYSTEM.CNF
    const char* id;     // games/<id>
    const char* title;  // shown name
    const char* badge;  // short mark on its tile: 1, 2, III, 4, SB
    std::string disc;   // remembered disc image, empty when not added yet
    bool disc_found = false;
    long long last_played = 0;  // unix seconds, 0 when never played from the menu
    long long play_secs = 0;    // time spent in the game from the menu, in total
    int cards = 0;              // memory card files on disk (filled in by the app)
    long long saved_at = 0;     // when a card last changed, unix seconds
};

// One setting with a fixed list of choices.
struct Option {
    const char* key;    // name in launcher.ini
    const char* title;  // shown name
    const char* about;  // one line under the title
    const char* flag;   // game option, or "" for launcher-only settings
    std::vector<std::pair<std::string, std::string>> choices;  // shown text, option value
    int def = 0;    // default choice
    int value = 0;  // current choice
    bool flag_only = false;  // the option is only present ("--fullscreen") when on
};

enum class Input { left, right, up, down, confirm, back, options, first, last, page_up, page_down, prev_tab, next_tab };

struct Request {
    Action action = Action::none;
    int arg = 0;
};

struct InfoLine {
    std::string label, value;
};

// One line of an item's options menu (the XMB's triangle menu).
struct MenuEntry {
    Icon icon;
    std::string label;
    Request request;
    bool danger = false;  // drawn in red: it removes or resets something
    std::string value = {};  // at the right: the level that unlocks it
    bool locked = false;
    int look = -1;  // drawn as itself: 0 an emblem, 1 a colour
};

class Model {
public:
    explicit Model(bool windows);

    // Categories and their items, built from the current state.
    const std::vector<Category>& categories() const { return categories_; }
    std::vector<Item> items(int category) const;

    std::vector<GameSlot>& games() { return games_; }
    const std::vector<GameSlot>& games() const { return games_; }
    std::vector<Option>& options() { return options_; }
    const std::vector<Option>& options() const { return options_; }
    int option_index(const char* key) const;
    const Option& option(const char* key) const { return options_[size_t(option_index(key))]; }
    void set_option(const char* key, int value);

    // Navigation. Returns what the app has to do (play, open a dialog...).
    Request input(Input in);
    // Goes up by one each time a row is pressed, by key, button or click.
    int presses() const { return presses_; }
    // Mouse clicks: pick an item, or press it. Moving the mouse picks nothing.
    void point(int category, int item);
    Request press(int category, int item);
    // Choosing a value in the open options panel with the mouse.
    void point_choice(int choice);
    Request press_choice(int choice);
    // Moves the animated positions towards their targets.
    void update(double dt, bool reduce_motion);

    int category() const { return category_; }
    int item(int category) const { return item_[size_t(category)]; }
    float category_at() const { return category_at_; }
    float item_at(int category) const { return item_at_[size_t(category)]; }
    // How fast the bar and a list are moving, in places a second. The scene
    // uses it to let things lean, stretch and trail behind a quick move.
    float category_speed() const { return category_vel_; }
    float item_speed(int category) const { return item_vel_[size_t(category)]; }
    // Opens the menu on the game played most recently, so it starts where
    // the player left off. Does nothing when no game has been played.
    void select_recent();
    // The game played most recently from the menu, or -1.
    int recent_game() const;
    // A short line that greets the player by the time of day (0 to 24, or
    // below 0 when unknown) and says where they left off.
    std::string welcome(float hour) const;
    // What the footer takes turns saying when nothing else needs saying: the
    // welcome first, then a few small facts about the player's games.
    std::vector<std::string> footer_lines(float hour) const;

    enum class Panel { none, options, info, menu, tune, text };
    Panel panel() const { return panel_; }
    int panel_option() const { return panel_option_; }
    int panel_choice() const { return panel_choice_; }
    float panel_choice_at() const { return panel_choice_at_; }
    InfoKind panel_info() const { return panel_info_; }
    // The open options menu: its title and lines, and the line picked.
    const std::string& menu_title() const { return menu_title_; }
    const std::vector<MenuEntry>& menu() const { return menu_; }
    int menu_choice() const { return menu_choice_; }
    float menu_choice_at() const { return menu_choice_at_; }
    // Whether the selected item has an options menu.
    bool has_menu() const;
    void point_menu(int entry);
    Request press_menu(int entry);
    float panel_open() const { return panel_open_; }
    void close_panel() { panel_ = Panel::none; }

    std::vector<InfoLine> info(InfoKind kind) const;
    static const char* info_title(InfoKind kind);
    // The open info panel's heading (an online page's own title).
    std::string info_heading() const;
    // Opens an info panel, as pressing its row does.
    void open_info(InfoKind kind);
    // Remapping on the Keyboard and Gamepad pages: the selected row (16 is
    // Reset), whether the next key or pad input is wanted, and taking it.
    // bind_key and bind_pad do nothing unless waiting; false if refused.
    int bind_row() const { return bind_row_; }
    bool capturing() const { return capturing_; }
    bool bind_key(int scancode);
    bool bind_pad(int input);
    void cancel_capture() { capturing_ = false; }
    const PadBindings& bindings() const { return binds_; }
    // A new account's recovery code, on show until its page is closed.
    void show_recovery(const std::string& code);
    const std::string& recovery() const { return recovery_; }

    // Online: what the category shows, and the pages the app fetched.
    void set_online(const OnlineState& o);
    const OnlineState& online() const { return online_; }
    void set_profile(const OnlineProfile* p);  // nullptr: not known (yet)
    const OnlineProfile* profile() const { return profile_known_ ? &profile_ : nullptr; }
    struct BoardPage {
        bool known = false, loading = false;
        std::string note;  // why there is nothing to show
        Board board;
    };
    // The leaderboards: 0 is Level, 1 is Ranked.
    void set_board(int which, const BoardPage& page);
    const BoardPage& board(int which) const { return boards_[which == 1]; }
    int board_shown() const;  // the one the picked row is about, or -1
    int board_row() const { return board_row_; }
    float board_row_at() const { return board_row_at_; }
    void set_lobby(const Lobby& l) { lobby_ = l; }
    const Lobby& lobby() const { return lobby_; }

    // The other players. The app hands on every line from the server; the row
    // that was picked stays picked when the lists change under it.
    PeopleNews people_line(const std::string& line);
    People& people() { return people_; }
    const People& people() const { return people_; }
    // Who the open page, menu or conversation is about.
    const std::string& about() const { return about_; }
    // Whose page is on the stage: the open page's, or the picked row's. "" for nobody's.
    std::string shown_person() const;
    void open_talk(const std::string& name);
    void ask_message(const std::string& draft);  // to about()
    float talk_scroll() const { return talk_at_; }  // in lines back from the newest
    void set_talk_reach(float most) { talk_most_ = most; }  // how far back it goes, from the scene
    // The picture chosen from a file is on show, to use or not.
    void offer_picture();
    bool picture_offered() const { return picture_offered_; }
    bool can_play() const;  // a disc is there for a game that is open

    // Typing a line of text, on the keyboard or on keys on the screen. The
    // app gets the action once the text is long enough and Done is pressed.
    void ask_text(const std::string& title, const std::string& about, const std::string& start, int at_least, int at_most,
                  Action done, bool anything = false);
    // What is being asked for is a password: dots stand for its letters.
    void set_text_secret();
    bool text_secret() const { return text_secret_; }
    std::string text_shown() const;
    void forget_text() { text_.assign(text_.size(), '\0'), text_.clear(); }
    bool text_anything() const { return text_any_; }
    const std::string& text() const { return text_; }
    const std::string& text_title() const { return text_title_; }
    const std::string& text_about() const { return text_about_; }
    const std::string& text_note() const { return text_note_; }
    void set_text_note(const std::string& n) { text_note_ = n; }
    int text_limit() const { return text_most_; }
    static constexpr int kTextKeys = 43;  // four rows of ten, then three wide ones
    int text_key() const { return text_key_; }
    std::string key_label(int key) const;
    void type_text(const std::string& utf8);
    Request finish_text();

    // Some categories are split into tabs; items() lists the open tab's rows.
    static constexpr int kGames = 0, kSettings = 1, kMods = 2, kSaves = 3, kOnline = 4, kSystem = 5;
    std::vector<std::string> tabs(int category) const;
    int tab(int category) const { return tab_[size_t(category)]; }
    void set_tab(int category, int tab);

    // What the card beside the list says about the picked row.
    struct Detail {
        std::string title, about;
        std::vector<std::string> choices;  // of a setting
        int current = -1, usual = -1;
        std::vector<InfoLine> lines;
    };
    Detail detail() const;

    // The Mods page, a tab per game. The app fills it in for garage_game().
    static constexpr int kModRows = 3;  // rows above the vehicles, and two more to import some
    int mod_rows() const { return kModRows + (garage_.imports ? 2 : 0); }
    void set_garage(const Garage& g);
    const Garage& garage() const { return garage_; }
    int garage_game() const;    // the game it shows, or -1 while its disc is missing
    int garage_vehicle() const;  // the vehicle pointed at or picked, or -1
    // The mouse is over this item of the Mods page (-1: over none). It
    // shows that vehicle without moving the list.
    void hover_vehicle(int item) { garage_hover_ = panel_ == Panel::tune || item < mod_rows() ? -1 : item; }
    // Changing a vehicle's numbers: which one is picked, or -1 when not.
    int tune_row() const { return panel_ == Panel::tune ? tune_row_ : -1; }
    // A click on a number: starts changing them with it picked, or once it is
    // picked moves it by steps.
    Request press_number(int row, int steps);

    // The clock, for "played 2 days ago". The app sets it once a second.
    void set_now(long long unix_secs) { now_ = unix_secs; }
    long long now() const { return now_; }
    // A game was played from the menu for this long, ending now.
    void record_play(int game, long long seconds);
    // Goes up by one each time a game is played and closed, so the scene can
    // say welcome back. The last session's game and length, and a line about it.
    int sessions() const { return sessions_; }
    int last_session_game() const { return session_game_; }
    long long last_session_secs() const { return session_secs_; }
    std::vector<std::string> welcome_back() const;
    // The games whose disc is ready to play.
    int ready_count() const;
    // The game "Surprise me" picks: a ready game, not the one played last when
    // there is a choice. Changes with the clock and each press. -1 if none.
    int surprise_pick() const;
    // "Played yesterday  Â·  3 h 10 min", or "Not played yet".
    std::string played_text(int game) const;
    std::string saves_text(int game) const;
    static std::string ago(long long now, long long then);
    static std::string duration(long long secs);
    // Settings that differ from their default.
    static bool changed(const Option& o) { return o.value != o.def; }
    int changed_count() const;

    // The game options for the chosen settings.
    std::vector<std::string> game_args() const;
    bool reduce_motion() const;
    bool rebuild_next() const;

    // Updates: the setting, this build's version, and a newer release found
    // on GitHub (shown as an item at the top of System).
    bool updates_automatic() const;
    bool updates_off() const;
    void set_version(const std::string& v) { version_ = v; }
    const std::string& version() const { return version_; }
    void set_update(const std::string& tag, long long bytes);
    void clear_update() { update_tag_.clear(); update_bytes_ = 0; }
    const std::string& update_tag() const { return update_tag_; }

    // launcher.ini: settings and each game's disc.
    std::string save() const;
    void load(const std::string& text);
    // Settings changed in the in-game menu (key=value lines, as the game
    // writes them with --settings-out). Only the menu's own settings are
    // taken; anything unknown is left out.
    void apply_changes(const std::string& text);
    // Where the launcher's own window was last, so it opens there again.
    struct WindowPlace {
        bool known = false;
        int x = 0, y = 0, w = 1280, h = 720;
        bool full = false;
    };
    const WindowPlace& window_place() const { return window_; }
    void set_window_place(const WindowPlace& w);

    bool dirty() const { return dirty_; }
    void clear_dirty() { dirty_ = false; }

    // The game a boot executable belongs to, or -1.
    int game_for_boot(const std::string& boot_file) const;

private:
    Request activate(const Item& it);
    void open_menu(const Item& it);
    void open_reset_menu();
    void open_person_menu(const std::string& name);
    void show_menu(int first);
    Request menu_confirm();
    void text_input(Input in);
    Request press_key(int key);
    void clamp_items();

    std::vector<Category> categories_;
    std::vector<GameSlot> games_;
    std::vector<Option> options_;
    int presses_ = 0;
    int tune_row_ = 0;
    int category_ = 0;
    std::vector<int> item_;
    float category_at_ = 0, category_vel_ = 0, category_aim_ = 0;
    std::vector<float> item_at_, item_vel_, item_aim_;
    Panel panel_ = Panel::none;
    int panel_option_ = 0, panel_choice_ = 0;
    float panel_choice_at_ = 0, panel_open_ = 0, panel_choice_vel_ = 0, panel_choice_aim_ = 0;
    float panel_open_vel_ = 0, panel_open_aim_ = 0;
    InfoKind panel_info_ = InfoKind::about;
    PadBindings binds_{};
    int bind_row_ = 0;
    bool capturing_ = false;
    bool keys_default() const;
    bool pads_default() const;
    std::string menu_title_;
    std::vector<MenuEntry> menu_;
    int menu_choice_ = 0;
    float menu_choice_at_ = 0, menu_choice_vel_ = 0, menu_choice_aim_ = 0;
    long long now_ = 0;
    bool dirty_ = false;
    WindowPlace window_;
    int sessions_ = 0, session_game_ = -1;
    long long session_secs_ = 0;
    std::string version_ = "dev", update_tag_;
    Garage garage_;
    int garage_hover_ = -1;
    std::vector<int> tab_;
    std::map<std::pair<int, int>, int> tab_item_;  // the row each tab was left on
    bool mods_tab_set_ = false;  // until then it opens on the first game with a disc
    OnlineState online_;
    OnlineProfile profile_;
    bool profile_known_ = false;
    BoardPage boards_[2];
    int board_row_ = 0;
    float board_row_at_ = 0, board_row_vel_ = 0, board_row_aim_ = 0;
    Lobby lobby_;
    People people_;
    PeopleReader people_reader_;
    std::string about_;
    bool menu_over_page_ = false;  // Back from the menu goes back to the page
    bool page_over_board_ = false;
    bool picture_offered_ = false;
    int talk_back_ = 0;
    float talk_at_ = 0, talk_most_ = 0;
    std::string text_, text_title_, text_about_, text_note_;
    int text_least_ = 0, text_most_ = 16, text_key_ = 10;
    bool text_shift_ = true, text_any_ = false, text_secret_ = false;
    std::string recovery_;
    Action text_done_ = Action::none;
    long long update_bytes_ = 0;
};

}  // namespace nativetm::launcher
