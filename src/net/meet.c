#include "meet.h"

#include <string.h>

#define PACKET_MAX (8 + MEET_NOTE_MAX)

static void start(NetMeet* m, uint64_t timeout_ms, uint64_t now_ms) {
    m->have_theirs = m->they_have_ours = 0;
    m->their_size = 0;
    m->started = now_ms;
    m->timeout = timeout_ms;
    m->sent = 0;
}

void meet_init(NetMeet* m, int host, uint64_t fingerprint, uint64_t timeout_ms, uint64_t now_ms) {
    memset(m, 0, sizeof *m);
    m->host = host;
    m->fingerprint = fingerprint;
    start(m, host ? 0 : timeout_ms, now_ms);
}

int meet_exchange(NetMeet* m, const void* note, size_t size, uint64_t timeout_ms, uint64_t now_ms) {
    if (size > MEET_NOTE_MAX || m->at >= MEET_NOTES) return -1;
    memcpy(m->note[m->at], note, size);
    m->note_size[m->at] = size;
    ++m->at;
    start(m, timeout_ms, now_ms);
    return 0;
}

static void greet(const NetMeet* m, const NetTransport* t, const char* tag) {
    uint8_t b[12];
    memcpy(b, tag, 4);
    for (int i = 0; i < 8; ++i) b[4 + i] = (uint8_t)(m->fingerprint >> (8 * i));
    t->send(t->self, b, sizeof b);
}

static int same_game(const NetMeet* m, const uint8_t* b, size_t n) {
    uint64_t theirs = 0; /* older versions send none */
    if (n >= 12)
        for (int i = 0; i < 8; ++i) theirs |= (uint64_t)b[4 + i] << (8 * i);
    return theirs == m->fingerprint;
}

static void send_note(const NetMeet* m, const NetTransport* t, int which, int have) {
    uint8_t b[PACKET_MAX];
    const size_t n = m->note_size[which - 1];
    memcpy(b, "NTMX", 4);
    b[4] = (uint8_t)which;
    b[5] = (uint8_t)have;
    b[6] = (uint8_t)n;
    b[7] = (uint8_t)(n >> 8);
    memcpy(b + 8, m->note[which - 1], n);
    t->send(t->self, b, 8 + n);
}

MeetStatus meet_poll(NetMeet* m, const NetTransport* t, uint64_t now_ms) {
    uint8_t b[PACKET_MAX];
    int answer = 0;
    for (int r; (r = t->recv(t->self, b, sizeof b)) > 0;) {
        const size_t n = (size_t)r;
        if (n < 4) continue;
        if (memcmp(b, "NTMH", 4) == 0 && m->host) {
            greet(m, t, "NTMA"); /* also when it missed the first answer */
            if (m->at) continue;
            return same_game(m, b, n) ? MEET_DONE : MEET_OTHER_GAME;
        }
        if (memcmp(b, "NTMA", 4) == 0 && !m->host && !m->at) return same_game(m, b, n) ? MEET_DONE : MEET_OTHER_GAME;
        if (memcmp(b, "NTM1", 4) == 0 && m->at) m->they_have_ours = 1; /* it is playing already */
        if (memcmp(b, "NTMX", 4) != 0 || n < 8 || !m->at) continue;
        const int which = b[4];
        const size_t size = (size_t)b[6] | (size_t)b[7] << 8;
        if (which < 1 || which > MEET_NOTES || size > MEET_NOTE_MAX || n != 8 + size) continue;
        if (which < m->at) {
            send_note(m, t, which, 1);
        } else if (which > m->at) {
            m->they_have_ours = 1; /* they went on, so they have it */
        } else {
            if (!m->have_theirs) memcpy(m->theirs, b + 8, size), m->their_size = size, answer = 1;
            m->have_theirs = 1;
            if (b[5]) m->they_have_ours = 1;
        }
    }
    if (m->at && m->have_theirs && m->they_have_ours) {
        send_note(m, t, m->at, 1);
        return MEET_DONE;
    }
    if (m->timeout && now_ms - m->started > m->timeout) return MEET_LOST;
    if (answer || !m->sent || now_ms - m->last_send >= MEET_RESEND_MS) {
        if (m->at) send_note(m, t, m->at, m->have_theirs);
        else if (!m->host) greet(m, t, "NTMH");
        m->last_send = now_ms;
        m->sent = 1;
    }
    return MEET_WAITING;
}
