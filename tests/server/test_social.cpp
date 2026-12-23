// Friends, blocks, messages and pictures as the server keeps them.
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "../testing.h"
#include "social.h"

namespace fs = std::filesystem;

namespace {
struct Folder {
    fs::path dir = fs::temp_directory_path() / "nativetm_social_test";
    Folder() { fs::remove_all(dir), fs::create_directories(dir); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    std::string data() const { return (dir / "s.dat").string(); }
};
}  // namespace

TEST(asking_and_accepting_makes_friends) {
    Social s;
    CHECK_EQ(s.ask(1, 2), std::string());
    CHECK(s.tie(1, 2) == Tie::sent);
    CHECK(s.tie(2, 1) == Tie::asked);
    CHECK(!s.accept(1, 2).empty());  // the one who asked can't say yes
    CHECK_EQ(s.accept(2, 1), std::string());
    CHECK(s.tie(1, 2) == Tie::friends);
    CHECK(s.tie(2, 1) == Tie::friends);
    s.part(2, 1);
    CHECK(s.tie(1, 2) == Tie::none);
    CHECK(!s.ask(1, 1).empty());
}

TEST(asking_someone_who_asked_first_says_yes) {
    Social s;
    s.ask(1, 2);
    CHECK_EQ(s.ask(2, 1), std::string());
    CHECK(s.tie(1, 2) == Tie::friends);
}

TEST(a_block_ends_the_friendship_and_stops_messages) {
    Social s;
    s.ask(1, 2);
    s.accept(2, 1);
    s.block(2, 1);
    CHECK(s.tie(2, 1) == Tie::blocked);
    CHECK(s.tie(1, 2) == Tie::none);  // and isn't told
    CHECK(!s.say(1, 2, "hello", 10).empty());
    CHECK(!s.say(2, 1, "hello", 10).empty());
    CHECK_EQ(s.ask(1, 2), std::string());
    CHECK_EQ(s.people(2).size(), size_t(1));  // only the block: the request doesn't show
    s.unblock(2, 1);
    CHECK(s.tie(2, 1) == Tie::asked);
}

TEST(messages_are_unread_until_they_are_opened) {
    Social s;
    CHECK_EQ(s.say(1, 2, "one", 10), std::string());
    CHECK_EQ(s.say(1, 2, "two", 11), std::string());
    CHECK_EQ(s.unread(2, 1), 2);
    CHECK_EQ(s.unread(1, 2), 0);
    const auto lines = s.talk(2, 1, 0, 10);
    CHECK_EQ(lines.size(), size_t(2));
    CHECK_EQ(lines[0].text, std::string("two"));
    CHECK_EQ(s.talk(2, 1, lines[0].id, 10).size(), size_t(1));
    s.read(2, 1);
    CHECK_EQ(s.unread(2, 1), 0);
}

TEST(strangers_get_three_messages_until_an_answer) {
    Social s;
    for (int i = 0; i < 3; ++i) CHECK_EQ(s.say(1, 2, "hey", i), std::string());
    CHECK(!s.say(1, 2, "hey", 4).empty());
    CHECK_EQ(s.say(2, 1, "hi", 5), std::string());
    CHECK_EQ(s.say(1, 2, "want to play?", 6), std::string());
    s.ask(1, 2);
    s.accept(2, 1);
    for (int i = 0; i < 10; ++i) CHECK_EQ(s.say(1, 2, "hey", 10 + i), std::string());
}

TEST(only_the_last_messages_are_kept) {
    Social s;
    s.ask(1, 2);
    s.accept(2, 1);
    for (int i = 0; i < 250; ++i) s.say(1, 2, "m" + std::to_string(i), i);
    const auto lines = s.talk(1, 2, 0, 1000);
    CHECK_EQ(lines.size(), Social::kTalkMost);
    CHECK_EQ(lines[0].text, std::string("m249"));
}

TEST(text_is_cleaned) {
    CHECK_EQ(clean_text("  hi\tthere\n "), std::string("hi there"));
    CHECK_EQ(clean_text("a\x1b[31mb"), std::string("a[31mb"));
    CHECK_EQ(clean_text("na\xc3\xafve"), std::string("na\xc3\xafve"));
    CHECK_EQ(clean_text("bad\xff\xc3"), std::string("bad"));
    CHECK_EQ(clean_text("x\xe2\x80\xaey"), std::string("xy"));  // a right-to-left override
    std::string most(kTextMost - 1, 'a');
    CHECK_EQ(clean_text(most + "\xc3\xaf"), most);  // never half a character
    CHECK_EQ(clean_text(" \n\t "), std::string());
}

TEST(everything_survives_a_restart) {
    Folder f;
    std::string err;
    {
        Social s;
        CHECK(s.load(f.data(), err));
        s.ask(1, 2);
        s.accept(2, 1);
        s.ask(3, 1);
        s.block(1, 4);
        s.say(2, 1, "see you at eight", 77);
        s.seen(2, 1000);
        CHECK_EQ(s.set_picture(2, {"abcd", "gif", 5}, {1, 2, 3, 4, 5}), std::string());
        CHECK(s.dirty());
        CHECK(s.save(err));
        CHECK(!s.dirty());
    }
    Social s;
    CHECK(s.load(f.data(), err));
    CHECK(s.tie(1, 2) == Tie::friends);
    CHECK(s.tie(1, 3) == Tie::asked);
    CHECK(s.tie(1, 4) == Tie::blocked);
    CHECK_EQ(s.unread(1, 2), 1);
    CHECK_EQ(s.talk(1, 2, 0, 5)[0].text, std::string("see you at eight"));
    CHECK_EQ(s.last_seen(2), int64_t(1000));
    std::vector<uint8_t> bytes;
    CHECK(s.read_picture(2, bytes));
    CHECK_EQ(bytes.size(), size_t(5));
    uint32_t id = 0;
    s.say(1, 2, "ok", 80, &id);
    CHECK(id > s.talk(1, 2, id, 5)[0].id);
}

TEST(a_picture_the_owner_deleted_is_gone) {
    Folder f;
    std::string err;
    Social s;
    s.load(f.data(), err);
    s.set_picture(7, {"aa", "png", 3}, {1, 2, 3});
    s.set_picture(7, {"bb", "jpg", 2}, {8, 9});  // a new one replaces it
    CHECK(!fs::exists(s.picture_path(7, "png")));
    CHECK_EQ(s.picture(7)->hash, std::string("bb"));
    fs::remove(s.picture_path(7, "jpg"));
    CHECK(s.picture(7) == nullptr);
}

TEST(a_deleted_account_leaves_nothing) {
    Folder f;
    std::string err;
    Social s;
    s.load(f.data(), err);
    s.ask(1, 2);
    s.accept(2, 1);
    s.say(1, 2, "secret", 1);
    s.set_picture(1, {"aa", "png", 1}, {1});
    s.forget(1);
    CHECK(s.save(err));
    CHECK(s.people(2).empty());
    CHECK(s.talk(2, 1, 0, 5).empty());
    CHECK(!fs::exists(s.picture_path(1, "png")));
    std::ifstream in(f.data() + ".social");
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    CHECK(text.find("secret") == std::string::npos);
}

int main() { return run_all_tests(); }
