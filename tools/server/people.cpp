// The server's side of friends, messages, profile pictures and invites to a
// friendly match.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "fields.h"
#include "picture.h"
#include "rank.h"
#include "server.h"
#include "unlocks.h"

extern "C" {
#include "monocypher.h"
}

constexpr uint64_t kInviteMs = 90000;       // how long an invitation stands
constexpr uint64_t kInviteQuietMs = 6000;   // the one who asked closed NativeTM
constexpr int kUploadsMost = 6;             // pictures coming in at once
constexpr int kPartsASecond = 4000;         // of a picture, to one player

static std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool Server::banned(const Account& a) const {
    for (const std::string& b : config_.banned)
        if (lower(b) == lower(a.name)) return true;
    return false;
}

bool Server::spend(Client& c, const OnMsg& req, double cost) {
    const uint64_t now = now_ms();
    if (c.tokens_ms) c.tokens = std::min(20.0, c.tokens + double(now - c.tokens_ms) / 1000.0);
    c.tokens_ms = now;
    if (c.tokens < cost) {
        reply_error(c, req, "that's a lot at once; try again in a moment");
        return false;
    }
    c.tokens -= cost;
    return true;
}

Account* Server::named(Client& c, const OnMsg& req) {
    const std::string name = field_str(req, ON_F_NAME);
    Account* a = store_.by_name(name);
    if (!a) reply_error(c, req, "nobody is called " + name);
    return a;
}

bool Server::online(uint64_t account) {
    for (auto& [k, c] : clients_)
        if (c->account == account && (c->watching || c->playing) && now_ms() - std::max(on_peer_last_heard(c->peer), c->opened_ms) < kWatchQuietMs)
            return true;
    return false;
}

// name, tie, presence, minutes since last seen (-1: not shown), unread
// messages, level, tier, rating, title, colour, picture's hash ("-": none).
// Only friends see whether someone is about.
std::string Server::person_row(uint64_t me, Account& them) {
    const Tie t = me ? social_.tie(me, them.id) : Tie::none;
    std::string presence = "hidden";
    long long minutes = -1;
    if (t == Tie::friends || me == them.id) {
        presence = ranked_.busy(them.id) ? "playing" : online(them.id) ? "online" : "away";
        if (presence == "away" && social_.last_seen(them.id)) minutes = std::max<long long>(0, (now_s() - social_.last_seen(them.id)) / 60);
    }
    const auto g = them.games.find(kRankedBoard);
    const PictureRecord* p = social_.picture(them.id);
    char row[320];
    std::snprintf(row, sizeof row, "%s\t%s\t%s\t%lld\t%d\t%d\t%s\t%d\t%s\t%s\t%s", them.name.c_str(), me == them.id ? "you" : tie_name(t),
                  presence.c_str(), minutes, me ? social_.unread(me, them.id) : 0, level_for_xp(them.xp),
                  g == them.games.end() ? "Unplaced" : tier_name(tier_for(g->second.rating, g->second.season_matches)),
                  g == them.games.end() ? 1000 : g->second.rating, unlock_name(UnlockKind::Title, them.title),
                  unlock_name(UnlockKind::Colour, them.colour), p ? p->hash.c_str() : "-");
    return row;
}

void Server::tell(uint64_t account, const char* action, const std::string& name, const std::string& text) {
    OnMsg ev;
    on_msg_init(&ev, ON_EV_PEOPLE, 0);
    on_put_str(&ev, ON_F_ACTION, action);
    on_put_str(&ev, ON_F_NAME, name.c_str());
    if (!text.empty()) on_put_str(&ev, ON_F_TEXT, text.c_str());
    for (auto& [k, c] : clients_)
        if (c->account == account && c->watching) on_peer_push(c->peer, &c->t, &ev, now_ms());
}

void Server::tell_friends(uint64_t account) {
    Account* a = store_.by_id(account);
    if (!a) return;
    for (const auto& [who, how] : social_.people(account))
        if (how == Tie::friends) tell(who, "changed", a->name);
}

