// UDP sockets on localhost.
#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include "../testing.h"
extern "C" {
#include "udp.h"
}

namespace {

// Waits up to a second for a packet.
int recv_wait(UdpSocket* s, uint8_t* buf, size_t cap) {
    for (int i = 0; i < 200; ++i) {
        const int n = udp_recv(s, buf, cap);
        if (n != 0) return n;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return 0;
}

}  // namespace

TEST(two_sockets_talk_on_localhost) {
    char err[256] = "";
    UdpSocket* host = udp_open(0, err, sizeof err);
    CHECK(host != nullptr);
    UdpSocket* join = udp_open(0, err, sizeof err);
    CHECK(join != nullptr);
    CHECK(udp_local_port(host) != 0);
    CHECK_EQ(udp_set_peer(join, "127.0.0.1", udp_local_port(host), err, sizeof err), 0);
    CHECK_EQ(udp_send(join, reinterpret_cast<const uint8_t*>("hi"), 2), 2);
    uint8_t buf[64];
    CHECK_EQ(recv_wait(host, buf, sizeof buf), 2);
    CHECK(std::memcmp(buf, "hi", 2) == 0);
    CHECK_EQ(udp_send(host, reinterpret_cast<const uint8_t*>("yo!"), 3), 3);
    CHECK_EQ(recv_wait(join, buf, sizeof buf), 3);
    CHECK(std::memcmp(buf, "yo!", 3) == 0);
    udp_close(join);
    udp_close(host);
}

TEST(opening_a_port_in_use_fails) {
    char err[256] = "";
    UdpSocket* a = udp_open(0, err, sizeof err);
    CHECK(a != nullptr);
    err[0] = 0;
    UdpSocket* b = udp_open(udp_local_port(a), err, sizeof err);
    CHECK(b == nullptr);
    CHECK(std::strlen(err) > 0);
    udp_close(a);
}

TEST(packets_from_strangers_are_ignored) {
    char err[256] = "";
    UdpSocket* host = udp_open(0, err, sizeof err);
    UdpSocket* join = udp_open(0, err, sizeof err);
    UdpSocket* other = udp_open(0, err, sizeof err);
    CHECK_EQ(udp_set_peer(join, "127.0.0.1", udp_local_port(host), err, sizeof err), 0);
    CHECK_EQ(udp_set_peer(other, "127.0.0.1", udp_local_port(host), err, sizeof err), 0);
    uint8_t buf[64];
    udp_send(join, reinterpret_cast<const uint8_t*>("a"), 1);
    CHECK_EQ(recv_wait(host, buf, sizeof buf), 1);
    udp_send(other, reinterpret_cast<const uint8_t*>("b"), 1);
    udp_send(join, reinterpret_cast<const uint8_t*>("c"), 1);
    CHECK_EQ(recv_wait(host, buf, sizeof buf), 1);
    CHECK_EQ(int(buf[0]), int('c'));
    CHECK_EQ(udp_recv(host, buf, sizeof buf), 0);
    udp_close(other);
    udp_close(join);
    udp_close(host);
}

TEST(unknown_host_is_an_error) {
    char err[256] = "";
    UdpSocket* s = udp_open(0, err, sizeof err);
    CHECK(s != nullptr);
    CHECK(udp_set_peer(s, "no-such-host.invalid", 47631, err, sizeof err) != 0);
    CHECK(std::strlen(err) > 0);
    udp_close(s);
}

TEST(transport_wraps_the_socket) {
    char err[256] = "";
    UdpSocket* host = udp_open(0, err, sizeof err);
    UdpSocket* join = udp_open(0, err, sizeof err);
    udp_set_peer(join, "127.0.0.1", udp_local_port(host), err, sizeof err);
    NetTransport tj = udp_transport(join), th = udp_transport(host);
    CHECK_EQ(tj.send(tj.self, reinterpret_cast<const uint8_t*>("xy"), 2), 2);
    uint8_t buf[8];
    int n = 0;
    for (int i = 0; i < 200 && n == 0; ++i) {
        n = th.recv(th.self, buf, sizeof buf);
        if (n == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK_EQ(n, 2);
    udp_close(join);
    udp_close(host);
}

int main() { return run_all_tests(); }
