// NativeTM: the one-click player. Pick your own Twisted Metal disc image; the
// first launch recompiles the game and compiles it on this machine with the
// compiler shipped alongside, later launches start straight away.
//
//   NativeTM [options] [disc.cue|disc.bin|disc.iso]
//
// Options are those of the game launcher (see docs/building.md), plus
// --rebuild (build the game again), --self-test (check the compiler works),
// --check-update (say whether a newer release is out) and --update (install
// it). The menu checks for updates by itself.
// Started without a disc, NativeTM opens its menu (launcher_app.cpp), where
// games, settings and memory cards are picked; --headless keeps the old
// behaviour of starting the last disc played.
#include <atomic>
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#endif

#include "build_game.h"
#include "emit.h"
#include "exe.h"
#include "agent.h"
#include "launcher_app.h"
#include "unlocks.h"
#include "imported.h"
#include "online.h"
#include "online_vehicles.h"
#include "update.h"
#include "updater.h"
#include "config.h"
#include "recompile.h"
#include "disc.h"
#include "plugin_host.h"
#include "psx_runtime.h"

extern "C" int nativetm_main(int argc, char** argv);
extern "C" int online_server_built_in(void);
extern "C" int online_cli(int argc, char** argv);

namespace fs = std::filesystem;

namespace {

struct KnownGame {
    const char* boot;  // boot executable named by SYSTEM.CNF
    const char* id;    // games/<id>/config.toml
    const char* title;
};

// The USA releases NativeTM supports.
const KnownGame kGames[] = {
    {"SCUS_943.04", "tm1", "Twisted Metal"},
    {"SCUS_943.06", "tm2", "Twisted Metal 2"},
    {"SCUS_942.49", "tm3", "Twisted Metal III"},
    {"SCUS_945.60", "tm4", "Twisted Metal 4"},
    {"SCUS_946.42", "smallbrawl", "Twisted Metal: Small Brawl"},
};

bool s_quiet_dialogs = false;

void fail(const std::string& message) {
    std::fprintf(stderr, "[nativetm] %s\n", message.c_str());
    if (!s_quiet_dialogs) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NativeTM", message.c_str(), nullptr);
}

fs::path base_dir() {
    const char* b = SDL_GetBasePath();
    return b ? fs::path(b) : fs::current_path();
}

fs::path data_dir() {
    if (const char* env = SDL_getenv("NATIVETM_DATA_DIR")) return fs::path(env);
    char* p = SDL_GetPrefPath("NativeTM", "NativeTM");
    fs::path out = p ? fs::path(p) : base_dir() / "userdata";
    SDL_free(p);
    return out;
}

std::string compiler_path() {
    if (const char* env = SDL_getenv("NATIVETM_CC")) return env;
#ifdef _WIN32
    return (base_dir() / "compiler" / "zig.exe").string();
#else
    return (base_dir() / "compiler" / "zig").string();
#endif
}

// Points zig's caches at the player's data folder, not the install folder,
// which may not be writable.
void prepare_compiler_environment() {
    std::string cache = (data_dir() / "compiler-cache").string();
    SDL_Environment* env = SDL_GetEnvironment();
    SDL_SetEnvironmentVariable(env, "ZIG_GLOBAL_CACHE_DIR", cache.c_str(), false);
    SDL_SetEnvironmentVariable(env, "ZIG_LOCAL_CACHE_DIR", cache.c_str(), false);
}

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

bool read_disc_file(DiscImage& disc, const std::vector<DiscFile>& files, const std::string& path,
                    std::vector<uint8_t>& out) {
    for (const DiscFile& f : files) {
        if (SDL_strcasecmp(f.path.c_str(), path.c_str()) != 0) continue;
        out.resize(f.size);
        uint8_t sector[2048];
        for (uint32_t done = 0, lba = f.lba; done < f.size; ++lba) {
            if (!disc.read_sector(lba, sector)) return false;
            uint32_t n = std::min<uint32_t>(2048, f.size - done);
            std::memcpy(out.data() + done, sector, n);
            done += n;
        }
        return true;
    }
    return false;
}

// Asks for a disc image with the system's file dialog.
std::string choose_disc() {
    struct State {
        bool done = false;
        std::string path;
    } state;
    static const SDL_DialogFileFilter filters[] = {
        {"PlayStation disc images", "cue;bin;iso"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(
        [](void* user, const char* const* list, int) {
            auto* s = static_cast<State*>(user);
            if (list && list[0]) s->path = list[0];
            s->done = true;
        },
        &state, nullptr, filters, 2, nullptr, false);
    while (!state.done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
        }
        SDL_Delay(10);
    }
    return state.path;
}

fs::path last_disc_file() { return data_dir() / "last-disc.txt"; }

// The smallest program the recompiler accepts: `jr $ra; nop`.
std::vector<uint8_t> self_test_exe() {
    std::vector<uint8_t> exe(0x1000, 0);
    std::memcpy(exe.data(), "PS-X EXE", 8);
    auto put = [&](size_t at, uint32_t v) {
        for (int i = 0; i < 4; ++i) exe[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    put(0x10, 0x80010000u);  // pc0
    put(0x18, 0x80010000u);  // t_addr
    put(0x1C, 0x800u);       // t_size
    put(0x30, 0x801FFFF0u);  // stack
    put(0x800, 0x03E00008u); // jr $ra
    return exe;
}

// Builds and runs a tiny program to check the compiler works.
bool run_self_test(std::string& err, const std::function<void(const std::string&)>& progress) {
    prepare_compiler_environment();
    BuildRequest req;
    req.exe = self_test_exe();
    req.cache_dir = (data_dir() / "self-test").string();
    req.compiler = compiler_path();
    req.sdk_dir = (base_dir() / "sdk").string();
    req.force = true;
    std::string plugin;
    if (!build_game_plugin(req, plugin, err, progress)) return false;
    char lerr[512];
    if (plugin_load(plugin.c_str(), lerr, sizeof lerr) != 0) {
        err = lerr;
        return false;
    }
    RecompFunc entry = recomp_lookup(plugin_entry_pc());
    if (!entry) {
        err = "the plugin has no entry function";
        return false;
    }
    mem_reset();
    CPUContext ctx = {};
    ctx.r[31] = 0x80010000u;
    entry(&ctx);
    return true;
}

int self_test() {
    s_quiet_dialogs = true;
    std::string err;
    if (!run_self_test(err, [](const std::string& s) { std::printf("[nativetm] %s\n", s.c_str()); })) {
        fail("self-test: " + err);
        return 1;
    }
    std::printf("[nativetm] self-test passed\n");
    return 0;
}

// The game runs in a child process (`--play-plugin <plugin> ...`), so that when
// it reaches code it unpacked at run time the player can capture it, rebuild
// and start the game again.
// Online commands keep their sign-in in the user data folder unless told
// otherwise.
static bool has_option(int argc, char** argv, const char* name) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], name) == 0) return true;
    return false;
}

