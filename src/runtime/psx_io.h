/* Hardware registers inside the runtime: I/O routing, DMA and interrupts. */
#ifndef NATIVETM_PSX_IO_H
#define NATIVETM_PSX_IO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void io_reset(void);
uint32_t io_read(uint32_t phys, int width);
void io_write(uint32_t phys, uint32_t value, int width);

void dma_reset(void);
uint32_t dma_read(uint32_t addr);
void dma_write(uint32_t addr, uint32_t v);
void dma_update(void); /* ends the sound transfer whose time has come */

#define CYCLES_PER_STEP 2000u /* how far time moves at a safe point */

/* Interrupt controller (I_STAT 0x1F801070, I_MASK 0x1F801074). */
enum { IRQ_VBLANK = 0, IRQ_GPU = 1, IRQ_CDROM = 2, IRQ_DMA = 3, IRQ_TIMER0 = 4 };
void irq_reset(void);
void irq_raise(int line);
uint32_t irq_read(uint32_t addr);
void irq_write(uint32_t addr, uint32_t v);
uint32_t irq_pending(void); /* I_STAT & I_MASK */

/* Time, root counters (0x1F801100-0x1F80112F) and the BIOS functions that
   depend on them (events, interrupt handler queues). The bios_* functions
   return 0 for function numbers they do not handle. */
typedef struct CPUContext CPUContext;
void timing_reset(void);
uint32_t timer_read(uint32_t addr);
void timer_write(uint32_t addr, uint32_t v);
int timing_bios_b0(CPUContext* ctx, uint32_t fn);
int timing_bios_c0(CPUContext* ctx, uint32_t fn);

/* CD-ROM controller (0x1F801800-0x1F801803, cdrom.c). */
void cdrom_reset(void);
uint8_t cdrom_read(int reg);
void cdrom_write(int reg, uint8_t v);
void cdrom_update(void); /* delivers due responses and sectors */
uint32_t cdrom_data_word(void); /* four bytes of the data queue, for DMA 3 */

/* The BIOS's C library functions (bios_libc.c): 1 when fn was handled. */
void bios_libc_reset(void);
int bios_libc_a0(CPUContext* ctx, uint32_t fn);

/* Movie decoder (0x1F801820 data, 0x1F801824 control/status, mdec.c). */
void mdec_reset(void);
uint32_t mdec_read(uint32_t reg);
void mdec_write(uint32_t reg, uint32_t v);
void mdec_dma_write(uint32_t word); /* DMA 0 */
uint32_t mdec_dma_read(void);       /* DMA 1 */

/* Sound chip (0x1F801C00-0x1F801FFF, spu.c); offsets from 0x1F801C00. */
void spu_reset(void);
uint16_t spu_read16(uint32_t off);
void spu_write16(uint32_t off, uint16_t v);
void spu_update(void); /* produces the samples due by now */
void spu_dma_write(uint32_t word);
uint32_t spu_dma_read(void);

/* Controller and memory card port (0x1F801040-0x1F80104F, sio.c). */
void sio_reset(void);
uint32_t sio_read(uint32_t phys, int width);
void sio_write(uint32_t phys, uint32_t v, int width);
void sio_update(void);  /* delivers the acknowledge interrupt */
void sio_vblank(void);  /* refreshes the BIOS pad buffers */
int sio_bios_b0(CPUContext* ctx, uint32_t fn);
uint8_t* sio_card_data(int slot);  /* 128 KB, or NULL with no card in the slot */
uint8_t sio_card_flag(int slot);   /* bit 3: not written since it was inserted */
void sio_card_store(int slot, uint16_t frame, const uint8_t* src); /* writes one 128-byte frame */
void sio_card_format(int slot);

/* BIOS memory card functions (bios_card.c): the low-level sector calls and
   file access through the "bu" device. */
void bios_card_reset(void);
void bios_card_update(void); /* delivers finished operations' events */
int bios_card_a0(CPUContext* ctx, uint32_t fn);
int bios_card_b0(CPUContext* ctx, uint32_t fn);
void rt_deliver_event(uint32_t cls, uint32_t spec); /* timing.c */

#ifdef __cplusplus
}
#endif

#endif
