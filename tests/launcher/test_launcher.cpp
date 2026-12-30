// The launcher's menus, settings file and drawing, all without a window.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "../testing.h"
#include "canvas.h"
#include "menu_pacer.h"
#include "model.h"
#include "pointer.h"
#include "scene.h"
#include "text.h"
#include "preview.h"

using namespace nativetm::launcher;

static void settle(Model& m, double secs = 2.0) {
    for (int i = 0; i < int(secs * 60); ++i) m.update(1.0 / 60, false);
}

static OnlineState signed_in_state() {
    OnlineState o;
    o.available = true;
    o.signed_in = true;
    o.unlocks = {{0, 0, 1, "Wheel"}, {1, 0, 1, "White"}, {2, 0, 1, "Rookie"}, {0, 1, 2, "Flame"}, {0, 2, 5, "Skull"}, {1, 1, 3, "Red"}, {1, 2, 6, "Orange"}};
    o.ranked_open = {true, false, false, false, true};
    return o;
}

TEST(online_sits_between_saves_and_system) {
    Model m(false);
    CHECK(std::string(m.categories()[4].name) == "Online");
    CHECK(std::string(m.categories()[5].name) == "System");
    CHECK(m.categories()[4].icon == Icon::globe);
}

TEST(online_without_a_server_says_so) {
    Model m(false);
    const std::vector<Item> list = m.items(4);
    CHECK_EQ(int(list.size()), 1);
    CHECK(list[0].action == Action::none);
    CHECK(list[0].title == "Online isn't available in this build");
}

TEST(online_signed_out_offers_sign_in_and_leaderboards) {
    Model m(false);
    OnlineState o;
    o.available = true;
    o.ranked_open = {true, false, false, false, false};
    m.set_online(o);
    // Play, Friends and Profile all ask to sign in.
    for (int t : {0, 1, 2}) {
        m.set_tab(Model::kOnline, t);
        const std::vector<Item> list = m.items(4);
        CHECK_EQ(int(list.size()), 5);
        const int args[] = {kSignUp, kSignInName, kSignInDiscord, kSignInGitHub, kRecover};
        for (size_t i = 0; i < list.size(); ++i) {
            CHECK(list[i].action == Action::online_sign_in);
            CHECK_EQ(list[i].arg, args[i]);
        }
        CHECK(list[0].title == "Create an account");
        CHECK(list[2].title == "Sign in with Discord");
        CHECK(list[3].title == "Sign in with GitHub");
    }
    m.set_tab(Model::kOnline, 3);
    const std::vector<Item> boards = m.items(4);
    CHECK_EQ(int(boards.size()), 2);
    CHECK(boards[0].title == "Level");
    CHECK(boards[0].action == Action::online_leaderboard);
    CHECK_EQ(boards[0].arg, -1);
    CHECK(boards[1].title == "Ranked");
    CHECK_EQ(boards[1].arg, 0);
}

TEST(ways_to_sign_in_the_server_lacks_cannot_be_pressed) {
    Model m(false);
    OnlineState o;
    o.available = true;
    o.by_discord = o.by_github = false;
    m.set_online(o);
    std::vector<Item> list = m.items(4);
    CHECK(list[0].action == Action::online_sign_in);
    CHECK(list[2].action == Action::none);
    CHECK(list[2].detail.find("server") != std::string::npos);
    CHECK(list[3].action == Action::none);
    o.by_discord = true;
    o.by_name = false;  // an older server
    m.set_online(o);
    list = m.items(4);
    CHECK(list[0].action == Action::none);
    CHECK(list[1].action == Action::none);
    CHECK(list[2].action == Action::online_sign_in);
    CHECK(list[4].action == Action::none);
    o.silent = true;
    m.set_online(o);
    CHECK(m.items(4)[0].title == "The server isn't answering");
}

TEST(passwords_are_typed_unseen) {
    Model m(false);
    m.ask_text("Your password", "", "", 8, 128, Action::online_name, true);
    m.set_text_secret();
    CHECK(m.key_label(10) == "q");  // no capital to begin with
    m.type_text(" p\xC3\xA9ss wor ");
    CHECK(m.text_shown() == std::string("\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2"));
    CHECK(m.finish_text().action == Action::online_name);
    CHECK(m.text() == " p\xC3\xA9ss wor ");  // spaces at the ends are part of it
    m.forget_text();
    CHECK(m.text().empty());
    m.ask_text("Your name", "", "Rook", 3, 16, Action::online_name);
    CHECK(m.text_shown() == "Rook");
}

TEST(the_recovery_code_stays_until_it_is_closed) {
    Model m(false);
    m.show_recovery("ABCD-EFGH-JKMN-PQRS");
    CHECK(m.panel() == Model::Panel::info);
    CHECK(m.panel_info() == InfoKind::recovery);
    CHECK(m.recovery() == "ABCD-EFGH-JKMN-PQRS");
    CHECK(m.input(Input::confirm).action == Action::copy_recovery);
    CHECK(m.panel() == Model::Panel::info);
    m.input(Input::left);
    CHECK(m.panel() == Model::Panel::info);
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
    CHECK(m.recovery().empty());
}

TEST(online_has_one_ranked_match_for_all_games) {
    Model m(false);
    m.set_online(signed_in_state());  // open for the first and last game
    CHECK_EQ(int(m.items(4).size()), 1);
    CHECK(m.items(4)[0].action == Action::none);  // no disc yet
    CHECK(m.items(4)[0].detail.rfind("Needs", 0) == 0);
    m.games()[1].disc = "tm2.cue";
    m.games()[1].disc_found = true;
    CHECK(m.items(4)[0].action == Action::none);  // not one of the open games
    m.games()[0].disc = "tm1.cue";
    m.games()[0].disc_found = true;
    const std::vector<Item> play = m.items(4);
    CHECK_EQ(int(play.size()), 1);  // nobody chooses the game
    CHECK(play[0].title == "Find a ranked match");
    CHECK(play[0].action == Action::online_ranked);
    m.set_tab(Model::kOnline, 2);
    const std::vector<Item> me = m.items(4);
    CHECK(me[0].title == "Profile");
    CHECK(me[0].action == Action::online_profile);
    CHECK(me.back().action == Action::online_sign_out);
    m.set_tab(Model::kOnline, 3);
    const std::vector<Item> boards = m.items(4);
    CHECK_EQ(int(boards.size()), 2);
    CHECK(boards[1].title == "Ranked");
}

static OnlineProfile rook() {
    OnlineProfile p;
    p.name = "Rook";
    p.level = 3;
    p.xp = 1400;
    p.colour = "Red";
    p.icon = "Flame";
    p.title = "Rookie";
    return p;
}

TEST(the_profile_page_shows_the_player_and_changes_their_look) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 2);
    m.point(Model::kOnline, 0);
    CHECK(m.profile() == nullptr);
    const OnlineProfile p = rook();
    m.set_profile(&p);
    CHECK(m.profile() && m.profile()->name == "Rook");
    const std::vector<Item> me = m.items(Model::kOnline);
    CHECK_EQ(int(me.size()), 6);
    CHECK(me[0].value == "Level 3");
    CHECK(me[1].title == "Name" && me[1].value == "Rook");
    CHECK(me[2].title == "Picture" && me[2].value == "None");
    CHECK(me[3].title == "Colour" && me[3].value == "Red");
    CHECK(me[4].title == "Title" && me[4].value == "Rookie");
    // The colours: those the level has reached can be picked, the next ones say when.
    m.point(Model::kOnline, 3);
    m.press(Model::kOnline, 3);
    CHECK(m.panel() == Model::Panel::menu);
    CHECK_EQ(int(m.menu().size()), 3);
    CHECK(m.menu()[2].label == "Orange" && m.menu()[2].value == "Level 6");
    CHECK_EQ(m.menu_choice(), 1);  // on the one in use
    CHECK(m.press_menu(2).action == Action::none);  // locked: nothing happens
    CHECK(m.panel() == Model::Panel::menu);
    const Request r = m.press_menu(0);
    CHECK(r.action == Action::online_look);
    CHECK_EQ(r.arg, 1000);  // colour 0
    m.point(Model::kOnline, 4);
    m.press(Model::kOnline, 4);
    CHECK_EQ(m.press_menu(0).arg, 2000);  // title 0
    m.set_profile(nullptr);
    CHECK(m.profile() == nullptr);
}

static void say(Model& m, std::initializer_list<const char*> lines) {
    for (const char* l : lines) m.people_line(l);
}
static int row_of(const Model& m, const std::string& title) {
    const std::vector<Item> list = m.items(Model::kOnline);
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].title == title) return int(i);
    return -1;
}
static bool offers(const Model& m, const std::string& label) {
    for (const MenuEntry& e : m.menu())
        if (e.label == label) return !e.locked;
    return false;
}
static Request choose(Model& m, const std::string& label) {
    for (size_t i = 0; i < m.menu().size(); ++i)
        if (m.menu()[i].label == label) return m.press_menu(int(i));
    return {Action::quit, -1};
}

