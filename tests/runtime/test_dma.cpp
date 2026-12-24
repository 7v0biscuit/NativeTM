#include <vector>
#include "../testing.h"
#include "backend.h"
#include "gpu.h"
#include "psx_io.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
const uint32_t D2_MADR = 0x1F8010A0, D2_BCR = 0x1F8010A4, D2_CHCR = 0x1F8010A8;
const uint32_t D6_MADR = 0x1F8010E0, D6_BCR = 0x1F8010E4, D6_CHCR = 0x1F8010E8;
const uint32_t DICR = 0x1F8010F4, I_STAT = 0x1F801070, GP0 = 0x1F801810;

void start() {
    mem_reset();
    gpu_init(soft_renderer_create(gpu_vram()));
    mem_write32(GP0, 0xE4000000 | (511u << 10) | 1023u);
}
uint32_t ram32(uint32_t a) { return mem_read32(0x80000000 | a); }
void put32(uint32_t a, uint32_t v) { mem_write32(0x80000000 | a, v); }
uint32_t xy(int x, int y) { return (uint32_t(y) << 16) | uint32_t(x); }
uint16_t px(int x, int y) { return gpu_vram()[y * 1024 + x]; }
}  // namespace

TEST(ordering_table_clear_builds_reverse_list) {
    start();
    mem_write32(D6_MADR, 0x80100010);
    mem_write32(D6_BCR, 4);
    mem_write32(D6_CHCR, 0x11000002);
    CHECK_EQ(ram32(0x100010), 0x0010000Cu);
    CHECK_EQ(ram32(0x10000C), 0x00100008u);
    CHECK_EQ(ram32(0x100008), 0x00100004u);
    CHECK_EQ(ram32(0x100004), 0x00FFFFFFu);
    CHECK_EQ(mem_read32(D6_CHCR) & (1u << 24), 0u);
}

TEST(linked_list_feeds_gp0) {
    start();
    // Packet 1 at 0x2000 -> packet 2 at 0x3000 -> end.
    put32(0x2000, (3u << 24) | 0x3000);
    put32(0x2004, 0x020000FF);
    put32(0x2008, xy(0, 0));
    put32(0x200C, xy(16, 2));
    put32(0x3000, (3u << 24) | 0xFFFFFF);
    put32(0x3004, 0x02FF0000);
    put32(0x3008, xy(32, 0));
    put32(0x300C, xy(16, 2));
    mem_write32(D2_MADR, 0x2000);
    mem_write32(D2_BCR, 0);
    mem_write32(D2_CHCR, 0x01000401);
    CHECK_EQ(int(px(5, 1)), 0x001F);
    CHECK_EQ(int(px(40, 1)), 0x7C00);
    CHECK_EQ(mem_read32(D2_CHCR) & (1u << 24), 0u);
}

TEST(linked_list_can_run_through_extra_memory) {
    start();
    mem_use_extra(1);
    put32(0x2000, 0x300000);  // empty, on to the extra memory
    put32(0x300000, (3u << 24) | 0xFFFFFF);
    put32(0x300004, 0x020000FF);
    put32(0x300008, xy(0, 0));
    put32(0x30000C, xy(16, 2));
    mem_write32(D2_MADR, 0x2000);
    mem_write32(D2_BCR, 0);
    mem_write32(D2_CHCR, 0x01000401);
    CHECK_EQ(int(px(5, 1)), 0x001F);
    mem_use_extra(0);
}

TEST(block_upload_to_vram) {
    start();
    mem_write32(GP0, 0xA0000000);
    mem_write32(GP0, xy(10, 20));
    mem_write32(GP0, xy(2, 2));
    put32(0x4000, 0x22221111);
    put32(0x4004, 0x44443333);
    mem_write32(D2_MADR, 0x4000);
    mem_write32(D2_BCR, (2u << 16) | 1u);
    mem_write32(D2_CHCR, 0x01000201);
    CHECK_EQ(int(px(10, 20)), 0x1111);
    CHECK_EQ(int(px(11, 21)), 0x4444);
    // And back again: VRAM -> RAM.
    mem_write32(GP0, 0xC0000000);
    mem_write32(GP0, xy(10, 20));
    mem_write32(GP0, xy(2, 2));
    mem_write32(D2_MADR, 0x5000);
    mem_write32(D2_BCR, (1u << 16) | 2u);
    mem_write32(D2_CHCR, 0x01000200);
    CHECK_EQ(ram32(0x5000), 0x22221111u);
    CHECK_EQ(ram32(0x5004), 0x44443333u);
}

TEST(dma_completion_sets_dicr_and_irq) {
    start();
    mem_write32(DICR, (1u << 23) | (1u << 22));  // master enable + channel 6
    mem_write32(D6_MADR, 0x80100010);
    mem_write32(D6_BCR, 2);
    mem_write32(D6_CHCR, 0x11000002);
    uint32_t d = mem_read32(DICR);
    CHECK((d & (1u << 30)) != 0);
    CHECK((d & (1u << 31)) != 0);
    CHECK((mem_read32(I_STAT) & 8u) != 0);
    mem_write32(DICR, (1u << 23) | (1u << 22) | (1u << 30));  // acknowledge
    d = mem_read32(DICR);
    CHECK((d & (1u << 30)) == 0);
    CHECK((d & (1u << 31)) == 0);
    // A channel that is not enabled sets no flag.
    mem_write32(D2_MADR, 0x2000);
    put32(0x2000, 0xFFFFFF);
    mem_write32(D2_CHCR, 0x01000401);
    CHECK((mem_read32(DICR) & (1u << 26)) == 0);
}