static std::string online_data_dir() {
    fs::path dir = data_dir() / "online";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir.string();
}

static void use_online_vehicles(int argc, char** argv);

int play_plugin(int argc, char** argv) {
    char lerr[1024];
    if (plugin_load(argv[2], lerr, sizeof lerr) != 0) {
        std::fprintf(stderr, "[nativetm] %s\n", lerr);
        return 1;
    }
    // Code it unpacks that isn't recompiled yet is kept next to it.
    const std::string captures = (fs::absolute(argv[2]).parent_path() / "captures").string();
    SDL_setenv_unsafe("NATIVETM_CAPTURE_DIR", captures.c_str(), 1);
    std::vector<char*> args{argv[0]};
    for (int i = 3; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    use_online_vehicles(argc, argv);
    return nativetm_main(static_cast<int>(args.size()) - 1, args.data());
}

// Signing in, profiles and leaderboards need no game, so they run without a disc.
static int online_command(int argc, char** argv) {
    static const char* const commands[] = {"--sign-in", "--sign-up", "--recover", "--sign-in-ways", "--sign-out", "--delete-account",
                                           "--profile", "--profile-set", "--leaderboard", "--ranked-pool", "--people"};
    bool any = false;
    for (const char* c : commands) any = any || has_option(argc, argv, c);
    if (!any) return -1;
    std::string online_dir;
    std::vector<char*> args{argv[0]};
    if (!has_option(argc, argv, "--online-data")) {
        online_dir = online_data_dir();
        args.push_back(const_cast<char*>("--online-data"));
        args.push_back(online_dir.data());
    }
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    if (has_option(argc, argv, "--people")) return people_agent(static_cast<int>(args.size()) - 1, args.data());
    return online_cli(static_cast<int>(args.size()) - 1, args.data());
}

std::string self_path(const char* argv0) {
    fs::path name = fs::path(argv0).filename();
#ifdef _WIN32
    if (name.extension() != ".exe") name += ".exe";
#endif
    return (base_dir() / name).string();
}

int run_game(const std::string& self, const std::string& plugin, const std::vector<std::string>& game_args,
             std::string& err) {
    std::vector<std::string> args{self, "--play-plugin", plugin};
    args.insert(args.end(), game_args.begin(), game_args.end());
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_Process* p = SDL_CreateProcess(argv.data(), false);
    if (!p) {
        err = std::string("cannot start the game: ") + SDL_GetError();
        return -1;
    }
    int code = 1;
    SDL_WaitProcess(p, true, &code);
    SDL_DestroyProcess(p);
    return code;
}

// Which supported game a disc is. Fills boot with the boot executable named by
// SYSTEM.CNF even when the game is not one NativeTM supports.
const KnownGame* identify_disc(const std::string& disc_path, std::string& boot, std::string& err) {
    std::unique_ptr<DiscImage> disc = DiscImage::open(disc_path, err);
    std::vector<DiscFile> files;
    std::vector<uint8_t> cnf;
    if (!disc || !list_files(*disc, files, err) || !read_disc_file(*disc, files, "SYSTEM.CNF", cnf)) {
        err = fs::path(disc_path).filename().string() + " is not a PlayStation disc image NativeTM can read" +
              (err.empty() ? "" : ": " + err);
        return nullptr;
    }
    boot = boot_exe_from_system_cnf(std::string(cnf.begin(), cnf.end()));
    for (const KnownGame& g : kGames)
        if (SDL_strcasecmp(fs::path(boot).filename().string().c_str(), g.boot) == 0) return &g;
    // The automated tests boot a synthetic disc with their own settings file.
    static KnownGame test_game{"", "test", "test disc"};
    if (SDL_getenv("NATIVETM_TEST_GAME")) return &test_game;
    err = "This disc (" + boot + ") is not one of the Twisted Metal games NativeTM supports.\n"
          "Supported: the USA releases of Twisted Metal, 2, III, 4 and Small Brawl.";
    return nullptr;
}

// Everything needed to build and start one game.
struct Session {
    const KnownGame* game = nullptr;
    BuildRequest req;
    std::vector<std::string> game_args;
    std::string plugin;  // built and ready to start
};

// A file from the disc, or (unless the original is asked for) the player's
// replacement for it.
bool vehicle_file(const std::string& id, const std::string& disc_path, const std::string& path, std::vector<uint8_t>& out,
                  bool original = false) {
    std::ifstream mod;
    if (!original) mod.open(data_dir() / "mods" / id / "files" / path, std::ios::binary);
    if (mod.is_open() && mod) {
        out.assign(std::istreambuf_iterator<char>(mod), {});
        return true;
    }
    std::string err;
    std::unique_ptr<DiscImage> disc = DiscImage::open(disc_path, err);
    std::vector<DiscFile> files;
    return disc && list_files(*disc, files, err) && read_disc_file(*disc, files, path, out);
}

// Every number of the game a stats mod can change, as its disc has it.
std::vector<nativetm::vehicles::NamedNumber> stat_numbers(const std::string& id, const std::string& disc_path) {
    std::vector<nativetm::vehicles::NamedNumber> out;
    std::string err, boot;
    RecompConfig cfg;
    std::unique_ptr<DiscImage> disc = DiscImage::open(disc_path, err);
    std::vector<DiscFile> files;
    std::vector<uint8_t> cnf, program;
    PsxExe exe;
    if (!disc || !list_files(*disc, files, err) || !read_disc_file(*disc, files, "SYSTEM.CNF", cnf) ||
        !load_config((base_dir() / "games" / id / "config.toml").string(), cfg, err) ||
        !read_disc_file(*disc, files, boot_exe_from_system_cnf(std::string(cnf.begin(), cnf.end())), program) ||
        !parse_psx_exe(program, exe, err) ||
        (!cfg.program.empty() && cfg.program != nativetm::launcher::update::sha256_hex(program.data(), program.size())))
        return out;
    std::map<std::string, std::vector<uint8_t>> read;  // the disc's other files with numbers in them
    for (const StatDef& d : cfg.stats) {
        std::vector<StatDef> one{d};
        if (!d.file.empty() && !read.count(d.file)) read_disc_file(*disc, files, d.file, read[d.file]);
        if (d.file.empty() ? resolve_stats(exe, one, err) : resolve_file_stat(read[d.file], one[0])) {
            const uint32_t size = d.bytes & 0xFFu;
            const bool sign = d.bytes & RECOMP_COND_SIGNED;
            const long long top = size == 1 ? (sign ? 127 : 255) : size == 4 ? 2147483647LL : size == 2 && !sign ? 65535 : 32767;
            out.push_back({d.name, one[0].original, -top - 1, std::max<long long>(top, one[0].original)});
        }
    }
    return out;
}

fs::path config_of(const std::string& id);

// Every disc added in the menu, by its game, and the one being played.
std::map<std::string, std::string> discs_by_game(const std::string& playing, const std::string& disc_path) {
    std::map<std::string, std::string> discs{{playing, disc_path}};
    std::istringstream ini(read_text(data_dir() / "launcher.ini"));
    for (std::string line; std::getline(ini, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (line.rfind("disc.", 0) == 0 && eq != std::string::npos) discs.emplace(line.substr(5, eq - 5), line.substr(eq + 1));
    }
    return discs;
}

// Imported vehicles in online matches (src/vehicles/online.h): the game asks
// for them once it has reached the other player.
struct OnlineGarage {
    std::string game;  // the one being played
    std::map<std::string, std::string> discs;
    std::map<std::string, std::vector<nativetm::vehicles::NamedNumber>> known;
    // The original games' numbers; none for a disc that isn't there or is
    // another release.
    const std::vector<nativetm::vehicles::NamedNumber>& numbers(const std::string& id) {
        const auto at = known.find(id);
        if (at != known.end()) return at->second;
        return known[id] = discs.count(id) ? stat_numbers(id, discs[id]) : std::vector<nativetm::vehicles::NamedNumber>{};
    }
} g_online_garage;

void offer_vehicles(char* line, size_t cap) {
    namespace veh = nativetm::vehicles;
    std::vector<std::string> games;
    for (const auto& [id, disc] : g_online_garage.discs)
        if (!g_online_garage.numbers(id).empty()) games.push_back(id);
    const std::string imports = read_text(data_dir() / "mods" / g_online_garage.game / "imports.txt");
    std::snprintf(line, cap, "%s", veh::offer_line(veh::offer_from(imports, games, std::random_device{}())).c_str());
}

uint64_t make_online_vehicles(const char* const lines[2], int rivals, void (*give)(const char*)) {
    namespace veh = nativetm::vehicles;
    OnlineGarage& g = g_online_garage;
    const veh::OnlineVehicles match = veh::agree_on_vehicles(veh::read_offer(lines[0]), veh::read_offer(lines[1]), g.game, rivals != 0);
    for (const std::string& n : match.notes) std::printf("[nativetm] online: %s\n", n.c_str());
    std::fflush(stdout);
    if (match.list.empty() && !match.any.on) return 0;
    const auto read = [&](const std::string& game, const std::string& path, std::vector<uint8_t>& out) {
        return g.discs.count(game) && vehicle_file(game, g.discs[game], path, out, true);
    };
    const fs::path dir = data_dir() / g.game / "imported-online";
    std::error_code ec;
    fs::remove_all(dir, ec);  // nothing from an earlier match counts
    const std::vector<std::string> made =
        veh::make_imports(match.list, g.game, read, [&](const std::string& id) { return g.numbers(id); }, dir,
                          [](const std::string& t) { std::printf("[nativetm] %s\n", t.c_str()); }, match.any);
    for (const std::string& m : made) give(m.c_str());
    return made.empty() ? 0 : veh::imports_fingerprint(made);
}

const RtOnlineVehicles g_online_vehicles = {offer_vehicles, make_online_vehicles};

static void use_online_vehicles(int argc, char** argv) {
    if (!has_option(argc, argv, "--net-host") && !has_option(argc, argv, "--net-join")) return;
    std::string boot, err;
    const KnownGame* game = identify_disc(argv[argc - 1], boot, err);
    if (!game || !nativetm::vehicles::takes_imports(game->id)) return;
    g_online_garage.game = game->id;
    g_online_garage.discs = discs_by_game(game->id, argv[argc - 1]);
    rt_online_vehicles = &g_online_vehicles;
}

// Reads the game from the disc and works out its build and options.
bool prepare_session(const std::string& disc_path, bool rebuild, std::vector<std::string> passthrough, Session& s,
                     std::string& err) {
    std::string boot;
    s.game = identify_disc(disc_path, boot, err);
    if (!s.game) return false;
    std::printf("[nativetm] %s (%s)\n", s.game->title, boot.c_str());
    std::ofstream(last_disc_file(), std::ios::binary) << disc_path << '\n';

    std::unique_ptr<DiscImage> disc = DiscImage::open(disc_path, err);
    std::vector<DiscFile> files;
    if (!disc || !list_files(*disc, files, err) || !read_disc_file(*disc, files, boot, s.req.exe)) {
        err = "cannot read " + boot + " from the disc";
        return false;
    }
    // Online matches are played unmodded, with the original game's numbers.
    auto take = [&](const char* option, bool value) {
        auto it = std::find(passthrough.begin(), passthrough.end(), option);
        if (it == passthrough.end()) return false;
        passthrough.erase(it, it + (value && it + 1 != passthrough.end() ? 2 : 1));
        return true;
    };
    bool online = take("--unmodded", false);
    for (const char* option : {"--net-host", "--net-join"})
        online = online || std::find(passthrough.begin(), passthrough.end(), option) != passthrough.end();
    const fs::path mods_dir = data_dir() / "mods" / s.game->id;
    if (online) {
        if (fs::exists(mods_dir)) std::printf("[nativetm] online: mods are off, except for imported vehicles\n");
        take("--file-mods", true);
        take("--stats", true);
    } else if (std::error_code ec; std::find(passthrough.begin(), passthrough.end(), "--file-mods") == passthrough.end() &&
                                   fs::is_directory(mods_dir / "files", ec)) {
        // File mods for this game: files that replace the disc's own.
        passthrough.push_back("--file-mods");
        passthrough.push_back((mods_dir / "files").string());
    }
    // A texture pack only changes the picture, so it stays on online too.
    if (std::error_code ec; std::find(passthrough.begin(), passthrough.end(), "--texture-pack") == passthrough.end() &&
                            fs::is_directory(mods_dir / "textures", ec)) {
        passthrough.push_back("--texture-pack");
        passthrough.push_back((mods_dir / "textures").string());
    }
    const std::string program_hash = nativetm::launcher::update::sha256_hex(s.req.exe.data(), s.req.exe.size());
    // They may replace the program too, so convert the one the game will run.
    const auto files_option = std::find(passthrough.begin(), passthrough.end(), "--file-mods");
    if (files_option != passthrough.end() && files_option + 1 != passthrough.end() &&
        replace_files(*disc, *(files_option + 1), [](const std::string&) {}) > 0) {
        const std::vector<uint8_t> original = s.req.exe;
        std::vector<uint8_t> cnf;
        if (!list_files(*disc, files, err) || !read_disc_file(*disc, files, "SYSTEM.CNF", cnf)) return false;
        boot = boot_exe_from_system_cnf(std::string(cnf.begin(), cnf.end()));
        if (!read_disc_file(*disc, files, boot, s.req.exe)) {
            err = "cannot read " + boot + " (named by SYSTEM.CNF) from the disc and its file mods";
            return false;
        }
        s.req.own_program = s.req.exe != original;
    }
    const fs::path config_path = config_of(s.game->id);
    RecompConfig cfg;
    if (!load_config(config_path.string(), cfg, err)) return false;
    if (!cfg.program.empty() && cfg.program != program_hash) {
        // Another release, or a changed disc: nothing NativeTM knows by its
        // address in the program can be relied on.
        if (online) {
            err = "Online play needs the release of " + std::string(s.game->title) + " that NativeTM knows, and this disc has another one.";
            return false;
        }
        std::printf("[nativetm] this disc has another release of %s: vehicle imports, stats and online play are off\n", s.game->title);
        std::fflush(stdout);
        forget_addresses(cfg);
    }
    const auto read = [&](const std::string& p, std::vector<uint8_t>& to) { return read_disc_file(*disc, files, p, to); };
    if (!load_code_files(cfg.overlays, read, s.req.code_files, err)) return false;
    if (cfg.modules.placed) {
        PsxExe program;
        std::vector<std::string> paths;
        for (const DiscFile& f : files) paths.push_back(f.path);
        if (!parse_psx_exe(s.req.exe, program, err) || !load_modules(cfg.modules, program, paths, read, s.req.modules, err)) return false;
    }
    disc.reset();
    s.req.entries = cfg.entries;
    s.req.skip = cfg.skip;
    s.req.cpu_speed = cfg.cpu_speed;
    s.req.result = cfg.result;
    s.req.online = cfg.online;
    s.req.imports = cfg.imports;
    s.req.stats = cfg.stats;
    if (!cfg.logic_source.empty()) s.req.built_in.push_back(cfg.logic_source);
    s.req.code_patches = cfg.code_patches;
    s.req.config_text = read_text(config_path);
    s.req.cache_dir = (data_dir() / s.game->id).string();
    s.req.compiler = compiler_path();
    s.req.sdk_dir = (base_dir() / "sdk").string();
    s.req.force = rebuild;
    prepare_compiler_environment();
    s.req.captures_dir = (data_dir() / s.game->id / "captures").string();
    // Code mods for this game: *.c files that replace recompiled functions.
    if (!online) s.req.mods_dir = mods_dir.string();
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NATIVETM_CAPTURE_DIR", s.req.captures_dir.c_str(), true);

    // Memory cards live with the player's other data, one pair per game.
    for (int slot = 1; slot <= 2; ++slot) {
        std::string opt = "--memcard" + std::to_string(slot);
        if (std::find(passthrough.begin(), passthrough.end(), opt) != passthrough.end()) continue;
        fs::path dir = data_dir() / "memcards";
        std::error_code ec;
        fs::create_directories(dir, ec);
        passthrough.push_back(opt);
        passthrough.push_back((dir / (std::string(s.game->id) + "-card" + std::to_string(slot) + ".mcd")).string());
    }
    // Vehicles from the other games.
    if (!online && nativetm::vehicles::takes_imports(s.game->id) && std::find(passthrough.begin(), passthrough.end(), "--vehicle") == passthrough.end()) {
        namespace veh = nativetm::vehicles;
        std::map<std::string, std::string> discs = discs_by_game(s.game->id, disc_path);
        const auto read = [&](const std::string& game, const std::string& path, std::vector<uint8_t>& out) {
            return discs.count(game) && vehicle_file(game, discs[game], path, out);
        };
        std::map<std::string, std::vector<veh::NamedNumber>> known;
        const auto numbers = [&](const std::string& game) {
            if (!known.count(game)) known[game] = stat_numbers(game, discs[game]);
            return known[game];
        };
        const std::string imports = read_text(mods_dir / "imports.txt");
        veh::AnyVehicle any;
        any.on = veh::any_vehicle(imports);
        if (any.on) {
            any.seed = std::random_device{}();
            for (const auto& [game, disc] : discs) {
                std::error_code ec;
                if (fs::exists(disc, ec)) any.games.push_back(game);
            }
            std::printf("[nativetm] choosing rivals from every game\n");
        }
        for (const std::string& v : veh::make_imports(veh::parse_imports(imports), s.game->id, read,
                                                      numbers, data_dir() / s.game->id / "imported",
                                                      [](const std::string& t) { std::printf("[nativetm] %s\n", t.c_str()); }, any)) {
            passthrough.push_back("--vehicle");
            passthrough.push_back(v);
        }
    }
    // This game's stats mod; the game writes one with every original number
    // the first time.
    if (!online && !cfg.stats.empty() && std::find(passthrough.begin(), passthrough.end(), "--stats") == passthrough.end()) {
        std::error_code ec;
        fs::create_directories(mods_dir, ec);
        passthrough.push_back("--stats");
        passthrough.push_back((mods_dir / "stats.toml").string());
    }
    s.game_args = passthrough;
    s.game_args.push_back(disc_path);
    return true;
}

void print_progress(const std::string& line) {
    std::printf("[nativetm] %s\n", line.c_str());
    std::fflush(stdout);
}

// Set to stop a build that is under way.
std::atomic<bool> g_stop_build{false};

// Builds the game (quick when it was built before).
bool build_session(Session& s, std::string& err, const std::function<void(const std::string&)>& progress) {
    s.req.stop = &g_stop_build;
    if (!build_game_plugin(s.req, s.plugin, err, progress)) return false;
    s.req.force = false;
    return true;
}

// Starts the built game, rebuilding and starting again each time it unpacks
// code that was not recompiled yet. Returns the game's exit code, or -1 with
// err set.
int play_session(const std::string& self, Session& s, std::string& err,
                 const std::vector<std::string>& extra = {}) {
    for (int round = 0; round < 64; ++round) {
        if (round > 0 && !build_session(s, err, print_progress)) return -1;
        std::vector<std::string> args = s.game_args;
        args.insert(args.end(), extra.begin(), extra.end());
        int code = run_game(self, s.plugin, args, err);
        if (code != RT_EXIT_CAPTURED) return code;
        std::printf("[nativetm] the game unpacked new code: rebuilding and starting again\n");
    }
    err = "the game kept unpacking new code; giving up";
    return -1;
}

// An online command runs as a copy of NativeTM; the menu reads what it prints
// and can answer it. One the player waits for and one in the background can
// run at once.
struct OnlineRun {
    std::mutex mutex;
    SDL_Process* process = nullptr;
    bool cancelled = false;
};
OnlineRun g_online_runs[3];  // 0: the player's, 1: in the background, 2: the open line for friends and messages

int run_printing(OnlineRun& run, const std::vector<std::string>& args,
                 const std::function<void(const std::string&)>& line, std::string& err) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_Process* p = nullptr;
    {
        std::lock_guard<std::mutex> lock(run.mutex);
        if (!run.cancelled) run.process = p = SDL_CreateProcessWithProperties(props);
    }
    SDL_DestroyProperties(props);
    if (!p) {
        if (!run.cancelled) err = std::string("cannot start NativeTM's online client: ") + SDL_GetError();
        return -1;
    }
    SDL_IOStream* out = SDL_GetProcessOutput(p);
    std::string pending;
    char buf[1024];
    for (;;) {
        const size_t n = out ? SDL_ReadIO(out, buf, sizeof buf) : 0;
        if (n == 0) {
            if (out && SDL_GetIOStatus(out) == SDL_IO_STATUS_NOT_READY) {
                SDL_Delay(15);
                continue;
            }
            break;
        }
        pending.append(buf, n);
        for (size_t nl; (nl = pending.find('\n')) != std::string::npos;) {
            std::string l = pending.substr(0, nl);
            pending.erase(0, nl + 1);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (&run == &g_online_runs[0]) std::fputs((l + "\n").c_str(), stdout);
            line(l);
        }
    }
    if (!pending.empty()) line(pending);
    int code = 1;
    SDL_WaitProcess(p, true, &code);
    std::lock_guard<std::mutex> lock(run.mutex);
    run.process = nullptr;
    SDL_DestroyProcess(p);
    return code;
}

void write_line(OnlineRun& run, const std::string& text) {
    std::lock_guard<std::mutex> lock(run.mutex);
    SDL_IOStream* in = run.process ? SDL_GetProcessInput(run.process) : nullptr;
    const std::string l = text + "\n";
    if (in && SDL_WriteIO(in, l.data(), l.size()) == l.size()) SDL_FlushIO(in);
}

void cancel_printing(OnlineRun& run) {
    std::lock_guard<std::mutex> lock(run.mutex);
    run.cancelled = true;
    if (run.process) SDL_KillProcess(run.process, true);
}

bool online_cancelled() {
    std::lock_guard<std::mutex> lock(g_online_runs[0].mutex);
    return g_online_runs[0].cancelled;
}

// The settings of a supported game; the tests' game has its own file.
fs::path config_of(const std::string& id) {
    const char* test_config = SDL_getenv("NATIVETM_TEST_GAME");
    return id == "test" && test_config ? fs::path(test_config) : base_dir() / "games" / id / "config.toml";
}

// A game can be drawn in ranked play once its settings say how to get to its
// levels and how to read who won.
bool ranked_settings(const std::string& id, RecompConfig& cfg) {
    std::string err;
    return load_config(config_of(id).string(), cfg, err) && !cfg.ranked.menu.empty() &&
           !result_reader_empty(cfg.result) && result_reader_complete(cfg.result);
}

bool game_ranked_open(const std::string& id) {
    RecompConfig cfg;
    return ranked_settings(id, cfg);
}

std::string hash_text(const std::string& bytes) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : bytes) h = (h ^ c) * 1099511628211ull;
    char out[20];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}

