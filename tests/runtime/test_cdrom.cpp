// The CD-ROM controller, driven through its registers the way the games' own
// CD library drives it, on synthetic disc images built here.
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../recomp/iso_builder.h"
#include "../testing.h"
#include "disc_c.h"
#include "psx_runtime.h"
#include "spu_internal.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace fs = std::filesystem;

namespace {
const uint32_t CD = 0x1F801800;
const uint32_t D3_MADR = 0x1F8010B0, D3_BCR = 0x1F8010B4, D3_CHCR = 0x1F8010B8;

CPUContext ctx;
std::vector<uint8_t> image;  // the raw data track
int data_sectors = 0;
bool gap_disc = false;       // track 2 gets a two-second gap (INDEX 00) before its music
const int kXaSector = 30;    // a streamed-audio sector appended to the data track

std::vector<uint8_t> file_data(size_t n, uint8_t seed) {
    std::vector<uint8_t> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = uint8_t(seed + i * 3);
    return v;
}

// Data track (files plus padding up to an XA sector) and a 300-sector audio
// track; licence text from `licence` in sector 4.
std::string make_disc(const std::string& name, const char* licence) {
    fs::path d = fs::temp_directory_path() / ("nativetm_cd_" + name);
    fs::remove_all(d);
    fs::create_directories(d);
    IsoBuilder b;
    b.add("SYSTEM.CNF", {'B', 'O', 'O', 'T'});
    b.add("DATA.BIN", file_data(2048 * 4, 7));
    image = b.build_raw_mode2();
    while (image.size() < size_t(kXaSector + 2) * 2352) {
        size_t lba = image.size() / 2352;
        std::vector<uint8_t> raw(2352, 0);
        std::memset(raw.data() + 1, 0xFF, 10);
        uint32_t abs = uint32_t(lba) + 150;
        raw[12] = uint8_t((abs / 75 / 60) / 10 << 4 | (abs / 75 / 60) % 10);
        raw[13] = uint8_t((abs / 75 % 60) / 10 << 4 | (abs / 75 % 60) % 10);
        raw[14] = uint8_t((abs % 75) / 10 << 4 | (abs % 75) % 10);
        raw[15] = 2;
        raw[18] = raw[22] = 0x08;
        for (int i = 0; i < 2048; ++i) raw[24 + i] = uint8_t(lba + i);
        image.insert(image.end(), raw.begin(), raw.end());
    }
    uint8_t* xa = image.data() + size_t(kXaSector) * 2352;
    xa[16] = xa[20] = 1;     // file
    xa[17] = xa[21] = 0;     // channel
    xa[18] = xa[22] = 0x64;  // real-time, form 2, audio
    if (licence) std::memcpy(image.data() + 4 * 2352 + 24, licence, std::strlen(licence));
    data_sectors = int(image.size() / 2352);
    std::ofstream(d / "t1.bin", std::ios::binary).write(reinterpret_cast<const char*>(image.data()),
                                                        std::streamsize(image.size()));
    std::vector<uint8_t> audio(300 * 2352, 0x11);
    std::ofstream(d / "t2.bin", std::ios::binary).write(reinterpret_cast<const char*>(audio.data()),
                                                        std::streamsize(audio.size()));
    std::ofstream(d / "disc.cue") << "FILE \"t1.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
                                     "FILE \"t2.bin\" BINARY\n  TRACK 02 AUDIO\n"
                                  << (gap_disc ? "    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n" : "    INDEX 01 00:00:00\n");
    return (d / "disc.cue").string();
}

PsxDisc* s_disc = nullptr;

void start(const char* licence = nullptr, bool disc = true) {
    mem_reset();
    ctx = CPUContext{};
    rt_set_context(&ctx);  // interrupts disabled: the tests poll the flags
    // Close the previous image first: Windows cannot replace open files.
    cdrom_insert(nullptr);
    if (s_disc) psx_disc_close(s_disc);
    s_disc = nullptr;
    PsxDisc* d = nullptr;
    if (disc) {
        char err[256];
        d = psx_disc_open(make_disc("d", licence).c_str(), err, sizeof(err));
        CHECK(d != nullptr);
    }
    s_disc = d;
    cdrom_insert(d);
}

void cd_w(int reg, int index, uint8_t v) {
    mem_write8(CD, uint8_t(index));
    mem_write8(CD + reg, v);
}
uint8_t cd_r(int reg, int index) {
    mem_write8(CD, uint8_t(index));
    return mem_read8(CD + reg);
}
void command(uint8_t cmd, std::initializer_list<uint8_t> params = {}) {
    for (uint8_t p : params) cd_w(2, 0, p);
    cd_w(1, 0, cmd);
}
// Runs time until the controller raises an interrupt; returns its number
// (1-5) or 0 if none came within about a second of guest time.
int wait_int() {
    for (int i = 0; i < 20000; ++i) {
        int f = cd_r(3, 1) & 7;
        if (f) return f;
        rt_safe_point();
    }
    return 0;
}
std::vector<uint8_t> response() {
    std::vector<uint8_t> r;
    while (mem_read8(CD) & 0x20) r.push_back(cd_r(1, 0));
    return r;
}
void ack() { cd_w(3, 1, 0x1F); }
// Waits for an interrupt, checks its number, acknowledges it, returns its bytes.
std::vector<uint8_t> expect_int(int n) {
    int got = wait_int();
    CHECK_EQ(got, n);
    auto r = response();
    ack();
    return r;
}
uint8_t bcd(int v) { return uint8_t(v / 10 << 4 | v % 10); }
void setloc(int lba) {
    int abs = lba + 150;
    command(0x02, {bcd(abs / 75 / 60), bcd(abs / 75 % 60), bcd(abs % 75)});
    expect_int(3);
}
std::vector<uint8_t> read_fifo(int n) {
    cd_w(3, 0, 0x80);
    std::vector<uint8_t> v;
    for (int i = 0; i < n; ++i) v.push_back(cd_r(2, 0));
    return v;
}
}  // namespace

