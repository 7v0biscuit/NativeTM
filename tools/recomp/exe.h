// PS-X EXE: the PlayStation executable format.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct PsxExe {
    uint32_t pc0 = 0;     // entry point
    uint32_t gp0 = 0;     // initial $gp
    uint32_t t_addr = 0;  // load address of the text segment
    uint32_t t_size = 0;  // size of the text segment in bytes
    uint32_t b_addr = 0;  // BSS start (zeroed by the loader)
    uint32_t b_size = 0;
    uint32_t s_addr = 0;  // initial $sp, 0 means "use the default"
    std::vector<uint8_t> text;

    bool contains(uint32_t addr) const { return addr >= t_addr && addr - t_addr < text.size(); }
    // Little-endian word at a guest address inside the text segment.
    uint32_t word_at(uint32_t addr) const;
    uint32_t end() const { return t_addr + static_cast<uint32_t>(text.size()); }
};

bool parse_psx_exe(const std::vector<uint8_t>& file, PsxExe& out, std::string& err);
// Replaces instruction words before analysis. `pairs` is a flat list of
// (address, word); each address must be word-aligned and inside the text.
bool apply_code_patches(PsxExe& exe, const std::vector<uint32_t>& pairs, std::string& err);
bool load_file(const std::string& path, std::vector<uint8_t>& out, std::string& err);