// Some games' levels bring code of their own, which NativeTM converts the
// first time it runs. That can't happen in the middle of a match, so every
// level is run once beforehand, several at a time.
bool levels_ready(const std::string& self, Session& s, const RankedMenu& ranked,
                  const std::function<void(const std::string&)>& status, std::string& err) {
    const fs::path captures(s.req.captures_dir), marker = fs::path(s.req.cache_dir) / "ranked-levels.txt";
    std::error_code ec;
    const auto blocks = [&] {
        int n = 0;
        if (fs::is_directory(captures, ec))
            for (const auto& f : fs::directory_iterator(captures, ec)) n += f.path().extension() == ".bin";
        return n;
    };
    const std::string key = hash_text(std::string(s.req.exe.begin(), s.req.exe.end()) + ranked.menu);
    {
        std::istringstream in(read_text(marker));
        std::string k;
        int n = 0;
        if (in >> k >> n && k == key && blocks() >= n) return true;
    }
    std::vector<int> left;
    for (int l = 0; l < int(ranked.levels.size()); ++l)
        if (ranked.levels[size_t(l)] != "-") left.push_back(l);
    const size_t at_once = std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 4);
    const size_t total = left.size();
    for (int round = 0; round < 64 && !left.empty(); ++round) {
        status("Getting its levels ready for ranked play, once: " + std::to_string(total - left.size()) + " of " +
               std::to_string(total));
        const int before = blocks();
        std::vector<int> again;
        for (size_t i = 0; i < left.size(); i += at_once) {
            if (online_cancelled()) return false;
            std::vector<std::pair<int, SDL_Process*>> running;
            for (size_t k = i; k < std::min(i + at_once, left.size()); ++k) {
                const std::string level = std::to_string(left[k]);
                const std::vector<std::string> args{self, "--play-plugin", s.plugin, "--headless", "--renderer", "software",
                                                    "--frame-limit", "off", "--memcard1", "none", "--memcard2", "none",
                                                    "--menu", ranked.menu, "--level", level, "--menu-check", "300",
                                                    s.game_args.back()};
                std::vector<const char*> argv;
                for (const std::string& a : args) argv.push_back(a.c_str());
                argv.push_back(nullptr);
                running.push_back({left[k], SDL_CreateProcess(argv.data(), false)});
            }
            bool failed = false;
            for (auto& [level, p] : running) {
                int code = 1;
                if (p) SDL_WaitProcess(p, true, &code);
                if (p) SDL_DestroyProcess(p);
                if (code == RT_EXIT_CAPTURED) {
                    again.push_back(level);
                } else if (code != 0) {
                    err = ranked.levels[size_t(level)] + " didn't start";
                    failed = true;
                }
            }
            if (failed) return false;
        }
        if (!again.empty() && (blocks() == before || !build_session(s, err, status))) {
            if (err.empty()) err = "its levels kept unpacking new code";
            return false;
        }
        left = again;
    }
    if (!left.empty()) {
        err = "its levels kept unpacking new code";
        return false;
    }
    std::ofstream(marker, std::ios::binary) << key << ' ' << blocks() << '\n';
    return true;
}

