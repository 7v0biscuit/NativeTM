// Ratings, XP, levels, tiers and seasons.
#include "../testing.h"
#include "rank.h"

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

TEST(xp_matches_the_table) {
    CHECK_EQ(xp_for_match(false, 0), 100);
    CHECK_EQ(xp_for_match(true, 0), 150);
    CHECK_EQ(xp_for_match(true, 1), 350);   // won the final
    CHECK_EQ(xp_for_match(false, 2), 200);  // lost the final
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
