// The sound chip (SPU): decoding, envelopes, transfers, voices, interrupts,
// reverb and the CD audio input, all on synthetic data.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../testing.h"
#include "psx_runtime.h"
#include "spu_internal.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
const uint32_t SPU = 0x1F801C00;
const uint32_t D4_MADR = 0x1F8010C0, D4_BCR = 0x1F8010C4, D4_CHCR = 0x1F8010C8;
CPUContext ctx;

void w16(uint32_t off, uint16_t v) { mem_write16(SPU + off, v); }
uint16_t r16(uint32_t off) { return mem_read16(SPU + off); }

void start() {
    mem_reset();
    ctx = CPUContext{};
    rt_set_context(&ctx);
    w16(0x1AA, 0xC000);  // SPU on, unmuted
    w16(0x180, 0x3FFF);  // main volume
    w16(0x182, 0x3FFF);
}

// Writes halfwords into sound RAM at byte address `addr` through the port.
void upload(uint32_t addr, const std::vector<uint16_t>& data) {
    w16(0x1A6, uint16_t(addr / 8));
    for (size_t i = 0; i < data.size(); i += 32) {
        for (size_t k = i; k < data.size() && k < i + 32; ++k) w16(0x1A8, data[k]);
        w16(0x1AA, uint16_t((r16(0x1AA) & ~0x30) | 0x10));  // manual write
        w16(0x1AA, uint16_t(r16(0x1AA) & ~0x30));
    }
}

// One 16-byte ADPCM block: filter 0, shift `shift`, flags, 28 nibbles.
std::vector<uint16_t> block(int shift, int flags, const int* nibbles) {
    uint8_t b[16] = {};
    b[0] = uint8_t(shift);
    b[1] = uint8_t(flags);
    for (int i = 0; i < 28; ++i) b[2 + i / 2] |= uint8_t((nibbles[i] & 15) << ((i & 1) * 4));
    std::vector<uint16_t> h;
    for (int i = 0; i < 16; i += 2) h.push_back(uint16_t(b[i] | b[i + 1] << 8));
    return h;
}

// Runs the SPU for n output samples and returns them (stereo).
std::vector<int16_t> run(int n) {
    std::vector<int16_t> out;
    for (int i = 0; i < n; ++i) {
        uint64_t target = rt_cycles() + 768;
        while (rt_cycles() < target) rt_safe_point();
    }
    int16_t buf[8192 * 2];
    size_t got;
    while ((got = rt_audio_read(buf, 8192)) > 0) out.insert(out.end(), buf, buf + got * 2);
    return out;
}

void voice_setup(int v, uint32_t start, uint16_t pitch, uint16_t adsr1, uint16_t adsr2) {
    uint32_t o = uint32_t(v) * 0x10;
    w16(o + 0x0, 0x3FFF);
    w16(o + 0x2, 0x3FFF);
    w16(o + 0x4, pitch);
    w16(o + 0x6, uint16_t(start / 8));
    w16(o + 0x8, adsr1);
    w16(o + 0xA, adsr2);
}
void key_on(int v) { w16(v < 16 ? 0x188 : 0x18A, uint16_t(1u << (v & 15))); }
void key_off(int v) { w16(v < 16 ? 0x18C : 0x18E, uint16_t(1u << (v & 15))); }
}  // namespace

TEST(adpcm_decodes_filters_and_shifts) {
    // Filter 0: nibble << 12 >> shift. Filter 1: + old * 60 / 64.
    uint8_t b[16] = {};
    b[0] = 0x0C;  // shift 12, filter 0
    b[2] = 0x71;  // samples 1, 7
    b[3] = 0x08;  // -8, 0
    int16_t hist[2] = {0, 0};
    int16_t out[28];
    spu_adpcm_decode(b, hist, out);
    CHECK_EQ(int(out[0]), 1);
    CHECK_EQ(int(out[1]), 7);
    CHECK_EQ(int(out[2]), -8);
    CHECK_EQ(int(out[3]), 0);
    b[0] = 0x10 | 0x00;  // filter 1, shift 0: nibble 1 -> 4096
    std::memset(b + 2, 0, 14);
    b[2] = 0x01;
    hist[0] = hist[1] = 0;
    spu_adpcm_decode(b, hist, out);
    CHECK_EQ(int(out[0]), 4096);
    CHECK_EQ(int(out[1]), (4096 * 60 + 32) >> 6);
    // Shifts 13-15 behave as 9.
    b[0] = 0x0D;
    hist[0] = hist[1] = 0;
    spu_adpcm_decode(b, hist, out);
    CHECK_EQ(int(out[0]), 4096 >> 9);
    // Results clamp to 16 bits.
    b[0] = 0x40;  // filter 4, shift 0
    b[2] = 0x07;
    hist[0] = 32000;
    hist[1] = 0;
    spu_adpcm_decode(b, hist, out);
    CHECK_EQ(int(out[0]), 32767);
}

