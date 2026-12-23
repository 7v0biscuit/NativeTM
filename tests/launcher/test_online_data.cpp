// The launcher's reading of what the online commands print. The lines are the
// ones tools/server and src/online/cli.c write.
#include <cmath>
#include <string>
#include <vector>

#include "../testing.h"
#include "online_data.h"
#include "people_data.h"

using namespace nativetm::launcher;

TEST(reads_a_profile) {
    OnlineProfile p;
    CHECK(read_profile({"[nativetm] something else",
                        "  Road level Warden  level 4  (1830 XP)  Red Wheel, Road Rager",
                        "  ranked: rating 1532, Silver, 14 ranked matches this season (9 won, 5 lost)",
                        "  tm1: rating 1010, Unplaced, 2 ranked matches this season (1 won, 1 lost)",
                        "  badge: season 1, ranked, Bronze",
                        "  tm3 won against Kestrel (rating 1532)",
                        "  smallbrawl lost against a deleted player (rating 1516)"},
                       p));
    CHECK(p.name == "Road level Warden");
    CHECK_EQ(p.level, 4);
    CHECK_EQ(int(p.xp), 1830);
    CHECK(p.colour == "Red" && p.icon == "Wheel" && p.title == "Road Rager");
    CHECK_EQ(int(p.ratings.size()), 2);
    CHECK(p.ranked() && p.ranked()->rating == 1532 && p.ranked()->tier == "Silver");
    CHECK_EQ(p.ranked()->matches, 14);
    CHECK_EQ(p.ranked()->won, 9);
    CHECK_EQ(p.ranked()->lost, 5);
    CHECK_EQ(int(p.badges.size()), 1);
    CHECK(p.badges[0].season == 1 && p.badges[0].tier == "Bronze");
    CHECK_EQ(int(p.matches.size()), 2);
    CHECK(p.matches[0].won && p.matches[0].opponent == "Kestrel" && p.matches[0].game == "tm3");
    CHECK(!p.matches[1].won && p.matches[1].opponent == "a deleted player");
}

TEST(no_profile_in_other_output) {
    OnlineProfile p;
    CHECK(!read_profile({"[nativetm] online: sign in first", ""}, p));
    CHECK(!read_profile({}, p));
}

TEST(levels_fill_the_way_the_server_counts_them) {
    // Level n to n+1 takes 500 + 100 n XP: level 2 starts at 600, 3 at 1300.
    OnlineProfile p;
    p.level = 1;
    p.xp = 300;
    CHECK(std::fabs(p.level_share() - 0.5f) < 0.001f);
    CHECK_EQ(int(p.to_next()), 300);
    p.level = 2;
    p.xp = 600;
    CHECK(std::fabs(p.level_share()) < 0.001f);
    CHECK_EQ(int(p.to_next()), 700);
}

TEST(reads_a_ranked_board) {
    Board b;
    CHECK(read_board({"[nativetm] leaderboard ranked, season 2, page 1",
                      "    1. Kestrel           rating 1810  Diamond   40 won, 9 lost",
                      "   12. A  B              rating 990  Bronze    3 won, 8 lost"},
                     b));
    CHECK(b.season == "Season 2");
    CHECK_EQ(int(b.rows.size()), 2);
    CHECK(b.rows[0].place == 1 && b.rows[0].name == "Kestrel" && b.rows[0].score == 1810);
    CHECK(b.rows[0].rank == "Diamond" && b.rows[0].detail == "40 won, 9 lost");
    CHECK(b.rows[1].place == 12 && b.rows[1].name == "A  B");
}

