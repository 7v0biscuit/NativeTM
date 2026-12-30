#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include "disc.h"
#include "disc_c.h"

struct PsxDisc {
    std::unique_ptr<DiscImage> image;
    std::vector<DiscFile> files;
    bool listed = false;
};

static std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

PsxDisc* psx_disc_open(const char* path, char* err, size_t err_cap) {
    std::string e;
    auto image = DiscImage::open(path, e);
    if (!image) {
        if (err && err_cap) std::snprintf(err, err_cap, "%s", e.c_str());
        return nullptr;
    }
    PsxDisc* d = new PsxDisc();
    d->image = std::move(image);
    return d;
}

void psx_disc_close(PsxDisc* disc) { delete disc; }

int psx_disc_read_raw(PsxDisc* disc, uint32_t lba, uint8_t out[2352]) {
    return disc->image->read_raw(lba, out) ? 1 : 0;
}

uint32_t psx_disc_sector_count(const PsxDisc* disc) { return disc->image->sector_count(); }
int psx_disc_track_count(const PsxDisc* disc) { return disc->image->track_count(); }

uint32_t psx_disc_track_start(const PsxDisc* disc, int track) {
    if (track < 1 || track > disc->image->track_count()) return 0;
    return disc->image->track(track).start;
}

uint32_t psx_disc_track_gap(const PsxDisc* disc, int track) {
    if (track < 1 || track > disc->image->track_count()) return 0;
    return disc->image->track(track).gap;
}

int psx_disc_track_audio(const PsxDisc* disc, int track) {
    if (track < 1 || track > disc->image->track_count()) return 0;
    return disc->image->track(track).audio ? 1 : 0;
}

int psx_disc_replace_files(PsxDisc* disc, const char* dir, void (*log)(const char* line)) {
    disc->listed = false;  // places and sizes change
    disc->files.clear();
    return replace_files(*disc->image, dir, [&](const std::string& s) {
        if (log) log(s.c_str());
    });
}

int psx_disc_add_file(PsxDisc* disc, const char* path, uint32_t* lba, uint32_t* size) {
    return add_file(*disc->image, path, *lba, *size) ? 1 : 0;
}

int psx_disc_fix_file_table(PsxDisc* disc, uint8_t* program, size_t size) {
    return fix_file_table(*disc->image, program, size);
}

int psx_disc_find_file(PsxDisc* disc, const char* path, uint32_t* lba, uint32_t* size) {
    if (!disc->listed) {
        std::string e;
        disc->listed = true;
        if (!list_files(*disc->image, disc->files, e)) disc->files.clear();
    }
    std::string want = upper(path);
    while (!want.empty() && (want.front() == '/' || want.front() == '\\')) want.erase(want.begin());
    std::replace(want.begin(), want.end(), '\\', '/');
    for (const auto& f : disc->files) {
        if (upper(f.path) != want) continue;
        *lba = f.lba;
        *size = f.size;
        return 1;
    }
    return 0;
}

int psx_disc_file_bytes(PsxDisc* disc, const char* path, uint32_t offset, uint8_t* bytes, uint32_t n, int write) {
    uint32_t lba = 0, size = 0;
    if (!psx_disc_find_file(disc, path, &lba, &size) || offset > size || n > size - offset) return 0;
    uint8_t raw[2352];
    for (uint32_t i = 0; i < n;) {
        const uint32_t sector = lba + (offset + i) / 2048, at = (offset + i) % 2048;
        const uint32_t part = std::min(n - i, 2048 - at);
        if (!disc->image->read_raw(sector, raw)) return 0;
        if (write) {
            std::copy(bytes + i, bytes + i + part, raw + 24 + at);
            disc->image->patch_sector(sector, raw);
        } else {
            std::copy(raw + 24 + at, raw + 24 + at + part, bytes + i);
        }
        i += part;
    }
    return 1;
}