TEST(envelope_rates_follow_the_formula) {
    // Linear increase, rate 0x28: shift 10, step 7 << 1 = 14 every sample.
    SpuEnvelopeStep s = spu_envelope_step(0x28, 0, 0, 0);
    CHECK_EQ(s.cycles, 1);
    CHECK_EQ(s.step, 14);
    // Rate 0x30: shift 12 -> every 2 samples, step 7.
    s = spu_envelope_step(0x30, 0, 0, 0);
    CHECK_EQ(s.cycles, 2);
    CHECK_EQ(s.step, 7);
    // Exponential increase above 0x6000 waits 4 times longer.
    s = spu_envelope_step(0x30, 0, 1, 0x6001);
    CHECK_EQ(s.cycles, 8);
    // Exponential decrease scales the step by the level.
    s = spu_envelope_step(0x28, 1, 1, 0x4000);
    CHECK_EQ(s.step, -16 * 0x4000 >> 15);
}

TEST(transfer_port_and_dma_reach_sound_ram) {
    start();
    upload(0x2000, {0x1111, 0x2222, 0x3333});
    CHECK_EQ(int(spu_ram_read16(0x2000)), 0x1111);
    CHECK_EQ(int(spu_ram_read16(0x2004)), 0x3333);
    // DMA write then DMA read back into another RAM area.
    for (int i = 0; i < 16; ++i) mem_write32(0x80030000 + i * 4, 0xA0000000u + uint32_t(i));
    w16(0x1A6, 0x3000 / 8);
    w16(0x1AA, uint16_t((r16(0x1AA) & ~0x30) | 0x20));  // DMA write
    mem_write32(D4_MADR, 0x80030000);
    mem_write32(D4_BCR, 0x00010010);
    mem_write32(D4_CHCR, 0x01000201);
    CHECK_EQ(int(spu_ram_read16(0x3000)), 0x0000);
    CHECK_EQ(int(spu_ram_read16(0x3002)), 0xA000);
    CHECK_EQ(int(spu_ram_read16(0x303C)), 0x000F);
    w16(0x1A6, 0x3000 / 8);
    w16(0x1AA, uint16_t((r16(0x1AA) & ~0x30) | 0x30));  // DMA read
    mem_write32(D4_MADR, 0x80040000);
    mem_write32(D4_BCR, 0x00010010);
    mem_write32(D4_CHCR, 0x01000200);
    CHECK_EQ(mem_read32(0x80040000), 0xA0000000u);
    CHECK_EQ(mem_read32(0x8004003C), 0xA000000Fu);
    CHECK_EQ(int(r16(0x1AE) & 0x3F), 0x30);  // status mirrors the mode
}

TEST(voice_plays_and_sets_end_flag) {
    start();
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = 7;  // a constant positive level
    auto b = block(4, 0, n);                // no flags: plays once
    auto e = block(4, 1, n);                // end, no repeat: the voice stops
    std::vector<uint16_t> data = b;
    data.insert(data.end(), e.begin(), e.end());
    upload(0x1000, data);
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0x0000);  // fastest attack
    key_on(0);
    auto out = run(20);
    int peak = 0;
    for (size_t i = 0; i < out.size(); i += 2) peak = std::max(peak, int(out[i]));
    CHECK(peak > 1000);
    CHECK_EQ(int(r16(0x19C) & 1), 0);
    out = run(60);  // past both blocks
    CHECK_EQ(int(r16(0x19C) & 1), 1);
    int tail = 0;
    for (size_t i = out.size() - 20; i < out.size(); ++i) tail = std::max(tail, std::abs(int(out[i])));
    CHECK_EQ(tail, 0);
}

