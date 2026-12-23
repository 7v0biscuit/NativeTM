// Draws the launcher: a dark XMB in black and blood red. A cold smoky sky,
// red ribbons in place of the XMB's waves, low fog and falling ash, with the
// category row and item column on top.
#pragma once
#include <cmath>
#include <cstdint>
#include <map>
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
    int tab = -1;       // a tab of the category
    int number = -1;    // one of the vehicle's numbers
    int steps = 0;      // how far a click there moves it
    bool tile = false;  // the item's picture beside the list, not its row
};

// The picked vehicle: its turning picture and its numbers.
// The ground under a vehicle's picture: it turns with the vehicle and passes
// under it as its wheels roll.
struct Ground {
    float turn = 0;     // the picture's, in radians
    float rolled = 0;   // the wheels', in radians
    float at = 0.74f;   // how far down the picture it is
};
// Where a point on the ground is, seen from the vehicle: across it and along
// it. right and near: from the middle, as drawn, both from -1 to 1.
struct GroundPoint {
    float across, along;
};
inline GroundPoint ground_point(float right, float near, float turn) {
    const float c = std::cos(turn), s = std::sin(turn);
    return {right * c - near * s, -right * s - near * c};
}

struct VehicleCard {
    std::string name, note;  // note: shown instead of a picture that isn't there
    int game = 0;            // which game it is from: its name, colours and stage
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;  // 0xAABBGGRR
    Ground ground;
    struct Stat {
        std::string label, value;
        float share = 0;
        bool changed = false;
    };
    std::vector<Stat> stats;
    std::vector<InfoLine> facts;  // what else there is to know, in a few words each
    bool page = false;  // the picture is a bio page and takes the whole card
};

// A vehicle of the picked game, turning on the Games page.
struct Hero {
    int game = -1, width = 0, height = 0;
    const std::vector<uint32_t>* pixels = nullptr;  // 0xAABBGGRR
    std::string name;
    Ground ground;
    float shown = 0;  // 0 to 1: how far it has faded in
};

// Someone's profile picture, ready to draw: square, 0xAABBGGRR.
struct Face {
    int side = 0;
    std::vector<uint32_t> pixels;
};

struct SceneState {
    double time = 0;          // seconds since the launcher opened
    std::string clock, date;  // already formatted for the user's locale
    float hour = -1;          // local time of day, 0 to 24 (below 0: unknown)
    int controllers = 0;
    bool pad_hints = false;   // show controller buttons instead of keys
    std::string status;
    bool busy = false, error = false;
    // While a game is got ready: its title and when the work began. The
    // launcher shows a progress card instead of the bare status line.
    std::string busy_title;
    double busy_since = -1;
    bool can_stop = false;  // Back stops what is under way
    // When the hand-over to a game began, for the fade into it (-1: none).
    std::string launch_title;
    double launch_at = -1;
    // PlayStation buttons held right now, from the keyboard and from pads
    // (bits from launcher::button), lit on the Keyboard and Gamepad pages.
    unsigned held = 0;
    // Beside the Mods list while a vehicle is picked; null: nothing to show.
    const VehicleCard* vehicle = nullptr;
    const Hero* hero = nullptr;
    // Small pictures of the vehicles on the Mods list, by row (an empty one: not
    // drawn yet), and how wide each is.
    const std::vector<std::vector<uint32_t>>* thumbs = nullptr;
    int thumb_size = 0;
    // Profile pictures. faces: small ones, by Person::picture. portrait: the
    // shown player's own, moving if it moves, at portrait_size().
    const std::map<std::string, Face>* faces = nullptr;
    const Face* portrait = nullptr;
    std::string person_note;   // why the shown player's page isn't there
    int sending = -1;          // how much of a new picture has gone up, in percent
    std::string profile_note;  // why the profile isn't there, once that is known
    // A file is being dragged over the window: the edges light up to show
    // that letting go here adds it.
    bool drop_hover = false;
};

