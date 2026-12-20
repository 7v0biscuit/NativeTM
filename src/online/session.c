#include "session.h"

#include <stdlib.h>
#include <string.h>

#include "monocypher.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <stdio.h>
#endif

struct OnSession {
    uint8_t tx[32], rx[32];
    uint64_t tx_count, rx_last;
};

int on_random(uint8_t* buf, size_t n) {
#ifdef _WIN32
    return BCryptGenRandom(NULL, buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? 0 : -1;
#else
    FILE* f = fopen("/dev/urandom", "rb");
    if (!f) return -1;
    size_t got = fread(buf, 1, n, f);
    fclose(f);
    return got == n ? 0 : -1;
#endif
}

void on_keypair(uint8_t secret[32], uint8_t public_key[32], const uint8_t seed[32]) {
    memcpy(secret, seed, 32);
    crypto_x25519_public_key(public_key, secret);
}

/* One key per direction from the shared secret and both public keys. */
static void derive(OnSession* s, const uint8_t shared[32], const uint8_t client_pub[32], const uint8_t server_pub[32],
                   int is_client) {
    uint8_t in[96], out[64];
    memcpy(in, shared, 32);
    memcpy(in + 32, client_pub, 32);
    memcpy(in + 64, server_pub, 32);
    crypto_blake2b(out, 64, in, sizeof in);
    memcpy(is_client ? s->tx : s->rx, out, 32);      /* client to server */
    memcpy(is_client ? s->rx : s->tx, out + 32, 32); /* server to client */
    crypto_wipe(in, sizeof in);
    crypto_wipe(out, sizeof out);
}

static void nonce_for(uint64_t count, uint8_t nonce[24]) {
    memset(nonce, 0, 24);
    for (int i = 0; i < 8; ++i) nonce[i] = (uint8_t)(count >> (8 * i));
}

size_t on_seal(OnSession* s, const uint8_t* plain, size_t n, uint8_t* out, size_t cap) {
    if (n + ON_SEAL_OVERHEAD > cap) return 0;
    const uint64_t count = ++s->tx_count;
    memcpy(out, "NTS1", 4);
    for (int i = 0; i < 8; ++i) out[4 + i] = (uint8_t)(count >> (8 * i));
    uint8_t nonce[24];
    nonce_for(count, nonce);
    crypto_aead_lock(out + 12, out + 12 + n, s->tx, nonce, out, 12, plain, n);
    return n + ON_SEAL_OVERHEAD;
}

int on_open(OnSession* s, const uint8_t* in, size_t n, uint8_t* plain, size_t cap) {
    if (n < ON_SEAL_OVERHEAD || memcmp(in, "NTS1", 4) != 0) return -1;
    const size_t len = n - ON_SEAL_OVERHEAD;
    if (len > cap) return -1;
    uint64_t count = 0;
    for (int i = 0; i < 8; ++i) count |= (uint64_t)in[4 + i] << (8 * i);
    if (count <= s->rx_last) return -1;
    uint8_t nonce[24];
    nonce_for(count, nonce);
    if (crypto_aead_unlock(plain, in + 12 + len, s->rx, nonce, in, 12, in + 12, len) != 0) return -1;
    s->rx_last = count;
    return (int)len;
}

OnSession* on_client_open(const uint8_t server_public[32], uint8_t* out, size_t* n) {
    uint8_t secret[32], pub[32], shared[32];
    if (*n < 36 + 4 + ON_SEAL_OVERHEAD || on_random(secret, 32) != 0) return NULL;
    OnSession* s = (OnSession*)calloc(1, sizeof *s);
    if (!s) return NULL;
    crypto_x25519_public_key(pub, secret);
    crypto_x25519(shared, secret, server_public);
    derive(s, shared, pub, server_public, 1);
    crypto_wipe(secret, sizeof secret);
    crypto_wipe(shared, sizeof shared);
    memcpy(out, "NTO1", 4);
    memcpy(out + 4, pub, 32);
    *n = 36 + on_seal(s, (const uint8_t*)"helo", 4, out + 36, *n - 36);
    return s;
}

OnSession* on_server_accept(const uint8_t server_secret[32], const uint8_t* in, size_t n) {
    if (n != 36 + 4 + ON_SEAL_OVERHEAD || memcmp(in, "NTO1", 4) != 0) return NULL;
    uint8_t server_pub[32], shared[32];
    crypto_x25519_public_key(server_pub, server_secret);
    crypto_x25519(shared, server_secret, in + 4);
    OnSession* s = (OnSession*)calloc(1, sizeof *s);
    if (!s) return NULL;
    derive(s, shared, in + 4, server_pub, 0);
    crypto_wipe(shared, sizeof shared);
    uint8_t hello[4];
    if (on_open(s, in + 36, n - 36, hello, sizeof hello) != 4 || memcmp(hello, "helo", 4) != 0) {
        on_session_free(s);
        return NULL;
    }
    return s;
}

void on_session_free(OnSession* s) {
    if (!s) return;
    crypto_wipe(s, sizeof *s);
    free(s);
}