// Gets every game a player has the disc of ready for the ranked draw and
// writes the list the ranked client reads. False when there is none.
bool prepare_ranked(const std::string& self, const std::vector<std::string>& discs, const std::vector<std::string>& options,
                    const std::function<void(const std::string&)>& status, fs::path& pool_file, std::string& err) {
    const std::string last = read_text(last_disc_file());
    std::ostringstream pool;
    std::set<std::string> have;
    std::string why;
    for (const std::string& disc : discs) {
        if (online_cancelled()) return false;
        std::string boot, e;
        const KnownGame* game = identify_disc(disc, boot, e);
        RecompConfig cfg;
        if (!game || have.count(game->id) || !ranked_settings(game->id, cfg)) {
            if (!game) why = e;
            continue;
        }
        const std::string title = game->title;
        const auto say = [&](const std::string& t) { status(title + ": " + t); };
        std::vector<std::string> args = options;
        args.push_back("--unmodded");
        Session s;
        say("Getting ready");
        if (!prepare_session(disc, false, args, s, e) || !build_session(s, e, say) ||
            (cfg.ranked.unpacks && !levels_ready(self, s, cfg.ranked, say, e))) {
            if (online_cancelled()) return false;
            why = title + " can't join ranked play: " + e;
            status(why);
            continue;
        }
        have.insert(game->id);
        pool << "game " << game->id << "\ntitle " << title << "\ndisc "
             << hash_text(std::string(s.req.exe.begin(), s.req.exe.end())) << "\nlevels ";
        for (size_t i = 0; i < cfg.ranked.levels.size(); ++i) pool << (i ? ", " : "") << cfg.ranked.levels[i];
        pool << "\nmenu " << cfg.ranked.menu << "\narg " << self << "\narg --play-plugin\narg " << s.plugin << '\n';
        for (const std::string& a : s.game_args) pool << "arg " << a << '\n';
    }
    if (!last.empty()) std::ofstream(last_disc_file(), std::ios::binary) << last;
    if (have.empty()) {
        err = why.empty() ? "Ranked play needs the disc of at least one game it is open for" : why;
        return false;
    }
    pool_file = fs::path(online_data_dir()) / ("ranked-pool-" + std::to_string(uint64_t(SDL_GetCurrentThreadID())) +
                                               "-" + std::to_string(SDL_GetTicksNS()) + ".txt");
    std::ofstream(pool_file, std::ios::binary) << pool.str();
    return true;
}