namespace {
// Feeds one CD audio sector of constant (l, r) and returns the first mixed
// stereo frame the sound chip outputs after it.
std::pair<int, int> cd_audio_through(int16_t l, int16_t r) {
    mem_write16(0x1F801DAA, 0xC001);  // sound chip on, unmuted, CD audio in
    mem_write16(0x1F801D80, 0x3FFF);
    mem_write16(0x1F801D82, 0x3FFF);
    mem_write16(0x1F801DB0, 0x7FFF);
    mem_write16(0x1F801DB2, 0x7FFF);
    // Play out whatever an earlier sector left queued, then discard it.
    int16_t drain[4096 * 2];
    uint64_t until = rt_cycles() + 768 * 700;
    while (rt_cycles() < until) {
        rt_safe_point();
        while (rt_audio_read(drain, 4096) > 0) {}
    }
    uint8_t sector[2352];
    for (int i = 0; i < 588; ++i) {
        std::memcpy(sector + i * 4, &l, 2);
        std::memcpy(sector + i * 4 + 2, &r, 2);
    }
    spu_cd_cdda(sector);
    uint64_t target = rt_cycles() + 768 * 40;
    while (rt_cycles() < target) rt_safe_point();
    int16_t out[4096 * 2];
    size_t n = rt_audio_read(out, 4096);
    CHECK(n > 20);
    return {out[20 * 2], out[20 * 2 + 1]};
}
}  // namespace

TEST(cd_audio_volume_matrix_routes_left_and_right) {
    start();
    auto plain = cd_audio_through(8000, 0);
    CHECK(plain.first > 3000);
    CHECK_EQ(plain.second, 0);
    // Left to right only: LL 0, LR 0x80, then apply.
    cd_w(2, 2, 0x00);
    cd_w(3, 2, 0x80);
    cd_w(1, 3, 0x80);
    cd_w(2, 3, 0x00);
    cd_w(3, 3, 0x20);
    auto swapped = cd_audio_through(8000, 0);
    CHECK_EQ(swapped.first, 0);
    CHECK(swapped.second > 3000);
    // Pending values do nothing until applied.
    cd_w(2, 2, 0x80);
    cd_w(3, 2, 0x00);
    auto still = cd_audio_through(8000, 0);
    CHECK_EQ(still.first, 0);
}

