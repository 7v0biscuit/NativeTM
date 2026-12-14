// Reading PlayStation disc images (BIN/CUE, raw BIN, ISO) and extracting files.
#pragma once
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

class DiscImage {
public:
    // Opens a .cue, a raw .bin (2352-byte sectors) or a .iso (2048-byte sectors).
    static std::unique_ptr<DiscImage> open(const std::string& path, std::string& err);

    // Reads the 2048 user-data bytes of a sector. form2 (optional) is set when
    // the sector is Mode 2 Form 2 (streamed audio/video).
    bool read_sector(uint32_t lba, uint8_t out[2048], bool* form2 = nullptr);
    // Reads a whole 2352-byte raw sector. Only valid when raw() is true.
    bool read_raw(uint32_t lba, uint8_t out[2352]);
    bool raw() const { return sector_size_ == 2352; }
    uint32_t sector_count() const { return sector_count_; }

private:
    std::ifstream file_;
    uint32_t sector_size_ = 2048;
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
