#include "social.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

static const char* kMagic = "NTMSOCIAL 1";

const char* tie_name(Tie t) {
    static const char* const names[] = {"none", "sent", "asked", "friends", "blocked"};
    return names[int(t)];
}

std::string clean_text(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            if (c >= 0x20 && c != 0x7F) out += char(c);
            else if (c == '\n' || c == '\t') out += ' ';
            ++i;
            continue;
        }
        const size_t n = c >= 0xC2 && c <= 0xDF ? 2 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
        uint32_t cp = n == 2 ? c & 0x1Fu : n == 3 ? c & 0x0Fu : c & 0x07u;
        bool ok = n != 0 && i + n <= s.size();
        for (size_t k = 1; ok && k < n; ++k) {
            const unsigned char d = static_cast<unsigned char>(s[i + k]);
            ok = (d & 0xC0) == 0x80;
            cp = cp << 6 | (d & 0x3Fu);
        }
        ok = ok && !(n == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) && !(n == 4 && (cp < 0x10000 || cp > 0x10FFFF));
        // Characters that reorder or hide the text around them, and the C1 controls.
        const bool sly = (cp >= 0x80 && cp < 0xA0) || (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E) ||
                         (cp >= 0x2060 && cp <= 0x206F) || cp == 0xFEFF;
        if (!ok) {
            ++i;
            continue;
        }
        if (!sly) out.append(s, i, n);
        i += n;
    }
    if (out.size() > kTextMost) {
        size_t n = kTextMost;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;  // not through a character
        out.resize(n);
    }
    const size_t a = out.find_first_not_of(' '), b = out.find_last_not_of(' ');
    return a == std::string::npos ? "" : out.substr(a, b - a + 1);
}

