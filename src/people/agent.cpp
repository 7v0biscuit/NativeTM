#include "agent.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "picture.h"

extern "C" {
#include "cli.h"
#include "monocypher.h"
#include "protocol.h"
#include "udp.h"
}

namespace fs = std::filesystem;
using nativetm::Picture;

namespace {

constexpr int kPictureSide = 384;                  // drawn at most this large
constexpr size_t kFramesMost = size_t(48) << 20;   // of one animation, decoded
constexpr uintmax_t kCacheMost = uintmax_t(400) << 20;  // decoded pictures kept on this PC

// Requests as they are typed or sent, read on a thread of their own.
struct Inbox {
    std::mutex mutex;
    std::deque<std::string> lines;
    bool closed = false;
};

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out(1);
    for (char c : line) {
        if (c == '\t') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

void print(const std::string& line) {
    std::fwrite((line + "\n").data(), 1, line.size() + 1, stdout);
    std::fflush(stdout);
}

std::string field(const OnMsg& m, uint8_t tag) {
    char buf[ON_MSG_MAX];
    return on_get_str(&m, tag, buf, sizeof buf) ? buf : "";
}

uint32_t number(const OnMsg& m, uint8_t tag) {
    uint32_t v = 0;
    on_get_u32(&m, tag, &v);
    return v;
}

// Every field with this tag, in order.
std::vector<std::string> rows(const OnMsg& m, uint8_t tag) {
    std::vector<std::string> out;
    for (size_t i = 0; i + 3 <= m.len;) {
        const size_t n = size_t(m.buf[i + 1]) | size_t(m.buf[i + 2]) << 8;
        if (m.buf[i] == tag) out.emplace_back(reinterpret_cast<const char*>(m.buf) + i + 3, n);
        i += 3 + n;
    }
    return out;
}

OnMsg message(uint8_t type) {
    OnMsg m;
    on_msg_init(&m, type, 0);
    return m;
}

std::string hash_of(const std::vector<uint8_t>& bytes) {
    uint8_t h[16];
    crypto_blake2b(h, sizeof h, bytes.data(), bytes.size());
    char s[33];
    for (int i = 0; i < 16; ++i) std::snprintf(s + 2 * i, 3, "%02x", h[i]);
    return s;
}

bool is_hash(const std::string& s) {
    return s.size() == 32 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// Paths go to and from the menu as UTF-8, whatever the system uses.
std::string utf8(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

class Agent {
public:
    Agent(int argc, char** argv) : argc_(argc), argv_(argv) {}

    int run() {
        auto inbox = std::make_shared<Inbox>();
        std::thread([inbox] {
            for (std::string l; std::getline(std::cin, l);) {
                if (!l.empty() && l.back() == '\r') l.pop_back();
                std::lock_guard<std::mutex> lock(inbox->mutex);
                inbox->lines.push_back(l);
            }
            std::lock_guard<std::mutex> lock(inbox->mutex);
            inbox->closed = true;
        }).detach();
        uint64_t retry_at = 0;
        unsigned wait = 2000;
        for (;;) {
            const uint64_t now = net_now_ms();
            if (!open_ && now >= retry_at) {
                if (connect()) {
                    wait = 2000;
                } else {
                    retry_at = net_now_ms() + wait;
                    wait = std::min(wait * 2, 60000u);
                }
            }
            std::string line;
            {
                std::lock_guard<std::mutex> lock(inbox->mutex);
                if (!inbox->lines.empty()) {
                    line = inbox->lines.front();
                    inbox->lines.pop_front();
                } else if (inbox->closed) {
                    break;  // the menu closed
                }
            }
            if (!line.empty()) {
                if (!open_ && connect()) wait = 2000;  // asked for something: don't wait to try again
                handle(line);
                continue;
            }
            if (open_) tend();
            net_sleep_ms(15);
        }
        if (open_) online_server_close(&conn_);
        return 0;
    }

private:
    bool connect() {
        // Its reasons go to the menu's log, not in front of the player each time it tries again.
        if (online_server_open(argc_, argv_, &conn_) != 0) {
            // Everything it held is closed already when no address answered.
            if (!said_offline_) print("offline");
            said_offline_ = true;
            return false;
        }
        open_ = true;
        dir_ = conn_.data_dir[0] ? conn_.data_dir : ".";
        name_.clear();
        if (online_server_auth(&conn_, 1) == 0) {
            const OnMsg q = message(ON_WATCH);
            OnMsg r;
            if (on_request(conn_.client, &q, &r, net_now_ms, net_sleep_ms) == 0) {
                why_ = field(r, ON_F_ERROR);
                name_ = field(r, ON_F_NAME);
            }
        }
        if (on_client_last_heard(conn_.client) == 0) {
            OnMsg r;
            const OnMsg q = message(ON_HELLO);
            if (on_request(conn_.client, &q, &r, net_now_ms, net_sleep_ms) != 0) {
                lost();
                return false;
            }
        }
        said_offline_ = false;
        last_ping_ = net_now_ms();
        print("ready\t" + name_);
        return true;
    }

    void lost() {
        online_server_close(&conn_);
        open_ = false;
        if (!said_offline_) print("offline");
        said_offline_ = true;
    }

    // Events, keep-alives, and noticing when the server is gone.
    void tend() {
        const uint64_t now = net_now_ms();
        OnMsg ev;
        while (on_poll_event(conn_.client, &ev, now)) event(ev);
        if (now - last_ping_ >= 4000) {
            const OnMsg ping = message(ON_RAW);
            on_client_send_raw(conn_.client, &ping);
            last_ping_ = now;
        }
        const uint64_t heard = on_client_last_heard(conn_.client);
        if (heard < now && now - heard > 14000) lost();
    }

    void event(const OnMsg& ev) {
        if (ev.type != ON_EV_PEOPLE) return;
        const std::string text = field(ev, ON_F_TEXT);
        print("event\t" + field(ev, ON_F_ACTION) + "\t" + field(ev, ON_F_NAME) + (text.empty() ? "" : "\t" + text));
    }

    bool ask(const OnMsg& q, OnMsg& r) {
        if (!open_) {
            why_ = "the NativeTM server didn't answer";
            return false;
        }
        if (on_request(conn_.client, &q, &r, net_now_ms, net_sleep_ms) != 0) {
            why_ = "the NativeTM server didn't answer";
            lost();
            return false;
        }
        why_ = field(r, ON_F_ERROR);
        return why_.empty();
    }

    void handle(const std::string& line) {
        const std::vector<std::string> v = split(line);
        const std::string &what = v[0], a = v.size() > 1 ? v[1] : "", b = v.size() > 2 ? v[2] : "", c = v.size() > 3 ? v[3] : "";
        why_.clear();
        bool ok = false;
        if (what == "people") ok = persons(ON_PEOPLE, "", "person", "people-end");
        else if (what == "find") ok = persons(ON_FIND, a, "found", "found-end\t" + a);
        else if (what == "see") ok = see(a);
        else if (what == "tie") ok = tie(a, b, c);
        else if (what == "talk") ok = talk(a);
        else if (what == "say") ok = say(a, b);
        else if (what == "no") ok = say_no(a);
        else if (what == "picture") ok = picture(a, b);
        else if (what == "picture-try") ok = picture_try(a);
        else if (what == "picture-set") ok = picture_set(a);
        else if (what == "picture-clear") ok = picture_clear();
        else why_ = "unknown request " + what;
        print(ok ? "done\t" + line : "failed\t" + what + "\t" + (why_.empty() ? "it didn't work" : why_));
    }

    bool persons(uint8_t type, const std::string& name, const char* tag, const std::string& end) {
        std::vector<std::string> all;
        uint32_t more = 0;
        do {
            OnMsg q = message(type), r;
            if (!name.empty()) on_put_str(&q, ON_F_NAME, name.c_str());
            if (more) on_put_u32(&q, ON_F_MORE, more);
            if (!ask(q, r)) return false;
            for (std::string& p : rows(r, ON_F_PERSON)) all.push_back(std::move(p));
            const uint32_t next = number(r, ON_F_MORE);
            more = next > more ? next : 0;
        } while (more);
        for (const std::string& p : all) print(std::string(tag) + "\t" + p);
        print(end);
        return true;
    }

    bool see(const std::string& name) {
        OnMsg q = message(ON_PROFILE_GET), r;
        on_put_str(&q, ON_F_NAME, name.c_str());
        on_put_u32(&q, ON_F_PERSON, 1);
        if (!ask(q, r)) return false;
        for (const std::string& p : rows(r, ON_F_PERSON)) print("seen\t" + p);
        for (const std::string& p : rows(r, ON_F_ROW)) print("row\t" + p);
        print("seen-end\t" + name);
        return true;
    }

    bool tie(const std::string& action, const std::string& name, const std::string& text) {
        OnMsg q = message(ON_TIE), r;
        on_put_str(&q, ON_F_ACTION, action.c_str());
        on_put_str(&q, ON_F_NAME, name.c_str());
        if (!text.empty()) on_put_str(&q, ON_F_TEXT, text.c_str());
        if (!ask(q, r)) return false;
        for (const std::string& p : rows(r, ON_F_PERSON)) print("now\t" + p);
        return true;
    }

    bool talk(const std::string& name) {
        std::vector<std::string> lines;  // newest first
        uint32_t before = 0;
        do {
            OnMsg q = message(ON_TALK), r;
            on_put_str(&q, ON_F_NAME, name.c_str());
            if (before) on_put_u32(&q, ON_F_BEFORE, before);
            if (!ask(q, r)) return false;
            for (std::string& l : rows(r, ON_F_ROW)) lines.push_back(std::move(l));
            const uint32_t more = number(r, ON_F_MORE);
            before = more && (!before || more < before) ? more : 0;
        } while (before && lines.size() < 60);
        for (auto l = lines.rbegin(); l != lines.rend(); ++l) print("line\t" + *l);
        print("talk-end\t" + name);
        return true;
    }

    bool say(const std::string& name, const std::string& text) {
        OnMsg q = message(ON_SAY), r;
        on_put_str(&q, ON_F_NAME, name.c_str());
        if (on_put_str(&q, ON_F_TEXT, text.c_str()) != 0) {
            why_ = "that message is too long";
            return false;
        }
        return ask(q, r);
    }

    bool say_no(const std::string& name) {
        OnMsg q = message(ON_INVITE_ANSWER), r;
        on_put_str(&q, ON_F_NAME, name.c_str());
        on_put_u32(&q, ON_F_ANSWER, 0);
        return ask(q, r);
    }

    // ---- Pictures ----

    fs::path cache_dir() const { return fs::path(dir_) / "pictures"; }

    // Decodes to a file the menu can read. The menu never reads a picture
    // someone else made itself: if one ever broke the decoder, only this
    // process would go, and it starts again.
    bool decode_to(const std::vector<uint8_t>& bytes, const fs::path& to) {
        Picture p;
        if (!nativetm::decode_picture(bytes.data(), bytes.size(), kPictureSide, kFramesMost, p, why_)) return false;
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        fs::path tmp = to;
        tmp += ".tmp";
        if (!nativetm::save_frames(tmp, p)) {
            fs::remove(tmp, ec);
            why_ = "there's no room to keep the picture";
            return false;
        }
        fs::rename(tmp, to, ec);
        if (ec) why_ = "the picture couldn't be kept";
        return !ec;
    }

    // Lets the oldest pictures go once they take too much room.
    void tidy() {
        struct Kept {
            fs::file_time_type when;
            uintmax_t size;
            fs::path path;
        };
        std::vector<Kept> kept;
        std::error_code ec;
        uintmax_t total = 0;
        for (fs::directory_iterator it(cache_dir(), ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().extension() != ".frames") continue;
            std::error_code e;
            kept.push_back({it->last_write_time(e), it->file_size(e), it->path()});
            total += kept.back().size;
        }
        std::sort(kept.begin(), kept.end(), [](const Kept& x, const Kept& y) { return x.when < y.when; });
        for (size_t i = 0; i < kept.size() && total > kCacheMost; ++i)
            if (fs::remove(kept[i].path, ec)) total -= kept[i].size;
    }

    bool picture(const std::string& name, const std::string& known) {
        const auto file = [&](const std::string& hash) { return cache_dir() / (hash + ".frames"); };
        std::error_code ec;
        if (is_hash(known) && fs::exists(file(known), ec)) {
            fs::last_write_time(file(known), fs::file_time_type::clock::now(), ec);  // used just now
            print("picture\t" + name + "\t" + known + "\t" + utf8(file(known)));
            return true;
        }
        OnMsg q = message(ON_PICTURE_GET), r;
        on_put_str(&q, ON_F_NAME, name.c_str());
        if (!ask(q, r)) return false;
        const std::string hash = field(r, ON_F_HASH);
        const size_t size = number(r, ON_F_SIZE);
        if (hash.empty() || !size) {
            print("picture\t" + name + "\t-\t");
            return true;
        }
        if (!is_hash(hash) || size > (size_t(64) << 20)) {
            why_ = "the server sent something that isn't a picture";
            return false;
        }
        if (!fs::exists(file(hash), ec)) {
            std::vector<uint8_t> bytes(size);
            if (!fetch(bytes)) return false;
            if (hash_of(bytes) != hash) {
                why_ = "the picture didn't arrive whole";
                return false;
            }
            if (!decode_to(bytes, file(hash))) return false;
            tidy();
        }
        print("picture\t" + name + "\t" + hash + "\t" + utf8(file(hash)));
        return true;
    }

    // Asks for the parts a few dozen at a time, more as long as all of them
    // arrive, and again for any that got lost.
    bool fetch(std::vector<uint8_t>& bytes) {
        const size_t parts = (bytes.size() + ON_PART_BYTES - 1) / ON_PART_BYTES;
        std::vector<bool> have(parts, false);
        size_t missing = parts, most = 24, from = 0;
        int empty = 0;
        while (missing) {
            std::vector<uint8_t> want;
            size_t asked = 0;
            while (from < parts && have[from]) ++from;
            for (size_t i = from; i < parts && asked < most; ++i)
                if (!have[i]) want.push_back(uint8_t(i)), want.push_back(uint8_t(i >> 8)), ++asked;
            OnMsg q = message(ON_RAW);
            on_put_bytes(&q, ON_F_WANT, want.data(), want.size());
            on_client_send_raw(conn_.client, &q);
            last_ping_ = net_now_ms();
            size_t got = 0;
            uint64_t last = net_now_ms();
            while (got < asked) {
                const uint64_t now = net_now_ms();
                OnMsg ev;
                bool any = false;
                while (on_poll_event(conn_.client, &ev, now)) {
                    any = true;
                    uint8_t part[ON_MSG_MAX];
                    size_t n = 0;
                    if (ev.type != ON_RAW) {
                        event(ev);
                    } else if (on_get_bytes(&ev, ON_F_PART, part, sizeof part, &n) && n > 2) {
                        const size_t at = size_t(part[0]) | size_t(part[1]) << 8;
                        if (at >= parts || have[at] || n - 2 != std::min<size_t>(ON_PART_BYTES, bytes.size() - at * ON_PART_BYTES)) continue;
                        std::memcpy(&bytes[at * ON_PART_BYTES], part + 2, n - 2);
                        have[at] = true;
                        --missing;
                        ++got;
                        last = now;
                    }
                }
                if (!any) {
                    if (now > last && now - last > (got ? 120u : 700u)) break;
                    net_sleep_ms(1);
                }
            }
            most = got == asked ? std::min<size_t>(ON_WANT_MOST, most + most / 2) : std::max<size_t>(8, got);
            empty = got ? 0 : empty + 1;
            if (empty > 12) {
                why_ = "the picture stopped arriving";
                return false;
            }
        }
        return true;
    }

    bool read_picture(const std::string& path, std::vector<uint8_t>& bytes) {
        std::error_code ec;
        const fs::path p = fs::u8path(path);
        const uintmax_t size = fs::file_size(p, ec);
        if (ec) {
            why_ = "that file can't be read";
            return false;
        }
        OnMsg q = message(ON_HELLO), r;
        if (!ask(q, r)) return false;
        const uint32_t most = number(r, ON_F_PICTURE_LIMIT);
        if (!most) {
            why_ = "this server doesn't take profile pictures";
            return false;
        }
        if (size > most) {
            why_ = "that file is " + std::to_string((size + (1 << 19)) >> 20) + " MB; the server takes up to " + std::to_string(most >> 20) + " MB";
            return false;
        }
        bytes = read_file(p);
        if (bytes.size() != size || bytes.empty()) why_ = "that file can't be read";
        return bytes.size() == size && !bytes.empty();
    }

    bool picture_try(const std::string& path) {
        std::vector<uint8_t> bytes;
        if (!read_picture(path, bytes)) return false;
        const fs::path to = cache_dir() / "try.frames";
        if (!decode_to(bytes, to)) return false;
        print("picture-tried\t" + utf8(to));
        return true;
    }

    bool picture_set(const std::string& path) {
        std::vector<uint8_t> bytes;
        if (!read_picture(path, bytes)) return false;
        const std::string hash = hash_of(bytes);
        // Checked here too, so a file that can't be shown is never sent.
        if (!decode_to(bytes, cache_dir() / (hash + ".frames"))) return false;
        OnMsg q = message(ON_PICTURE_PUT), r;
        on_put_u32(&q, ON_F_SIZE, uint32_t(bytes.size()));
        on_put_str(&q, ON_F_HASH, hash.c_str());
        if (!ask(q, r)) return false;
        const size_t parts = (bytes.size() + ON_PART_BYTES - 1) / ON_PART_BYTES;
        size_t most = 24, sent = 0, before = parts;
        int stuck = 0, said = -1;
        for (;;) {
            q = message(ON_PICTURE_DONE);
            if (!ask(q, r)) return false;
            const size_t missing = number(r, ON_F_MORE);
            if (!missing) break;
            const int percent = int(100 * (parts - std::min(parts, missing)) / parts);
            if (percent != said) print("sending\t" + std::to_string(said = percent));
            const size_t got = before - std::min(before, missing);
            if (sent) most = got >= sent ? std::min<size_t>(ON_WANT_MOST, most + most / 2) : std::max<size_t>(8, got);
            stuck = sent && !got ? stuck + 1 : 0;
            if (stuck > 12) {
                why_ = "the picture stopped going through";
                return false;
            }
            before = missing;
            uint8_t want[ON_MSG_MAX];
            size_t n = 0;
            on_get_bytes(&r, ON_F_WANT, want, sizeof want, &n);
            sent = 0;
            for (size_t k = 0; k + 1 < n && sent < most; k += 2, ++sent) {
                const size_t at = size_t(want[k]) | size_t(want[k + 1]) << 8, from = at * ON_PART_BYTES;
                if (from >= bytes.size()) break;
                uint8_t part[2 + ON_PART_BYTES] = {want[k], want[k + 1]};
                const size_t len = std::min<size_t>(ON_PART_BYTES, bytes.size() - from);
                std::memcpy(part + 2, &bytes[from], len);
                OnMsg raw = message(ON_RAW);
                on_put_bytes(&raw, ON_F_PART, part, len + 2);
                on_client_send_raw(conn_.client, &raw);
                if (sent % 16 == 15) net_sleep_ms(1);  // a little apart, so home routers keep up
            }
        }
        tidy();
        for (const std::string& p : rows(r, ON_F_PERSON)) print("mine\t" + p);
        return true;
    }

    bool picture_clear() {
        OnMsg r;
        const OnMsg q = message(ON_PICTURE_CLEAR);
        if (!ask(q, r)) return false;
        for (const std::string& p : rows(r, ON_F_PERSON)) print("mine\t" + p);
        return true;
    }

    int argc_;
    char** argv_;
    OnConn conn_ = {};
    bool open_ = false, said_offline_ = false;
    std::string name_, why_, dir_ = ".";
    uint64_t last_ping_ = 0;
};

}  // namespace

int people_agent(int argc, char** argv) {
    const int rc = Agent(argc, argv).run();
    std::fflush(stdout);
    // The thread reading requests may still be waiting in a read that can't be stopped.
    std::_Exit(rc);
}