// The discs added in the menu.
std::vector<std::string> added_discs() {
    std::vector<std::string> discs;
    std::istringstream ini(read_text(data_dir() / "launcher.ini"));
    for (std::string line; std::getline(ini, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        std::error_code ec;
        if (line.rfind("disc.", 0) == 0 && eq != std::string::npos && fs::exists(line.substr(eq + 1), ec))
            discs.push_back(line.substr(eq + 1));
    }
    return discs;
}

std::string last_disc() {
    std::string last = read_text(last_disc_file());
    while (!last.empty() && (last.back() == '\n' || last.back() == '\r')) last.pop_back();
    return last;
}

}  // namespace

// --check-update and --update: the menu's auto updater, from the command line.
int update_command(bool install) {
    const fs::path install_dir = base_dir(), update_dir = data_dir() / "update";
    nativetm::player::tidy_after_update(install_dir, update_dir);
    std::printf("[nativetm] this is NativeTM %s (%s)\n", nativetm::player::build_version(),
                nativetm::player::build_platform());
    nativetm::launcher::update::Release r;
    std::string err;
    if (!nativetm::player::check_for_update(r, err)) {
        if (!err.empty()) {
            std::fprintf(stderr, "[nativetm] %s\n", err.c_str());
            return 1;
        }
        std::printf("[nativetm] up to date\n");
        return 0;
    }
    std::printf("[nativetm] %s is out (%s, %lld MB)\n", r.tag.c_str(), r.asset_name.c_str(), (r.size + (1 << 19)) >> 20);
    if (!install) return 0;
    std::string last;
    const bool ok = nativetm::player::install_update(r, update_dir, install_dir, [&](const std::string& line) {
        // The download repeats its line as it grows; print each change once.
        if (line != last) print_progress(line);
        last = line;
    }, err);
    if (!ok) {
        std::fprintf(stderr, "[nativetm] %s\n", err.c_str());
        return 1;
    }
    std::printf("[nativetm] updated to %s\n", r.tag.c_str());
    return 0;
}

