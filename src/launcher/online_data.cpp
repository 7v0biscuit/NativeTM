#include "online_data.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nativetm::launcher {

static std::string capital(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = char(s[0] - 'a' + 'A');
    return s;
}

namespace {

bool starts(const std::string& s, const char* with) { return s.compare(0, std::strlen(with), with) == 0; }

std::string after(const std::string& s, const char* prefix) {
    return starts(s, prefix) ? s.substr(std::strlen(prefix)) : std::string();
}

std::string trimmed(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return s.substr(i);
}

// The rows a command prints are the lines that start with two spaces.
bool row_of(const std::string& printed, std::string& row) {
    if (printed.size() < 3 || printed.compare(0, 2, "  ") != 0) return false;
    row = printed.substr(2);
    return true;
}

// XP to reach a level: level n to n+1 takes 500 + 100 n (tools/server/rank.cpp).
long long xp_for(int level) {
    const long long n = std::max(0, level - 1);
    return 500 * n + 50 * n * (n + 1);
}

}  // namespace

static const char* const kTiers[] = {"Unplaced", "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion"};

int tier_step(const std::string& tier) {
    for (int i = 1; i < 7; ++i)
        if (tier == kTiers[i]) return i;
    return 0;
}

const char* tier_at(int step) { return kTiers[std::clamp(step, 0, 6)]; }

Rank rank_of(int rating) {
    // Tiers are 200 apart from Bronze's top at 900 (tools/server/rank.cpp).
    static const char* const parts[] = {" III", " II", " I"};
    Rank r;
    if (rating >= 1700) {
        r.tier = r.name = "Champion";
        r.step = 15;
        return r;
    }
    const int tier = rating < 900 ? 0 : (rating - 700) / 200, low = 700 + tier * 200, in = std::max(0, rating - low);
    const int part = in >= 134 ? 2 : in >= 67 ? 1 : 0;
    static const int edge[] = {0, 67, 134, 200};
    r.tier = kTiers[tier + 1];
    r.name = r.tier + parts[part];
    r.step = tier * 3 + part;
    r.share = float(in - edge[part]) / float(edge[part + 1] - edge[part]);
    r.next_at = low + edge[part + 1];
    r.next = part < 2 ? r.tier + parts[part + 1] : tier == 4 ? "Champion" : std::string(kTiers[tier + 2]) + " III";
    return r;
}

const OnlineProfile::Rating* OnlineProfile::ranked() const {
    for (const Rating& r : ratings)
        if (r.game == "ranked") return &r;
    return nullptr;
}

float share_of_level(int level, long long xp) {
    const long long from = xp_for(level), to = xp_for(level + 1);
    return std::clamp(float(xp - from) / float(std::max(1LL, to - from)), 0.f, 1.f);
}

float OnlineProfile::level_share() const { return share_of_level(level, xp); }

long long OnlineProfile::to_next() const { return std::max(0LL, xp_for(level + 1) - xp); }

