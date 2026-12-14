#include <filesystem>
#include <fstream>

#include "../testing.h"
#include "disc.h"
#include "iso_builder.h"

namespace fs = std::filesystem;

namespace {

fs::path fresh_dir(const std::string& name) {
    fs::path p = fs::temp_directory_path() / ("nativetm_test_" + name);
    fs::remove_all(p);
    fs::create_directories(p);
    return p;
}

void write_file(const fs::path& p, const std::vector<uint8_t>& data) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::vector<uint8_t> pattern(size_t n, uint8_t seed) {
    std::vector<uint8_t> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = static_cast<uint8_t>(seed + i * 7);
    return v;
}

std::vector<uint8_t> text(const std::string& s) { return {s.begin(), s.end()}; }

IsoBuilder sample_disc() {
    IsoBuilder b;
    b.add("SYSTEM.CNF", text("BOOT = cdrom:\\ABC_123.45;1\r\nTCB = 4\r\n"));
    b.add("ABC_123.45", pattern(5000, 1));
    b.add("DATA/LEVEL.DAT", pattern(4096 + 300, 9));
    // Enough files that the root directory spans more than one sector.
    for (int i = 0; i < 60; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "FILE%02d.DAT", i);
        b.add(name, pattern(10 + i, static_cast<uint8_t>(i)));
    }
    return b;
}

void check_extracted(const fs::path& out) {
    CHECK(read_file(out / "SYSTEM.CNF") == text("BOOT = cdrom:\\ABC_123.45;1\r\nTCB = 4\r\n"));
    CHECK(read_file(out / "ABC_123.45") == pattern(5000, 1));
    CHECK(read_file(out / "DATA" / "LEVEL.DAT") == pattern(4096 + 300, 9));
    CHECK(read_file(out / "FILE00.DAT") == pattern(10, 0));
    CHECK(read_file(out / "FILE59.DAT") == pattern(69, 59));
}

}  // namespace

TEST(parses_boot_line_from_system_cnf) {
    CHECK_EQ(boot_exe_from_system_cnf("BOOT = cdrom:\\ABC_123.45;1\r\nTCB = 4\r\n"), std::string("ABC_123.45"));
    CHECK_EQ(boot_exe_from_system_cnf("BOOT=cdrom:\\DIR\\MAIN.EXE;1"), std::string("DIR/MAIN.EXE"));
    CHECK_EQ(boot_exe_from_system_cnf("BOOT = cdrom:GAME.EXE"), std::string("GAME.EXE"));
    CHECK_EQ(boot_exe_from_system_cnf("TCB = 4\n"), std::string(""));
}

TEST(lists_all_files_in_multi_sector_root_directory) {
    fs::path dir = fresh_dir("list");
    write_file(dir / "disc.iso", sample_disc().build_cooked());
    std::string err;
    auto disc = DiscImage::open((dir / "disc.iso").string(), err);
    CHECK(disc != nullptr);
    if (!disc) return;
    std::vector<DiscFile> files;
    CHECK(list_files(*disc, files, err));
    CHECK_EQ(files.size(), size_t(63));
    bool found_nested = false;
    for (auto& f : files) found_nested |= f.path == "DATA/LEVEL.DAT" && f.size == 4396;
    CHECK(found_nested);
}

TEST(extracts_cooked_iso) {
    fs::path dir = fresh_dir("cooked");
    write_file(dir / "disc.iso", sample_disc().build_cooked());
    CHECK_EQ(extract_disc((dir / "disc.iso").string(), (dir / "out").string()), 0);
    check_extracted(dir / "out");
}

TEST(extracts_raw_mode2_bin_through_cue) {
    fs::path dir = fresh_dir("raw");
    write_file(dir / "My Disc.bin", sample_disc().build_raw_mode2());
    write_file(dir / "My Disc.cue", text("FILE \"My Disc.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"));
    CHECK_EQ(extract_disc((dir / "My Disc.cue").string(), (dir / "out").string()), 0);
    check_extracted(dir / "out");
}

TEST(extracts_raw_bin_without_cue) {
    fs::path dir = fresh_dir("rawbin");
    write_file(dir / "disc.bin", sample_disc().build_raw_mode2());
    CHECK_EQ(extract_disc((dir / "disc.bin").string(), (dir / "out").string()), 0);
    check_extracted(dir / "out");
}

TEST(extracts_raw_mode1_bin_through_cue) {
    fs::path dir = fresh_dir("mode1");
    write_file(dir / "disc.bin", sample_disc().build_raw_mode1());
    write_file(dir / "disc.cue", text("FILE \"disc.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"));
    CHECK_EQ(extract_disc((dir / "disc.cue").string(), (dir / "out").string()), 0);
    check_extracted(dir / "out");
}

TEST(writes_form2_files_as_raw_sectors) {
    IsoBuilder b = sample_disc();
    b.add("MOVIE.STR", pattern(2048 * 3, 4), true);
    fs::path dir = fresh_dir("form2");
    write_file(dir / "disc.bin", b.build_raw_mode2());
    CHECK_EQ(extract_disc((dir / "disc.bin").string(), (dir / "out").string()), 0);
    auto movie = read_file(dir / "out" / "MOVIE.STR");
    CHECK_EQ(movie.size(), size_t(3 * 2352));
    if (movie.size() == 3 * 2352) {
        CHECK_EQ(int(movie[18]), 0x20);          // submode kept
        CHECK_EQ(int(movie[24 + 2048]), 0xF2);   // bytes past 2048 kept
    }
}

TEST(rejects_missing_and_non_iso_images) {
    fs::path dir = fresh_dir("bad");
    std::string err;
    CHECK(DiscImage::open((dir / "nope.iso").string(), err) == nullptr);
    write_file(dir / "junk.iso", std::vector<uint8_t>(2048 * 20, 0));
    auto disc = DiscImage::open((dir / "junk.iso").string(), err);
    std::vector<DiscFile> files;
    CHECK(disc == nullptr || !list_files(*disc, files, err));
    CHECK(extract_disc((dir / "junk.iso").string(), (dir / "out").string()) != 0);
}

int main() { return run_all_tests(); }