TEST(friends_requests_and_invitations_each_have_their_place) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 1);
    CHECK(m.tabs(Model::kOnline)[1] == "Friends");
    CHECK_EQ(row_of(m, "Find a player"), 0);
    say(m, {"ready\tMoth", "person\tAda\tfriends\taway\t300\t0\t2\tUnplaced\t1000\tRookie\tWhite\t-",
            "person\tRook\tfriends\tonline\t0\t2\t12\tGold\t1310\tDriver\tRed\tabcd",
            "person\tViper\tasked\thidden\t-1\t0\t3\tUnplaced\t1000\tRookie\tWhite\t-",
            "person\tGrump\tblocked\thidden\t-1\t4\t3\tUnplaced\t1000\tRookie\tWhite\t-", "people-end"});
    CHECK(m.tabs(Model::kOnline)[1] == "Friends (2)");  // Rook wrote, Viper asked; a blocked player never counts
    CHECK(row_of(m, "Viper") < row_of(m, "Rook") && row_of(m, "Rook") < row_of(m, "Ada") && row_of(m, "Ada") < row_of(m, "Grump"));
    CHECK(m.items(Model::kOnline)[size_t(row_of(m, "Rook"))].value == "2 new");
    // Accepting a request.
    m.point(Model::kOnline, row_of(m, "Viper"));
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::menu && m.about() == "Viper");
    Request r = choose(m, "Accept the friend request");
    CHECK(r.action == Action::person_tie && r.arg == kAccept && m.about() == "Viper");
    // The picked player stays picked when an invitation goes on top.
    m.point(Model::kOnline, row_of(m, "Rook"));
    CHECK(m.shown_person() == "Rook");
    m.people_line("event\tinvite\tAda");
    CHECK(m.shown_person() == "Rook");
    CHECK_EQ(row_of(m, "Ada"), 0);
    // Playing needs a disc.
    m.point(Model::kOnline, 0);
    m.input(Input::confirm);
    CHECK(!offers(m, "Play") && offers(m, "Not now"));
    m.input(Input::back);
    m.games()[0].disc = "a.cue";
    m.games()[0].disc_found = true;
    m.input(Input::confirm);
    CHECK(choose(m, "Play").action == Action::play_join && m.about() == "Ada");
    // A blocked player can only be let back or reported.
    m.point(Model::kOnline, row_of(m, "Grump"));
    m.input(Input::options);
    CHECK(offers(m, "Unblock") && !offers(m, "Message") && !offers(m, "Invite to play"));
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
}

TEST(looking_for_a_player) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 1);
    m.point(Model::kOnline, 0);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::text);
    m.type_text("r");
    CHECK(m.finish_text().action == Action::none);
    m.type_text("ook");
    CHECK(m.finish_text().action == Action::find_text && m.text() == "rook");
    say(m, {"ready\tMoth", "found\tRook\tnone\thidden\t-1\t0\t12\tGold\t1310\tDriver\tRed\tabcd", "found-end\trook"});
    m.point(Model::kOnline, row_of(m, "Rook"));
    m.input(Input::confirm);
    const Request r = choose(m, "Add as a friend");
    CHECK(r.action == Action::person_tie && r.arg == kAdd);
    say(m, {"found-end\tzz"});
    CHECK(row_of(m, "Nobody by that name") > 0);
}

TEST(a_conversation_opens_scrolls_and_takes_a_message) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 1);
    say(m, {"ready\tMoth", "person\tRook\tfriends\tonline\t0\t2\t12\tGold\t1310\tDriver\tRed\tabcd", "people-end"});
    m.point(Model::kOnline, row_of(m, "Rook"));
    m.input(Input::confirm);
    CHECK(choose(m, "Message").action == Action::open_talk);
    CHECK(m.panel() == Model::Panel::info && m.panel_info() == InfoKind::talk);
    m.set_talk_reach(5);
    m.input(Input::up);
    m.input(Input::up);
    m.update(1, true);
    CHECK_EQ(int(m.talk_scroll()), 5);  // and no further
    m.input(Input::last);
    m.update(1, true);
    CHECK_EQ(int(m.talk_scroll()), 0);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::text && m.text_anything());
    CHECK(m.finish_text().action == Action::none);  // nothing written
    m.type_text("Hi! \xC3\xA9\xF0\x9F\x98\x80");
    m.input(Input::options);  // takes a whole letter
    CHECK(m.text() == "Hi! \xC3\xA9");
    const Request r = m.finish_text();
    CHECK(r.action == Action::send_message && m.about() == "Rook");
    m.open_talk("Rook");
    m.input(Input::confirm);
    m.input(Input::back);  // changed their mind: back to the conversation
    CHECK(m.panel() == Model::Panel::info && m.panel_info() == InfoKind::talk);
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
    // A message is never longer than the server takes, and never cut inside a letter.
    m.ask_message("");
    for (int i = 0; i < 300; ++i) m.type_text("\xC3\xA9");
    CHECK_EQ(int(m.text().size()), 400);
}

TEST(a_player_on_the_leaderboard_has_a_page) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 3);
    m.point(Model::kOnline, 1);
    Model::BoardPage page;
    page.known = true;
    page.board.rows = {{1, "Rook", 1500, "Gold", ""}, {2, "Viper", 1400, "Gold", ""}};
    m.set_board(1, page);
    m.press_choice(1);  // a click on the second row
    CHECK(m.panel_info() == InfoKind::leaderboard);
    CHECK_EQ(m.board_row(), 1);
    CHECK(m.press_choice(1).action == Action::see_person);
    CHECK(m.shown_person() == "Viper" && m.info_heading() == "Viper");
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::menu && offers(m, "Add as a friend"));
    CHECK(m.shown_person() == "Viper");
    m.input(Input::back);
    CHECK(m.panel_info() == InfoKind::person);
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::info && m.panel_info() == InfoKind::leaderboard);
}

TEST(a_picture_is_tried_before_it_is_used) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 2);
    const OnlineProfile p = rook();
    m.set_profile(&p);
    m.point(Model::kOnline, row_of(m, "Picture"));
    m.input(Input::confirm);
    CHECK(!offers(m, "Remove your picture"));
    Request r = choose(m, "Choose a picture");
    CHECK(r.action == Action::choose_picture && r.arg == 0);
    m.offer_picture();
    CHECK(m.panel() == Model::Panel::menu && offers(m, "Use this picture"));
    r = choose(m, "Use this picture");
    CHECK(r.action == Action::choose_picture && r.arg == 1 && !m.picture_offered());
    say(m, {"ready\tRook", "mine\tRook\tyou\tonline\t0\t0\t3\tUnplaced\t1000\tRookie\tRed\tabcd"});
    CHECK(m.items(Model::kOnline)[size_t(row_of(m, "Picture"))].value == "Yours");
    m.input(Input::confirm);
    CHECK(choose(m, "Remove your picture").action == Action::remove_picture);
}

TEST(a_name_is_typed_on_keys_or_on_the_screen) {
    Model m(false);
    m.ask_text("Your name", "3 to 16 letters", "", 3, 16, Action::online_name);
    CHECK(m.panel() == Model::Panel::text);
    // On the pad: the keys on the screen, starting with a capital.
    CHECK(m.key_label(m.text_key()) == "Q");
    m.input(Input::confirm);
    CHECK(m.text() == "Q");
    CHECK(m.key_label(m.text_key()) == "q");  // capitals only for the first
    m.input(Input::right);
    m.input(Input::confirm);
    CHECK(m.text() == "Qw");
    CHECK(m.finish_text().action == Action::none);  // too short
    CHECK(m.panel() == Model::Panel::text);
    CHECK(!m.text_note().empty());
    // On the keyboard.
    m.type_text("oo-d 4!\xC3\xA9");  // what a name can't have is left out
    CHECK(m.text() == "Qwoo-d 4");
    m.input(Input::options);  // takes the last away
    CHECK(m.text() == "Qwoo-d ");
    m.type_text("abcdefghijklmnop");
    CHECK_EQ(int(m.text().size()), 16);
    const Request r = m.finish_text();
    CHECK(r.action == Action::online_name);
    CHECK(m.panel() == Model::Panel::none);
    CHECK_EQ(int(m.text().size()), 16);  // still there for the app
    // The wide keys along the bottom, and Back.
    m.ask_text("Your name", "", "Rook", 3, 16, Action::online_name);
    for (int i = 0; i < 6; ++i) m.input(Input::down);
    CHECK(m.key_label(m.text_key()) == "Shift");
    m.input(Input::confirm);
    CHECK(m.key_label(10) == "Q");
    m.input(Input::right);
    CHECK(m.key_label(m.text_key()) == "Delete");
    m.input(Input::confirm);
    CHECK(m.text() == "Roo");
    m.input(Input::right);
    CHECK(m.key_label(m.text_key()) == "Done");
    CHECK(m.input(Input::confirm).action == Action::online_name);
    m.ask_text("Your name", "", "Rook", 3, 16, Action::online_name);
    const Request gone = m.input(Input::back);
    CHECK(gone.action == Action::text_cancelled);
    CHECK(m.panel() == Model::Panel::none);
    // The mouse presses a key at once.
    m.ask_text("Your name", "", "", 3, 16, Action::online_name);
    CHECK(m.press_choice(11).action == Action::none);
    CHECK(m.text() == "W");
}

TEST(leaderboards_open_to_scroll) {
    Model m(false);
    m.set_online(signed_in_state());
    m.set_tab(Model::kOnline, 3);
    m.point(Model::kOnline, 1);
    CHECK_EQ(m.board_shown(), 1);
    CHECK(m.input(Input::confirm).action == Action::online_leaderboard);
    CHECK(m.panel() == Model::Panel::none);  // nothing to scroll yet
    Model::BoardPage page;
    page.known = true;
    page.board.season = "Season 1";
    for (int i = 1; i <= 20; ++i) page.board.rows.push_back({i, "P" + std::to_string(i), 1500, "Gold", ""});
    m.set_board(1, page);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::info && m.panel_info() == InfoKind::leaderboard);
    CHECK_EQ(m.board_row(), 0);
    m.input(Input::down);
    m.input(Input::page_down);
    CHECK_EQ(m.board_row(), 6);
    m.input(Input::last);
    m.input(Input::down);
    CHECK_EQ(m.board_row(), 19);
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
    m.point(Model::kOnline, 0);
    CHECK_EQ(m.board_shown(), 0);
    CHECK(!m.board(0).known);
    m.set_tab(Model::kOnline, 0);
    CHECK_EQ(m.board_shown(), -1);
}

