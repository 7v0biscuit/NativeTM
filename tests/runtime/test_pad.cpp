// Controllers and memory cards through the serial port (SIO0) and the BIOS
// pad functions.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include "../testing.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace fs = std::filesystem;

namespace {
const uint32_t DATA = 0x1F801040, STAT = 0x1F801044, CTRL = 0x1F80104A;
const uint32_t I_STAT = 0x1F801070;
CPUContext ctx;

void start() {
    mem_reset();
    ctx = CPUContext{};
    rt_set_context(&ctx);
    RtPad none{};
    rt_set_pad(0, &none);
    rt_set_pad(1, &none);
    rt_memcard_attach(0, nullptr);
    rt_memcard_attach(1, nullptr);
}
void select_port(int port) { mem_write16(CTRL, uint16_t(0x1003 | (port << 13))); }
void deselect() { mem_write16(CTRL, 0x0040); }
// Sends one byte; returns the reply and whether the device acknowledged.
uint8_t xfer(uint8_t b, bool* acked = nullptr) {
    mem_write32(I_STAT, 0);
    mem_write8(DATA, b);
    for (int i = 0; i < 4; ++i) rt_safe_point();
    bool ack = (mem_read32(I_STAT) & 0x80) != 0;
    if (acked) *acked = ack;
    mem_write16(CTRL, uint16_t(mem_read16(CTRL) | 0x10));  // acknowledge the interrupt
    return mem_read8(DATA);
}
std::vector<uint8_t> exchange(int port, std::vector<uint8_t> send, std::vector<bool>* acks = nullptr) {
    select_port(port);
    std::vector<uint8_t> got;
    for (uint8_t b : send) {
        bool a = false;
        got.push_back(xfer(b, &a));
        if (acks) acks->push_back(a);
    }
    deselect();
    return got;
}
RtPad pad_with(uint16_t buttons) {
    RtPad p{};
    p.connected = 1;
    p.buttons = buttons;
    p.lx = 0x10; p.ly = 0x20; p.rx = 0x30; p.ry = 0x40;
    return p;
}
fs::path card_path(const char* name) {
    fs::path p = fs::temp_directory_path() / name;
    fs::remove(p);
    return p;
}
std::vector<uint8_t> read_frame(int slot, int frame) {
    std::vector<uint8_t> send = {0x81, 'R', 0, 0, uint8_t(frame >> 8), uint8_t(frame), 0, 0, 0, 0};
    send.resize(send.size() + 128 + 2, 0);
    auto r = exchange(slot, send);
    return r;
}
}  // namespace

TEST(digital_read_reports_buttons_active_low) {
    start();
    RtPad p = pad_with(RT_PAD_CROSS | RT_PAD_START);
    rt_set_pad(0, &p);
    std::vector<bool> acks;
    auto r = exchange(0, {0x01, 0x42, 0x00, 0x00, 0x00}, &acks);
    CHECK_EQ(int(r[1]), 0x41);
    CHECK_EQ(int(r[2]), 0x5A);
    uint16_t buttons = uint16_t(r[3] | r[4] << 8);
    CHECK_EQ(int(buttons), int(uint16_t(~(RT_PAD_CROSS | RT_PAD_START))));
    CHECK(acks[0] && acks[1] && acks[2] && acks[3]);
    CHECK(!acks[4]);  // no acknowledge after the last byte
}

// Twisted Metal III reads the controller itself from its VBlank handler, with
// interrupts off. For each byte it starts a timeout (a root counter read),
// drops any stale controller interrupt from I_STAT, gives up if the acknowledge
// line is still held, acknowledges the port, reads the reply, starts a new
// timeout and expects this byte's interrupt in I_STAT before that runs out.
// Code that takes microseconds on a console still passes a safe point here,
// so the acknowledge must not land on the first safe point after the byte.
const uint32_t TIMER2 = 0x1F801120, TIMER2_MODE = 0x1F801124;
const uint32_t TIMEOUT = 430;  // the counter runs at an eighth of the clock
bool tm3_xfer(uint8_t b, uint8_t* reply) {
    mem_write8(DATA, b);
    (void)mem_read32(TIMER2);       // start a timeout
    mem_write32(I_STAT, ~0x80u);    // a stale controller interrupt
    if (mem_read16(STAT) & 0x80) return false;  // acknowledge still held: give up
    mem_write16(CTRL, uint16_t(mem_read16(CTRL) | 0x10));
    (void)mem_read32(TIMER2);
    *reply = mem_read8(DATA);
    const uint32_t from = mem_read32(TIMER2);  // wait for this byte's interrupt
    do {
        if (mem_read32(I_STAT) & 0x80) return true;
    } while (((mem_read32(TIMER2) - from) & 0xFFFF) < TIMEOUT);
    return false;
}

