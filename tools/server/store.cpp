#include "store.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

extern "C" {
#include "monocypher.h"
#include "session.h"
}

static const char* kMagic = "NTMSTORE 1";

bool valid_name(const std::string& n) {
    if (n.size() < 3 || n.size() > 16 || n.front() == ' ' || n.back() == ' ') return false;
    for (unsigned char c : n)
        if (!std::isalnum(c) && c != ' ' && c != '-' && c != '_') return false;
    return true;
}

static std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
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

static std::string token_hash(const std::string& token) {
    uint8_t h[32];
    crypto_blake2b(h, sizeof h, (const uint8_t*)token.data(), token.size());
    return hex(h, sizeof h);
}

static std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == '\t') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

bool Store::load(const std::string& path, std::string& err) {
    path_ = path;
    accounts_.clear();
    tokens_.clear();
    past.clear();
    next_id_ = 1;
    season = 0;
    std::ifstream f(path);
    if (!f) return true;  // a new server
    std::string line;
    if (!std::getline(f, line) || line != kMagic) {
        err = path + " is not a NativeTM server data file";
        return false;
    }
    int n = 1;
    try {
        while (std::getline(f, line)) {
            ++n;
            if (line.empty()) continue;
            std::vector<std::string> v = split_tabs(line);
            const std::string& k = v[0];
            if (k == "season" && v.size() == 2) {
                season = std::stoi(v[1]);
            } else if (k == "account" && v.size() == 10) {
                auto a = std::make_unique<Account>();
                a->id = std::stoull(v[1]);
                a->provider = v[2];
                a->provider_user = v[3];
                a->name = v[4];
                a->icon = std::stoi(v[5]);
                a->colour = std::stoi(v[6]);
                a->title = std::stoi(v[7]);
                a->xp = std::stoll(v[8]);
                a->name_season = std::stoi(v[9]);
                next_id_ = std::max(next_id_, a->id + 1);
                accounts_[a->id] = std::move(a);
            } else if (k == "password" && v.size() == 5) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("password line for a missing account");
                a->salt = v[2];
                a->key_hash = v[3];
                a->recovery_hash = v[4];
            } else if (k == "form" && v.size() == 6) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("form line for a missing account");
                a->last_win_day = std::stoll(v[2]);
                a->streak = std::stoi(v[3]);
                a->best_streak = std::stoi(v[4]);
                a->peak = std::stoi(v[5]);
            } else if (k == "friendlies" && v.size() == 4) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("friendlies line for a missing account");
                a->friendly_day = std::stoll(v[2]);
                a->friendlies = std::stoi(v[3]);
            } else if (k == "lobbies" && v.size() == 3) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("lobbies line for a missing account");
                a->lobbies_won = std::stoi(v[2]);
            } else if (k == "game" && v.size() == 8) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("game line for a missing account");
                GameStats& g = a->games[v[2]];
                g.rating = std::stoi(v[3]);
                g.season_matches = std::stoi(v[4]);
                g.wins = std::stoi(v[5]);
                g.losses = std::stoi(v[6]);
                g.best_tier = std::stoi(v[7]);
            } else if (k == "badge" && v.size() == 5) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("badge line for a missing account");
                a->badges.push_back({std::stoi(v[2]), v[3], std::stoi(v[4])});
            } else if (k == "history" && v.size() == 7) {
                Account* a = by_id(std::stoull(v[1]));
                if (!a) throw std::runtime_error("history line for a missing account");
                a->history.push_back({std::stoll(v[2]), v[3], std::stoull(v[4]), v[5] == "1", std::stoi(v[6])});
            } else if (k == "past" && v.size() == 10) {
                past.push_back({std::stoi(v[1]), v[2], std::stoull(v[3]), v[4], std::stoi(v[5]), std::stoi(v[6]),
                                std::stoi(v[7]), std::stoi(v[8]), std::stoi(v[9])});
            } else if (k == "token" && v.size() == 3) {
                tokens_[v[1]] = std::stoull(v[2]);
            } else {
                throw std::runtime_error("unknown line");
            }
        }
    } catch (const std::exception& e) {
        err = path + " line " + std::to_string(n) + ": " + e.what();
        return false;
    }
    return true;
}

