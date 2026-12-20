// Ratings, XP, levels, tiers and seasons for ranked play.
#pragma once

#include <cstdint>

struct EloChange {
    int winner, loser;  // the two new ratings
};
// Elo with K = 32; what the winner gains the loser loses.
EloChange elo(int winner_rating, int loser_rating);

// XP for one finished match: 100, +50 for a win, and on the bracket's final
// +200 for the winner (place 1) or +100 for the loser (place 2).
int xp_for_match(bool won, int bracket_place);
// Level 1 at 0 XP; level n to n+1 takes 500 + 100 * n XP.
int level_for_xp(long long xp);
long long xp_for_level(int level);  // total XP to reach `level`

enum class Tier { None, Bronze, Silver, Gold, Platinum, Diamond, Champion };
// None until 10 ranked matches this season.
Tier tier_for(int rating, int matches_this_season);
const char* tier_name(Tier t);

// The rating a player starts a new season with: 1000 + (old - 1000) / 2.
int season_reset(int rating);
// Seasons start 1 January, 1 April, 1 July and 1 October (UTC); season 1
// starts 2027-01-01, and everything before it is season 0, the preseason.
int season_of(int64_t unix_seconds);
int64_t season_start(int season);  // season >= 1
