#include "lockstep.h"

#include <string.h>

#define NO_HASH 0xFFFFFFFFu
#define PACKET_MIN 25 /* with no buttons */
#define PACKET_MAX (PACKET_MIN + 2 * NET_HISTORY)

static void put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put64(uint8_t* p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8 * i));
}

static uint64_t get64(const uint8_t* p) {
    return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
}

void lockstep_init(Lockstep* ls, int local_port, int delay, uint64_t now_ms) {
    memset(ls, 0, sizeof *ls);
    if (delay < 0) delay = 0;
    if (delay > NET_MAX_DELAY) delay = NET_MAX_DELAY;
    ls->local_port = local_port ? 1 : 0;
    ls->delay = delay;
    ls->known[0] = ls->known[1] = (uint32_t)delay;
    ls->peer_ack = (uint32_t)delay;
    ls->last_heard = now_ms;
    ls->status = NET_OK;
}

static void fail(Lockstep* ls, NetStatus status, uint32_t frame) {
    if (ls->status != NET_OK) return;
    ls->status = status;
    if (status == NET_DESYNC) ls->desync_frame = frame;
}

/* Compares a new hash against the other side's hashes for the same frame. */
static void compare(Lockstep* ls, const NetHash* list, int n, uint32_t frame, uint64_t hash) {
    for (int i = 0; i < n; ++i)
        if (list[i].frame == frame && list[i].hash != hash) fail(ls, NET_DESYNC, frame);
}

static void remember(NetHash* list, int* n, uint32_t frame, uint64_t hash) {
    for (int i = 0; i < *n; ++i)
        if (list[i].frame == frame) return;
    if (*n < NET_HASHES) {
        list[(*n)++] = (NetHash){frame, hash};
        return;
    }
    memmove(list, list + 1, sizeof *list * (NET_HASHES - 1));
    list[NET_HASHES - 1] = (NetHash){frame, hash};
}

void lockstep_report_hash(Lockstep* ls, uint32_t frame, uint64_t hash) {
    compare(ls, ls->remote_hash, ls->remote_hashes, frame, hash);
    remember(ls->local_hash, &ls->local_hashes, frame, hash);
}

static void send_packet(Lockstep* ls, const NetTransport* t, uint64_t now_ms) {
    const int me = ls->local_port;
    const uint32_t have = ls->known[me];
    if (have <= (uint32_t)ls->delay) return; /* nothing of ours to send yet */
    uint32_t first;
    if (ls->peer_ack + NET_HISTORY < have)
        first = ls->peer_ack;
    else
        first = have > NET_HISTORY ? have - NET_HISTORY : 0;
    uint32_t count = have - first;
    if (count > NET_HISTORY) count = NET_HISTORY;

    uint8_t p[PACKET_MAX];
    memcpy(p, "NTM1", 4);
    put32(p + 4, ls->known[!me]);
    put32(p + 8, first);
    p[12] = (uint8_t)count;
    uint8_t* q = p + 13;
    for (uint32_t i = 0; i < count; ++i) {
        const uint16_t b = lockstep_input(ls, me, first + i);
        *q++ = (uint8_t)b;
        *q++ = (uint8_t)(b >> 8);
    }
    if (ls->local_hashes) {
        const NetHash* h = &ls->local_hash[ls->local_hashes - 1];
        put32(q, h->frame);
        put64(q + 4, h->hash);
    } else {
        put32(q, NO_HASH);
        put64(q + 4, 0);
    }
    q += 12;
    t->send(t->self, p, (size_t)(q - p));
    ls->last_send = now_ms;
}

void lockstep_local_input(Lockstep* ls, const NetTransport* t, uint32_t frame, uint16_t buttons, uint64_t now_ms) {
    const int me = ls->local_port;
    const uint32_t at = frame + (uint32_t)ls->delay;
    if (at == ls->known[me]) {
        ls->input[me][at % NET_RING] = buttons;
        ls->known[me] = at + 1;
    }
    send_packet(ls, t, now_ms);
}

/* Takes one packet; returns 0 if it isn't a valid one. */
static int receive(Lockstep* ls, const uint8_t* p, size_t n) {
    if (n < PACKET_MIN || memcmp(p, "NTM1", 4) != 0) return 0;
    const uint32_t count = p[12];
    if (count < 1 || count > NET_HISTORY || n != PACKET_MIN + 2 * count) return 0;
    const uint32_t ack = get32(p + 4), first = get32(p + 8);
    const int them = !ls->local_port;
    if (ack > ls->peer_ack && ack <= ls->known[ls->local_port]) ls->peer_ack = ack;
    const uint8_t* q = p + 13;
    for (uint32_t i = 0; i < count; ++i, q += 2) {
        const uint32_t frame = first + i;
        if (frame < ls->known[them]) continue; /* already known: never changed */
        if (frame > ls->known[them]) break;    /* a gap: the next packet fills it */
        ls->input[them][frame % NET_RING] = (uint16_t)(q[0] | q[1] << 8);
        ls->known[them] = frame + 1;
    }
    const uint32_t hash_frame = get32(q);
    if (hash_frame != NO_HASH) {
        const uint64_t hash = get64(q + 4);
        compare(ls, ls->local_hash, ls->local_hashes, hash_frame, hash);
        remember(ls->remote_hash, &ls->remote_hashes, hash_frame, hash);
    }
    return 1;
}

NetStatus lockstep_poll(Lockstep* ls, const NetTransport* t, uint64_t now_ms) {
    uint8_t buf[PACKET_MAX + 1];
    for (int i = 0; i < 64; ++i) {
        const int n = t->recv(t->self, buf, sizeof buf);
        if (n <= 0) break;
        if (receive(ls, buf, (size_t)n)) ls->last_heard = now_ms;
    }
    if (now_ms - ls->last_send >= NET_RESEND_MS) send_packet(ls, t, now_ms);
    if (now_ms > ls->last_heard && now_ms - ls->last_heard > NET_TIMEOUT_MS) fail(ls, NET_LOST, 0);
    return ls->status;
}

int lockstep_ready(const Lockstep* ls, uint32_t frame) {
    return frame < ls->known[0] && frame < ls->known[1];
}

uint16_t lockstep_input(const Lockstep* ls, int port, uint32_t frame) {
    if (frame < (uint32_t)ls->delay) return 0;
    return ls->input[port ? 1 : 0][frame % NET_RING];
}

uint32_t lockstep_desync_frame(const Lockstep* ls) { return ls->desync_frame; }
