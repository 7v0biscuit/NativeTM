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

int main() { return run_all_tests(); }