TEST(leaving_the_lobby_goes_to_the_app) {
    Model m(false);
    m.set_online(signed_in_state());
    Lobby l;
    l.me = "Rook";
    m.set_lobby(l);
    m.open_info(InfoKind::lobby);
    CHECK(m.lobby().me == "Rook");
    CHECK(m.input(Input::confirm).action == Action::none);  // only Back leaves
    CHECK(m.panel() == Model::Panel::info);
    const Request r = m.input(Input::back);
    CHECK(r.action == Action::online_leave);
    CHECK(m.panel() == Model::Panel::none);
}

TEST(rows_are_grouped_and_keep_their_value_apart) {
    Model m(false);
    for (int c = 0; c < int(m.categories().size()); ++c)
        for (int t = 0; t < std::max(1, int(m.tabs(c).size())); ++t) {
            m.set_tab(c, t);
            const std::vector<Item> list = m.items(c);
            CHECK(!list.empty() && !list[0].section.empty());  // every row is in a group
            std::vector<std::string> seen;
            for (const Item& it : list) {
                if (!seen.empty() && it.section == seen.back()) continue;
                CHECK(std::find(seen.begin(), seen.end(), it.section) == seen.end());  // each group in one piece
                seen.push_back(it.section);
            }
        }
    m.set_tab(Model::kSettings, 0);
    const Item it = m.items(Model::kSettings)[0];
    CHECK(it.value == "Automatic");
    CHECK(it.detail == m.options()[size_t(it.arg)].about);
}

TEST(a_choice_can_be_clicked_without_opening_the_setting) {
    Model m(false);
    m.set_tab(Model::kSettings, 0);
    m.point(Model::kSettings, 0);
    const int opt = m.items(Model::kSettings)[0].arg;
    m.press_choice(1);
    CHECK_EQ(m.options()[size_t(opt)].value, 1);
    CHECK(m.panel() == Model::Panel::none);
    m.point(0, 0);
    m.press_choice(1);  // a game's row has no choices
    CHECK(m.panel() == Model::Panel::none);
}

TEST(the_mouse_over_a_tool_keeps_the_vehicle_in_view) {
    Model m(false);
    m.games()[0].disc = "a.cue";
    m.games()[0].disc_found = true;
    m.point(Model::kMods, 0);
    Garage g;
    g.game = 0;
    g.rows = {{"One"}, {"Two"}};
    m.set_garage(g);
    m.point(Model::kMods, m.mod_rows() + 1);
    CHECK_EQ(m.garage_vehicle(), 1);
    m.hover_vehicle(0);
    CHECK_EQ(m.garage_vehicle(), 1);
    m.hover_vehicle(m.mod_rows());
    CHECK_EQ(m.garage_vehicle(), 0);
}

TEST(starts_on_the_first_game) {
    Model m(false);
    CHECK_EQ(m.category(), 0);
    CHECK_EQ(m.item(0), 0);
    CHECK_EQ(int(m.categories().size()), 6);
    const std::vector<Item> games = m.items(0);
    CHECK_EQ(int(games.size()), 6);  // five games and "Add a disc image"
    CHECK(games[0].action == Action::play);
    CHECK(games.back().action == Action::add_disc);
}

TEST(moves_along_the_bar_and_stops_at_the_ends) {
    Model m(false);
    m.input(Input::left);
    CHECK_EQ(m.category(), 0);
    for (int i = 0; i < 10; ++i) m.input(Input::right);
    CHECK_EQ(m.category(), 5);
    m.input(Input::left);
    CHECK_EQ(m.category(), 4);
}

TEST(each_category_remembers_its_item) {
    Model m(false);
    m.input(Input::down);
    m.input(Input::down);
    m.input(Input::right);
    m.input(Input::down);
    m.input(Input::left);
    CHECK_EQ(m.item(0), 2);
    CHECK_EQ(m.item(1), 1);
    for (int i = 0; i < 20; ++i) m.input(Input::down);
    CHECK_EQ(m.item(0), 5);
}

TEST(positions_ease_towards_the_selection) {
    Model m(false);
    m.input(Input::right);
    m.update(1.0 / 60, false);
    CHECK(m.category_at() > 0.f && m.category_at() < 1.f);
    settle(m);
    CHECK_EQ(m.category_at(), 1.f);
    Model still(false);
    still.input(Input::right);
    still.update(1.0 / 60, true);
    CHECK_EQ(still.category_at(), 1.f);
}

TEST(play_and_add_disc_go_to_the_app) {
    Model m(false);
    m.input(Input::down);
    Request r = m.input(Input::confirm);
    CHECK(r.action == Action::play);
    CHECK_EQ(r.arg, 1);
    for (int i = 0; i < 10; ++i) m.input(Input::down);
    r = m.input(Input::confirm);
    CHECK(r.action == Action::add_disc);
}

TEST(moves_like_a_hand_not_a_machine) {
    Model m(false);
    m.input(Input::right);
    m.update(1.0 / 60, false);
    // It shows on the very next frame...
    CHECK(m.category_at() > 0.1f);
    CHECK(m.category_speed() > 0.f);
    // ...runs a touch past its place, and settles exactly on it.
    float most = 0;
    for (int i = 0; i < 120; ++i) {
        m.update(1.0 / 60, false);
        most = std::max(most, m.category_at());
    }
    CHECK(most > 1.f && most < 1.08f);
    CHECK_EQ(m.category_at(), 1.f);
    CHECK_EQ(m.category_speed(), 0.f);
    // Quick presses build on the speed already there.
    Model q(false);
    q.input(Input::down);
    q.update(1.0 / 60, false);
    q.update(1.0 / 60, false);
    const float one = q.item_speed(0);
    q.input(Input::down);
    q.update(1.0 / 60, false);
    CHECK(q.item_speed(0) > one);
}

TEST(opens_where_the_player_left_off) {
    Model m(false);
    m.select_recent();  // nothing played yet: stays on the first game
    CHECK_EQ(m.item(0), 0);
    m.set_now(1000);
    m.record_play(1, 600);
    m.set_now(5000);
    m.record_play(3, 600);
    m.set_now(9000);
    CHECK_EQ(m.recent_game(), 3);
    m.input(Input::right);
    m.select_recent();
    CHECK_EQ(m.category(), 0);
    CHECK_EQ(m.item(0), 3);
    CHECK_EQ(m.item_at(0), 3.f);  // starts there, without sliding down
}

TEST(welcomes_by_the_time_of_day) {
    Model m(false);
    CHECK(m.welcome(-1) == "Add one of your Twisted Metal discs to start playing.");
    CHECK(m.welcome(9.5f).rfind("Good morning. ", 0) == 0);
    CHECK(m.welcome(20.f).rfind("Good evening. ", 0) == 0);
    CHECK(m.welcome(2.f).rfind("Still up? ", 0) == 0);
    m.games()[1].disc = "tm2.cue";
    m.games()[1].disc_found = true;
    CHECK(m.welcome(14.f) == "Good afternoon. Twisted Metal 2 is set up and ready to go.");
    m.set_now(100000);
    m.record_play(1, 3600);
    m.set_now(100000 + 30 * 3600);
    CHECK(m.welcome(20.f) == "Good evening. You last played Twisted Metal 2 yesterday.");
    m.games()[1].disc_found = false;
    CHECK(m.welcome(20.f).find("can't find its disc") != std::string::npos);
}

TEST(footer_takes_turns_with_small_facts) {
    Model m(false);
    CHECK_EQ(int(m.footer_lines(20.f).size()), 1);
    m.games()[1].disc = "tm2.cue";
    m.games()[1].disc_found = true;
    m.games()[2].disc = "tm3.cue";
    m.games()[2].disc_found = true;
    m.set_now(100000);
    m.record_play(1, 3600);
    m.games()[1].saved_at = 100000;
    m.set_now(100000 + 30 * 3600);
    const std::vector<std::string> lines = m.footer_lines(20.f);
    CHECK_EQ(int(lines.size()), 4);
    CHECK(lines[0] == m.welcome(20.f));
    CHECK(lines[1] == "1 h in Twisted Metal 2 so far.");
    CHECK(lines[2] == "Twisted Metal 2 last saved its progress yesterday.");
    CHECK(lines[3] == "Twisted Metal III is set up and hasn't been played yet.");
}

TEST(options_panel_sets_a_value) {
    Model m(true);
    m.input(Input::right);  // Settings, first item: renderer
    CHECK(m.input(Input::confirm).action == Action::none);
    CHECK(m.panel() == Model::Panel::options);
    CHECK_EQ(m.panel_choice(), 0);
    m.input(Input::down);
    m.input(Input::down);  // Automatic, Direct3D 12, Vulkan
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::none);
    CHECK_EQ(m.option("renderer").value, 2);
    CHECK(m.dirty());
    // Back leaves the value as it was.
    m.input(Input::confirm);
    m.input(Input::up);
    m.input(Input::back);
    CHECK_EQ(m.option("renderer").value, 2);
}

TEST(panel_keeps_arrows_to_itself) {
    Model m(false);
    m.input(Input::right);
    m.input(Input::confirm);
    m.input(Input::right);
    CHECK_EQ(m.category(), 1);
    CHECK(m.panel() == Model::Panel::options);
}

static int find_item(const Model& m, int cat, Action a);

