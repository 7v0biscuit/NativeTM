// BIOS memory card functions: the sector calls with their card events, and
// files on the "bu" device, on the same card files the controller port uses.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <string>
#include <vector>

#include "../testing.h"
#include "psx_runtime.h"

namespace fs = std::filesystem;

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
const uint32_t HW = 0xF4000001, SW = 0xF0000011;
const uint32_t IOE = 0x0004, ERR = 0x8000, TIMEOUT = 0x0100, NEW = 0x2000;
const uint32_t BUF = 0x80100000, STR = 0x80180000, STR2 = 0x80180100, DIRENT = 0x80181000;

CPUContext ctx;

uint32_t bios(uint32_t table, uint32_t fn, uint32_t a0 = 0, uint32_t a1 = 0, uint32_t a2 = 0, uint32_t a3 = 0) {
    ctx.r[9] = fn;
    ctx.r[4] = a0;
    ctx.r[5] = a1;
    ctx.r[6] = a2;
    ctx.r[7] = a3;
    rt_bios_call(&ctx, table);
    return ctx.r[2];
}
fs::path card_path(const char* name) {
    fs::path p = fs::temp_directory_path() / name;
    fs::remove(p);
    return p;
}
void start() {
    mem_reset();
    ctx = CPUContext{};
    ctx.r[29] = 0x801FFF00;
    rt_set_context(&ctx);
    rt_memcard_attach(0, nullptr);
    rt_memcard_attach(1, nullptr);
}
void put(uint32_t addr, const char* s) {
    for (size_t i = 0; i <= std::strlen(s); ++i) mem_write8(addr + uint32_t(i), uint8_t(s[i]));
}
std::string get(uint32_t addr, size_t max = 64) {
    std::string s;
    for (uint8_t c; s.size() < max && (c = mem_read8(addr + uint32_t(s.size()))) != 0;) s += char(c);
    return s;
}
void run_ms(int ms) {
    uint64_t end = rt_cycles() + uint64_t(ms) * 33869;
    while (rt_cycles() < end) rt_safe_point();
}

// One enabled event per spec of a class, as games open them.
struct CardEvents {
    uint32_t h[4];
    explicit CardEvents(uint32_t cls) {
        const uint32_t specs[4] = {IOE, ERR, TIMEOUT, NEW};
        for (int i = 0; i < 4; ++i) {
            h[i] = bios(0xB0, 0x08, cls, specs[i], 0x2000, 0);  // OpenEvent, no callback
            bios(0xB0, 0x0C, h[i]);                              // EnableEvent
        }
    }
    // Which spec fired (0 if none), after letting the card finish.
    uint32_t result() {
        run_ms(10);
        const uint32_t specs[4] = {IOE, ERR, TIMEOUT, NEW};
        uint32_t got = 0;
        for (int i = 0; i < 4; ++i)
            if (bios(0xB0, 0x0B, h[i])) got |= specs[i];  // TestEvent
        return got;
    }
};

std::vector<uint8_t> file_bytes(const fs::path& p) {
    std::vector<uint8_t> v(131072);
    FILE* f = std::fopen(p.string().c_str(), "rb");
    if (!f) return {};
    size_t n = std::fread(v.data(), 1, v.size(), f);
    std::fclose(f);
    v.resize(n);
    return v;
}
}  // namespace

TEST(card_info_reports_no_card_new_card_then_ready) {
    start();
    bios(0xB0, 0x4A, 0);  // InitCARD
    bios(0xB0, 0x4B);     // StartCARD
    CardEvents sw(SW);
    CHECK_EQ(bios(0xA0, 0xAB, 0x00), 1u);  // _card_info, slot 1 empty
    CHECK_EQ(sw.result(), TIMEOUT);

    fs::path path = card_path("nativetm_bioscard_info.mcd");
    rt_memcard_attach(0, path.string().c_str());
    bios(0xA0, 0xAB, 0x00);
    CHECK_EQ(sw.result(), NEW);  // never written since it went in
    bios(0xA0, 0xAB, 0x10);      // slot 2 is still empty
    CHECK_EQ(sw.result(), TIMEOUT);

    // The usual answer to a new card: _new_card, then write a sector to clear
    // the flag. After that the card reports ready.
    CardEvents hw(HW);
    bios(0xB0, 0x50);  // _new_card
    for (uint32_t i = 0; i < 128; ++i) mem_write8(BUF + i, 0);
    CHECK_EQ(bios(0xB0, 0x4E, 0x00, 0x3F, BUF), 1u);  // _card_write sector 63
    CHECK_EQ(hw.result(), IOE);
    bios(0xA0, 0xAB, 0x00);
    CHECK_EQ(sw.result(), IOE);
    bios(0xA0, 0xAC, 0x00);  // _card_load
    CHECK_EQ(sw.result(), IOE);
    rt_memcard_attach(0, nullptr);
}

