// The launcher's reading of what the online commands print. The lines are the
// ones tools/server and src/online/cli.c write.
#include <cmath>
#include <string>
#include <vector>

#include "../testing.h"
#include "online_data.h"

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
    CHECK(asks_for_name("[nativetm] choose a name for your profile: 3 to 16 letters, digits, spaces, - and _"));
    CHECK(!asks_for_name("[nativetm] signed in as Rook"));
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

int main() { return run_all_tests(); }
