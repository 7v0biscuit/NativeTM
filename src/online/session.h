/* Encrypted sessions between the launcher and nativetm-server.

   The client makes a fresh X25519 key and agrees a shared secret with the
   server's fixed public key; BLAKE2b turns it into one key per direction.
   Every datagram after that is sealed with XChaCha20-Poly1305:
     "NTS1" | u64 counter | ciphertext | 16-byte tag
   A counter at or below the last one accepted is refused, so recorded
   datagrams can't be replayed. The opening datagram is
     "NTO1" | client public key (32) | a sealed datagram holding "helo". */
#ifndef NATIVETM_SESSION_H
#define NATIVETM_SESSION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ON_SEAL_OVERHEAD (4 + 8 + 16)

typedef struct OnSession OnSession;

/* A key pair from 32 random bytes. */
void on_keypair(uint8_t secret[32], uint8_t public_key[32], const uint8_t seed[32]);
/* Fills buf with random bytes from the operating system. 0 = ok. */
int on_random(uint8_t* buf, size_t n);
/* Client: *n holds out's size and receives the opening datagram's length. */
OnSession* on_client_open(const uint8_t server_public[32], uint8_t* out, size_t* n);
/* Server: NULL unless `in` is an opening datagram made for this key. */
OnSession* on_server_accept(const uint8_t server_secret[32], const uint8_t* in, size_t n);
/* Bytes written, 0 if out is too small. */
size_t on_seal(OnSession* s, const uint8_t* plain, size_t n, uint8_t* out, size_t cap);
/* Plain bytes, or -1 if it's forged, replayed or malformed. */
int on_open(OnSession* s, const uint8_t* in, size_t n, uint8_t* plain, size_t cap);
void on_session_free(OnSession* s);

#ifdef __cplusplus
}
#endif
#endif
