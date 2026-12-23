// Replacing files on the disc with files from a mod folder.
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../recomp/iso_builder.h"
#include "../testing.h"
#include "disc_c.h"

namespace fs = std::filesystem;

namespace {
using Bytes = std::vector<uint8_t>;

void write_file(const fs::path& p, const Bytes& d) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
}
Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

std::vector<std::string> g_log;
void log_line(const char* s) { g_log.push_back(s); }
bool logged(const std::string& part) {
    for (const auto& l : g_log)
        if (l.find(part) != std::string::npos) return true;
    return false;
}

// A disc with a boot program, a level file and a neighbour; mods beside it.
struct Fixture {
    fs::path dir;
    PsxDisc* disc = nullptr;
    explicit Fixture(const std::string& name) {
        g_log.clear();
        dir = fs::temp_directory_path() / ("nativetm_filemods_" + name);
        fs::remove_all(dir);
        IsoBuilder b;
        b.add("SYSTEM.CNF", text("BOOT = cdrom:\\GAME.EXE;1\r\n"));
        b.add("GAME.EXE", Bytes(100, 0xEE));
        b.add("LVL/ONE.DAT", Bytes(3000, 0x11));  // two sectors
        b.add("LVL/TWO.DAT", Bytes(10, 0x22));
        write_file(dir / "d.bin", b.build_raw_mode2());
    }
    void open() {
        char err[256] = {};
        disc = psx_disc_open((dir / "d.bin").string().c_str(), err, sizeof err);
    }
    int apply() {
        open();
        return psx_disc_replace_files(disc, (dir / "files").string().c_str(), log_line);
    }
    void mod(const std::string& path, const Bytes& d) { write_file(dir / "files" / path, d); }
    bool find(const char* path, uint32_t* lba, uint32_t* size) { return psx_disc_find_file(disc, path, lba, size) != 0; }
    Bytes read(const char* path) {
        uint32_t lba = 0, size = 0;
        Bytes out;
        if (!find(path, &lba, &size)) return out;
        uint8_t raw[2352];
        for (uint32_t done = 0; done < size; done += 2048, ++lba) {
            if (!psx_disc_read_raw(disc, lba, raw)) return Bytes();
            out.insert(out.end(), raw + 24, raw + 24 + std::min<uint32_t>(2048, size - done));
        }
        return out;
    }
    ~Fixture() {
        if (disc) psx_disc_close(disc);
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};
}  // namespace

TEST(a_smaller_file_stays_in_place_with_its_new_size) {
    Fixture f("small");
    f.open();
    uint32_t before = 0, lba = 0, size = 0;
    CHECK(f.find("LVL/ONE.DAT", &before, &size));
    psx_disc_close(f.disc);
    f.mod("LVL/ONE.DAT", Bytes(2500, 0x77));
    CHECK_EQ(f.apply(), 1);
    CHECK(f.find("LVL/ONE.DAT", &lba, &size));
    CHECK_EQ(lba, before);
    CHECK_EQ(size, 2500u);
    CHECK(f.read("LVL/ONE.DAT") == Bytes(2500, 0x77));
    CHECK(f.read("LVL/TWO.DAT") == Bytes(10, 0x22));
}

