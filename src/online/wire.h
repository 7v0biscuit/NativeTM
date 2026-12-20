/* Messages between the launcher and nativetm-server.

   Encoded: u8 type | u32 request id (little-endian) | fields, each
   u8 tag | u16 length | bytes. Readers skip tags they don't know, so newer
   versions can add fields. */
#ifndef NATIVETM_WIRE_H
#define NATIVETM_WIRE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ON_MSG_MAX 1100

typedef struct OnMsg {
    uint8_t type;
    uint32_t id;
    uint8_t buf[ON_MSG_MAX]; /* the fields */
    size_t len;
} OnMsg;

void on_msg_init(OnMsg* m, uint8_t type, uint32_t id);
/* 0 = added, -1 = the message is full. */
int on_put_u32(OnMsg* m, uint8_t tag, uint32_t v);
int on_put_str(OnMsg* m, uint8_t tag, const char* s);
int on_put_bytes(OnMsg* m, uint8_t tag, const uint8_t* p, size_t n);
/* 1 = found (the first field with that tag). A string or byte field that
   doesn't fit in `cap` counts as not found. */
int on_get_u32(const OnMsg* m, uint8_t tag, uint32_t* out);
int on_get_str(const OnMsg* m, uint8_t tag, char* out, size_t cap);
int on_get_bytes(const OnMsg* m, uint8_t tag, uint8_t* out, size_t cap, size_t* n);
/* Bytes written, or 0 if it doesn't fit. */
size_t on_encode(const OnMsg* m, uint8_t* out, size_t cap);
/* 0 = ok; -1 = malformed. */
int on_decode(const uint8_t* p, size_t n, OnMsg* m);

#ifdef __cplusplus
}
#endif
#endif
