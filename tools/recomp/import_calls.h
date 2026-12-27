// [imports]: where a game deals with the vehicles of a match, for giving a
// driver one from another game (see "Imported vehicles" in psx_runtime.h).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// [show]: how car select shows the car a player is picking (see RecompShow in
// psx_runtime.h). car is the function that draws it; packets says where the
// next shape goes: "a0+8" for the word 8 after what a0 points to, "a3" for the
// word at a3 itself, or an address. With `list`, packets is the place itself,
// and list is what the newest shape is linked to.
struct ShownCar {
    uint32_t car = 0, player = 0, second = 1, z_up = 0, flat_page = 0, flat_corner = 0;
    // When the function draws other things too: only when called from there
    // (return addresses), for that kind of object (the 16 bits a0 points to),
    // for the one whose address is at `only`, or while the word at `when` is
    // `when_value`.
    std::vector<uint32_t> from;
    uint32_t kind = 0, only = 0, when = 0, when_value = 0;
    int32_t size = 0, up = 0;
    std::string packets, list;
    // Before the instruction at name_at, name_in ("v0") holds the name shown.
    uint32_t name_at = 0;
    std::string name_in;
    uint32_t flat_name_page = 0, flat_name_corner = 0;  // the name is a picture too
    std::string module;  // the module of the game that car is in
};
// The C for such a place, or nothing when it isn't one.
std::string packets_place(const std::string& s);

// [halved]: a function that halves a projected piece of ground on the screen:
// where it finds the piece's four corners and the five new ones (see rt_halved
// in psx_runtime.h).
struct HalvedPieces {
    uint32_t at = 0, corners = 0, middles = 0;
};

struct ImportCalls {
    HalvedPieces halved;
    ShownCar show;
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
    // 1 when find takes the name second and the place for the answer first.
    uint32_t find_name = 0;

    // The first game: body is the function that gives a car its numbers,
    // body_player and body_computer where its calls for a driver's car return
    // to, level where a level's file is; computers the first of the computer's records
    // and computer_size how far apart they are.
    uint32_t body = 0, body_player = 0, body_computer = 0, level = 0, computer_size = 0;

    // Games that load a match's files from a list of names. match is the
    // function that does (a0: the list), first_player the two players' cars,
    // computers the others' and computer_count how many those are. Cars from
    // first_boss on are bosses, left alone.
    uint32_t match = 0, first_player = 0, computers = 0, computer_count = 0, first_boss = 0xFFFFFFFFu;
    // The function that gives a car its numbers (a0: the car), where the first
    // car is and how far apart they are.
    uint32_t numbers = 0, first_car = 0, car_size = 0;
    // The functions that give a player and a computer driver (a1) the car of
    // their kind and copy (a3), and where in a car its copy is.
    uint32_t take = 0, take_computer = 0, car_copy = 0;
    // The function that starts a sound. The car whose engine it is: when
    // engine_from is where its call returns to, the one in s3; else, when a0 is
    // 1 to engine_kinds, the one named by the sound's record in s1.
    uint32_t engine = 0, engine_from = 0, engine_kinds = 0;
    // 1 when all this is in code the game unpacks while it runs.
    uint32_t unpacked = 0;
};