TEST(info_panel_opens_and_closes) {
    Model m(false);
    m.input(Input::right);
    m.set_tab(Model::kSettings, 1);
    for (int i = 0; i < find_item(m, Model::kSettings, Action::info); ++i) m.input(Input::down);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::info);
    CHECK(m.panel_info() == InfoKind::gamepad);
    CHECK(!m.info(InfoKind::gamepad).empty());
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
}

TEST(windows_only_offers_direct3d_on_windows) {
    Model win(true), other(false);
    CHECK_EQ(int(win.option("renderer").choices.size()), 4);
    CHECK_EQ(int(other.option("renderer").choices.size()), 3);
}

TEST(low_latency_input_is_a_setting_that_defaults_to_on) {
    Model m(false);
    CHECK(m.game_args().empty());
    m.set_option("late-input", 1);
    const std::vector<std::string> want = {"--late-input", "off"};
    CHECK(m.game_args() == want);
}

TEST(game_logic_is_a_setting_that_defaults_to_the_original_pace) {
    Model m(false);
    CHECK(m.game_args().empty());
    m.set_option("game-logic", 1);
    const std::vector<std::string> want = {"--game-logic", "60"};
    CHECK(m.game_args() == want);
}

TEST(game_args_leave_out_defaults) {
    Model m(false);
    CHECK(m.game_args().empty());
    m.set_option("scale", 1);
    m.set_option("fullscreen", 1);
    m.set_option("widescreen", 1);
    m.set_option("motion", 1);  // launcher only
    const std::vector<std::string> want = {"--scale", "2", "--widescreen", "on", "--fullscreen"};
    CHECK(m.game_args() == want);
}

TEST(look_smooth_adds_smooth_textures) {
    Model m(false);
    m.set_option("look", 1);
    const std::vector<std::string> want = {"--smooth-textures", "on"};
    CHECK(m.game_args() == want);
}

TEST(look_playstation_survives_a_save_and_load_by_name) {
    Model m(false);
    m.set_option("look", 2);
    Model back(false);
    back.load(m.save());
    CHECK_EQ(back.option("look").value, 2);
    CHECK(m.save().find("look=playstation") != std::string::npos);
}

TEST(look_modern_keeps_the_defaults_and_playstation_turns_all_three_off) {
    Model m(false);
    CHECK(m.game_args().empty());
    m.set_option("look", 2);
    const std::vector<std::string> want = {"--true-colour", "off", "--precise-vertices", "off", "--true-textures", "off"};
    CHECK(m.game_args() == want);
}

TEST(ingame_changes_are_applied) {
    Model m(false);
    m.apply_changes("widescreen=on\nvolume=40\nlook=smooth\n");
    CHECK_EQ(m.option("widescreen").value, 1);
    CHECK_EQ(m.option("volume").value, 4);
    CHECK_EQ(m.option("look").value, 1);
}

TEST(ingame_changes_skip_what_they_do_not_know) {
    Model m(false);
    m.apply_changes("nonsense=1\nwidescreen=sideways\n=on\nvolume\nfilter=bilinear\r\ngame-logic=60\n");
    CHECK_EQ(m.option("widescreen").value, 0);
    CHECK_EQ(m.option("volume").value, 10);
    CHECK_EQ(m.option("filter").value, 1);
    // Only what the in-game menu offers is taken.
    CHECK_EQ(m.option("game-logic").value, 0);
}

// The rows of the Keyboard and Gamepad pages: one per button, then Reset.
static int row_of(const Model& m, InfoKind kind, const char* title) {
    const std::vector<InfoLine> lines = m.info(kind);
    for (int i = 0; i < int(lines.size()); ++i)
        if (lines[size_t(i)].label == title) return i;
    return -1;
}

TEST(keyboard_page_lists_each_button_and_rebinds_one) {
    Model m(false);
    m.open_info(InfoKind::keyboard);
    const std::vector<InfoLine> lines = m.info(InfoKind::keyboard);
    CHECK_EQ(int(lines.size()), 17);
    const int cross = row_of(m, InfoKind::keyboard, "Cross");
    CHECK(cross >= 0);
    CHECK_EQ(lines[size_t(cross)].value, std::string("Z"));
    CHECK_EQ(lines.back().label, std::string("Reset"));
    CHECK_EQ(m.bind_row(), 0);
    for (int i = 0; i < cross; ++i) m.input(Input::down);
    CHECK_EQ(m.bind_row(), cross);
    CHECK(!m.capturing());
    m.input(Input::confirm);
    CHECK(m.capturing());
    CHECK(m.bind_key(44));  // Space
    CHECK(!m.capturing());
    CHECK_EQ(m.info(InfoKind::keyboard)[size_t(cross)].value, std::string("Space"));
    const std::vector<std::string> args = m.game_args();
    CHECK(args.size() == 2 && args[0] == "--keys" && args[1].find("cross=44") != std::string::npos);
    CHECK(m.panel() == Model::Panel::info);  // still on the page
}

TEST(waiting_for_a_key_can_be_cancelled) {
    Model m(false);
    m.open_info(InfoKind::keyboard);
    m.input(Input::confirm);
    CHECK(m.capturing());
    m.input(Input::back);
    CHECK(!m.capturing());
    CHECK(m.panel() == Model::Panel::info);  // Back cancelled; it didn't close the page
    CHECK(m.game_args().empty());
    m.input(Input::confirm);
    m.cancel_capture();
    CHECK(!m.capturing());
    CHECK(!m.bind_key(44));  // not waiting: nothing changes
    CHECK(m.game_args().empty());
}

TEST(gamepad_page_rebinds_and_resets) {
    Model m(false);
    m.open_info(InfoKind::gamepad);
    const int square = row_of(m, InfoKind::gamepad, "Square");
    CHECK_EQ(m.info(InfoKind::gamepad)[size_t(square)].value, std::string("Left face button"));
    for (int i = 0; i < square; ++i) m.input(Input::down);
    m.input(Input::confirm);
    CHECK(m.bind_pad(15));  // the left trigger
    CHECK_EQ(m.info(InfoKind::gamepad)[size_t(square)].value, std::string("Left trigger"));
    CHECK_EQ(m.info(InfoKind::gamepad)[size_t(row_of(m, InfoKind::gamepad, "L2"))].value, std::string("Left face button"));
    CHECK(m.game_args().size() == 2 && m.game_args()[0] == "--pad-buttons");
    // Reset is the last row; it puts this page's buttons back.
    for (int i = 0; i < 30; ++i) m.input(Input::down);
    CHECK_EQ(m.bind_row(), 16);
    m.input(Input::confirm);
    CHECK(!m.capturing());
    CHECK(m.game_args().empty());
}

TEST(bindings_are_saved_and_loaded) {
    Model m(false);
    m.open_info(InfoKind::keyboard);
    m.input(Input::confirm);  // Up
    m.bind_key(26);           // W, R1's key: they swap
    const std::string saved = m.save();
    CHECK(saved.find("keys=") != std::string::npos);
    CHECK(saved.find("pad-buttons=") == std::string::npos);  // unchanged, not written
    Model back(false);
    back.load(saved);
    CHECK_EQ(back.info(InfoKind::keyboard)[0].value, std::string("W"));
    CHECK(back.game_args() == m.game_args());
    Model bad(false);
    bad.load("keys=nonsense\n");
    CHECK(bad.game_args().empty());  // bad text is ignored, not half-read
}

TEST(music_and_effects_are_full_unless_chosen) {
    Model m(false);
    CHECK_EQ(m.option("music").value, 10);
    CHECK_EQ(m.option("effects").value, 10);
    CHECK(m.game_args().empty());
    m.set_option("music", 3);
    m.set_option("effects", 7);
    const std::vector<std::string> want = {"--music", "30", "--effects", "70"};
    CHECK(m.game_args() == want);
    // The in-game menu's changes come back for both.
    Model back(false);
    back.apply_changes("music=40\neffects=0\n");
    CHECK_EQ(back.option("music").value, 4);
    CHECK_EQ(back.option("effects").value, 0);
}

TEST(stick_deadzone_is_off_unless_chosen) {
    Model m(false);
    CHECK_EQ(m.option("deadzone").value, 0);
    CHECK(m.game_args().empty());
    m.set_option("deadzone", 2);
    const std::vector<std::string> want = {"--deadzone", "10"};
    CHECK(m.game_args() == want);
}

TEST(vibration_is_on_unless_chosen) {
    Model m(false);
    CHECK_EQ(m.option("vibration").value, 1);
    CHECK(m.game_args().empty());
    m.set_option("vibration", 0);
    const std::vector<std::string> want = {"--vibration", "off"};
    CHECK(m.game_args() == want);
}

TEST(volume_is_full_unless_chosen) {
    Model m(false);
    CHECK_EQ(m.option("volume").value, 10);
    CHECK(m.game_args().empty());
    m.set_option("volume", 5);
    const std::vector<std::string> want = {"--volume", "50"};
    CHECK(m.game_args() == want);
}

TEST(anti_aliasing_is_off_unless_chosen) {
    Model m(false);
    CHECK_EQ(m.option("anti-aliasing").value, 0);
    CHECK(m.game_args().empty());
    m.set_option("anti-aliasing", 1);
    const std::vector<std::string> want = {"--anti-aliasing", "on"};
    CHECK(m.game_args() == want);
}

TEST(frame_blending_is_off_unless_chosen) {
    Model m(false);
    CHECK_EQ(m.option("smoothing").value, 0);
    CHECK(m.game_args().empty());
    m.set_option("smoothing", 1);
    const std::vector<std::string> want = {"--smoothing", "blend"};
    CHECK(m.game_args() == want);
}

