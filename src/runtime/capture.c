#include <stdio.h>
#include <string.h>

#include "psx_runtime.h"

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0755)
#endif

#define RAM_SIZE 0x200000u
#define PAGE 0x1000u
#define MAX_BLOCK 0x100000u

static int page_filled(const uint8_t* ram, uint32_t page) {
    for (uint32_t i = 0; i < PAGE; ++i)
        if (ram[page + i]) return 1;
    return 0;
}

static int file_exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

int rt_capture_code(uint32_t target, const char* dir) {
    /* Main RAM through KUSEG, KSEG0 or KSEG1 (2 MB, mirrored four times). */
    uint32_t phys = target & 0x1FFFFFFFu;
    if (phys >= 4 * RAM_SIZE) return 1;
    phys &= RAM_SIZE - 1;
    const uint8_t* ram = mem_ram();
    uint32_t first = phys & ~(PAGE - 1), last = first + PAGE;
    if (!page_filled(ram, first)) return 1;
    /* Grow both ways a page at a time, so the code after the target (the rest
       of its overlay) is kept as well as the code before it. */
    for (int grew = 1; grew && last - first < MAX_BLOCK;) {
        grew = 0;
        if (last < RAM_SIZE && page_filled(ram, last)) last += PAGE, grew = 1;
        if (last - first < MAX_BLOCK && first > 0 && page_filled(ram, first - PAGE)) first -= PAGE, grew = 1;
    }

    make_dir(dir);
    char path[4096];
    snprintf(path, sizeof path, "%s/ovl_%08X.bin", dir, target);
    /* It wasn't among the code built so far, so a file of that name has other
       code that was once at the same place, like another level's. Both stay. */
    for (int n = 2; n <= 64 && file_exists(path); ++n) snprintf(path, sizeof path, "%s/ovl_%08X_%d.bin", dir, target, n);
    FILE* f = fopen(path, "wb");
    if (!f) return 1;
    uint8_t header[20];
    memcpy(header, "NTMOVL1", 8);
    put32(header + 8, target);
    put32(header + 12, 0x80000000u | first);
    put32(header + 16, last - first);
    int ok = fwrite(header, 1, sizeof header, f) == sizeof header &&
             fwrite(ram + first, 1, last - first, f) == last - first;
    ok = (fclose(f) == 0) && ok;
    return ok ? 0 : 1;
}