TEST(reads_a_level_board_and_an_empty_one) {
    Board b;
    CHECK(read_board({"[nativetm] leaderboard level, preseason 0, page 1",
                      "    1. Rook              level 12  (12600 XP)  Road Rager"}, b));
    CHECK(b.season == "Preseason");
    CHECK(b.rows[0].score == 12 && b.rows[0].detail == "12600 XP" && b.rows[0].rank == "Road Rager");
    CHECK(read_board({"[nativetm] leaderboard ranked, preseason 0, page 1"}, b));
    CHECK(b.rows.empty());
    CHECK(!read_board({"[nativetm] online: the NativeTM server didn't answer"}, b));
}

static Lobby lobby_of(int n) {
    Lobby l;
    lobby_line(l, "waiting for players");
    lobby_line(l, "lobby of " + std::to_string(n) + " players:");
    for (int i = 1; i <= n; ++i)
        lobby_line(l, "  seed " + std::to_string(i) + ": P" + std::to_string(i) + " (rating " + std::to_string(1600 - i * 10) + ")");
    return l;
}

TEST(follows_a_lobby_from_the_queue_to_the_standings) {
    Lobby l;
    CHECK(l.stage == Lobby::Stage::preparing);
    lobby_line(l, "waiting for players");
    CHECK(l.stage == Lobby::Stage::waiting);
    l = lobby_of(4);
    CHECK_EQ(int(l.players.size()), 4);
    CHECK(l.players[3].name == "P4" && l.players[3].rating == 1560);
    CHECK(l.stage == Lobby::Stage::between);
    lobby_line(l, "match 7 against P4 (controller 1)");
    lobby_line(l, "the draw: Twisted Metal III, North Pole");
    CHECK(l.stage == Lobby::Stage::playing);
    CHECK(l.opponent == "P4" && l.controller == 1);
    CHECK(l.game == "Twisted Metal III" && l.level == "North Pole");
    lobby_line(l, "match 7: P1 beat P4 (ratings 1608 and 1542)");
    CHECK(l.stage == Lobby::Stage::between);
    CHECK(l.opponent.empty());
    CHECK(l.players[3].out && !l.players[0].out);
    CHECK_EQ(l.players[0].rating, 1608);
    CHECK_EQ(l.players[0].change, 18);
    CHECK_EQ(l.players[3].change, -18);
    CHECK_EQ(l.players[0].wins, 1);
    // Someone else's match ending doesn't end this player's.
    lobby_line(l, "match 9 against P2 (controller 1)");
    lobby_line(l, "match 8: P2 beat P3 by forfeit (ratings 1600 and 1550)");
    CHECK(l.stage == Lobby::Stage::playing);
    CHECK(l.players[2].out);
    lobby_line(l, "match 9: P1 beat P2 (ratings 1620 and 1588)");
    lobby_line(l, "1. P1");
    lobby_line(l, "2. P2");
    lobby_line(l, "3. P3");
    lobby_line(l, "3. P4");
    CHECK(l.stage == Lobby::Stage::finished);
    CHECK(l.players[0].place == 1 && l.players[3].place == 3);
    CHECK(!l.news.empty() && l.news.size() <= 6);
    // The next lobby starts afresh.
    lobby_line(l, "lobby of 2 players:");
    CHECK(l.players.empty() && l.stage == Lobby::Stage::between);
}

TEST(a_void_match_sends_one_through) {
    Lobby l;
    l.me = "P2";
    lobby_line(l, "lobby of 2 players:");
    lobby_line(l, "  seed 1: P1 (rating 1500)");
    lobby_line(l, "  seed 2: P2 (rating 1500)");
    lobby_line(l, "match 1 against P1 (controller 2), replayed");
    CHECK(l.replay);
    lobby_line(l, "match 1 void: no agreed result, so it doesn't count; P1 goes through");
    CHECK(l.players[1].out && !l.players[0].out);
    CHECK_EQ(l.players[0].change, 0);
    CHECK_EQ(l.players[0].wins, 1);
    CHECK(l.me == "P2");
}

