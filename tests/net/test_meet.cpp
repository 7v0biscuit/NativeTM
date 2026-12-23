// What two copies agree on before a match, over a network that loses packets.
#include <string>

#include "../testing.h"
#include "fake_net.h"

extern "C" {
#include "meet.h"
}

namespace {

struct Two {
    Pipe there, back;
    End a{&there, &back}, b{&back, &there};
    NetTransport ta{&a, fake_send, fake_recv}, tb{&b, fake_send, fake_recv};
    NetMeet host{}, guest{};
    uint64_t now = 1000;

    explicit Two(uint64_t fa = 7, uint64_t fb = 7) {
        meet_init(&host, 1, fa, 0, now);
        meet_init(&guest, 0, fb, 5000, now);
    }
    // Until both are done with what they are at; the longest it takes.
    bool settle(int ms = 4000) {
        MeetStatus x = MEET_WAITING, y = MEET_WAITING;
        for (const uint64_t end = now + uint64_t(ms); now < end && (x == MEET_WAITING || y == MEET_WAITING); now += 5) {
            // One that is done goes on to something else, and still listens.
            if (x == MEET_WAITING || now % 100 == 0) x = meet_poll(&host, &ta, now);
            if (y == MEET_WAITING || now % 100 == 0) y = meet_poll(&guest, &tb, now);
        }
        return x == MEET_DONE && y == MEET_DONE;
    }
    bool swap(const std::string& p, const std::string& q) {
        return meet_exchange(&host, p.data(), p.size(), 5000, now) == 0 && meet_exchange(&guest, q.data(), q.size(), 5000, now) == 0 && settle();
    }
    static std::string text(const NetMeet& m) { return std::string(reinterpret_cast<const char*>(m.theirs), m.their_size); }
};

}  // namespace

TEST(two_copies_greet_and_swap_notes) {
    Two n;
    CHECK(n.settle());
    CHECK(n.swap("car=tm3/auger", ""));
    CHECK_EQ(Two::text(n.host), std::string(""));
    CHECK_EQ(Two::text(n.guest), std::string("car=tm3/auger"));
    CHECK(n.swap("second", "other"));
    CHECK_EQ(Two::text(n.host), std::string("other"));
    CHECK_EQ(Two::text(n.guest), std::string("second"));
}

TEST(lost_and_late_packets_change_nothing) {
    for (int drop = 2; drop <= 5; ++drop)
        for (int delay = 0; delay <= 40; delay += 20) {
            Two n;
            n.there.drop_every = drop;
            n.back.drop_every = drop == 2 ? 3 : 2;
            n.there.delay = n.back.delay = delay;
            CHECK(n.settle());
            for (int k = 0; k < MEET_NOTES; ++k) {
                CHECK(n.swap("host " + std::to_string(k), "guest " + std::to_string(k)));
                CHECK_EQ(Two::text(n.host), "guest " + std::to_string(k));
                CHECK_EQ(Two::text(n.guest), "host " + std::to_string(k));
            }
        }
}

TEST(one_that_moved_on_still_answers) {
    Two n;
    CHECK(n.settle());
    meet_exchange(&n.host, "a", 1, 60000, n.now);
    meet_exchange(&n.guest, "b", 1, 60000, n.now);
    // Everything the host sends is lost from the moment it knows enough.
    MeetStatus x = MEET_WAITING;
    for (int i = 0; i < 400 && x == MEET_WAITING; ++i, n.now += 5) {
        x = meet_poll(&n.host, &n.ta, n.now);
        if (x == MEET_WAITING) meet_poll(&n.guest, &n.tb, n.now);
    }
    CHECK_EQ(int(x), int(MEET_DONE));
    n.there.queue.clear();
    n.guest.have_theirs = n.guest.they_have_ours = 0;
    // It builds its vehicles for a while, then goes on to the next note.
    n.now += 3000;
    meet_exchange(&n.host, "c", 1, 60000, n.now);
    MeetStatus y = MEET_WAITING;
    for (int i = 0; i < 400 && y == MEET_WAITING; ++i, n.now += 5) {
        meet_poll(&n.host, &n.ta, n.now);
        y = meet_poll(&n.guest, &n.tb, n.now);
    }
    CHECK_EQ(int(y), int(MEET_DONE));
    CHECK_EQ(Two::text(n.guest), std::string("a"));
}

TEST(the_match_starting_means_the_last_note_arrived) {
    Two n;
    CHECK(n.settle());
    meet_exchange(&n.guest, "b", 1, 5000, n.now);
    n.guest.have_theirs = 1;
    CHECK_EQ(int(meet_poll(&n.guest, &n.tb, n.now)), int(MEET_WAITING));
    const uint8_t frame[25] = {'N', 'T', 'M', '1'};
    fake_send(&n.a, frame, sizeof frame);
    CHECK_EQ(int(meet_poll(&n.guest, &n.tb, n.now + 5)), int(MEET_DONE));
}

TEST(another_game_and_nobody_there_are_told) {
    Two other(7, 8);
    MeetStatus x = MEET_WAITING, y = MEET_WAITING;
    for (int i = 0; i < 100; ++i, other.now += 5) {
        if (x == MEET_WAITING) x = meet_poll(&other.host, &other.ta, other.now);
        if (y == MEET_WAITING) y = meet_poll(&other.guest, &other.tb, other.now);
    }
    CHECK_EQ(int(x), int(MEET_OTHER_GAME));
    CHECK_EQ(int(y), int(MEET_OTHER_GAME));

    Two alone;
    CHECK_EQ(int(meet_poll(&alone.guest, &alone.tb, alone.now + 4999)), int(MEET_WAITING));
    CHECK_EQ(int(meet_poll(&alone.guest, &alone.tb, alone.now + 5001)), int(MEET_LOST));
    CHECK_EQ(int(meet_poll(&alone.host, &alone.ta, alone.now + 900000)), int(MEET_DONE));  // it was greeted meanwhile
}

TEST(broken_packets_are_ignored) {
    Two n;
    CHECK(n.settle());
    meet_exchange(&n.host, "a", 1, 5000, n.now);
    uint8_t p[600] = {'N', 'T', 'M', 'X', 1, 1, 0xFF, 0xFF};
    fake_send(&n.b, p, 8);          // says 65535 bytes, has none
    fake_send(&n.b, p, 5);
    fake_send(&n.b, p, 0);
    p[4] = 200;
    fake_send(&n.b, p, 8);
    for (int i = 0; i < 10; ++i) CHECK_EQ(int(meet_poll(&n.host, &n.ta, n.now)), int(MEET_WAITING));
    std::string long_note(MEET_NOTE_MAX + 1, 'x');
    CHECK_EQ(meet_exchange(&n.host, long_note.data(), long_note.size(), 5000, n.now), -1);
}

int main() { return run_all_tests(); }
