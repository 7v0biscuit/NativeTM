// Multi-track cue sheets, raw-sector access and the C interface of the disc
// reader shared by the recompiler and the runtime.
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../recomp/iso_builder.h"
#include "../testing.h"
#include "disc.h"
#include "disc_c.h"

namespace fs = std::filesystem;

namespace {
fs::path fresh_dir(const std::string& name) {
    fs::path p = fs::temp_directory_path() / ("nativetm_tracks_" + name);
    fs::remove_all(p);
    fs::create_directories(p);
    return p;
}
void write_file(const fs::path& p, const std::vector<uint8_t>& d) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
}
void write_text(const fs::path& p, const std::string& s) { std::ofstream(p) << s; }
// Audio sectors whose every byte is (sector index in its file + 1).
std::vector<uint8_t> audio(int sectors) {
    std::vector<uint8_t> v(size_t(sectors) * 2352);
    for (int s = 0; s < sectors; ++s) std::memset(v.data() + size_t(s) * 2352, s + 1, 2352);
    return v;
}
std::vector<uint8_t> data_track(int* sectors) {
    IsoBuilder b;
    b.add("SYSTEM.CNF", std::vector<uint8_t>{'B', 'O', 'O', 'T'});
    auto raw = b.build_raw_mode2();
    *sectors = int(raw.size() / 2352);
    return raw;
}
}  // namespace

TEST(multi_file_cue_places_tracks_after_each_other) {
    fs::path d = fresh_dir("multi");
    int n = 0;
    write_file(d / "game (Track 1).bin", data_track(&n));
    write_file(d / "game (Track 2).bin", audio(200));
    write_text(d / "game.cue",
               "FILE \"game (Track 1).bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
               "FILE \"game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n"
               "    INDEX 01 00:02:00\n");
    std::string err;
    auto disc = DiscImage::open((d / "game.cue").string(), err);
    CHECK(disc != nullptr);
    if (!disc) return;
    CHECK_EQ(disc->track_count(), 2);
    CHECK_EQ(disc->track(1).start, 0u);
    CHECK(!disc->track(1).audio);
    CHECK_EQ(disc->track(2).start, uint32_t(n + 150));
    CHECK_EQ(disc->track(2).gap, uint32_t(n));  // INDEX 00: the gap before the music
    CHECK_EQ(disc->track(1).gap, 0u);
    CHECK(disc->track(2).audio);
    CHECK_EQ(disc->sector_count(), uint32_t(n + 200));
    uint8_t raw[2352];
    CHECK(disc->read_raw(uint32_t(n + 150), raw));
    CHECK_EQ(int(raw[0]), 151);
    CHECK(disc->read_raw(uint32_t(n), raw));
    CHECK_EQ(int(raw[100]), 1);
    // Files still list from the data track.
    std::vector<DiscFile> files;
    CHECK(list_files(*disc, files, err));
    CHECK_EQ(files.size(), size_t(1));
}

TEST(pregap_command_adds_silence_not_in_file) {
    fs::path d = fresh_dir("pregap");
    int n = 0;
    auto bin = data_track(&n);
    auto a = audio(10);
    bin.insert(bin.end(), a.begin(), a.end());
    write_file(d / "one.bin", bin);
    write_text(d / "one.cue",
               "FILE \"one.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
               "  TRACK 02 AUDIO\n    PREGAP 00:02:00\n    INDEX 01 " +
                   std::string(n / 75 / 60 < 10 ? "0" : "") + std::to_string(n / 75 / 60) + ":" +
                   (n / 75 % 60 < 10 ? "0" : "") + std::to_string(n / 75 % 60) + ":" + (n % 75 < 10 ? "0" : "") +
                   std::to_string(n % 75) + "\n");
    std::string err;
    auto disc = DiscImage::open((d / "one.cue").string(), err);
    CHECK(disc != nullptr);
    if (!disc) return;
    CHECK_EQ(disc->track(2).start, uint32_t(n + 150));
    CHECK_EQ(disc->track(2).gap, uint32_t(n));  // a PREGAP no file stores
    CHECK_EQ(disc->sector_count(), uint32_t(n + 150 + 10));
    uint8_t raw[2352];
    CHECK(disc->read_raw(uint32_t(n + 10), raw));  // in the gap: silence
    CHECK_EQ(int(raw[0]) + int(raw[2351]), 0);
    CHECK(disc->read_raw(uint32_t(n + 150), raw));
    CHECK_EQ(int(raw[7]), 1);
}

TEST(iso_sectors_read_as_mode2_form1) {
    fs::path d = fresh_dir("iso");
    IsoBuilder b;
    b.add("SYSTEM.CNF", std::vector<uint8_t>{'B', 'O', 'O', 'T'});
    auto cooked = b.build_cooked();
    write_file(d / "g.iso", cooked);
    std::string err;
    auto disc = DiscImage::open((d / "g.iso").string(), err);
    CHECK(disc != nullptr);
    if (!disc) return;
    uint8_t raw[2352];
    CHECK(disc->read_raw(16, raw));
    CHECK_EQ(int(raw[0]), 0);
    CHECK_EQ(int(raw[1]), 0xFF);
    CHECK_EQ(int(raw[12]), 0x00);  // 00:02:16 in BCD
    CHECK_EQ(int(raw[13]), 0x02);
    CHECK_EQ(int(raw[14]), 0x16);
    CHECK_EQ(int(raw[15]), 2);
    CHECK_EQ(int(raw[18]), 0x08);  // data submode
    CHECK(std::memcmp(raw + 24, cooked.data() + 16 * 2048, 2048) == 0);
    CHECK_EQ(disc->track_count(), 1);
}

TEST(c_interface_reads_tracks_and_sectors) {
    fs::path d = fresh_dir("capi");
    int n = 0;
    write_file(d / "t1.bin", data_track(&n));
    write_file(d / "t2.bin", audio(5));
    write_text(d / "c.cue",
               "FILE \"t1.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
               "FILE \"t2.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n");
    char err[256] = {};
    PsxDisc* disc = psx_disc_open((d / "c.cue").string().c_str(), err, sizeof(err));
    CHECK(disc != nullptr);
    if (!disc) return;
    CHECK_EQ(psx_disc_track_count(disc), 2);
    CHECK_EQ(psx_disc_track_start(disc, 2), uint32_t(n));
    CHECK_EQ(psx_disc_track_gap(disc, 2), uint32_t(n));  // no gap: where the music starts
    CHECK_EQ(psx_disc_track_gap(disc, 9), 0u);
    CHECK_EQ(psx_disc_track_audio(disc, 2), 1);
    CHECK_EQ(psx_disc_sector_count(disc), uint32_t(n + 5));
    uint8_t raw[2352];
    CHECK_EQ(psx_disc_read_raw(disc, uint32_t(n + 4), raw), 1);
    CHECK_EQ(int(raw[0]), 5);
    CHECK_EQ(psx_disc_read_raw(disc, uint32_t(n + 5), raw), 0);
    uint32_t lba = 0, size = 0;
    CHECK_EQ(psx_disc_find_file(disc, "SYSTEM.CNF", &lba, &size), 1);
    CHECK_EQ(size, 4u);
    CHECK_EQ(psx_disc_find_file(disc, "NOPE.BIN", &lba, &size), 0);
    psx_disc_close(disc);
    CHECK(psx_disc_open((d / "missing.cue").string().c_str(), err, sizeof(err)) == nullptr);
    CHECK(std::strlen(err) > 0);
}

int main() { return run_all_tests(); }