TEST(pairs_the_bracket_as_the_server_does) {
    CHECK(lobby_of(4).bracket() == (std::vector<int>{0, 3, 1, 2}));
    CHECK(lobby_of(8).bracket() == (std::vector<int>{0, 7, 3, 4, 1, 6, 2, 5}));
    CHECK(lobby_of(5).bracket() == (std::vector<int>{0, -1, 3, 4, 1, -1, 2, -1}));  // three byes
    CHECK(Lobby{}.bracket().empty());
}

TEST(names_games_and_picks_out_lines) {
    CHECK(game_title("tm1") == "Twisted Metal");
    CHECK(game_title("smallbrawl") == "Small Brawl");
    CHECK(game_title("ranked") == "Ranked");
    CHECK(game_title("other") == "other");
    CHECK(ranked_text("[nativetm] ranked:   seed 1: Rook (rating 1500)") == "  seed 1: Rook (rating 1500)");
    CHECK(ranked_text("[nativetm] online: couldn't find the NativeTM server").empty());
    CHECK(online_error("[nativetm] online: couldn't find the NativeTM server") == "Couldn't find the NativeTM server");
    CHECK(online_error("[nativetm] ranked: lobby of 2 players:").empty());
    CHECK(asked_for("[nativetm] choose a name for your profile: 3 to 16 letters, digits, spaces, - and _") == Asked::new_name);
    CHECK(asked_for("[nativetm] choose a password: 8 letters or more") == Asked::new_password);
    CHECK(asked_for("[nativetm] type the password again") == Asked::password_again);
    CHECK(asked_for("[nativetm] enter your name") == Asked::name);
    CHECK(asked_for("[nativetm] enter your password") == Asked::password);
    CHECK(asked_for("[nativetm] enter your recovery code") == Asked::recovery);
    CHECK(asked_for("[nativetm] signed in as Rook") == Asked::nothing);
    CHECK(recovery_code("[nativetm] recovery code: ABCD-EFGH-JKMN-PQRS") == "ABCD-EFGH-JKMN-PQRS");
    CHECK(recovery_code("[nativetm] signed in as Rook").empty());
    bool name = false, discord = true, github = false;
    CHECK(read_ways("[nativetm] sign-in: name yes, discord no, github yes", name, discord, github));
    CHECK(name && !discord && github);
    CHECK(!read_ways("[nativetm] signed in as Rook", name, discord, github));
}

TEST(a_match_says_what_it_earned) {
    Lobby l;
    l.me = "Road Warden";
    lobby_line(l, "lobby of 4 players:");
    lobby_line(l, "you: rating 1490 to 1512, Diamond after 14; level 4 to 5, 2705 XP; +325 XP: match 100 + win 50 + first win today 150 + win streak 25");
    CHECK(l.earned.known);
    CHECK_EQ(l.earned.rating_from, 1490);
    CHECK_EQ(l.earned.rating_to, 1512);
    CHECK(l.earned.tier == "Diamond");
    CHECK_EQ(l.earned.level_to, 5);
    CHECK_EQ(l.earned.xp, 325);
    CHECK_EQ(l.earned.parts.size(), size_t(4));
    CHECK(l.earned.parts[2].first == "First win today" && l.earned.parts[2].second == 150);
    // Someone who left hears that it earned nothing.
    lobby_line(l, "you: rating 1512 to 1490, Gold after 15; level 5 to 5, 2705 XP; +0 XP: left the match");
    CHECK(l.earned.known && l.earned.parts.empty() && l.earned.xp == 0);
    // The next match starts with nothing earned.
    lobby_line(l, "match 9 against Moth (controller 1)");
    CHECK(!l.earned.known);
}

TEST(a_profile_shows_its_form) {
    OnlineProfile p;
    CHECK(read_profile({"  Moth  level 2  (700 XP)  Red Wheel, Rookie", "  form: 3 wins in a row, best 5, highest rating 1310"}, p));
    CHECK_EQ(p.streak, 3);
    CHECK_EQ(p.best_streak, 5);
    CHECK_EQ(p.peak, 1310);
}