static std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> out(1);
    for (char c : line) {
        if (c == '\t') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

bool Social::load(const std::string& data_path, std::string& err) {
    path_ = data_path + ".social";
    pictures_ = data_path + ".pictures";
    std::ifstream f(path_);
    if (!f) return true;
    std::string line;
    if (!std::getline(f, line) || line != kMagic) {
        err = path_ + " is not a NativeTM server data file";
        return false;
    }
    int n = 1;
    try {
        while (std::getline(f, line)) {
            ++n;
            if (line.empty()) continue;
            const std::vector<std::string> v = split_tabs(line);
            const std::string& k = v[0];
            if (k == "friends" && v.size() == 3) {
                friends_.insert(pair_of(std::stoull(v[1]), std::stoull(v[2])));
            } else if (k == "ask" && v.size() == 3) {
                asks_.insert({std::stoull(v[1]), std::stoull(v[2])});
            } else if (k == "block" && v.size() == 3) {
                blocks_.insert({std::stoull(v[1]), std::stoull(v[2])});
            } else if (k == "said" && v.size() == 6) {
                const uint64_t from = std::stoull(v[1]), to = std::stoull(v[2]);
                const uint32_t id = uint32_t(std::stoul(v[3]));
                talks_[pair_of(from, to)].lines.push_back({id, std::stoll(v[4]), from, v[5]});
                next_line_ = std::max(next_line_, id + 1);
            } else if (k == "read" && v.size() == 4) {
                const uint64_t me = std::stoull(v[1]);
                talks_[pair_of(me, std::stoull(v[2]))].read[me] = uint32_t(std::stoul(v[3]));
            } else if (k == "picture" && v.size() == 5) {
                records_[std::stoull(v[1])] = {v[2], v[3], uint32_t(std::stoul(v[4]))};
            } else if (k == "seen" && v.size() == 3) {
                seen_[std::stoull(v[1])] = std::stoll(v[2]);
            } else {
                throw std::runtime_error("unknown line");
            }
        }
    } catch (const std::exception& e) {
        err = path_ + " line " + std::to_string(n) + ": " + e.what();
        return false;
    }
    return true;
}

bool Social::save(std::string& err) {
    dirty_ = false;
    if (path_.empty()) return true;
    const std::string tmp = path_ + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        f << kMagic << "\n";
        for (const Pair& p : friends_) f << "friends\t" << p.first << '\t' << p.second << "\n";
        for (const Pair& p : asks_) f << "ask\t" << p.first << '\t' << p.second << "\n";
        for (const Pair& p : blocks_) f << "block\t" << p.first << '\t' << p.second << "\n";
        for (const auto& [p, t] : talks_) {
            for (const ChatLine& l : t.lines)
                f << "said\t" << l.from << '\t' << (l.from == p.first ? p.second : p.first) << '\t' << l.id << '\t' << l.when << '\t' << l.text << "\n";
            for (const auto& [who, id] : t.read) f << "read\t" << who << '\t' << (who == p.first ? p.second : p.first) << '\t' << id << "\n";
        }
        for (const auto& [id, r] : records_) f << "picture\t" << id << '\t' << r.hash << '\t' << r.kind << '\t' << r.size << "\n";
        for (const auto& [id, when] : seen_) f << "seen\t" << id << '\t' << when << "\n";
        if (!f.flush()) {
            err = "cannot write " + tmp;
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, path_, ec);
    if (ec) err = "cannot replace " + path_;
    return !ec;
}

Tie Social::tie(uint64_t me, uint64_t them) const {
    if (blocks_.count({me, them})) return Tie::blocked;
    if (friends_.count(pair_of(me, them))) return Tie::friends;
    if (asks_.count({me, them})) return Tie::sent;
    if (asks_.count({them, me})) return Tie::asked;
    return Tie::none;
}

size_t Social::friend_count(uint64_t a) const {
    size_t n = 0;
    for (const Pair& p : friends_) n += p.first == a || p.second == a;
    return n;
}

std::string Social::ask(uint64_t me, uint64_t them) {
    if (me == them) return "that's you";
    if (blocks_.count({me, them})) return "unblock them first";
    if (friends_.count(pair_of(me, them)) || asks_.count({me, them})) return "";
    if (asks_.count({them, me})) return accept(me, them);
    size_t open = friend_count(me);
    for (const Pair& p : asks_) open += p.first == me;
    if (open >= kFriendsMost) return "you can have " + std::to_string(kFriendsMost) + " friends at most";
    // Someone who blocked you is never told about the request, and neither are you.
    asks_.insert({me, them});
    dirty_ = true;
    return "";
}

std::string Social::accept(uint64_t me, uint64_t them) {
    if (!asks_.count({them, me})) return "they haven't asked, or took it back";
    if (friend_count(me) >= kFriendsMost) return "you can have " + std::to_string(kFriendsMost) + " friends at most";
    if (friend_count(them) >= kFriendsMost) return "their friends list is full";
    asks_.erase({them, me});
    asks_.erase({me, them});
    friends_.insert(pair_of(me, them));
    dirty_ = true;
    return "";
}

std::string Social::part(uint64_t me, uint64_t them) {
    dirty_ = friends_.erase(pair_of(me, them)) + asks_.erase({me, them}) + asks_.erase({them, me}) > 0 || dirty_;
    return "";
}

std::string Social::block(uint64_t me, uint64_t them) {
    if (me == them) return "that's you";
    part(me, them);
    blocks_.insert({me, them});
    dirty_ = true;
    return "";
}

std::string Social::unblock(uint64_t me, uint64_t them) {
    dirty_ = blocks_.erase({me, them}) > 0 || dirty_;
    return "";
}

std::vector<std::pair<uint64_t, Tie>> Social::people(uint64_t me) const {
    std::vector<std::pair<uint64_t, Tie>> out;
    for (const Pair& p : asks_)
        if (p.second == me && !blocks_.count({me, p.first})) out.push_back({p.first, Tie::asked});
    for (const Pair& p : friends_)
        if (p.first == me || p.second == me) out.push_back({p.first == me ? p.second : p.first, Tie::friends});
    for (const Pair& p : asks_)
        if (p.first == me) out.push_back({p.second, Tie::sent});
    for (const Pair& p : blocks_)
        if (p.first == me) out.push_back({p.second, Tie::blocked});
    return out;
}

std::string Social::say(uint64_t from, uint64_t to, const std::string& text, int64_t when, uint32_t* id) {
    if (from == to) return "that's you";
    const std::string t = clean_text(text);
    if (t.empty()) return "there's nothing to send";
    if (blocks_.count({from, to})) return "unblock them first";
    if (blocks_.count({to, from})) return "they aren't taking messages from you";
    Talk& talk = talks_[pair_of(from, to)];
    if (!friends_.count(pair_of(from, to))) {
        int alone = 0;  // since they last answered
        for (auto l = talk.lines.rbegin(); l != talk.lines.rend() && l->from == from; ++l) ++alone;
        if (alone >= kStrangerMost) return "wait for an answer first, or until you're friends";
    }
    talk.lines.push_back({next_line_, when, from, t});
    if (id) *id = next_line_;
    talk.read[from] = next_line_++;
    while (talk.lines.size() > kTalkMost) talk.lines.pop_front();
    dirty_ = true;
    return "";
}

std::vector<ChatLine> Social::talk(uint64_t me, uint64_t them, uint32_t before, size_t most) const {
    std::vector<ChatLine> out;
    const auto it = talks_.find(pair_of(me, them));
    if (it == talks_.end()) return out;
    for (auto l = it->second.lines.rbegin(); l != it->second.lines.rend() && out.size() < most; ++l)
        if (!before || l->id < before) out.push_back(*l);
    return out;
}

int Social::unread(uint64_t me, uint64_t them) const {
    const auto it = talks_.find(pair_of(me, them));
    if (it == talks_.end() || blocks_.count({me, them})) return 0;
    const auto r = it->second.read.find(me);
    const uint32_t upto = r == it->second.read.end() ? 0 : r->second;
    int n = 0;
    for (const ChatLine& l : it->second.lines) n += l.from == them && l.id > upto;
    return n;
}

void Social::read(uint64_t me, uint64_t them) {
    const auto it = talks_.find(pair_of(me, them));
    if (it == talks_.end() || it->second.lines.empty()) return;
    uint32_t& upto = it->second.read[me];
    if (upto >= it->second.lines.back().id) return;
    upto = it->second.lines.back().id;
    dirty_ = true;
}

std::vector<uint64_t> Social::talked_with(uint64_t me) const {
    std::vector<std::pair<uint32_t, uint64_t>> found;
    for (const auto& [p, t] : talks_)
        if ((p.first == me || p.second == me) && !t.lines.empty()) found.push_back({t.lines.back().id, p.first == me ? p.second : p.first});
    std::sort(found.rbegin(), found.rend());
    std::vector<uint64_t> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
}

std::string Social::picture_path(uint64_t account, const std::string& kind) const {
    return pictures_ + "/" + std::to_string(account) + "." + kind;
}

const PictureRecord* Social::picture(uint64_t account) {
    const auto it = records_.find(account);
    if (it == records_.end()) return nullptr;
    std::error_code ec;
    if (fs::file_size(picture_path(account, it->second.kind), ec) != it->second.size || ec) {
        records_.erase(it);
        dirty_ = true;
        return nullptr;
    }
    return &it->second;
}

std::string Social::set_picture(uint64_t account, const PictureRecord& r, const std::vector<uint8_t>& bytes) {
    std::error_code ec;
    fs::create_directories(pictures_, ec);
    const std::string path = picture_path(account, r.kind), tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        if (!f.flush()) {
            f.close();
            fs::remove(tmp, ec);
            return "the server couldn't keep the picture";
        }
    }
    clear_picture(account);
    fs::rename(tmp, path, ec);
    if (ec) return "the server couldn't keep the picture";
    records_[account] = r;
    dirty_ = true;
    return "";
}