bool read_profile(const std::vector<std::string>& printed, OnlineProfile& out) {
    OnlineProfile p;
    std::string row;
    for (const std::string& l : printed) {
        if (!row_of(l, row)) continue;
        if (p.name.empty()) {
            // "Name  level 4  (1830 XP)  Red Wheel, Rookie": read from the right,
            // as a name can hold spaces and the word level.
            const size_t at = row.rfind("  level ");
            int level = 0, used = 0;
            long long xp = 0;
            if (at == std::string::npos || at == 0 ||
                std::sscanf(row.c_str() + at, "  level %d  (%lld XP)%n", &level, &xp, &used) != 2 || used == 0)
                continue;
            p.name = row.substr(0, at);
            p.level = level;
            p.xp = xp;
            const std::string look = trimmed(row.substr(at + size_t(used)));
            const size_t space = look.find(' '), comma = look.find(", ");
            if (space != std::string::npos && comma != std::string::npos && space < comma) {
                p.colour = capital(look.substr(0, space));
                p.icon = capital(look.substr(space + 1, comma - space - 1));
                p.title = look.substr(comma + 2);
            }
            continue;
        }
        if (std::sscanf(row.c_str(), "form: %d wins in a row, best %d, highest rating %d", &p.streak, &p.best_streak, &p.peak) == 3) continue;
        char best[32] = "";
        if (std::sscanf(row.c_str(), "honours: %d lobbies won, best tier %31s", &p.lobbies_won, best) == 2) {
            p.best_tier = tier_step(best);
            continue;
        }
        if (std::sscanf(row.c_str(), "today: %d ranked matches, first win %31s", &p.today, best) == 2) {
            p.first_win = std::strcmp(best, "done") == 0;
            continue;
        }
        if (starts(row, "badge: season ")) {
            const size_t c1 = row.find(", "), c2 = c1 == std::string::npos ? c1 : row.find(", ", c1 + 2);
            if (c2 != std::string::npos)
                p.badges.push_back({std::atoi(row.c_str() + 14), row.substr(c1 + 2, c2 - c1 - 2), row.substr(c2 + 2)});
            continue;
        }
        if (const size_t at = row.find(": rating "); at != std::string::npos) {
            OnlineProfile::Rating r;
            char tier[32] = "";
            if (std::sscanf(row.c_str() + at, ": rating %d, %31[^,], %d ranked matches this season (%d won, %d lost)", &r.rating,
                            tier, &r.matches, &r.won, &r.lost) != 5)
                continue;
            r.game = row.substr(0, at);
            r.tier = tier;
            p.ratings.push_back(r);
            continue;
        }
        const bool won = row.find(" won against ") != std::string::npos;
        const char* const word = won ? " won against " : " lost against ";
        const size_t at = row.find(word), rated = row.rfind(" (rating ");
        if (at == std::string::npos || rated == std::string::npos || rated < at) continue;
        const size_t who = at + std::strlen(word);
        p.matches.push_back({row.substr(0, at), row.substr(who, rated - who), won, std::atoi(row.c_str() + rated + 9)});
    }
    if (p.name.empty()) return false;
    out = std::move(p);
    return true;
}

bool read_board(const std::vector<std::string>& printed, Board& out) {
    Board b;
    bool found = false;
    std::string row;
    for (const std::string& l : printed) {
        if (starts(l, "[nativetm] leaderboard ")) {
            found = true;
            const size_t at = l.find(", season ");
            b.season = at == std::string::npos ? "Preseason" : "Season " + std::to_string(std::atoi(l.c_str() + at + 9));
            continue;
        }
        if (!found || !row_of(l, row)) continue;
        row = trimmed(row);
        const size_t dot = row.find(". ");
        if (dot == std::string::npos) continue;
        BoardRow r;
        r.place = std::atoi(row.c_str());
        int used = 0;
        if (const size_t at = row.rfind("  rating "); at != std::string::npos && at > dot) {
            char tier[32] = "";
            if (std::sscanf(row.c_str() + at, "  rating %d  %31s%n", &r.score, tier, &used) != 2) continue;
            r.rank = tier;
            r.detail = trimmed(row.substr(at + size_t(used)));
            r.name = trimmed(row.substr(dot + 2, at - dot - 2));
        } else if (const size_t lv = row.rfind("  level "); lv != std::string::npos && lv > dot) {
            long long xp = 0;
            if (std::sscanf(row.c_str() + lv, "  level %d  (%lld XP)%n", &r.score, &xp, &used) != 2) continue;
            r.rank = trimmed(row.substr(lv + size_t(used)));
            r.detail = std::to_string(xp) + " XP";
            r.name = trimmed(row.substr(dot + 2, lv - dot - 2));
        } else {
            continue;
        }
        b.rows.push_back(std::move(r));
    }
    if (!found) return false;
    out = std::move(b);
    return true;
}

Lobby::Player* Lobby::find(const std::string& name) {
    for (Player& p : players)
        if (p.name == name) return &p;
    return nullptr;
}

std::vector<int> Lobby::bracket() const {
    if (players.empty()) return {};
    std::vector<int> order{1};
    while (order.size() < players.size()) {
        std::vector<int> next;
        const int sum = int(order.size()) * 2 + 1;
        for (int s : order) {
            next.push_back(s);
            next.push_back(sum - s);
        }
        order = next;
    }
    for (int& s : order) s = s <= int(players.size()) ? s - 1 : -1;
    return order;
}

