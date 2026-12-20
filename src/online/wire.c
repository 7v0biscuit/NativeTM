#include "wire.h"

#include <string.h>

#define HEADER 5

void on_msg_init(OnMsg* m, uint8_t type, uint32_t id) {
    m->type = type;
    m->id = id;
    m->len = 0;
}

int on_put_bytes(OnMsg* m, uint8_t tag, const uint8_t* p, size_t n) {
    if (n > 0xFFFF || m->len + 3 + n > ON_MSG_MAX) return -1;
    uint8_t* q = m->buf + m->len;
    q[0] = tag;
    q[1] = (uint8_t)n;
    q[2] = (uint8_t)(n >> 8);
    if (n) memcpy(q + 3, p, n);
    m->len += 3 + n;
    return 0;
}

int on_put_u32(OnMsg* m, uint8_t tag, uint32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    return on_put_bytes(m, tag, b, 4);
}

int on_put_str(OnMsg* m, uint8_t tag, const char* s) { return on_put_bytes(m, tag, (const uint8_t*)s, strlen(s)); }

/* Finds the first field with `tag`. */
static const uint8_t* find(const OnMsg* m, uint8_t tag, size_t* n) {
    size_t i = 0;
    while (i + 3 <= m->len) {
        const size_t len = (size_t)m->buf[i + 1] | (size_t)m->buf[i + 2] << 8;
        if (i + 3 + len > m->len) return NULL;
        if (m->buf[i] == tag) {
            *n = len;
            return m->buf + i + 3;
        }
        i += 3 + len;
    }
    return NULL;
}

int on_get_u32(const OnMsg* m, uint8_t tag, uint32_t* out) {
    size_t n;
    const uint8_t* p = find(m, tag, &n);
    if (!p || n != 4) return 0;
    *out = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    return 1;
}

int on_get_str(const OnMsg* m, uint8_t tag, char* out, size_t cap) {
    size_t n;
    const uint8_t* p = find(m, tag, &n);
    if (!p || n + 1 > cap || memchr(p, 0, n)) return 0;
    memcpy(out, p, n);
    out[n] = 0;
    return 1;
}

int on_get_bytes(const OnMsg* m, uint8_t tag, uint8_t* out, size_t cap, size_t* n) {
    size_t len;
    const uint8_t* p = find(m, tag, &len);
    if (!p || len > cap) return 0;
    if (len) memcpy(out, p, len);
    *n = len;
    return 1;
}

size_t on_encode(const OnMsg* m, uint8_t* out, size_t cap) {
    if (HEADER + m->len > cap) return 0;
    out[0] = m->type;
    for (int i = 0; i < 4; ++i) out[1 + i] = (uint8_t)(m->id >> (8 * i));
    memcpy(out + HEADER, m->buf, m->len);
    return HEADER + m->len;
}

int on_decode(const uint8_t* p, size_t n, OnMsg* m) {
    if (n < HEADER || n - HEADER > ON_MSG_MAX) return -1;
    m->type = p[0];
    m->id = (uint32_t)p[1] | (uint32_t)p[2] << 8 | (uint32_t)p[3] << 16 | (uint32_t)p[4] << 24;
    m->len = n - HEADER;
    memcpy(m->buf, p + HEADER, m->len);
    /* Every field must fit exactly. */
    size_t i = 0;
    while (i < m->len) {
        if (i + 3 > m->len) return -1;
        const size_t len = (size_t)m->buf[i + 1] | (size_t)m->buf[i + 2] << 8;
        if (i + 3 + len > m->len) return -1;
        i += 3 + len;
    }
    return 0;
}
