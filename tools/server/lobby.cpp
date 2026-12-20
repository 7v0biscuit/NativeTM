#include "lobby.h"

#include <algorithm>
#include <cstdio>

#include "rank.h"

extern "C" {
#include "protocol.h"
}

Ranked::Ranked(Store& store, RankedHost host, int queue_wait_s)
    : store_(store), host_(std::move(host)), queue_wait_s_(queue_wait_s) {}

std::string Ranked::name(uint64_t account) {
    Account* a = store_.by_id(account);
    return a ? a->name : std::string("a deleted player");
}

static int rating_of(Store& s, uint64_t account, const std::string& game) {
    Account* a = s.by_id(account);
    if (!a) return 1000;
    auto it = a->games.find(game);
    return it == a->games.end() ? 1000 : it->second.rating;
}

std::string Ranked::join(uint64_t account, const std::string& game, const std::string& revision,
                         const std::string& build, uint64_t now_ms) {
    if (in_lobby_.count(account)) return "you're already in a ranked lobby";
    for (const Waiting& w : queue_)
        if (w.account == account) return "";
    // Players must have the same disc and the same NativeTM to play each other.
    queue_.push_back({account, game + "|" + revision + "|" + build, game, now_ms, order_++});
    return "";
}

void Ranked::leave(uint64_t account) {
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [&](const Waiting& w) { return w.account == account; }),
                 queue_.end());
}

uint64_t Ranked::opponent(uint32_t match, uint64_t account) const {
    auto it = matches_.find(match);
    if (it == matches_.end()) return 0;
    if (it->second.p1 == account) return it->second.p2;
    if (it->second.p2 == account) return it->second.p1;
    return 0;
}

bool Ranked::gone(uint64_t account, uint64_t now_ms, uint64_t quiet_ms) const {
    const uint64_t heard = host_.last_heard(account);
    return heard == 0 || now_ms - heard > quiet_ms;
}

// Bracket slot order for `size` (a power of two): seed 1 meets seed `size`,
// and the top two seeds can only meet in the final.
static std::vector<int> seed_order(size_t size) {
    std::vector<int> order{1};
    while (order.size() < size) {
        std::vector<int> next;
        const int sum = int(order.size()) * 2 + 1;
        for (int s : order) {
            next.push_back(s);
            next.push_back(sum - s);
        }
        order = next;
    }
    return order;
}

void Ranked::start_lobby(std::vector<Waiting> who, uint64_t now_ms) {
    Lobby l;
    l.id = next_id_++;
    l.game = who.front().game;
    // Seeded by rating; equal ratings by who queued first.
    std::stable_sort(who.begin(), who.end(), [&](const Waiting& a, const Waiting& b) {
        const int ra = rating_of(store_, a.account, l.game), rb = rating_of(store_, b.account, l.game);
        return ra != rb ? ra > rb : a.order < b.order;
    });
    for (const Waiting& w : who) {
        l.players.push_back(w.account);
        in_lobby_[w.account] = l.id;
    }
    size_t size = 1;
    while (size < l.players.size()) size *= 2;
    for (int seed : seed_order(size)) l.alive.push_back(size_t(seed) <= l.players.size() ? l.players[seed - 1] : 0);
    OnMsg ev;
    on_msg_init(&ev, ON_EV_LOBBY, 0);
    char row[128];
    std::snprintf(row, sizeof row, "lobby of %zu players for %s:", l.players.size(), l.game.c_str());
    on_put_str(&ev, ON_F_ROW, row);
    for (size_t i = 0; i < l.players.size(); ++i) {
        std::snprintf(row, sizeof row, "  seed %zu: %s (rating %d)", i + 1, name(l.players[i]).c_str(),
                      rating_of(store_, l.players[i], l.game));
        on_put_str(&ev, ON_F_ROW, row);
    }
    for (uint64_t p : l.players) host_.push(p, ev);
    host_.log("[server] ranked: lobby " + std::to_string(l.id) + " for " + l.game + " with " +
              std::to_string(l.players.size()) + " players");
    Lobby& ref = lobbies_[l.id] = std::move(l);
    start_round(ref, now_ms);
}

void Ranked::start_round(Lobby& l, uint64_t now_ms) {
    ++l.round;
    l.next.assign(l.alive.size() / 2, 0);
    l.matches.clear();
    for (size_t i = 0; i + 1 < l.alive.size(); i += 2) {
        const uint64_t a = l.alive[i], b = l.alive[i + 1];
        if (!a || !b) {
            l.next[i / 2] = a ? a : b;  // a bye
            continue;
        }
        Match m;
        m.id = next_id_++;
        m.lobby = l.id;
        // The higher seed is controller 1.
        const auto seed = [&](uint64_t p) { return std::find(l.players.begin(), l.players.end(), p) - l.players.begin(); };
        m.p1 = seed(a) < seed(b) ? a : b;
        m.p2 = m.p1 == a ? b : a;
        m.final_ = l.alive.size() == 2;
        l.matches.push_back(m.id);
        Match& ref = matches_[m.id] = m;
        start_match(ref);
    }
    if (l.matches.empty()) {
        // Only byes this round (cannot happen with 2+ players, but be safe).
        l.alive = l.next;
        if (l.alive.size() <= 1) end_lobby(l);
        else start_round(l, now_ms);
    }
}

