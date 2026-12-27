#include "build_game.h"
#include "plugin_api.h"
#include "plugin_host.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include "analysis.h"
#include "emit.h"
#include "exe.h"
#include "recompile.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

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
uint64_t headers_hash(const fs::path& dir, bool recursive, uint64_t h);

constexpr uint64_t kHashStart = 1469598103934665603ull;
constexpr const char* kStopped = "stopped";

// How every part is compiled. Part of the cache key.
const std::vector<const char*> kCompileFlags = {"-c", "-O2", "-w", "-fwrapv", "-fno-strict-aliasing",
#ifndef _WIN32
                                                "-fPIC",
#endif
                                                "-DNATIVETM_PLUGIN=1"};

// The compiler, how it is run, what it is run for and the headers it is given.
uint64_t toolchain_hash(const BuildRequest& req) {
    uint64_t h = fnv1a(kHashStart, kBuildVersion, std::strlen(kBuildVersion));
    const uint64_t compiler = compiler_identity(req.compiler);
    h = fnv1a(h, &compiler, sizeof compiler);
    for (const char* f : kCompileFlags) h = fnv1a(h, f, std::strlen(f) + 1);
    const std::string target = std::string(SDL_GetPlatform()) + " " +
#if defined(__aarch64__) || defined(_M_ARM64)
                               "arm64";
#else
                               "x64";
#endif
    h = fnv1a(h, target.data(), target.size());
    const std::string stub = read_text(fs::path(req.sdk_dir) / "plugin_stub.c");
    h = fnv1a(h, stub.data(), stub.size());
    return headers_hash(req.sdk_dir, true, h);
}

// Held while a game is built, so that two copies of NativeTM never build the
// same one at once. The system lets go of it if the holder dies.
class BuildLock {
public:
    ~BuildLock() {
#ifdef _WIN32
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
#else
        if (file_ >= 0) ::close(file_);
#endif
    }
    // 1: taken, 0: someone else has it, -1: the file cannot be made.
    int take(const fs::path& path) {
#ifdef _WIN32
        if (file_ == INVALID_HANDLE_VALUE)
            file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) return -1;
        OVERLAPPED at = {};
        return LockFileEx(file_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at) ? 1 : 0;
#else
        if (file_ < 0) file_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (file_ < 0) return -1;
        return ::flock(file_, LOCK_EX | LOCK_NB) == 0 ? 1 : 0;
#endif
    }

private:
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
#else
    int file_ = -1;
#endif
};

std::string hash_line(const std::string& bytes) {
    std::ostringstream s;
    s << std::hex << fnv1a(kHashStart, bytes.data(), bytes.size()) << '\n';
    return s.str();
}

// Written whole or not at all.
bool write_whole(const fs::path& p, const std::string& text) {
    const fs::path part = p.string() + ".part";
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f << text;
        f.flush();
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(part, p, ec);
    return !ec;
}