TEST(a_voice_can_play_a_sound_from_outside_the_chip) {
    start();
    int quiet[28] = {}, loud[28];
    for (int& n : loud) n = 7;
    std::vector<uint16_t> data = block(12, 4, quiet), second = block(0, 3, loud);
    data.insert(data.end(), second.begin(), second.end());
    upload(0x1000, data);
    std::vector<int16_t> own(3000);
    for (size_t i = 0; i < own.size(); ++i) own[i] = i < 1500 ? 0 : 8000;  // goes round from there on
    const auto level = [&](int from, int n) {
        const std::vector<int16_t> out = run(n);
        int most = 0;
        for (size_t i = size_t(from) * 2; i < out.size(); i += 2) most = std::max(most, std::abs(int(out[i])));
        return most;
    };
    spu_own_sound(3, own.data(), 3000, 1500, 0x20000, nullptr);
    spu_play_own(3);
    voice_setup(0, 0x1000, 0x800, 0x000F, 0x0000);  // twice the pitch: one sample at a time
    spu_play_own(-1);
    key_on(0);
    CHECK(level(0, 150) == 0);  // still in the quiet start, where the chip's own is loud
    const int plays = level(200, 5000);
    CHECK(plays > 1000 && plays < 8000);
    const std::vector<int16_t> later = run(500);  // no gap where it goes round
    for (size_t i = 0; i < later.size(); i += 2) CHECK(std::abs(later[i] - plays) < 40);
    key_off(0);
    CHECK(run(3000).back() == 0);

    // One with a tag plays instead of the sound that has it.
    const uint8_t tag[12] = {0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77};
    std::vector<int16_t> silent(1000);
    spu_own_sound(5, silent.data(), 1000, 0, 0x10000, tag);
    voice_setup(1, 0x1000, 0x1000, 0x000F, 0x0000);
    key_on(1);
    CHECK(level(0, 500) < 3);
    spu_forget_own();
    voice_setup(1, 0x1000, 0x1000, 0x000F, 0x0000);
    key_on(1);
    CHECK(level(0, 500) > 1000);
}

TEST(looping_voice_keeps_playing_and_key_off_releases) {
    start();
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = 5;
    auto b = block(4, 4 | 2 | 1, n);  // loop start, repeat, end: loops forever
    upload(0x1000, b);
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0x000A);  // release rate 10 << 2
    key_on(0);
    auto out = run(400);
    CHECK(std::abs(int(out[out.size() - 2])) > 500);
    CHECK_EQ(int(r16(0x19C) & 1), 1);  // passed the end flag
    key_off(0);
    out = run(3000);
    CHECK_EQ(int(out[out.size() - 2]), 0);
    CHECK_EQ(int(r16(0xC)), 0);  // envelope level read back
}

TEST(sound_ram_interrupt_on_address) {
    start();
    int n[28] = {};
    auto b = block(0, 4 | 2 | 1, n);
    upload(0x5000, b);
    mem_write32(0x1F801074, 1u << 9);  // unmask IRQ 9
    w16(0x1A4, 0x5000 / 8);
    w16(0x1AA, uint16_t(r16(0x1AA) | 0x40));
    voice_setup(2, 0x5000, 0x1000, 0x00FF, 0);
    key_on(2);
    run(4);
    CHECK_EQ(int(r16(0x1AE) & 0x40), 0x40);
    CHECK((mem_read32(0x1F801070) & (1u << 9)) != 0);
    w16(0x1AA, uint16_t(r16(0x1AA) & ~0x40));  // acknowledge
    CHECK_EQ(int(r16(0x1AE) & 0x40), 0);
}

// The interrupt address counts in 8-byte steps; a block is 16 bytes long.
TEST(sound_ram_interrupt_in_the_second_half_of_a_block) {
    start();
    int n[28] = {};
    upload(0x5000, block(0, 4 | 2 | 1, n));
    w16(0x1A4, 0x5008 / 8);
    w16(0x1AA, uint16_t(r16(0x1AA) | 0x40));
    voice_setup(2, 0x5000, 0x1000, 0x00FF, 0);
    key_on(2);
    run(4);
    CHECK_EQ(int(r16(0x1AE) & 0x40), 0x40);
}