extern "C" uint8_t* sio_card_data(int slot);
extern "C" void sio_card_store(int slot, uint16_t frame, const uint8_t* src);

TEST(a_card_is_copied_before_it_is_first_written_and_comes_back_from_the_copy) {
    start();
    const fs::path path = card_path("nativetm_bioscard_backup.mcd"), backup = path.string() + ".bak",
                   damaged = path.string() + ".damaged";
    fs::remove(backup);
    fs::remove(damaged);
    rt_memcard_attach(0, path.string().c_str());
    uint8_t frame[128];
    std::memset(frame, 0x5A, sizeof frame);
    sio_card_store(0, 100, frame);
    const std::vector<uint8_t> first = file_bytes(path);
    CHECK_EQ(first.size(), size_t(131072));

    // The next time it is used, the copy holds what was there before.
    rt_memcard_attach(0, path.string().c_str());
    std::memset(frame, 0x11, sizeof frame);
    sio_card_store(0, 101, frame);
    CHECK(file_bytes(backup) == first);
    std::memset(frame, 0x22, sizeof frame);
    sio_card_store(0, 101, frame);
    CHECK(file_bytes(backup) == first);

    // Cut short by a crash or a full disk: the copy takes its place, and the
    // broken file is kept too.
    rt_memcard_attach(0, nullptr);
    fs::resize_file(path, 5000);
    rt_memcard_attach(0, path.string().c_str());
    CHECK(file_bytes(path) == first);
    CHECK_EQ(int(sio_card_data(0)[100 * 128]), 0x5A);
    CHECK_EQ(fs::file_size(damaged), uintmax_t(5000));
    rt_memcard_attach(0, nullptr);
}

TEST(sector_reads_and_writes_arrive_later_as_hardware_events) {
    start();
    fs::path path = card_path("nativetm_bioscard_rw.mcd");
    rt_memcard_attach(1, path.string().c_str());
    CardEvents hw(HW);
    for (uint32_t i = 0; i < 128; ++i) mem_write8(BUF + i, uint8_t(i * 3));
    bios(0xB0, 0x50);
    CHECK_EQ(bios(0xB0, 0x4E, 0x10, 200, BUF), 1u);  // _card_write, slot 2
    // Nothing yet: the transfer takes a few milliseconds.
    CHECK_EQ(bios(0xB0, 0x0B, hw.h[0]), 0u);
    CHECK_EQ(hw.result(), IOE);
    // Written through to the card file.
    auto bytes = file_bytes(path);
    CHECK_EQ(bytes.size(), size_t(131072));
    CHECK_EQ(int(bytes[200 * 128 + 5]), 15);

    for (uint32_t i = 0; i < 128; ++i) mem_write8(BUF + 0x200 + i, 0);
    CHECK_EQ(bios(0xB0, 0x4F, 0x10, 200, BUF + 0x200), 1u);  // _card_read
    CHECK_EQ(hw.result(), IOE);
    for (uint32_t i = 0; i < 128; ++i) CHECK_EQ(int(mem_read8(BUF + 0x200 + i)), int(uint8_t(i * 3)));

    CHECK_EQ(bios(0xB0, 0x4F, 0x10, 1024, BUF), 1u);  // past the end
    CHECK_EQ(hw.result(), ERR);
    bios(0xB0, 0x4F, 0x00, 0, BUF);  // slot 1 has no card
    CHECK_EQ(hw.result(), TIMEOUT);
    CHECK_EQ(bios(0xB0, 0x5D, 1), 1u);  // _card_wait: nothing left in flight
    rt_memcard_attach(1, nullptr);
}