std::string cache_key(const BuildRequest& req, const std::vector<CodeBlock>& blocks) {
    uint64_t h = toolchain_hash(req);
    h = fnv1a(h, req.exe.data(), req.exe.size());
    h = fnv1a(h, req.config_text.data(), req.config_text.size());
    for (const CodeBlock& b : blocks) {
        h = fnv1a(h, &b.base, sizeof b.base);
        h = fnv1a(h, b.bytes.data(), b.bytes.size());
        for (uint32_t t : b.targets) h = fnv1a(h, &t, sizeof t);
    }
    for (const CodeModule& m : req.modules.modules) {
        h = fnv1a(h, m.name.data(), m.name.size());
        h = fnv1a(h, &m.whole, sizeof m.whole);
    }
    // Files that come with NativeTM and mods: their names and contents, so
    // adding or editing one rebuilds.
    for (const std::string& b : req.built_in) {
        std::string name = fs::path(b).filename().string(), text = read_text(b);
        h = fnv1a(h, name.data(), name.size());
        h = fnv1a(h, text.data(), text.size());
    }
    std::error_code ec;
    if (!req.mods_dir.empty() && fs::is_directory(req.mods_dir, ec)) {
        std::vector<fs::path> mods;
        for (const auto& e : fs::directory_iterator(req.mods_dir, ec))
            if (e.is_regular_file() && (e.path().extension() == ".c" || e.path().extension() == ".h")) mods.push_back(e.path());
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
// It is ended early when stop becomes true.
int run(const std::vector<std::string>& args, std::string& output, const std::atomic<bool>* stop) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_Process* p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!p) {
        output = std::string("cannot start ") + args[0] + ": " + SDL_GetError();
        return -1;
    }
    int code = -1;
    bool killed = false;
    SDL_IOStream* out = SDL_GetProcessOutput(p);
    char buf[4096];
    const auto drain = [&] {
        size_t n;
        while (out && (n = SDL_ReadIO(out, buf, sizeof buf)) > 0) output.append(buf, n);
    };
    for (;;) {
        const bool ended = SDL_WaitProcess(p, false, &code);
        drain();
        if (ended) break;
        if (stop && *stop && !killed) killed = SDL_KillProcess(p, true);
        SDL_Delay(5);
    }
    SDL_DestroyProcess(p);
    return killed ? -1 : code;
}

std::vector<std::string> compiler_command(const BuildRequest& req) {
    std::vector<std::string> cmd{req.compiler};
    if (is_zig(req.compiler)) cmd.push_back("cc");
    return cmd;
}

// Every header under a folder, as one hash.
uint64_t headers_hash(const fs::path& dir, bool recursive, uint64_t h) {
    std::vector<fs::path> files;
    std::error_code ec;
    const auto add = [&](const fs::path& f) {
        if (f.extension() == ".h") files.push_back(f);
    };
    if (recursive)
        for (const auto& e : fs::recursive_directory_iterator(dir, ec)) add(e.path());
    else
        for (const auto& e : fs::directory_iterator(dir, ec)) add(e.path());
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
        const std::string text = f.filename().string() + read_text(f);
        h = fnv1a(h, text.data(), text.size());
    }
    return h;
}

// Compiles what changed: a part is named by its source, the headers it can
// see and the compiler, so one from the last build is used again.
bool compile_all(const BuildRequest& req, const fs::path& src, const fs::path& obj,
                 std::vector<fs::path>& objects, bool fresh, std::string& err, std::string& log,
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
    const uint64_t base = headers_hash(src, false, toolchain_hash(req));
    std::map<fs::path, uint64_t> folder;
    std::vector<bool> reuse;
    for (const fs::path& f : sources) {
        const fs::path dir = f.parent_path();
        if (!folder.count(dir)) folder[dir] = headers_hash(dir, false, base);
        const std::string text = fs::relative(f, src).generic_string() + read_text(f);
        std::ostringstream name;
        name << std::hex << fnv1a(folder[dir], text.data(), text.size()) << ".o";
        objects.push_back(obj / name.str());
        // A mod can include anything, so it is always compiled.
        reuse.push_back(f.filename().string().rfind("mod_", 0) != 0 && !fresh && fs::exists(objects.back()));
    }

    std::atomic<size_t> next{0}, done{0};
    std::mutex lock;
    std::string first_error;
    auto worker = [&]() {
        for (;;) {
            size_t i = next++;
            if (i >= sources.size() || (req.stop && *req.stop)) return;
            if (reuse[i]) {
                std::lock_guard<std::mutex> g(lock);
                ++done;
                continue;
            }
            const fs::path part = objects[i].string() + ".part";
            std::vector<std::string> cmd = compiler_command(req);
            for (const char* a : kCompileFlags) cmd.push_back(a);
            cmd.push_back("-I" + (fs::path(req.sdk_dir) / "include").string());
            cmd.push_back("-I" + src.string());
            cmd.push_back(sources[i].string());
            cmd.push_back("-o");
            cmd.push_back(part.string());
            std::string out;
            int code = run(cmd, out, req.stop);
            std::error_code moved;
            if (code == 0) {
                fs::rename(part, objects[i], moved);
                if (moved) {
                    code = -1;
                    out = moved.message();
                }
            }
            std::lock_guard<std::mutex> g(lock);
            if (!out.empty()) log += sources[i].filename().string() + ":\n" + out + "\n";
            if (req.stop && *req.stop) return;
            if (code != 0 && first_error.empty())
                first_error = "compiling " + sources[i].filename().string() + " failed:\n" + out;
            progress("Compiled " + std::to_string(++done) + " of " + std::to_string(sources.size()) + " parts");
        }
    };
    // One compiler per core, as long as each can have 700 MB.
    const unsigned n = unsigned(std::max(1, std::min({SDL_GetNumLogicalCPUCores(), 16, SDL_GetSystemRAM() / 700})));
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < n; ++i) threads.emplace_back(worker);
    for (auto& t : threads) t.join();
    if (req.stop && *req.stop) {
        err = kStopped;
        return false;
    }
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