TEST(pad_poll_from_a_vblank_handler_gets_every_byte) {
    start();
    RtPad p = pad_with(RT_PAD_START);
    rt_set_pad(0, &p);
    mem_write32(TIMER2_MODE, 0x200);
    mem_write32(I_STAT, 0);
    select_port(0);
    const uint8_t send[5] = {0x01, 0x42, 0x00, 0x00, 0x00};
    uint8_t got[5] = {};
    int sent = 0;
    while (sent < 5) {
        bool more = tm3_xfer(send[sent], &got[sent]);
        ++sent;
        if (!more) break;
    }
    deselect();
    CHECK_EQ(sent, 5);
    CHECK_EQ(int(got[1]), 0x41);
    CHECK_EQ(int(got[2]), 0x5A);
    CHECK_EQ(int(uint16_t(got[3] | got[4] << 8)), int(uint16_t(~RT_PAD_START)));
}

TEST(empty_port_does_not_answer) {
    start();
    std::vector<bool> acks;
    auto r = exchange(1, {0x01, 0x42, 0x00}, &acks);
    CHECK_EQ(int(r[0]), 0xFF);
    CHECK_EQ(int(r[1]), 0xFF);
    CHECK(!acks[0]);
}

TEST(game_switches_pad_to_analog) {
    start();
    RtPad p = pad_with(0);
    rt_set_pad(0, &p);
    auto r = exchange(0, {0x01, 0x43, 0x00, 0x01, 0x00});  // enter config mode
    CHECK_EQ(int(r[1]), 0x41);
    r = exchange(0, {0x01, 0x44, 0x00, 0x01, 0x03, 0, 0, 0, 0});  // analog, locked
    CHECK_EQ(int(r[1]), 0xF3);
    r = exchange(0, {0x01, 0x45, 0x00, 0, 0, 0, 0, 0, 0});  // status
    CHECK_EQ(int(r[5]), 0x01);  // analog on
    exchange(0, {0x01, 0x43, 0x00, 0x00, 0x00, 0, 0, 0, 0});  // leave config mode
    r = exchange(0, {0x01, 0x42, 0x00, 0, 0, 0, 0, 0, 0});
    CHECK_EQ(int(r[1]), 0x73);
    CHECK_EQ(int(r[5]), 0x30);  // right stick X
    CHECK_EQ(int(r[6]), 0x40);
    CHECK_EQ(int(r[7]), 0x10);  // left stick X
    CHECK_EQ(int(r[8]), 0x20);
}

TEST(game_drives_the_vibration_motors) {
    start();
    RtPad p = pad_with(0);
    rt_set_pad(0, &p);
    uint8_t small_motor = 9, large_motor = 9;
    rt_pad_rumble(0, &small_motor, &large_motor);
    CHECK_EQ(int(small_motor), 0);
    CHECK_EQ(int(large_motor), 0);
    exchange(0, {0x01, 0x43, 0x00, 0x01, 0x00});                         // config mode
    exchange(0, {0x01, 0x44, 0x00, 0x01, 0x03, 0, 0, 0, 0});             // analog
    auto r = exchange(0, {0x01, 0x4D, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF});  // byte 1 small_motor, byte 2 large_motor
    CHECK_EQ(int(r[3]), 0xFF);  // the mapping before: none
    exchange(0, {0x01, 0x43, 0x00, 0x00, 0x00, 0, 0, 0, 0});             // leave config mode
    exchange(0, {0x01, 0x42, 0x00, 0x01, 0xC0, 0, 0, 0, 0});
    rt_pad_rumble(0, &small_motor, &large_motor);
    CHECK_EQ(int(small_motor), 255);
    CHECK_EQ(int(large_motor), 0xC0);
    exchange(0, {0x01, 0x42, 0x00, 0x00, 0x00, 0, 0, 0, 0});
    rt_pad_rumble(0, &small_motor, &large_motor);
    CHECK_EQ(int(small_motor), 0);
    CHECK_EQ(int(large_motor), 0);
    // A second mapping read back returns what the game set.
    exchange(0, {0x01, 0x43, 0x00, 0x01, 0x00});
    r = exchange(0, {0x01, 0x4D, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF});
    CHECK_EQ(int(r[3]), 0x00);
    CHECK_EQ(int(r[4]), 0x01);
}

