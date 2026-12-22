#include "build_game.h"
#include "plugin_api.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#include "analysis.h"
#include "emit.h"
#include "exe.h"
#include "recompile.h"

namespace fs = std::filesystem;

namespace {

// Bumped whenever generated code or the plugin interface changes, so plugins
// built by an older player are rebuilt.
// Follows the plugin version, so games built before a change to it are rebuilt.
#define NATIVETM_TEXT_OF(x) #x
#define NATIVETM_TEXT(x) NATIVETM_TEXT_OF(x)
constexpr const char* kBuildVersion = "nativetm-plugin-" NATIVETM_TEXT(NATIVETM_PLUGIN_API_VERSION);

uint64_t fnv1a(uint64_t h, const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

std::string read_text(const fs::path& p);

std::string cache_key(const BuildRequest& req, const std::vector<CodeBlock>& blocks) {
    uint64_t h = 1469598103934665603ull;
    h = fnv1a(h, kBuildVersion, std::strlen(kBuildVersion));
    h = fnv1a(h, req.exe.data(), req.exe.size());
    h = fnv1a(h, req.config_text.data(), req.config_text.size());
    for (const CodeBlock& b : blocks) {
        h = fnv1a(h, &b.base, sizeof b.base);
        h = fnv1a(h, b.bytes.data(), b.bytes.size());
        for (uint32_t t : b.targets) h = fnv1a(h, &t, sizeof t);
    }
    // Mods: their names and contents, so adding or editing one rebuilds.
    std::error_code ec;
    if (!req.mods_dir.empty() && fs::is_directory(req.mods_dir, ec)) {
        std::vector<fs::path> mods;
        for (const auto& e : fs::directory_iterator(req.mods_dir, ec))
            if (e.is_regular_file() && e.path().extension() == ".c") mods.push_back(e.path());
        std::sort(mods.begin(), mods.end());
        for (const fs::path& m : mods) {
            std::string name = m.filename().string(), text = read_text(m);
            h = fnv1a(h, name.data(), name.size());
            h = fnv1a(h, text.data(), text.size());
        }
    }
    std::ostringstream s;
    s << kBuildVersion << ' ' << std::hex << h << '\n';
    return s.str();
}

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

bool is_zig(const std::string& compiler) {
    std::string name = fs::path(compiler).stem().string();
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return name == "zig";
}

// Runs a program and returns its exit code; output gets everything it printed.
int run(const std::vector<std::string>& args, std::string& output) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_Process* p = SDL_CreateProcess(argv.data(), true);
    if (!p) {
        output = std::string("cannot start ") + args[0] + ": " + SDL_GetError();
        return -1;
    }
    size_t size = 0;
    int code = -1;
    void* data = SDL_ReadProcess(p, &size, &code);
    if (data) {
        output.assign(static_cast<const char*>(data), size);
        SDL_free(data);
    }
    SDL_DestroyProcess(p);
    return code;
}

std::vector<std::string> compiler_command(const BuildRequest& req) {
    std::vector<std::string> cmd{req.compiler};
    if (is_zig(req.compiler)) cmd.push_back("cc");
    return cmd;
}

bool compile_all(const BuildRequest& req, const fs::path& src, const fs::path& obj,
                 std::vector<fs::path>& objects, std::string& err,
                 const std::function<void(const std::string&)>& progress) {
    std::vector<fs::path> sources;
    for (const auto& e : fs::recursive_directory_iterator(src)) {
        std::string name = e.path().filename().string();
        if (name == "recomp_funcs.c" || name.rfind("recomp_code_", 0) == 0 ||
            (name.rfind("mod_", 0) == 0 && e.path().extension() == ".c" && e.path().parent_path() == src))
            sources.push_back(e.path());
    }
    std::sort(sources.begin(), sources.end());
    sources.push_back(fs::path(req.sdk_dir) / "plugin_stub.c");
    for (size_t i = 0; i < sources.size(); ++i) objects.push_back(obj / ("part" + std::to_string(i) + ".o"));

    std::atomic<size_t> next{0}, done{0};
    std::mutex lock;
    std::string first_error;
    auto worker = [&]() {
        for (;;) {
            size_t i = next++;
            if (i >= sources.size()) return;
            std::vector<std::string> cmd = compiler_command(req);
            for (const char* a : {"-c", "-O2", "-w", "-fwrapv", "-fno-strict-aliasing", "-DNATIVETM_PLUGIN=1"})
                cmd.push_back(a);
#ifndef _WIN32
            cmd.push_back("-fPIC");
#endif
            cmd.push_back("-I" + (fs::path(req.sdk_dir) / "include").string());
            cmd.push_back("-I" + src.string());
            cmd.push_back(sources[i].string());
            cmd.push_back("-o");
            cmd.push_back(objects[i].string());
            std::string out;
            int code = run(cmd, out);
            std::lock_guard<std::mutex> g(lock);
            if (code != 0 && first_error.empty())
                first_error = "compiling " + sources[i].filename().string() + " failed:\n" + out;
            progress("Compiled " + std::to_string(++done) + " of " + std::to_string(sources.size()) + " parts");
        }
    };
    unsigned n = std::max(1, std::min(SDL_GetNumLogicalCPUCores(), 16));
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < n; ++i) threads.emplace_back(worker);
    for (auto& t : threads) t.join();
    if (!first_error.empty()) {
        err = first_error;
        return false;
    }
    return true;
}

}  // namespace