void Social::clear_picture(uint64_t account) {
    const auto it = records_.find(account);
    if (it == records_.end()) return;
    std::error_code ec;
    fs::remove(picture_path(account, it->second.kind), ec);
    records_.erase(it);
    dirty_ = true;
}

bool Social::read_picture(uint64_t account, std::vector<uint8_t>& out) {
    const PictureRecord* r = picture(account);
    if (!r) return false;
    out.resize(r->size);
    std::ifstream f(picture_path(account, r->kind), std::ios::binary);
    return bool(f.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
}

int64_t Social::last_seen(uint64_t account) const {
    const auto it = seen_.find(account);
    return it == seen_.end() ? 0 : it->second;
}

void Social::seen(uint64_t account, int64_t when) {
    int64_t& s = seen_[account];
    if (when - s >= 60) dirty_ = true;
    s = when;
}

void Social::forget(uint64_t account) {
    clear_picture(account);
    const auto drop = [&](std::set<Pair>& s) {
        for (auto it = s.begin(); it != s.end();) it = it->first == account || it->second == account ? s.erase(it) : std::next(it);
    };
    drop(friends_);
    drop(asks_);
    drop(blocks_);
    for (auto it = talks_.begin(); it != talks_.end();)
        it = it->first.first == account || it->first.second == account ? talks_.erase(it) : std::next(it);
    seen_.erase(account);
    dirty_ = true;
}