TEST(mute_command_silences_cd_audio) {
    start();
    command(0x0B);  // Mute
    expect_int(3);
    auto muted = cd_audio_through(8000, 8000);
    CHECK_EQ(muted.first, 0);
    CHECK_EQ(muted.second, 0);
    command(0x0C);  // Demute
    expect_int(3);
    auto back = cd_audio_through(8000, 8000);
    CHECK(back.first > 3000);
}

TEST(interrupts_start_enabled_as_the_bios_leaves_them) {
    // Games' CD libraries send their first command without enabling the
    // drive's interrupts: the BIOS boot left them all on.
    start();
    CHECK_EQ(int(cd_r(3, 0) & 0x1F), 0x1F);  // interrupt enable reads back
    mem_write32(0x1F801070, 0);
    command(0x01);  // Getstat
    CHECK_EQ(wait_int(), 3);
    CHECK_EQ(mem_read32(0x1F801070) >> 2 & 1u, 1u);  // the console's CD interrupt
}

TEST(status_register_reports_empty_queues) {
    start();
    uint8_t s = mem_read8(CD);
    CHECK_EQ(s & 0x18, 0x18);  // parameter queue empty and writable
    CHECK_EQ(s & 0xE0, 0x00);  // no response, no data, not busy
}

TEST(getstat_and_version) {
    start();
    command(0x01);
    auto r = expect_int(3);
    CHECK_EQ(r.size(), size_t(1));
    command(0x19, {0x20});
    r = expect_int(3);
    CHECK_EQ(r.size(), size_t(4));
}

TEST(getid_reports_licensed_disc_and_region) {
    start("          Licensed  by          Sony Computer Entertainment Euro pe ");
    command(0x1A);
    auto r = expect_int(3);
    CHECK_EQ(r.size(), size_t(1));
    r = expect_int(2);
    CHECK(r == (std::vector<uint8_t>{0x02, 0x00, 0x20, 0x00, 'S', 'C', 'E', 'E'}));
    start();
    command(0x1A);
    expect_int(3);
    r = expect_int(2);
    CHECK_EQ(r.size(), size_t(8));
    if (r.size() == 8) CHECK_EQ(int(r[7]), int('A'));
}

TEST(no_disc_reports_open_shell_and_getid_error) {
    start(nullptr, false);
    command(0x01);
    auto r = expect_int(3);
    CHECK_EQ(r.size(), size_t(1));
    if (!r.empty()) CHECK_EQ(r[0] & 0x10, 0x10);
    command(0x1A);
    expect_int(3);
    r = expect_int(5);
    CHECK(r.size() >= 2);
    if (r.size() >= 2) CHECK_EQ(int(r[1]), 0x40);
}

TEST(invalid_command_errors) {
    start();
    command(0x5F);
    auto r = expect_int(5);
    CHECK_EQ(r.size(), size_t(2));
    if (r.size() == 2) {
        CHECK_EQ(r[0] & 1, 1);
        CHECK_EQ(int(r[1]), 0x40);
    }
}

TEST(readn_streams_sectors_into_the_data_fifo) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    auto r = expect_int(1);
    CHECK_EQ(r.size(), size_t(1));
    if (!r.empty()) CHECK_EQ(r[0] & 0x20, 0x20);  // reading
    auto data = read_fifo(2048);
    CHECK(std::memcmp(data.data(), image.data() + 16 * 2352 + 24, 2048) == 0);
    CHECK_EQ(mem_read8(CD) & 0x40, 0);  // data queue now empty
    expect_int(1);
    data = read_fifo(8);
    CHECK(std::memcmp(data.data(), image.data() + 17 * 2352 + 24, 8) == 0);
    command(0x09);  // Pause
    expect_int(3);
    r = expect_int(2);
    if (!r.empty()) CHECK_EQ(r[0] & 0x20, 0);
}