// Some games (Twisted Metal: Small Brawl) clear a new card with _new_card and
// a sector write, then wait for the software card events instead.
TEST(sector_writes_also_signal_the_software_card_events) {
    start();
    fs::path path = card_path("nativetm_bioscard_sw.mcd");
    rt_memcard_attach(0, path.string().c_str());
    CardEvents sw(SW);
    for (uint32_t i = 0; i < 128; ++i) mem_write8(BUF + i, 0);
    bios(0xB0, 0x50);                                  // _new_card
    CHECK_EQ(bios(0xB0, 0x4E, 0x00, 0x3F, BUF), 1u);  // _card_write sector 63
    CHECK_EQ(sw.result(), IOE);
    bios(0xB0, 0x4F, 0x10, 0, BUF);  // slot 2 has no card
    CHECK_EQ(sw.result(), TIMEOUT);

    // ...and then wait for the hardware ones after _card_info and _card_load.
    CardEvents hw(HW);
    hw.result();  // clear the write's hardware events, as games do
    bios(0xA0, 0xAC, 0x00);  // _card_load
    CHECK_EQ(hw.result(), IOE);
    bios(0xA0, 0xAB, 0x10);  // _card_info, slot 2 empty
    CHECK_EQ(hw.result(), TIMEOUT);
    rt_memcard_attach(0, nullptr);
}

