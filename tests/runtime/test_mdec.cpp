// The movie decoder (MDEC): tables, decoding, output formats, status and DMA.
#include <cmath>
#include <cstring>
#include <vector>

#include "../testing.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
const uint32_t DATA = 0x1F801820, CTRL = 0x1F801824;
const uint32_t D0 = 0x1F801080, D1 = 0x1F801090;
CPUContext ctx;

void start() {
    mem_reset();
    ctx = CPUContext{};
    rt_set_context(&ctx);
}

void send(const std::vector<uint32_t>& words) {
    for (uint32_t w : words) mem_write32(DATA, w);
}

// Quantisation: every entry 2 (luminance and colour).
void quant_tables() {
    std::vector<uint32_t> w{(2u << 29) | 1u};
    for (int i = 0; i < 32; ++i) w.push_back(0x02020202u);
    send(w);
}

// The usual IDCT scale table: row = frequency, column = position.
void scale_table() {
    const double pi = std::acos(-1.0);
    int16_t t[64];
    for (int f = 0; f < 8; ++f)
        for (int x = 0; x < 8; ++x) {
            double c = f == 0 ? 1.0 / std::sqrt(2.0) : std::cos((2 * x + 1) * f * pi / 16);
            t[f * 8 + x] = int16_t(std::lround(c * 32767.0));
        }
    std::vector<uint32_t> w{3u << 29};
    for (int i = 0; i < 64; i += 2) w.push_back(uint16_t(t[i]) | uint32_t(uint16_t(t[i + 1])) << 16);
    send(w);
}

// Halfwords packed two to a word, low half first.
std::vector<uint32_t> pack(const std::vector<uint16_t>& h) {
    std::vector<uint32_t> w;
    for (size_t i = 0; i < h.size(); i += 2)
        w.push_back(h[i] | (i + 1 < h.size() ? uint32_t(h[i + 1]) << 16 : 0xFE00u << 16));
    return w;
}

// One DC-only block: quantiser 1, DC value dc, then end of block.
void dc_block(std::vector<uint16_t>& h, int dc) {
    h.push_back(uint16_t(1u << 10 | (uint32_t(dc) & 0x3FF)));
    h.push_back(0xFE00);
}

// A colour macroblock: Cr, Cb, then four Y blocks.
std::vector<uint32_t> colour_macroblock(int cr, int cb, int y) {
    std::vector<uint16_t> h;
    dc_block(h, cr);
    dc_block(h, cb);
    for (int i = 0; i < 4; ++i) dc_block(h, y);
    return pack(h);
}

uint32_t decode_cmd(int depth, bool sign, bool bit15, size_t words) {
    return 1u << 29 | uint32_t(depth) << 27 | (sign ? 1u << 26 : 0) | (bit15 ? 1u << 25 : 0) | uint32_t(words);
}

std::vector<uint32_t> read_out(int n) {
    std::vector<uint32_t> v;
    for (int i = 0; i < n; ++i) v.push_back(mem_read32(DATA));
    return v;
}
}  // namespace

TEST(reset_status_reports_empty_output) {
    start();
    mem_write32(CTRL, 0x80000000u);
    CHECK_EQ(mem_read32(CTRL), 0x80040000u);
}

TEST(flat_dc_block_decodes_to_flat_24_bit_grey) {
    start();
    quant_tables();
    scale_table();
    // DC 64 * quant 2 = 128; two IDCT passes leave 128 / 8 = 16 everywhere.
    auto mb = colour_macroblock(0, 0, 64);
    send({decode_cmd(2, false, false, mb.size())});
    CHECK_EQ(int(mem_read32(CTRL) >> 29 & 1), 1);  // busy until all input arrives
    send(mb);
    auto out = read_out(16 * 16 * 3 / 4);
    const uint8_t* b = reinterpret_cast<const uint8_t*>(out.data());
    for (int i = 0; i < 16 * 16 * 3; ++i) CHECK_EQ(int(b[i]), 0x90);  // 16 ^ 0x80
    CHECK_EQ(int(mem_read32(CTRL) >> 31), 1);                          // output empty again
    CHECK_EQ(int(mem_read32(CTRL) >> 29 & 1), 0);
}

