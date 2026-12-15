// NativeTM: the one-click player. Pick your own Twisted Metal disc image; the
// first launch recompiles the game and compiles it on this machine with the
// compiler shipped alongside, later launches start straight away.
//
//   NativeTM [options] [disc.cue|disc.bin|disc.iso]
//
// Options are those of the game launcher (see docs/building.md), plus
// --rebuild (build the game again) and --self-test (check the compiler works).
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "build_game.h"
#include "config.h"
#include "disc.h"
#include "plugin_host.h"
#include "psx_runtime.h"

extern "C" int nativetm_main(int argc, char** argv);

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

int self_test() {
    s_quiet_dialogs = true;
    prepare_compiler_environment();
    BuildRequest req;
    req.exe = self_test_exe();
    req.cache_dir = (data_dir() / "self-test").string();
    req.compiler = compiler_path();
    req.sdk_dir = (base_dir() / "sdk").string();
    req.force = true;
    std::string plugin, err;
    if (!build_game_plugin(req, plugin, err, [](const std::string& s) { std::printf("[nativetm] %s\n", s.c_str()); })) {
        fail("self-test: " + err);
        return 1;
    }
    char lerr[512];
    if (plugin_load(plugin.c_str(), lerr, sizeof lerr) != 0) {
        fail(std::string("self-test: ") + lerr);
        return 1;
    }
    RecompFunc entry = recomp_lookup(plugin_entry_pc());
    if (!entry) {
        fail("self-test: the plugin has no entry function");
        return 1;
    }
    mem_reset();
    CPUContext ctx = {};
    ctx.r[31] = 0x80010000u;
    entry(&ctx);
    std::printf("[nativetm] self-test passed\n");
    return 0;
}

