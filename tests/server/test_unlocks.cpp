// The unlock list (tools/server/unlocks.txt, built into the server).
#include "../testing.h"
#include "unlocks.h"

TEST(built_in_list_matches_unlocks_txt) {
    CHECK_EQ(unlock_level(UnlockKind::Icon, 0), 1);
    CHECK_EQ(unlock_level(UnlockKind::Colour, 0), 1);
    CHECK_EQ(unlock_level(UnlockKind::Title, 0), 1);
    CHECK_EQ(unlock_level(UnlockKind::Icon, 1), 2);
    CHECK_EQ(unlock_level(UnlockKind::Colour, 1), 3);
    CHECK_EQ(unlock_level(UnlockKind::Title, 1), 4);
    CHECK_EQ(unlock_level(UnlockKind::Title, 29), 88);
    CHECK_EQ(unlock_level(UnlockKind::Icon, 30), -1);
    // Every level up to the last gives something profiles show.
    for (int level = 2; level <= 88; ++level) {
        bool gives = false;
        for (int id = 0; id < 256; ++id) gives = gives || unlock_level(UnlockKind::Colour, id) == level || unlock_level(UnlockKind::Title, id) == level;
        CHECK(gives);
    }
    CHECK(std::string(unlock_name(UnlockKind::Title, 29)) == "Grand Champion");
    CHECK(std::string(unlock_name(UnlockKind::Icon, 99)).empty());
}

TEST(ranks_unlock_things_of_their_own) {
    CHECK_EQ(unlock_tier(UnlockKind::Title, 29), 0);
    CHECK_EQ(unlock_tier(UnlockKind::Title, 64), 6);
    CHECK_EQ(unlock_tier(UnlockKind::Colour, 30), 3);
    CHECK_EQ(unlock_level(UnlockKind::Title, 64), 1);
    CHECK_EQ(unlock_tier(UnlockKind::Title, 200), 0);
    std::string err;
    CHECK(!parse_unlocks("gold\ticon\t0\tA\n1\tcolour\t0\tB\n1\ttitle\t0\tC\n", err));  // everyone's first icon can't need a rank
    CHECK(!parse_unlocks("1\ticon\t0\tA\n1\tcolour\t0\tB\n1\ttitle\t0\tC\nwood\ttitle\t1\tD\n", err));
}

TEST(an_edited_list_replaces_it) {
    std::string err;
    CHECK(parse_unlocks("# test\n1\ticon\t0\tDot\n1\tcolour\t0\tGrey\n1\ttitle\t0\tNew\n5\tcolour\t7\tPlum\n", err));
    CHECK_EQ(unlock_level(UnlockKind::Colour, 7), 5);
    CHECK(std::string(unlock_name(UnlockKind::Colour, 7)) == "Plum");
    CHECK_EQ(unlock_level(UnlockKind::Icon, 1), -1);
}

TEST(bad_lists_are_refused_and_keep_the_old_one) {
    std::string err;
    CHECK(!parse_unlocks("1\ticon\t0\tDot\n", err));                                        // no colour or title 0
    CHECK(!parse_unlocks("1\ticon\t0\tA\n1\tcolour\t0\tB\n1\ttitle\t0\tC\n2\ticon\t0\tD\n", err));  // repeated id
    CHECK(!parse_unlocks("1\ticon\t0\tA\n1\tcolour\t0\tB\n1\ttitle\t0\tC\n2\that\t1\tD\n", err));   // unknown kind
    CHECK(!parse_unlocks("1\ticon\t0\tA\n1\tcolour\t0\tB\n1\ttitle\t0\tC\n3\ticon\t1\n", err));     // no name
    CHECK(!parse_unlocks("1\ticon\t0\tA\n1\tcolour\t0\tB\n2\ttitle\t0\tC\n", err));                 // id 0 not at level 1
    CHECK_EQ(unlock_level(UnlockKind::Colour, 7), 5);  // still the last good list
}

int main() { return run_all_tests(); }