TEST(files_create_write_list_read_rename_and_erase) {
    start();
    fs::path path = card_path("nativetm_bioscard_files.mcd");
    rt_memcard_attach(0, path.string().c_str());

    // Create a two-block file: O_CREAT with the block count in the top half.
    put(STR, "bu00:BASLUS-00000TMSAVE");
    uint32_t fd = bios(0xB0, 0x32, STR, 0x0200 | (2u << 16));
    CHECK(fd != 0xFFFFFFFFu);
    CHECK_EQ(bios(0xB0, 0x36, fd), fd);  // close
    // Creating it again fails.
    CHECK_EQ(bios(0xB0, 0x32, STR, 0x0200 | (1u << 16)), 0xFFFFFFFFu);

    // Write 8 KB + 256 bytes, crossing into the second block.
    fd = bios(0xB0, 0x32, STR, 0x0002);
    CHECK(fd != 0xFFFFFFFFu);
    const uint32_t len = 8192 + 256;
    for (uint32_t i = 0; i < len; ++i) mem_write8(BUF + i, uint8_t(i ^ (i >> 8)));
    CHECK_EQ(bios(0xB0, 0x35, fd, BUF, len), len);
    CHECK_EQ(bios(0xB0, 0x35, fd, BUF, 100), 0xFFFFFFFFu);  // not whole frames
    bios(0xB0, 0x36, fd);

    // Read it back from an offset with lseek.
    fd = bios(0xB0, 0x32, STR, 0x0001);
    CHECK_EQ(bios(0xB0, 0x33, fd, 8192 - 128, 0), 8192u - 128);
    CHECK_EQ(bios(0xB0, 0x34, fd, BUF + 0x10000, 384), 384u);
    for (uint32_t i = 0; i < 384; ++i) {
        uint32_t at = 8192 - 128 + i;
        CHECK_EQ(int(mem_read8(BUF + 0x10000 + i)), int(uint8_t(at ^ (at >> 8))));
    }
    // A read-only file can't be written.
    CHECK_EQ(bios(0xB0, 0x35, fd, BUF, 128), 0xFFFFFFFFu);
    bios(0xB0, 0x36, fd);
    // Reads stop at the end of the file.
    fd = bios(0xB0, 0x32, STR, 0x0001);
    CHECK_EQ(bios(0xB0, 0x34, fd, BUF + 0x10000, 3 * 8192), 2u * 8192);
    bios(0xB0, 0x36, fd);

    // A second file, then list them.
    put(STR2, "bu00:OTHER");
    bios(0xB0, 0x36, bios(0xB0, 0x32, STR2, 0x0200 | (1u << 16)));
    put(STR + 0x200, "bu00:*");
    CHECK_EQ(bios(0xB0, 0x42, STR + 0x200, DIRENT), DIRENT);  // firstfile
    CHECK_EQ(get(DIRENT, 20), std::string("BASLUS-00000TMSAVE"));
    CHECK_EQ(mem_read32(DIRENT + 24), 2u * 8192);
    CHECK_EQ(bios(0xB0, 0x43, DIRENT), DIRENT);  // nextfile
    CHECK_EQ(get(DIRENT, 20), std::string("OTHER"));
    CHECK_EQ(mem_read32(DIRENT + 24), 8192u);
    CHECK_EQ(bios(0xB0, 0x43, DIRENT), 0u);
    put(STR + 0x200, "bu00:BASLUS-?????TM*");
    CHECK_EQ(bios(0xB0, 0x42, STR + 0x200, DIRENT), DIRENT);
    CHECK_EQ(get(DIRENT, 20), std::string("BASLUS-00000TMSAVE"));
    CHECK_EQ(bios(0xB0, 0x43, DIRENT), 0u);

    // The directory on the card is the console's own format.
    auto bytes = file_bytes(path);
    CHECK_EQ(int(bytes[128 + 0]), 0x51);
    uint8_t x = 0;
    for (int i = 0; i < 127; ++i) x ^= bytes[128 + i];
    CHECK_EQ(int(bytes[128 + 127]), int(x));
    CHECK_EQ(std::string(reinterpret_cast<const char*>(&bytes[128 + 10])), std::string("BASLUS-00000TMSAVE"));

    // Rename and erase.
    put(STR + 0x300, "bu00:RENAMED");
    CHECK_EQ(bios(0xB0, 0x44, STR2, STR + 0x300), 1u);
    CHECK_EQ(bios(0xB0, 0x32, STR2, 0x0001), 0xFFFFFFFFu);
    CHECK_EQ(bios(0xB0, 0x54), 2u);  // _get_errno: no such file
    CHECK_EQ(bios(0xB0, 0x45, STR), 1u);  // erase
    CHECK_EQ(bios(0xB0, 0x32, STR, 0x0001), 0xFFFFFFFFu);
    CHECK_EQ(bios(0xB0, 0x45, STR), 0u);
    // Its blocks are free again: 14 more blocks fit, a 15th doesn't.
    put(STR, "bu00:BIG");
    uint32_t big = bios(0xB0, 0x32, STR, 0x0200 | (14u << 16));
    CHECK(big != 0xFFFFFFFFu);
    bios(0xB0, 0x36, big);
    put(STR, "bu00:ONEMORE");
    CHECK_EQ(bios(0xB0, 0x32, STR, 0x0200 | (1u << 16)), 0xFFFFFFFFu);

    // Format empties the card.
    put(STR, "bu00:");
    CHECK_EQ(bios(0xB0, 0x41, STR), 1u);
    put(STR + 0x200, "bu00:*");
    CHECK_EQ(bios(0xB0, 0x42, STR + 0x200, DIRENT), 0u);
    rt_memcard_attach(0, nullptr);
}

TEST(async_file_access_finishes_with_a_software_event) {
    start();
    fs::path path = card_path("nativetm_bioscard_async.mcd");
    rt_memcard_attach(0, path.string().c_str());
    put(STR, "bu00:ASYNC");
    bios(0xB0, 0x36, bios(0xB0, 0x32, STR, 0x0200 | (1u << 16)));
    CardEvents sw(SW);
    uint32_t fd = bios(0xB0, 0x32, STR, 0x8002);  // write, no wait
    CHECK(fd != 0xFFFFFFFFu);
    CHECK_EQ(bios(0xB0, 0x35, fd, BUF, 128), 128u);
    CHECK_EQ(sw.result(), IOE);
    bios(0xB0, 0x36, fd);
    rt_memcard_attach(0, nullptr);
}

TEST(tty_files_are_left_to_the_console) {
    start();
    put(STR, "hi");
    CHECK_EQ(bios(0xB0, 0x35, 1, STR, 2), 2u);  // write(1, ...) still prints
}

int main() { return run_all_tests(); }
