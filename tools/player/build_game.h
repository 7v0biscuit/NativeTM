// Turning a game's boot executable into a plugin the player can load:
// recompile it to C, then compile that C with the compiler shipped next to
// the player.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "config.h"
#include "recompile.h"

struct BuildRequest {
    std::vector<uint8_t> exe;            // the boot executable, as read from the disc
    std::vector<uint32_t> entries;       // from the game's config
    std::vector<uint32_t> skip;
    std::vector<uint32_t> code_patches;
    int cpu_speed = 0;                   // the game's default --cpu-speed, 0 = runtime default
    ResultReader result;                 // the game's [result] reader (none when all zero)
    bool own_program = false;            // a file mod replaced the program
    std::vector<StatDef> stats;          // the game's [stats]: what a stats mod can change
    std::vector<CodeBlock> code_files;   // the ones it reads from the disc as they are
    ModuleSet modules;                   // code the game links itself, from its data files
    ImportCalls imports;                 // the game's [imports]: where it loads vehicles
    OnlineView online;                   // the game's [online] split view (none when all zero)
    std::string config_text;             // part of the cache key
    std::string cache_dir;               // per game; created if missing
    std::string compiler;                // a C compiler, or zig (run as `zig cc`)
    std::string sdk_dir;                 // holds include/ and plugin_stub.c
    std::string captures_dir;            // code blocks the runtime captured (ovl_*.bin)
    std::string mods_dir;                // *.c code mods to build in (see docs/modding.md)
    std::vector<std::string> built_in;   // files that come with NativeTM for the game, built in under the mods
    bool force = false;                  // rebuild even if the cache matches
    const std::atomic<bool>* stop = nullptr;  // set to true to give up; err is then "stopped"
    uint64_t space_needed = 300u << 20;  // free disk space a build asks for
};

// The file name a plugin gets on this system: game.dll, game.dylib or game.so.
std::string plugin_file_name();

// Tells one compiler from another, so that a newer one builds games again.
uint64_t compiler_identity(const std::string& path);

// Builds (or reuses) the plugin and writes its path to plugin_path. progress
// receives one line per step. Returns false with the reason in err. A build is
// checked before it takes the last one's place, and one that is damaged later
// is made again. Only one copy of NativeTM builds a game at a time.
bool build_game_plugin(const BuildRequest& req, std::string& plugin_path, std::string& err,
                       const std::function<void(const std::string&)>& progress);