#ifdef _WIN32
// Opened by a double click (or a disc image dropped on it), NativeTM is alone
// in a console window made just for it. It starts itself again without one;
// everything it starts then has none either. What it prints goes to
// nativetm.log. Returns true when the new copy has taken over.
static bool leave_console(int argc, char** argv) {
    if (SDL_getenv("NATIVETM_HIDDEN")) {
        const fs::path log = data_dir() / "nativetm.log";
        std::error_code ec;
        fs::create_directories(data_dir(), ec);
        if (_wfreopen(log.c_str(), L"w", stdout)) {
            _dup2(_fileno(stdout), _fileno(stderr));
            std::setvbuf(stdout, nullptr, _IONBF, 0);
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
        return false;
    }
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) return false;
    DWORD ids[2];
    if (!SDL_getenv("NATIVETM_TEST_DOUBLE_CLICK") && GetConsoleProcessList(ids, 2) != 1) return false;
    SetEnvironmentVariableW(L"NATIVETM_HIDDEN", L"1");
    std::wstring line = GetCommandLineW();
    wchar_t self[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH * 4);
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (n == 0 || n >= MAX_PATH * 4 ||
        !CreateProcessW(self, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        SetEnvironmentVariableW(L"NATIVETM_HIDDEN", nullptr);
        return false;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
#endif

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "--play-plugin") == 0) return play_plugin(argc, argv);
    if (const int rc = online_command(argc, argv); rc >= 0) return rc;
#ifdef _WIN32
    if (leave_console(argc, argv)) return 0;
#endif
    std::vector<std::string> passthrough;
    std::string disc_path;
    bool rebuild = false, ranked = false;
    std::vector<std::string> discs;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--self-test") return self_test();
        if (a == "--online-check") {
            std::printf(online_server_built_in() ? "[nativetm] online: a NativeTM server is built in\n"
                                                 : "[nativetm] online: no NativeTM server is built into this build\n");
            return 0;
        }
        if (a == "--check-update" || a == "--update") return update_command(a == "--update");
        if (a == "--extract") {
            if (i + 2 < argc) return extract_disc(argv[i + 2], argv[i + 1]);
            std::fprintf(stderr, "usage: NativeTM --extract <folder> <disc image>\n");
            return 2;
        }
        if (a == "--ranked") {
            ranked = true;
        } else if (a == "--rebuild") {
            rebuild = true;
        } else if (a == "--headless") {
            s_quiet_dialogs = true;
            passthrough.push_back(a);
        } else if (a.rfind("--", 0) == 0) {
            passthrough.push_back(a);
            // Options that take a value keep it with them.
            static const char* with_value[] = {"--filter", "--screenshot", "--frames",
                                               "--renderer", "--scale", "--true-colour", "--precise-vertices", "--true-textures", "--smooth-textures", "--anti-aliasing", "--texture-pack", "--dump-textures", "--volume", "--music", "--effects", "--vibration", "--deadzone", "--keys", "--pad-buttons", "--game-logic",
                                               "--widescreen", "--frame-limit", "--vsync", "--late-input", "--smoothing", "--refresh-rate",
                                               "--cpu-speed", "--input",
                                               "--dump", "--dump-every", "--memcard1", "--memcard2",
                                               "--dump-audio", "--server", "--server-key",
                                               "--online-data", "--name", "--dump-ram", "--own-view",
                                               "--net-host", "--net-join", "--net-delay", "--online-vehicles", "--file-mods", "--stats", "--vehicle"};
            for (const char* w : with_value)
                if (a == w && i + 1 < argc) passthrough.push_back(argv[++i]);
        } else {
            disc_path = a;
            discs.push_back(a);
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) std::fprintf(stderr, "[nativetm] %s\n", SDL_GetError());
    const std::string self = self_path(argv[0]);

    // Ranked play: --ranked, then any number of discs (or those added in the menu).
    if (ranked) {
        std::vector<std::string> online{self, "--ranked-pool", ""}, options;
        for (size_t i = 0; i < passthrough.size(); ++i) {
            const std::string& o = passthrough[i];
            if ((o == "--server" || o == "--server-key" || o == "--online-data") && i + 1 < passthrough.size()) {
                online.push_back(o);
                online.push_back(passthrough[++i]);
            } else {
                options.push_back(o);
            }
        }
        fs::path pool;
        std::string err;
        if (!prepare_ranked(self, discs.empty() ? added_discs() : discs, options, print_progress, pool, err)) {
            fail(err);
            return 1;
        }
        online[2] = pool.string();
        std::vector<char*> args;
        for (std::string& o : online) args.push_back(o.data());
        args.push_back(nullptr);
        const int code = online_command(int(args.size()) - 1, args.data());
        std::error_code ec;
        fs::remove(pool, ec);
        return code;
    }

    // No disc given: the menu, unless running unattended.
    if (disc_path.empty() && !s_quiet_dialogs && !SDL_getenv("NATIVETM_NO_LAUNCHER")) {
        std::shared_ptr<Session> session;
        LauncherHost host;
        host.data_dir = data_dir();
        host.last_disc = last_disc();
        host.windows =
#ifdef _WIN32
            true;
#else
            false;
#endif
        host.identify = [](const std::string& disc, std::string& err) {
            std::string boot;
            identify_disc(disc, boot, err);
            return boot;
        };
        const bool rebuild_flag = rebuild;
        host.stat_numbers = stat_numbers;
        host.vehicle_file = [](const std::string& id, const std::string& disc, const std::string& path, std::vector<uint8_t>& out) {
            return vehicle_file(id, disc, path, out);
        };
        host.stop_prepare = [] { g_stop_build = true; };
        host.prepare = [&](const std::string& disc, bool rebuild, const std::vector<std::string>& args,
                           const std::function<void(const std::string&)>& status, std::string& err) {
            auto s = std::make_shared<Session>();
            g_stop_build = false;
            // Options given on the command line win over the menu's settings.
            std::vector<std::string> pass = args;
            pass.insert(pass.end(), passthrough.begin(), passthrough.end());
            if (!prepare_session(disc, rebuild || rebuild_flag, pass, *s, err)) return false;
            if (!build_session(*s, err, [&](const std::string& line) {
                    print_progress(line);
                    status(line);
                }))
                return false;
            session = s;
            return true;
        };
        host.play = [&](std::string& err) {
            if (!session) {
                err = "the game is not ready";
                return -1;
            }
            // Settings changed in the in-game menu come back in this file;
            // the launcher takes them in once the game ends.
            const fs::path changes = data_dir() / "ingame-settings.txt";
            std::error_code ec;
            fs::remove(changes, ec);
            return play_session(self, *session, err, {"--settings-out", changes.string()});
        };
        host.self_test = [](std::string& err) { return run_self_test(err, print_progress); };
        // Online: commands run as copies of NativeTM; the menu shows what they print.
        host.online_available = online_server_built_in() != 0;
        host.online_signed_in = [] {
            std::error_code ec;
            return fs::exists(data_dir() / "online" / "online.dat", ec);
        };
        host.ranked_open = game_ranked_open;
        host.run_online = [self](const std::vector<std::string>& args,
                                 const std::function<void(const std::string&)>& line, bool quiet, std::string& err) {
            std::vector<std::string> all{self};
            all.insert(all.end(), args.begin(), args.end());
            return run_printing(g_online_runs[quiet], all, line, err);
        };
        host.run_ranked = [self](const std::vector<std::string>& discs, const std::vector<std::string>& args,
                                 const std::vector<std::string>& way,
                                 const std::function<void(const std::string&)>& status,
                                 const std::function<void(const std::string&)>& line, std::string& err) {
            fs::path pool;
            const auto say = [&](const std::string& t) {
                print_progress(t);
                status(t);
            };
            if (!prepare_ranked(self, discs, args, say, pool, err)) return -1;
            std::vector<std::string> all{self, "--ranked-pool", pool.string()};
            all.insert(all.end(), way.begin(), way.end());
            const int code = run_printing(g_online_runs[0], all, line, err);
            std::error_code ec;
            fs::remove(pool, ec);
            return code;
        };
        host.begin_online = [] {
            std::lock_guard<std::mutex> lock(g_online_runs[0].mutex);
            g_online_runs[0].cancelled = false;
        };
        host.cancel_online = [](bool quiet) { cancel_printing(g_online_runs[quiet]); };
        host.answer_online = [](const std::string& text) { write_line(g_online_runs[0], text); };
        host.run_people = [self](const std::function<void(const std::string&)>& line, std::string& err) {
            {
                std::lock_guard<std::mutex> lock(g_online_runs[2].mutex);
                g_online_runs[2].cancelled = false;
            }
            return run_printing(g_online_runs[2], {self, "--people"}, line, err);
        };
        host.tell_people = [](const std::string& request) { write_line(g_online_runs[2], request); };
        host.stop_people = [] { cancel_printing(g_online_runs[2]); };
        for (int kind = 0; kind < 3; ++kind)
            for (int id = 0; id < 256; ++id)
                if (const int level = unlock_level(UnlockKind(kind), id); level >= 0)
                    host.unlocks.push_back({kind, id, level, unlock_name(UnlockKind(kind), id), unlock_tier(UnlockKind(kind), id)});
        std::stable_sort(host.unlocks.begin(), host.unlocks.end(), [](const auto& a, const auto& b) { return a.tier != b.tier ? a.tier < b.tier : a.level < b.level; });
        // The auto updater: replaces this copy with the newest release.
        const fs::path install_dir = base_dir(), update_dir = host.data_dir / "update";
        nativetm::player::tidy_after_update(install_dir, update_dir);
        host.version = nativetm::player::build_version();
        if (nativetm::player::can_update_in_place(install_dir) && !SDL_getenv("NATIVETM_NO_UPDATES"))
            host.check_update = nativetm::player::check_for_update;
        host.install_update = [install_dir, update_dir](const nativetm::launcher::update::Release& r,
                                                        const std::function<void(const std::string&)>& status,
                                                        std::string& err) {
            return nativetm::player::install_update(r, update_dir, install_dir, status, err);
        };
        host.restart = [install_dir](std::string& err) { return nativetm::player::start_new_copy(install_dir, err); };
        const int code = run_launcher(host);
        if (code >= 0) return code;
        // A test run of the menu has no one to answer a file dialog.
        if (SDL_getenv("NATIVETM_MENU_FRAMES")) return 1;
        // The menu could not open (no display, say): fall back to asking for a disc.
        std::fprintf(stderr, "[nativetm] the menu could not open; asking for a disc instead\n");
    }

    if (disc_path.empty()) {
        std::string last = last_disc();
        if (!last.empty() && fs::exists(last)) disc_path = last;
    }
    if (disc_path.empty()) disc_path = choose_disc();
    if (disc_path.empty()) return 0;

    std::string err;
    Session session;
    if (!prepare_session(disc_path, rebuild, passthrough, session, err) ||
        !build_session(session, err, print_progress)) {
        fail(err);
        return 1;
    }
    int code = play_session(self, session, err);
    if (code < 0) {
        fail(err);
        return 1;
    }
    return code;
}
