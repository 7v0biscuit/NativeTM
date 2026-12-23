// The vehicles a player brought into a game from the others: as many as they
// like, each with who drives it. Kept in the game's mods folder as imports.txt:
//
//   tm1/crimson_fury = 1          player 1
//   smallbrawl/sweet_tooth = computer
//   tm4/orbital =                 nobody for now
//   tm4/orbital.armor = 150       one of its numbers, changed
//   tm4/orbital.special = spectre whose special it fires, changed
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "garage.h"

namespace nativetm::vehicles {

enum class Driver { nobody, player1, player2, computer };

struct Import {
    std::string game, vehicle;  // "tm1", "crimson_fury"
    Driver driver = Driver::nobody;
    std::vector<std::pair<std::string, long long>> numbers;  // changed by the player: "armor", 150
    std::string special;  // chosen by the player: "spectre"; empty: the nearest to its own
};

// The specials of the game's own cars that an imported one can fire.
struct Special {
    const char* id;    // whose it is there
    const char* name;  // "Spectre's homing missile"
    int code;          // the game's own number for that car
};
const std::vector<Special>& import_specials(const std::string& game);
// The one it fires in `game`: the player's choice, or the nearest to its own.
const Special* special_of(const Import& which, const std::string& game);

// Whether vehicles can be brought into this game yet.
bool takes_imports(const std::string& game);

// Lines that name no vehicle of the games are left out.
std::vector<Import> parse_imports(const std::string& text);
std::string imports_text(const std::vector<Import>& list);
// Adds one with the first driver free: player 1, player 2, then the computer.
// False: it is there already.
bool add_import(std::vector<Import>& list, const std::string& game, const std::string& vehicle);
// A player drives one at a time, so whoever they drove before is left empty.
void set_driver(std::vector<Import>& list, size_t which, Driver driver);

// The vehicle's numbers in its new game. It keeps its standing: 20% above its
// own game's middle vehicle is 20% above the new game's. Where the games
// measure a thing differently the nearest is used, and what its own game
// doesn't have gets the middle number. `original` is that; `value` has the
// player's changes. Both lists are whole games' numbers, as on their discs.
std::vector<GarageStat> imported_stats(const Import& which, const std::string& game, const std::vector<NamedNumber>& own_game,
                                       const std::vector<NamedNumber>& new_game);
// All the numbers of one of the games, for make_imports.
using ReadGameNumbers = std::function<std::vector<NamedNumber>(const std::string& game)>;

// A game's file: the player's replacement or the disc's.
using ReadGameFile = std::function<bool(const std::string& game, const std::string& path, std::vector<uint8_t>& out)>;

// Makes the driven ones ready for `game`: a folder in `dir` for each, with the
// vehicle built on every one of the game's own. Returns who drives what, as
// the game's --vehicle option takes it ("1=FOLDER"); vehicles that can't be
// made are told to log and left out.
std::vector<std::string> make_imports(const std::vector<Import>& list, const std::string& game, const ReadGameFile& read,
                                      const ReadGameNumbers& numbers, const std::filesystem::path& dir, const std::function<void(const std::string&)>& log);

}  // namespace nativetm::vehicles
