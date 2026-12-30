// Reading PlayStation disc images (BIN/CUE, raw BIN, ISO) and extracting files.
#pragma once
#include <cstdint>
#include <array>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct DiscTrack {
    int number = 0;
    bool audio = false;
    uint32_t start = 0;  // LBA of INDEX 01 (00:02:00 on the disc is LBA 0)
    uint32_t gap = 0;    // LBA where the track's gap (INDEX 00 or PREGAP) begins; start if none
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
    // Puts a file's contents over sectors from lba on, which may lie past the
    // end of the disc: whole raw sectors, or data stored as Mode 2 Form 1.
    bool overlay_file(const std::string& path, uint32_t lba, uint32_t count, bool raw);
    void patch_sector(uint32_t lba, const uint8_t raw[2352]);
    // Files replace_files() gave a new place or size.
    struct Moved {
        uint32_t old_lba, old_size, lba, size;
    };
    std::vector<Moved> moved;
    uint32_t used = 0;  // sectors taken past the end of the disc
    // The disc's own length; overlays past its end don't count.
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
    struct Overlay {
        std::unique_ptr<std::ifstream> file;
        uint32_t lba, count;
        bool raw;
    };
    bool read_overlay(Overlay& o, uint32_t lba, uint8_t out[2352]);
    std::vector<Overlay> overlays_;
    std::map<uint32_t, std::array<uint8_t, 2352>> patches_;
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
    uint32_t record_lba = 0;     // where its directory record is
    uint32_t record_offset = 0;  // in that sector's 2048 bytes
};

bool list_files(DiscImage& disc, std::vector<DiscFile>& out, std::string& err);

// Returns the boot executable named by a SYSTEM.CNF ("BOOT = cdrom:\X;1"),
// as a '/'-separated path, or "" if there is no BOOT line.
std::string boot_exe_from_system_cnf(const std::string& text);

// Replaces files on the disc with those in dir, which mirrors the disc's
// folders. Says what it did, or why it skipped a file, through log. Returns
// how many files were replaced.
int replace_files(DiscImage& disc, const std::string& dir, const std::function<void(const std::string&)>& log);

// Puts a file on the disc past its end, without a directory entry. Returns
// false if it can't be read or there is no room left.
bool add_file(DiscImage& disc, const std::string& path, uint32_t& lba, uint32_t& size);

// Updates position-and-size entries of replaced files in a program image.
int fix_file_table(const DiscImage& disc, uint8_t* program, size_t size);

// Extracts every file on the disc into out_dir. Returns a process exit code.
int extract_disc(const std::string& image_path, const std::string& out_dir);
