// Code a game keeps on the disc as modules and links into memory itself, at
// whatever address is free. A module says which of its words hold addresses,
// so it is recompiled once, for any address (Twisted Metal 4's .mod files).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "exe.h"

// How a word changes with the module's address, or that of what it refers to.
enum class Moves : uint8_t { word = 0, high = 1, low = 2, jump = 3 };

struct CodeModule {
    std::string name;  // c_tank.mod is c_tank
    // The code and data as if loaded at kModuleBase. What it refers to outside
    // itself is not known until the game links it.
    PsxExe code;
    std::vector<uint32_t> entries;  // where a function may start
    struct Moved {
        Moves how = Moves::word;
        bool outside = false;  // refers to something outside the module
        uint32_t value = 0;    // a high half: the whole address it is half of
    };
    std::map<uint32_t, Moved> moved;  // by address
    std::map<uint32_t, std::string> names;  // what the game calls some of its functions
    uint32_t first = 0, whole = 0;    // checksums of the first bytes and all, before linking
};
constexpr uint32_t kModuleBase = 0x90000000u;
constexpr uint32_t kModuleFirst = 32;  // bytes `first` covers

bool parse_module(const std::string& name, const std::vector<uint8_t>& file, CodeModule& out, std::string& err);

// Every module in files of named values (.MR), once each. Files that can't be
// read are left out.
std::vector<CodeModule> find_modules(const std::vector<std::vector<uint8_t>>& files);

// The main program's functions the modules use, by address, from a list of
// addresses the game keeps under `group` in one of those files.
std::map<uint32_t, std::string> listed_functions(const std::vector<uint8_t>& file, const std::string& group, const PsxExe& exe);

// What a game's [modules] settings find on its disc.
struct ModuleSet {
    std::vector<CodeModule> modules;
    uint32_t placed = 0, link = 0, waiting = 0, waiting_count = 0;  // as in ModuleFiles
    std::map<uint32_t, std::string> names;  // the main program's functions
};

// The checksum the recompiled code uses to know a module again.
uint32_t module_checksum(const std::vector<uint8_t>& bytes, size_t size);
