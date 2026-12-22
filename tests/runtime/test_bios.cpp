// BIOS C library functions: strings, memory, random numbers and the heap.
#include <cstring>
#include <string>

#include "../testing.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
CPUContext ctx;
void start() {
    mem_reset();
    ctx = CPUContext{};
    ctx.r[29] = 0x801FFF00;
    rt_set_context(&ctx);
}
uint32_t call(uint32_t table, uint32_t fn, uint32_t x = 0, uint32_t y = 0, uint32_t z = 0) {
    ctx.r[9] = fn;
    ctx.r[4] = x;
    ctx.r[5] = y;
    ctx.r[6] = z;
    rt_bios_call(&ctx, table);
    return ctx.r[2];
}
uint32_t a0(uint32_t fn, uint32_t x = 0, uint32_t y = 0, uint32_t z = 0) {
    ctx.r[9] = fn;
    ctx.r[4] = x;
    ctx.r[5] = y;
    ctx.r[6] = z;
    rt_bios_call(&ctx, 0xA0);
    return ctx.r[2];
}
void put(uint32_t addr, const char* s) {
    for (size_t i = 0; i <= std::strlen(s); ++i) mem_write8(addr + uint32_t(i), uint8_t(s[i]));
}
std::string get(uint32_t addr) {
    std::string s;
    for (uint8_t c; (c = mem_read8(addr + uint32_t(s.size()))) != 0;) s += char(c);
    return s;
}
const uint32_t S1 = 0x80100000, S2 = 0x80100100;
}  // namespace

TEST(string_functions) {
    start();
    put(S1, "Sweet");
    put(S2, "Tooth");
    CHECK_EQ(a0(0x15, S1, S2), S1);  // strcat
    CHECK_EQ(get(S1), std::string("SweetTooth"));
    CHECK(int(a0(0x18, S1, S2, 3)) < 0);  // strncmp "Swe" vs "Too"
    CHECK_EQ(a0(0x18, S1 + 5, S2, 5), 0u);
    CHECK_EQ(a0(0x1E, S1, 'T'), S1 + 5);  // strchr
    CHECK_EQ(a0(0x1F, S1, 'e'), S1 + 3);  // strrchr
    CHECK_EQ(a0(0x1E, S1, 'z'), 0u);
    CHECK_EQ(a0(0x1A, S2, S1, 3), S2);    // strncpy
    CHECK_EQ(get(S2), std::string("Sweth"));
    CHECK_EQ(a0(0x25, 'a'), uint32_t('A'));  // toupper
    CHECK_EQ(a0(0x26, 'Q'), uint32_t('q'));  // tolower
    CHECK_EQ(a0(0x0E, uint32_t(-7)), 7u);    // abs
}

TEST(memory_functions) {
    start();
    put(S1, "abcdef");
    a0(0x2C, S1 + 2, S1, 4);  // memmove, overlapping
    CHECK_EQ(get(S1), std::string("ababcd"));
    CHECK(int(a0(0x2D, S1, S2, 3)) != 0);  // memcmp
    a0(0x29, S1, S2, 7);                    // bcopy(src, dst, n)
    CHECK_EQ(a0(0x2D, S1, S2, 7), 0u);
    CHECK_EQ(a0(0x2E, S1, 'c', 6), S1 + 4);  // memchr
    a0(0x44);                                // FlushCache: no-op
}

TEST(rand_is_the_bios_generator) {
    start();
    a0(0x30, 1);  // srand(1)
    uint32_t x = 1;
    for (int i = 0; i < 5; ++i) {
        x = x * 0x41C64E6Du + 0x3039u;
        CHECK_EQ(a0(0x2F), (x >> 16) & 0x7FFFu);
    }
}

TEST(heap_allocates_frees_and_reuses) {
    start();
    const uint32_t heap = 0x80180000;
    a0(0x39, heap, 0x1000);  // InitHeap
    uint32_t p = a0(0x33, 100);
    uint32_t q = a0(0x33, 200);
    CHECK(p >= heap && p + 100 <= heap + 0x1000);
    CHECK(q >= p + 100 && q + 200 <= heap + 0x1000);
    CHECK_EQ(p & 3u, 0u);
    CHECK_EQ(a0(0x33, 0x2000), 0u);  // too big
    a0(0x34, p);                     // free
    CHECK_EQ(a0(0x33, 64), p);       // the freed space is reused
    a0(0x34, q);
    a0(0x34, p);
    // Everything free and merged again: one block nearly the whole heap.
    uint32_t big = a0(0x33, 0x0F00);
    CHECK(big != 0u);
    a0(0x34, big);
    // calloc zeroes; realloc keeps the contents.
    for (uint32_t i = 0; i < 64; ++i) mem_write8(heap + i + 16, 0xAA);
    uint32_t c = a0(0x37, 4, 8);
    for (uint32_t i = 0; i < 32; ++i) CHECK_EQ(int(mem_read8(c + i)), 0);
    put(c, "keep");
    uint32_t r = a0(0x38, c, 400);
    CHECK(r != 0u);
    CHECK_EQ(get(r), std::string("keep"));
}