TEST(a_sound_transfer_takes_its_time) {
    // Games start one and only then note that it is under way. Done any
    // sooner, its interrupt would come before the note, which then stays.
    start();
    timing_reset();
    static CPUContext ctx{};
    ctx.cop0[12] = 0x401;
    rt_set_context(&ctx);
    mem_write32(0x1F801074, 1u << IRQ_DMA);
    mem_write32(0x1F8010F4, (1u << 23) | (1u << 20));
    mem_write32(0x1F8010C0, 0x1000);
    mem_write32(0x1F8010C4, (0x40u << 16) | 0x10);  // 1024 words, 4 cycles each
    mem_write32(0x1F8010C8, 0x01000201);
    const uint64_t begun = rt_cycles();
    CHECK(mem_read32(0x1F8010C8) & (1u << 24));
    CHECK_EQ(irq_pending(), 0u);
    rt_safe_point();
    CHECK(mem_read32(0x1F8010C8) & (1u << 24));
    CHECK_EQ(mem_read32(0x1F8010F4) >> 24, 0u);
    for (int k = 0; k < 8 && (mem_read32(0x1F8010C8) & (1u << 24)); ++k) rt_safe_point();
    CHECK(!(mem_read32(0x1F8010C8) & (1u << 24)));
    CHECK(mem_read32(0x1F8010F4) & (1u << 28));
    CHECK(rt_cycles() - begun >= 4096 && rt_cycles() - begun <= 12000);

    // Another one started meanwhile does not lose the first one's end.
    mem_write32(0x1F8010F4, (1u << 23) | (1u << 20) | (1u << 28));
    mem_write32(0x1F8010C8, 0x01000201);
    mem_write32(0x1F8010C8, 0x01000201);
    CHECK(mem_read32(0x1F8010F4) & (1u << 28));
    CHECK(mem_read32(0x1F8010C8) & (1u << 24));
}

TEST(byte_writes_to_dicr_change_only_their_byte) {
    start();
    mem_write32(DICR, (1u << 23) | (1u << 22) | (1u << 19));  // master + channels 6 and 3
    mem_write32(D6_MADR, 0x80100010);
    mem_write32(D6_BCR, 2);
    mem_write32(D6_CHCR, 0x11000002);
    CHECK((mem_read32(DICR) & (1u << 30)) != 0);
    // Acknowledge channel 6 with a byte write to the flag byte, as libraries do.
    mem_write8(DICR + 3, 0x40);
    uint32_t d = mem_read32(DICR);
    CHECK((d & (1u << 30)) == 0);        // flag acknowledged
    CHECK((d & (1u << 23)) != 0);        // master enable kept
    CHECK((d & (1u << 22)) != 0);        // channel enables kept
    CHECK((d & (1u << 19)) != 0);
    // A halfword write to the upper half sets enables without acknowledging.
    mem_write32(D6_CHCR, 0x11000002);
    mem_write16(DICR + 2, 0x0090);       // master + channel 4 enable
    d = mem_read32(DICR);
    CHECK((d & (1u << 30)) != 0);        // channel 6's flag untouched
    CHECK((d & (1u << 20)) != 0);
}

TEST(byte_and_halfword_reads_return_their_own_bytes) {
    start();
    mem_write32(DICR, (1u << 23) | (1u << 19) | (1u << 16));  // master + channels 3 and 0
    CHECK_EQ(uint32_t(mem_read8(DICR + 2)), 0x89u);
    CHECK_EQ(uint32_t(mem_read16(DICR + 2)), 0x0089u);
    mem_write32(D6_BCR, 0x12345678);
    CHECK_EQ(uint32_t(mem_read8(D6_BCR + 1)), 0x56u);
    CHECK_EQ(uint32_t(mem_read16(D6_BCR + 2)), 0x1234u);
}

TEST(byte_write_to_chcr_starts_the_channel) {
    start();
    mem_write32(D6_MADR, 0x80100010);
    mem_write32(D6_BCR, 2);
    mem_write16(D6_CHCR, 0x0002);
    mem_write8(D6_CHCR + 3, 0x11);
    CHECK_EQ(ram32(0x100010), 0x10000Cu);
}

TEST(looping_linked_list_stops) {
    start();
    put32(0x2000, 0x002000);  // points at itself, no words
    mem_write32(D2_MADR, 0x2000);
    mem_write32(D2_CHCR, 0x01000401);
    CHECK_EQ(mem_read32(D2_CHCR) & (1u << 24), 0u);
}

namespace {
std::vector<uint32_t> seen_addrs;
int record_lookup(uint32_t addr, uint32_t, int32_t*, int32_t*) {
    seen_addrs.push_back(addr);
    return 0;
}
}  // namespace

TEST(linked_list_passes_word_addresses_to_gpu) {
    start();
    seen_addrs.clear();
    gpu_set_precise_lookup(record_lookup);
    put32(0x2000, (4u << 24) | 0xFFFFFF);
    put32(0x2004, 0x20FFFFFF);
    put32(0x2008, xy(10, 10));
    put32(0x200C, xy(30, 10));
    put32(0x2010, xy(10, 30));
    mem_write32(D2_MADR, 0x80002000);
    mem_write32(D2_BCR, 0);
    mem_write32(D2_CHCR, 0x01000401);
    gpu_set_precise_lookup(nullptr);
    CHECK_EQ(seen_addrs.size(), size_t(3));
    if (seen_addrs.size() == 3) {
        CHECK_EQ(seen_addrs[0], 0x2008u);
        CHECK_EQ(seen_addrs[2], 0x2010u);
    }
}

int main() { return run_all_tests(); }
