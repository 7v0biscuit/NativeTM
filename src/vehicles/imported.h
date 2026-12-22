// The vehicles a player brought into a game from the others: as many as they
// like, each with who drives it. Kept in the game's mods folder as imports.txt:
//
//   tm1/crimson_fury = 1          player 1
//   smallbrawl/sweet_tooth = computer
//   tm4/orbital =                 nobody for now
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace nativetm::vehicles {

enum class Driver { nobody, player1, player2, computer };

struct Import {
    std::string game, vehicle;  // "tm1", "crimson_fury"
    Driver driver = Driver::nobody;
};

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

// A game's file: the player's replacement or the disc's.
using ReadGameFile = std::function<bool(const std::string& game, const std::string& path, std::vector<uint8_t>& out)>;

// Makes the driven ones ready for `game`: a folder in `dir` for each, with the
// vehicle built on every one of the game's own. Returns who drives what, as
// the game's --vehicle option takes it ("1=FOLDER"); vehicles that can't be
// made are told to log and left out.
std::vector<std::string> make_imports(const std::vector<Import>& list, const std::string& game, const ReadGameFile& read,
                                      const std::filesystem::path& dir, const std::function<void(const std::string&)>& log);

}  // namespace nativetm::vehicles
