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
};

enum class Action { none, play, add_disc, option, info, open_folder, self_test, quit };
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

enum class Input { left, right, up, down, confirm, back };

struct Request {
    Action action = Action::none;
    int arg = 0;
};

struct InfoLine {
    std::string label, value;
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
    // Mouse: point at an item (hover) or press it.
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

    enum class Panel { none, options, info };
    Panel panel() const { return panel_; }
    int panel_option() const { return panel_option_; }
    int panel_choice() const { return panel_choice_; }
    float panel_choice_at() const { return panel_choice_at_; }
    InfoKind panel_info() const { return panel_info_; }
    float panel_open() const { return panel_open_; }
    void close_panel() { panel_ = Panel::none; }

    std::vector<InfoLine> info(InfoKind kind) const;
    static const char* info_title(InfoKind kind);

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
    void clamp_items();

    std::vector<Category> categories_;
    std::vector<GameSlot> games_;
    std::vector<Option> options_;
    std::vector<int> settings_shown_, system_shown_;
    int category_ = 0;
    std::vector<int> item_;
    float category_at_ = 0;
    std::vector<float> item_at_;
    Panel panel_ = Panel::none;
    int panel_option_ = 0, panel_choice_ = 0;
    float panel_choice_at_ = 0, panel_open_ = 0;
    InfoKind panel_info_ = InfoKind::about;
    bool dirty_ = false;
};

}  // namespace nativetm::launcher
