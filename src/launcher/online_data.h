// What NativeTM's online commands print, read into records the launcher can
// draw: a profile, a leaderboard and the ranked lobby.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace nativetm::launcher {

// 1 Bronze to 6 Champion; 0 for Unplaced.
int tier_step(const std::string& tier);
const char* tier_at(int step);
// A placed player's rank from their rating: each tier but Champion has three
// divisions, III up to I. The server only knows tiers; divisions are for show.
struct Rank {
    std::string tier, name;  // "Gold", "Gold II"
    int step = 0;            // higher is better, one for each division
    float share = 1;         // how far through the division
    std::string next;        // what comes after it, "" for Champion
    int next_at = 0;         // the rating it starts at
};
Rank rank_of(int rating);

struct OnlineProfile {
    std::string name, colour, icon, title;
    int level = 0;
    long long xp = 0;
    struct Rating {
        std::string game;  // a game's id, or "ranked" for the queue that draws from them all
        int rating = 0;
        std::string tier;
        int matches = 0, won = 0, lost = 0;
    };
    struct Badge {
        int season = 0;
        std::string game, tier;
    };
    struct Match {
        std::string game, opponent;
        bool won = false;
        int rating = 0;  // after it
    };
    int lobbies_won = 0, best_tier = 0;  // best_tier: the highest ever, as tier_step has it
    int today = -1;           // ranked matches today; -1 for anyone but this player
    bool first_win = false;   // today's first win is in
    int streak = 0, best_streak = 0, peak = 0;  // ranked wins in a row, and the best rating held
    std::vector<Rating> ratings;
    std::vector<Badge> badges;
    std::vector<Match> matches;  // newest first
    // The queue in use now; nullptr before the first ranked match.
    const Rating* ranked() const;
    // How far into its level, 0 to 1, and the XP still to go.
    float level_share() const;
    long long to_next() const;
};
// How far a player with this much XP is through this level, 0 to 1.
float share_of_level(int level, long long xp);
// False when the lines hold no profile.
bool read_profile(const std::vector<std::string>& printed, OnlineProfile& out);

struct BoardRow {
    int place = 0;
    std::string name;
    int score = 0;       // the rating, or the level
    std::string rank;    // the tier, or the title
    std::string detail;  // "9 won, 5 lost", or "1830 XP"
};
struct Board {
    std::string season;  // "Preseason" or "Season 2"
    std::vector<BoardRow> rows;
};
// False when the lines hold no leaderboard (one with nobody on it is fine).
bool read_board(const std::vector<std::string>& printed, Board& out);

struct Lobby {
    enum class Stage { preparing, waiting, playing, between, finished };
    Stage stage = Stage::preparing;
    struct Player {
        int seed = 0;
        std::string name;
        int rating = 0, change = 0;
        bool out = false;
        int wins = 0;   // rounds won in this lobby
        int place = 0;  // once it is over
    };
    std::vector<Player> players;  // by seed
    std::string me;  // this player's name, from the app; it outlives each lobby
    std::string opponent, game, level;  // this player's match
    int match = 0, controller = 0;
    bool replay = false;
    bool friendly = false;    // by invitation: one match, no ratings
    std::string looking;      // the ratings the queue is searching, "850 to 1150" or "any"
    int in_range = 0;         // the others waiting who fit
    std::string waiting_for;  // the friend whose answer it waits for
    std::vector<std::string> news;  // newest last
    // What this player's last match earned them.
    struct Earned {
        bool known = false, friendly = false;
        int rating_from = 0, rating_to = 0, matches = 0;
        std::string tier;
        int level_from = 0, level_to = 0;
        long long total = 0;  // XP, after it
        int xp = 0;
        std::vector<std::pair<std::string, int>> parts;  // what it was for
    } earned;
    Player* find(const std::string& name);
    // The first round's pairs, as places in players (-1: a bye), in bracket order.
    std::vector<int> bracket() const;
};
// Takes one line the ranked client prints, without its "[nativetm] ranked: ".
void lobby_line(Lobby& lobby, const std::string& text);

// A game's id as people know it: "tm3" is "Twisted Metal III".
std::string game_title(const std::string& id);

// A ranked line's text ("[nativetm] ranked: ..."), or "" for other output.
std::string ranked_text(const std::string& printed);
// An online error ("[nativetm] online: ..."), capitalised, or "".
std::string online_error(const std::string& printed);
// The sign-in is waiting for the new account's name.
// What a sign-in is waiting for the player to type.
enum class Asked { nothing, new_name, new_password, password_again, name, password, recovery };
Asked asked_for(const std::string& printed);
// The code a new account comes with, or "".
std::string recovery_code(const std::string& printed);
// Which ways of signing in the server takes. False: the line isn't about that.
bool read_ways(const std::string& printed, bool& name, bool& discord, bool& github);

}  // namespace nativetm::launcher