TEST(a_friendly_match_from_invitation_to_result) {
    Lobby l;
    l.me = "Moth";
    lobby_line(l, "waiting for Road Warden to answer");
    CHECK(l.stage == Lobby::Stage::waiting && l.friendly && l.waiting_for == "Road Warden");
    lobby_line(l, "waiting for the match");
    CHECK(l.friendly && l.waiting_for == "Road Warden");
    lobby_line(l, "lobby of 2 players: friendly");
    lobby_line(l, "  seed 1: Road Warden (rating 1500)");
    lobby_line(l, "  seed 2: Moth (rating 1000)");
    CHECK(l.friendly && l.stage == Lobby::Stage::between && l.players.size() == 2);
    lobby_line(l, "match 3 against Road Warden (controller 2)");
    CHECK(l.stage == Lobby::Stage::playing);
    lobby_line(l, "match 3: Moth beat Road Warden (friendly)");
    CHECK_EQ(l.find("Moth")->wins, 1);
    CHECK_EQ(l.find("Moth")->rating, 1000);
    CHECK(l.find("Road Warden")->out);
    lobby_line(l, "you: friendly; level 1 to 1, 50 XP; +50 XP: match 40 + win 10");
    CHECK(l.earned.known && l.earned.friendly && l.earned.xp == 50 && l.earned.total == 50);
    CHECK_EQ(l.earned.parts.size(), size_t(2));
    CHECK(l.stage == Lobby::Stage::finished);
    // A ranked lobby afterwards is an ordinary one.
    lobby_line(l, "waiting for players");
    CHECK(!l.friendly && l.waiting_for.empty());
}

TEST(reads_what_the_line_to_the_server_prints) {
    using Kind = PeopleNews::Kind;
    People p;
    PeopleReader r;
    CHECK(r.take(p, "ready\tMoth").kind == Kind::ready);
    CHECK(p.ready && p.me.name == "Moth");
    r.take(p, "person\tRook\tfriends\tonline\t0\t2\t12\tGold\t1310\tDriver\tRed\tabcd");
    r.take(p, "person\tViper\tasked\thidden\t-1\t0\t3\tUnplaced\t1000\tRookie\tWhite\t-");
    CHECK(!p.known);  // not until the list is whole
    CHECK(r.take(p, "people-end").kind == Kind::list);
    CHECK_EQ(p.all.size(), size_t(2));
    CHECK(p.all[0].tie == Person::Tie::friends && p.all[0].picture == "abcd" && p.all[0].where() == "Online");
    CHECK(p.all[1].picture.empty() && p.all[1].where().empty());
    CHECK_EQ(p.waiting(), 2);
    // An invitation comes and goes; the same one twice is still one.
    CHECK(r.take(p, "event\tinvite\tRook").kind == Kind::invite);
    r.take(p, "event\tinvite\tRook");
    CHECK_EQ(p.invites.size(), size_t(1));
    CHECK_EQ(p.waiting(), 3);
    CHECK(r.take(p, "event\tinvite-over\tRook").kind == Kind::invite_over);
    CHECK(p.invites.empty());
    const PeopleNews m = r.take(p, "event\tmessage\tRook\thello there");
    CHECK(m.kind == Kind::message && m.name == "Rook" && m.text == "hello there");
    // A conversation, newest last, marks theirs as read.
    p.talk.with = "Rook";
    r.take(p, "line\t1\t100\tthem\thi");
    r.take(p, "line\t2\t160\tme\thi yourself");
    r.take(p, "talk-end\tRook");
    CHECK(p.talk.known && p.talk.lines.size() == 2 && p.talk.lines[1].mine && p.talk.lines[1].text == "hi yourself");
    CHECK_EQ(p.all[0].unread, 0);
    // One for a conversation closed since is dropped.
    p.talk = {};
    r.take(p, "line\t1\t100\tthem\thi");
    r.take(p, "talk-end\tRook");
    CHECK(!p.talk.known);
    // Somebody's page.
    r.take(p, "seen\tRook\tfriends\taway\t125\t0\t13\tGold\t1320\tDriver\tRed\tef01");
    r.take(p, "row\tRook  level 13  (15000 XP)  Red Wheel, Driver");
    r.take(p, "seen-end\tRook");
    CHECK(p.pages["Rook"].known && p.pages["Rook"].profile.level == 13);
    CHECK(p.all[0].level == 13 && p.all[0].where() == "Last online 2 hours ago");
    const PeopleNews pic = r.take(p, "picture\tRook\tef01\t/tmp/a b/ef01.frames");
    CHECK(pic.kind == Kind::picture && pic.text == "ef01" && pic.file == "/tmp/a b/ef01.frames");
    CHECK(r.take(p, "picture\tRook\t-\t").text.empty());
    p.searching = true;
    const PeopleNews no = r.take(p, "failed\tfind\tthat's too short");
    CHECK(no.kind == Kind::failed && no.name == "find" && no.text == "that's too short" && !p.searching);
    // Signing out forgets everyone; so does nothing else.
    r.take(p, "offline");
    CHECK(p.offline && p.all.size() == 2);
    r.take(p, "ready\t");
    CHECK(!p.ready && p.all.empty());
}

