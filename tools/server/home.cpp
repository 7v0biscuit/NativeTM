#include "home.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

extern "C" {
#include "session.h"
}

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

std::string to_hex(const uint8_t* p, size_t n) {
    static const char* const d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

bool read_key(const std::string& path, uint8_t secret[32]) {
    std::ifstream f(path);
    std::string s;
    if (!f || !std::getline(f, s) || s.size() < 64) return false;
    for (size_t i = 0; i < 32; ++i) {
        unsigned v;
        if (!std::isxdigit(static_cast<unsigned char>(s[2 * i])) || std::sscanf(s.c_str() + 2 * i, "%2x", &v) != 1) return false;
        secret[i] = uint8_t(v);
    }
    return true;
}

std::string public_key(const uint8_t secret[32]) {
    uint8_t seed[32], again[32], pub[32];
    std::memcpy(seed, secret, 32);
    on_keypair(again, pub, seed);
    return to_hex(pub, 32);
}

std::string find_server_folder(const std::string& from, const std::string& key_hex) {
    std::error_code ec;
    std::vector<fs::path> beside;
    fs::path at = fs::canonical(from, ec);
    for (int up = 0; up < 6 && !at.empty(); ++up) {
        beside.push_back(at);
        for (const char* usual : {"Desktop", "Downloads", "Documents", "OneDrive/Desktop", "OneDrive/Documents"})
            if (fs::is_directory(at / usual, ec)) beside.push_back(at / usual);
        if (!at.has_relative_path()) break;
        at = at.parent_path();
    }
#ifdef _WIN32
    for (char drive = 'C'; drive <= 'Z'; ++drive) {
        const std::string root = std::string(1, drive) + ":\\";
        if (GetDriveTypeA(root.c_str()) == DRIVE_FIXED) beside.push_back(root);
    }
#endif
    fs::path best;
    fs::file_time_type best_used{};
    const auto look = [&](const fs::path& dir) {
        uint8_t secret[32];
        std::error_code e;
        if (!fs::is_regular_file(dir / kKeyFile, e) || !read_key((dir / kKeyFile).string(), secret)) return;
        const std::string pub = public_key(secret);
        if (!std::equal(pub.begin(), pub.end(), key_hex.begin(), key_hex.end(),
                        [](char a, char b) { return a == char(std::tolower(static_cast<unsigned char>(b))); }))
            return;
        fs::file_time_type used = fs::last_write_time(dir / "nativetm-server.dat", e);
        if (e) used = fs::file_time_type::min();
        if (best.empty() || used > best_used) {
            best = dir;
            best_used = used;
        }
    };
    for (const fs::path& base : beside) {
        look(base);
        int seen = 0;
        for (fs::directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && seen < 2000;
             it.increment(ec), ++seen) {
            std::error_code e;
            if (!it->is_directory(e)) continue;
            look(it->path());
            look(it->path() / "server");
            look(it->path() / it->path().filename() / "server");  // how Windows unpacks a zip
        }
        ec.clear();
    }
    return best.string();
}
