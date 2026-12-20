/* Routes the 0x1F801000 I/O area to the devices the runtime emulates. Other
   registers behave as plain storage and are logged once. */
#include <string.h>

#include "gpu.h"
#include "psx_io.h"
#include "psx_runtime.h"

static uint8_t s_io[PSX_IO_SIZE];

/* Bus timing and RAM size settings: plain storage, nothing to emulate. */
static int is_memory_control(uint32_t reg) {
    return (reg >= 0x1F801000u && reg < 0x1F801024u) || reg == 0x1F801060u;
}

void io_reset(void) {
    memset(s_io, 0, sizeof(s_io));
    dma_reset();
    irq_reset();
    timing_reset();
    cdrom_reset();
    sio_reset();
    spu_reset();
    mdec_reset();
    bios_libc_reset();
    bios_card_reset();
    gpu_init(gpu_backend());
}

uint32_t io_read(uint32_t phys, int width) {
    uint32_t reg = phys & ~3u;
    if (phys >= 0x1F801040u && phys < 0x1F801050u) return sio_read(phys, width);
    if (phys >= 0x1F801C00u && phys < 0x1F802000u) {
        uint32_t off = phys - 0x1F801C00u, v = spu_read16(off & ~1u);
        if (width == 4) v |= (uint32_t)spu_read16((off & ~1u) + 2) << 16;
        else if (width == 1 && (off & 1)) v >>= 8;
        return width == 1 ? (v & 0xFF) : v;
    }
    if (reg == 0x1F801800u) {
        uint32_t v = 0;
        /* A wide read of the data register takes that many bytes from the
           data queue; other wide reads cover the next registers. */
        for (int i = 0; i < width; ++i) {
            int r = (phys & 3) == 2 ? 2 : (int)((phys + (uint32_t)i) & 3);
            v |= (uint32_t)cdrom_read(r) << (8 * i);
        }
        return v;
    }
    if (reg == 0x1F801070u) {
        rt_safe_point(); /* games poll I_STAT while waiting */
        return irq_read(reg);
    }
    if (reg == 0x1F801074u) return irq_read(reg);
    if (reg >= 0x1F801100u && reg < 0x1F801130u) return timer_read(reg);
    if (reg >= 0x1F801080u && reg < 0x1F801100u) {
        uint32_t v = dma_read(reg) >> (8 * (phys & 3u));
        return width == 1 ? (v & 0xFFu) : width == 2 ? (v & 0xFFFFu) : v;
    }
    if (reg == 0x1F801820u || reg == 0x1F801824u) return mdec_read(reg);
    if (reg == 0x1F801810u) return gpu_read();
    if (reg == 0x1F801814u) {
        rt_safe_point();
        return gpu_status();
    }
    if (!is_memory_control(reg)) rt_log_once("unhandled I/O read at %08X", phys);
    uint32_t v = 0;
    memcpy(&v, s_io + (phys - PSX_IO_BASE), (size_t)width);
    return v;
}

void io_write(uint32_t phys, uint32_t value, int width) {
    uint32_t reg = phys & ~3u;
    if (phys >= 0x1F801040u && phys < 0x1F801050u) {
        sio_write(phys, value, width);
        return;
    }
    if (phys >= 0x1F801C00u && phys < 0x1F802000u) {
        uint32_t off = phys - 0x1F801C00u;
        spu_write16(off & ~1u, (uint16_t)value);
        if (width == 4) spu_write16((off & ~1u) + 2, (uint16_t)(value >> 16));
        return;
    }
    if (reg == 0x1F801800u) {
        for (int i = 0; i < width; ++i) cdrom_write((int)((phys + (uint32_t)i) & 3), (uint8_t)(value >> (8 * i)));
        return;
    }
    if (reg == 0x1F801070u || reg == 0x1F801074u) { irq_write(reg, value); return; }
    if (reg >= 0x1F801080u && reg < 0x1F801100u) {
        if (width < 4) {
            /* A byte or halfword changes only its own bytes. In DICR the top
               byte acknowledges flags by writing 1s, so the bytes not written
               must not carry the flags back. */
            uint32_t shift = 8 * (phys & 3u), mask = (width == 1 ? 0xFFu : 0xFFFFu) << shift;
            uint32_t cur = dma_read(reg);
            if (reg == 0x1F8010F4u) cur &= 0x00FFFFFFu;
            value = (cur & ~mask) | ((value << shift) & mask);
        }
        dma_write(reg, value);
        return;
    }
    if (reg >= 0x1F801100u && reg < 0x1F801130u) { timer_write(reg, value); return; }
    if (reg == 0x1F801820u || reg == 0x1F801824u) { mdec_write(reg, value); return; }
    if (reg == 0x1F801810u) { gpu_gp0_write(value); return; }
    if (reg == 0x1F801814u) { gpu_gp1_write(value); return; }
    if (!is_memory_control(reg)) rt_log_once("unhandled I/O write at %08X", phys);
    memcpy(s_io + (phys - PSX_IO_BASE), &value, (size_t)width);
}
