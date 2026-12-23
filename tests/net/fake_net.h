// A fake network for tests: two ends joined by pipes that can drop and delay
// packets.
#ifndef NATIVETM_TESTS_FAKE_NET_H
#define NATIVETM_TESTS_FAKE_NET_H

#include <cstring>
#include <deque>
#include <vector>

extern "C" {
#include "lockstep.h"
}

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

inline int fake_send(void* self, const uint8_t* data, size_t size) {
    End* e = static_cast<End*>(self);
    ++e->sends;
    ++e->out->sent;
    if (e->out->drop_every && e->out->sent % e->out->drop_every == 0) return int(size);
    e->out->queue.push_back({e->out->delay, std::vector<uint8_t>(data, data + size)});
    return int(size);
}

inline int fake_recv(void* self, uint8_t* buf, size_t cap) {
    End* e = static_cast<End*>(self);
    for (auto& p : e->in->queue)
        if (p.first > 0) --p.first;
    if (e->in->queue.empty() || e->in->queue.front().first > 0) return 0;
    std::vector<uint8_t> d = e->in->queue.front().second;
    e->in->queue.pop_front();
    const size_t n = d.size() < cap ? d.size() : cap;
    if (n) std::memcpy(buf, d.data(), n);
    return int(n);
}

#endif
