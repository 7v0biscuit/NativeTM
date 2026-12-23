#include "lobby.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <sstream>

#include "rank.h"

extern "C" {
#include "protocol.h"
}

bool parse_pool(const std::string& text, std::vector<PoolGame>& out) {
    out.clear();
    std::istringstream games(text);
    for (std::string part; std::getline(games, part, ';');) {
        std::istringstream words(part);
        PoolGame g;
        std::string extra;
        if (!(words >> g.id >> g.disc >> g.levels) || words >> extra || g.levels < 1 || g.levels > 32) return false;
        for (const PoolGame& o : out)
            if (o.id == g.id) return false;
        out.push_back(g);
    }
    return !out.empty() && out.size() <= 16;
}

Ranked::Ranked(Store& store, RankedHost host, int queue_wait_s, std::function<uint32_t(uint32_t)> random)
    : store_(store), host_(std::move(host)), random_(std::move(random)), queue_wait_s_(queue_wait_s) {
    if (!random_)
        random_ = [](uint32_t n) {
            static std::mt19937_64 engine{std::random_device{}()};
            return std::uniform_int_distribution<uint32_t>(0, n - 1)(engine);
        };
}

// The games two players both have, with the levels both know.
static std::vector<PoolGame> shared(const std::vector<PoolGame>& a, const std::vector<PoolGame>& b) {
    std::vector<PoolGame> out;
    for (const PoolGame& g : a)
        for (const PoolGame& h : b)
            if (g.id == h.id && g.disc == h.disc) out.push_back({g.id, g.disc, std::min(g.levels, h.levels)});
    return out;
}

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

std::string Ranked::join(uint64_t account, std::vector<PoolGame> pool, const std::string& build, uint64_t now_ms) {
    if (pool.empty()) return "you need the disc of a game that is open for ranked play";
    if (in_lobby_.count(account)) return "you're already in a ranked lobby";
    for (const Waiting& w : queue_)
        if (w.account == account) return "";
    queue_.push_back({account, build, std::move(pool), now_ms, order_++});
    return "";
}

void Ranked::leave(uint64_t account) {
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [&](const Waiting& w) { return w.account == account; }),
                 queue_.end());
}

std::string Ranked::friendly(uint64_t a, std::vector<PoolGame> pool_a, uint64_t b, std::vector<PoolGame> pool_b, uint64_t now_ms) {
    if (in_lobby_.count(a) || in_lobby_.count(b)) return "one of you is already in a match";
    if (shared(pool_a, pool_b).empty()) return "you don't have the disc of the same game";
    leave(a);
    leave(b);
    start_lobby({{a, "", std::move(pool_a), now_ms, order_++}, {b, "", std::move(pool_b), now_ms, order_++}}, now_ms, true);
    return "";
}

