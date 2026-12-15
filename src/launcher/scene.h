// Draws the launcher: a burnt-orange XMB. A smoky arena sky, ribbons of fire in
// place of the XMB's waves, rising embers and a radar sweeping in the corner,
// with the category row and item column on top.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "canvas.h"
#include "model.h"
#include "text.h"

namespace nativetm::launcher {

struct Hit {
    Rect area;
    int category = -1;  // -1: not a category or item
    int item = -1;      // -1 with a category: the category's icon
    int choice = -1;    // a value in the options panel
    bool panel = false; // inside the open panel
};

struct SceneState {
    double time = 0;          // seconds since the launcher opened
    std::string clock, date;  // already formatted for the user's locale
    int controllers = 0;
    bool pad_hints = false;   // show controller buttons instead of keys
    std::string status;
    bool busy = false, error = false;
};

class Scene {
public:
    explicit Scene(const Fonts& fonts) : fonts_(fonts) {}
    void draw(Canvas& c, const Model& m, const SceneState& s);
    const std::vector<Hit>& hits() const { return hits_; }

private:
    void add_hit(const Hit& hit);
    void build_backdrop(int w, int h);
    void draw_fire(Canvas& c, double t, bool still);
    void draw_radar_sweep(Canvas& c, double t, bool still);
    void draw_embers(Canvas& c, double t, bool still);
    void draw_header(Canvas& c, const SceneState& s, float enter);
    void draw_xmb(Canvas& c, const Model& m, const SceneState& s, float enter);
    void draw_panel(Canvas& c, const Model& m, const SceneState& s, float rowY, float enter);
    void draw_footer(Canvas& c, const Model& m, const SceneState& s, float enter);
    void draw_selection(Canvas& c, Rect r, float strength, double t, bool still);
    void draw_badge(Canvas& c, const GameSlot& g, float cx, float cy, float size, float alpha, float ignite);
    void draw_flames(Canvas& c, double t, bool still);
    // A shower of sparks thrown from (x, y), age seconds after it started.
    void draw_sparks(Canvas& c, float x, float y, float age, uint32_t seed, int count, float dir, float spread,
                     float speed);
    // Chrome text with its baseline at y.
    void chrome_text(Canvas& c, const Font& f, const std::string& text, float px, float x, float y, float tracking,
                     float glint, float heat, float glow, float alpha);

    const Fonts& fonts_;
    Canvas backdrop_;
    int bw_ = 0, bh_ = 0;
    float u_ = 1;  // layout unit: 1 at 1280x720
    float radar_x_ = 0, radar_y_ = 0, radar_r_ = 0;
    std::vector<Hit> hits_;
    bool last_was_options_ = false;  // what the panel showed, kept while it closes
    // When the selection last moved, for the animations that follow a move.
    int last_category_ = -1, last_item_ = -1;
    double category_moved_ = -10, item_moved_ = -10;
    uint32_t moves_ = 0;
    bool still_ = false;  // reduced motion, for this frame
};

// Draws one of the launcher's line icons centred on (cx, cy).
void draw_icon(Canvas& c, Icon icon, float cx, float cy, float size, Color col, float alpha);

// Text helpers used by the scene.
std::string ellipsize(const Font& f, const std::string& text, float px, float max_width);
std::vector<std::string> wrap(const Font& f, const std::string& text, float px, float max_width);

}  // namespace nativetm::launcher