void Ranked::start_match(Match& m) {
    for (int side = 1; side <= 2; ++side) {
        OnMsg ev;
        on_msg_init(&ev, ON_EV_MATCH, 0);
        on_put_u32(&ev, ON_F_MATCH, m.id);
        on_put_u32(&ev, ON_F_ATTEMPT, m.attempt);
        on_put_u32(&ev, ON_F_PORT, uint32_t(side));
        on_put_str(&ev, ON_F_OPPONENT, name(side == 1 ? m.p2 : m.p1).c_str());
        on_put_u32(&ev, ON_F_ROUND, uint32_t(lobbies_[m.lobby].round));
        host_.push(side == 1 ? m.p1 : m.p2, ev);
    }
    m.r1 = m.r2 = -1;
    m.first_report = 0;
}

std::string Ranked::report(uint64_t account, uint32_t match, uint32_t attempt, uint32_t winner, uint64_t now_ms) {
    auto it = matches_.find(match);
    if (it == matches_.end()) return "";  // already decided (a forfeit, say): nothing to do
    Match& m = it->second;
    if (account != m.p1 && account != m.p2) return "that isn't your match";
    if (attempt != m.attempt) return "";
    if (winner > 2) return "a match has a winner of 1 or 2";
    (account == m.p1 ? m.r1 : m.r2) = int(winner);
    if (!m.first_report) m.first_report = now_ms;
    tick(now_ms);
    return "";
}

void Ranked::finish(Match& m, uint64_t winner, const char* how, uint64_t now_ms) {
    Lobby& l = lobbies_[m.lobby];
    const bool is_void = std::string(how) == "void";
    const uint64_t loser = winner == m.p1 ? m.p2 : m.p1;
    char row[200];
    if (is_void) {
        std::snprintf(row, sizeof row, "match %u void: no agreed result, so it doesn't count; %s goes through", m.id,
                      name(winner).c_str());
        host_.log("[server] ranked: match " + std::to_string(m.id) + " void");
    } else {
        Account* w = store_.by_id(winner);
        Account* lo = store_.by_id(loser);
        GameStats none_w, none_l;  // a deleted account keeps nothing
        GameStats& ws = w ? w->games[l.game] : none_w;
        GameStats& ls = lo ? lo->games[l.game] : none_l;
        const EloChange e = elo(ws.rating, ls.rating);
        ws.rating = e.winner;
        ls.rating = e.loser;
        ++ws.season_matches;
        ++ls.season_matches;
        ++ws.wins;
        ++ls.losses;
        ws.best_tier = std::max(ws.best_tier, int(tier_for(ws.rating, ws.season_matches)));
        ls.best_tier = std::max(ls.best_tier, int(tier_for(ls.rating, ls.season_matches)));
        const int64_t when = int64_t(now_ms / 1000);
        if (w) {
            w->xp += xp_for_match(true, m.final_ ? 1 : 0);
            w->history.push_back({when, l.game, loser, true, ws.rating});
            while (w->history.size() > 20) w->history.pop_front();
        }
        if (lo) {
            lo->xp += xp_for_match(false, m.final_ ? 2 : 0);
            lo->history.push_back({when, l.game, winner, false, ls.rating});
            while (lo->history.size() > 20) lo->history.pop_front();
        }
        std::snprintf(row, sizeof row, "match %u: %s beat %s%s (ratings %d and %d)", m.id, name(winner).c_str(),
                      name(loser).c_str(), *how ? " by forfeit" : "", e.winner, e.loser);
        host_.log("[server] ranked: match " + std::to_string(m.id) + ": " + name(winner) + " beat " + name(loser) +
                  (*how ? " (forfeit)" : ""));
        host_.save();
    }
    OnMsg ev;
    on_msg_init(&ev, ON_EV_MATCH_END, 0);
    on_put_u32(&ev, ON_F_MATCH, m.id);
    on_put_u32(&ev, ON_F_WINNER, winner == m.p1 ? 1u : 2u);
    on_put_str(&ev, ON_F_ROW, row);
    for (uint64_t p : l.players) host_.push(p, ev);
    // The loser is out of the bracket: placed by the round they lost in.
    l.place[loser] = m.final_ ? 2 : int(l.alive.size() / 2) + 1;
    if (m.final_) l.place[winner] = 1;
    for (size_t i = 0; i + 1 < l.alive.size(); i += 2)
        if (l.alive[i] == m.p1 || l.alive[i] == m.p2) l.next[i / 2] = winner;
    const uint32_t id = m.id;
    l.matches.erase(std::remove(l.matches.begin(), l.matches.end(), id), l.matches.end());
    matches_.erase(id);  // m is gone from here on
    if (l.matches.empty()) {
        l.alive = l.next;
        if (l.alive.size() <= 1) end_lobby(l);
        else start_round(l, now_ms);
    }
}

