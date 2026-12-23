// The server's saved accounts.
#include <cstdio>
#include <fstream>
#include <string>

#include "../testing.h"
#include "store.h"

namespace {

std::string temp_path(const char* name) {
    const char* dir = std::getenv("TMPDIR");
    if (!dir || !*dir) dir = std::getenv("TEMP");
    std::string base = dir && *dir ? dir : ".";
    return base + "/nativetm-store-test-" + name;
}

}  // namespace

TEST(password_accounts_are_kept) {
    const std::string path = temp_path("password.dat");
    std::remove(path.c_str());
    std::string err;
    Store s;
    CHECK(s.load(path, err));
    Account* a = s.create_named("Rivet");
    CHECK(a != nullptr);
    Account* other = s.create_named("Moth");
    CHECK(other != nullptr && other->provider_user != a->provider_user);
    CHECK(s.create_named("rivet") == nullptr);
    a->salt = "00112233445566778899aabbccddeeff";
    a->key_hash = std::string(64, 'a');
    a->recovery_hash = std::string(64, 'b');
    CHECK(s.save(err));
    Store t;
    CHECK(t.load(path, err));
    Account* b = t.by_name("RIVET");
    CHECK(b != nullptr);
    CHECK_EQ(b->salt, a->salt);
    CHECK_EQ(b->key_hash, a->key_hash);
    CHECK_EQ(b->recovery_hash, a->recovery_hash);
    CHECK(t.by_name("Moth")->key_hash.empty());
    std::remove(path.c_str());
}

TEST(save_and_load_round_trip) {
    const std::string path = temp_path("a.dat");
    std::remove(path.c_str());
    std::string err;
    {
        Store s;
        CHECK(s.load(path, err));
        Account* a = s.create("discord", "1234", "Road Warden");
        CHECK(a != nullptr);
        a->xp = 4321;
        a->icon = 3;
        a->last_win_day = 20819;
        a->streak = 2;
        a->best_streak = 6;
        a->peak = 1310;
        a->lobbies_won = 4;
        GameStats& g = a->games["tm1"];
        g.rating = 1077;
        g.season_matches = 12;
        g.wins = 8;
        g.losses = 4;
        a->badges.push_back({1, "tm1", int(Tier::Gold)});
        a->history.push_back({1798761600, "tm1", 7, true, 1077});
        std::string token = s.issue_token(a->id);
        CHECK(!token.empty());
        s.season = 2;
        CHECK(s.save(err));
        Store t;
        CHECK(t.load(path, err));
        Account* b = t.by_provider("discord", "1234");
        CHECK(b != nullptr);
        CHECK(b->name == "Road Warden");
        CHECK_EQ(b->xp, 4321LL);
        CHECK_EQ(b->icon, 3);
        CHECK_EQ(b->last_win_day, int64_t(20819));
        CHECK(b->streak == 2 && b->best_streak == 6 && b->peak == 1310 && b->lobbies_won == 4);
        CHECK_EQ(b->games["tm1"].rating, 1077);
        CHECK_EQ(b->games["tm1"].wins, 8);
        CHECK_EQ(int(b->badges.size()), 1);
        CHECK_EQ(int(b->history.size()), 1);
        CHECK(b->history[0].won);
        CHECK_EQ(t.season, 2);
        CHECK(t.account_for_token(token) == b);
        CHECK(t.account_for_token("not-a-token") == nullptr);
    }
    std::remove(path.c_str());
}

TEST(save_replaces_the_file_whole) {
    const std::string path = temp_path("b.dat");
    std::remove(path.c_str());
    std::string err;
    Store s;
    CHECK(s.load(path, err));
    s.create("github", "77", "Kestrel");
    CHECK(s.save(err));
    {
        std::ofstream tmp(path + ".tmp");
        tmp << "half a file from a crash";
    }
    Store t;
    CHECK(t.load(path, err));
    CHECK(t.by_name("kestrel") != nullptr);
    std::remove(path.c_str());
    std::remove((path + ".tmp").c_str());
}

TEST(the_best_tier_counts_past_seasons) {
    Account a;
    CHECK_EQ(best_tier_ever(a), 0);
    a.games["ranked"].best_tier = 2;
    CHECK_EQ(best_tier_ever(a), 2);
    a.badges.push_back({1, "ranked", 5});
    CHECK_EQ(best_tier_ever(a), 5);
}

TEST(names_are_unique_ignoring_case) {
    Store s;
    CHECK(s.create("discord", "1", "Rivet") != nullptr);
    CHECK(s.create("discord", "2", "RIVET") == nullptr);
    CHECK(s.create("discord", "3", "ab") == nullptr);                 // too short
    CHECK(s.create("discord", "4", "seventeen chars!!") == nullptr);  // too long, and '!'
    CHECK(s.create("discord", "5", "Mr. Blaze") == nullptr);          // '.'
    CHECK(s.create("discord", "6", "Mr_Blaze-2") != nullptr);
}

TEST(a_damaged_file_is_an_error) {
    const std::string path = temp_path("c.dat");
    {
        std::ofstream f(path);
        f << "something else entirely\n";
    }
    Store s;
    std::string err;
    CHECK(!s.load(path, err));
    CHECK(!err.empty());
    std::remove(path.c_str());
}

int main() { return run_all_tests(); }