// There are 24 voices; the key-on register has room for 32.
TEST(starting_voices_that_do_not_exist_changes_nothing) {
    start();
    w16(0x182, 0x1234);
    w16(0x1A2, 0x4000);
    w16(0x18A, 0xFF00);
    run(4);
    CHECK_EQ(int(r16(0x182)), 0x1234);
    CHECK_EQ(int(r16(0x1A2)), 0x4000);
    CHECK_EQ(int(r16(0x19E) & 0xFF00), 0);
}

TEST(noise_voice_outputs_noise) {
    start();
    int n[28] = {};
    upload(0x1000, block(0, 4 | 2 | 1, n));  // silent loop
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0);
    w16(0x1AA, uint16_t((r16(0x1AA) & 0xC0FF) | (0x3F << 8)));  // fastest noise clock
    w16(0x194, 1);  // voice 0 plays noise
    key_on(0);
    auto out = run(200);
    int changes = 0;
    for (size_t i = 2; i < out.size(); i += 2) changes += out[i] != out[i - 2];
    CHECK(changes > 50);
}

TEST(cd_audio_is_mixed_at_cd_volume) {
    start();
    w16(0x1AA, uint16_t(r16(0x1AA) | 1));  // CD audio on
    w16(0x1B0, 0x7FFF);
    w16(0x1B2, 0x7FFF);
    uint8_t sector[2352];
    for (int i = 0; i < 588; ++i) {
        int16_t l = 8000, r = -8000;
        std::memcpy(sector + i * 4, &l, 2);
        std::memcpy(sector + i * 4 + 2, &r, 2);
    }
    spu_cd_cdda(sector);
    auto out = run(100);
    CHECK(out[100] > 3000);
    CHECK(out[101] < -3000);
}

// The mute and on/off bits are for the chip's voices; disc sound ignores them.
// The player's own music and effects volumes: disc audio and the chip's
// voices, set apart. They change only what is heard.
static int cd_level(int music, int effects) {
    start();
    rt_audio_mix(music, effects);
    w16(0x1AA, uint16_t(r16(0x1AA) | 1));
    w16(0x1B0, 0x7FFF);
    w16(0x1B2, 0x7FFF);
    uint8_t sector[2352];
    for (int i = 0; i < 1176; ++i) {
        int16_t v = 8000;
        std::memcpy(sector + i * 2, &v, 2);
    }
    spu_cd_cdda(sector);
    auto out = run(100);
    rt_audio_mix(100, 100);
    return out[100];
}

static int voice_peak(int music, int effects) {
    start();
    rt_audio_mix(music, effects);
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = 7;
    auto b = block(4, 4 | 2 | 1, n);  // loops
    upload(0x1000, b);
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0x0000);
    key_on(0);
    auto out = run(40);
    rt_audio_mix(100, 100);
    int peak = 0;
    for (size_t i = 0; i < out.size(); i += 2) peak = std::max(peak, std::abs(int(out[i])));
    return peak;
}

TEST(music_volume_turns_down_only_the_disc_audio) {
    const int full = cd_level(100, 100);
    CHECK(full > 3000);
    CHECK_EQ(cd_level(0, 100), 0);
    const int half = cd_level(50, 100);
    CHECK(std::abs(half - full / 2) <= 2);
    CHECK_EQ(cd_level(100, 0), full);  // effects volume leaves it alone
}

TEST(effects_volume_turns_down_only_the_voices) {
    const int full = voice_peak(100, 100);
    CHECK(full > 1000);
    CHECK_EQ(voice_peak(100, 0), 0);
    CHECK(std::abs(voice_peak(100, 50) - full / 2) <= 2);
    CHECK_EQ(voice_peak(0, 100), full);  // music volume leaves it alone
}

TEST(cd_audio_plays_while_the_voices_are_muted_or_off) {
    for (uint16_t cnt : {uint16_t(0x8001), uint16_t(0x4001), uint16_t(0x0001)}) {
        start();
        w16(0x1AA, cnt);
        w16(0x1B0, 0x7FFF);
        w16(0x1B2, 0x7FFF);
        uint8_t sector[2352];
        for (int i = 0; i < 1176; ++i) {
            int16_t v = 8000;
            std::memcpy(sector + i * 2, &v, 2);
        }
        spu_cd_cdda(sector);
        auto out = run(100);
        CHECK(out[100] > 3000);
    }
    // and the voices do stop
    start();
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = 5;
    upload(0x1000, block(0, 4 | 2 | 1, n));
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0);
    key_on(0);
    run(100);
    w16(0x1AA, 0x8001);
    auto out = run(100);
    CHECK_EQ(int(out[150]), 0);
}

