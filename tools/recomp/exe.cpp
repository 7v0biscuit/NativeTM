#include "exe.h"

#include <cstdio>
#include <cstring>
#include <fstream>

namespace {
uint32_t read32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
constexpr size_t kHeaderSize = 0x800;
}  // namespace

uint32_t PsxExe::word_at(uint32_t addr) const {
    return read32(text.data() + (addr - t_addr));
}

bool parse_psx_exe(const std::vector<uint8_t>& file, PsxExe& out, std::string& err) {
    if (file.size() < kHeaderSize) {
        err = "file is smaller than a PS-X EXE header";
        return false;
    }
    if (std::memcmp(file.data(), "PS-X EXE", 8) != 0) {
        err = "missing \"PS-X EXE\" signature";
        return false;
    }
    const uint8_t* h = file.data();
    out.pc0 = read32(h + 0x10);
    out.gp0 = read32(h + 0x14);
    out.t_addr = read32(h + 0x18);
    out.t_size = read32(h + 0x1C);
    out.b_addr = read32(h + 0x28);
    out.b_size = read32(h + 0x2C);
    out.s_addr = read32(h + 0x30);
    if (out.t_size % 4 != 0 || out.t_addr % 4 != 0) {
        err = "text segment is not word aligned";
        return false;
    }
    if (file.size() - kHeaderSize < out.t_size) {
        err = "file is shorter than the text size in its header";
        return false;
    }
    out.text.assign(file.begin() + kHeaderSize, file.begin() + kHeaderSize + out.t_size);
    return true;
}

bool load_file(const std::string& path, std::vector<uint8_t>& out, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        err = "cannot open " + path;
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool apply_code_patches(PsxExe& exe, const std::vector<uint32_t>& pairs, std::string& err) {
    if (pairs.size() % 2) {
        err = "code patches must be pairs of address and word";
        return false;
    }
    char buf[96];
    for (size_t i = 0; i < pairs.size(); i += 2) {
        uint32_t addr = pairs[i];
        if ((addr & 3) || !exe.contains(addr)) {
            std::snprintf(buf, sizeof buf, "code patch address %08X is %s", addr,
                          (addr & 3) ? "not word-aligned" : "outside the executable");
            err = buf;
            return false;
        }
    }
    for (size_t i = 0; i < pairs.size(); i += 2) {
        uint32_t off = pairs[i] - exe.t_addr, w = pairs[i + 1];
        for (int b = 0; b < 4; ++b) exe.text[off + b] = static_cast<uint8_t>(w >> (8 * b));
    }
    return true;
}