class Scene {
public:
    explicit Scene(const Fonts& fonts) : fonts_(fonts) {}
    // Draws a frame. With out, each slice of rows is also turned into 32-bit
    // pixels there as soon as it is drawn, while it is still in the cache.
    void draw(Canvas& c, const Model& m, const SceneState& s, uint32_t* out = nullptr, int stride = 0);
    const std::vector<Hit>& hits() const { return hits_; }
    // How many pixels across a vehicle's picture is, in a window this size:
    // on the Mods page, and on the Games page.
    static int vehicle_size(int w, int h);
    static int hero_size(int w, int h);
    static int portrait_size(int w, int h);
    static constexpr int kFaceSide = 96;  // of the small ones
    // How far back the open conversation can be scrolled, in lines.
    float talk_reach() const { return talk_reach_; }

private:
    void add_hit(const Hit& hit);
    void build_backdrop(int w, int h);
    void draw_fire(Canvas& c, double t, bool still);
    // Works out, once a frame, what the frame's moving parts share: how long
    // the menu has been left alone, how the room is lit, the line of welcome.
    void prepare(const Model& m, const SceneState& s);
    void draw_embers(Canvas& c, double t, bool still);
    void draw_fog(Canvas& c, double t, bool still);
    void draw_header(Canvas& c, const SceneState& s, float enter);
    void draw_xmb(Canvas& c, const Model& m, const SceneState& s, float enter);
    void draw_heading(Canvas& c, const Model& m, int shown, float alpha);
    void draw_list(Canvas& c, const Model& m, const SceneState& s, int shown, float slide, float alpha);
    void draw_menu(Canvas& c, const Model& m, const SceneState& s, float enter);
    // The card beside the list, and what it can have on it (stage.cpp).
    void draw_stage(Canvas& c, const Model& m, const SceneState& s, float shown);
    void stage_plain(Canvas& c, const Model& m, const SceneState& s, const Item& it, const Model::Detail& d, Rect card, float alpha);
    void stage_game(Canvas& c, const Model& m, const SceneState& s, int game, const Model::Detail& d, Rect card, float alpha);
    void stage_setting(Canvas& c, const Model& m, const SceneState& s, const Option& o, Rect card, float alpha);
    void stage_info(Canvas& c, const Model& m, const SceneState& s, InfoKind kind, Rect card, float alpha);
    void stage_vehicle(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha);
    void stage_profile(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha);
    void stage_board(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha);
    void stage_lobby(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha);
    void stage_person(Canvas& c, const Model& m, const SceneState& s, const OnlineProfile& p, const Person* who, Rect card, float alpha);
    void stage_talk(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha);
    void lay_out_talk(const Model& m, float w, float h);
    // A player's picture in a circle; without one, their letter on their colour.
    void draw_face(Canvas& c, const Face* face, const std::string& name, const std::string& colour, float cx, float cy, float r, float alpha);
    const Face* face_of(const SceneState& s, const Person* p) const;
    void stage_recovery(Canvas& c, const Model& m, Rect card, float alpha);
    void stage_text(Canvas& c, const Model& m, const SceneState& s, Rect card, float alpha);
    // Its pieces. order: when a piece comes in, after the ones before it.
    float arrive(int order) const;
    float stage_title(Canvas& c, Rect r, const std::string& title, float px, float alpha, float room);
    float stage_words(Canvas& c, const std::string& text, float x, float y, float room, int order, float alpha, int most);
    void stage_tile(Canvas& c, Rect r, const std::string& label, const std::string& value, int order, float alpha, Color edge);
    float stage_lines(Canvas& c, const std::vector<InfoLine>& lines, float x, float y, float room, float end, int order, float alpha);
    // Every vehicle in a grid; pressing one picks its row.
    void stage_wall(Canvas& c, const Model& m, const SceneState& s, Rect area, bool imported, int order, float alpha);
    // Who drives which import: a slot each for the two players and the computer.
    void stage_slots(Canvas& c, const Model& m, const SceneState& s, Rect area, int order, float alpha);
    void stage_rank(Canvas& c, const OnlineProfile::Rating& r, Rect box, float alpha);
    void rank_bar(Canvas& c, int rating, int matches, Rect r, float alpha);
    void stage_ranked(Canvas& c, const Model& m, Rect card, float alpha);
    // What the last match earned: XP, the level filling, and the rating moving.
    void stage_earned(Canvas& c, const Model& m, const SceneState& s, Rect area, float alpha);
    void stage_wait(Canvas& c, const SceneState& s, const std::string& text, bool turning, float x, float y, float room, float alpha);
    void draw_setting_art(Canvas& c, Rect r, const Option& o, float at, double time, float alpha);
    void draw_pad(Canvas& c, Rect r, float alpha);
    void draw_tier(Canvas& c, const std::string& tier, float cx, float cy, float r, float alpha);
    void draw_picture(Canvas& c, const std::vector<uint32_t>* pixels, int w, int h, Rect box, float alpha);
    void draw_floor(Canvas& c, Rect floor, int game, const Ground& ground, float alpha);
    void draw_meter(Canvas& c, Rect bar, int game, float share, bool changed, float alpha);
    void draw_footer(Canvas& c, const Model& m, const SceneState& s, float enter);
    void draw_busy_card(Canvas& c, const SceneState& s);
    void draw_launch(Canvas& c, const SceneState& s);
    void draw_drop(Canvas& c);
    // A small card that says welcome back after a game closes.
    void draw_welcome_back(Canvas& c, const Model& m, const SceneState& s, float enter);
    // press runs from 0 (just pressed) to 1 (settled).
    void draw_selection(Canvas& c, Rect r, float strength, double t, bool still, float moved = 10.f, float press = 1.f);
    float press_amount(bool in_panel) const;
    // A game's icon: a clean disc with a tag carrying its mark.
    void draw_badge(Canvas& c, const GameSlot& g, float cx, float cy, float size, float alpha, float ignite,
                    float focus);
    // A shower of sparks thrown from (x, y), age seconds after it started.
    void draw_sparks(Canvas& c, float x, float y, float age, uint32_t seed, int count, float dir, float spread,
                     float speed);
    // Chrome text with its baseline at y.
    void display_text(Canvas& c, const Font& f, const std::string& text, float px, float x, float y, float tracking,
                      float heat, float alpha, Color top, Color bottom);

