// What the launcher shows and how it moves: the categories along the top, the
// items under each, the settings and where each game's disc is. Nothing here
// touches the window, so all of it can be tested without one.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace nativetm::launcher {

enum class Icon {
    wheel, sliders, gamepad, memcard, gear,  // categories
    play, disc, option, keyboard, folder, info, wrench, power, monitor, chip, motion,
    resolution, widescreen, pixels, fullscreen, gauge, colour, vertices,  // one per setting
    remove, reset, more, back,
};

enum class Action {
    none, play, add_disc, option, info, open_folder, self_test, quit,
    change_disc,     // choose another disc image for a game, without starting it
    forget_disc,     // take a game's disc off the list (handled in the model)
    reset_option,    // put one setting back to its default (handled in the model)
    reset_settings,  // ask, then put every setting back (handled in the model)
};
enum class InfoKind { keyboard, gamepad, about };
enum class Folder { memcards, data };

struct Item {
    Icon icon = Icon::option;
    std::string title, detail;
    Action action = Action::none;
    int arg = 0;  // game, option or info index, depending on the action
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

enum class Input { left, right, up, down, confirm, back, options, first, last, page_up, page_down };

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

    enum class Panel { none, options, info, menu };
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

    // The clock, for "played 2 days ago". The app sets it once a second.
    void set_now(long long unix_secs) { now_ = unix_secs; }
    long long now() const { return now_; }
    // A game was played from the menu for this long, ending now.
    void record_play(int game, long long seconds);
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

    // launcher.ini: settings and each game's disc.
    std::string save() const;
    void load(const std::string& text);
    bool dirty() const { return dirty_; }
    void clear_dirty() { dirty_ = false; }

    // The game a boot executable belongs to, or -1.
    int game_for_boot(const std::string& boot_file) const;

private:
    Request activate(const Item& it);
    void open_menu(const Item& it);
    void open_reset_menu();
    Request menu_confirm();
    void clamp_items();

    std::vector<Category> categories_;
    std::vector<GameSlot> games_;
    std::vector<Option> options_;
    std::vector<int> settings_shown_, system_shown_;
    int presses_ = 0;
    int category_ = 0;
    std::vector<int> item_;
    float category_at_ = 0, category_vel_ = 0, category_aim_ = 0;
    std::vector<float> item_at_, item_vel_, item_aim_;
    Panel panel_ = Panel::none;
    int panel_option_ = 0, panel_choice_ = 0;
    float panel_choice_at_ = 0, panel_open_ = 0, panel_choice_vel_ = 0, panel_choice_aim_ = 0;
    float panel_open_vel_ = 0, panel_open_aim_ = 0;
    InfoKind panel_info_ = InfoKind::about;
    std::string menu_title_;
    std::vector<MenuEntry> menu_;
    int menu_choice_ = 0;
    float menu_choice_at_ = 0, menu_choice_vel_ = 0, menu_choice_aim_ = 0;
    long long now_ = 0;
    bool dirty_ = false;
};

}  // namespace nativetm::launcher
