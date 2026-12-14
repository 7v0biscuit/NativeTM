#include "disc.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace {

constexpr uint8_t kSync[12] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

// Parses a cue sheet: returns the first FILE's path and track 1's sector size.
bool parse_cue(const fs::path& cue, fs::path& bin, uint32_t& sector_size, std::string& err) {
    std::ifstream f(cue);
    if (!f) {
        err = "cannot open " + cue.string();
        return false;
    }
    std::string line;
    bool have_file = false;
    sector_size = 0;
    while (std::getline(f, line)) {
        std::string t = trim(line);
        std::string up = t;
        for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (!have_file && up.rfind("FILE", 0) == 0) {
            size_t q1 = t.find('"');
            size_t q2 = t.rfind('"');
            std::string name;
            if (q1 != std::string::npos && q2 > q1) {
                name = t.substr(q1 + 1, q2 - q1 - 1);
            } else {
                std::istringstream ss(t.substr(4));
                ss >> name;
            }
            bin = cue.parent_path() / name;
            have_file = true;
        } else if (have_file && sector_size == 0 && up.rfind("TRACK", 0) == 0) {
            if (up.find("/2352") != std::string::npos) sector_size = 2352;
            else if (up.find("MODE1/2048") != std::string::npos) sector_size = 2048;
            else {
                err = "unsupported track mode in cue sheet: " + t;
                return false;
            }
        }
    }
    if (!have_file || sector_size == 0) {
        err = "cue sheet has no FILE/TRACK entry";
        return false;
    }
    return true;
}

}  // namespace

std::unique_ptr<DiscImage> DiscImage::open(const std::string& path, std::string& err) {
    fs::path p(path);
    fs::path data_path = p;
    uint32_t sector_size = 0;
    std::string ext = lower(p.extension().string());
    if (ext == ".cue") {
        if (!parse_cue(p, data_path, sector_size, err)) return nullptr;
    }
    std::error_code ec;
    auto size = fs::file_size(data_path, ec);
    if (ec) {
        err = "cannot open " + data_path.string();
        return nullptr;
    }
    auto disc = std::unique_ptr<DiscImage>(new DiscImage());
    disc->file_.open(data_path, std::ios::binary);
    if (!disc->file_) {
        err = "cannot open " + data_path.string();
        return nullptr;
    }
    if (sector_size == 0) {
        uint8_t head[12] = {};
        disc->file_.read(reinterpret_cast<char*>(head), 12);
        disc->file_.clear();
        bool sync = std::memcmp(head, kSync, 12) == 0;
        if (ext != ".iso" && size % 2352 == 0 && sync) sector_size = 2352;
        else if (size % 2048 == 0) sector_size = 2048;
        else {
            err = data_path.string() + " is neither 2352- nor 2048-byte sectors";
            return nullptr;
        }
    }
    disc->sector_size_ = sector_size;
    disc->sector_count_ = static_cast<uint32_t>(size / sector_size);
    return disc;
}

bool DiscImage::read_raw(uint32_t lba, uint8_t out[2352]) {
    if (!raw() || lba >= sector_count_) return false;
    file_.seekg(static_cast<std::streamoff>(lba) * 2352);
    file_.read(reinterpret_cast<char*>(out), 2352);
    return static_cast<bool>(file_);
}

bool DiscImage::read_sector(uint32_t lba, uint8_t out[2048], bool* form2) {
    if (form2) *form2 = false;
    if (lba >= sector_count_) return false;
    if (!raw()) {
        file_.seekg(static_cast<std::streamoff>(lba) * 2048);
        file_.read(reinterpret_cast<char*>(out), 2048);
        return static_cast<bool>(file_);
    }
    uint8_t buf[2352];
    if (!read_raw(lba, buf)) return false;
    size_t offset = 16;  // Mode 1
    if (buf[15] == 2) {
        offset = 24;     // Mode 2: 8-byte subheader before the data
        if (form2) *form2 = (buf[18] & 0x20) != 0;
    }
    std::memcpy(out, buf + offset, 2048);
    return true;
}

