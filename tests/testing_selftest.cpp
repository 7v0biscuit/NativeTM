#include "testing.h"

TEST(check_eq_reports_mismatch) {
    int before = testing::failures();
    // Route a deliberate failure through CHECK_EQ, then undo it.
    CHECK_EQ(1 + 1, 3);
    bool caught = testing::failures() == before + 1;
    testing::failures() = before;
    CHECK(caught);
}

TEST(check_eq_accepts_match) { CHECK_EQ(2u, 2u); }

int main() { return run_all_tests(); }
