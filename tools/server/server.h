// nativetm-server's main loop: one UDP socket, one encrypted session per
// player, requests answered as they arrive.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "config.h"
#include "lobby.h"
#include "store.h"

extern "C" {
#include "request.h"
#include "udp.h"
}

class Server {
public:
    // fixed_now: 0 for the real clock, else the Unix time it starts at (tests).
    Server(const Config& c, Store& store, const uint8_t secret[32], int64_t fixed_now);
    ~Server();
    bool open(std::string& err);
    void step();  // reads and answers everything waiting, then returns
    void run();   // step() forever

    int64_t now_s() const;
    uint64_t now_ms() const;

    struct Client {
        Server* server;
        UdpSocket* sock;
        UdpAddr addr;
        OnPeer* peer = nullptr;
        NetTransport t;
        uint64_t account = 0;  // 0 until signed in
        std::string token;     // the token this session signed in with
        std::string pending_provider, pending_user;  // a new sign-in waiting for a name
        uint64_t opened_ms = 0;
    };

private:
    void datagram(const UdpAddr& from, const uint8_t* p, size_t n);
    void handle(Client& c, const OnMsg& req);
    void reply_error(Client& c, const OnMsg& req, const std::string& why);
    void hello(Client& c, const OnMsg& req);
    void sign_in(Client& c, const OnMsg& req);
    void auth(Client& c, const OnMsg& req);
    void profile_get(Client& c, const OnMsg& req);
    void profile_set(Client& c, const OnMsg& req);
    void sign_out(Client& c, const OnMsg& req);
    void delete_account(Client& c, const OnMsg& req);
    void put_profile(OnMsg& r, Account& a);
    void queue_join(Client& c, const OnMsg& req);
    void queue_leave(Client& c, const OnMsg& req);
    void match_result(Client& c, const OnMsg& req);
    void relay(Client& c, const OnMsg& raw);
    void leaderboard(Client& c, const OnMsg& req);
    void check_season();  // ends seasons that are over
    Client* client_of(uint64_t account);  // the account's newest session
    Account* signed_in(Client& c, const OnMsg& req);  // replies with an error if not
    void save();

    Config config_;
    Store& store_;
    uint8_t secret_[32];
    int64_t fixed_now_;
    uint64_t start_ms_;
    UdpSocket* sock_ = nullptr;
    uint64_t last_season_check_ = 0;
    std::map<uint64_t, std::unique_ptr<Client>> clients_;
    Ranked ranked_;
};
