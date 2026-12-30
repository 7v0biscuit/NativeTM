// The menu over a running game: Resume, Picture, Sound, Controls and Quit to
// launcher. Its settings are the launcher's own (names, choices, values), so a
// change made here means the same as one made in the launcher.
#ifndef NATIVETM_INGAME_MENU_H
#define NATIVETM_INGAME_MENU_H

#include <cstdint>
#include <string>
#include <vector>

#include "model.h"

namespace nativetm::ingame {

enum class In { up, down, left, right, confirm, back };

struct Event {
    enum Kind { none, closed, changed, quit } kind = none;
    std::string key, value;  // changed: the launcher key and the chosen value
};

class Menu {
public:
    enum class Page { main, picture, sound, controls, quit };

    // online: the match keeps going while the menu is open.
    explicit Menu(bool online);

    // The current choice of a setting, by its launcher value ("on", "40").
    // Unknown keys and values are ignored.
    void set(const std::string& key, const std::string& value);
    void open();
    void close();
    bool is_open() const { return open_; }
    Event input(In in);

    Page page() const { return page_; }
    int selected() const { return selected_; }
    std::string title() const;
    std::vector<std::string> rows() const;  // shown text of each row
    std::string value_text(int row) const;  // a setting row's shown choice, else ""
    std::vector<std::string> notes() const; // lines under the title
    std::string about() const;              // the selected setting's description, else ""
    bool selectable() const { return page_ != Page::controls; }
    // Counts every change to what is shown, so a drawing can be kept.
    uint32_t serial() const { return serial_; }

    // Draws the menu into w x h ARGB pixels (as SDL_PIXELFORMAT_ARGB8888):
    // alpha 0 everywhere when closed, a dimming veil over the game with the
    // menu panel on it when open.
    void draw(uint32_t* argb, int w, int h) const;
    // Where row `row`'s middle is drawn, for a w x h drawing.
    float row_y(int row, int w, int h) const;

private:
    const std::vector<const char*>& keys() const;  // the settings on this page
    void go(Page p, int row);

    bool online_;
    bool open_ = false;
    Page page_ = Page::main;
    int selected_ = 0;
    uint32_t serial_ = 0;
    launcher::Model model_;
};

}  // namespace nativetm::ingame

#endif
