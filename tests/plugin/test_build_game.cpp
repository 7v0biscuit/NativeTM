// Building a game before it starts, and everything that can go wrong with it.
// Arguments: the C compiler (or zig) and the player's sdk folder.
#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "build_game.h"
#include "plugin_host.h"
#include "testing.h"

namespace fs = std::filesystem;

static std::string g_compiler, g_sdk;

static std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
static void spill(const fs::path& p, const std::string& text) {
    std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}

struct Build {
    fs::path dir;
    BuildRequest req;
    std::string plugin, err;
    std::atomic<int> recompiled{0}, compiled{0};
    std::vector<std::string> lines;

    explicit Build(const std::string& name) : dir(fs::path("build_game_test") / name) {
        fs::remove_all(dir);
        fs::create_directories(dir / "mods");
        fs::copy(g_sdk, dir / "sdk", fs::copy_options::recursive);
        std::vector<uint8_t> exe(0x1000, 0);  // `jr $ra; nop`
        std::memcpy(exe.data(), "PS-X EXE", 8);
        const auto put = [&](size_t at, uint32_t v) {
            for (int i = 0; i < 4; ++i) exe[at + i] = uint8_t(v >> (8 * i));
        };
        put(0x10, 0x80010000u), put(0x18, 0x80010000u), put(0x1C, 0x800u), put(0x30, 0x801FFFF0u), put(0x800, 0x03E00008u);
        req.exe = exe;
        req.cache_dir = (dir / "game").string();
        req.compiler = g_compiler;
        req.sdk_dir = (dir / "sdk").string();
        req.mods_dir = (dir / "mods").string();
    }
    bool run() {
        lines.clear();
        err.clear();
        return build_game_plugin(req, plugin, err, [this](const std::string& line) {
            if (line.rfind("Recompiling", 0) == 0) ++recompiled;
            if (line.rfind("Compiled ", 0) == 0) ++compiled;
            lines.push_back(line);
        });
    }
    bool loads() {
        char why[512] = "";
        return plugin_check(plugin.c_str(), why, sizeof why) == 0;
    }
};

TEST(a_build_is_used_again_until_something_it_is_made_from_changes) {
    Build b("reuse");
    CHECK(b.run());
    CHECK(b.loads());
    CHECK(b.run());
    CHECK(b.lines.empty());
    spill(b.dir / "sdk/include/gte.h", slurp(b.dir / "sdk/include/gte.h") + "\n/* a newer NativeTM */\n");
    CHECK(b.run());
    CHECK_EQ(b.recompiled.load(), 2);
    spill(b.dir / "mods/shared.h", "#define SPEED 2\n");  // a code mod may include it
    CHECK(b.run());
    CHECK_EQ(b.recompiled.load(), 3);
}

TEST(a_damaged_build_is_made_again) {
    Build b("damaged");
    CHECK(b.run());
    const std::string good = slurp(b.plugin);
    spill(b.plugin, good.substr(0, good.size() / 2));
    CHECK(b.run());
    CHECK(b.loads());
    // Also when one of the parts it would be put together from is bad.
    for (const auto& e : fs::directory_iterator(fs::path(b.req.cache_dir) / "obj")) spill(e.path(), "not an object");
    fs::remove(b.plugin);
    CHECK(b.run());
    CHECK(b.loads());
}

TEST(a_build_that_fails_leaves_the_last_good_one) {
    Build b("failed");
    CHECK(b.run());
    const std::string good = slurp(b.plugin);
    spill(b.dir / "mods/broken.c", "this is not C\n");
    CHECK(!b.run());
    // What the compiler said is told, and kept.
    CHECK(b.err.find("unknown type name") != std::string::npos);
    CHECK(slurp(fs::path(b.req.cache_dir) / "build.log").find("unknown type name") != std::string::npos);
    CHECK(slurp(b.plugin) == good);
    fs::remove(b.dir / "mods/broken.c");
    CHECK(b.run());
    CHECK(b.lines.empty());  // still the one from before
}

TEST(two_copies_build_a_game_once) {
    Build a("twice");
    Build* one = &a;
    std::string plugin, err;
    std::atomic<int> recompiled{0};
    bool first = false, second = false;
    std::thread other([&] {
        second = build_game_plugin(one->req, plugin, err, [&](const std::string& l) { recompiled += l.rfind("Recompiling", 0) == 0; });
    });
    first = a.run();
    other.join();
    CHECK(first && second);
    CHECK_EQ(a.recompiled + recompiled, 1);
    CHECK(a.loads());
}

TEST(a_build_can_be_stopped) {
    Build b("stopped");
    std::atomic<bool> stop{false};
    b.req.stop = &stop;
    CHECK(b.run());
    const std::string good = slurp(b.plugin);
    b.req.force = true;
    stop = true;
    CHECK(!b.run());
    CHECK_EQ(b.err, std::string("stopped"));
    CHECK(slurp(b.plugin) == good);
    stop = false;
    b.req.force = false;
    CHECK(b.run());
    CHECK(b.lines.empty());
}

TEST(a_build_stopped_while_compiling_ends_the_compiler_and_can_carry_on) {
    Build b("stopped_later");
    std::atomic<bool> stop{false};
    b.req.stop = &stop;
    // Something for the compiler to be busy with for a good while.
    std::string slow = "#include \"psx_runtime.h\"\n";
    for (int i = 0; i < 20000; ++i)
        slow += "int busy_" + std::to_string(i) + "(int a) { for (int i = 0; i < a; ++i) a ^= i * " + std::to_string(i) + "; return a; }\n";
    spill(b.dir / "mods/slow.c", slow);
    std::string plugin, err;
    std::thread later([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        stop = true;
    });
    const auto start = std::chrono::steady_clock::now();
    CHECK(!build_game_plugin(b.req, plugin, err, [](const std::string&) {}));
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    later.join();
    CHECK_EQ(err, std::string("stopped"));
    CHECK(took < 5);
    CHECK(!fs::exists(b.dir / "game" / plugin_file_name()));
    stop = false;
    fs::remove(b.dir / "mods/slow.c");
    CHECK(b.run());
    CHECK(b.loads());
}

TEST(a_full_disk_is_reported_before_building) {
    Build b("full");
    b.req.space_needed = ~0ull;
    CHECK(!b.run());
    CHECK(b.err.find("space") != std::string::npos);
    CHECK_EQ(b.recompiled.load(), 0);
}

TEST(a_compiler_is_told_apart_by_what_it_is) {
    fs::create_directories("build_game_test");
    const std::string p = "build_game_test/compiler";
    spill(p, "version one");
    const uint64_t one = compiler_identity(p);
    CHECK_EQ(compiler_identity(p), one);
    spill(p, "version two");
    CHECK(compiler_identity(p) != one);
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    g_compiler = argv[1];
    g_sdk = argv[2];
    const std::string cache = fs::absolute("build_game_test/compiler-cache").string();
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "ZIG_GLOBAL_CACHE_DIR", cache.c_str(), true);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "ZIG_LOCAL_CACHE_DIR", cache.c_str(), true);
    return run_all_tests();
}
