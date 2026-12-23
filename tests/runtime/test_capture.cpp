// Capturing game code the recompiler never saw (code unpacked into RAM).
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "../testing.h"
#include "psx_runtime.h"

namespace fs = std::filesystem;

// The runtime library needs these from the recompiled program; none here.
extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

static std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static uint32_t le32(const std::vector<uint8_t>& v, size_t at) {
    return v[at] | (v[at + 1] << 8) | (v[at + 2] << 16) | (uint32_t(v[at + 3]) << 24);
}

TEST(captures_the_filled_block_around_the_target) {
    mem_reset();
    // Code unpacked into two pages, with empty memory on both sides.
    for (uint32_t a = 0x80101000u; a < 0x80103000u; a += 4) mem_write32(a, a ^ 0x5A5A5A5Au);
    fs::path dir = fs::temp_directory_path() / "nativetm_capture_test";
    fs::remove_all(dir);
    CHECK(rt_capture_code(0x80102010u, dir.string().c_str()) == 0);
    std::vector<uint8_t> f = read_file(dir / "ovl_80102010.bin");
    CHECK_EQ(f.size(), 20u + 0x2000u);
    CHECK(std::memcmp(f.data(), "NTMOVL1", 8) == 0);
    CHECK_EQ(le32(f, 8), 0x80102010u);   // target
    CHECK_EQ(le32(f, 12), 0x80101000u);  // base
    CHECK_EQ(le32(f, 16), 0x2000u);      // size
    CHECK_EQ(le32(f, 20), 0x80101000u ^ 0x5A5A5A5Au);
    fs::remove_all(dir);
}

TEST(other_code_at_the_same_place_is_kept_too) {
    mem_reset();
    const fs::path dir = fs::temp_directory_path() / "nativetm_capture_test5";
    fs::remove_all(dir);
    // Two levels, each with code of its own there.
    for (uint32_t level = 1; level <= 2; ++level) {
        for (uint32_t a = 0x80101000u; a < 0x80102000u; a += 4) mem_write32(a, level);
        CHECK(rt_capture_code(0x80101010u, dir.string().c_str()) == 0);
    }
    const std::vector<uint8_t> one = read_file(dir / "ovl_80101010.bin"), two = read_file(dir / "ovl_80101010_2.bin");
    CHECK(one.size() > 24 && le32(one, 20) == 1u);
    CHECK(two.size() > 24 && le32(two, 20) == 2u);
    fs::remove_all(dir);
}

TEST(refuses_targets_outside_ram) {
    fs::path dir = fs::temp_directory_path() / "nativetm_capture_test2";
    CHECK(rt_capture_code(0x1F801000u, dir.string().c_str()) != 0);
    CHECK(rt_capture_code(0xBFC00000u, dir.string().c_str()) != 0);
}

TEST(refuses_an_empty_target) {
    mem_reset();
    fs::path dir = fs::temp_directory_path() / "nativetm_capture_test3";
    CHECK(rt_capture_code(0x80150000u, dir.string().c_str()) != 0);
}

TEST(keeps_code_on_both_sides_of_the_target_when_memory_is_full) {
    mem_reset();
    // Memory filled everywhere: the 1 MB block must reach past the target too,
    // where the rest of an unpacked overlay usually is.
    for (uint32_t a = 0x80000000u; a < 0x80200000u; a += 4) mem_write32(a, a | 1u);
    fs::path dir = fs::temp_directory_path() / "nativetm_capture_test4";
    fs::remove_all(dir);
    CHECK(rt_capture_code(0x80100010u, dir.string().c_str()) == 0);
    std::vector<uint8_t> f = read_file(dir / "ovl_80100010.bin");
    uint32_t base = le32(f, 12), size = le32(f, 16);
    CHECK_EQ(size, 0x100000u);
    CHECK(base <= 0x80100010u - 0x7F000u);
    CHECK(base + size >= 0x80100010u + 0x7F000u);
    fs::remove_all(dir);
}

int main() { return run_all_tests(); }