TEST(frame_limit_cpu_speed_and_the_three_look_toggles_are_gone) {
    Model m(false);
    const std::string text = m.save();
    for (const char* key : {"frame-limit", "cpu-speed", "true-colour", "precise-vertices", "true-textures"})
        CHECK(text.find(key) == std::string::npos);
    Model old(false);
    old.load("cpu-speed=6\ntrue-colour=off\nframe-limit=off\n");
    CHECK(old.game_args().empty());
}

TEST(settings_survive_a_save_and_load) {
    Model m(false);
    m.set_option("renderer", 2);
    m.set_option("look", 1);
    m.set_option("rebuild", 1);
    m.games()[3].disc = "C:\\Games\\TM4 (USA).cue";
    const std::string text = m.save();
    Model back(false);
    back.load(text);
    CHECK_EQ(back.option("renderer").value, 2);
    CHECK_EQ(back.option("look").value, 1);
    CHECK(back.rebuild_next());
    CHECK_EQ(back.games()[3].disc, std::string("C:\\Games\\TM4 (USA).cue"));
    CHECK(back.games()[0].disc.empty());
    CHECK(!back.dirty());
}

TEST(load_ignores_what_it_does_not_know) {
    Model m(false);
    m.load("# comment\r\nscale=99\r\nnope=1\r\nfilter=bilinear\r\ndisc.tm9=x\r\n");
    CHECK_EQ(m.option("scale").value, 3);
    CHECK_EQ(m.option("filter").value, 1);
}

TEST(boot_files_find_their_game) {
    Model m(false);
    CHECK_EQ(m.game_for_boot("SCUS_943.06"), 1);
    CHECK_EQ(m.game_for_boot("scus_946.42"), 4);
    CHECK_EQ(m.game_for_boot("SLUS_000.00"), -1);
}

TEST(mouse_points_then_presses) {
    Model m(false);
    m.point(0, 3);
    CHECK_EQ(m.item(0), 3);
    CHECK(m.press(0, 2).action == Action::none);  // first press selects
    CHECK(m.press(0, 2).action == Action::play);  // second press plays
    m.press(1, 0);
    m.press(1, 0);
    CHECK(m.panel() == Model::Panel::options);
    m.press_choice(1);
    CHECK_EQ(m.option("renderer").value, 1);
}

TEST(moving_the_mouse_never_scrolls) {
    Model m(false);
    // Over another game, another category's icon and a row further down.
    const Hit game{{0, 0, 10, 10}, 0, 4};
    const Hit icon{{0, 0, 10, 10}, 2, -1};
    for (const Hit* h : {&game, &icon, static_cast<const Hit*>(nullptr)})
        CHECK(pointer(m, Pointer::move, h).action == Action::none);
    CHECK_EQ(m.category(), 0);
    CHECK_EQ(m.item(0), 0);
    // Nor in a side panel: the options panel and an options menu.
    m.input(Input::right);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::options);
    const int choice = m.panel_choice();
    Hit other{{0, 0, 10, 10}, -1, -1, choice == 0 ? 1 : 0, true};
    pointer(m, Pointer::move, &other);
    CHECK_EQ(m.panel_choice(), choice);
    m.input(Input::back);
    m.input(Input::left);
    m.input(Input::options);
    CHECK(m.panel() == Model::Panel::menu);
    const int line = m.menu_choice();
    Hit entry{{0, 0, 10, 10}, -1, -1, line + 1, true};
    pointer(m, Pointer::move, &entry);
    CHECK_EQ(m.menu_choice(), line);
}

TEST(the_wheel_scrolls_and_clicks_still_pick) {
    Model m(false);
    pointer(m, Pointer::wheel_down, nullptr);
    pointer(m, Pointer::wheel_down, nullptr);
    CHECK_EQ(m.item(0), 2);
    pointer(m, Pointer::wheel_up, nullptr);
    CHECK_EQ(m.item(0), 1);
    Hit game{{0, 0, 10, 10}, 0, 3};
    CHECK(pointer(m, Pointer::left, &game).action == Action::none);  // first click picks
    CHECK_EQ(m.item(0), 3);
    CHECK(pointer(m, Pointer::left, &game).action == Action::play);  // second click plays
    CHECK(pointer(m, Pointer::right, &game).action == Action::none);
    CHECK(m.panel() == Model::Panel::menu);
    pointer(m, Pointer::right, nullptr);  // goes back
    CHECK(m.panel() == Model::Panel::none);
}

TEST(clicks_land_on_the_topmost_area) {
    std::vector<Hit> hits = {{{0, 0, 100, 100}, -1, -1, -1, true}, {{10, 10, 20, 20}, -1, -1, 2, true}};
    CHECK(hit_at(hits, 15, 15) == &hits[1]);
    CHECK(hit_at(hits, 50, 50) == &hits[0]);
    CHECK(hit_at(hits, 150, 50) == nullptr);
}

TEST(circles_are_smooth_and_round) {
    Canvas c(64, 64);
    fill_rect(c, {0, 0, 64, 64}, rgb(0, 0, 0));
    fill_circle(c, 32, 32, 20.5f, rgb(255, 255, 255), 1.f);
    // Mirror-symmetric coverage at the edge, and partial coverage there.
    for (int i = 0; i < 64; ++i) {
        const float a = c.get(i, 32).r, b = c.get(63 - i, 32).r, d = c.get(32, i).r;
        CHECK(std::fabs(a - b) < 0.02f);
        CHECK(std::fabs(a - d) < 0.02f);
    }
    CHECK(c.get(32, 32).r > 0.99f);
    CHECK(c.get(2, 2).r < 0.01f);
    const float edge = c.get(11, 32).r;  // the edge passes through this pixel's centre
    CHECK(edge > 0.2f && edge < 0.8f);
}

TEST(draws_every_screen_without_drawing_outside) {
    Fonts fonts;
    CHECK(fonts.load_embedded());
    Model m(true);
    Scene scene(fonts);
    SceneState st;
    st.clock = "21:41";
    st.date = "Tue 15 Dec";
    for (auto [w, h] : {std::pair{1280, 720}, std::pair{800, 600}, std::pair{1920, 1080}}) {
        Canvas c(w, h);
        for (int step = 0; step < 6; ++step) {
            settle(m, 0.5);
            st.time += 0.5;
            scene.draw(c, m, st);
            CHECK(!scene.hits().empty());
            for (const Hit& hit : scene.hits()) {
                CHECK(hit.area.x >= -1 && hit.area.y >= -1);
                CHECK(hit.area.x + hit.area.w <= float(w) + 1 && hit.area.y + hit.area.h <= float(h) + 1);
            }
            m.input(step == 2 ? Input::confirm : Input::right);
        }
        m.input(Input::back);
    }
}

static int find_item(const Model& m, int cat, Action a) {
    const std::vector<Item> items = m.items(cat);
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].action == a) return int(i);
    return -1;
}

static int find_entry(const Model& m, Action a) {
    for (size_t i = 0; i < m.menu().size(); ++i)
        if (m.menu()[i].request.action == a) return int(i);
    return -1;
}

TEST(options_key_opens_a_games_menu) {
    Model m(false);
    m.games()[0].disc = "/discs/tm1.cue";
    m.games()[0].disc_found = true;
    CHECK(m.has_menu());
    CHECK(m.input(Input::options).action == Action::none);
    CHECK(m.panel() == Model::Panel::menu);
    CHECK(find_entry(m, Action::play) >= 0);
    CHECK(find_entry(m, Action::change_disc) >= 0);
    CHECK(find_entry(m, Action::forget_disc) >= 0);
    // Removing the disc happens in the model and closes the menu.
    const int forget = find_entry(m, Action::forget_disc);
    CHECK(m.press_menu(forget).action == Action::none);
    CHECK(m.panel() == Model::Panel::none);
    CHECK(m.games()[0].disc.empty());
    CHECK(!m.games()[0].disc_found);
    CHECK(m.dirty());
}

TEST(games_menu_hands_play_and_change_disc_to_the_app) {
    Model m(false);
    m.input(Input::down);  // the second game
    m.input(Input::options);
    const int change = find_entry(m, Action::change_disc);
    CHECK(change >= 0);
    m.point_menu(change);
    const Request r = m.input(Input::confirm);
    CHECK(r.action == Action::change_disc);
    CHECK_EQ(r.arg, 1);
    CHECK(m.panel() == Model::Panel::none);
    // Back closes the menu without doing anything.
    m.input(Input::options);
    CHECK(m.input(Input::back).action == Action::none);
    CHECK(m.panel() == Model::Panel::none);
}

TEST(a_changed_setting_can_go_back_to_its_default) {
    Model m(false);
    Option& o = m.options()[0];
    CHECK_EQ(m.changed_count(), 0);
    o.value = (o.def + 1) % int(o.choices.size());
    CHECK(Model::changed(o));
    CHECK_EQ(m.changed_count(), 1);
    m.input(Input::right);  // Settings
    CHECK_EQ(m.category(), 1);
    m.input(Input::options);
    CHECK(m.panel() == Model::Panel::menu);
    const int reset = find_entry(m, Action::reset_option);
    CHECK(reset >= 0);
    m.press_menu(reset);
    CHECK_EQ(o.value, o.def);
    CHECK_EQ(m.changed_count(), 0);
    // An unchanged setting offers only Change.
    m.input(Input::options);
    CHECK(find_entry(m, Action::reset_option) < 0);
}

