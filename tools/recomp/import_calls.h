// [imports]: where a game deals with the vehicles of a match, for giving a
// driver one from another game (see "Imported vehicles" in psx_runtime.h).
#pragma once
#include <cstdint>
#include <vector>

struct ImportCalls {
    // Games that load a model and its textures for each driver. load is the
    // function for reading a file; the others are the addresses its calls
    // return to.
    uint32_t load = 0;
    uint32_t textures = 0, computer_textures = 0, models = 0, computer_models = 0;
    // The function that gives a driver's car its numbers, where a player's and
    // a computer driver's call to it return to, and the list of who drives what.
    uint32_t setup = 0, setup_player = 0, setup_computer = 0, drivers = 0;
    // The instructions that load which car fires a special, for a player's and
    // for a computer driver's.
    uint32_t special = 0, special_computer = 0;

    // Games that list the cars of a match and load one file for each kind.
    // list is that function. roster is the kind each driver has, players first;
    // players is how many of those there are, kinds how many can be replaced;
    // in_menu and menu_value tell the car select, which has no drivers.
    uint32_t list = 0, roster = 0, players = 0, kinds = 0, in_menu = 0, menu_value = 0;
    // The instructions that read the roster to tell kinds apart, and the one
    // that picks the file.
    std::vector<uint32_t> listed;
    uint32_t file = 0;
    // The function called with each loaded file, the table of (kind, file) it
    // fills and how many are in it.
    uint32_t loaded = 0, table = 0, count = 0;
    // The function that makes a driver, the one it looks the file up with, and
    // the instruction that reads a made driver's kind to do the same.
    uint32_t driver = 0, lookup = 0, record = 0;
    // The table of the cars' names, and the instructions that read a driver's
    // kind to find theirs.
    uint32_t names = 0;
    std::vector<uint32_t> named;

    // Games that load a file for each car by its driver's name. cars is the
    // function that does, car_names the table of those names (players' first;
    // players is how many) and car_count how many are in it. find is the
    // function that looks a file up on the disc.
    uint32_t cars = 0, car_names = 0, car_count = 0, find = 0;
};
