/* Interrupt controller registers. Delivery to the game happens at safe points
   (timing.c). */
#include "psx_io.h"

static uint32_t s_stat, s_mask;

void irq_reset(void) { s_stat = s_mask = 0; }
void irq_raise(int line) { s_stat |= 1u << line; }
uint32_t irq_pending(void) { return s_stat & s_mask; }

uint32_t irq_read(uint32_t addr) { return (addr & 0xF) == 0 ? s_stat : s_mask; }

void irq_write(uint32_t addr, uint32_t v) {
    if ((addr & 0xF) == 0) s_stat &= v & 0x7FF; /* writing 0 acknowledges */
    else s_mask = v & 0x7FF;
}
