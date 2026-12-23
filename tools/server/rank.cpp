#include "rank.h"

#include <algorithm>
#include <cmath>

EloChange elo(int winner_rating, int loser_rating, int winner_k, int loser_k) {
    const double upset = 1.0 - 1.0 / (1.0 + std::pow(10.0, (loser_rating - winner_rating) / 400.0));
    const auto move = [&](int k) { return std::max(1, int(std::lround(k * upset))); };
    return {winner_rating + move(winner_k), std::max(std::min(loser_rating, 100), loser_rating - move(loser_k))};
}

int elo_k(int rating, int matches_this_season) { return matches_this_season < 10 ? 48 : rating >= 1700 ? 24 : 32; }

int repeat_k(int k, int wins) { return wins < 3 ? k : wins < 5 ? k / 2 : k / 4; }

std::vector<XpPart> xp_for_match(const XpFor& m) {
    std::vector<XpPart> parts;
    if (m.left) return parts;
    parts.push_back({"match", 100});
    if (m.won) parts.push_back({"win", 50});
    if (m.place == 1) parts.push_back({"final won", 200});
    else if (m.place == 2) parts.push_back({"final reached", 100});
    if (m.placed) parts.push_back({"placed", 300});
    else if (m.promoted) parts.push_back({"promotion", 200});
    if (m.matches_today == 3) parts.push_back({"third match today", 100});
    if (!m.won) return parts;
    if (m.first_win_today) parts.push_back({"first win today", 150});
    if (m.streak >= 2) parts.push_back({"win streak", 25 * (std::min(m.streak, 5) - 1)});
    if (m.rating_gap >= 100) parts.push_back({"upset", 50});
    if (m.lost_before >= 3) parts.push_back({"comeback", 75});
    return parts;
}

long long xp_for_level(int level) {
    long long total = 0;
    for (int n = 1; n < level; ++n) total += 500 + 100LL * n;
    return total;
}

int friendly_xp(bool won, int played_today) { return played_today >= kFriendliesPaid ? 0 : won ? 50 : 40; }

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

int skill_reach(uint64_t waited_ms, int queue_wait_s) {
    if (queue_wait_s <= 0) return kAnyone;
    const double waits = double(waited_ms) / (1000.0 * queue_wait_s);
    if (waits <= 1) return int(150 + 200 * waits);
    if (waits < 2) return int(350 + 650 * (waits - 1));
    return kAnyone;
}

int skill_for(int rating, int matches_this_season, int streak) {
    return matches_this_season < 10 ? rating + 40 * std::clamp(streak, 0, 5) : rating;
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
