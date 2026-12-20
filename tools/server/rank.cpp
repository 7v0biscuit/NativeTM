#include "rank.h"

#include <cmath>

EloChange elo(int winner_rating, int loser_rating) {
    const double expected = 1.0 / (1.0 + std::pow(10.0, (loser_rating - winner_rating) / 400.0));
    const int gain = int(std::lround(32.0 * (1.0 - expected)));
    return {winner_rating + gain, loser_rating - gain};
}

int xp_for_match(bool won, int bracket_place) {
    int xp = won ? 150 : 100;
    if (bracket_place == 1) xp += 200;
    else if (bracket_place == 2) xp += 100;
    return xp;
}

long long xp_for_level(int level) {
    long long total = 0;
    for (int n = 1; n < level; ++n) total += 500 + 100LL * n;
    return total;
}

int level_for_xp(long long xp) {
    int level = 1;
    long long need = 600;  // to reach level 2
    while (xp >= need) {
        xp -= need;
        ++level;
        need = 500 + 100LL * level;
    }
    return level;
}

Tier tier_for(int rating, int matches_this_season) {
    if (matches_this_season < 10) return Tier::None;
    if (rating >= 1700) return Tier::Champion;
    if (rating >= 1500) return Tier::Diamond;
    if (rating >= 1300) return Tier::Platinum;
    if (rating >= 1100) return Tier::Gold;
    if (rating >= 900) return Tier::Silver;
    return Tier::Bronze;
}

const char* tier_name(Tier t) {
    switch (t) {
        case Tier::Bronze: return "Bronze";
        case Tier::Silver: return "Silver";
        case Tier::Gold: return "Gold";
        case Tier::Platinum: return "Platinum";
        case Tier::Diamond: return "Diamond";
        case Tier::Champion: return "Champion";
        default: return "Unplaced";
    }
}

int season_reset(int rating) { return 1000 + (rating - 1000) / 2; }

// Days since 1970-01-01 for a date (Howard Hinnant's days_from_civil).
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + int64_t(doe) - 719468;
}

int64_t season_start(int season) {
    const int q = season - 1;
    const int64_t year = 2027 + q / 4;
    const unsigned month = unsigned(1 + 3 * (q % 4));
    return days_from_civil(year, month, 1) * 86400;
}

int season_of(int64_t unix_seconds) {
    if (unix_seconds < season_start(1)) return 0;
    int s = 1 + int((unix_seconds - season_start(1)) / (91LL * 86400));  // a guess near the answer
    while (s > 1 && season_start(s) > unix_seconds) --s;
    while (season_start(s + 1) <= unix_seconds) ++s;
    return s;
}
