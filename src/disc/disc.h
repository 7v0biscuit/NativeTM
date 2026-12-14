// Reading PlayStation disc images (BIN/CUE, raw BIN, ISO) and extracting files.
#pragma once
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

struct DiscTrack {
    int number = 0;
    bool audio = false;
    uint32_t start = 0;  // LBA of INDEX 01 (00:02:00 on the disc is LBA 0)
};

class DiscImage {
public:
    // Opens a .cue (one or several FILE entries, TRACK, INDEX 00/01, PREGAP),
    // a raw .bin (2352-byte sectors) or a .iso (2048-byte sectors).
    static std::unique_ptr<DiscImage> open(const std::string& path, std::string& err);

    // Reads the 2048 user-data bytes of a data sector. form2 (optional) is set
    // when the sector is Mode 2 Form 2 (streamed audio/video).
    bool read_sector(uint32_t lba, uint8_t out[2048], bool* form2 = nullptr);
    // Reads a whole 2352-byte sector. Sectors of a 2048-byte image come back
    // as Mode 2 Form 1 with a generated header; pregaps not stored in any file
    // read as silence.
    bool read_raw(uint32_t lba, uint8_t out[2352]);
    uint32_t sector_count() const { return sector_count_; }
    int track_count() const { return static_cast<int>(tracks_.size()); }
    // Tracks are numbered from 1.
    const DiscTrack& track(int number) const { return tracks_[static_cast<size_t>(number - 1)]; }

private:
    struct Span {           // a run of sectors stored in one file
        size_t file;
        uint32_t lba;       // first sector on the disc
        uint32_t count;
        uint64_t offset;    // byte offset of the first sector in the file
    };
    std::vector<std::unique_ptr<std::ifstream>> files_;
    std::vector<uint32_t> sector_sizes_;  // per file: 2352 or 2048
    std::vector<Span> spans_;
    std::vector<DiscTrack> tracks_;
    uint32_t sector_count_ = 0;
};

struct DiscFile {
    std::string path;  // '/'-separated, without the ";1" version suffix
    uint32_t lba = 0;
    uint32_t size = 0;
};

bool list_files(DiscImage& disc, std::vector<DiscFile>& out, std::string& err);

// Returns the boot executable named by a SYSTEM.CNF ("BOOT = cdrom:\X;1"),
// as a '/'-separated path, or "" if there is no BOOT line.
std::string boot_exe_from_system_cnf(const std::string& text);

// Extracts every file on the disc into out_dir. Returns a process exit code.
int extract_disc(const std::string& image_path, const std::string& out_dir);