// A halfword or word read of the data register takes that many bytes from
// the data queue, as games that read sectors without DMA expect.
TEST(wide_reads_of_the_data_register_take_consecutive_bytes) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    expect_int(1);
    cd_w(3, 0, 0x80);  // request data
    const uint8_t* want = image.data() + 16 * 2352 + 24;
    uint32_t h = mem_read16(CD + 2);
    CHECK_EQ(h, uint32_t(want[0] | want[1] << 8));
    h = mem_read16(CD + 2);
    CHECK_EQ(h, uint32_t(want[2] | want[3] << 8));
    command(0x09);
}

TEST(pause_while_a_sector_waits_unacknowledged_still_answers) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    CHECK_EQ(wait_int(), 1);  // a sector is ready; the game pauses without acknowledging it
    command(0x09);
    expect_int(3);
    auto r = expect_int(2);
    if (!r.empty()) CHECK_EQ(r[0] & 0x20, 0);
}

TEST(a_command_answers_before_the_next_sector_while_reading) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    CHECK_EQ(wait_int(), 1);
    // The game is slow to acknowledge: the next sector is overdue by the time
    // it sends a command and then acknowledges. The command's answer comes
    // first, the sector after.
    uint64_t t = rt_cycles();
    while (rt_cycles() < t + 1000000) rt_safe_point();
    command(0x0B);  // Mute
    ack();
    expect_int(3);
    expect_int(1);
}

TEST(an_overdue_sector_waits_a_moment_after_the_acknowledgement) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    CHECK_EQ(wait_int(), 1);
    uint64_t t = rt_cycles();
    while (rt_cycles() < t + 1000000) rt_safe_point();  // the next sector is overdue
    ack();
    // The game's wait loop that acknowledged must get to leave before the
    // drive signals again, as with the console's own timing.
    for (int i = 0; i < 4; ++i) rt_safe_point();
    CHECK_EQ(mem_read8(CD + 3) & 7, 0);
    expect_int(1);
}

TEST(after_a_late_acknowledgement_sectors_keep_their_spacing) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    CHECK_EQ(wait_int(), 1);
    uint64_t t = rt_cycles();
    while (rt_cycles() < t + 1000000) rt_safe_point();  // several sectors overdue
    ack();
    CHECK_EQ(wait_int(), 1);  // the late sector
    uint64_t late = rt_cycles();
    ack();
    CHECK_EQ(wait_int(), 1);
    // A drive never sends a burst to catch up: the next sector comes about
    // one sector time (1/75 s at single speed) after the late one.
    CHECK(rt_cycles() - late >= 33868800u / 75u * 9 / 10);
    ack();
}

TEST(a_data_request_after_a_partly_read_sector_gives_the_new_sector) {
    start();
    setloc(16);
    command(0x06);
    expect_int(3);
    CHECK_EQ(wait_int(), 1);
    read_fifo(12);  // the game only looks at the start of this sector
    ack();
    CHECK_EQ(wait_int(), 1);
    auto data = read_fifo(8);
    bool same = true;
    for (int i = 0; i < 8; ++i) same &= data[i] == image[17 * 2352 + 24 + i];
    CHECK(same);
    ack();
}

TEST(dma_channel_3_copies_the_sector) {
    start();
    setloc(18);
    command(0x06);
    expect_int(3);
    expect_int(1);
    cd_w(3, 0, 0x80);
    mem_write32(D3_MADR, 0x80010000);
    mem_write32(D3_BCR, 0x00010200);  // 512 words
    mem_write32(D3_CHCR, 0x11000000);
    bool same = true;
    for (int i = 0; i < 2048; ++i) same &= mem_read8(0x80010000 + i) == image[18 * 2352 + 24 + i];
    CHECK(same);
    CHECK_EQ(mem_read32(D3_CHCR) & (1u << 24), 0u);
}