// What the XP was for: "match 100 + win 50".
static void read_parts(Lobby::Earned& got, std::string rest) {
    while (!rest.empty()) {
        const size_t plus = rest.find(" + "), space = rest.substr(0, plus).rfind(' ');
        const std::string part = rest.substr(0, plus);
        if (space != std::string::npos && std::atoi(part.c_str() + space) > 0) got.parts.push_back({capital(part.substr(0, space)), std::atoi(part.c_str() + space)});
        rest = plus == std::string::npos ? "" : rest.substr(plus + 3);
    }
}

void lobby_line(Lobby& l, const std::string& text) {
    const auto say = [&](const std::string& news) {
        l.news.push_back(news);
        if (l.news.size() > 6) l.news.erase(l.news.begin());
    };
    const auto fresh = [&](Lobby::Stage stage) {
        const std::string me = l.me;
        l = Lobby{};
        l.me = me;
        l.stage = stage;
    };
    int id = 0, n = 0, used = 0;
    // "you: rating 1000 to 1024, Unplaced after 1; level 1 to 1, 300 XP; +300 XP: match 100 + win 50"
    char tier[32] = "";
    Lobby::Earned got;
    if (std::sscanf(text.c_str(), "you: rating %d to %d, %31s after %d; level %d to %d, %lld XP; +%d XP: %n", &got.rating_from, &got.rating_to,
                    tier, &got.matches, &got.level_from, &got.level_to, &got.total, &got.xp, &used) == 8 && used > 0) {
        got.known = true;
        got.tier = tier;
        read_parts(got, text.substr(size_t(used)));
        l.earned = got;
        return;
    }
    // "you: friendly; level 1 to 1, 50 XP; +50 XP: match 40 + win 10"
    used = 0;
    got = {};
    if (std::sscanf(text.c_str(), "you: friendly; level %d to %d, %lld XP; +%d XP: %n", &got.level_from, &got.level_to, &got.total, &got.xp, &used) == 4 && used > 0) {
        got.known = got.friendly = true;
        read_parts(got, text.substr(size_t(used)));
        l.earned = got;
        l.stage = Lobby::Stage::finished;  // it was the only match
        return;
    }
    used = 0;
    if (starts(text, "waiting for the match")) {
        const std::string who = l.waiting_for;
        fresh(Lobby::Stage::waiting);
        l.friendly = true;
        l.waiting_for = who;
        return;
    }
    if (const std::string who = after(text, "waiting for "); who.size() > 10 && who.rfind(" to answer") == who.size() - 10) {
        fresh(Lobby::Stage::waiting);
        l.friendly = true;
        l.waiting_for = who.substr(0, who.size() - 10);
        return;
    }
    if (starts(text, "waiting for players")) {
        fresh(Lobby::Stage::waiting);
        return;
    }
    if (const std::string look = after(text, "looking for "); !look.empty()) {
        const size_t semi = look.find("; ");
        if (semi == std::string::npos) return;
        l.in_range = std::atoi(look.c_str() + semi + 2);
        l.looking = starts(look, "ratings ") ? look.substr(8, semi - 8) : "any";
        return;
    }
    if (starts(text, "lobby of ")) {
        fresh(Lobby::Stage::between);
        l.friendly = text.size() > 10 && text.rfind(": friendly") == text.size() - 10;
        return;
    }
    if (std::sscanf(text.c_str(), " seed %d: %n", &n, &used) == 1 && used > 0) {
        const size_t at = text.rfind(" (rating ");
        if (at == std::string::npos || at < size_t(used)) return;
        Lobby::Player p;
        p.seed = n;
        p.name = text.substr(size_t(used), at - size_t(used));
        p.rating = std::atoi(text.c_str() + at + 9);
        l.players.push_back(p);
        return;
    }
    if (starts(text, "the draw: ")) {
        const std::string drawn = text.substr(10);
        const size_t comma = drawn.find(", ");
        l.game = drawn.substr(0, comma);
        l.level = comma == std::string::npos ? "" : drawn.substr(comma + 2);
        return;
    }
    used = 0;
    if (std::sscanf(text.c_str(), "match %d%n", &id, &used) == 1 && used > 0) {
        const std::string rest = text.substr(size_t(used));
        if (starts(rest, " against ")) {
            const size_t at = rest.rfind(" (controller ");
            if (at == std::string::npos) return;
            l.stage = Lobby::Stage::playing;
            l.earned = {};
            l.match = id;
            l.opponent = rest.substr(9, at - 9);
            l.controller = std::atoi(rest.c_str() + at + 13);
            l.replay = rest.find(", replayed", at) != std::string::npos;
            l.game.clear();
            l.level.clear();
            return;
        }
        std::string winner, loser;
        int won = 0, lost = 0;
        if (starts(rest, " void: ")) {
            const size_t semi = rest.rfind("; "), thru = rest.rfind(" goes through");
            if (semi == std::string::npos || thru == std::string::npos || thru < semi) return;
            winner = rest.substr(semi + 2, thru - semi - 2);
            if (id == l.match) loser = winner == l.opponent ? l.me : l.opponent;
            say(winner + " goes through: no agreed result, so ratings stay");
        } else if (starts(rest, ": ")) {
            const size_t beat = rest.find(" beat ");
            size_t rated = rest.rfind(" (ratings ");
            if (rated == std::string::npos) rated = rest.rfind(" (friendly)");
            if (beat == std::string::npos || rated == std::string::npos || rated < beat) return;
            winner = rest.substr(2, beat - 2);
            loser = rest.substr(beat + 6, rated - beat - 6);
            const size_t forfeit = loser.rfind(" by forfeit");
            const bool left = forfeit != std::string::npos && forfeit + 11 == loser.size();
            if (left) loser.erase(forfeit);
            std::sscanf(rest.c_str() + rated, " (ratings %d and %d)", &won, &lost);
            say(winner + " beat " + loser + (left ? ", who left" : ""));
        } else {
            return;
        }
        if (Lobby::Player* p = l.find(winner)) {
            ++p->wins;
            if (won) p->change += won - p->rating, p->rating = won;
        }
        if (Lobby::Player* p = l.find(loser)) {
            p->out = true;
            if (lost) p->change += lost - p->rating, p->rating = lost;
        }
        if (l.stage == Lobby::Stage::playing && id == l.match) {
            l.stage = Lobby::Stage::between;
            l.opponent.clear();
            l.game.clear();
            l.level.clear();
        }
        return;
    }
    used = 0;
    if (std::sscanf(text.c_str(), "%d. %n", &n, &used) == 1 && used > 0) {
        l.stage = Lobby::Stage::finished;
        l.opponent.clear();
        if (Lobby::Player* p = l.find(text.substr(size_t(used)))) p->place = n;
        return;
    }
    if (!text.empty()) {
        std::string t = text;
        t[0] = char(std::toupper(static_cast<unsigned char>(t[0])));
        say(t);
    }
}