// A loop address set while a voice plays wins over the loop marks in the
// sound data, until the voice is started again.
TEST(a_loop_address_set_while_playing_is_kept) {
    start();
    int hi[28], lo[28];
    for (int i = 0; i < 28; ++i) hi[i] = 6, lo[i] = 0;
    upload(0x1000, block(0, 4, hi));          // loop start mark
    upload(0x1010, block(0, 0, hi));
    upload(0x1020, block(0, 4 | 2 | 1, hi));  // another mark, and the end
    upload(0x2000, block(0, 4 | 2 | 1, lo));  // silence, looping
    voice_setup(0, 0x1000, 0x0800, 0x00FF, 0);
    key_on(0);
    run(30);                // in the second block
    w16(0xE, 0x2000 / 8);
    auto out = run(400);
    CHECK_EQ(int(out[out.size() - 2]), 0);
}

// Sectors reach the chip at the disc's pace, give or take a moment. That must
// not leave single silent samples between them, which sound like a buzz.
TEST(cd_music_has_no_holes_between_sectors) {
    start();
    w16(0x1AA, uint16_t(r16(0x1AA) | 1));
    w16(0x1B0, 0x7FFF);
    w16(0x1B2, 0x7FFF);
    uint8_t sector[2352];
    std::memset(sector, 0x20, sizeof(sector));
    std::vector<int16_t> out;
    int16_t buf[4096 * 2];
    const uint64_t t0 = rt_cycles();
    for (uint64_t k = 0; k < 60; ++k) {
        const uint64_t due = t0 + k * 588 * 768 + (k % 3) * 900;
        while (rt_cycles() < due) rt_safe_point();
        spu_cd_cdda(sector);
        size_t got;
        while ((got = rt_audio_read(buf, 4096)) > 0) out.insert(out.end(), buf, buf + got * 2);
    }
    int holes = 0;
    for (size_t i = 200; i < out.size(); i += 2) holes += out[i] == 0;
    CHECK_EQ(holes, 0);
}

// Stopping or moving the drive drops the sound it had still to play.
TEST(stopping_the_drive_drops_waiting_sound) {
    start();
    w16(0x1AA, uint16_t(r16(0x1AA) | 1));
    w16(0x1B0, 0x7FFF);
    w16(0x1B2, 0x7FFF);
    uint8_t sector[2352];
    std::memset(sector, 0x20, sizeof(sector));
    for (int i = 0; i < 10; ++i) spu_cd_cdda(sector);
    run(100);
    spu_cd_flush();
    auto out = run(100);
    CHECK_EQ(int(out[100]), 0);
}

TEST(xa_adpcm_sector_decodes_to_44100) {
    start();
    w16(0x1AA, uint16_t(r16(0x1AA) | 1));
    w16(0x1B0, 0x7FFF);
    w16(0x1B2, 0x7FFF);
    // Mono 37 800 Hz, 4-bit: every unit filter 0 shift 0, nibble 2 -> 0x2000.
    uint8_t sector[2352] = {};
    sector[15] = 2;
    sector[18] = sector[22] = 0x64;
    sector[19] = sector[23] = 0x00;
    for (int g = 0; g < 18; ++g) {
        uint8_t* p = sector + 24 + g * 128;
        for (int h = 0; h < 16; ++h) p[h] = 0x00;
        std::memset(p + 16, 0x22, 112);
    }
    int frames = spu_cd_xa(sector);
    CHECK_EQ(frames, 18 * 8 * 28 * 44100 / 37800);
    auto out = run(200);
    CHECK(out[300] > 3000);
    CHECK_EQ(out[300], out[301]);  // mono plays on both sides
}

