#include "server.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "auth.h"
#include "rank.h"
#include "unlocks.h"
#include "fields.h"

extern "C" {
#include "protocol.h"
}

static uint64_t addr_key(const UdpAddr& a) { return (uint64_t)a.ip << 16 | a.port; }

static int client_send(void* self, const uint8_t* data, size_t size) {
    Server::Client* c = static_cast<Server::Client*>(self);
    return udp_send_to(c->sock, &c->addr, data, size);
}

static int client_recv(void*, uint8_t*, size_t) { return 0; }  // the server reads the socket itself

Server::Server(const Config& c, Store& store, Social& social, const uint8_t secret[32], int64_t fixed_now)
    : config_(c),
      store_(store),
      social_(social),
      fixed_now_(fixed_now),
      start_ms_(net_now_ms()),
      ranked_(store,
              RankedHost{[this](uint64_t a, const OnMsg& ev) {
                             if (Client* to = client_of(a)) on_peer_push(to->peer, &to->t, &ev, now_ms());
                         },
                         [this](uint64_t a) -> uint64_t {
                             Client* who = client_of(a);
                             return who ? std::max(on_peer_last_heard(who->peer), who->opened_ms) : 0;
                         },
                         [](const std::string& line) {
                             std::printf("%s\n", line.c_str());
                             std::fflush(stdout);
                         },
                         [this] { save(); },
                         [this] { return now_s(); }},
              c.queue_wait_s) {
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
    check_season();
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
    on_put_str(&r, ON_F_DISCORD_AUTH, authorize_url(config_, "discord").c_str());
    on_put_str(&r, ON_F_GITHUB_AUTH, authorize_url(config_, "github").c_str());
    if (config_.sign_up) on_put_u32(&r, ON_F_SIGN_UP, 1);
    on_put_u32(&r, ON_F_PICTURE_LIMIT, uint32_t(config_.picture_limit_mb) << 20);
    on_peer_reply(c.peer, &c.t, &r);
}


void Server::put_profile(OnMsg& r, Account& a, bool own) {
    on_put_str(&r, ON_F_NAME, a.name.c_str());
    on_put_u32(&r, ON_F_LEVEL, uint32_t(level_for_xp(a.xp)));
    on_put_u32(&r, ON_F_XP, uint32_t(a.xp));
    on_put_u32(&r, ON_F_ICON, uint32_t(a.icon));
    on_put_u32(&r, ON_F_COLOUR, uint32_t(a.colour));
    on_put_u32(&r, ON_F_TITLE, uint32_t(a.title));
    char row[160];
    std::snprintf(row, sizeof row, "%s  level %d  (%lld XP)  %s %s, %s", a.name.c_str(), level_for_xp(a.xp), a.xp,
                  unlock_name(UnlockKind::Colour, a.colour), unlock_name(UnlockKind::Icon, a.icon),
                  unlock_name(UnlockKind::Title, a.title));
    on_put_str(&r, ON_F_ROW, row);
    for (auto& [game, g] : a.games) {
        std::snprintf(row, sizeof row, "%s: rating %d, %s, %d ranked matches this season (%d won, %d lost)",
                      game.c_str(), g.rating, tier_name(tier_for(g.rating, g.season_matches)), g.season_matches,
                      g.wins, g.losses);
        on_put_str(&r, ON_F_ROW, row);
    }
    if (a.best_streak || a.peak) {
        std::snprintf(row, sizeof row, "form: %d wins in a row, best %d, highest rating %d", a.streak, a.best_streak, a.peak);
        on_put_str(&r, ON_F_ROW, row);
    }
    if (a.lobbies_won || best_tier_ever(a)) {
        std::snprintf(row, sizeof row, "honours: %d lobbies won, best tier %s", a.lobbies_won, tier_name(Tier(best_tier_ever(a))));
        on_put_str(&r, ON_F_ROW, row);
    }
    if (own) {
        const int64_t day = now_s() / 86400;
        int played = 0;
        for (const MatchRecord& h : a.history) played += h.when / 86400 == day;
        std::snprintf(row, sizeof row, "today: %d ranked matches, first win %s", played, a.last_win_day == day ? "done" : "open");
        on_put_str(&r, ON_F_ROW, row);
    }
    for (auto& b : a.badges) {
        std::snprintf(row, sizeof row, "badge: season %d, %s, %s", b.season, b.game.c_str(), tier_name(Tier(b.tier)));
        on_put_str(&r, ON_F_ROW, row);
    }
    int shown = 0;
    for (auto it = a.history.rbegin(); it != a.history.rend() && shown < 10; ++it, ++shown) {
        Account* o = store_.by_id(it->opponent);
        std::snprintf(row, sizeof row, "%s %s against %s (rating %d)", it->game.c_str(), it->won ? "won" : "lost",
                      o ? o->name.c_str() : "a deleted player", it->rating_after);
        if (on_put_str(&r, ON_F_ROW, row) != 0) break;
    }
}

