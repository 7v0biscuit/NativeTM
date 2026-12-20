// The lockstep engine over a fake network that can drop and delay packets.
#include <cstring>
#include <deque>
#include <vector>

#include "../testing.h"
extern "C" {
#include "lockstep.h"
}

namespace {

// One direction of a fake network: packets wait `delay` receive calls, and
// every `drop_every`th packet is lost.
struct Pipe {
    std::deque<std::pair<int, std::vector<uint8_t>>> queue;
    int delay = 0, drop_every = 0, sent = 0;
};

struct End {
    Pipe* out;
    Pipe* in;
    int sends = 0;
};

int fake_send(void* self, const uint8_t* data, size_t size) {
    End* e = static_cast<End*>(self);
    ++e->sends;
    ++e->out->sent;
    if (e->out->drop_every && e->out->sent % e->out->drop_every == 0) return int(size);
    e->out->queue.push_back({e->out->delay, std::vector<uint8_t>(data, data + size)});
    return int(size);
}

int fake_recv(void* self, uint8_t* buf, size_t cap) {
    End* e = static_cast<End*>(self);
    for (auto& p : e->in->queue)
        if (p.first > 0) --p.first;
    if (e->in->queue.empty() || e->in->queue.front().first > 0) return 0;
    std::vector<uint8_t> d = e->in->queue.front().second;
    e->in->queue.pop_front();
    const size_t n = d.size() < cap ? d.size() : cap;
    std::memcpy(buf, d.data(), n);
    return int(n);
}

struct Pair {
    Pipe ab, ba;
    End a{&ab, &ba}, b{&ba, &ab};
    NetTransport ta{&a, fake_send, fake_recv}, tb{&b, fake_send, fake_recv};
    Lockstep la, lb;
    uint64_t now = 0;
    explicit Pair(int delay) {
        lockstep_init(&la, 0, delay, 0);
        lockstep_init(&lb, 1, delay, 0);
    }
    // Both sides submit `frame` and poll a few times.
    void step(uint32_t frame, uint16_t a_buttons, uint16_t b_buttons) {
        lockstep_local_input(&la, &ta, frame, a_buttons, now);
        lockstep_local_input(&lb, &tb, frame, b_buttons, now);
        for (int k = 0; k < 4; ++k) {
            now += 1;
            lockstep_poll(&la, &ta, now);
            lockstep_poll(&lb, &tb, now);
        }
    }
};

uint16_t pa(uint32_t f) { return uint16_t(f * 7); }
uint16_t pb(uint32_t f) { return uint16_t(f * 11); }

// A raw packet in the documented format: frames first..first+count-1.
std::vector<uint8_t> packet(uint32_t first, const std::vector<uint16_t>& buttons, uint32_t hash_frame = 0xFFFFFFFFu,
                            uint64_t hash = 0) {
    std::vector<uint8_t> p = {'N', 'T', 'M', '1'};
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) p.push_back(uint8_t(v >> (8 * i))); };
    u32(0);  // ack
    u32(first);
    p.push_back(uint8_t(buttons.size()));
    for (uint16_t b : buttons) { p.push_back(uint8_t(b)); p.push_back(uint8_t(b >> 8)); }
    u32(hash_frame);
    for (int i = 0; i < 8; ++i) p.push_back(uint8_t(hash >> (8 * i)));
    return p;
}

}  // namespace

TEST(inputs_cross_with_the_set_delay) {
    Pair p(2);
    for (uint32_t f = 0; f < 100; ++f) p.step(f, pa(f), pb(f));
    for (uint32_t f = 0; f < 102; ++f) {
        CHECK(lockstep_ready(&p.la, f));
        CHECK(lockstep_ready(&p.lb, f));
        const uint16_t want0 = f < 2 ? 0 : pa(f - 2), want1 = f < 2 ? 0 : pb(f - 2);
        CHECK_EQ(lockstep_input(&p.la, 0, f), want0);
        CHECK_EQ(lockstep_input(&p.la, 1, f), want1);
        CHECK_EQ(lockstep_input(&p.lb, 0, f), want0);
        CHECK_EQ(lockstep_input(&p.lb, 1, f), want1);
    }
}

TEST(not_ready_without_the_remote_input) {
    Pair p(2);
    lockstep_local_input(&p.la, &p.ta, 0, 5, 0);
    lockstep_poll(&p.la, &p.ta, 1);
    CHECK(lockstep_ready(&p.la, 1));  // below the delay: nothing pressed
    CHECK(!lockstep_ready(&p.la, 2));
}

TEST(survives_lost_packets) {
    Pair p(3);
    p.ab.drop_every = 3;
    p.ba.drop_every = 3;
    p.ab.delay = 2;
    p.ba.delay = 2;
    for (uint32_t f = 0; f < 200; ++f) p.step(f, pa(f), pb(f));
    for (int k = 0; k < 40; ++k) {
        p.now += 20;  // let resends happen
        lockstep_poll(&p.la, &p.ta, p.now);
        lockstep_poll(&p.lb, &p.tb, p.now);
    }
    for (uint32_t f = 0; f < 203; ++f) {
        CHECK(lockstep_ready(&p.la, f));
        CHECK(lockstep_ready(&p.lb, f));
        for (int port = 0; port < 2; ++port) CHECK_EQ(lockstep_input(&p.la, port, f), lockstep_input(&p.lb, port, f));
    }
}