TEST(kernel_tables_and_no_op_calls) {
    start();
    CHECK_EQ(call(0xB0, 0x56), 0x674u);  // GetC0Table
    CHECK_EQ(call(0xB0, 0x57), 0x874u);  // GetB0Table
    // The game may patch the tables: they're ordinary kernel RAM.
    mem_write32(call(0xB0, 0x56) + 6 * 4, 0x12345678);
    CHECK_EQ(mem_read32(0x674 + 24), 0x12345678u);
    call(0xB0, 0x5B, 0);  // ChangeClearPad
    call(0xA0, 0x72);     // CdRemove
}

TEST(write_to_stdout_returns_the_length) {
    start();
    put(S1, "hello");
    CHECK_EQ(call(0xB0, 0x35, 1, S1, 5), 5u);  // write(1, buf, 5)
}

TEST(outdated_pad_start_writes_inverted_buttons_each_frame) {
    start();
    const uint32_t dest = 0x80060000;
    RtPad pad{1, RT_PAD_CROSS | RT_PAD_START, 0x80, 0x80, 0x80, 0x80};
    rt_set_pad(0, &pad);
    mem_write32(dest, 0);
    call(0xB0, 0x15, 0x20000001, dest);  // OutdatedPadInitAndStart
    uint64_t end = rt_cycles() + 564480 + 4000;
    while (rt_cycles() < end) rt_safe_point();
    // The old library's layout has the packet's two button bytes swapped:
    // cross is 0x0040 and start 0x0800.
    CHECK_EQ(mem_read32(dest) & 0xFFFFu, uint32_t(~(0x0040u | 0x0800u) & 0xFFFF));
    CHECK_EQ(mem_read32(dest) >> 16, 0xFFFFu);  // nothing in port 2
    CHECK_EQ(call(0xB0, 0x16), mem_read32(dest));  // OutdatedPadGetButtons
}

TEST(files_on_devices_that_are_not_there_fail_cleanly) {
    // TM3 installs a serial debug console ("sio") and opens it. NativeTM has
    // no such device: installing reports failure, and opening it, or any
    // other file, returns -1 rather than a handle the game would then use.
    start();
    put(0x80100000, "sio:");
    CHECK_EQ(call(0xB0, 0x47, 0x80100100), 0u);           // AddDrv
    CHECK_EQ(call(0xB0, 0x32, 0x80100000, 2), 0xFFFFFFFFu);  // open
    CHECK_EQ(call(0xB0, 0x36, 5), 0xFFFFFFFFu);              // close, unknown handle
    CHECK_EQ(call(0xB0, 0x34, 5, 0x80100200, 16), 0xFFFFFFFFu);  // read
    CHECK_EQ(call(0xB0, 0x33, 5, 0, 0), 0xFFFFFFFFu);            // lseek
    CHECK_EQ(call(0xB0, 0x48, 0x80100000), 0u);           // DelDrv
}

TEST(setjmp_saves_the_callee_saved_registers_and_returns_zero) {
    start();
    ctx.r[31] = 0x80012345;
    ctx.r[29] = 0x801FFE00;
    ctx.r[30] = 0x801FFE40;
    for (int i = 0; i < 8; ++i) ctx.r[16 + i] = 0x1000u + uint32_t(i);
    ctx.r[28] = 0x8001F000;
    CHECK_EQ(a0(0x13, S1), 0u);
    CHECK_EQ(mem_read32(S1 + 0), 0x80012345u);   // ra
    CHECK_EQ(mem_read32(S1 + 4), 0x801FFE00u);   // sp
    CHECK_EQ(mem_read32(S1 + 8), 0x801FFE40u);   // fp
    for (int i = 0; i < 8; ++i) CHECK_EQ(mem_read32(S1 + 12 + 4 * uint32_t(i)), 0x1000u + uint32_t(i));
    CHECK_EQ(mem_read32(S1 + 44), 0x8001F000u);  // gp
}

int main() { return run_all_tests(); }