Account* Server::signed_in(Client& c, const OnMsg& req) {
    Account* a = c.account ? store_.by_id(c.account) : nullptr;
    if (!a) reply_error(c, req, "sign in first");
    return a;
}

void Server::sign_in(Client& c, const OnMsg& req) {
    const std::string code = field_str(req, ON_F_CODE), name = field_str(req, ON_F_NAME);
    if (!code.empty()) {
        const std::string provider = field_str(req, ON_F_PROVIDER), redirect = field_str(req, ON_F_REDIRECT);
        AuthResult ar = exchange_code(config_, provider, code, redirect);
        if (!ar.ok) {
            reply_error(c, req, ar.error);
            return;
        }
        c.pending_provider = provider;
        c.pending_user = ar.user;
    } else if (c.pending_user.empty()) {
        reply_error(c, req, "sign in again");
        return;
    }
    Account* a = store_.by_provider(c.pending_provider, c.pending_user);
    if (!a) {
        if (name.empty()) {
            OnMsg r;
            on_msg_init(&r, req.type, req.id);
            on_put_u32(&r, ON_F_NEED_NAME, 1);
            on_peer_reply(c.peer, &c.t, &r);
            return;
        }
        if (!valid_name(name)) {
            reply_error(c, req, "a name is 3 to 16 letters, digits, spaces, - and _");
            return;
        }
        if (!store_.name_free(name, 0)) {
            reply_error(c, req, "that name is taken");
            return;
        }
        a = store_.create(c.pending_provider, c.pending_user, name);
        if (!a) {
            reply_error(c, req, "couldn't make the account");
            return;
        }
    }
    c.pending_provider.clear();
    c.pending_user.clear();
    let_in(c, req, *a, "");
}

