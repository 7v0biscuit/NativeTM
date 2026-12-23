#include "request.h"

#include <stdlib.h>
#include <string.h>

#include "session.h"

#define QUEUE 64
#define CACHE 64
#define PENDING 64

static void send_msg(OnSession* s, const NetTransport* t, const OnMsg* m) {
    uint8_t plain[ON_DATAGRAM_MAX], sealed[ON_DATAGRAM_MAX + ON_SEAL_OVERHEAD];
    const size_t n = on_encode(m, plain, sizeof plain);
    if (!n) return;
    const size_t sn = on_seal(s, plain, n, sealed, sizeof sealed);
    if (sn) t->send(t->self, sealed, sn);
}

/* ---- client ---- */

struct OnClient {
    NetTransport t;
    OnSession* s;
    uint8_t opening[128];
    size_t opening_len;
    int established;
    uint32_t next_id, waiting_id, next_seq;
    OnMsg reply;
    int have_reply;
    OnMsg queue[QUEUE];
    int head, count;
    uint64_t last_heard;
};

OnClient* on_client_new(const NetTransport* t, const uint8_t server_public[32]) {
    OnClient* c = (OnClient*)calloc(1, sizeof *c);
    if (!c) return NULL;
    c->t = *t;
    c->opening_len = sizeof c->opening;
    c->s = on_client_open(server_public, c->opening, &c->opening_len);
    if (!c->s) {
        free(c);
        return NULL;
    }
    c->next_id = 1;
    c->next_seq = 1;
    return c;
}

static void enqueue(OnClient* c, const OnMsg* m) {
    if (c->count == QUEUE) return;
    c->queue[(c->head + c->count) % QUEUE] = *m;
    ++c->count;
}

static void send_ack(OnClient* c) {
    OnMsg ack;
    on_msg_init(&ack, ON_EVENT_ACK, 0);
    on_put_u32(&ack, 1, c->next_seq - 1);
    send_msg(c->s, &c->t, &ack);
}

/* Reads everything waiting from the server. */
static void client_take(OnClient* c, uint64_t now, int until_full) {
    uint8_t in[ON_DATAGRAM_MAX + ON_SEAL_OVERHEAD], plain[ON_DATAGRAM_MAX];
    for (int k = 0; k < 256; ++k) {
        /* The rest stays in the socket until there is room for it. */
        if (until_full && c->count == QUEUE) break;
        const int n = c->t.recv(c->t.self, in, sizeof in);
        if (n <= 0) break;
        const int pn = on_open(c->s, in, (size_t)n, plain, sizeof plain);
        OnMsg m;
        if (pn < 0 || on_decode(plain, (size_t)pn, &m) != 0) continue;
        c->established = 1;
        c->last_heard = now;
        if (m.type == 0) continue; /* the server's welcome */
        if (m.type == ON_RAW) {
            enqueue(c, &m);
        } else if (m.type >= ON_EVENT_MIN && m.type < ON_RAW) {
            if (m.id == c->next_seq && c->count < QUEUE) {
                enqueue(c, &m);
                ++c->next_seq;
            }
            send_ack(c);
        } else if (m.id == c->waiting_id && !c->have_reply) {
            c->reply = m;
            c->have_reply = 1;
        }
    }
}

static void client_send(OnClient* c, const OnMsg* m) {
    if (!c->established) c->t.send(c->t.self, c->opening, c->opening_len);
    send_msg(c->s, &c->t, m);
}

int on_request(OnClient* c, const OnMsg* req, OnMsg* reply, uint64_t (*now_ms)(void), void (*sleep_ms)(unsigned)) {
    OnMsg m = *req;
    m.id = c->next_id++;
    c->waiting_id = m.id;
    c->have_reply = 0;
    const uint64_t start = now_ms();
    uint64_t last = 0;
    int sent = 0;
    for (;;) {
        const uint64_t now = now_ms();
        if (!sent || now - last >= ON_RESEND_MS) {
            client_send(c, &m);
            last = now;
            sent = 1;
        }
        client_take(c, now, 0);
        if (c->have_reply) {
            *reply = c->reply;
            c->have_reply = 0;
            c->waiting_id = 0;
            return 0;
        }
        if (now - start >= ON_GIVE_UP_MS) {
            c->waiting_id = 0;
            return -1;
        }
        sleep_ms(10);
    }
}

int on_poll_event(OnClient* c, OnMsg* ev, uint64_t now_ms) {
    client_take(c, now_ms, 1);
    if (!c->count) return 0;
    *ev = c->queue[c->head];
    c->head = (c->head + 1) % QUEUE;
    --c->count;
    return 1;
}

