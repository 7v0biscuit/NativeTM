// Reliable requests and server-pushed events over a lossy fake network.
#include <cstring>

#include "../net/fake_net.h"
#include "../testing.h"
extern "C" {
#include "request.h"
#include "session.h"
}

namespace {

// The fake world: a clock the client's sleeps move forward, and a tiny
// server that echoes field 1 back plus one.
struct World {
    Pipe cs, sc;  // client to server, server to client
    End client{&cs, &sc}, server{&sc, &cs};
    NetTransport tc{&client, fake_send, fake_recv}, ts{&server, fake_send, fake_recv};
    uint8_t secret[32], pub[32];
    OnPeer* peer = nullptr;
    int handled = 0;
    uint64_t now = 0;
    World() {
        uint8_t seed[32];
        std::memset(seed, 9, sizeof seed);
        on_keypair(secret, pub, seed);
    }
    ~World() { on_peer_free(peer); }
    void pump() {
        uint8_t buf[1500];
        int n;
        while ((n = ts.recv(ts.self, buf, sizeof buf)) > 0) {
            if (!peer || (!on_peer_same_opening(peer, buf, size_t(n)) && buf[0] == 'N' && buf[2] == 'O')) {
                OnPeer* p = on_peer_accept(secret, buf, size_t(n));
                if (p) {
                    on_peer_free(peer);
                    peer = p;
                    on_peer_welcome(peer, &ts);
                }
                continue;
            }
            OnMsg req;
            if (on_peer_receive(peer, &ts, buf, size_t(n), &req, now) == 1 && req.type < ON_EVENT_MIN) {
                ++handled;
                uint32_t v = 0;
                on_get_u32(&req, 1, &v);
                OnMsg reply;
                on_msg_init(&reply, req.type, req.id);
                on_put_u32(&reply, 1, v + 1);
                on_peer_reply(peer, &ts, &reply);
            }
        }
        if (peer) on_peer_tick(peer, &ts, now);
    }
};

World* g_world;
uint64_t fake_now() { return g_world->now; }
void fake_sleep(unsigned ms) {
    g_world->now += ms;
    g_world->pump();
}

int ask(World& w, OnClient* c, uint32_t v, uint32_t* out) {
    g_world = &w;
    OnMsg req, reply;
    on_msg_init(&req, 3, 0);
    on_put_u32(&req, 1, v);
    int rc = on_request(c, &req, &reply, fake_now, fake_sleep);
    if (rc == 0) on_get_u32(&reply, 1, out);
    return rc;
}

}  // namespace

TEST(answer_arrives_despite_loss) {
    World w;
    w.cs.drop_every = 2;
    w.sc.drop_every = 2;
    OnClient* c = on_client_new(&w.tc, w.pub);
    uint32_t got = 0;
    CHECK_EQ(ask(w, c, 41, &got), 0);
    CHECK_EQ(got, 42u);
    CHECK_EQ(ask(w, c, 99, &got), 0);
    CHECK_EQ(got, 100u);
    on_client_free(c);
}

TEST(resent_request_runs_once) {
    World w;
    OnClient* c = on_client_new(&w.tc, w.pub);
    uint32_t got = 0;
    CHECK_EQ(ask(w, c, 1, &got), 0);  // opens the session
    w.handled = 0;
    w.sc.drop_every = 1;  // lose every answer for a while
    g_world = &w;
    OnMsg req, reply;
    on_msg_init(&req, 3, 0);
    on_put_u32(&req, 1, 5);
    // Let the first tries' answers be lost, then let them through.
    struct Restore {
        static void sleep(unsigned ms) {
            g_world->now += ms;
            if (g_world->now > 1000) g_world->sc.drop_every = 0;
            g_world->pump();
        }
    };
    CHECK_EQ(on_request(c, &req, &reply, fake_now, Restore::sleep), 0);
    CHECK_EQ(w.handled, 1);
    on_get_u32(&reply, 1, &got);
    CHECK_EQ(got, 6u);
    on_client_free(c);
}

TEST(gives_up_after_5_seconds) {
    World w;
    w.cs.drop_every = 1;  // nothing reaches the server
    OnClient* c = on_client_new(&w.tc, w.pub);
    uint32_t got = 0;
    CHECK(ask(w, c, 1, &got) != 0);
    CHECK(w.now >= 5000);
    CHECK(w.now < 5600);
    on_client_free(c);
}

TEST(events_arrive_once_and_in_order) {
    World w;
    OnClient* c = on_client_new(&w.tc, w.pub);
    uint32_t got = 0;
    CHECK_EQ(ask(w, c, 1, &got), 0);
    w.sc.drop_every = 3;
    w.sc.delay = 2;
    for (uint32_t i = 1; i <= 5; ++i) {
        OnMsg ev;
        on_msg_init(&ev, ON_EVENT_MIN + 1, 0);
        on_put_u32(&ev, 1, i * 10);
        on_peer_push(w.peer, &w.ts, &ev, w.now);
    }
    uint32_t seen[8] = {};
    int count = 0;
    for (int step = 0; step < 400 && count < 6; ++step) {
        w.now += 50;
        w.pump();
        OnMsg ev;
        while (on_poll_event(c, &ev, w.now) == 1) {
            uint32_t v = 0;
            on_get_u32(&ev, 1, &v);
            if (count < 8) seen[count] = v;
            ++count;
        }
    }
    CHECK_EQ(count, 5);
    for (int i = 0; i < 5; ++i) CHECK_EQ(seen[i], uint32_t((i + 1) * 10));
    on_client_free(c);
}

TEST(raw_messages_skip_the_queue) {
    World w;
    OnClient* c = on_client_new(&w.tc, w.pub);
    uint32_t got = 0;
    CHECK_EQ(ask(w, c, 1, &got), 0);
    OnMsg raw;
    on_msg_init(&raw, ON_RAW, 0);
    on_put_u32(&raw, 1, 77);
    on_peer_send_raw(w.peer, &w.ts, &raw);
    OnMsg ev;
    CHECK_EQ(on_poll_event(c, &ev, w.now), 1);
    CHECK_EQ(int(ev.type), int(ON_RAW));
    on_client_free(c);
}

int main() { return run_all_tests(); }
