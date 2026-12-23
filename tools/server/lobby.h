// Ranked play on the server: one queue, a random game and level for every
// match (players choose neither), lobbies of up to 8 players,
// single-elimination brackets seeded by rating, match results, forfeits,
// ratings, XP and standings.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "store.h"

extern "C" {
#include "wire.h"
}

// What the lobby needs from the rest of the server.
struct RankedHost {
    // Sends an event to the player's current session (dropped if none).
    std::function<void(uint64_t account, const OnMsg& ev)> push;
    // When the player was last heard from, in ms (0 = not connected).
    std::function<uint64_t(uint64_t account)> last_heard;
    std::function<void(const std::string& line)> log;
    std::function<void()> save;
    // The real time, in Unix seconds: what day it is, and when a match was.
    // (now_ms everywhere else only says how long things take.)
    std::function<int64_t()> clock = {};
};

// The name ranked ratings and boards are kept under.
constexpr const char* kRankedBoard = "ranked";

// A game a player has the disc of, ready for ranked play.
struct PoolGame {
    std::string id, disc;  // disc: identifies the release both players need
    uint32_t levels = 0;
};
// "id disc levels;..." as clients send it. False when it makes no sense.
bool parse_pool(const std::string& text, std::vector<PoolGame>& out);

class Ranked {
public:
    // random(n): a number from 0 to n - 1; the default is the system's.
    Ranked(Store& store, RankedHost host, int queue_wait_s, std::function<uint32_t(uint32_t)> random = {});

    // "" when queued, else why not.
    std::string join(uint64_t account, std::vector<PoolGame> pool, const std::string& build, uint64_t now_ms);
    void leave(uint64_t account);
    // A match between two players who chose each other: one round, no rating.
    // "" when it has started, else why it can't.
    std::string friendly(uint64_t a, std::vector<PoolGame> pool_a, uint64_t b, std::vector<PoolGame> pool_b, uint64_t now_ms);
    // Waiting in the queue, or in a lobby or match.
    bool busy(uint64_t account) const;
    // A player's copy of the game says who won (1 or 2), or 0 for no result.
    std::string report(uint64_t account, uint32_t match, uint32_t attempt, uint32_t winner, uint64_t now_ms);
    // The other player of a running match, if `account` plays in it (else 0).
    uint64_t opponent(uint32_t match, uint64_t account) const;
    void tick(uint64_t now_ms);

    static constexpr uint64_t kGoneMs = 10000;      // silent this long: left
    static constexpr uint64_t kQuietMs = 3000;      // silent this long when the other reports no result: left
    static constexpr uint64_t kReportWaitMs = 30000;  // one report in, the other never comes: disagree

private:
    struct Waiting {
        uint64_t account;
        std::string build;
        std::vector<PoolGame> pool;
        uint64_t since, order;
        std::string told = {};  // the last search news sent, and when
        uint64_t told_at = 0;
    };
    struct Match {
        uint32_t id, lobby, attempt = 1;
        uint64_t p1, p2;  // p1 is the higher seed: controller 1
        int r1 = -1, r2 = -1;  // reports this attempt, -1 = none yet
        uint64_t first_report = 0;
        bool final_ = false;
        std::string game;  // drawn for this match; a replay keeps it
        uint32_t level = 0;
    };
    struct Lobby {
        uint32_t id;
        bool friendly = false;
        std::vector<uint64_t> players;  // by seed
        std::map<uint64_t, std::vector<PoolGame>> pools;
        std::vector<uint64_t> alive;    // this round's bracket slots (0 = a bye)
        int round = 0;
        std::vector<uint32_t> matches;  // running
        std::vector<uint64_t> next;     // winners so far, by slot pair
        std::map<uint64_t, int> place;
    };

    // Who of these (in the order they queued) make a lobby now: ratings close
    // enough for the one who has waited longest. Empty when nobody does yet.
    std::vector<Waiting> pick(const std::vector<Waiting>& list, uint64_t now_ms) const;
    void tell_search(uint64_t now_ms);  // what the queue is looking for, to those in it
    int skill(uint64_t account) const;
    void start_lobby(std::vector<Waiting> who, uint64_t now_ms, bool friendly = false);
    void start_round(Lobby& l, uint64_t now_ms);
    void draw(Match& m, const Lobby& l);  // the game and level
    void start_match(Match& m);
    void finish(Match& m, uint64_t winner, const char* how, uint64_t now_ms);  // how: "", "forfeit" or "void"
    void end_lobby(Lobby& l);
    bool gone(uint64_t account, uint64_t now_ms, uint64_t quiet_ms) const;
    std::string name(uint64_t account);
    int64_t clock(uint64_t now_ms) const { return host_.clock ? host_.clock() : int64_t(now_ms / 1000); }

    Store& store_;
    RankedHost host_;
    std::function<uint32_t(uint32_t)> random_;
    int queue_wait_s_;
    std::vector<Waiting> queue_;
    std::map<uint32_t, Match> matches_;
    std::map<uint32_t, Lobby> lobbies_;
    std::map<uint64_t, uint32_t> in_lobby_;  // account -> lobby
    uint64_t order_ = 0;
    uint32_t next_id_ = 1;
};
