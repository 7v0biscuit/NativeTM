// Imported vehicles in online matches. Each player's copy says what it brings
// in a line of text; both then make the same vehicles from their own discs and
// compare them before the match starts. Nothing from a disc is ever sent.
//
// A vehicle can only come along when both players have the disc of its game,
// and it always has the numbers worked out from the original games: changes a
// player made in the mod tools stay offline.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "imported.h"

namespace nativetm::vehicles {

struct OnlineOffer {
    bool on = false;                 // false: this player wants the game's own cars only
    std::vector<std::string> games;  // whose discs they have, in the release NativeTM knows
    std::string game, vehicle;       // what they drive, or nothing
    bool any = false;                // the computer picks from every game
    uint32_t seed = 0;
};

// Under 200 characters. Anything unknown in a line that arrives is left out.
std::string offer_line(const OnlineOffer& offer);
OnlineOffer read_offer(const std::string& line);
// What the player's list for a game brings online: what player 1 drives.
OnlineOffer offer_from(const std::string& imports, std::vector<std::string> games, uint32_t seed);

struct OnlineVehicles {
    std::vector<Import> list;  // player 1's first
    AnyVehicle any;
    std::vector<std::string> notes;  // to tell the players, such as why one stays behind
};
// The same for both players. `rivals`: whether the match has computer drivers;
// player 1, who hosts, decides what they pick from.
OnlineVehicles agree_on_vehicles(const OnlineOffer& player1, const OnlineOffer& player2, const std::string& game, bool rivals);

// Of all make_imports made that ends up in the game: the same on both PCs or
// the match can't be. Sounds and car select pictures don't count.
uint64_t imports_fingerprint(const std::vector<std::string>& made);

}  // namespace nativetm::vehicles