TEST(a_bigger_file_moves_past_the_end_and_the_directory_follows) {
    Fixture f("big");
    Bytes big(9000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = uint8_t(i * 7);
    f.mod("LVL/ONE.DAT", big);
    f.mod("LVL/TWO.DAT", Bytes(5000, 0x33));  // two moved files must not overlap
    CHECK_EQ(f.apply(), 2);
    uint32_t one = 0, two = 0, size = 0;
    CHECK(f.find("LVL/ONE.DAT", &one, &size));
    CHECK(one >= psx_disc_sector_count(f.disc));
    CHECK(f.find("LVL/TWO.DAT", &two, &size));
    CHECK(two >= one + 5 || one >= two + 3);
    CHECK(f.read("LVL/ONE.DAT") == big);
    CHECK(f.read("LVL/TWO.DAT") == Bytes(5000, 0x33));
    // The sector's own header names its place, as the drive reports it.
    uint8_t raw[2352];
    CHECK(psx_disc_read_raw(f.disc, one, raw));
    const uint32_t abs = one + 150;
    CHECK_EQ(int(raw[14]), int((abs % 75 / 10) << 4 | abs % 75 % 10));
    CHECK_EQ(int(raw[15]), 2);
}

TEST(names_match_in_any_letter_case) {
    Fixture f("case");
    f.mod("lvl/two.dat", Bytes(4, 0x44));
    CHECK_EQ(f.apply(), 1);
    CHECK(f.read("LVL/TWO.DAT") == Bytes(4, 0x44));
}

TEST(raw_sectors_replace_a_streamed_file_whole) {
    Fixture f("raw");
    Bytes raw(2 * 2352, 0x55);
    for (int s = 0; s < 2; ++s) {
        uint8_t* p = raw.data() + s * 2352;
        std::memset(p, 0xFF, 12);
        p[0] = p[11] = 0;
        p[15] = 2;
        p[18] = p[22] = 0x64;  // Form 2 audio
    }
    f.mod("LVL/ONE.DAT", raw);
    CHECK_EQ(f.apply(), 1);
    uint32_t lba = 0, size = 0;
    CHECK(f.find("LVL/ONE.DAT", &lba, &size));
    CHECK_EQ(size, 4096u);
    uint8_t out[2352];
    CHECK(psx_disc_read_raw(f.disc, lba + 1, out));
    CHECK_EQ(int(out[18]), 0x64);
    CHECK_EQ(int(out[2351]), 0x55);
}

TEST(plain_data_cannot_replace_a_streamed_file) {
    Fixture f("form2");
    f.open();
    uint32_t lba = 0, size = 0;
    CHECK(f.find("LVL/ONE.DAT", &lba, &size));
    psx_disc_close(f.disc);
    f.disc = nullptr;
    {  // mark the file's first sector as Form 2
        std::fstream io(f.dir / "d.bin", std::ios::in | std::ios::out | std::ios::binary);
        io.seekp(std::streamoff(lba) * 2352 + 18);
        io.put(0x64);
    }
    f.mod("LVL/ONE.DAT", Bytes(100, 1));
    CHECK_EQ(f.apply(), 0);
    CHECK(logged("LVL/ONE.DAT"));
    CHECK(logged("raw"));
}

TEST(the_program_can_be_replaced) {
    Fixture f("program");
    f.mod("GAME.EXE", Bytes(5000, 9));
    f.mod("SYSTEM.CNF", text("BOOT = cdrom:\\OTHER.EXE;1\r\n"));
    CHECK_EQ(f.apply(), 2);
    CHECK(f.read("GAME.EXE") == Bytes(5000, 9));
    CHECK(f.read("SYSTEM.CNF") == text("BOOT = cdrom:\\OTHER.EXE;1\r\n"));
}

TEST(unknown_names_are_left_alone) {
    Fixture f("skip");
    f.mod("LVL/THREE.DAT", Bytes(10, 9));
    f.mod("LVL/.DS_Store", Bytes(10, 9));
    CHECK_EQ(f.apply(), 0);
    CHECK(logged("LVL/THREE.DAT"));
    CHECK(!logged("DS_Store"));
}

TEST(a_file_table_built_into_the_program_follows) {
    // Twisted Metal III never reads the directory: its program holds each
    // file's position (BCD minute, second, frame, 0) and size.
    Fixture f("table");
    f.open();
    uint32_t lba = 0, size = 0;
    auto entry = [](uint32_t at, uint32_t bytes) {
        const uint32_t a = at + 150;
        auto bcd = [](uint32_t v) { return uint8_t(v / 10 << 4 | v % 10); };
        return Bytes{bcd(a / 75 / 60), bcd(a / 75 % 60), bcd(a % 75), 0,
                     uint8_t(bytes), uint8_t(bytes >> 8), uint8_t(bytes >> 16), uint8_t(bytes >> 24)};
    };
    CHECK(f.find("LVL/ONE.DAT", &lba, &size));
    const Bytes one = entry(lba, size);
    CHECK(f.find("LVL/TWO.DAT", &lba, &size));
    const Bytes two = entry(lba, size);
    psx_disc_close(f.disc);
    Bytes program(16, 0xAB);
    program.insert(program.end(), one.begin(), one.end());
    program.insert(program.end(), two.begin(), two.end());
    program.insert(program.end(), one.begin(), one.begin() + 4);  // a position alone is not an entry
    program.resize(program.size() + 4, 0xCD);
    const Bytes before = program;
    f.mod("LVL/ONE.DAT", Bytes(9000, 0x77));
    CHECK_EQ(f.apply(), 1);
    CHECK_EQ(psx_disc_fix_file_table(f.disc, program.data(), program.size()), 1);
    CHECK(f.find("LVL/ONE.DAT", &lba, &size));
    Bytes want = before;
    const Bytes moved = entry(lba, 9000);
    std::copy(moved.begin(), moved.end(), want.begin() + 16);
    CHECK(program == want);
}

TEST(no_folder_changes_nothing) {
    Fixture f("none");
    CHECK_EQ(f.apply(), 0);
    CHECK(g_log.empty());
    CHECK(f.read("LVL/ONE.DAT") == Bytes(3000, 0x11));
}

TEST(bytes_inside_a_file_can_be_read_and_changed) {
    Fixture f("bytes");
    f.open();
    CHECK(f.disc != nullptr);
    uint8_t b[4] = {};
    CHECK_EQ(psx_disc_file_bytes(f.disc, "LVL/ONE.DAT", 2046, b, 4, 0), 1);  // across two sectors
    CHECK_EQ(int(b[0]), 0x11);
    const uint8_t want[4] = {1, 2, 3, 4};
    std::memcpy(b, want, 4);
    CHECK_EQ(psx_disc_file_bytes(f.disc, "lvl/one.dat", 2046, b, 4, 1), 1);
    Bytes d = f.read("LVL/ONE.DAT");
    CHECK_EQ(int(d[2045]), 0x11);
    CHECK(std::memcmp(d.data() + 2046, want, 4) == 0);
    CHECK_EQ(int(d[2050]), 0x11);
    CHECK_EQ(int(d.size()), 3000);
    CHECK_EQ(psx_disc_file_bytes(f.disc, "LVL/ONE.DAT", 2997, b, 4, 1), 0);  // past the end
    CHECK_EQ(psx_disc_file_bytes(f.disc, "LVL/NONE.DAT", 0, b, 4, 0), 0);
}

TEST(a_file_is_added_past_the_discs_end) {
    Fixture f("added");
    f.mod("LVL/TWO.DAT", Bytes(9000, 0x33));  // moved past the end as well
    CHECK_EQ(f.apply(), 1);
    write_file(f.dir / "own.bin", Bytes(5000, 0x44));
    uint32_t lba = 0, size = 0, next = 0, empty = 0;
    CHECK(psx_disc_add_file(f.disc, (f.dir / "own.bin").string().c_str(), &lba, &size) == 1);
    CHECK_EQ(size, 5000u);
    CHECK(psx_disc_add_file(f.disc, (f.dir / "own.bin").string().c_str(), &next, &size) == 1);
    CHECK(next >= lba + 3);
    uint8_t raw[2352];
    CHECK(psx_disc_read_raw(f.disc, lba + 2, raw) && raw[24] == 0x44 && raw[24 + 5000 - 4096 - 1] == 0x44);
    CHECK(f.read("LVL/TWO.DAT") == Bytes(9000, 0x33));  // neither lies over the other
    CHECK(f.read("LVL/ONE.DAT") == Bytes(3000, 0x11));
    CHECK(psx_disc_add_file(f.disc, (f.dir / "missing").string().c_str(), &empty, &size) == 0);
}

int main() { return run_all_tests(); }
