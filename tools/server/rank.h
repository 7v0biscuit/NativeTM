// Ratings, XP, levels, tiers and seasons for ranked play.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct EloChange {
    int winner, loser;  // the two new ratings
};
// Elo, each player moving by their own K. A win is worth at least 1, and
// nobody falls below 100.
EloChange elo(int winner_rating, int loser_rating, int winner_k = 32, int loser_k = 32);
// 48 for the ten matches that place a player, so a new rating finds its level
// quickly; then 32, and 24 for a Champion.
int elo_k(int rating, int matches_this_season);
// K once a player has already beaten the same opponent `wins` times in the
// last day: half from the fourth win, a quarter from the sixth.
// Friends can't trade a rating upwards.
int repeat_k(int k, int wins);

// What one finished match was, for the XP it earns.
struct XpFor {
    bool placed = false;        // the tenth match of the season, which gives a tier
    bool promoted = false;      // a tier not reached before this season
    int matches_today = 0;      // ranked matches finished today, this one included
    int lost_before = 0;        // matches lost in a row right before this one
    bool won = false;
    bool left = false;  // walked out: earns nothing
    int place = 0;      // the bracket's final: 1 won it, 2 lost it
    bool first_win_today = false;
    int streak = 0;      // wins in a row, this one included
    int rating_gap = 0;  // how much higher the opponent was rated
};
struct XpPart {
    std::string what;
    int xp;
};
// match 100, win 50, final 200 (or 100 for losing it), first win today 150,
// streak 25 for each win in a row after the first (up to 100), upset 50 for
// beating someone rated 100 or more higher, comeback 75 for a win after three
// losses or more, third match today 100, placed 300, promotion 200.
std::vector<XpPart> xp_for_match(const XpFor& m);
// A friendly match moves no rating. The day's first five earn 40, and 10 more
// for winning; after that they are just for fun.
constexpr int kFriendliesPaid = 5;
int friendly_xp(bool won, int played_today);
// Level 1 at 0 XP; level n to n+1 takes 500 + 100 * n XP.
int level_for_xp(long long xp);
long long xp_for_level(int level);  // total XP to reach `level`

// Matchmaking by skill. How far apart the ratings in a lobby may be, for a
// player who has waited this long: 150 at first, 350 once the queue's wait is
// over (when a lobby no longer needs 8), then wider, and anyone after twice it.
constexpr int kAnyone = 1000000;
int skill_reach(uint64_t waited_ms, int queue_wait_s);
// What matchmaking goes by: the rating, and for a player not placed yet 40 more
// for each win in a row (up to five), as their rating hasn't caught up.
int skill_for(int rating, int matches_this_season, int streak);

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