TEST(whole_sector_mode_returns_header_and_subheader) {
    start();
    command(0x0E, {0x20});
    expect_int(3);
    setloc(16);
    command(0x06);
    expect_int(3);
    expect_int(1);
    auto data = read_fifo(0x924);
    CHECK(std::memcmp(data.data(), image.data() + 16 * 2352 + 12, 0x924) == 0);
}

TEST(double_speed_halves_the_sector_time) {
    start();
    uint64_t gap[2];
    for (int speed = 0; speed < 2; ++speed) {
        command(0x0E, {uint8_t(speed ? 0x80 : 0x00)});
        expect_int(3);
        setloc(16);
        command(0x06);
        expect_int(3);
        expect_int(1);
        uint64_t t0 = rt_cycles();
        expect_int(1);
        gap[speed] = rt_cycles() - t0;
        command(0x09);
        expect_int(3);
        expect_int(2);
    }
    CHECK(gap[0] > 440000 && gap[0] < 460000);
    CHECK(gap[1] > 215000 && gap[1] < 235000);
}

TEST(xa_audio_sectors_go_to_the_sound_hook) {
    start();
    static int xa_seen = 0;
    xa_seen = 0;
    rt_xa_sector_hook = [](const uint8_t* s) { xa_seen += s[18] == 0x64; };
    command(0x0E, {0x40});  // XA-ADPCM on
    expect_int(3);
    setloc(kXaSector - 1);
    command(0x06);
    expect_int(3);
    expect_int(1);  // the data sector before it
    auto r = expect_int(1);  // the XA sector raised nothing; this is the next one
    auto data = read_fifo(4);
    CHECK_EQ(int(data[0]), (kXaSector + 1) & 0xFF);
    CHECK_EQ(xa_seen, 1);
    rt_xa_sector_hook = nullptr;
}

// Sound comes off the disc at the disc's pace. A game that is slow to
// acknowledge an interrupt must not leave holes in its music.
TEST(cd_audio_keeps_playing_while_an_interrupt_waits) {
    start();
    static int sectors = 0;
    sectors = 0;
    rt_cdda_sector_hook = [](const uint8_t*) { ++sectors; };
    command(0x0E, {0x04});  // position reports on
    expect_int(3);
    command(0x03, {0x02});  // Play track 2
    expect_int(3);
    CHECK_EQ(wait_int(), 1);  // a report, left unacknowledged
    const int before = sectors;
    const uint64_t until = rt_cycles() + 33868800u;
    while (rt_cycles() < until) rt_safe_point();
    CHECK(sectors - before >= 74 && sectors - before <= 76);  // one second: 75
    ack();
    rt_cdda_sector_hook = nullptr;
}

TEST(xa_audio_keeps_playing_while_a_data_sector_waits) {
    start();
    static int xa_seen = 0;
    xa_seen = 0;
    rt_xa_sector_hook = [](const uint8_t*) { ++xa_seen; };
    command(0x0E, {0x40});
    expect_int(3);
    setloc(kXaSector - 1);
    command(0x06);
    expect_int(3);
    CHECK_EQ(wait_int(), 1);  // the data sector before it, left unacknowledged
    const uint64_t until = rt_cycles() + 33868800u / 75 * 3 / 2;
    while (rt_cycles() < until) rt_safe_point();
    CHECK_EQ(xa_seen, 1);
    ack();
    CHECK_EQ(wait_int(), 1);  // and the data sector after it still arrives
    auto data = read_fifo(4);
    CHECK_EQ(int(data[0]), (kXaSector + 1) & 0xFF);
    ack();
    rt_xa_sector_hook = nullptr;
}

