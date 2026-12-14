#include <stdlib.h>
#include <string.h>

#include "psx_runtime.h"

static uint8_t g_ram[PSX_RAM_SIZE];
static uint8_t g_scratch[PSX_SCRATCH_SIZE];
static uint8_t g_io[PSX_IO_SIZE];

void mem_reset(void) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_scratch, 0, sizeof(g_scratch));
    memset(g_io, 0, sizeof(g_io));
}

uint8_t* mem_ram(void) { return g_ram; }

/* Values hardware registers report when read, for registers the game polls. */
static uint32_t io_read(uint32_t phys, int width) {
    switch (phys) {
        case 0x1F801814: return 0x1C000000u; /* GPUSTAT: ready for commands/DMA */
        default: break;
    }
    rt_log_once("unhandled I/O read at %08X", phys);
    uint32_t off = phys - PSX_IO_BASE;
    uint32_t v = 0;
    memcpy(&v, g_io + off, (size_t)width);
    return v;
}

static void io_write(uint32_t phys, uint32_t value, int width) {
    rt_log_once("unhandled I/O write at %08X", phys);
    memcpy(g_io + (phys - PSX_IO_BASE), &value, (size_t)width);
}

/* Returns a host pointer for plain memory, or NULL for I/O and unmapped space. */
static uint8_t* host_ptr(uint32_t addr, uint32_t* phys_out) {
    uint32_t phys = addr & 0x1FFFFFFFu;
    if (addr >= 0xFFFE0000u) phys = addr; /* cache control (KSEG2) */
    *phys_out = phys;
    if (phys < 0x00800000u) return g_ram + (phys & (PSX_RAM_SIZE - 1));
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
void mem_write32(uint32_t addr, uint32_t value) { write_n(addr, value, 4); }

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