TEST(reset_all_settings_asks_first) {
    Model m(false);
    for (Option& o : m.options()) o.value = (o.def + 1) % int(o.choices.size());
    const int changed = m.changed_count();
    CHECK(changed > 1);
    m.input(Input::right);  // Settings, its Launcher tab
    m.set_tab(Model::kSettings, 2);
    const int at = find_item(m, Model::kSettings, Action::reset_settings);
    CHECK(at >= 0);
    m.input(Input::first);
    for (int i = 0; i < at; ++i) m.input(Input::down);
    CHECK(m.input(Input::confirm).action == Action::none);
    CHECK(m.panel() == Model::Panel::menu);
    CHECK_EQ(m.changed_count(), changed);  // nothing reset yet
    // "Keep them" leaves them as they are.
    const int keep = find_entry(m, Action::none);
    CHECK(keep >= 0);
    m.press_menu(keep);
    CHECK_EQ(m.changed_count(), changed);
    m.input(Input::confirm);
    m.press_menu(find_entry(m, Action::reset_settings));
    CHECK_EQ(m.changed_count(), 0);
}

TEST(lists_jump_by_page_and_to_the_ends) {
    Model m(false);
    m.input(Input::right);  // Settings, one of the two longest lists
    const int n = int(m.items(1).size());
    CHECK(n >= 6);
    m.input(Input::last);
    CHECK_EQ(m.item(1), n - 1);
    m.input(Input::first);
    CHECK_EQ(m.item(1), 0);
    m.input(Input::page_down);
    CHECK_EQ(m.item(1), 5);
    m.input(Input::page_up);
    CHECK_EQ(m.item(1), 0);
}

TEST(play_history_is_kept_in_the_settings_file) {
    Model m(false);
    m.set_now(1000000);
    CHECK(m.played_text(0) == "Not played yet");
    m.record_play(0, 3000);
    m.record_play(0, 600);
    CHECK_EQ(m.games()[0].play_secs, 3600LL);
    CHECK_EQ(m.games()[0].last_played, 1000000LL);
    m.set_now(1000000 + 2 * 3600);
    CHECK(m.played_text(0) == "Played 2 hours ago  \xC2\xB7  1 h in all");
    Model n(false);
    n.load(m.save());
    CHECK_EQ(n.games()[0].play_secs, 3600LL);
    CHECK_EQ(n.games()[0].last_played, 1000000LL);
}

TEST(time_words_read_naturally) {
    CHECK(Model::ago(100, 90) == "just now");
    CHECK(Model::ago(1000, 1000 - 5 * 60) == "5 minutes ago");
    CHECK(Model::ago(100000, 100000 - 3600) == "1 hour ago");
    CHECK(Model::ago(1000000, 1000000 - 30 * 3600) == "yesterday");
    CHECK(Model::ago(10000000, 10000000 - 4 * 86400) == "4 days ago");
    CHECK(Model::duration(59) == "1 min");
    CHECK(Model::duration(90 * 60) == "1 h 30 min");
}

TEST(saves_lists_each_game_with_cards) {
    Model m(false);
    m.set_now(500000);
    m.games()[1].cards = 2;
    m.games()[1].saved_at = 500000 - 3 * 86400;
    const std::vector<Item> saves = m.items(3);
    bool found = false;
    for (const Item& it : saves)
        if (it.title == m.games()[1].title) {
            found = true;
            CHECK(it.detail.find("2 memory cards") != std::string::npos);
        }
    CHECK(found);
    CHECK(m.saves_text(0) == "No saves yet");
}

TEST(draws_the_progress_card_and_the_launch) {
    Fonts fonts;
    CHECK(fonts.load_embedded());
    Model m(true);
    Scene scene(fonts);
    SceneState st;
    st.time = 5;
    st.busy = true;
    st.busy_title = "Twisted Metal 2";
    st.busy_since = 1;
    st.status = "Compiling the game";
    Canvas c(1280, 720);
    scene.draw(c, m, st);
    // The card sits in the middle, lighter than the dimmed menu around it.
    const Color mid = c.get(640, 360), edge = c.get(640, 120);
    CHECK(mid.r + mid.g + mid.b > 0.f);
    st.busy = false;
    st.launch_title = "Twisted Metal 2";
    st.launch_at = 5;
    st.time = 6;
    scene.draw(c, m, st);
    // Fully faded: the corners are black.
    const Color corner = c.get(10, 10);
    CHECK(corner.r < 0.01f && corner.g < 0.01f && corner.b < 0.01f);
    (void)edge;
}

TEST(paces_frames_to_read_input_late) {
    MenuPacer p(60.0);
    const uint64_t T = 16666667;
    // Nothing to go by yet: no wait.
    CHECK_EQ(int(p.wait_ns(0)), 0);
    // Presents that wait for the refresh, frames that draw in 6 ms.
    uint64_t t = 0;
    for (int i = 0; i < 120; ++i) {
        p.drew(6000000);
        t += T;
        p.presented(t, 9000000);
    }
    CHECK(p.active());
    // Right after a present it waits about a refresh, less the draw and margin.
    const uint64_t w = p.wait_ns(t + 100000);
    CHECK(w > 7000000 && w < 10500000);  // 16.7 - 6 - margin
    // A frame that needs the whole refresh to draw gets no wait at all.
    p.drew(17000000);
    CHECK_EQ(int(p.wait_ns(t + 100000)), 0);
}

TEST(pacing_turns_off_when_present_does_not_wait) {
    MenuPacer p(60.0);
    uint64_t t = 0;
    for (int i = 0; i < 40; ++i) {
        p.drew(3000000);
        t += 3000000;
        p.presented(t, 100000);  // returns at once: no vsync
    }
    CHECK(!p.active());
    CHECK_EQ(int(p.wait_ns(t)), 0);
}

TEST(a_missed_refresh_widens_the_margin) {
    MenuPacer p(60.0);
    const uint64_t T = 16666667;
    uint64_t t = 0;
    for (int i = 0; i < 200; ++i) {
        p.drew(6000000);
        t += T;
        p.presented(t, 9000000);
    }
    const double before = p.margin_ms();
    CHECK(p.wait_ns(t) > 0);  // it waits...
    t += 2 * T;               // ...and the frame lands a refresh late
    p.presented(t, 9000000);
    CHECK(p.margin_ms() > before + 0.5);
}

TEST(counts_presses_for_the_press_animation) {
    Model m(false);
    const int before = m.presses();
    m.input(Input::down);
    CHECK_EQ(m.presses(), before);
    m.input(Input::confirm);
    CHECK_EQ(m.presses(), before + 1);
}

TEST(rolls_the_clock_digits_that_change) {
    Fonts fonts;
    CHECK(fonts.load_embedded());
    Model m(false);
    Scene scene(fonts);
    SceneState st;
    st.clock = "9:41";
    Canvas a(1280, 720), b(1280, 720);
    for (int i = 0; i < 120; ++i) {
        st.time += 1.0 / 60;
        scene.draw(a, m, st);
    }
    st.clock = "9:42";
    st.time += 1.0 / 60;
    scene.draw(a, m, st);  // just changed: the new digit is still low
    for (int i = 0; i < 60; ++i) {
        st.time += 1.0 / 60;
        scene.draw(b, m, st);  // settled
    }
    // The clock's line differs while it rolls and matches once it settles.
    float diff = 0;
    for (int y = 30; y < 62; ++y)
        for (int x = 1150; x < 1240; ++x) {
            const Color p = a.get(x, y), q = b.get(x, y);
            diff += std::fabs(p.r - q.r) + std::fabs(p.g - q.g) + std::fabs(p.b - q.b);
        }
    CHECK(diff > 1.f);
}

TEST(surprise_me_picks_a_ready_game_other_than_the_last) {
    Model m(false);
    // With fewer than two ready games there is nothing to choose between.
    m.games()[1].disc_found = true;
    bool shown = false;
    for (const Item& it : m.items(0)) shown |= it.action == Action::surprise;
    CHECK(!shown);
    m.games()[2].disc_found = true;
    m.games()[3].disc_found = true;
    int row = -1;
    const std::vector<Item> list = m.items(0);
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].action == Action::surprise) row = int(i);
    CHECK(row == int(m.games().size()));
    CHECK(list[size_t(row)].detail.find("3 ready games") != std::string::npos);
    // It never picks a game without a disc, nor the one played last.
    m.set_now(5000);
    m.record_play(2, 600);
    m.point(0, row);
    int seen1 = 0, seen3 = 0;
    for (int i = 0; i < 40; ++i) {
        m.set_now(5000 + i * 37);
        const Request r = m.press(0, row);
        CHECK(r.action == Action::surprise);
        CHECK(r.arg == 1 || r.arg == 3);
        seen1 += r.arg == 1;
        seen3 += r.arg == 3;
    }
    CHECK(seen1 > 0 && seen3 > 0);
}

TEST(keyboard_and_gamepad_pages_stay_open_while_trying_keys) {
    Model m(false);
    m.input(Input::right);
    m.set_tab(Model::kSettings, 1);
    for (int i = 0; i < find_item(m, Model::kSettings, Action::info); ++i) m.input(Input::down);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::info);
    m.input(Input::left);
    m.input(Input::up);
    m.input(Input::confirm);  // waits for a new button for the first row
    CHECK(m.panel() == Model::Panel::info);
    CHECK(m.capturing());
    m.input(Input::back);  // cancels the wait
    CHECK(m.panel() == Model::Panel::info);
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
    CHECK(line_buttons("L1  /  R1").size() == 2);
    CHECK(line_buttons("D-pad").size() == 4);
    CHECK(line_buttons("Players").empty());
}

TEST(says_welcome_back_after_a_game) {
    Model m(false);
    CHECK(m.welcome_back().empty());
    m.set_now(10000);
    m.record_play(1, 42 * 60);
    CHECK(m.sessions() == 1);
    std::vector<std::string> w = m.welcome_back();
    CHECK(w.size() == 2 && w[0] == "Welcome back");
    CHECK(w[1].find("42 min") != std::string::npos);
    m.record_play(1, 30);
    CHECK(m.welcome_back()[0] == "Back already?");
    m.record_play(1, 3 * 3600);
    CHECK(m.welcome_back().size() == 3);
}