TEST(motors_stay_off_without_a_mapping) {
    start();
    RtPad p = pad_with(0);
    rt_set_pad(0, &p);
    exchange(0, {0x01, 0x43, 0x00, 0x01, 0x00});
    exchange(0, {0x01, 0x44, 0x00, 0x01, 0x03, 0, 0, 0, 0});
    exchange(0, {0x01, 0x43, 0x00, 0x00, 0x00, 0, 0, 0, 0});
    exchange(0, {0x01, 0x42, 0x00, 0xFF, 0xFF, 0, 0, 0, 0});
    uint8_t small_motor = 9, large_motor = 9;
    rt_pad_rumble(0, &small_motor, &large_motor);
    CHECK_EQ(int(small_motor), 0);
    CHECK_EQ(int(large_motor), 0);
    // Pulling the controller out stops the motors and forgets the mapping.
    RtPad gone{};
    rt_set_pad(0, &gone);
    rt_pad_rumble(0, &small_motor, &large_motor);
    CHECK_EQ(int(small_motor + large_motor), 0);
}

TEST(new_memory_card_is_formatted_and_saved) {
    start();
    fs::path path = card_path("nativetm_card_new.mcd");
    CHECK_EQ(rt_memcard_attach(0, path.string().c_str()), 0);
    CHECK(fs::exists(path));
    CHECK_EQ(fs::file_size(path), 131072u);
    auto r = read_frame(0, 0);
    // 0x81 'R' 00 00 msb lsb -> FF flag 5A 5D 00 msb 5C 5D msb lsb data...
    CHECK_EQ(int(r[2]), 0x5A);
    CHECK_EQ(int(r[3]), 0x5D);
    CHECK_EQ(int(r[6]), 0x5C);
    CHECK_EQ(int(r[7]), 0x5D);
    CHECK_EQ(int(r[10]), int('M'));
    CHECK_EQ(int(r[11]), int('C'));
    CHECK_EQ(int(r[10 + 128 + 1]), 0x47);  // end: good
    r = read_frame(0, 1);
    CHECK_EQ(int(r[10]), 0xA0);  // directory entry: free
}

TEST(memory_card_write_reads_back_and_persists) {
    start();
    fs::path path = card_path("nativetm_card_rw.mcd");
    rt_memcard_attach(1, path.string().c_str());
    std::vector<uint8_t> send = {0x81, 'W', 0, 0, 0x01, 0x23};
    uint8_t sum = 0x01 ^ 0x23;
    for (int i = 0; i < 128; ++i) {
        send.push_back(uint8_t(i * 5));
        sum ^= uint8_t(i * 5);
    }
    send.push_back(sum);
    send.push_back(0);
    send.push_back(0);
    send.push_back(0);
    auto r = exchange(1, send);
    CHECK_EQ(int(r.back()), 0x47);
    r = read_frame(1, 0x123);
    CHECK_EQ(int(r[10 + 1]), 5);
    CHECK_EQ(int(r[10 + 127]), int(uint8_t(127 * 5)));
    std::ifstream f(path, std::ios::binary);
    f.seekg(0x123 * 128 + 2);
    CHECK_EQ(f.get(), 10);
    // A bad checksum is refused.
    send[6 + 128] ^= 1;
    r = exchange(1, send);
    CHECK_EQ(int(r.back()), 0x4E);
}

TEST(memory_card_without_card_does_not_answer) {
    start();
    std::vector<bool> acks;
    exchange(0, {0x81, 'R', 0}, &acks);
    CHECK(!acks[0]);
}

TEST(bios_pad_buffers_update_each_frame) {
    start();
    RtPad p = pad_with(RT_PAD_CIRCLE);
    rt_set_pad(0, &p);
    const uint32_t buf1 = 0x80020000, buf2 = 0x80020100;
    mem_write32(buf1, 0x12345678);
    ctx.r[4] = buf1; ctx.r[5] = 34; ctx.r[6] = buf2; ctx.r[7] = 34;
    ctx.r[9] = 0x12;  // InitPad
    rt_bios_call(&ctx, 0xB0);
    ctx.r[9] = 0x13;  // StartPad
    rt_bios_call(&ctx, 0xB0);
    for (int i = 0; i < 400; ++i) rt_safe_point();  // more than a frame
    CHECK_EQ(int(mem_read8(buf1)), 0x00);
    CHECK_EQ(int(mem_read8(buf1 + 1)), 0x41);
    CHECK_EQ(int(mem_read16(buf1 + 2)), int(uint16_t(~RT_PAD_CIRCLE)));
    CHECK_EQ(int(mem_read8(buf2)), 0xFF);  // nothing in port 2
}

int main() { return run_all_tests(); }