bool Ranked::busy(uint64_t account) const {
    if (in_lobby_.count(account)) return true;
    for (const Waiting& w : queue_)
        if (w.account == account) return true;
    return false;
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

void Ranked::start_lobby(std::vector<Waiting> who, uint64_t now_ms, bool friendly) {
    Lobby l;
    l.friendly = friendly;
    l.id = next_id_++;
    // Seeded by rating; equal ratings by who queued first.
    std::stable_sort(who.begin(), who.end(), [&](const Waiting& a, const Waiting& b) {
        const int ra = rating_of(store_, a.account, kRankedBoard), rb = rating_of(store_, b.account, kRankedBoard);
        return ra != rb ? ra > rb : a.order < b.order;
    });
    for (const Waiting& w : who) {
        l.players.push_back(w.account);
        l.pools[w.account] = w.pool;
        in_lobby_[w.account] = l.id;
    }
    size_t size = 1;
    while (size < l.players.size()) size *= 2;
    for (int seed : seed_order(size)) l.alive.push_back(size_t(seed) <= l.players.size() ? l.players[seed - 1] : 0);
    OnMsg ev;
    on_msg_init(&ev, ON_EV_LOBBY, 0);
    char row[128];
    std::snprintf(row, sizeof row, friendly ? "lobby of %zu players: friendly" : "lobby of %zu players:", l.players.size());
    on_put_str(&ev, ON_F_ROW, row);
    for (size_t i = 0; i < l.players.size(); ++i) {
        std::snprintf(row, sizeof row, "  seed %zu: %s (rating %d)", i + 1, name(l.players[i]).c_str(),
                      rating_of(store_, l.players[i], kRankedBoard));
        on_put_str(&ev, ON_F_ROW, row);
    }
    for (uint64_t p : l.players) host_.push(p, ev);
    host_.log("[server] ranked: " + std::string(friendly ? "friendly " : "") + "lobby " + std::to_string(l.id) + " with " +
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
        draw(m, l);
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

void Ranked::draw(Match& m, const Lobby& l) {
    // Everyone in a lobby shares a game, so there is always one to draw.
    const std::vector<PoolGame> games = shared(l.pools.at(m.p1), l.pools.at(m.p2));
    const PoolGame& g = games[random_(uint32_t(games.size()))];
    m.game = g.id;
    m.level = random_(g.levels);
}

void Ranked::start_match(Match& m) {
    host_.log("[server] ranked: match " + std::to_string(m.id) + " drew " + m.game + " level " + std::to_string(m.level));
    for (int side = 1; side <= 2; ++side) {
        OnMsg ev;
        on_msg_init(&ev, ON_EV_MATCH, 0);
        on_put_u32(&ev, ON_F_MATCH, m.id);
        on_put_u32(&ev, ON_F_ATTEMPT, m.attempt);
        on_put_u32(&ev, ON_F_PORT, uint32_t(side));
        on_put_str(&ev, ON_F_OPPONENT, name(side == 1 ? m.p2 : m.p1).c_str());
        on_put_u32(&ev, ON_F_ROUND, uint32_t(lobbies_[m.lobby].round));
        on_put_str(&ev, ON_F_GAME, m.game.c_str());
        on_put_u32(&ev, ON_F_LEVEL_DRAWN, m.level);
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
    std::map<uint64_t, std::string> earned;
    if (is_void) {
        std::snprintf(row, sizeof row, "match %u void: no agreed result, so it doesn't count; %s goes through", m.id,
                      name(winner).c_str());
        host_.log("[server] ranked: match " + std::to_string(m.id) + " void");
    } else if (l.friendly) {
        const int64_t day = clock(now_ms) / 86400;
        for (const uint64_t p : {winner, loser}) {
            Account* a = store_.by_id(p);
            if (!a) continue;
            if (a->friendly_day != day) a->friendly_day = day, a->friendlies = 0;
            const bool left = *how != 0 && p == loser;
            const int xp = left ? 0 : friendly_xp(p == winner, a->friendlies);
            const int level = level_for_xp(a->xp);
            if (!left) ++a->friendlies;
            a->xp += xp;
            char t[200];
            std::snprintf(t, sizeof t, "you: friendly; level %d to %d, %lld XP; +%d XP: %s", level, level_for_xp(a->xp), a->xp, xp,
                          left ? "left the match" : !xp ? "just for fun" : p == winner ? "match 40 + win 10" : "match 40");
            earned[p] = t;
        }
        std::snprintf(row, sizeof row, "match %u: %s beat %s%s (friendly)", m.id, name(winner).c_str(), name(loser).c_str(),
                      *how ? " by forfeit" : "");
        host_.log("[server] ranked: friendly match " + std::to_string(m.id) + ": " + name(winner) + " beat " + name(loser));
        host_.save();
    } else {
        Account* w = store_.by_id(winner);
        Account* lo = store_.by_id(loser);
        GameStats none_w, none_l;  // a deleted account keeps nothing
        GameStats& ws = w ? w->games[kRankedBoard] : none_w;
        GameStats& ls = lo ? lo->games[kRankedBoard] : none_l;
        const int64_t when = clock(now_ms), day = when / 86400;
        const bool left = *how != 0;  // the loser walked out
        const int was_w = ws.rating, was_l = ls.rating;
        // Each side moves by their own K, and by less when the two keep meeting.
        int beaten = 0;
        if (w)
            for (const MatchRecord& h : w->history) beaten += h.won && h.opponent == loser && h.when > when - 86400;
        const EloChange e = elo(was_w, was_l, repeat_k(elo_k(was_w, ws.season_matches), beaten),
                                repeat_k(elo_k(was_l, ls.season_matches), beaten));
        ws.rating = e.winner;
        ls.rating = e.loser;
        ++ws.season_matches;
        ++ls.season_matches;
        ++ws.wins;
        ++ls.losses;
        const int best_w = ws.best_tier, best_l = ls.best_tier;
        ws.best_tier = std::max(ws.best_tier, int(tier_for(ws.rating, ws.season_matches)));
        ls.best_tier = std::max(ls.best_tier, int(tier_for(ls.rating, ls.season_matches)));
        const auto settle = [&](Account& a, const GameStats& g, const XpFor& got, int was, uint64_t other) {
            const std::vector<XpPart> parts = xp_for_match(got);
            const int level = level_for_xp(a.xp);
            int sum = 0;
            std::string why;
            for (const XpPart& p : parts) {
                sum += p.xp;
                why += (why.empty() ? "" : " + ") + p.what + " " + std::to_string(p.xp);
            }
            a.xp += sum;
            if (g.season_matches >= 10) a.peak = std::max(a.peak, g.rating);
            a.history.push_back({when, m.game, other, got.won, g.rating});
            while (a.history.size() > 20) a.history.pop_front();
            char t[256];
            std::snprintf(t, sizeof t, "you: rating %d to %d, %s after %d; level %d to %d, %lld XP; +%d XP: %s", was, g.rating,
                          tier_name(tier_for(g.rating, g.season_matches)), g.season_matches, level, level_for_xp(a.xp), a.xp, sum,
                          why.empty() ? "left the match" : why.c_str());
            earned[a.id] = t;
        };
        // What the season's and the day's milestones add. Each tier pays once a season.
        const auto milestones = [&](const Account& a, const GameStats& g, int best_before, XpFor& x) {
            x.placed = g.season_matches == 10;
            x.promoted = g.season_matches > 10 && g.best_tier > best_before;
            x.matches_today = 1;
            for (const MatchRecord& h : a.history) x.matches_today += h.when / 86400 == day;
            for (auto h = a.history.rbegin(); h != a.history.rend() && !h->won; ++h) ++x.lost_before;
        };
        XpFor got;
        got.won = true;
        got.place = m.final_ ? 1 : 0;
        got.rating_gap = left ? 0 : was_l - was_w;
        if (w) {
            got.first_win_today = w->last_win_day != day;
            got.streak = ++w->streak;
            w->best_streak = std::max(w->best_streak, w->streak);
            w->last_win_day = day;
            milestones(*w, ws, best_w, got);
            settle(*w, ws, got, was_w, loser);
        }
        if (lo) {
            lo->streak = 0;
            XpFor lost;
            lost.left = left;
            lost.place = m.final_ ? 2 : 0;
            milestones(*lo, ls, best_l, lost);
            settle(*lo, ls, lost, was_l, winner);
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
    for (uint64_t p : l.players) {
        OnMsg mine = ev;  // the two who played also hear what it earned them
        if (const auto got = earned.find(p); got != earned.end()) on_put_str(&mine, ON_F_ROW, got->second.c_str());
        host_.push(p, mine);
    }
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
    if (!l.friendly)
        if (Account* champion = store_.by_id(order.front())) {
            ++champion->lobbies_won;
            host_.save();
        }
    host_.log("[server] ranked: lobby " + std::to_string(l.id) + " finished, won by " + name(order.front()));
    lobbies_.erase(l.id);
}

int Ranked::skill(uint64_t account) const {
    const Account* a = store_.by_id(account);
    if (!a) return 1000;
    const auto g = a->games.find(kRankedBoard);
    return g == a->games.end() ? 1000 : skill_for(g->second.rating, g->second.season_matches, a->streak);
}

std::vector<Ranked::Waiting> Ranked::pick(const std::vector<Waiting>& list, uint64_t now_ms) const {
    if (list.size() < 4) return {};
    std::vector<std::pair<int, size_t>> by_skill;  // and the place in list
    for (size_t i = 0; i < list.size(); ++i) by_skill.push_back({skill(list[i].account), i});
    std::sort(by_skill.begin(), by_skill.end());
    for (size_t i = 0; i < list.size(); ++i) {  // whoever has waited longest first
        const uint64_t waited = now_ms - list[i].since;
        const int reach = skill_reach(waited, queue_wait_s_);
        const size_t least = waited >= uint64_t(queue_wait_s_) * 1000 ? 4 : 8;
        size_t at = 0;
        while (by_skill[at].second != i) ++at;
        // The most players, and of those lobbies the closest one.
        for (size_t n = std::min<size_t>(8, list.size()); n >= least; --n) {
            int closest = reach + 1;
            size_t from = 0;
            for (size_t f = at + 1 >= n ? at + 1 - n : 0; f <= at && f + n <= by_skill.size(); ++f) {
                const int spread = by_skill[f + n - 1].first - by_skill[f].first;
                if (spread < closest) closest = spread, from = f;
            }
            if (closest > reach) continue;
            std::vector<Waiting> who;
            for (size_t k = from; k < from + n; ++k) who.push_back(list[by_skill[k].second]);
            std::sort(who.begin(), who.end(), [](const Waiting& a, const Waiting& b) { return a.order < b.order; });
            return who;
        }
    }
    return {};
}

void Ranked::tell_search(uint64_t now_ms) {
    for (Waiting& w : queue_) {
        if (w.told_at && now_ms - w.told_at < 5000) continue;
        const int mine = skill(w.account), reach = skill_reach(now_ms - w.since, queue_wait_s_);
        int others = 0;
        for (const Waiting& o : queue_)
            others += o.account != w.account && o.build == w.build && !shared(w.pool, o.pool).empty() && std::abs(skill(o.account) - mine) <= reach;
        char row[128];
        if (reach >= kAnyone) std::snprintf(row, sizeof row, "looking for any rating; %d in range", others);
        else std::snprintf(row, sizeof row, "looking for ratings %d to %d; %d in range", std::max(100, mine - reach) / 10 * 10, (mine + reach) / 10 * 10, others);
        if (w.told == row) continue;
        w.told = row;
        w.told_at = now_ms;
        OnMsg ev;
        on_msg_init(&ev, ON_EV_SEARCH, 0);
        on_put_str(&ev, ON_F_ROW, row);
        host_.push(w.account, ev);
    }
}

void Ranked::tick(uint64_t now_ms) {
    // Lobbies: 8 waiting who share a game and are close in skill, or 4+ after
    // the wait; how close widens the longer they wait. The game
    // that brings most players together forms the lobby; its matches draw from
    // every game the two players share.
    for (;;) {
        std::map<std::string, std::vector<Waiting>> by_game;
        for (const Waiting& w : queue_)
            for (const PoolGame& g : w.pool) by_game[w.build + "|" + g.id + "|" + g.disc].push_back(w);
        std::vector<Waiting> who;
        for (auto& [key, list] : by_game) {
            std::vector<Waiting> some = pick(list, now_ms);
            if (some.size() > who.size() || (!some.empty() && some.size() == who.size() && some.front().order < who.front().order))
                who = std::move(some);
        }
        if (who.empty()) break;
        for (const Waiting& w : who) leave(w.account);
        start_lobby(who, now_ms);
    }
    // Waiting players who left stop waiting.
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
                                [&](const Waiting& w) { return gone(w.account, now_ms, kGoneMs); }),
                 queue_.end());
    tell_search(now_ms);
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