void on_client_send_raw(OnClient* c, const OnMsg* m) {
    OnMsg r = *m;
    r.type = ON_RAW;
    client_send(c, &r);
}

uint64_t on_client_last_heard(const OnClient* c) { return c->last_heard; }

void on_client_free(OnClient* c) {
    if (!c) return;
    on_session_free(c->s);
    free(c);
}

/* ---- server ---- */

struct OnPeer {
    OnSession* s;
    uint8_t client_pub[32];
    uint32_t highest_id;
    struct {
        uint32_t id;
        OnMsg msg;
    } cache[CACHE];
    int cache_next;
    OnMsg pending[PENDING]; /* events not yet acknowledged, oldest first */
    int pending_count;
    uint32_t next_seq;
    uint64_t last_resend, last_heard;
};

OnPeer* on_peer_accept(const uint8_t server_secret[32], const uint8_t* in, size_t n) {
    OnSession* s = on_server_accept(server_secret, in, n);
    if (!s) return NULL;
    OnPeer* p = (OnPeer*)calloc(1, sizeof *p);
    if (!p) {
        on_session_free(s);
        return NULL;
    }
    p->s = s;
    memcpy(p->client_pub, in + 4, 32);
    p->next_seq = 1;
    return p;
}

void on_peer_welcome(OnPeer* p, const NetTransport* t) {
    OnMsg w;
    on_msg_init(&w, 0, 0);
    send_msg(p->s, t, &w);
}

int on_peer_same_opening(const OnPeer* p, const uint8_t* in, size_t n) {
    return p && n >= 36 && memcmp(in, "NTO1", 4) == 0 && memcmp(in + 4, p->client_pub, 32) == 0;
}

int on_peer_receive(OnPeer* p, const NetTransport* t, const uint8_t* in, size_t n, OnMsg* req, uint64_t now_ms) {
    if (on_peer_same_opening(p, in, n)) {
        on_peer_welcome(p, t); /* our welcome was lost: say it again */
        return 0;
    }
    uint8_t plain[ON_DATAGRAM_MAX];
    const int pn = on_open(p->s, in, n, plain, sizeof plain);
    if (pn < 0 || on_decode(plain, (size_t)pn, req) != 0) return -1;
    p->last_heard = now_ms;
    if (req->type == ON_EVENT_ACK) {
        uint32_t upto = 0;
        if (on_get_u32(req, 1, &upto)) {
            int drop = 0;
            while (drop < p->pending_count && p->pending[drop].id <= upto) ++drop;
            memmove(p->pending, p->pending + drop, sizeof p->pending[0] * (size_t)(p->pending_count - drop));
            p->pending_count -= drop;
        }
        return 0;
    }
    if (req->type == ON_RAW) return 1;
    if (req->type >= ON_EVENT_MIN) return -1;
    if (req->id <= p->highest_id) {
        for (int i = 0; i < CACHE; ++i)
            if (p->cache[i].id == req->id) send_msg(p->s, t, &p->cache[i].msg);
        return 0;
    }
    p->highest_id = req->id;
    return 1;
}

void on_peer_reply(OnPeer* p, const NetTransport* t, const OnMsg* reply) {
    p->cache[p->cache_next].id = reply->id;
    p->cache[p->cache_next].msg = *reply;
    p->cache_next = (p->cache_next + 1) % CACHE;
    send_msg(p->s, t, reply);
}

int on_peer_push(OnPeer* p, const NetTransport* t, const OnMsg* ev, uint64_t now_ms) {
    if (p->pending_count == PENDING) return -1;
    OnMsg* m = &p->pending[p->pending_count++];
    *m = *ev;
    m->id = p->next_seq++;
    send_msg(p->s, t, m);
    if (!p->last_resend) p->last_resend = now_ms;
    return 0;
}

void on_peer_send_raw(OnPeer* p, const NetTransport* t, const OnMsg* m) {
    OnMsg r = *m;
    r.type = ON_RAW;
    send_msg(p->s, t, &r);
}

void on_peer_tick(OnPeer* p, const NetTransport* t, uint64_t now_ms) {
    if (!p->pending_count || now_ms - p->last_resend < ON_RESEND_MS) return;
    for (int i = 0; i < p->pending_count; ++i) send_msg(p->s, t, &p->pending[i]);
    p->last_resend = now_ms;
}

uint64_t on_peer_last_heard(const OnPeer* p) { return p->last_heard; }

void on_peer_free(OnPeer* p) {
    if (!p) return;
    on_session_free(p->s);
    free(p);
}
