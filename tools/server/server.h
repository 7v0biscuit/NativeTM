// nativetm-server's main loop: one UDP socket, one encrypted session per
// player, requests answered as they arrive.
#pragma once

#include <csignal>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "config.h"
#include "lobby.h"
#include "social.h"
#include "store.h"

extern "C" {
#include "request.h"
#include "udp.h"
}

class Server {
public:
    // fixed_now: 0 for the real clock, else the Unix time it starts at (tests).
    Server(const Config& c, Store& store, Social& social, const uint8_t secret[32], int64_t fixed_now);
    ~Server();
    bool open(std::string& err);
    void step();  // reads and answers everything waiting, then returns
    // step() until *stop, then saves what isn't saved yet.
    void run(const volatile std::sig_atomic_t* stop);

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
        int sign_ups = 0;  // accounts this session made
        uint64_t opened_ms = 0;
        bool playing = false;   // this session is a match client: lobby events go to it
        bool watching = false;  // this session is a menu left open: ON_EV_PEOPLE goes to it
        // How many more things it may ask others for just now (messages,
        // requests, invites, searches); they come back over time.
        double tokens = 20;
        uint64_t tokens_ms = 0;
        struct Upload {
            std::string hash;
            std::vector<uint8_t> bytes;
            std::vector<bool> have;
            size_t missing = 0;
        };
        std::unique_ptr<Upload> upload;
        std::shared_ptr<const std::vector<uint8_t>> picture;  // the one it is fetching
        uint64_t picture_ms = 0;
        uint64_t parts_ms = 0;  // when it was last sent parts, and how many this second
        int parts = 0;
    };

private:
    void datagram(const UdpAddr& from, const uint8_t* p, size_t n);
    void handle(Client& c, const OnMsg& req);
    void reply_error(Client& c, const OnMsg& req, const std::string& why);
    void hello(Client& c, const OnMsg& req);
    void sign_in(Client& c, const OnMsg& req);
    // Signs the session in as `a` and answers with its token and profile.
    void let_in(Client& c, const OnMsg& req, Account& a, const std::string& recovery);
    void auth(Client& c, const OnMsg& req);
    void profile_get(Client& c, const OnMsg& req);
    void profile_set(Client& c, const OnMsg& req);
    void sign_out(Client& c, const OnMsg& req);
    void delete_account(Client& c, const OnMsg& req);
    void put_profile(OnMsg& r, Account& a, bool own);  // own: with what only they see
    void queue_join(Client& c, const OnMsg& req);
    void queue_leave(Client& c, const OnMsg& req);
    void match_result(Client& c, const OnMsg& req);
    void relay(Client& c, const OnMsg& raw);
    void leaderboard(Client& c, const OnMsg& req);

    // accounts.cpp: accounts with a name and a password
    void sign_up(Client& c, const OnMsg& req);
    void name_sign_in(Client& c, const OnMsg& req);
    void recover(Client& c, const OnMsg& req);
    bool may_try(uint64_t account);  // false: too many wrong passwords just now

    // people.cpp: friends, messages, pictures and invites
    void watch(Client& c, const OnMsg& req);
    void find(Client& c, const OnMsg& req);
    void people(Client& c, const OnMsg& req);
    void tie(Client& c, const OnMsg& req);
    void talk(Client& c, const OnMsg& req);
    void say(Client& c, const OnMsg& req);
    void picture_put(Client& c, const OnMsg& req);
    void picture_done(Client& c, const OnMsg& req);
    void picture_clear(Client& c, const OnMsg& req);
    void picture_get(Client& c, const OnMsg& req);
    void picture_part(Client& c, const uint8_t* part, size_t n);
    void picture_want(Client& c, const uint8_t* want, size_t n);
    void invite(Client& c, const OnMsg& req);
    void invite_answer(Client& c, const OnMsg& req);
    void end_invite(uint64_t from, const std::string& tell_them, bool tell_invited);
    void check_invites();
    void went_away(uint64_t account);  // a menu closed
    std::string person_row(uint64_t me, Account& them);
    // Tells every menu the account has open.
    void tell(uint64_t account, const char* action, const std::string& name, const std::string& text = "");
    void tell_friends(uint64_t account);  // that something about it changed
    bool online(uint64_t account);
    bool spend(Client& c, const OnMsg& req, double cost = 1);  // false: replied "slow down"
    Account* named(Client& c, const OnMsg& req);  // the player ON_F_NAME says, or an error reply
    bool banned(const Account& a) const;

    void check_season();  // ends seasons that are over
    Client* client_of(uint64_t account);  // its newest session, a match client before a menu
    Account* signed_in(Client& c, const OnMsg& req);  // replies with an error if not
    void save();

    Config config_;
    Store& store_;
    Social& social_;
    struct Invite {
        uint64_t to;
        std::string build;
        std::vector<PoolGame> pool;
        uint64_t since;
    };
    std::map<uint64_t, Invite> invites_;  // by who asked
    std::map<uint64_t, std::deque<int64_t>> wrong_tries_;  // by account
    std::deque<int64_t> sign_ups_;                         // when accounts were made
    uint64_t last_flush_ = 0;
    uint8_t secret_[32];
    int64_t fixed_now_;
    uint64_t start_ms_;
    UdpSocket* sock_ = nullptr;
    uint64_t last_season_check_ = 0;
    std::map<uint64_t, std::unique_ptr<Client>> clients_;
    Ranked ranked_;
};
