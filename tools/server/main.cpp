// nativetm-server [--config FILE] [--now UNIX_SECONDS]
// Without --config it uses server.conf in the current folder, writing one if needed.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include "config.h"
#include "server.h"
#include "store.h"
#include "unlocks.h"

extern "C" {
#include "session.h"
}

static std::string hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

static bool unhex(const std::string& s, uint8_t* out, size_t n) {
    if (s.size() < n * 2) return false;
    for (size_t i = 0; i < n; ++i) {
        unsigned v;
        if (std::sscanf(s.c_str() + 2 * i, "%2x", &v) != 1) return false;
        out[i] = uint8_t(v);
    }
    return true;
}

// Reads the server's secret key, making one on first run.
static bool load_key(const std::string& path, uint8_t secret[32], std::string& err) {
    std::ifstream f(path);
    std::string line;
    if (f && std::getline(f, line)) {
        if (!unhex(line, secret, 32)) {
            err = path + " doesn't hold a key";
            return false;
        }
        return true;
    }
    uint8_t seed[32], pub[32];
    if (on_random(seed, sizeof seed) != 0) {
        err = "no random numbers from the operating system";
        return false;
    }
    on_keypair(secret, pub, seed);
    std::ofstream o(path, std::ios::trunc);
    o << hex(secret, 32) << "\n";
    if (!o) {
        err = "cannot write " + path;
        return false;
    }
    std::printf("[server] made a new key in %s (keep it private and backed up)\n", path.c_str());
    return true;
}

// Told to stop (Ctrl+C, or by the system): everything is saved first.
static volatile std::sig_atomic_t g_stop = 0;
static void stop(int) { g_stop = 1; }

int main(int argc, char** argv) {
    std::string config_path;
    int64_t fixed_now = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc) config_path = argv[++i];
        else if (std::strcmp(argv[i], "--now") == 0 && i + 1 < argc) fixed_now = std::atoll(argv[++i]);
        else {
            std::fprintf(stderr, "usage: nativetm-server [--config FILE] [--now UNIX_SECONDS]\n");
            return 2;
        }
    }
    Config config;
    std::string err;
    if (config_path.empty()) {
        config_path = "server.conf";
        if (!std::ifstream(config_path)) {
            std::ofstream o(config_path);
            o << default_config_text();
            if (!o.flush()) {
                std::fprintf(stderr, "[server] cannot write %s\n", config_path.c_str());
                return 1;
            }
            std::printf("[server] wrote %s: fill in a sign-in app there, then restart the server\n",
                        config_path.c_str());
        }
    }
    if (!load_config(config_path, config, err)) {
        std::fprintf(stderr, "[server] %s\n", err.c_str());
        return 1;
    }
    uint8_t secret[32], pub[32];
    if (!load_key(config.key, secret, err)) {
        std::fprintf(stderr, "[server] %s\n", err.c_str());
        return 1;
    }
    uint8_t seed[32];
    std::memcpy(seed, secret, 32);
    on_keypair(secret, pub, seed);
    if (!config.unlocks.empty() && !load_unlocks(config.unlocks, err)) {
        std::fprintf(stderr, "[server] %s\n", err.c_str());
        return 1;
    }
    Store store;
    if (!store.load(config.data, err)) {
        std::fprintf(stderr, "[server] %s\n", err.c_str());
        return 1;
    }
    Social social;
    if (!social.load(config.data, err)) {
        std::fprintf(stderr, "[server] %s\n", err.c_str());
        return 1;
    }
    Server server(config, store, social, secret, fixed_now);
    if (!server.open(err)) {
        std::fprintf(stderr, "[server] %s\n", err.c_str());
        return 1;
    }
    std::printf("[server] public key %s\n", hex(pub, 32).c_str());
    if (config.discord_client_id.empty() && config.github_client_id.empty())
        std::printf("[server] nobody can sign in yet: %s has no Discord or GitHub app\n", config_path.c_str());
    std::printf("[server] ready on UDP port %d\n", config.port);
    std::fflush(stdout);
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    server.run(&g_stop);
    std::printf("[server] stopped\n");
}
