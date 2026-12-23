#include <stdlib.h>
#include <string.h>

#include "psx_io.h"
#include "psx_runtime.h"

static uint8_t g_ram[PSX_EXTRA_RAM_SIZE];
static uint32_t g_ram_size = PSX_RAM_SIZE;
static uint8_t g_scratch[PSX_SCRATCH_SIZE];
static uint8_t g_imports[PSX_IMPORT_RAM_SIZE];
static int g_imports_on = 0;

void mem_reset(void) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_scratch, 0, sizeof(g_scratch));
    memset(g_imports, 0, sizeof(g_imports));
    io_reset();
}

uint8_t* mem_ram(void) { return g_ram; }
uint32_t mem_ram_size(void) { return g_ram_size; }
void mem_use_extra(int on) { g_ram_size = on ? PSX_EXTRA_RAM_SIZE : PSX_RAM_SIZE; }
void mem_use_imports(int on) { g_imports_on = on; }

uint8_t* mem_dma(uint32_t addr) {
    const uint32_t a = (addr & 0xFFFFFCu) - PSX_IMPORT_RAM_BASE;
    return g_imports_on && a < PSX_IMPORT_RAM_SIZE ? g_imports + a : g_ram + (addr & (g_ram_size - 4));
}

uint64_t rt_state_hash(void) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < g_ram_size; ++i) h = (h ^ g_ram[i]) * 0x100000001b3ull;
    for (size_t i = 0; i < sizeof(g_scratch); ++i) h = (h ^ g_scratch[i]) * 0x100000001b3ull;
    for (size_t i = 0; g_imports_on && i < sizeof(g_imports); ++i) h = (h ^ g_imports[i]) * 0x100000001b3ull;
    return h;
}

/* Returns a host pointer for plain memory, or NULL for I/O and unmapped space. */
static uint8_t* host_ptr(uint32_t addr, uint32_t* phys_out) {
    uint32_t phys = addr & 0x1FFFFFFFu;
    if (addr >= 0xFFFE0000u) phys = addr; /* cache control (KSEG2) */
    *phys_out = phys;
    if (phys < 0x00800000u) return g_ram + (phys & (g_ram_size - 1));
    if (g_imports_on && phys - PSX_IMPORT_RAM_BASE < PSX_IMPORT_RAM_SIZE) return g_imports + (phys - PSX_IMPORT_RAM_BASE);
    if (phys >= PSX_SCRATCH_BASE && phys < PSX_SCRATCH_BASE + PSX_SCRATCH_SIZE)
        return g_scratch + (phys - PSX_SCRATCH_BASE);
    return NULL;
}

static uint32_t read_n(uint32_t addr, int width) {
    uint32_t phys;
    uint8_t* p = host_ptr(addr, &phys);
    uint32_t v = 0;
    if (p) {
        memcpy(&v, p, (size_t)width);
        return v;
    }
    if (phys >= PSX_IO_BASE && phys < PSX_IO_BASE + PSX_IO_SIZE) return io_read(phys, width);
    if (phys >= PSX_BIOS_BASE && phys < PSX_BIOS_BASE + PSX_BIOS_SIZE) return 0;
    rt_log_once("read from unmapped address %08X", addr);
    return 0;
}

static void write_n(uint32_t addr, uint32_t value, int width) {
    uint32_t phys;
    uint8_t* p = host_ptr(addr, &phys);
    if (p) {
        memcpy(p, &value, (size_t)width);
        return;
    }
    if (phys >= PSX_IO_BASE && phys < PSX_IO_BASE + PSX_IO_SIZE) {
        io_write(phys, value, width);
        return;
    }
    if (phys == 0xFFFE0130u) return; /* cache control register */
    rt_log_once("write to unmapped address %08X", addr);
}

uint8_t mem_read8(uint32_t addr) { return (uint8_t)read_n(addr, 1); }
uint16_t mem_read16(uint32_t addr) { return (uint16_t)read_n(addr, 2); }
uint32_t mem_read32(uint32_t addr) { return read_n(addr, 4); }
void mem_write8(uint32_t addr, uint8_t value) { write_n(addr, value, 1); }
void mem_write16(uint32_t addr, uint16_t value) { write_n(addr, value, 2); }
void mem_write32(uint32_t addr, uint32_t value) {
    if (g_precise_pending) rt_precise_note_write(addr, value);
    write_n(addr, value, 4);
}

static uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int mem_load_exe(const uint8_t* data, size_t size, CPUContext* ctx) {
    if (size < 0x800 || memcmp(data, "PS-X EXE", 8) != 0) return 1;
    uint32_t pc0 = le32(data + 0x10), gp0 = le32(data + 0x14);
    uint32_t t_addr = le32(data + 0x18), t_size = le32(data + 0x1C);
    uint32_t b_addr = le32(data + 0x28), b_size = le32(data + 0x2C);
    uint32_t s_addr = le32(data + 0x30), s_size = le32(data + 0x34);
    if (size - 0x800 < t_size) return 2;
    uint32_t i;
    for (i = 0; i < t_size; ++i) mem_write8(t_addr + i, data[0x800 + i]);
    for (i = 0; i < b_size; ++i) mem_write8(b_addr + i, 0);
    ctx->pc = pc0;
    ctx->r[28] = gp0;
    ctx->r[29] = s_addr ? s_addr + s_size : PSX_DEFAULT_SP;
    ctx->r[30] = ctx->r[29];
    return 0;
}
