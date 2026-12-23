// What players share with each other: friends, blocks, private messages and
// profile pictures. Kept beside the accounts in a file of its own
// (<data>.social), and pictures as the files players chose, unchanged, in the
// folder <data>.pictures.
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

// How one player stands with another, seen from the first.
enum class Tie { none, sent, asked, friends, blocked };
const char* tie_name(Tie t);

struct ChatLine {
    uint32_t id = 0;
    int64_t when = 0;
    uint64_t from = 0;
    std::string text;
};

struct PictureRecord {
    std::string hash, kind;  // kind: png, jpg or gif
    uint32_t size = 0;
};

// A message as it is kept: one line of valid UTF-8 without control
// characters, trimmed, at most kTextMost bytes. "" when nothing is left.
constexpr size_t kTextMost = 400;
std::string clean_text(const std::string& s);

class Social {
public:
    static constexpr size_t kFriendsMost = 200;
    static constexpr size_t kTalkMost = 200;      // messages kept between two players
    static constexpr int kStrangerMost = 3;       // messages to someone who hasn't answered and isn't a friend

    // A missing file is a new server; anything unreadable is an error.
    bool load(const std::string& data_path, std::string& err);
    bool save(std::string& err);
    bool dirty() const { return dirty_; }

    Tie tie(uint64_t me, uint64_t them) const;
    bool blocks(uint64_t who, uint64_t whom) const { return blocks_.count({who, whom}) != 0; }
    // Each returns "" when done, else why not.
    std::string ask(uint64_t me, uint64_t them);  // asks, or says yes to someone who asked first
    std::string accept(uint64_t me, uint64_t them);
    std::string part(uint64_t me, uint64_t them);  // takes back a request, says no to one, or ends a friendship
    std::string block(uint64_t me, uint64_t them);
    std::string unblock(uint64_t me, uint64_t them);
    // Everyone `me` has a tie with, apart from those only talked to.
    std::vector<std::pair<uint64_t, Tie>> people(uint64_t me) const;

    std::string say(uint64_t from, uint64_t to, const std::string& text, int64_t when, uint32_t* id = nullptr);
    // The messages before id `before` (0: the newest), newest first, at most `most`.
    std::vector<ChatLine> talk(uint64_t me, uint64_t them, uint32_t before, size_t most) const;
    int unread(uint64_t me, uint64_t them) const;
    void read(uint64_t me, uint64_t them);  // has seen everything so far
    // Who wrote to `me`, or was written to, latest first.
    std::vector<uint64_t> talked_with(uint64_t me) const;

    // The picture of an account, or nullptr. One whose file is gone (the
    // server's owner took it away) counts as none.
    const PictureRecord* picture(uint64_t account);
    std::string set_picture(uint64_t account, const PictureRecord& r, const std::vector<uint8_t>& bytes);
    void clear_picture(uint64_t account);
    bool read_picture(uint64_t account, std::vector<uint8_t>& out);
    std::string picture_path(uint64_t account, const std::string& kind) const;

    int64_t last_seen(uint64_t account) const;
    void seen(uint64_t account, int64_t when);
    void forget(uint64_t account);  // a deleted account leaves nothing behind

private:
    using Pair = std::pair<uint64_t, uint64_t>;
    static Pair pair_of(uint64_t a, uint64_t b) { return a < b ? Pair{a, b} : Pair{b, a}; }
    size_t friend_count(uint64_t a) const;
    struct Talk {
        std::deque<ChatLine> lines;  // oldest first
        std::map<uint64_t, uint32_t> read;  // account -> the last message it has seen
    };

    std::string path_, pictures_;
    std::set<Pair> friends_;  // lower id first
    std::set<Pair> asks_;     // who asked, whom
    std::set<Pair> blocks_;   // who blocks, whom
    std::map<Pair, Talk> talks_;
    std::map<uint64_t, PictureRecord> records_;
    std::map<uint64_t, int64_t> seen_;
    uint32_t next_line_ = 1;
    bool dirty_ = false;
};