std::string plugin_file_name() {
#if defined(_WIN32)
    return "game.dll";
#elif defined(__APPLE__)
    return "game.dylib";
#else
    return "game.so";
#endif
}

bool build_game_plugin(const BuildRequest& req, std::string& plugin_path, std::string& err,
                       const std::function<void(const std::string&)>& progress) {
    fs::path cache(req.cache_dir);
    std::error_code ec;
    fs::create_directories(cache, ec);
    fs::path plugin = cache / plugin_file_name();
    fs::path key_file = cache / "build.key";
    std::vector<CodeBlock> blocks;
    if (!load_code_blocks(req.captures_dir, blocks, err)) return false;
    std::string key = cache_key(req, blocks);
    plugin_path = plugin.string();
    if (!req.force && fs::exists(plugin) && read_text(key_file) == key) return true;

    progress("Recompiling the game's code (first launch only)");
    PsxExe exe;
    if (!parse_psx_exe(req.exe, exe, err)) return false;
    if (!apply_code_patches(exe, req.code_patches, err)) return false;
    fs::path src = cache / "src", obj = cache / "obj";
    fs::remove_all(src, ec);
    fs::remove_all(obj, ec);
    fs::create_directories(obj, ec);
    RecompileResult result;
    // In a program a mod replaced, some stats may have moved: leave those out.
    std::vector<StatDef> stats = req.stats;
    if (req.own_program) {
        stats.clear();
        for (const StatDef& d : req.stats) {
            std::vector<StatDef> one{d};
            std::string why;
            if (resolve_stats(exe, one, why)) stats.push_back(d);
        }
    }
    if (!recompile_program(exe, req.entries, req.skip, blocks, src.string(), result, err, req.mods_dir, req.cpu_speed,
                           req.result, req.online, stats, req.imports)) return false;
    progress("Recompiled " + std::to_string(result.functions) + " functions" +
             (result.blocks ? " and " + std::to_string(result.block_functions) + " in " +
                                  std::to_string(result.blocks) + " unpacked code blocks"
                            : "") +
             (result.mods ? ", with " + std::to_string(result.mods) + " mods" : ""));

    progress("Compiling (this takes a few minutes, once)");
    std::vector<fs::path> objects;
    if (!compile_all(req, src, obj, objects, err, progress)) return false;

    fs::path tmp = cache / ("building-" + plugin_file_name());
    std::vector<std::string> cmd = compiler_command(req);
    cmd.push_back("-shared");
    for (const fs::path& o : objects) cmd.push_back(o.string());
    cmd.push_back("-o");
    cmd.push_back(tmp.string());
    std::string out;
    if (run(cmd, out) != 0) {
        err = "linking the game failed:\n" + out;
        return false;
    }
    fs::remove(plugin, ec);
    fs::rename(tmp, plugin, ec);
    if (ec) {
        err = "cannot write " + plugin.string() + ": " + ec.message();
        return false;
    }
    std::ofstream(key_file, std::ios::binary) << key;
    fs::remove_all(obj, ec);
    progress("Built " + plugin.string());
    return true;
}
