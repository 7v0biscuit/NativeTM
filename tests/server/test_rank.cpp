// Ratings, XP, levels, tiers and seasons.
#include "../testing.h"
#include "rank.h"

#include <vector>

TEST(equal_ratings_move_16) {
    EloChange c = elo(1000, 1000);
    CHECK_EQ(c.winner, 1016);
    CHECK_EQ(c.loser, 984);
}

TEST(upset_moves_more) {
    EloChange upset = elo(900, 1300), expected = elo(1300, 900);
    CHECK(upset.winner - 900 > 25);
    CHECK(expected.winner - 1300 < 5);
    CHECK_EQ(upset.winner - 900, 1300 - upset.loser);  // what one gains the other loses
}

TEST(ratings_move_faster_while_a_player_is_new) {
    CHECK_EQ(elo_k(1000, 0), 48);
    CHECK_EQ(elo_k(1000, 9), 48);
    CHECK_EQ(elo_k(1000, 10), 32);
    CHECK_EQ(elo_k(1699, 200), 32);
    CHECK_EQ(elo_k(1700, 200), 24);  // the top moves slowly
    CHECK_EQ(elo_k(1700, 3), 48);
    // Each side moves by its own K.
    const EloChange c = elo(1000, 1000, 48, 32);
    CHECK_EQ(c.winner, 1024);
    CHECK_EQ(c.loser, 984);
}

TEST(a_win_always_counts_and_ratings_have_a_floor) {
    const EloChange sure = elo(2400, 1000, 24, 48);
    CHECK_EQ(sure.winner, 2401);
    CHECK_EQ(sure.loser, 999);
    CHECK_EQ(elo(1000, 104, 32, 48).loser, 103);
    CHECK_EQ(elo(100, 110, 48, 48).loser, 100);
}

TEST(beating_the_same_player_over_and_over_moves_less) {
    CHECK_EQ(repeat_k(48, 0), 48);
    CHECK_EQ(repeat_k(48, 2), 48);
    CHECK_EQ(repeat_k(48, 3), 24);
    CHECK_EQ(repeat_k(48, 5), 12);
    CHECK_EQ(repeat_k(24, 40), 6);
}

static int total(const std::vector<XpPart>& parts) {
    int n = 0;
    for (const XpPart& p : parts) n += p.xp;
    return n;
}

TEST(xp_matches_the_table) {
    XpFor m;
    CHECK_EQ(total(xp_for_match(m)), 100);
    m.place = 2;  // lost the final
    CHECK_EQ(total(xp_for_match(m)), 200);
    m = XpFor{};
    m.won = true;
    CHECK_EQ(total(xp_for_match(m)), 150);
    m.place = 1;  // won the final
    CHECK_EQ(total(xp_for_match(m)), 350);
    m.first_win_today = true;
    CHECK_EQ(total(xp_for_match(m)), 500);
    m.streak = 2;
    CHECK_EQ(total(xp_for_match(m)), 525);
    m.streak = 9;  // the streak bonus stops growing at 5
    CHECK_EQ(total(xp_for_match(m)), 600);
    m.rating_gap = 100;  // beat someone rated 100 higher
    CHECK_EQ(total(xp_for_match(m)), 650);
    const std::vector<XpPart> parts = xp_for_match(m);
    CHECK_EQ(parts.size(), size_t(6));
    CHECK(parts.front().what == "match" && parts.back().what == "upset");
}

TEST(milestones_pay_on_top) {
    const auto total = [](const XpFor& m) {
        int sum = 0;
        for (const XpPart& p : xp_for_match(m)) sum += p.xp;
        return sum;
    };
    XpFor m;
    m.placed = m.promoted = true;
    CHECK_EQ(total(m), 400);  // placed says it all: no promotion on top
    m.placed = false;
    CHECK_EQ(total(m), 300);
    m.promoted = false;
    m.matches_today = 3;
    CHECK_EQ(total(m), 200);
    m.matches_today = 4;
    CHECK_EQ(total(m), 100);
    m.lost_before = 3;
    CHECK_EQ(total(m), 100);  // still losing
    m.won = true;
    CHECK_EQ(total(m), 225);
    m.lost_before = 2;
    CHECK_EQ(total(m), 150);
    m.left = m.placed = true;
    CHECK_EQ(total(m), 0);
}

TEST(the_search_widens_with_the_wait) {
    CHECK_EQ(skill_reach(0, 60), 150);
    CHECK_EQ(skill_reach(60000, 60), 350);
    CHECK_EQ(skill_reach(90000, 60), 675);
    CHECK_EQ(skill_reach(120000, 60), kAnyone);
    CHECK_EQ(skill_reach(0, 0), kAnyone);
    int before = 0;
    for (int s = 0; s <= 130; ++s) {
        CHECK(skill_reach(uint64_t(s) * 1000, 60) >= before);
        before = skill_reach(uint64_t(s) * 1000, 60);
    }
    // A new player on a run is looked for among better players than their rating says.
    CHECK_EQ(skill_for(1100, 4, 3), 1220);
    CHECK_EQ(skill_for(1100, 4, 9), 1300);
    CHECK_EQ(skill_for(1100, 10, 9), 1100);
}

TEST(leaving_a_match_earns_nothing) {
    XpFor m;
    m.left = true;
    m.place = 2;
    CHECK(xp_for_match(m).empty());
}

TEST(levels_follow_500_plus_100n) {
    CHECK_EQ(level_for_xp(0), 1);
    CHECK_EQ(xp_for_level(2), 600LL);
    CHECK_EQ(xp_for_level(3), 1300LL);
    CHECK_EQ(level_for_xp(599), 1);
    CHECK_EQ(level_for_xp(600), 2);
    CHECK_EQ(level_for_xp(1299), 2);
    CHECK_EQ(level_for_xp(1300), 3);
    CHECK_EQ(level_for_xp(xp_for_level(100)), 100);
}

TEST(tiers_and_placement) {
    CHECK(tier_for(1500, 9) == Tier::None);
    CHECK(tier_for(899, 10) == Tier::Bronze);
    CHECK(tier_for(900, 10) == Tier::Silver);
    CHECK(tier_for(1100, 10) == Tier::Gold);
    CHECK(tier_for(1300, 10) == Tier::Platinum);
    CHECK(tier_for(1500, 10) == Tier::Diamond);
    CHECK(tier_for(1699, 10) == Tier::Diamond);
    CHECK(tier_for(1700, 10) == Tier::Champion);
}

TEST(reset_halves_the_distance_to_1000) {
    CHECK_EQ(season_reset(1400), 1200);
    CHECK_EQ(season_reset(800), 900);
    CHECK_EQ(season_reset(1000), 1000);
}

TEST(seasons_start_each_quarter) {
    const int64_t jan1_2027 = 1798761600;  // 2027-01-01 00:00:00 UTC
    CHECK_EQ(season_of(jan1_2027 - 1), 0);
    CHECK_EQ(season_of(jan1_2027), 1);
    CHECK_EQ(season_start(1), jan1_2027);
    CHECK_EQ(season_of(season_start(2) - 1), 1);  // 2027-03-31 23:59:59
    CHECK_EQ(season_of(season_start(2)), 2);      // 2027-04-01
    CHECK_EQ(season_start(2), int64_t(1806537600));
    CHECK_EQ(season_of(season_start(5)), 5);      // 2028-01-01
    CHECK_EQ(season_start(5), int64_t(1830297600));
}

int main() { return run_all_tests(); }
