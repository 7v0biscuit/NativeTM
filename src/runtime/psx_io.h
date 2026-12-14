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

/* Interrupt controller (I_STAT 0x1F801070, I_MASK 0x1F801074). */
enum { IRQ_VBLANK = 0, IRQ_GPU = 1, IRQ_CDROM = 2, IRQ_DMA = 3, IRQ_TIMER0 = 4 };
void irq_reset(void);
void irq_raise(int line);
uint32_t irq_read(uint32_t addr);
void irq_write(uint32_t addr, uint32_t v);
uint32_t irq_pending(void); /* I_STAT & I_MASK */

#ifdef __cplusplus
}
#endif

#endif