    const Fonts& fonts_;
    Canvas backdrop_;
    std::vector<float> fog_;  // a tile of soft noise for the low fog, wrapping left to right
    int bw_ = 0, bh_ = 0;
    float u_ = 1;  // layout unit: 1 at 1280x720
    std::vector<Hit> hits_;
    Model::Panel last_panel_ = Model::Panel::none;  // what the panel showed, kept while it closes
    // When the selection last moved, for the animations that follow a move.
    int last_category_ = -1, last_item_ = -1;
    int last_tab_ = 0;
    double category_moved_ = -10, item_moved_ = -10;
    // When the side panel last opened (its rows deal in one after another),
    // and when the selected setting's value last changed (its chip rolls).
    double panel_opened_ = -10, value_changed_ = -10;
    Model::Panel seen_panel_ = Model::Panel::none;
    long long seen_values_ = -1;
    // A press squeezes the selection; the clock's changed digits roll.
    int seen_presses_ = -1;
    double pressed_at_ = -10;
    bool press_in_panel_ = false;
    std::string seen_clock_, old_clock_;
    double clock_changed_ = -10;
    uint32_t moves_ = 0;
    bool still_ = false;  // reduced motion, for this frame
    double now_ = 0;      // the frame's time, for small idle motions
    // Life between presses. idle_: seconds since the player last did
    // anything. float_: 0 to 1, a gentle float that sets in after a while.
    // rest_: 0 to 1, how far the menu has settled down to wait, eased so it
    // wakes smoothly.
    double last_frame_ = -1;
    float idle_ = 0, float_ = 0, rest_ = 0;
    // Each PlayStation button's light on the Keyboard and Gamepad pages: 1
    // while held, fading out quickly after. tried_at_: when the player last
    // pressed something there, so the page stops demonstrating keys itself.
    float button_lit_[16] = {};
    double tried_at_ = -100;
    // How lit the edges are for a file dragged over the window, 0 to 1.
    float drop_ = 0;
    double drop_last_ = -1;
    // When each button was first pressed since the page opened (below 0: not
    // yet), so a row gets its tick once all its keys have been tried.
    double first_tried_[16] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    // Coming back from a game: how many sessions had been seen, and when the
    // latest one ended.
    int seen_sessions_ = -1;
    double back_at_ = -100;
    // Leaving: with Quit picked, the room's lights dim a little.
    float dim_ = 0;
    // Pads plugged in or pulled out: when, and how many there were before.
    int seen_pads_ = -1, old_pads_ = 0;
    double pads_at_ = -10;
    // The light for the time of day, and the ribbons' fire colours under it.
    struct Light { Color hue{1, 1, 1}; float amount = 0, bright = 1; } day_;
    Color fire_lut_[64];
    // The welcome line in the footer, and the one it replaced as it changes.
    std::string whisper_, old_whisper_;
    double whisper_at_ = -10;
    // Each move stirs up a breath of wind in the ash.
    float wind_vx_ = 0, wind_vy_ = 0, wind_x_ = 0, wind_y_ = 0;
    // Each game lends the room a little of its own colour while it is picked.
    Color mood_{1, 1, 1};
    // The red used for focus and selection, turned a little towards the
    // picked game's own colour so the whole menu shares it.
    static thread_local Color accent_;  // the Mods page changes it while drawing its rows
    double busy_last_ = 0;
    float busy_open_ = 0;
    // What the stage is about, and since when; the choice its picture shows;
    // and where the bar under the tabs is.
    std::string subject_;
    double stage_at_ = -10;
    float art_at_ = -1, tab_at_ = 0;
    int tab_of_ = -1;
    // The footer's main hint rolls to its new word when it changes.
    const char* main_action(const Model& m) const;
    // The progress card's line and count, read from the status line, and
    // the share of the work done as shown (eased; below 0 when unknown).
    std::string busy_detail_, busy_count_;
    float busy_shown_ = -1;
    std::string act_, old_act_;
    double act_at_ = -10;
    struct Bubble {
        std::vector<std::string> lines;
        std::string when;  // above it, after a pause
        bool mine = false;
        float top = 0, width = 0, height = 0;
    };
    std::vector<Bubble> bubbles_;
    float talk_reach_ = 0, talk_height_ = 0;
    long long earned_xp_ = -1;  // the total last reported, and when: its numbers count up
    double earned_at_ = -10;
    float mood_amount_ = 0;
    // The selected title's letters arrive one after another, just after a move.
    void cascade_text(Canvas& c, const Font& f, const std::string& text, float px, float x, float y, float tracking,
                      float heat, float alpha, Color top, Color bottom, float age);
};

// Draws one of the launcher's line icons centred on (cx, cy).
void draw_icon(Canvas& c, Icon icon, float cx, float cy, float size, Color col, float alpha);

bool has_setting_art(const std::string& key);

// Text helpers used by the scene.
std::string ellipsize(const Font& f, const std::string& text, float px, float max_width);
std::vector<std::string> wrap(const Font& f, const std::string& text, float px, float max_width);

}  // namespace nativetm::launcher
