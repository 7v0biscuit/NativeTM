// nativetm-server: started with nothing else, it needs no setting up. It uses
// server.conf in the current folder, writing one if needed.
//   --config FILE    settings somewhere else
//   --port N         instead of the settings' port
//   --outside HOST:PORT[,HOST:PORT]  check that players can connect there
//                    (releases check the address they were built with)
//   --expect-key HEX, --now UNIX_SECONDS  for the tests
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <string>
#include <thread>

#include "config.h"
#include "home.h"
#include "server.h"
#include "store.h"
#include "unlocks.h"

extern "C" {
#include "cli.h"
#include "session.h"
}

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Reads the server's secret key, making one on first run.
static bool load_key(const std::string& path, uint8_t secret[32], std::string& err) {
    if (read_key(path, secret)) return true;
    if (std::ifstream(path)) {
        err = path + " doesn't hold a key";
        return false;
    }
    uint8_t seed[32], pub[32];
    if (on_random(seed, sizeof seed) != 0) {
        err = "no random numbers from the operating system";
        return false;
    }
    on_keypair(secret, pub, seed);
    std::ofstream o(path, std::ios::trunc);
    o << to_hex(secret, 32) << "\n";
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

// Started by a double-click, the window would close before anyone could read why.
static int failed(const std::string& why) {
    std::fprintf(stderr, "[server] %s\n", why.c_str());
#ifdef _WIN32
    DWORD ids[2];
    if (GetConsoleProcessList(ids, 2) == 1) {
        std::fprintf(stderr, "Press Enter to close this window.\n");
        std::getchar();
    }
#endif
    return 1;
}

// Tries to reach this server the way players do, and says when that changes.
static void watch_from_outside(std::string addresses, std::string key, int port) {
    int was = -1;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(was < 0 ? 1 : was ? 600 : 60));
        const int now = online_server_reach(addresses.empty() ? nullptr : addresses.c_str(), key.c_str());
        if (now != was) {
            if (now) {
                std::printf("[server] players can connect\n");
            } else {
                std::printf("[server] players can't connect yet. Open playit.gg on this machine; its UDP tunnel has to\n"
                            "[server] lead to 127.0.0.1, port %d. This checks again every minute\n", port);
            }
            std::fflush(stdout);
        }
        was = now;
    }
}

int main(int argc, char** argv) {
    std::string config_path, outside, expect = online_built_in_key();
    int64_t fixed_now = 0;
    int port = 0;
    for (int i = 1; i < argc; ++i) {
        const bool more = i + 1 < argc;
        if (std::strcmp(argv[i], "--config") == 0 && more) config_path = argv[++i];
        else if (std::strcmp(argv[i], "--now") == 0 && more) fixed_now = std::atoll(argv[++i]);
        else if (std::strcmp(argv[i], "--port") == 0 && more) port = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--outside") == 0 && more) outside = argv[++i];
        else if (std::strcmp(argv[i], "--expect-key") == 0 && more) expect = argv[++i];
        else {
            std::fprintf(stderr, "usage: nativetm-server [--config FILE] [--port N] [--outside HOST:PORT]\n");
            return 2;
        }
    }
    Config config;
    std::string err;
    if (config_path.empty()) {
        // Players' copies only talk to the server that has the key they were
        // built for. A new download started on its own looks for it.
        uint8_t mine[32];
        if (!expect.empty() && !(read_key(kKeyFile, mine) && public_key(mine) == expect)) {
            const std::string folder = find_server_folder(".", expect);
            std::error_code ec;
            if (!folder.empty()) std::filesystem::current_path(folder, ec);
            if (!folder.empty() && !ec) std::printf("[server] carrying on with the server in %s\n", folder.c_str());
        }
        config_path = "server.conf";
        if (!std::ifstream(config_path)) {
            std::ofstream o(config_path);
            o << default_config_text();
            if (!o.flush()) return failed("cannot write " + config_path);
        }
    }
    if (!load_config(config_path, config, err)) return failed(err);
    if (port) config.port = port;
    uint8_t secret[32];
    if (!load_key(config.key, secret, err)) return failed(err);
    const std::string pub = public_key(secret);
    if (!config.unlocks.empty() && !load_unlocks(config.unlocks, err)) return failed(err);
    Store store;
    if (!store.load(config.data, err)) return failed(err);
    Social social;
    if (!social.load(config.data, err)) return failed(err);
    Server server(config, store, social, secret, fixed_now);
    if (!server.open(err))
        return failed("can't use UDP port " + std::to_string(config.port) + ": the server is probably already running (" + err + ")");
    std::printf("[server] public key %s\n", pub.c_str());
    if (!config.sign_up && config.discord_client_id.empty() && config.github_client_id.empty())
        std::printf("[server] nobody can sign in: %s has sign_up off and no Discord or GitHub app\n", config_path.c_str());
    std::printf("[server] ready on UDP port %d\n", config.port);
    const bool known = expect.empty() || pub == expect;
    if (!known)
        std::printf("[server] NativeTM downloads look for a server with another key. Copy nativetm-server.key and\n"
                    "[server] nativetm-server.dat from your earlier server's folder to this one, then start it again\n");
    std::fflush(stdout);
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    if (known && (!outside.empty() || online_server_built_in())) std::thread(watch_from_outside, outside, pub, config.port).detach();
    server.run(&g_stop);
    std::printf("[server] stopped\n");
    std::fflush(stdout);
    std::_Exit(0);  // everything is saved; the check from outside may be waiting for an answer
}
