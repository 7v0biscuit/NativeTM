// Builds PS-X EXE files in memory for tests.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

inline void put32(std::vector<uint8_t>& v, size_t off, uint32_t x) {
    v[off] = x & 0xFF;
    v[off + 1] = (x >> 8) & 0xFF;
    v[off + 2] = (x >> 16) & 0xFF;
    v[off + 3] = (x >> 24) & 0xFF;
}

struct ExeSpec {
    uint32_t pc0 = 0x80010000;
    uint32_t gp0 = 0;
    uint32_t t_addr = 0x80010000;
    uint32_t b_addr = 0;
    uint32_t b_size = 0;
    uint32_t s_addr = 0x801FFF00;
    std::vector<uint32_t> words;
};

inline std::vector<uint8_t> build_exe(const ExeSpec& s) {
    size_t text_size = s.words.size() * 4;
    size_t padded = (text_size + 0x7FF) & ~size_t(0x7FF);
    std::vector<uint8_t> f(0x800 + padded, 0);
    std::memcpy(f.data(), "PS-X EXE", 8);
    put32(f, 0x10, s.pc0);
    put32(f, 0x14, s.gp0);
    put32(f, 0x18, s.t_addr);
    put32(f, 0x1C, static_cast<uint32_t>(padded));
    put32(f, 0x28, s.b_addr);
    put32(f, 0x2C, s.b_size);
    put32(f, 0x30, s.s_addr);
    for (size_t i = 0; i < s.words.size(); ++i) put32(f, 0x800 + i * 4, s.words[i]);
    return f;
}
