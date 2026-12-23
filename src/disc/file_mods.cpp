// File mods: files from a folder replace the disc's files of the same path.
//
// A file that fits in the original's sectors takes its place. A bigger one is
// put after the end of the disc. Either way the disc's directory gets the new
// place and size, so a game that looks files up by name finds them.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "disc.h"

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kMaxSector = 99u * 60 * 75 + 59 * 75 + 74 - 150;  // 99:59:74

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// Whether the file is whole 2352-byte sectors, as `extract` writes streams.
bool is_raw_sectors(const fs::path& p, uint64_t size) {
    static const uint8_t sync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    uint8_t head[12] = {};
    if (size == 0 || size % 2352 != 0) return false;
    std::ifstream f(p, std::ios::binary);
    f.read(reinterpret_cast<char*>(head), 12);
    return f && std::memcmp(head, sync, 12) == 0;
}

// Whether the disc's file is streamed (Form 2). Streams start within a few
// sectors, so the first ones tell.
bool is_streamed(DiscImage& disc, const DiscFile& f) {
    const uint32_t n = std::min<uint32_t>((f.size + 2047) / 2048, 64);
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t data[2048];
        bool form2 = false;
        if (disc.read_sector(f.lba + i, data, &form2) && form2) return true;
    }
    return false;
}

void put_both(uint8_t* p, uint32_t v) {  // ISO 9660 stores numbers both ways round
    for (int i = 0; i < 4; ++i) {
        p[i] = static_cast<uint8_t>(v >> (8 * i));
        p[7 - i] = static_cast<uint8_t>(v >> (8 * i));
    }
}

void table_entry(uint32_t lba, uint32_t size, uint8_t out[8]) {
    const uint32_t a = lba + 150, v[3] = {a / 75 / 60, a / 75 % 60, a % 75};
    for (int i = 0; i < 3; ++i) out[i] = static_cast<uint8_t>((v[i] / 10) << 4 | v[i] % 10);
    out[3] = 0;
    for (int i = 0; i < 4; ++i) out[4 + i] = static_cast<uint8_t>(size >> (8 * i));
}

}  // namespace

int fix_file_table(const DiscImage& disc, uint8_t* program, size_t size) {
    int count = 0;
    for (const DiscImage::Moved& m : disc.moved) {
        uint8_t from[8], to[8];
        table_entry(m.old_lba, m.old_size, from);
        table_entry(m.lba, m.size, to);
        for (size_t i = 0; i + 8 <= size; i += 4) {
            if (std::memcmp(program + i, from, 8) != 0) continue;
            std::memcpy(program + i, to, 8);
            ++count;
        }
    }
    return count;
}

int replace_files(DiscImage& disc, const std::string& dir, const std::function<void(const std::string&)>& log) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return 0;
    std::vector<fs::path> found;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file() && it->path().filename().string().rfind('.', 0) != 0) found.push_back(it->path());
    if (found.empty()) return 0;
    std::sort(found.begin(), found.end());

    std::vector<DiscFile> files;
    std::string err;
    if (!list_files(disc, files, err)) {
        log("file mods: " + err);
        return 0;
    }
    uint32_t next = disc.sector_count() + 150 + disc.used;  // free sectors after the disc
    int count = 0;
    for (const fs::path& p : found) {
        const std::string name = p.lexically_relative(dir).generic_string();
        const std::string want = upper(name);
        auto f = std::find_if(files.begin(), files.end(), [&](const DiscFile& d) { return upper(d.path) == want; });
        if (f == files.end()) {
            log("file mods: the disc has no " + name + ", so it was skipped");
            continue;
        }
        const uint64_t size = fs::file_size(p, ec);
        if (ec) {
            log("file mods: cannot read " + name);
            continue;
        }
        const bool raw = is_raw_sectors(p, size);
        if (!raw && is_streamed(disc, *f)) {
            log("file mods: " + name + " is streamed from the disc, so its replacement must be raw 2352-byte sectors, "
                "like the extracted file");
            continue;
        }
        const uint64_t sectors = raw ? size / 2352 : (size + 2047) / 2048;
        const bool fits = sectors <= (uint64_t(f->size) + 2047) / 2048;
        if (!fits && next + sectors > kMaxSector) {
            log("file mods: " + name + " is too big for the space left on a disc");
            continue;
        }
        const uint32_t lba = fits ? f->lba : next;
        const uint32_t new_size = static_cast<uint32_t>(raw ? sectors * 2048 : size);
        if (!disc.overlay_file(p.string(), lba, static_cast<uint32_t>(sectors), raw)) {
            log("file mods: cannot read " + name);
            continue;
        }
        uint8_t rec[2352];
        if (!disc.read_raw(f->record_lba, rec)) continue;
        uint8_t* r = rec + (rec[15] == 2 ? 24 : 16) + f->record_offset;
        put_both(r + 2, lba);
        put_both(r + 10, new_size);
        disc.patch_sector(f->record_lba, rec);
        disc.moved.push_back({f->lba, f->size, lba, new_size});
        if (!fits) next += static_cast<uint32_t>(sectors) + 2, disc.used += static_cast<uint32_t>(sectors) + 2;
        log("file mods: replaced " + name + (fits ? "" : " (bigger than the original, so it moved to the disc's end)"));
        ++count;
    }
    return count;
}

bool add_file(DiscImage& disc, const std::string& path, uint32_t& lba, uint32_t& size) {
    std::error_code ec;
    const uint64_t bytes = fs::file_size(path, ec);
    const uint64_t sectors = (bytes + 2047) / 2048;
    const uint32_t next = disc.sector_count() + 150 + disc.used;
    if (ec || bytes == 0 || next + sectors > kMaxSector || !disc.overlay_file(path, next, static_cast<uint32_t>(sectors), false)) return false;
    lba = next, size = static_cast<uint32_t>(bytes);
    disc.used += static_cast<uint32_t>(sectors) + 2;
    return true;
}
