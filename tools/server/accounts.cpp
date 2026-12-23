// NativeTM's own accounts: a name and a password, with a recovery code for a
// lost password. The password never gets here: players' copies send a key made
// from it (src/online/password.h), and only a hash of that key is kept.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "fields.h"
#include "server.h"

extern "C" {
#include "monocypher.h"
#include "password.h"
#include "session.h"
}

namespace {

constexpr int64_t kTriesWindowS = 15 * 60;
constexpr size_t kTries = 10;           // wrong passwords for one account in that time
constexpr int64_t kSignUpsWindowS = 10 * 60;
constexpr size_t kSignUps = 60;         // new accounts on the whole server in that time
constexpr int kSignUpsPerClient = 3;

const char* const kWrong = "that name and password don't go together";
const char* const kWrongCode = "that name and recovery code don't go together";

std::string hex(const uint8_t* p, size_t n) {
    static const char* const d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

std::string hash_of(const uint8_t* p, size_t n) {
    uint8_t h[32];
    crypto_blake2b(h, sizeof h, p, n);
    return hex(h, sizeof h);
}

// Takes as long whatever differs.
bool same(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= unsigned(static_cast<unsigned char>(a[i] ^ b[i]));
    return diff == 0;
}

bool field_bytes(const OnMsg& m, uint8_t tag, uint8_t* out, size_t want) {
    size_t n = 0;
    return on_get_bytes(&m, tag, out, want, &n) && n == want;
}

// Letters and digits that can't be taken for one another: no I, L, O or U.
const char kLetters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

std::string new_recovery_code() {
    uint8_t r[16];
    if (on_random(r, sizeof r) != 0) return "";
    std::string s;
    for (int i = 0; i < 16; ++i) {
        if (i && i % 4 == 0) s += '-';
        s += kLetters[r[i] & 31];
    }
    return s;
}

// However it was typed: small letters, spaces, O for 0, I or L for 1.
std::string recovery_hash(const std::string& typed) {
    std::string s;
    for (unsigned char c : typed) {
        if (!std::isalnum(c)) continue;
        c = static_cast<unsigned char>(std::toupper(c));
        s += c == 'O' ? '0' : c == 'I' || c == 'L' ? '1' : char(c);
    }
    return hash_of(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

}  // namespace

bool Server::may_try(uint64_t account) {
    auto& t = wrong_tries_[account];
    while (!t.empty() && now_s() - t.front() >= kTriesWindowS) t.pop_front();
    return t.size() < kTries;
}

void Server::sign_up(Client& c, const OnMsg& req) {
    if (!config_.sign_up) {
        reply_error(c, req, "this server doesn't take new accounts");
        return;
    }
    const std::string name = field_str(req, ON_F_NAME);
    if (!valid_name(name)) {
        reply_error(c, req, "a name is 3 to 16 letters, digits, spaces, - and _");
        return;
    }
    if (!store_.name_free(name, 0)) {
        reply_error(c, req, "that name is taken");
        return;
    }
    uint8_t salt[ON_SALT_BYTES], key[ON_KEY_BYTES];
    if (!field_bytes(req, ON_F_KEY, key, sizeof key) || !field_bytes(req, ON_F_SALT, salt, sizeof salt)) {
        OnMsg r;  // only asking about the name
        on_msg_init(&r, req.type, req.id);
        on_peer_reply(c.peer, &c.t, &r);
        return;
    }
    while (!sign_ups_.empty() && now_s() - sign_ups_.front() >= kSignUpsWindowS) sign_ups_.pop_front();
    if (sign_ups_.size() >= kSignUps || c.sign_ups >= kSignUpsPerClient) {
        reply_error(c, req, "a lot of accounts were made just now; try again in a few minutes");
        return;
    }
    const std::string code = new_recovery_code();
    Account* a = code.empty() ? nullptr : store_.create_named(name);
    if (!a) {
        reply_error(c, req, "couldn't make the account");
        return;
    }
    sign_ups_.push_back(now_s());
    ++c.sign_ups;
    a->salt = hex(salt, sizeof salt);
    a->key_hash = hash_of(key, sizeof key);
    a->recovery_hash = recovery_hash(code);
    let_in(c, req, *a, code);
}

void Server::name_sign_in(Client& c, const OnMsg& req) {
    const std::string name = field_str(req, ON_F_NAME);
    Account* a = store_.by_name(name);
    if (a && a->key_hash.empty()) a = nullptr;  // a Discord or GitHub account
    uint8_t key[ON_KEY_BYTES];
    if (!field_bytes(req, ON_F_KEY, key, sizeof key)) {
        // The salt. A name with no password gets one too, always the same, so
        // the answer doesn't say which names have one.
        uint8_t salt[ON_SALT_BYTES];
        std::string low = name;
        for (char& ch : low) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        crypto_blake2b_keyed(salt, sizeof salt, secret_, sizeof secret_, reinterpret_cast<const uint8_t*>(low.data()), low.size());
        if (a)
            for (size_t i = 0; i < sizeof salt && a->salt.size() == 2 * sizeof salt; ++i)
                salt[i] = uint8_t(std::stoul(a->salt.substr(2 * i, 2), nullptr, 16));
        OnMsg r;
        on_msg_init(&r, req.type, req.id);
        on_put_bytes(&r, ON_F_SALT, salt, sizeof salt);
        on_peer_reply(c.peer, &c.t, &r);
        return;
    }
    if (a && !may_try(a->id)) {
        reply_error(c, req, "too many tries for that name; wait 15 minutes");
        return;
    }
    if (!a || !same(hash_of(key, sizeof key), a->key_hash)) {
        if (a) wrong_tries_[a->id].push_back(now_s());
        reply_error(c, req, kWrong);
        return;
    }
    wrong_tries_.erase(a->id);
    let_in(c, req, *a, "");
}

void Server::recover(Client& c, const OnMsg& req) {
    Account* a = store_.by_name(field_str(req, ON_F_NAME));
    if (a && a->key_hash.empty()) a = nullptr;
    uint8_t salt[ON_SALT_BYTES], key[ON_KEY_BYTES];
    if (!field_bytes(req, ON_F_KEY, key, sizeof key) || !field_bytes(req, ON_F_SALT, salt, sizeof salt)) {
        reply_error(c, req, "choose a new password");
        return;
    }
    // The code is far too long to guess, so wrong passwords don't stand in its way.
    if (!a || !same(recovery_hash(field_str(req, ON_F_RECOVERY)), a->recovery_hash)) {
        reply_error(c, req, kWrongCode);
        return;
    }
    const std::string code = new_recovery_code();
    if (code.empty()) {
        reply_error(c, req, "couldn't change the password");
        return;
    }
    a->salt = hex(salt, sizeof salt);
    a->key_hash = hash_of(key, sizeof key);
    a->recovery_hash = recovery_hash(code);
    store_.drop_tokens(a->id);  // whoever knew the old password is signed out
    for (auto& [k, other] : clients_)
        if (other->account == a->id) {
            other->account = 0;
            other->token.clear();
        }
    wrong_tries_.erase(a->id);
    let_in(c, req, *a, code);
}