TEST(broken_lines_change_nothing) {
    People p;
    PeopleReader r;
    for (const char* l : {"", "\t\t", "person", "person\tRook", "line\t1", "seen-end\tRook", "event", "sending\t900", "picture"}) r.take(p, l);
    r.take(p, "people-end");
    CHECK(p.all.empty() && p.pages.empty());
    CHECK(people_request({"say", "Rook", "a\tb\nno Moth"}) == "say\tRook\ta b no Moth");
}

TEST(ranks_have_three_divisions) {
    CHECK(rank_of(1100).name == "Gold III" && rank_of(1100).share == 0.f);
    CHECK(rank_of(1167).name == "Gold II" && rank_of(1234).name == "Gold I" && rank_of(1299).name == "Gold I");
    CHECK(rank_of(1299).next == "Platinum III" && rank_of(1299).next_at == 1300);
    CHECK(rank_of(1699).next == "Champion" && rank_of(1700).name == "Champion" && rank_of(1700).next.empty());
    CHECK(rank_of(100).name == "Bronze III" && rank_of(899).name == "Bronze I" && rank_of(900).name == "Silver III");
    int before = -1;
    for (int r = 100; r <= 2000; ++r) {
        const Rank k = rank_of(r);
        CHECK(k.step >= before && k.share >= 0.f && k.share <= 1.f && (k.next.empty() || k.next_at > r));
        before = k.step;
    }
}

TEST(a_profile_holds_honours_and_today) {
    OnlineProfile p;
    CHECK(read_profile({"  Moth  level 2  (700 XP)  Red Wheel, Rookie", "  honours: 3 lobbies won, best tier Gold", "  today: 2 ranked matches, first win done"}, p));
    CHECK(p.lobbies_won == 3 && p.best_tier == 3 && p.today == 2 && p.first_win);
    CHECK(read_profile({"  Moth  level 2  (700 XP)  Red Wheel, Rookie"}, p));
    CHECK(p.today == -1 && p.best_tier == 0);
}

TEST(the_queue_says_who_it_looks_for) {
    Lobby l;
    lobby_line(l, "waiting for players");
    lobby_line(l, "looking for ratings 850 to 1150; 2 in range");
    CHECK(l.stage == Lobby::Stage::waiting && l.looking == "850 to 1150" && l.in_range == 2);
    lobby_line(l, "looking for any rating; 5 in range");
    CHECK(l.looking == "any" && l.in_range == 5);
}

int main() { return run_all_tests(); }