uint64_t compiler_identity(const std::string& path) {
    // Its size and both ends: a compiler is too big to read whole each time.
    uint64_t h = fnv1a(kHashStart, path.data(), path.size());
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return h;
    const int64_t size = int64_t(f.tellg());
    h = fnv1a(h, &size, sizeof size);
    std::vector<char> part(1 << 16);
    for (int64_t at : {int64_t(0), std::max<int64_t>(0, size - int64_t(part.size()))}) {
        f.clear();
        f.seekg(at);
        f.read(part.data(), std::streamsize(part.size()));
        h = fnv1a(h, part.data(), size_t(f.gcount()));
    }
    return h;
}

static bool build_locked(const BuildRequest& req, const std::vector<CodeBlock>& blocks, const std::string& key,
                         const fs::path& plugin, std::string& err, std::string& log,
                         const std::function<void(const std::string&)>& progress);

bool build_game_plugin(const BuildRequest& req, std::string& plugin_path, std::string& err,
                       const std::function<void(const std::string&)>& progress) {
    fs::path cache(req.cache_dir);
    std::error_code ec;
    fs::create_directories(cache, ec);
    fs::path plugin = cache / plugin_file_name();
    const fs::path key_file = cache / "build.key", aside = cache / ("last-" + plugin_file_name());
    std::vector<CodeBlock> blocks;
    if (!load_code_blocks(req.captures_dir, blocks, err)) return false;
    blocks.insert(blocks.end(), req.code_files.begin(), req.code_files.end());
    std::string key = cache_key(req, blocks);
    plugin_path = plugin.string();
    // Good when it was made from the same things and is still as it was made.
    const auto good = [&] {
        if (req.force || !fs::exists(plugin, ec)) return false;
        const std::string have = read_text(key_file);
        return have.rfind(key, 0) == 0 && have == key + hash_line(read_text(plugin));
    };
    if (good()) return true;

    BuildLock lock;
    for (bool told = false;;) {
        const int got = lock.take(cache / "build.lock");
        if (got > 0) break;
        if (got < 0) {
            err = "cannot write in " + cache.string();
            return false;
        }
        if (!told) progress("Another copy of NativeTM is building this game: waiting for it");
        told = true;
        if (req.stop && *req.stop) {
            err = kStopped;
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    // A build cut short between its last two steps leaves the old one aside.
    if (!fs::exists(plugin, ec) && fs::exists(aside, ec)) fs::rename(aside, plugin, ec);
    if (good()) return true;

    const fs::space_info space = fs::space(cache, ec);
    if (!ec && space.available < req.space_needed) {
        err = "there isn't enough free disk space to build the game: about " +
              std::to_string(req.space_needed >> 20) + " MB is needed in " + cache.string();
        return false;
    }
    std::string log;
    const Uint64 began = SDL_GetTicksNS();
    const bool ok = build_locked(req, blocks, key, plugin, err, log, [&](const std::string& line) {
        progress(line);
        if (line.rfind("Compiled ", 0) == 0) return;
        char at[24];
        std::snprintf(at, sizeof at, "%7.2f s  ", double(SDL_GetTicksNS() - began) / 1e9);
        log += at + line + "\n";
    });
    write_whole(cache / "build.log", log + (ok ? "" : "Failed: " + err + "\n"));
    return ok;
}

static bool build_locked(const BuildRequest& req, const std::vector<CodeBlock>& blocks, const std::string& key,
                         const fs::path& plugin, std::string& err, std::string& log,
                         const std::function<void(const std::string&)>& progress) {
    const fs::path cache = plugin.parent_path(), aside = cache / ("last-" + plugin_file_name());
    std::error_code ec;
    const auto stopped = [&] {
        if (!req.stop || !*req.stop) return false;
        err = kStopped;
        return true;
    };
    if (stopped()) return false;
    progress("Recompiling the game's code (first launch only)");
    PsxExe exe;
    if (!parse_psx_exe(req.exe, exe, err)) return false;
    if (!apply_code_patches(exe, req.code_patches, err)) return false;
    fs::path src = cache / "src", obj = cache / "obj";
    fs::remove_all(src, ec);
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
                           req.result, req.online, stats, req.imports, req.modules, req.built_in)) return false;
    progress("Recompiled " + std::to_string(result.functions) + " functions" +
             (result.blocks ? " and " + std::to_string(result.block_functions) + " in " +
                                  std::to_string(result.blocks) + " unpacked code blocks"
                            : "") +
             (result.modules ? " and " + std::to_string(result.module_functions) + " in " + std::to_string(result.modules) + " code modules" : "") +
             (result.mods ? ", with " + std::to_string(result.mods) + " mods" : ""));

    progress("Compiling (this takes a few minutes, once)");
    if (stopped()) return false;
    std::vector<fs::path> objects;
    const fs::path tmp = cache / ("building-" + plugin_file_name());
    // Parts kept from an earlier build may be damaged: if the game cannot be
    // put together from them, every part is compiled again, once.
    for (bool fresh = req.force;; fresh = true) {
        objects.clear();
        if (!compile_all(req, src, obj, objects, fresh, err, log, progress)) return false;
        std::vector<std::string> cmd = compiler_command(req);
        cmd.push_back("-shared");
        for (const fs::path& o : objects) cmd.push_back(o.string());
        cmd.push_back("-o");
        cmd.push_back(tmp.string());
        std::string out;
        char why[512] = "";
        const int code = run(cmd, out, req.stop);
        if (!out.empty()) log += "Linking:\n" + out + "\n";
        if (stopped()) return false;
        if (code == 0 && plugin_check(tmp.string().c_str(), why, sizeof why) == 0) break;
        err = code != 0 ? "linking the game failed:\n" + out : std::string("the built game does not start: ") + why;
        if (fresh) return false;
        progress("Compiling every part again");
    }
    err.clear();
    // The old build steps aside until the new one is in its place.
    const std::string hash = hash_line(read_text(tmp));
    fs::remove(aside, ec);
    fs::rename(plugin, aside, ec);
    fs::rename(tmp, plugin, ec);
    if (ec) {
        err = "cannot write " + plugin.string() + ": " + ec.message();
        std::error_code back;
        fs::rename(aside, plugin, back);
        return false;
    }
    if (!write_whole(cache / "build.key", key + hash)) log += "cannot write build.key: the next start builds again\n";
    fs::remove(aside, ec);
    // Keep this build's parts for the next one, and nothing older.
    const std::set<fs::path> used(objects.begin(), objects.end());
    std::vector<fs::path> old;
    for (const auto& e : fs::directory_iterator(obj, ec))
        if (!used.count(e.path())) old.push_back(e.path());
    for (const fs::path& f : old) fs::remove(f, ec);
    progress("Built " + plugin.string());
    return true;
}
