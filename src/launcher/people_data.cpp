#include "people_data.h"

#include <algorithm>
#include <cstdlib>

namespace nativetm::launcher {

static std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out(1);
    for (char c : s) {
        if (c == '\t') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

static std::string count(long long n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many) + " ago";
}

std::string Person::where() const {
    switch (presence) {
    case Presence::playing: return "In a match";
    case Presence::online: return "Online";
    case Presence::away:
        if (minutes < 0) return "Offline";
        if (minutes < 2) return "Last online just now";
        if (minutes < 60) return "Last online " + count(minutes, "minute", "minutes");
        if (minutes < 48 * 60) return "Last online " + count(minutes / 60, "hour", "hours");
        return "Last online " + count(minutes / (24 * 60), "day", "days");
    case Presence::hidden: break;
    }
    return "";
}

bool read_person(const std::string& row, Person& out) {
    const std::vector<std::string> v = split(row);
    if (v.size() < 11 || v[0].empty()) return false;
    static const char* const ties[] = {"none", "sent", "asked", "friends", "blocked", "you"};
    static const char* const places[] = {"hidden", "playing", "online", "away"};
    out = {};
    out.name = v[0];
    for (int i = 0; i < 6; ++i)
        if (v[1] == ties[i]) out.tie = Person::Tie(i);
    for (int i = 0; i < 4; ++i)
        if (v[2] == places[i]) out.presence = Person::Presence(i);
    out.minutes = std::atoll(v[3].c_str());
    out.unread = std::max(0, std::atoi(v[4].c_str()));
    out.level = std::max(1, std::atoi(v[5].c_str()));
    out.tier = v[6];
    out.rating = std::atoi(v[7].c_str());
    out.title = v[8];
    out.colour = v[9];
    out.picture = v[10] == "-" ? "" : v[10];
    return true;
}

const Person* People::find(const std::string& name) const {
    for (const Person& p : all)
        if (p.name == name) return &p;
    for (const Person& p : found)
        if (p.name == name) return &p;
    const auto at = pages.find(name);
    if (at != pages.end() && at->second.known) return &at->second.who;
    return me.name == name && !name.empty() ? &me : nullptr;
}

bool People::invited_by(const std::string& name) const { return std::find(invites.begin(), invites.end(), name) != invites.end(); }

int People::waiting() const {
    int n = int(invites.size());
    for (const Person& p : all) n += p.tie != Person::Tie::blocked && (p.unread > 0 || p.tie == Person::Tie::asked);
    return n;
}

// Everywhere this player is listed.
static void update(People& p, const Person& who) {
    for (std::vector<Person>* list : {&p.all, &p.found})
        for (Person& q : *list)
            if (q.name == who.name) q = who;
    if (who.tie == Person::Tie::you) p.me = who;
}

PeopleNews PeopleReader::take(People& p, const std::string& line) {
    using Kind = PeopleNews::Kind;
    const size_t tab = line.find('\t');
    const std::string what = line.substr(0, tab), rest = tab == std::string::npos ? "" : line.substr(tab + 1);
    const std::vector<std::string> v = split(rest);
    const auto part = [&](size_t i) { return i < v.size() ? v[i] : std::string(); };
    Person who;
    PeopleNews news;
    news.name = part(0);
    if (what == "ready") {
        p.offline = false;
        p.ready = !rest.empty();
        if (p.ready) p.me.name = rest;
        else p = People{};
        news.kind = Kind::ready;
    } else if (what == "offline") {
        p.ready = false;
        p.offline = true;
        p.searching = false;
        p.invites.clear();
        news.kind = Kind::offline;
    } else if (what == "event") {
        const std::string action = part(0);
        news.name = part(1);
        news.text = part(2);
        const auto waiting = std::find(p.invites.begin(), p.invites.end(), news.name);
        if (action == "invite") {
            if (waiting == p.invites.end()) p.invites.push_back(news.name);
            news.kind = Kind::invite;
        } else if (action == "invite-over") {
            if (waiting != p.invites.end()) p.invites.erase(waiting);
            news.kind = Kind::invite_over;
        } else {
            news.kind = action == "message" ? Kind::message : action == "asked" ? Kind::asked : action == "friend" ? Kind::friends : Kind::changed;
        }
    } else if (what == "person" || what == "found") {
        if (read_person(rest, who)) (what == "person" ? list_ : found_).push_back(who);
    } else if (what == "people-end") {
        p.all.swap(list_);
        list_.clear();
        p.known = true;
        news.kind = Kind::list;
    } else if (what == "found-end") {
        p.found.swap(found_);
        found_.clear();
        p.searched = rest;
        p.searching = false;
        news.kind = Kind::list;
    } else if (what == "seen") {
        if (read_person(rest, who)) page_.who = who, page_.known = true;
    } else if (what == "row") {
        rows_.push_back("  " + rest);
    } else if (what == "seen-end") {
        if (page_.known) {
            read_profile(rows_, page_.profile);
            update(p, page_.who);
            // Under the name asked for too, in case they changed it since.
            p.pages[rest] = page_;
            p.pages[page_.who.name] = page_;
        }
        page_ = {};
        rows_.clear();
        news.kind = Kind::list;
    } else if (what == "now" || what == "mine") {
        if (read_person(rest, who)) {
            update(p, who);
            const auto at = p.pages.find(who.name);
            if (at != p.pages.end()) at->second.who = who;
        }
        news.kind = what == "mine" ? Kind::mine : Kind::list;
    } else if (what == "line") {
        if (v.size() >= 4) lines_.push_back({std::atoll(v[0].c_str()), std::atoll(v[1].c_str()), v[2] == "me", rest.substr(v[0].size() + v[1].size() + v[2].size() + 3)});
    } else if (what == "talk-end") {
        if (p.talk.with == rest) {
            p.talk.lines.swap(lines_);
            p.talk.known = true;
        }
        for (Person& q : p.all)
            if (q.name == rest) q.unread = 0;  // the server counts them as read
        lines_.clear();
        news.name = rest;
        news.kind = Kind::list;
    } else if (what == "picture") {
        news.kind = Kind::picture;
        news.text = part(1) == "-" ? "" : part(1);
        news.file = part(2);
    } else if (what == "picture-tried") {
        news.kind = Kind::tried;
        news.file = rest;
    } else if (what == "sending") {
        news.kind = Kind::sending;
        news.percent = std::clamp(std::atoi(rest.c_str()), 0, 100);
    } else if (what == "done" || what == "failed") {
        // done REQUEST A B...; failed REQUEST WHY
        news.kind = what == "done" ? Kind::done : Kind::failed;
        news.text = part(1);
        if (part(0) == "find") p.searching = false;
        list_.clear();
        found_.clear();
        page_ = {};
        rows_.clear();
        lines_.clear();
    }
    return news;
}

std::string people_request(const std::vector<std::string>& parts) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) out += '\t';
        for (char c : parts[i]) out += c == '\t' || c == '\n' || c == '\r' ? ' ' : c;
    }
    return out;
}

}  // namespace nativetm::launcher