void Ranked::end_lobby(Lobby& l) {
    std::vector<uint64_t> order = l.players;
    for (uint64_t p : order)
        if (!l.place.count(p)) l.place[p] = 1;  // the champion of a lobby that ended on byes
    std::stable_sort(order.begin(), order.end(), [&](uint64_t a, uint64_t b) { return l.place[a] < l.place[b]; });
    OnMsg ev;
    on_msg_init(&ev, ON_EV_STANDINGS, 0);
    char row[128];
    for (uint64_t p : order) {
        std::snprintf(row, sizeof row, "%d. %s", l.place[p], name(p).c_str());
        on_put_str(&ev, ON_F_ROW, row);
    }
    for (uint64_t p : l.players) {
        OnMsg mine = ev;
        on_put_u32(&mine, ON_F_PLACE, uint32_t(l.place[p]));
        host_.push(p, mine);
        in_lobby_.erase(p);
    }
    host_.log("[server] ranked: lobby " + std::to_string(l.id) + " finished, won by " + name(order.front()));
    lobbies_.erase(l.id);
}

void Ranked::tick(uint64_t now_ms) {
    // Lobbies: 8 waiting for the same disc, or 4+ after the wait.
    std::map<std::string, std::vector<Waiting>> by_key;
    for (const Waiting& w : queue_) by_key[w.key].push_back(w);
    for (auto& [key, list] : by_key) {
        std::sort(list.begin(), list.end(), [](const Waiting& a, const Waiting& b) { return a.order < b.order; });
        while (list.size() >= 8 ||
               (list.size() >= 4 && now_ms - list.front().since >= uint64_t(queue_wait_s_) * 1000)) {
            std::vector<Waiting> who(list.begin(), list.begin() + std::min<size_t>(8, list.size()));
            list.erase(list.begin(), list.begin() + std::ptrdiff_t(who.size()));
            for (const Waiting& w : who) leave(w.account);
            start_lobby(who, now_ms);
        }
    }
    // Waiting players who left stop waiting.
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
                                [&](const Waiting& w) { return gone(w.account, now_ms, kGoneMs); }),
                 queue_.end());
    // Matches: results, replays, voids and forfeits.
    std::vector<uint32_t> ids;
    for (auto& [id, m] : matches_) ids.push_back(id);
    for (uint32_t id : ids) {
        auto it = matches_.find(id);
        if (it == matches_.end()) continue;
        Match& m = it->second;
        const bool gone1 = gone(m.p1, now_ms, kGoneMs), gone2 = gone(m.p2, now_ms, kGoneMs);
        if (gone1 != gone2) {  // one player left: the other wins
            finish(m, gone1 ? m.p2 : m.p1, "forfeit", now_ms);
            continue;
        }
        if (gone1 && gone2) {
            finish(m, m.p1, "void", now_ms);
            continue;
        }
        // One says the connection dropped and the other has gone quiet: they left.
        if (m.r1 == 0 && m.r2 < 0 && gone(m.p2, now_ms, kQuietMs)) {
            finish(m, m.p1, "forfeit", now_ms);
            continue;
        }
        if (m.r2 == 0 && m.r1 < 0 && gone(m.p1, now_ms, kQuietMs)) {
            finish(m, m.p2, "forfeit", now_ms);
            continue;
        }
        bool settled = m.r1 >= 0 && m.r2 >= 0;
        if (!settled && m.first_report && now_ms - m.first_report > kReportWaitMs) {
            settled = true;  // the other report never came: treated as a disagreement
            (m.r1 < 0 ? m.r1 : m.r2) = 0;
        }
        if (!settled) continue;
        if (m.r1 == m.r2 && m.r1 > 0) {
            finish(m, m.r1 == 1 ? m.p1 : m.p2, "", now_ms);
        } else if (m.attempt == 1) {
            host_.log("[server] ranked: match " + std::to_string(m.id) + " replayed (the results disagreed)");
            ++m.attempt;
            start_match(m);
        } else {
            finish(m, m.p1, "void", now_ms);
        }
    }
}
