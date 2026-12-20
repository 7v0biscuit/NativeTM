// The encrypted session between the launcher and the server.
#include <algorithm>
#include <cstring>

#include "../testing.h"
extern "C" {
#include "session.h"
}

namespace {

struct Keys {
    uint8_t secret[32], pub[32];
    explicit Keys(uint8_t s) {
        uint8_t seed[32];
        std::memset(seed, s, sizeof seed);
        on_keypair(secret, pub, seed);
    }
};

}  // namespace

TEST(client_and_server_agree) {
    Keys server(1);
    uint8_t open[256];
    size_t n = sizeof open;
    OnSession* c = on_client_open(server.pub, open, &n);
    CHECK(c != nullptr);
    OnSession* s = on_server_accept(server.secret, open, n);
    CHECK(s != nullptr);
    uint8_t sealed[256], plain[256];
    size_t sn = on_seal(c, reinterpret_cast<const uint8_t*>("queue me"), 8, sealed, sizeof sealed);
    CHECK(sn > 8);
    const char* word = "queue me";
    CHECK(std::search(sealed, sealed + sn, word, word + 8) == sealed + sn);  // not readable on the wire
    CHECK_EQ(on_open(s, sealed, sn, plain, sizeof plain), 8);
    CHECK(std::memcmp(plain, "queue me", 8) == 0);
    sn = on_seal(s, reinterpret_cast<const uint8_t*>("ok"), 2, sealed, sizeof sealed);
    CHECK_EQ(on_open(c, sealed, sn, plain, sizeof plain), 2);
    on_session_free(c);
    on_session_free(s);
}

TEST(tampered_byte_is_refused) {
    Keys server(2);
    uint8_t open[256], sealed[256], plain[256];
    size_t n = sizeof open;
    OnSession* c = on_client_open(server.pub, open, &n);
    OnSession* s = on_server_accept(server.secret, open, n);
    size_t sn = on_seal(c, reinterpret_cast<const uint8_t*>("rating"), 6, sealed, sizeof sealed);
    sealed[sn - 20] ^= 1;
    CHECK_EQ(on_open(s, sealed, sn, plain, sizeof plain), -1);
    on_session_free(c);
    on_session_free(s);
}

TEST(replayed_datagram_is_refused) {
    Keys server(3);
    uint8_t open[256], a[256], b[256], plain[256];
    size_t n = sizeof open;
    OnSession* c = on_client_open(server.pub, open, &n);
    OnSession* s = on_server_accept(server.secret, open, n);
    size_t an = on_seal(c, reinterpret_cast<const uint8_t*>("one"), 3, a, sizeof a);
    size_t bn = on_seal(c, reinterpret_cast<const uint8_t*>("two"), 3, b, sizeof b);
    CHECK_EQ(on_open(s, b, bn, plain, sizeof plain), 3);
    CHECK_EQ(on_open(s, b, bn, plain, sizeof plain), -1);  // the same one again
    CHECK_EQ(on_open(s, a, an, plain, sizeof plain), -1);  // an older one
    on_session_free(c);
    on_session_free(s);
}

TEST(wrong_server_key_cannot_open) {
    Keys server(4), other(5);
    uint8_t open[256];
    size_t n = sizeof open;
    OnSession* c = on_client_open(other.pub, open, &n);
    CHECK(on_server_accept(server.secret, open, n) == nullptr);
    on_session_free(c);
}

TEST(each_session_has_its_own_keys) {
    Keys server(6);
    uint8_t o1[256], o2[256], sealed[256], plain[256];
    size_t n1 = sizeof o1, n2 = sizeof o2;
    OnSession* c1 = on_client_open(server.pub, o1, &n1);
    OnSession* c2 = on_client_open(server.pub, o2, &n2);
    OnSession* s2 = on_server_accept(server.secret, o2, n2);
    size_t sn = on_seal(c1, reinterpret_cast<const uint8_t*>("x"), 1, sealed, sizeof sealed);
    CHECK_EQ(on_open(s2, sealed, sn, plain, sizeof plain), -1);
    on_session_free(c1);
    on_session_free(c2);
    on_session_free(s2);
}

int main() { return run_all_tests(); }