void Server::let_in(Client& c, const OnMsg& req, Account& a, const std::string& recovery) {
    if (banned(a)) {
        reply_error(c, req, "this account can't go online any more");
        return;
    }
    c.account = a.id;
    c.token = store_.issue_token(a.id);
    save();
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_str(&r, ON_F_TOKEN, c.token.c_str());
    if (!recovery.empty()) on_put_str(&r, ON_F_RECOVERY, recovery.c_str());
    put_profile(r, a, true);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::auth(Client& c, const OnMsg& req) {
    const std::string token = field_str(req, ON_F_TOKEN);
    Account* a = store_.account_for_token(token);
    if (!a) {
        reply_error(c, req, "sign in again");
        return;
    }
    if (banned(*a)) {
        reply_error(c, req, "this account can't go online any more");
        return;
    }
    c.account = a->id;
    c.token = token;
    social_.seen(a->id, now_s());
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    put_profile(r, *a, c.account == a->id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::profile_get(Client& c, const OnMsg& req) {
    const std::string name = field_str(req, ON_F_NAME);
    Account* a = name.empty() ? signed_in(c, req) : store_.by_name(name);
    if (!a) {
        if (!name.empty()) reply_error(c, req, "nobody is called " + name);
        return;
    }
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    uint32_t person = 0;  // newer launchers also want the picture and how the two stand
    if (on_get_u32(&req, ON_F_PERSON, &person) && person) on_put_str(&r, ON_F_PERSON, person_row(c.account, *a).c_str());
    put_profile(r, *a, c.account == a->id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::profile_set(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    const int level = level_for_xp(a->xp);
    struct { uint8_t tag; UnlockKind kind; int* field; const char* what; } parts[] = {
        {ON_F_ICON, UnlockKind::Icon, &a->icon, "icon"},
        {ON_F_COLOUR, UnlockKind::Colour, &a->colour, "colour"},
        {ON_F_TITLE, UnlockKind::Title, &a->title, "title"}};
    for (auto& p : parts) {
        uint32_t v;
        if (!on_get_u32(&req, p.tag, &v)) continue;
        const int need = unlock_level(p.kind, int(v)), tier = unlock_tier(p.kind, int(v));
        if (need < 0) {
            reply_error(c, req, std::string("there's no such ") + p.what);
            return;
        }
        if (best_tier_ever(*a) < tier) {
            reply_error(c, req, std::string("that ") + p.what + " is for reaching " + tier_name(Tier(tier)) + " in ranked play");
            return;
        }
        if (level < need) {
            reply_error(c, req, std::string("that ") + p.what + " unlocks at level " + std::to_string(need));
            return;
        }
    }
    const std::string name = field_str(req, ON_F_NAME);
    if (!name.empty() && name != a->name) {
        if (a->name_season == store_.season) {
            reply_error(c, req, "you can change your name once a season");
            return;
        }
        if (!store_.rename(a, name)) {
            reply_error(c, req, valid_name(name) ? "that name is taken" : "a name is 3 to 16 letters, digits, spaces, - and _");
            return;
        }
        a->name_season = store_.season;
        tell_friends(a->id);
    }
    for (auto& p : parts) {
        uint32_t v;
        if (on_get_u32(&req, p.tag, &v)) *p.field = int(v);
    }
    save();
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    put_profile(r, *a, c.account == a->id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::sign_out(Client& c, const OnMsg& req) {
    if (!c.token.empty()) store_.drop_token(c.token);
    c.account = 0;
    c.token.clear();
    save();
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::delete_account(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    const uint64_t id = a->id;
    const auto known = social_.people(id);
    const std::string name = a->name;
    end_invite(id, "", true);
    social_.forget(id);
    store_.remove(id);
    for (const auto& [who, how] : known) tell(who, "changed", name);
    c.account = 0;
    c.token.clear();
    save();
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

Server::Client* Server::client_of(uint64_t account) {
    Client* best = nullptr;
    for (auto& [k, c] : clients_)
        if (c->account == account &&
            (!best || c->playing > best->playing || (c->playing == best->playing && c->opened_ms >= best->opened_ms)))
            best = c.get();
    return best;
}

void Server::queue_join(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    std::vector<PoolGame> pool;
    const std::string games = field_str(req, ON_F_POOL);
    if (games.empty()) {
        reply_error(c, req, "this NativeTM is too old for ranked play; update it from the menu");
        return;
    }
    if (!parse_pool(games, pool)) {
        reply_error(c, req, "the server couldn't read your list of games");
        return;
    }
    // Only the games this server has open.
    pool.erase(std::remove_if(pool.begin(), pool.end(), [&](const PoolGame& g) {
        return std::find(config_.ranked_games.begin(), config_.ranked_games.end(), g.id) == config_.ranked_games.end();
    }), pool.end());
    c.playing = true;
    end_invite(a->id, "", true);  // looking for a ranked match takes back an invitation
    const std::string why = ranked_.join(a->id, std::move(pool), field_str(req, ON_F_BUILD), now_ms());
    if (!why.empty()) {
        reply_error(c, req, why);
        return;
    }
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::queue_leave(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    ranked_.leave(a->id);
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::match_result(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    uint32_t match = 0, attempt = 0, winner = 0;
    on_get_u32(&req, ON_F_MATCH, &match);
    on_get_u32(&req, ON_F_ATTEMPT, &attempt);
    on_get_u32(&req, ON_F_WINNER, &winner);
    const std::string why = ranked_.report(a->id, match, attempt, winner, now_ms());
    if (!why.empty()) {
        reply_error(c, req, why);
        return;
    }
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

// Game input between the two players of a match, passed on unread.
void Server::relay(Client& c, const OnMsg& raw) {
    uint32_t match = 0;
    uint8_t part[ON_MSG_MAX];
    size_t n = 0;
    if (on_get_bytes(&raw, ON_F_PART, part, sizeof part, &n)) {
        picture_part(c, part, n);
        return;
    }
    if (on_get_bytes(&raw, ON_F_WANT, part, sizeof part, &n)) {
        picture_want(c, part, n);
        return;
    }
    if (!on_get_u32(&raw, ON_F_MATCH, &match) || !match) {
        // A keep-alive: answer it, so a player waiting in the queue knows the server is still there.
        OnMsg pong;
        on_msg_init(&pong, ON_RAW, 0);
        on_peer_send_raw(c.peer, &c.t, &pong);
        return;
    }
    if (!c.account) return;
    const uint64_t other = ranked_.opponent(match, c.account);
    Client* o = other ? client_of(other) : nullptr;
    if (o) on_peer_send_raw(o->peer, &o->t, &raw);
}

void Server::check_season() {
    const int now = season_of(now_s());
    if (now <= store_.season) return;
    const int from = store_.season;
    store_.end_seasons(now);
    std::printf("[server] season %d ended; season %d has started\n", from, now);
    std::fflush(stdout);
    save();
}

static const int kBoardPage = 20;

void Server::leaderboard(Client& c, const OnMsg& req) {
    const std::string board = field_str(req, ON_F_BOARD);
    uint32_t season = uint32_t(store_.season), page = 1;
    on_get_u32(&req, ON_F_SEASON, &season);
    on_get_u32(&req, ON_F_PAGE, &page);
    if (page < 1) page = 1;
    struct Line {
        std::string name;
        long long key;
        std::string text;
    };
    std::vector<Line> lines;
    char text[160];
    if (board == "level") {
        for (Account* a : store_.all()) {
            std::snprintf(text, sizeof text, "level %d  (%lld XP)  %s", level_for_xp(a->xp), a->xp,
                          unlock_name(UnlockKind::Title, a->title));
            lines.push_back({a->name, a->xp, text});
        }
    } else if (board == kRankedBoard || board.rfind("ranked:", 0) == 0) {
        // Ratings from when each game had its own ranked queue stay readable.
        const std::string game = board == kRankedBoard ? board : board.substr(7);
        if (game != kRankedBoard && std::find(config_.ranked_games.begin(), config_.ranked_games.end(), game) == config_.ranked_games.end()) {
            bool known = false;  // a game whose ranked play has closed keeps its old boards
            for (const PastRow& r : store_.past) known = known || r.game == game;
            if (!known) {
                reply_error(c, req, "there's no ranked board for " + game);
                return;
            }
        }
        if (int(season) == store_.season) {
            for (Account* a : store_.all()) {
                auto it = a->games.find(game);
                if (it == a->games.end() || it->second.season_matches < 10) continue;  // not placed yet
                const GameStats& g = it->second;
                std::snprintf(text, sizeof text, "rating %d  %-9s %d won, %d lost", g.rating,
                              tier_name(tier_for(g.rating, g.season_matches)), g.wins, g.losses);
                lines.push_back({a->name, g.rating, text});
            }
        } else {
            for (const PastRow& r : store_.past) {
                if (r.season != int(season) || r.game != game) continue;
                std::snprintf(text, sizeof text, "rating %d  %-9s %d won, %d lost", r.rating, tier_name(Tier(r.tier)),
                              r.wins, r.losses);
                lines.push_back({r.name, r.rating, text});
            }
        }
    } else {
        reply_error(c, req, "boards are ranked or level");
        return;
    }
    // Highest first; equal by name, so every page is the same each time.
    std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) {
        return a.key != b.key ? a.key > b.key : a.name < b.name;
    });
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_u32(&r, ON_F_SEASON, season);
    on_put_u32(&r, ON_F_PAGE, page);
    const size_t first = size_t(page - 1) * kBoardPage;
    for (size_t i = first; i < lines.size() && i < first + kBoardPage; ++i) {
        char row[240];
        std::snprintf(row, sizeof row, "%3zu. %-16s  %s", i + 1, lines[i].name.c_str(), lines[i].text.c_str());
        if (on_put_str(&r, ON_F_ROW, row) != 0) break;
    }
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::handle(Client& c, const OnMsg& req) {
    check_season();
    switch (req.type) {
        case ON_HELLO: hello(c, req); break;
        case ON_SIGN_IN: sign_in(c, req); break;
        case ON_SIGN_UP: sign_up(c, req); break;
        case ON_NAME_SIGN_IN: name_sign_in(c, req); break;
        case ON_RECOVER: recover(c, req); break;
        case ON_AUTH: auth(c, req); break;
        case ON_PROFILE_GET: profile_get(c, req); break;
        case ON_PROFILE_SET: profile_set(c, req); break;
        case ON_SIGN_OUT: sign_out(c, req); break;
        case ON_DELETE_ACCOUNT: delete_account(c, req); break;
        case ON_QUEUE_JOIN: queue_join(c, req); break;
        case ON_QUEUE_LEAVE: queue_leave(c, req); break;
        case ON_MATCH_RESULT: match_result(c, req); break;
        case ON_LEADERBOARD: leaderboard(c, req); break;
        case ON_WATCH: watch(c, req); break;
        case ON_FIND: find(c, req); break;
        case ON_PEOPLE: people(c, req); break;
        case ON_TIE: tie(c, req); break;
        case ON_TALK: talk(c, req); break;
        case ON_SAY: say(c, req); break;
        case ON_PICTURE_PUT: picture_put(c, req); break;
        case ON_PICTURE_DONE: picture_done(c, req); break;
        case ON_PICTURE_CLEAR: picture_clear(c, req); break;
        case ON_PICTURE_GET: picture_get(c, req); break;
        case ON_INVITE: invite(c, req); break;
        case ON_INVITE_ANSWER: invite_answer(c, req); break;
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
        c->opened_ms = now_ms();
        if (it != clients_.end()) on_peer_free(it->second->peer);
        Client& ref = *c;
        // The same PC opening another session from the same port: the old one is over.
        const uint64_t before = it != clients_.end() && it->second->watching ? it->second->account : 0;
        clients_[k] = std::move(c);
        if (before) went_away(before);
        on_peer_welcome(ref.peer, &ref.t);
        return;
    }
    if (it == clients_.end()) return;
    Client& c = *it->second;
    OnMsg req;
    if (on_peer_receive(c.peer, &c.t, p, n, &req, now_ms()) == 1) {
        if (req.type == ON_RAW) relay(c, req);
        else handle(c, req);
    }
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
    if (now - last_season_check_ >= 60000) {
        last_season_check_ = now;
        check_season();
    }
    ranked_.tick(now);
    check_invites();
    if (social_.dirty() && now - last_flush_ >= 1000) {
        last_flush_ = now;
        std::string err;
        if (!social_.save(err)) std::fprintf(stderr, "[server] %s\n", err.c_str());
    }
    std::vector<uint64_t> left;  // whose menu closed
    for (auto it = clients_.begin(); it != clients_.end();) {
        Client& c = *it->second;
        on_peer_tick(c.peer, &c.t, now);
        // Forget players not heard from for a minute.
        const uint64_t quiet = now - std::max(on_peer_last_heard(c.peer), c.opened_ms);
        if (c.watching && quiet > kWatchQuietMs) {
            c.watching = false;
            left.push_back(c.account);
        }
        if (c.picture && now - c.picture_ms > 20000) c.picture.reset();
        if (quiet > 60000) {
            on_peer_free(c.peer);
            it = clients_.erase(it);
        } else {
            ++it;
        }
    }
    for (uint64_t a : left) went_away(a);
}

void Server::run(const volatile std::sig_atomic_t* stop) {
    while (!*stop) {
        step();
        net_sleep_ms(1);
    }
    for (auto& [k, c] : clients_)
        if (c->watching && c->account) social_.seen(c->account, now_s());
    std::string err;
    if (!social_.save(err)) std::fprintf(stderr, "[server] %s\n", err.c_str());
    save();
}
