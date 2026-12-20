#include "server.h"

#include <cstdio>
#include <cstring>
#include <ctime>

#include "rank.h"

extern "C" {
#include "protocol.h"
}

static uint64_t addr_key(const UdpAddr& a) { return (uint64_t)a.ip << 16 | a.port; }

static int client_send(void* self, const uint8_t* data, size_t size) {
    Server::Client* c = static_cast<Server::Client*>(self);
    return udp_send_to(c->sock, &c->addr, data, size);
}

static int client_recv(void*, uint8_t*, size_t) { return 0; }  // the server reads the socket itself

Server::Server(const Config& c, Store& store, const uint8_t secret[32], int64_t fixed_now)
    : config_(c), store_(store), fixed_now_(fixed_now), start_ms_(net_now_ms()) {
    std::memcpy(secret_, secret, 32);
}

Server::~Server() {
    for (auto& [k, c] : clients_) on_peer_free(c->peer);
    udp_close(sock_);
}

int64_t Server::now_s() const {
    if (fixed_now_) return fixed_now_ + int64_t((net_now_ms() - start_ms_) / 1000);
    return int64_t(time(nullptr));
}

uint64_t Server::now_ms() const { return net_now_ms(); }

bool Server::open(std::string& err) {
    char e[256];
    sock_ = udp_open(uint16_t(config_.port), e, sizeof e);
    if (!sock_) {
        err = e;
        return false;
    }
    if (store_.season == 0) store_.season = season_of(now_s());
    return true;
}

void Server::save() {
    std::string err;
    if (!store_.save(err)) std::fprintf(stderr, "[server] %s\n", err.c_str());
}

void Server::reply_error(Client& c, const OnMsg& req, const std::string& why) {
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_str(&r, ON_F_ERROR, why.c_str());
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::hello(Client& c, const OnMsg& req) {
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_u32(&r, ON_F_VERSION, ON_PROTOCOL_VERSION);
    on_put_u32(&r, ON_F_SEASON, uint32_t(season_of(now_s())));
    std::string games;
    for (const std::string& g : config_.ranked_games) games += (games.empty() ? "" : ",") + g;
    on_put_str(&r, ON_F_GAMES, games.c_str());
    on_put_str(&r, ON_F_DISCORD, config_.discord_client_id.c_str());
    on_put_str(&r, ON_F_GITHUB, config_.github_client_id.c_str());
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::handle(Client& c, const OnMsg& req) {
    switch (req.type) {
        case ON_HELLO: hello(c, req); break;
        default: reply_error(c, req, "this server doesn't know that request"); break;
    }
}

void Server::datagram(const UdpAddr& from, const uint8_t* p, size_t n) {
    const uint64_t k = addr_key(from);
    auto it = clients_.find(k);
    const bool opening = n >= 4 && std::memcmp(p, "NTO1", 4) == 0;
    if (opening && (it == clients_.end() || !on_peer_same_opening(it->second->peer, p, n))) {
        OnPeer* peer = on_peer_accept(secret_, p, n);
        if (!peer) return;  // made for another server's key, or garbage
        auto c = std::make_unique<Client>();
        c->server = this;
        c->sock = sock_;
        c->addr = from;
        c->peer = peer;
        c->t = NetTransport{c.get(), client_send, client_recv};
        if (it != clients_.end()) on_peer_free(it->second->peer);
        Client& ref = *c;
        clients_[k] = std::move(c);
        on_peer_welcome(ref.peer, &ref.t);
        return;
    }
    if (it == clients_.end()) return;
    Client& c = *it->second;
    OnMsg req;
    if (on_peer_receive(c.peer, &c.t, p, n, &req, now_ms()) == 1 && req.type != ON_RAW) handle(c, req);
}

void Server::step() {
    uint8_t buf[ON_DATAGRAM_MAX + 64];
    UdpAddr from;
    for (int i = 0; i < 1024; ++i) {
        const int n = udp_recv_from(sock_, buf, sizeof buf, &from);
        if (n <= 0) break;
        datagram(from, buf, size_t(n));
    }
    const uint64_t now = now_ms();
    for (auto it = clients_.begin(); it != clients_.end();) {
        Client& c = *it->second;
        on_peer_tick(c.peer, &c.t, now);
        // Forget players not heard from for a minute.
        if (now - on_peer_last_heard(c.peer) > 60000 && on_peer_last_heard(c.peer) != 0) {
            on_peer_free(c.peer);
            it = clients_.erase(it);
        } else {
            ++it;
        }
    }
}

void Server::run() {
    for (;;) {
        step();
        net_sleep_ms(1);
    }
}