TEST(colour_difference_tints_the_pixels) {
    start();
    quant_tables();
    scale_table();
    auto mb = colour_macroblock(64, 0, 0);  // Cr positive: red up, green down
    send({decode_cmd(2, false, false, mb.size())});
    send(mb);
    auto out = read_out(16 * 16 * 3 / 4);
    const uint8_t* b = reinterpret_cast<const uint8_t*>(out.data());
    CHECK(b[0] > 0x80);   // red
    CHECK(b[1] < 0x80);   // green
    CHECK_EQ(int(b[2]), 0x80);  // blue
}

TEST(signed_and_15_bit_outputs) {
    start();
    quant_tables();
    scale_table();
    auto mb = colour_macroblock(0, 0, 64);
    send({decode_cmd(2, true, false, mb.size())});
    send(mb);
    auto out = read_out(16 * 16 * 3 / 4);
    CHECK_EQ(int(reinterpret_cast<const uint8_t*>(out.data())[0]), 16);  // signed: no 0x80 flip
    send({decode_cmd(3, false, true, mb.size())});
    send(mb);
    out = read_out(16 * 16 * 2 / 4);
    const uint32_t px = 18u | 18u << 5 | 18u << 10 | 0x8000u;  // 0x90 >> 3, bit 15 set
    for (uint32_t w : out) CHECK_EQ(w, px | px << 16);
}

TEST(monochrome_8_and_4_bit_outputs) {
    start();
    quant_tables();
    scale_table();
    std::vector<uint16_t> h;
    dc_block(h, 64);
    auto blk = pack(h);
    send({decode_cmd(1, false, false, blk.size())});
    send(blk);
    auto out = read_out(64 / 4);
    for (uint32_t w : out) CHECK_EQ(w, 0x90909090u);
    send({decode_cmd(0, false, false, blk.size())});
    send(blk);
    out = read_out(64 / 8);
    for (uint32_t w : out) CHECK_EQ(w, 0x99999999u);  // 0x90 >> 4 per nibble
}

TEST(first_ac_coefficient_makes_a_horizontal_gradient) {
    start();
    quant_tables();
    scale_table();
    // Zigzag position 1 is the first horizontal frequency: brighter on one
    // side, darker on the other, the same on every row.
    std::vector<uint16_t> h{uint16_t(1u << 10 | 0), uint16_t(0u << 10 | 400u), 0xFE00};
    auto blk = pack(h);
    send({decode_cmd(1, true, false, blk.size())});
    send(blk);
    auto out = read_out(64 / 4);
    const int8_t* p = reinterpret_cast<const int8_t*>(out.data());
    CHECK(p[0] > 5);
    CHECK(p[7] < -5);
    CHECK_EQ(int(p[0]), -int(p[7]));
    for (int x = 0; x < 7; ++x) CHECK(p[x] > p[x + 1]);
    for (int y = 1; y < 8; ++y)
        for (int x = 0; x < 8; ++x) CHECK_EQ(int(p[y * 8 + x]), int(p[x]));
}

TEST(dma_feeds_and_drains_the_decoder) {
    start();
    quant_tables();
    scale_table();
    auto mb = colour_macroblock(0, 0, 64);
    std::vector<uint32_t> in{decode_cmd(2, false, false, mb.size())};
    in.insert(in.end(), mb.begin(), mb.end());
    for (size_t i = 0; i < in.size(); ++i) mem_write32(0x80030000 + uint32_t(i) * 4, in[i]);
    mem_write32(CTRL, 0x60000000u);  // enable DMA requests in and out
    mem_write32(0x1F8010F0, mem_read32(0x1F8010F0) | 0x88u);  // channels 0 and 1 on
    mem_write32(D0, 0x80030000);
    mem_write32(D0 + 4, uint32_t(in.size()) << 16 | 1u);
    mem_write32(D0 + 8, 0x01000201);  // from RAM, sync blocks, start
    mem_write32(D1, 0x80040000);
    mem_write32(D1 + 4, 192u << 16 | 1u);
    mem_write32(D1 + 8, 0x01000200);  // to RAM
    for (int i = 0; i < 192; ++i) CHECK_EQ(mem_read32(0x80040000 + uint32_t(i) * 4), 0x90909090u);
}

int main() { return run_all_tests(); }