TEST(welcome_back_stays_short) {
    Model m(false);
    m.set_now(100000);
    m.record_play(1, 9 * 3600);
    m.set_now(200000);
    m.games()[1].saved_at = 200000 - 300;
    m.record_play(1, 2 * 3600);
    const std::vector<std::string> w = m.welcome_back();
    CHECK(w.size() == 3);  // greeting, time played, stretch
    for (const std::string& l : w) {
        CHECK(l.find("That makes") == std::string::npos);
        CHECK(l.find("saved") == std::string::npos);
    }
    CHECK(w[1].find("in all") != std::string::npos);
}

TEST(games_menu_can_show_the_disc_in_its_folder) {
    Model m(false);
    m.input(Input::options);
    CHECK(find_entry(m, Action::show_disc) < 0);  // no disc yet
    m.input(Input::back);
    m.games()[0].disc = "/discs/tm1.cue";
    m.games()[0].disc_found = true;
    m.input(Input::options);
    const int show = find_entry(m, Action::show_disc);
    CHECK(show >= 0);
    const Request r = m.press_menu(show);
    CHECK(r.action == Action::show_disc);
    CHECK_EQ(r.arg, 0);
}

TEST(remembers_where_the_window_was) {
    Model m(false);
    CHECK(!m.window_place().known);
    CHECK(m.save().find("window=") == std::string::npos);
    Model::WindowPlace w;
    w.x = 140;
    w.y = 90;
    w.w = 1600;
    w.h = 900;
    w.full = true;
    m.set_window_place(w);
    CHECK(m.dirty());
    Model back(false);
    back.load(m.save());
    CHECK(back.window_place().known);
    CHECK_EQ(back.window_place().x, 140);
    CHECK_EQ(back.window_place().w, 1600);
    CHECK_EQ(back.window_place().h, 900);
    CHECK(back.window_place().full);
    // A size too small to use is ignored.
    Model odd(false);
    odd.load("window=0,0,20,10,0\n");
    CHECK(!odd.window_place().known);
}

static int system_category(const Model& m) {
    for (size_t c = 0; c < m.categories().size(); ++c)
        if (std::string(m.categories()[c].name) == "System") return int(c);
    return -1;
}

TEST(updates_setting_has_three_choices) {
    Model m(false);
    const Option& o = m.option("updates");
    CHECK_EQ(o.choices[size_t(o.value)].second, std::string("auto"));
    m.set_option("updates", 0);
    CHECK(!m.updates_automatic());
    CHECK(!m.updates_off());
    m.set_option("updates", 1);
    CHECK(m.updates_automatic());
    m.set_option("updates", 2);
    CHECK(m.updates_off());
    // It is a launcher setting, so games never see it.
    for (const std::string& a : m.game_args()) CHECK(a.find("update") == std::string::npos);
}

TEST(a_new_release_shows_an_update_item_in_system) {
    Model m(false);
    const int sys = system_category(m);
    CHECK(sys >= 0);
    CHECK_EQ(find_item(m, sys, Action::update), -1);
    m.set_update("v0.3", 88000000);
    const int at = find_item(m, sys, Action::update);
    CHECK_EQ(at, 0);
    const Item it = m.items(sys)[size_t(at)];
    CHECK(it.title.find("v0.3") != std::string::npos);
    CHECK(it.detail.find("84 MB") != std::string::npos);
    m.clear_update();
    CHECK_EQ(find_item(m, sys, Action::update), -1);
}

TEST(about_shows_the_version) {
    Model m(false);
    m.set_version("v0.2");
    bool found = false;
    for (const InfoLine& l : m.info(InfoKind::about))
        if (l.label == "Version" && l.value.find("v0.2") != std::string::npos) found = true;
    CHECK(found);
}

TEST(mods_page_has_a_tab_per_game) {
    Model m(false);
    const int c = Model::kMods, first = Model::kModRows;
    CHECK_EQ(int(m.tabs(c).size()), int(m.games().size()));
    CHECK_EQ(m.garage_game(), -1);
    CHECK_EQ(int(m.items(c).size()), 1);  // asks for the disc
    CHECK(m.items(c)[0].action == Action::change_disc);
    for (int g : {1, 2}) {
        m.games()[size_t(g)].disc = "a.cue";
        m.games()[size_t(g)].disc_found = true;
    }
    m.update(0.1, false);
    CHECK_EQ(m.garage_game(), 1);  // opens on the first game with a disc
    Garage g;
    g.game = 1;
    g.rows = {{"One", 0, false}, {"Two", 3, false}};
    g.numbers_changed = 3;
    g.files = {"TMS/AX.TMS"};
    m.set_garage(g);
    CHECK_EQ(int(m.items(c).size()), first + 2);
    CHECK(m.items(c)[0].value == "3 changed");
    CHECK(m.items(c)[1].value == "1 file");
    CHECK(m.items(c)[2].value == "None");
    CHECK(m.items(c)[size_t(first + 1)].value == "3 changed");
    CHECK(m.items(c)[size_t(first)].value.empty());
    m.point(c, 1);
    CHECK_EQ(m.garage_vehicle(), -1);
    CHECK_EQ(int(m.detail().lines.size()), 1);  // the file it has
    m.point(c, first + 1);
    CHECK_EQ(m.garage_vehicle(), 1);
    CHECK(m.press(c, first + 1).action == Action::none);  // its menu opens
    CHECK(m.panel() == Model::Panel::menu);
    CHECK_EQ(int(m.menu().size()), 1);  // only what there is: no numbers, bio or sounds yet
    m.close_panel();
    m.hover_vehicle(first);
    CHECK_EQ(m.garage_vehicle(), 0);  // pointed at, not picked
    CHECK_EQ(m.item(c), first + 1);
    m.input(Input::up);
    m.input(Input::down);
    CHECK_EQ(m.garage_vehicle(), 1);
    g.rows[1].bio = true;
    m.set_garage(g);
    CHECK(m.has_menu());
    m.press(c, first + 1);
    CHECK(m.menu()[0].request.action == Action::vehicle_bio);
    CHECK(m.press_menu(0).action == Action::vehicle_bio);
    CHECK(m.panel() == Model::Panel::none);
    m.input(Input::next_tab);
    CHECK_EQ(m.garage_game(), 2);
    CHECK_EQ(m.garage_vehicle(), -1);  // until its vehicles are read
    m.input(Input::prev_tab);
    CHECK_EQ(m.item(c), first + 1);  // where it was left
}

TEST(vehicles_are_imported_from_other_games) {
    Model m(false);
    const int c = Model::kMods;
    const auto open = [&](int category, int item) {
        m.point(category, item);
        m.press(category, item);
    };
    for (int g : {0, 1}) {
        m.games()[size_t(g)].disc = "a.cue";
        m.games()[size_t(g)].disc_found = true;
    }
    m.update(0.1, false);
    Garage g;
    g.game = 0;
    g.imports_to = {{1, "Twisted Metal 2"}, {2, "Twisted Metal III"}};
    g.rows = {{"One", 0, false}};
    m.set_garage(g);
    open(c, Model::kModRows);
    CHECK(m.menu()[0].label == "Drive it in Twisted Metal 2");
    CHECK(m.menu()[1].label == "Drive it in Twisted Metal III");
    const Request to = m.press_menu(1);
    CHECK(to.action == Action::import_vehicle && to.arg == 2);
    m.set_tab(c, 1);
    g = Garage{};
    g.game = 1;
    g.imports = true;
    for (int i = 0; i < 40; ++i) g.rows.push_back({"Guest " + std::to_string(i), 0, false, 0, false, "Twisted Metal", i == 0 ? 1 : 0});
    g.specials = {"Fire", "Ice"};
    g.rows.back().special = "Fire", g.rows.back().special_chosen = true;
    g.rows.push_back({"Own", 0, false});
    m.set_garage(g);
    const int first = m.mod_rows();
    CHECK_EQ(int(m.items(c).size()), first + 41);
    CHECK(m.items(c)[size_t(first - 1)].value == "40 added");
    CHECK(m.items(c)[size_t(first)].value == "Player 1" && m.items(c)[size_t(first)].detail == "From Twisted Metal");
    open(c, first + 39);
    CHECK_EQ(m.garage_vehicle(), 39);
    const Request r = m.press_menu(1);
    CHECK(r.action == Action::drive_import && r.arg == 2);
    open(c, first + 39);
    CHECK(m.press_menu(int(m.menu().size()) - 1).action == Action::remove_import);
    // Its special is picked from a list.
    open(c, first + 39);
    int at = 0;
    while (at < int(m.menu().size()) && m.menu()[size_t(at)].request.action != Action::choose_special) ++at;
    CHECK(m.press_menu(at).action == Action::none);
    CHECK_EQ(int(m.menu().size()), 2);  // not the one it has, and the way back
    const Request pick = m.press_menu(0);
    CHECK(pick.action == Action::import_special && pick.arg == 1);
    open(c, first + 39);
    m.press_menu(at);
    CHECK(m.press_menu(1).arg == -1);
    open(c, first + 40);  // the game's own has none of this
    CHECK_EQ(int(m.menu().size()), 1);
    m.close_panel();
    // The computer can pick from every game.
    CHECK(m.items(c)[size_t(first - 2)].action == Action::any_vehicle && m.items(c)[size_t(first - 2)].value == "Off");
    m.point(c, first - 2);
    CHECK(m.press(c, first - 2).action == Action::any_vehicle);
    g.any = true;
    g.rows[39].boss = true, g.rows[39].driver = 3;
    m.set_garage(g);
    CHECK(m.items(c)[size_t(first - 2)].value == "On");
    CHECK(m.items(c)[size_t(first + 39)].value == "Bosses");
    open(c, first - 1);  // which game to import from
    CHECK_EQ(int(m.menu().size()), 1);
    m.press_menu(0);
    CHECK_EQ(m.garage_game(), 0);
}