bool Store::save(std::string& err) {
    if (path_.empty()) return true;
    const std::string tmp = path_ + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) {
            err = "cannot write " + tmp;
            return false;
        }
        f << kMagic << "\n" << "season\t" << season << "\n";
        for (auto& [id, a] : accounts_) {
            f << "account\t" << id << '\t' << a->provider << '\t' << a->provider_user << '\t' << a->name << '\t'
              << a->icon << '\t' << a->colour << '\t' << a->title << '\t' << a->xp << '\t' << a->name_season << "\n";
            if (!a->key_hash.empty())
                f << "password\t" << id << '\t' << a->salt << '\t' << a->key_hash << '\t' << a->recovery_hash << "\n";
            if (a->last_win_day >= 0 || a->best_streak || a->peak)
                f << "form\t" << id << '\t' << a->last_win_day << '\t' << a->streak << '\t' << a->best_streak << '\t' << a->peak << "\n";
            if (a->friendlies) f << "friendlies\t" << id << '\t' << a->friendly_day << '\t' << a->friendlies << "\n";
            if (a->lobbies_won) f << "lobbies\t" << id << '\t' << a->lobbies_won << "\n";
            for (auto& [game, g] : a->games)
                f << "game\t" << id << '\t' << game << '\t' << g.rating << '\t' << g.season_matches << '\t' << g.wins
                  << '\t' << g.losses << '\t' << g.best_tier << "\n";
            for (auto& b : a->badges) f << "badge\t" << id << '\t' << b.season << '\t' << b.game << '\t' << b.tier << "\n";
            for (auto& h : a->history)
                f << "history\t" << id << '\t' << h.when << '\t' << h.game << '\t' << h.opponent << '\t'
                  << (h.won ? 1 : 0) << '\t' << h.rating_after << "\n";
        }
        for (auto& r : past)
            f << "past\t" << r.season << '\t' << r.game << '\t' << r.account << '\t' << r.name << '\t' << r.rating
              << '\t' << r.matches << '\t' << r.wins << '\t' << r.losses << '\t' << r.tier << "\n";
        for (auto& [hash, id] : tokens_) f << "token\t" << hash << '\t' << id << "\n";
        f.flush();
        if (!f) {
            err = "cannot write " + tmp;
            return false;
        }
    }
#ifdef _WIN32
    std::remove(path_.c_str());  // Windows won't rename over an existing file
#endif
    if (std::rename(tmp.c_str(), path_.c_str()) != 0) {
        err = "cannot replace " + path_;
        return false;
    }
    return true;
}

bool Store::name_free(const std::string& name, uint64_t who) const {
    const std::string l = lower(name);
    for (auto& [id, a] : accounts_)
        if (id != who && lower(a->name) == l) return false;
    return true;
}

int best_tier_ever(const Account& a) {
    int best = 0;
    for (const auto& [game, g] : a.games) best = std::max(best, g.best_tier);
    for (const Badge& b : a.badges) best = std::max(best, b.tier);
    return best;
}

Account* Store::create(const std::string& provider, const std::string& user, const std::string& name) {
    if (!valid_name(name) || !name_free(name, 0) || by_provider(provider, user)) return nullptr;
    auto a = std::make_unique<Account>();
    a->id = next_id_++;
    a->provider = provider;
    a->provider_user = user;
    a->name = name;
    a->name_season = season;
    Account* p = a.get();
    accounts_[p->id] = std::move(a);
    return p;
}

Account* Store::create_named(const std::string& name) {
    uint8_t r[16];
    if (on_random(r, sizeof r) != 0) return nullptr;
    return create("name", hex(r, sizeof r), name);
}

bool Store::rename(Account* a, const std::string& name) {
    if (!valid_name(name) || !name_free(name, a->id)) return false;
    a->name = name;
    return true;
}

Account* Store::by_id(uint64_t id) {
    auto it = accounts_.find(id);
    return it == accounts_.end() ? nullptr : it->second.get();
}

Account* Store::by_provider(const std::string& provider, const std::string& user) {
    for (auto& [id, a] : accounts_)
        if (a->provider == provider && a->provider_user == user) return a.get();
    return nullptr;
}

Account* Store::by_name(const std::string& name) {
    const std::string l = lower(name);
    for (auto& [id, a] : accounts_)
        if (lower(a->name) == l) return a.get();
    return nullptr;
}

void Store::remove(uint64_t id) {
    drop_tokens(id);
    accounts_.erase(id);
}

std::vector<Account*> Store::all() {
    std::vector<Account*> v;
    for (auto& [id, a] : accounts_) v.push_back(a.get());
    return v;
}

std::string Store::issue_token(uint64_t id) {
    uint8_t r[24];
    if (on_random(r, sizeof r) != 0) return "";
    const std::string token = hex(r, sizeof r);
    tokens_[token_hash(token)] = id;
    return token;
}

Account* Store::account_for_token(const std::string& token) {
    auto it = tokens_.find(token_hash(token));
    return it == tokens_.end() ? nullptr : by_id(it->second);
}

void Store::drop_token(const std::string& token) { tokens_.erase(token_hash(token)); }

void Store::drop_tokens(uint64_t id) {
    for (auto it = tokens_.begin(); it != tokens_.end();)
        it = it->second == id ? tokens_.erase(it) : std::next(it);
}

void Store::end_seasons(int to) {
    while (season < to) {
        for (auto& [id, a] : accounts_) {
            for (auto& [game, g] : a->games) {
                if (g.season_matches >= 10) {
                    const int tier = std::max(g.best_tier, int(tier_for(g.rating, g.season_matches)));
                    a->badges.push_back({season, game, tier});
                    past.push_back({season, game, id, a->name, g.rating, g.season_matches, g.wins, g.losses, tier});
                }
                g.rating = season_reset(g.rating);
                g.season_matches = g.wins = g.losses = g.best_tier = 0;
            }
        }
        ++season;
    }
}
