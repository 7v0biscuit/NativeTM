// Everything the server keeps between runs: accounts, ratings, XP, badges,
// match history and sign-in tokens. Held in memory and saved whole to one
// file (written to FILE.tmp, then renamed over FILE).
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "rank.h"

struct GameStats {
    int rating = 1000;
    int season_matches = 0;
    int wins = 0, losses = 0;  // this season
    int best_tier = 0;         // highest Tier reached this season
};

struct Badge {
    int season;
    std::string game;
    int tier;
};

struct MatchRecord {
    int64_t when;
    std::string game;
    uint64_t opponent;
    bool won;
    int rating_after;
};

struct Account {
    uint64_t id = 0;
    std::string provider, provider_user, name;
    // NativeTM's own accounts (provider "name"), in hex: the salt their key was
    // made with, and hashes of the key and of the recovery code.
    std::string salt, key_hash, recovery_hash;
    int icon = 0, colour = 0, title = 0;
    long long xp = 0;
    int name_season = -1;  // the season the name was last changed in
    int64_t last_win_day = -1;  // days since 1970, UTC: the day's first win earns more
    int streak = 0, best_streak = 0;  // ranked wins in a row, now and ever
    int64_t friendly_day = -1;  // the day friendlies counts, and how many were played on it
    int friendlies = 0;
    int lobbies_won = 0;
    int peak = 0;  // the highest rating held once placed; 0 before that
    std::map<std::string, GameStats> games;
    std::vector<Badge> badges;
    std::deque<MatchRecord> history;  // newest last, at most 20
};

// The highest Tier ever reached, this season or before (0 = none): what rank
// unlocks go by.
int best_tier_ever(const Account& a);

// One placed player's final line on a past season's ranked board.
struct PastRow {
    int season;
    std::string game;
    uint64_t account;
    std::string name;  // as it was then
    int rating, matches, wins, losses, tier;
};

// 3 to 16 of letters, digits, space, '-' and '_', not starting or ending
// with a space.
bool valid_name(const std::string& name);

class Store {
public:
    int season = 0;  // the season the ratings belong to
    std::vector<PastRow> past;  // final ranked boards of past seasons

    // Ends the current season: each placed player (10+ ranked matches) gets a
    // badge for the best tier reached and a line on the season's final board,
    // then every rating moves halfway back to 1000 and the season's counts
    // start again. Repeats until `season` is `to`.
    void end_seasons(int to);

    // A missing file is an empty store; anything unreadable is an error.
    bool load(const std::string& path, std::string& err);
    bool save(std::string& err);

    Account* create(const std::string& provider, const std::string& user, const std::string& name);
    // An account of NativeTM's own, with no Discord or GitHub behind it.
    Account* create_named(const std::string& name);
    Account* by_id(uint64_t id);
    Account* by_provider(const std::string& provider, const std::string& user);
    Account* by_name(const std::string& name);  // ignoring case
    // Whether `name` is free for `who` (0 = for a new account).
    bool name_free(const std::string& name, uint64_t who) const;
    bool rename(Account* a, const std::string& name);
    void remove(uint64_t id);
    std::vector<Account*> all();

    // A new random sign-in token for the account; only its hash is kept.
    std::string issue_token(uint64_t id);
    Account* account_for_token(const std::string& token);
    void drop_tokens(uint64_t id);
    void drop_token(const std::string& token);

private:
    std::string path_;
    uint64_t next_id_ = 1;
    std::map<uint64_t, std::unique_ptr<Account>> accounts_;
    std::map<std::string, uint64_t> tokens_;  // hash -> account
};
