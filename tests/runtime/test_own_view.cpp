// Online own view: which part of the picture each player sees, and when.
#include "../testing.h"
#include "own_view.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
GpuDisplay screen() {
    GpuDisplay d{};
    d.x = 0; d.y = 0; d.width = 320; d.height = 240; d.depth24 = 0; d.enabled = 1;
    return d;
}
}  // namespace

TEST(area_picks_each_half) {
    GpuDisplay d = screen();
    GpuDisplay a = own_view_area(d, 1, 1);
    CHECK_EQ(a.x, 0); CHECK_EQ(a.y, 0); CHECK_EQ(a.width, 320); CHECK_EQ(a.height, 120);
    a = own_view_area(d, 1, 2);
    CHECK_EQ(a.y, 120); CHECK_EQ(a.height, 120);
    a = own_view_area(d, 2, 2);
    CHECK_EQ(a.x, 160); CHECK_EQ(a.width, 160); CHECK_EQ(a.height, 240);
    a = own_view_area(d, 2, 1);
    CHECK_EQ(a.x, 0); CHECK_EQ(a.width, 160);
    d.x = 320; d.y = 256;  // the second buffer
    a = own_view_area(d, 1, 2);
    CHECK_EQ(a.x, 320); CHECK_EQ(a.y, 376);
    // Movies, a blank display and no split are shown whole.
    GpuDisplay m = screen(); m.depth24 = 1;
    CHECK_EQ(own_view_area(m, 1, 1).height, 240);
    GpuDisplay off = screen(); off.enabled = 0;
    CHECK_EQ(own_view_area(off, 1, 1).height, 240);
    CHECK_EQ(own_view_area(screen(), 0, 1).height, 240);
}

TEST(active_follows_memory) {
    mem_reset();
    RecompOnlineView v{1, 1, 0x801F0000u, 1};
    CHECK(!own_view_active(&v));
    mem_write8(0x801F0000, 1);
    CHECK(own_view_active(&v));
    RecompOnlineView w{2, 2, 0x801F0010u, 0x1234};
    mem_write16(0x801F0010, 0x1234);
    CHECK(own_view_active(&w));
    RecompOnlineView none{};
    CHECK(!own_view_active(&none));
    CHECK(!own_view_active(nullptr));
}

TEST(some_levels_split_the_other_way) {
    mem_reset();
    RecompOnlineView v{1, 1, 0x801F0000u, 1, 1, 0x801F0004u, 1};
    CHECK_EQ(own_view_split(&v), 1u);
    mem_write8(0x801F0004, 1);
    CHECK_EQ(own_view_split(&v), 2u);
    v.split = 2;
    CHECK_EQ(own_view_split(&v), 1u);
    v.other_bytes = 0;
    CHECK_EQ(own_view_split(&v), 2u);
}

TEST(view_comes_up_once_its_condition_holds_and_stays_up_a_second) {
    // Small Brawl's gate reads as "in the arena" for the first frames after
    // boot, before the game fills memory; TM3's drops for a moment when
    // controller 2's car is destroyed. Neither may flip the picture.
    own_view_hold_reset();
    for (int i = 0; i < OWN_VIEW_RISE_FRAMES - 1; ++i) CHECK(!own_view_hold(1));
    CHECK(!own_view_hold(0));  // a short blip never shows
    for (int i = 0; i < OWN_VIEW_RISE_FRAMES - 1; ++i) CHECK(!own_view_hold(1));
    CHECK(own_view_hold(1));   // held long enough: up
    for (int i = 0; i < OWN_VIEW_HOLD_FRAMES - 1; ++i) CHECK(own_view_hold(0));
    CHECK(!own_view_hold(0));  // a second later: really over
    for (int i = 0; i < OWN_VIEW_RISE_FRAMES; ++i) own_view_hold(1);
    CHECK(own_view_hold(0));
    CHECK(own_view_hold(1));   // back before the second is up: still on
    CHECK(own_view_hold(0));
}

int main() { return run_all_tests(); }