// The game runs in a child process (`--play-plugin <plugin> ...`), so that when
// it reaches code it unpacked at run time the player can capture it, rebuild
// and start the game again.
int play_plugin(int argc, char** argv) {
    char lerr[1024];
    if (plugin_load(argv[2], lerr, sizeof lerr) != 0) {
        std::fprintf(stderr, "[nativetm] %s\n", lerr);
        return 1;
    }
    std::vector<char*> args{argv[0]};
    for (int i = 3; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    return nativetm_main(static_cast<int>(args.size()) - 1, args.data());
}

std::string self_path(const char* argv0) {
    fs::path name = fs::path(argv0).filename();
#ifdef _WIN32
    if (name.extension() != ".exe") name += ".exe";
#endif
    return (base_dir() / name).string();
}

int run_game(const std::string& self, const std::string& plugin, const std::vector<std::string>& game_args) {
    std::vector<std::string> args{self, "--play-plugin", plugin};
    args.insert(args.end(), game_args.begin(), game_args.end());
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_Process* p = SDL_CreateProcess(argv.data(), false);
    if (!p) {
        fail(std::string("cannot start the game: ") + SDL_GetError());
        return 1;
    }
    int code = 1;
    SDL_WaitProcess(p, true, &code);
    SDL_DestroyProcess(p);
    return code;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "--play-plugin") == 0) return play_plugin(argc, argv);
    std::vector<std::string> passthrough;
    std::string disc_path;
    bool rebuild = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--self-test") return self_test();
        if (a == "--rebuild") {
            rebuild = true;
        } else if (a == "--headless") {
            s_quiet_dialogs = true;
            passthrough.push_back(a);
        } else if (a.rfind("--", 0) == 0) {
            passthrough.push_back(a);
            // Options that take a value keep it with them.
            static const char* with_value[] = {"--filter", "--screenshot", "--frames",
                                               "--renderer", "--scale", "--true-colour", "--precise-vertices",
                                               "--widescreen", "--frame-limit", "--cpu-speed", "--input",
                                               "--dump", "--dump-every", "--memcard1", "--memcard2",
                                               "--dump-audio"};
            for (const char* w : with_value)
                if (a == w && i + 1 < argc) passthrough.push_back(argv[++i]);
        } else {
            disc_path = a;
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) std::fprintf(stderr, "[nativetm] %s\n", SDL_GetError());
    if (disc_path.empty()) {
        std::string last = read_text(last_disc_file());
        while (!last.empty() && (last.back() == '\n' || last.back() == '\r')) last.pop_back();
        if (!last.empty() && fs::exists(last)) disc_path = last;
    }
    if (disc_path.empty()) disc_path = choose_disc();
    if (disc_path.empty()) return 0;

    std::string err;
    std::unique_ptr<DiscImage> disc = DiscImage::open(disc_path, err);
    std::vector<DiscFile> files;
    std::vector<uint8_t> cnf;
    if (!disc || !list_files(*disc, files, err) || !read_disc_file(*disc, files, "SYSTEM.CNF", cnf)) {
        fail(disc_path + " is not a PlayStation disc image NativeTM can read" + (err.empty() ? "" : ": " + err));
        return 1;
    }
    std::string boot = boot_exe_from_system_cnf(std::string(cnf.begin(), cnf.end()));
    const KnownGame* game = nullptr;
    for (const KnownGame& g : kGames)
        if (SDL_strcasecmp(fs::path(boot).filename().string().c_str(), g.boot) == 0) game = &g;
    // The automated tests boot a synthetic disc with their own settings file.
    static KnownGame test_game{"", "test", "test disc"};
    const char* test_config = SDL_getenv("NATIVETM_TEST_GAME");
    if (!game && test_config) game = &test_game;
    if (!game) {
        fail("This disc (" + boot + ") is not one of the Twisted Metal games NativeTM supports.\n"
             "Supported: the USA releases of Twisted Metal, 2, III, 4 and Small Brawl.");
        return 1;
    }
    std::printf("[nativetm] %s (%s)\n", game->title, boot.c_str());
    std::ofstream(last_disc_file(), std::ios::binary) << disc_path << '\n';

    BuildRequest req;
    if (!read_disc_file(*disc, files, boot, req.exe)) {
        fail("cannot read " + boot + " from the disc");
        return 1;
    }
    disc.reset();
    fs::path config_path = game == &test_game ? fs::path(test_config)
                                              : base_dir() / "games" / game->id / "config.toml";
    RecompConfig cfg;
    if (!load_config(config_path.string(), cfg, err)) {
        fail(err);
        return 1;
    }
    req.entries = cfg.entries;
    req.skip = cfg.skip;
    req.code_patches = cfg.code_patches;
    req.config_text = read_text(config_path);
    req.cache_dir = (data_dir() / game->id).string();
    req.compiler = compiler_path();
    req.sdk_dir = (base_dir() / "sdk").string();
    req.force = rebuild;
    prepare_compiler_environment();
    req.captures_dir = (data_dir() / game->id / "captures").string();
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NATIVETM_CAPTURE_DIR", req.captures_dir.c_str(), true);
    auto progress = [](const std::string& s) {
        std::printf("[nativetm] %s\n", s.c_str());
        std::fflush(stdout);
    };

    // Memory cards live with the player's other data, one pair per game.
    for (int slot = 1; slot <= 2; ++slot) {
        std::string opt = "--memcard" + std::to_string(slot);
        if (std::find(passthrough.begin(), passthrough.end(), opt) != passthrough.end()) continue;
        fs::path dir = data_dir() / "memcards";
        std::error_code ec;
        fs::create_directories(dir, ec);
        passthrough.push_back(opt);
        passthrough.push_back((dir / (std::string(game->id) + "-card" + std::to_string(slot) + ".mcd")).string());
    }
    std::vector<std::string> game_args = passthrough;
    game_args.push_back(disc_path);
    const std::string self = self_path(argv[0]);

    for (int round = 0; round < 64; ++round) {
        std::string plugin;
        if (!build_game_plugin(req, plugin, err, progress)) {
            fail(err);
            return 1;
        }
        req.force = false;
        int code = run_game(self, plugin, game_args);
        if (code != RT_EXIT_CAPTURED) return code;
        std::printf("[nativetm] the game unpacked new code: rebuilding and starting again\n");
    }
    fail("the game kept unpacking new code; giving up");
    return 1;
}