std::string game_title(const std::string& id) {
    static const char* const names[][2] = {{"tm1", "Twisted Metal"},     {"tm2", "Twisted Metal 2"},
                                           {"tm3", "Twisted Metal III"}, {"tm4", "Twisted Metal 4"},
                                           {"smallbrawl", "Small Brawl"}, {"ranked", "Ranked"}};
    for (const auto& n : names)
        if (id == n[0]) return n[1];
    return id;
}

std::string ranked_text(const std::string& printed) { return after(printed, "[nativetm] ranked: "); }

std::string online_error(const std::string& printed) {
    std::string e = after(printed, "[nativetm] online: ");
    if (!e.empty()) e[0] = char(std::toupper(static_cast<unsigned char>(e[0])));
    return e;
}

Asked asked_for(const std::string& printed) {
    static const std::pair<const char*, Asked> all[] = {
        {"[nativetm] choose a name", Asked::new_name},
        {"[nativetm] choose a password", Asked::new_password},
        {"[nativetm] type the password again", Asked::password_again},
        {"[nativetm] enter your name", Asked::name},
        {"[nativetm] enter your password", Asked::password},
        {"[nativetm] enter your recovery code", Asked::recovery}};
    for (const auto& [words, what] : all)
        if (starts(printed, words)) return what;
    return Asked::nothing;
}

std::string recovery_code(const std::string& printed) {
    std::string code = after(printed, "[nativetm] recovery code: ");
    while (!code.empty() && std::isspace(static_cast<unsigned char>(code.back()))) code.pop_back();
    return code;
}

bool read_ways(const std::string& printed, bool& name, bool& discord, bool& github) {
    if (!starts(printed, "[nativetm] sign-in: ")) return false;
    const auto has = [&](const char* way) { return printed.find(std::string(way) + " yes") != std::string::npos; };
    name = has("name");
    discord = has("discord");
    github = has("github");
    return true;
}

}  // namespace nativetm::launcher
