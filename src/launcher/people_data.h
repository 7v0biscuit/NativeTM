// The other players: what NativeTM's line to the server (src/people/agent.h)
// prints, read into records the menu can draw.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "online_data.h"

namespace nativetm::launcher {

struct Person {
    enum class Tie { none, sent, asked, friends, blocked, you };
    enum class Presence { hidden, playing, online, away };
    std::string name;
    Tie tie = Tie::none;
    Presence presence = Presence::hidden;
    long long minutes = -1;  // since they were last online; -1: not known
    int unread = 0, level = 1, rating = 1000;
    std::string tier, title, colour, picture;  // picture: which one, "" for none
    // Whether they are there, in a few words: "Online", "Last online 2 hours ago".
    std::string where() const;
};
bool read_person(const std::string& row, Person& out);

// A player's profile page.
struct PersonPage {
    bool known = false;
    Person who;
    OnlineProfile profile;
};

struct Talk {
    struct Line {
        long long id = 0, when = 0;
        bool mine = false;
        std::string text;
    };
    std::string with;
    bool known = false;  // the messages have been read
    std::vector<Line> lines;  // oldest first
};

struct People {
    bool ready = false;    // signed in, and the server answers
    bool offline = false;  // it doesn't
    bool known = false;    // the list below has been read
    std::vector<Person> all;  // friends, requests, blocked, and whoever wrote
    std::string searched;     // what was searched for last
    bool searching = false;
    std::vector<Person> found;
    std::vector<std::string> invites;  // who is waiting for this player's answer
    std::map<std::string, PersonPage> pages;
    Person me;
    Talk talk;

    // Someone in the list, the search or on a page; nullptr when not known.
    const Person* find(const std::string& name) const;
    bool invited_by(const std::string& name) const;
    int waiting() const;  // unread conversations, requests and invitations
};

// What a line was about, for whoever has to act on it.
struct PeopleNews {
    enum class Kind { none, ready, offline, list, message, asked, friends, changed, invite, invite_over,
                      picture, tried, sending, mine, done, failed };
    Kind kind = Kind::none;
    std::string name, text;  // text: a message, the reason, or which picture
    std::string file;        // a picture's frames
    int percent = 0;
};
// Takes one line and brings p up to date with it.
class PeopleReader {
public:
    PeopleNews take(People& p, const std::string& line);

private:
    std::vector<Person> list_, found_;
    PersonPage page_;
    std::vector<std::string> rows_;
    std::vector<Talk::Line> lines_;
};

// A line to send, its parts joined by tabs. Tabs and line breaks inside a part
// become spaces, so nothing typed can pass for another request.
std::string people_request(const std::vector<std::string>& parts);

}  // namespace nativetm::launcher