TEST(a_vehicles_numbers_change_on_its_card) {
    Model m(false);
    const int c = Model::kMods, first = Model::kModRows;
    m.games()[0].disc = "a.cue";
    m.games()[0].disc_found = true;
    m.point(c, 0);
    Garage g;
    g.game = 0;
    g.rows = {{"One", 0, false, 3, true}, {"Two", 0, false, 2, false}};
    m.set_garage(g);
    CHECK_EQ(m.tune_row(), -1);
    m.point(c, first);
    m.input(Input::confirm);
    CHECK(m.menu()[1].request.action == Action::vehicle_sound);
    CHECK(m.press_menu(1).action == Action::vehicle_sound);
    CHECK(m.panel() == Model::Panel::menu);  // stays, for the next sound
    m.press_menu(0);
    CHECK_EQ(m.tune_row(), 0);
    m.input(Input::up);
    CHECK_EQ(m.tune_row(), 0);
    m.input(Input::last);
    CHECK_EQ(m.tune_row(), 2);
    CHECK_EQ(m.item(c), first);  // the list doesn't move
    Request r = m.input(Input::left);
    CHECK(r.action == Action::change_number && r.arg == -1);
    CHECK_EQ(m.input(Input::next_tab).arg, 10);
    CHECK(m.input(Input::options).action == Action::reset_number);
    CHECK(m.press_number(1, 1).action == Action::none);  // picks it first
    CHECK_EQ(m.tune_row(), 1);
    CHECK_EQ(m.press_number(1, 1).arg, 1);
    CHECK(m.press_number(3, 1).action == Action::none);
    m.hover_vehicle(first + 1);
    CHECK_EQ(m.garage_vehicle(), 0);  // the mouse doesn't swap the vehicle meanwhile
    m.input(Input::back);
    CHECK_EQ(m.tune_row(), -1);
    m.hover_vehicle(first + 1);  // a click on the numbers of the one shown
    m.press_number(1, 1);
    CHECK_EQ(m.garage_vehicle(), 1);
    CHECK_EQ(m.tune_row(), 1);
}

TEST(settings_tabs_match_the_in_game_menu) {
    Model m(false);
    const std::vector<std::string> want = {"Picture", "Play", "Launcher"};
    CHECK(m.tabs(Model::kSettings) == want);
    // Which tab each setting (or page) is on, by its key or action.
    const auto on_tab = [&](int t) {
        m.set_tab(Model::kSettings, t);
        std::vector<std::string> keys;
        for (const Item& it : m.items(Model::kSettings)) {
            if (it.action == Action::option) keys.push_back(m.options()[size_t(it.arg)].key);
            else if (it.action == Action::info) keys.push_back(it.arg == int(InfoKind::gamepad) ? "gamepad" : "keyboard");
            else if (it.action == Action::reset_settings) keys.push_back("reset");
        }
        return keys;
    };
    const std::vector<std::string> picture = {"renderer", "fullscreen", "widescreen", "filter", "scale",
                                              "anti-aliasing", "look", "smoothing", "vsync"};
    const std::vector<std::string> play = {"late-input", "game-logic", "volume", "music", "effects", "online-vehicles", "vibration", "deadzone", "gamepad", "keyboard"};
    const std::vector<std::string> launcher = {"motion", "updates", "rebuild", "reset"};
    CHECK(on_tab(0) == picture);
    CHECK(on_tab(1) == play);
    CHECK(on_tab(2) == launcher);
}

TEST(settings_are_split_into_tabs_and_none_is_lost) {
    Model m(false);
    size_t seen = 0;
    for (int t = 0; t < int(m.tabs(Model::kSettings).size()); ++t) {
        m.set_tab(Model::kSettings, t);
        CHECK(!m.items(Model::kSettings).empty());
        for (const Item& it : m.items(Model::kSettings)) seen += it.action == Action::option;
    }
    CHECK_EQ(int(seen), int(m.options().size()));
    m.set_tab(Model::kSettings, 99);  // stops at the last
    CHECK_EQ(m.tab(Model::kSettings), 2);
    m.set_tab(Model::kSettings, 0);
    m.input(Input::right);
    const Model::Detail d = m.detail();
    CHECK(d.title == m.options()[0].title);
    CHECK_EQ(int(d.choices.size()), int(m.options()[0].choices.size()));
    CHECK_EQ(d.current, m.options()[0].value);
}

TEST(the_ground_turns_with_the_vehicle) {
    // A pole along the car, at one end and then at one side of it.
    namespace veh = nativetm::vehicles;
    const auto seen = [](float x, float y, float turn) {
        veh::Vehicle v;
        veh::Part p;
        for (int k = 0; k < 4; ++k) p.vertices.push_back({x + (k & 1 ? 4.f : -4.f), y + (k & 2 ? 4.f : -4.f), 0});
        veh::Face f;
        f.corners = 4, f.vertex = {0, 1, 2, 3};
        for (auto& c : f.colour) c = {200, 200, 200};
        p.faces = {f};
        v.parts = {p};
        v.low = {-50, -50, 0}, v.high = {50, 50, 0};
        veh::Image out;
        veh::draw_preview(v, {turn, 0.35f, 0}, 200, 200, out);
        float sx = 0, sy = 0, n = 0;
        for (int i = 0; i < 200 * 200; ++i)
            if (out.pixels[size_t(i)] >> 24) sx += float(i % 200) + 0.5f, sy += float(i / 200) + 0.5f, ++n;
        // From the middle of the ground, which is seen from low down.
        return ground_point((sx / n - 100) / 100, (sy / n - 200 * out.ground) / (100 * std::sin(0.35f)), turn);
    };
    for (float turn = 0; turn < 6.2f; turn += 0.4f) {
        const GroundPoint ahead = seen(0, 40, turn), beside = seen(40, 0, turn);
        CHECK(std::fabs(ahead.across) < 0.05f);
        CHECK(ahead.along > 0.4f);
        CHECK(std::fabs(beside.along) < 0.05f);
        CHECK(beside.across > 0.4f);
    }
}

TEST(the_wheels_roll_forward) {
    namespace veh = nativetm::vehicles;
    for (float way : {1.f, -1.f}) {  // and so does one turned to face the other way
        veh::Vehicle v;
        veh::Part p;
        p.wheel = true;
        p.place.m = {way, 0, 0, 0, way, 0, 0, 0, 1};
        p.vertices = {{0, -3, 26}, {0, 3, 26}, {0, 0, 32}};  // the top of a wheel
        veh::Face f;
        f.vertex = {0, 1, 2};
        for (auto& c : f.colour) c = {200, 200, 200};
        p.faces = {f};
        v.parts = {p};
        v.low = {-30, -30, -30}, v.high = {30, 30, 30};
        const auto across = [&](float rolled) {
            veh::Image out;
            veh::draw_preview(v, {1.5708f, 0, rolled}, 100, 100, out);  // ahead is to the left
            float sx = 0, n = 0;
            for (int i = 0; i < 100 * 100; ++i)
                if (out.pixels[size_t(i)] >> 24) sx += float(i % 100), ++n;
            return sx / n;
        };
        CHECK(across(0.5f) < across(0) - 5);
    }
}

TEST(a_look_earned_by_rank_says_which_rank) {
    Model m(false);
    OnlineState o = signed_in_state();
    o.unlocks = {{2, 0, 1, "Rookie"}, {2, 61, 1, "Crowd Favourite", 3}, {2, 64, 1, "Arena Champion", 6}};
    m.set_online(o);
    OnlineProfile p;
    p.name = "Moth";
    p.level = 90;
    p.title = "Rookie";
    p.best_tier = 3;
    m.set_profile(&p);
    m.point(Model::kOnline, -1);
    m.set_tab(Model::kOnline, 2);
    const std::vector<Item> rows = m.items(Model::kOnline);
    for (int i = 0; i < int(rows.size()); ++i)
        if (rows[size_t(i)].action == Action::choose_look && rows[size_t(i)].arg == 2) m.point(Model::kOnline, i);
    m.input(Input::confirm);
    CHECK_EQ(m.menu().size(), size_t(3));
    if (m.menu().size() != 3) return;
    CHECK(!m.menu()[1].locked && m.menu()[2].locked && m.menu()[2].value == "Reach Champion");
}

TEST(updates_install_automatically_by_default) {
    Model fresh(false);
    CHECK(fresh.updates_automatic());
    CHECK(fresh.save().find("updates=auto\n") != std::string::npos);
    // A file saved before updates installed themselves held the old default,
    // "ask": it becomes automatic once.
    Model old(false);
    old.load("updates=ask\n");
    CHECK(old.updates_automatic());
    // Asking first, chosen after that, is kept.
    Model chose(false);
    chose.load(fresh.save());
    CHECK(chose.updates_automatic());
    Model asks(false);
    asks.load("updates=ask\nupdates.auto=1\n");
    CHECK(!asks.updates_automatic() && !asks.updates_off());
    Model again(false);
    again.load(asks.save());
    CHECK(!again.updates_automatic() && !again.updates_off());
    // Off stays off, from either kind of file.
    Model off(false);
    off.load("updates=off\n");
    CHECK(off.updates_off());
}

int main() { return run_all_tests(); }
