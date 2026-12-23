// Ranked play: who gets into a lobby together, and what each match draws.
#include <set>

#include "../testing.h"
#include "lobby.h"

extern "C" {
#include "protocol.h"
}

namespace {

struct Drawn {
    uint64_t account;
    uint32_t match, attempt, level;
    std::string game;
};

struct Table {
    Store store;
    std::vector<Drawn> drawn;
    std::vector<uint32_t> dice;  // what the draws come out as, in order
    size_t rolled = 0;
    uint64_t now = 1000;
    Ranked ranked{store,
                  RankedHost{[this](uint64_t a, const OnMsg& ev) {
                                 if (ev.type != ON_EV_MATCH) return;
                                 Drawn d{a, 0, 0, 99, ""};
                                 char game[32] = "";
                                 on_get_u32(&ev, ON_F_MATCH, &d.match);
                                 on_get_u32(&ev, ON_F_ATTEMPT, &d.attempt);
                                 on_get_u32(&ev, ON_F_LEVEL_DRAWN, &d.level);
                                 on_get_str(&ev, ON_F_GAME, game, sizeof game);
                                 d.game = game;
                                 drawn.push_back(d);
                             },
                             [this](uint64_t) { return now; }, [](const std::string&) {}, [] {}},
                  10, [this](uint32_t n) { return rolled < dice.size() ? dice[rolled++] % n : 0; }};

    std::string join(uint64_t account, const std::string& pool, const std::string& build = "v1") {
        std::vector<PoolGame> games;
        CHECK(parse_pool(pool, games));
        return ranked.join(account, games, build, now);
    }
    std::set<uint64_t> playing() const {
        std::set<uint64_t> s;
        for (const Drawn& d : drawn) s.insert(d.account);
        return s;
    }
};

}  // namespace

TEST(both_players_get_the_same_random_game_and_level) {
    Table t;
    t.dice = {1, 7, 0, 3};
    for (uint64_t a = 1; a <= 4; ++a) CHECK(t.join(a, "red r1 4;blue b1 8").empty());
    t.ranked.tick(t.now);
    CHECK(t.drawn.empty());  // four players wait a little for more
    t.now += 10000;
    t.ranked.tick(t.now);
    CHECK_EQ(t.drawn.size(), size_t(4));
    CHECK(t.drawn[0].game == "blue" && t.drawn[0].level == 7);
    CHECK(t.drawn[1].game == "blue" && t.drawn[1].level == 7 && t.drawn[1].match == t.drawn[0].match);
    CHECK(t.drawn[2].game == "red" && t.drawn[2].level == 3);
    CHECK(t.drawn[3].game == "red" && t.drawn[3].level == 3);
}

TEST(a_replay_keeps_its_game_and_level_and_the_next_round_draws_again) {
    Table t;
    t.dice = {1, 5, 0, 2, 0, 1};
    for (uint64_t a = 1; a <= 4; ++a) t.join(a, "red r1 4;blue b1 8");
    t.now += 10000;
    t.ranked.tick(t.now);
    const Drawn first = t.drawn[0], other = t.drawn[2];
    t.ranked.report(t.drawn[0].account, first.match, 1, 1, t.now);
    t.ranked.report(t.drawn[1].account, first.match, 1, 2, t.now);
    CHECK_EQ(t.drawn.size(), size_t(6));
    CHECK(t.drawn[4].attempt == 2 && t.drawn[4].game == first.game && t.drawn[4].level == first.level);
    for (int i : {0, 1}) t.ranked.report(t.drawn[size_t(i)].account, first.match, 2, 1, t.now);
    for (int i : {2, 3}) t.ranked.report(t.drawn[size_t(i)].account, other.match, 1, 1, t.now);
    CHECK_EQ(t.drawn.size(), size_t(8));  // the final
    CHECK(t.drawn[6].game == "red" && t.drawn[6].level == 1);
}

TEST(only_games_both_players_have_are_drawn) {
    for (uint32_t roll = 0; roll < 6; ++roll) {
        Table t;
        t.dice.assign(20, roll);
        t.join(1, "red r1 4;blue b1 8;green g1 2");
        t.join(2, "blue b1 8;green g1 2");
        t.join(3, "blue b1 3");
        t.join(4, "red r1 4;blue b1 8");
        t.now += 10000;
        t.ranked.tick(t.now);
        CHECK_EQ(t.drawn.size(), size_t(4));
        for (const Drawn& d : t.drawn) {
            CHECK(d.account == 1 || d.account == 4 ? d.game == "red" || d.game == "blue" : d.game == "blue");
            if (d.account == 3) CHECK(d.level < 3);
        }
    }
}

TEST(players_without_a_game_in_common_wait) {
    Table t;
    t.join(1, "red r1 4");
    t.join(2, "red r2 4");  // another release of the disc
    t.join(3, "red r1 4");
    t.join(4, "red r1 4", "v2");  // another NativeTM
    t.join(5, "red r1 4;blue b1 8");
    t.now += 60000;
    t.ranked.tick(t.now);
    CHECK(t.drawn.empty());
    t.join(6, "blue b1 8;red r1 4");
    t.ranked.tick(t.now);
    CHECK(t.playing() == (std::set<uint64_t>{1, 3, 5, 6}));
}

TEST(bad_game_lists_are_refused) {
    std::vector<PoolGame> g;
    for (const char* bad : {"", "red", "red r1", "red r1 0", "red r1 33", "red r1 4 x", "red r1 4;red r2 4", "red r1 4;;blue b1 2"})
        CHECK(!parse_pool(bad, g));
    CHECK(parse_pool("red r1 4;blue b1 8", g) && g.size() == 2 && g[1].levels == 8);
    Table t;
    CHECK(!t.ranked.join(1, {}, "v1", 0).empty());
}

int main() { return run_all_tests(); }