void Server::watch(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    const bool was = online(a->id);
    c.watching = true;
    social_.seen(a->id, now_s());
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_str(&r, ON_F_NAME, a->name.c_str());
    on_peer_reply(c.peer, &c.t, &r);
    if (!was) tell_friends(a->id);
    // Someone may have asked while this menu was opening.
    for (const auto& [from, inv] : invites_)
        if (Account* f = inv.to == a->id ? store_.by_id(from) : nullptr) tell(a->id, "invite", f->name);
}

void Server::went_away(uint64_t account) {
    if (!store_.by_id(account) || online(account)) return;
    social_.seen(account, now_s());
    tell_friends(account);
}

void Server::find(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a || !spend(c, req)) return;
    std::string part = lower(field_str(req, ON_F_NAME));
    while (!part.empty() && part.front() == ' ') part.erase(0, 1);
    while (!part.empty() && part.back() == ' ') part.pop_back();
    if (part.size() < 2) {
        reply_error(c, req, "type at least two letters of the name");
        return;
    }
    // The exact name first, then names that start with it, then the rest.
    std::vector<std::pair<int, Account*>> found;
    for (Account* o : store_.all()) {
        const std::string n = lower(o->name);
        const size_t at = n.find(part);
        if (at == std::string::npos || banned(*o)) continue;
        found.push_back({n == part ? 0 : at == 0 ? 1 : 2, o});
    }
    std::sort(found.begin(), found.end(), [](const auto& x, const auto& y) {
        return x.first != y.first ? x.first < y.first : lower(x.second->name) < lower(y.second->name);
    });
    uint32_t first = 0;
    on_get_u32(&req, ON_F_MORE, &first);
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_u32(&r, ON_F_MORE, 0);  // room for it: rewritten below
    size_t i = first;
    const size_t most = std::min<size_t>(found.size(), 40);
    for (; i < most; ++i)
        if (r.len + 200 > ON_MSG_MAX || on_put_str(&r, ON_F_PERSON, person_row(a->id, *found[i].second).c_str()) != 0) break;
    const uint32_t more = i < most ? uint32_t(i) : 0;
    for (int b = 0; b < 4; ++b) r.buf[3 + b] = uint8_t(more >> (8 * b));
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::people(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    std::vector<uint64_t> who;
    for (const auto& [id, t] : social_.people(a->id)) who.push_back(id);
    for (uint64_t id : social_.talked_with(a->id))
        if (std::find(who.begin(), who.end(), id) == who.end()) who.push_back(id);
    uint32_t first = 0;
    on_get_u32(&req, ON_F_MORE, &first);
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_u32(&r, ON_F_MORE, 0);
    size_t i = first;
    for (; i < who.size(); ++i) {
        Account* o = store_.by_id(who[i]);
        if (!o) continue;
        if (r.len + 200 > ON_MSG_MAX || on_put_str(&r, ON_F_PERSON, person_row(a->id, *o).c_str()) != 0) break;
    }
    const uint32_t more = i < who.size() ? uint32_t(i) : 0;
    for (int b = 0; b < 4; ++b) r.buf[3 + b] = uint8_t(more >> (8 * b));
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::tie(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a || !spend(c, req)) return;
    Account* them = named(c, req);
    if (!them) return;
    const std::string action = field_str(req, ON_F_ACTION);
    const Tie before = social_.tie(them->id, a->id);
    std::string why;
    if (them == a) why = "that's you";
    else if (action == "add") why = social_.ask(a->id, them->id);
    else if (action == "accept") why = social_.accept(a->id, them->id);
    else if (action == "remove") why = social_.part(a->id, them->id);
    else if (action == "block") {
        why = social_.block(a->id, them->id);
        const auto theirs = invites_.find(them->id);
        if (theirs != invites_.end() && theirs->second.to == a->id) end_invite(them->id, them->name + " isn't there any more", false);
    } else if (action == "unblock") why = social_.unblock(a->id, them->id);
    else if (action == "report") {
        const PictureRecord* p = social_.picture(them->id);
        const std::string about = clean_text(field_str(req, ON_F_TEXT));
        const std::string line = a->name + " reported " + them->name + (about.empty() ? "" : ": " + about) +
                                 (p ? " (picture: " + social_.picture_path(them->id, p->kind) + ")" : "");
        std::ofstream(config_.data + ".reports.txt", std::ios::app) << now_s() << ' ' << line << "\n";
        std::printf("[server] %s\n", line.c_str());
        std::fflush(stdout);
    } else {
        why = "this server doesn't know that request";
    }
    if (!why.empty()) {
        reply_error(c, req, why);
        return;
    }
    // Nobody is told that they were blocked, or that someone they blocked asked.
    const Tie after = social_.tie(them->id, a->id);
    if (after != before && after != Tie::blocked)
        tell(them->id, after == Tie::asked ? "asked" : after == Tie::friends ? "friend" : "changed", a->name);
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_str(&r, ON_F_PERSON, person_row(a->id, *them).c_str());
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::talk(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    Account* them = a ? named(c, req) : nullptr;
    if (!them) return;
    uint32_t before = 0;
    on_get_u32(&req, ON_F_BEFORE, &before);
    if (!before) social_.read(a->id, them->id);  // opening the conversation reads it
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_u32(&r, ON_F_MORE, 0);
    uint32_t more = 0, last = 0;
    for (const ChatLine& l : social_.talk(a->id, them->id, before, 30)) {
        const std::string row = std::to_string(l.id) + "\t" + std::to_string(l.when) + "\t" + (l.from == a->id ? "me" : "them") + "\t" + l.text;
        if (on_put_str(&r, ON_F_ROW, row.c_str()) != 0) {
            more = last;
            break;
        }
        last = l.id;
    }
    if (!more && last && !social_.talk(a->id, them->id, last, 1).empty()) more = last;
    for (int b = 0; b < 4; ++b) r.buf[3 + b] = uint8_t(more >> (8 * b));
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::say(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a || !spend(c, req)) return;
    Account* them = named(c, req);
    if (!them) return;
    const std::string text = field_str(req, ON_F_TEXT);
    const std::string why = social_.say(a->id, them->id, text, now_s());
    if (!why.empty()) {
        reply_error(c, req, why);
        return;
    }
    tell(them->id, "message", a->name, clean_text(text));
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

// ---- Pictures ----

static std::string hash_of(const std::vector<uint8_t>& bytes) {
    uint8_t h[16];
    crypto_blake2b(h, sizeof h, bytes.data(), bytes.size());
    char s[33];
    for (int i = 0; i < 16; ++i) std::snprintf(s + 2 * i, 3, "%02x", h[i]);
    return s;
}

void Server::picture_put(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a || !spend(c, req, 4)) return;
    uint32_t size = 0;
    on_get_u32(&req, ON_F_SIZE, &size);
    const uint32_t most = uint32_t(config_.picture_limit_mb) << 20;
    if (!most) {
        reply_error(c, req, "this server doesn't take profile pictures");
        return;
    }
    if (size < 1 || size > most) {
        reply_error(c, req, "a picture can be " + std::to_string(config_.picture_limit_mb) + " MB at most");
        return;
    }
    int coming = 0;
    for (auto& [k, o] : clients_) coming += o->upload && o.get() != &c;
    if (coming >= kUploadsMost) {
        reply_error(c, req, "the server is busy with other pictures; try again in a minute");
        return;
    }
    c.upload = std::make_unique<Client::Upload>();
    c.upload->hash = field_str(req, ON_F_HASH);
    c.upload->bytes.resize(size);
    c.upload->missing = (size + ON_PART_BYTES - 1) / ON_PART_BYTES;
    c.upload->have.assign(c.upload->missing, false);
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::picture_part(Client& c, const uint8_t* part, size_t n) {
    if (!c.upload || n < 3) return;
    Client::Upload& u = *c.upload;
    const size_t at = size_t(part[0]) | size_t(part[1]) << 8;
    if (at >= u.have.size() || u.have[at]) return;
    if (n - 2 != std::min<size_t>(ON_PART_BYTES, u.bytes.size() - at * ON_PART_BYTES)) return;
    std::memcpy(&u.bytes[at * ON_PART_BYTES], part + 2, n - 2);
    u.have[at] = true;
    --u.missing;
}

void Server::picture_done(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    if (!c.upload) {
        reply_error(c, req, "send the picture first");
        return;
    }
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    if (c.upload->missing) {
        std::vector<uint8_t> want;
        for (size_t i = 0; i < c.upload->have.size() && want.size() < 2 * ON_WANT_MOST; ++i)
            if (!c.upload->have[i]) want.push_back(uint8_t(i)), want.push_back(uint8_t(i >> 8));
        on_put_u32(&r, ON_F_MORE, uint32_t(c.upload->missing));
        on_put_bytes(&r, ON_F_WANT, want.data(), want.size());
        on_peer_reply(c.peer, &c.t, &r);
        return;
    }
    const std::unique_ptr<Client::Upload> up = std::move(c.upload);
    nativetm::PictureInfo info;
    std::string why;
    if (hash_of(up->bytes) != up->hash) why = "the picture didn't arrive whole; try again";
    else if (nativetm::picture_info(up->bytes.data(), up->bytes.size(), info, why))
        why = social_.set_picture(a->id, {up->hash, info.kind, uint32_t(up->bytes.size())}, up->bytes);
    if (!why.empty()) {
        reply_error(c, req, why);
        return;
    }
    on_put_str(&r, ON_F_PERSON, person_row(a->id, *a).c_str());
    on_peer_reply(c.peer, &c.t, &r);
    tell_friends(a->id);
}

void Server::picture_clear(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    social_.clear_picture(a->id);
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_put_str(&r, ON_F_PERSON, person_row(a->id, *a).c_str());
    on_peer_reply(c.peer, &c.t, &r);
    tell_friends(a->id);
}

void Server::picture_get(Client& c, const OnMsg& req) {
    Account* them = named(c, req);
    if (!them) return;
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    const PictureRecord* p = social_.picture(them->id);
    // A picture already on its way to someone else is shared, not read again.
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    if (p)
        for (auto& [k, o] : clients_)
            if (o->picture && o->picture->size() == p->size && hash_of(*o->picture) == p->hash) {
                bytes = o->picture;
                break;
            }
    if (p && !bytes) {
        auto fresh = std::make_shared<std::vector<uint8_t>>();
        if (social_.read_picture(them->id, *fresh)) bytes = fresh;
    }
    if (p && bytes) {
        on_put_str(&r, ON_F_HASH, p->hash.c_str());
        on_put_str(&r, ON_F_KIND, p->kind.c_str());
        on_put_u32(&r, ON_F_SIZE, p->size);
        c.picture = bytes;
        c.picture_ms = now_ms();
    }
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::picture_want(Client& c, const uint8_t* want, size_t n) {
    if (!c.picture) return;
    const uint64_t now = now_ms();
    if (now - c.parts_ms >= 1000) c.parts_ms = now, c.parts = 0;
    c.picture_ms = now;
    for (size_t k = 0; k + 1 < n && k < 2 * ON_WANT_MOST && c.parts < kPartsASecond; k += 2, ++c.parts) {
        const size_t at = size_t(want[k]) | size_t(want[k + 1]) << 8, from = at * ON_PART_BYTES;
        if (from >= c.picture->size()) return;
        uint8_t part[2 + ON_PART_BYTES] = {want[k], want[k + 1]};
        const size_t len = std::min<size_t>(ON_PART_BYTES, c.picture->size() - from);
        std::memcpy(part + 2, c.picture->data() + from, len);
        OnMsg r;
        on_msg_init(&r, ON_RAW, 0);
        on_put_bytes(&r, ON_F_PART, part, len + 2);
        on_peer_send_raw(c.peer, &c.t, &r);
    }
}

// ---- Invitations ----

void Server::end_invite(uint64_t from, const std::string& tell_them, bool tell_invited) {
    const auto it = invites_.find(from);
    if (it == invites_.end()) return;
    const uint64_t to = it->second.to;
    invites_.erase(it);
    if (!tell_them.empty()) {
        OnMsg ev;
        on_msg_init(&ev, ON_EV_ERROR, 0);
        on_put_str(&ev, ON_F_ERROR, tell_them.c_str());
        if (Client* c = client_of(from)) on_peer_push(c->peer, &c->t, &ev, now_ms());
    }
    Account* a = store_.by_id(from);
    if (tell_invited && a) tell(to, "invite-over", a->name);
}

void Server::invite(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a || !spend(c, req, 2)) return;
    Account* them = named(c, req);
    if (!them) return;
    std::vector<PoolGame> pool;
    if (them == a) reply_error(c, req, "that's you");
    else if (social_.blocks(a->id, them->id)) reply_error(c, req, "unblock them first");
    else if (ranked_.busy(a->id)) reply_error(c, req, "you're already in a match, or looking for one");
    else if (ranked_.busy(them->id)) reply_error(c, req, them->name + " is in a match");
    // Someone who blocked you just never seems to be there.
    else if (!online(them->id) || social_.blocks(them->id, a->id)) reply_error(c, req, them->name + " isn't online");
    else if (!parse_pool(field_str(req, ON_F_POOL), pool)) reply_error(c, req, "the server couldn't read your list of games");
    else {
        end_invite(a->id, "", true);  // one at a time
        c.playing = true;
        invites_[a->id] = {them->id, field_str(req, ON_F_BUILD), std::move(pool), now_ms()};
        tell(them->id, "invite", a->name);
        OnMsg r;
        on_msg_init(&r, req.type, req.id);
        on_put_str(&r, ON_F_NAME, them->name.c_str());
        on_peer_reply(c.peer, &c.t, &r);
    }
}

void Server::invite_answer(Client& c, const OnMsg& req) {
    Account* a = signed_in(c, req);
    if (!a) return;
    Account* from = named(c, req);
    if (!from) return;
    const auto it = invites_.find(from->id);
    if (it == invites_.end() || it->second.to != a->id) {
        reply_error(c, req, from->name + " isn't waiting any more");
        return;
    }
    uint32_t yes = 0;
    on_get_u32(&req, ON_F_ANSWER, &yes);
    std::string why;
    if (!yes) {
        end_invite(from->id, a->name + " can't play now", true);
    } else {
        std::vector<PoolGame> pool;
        if (!parse_pool(field_str(req, ON_F_POOL), pool)) why = "the server couldn't read your list of games";
        else if (it->second.build != field_str(req, ON_F_BUILD)) why = "you and " + from->name + " need the same version of NativeTM";
        else {
            Invite inv = std::move(it->second);
            c.playing = true;
            why = ranked_.friendly(from->id, inv.pool, a->id, pool, now_ms());
            // Nothing starts: they hear why as well.
            if (!why.empty()) invites_[from->id] = std::move(inv);
        }
        if (why.empty()) {
            invites_.erase(from->id);
            tell(a->id, "invite-over", from->name);  // any other menu this player has open
        } else {
            end_invite(from->id, why, true);
        }
    }
    if (!why.empty()) {
        reply_error(c, req, why);
        return;
    }
    OnMsg r;
    on_msg_init(&r, req.type, req.id);
    on_peer_reply(c.peer, &c.t, &r);
}

void Server::check_invites() {
    if (invites_.empty()) return;
    const uint64_t now = now_ms();
    std::vector<std::pair<uint64_t, std::string>> over;
    for (const auto& [from, inv] : invites_) {
        Client* c = client_of(from);
        Account* to = store_.by_id(inv.to);
        if (!to || !c || !c->playing || now - std::max(on_peer_last_heard(c->peer), c->opened_ms) > kInviteQuietMs) over.push_back({from, ""});
        else if (now - inv.since > kInviteMs) over.push_back({from, to->name + " didn't answer"});
    }
    for (const auto& [from, why] : over) end_invite(from, why, true);
}
