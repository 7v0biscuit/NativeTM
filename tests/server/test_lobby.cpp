// Ranked play: who gets into a lobby together, and what each match draws.
#include <map>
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
    std::map<uint64_t, std::vector<std::string>> told;  // what each match earned a player
    std::map<uint64_t, std::string> searching;  // what each one waiting was last told
    std::vector<uint32_t> dice;  // what the draws come out as, in order
    size_t rolled = 0;
    uint64_t now = 1000;
    Ranked ranked{store,
                  RankedHost{[this](uint64_t a, const OnMsg& ev) {
                                 if (ev.type == ON_EV_MATCH_END) {
                                     // The second row is for this player alone.
                                     int n = 0;
                                     for (size_t i = 0; i + 3 <= ev.len;) {
                                         const size_t len = size_t(ev.buf[i + 1]) | size_t(ev.buf[i + 2]) << 8;
                                         if (ev.buf[i] == ON_F_ROW && n++ == 1) told[a].emplace_back(reinterpret_cast<const char*>(ev.buf) + i + 3, len);
                                         i += 3 + len;
                                     }
                                 }
                                 if (ev.type == ON_EV_SEARCH) {
                                     char row[128] = "";
                                     on_get_str(&ev, ON_F_ROW, row, sizeof row);
                                     searching[a] = row;
                                 }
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

TEST(each_player_hears_what_a_match_earned) {
    Table t;
    std::vector<uint64_t> who;
    for (int i = 0; i < 4; ++i) who.push_back(t.store.create("discord", std::to_string(i), "Player " + std::to_string(i))->id);
    for (uint64_t a : who) t.join(a, "red r1 4");
    t.now += 10000;
    t.ranked.tick(t.now);
    CHECK_EQ(t.drawn.size(), size_t(4));
    const uint64_t w = t.drawn[0].account, l = t.drawn[1].account;
    for (int i : {0, 1}) t.ranked.report(t.drawn[size_t(i)].account, t.drawn[0].match, 1, 1, t.now);
    CHECK_EQ(t.told[w].size(), size_t(1));
    CHECK(t.told[w][0] == "you: rating 1000 to 1024, Unplaced after 1; level 1 to 1, 300 XP; +300 XP: match 100 + win 50 + first win today 150");
    CHECK(t.told[l][0] == "you: rating 1000 to 976, Unplaced after 1; level 1 to 1, 100 XP; +100 XP: match 100");
    CHECK(t.told[who[2]].empty() || (who[2] != w && who[2] != l));
    CHECK_EQ(t.store.by_id(w)->streak, 1);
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

// Placed players with these ratings, all in the queue from now.
static std::vector<uint64_t> queue_rated(Table& t, const std::vector<int>& ratings) {
    static int n = 0;
    std::vector<uint64_t> ids;
    for (int r : ratings) {
        ++n;
        Account* a = t.store.create("discord", "q" + std::to_string(n), "Racer " + std::to_string(n));
        a->games[kRankedBoard].rating = r;
        a->games[kRankedBoard].season_matches = 20;
        ids.push_back(a->id);
        CHECK(t.join(a->id, "red r1 4").empty());
    }
    return ids;
}

TEST(eight_close_in_skill_start_at_once_and_strangers_wait) {
    Table t;
    queue_rated(t, {1000, 1010, 1040, 1060, 1080, 1100, 1120, 1140});
    t.ranked.tick(t.now);
    CHECK_EQ(t.drawn.size(), size_t(8));
    Table far;
    queue_rated(far, {900, 1000, 1100, 1200, 1300, 1400, 1500, 1600});
    far.ranked.tick(far.now);
    CHECK(far.drawn.empty());
}

TEST(the_lobby_is_the_closest_players_and_the_rest_keep_waiting) {
    Table t;
    const auto who = queue_rated(t, {1000, 1020, 1700, 1040, 1720, 1060, 1740, 1760});
    t.now += 10000;  // the wait is over: four are enough, within 350
    t.ranked.tick(t.now);
    // Two lobbies, each of its own kind.
    CHECK_EQ(t.drawn.size(), size_t(8));
    for (size_t i = 0; i + 1 < t.drawn.size(); i += 2) {
        const int a = t.store.by_id(t.drawn[i].account)->games[kRankedBoard].rating, b = t.store.by_id(t.drawn[i + 1].account)->games[kRankedBoard].rating;
        CHECK(std::abs(a - b) <= 60);
    }
    Table one;
    const auto some = queue_rated(one, {1000, 1020, 1040, 1060, 1900});
    one.now += 10000;
    one.ranked.tick(one.now);
    CHECK_EQ(one.drawn.size(), size_t(4));
    CHECK(!one.playing().count(some[4]) && one.ranked.busy(some[4]));
}

TEST(nobody_waits_forever_for_someone_like_them) {
    Table t;
    const auto who = queue_rated(t, {400, 1000, 1500, 2100});
    t.now += 10000;
    t.ranked.tick(t.now);
    CHECK(t.drawn.empty());
    CHECK(t.searching[who[1]] == "looking for ratings 650 to 1350; 0 in range");
    t.now += 10000;  // twice the wait
    t.ranked.tick(t.now);
    CHECK_EQ(t.drawn.size(), size_t(4));
}

TEST(the_queue_says_what_it_looks_for) {
    Table t;
    const auto who = queue_rated(t, {1000, 1100, 1400});
    t.ranked.tick(t.now);
    CHECK(t.searching[who[0]] == "looking for ratings 850 to 1150; 1 in range");
    CHECK(t.searching[who[2]] == "looking for ratings 1250 to 1550; 0 in range");
    t.searching.clear();
    t.now += 1000;  // not every tick
    t.ranked.tick(t.now);
    CHECK(t.searching.empty());
    t.now += 25000;
    t.ranked.tick(t.now);
    CHECK(t.searching[who[0]] == "looking for any rating; 2 in range");
}

TEST(placement_and_promotion_pay_once_and_lobbies_won_are_counted) {
    Table t;
    const auto who = queue_rated(t, {1000, 1000, 1000, 1000});
    for (uint64_t a : who) t.store.by_id(a)->games[kRankedBoard].season_matches = 9;
    t.now += 10000;
    t.ranked.tick(t.now);
    CHECK_EQ(t.drawn.size(), size_t(4));
    if (t.drawn.size() != 4) return;
    for (size_t i = 0; i < 4; ++i) t.ranked.report(t.drawn[i].account, t.drawn[i].match, 1, 1, t.now);
    for (uint64_t a : who) CHECK(t.told[a].size() == 1 && t.told[a][0].find("placed 300") != std::string::npos);
    CHECK_EQ(t.drawn.size(), size_t(6));
    if (t.drawn.size() != 6) return;
    const uint64_t champion = t.drawn[4].account;
    t.store.by_id(champion)->games[kRankedBoard].rating = 1095;  // about to reach Gold
    for (size_t i = 4; i < 6; ++i) t.ranked.report(t.drawn[i].account, t.drawn[i].match, 1, 1, t.now);
    CHECK(t.told[champion].back().find("promotion 200") != std::string::npos);
    CHECK(t.told[t.drawn[5].account].back().find("promotion") == std::string::npos);
    for (uint64_t a : who) CHECK_EQ(t.store.by_id(a)->lobbies_won, a == champion ? 1 : 0);
}

TEST(a_friendly_match_gives_a_little_xp_and_no_rating) {
    Table t;
    Account* a = t.store.create("discord", "a", "Rook");
    Account* b = t.store.create("discord", "b", "Moth");
    const auto pool = [] {
        std::vector<PoolGame> p;
        CHECK(parse_pool("red r1 3", p));
        return p;
    };
    const auto play = [&](uint64_t winner) {
        CHECK(t.ranked.friendly(a->id, pool(), b->id, pool(), t.now).empty());
        CHECK(t.ranked.busy(a->id) && !t.ranked.friendly(a->id, pool(), b->id, pool(), t.now).empty());
        CHECK(!t.drawn.empty());
        if (t.drawn.empty()) return;
        const Drawn d = t.drawn.back();
        const uint32_t won = winner == a->id ? 1 : 2;
        for (const uint64_t p : {a->id, b->id}) CHECK(t.ranked.report(p, d.match, d.attempt, won, t.now).empty());
        CHECK(!t.ranked.busy(a->id) && !t.ranked.busy(b->id));
    };
    play(a->id);
    const long long won = std::max(a->xp, b->xp), lost = std::min(a->xp, b->xp);
    CHECK_EQ(won, 50LL);
    CHECK_EQ(lost, 40LL);
    CHECK_EQ(t.told[a->id].size(), size_t(1));
    if (t.told[a->id].empty() || t.told[b->id].empty()) return;
    CHECK(t.told[a->id].back().rfind("you: friendly; level 1 to 1, ", 0) == 0);
    CHECK(a->games.empty() || a->games.begin()->second.season_matches == 0);
    // Five a day count; the sixth is for fun, and tomorrow they count again.
    for (int i = 0; i < 5; ++i) play(a->id);
    CHECK_EQ(a->xp + b->xp, 5 * 90LL);
    CHECK(t.told[b->id].back().find("just for fun") != std::string::npos);
    t.now += 86400 * 1000;
    play(b->id);
    CHECK_EQ(a->xp + b->xp, 6 * 90LL);
    // Nobody in common to play: nothing starts.
    std::vector<PoolGame> other;
    CHECK(parse_pool("blue b1 3", other));
    CHECK(!t.ranked.friendly(a->id, pool(), b->id, other, t.now).empty() && !t.ranked.busy(a->id));
}

int main() { return run_all_tests(); }
