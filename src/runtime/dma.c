/* DMA controller: channels 0 and 1 (MDEC in/out), 2 (GPU), 3 (CD-ROM), 4 (SPU) and 6 (ordering-table clear).
   Transfers run to completion as soon as they are started, but one to or from
   the sound chip reports it only when a console would be done: games start it
   and only then note that it is under way, for its interrupt to clear. */
#include <string.h>

#include "gpu.h"
#include "psx_io.h"
#include "psx_runtime.h"
#include "show.h"

#define DMA_BASE 0x1F801080u
#define LIST_GUARD 0x40000

static uint32_t s_madr[7], s_bcr[7], s_chcr[7];
static uint32_t s_dpcr = 0x07654321u, s_dicr;
static uint64_t s_spu_done; /* when the sound transfer under way ends, or 0 */

void dma_reset(void) {
    memset(s_madr, 0, sizeof(s_madr));
    memset(s_bcr, 0, sizeof(s_bcr));
    memset(s_chcr, 0, sizeof(s_chcr));
    s_dpcr = 0x07654321u;
    s_dicr = 0;
    s_spu_done = 0;
}

#define RAM_WORDS (mem_ram_size() - 4)

static uint32_t ram_rd(uint32_t a) {
    uint32_t v;
    memcpy(&v, mem_dma(a), 4);
    return v;
}
static void ram_wr(uint32_t a, uint32_t v) { memcpy(mem_dma(a), &v, 4); }

/* Bit 31: force (15) or master enable (23) with a flagged, enabled channel. */
static void update_master(void) {
    uint32_t flags = (s_dicr >> 24) & 0x7F, enables = (s_dicr >> 16) & 0x7F;
    int was = (s_dicr >> 31) & 1;
    int now = ((s_dicr >> 15) & 1) || (((s_dicr >> 23) & 1) && (flags & enables));
    s_dicr = (s_dicr & 0x7FFFFFFFu) | ((uint32_t)now << 31);
    if (now && !was) irq_raise(IRQ_DMA);
}

static void finish(int ch) {
    s_chcr[ch] &= ~((1u << 24) | (1u << 28));
    if (s_dicr & (1u << (16 + ch))) s_dicr |= 1u << (24 + ch);
    update_master();
}

static uint32_t block_words(int ch) {
    uint32_t bcr = s_bcr[ch];
    uint32_t mode = (s_chcr[ch] >> 9) & 3;
    uint32_t size = bcr & 0xFFFF;
    if (size == 0) size = 0x10000;
    if (mode == 0) return size;
    uint32_t blocks = bcr >> 16;
    return blocks * size;
}

static void run_gpu(void) {
    uint32_t chcr = s_chcr[2];
    uint32_t mode = (chcr >> 9) & 3;
    if (mode == 2) {
        uint32_t addr = s_madr[2] & RAM_WORDS;
        if (show_waiting()) {
            show_list(addr, RAM_WORDS, LIST_GUARD);
            s_madr[2] = 0x00FFFFFF;
            return;
        }
        for (int guard = 0; guard < LIST_GUARD; ++guard) {
            uint32_t header = ram_rd(addr);
            uint32_t count = header >> 24;
            for (uint32_t i = 0; i < count; ++i) gpu_gp0_write_from(ram_rd(addr + 4 + 4 * i), addr + 4 + 4 * i);
            if (header & 0x800000) break;
            addr = header & RAM_WORDS;
        }
        s_madr[2] = 0x00FFFFFF;
        return;
    }
    uint32_t n = block_words(2);
    uint32_t addr = s_madr[2];
    int step = (chcr & 2) ? -4 : 4;
    for (uint32_t i = 0; i < n; ++i, addr += (uint32_t)step) {
        if (chcr & 1) gpu_gp0_write_from(ram_rd(addr), addr);
        else ram_wr(addr, gpu_read());
    }
    s_madr[2] = addr & 0xFFFFFF;
}

static void run_otc(void) {
    uint32_t n = s_bcr[6] & 0xFFFF;
    if (n == 0) n = 0x10000;
    uint32_t addr = s_madr[6] & RAM_WORDS;
    for (uint32_t i = 0; i < n; ++i, addr -= 4)
        ram_wr(addr, i == n - 1 ? 0x00FFFFFFu : ((addr - 4) & (mem_ram_size() - 1)));
}

/* CD-ROM to RAM: the data queue, word by word. */
static void run_cdrom(void) {
    uint32_t n = block_words(3);
    uint32_t addr = s_madr[3];
    for (uint32_t i = 0; i < n; ++i, addr += 4) ram_wr(addr, cdrom_data_word());
    s_madr[3] = addr & 0xFFFFFF;
}

/* Sound RAM: to the SPU (CHCR bit 0) or back. */
static void run_spu(void) {
    uint32_t n = block_words(4);
    /* 4 cycles a word. Time moves in steps, and the next may be just ahead. */
    s_spu_done = rt_cycles() + 4u * n + CYCLES_PER_STEP;
    uint32_t addr = s_madr[4];
    for (uint32_t i = 0; i < n; ++i, addr += 4) {
        if (s_chcr[4] & 1) spu_dma_write(ram_rd(addr));
        else ram_wr(addr, spu_dma_read());
    }
    s_madr[4] = addr & 0xFFFFFF;
}

static void run_mdec(int ch) {
    uint32_t n = block_words(ch);
    uint32_t addr = s_madr[ch];
    for (uint32_t i = 0; i < n; ++i, addr += 4) {
        if (ch == 0) mdec_dma_write(ram_rd(addr));
        else ram_wr(addr, mdec_dma_read());
    }
    s_madr[ch] = addr & 0xFFFFFF;
}

static void start(int ch) {
    if (ch == 0 || ch == 1) run_mdec(ch);
    else if (ch == 2) run_gpu();
    else if (ch == 3) run_cdrom();
    else if (ch == 4) {
        if (s_spu_done) finish(4);
        run_spu();
        s_chcr[4] |= 1u << 24;
        return;
    }
    else if (ch == 6) run_otc();
    else rt_log_once("DMA channel %u started (not emulated)", (uint32_t)ch);
    finish(ch);
}

void dma_update(void) {
    if (!s_spu_done || rt_cycles() < s_spu_done) return;
    s_spu_done = 0;
    finish(4);
}

uint32_t dma_read(uint32_t addr) {
    uint32_t off = addr - DMA_BASE;
    if (addr == 0x1F8010F0u) return s_dpcr;
    if (addr == 0x1F8010F4u) return s_dicr;
    int ch = (int)(off >> 4);
    if (ch > 6) return 0;
    switch (off & 0xC) {
        case 0x0: return s_madr[ch];
        case 0x4: return s_bcr[ch];
        case 0x8: return s_chcr[ch];
        default: return 0;
    }
}

void dma_write(uint32_t addr, uint32_t v) {
    uint32_t off = addr - DMA_BASE;
    if (addr == 0x1F8010F0u) { s_dpcr = v; return; }
    if (addr == 0x1F8010F4u) {
        uint32_t ack = v & 0x7F000000u;
        s_dicr = (s_dicr & 0x7F000000u & ~ack) | (v & 0x00FF803Fu);
        update_master();
        return;
    }
    int ch = (int)(off >> 4);
    if (ch > 6) return;
    switch (off & 0xC) {
        case 0x0: s_madr[ch] = v & 0xFFFFFF; break;
        case 0x4: s_bcr[ch] = v; break;
        case 0x8:
            s_chcr[ch] = v;
            if (v & (1u << 24)) start(ch);
            break;
        default: break;
    }
}