namespace {

bool walk_dir(DiscImage& disc, uint32_t lba, uint32_t size, const std::string& prefix,
              std::vector<DiscFile>& out, std::set<uint32_t>& visited, std::string& err) {
    if (!visited.insert(lba).second) return true;  // already walked (loop guard)
    uint32_t sectors = (size + 2047) / 2048;
    for (uint32_t s = 0; s < sectors; ++s) {
        uint8_t sec[2048];
        if (!disc.read_sector(lba + s, sec)) {
            err = "cannot read directory sector " + std::to_string(lba + s);
            return false;
        }
        size_t pos = 0;
        while (pos < 2048) {
            uint8_t len = sec[pos];
            if (len == 0) break;  // rest of this sector is padding
            if (len < 34 || pos + len > 2048) {
                err = "corrupt directory record at sector " + std::to_string(lba + s);
                return false;
            }
            const uint8_t* r = sec + pos;
            uint32_t extent = le32(r + 2);
            uint32_t data_len = le32(r + 10);
            bool is_dir = (r[25] & 2) != 0;
            uint8_t name_len = r[32];
            std::string name(reinterpret_cast<const char*>(r + 33), name_len);
            pos += len;
            if (name_len == 1 && (name[0] == '\0' || name[0] == '\1')) continue;
            if (auto semi = name.find(';'); semi != std::string::npos) name.resize(semi);
            if (!name.empty() && name.back() == '.') name.pop_back();
            std::string path = prefix.empty() ? name : prefix + "/" + name;
            if (is_dir) {
                if (!walk_dir(disc, extent, data_len, path, out, visited, err)) return false;
            } else {
                out.push_back({path, extent, data_len});
            }
        }
    }
    return true;
}

}  // namespace

bool list_files(DiscImage& disc, std::vector<DiscFile>& out, std::string& err) {
    uint8_t pvd[2048];
    if (!disc.read_sector(16, pvd) || pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) {
        err = "no ISO 9660 volume descriptor found (is this a data disc?)";
        return false;
    }
    std::set<uint32_t> visited;
    return walk_dir(disc, le32(pvd + 156 + 2), le32(pvd + 156 + 10), "", out, visited, err);
}

std::string boot_exe_from_system_cnf(const std::string& text) {
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        std::string t = trim(line);
        std::string up = t;
        for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (up.rfind("BOOT", 0) != 0) continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string v = trim(t.substr(eq + 1));
        if (auto colon = v.find(':'); colon != std::string::npos) v = v.substr(colon + 1);
        if (auto semi = v.find(';'); semi != std::string::npos) v.resize(semi);
        std::replace(v.begin(), v.end(), '\\', '/');
        while (!v.empty() && v.front() == '/') v.erase(v.begin());
        return trim(v);
    }
    return "";
}

int extract_disc(const std::string& image_path, const std::string& out_dir) {
    std::string err;
    auto disc = DiscImage::open(image_path, err);
    std::vector<DiscFile> files;
    if (!disc || !list_files(*disc, files, err)) {
        std::fprintf(stderr, "extract: %s\n", err.c_str());
        return 1;
    }
    fs::path out(out_dir);
    std::string boot;
    size_t raw_files = 0;
    for (auto& f : files) {
        fs::path dest = out / fs::path(f.path);
        std::error_code ec;
        fs::create_directories(dest.parent_path(), ec);
        uint32_t sectors = (f.size + 2047) / 2048;
        // Form 2 sectors carry 2324 bytes, so such files are kept as raw sectors.
        bool any_form2 = false;
        std::vector<uint8_t> data;
        data.reserve(static_cast<size_t>(sectors) * 2048);
        for (uint32_t s = 0; s < sectors; ++s) {
            uint8_t sec[2048];
            bool form2 = false;
            if (!disc->read_sector(f.lba + s, sec, &form2)) {
                std::fprintf(stderr, "extract: cannot read %s (sector %u)\n", f.path.c_str(), f.lba + s);
                return 1;
            }
            any_form2 |= form2;
            data.insert(data.end(), sec, sec + 2048);
        }
        if (any_form2) {
            data.clear();
            for (uint32_t s = 0; s < sectors; ++s) {
                uint8_t raw[2352];
                disc->read_raw(f.lba + s, raw);
                data.insert(data.end(), raw, raw + 2352);
            }
            ++raw_files;
            std::printf("  %s: streamed (Mode 2 Form 2) file, written as raw 2352-byte sectors\n",
                        f.path.c_str());
        } else {
            data.resize(f.size);
        }
        std::ofstream o(dest, std::ios::binary);
        o.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!o) {
            std::fprintf(stderr, "extract: cannot write %s\n", dest.string().c_str());
            return 1;
        }
        if (lower(f.path) == "system.cnf") boot = boot_exe_from_system_cnf(std::string(data.begin(), data.end()));
    }
    std::printf("Extracted %zu files to %s", files.size(), out_dir.c_str());
    if (raw_files) std::printf(" (%zu as raw sectors)", raw_files);
    std::printf("\n");
    if (!boot.empty()) std::printf("Boot executable: %s\n", boot.c_str());
    return 0;
}
