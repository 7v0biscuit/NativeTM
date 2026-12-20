// Message encoding shared by the launcher and the server.
#include <cstring>

#include "../testing.h"
extern "C" {
#include "wire.h"
}

TEST(fields_round_trip) {
    OnMsg m;
    on_msg_init(&m, 7, 0x01020304u);
    CHECK_EQ(on_put_u32(&m, 1, 0xDEADBEEFu), 0);
    CHECK_EQ(on_put_str(&m, 2, "Road Warden"), 0);
    const uint8_t raw[3] = {9, 8, 7};
    CHECK_EQ(on_put_bytes(&m, 3, raw, 3), 0);
    uint8_t wire[1200];
    size_t n = on_encode(&m, wire, sizeof wire);
    CHECK(n > 0);
    OnMsg d;
    CHECK_EQ(on_decode(wire, n, &d), 0);
    CHECK_EQ(int(d.type), 7);
    CHECK_EQ(d.id, 0x01020304u);
    uint32_t v = 0;
    CHECK(on_get_u32(&d, 1, &v));
    CHECK_EQ(v, 0xDEADBEEFu);
    char s[32];
    CHECK(on_get_str(&d, 2, s, sizeof s));
    CHECK(std::strcmp(s, "Road Warden") == 0);
    uint8_t b[8];
    size_t bn = 0;
    CHECK(on_get_bytes(&d, 3, b, sizeof b, &bn));
    CHECK_EQ(bn, size_t(3));
    CHECK_EQ(int(b[2]), 7);
    CHECK(!on_get_u32(&d, 4, &v));
}

TEST(unknown_tags_are_skipped) {
    OnMsg m;
    on_msg_init(&m, 1, 1);
    on_put_str(&m, 200, "from a newer version");
    on_put_u32(&m, 1, 42);
    uint8_t wire[1200];
    size_t n = on_encode(&m, wire, sizeof wire);
    OnMsg d;
    CHECK_EQ(on_decode(wire, n, &d), 0);
    uint32_t v = 0;
    CHECK(on_get_u32(&d, 1, &v));
    CHECK_EQ(v, 42u);
}

TEST(full_message_refuses_more) {
    OnMsg m;
    on_msg_init(&m, 1, 1);
    static uint8_t big[600];
    CHECK_EQ(on_put_bytes(&m, 1, big, sizeof big), 0);
    CHECK_EQ(on_put_bytes(&m, 2, big, sizeof big), -1);
    uint32_t v;
    CHECK(!on_get_u32(&m, 2, &v));
}

TEST(truncated_input_is_refused) {
    OnMsg m;
    on_msg_init(&m, 3, 9);
    on_put_str(&m, 1, "hello");
    uint8_t wire[1200];
    size_t n = on_encode(&m, wire, sizeof wire);
    OnMsg d;
    CHECK(on_decode(wire, n - 1, &d) != 0);
    CHECK(on_decode(wire, 3, &d) != 0);
    wire[6] = 0xFF;  // first field's length runs past the end
    CHECK(on_decode(wire, n, &d) != 0);
}

TEST(strings_are_cut_to_fit) {
    OnMsg m;
    on_msg_init(&m, 1, 1);
    on_put_str(&m, 1, "a long name");
    char s[5];
    CHECK(!on_get_str(&m, 1, s, sizeof s));  // doesn't fit: refused, not cut
}

int main() { return run_all_tests(); }