TEST(track_list_and_positions) {
    start();
    command(0x13);  // GetTN
    auto r = expect_int(3);
    CHECK(r == (std::vector<uint8_t>{r.empty() ? uint8_t(0) : r[0], 0x01, 0x02}));
    command(0x14, {0x02});  // GetTD track 2
    r = expect_int(3);
    int abs = data_sectors + 150;
    CHECK(r == (std::vector<uint8_t>{r.empty() ? uint8_t(0) : r[0], bcd(abs / 75 / 60), bcd(abs / 75 % 60)}));
    command(0x14, {0x00});  // end of disc
    r = expect_int(3);
    abs = data_sectors + 300 + 150;
    CHECK(r == (std::vector<uint8_t>{r.empty() ? uint8_t(0) : r[0], bcd(abs / 75 / 60), bcd(abs / 75 % 60)}));
}

TEST(seekl_then_getlocl_reports_the_header) {
    start();
    setloc(20);
    command(0x15);
    expect_int(3);
    expect_int(2);
    command(0x10);
    auto r = expect_int(3);
    CHECK_EQ(r.size(), size_t(8));
    if (r.size() == 8) CHECK(std::memcmp(r.data(), image.data() + 20 * 2352 + 12, 8) == 0);
}

TEST(play_audio_track_reports_playing_and_position) {
    start();
    command(0x03, {0x02});  // Play track 2
    auto r = expect_int(3);
    for (int i = 0; i < 40; ++i) rt_safe_point();
    command(0x01);
    r = expect_int(3);
    if (!r.empty()) CHECK_EQ(r[0] & 0x80, 0x80);
    command(0x11);  // GetlocP
    r = expect_int(3);
    CHECK_EQ(r.size(), size_t(8));
    if (r.size() == 8) {
        CHECK_EQ(int(r[0]), 0x02);  // track
        CHECK_EQ(int(r[1]), 0x01);  // index
    }
}

// Played from the gap before a track, as Twisted Metal 2 starts its music:
// the drive reports that track, index 00 counting down to the music, then
// index 01, with disc time (frames 00, 20, 40, 60) and track time (seconds
// with 0x80) taking turns.
TEST(playing_from_a_tracks_gap_reports_that_track) {
    gap_disc = true;
    start();
    gap_disc = false;
    const int music = data_sectors + 150;  // INDEX 01 of track 2
    setloc(data_sectors + 10);
    command(0x0E, {0x05});  // CD audio, reports
    expect_int(3);
    command(0x03);  // Play from there
    expect_int(3);
    command(0x11);  // GetlocP, still in the gap
    std::vector<uint8_t> loc = expect_int(3);
    if (loc.size() == 8) {
        CHECK_EQ(int(loc[0]), 0x02);
        CHECK_EQ(int(loc[1]), 0x00);
    }
    int gap_reports = 0, music_reports = 0, absolute = 0, relative = 0;
    for (int i = 0; i < 24; ++i) {
        if (wait_int() != 1) break;
        std::vector<uint8_t> b = response();
        ack();
        if (b.size() != 8) break;
        CHECK_EQ(int(b[1]), 0x02);  // never the data track
        const bool rel = (b[4] & 0x80) != 0;
        const int m = (b[3] >> 4) * 10 + (b[3] & 15), s = ((b[4] & 0x7F) >> 4) * 10 + (b[4] & 15),
                  f = (b[5] >> 4) * 10 + (b[5] & 15), t = (m * 60 + s) * 75 + f;
        if (rel) {
            ++relative;
            if (b[2] == 0x00) CHECK(t > 0 && t <= 140);  // sectors left before the music
        } else {
            ++absolute;
            CHECK_EQ(f % 20, 0);
            CHECK_EQ(int(b[2]), t - 150 < music ? 0 : 1);  // the index agrees with the position
        }
        if (b[2] == 0x00) ++gap_reports;
        else ++music_reports;
    }
    CHECK(gap_reports >= 4);
    CHECK(music_reports >= 4);
    CHECK(absolute >= 4);
    CHECK(relative >= 4);
}

int main() { return run_all_tests(); }