// Loud sound must not wrap round inside the reverb, which would crackle.
TEST(reverb_saturates_instead_of_wrapping) {
    start();
    w16(0x1A2, 0xE000);  // work area at 0x70000
    upload(0x70000, std::vector<uint16_t>(2048, 0x8000));
    upload(0x72000, std::vector<uint16_t>(2048, 0x7FFF));
    w16(0x1C4, 0x7FFF);  // vIIR
    w16(0x1CE, 0x7FFF);  // vWALL
    w16(0x1D4, 0x0100);  // mLSAME at +0x800
    w16(0x1E0, 0x0400);  // dLSAME at +0x2000
    w16(0x1FC, 0x7FFF);  // vLIN
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = 7;
    upload(0x1000, block(0, 4 | 2 | 1, n));
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0);
    w16(0x198, 1);
    key_on(0);
    run(200);
    w16(0x1AA, uint16_t(r16(0x1AA) | 0x80));  // from here the reverb writes
    run(8);
    int wrapped = 0, written = 0;
    for (uint32_t a = 0x70800; a < 0x70C00; a += 2) {
        int v = int16_t(spu_ram_read16(a));
        if (v == -32768) continue;
        ++written;
        wrapped += v < 0;
    }
    CHECK(written >= 3);
    CHECK_EQ(wrapped, 0);
}

// The reverb runs at half the output rate; its sound is filtered back up, not
// held for two samples each (which adds a harsh edge).
TEST(reverb_output_is_smooth) {
    start();
    w16(0x180, 0);  // reverb alone
    w16(0x182, 0);
    w16(0x1AA, uint16_t(r16(0x1AA) | 0x80));
    w16(0x184, 0x7FFF);
    w16(0x1A2, 0xE000);
    w16(0x1C4, 0x7FFF);  // vIIR
    w16(0x1C6, 0x7FFF);  // vCOMB1
    w16(0x1D4, 0x0010);  // mLSAME
    w16(0x1D8, 0x0010);  // mLCOMB1
    w16(0x1F0, 0x0030);
    w16(0x1F4, 0x0050);
    w16(0x1FC, 0x7FFF);
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = int(std::lround(5 * std::sin(i * 2 * 3.14159265 / 28)));
    upload(0x1000, block(1, 4 | 2 | 1, n));
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0);
    w16(0x198, 1);
    key_on(0);
    auto out = run(600);
    int held[2] = {}, peak = 0;
    for (size_t i = 400; i + 1 < out.size() / 2; ++i) {
        peak = std::max(peak, std::abs(int(out[i * 2])));
        held[i & 1] += out[i * 2] == out[i * 2 + 2];
    }
    CHECK(peak > 2000);
    CHECK(held[0] < 40);
    CHECK(held[1] < 40);
}

TEST(reverb_returns_a_delayed_copy) {
    start();
    // A minimal reverb: input -> same-side reflection -> comb 1 -> output.
    w16(0x1AA, uint16_t(r16(0x1AA) | 0x80));  // reverb on
    w16(0x184, 0x7FFF);  // reverb output volume
    w16(0x186, 0x7FFF);
    w16(0x1A2, 0x8000 / 8);  // work area at 0x8000
    w16(0x1C4, 0x7FFF);      // vIIR
    w16(0x1C6, 0x7FFF);      // vCOMB1
    w16(0x1D4, 0x0010);      // mLSAME
    w16(0x1D6, 0x0020);      // mRSAME
    w16(0x1D8, 0x0010);      // mLCOMB1 reads where mLSAME writes
    w16(0x1DA, 0x0020);      // mRCOMB1
    w16(0x1F0, 0x0030);      // mLAPF1
    w16(0x1F2, 0x0040);      // mRAPF1
    w16(0x1F4, 0x0050);      // mLAPF2
    w16(0x1F6, 0x0060);      // mRAPF2
    w16(0x1FC, 0x7FFF);      // vLIN
    w16(0x1FE, 0x7FFF);      // vRIN
    int n[28];
    for (int i = 0; i < 28; ++i) n[i] = 4;
    upload(0x1000, block(2, 4 | 2 | 1, n));
    voice_setup(0, 0x1000, 0x1000, 0x00FF, 0);
    w16(0x0, 0x2000);  // the voice at half volume,
    w16(0x2, 0x2000);
    w16(0x198, 1);     // sent to the reverb too
    key_on(0);
    auto dry = run(300);
    w16(0x184, 0);
    w16(0x186, 0);
    auto off = run(300);
    // With reverb output on, the mix is louder than the dry voice alone.
    long sum_on = 0, sum_off = 0;
    for (size_t i = 200; i < dry.size(); i += 2) sum_on += std::abs(int(dry[i]));
    for (size_t i = 200; i < off.size(); i += 2) sum_off += std::abs(int(off[i]));
    CHECK(sum_on > sum_off + sum_off / 4);
}

int main() { return run_all_tests(); }