TEST(recovers_after_a_long_burst_of_loss) {
    Pair p(2);
    p.ab.drop_every = 1;  // everything from A is lost for 20 frames
    for (uint32_t f = 0; f < 20; ++f) p.step(f, pa(f), pb(f));
    p.ab.drop_every = 0;
    for (uint32_t f = 20; f < 30; ++f) p.step(f, pa(f), pb(f));
    for (int k = 0; k < 10; ++k) {
        p.now += 20;
        lockstep_poll(&p.la, &p.ta, p.now);
        lockstep_poll(&p.lb, &p.tb, p.now);
    }
    for (uint32_t f = 0; f < 32; ++f) {
        CHECK(lockstep_ready(&p.lb, f));
        CHECK_EQ(lockstep_input(&p.lb, 0, f), f < 2 ? 0 : pa(f - 2));
    }
}

TEST(matching_hashes_stay_ok) {
    Pair p(2);
    for (uint32_t f = 0; f < 130; ++f) {
        if (f % 60 == 0) {
            lockstep_report_hash(&p.la, f, 1000 + f);
            lockstep_report_hash(&p.lb, f, 1000 + f);
        }
        p.step(f, 0, 0);
    }
    CHECK_EQ(int(lockstep_poll(&p.la, &p.ta, p.now)), int(NET_OK));
    CHECK_EQ(int(lockstep_poll(&p.lb, &p.tb, p.now)), int(NET_OK));
}

TEST(different_hashes_report_desync) {
    Pair p(2);
    NetStatus sa = NET_OK, sb = NET_OK;
    for (uint32_t f = 0; f < 80; ++f) {
        if (f == 0) {
            lockstep_report_hash(&p.la, 0, 1);
            lockstep_report_hash(&p.lb, 0, 1);
        }
        if (f == 60) {
            lockstep_report_hash(&p.la, 60, 2);
            lockstep_report_hash(&p.lb, 60, 3);
        }
        p.step(f, 0, 0);
        sa = lockstep_poll(&p.la, &p.ta, p.now);
        sb = lockstep_poll(&p.lb, &p.tb, p.now);
    }
    CHECK_EQ(int(sa), int(NET_DESYNC));
    CHECK_EQ(int(sb), int(NET_DESYNC));
    CHECK_EQ(lockstep_desync_frame(&p.la), 60u);
    CHECK_EQ(lockstep_desync_frame(&p.lb), 60u);
}

TEST(silence_for_5_seconds_is_lost) {
    Pair p(2);
    p.step(0, 0, 0);  // B's packet reaches A at its first poll, time 1
    CHECK_EQ(int(lockstep_poll(&p.la, &p.ta, 1 + 4999)), int(NET_OK));
    CHECK_EQ(int(lockstep_poll(&p.la, &p.ta, 1 + 5001)), int(NET_LOST));
}

TEST(nobody_answering_is_lost_after_5_seconds) {
    Pair p(2);
    p.ab.drop_every = 1;  // nothing ever arrives
    p.ba.drop_every = 1;
    CHECK_EQ(int(lockstep_poll(&p.la, &p.ta, 4999)), int(NET_OK));
    CHECK_EQ(int(lockstep_poll(&p.la, &p.ta, 5001)), int(NET_LOST));
}

TEST(waiting_side_keeps_resending) {
    Pair p(2);
    lockstep_local_input(&p.la, &p.ta, 0, 1, 100);
    const int after_submit = p.a.sends;
    lockstep_poll(&p.la, &p.ta, 115);
    CHECK_EQ(p.a.sends, after_submit);
    lockstep_poll(&p.la, &p.ta, 116);
    CHECK_EQ(p.a.sends, after_submit + 1);
}

TEST(malformed_packets_are_ignored) {
    Pair p(2);
    std::vector<std::vector<uint8_t>> bad = {
        {}, {1, 2, 3}, std::vector<uint8_t>(11, 0), packet(5, {1}), packet(5, {}), packet(20, std::vector<uint16_t>(9, 1))};
    bad[3][0] = 'X';  // wrong magic
    for (auto& b : bad) p.ba.queue.push_back({0, b});
    for (int k = 0; k < 10; ++k) CHECK_EQ(int(lockstep_poll(&p.la, &p.ta, 1)), int(NET_OK));
    CHECK(!lockstep_ready(&p.la, 2));
}

TEST(late_packets_change_nothing) {
    Pair p(2);
    for (uint32_t f = 0; f < 300; ++f) p.step(f, pa(f), pb(f));
    std::vector<uint16_t> before;
    for (uint32_t f = 290; f <= 300; ++f) before.push_back(lockstep_input(&p.la, 1, f));
    p.ba.queue.push_back({0, packet(0, {9, 9, 9, 9, 9, 9, 9, 9})});
    lockstep_poll(&p.la, &p.ta, p.now + 1);
    for (uint32_t f = 290; f <= 300; ++f) CHECK_EQ(lockstep_input(&p.la, 1, f), before[f - 290]);
}

int main() { return run_all_tests(); }
