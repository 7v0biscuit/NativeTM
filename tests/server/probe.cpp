// A tiny client for the server tests: online_probe HOST:PORT KEYHEX COMMAND
#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
#include "protocol.h"
#include "request.h"
#include "udp.h"
}

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: online_probe HOST:PORT KEYHEX hello\n");
        return 2;
    }
    std::string hp = argv[1];
    const size_t colon = hp.rfind(':');
    const std::string host = hp.substr(0, colon);
    const int port = std::atoi(hp.c_str() + colon + 1);
    uint8_t key[32];
    for (int i = 0; i < 32; ++i) {
        unsigned v = 0;
        std::sscanf(argv[2] + 2 * i, "%2x", &v);
        key[i] = uint8_t(v);
    }
    char err[256];
    UdpSocket* s = udp_open(0, err, sizeof err);
    if (!s || udp_set_peer(s, host.c_str(), uint16_t(port), err, sizeof err) != 0) {
        std::fprintf(stderr, "%s\n", err);
        return 1;
    }
    NetTransport t = udp_transport(s);
    OnClient* c = on_client_new(&t, key);
    OnMsg req, reply;
    if (std::strcmp(argv[3], "hello") == 0) {
        on_msg_init(&req, ON_HELLO, 0);
        if (on_request(c, &req, &reply, net_now_ms, net_sleep_ms) != 0) {
            std::fprintf(stderr, "no answer from the server\n");
            return 1;
        }
        uint32_t season = 0;
        char games[256] = "";
        on_get_u32(&reply, ON_F_SEASON, &season);
        on_get_str(&reply, ON_F_GAMES, games, sizeof games);
        std::printf("season %u\nranked %s\n", season, games);
    }
    on_client_free(c);
    udp_close(s);
    return 0;
}
