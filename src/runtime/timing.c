/* Deterministic time: a cycle counter advanced at safe points, VBlank every
 * frame, the root counters (timers), interrupt delivery to the handlers the
 * game queued with SysEnqIntRP, and the BIOS event objects. */
#include <setjmp.h>
#include <string.h>

#include "psx_io.h"
#include "psx_runtime.h"

#define CYCLES_PER_TIMER_READ 16u /* short: games read a counter twice and expect the same value */
#define CYCLES_PER_FRAME 564480u
#define CYCLES_PER_SECOND 33868800u
#define CYCLES_PER_HBLANK 2146u
#define MAX_EVENTS 32
#define WAIT_EVENT_FRAMES 600 /* give up after 10 seconds of guest time */
#define HANDLER_SP 0x8000FF00u /* kernel RAM, unused with a high-level BIOS */

void (*rt_frame_hook)(void);

static CPUContext* s_ctx;
static uint64_t s_cycles, s_next_vblank, s_vblank_left;
uint32_t rt_loop_cycles;
uint32_t rt_loop_step = CYCLES_PER_STEP;
uint32_t rt_cpu_speed = 1;

/* Game logic pace: 0 for the game's own, or 60 to 240 updates a second. A
   game's built-in logic file reads this to switch its corrections on, and the
   refresh interrupt fires at this rate. */
static uint32_t s_logic_rate;
void rt_set_logic_rate(uint32_t rate) { s_logic_rate = rate >= 60u && rate <= 240u ? rate : 0u; }
uint32_t rt_logic_rate(void) { return s_logic_rate; }
uint32_t rt_refresh_hz(void) { return s_logic_rate ? s_logic_rate : 60u; }
uint64_t rt_original_vblanks(void) { return s_cycles / CYCLES_PER_FRAME; }

/* Cycles to the next refresh. The remainder is carried, so rates that do not
   divide the clock (165) still fire exactly that often each second. */
static uint64_t refresh_period(void) {
    const uint64_t hz = rt_refresh_hz(), total = CYCLES_PER_SECOND + s_vblank_left;
    s_vblank_left = total % hz;
    return total / hz;
}

void rt_set_cpu_speed(int speed) {
    if (speed < 1 || speed > 32) speed = 1;
    rt_cpu_speed = (uint32_t)speed;
    rt_loop_step = CYCLES_PER_STEP * rt_cpu_speed;
}
static int s_in_irq;

/* Interrupt handler queues (SysEnqIntRP): head address per priority. */
static uint32_t s_queue[4];

typedef struct {
    uint32_t cls, spec, mode, func;
    int status; /* 0 free, 1 disabled, 2 enabled, 4 ready */
    int callback_pending;
} Event;
static Event s_events[MAX_EVENTS];

/* HookEntryInt: a jmp_buf (ra, sp, fp, s0-s7, gp) the BIOS jumps to after the
   interrupt handlers, instead of returning to the interrupted code. The
   game's dispatcher leaves through ReturnFromException. */
static uint32_t s_hook_buf;
static jmp_buf s_hook_exit;
static int s_in_hook;
static uint32_t s_clear_rcnt[4] = {1, 1, 1, 1};

typedef struct {
    uint32_t mode, target;
    uint64_t base;   /* cycle count when the counter was last zeroed */
    uint32_t start;  /* counter value at base */
    uint32_t flags;  /* reached target (bit 11) / 0xFFFF (bit 12), cleared on read */
    int fired;       /* a one-shot timer has raised its interrupt */
} Timer;
static Timer s_timers[3];

static void timers_advance(uint64_t from, uint64_t to);

void timing_reset(void) {
    s_cycles = 0;
    rt_loop_cycles = 0;
    s_vblank_left = 0;
    s_next_vblank = refresh_period();
    s_in_irq = 0;
    memset(s_queue, 0, sizeof(s_queue));
    memset(s_events, 0, sizeof(s_events));
    memset(s_timers, 0, sizeof(s_timers));
    s_hook_buf = 0;
    s_in_hook = 0;
    for (int i = 0; i < 4; ++i) s_clear_rcnt[i] = 1;
}

void rt_set_context(CPUContext* ctx) { s_ctx = ctx; }
uint64_t rt_cycles(void) { return s_cycles; }

/* ---- events ------------------------------------------------------------ */

/* Readies the enabled events of a class. A spec of 0 matches any spec. */
static void fire_events(uint32_t cls, uint32_t spec) {
    for (int i = 0; i < MAX_EVENTS; ++i) {
        Event* e = &s_events[i];
        if (e->status != 2 || e->cls != cls) continue;
        if (spec && e->spec != spec) continue;
        if (e->mode == 0x1000) {
            if (e->func) e->callback_pending = 1;
        } else {
            e->status = 4;
        }
    }
}

void rt_deliver_event(uint32_t cls, uint32_t spec) { fire_events(cls, spec); }

static Event* event_from_handle(uint32_t h) {
    if ((h >> 24) != 0xF1 || (h & 0xFFFF) >= MAX_EVENTS) return NULL;
    Event* e = &s_events[h & 0xFFFF];
    return e->status ? e : NULL;
}

/* ---- interrupt delivery ----------------------------------------------- */

static void call_guest(uint32_t func) {
    s_ctx->r[29] = HANDLER_SP;
    s_ctx->r[31] = 0;
    rt_call_indirect(s_ctx, func);
}

static void run_hook(void) {
    uint32_t b = s_hook_buf;
    s_ctx->r[29] = mem_read32(b + 4);
    s_ctx->r[30] = mem_read32(b + 8);
    for (int i = 0; i < 8; ++i) s_ctx->r[16 + i] = mem_read32(b + 12 + 4u * (uint32_t)i);
    s_ctx->r[28] = mem_read32(b + 44);
    s_ctx->r[31] = 0;
    s_ctx->r[2] = 1; /* as if setjmp returned again */
    s_in_hook = 1;
    if (setjmp(s_hook_exit) == 0) rt_call_indirect(s_ctx, mem_read32(b));
    s_in_hook = 0;
}

static void deliver(void) {
    if (!s_ctx || s_in_irq) return;
    uint32_t sr = s_ctx->cop0[12];
    int enabled = (sr & 1) && (sr & 0x400);
    int callbacks = 0;
    for (int i = 0; i < MAX_EVENTS; ++i) callbacks |= s_events[i].callback_pending;
    uint32_t pending = irq_pending();
    if (!enabled || (!pending && !callbacks)) return;

    CPUContext saved = *s_ctx;
    RtCalls* calls = rt_calls;
    int depth = calls->depth, base = calls->base;
    uint32_t unwind = calls->unwind;
    calls->base = depth;
    calls->unwind = 0;
    s_in_irq = 1;
    for (int pri = 0; pri < 4 && pending; ++pri) {
        uint32_t el = s_queue[pri];
        for (int guard = 0; el && guard < 64; ++guard) {
            uint32_t next = mem_read32(el), func2 = mem_read32(el + 4), func1 = mem_read32(el + 8);
            if (func1) {
                call_guest(func1);
                if (s_ctx->r[2] && func2) call_guest(func2);
            }
            el = next;
        }
    }
    for (int i = 0; i < MAX_EVENTS; ++i) {
        if (!s_events[i].callback_pending) continue;
        s_events[i].callback_pending = 0;
        call_guest(s_events[i].func);
    }
    if (pending && s_hook_buf) run_hook();
    /* What the handlers left unacknowledged, the BIOS acknowledges, so an
       interrupt is delivered once per edge. */
    irq_write(0x1F801070u, ~pending);
    s_in_irq = 0;
    *s_ctx = saved;
    calls->depth = depth;
    calls->base = base;
    calls->unwind = unwind;
}

/* ---- time ------------------------------------------------------------- */

static void advance(uint64_t n) {
    timers_advance(s_cycles, s_cycles + n);
    s_cycles += n;
    cdrom_update();
    dma_update();
    sio_update();
    bios_card_update();
    spu_update();
    while (s_cycles >= s_next_vblank) {
        s_next_vblank += refresh_period();
        irq_raise(IRQ_VBLANK);
        sio_vblank();
        fire_events(0xF2000003u, 0);
        if (rt_frame_hook) rt_frame_hook();
    }
}

void rt_safe_point(void) {
    advance(CYCLES_PER_STEP);
    deliver();
}

/* Runs time forward to just past the next VBlank. */
static void run_to_vblank(void) {
    uint64_t target = s_next_vblank;
    while (s_cycles < target) rt_safe_point();
}

/* ---- root counters ---------------------------------------------------- */

static uint32_t timer_divisor(int n, uint32_t mode) {
    uint32_t src = (mode >> 8) & 3;
    if (n == 1 && (src & 1)) return CYCLES_PER_HBLANK;
    if (n == 2 && (src & 2)) return 8;
    return 1;
}

static uint32_t timer_value(int n) {
    Timer* t = &s_timers[n];
    uint64_t ticks = t->start + (s_cycles - t->base) / timer_divisor(n, t->mode);
    if (t->mode & 8) return (uint32_t)(ticks % ((uint64_t)t->target + 1));
    return (uint32_t)(ticks & 0xFFFF);
}

static uint64_t timer_ticks(const Timer* t, int n, uint64_t cycles) {
    return t->start + (cycles - t->base) / timer_divisor(n, t->mode);
}

/* How many times a counter counting ticks reached value v when it repeats
   every `period` ticks, over ticks (a, b]. */
static uint64_t reached(uint64_t a, uint64_t b, uint64_t v, uint64_t period) {
    uint64_t hb = b >= v ? (b - v) / period + 1 : 0;
    uint64_t ha = a >= v ? (a - v) / period + 1 : 0;
    return hb - ha;
}

/* Sets the reached flags and raises the timer interrupts for (from, to]. */
static void timers_advance(uint64_t from, uint64_t to) {
    for (int n = 0; n < 3; ++n) {
        Timer* t = &s_timers[n];
        uint64_t a = timer_ticks(t, n, from), b = timer_ticks(t, n, to);
        if (a == b) continue;
        int reset_at_target = (t->mode & 8) != 0;
        uint64_t period = reset_at_target ? (uint64_t)t->target + 1 : 0x10000;
        uint64_t hit_target = reached(a, b, t->target, period);
        uint64_t hit_max = reset_at_target && t->target != 0xFFFF ? 0 : reached(a, b, 0xFFFF, period);
        if (hit_target) t->flags |= 1u << 11;
        if (hit_max) t->flags |= 1u << 12;
        int want = ((t->mode & 0x10) && hit_target) || ((t->mode & 0x20) && hit_max);
        if (want && ((t->mode & 0x40) || !t->fired)) {
            t->fired = 1;
            irq_raise(IRQ_TIMER0 + n);
            fire_events(0xF2000000u + (uint32_t)n, 2); /* root counter event, interrupt spec */
        }
    }
}

uint32_t timer_read(uint32_t addr) {
    int n = (int)((addr >> 4) & 3);
    if (n > 2) return 0;
    switch (addr & 0xC) {
        case 0x0:
            advance(CYCLES_PER_TIMER_READ);
            deliver();
            return timer_value(n);
        case 0x4: {
            /* Bit 10: no interrupt being requested (the line is active low,
               and the pulse is too short for a game to see). */
            uint32_t v = s_timers[n].mode | s_timers[n].flags | 0x400;
            s_timers[n].flags = 0;
            return v;
        }
        case 0x8: return s_timers[n].target;
        default: return 0;
    }
}

void timer_write(uint32_t addr, uint32_t v) {
    int n = (int)((addr >> 4) & 3);
    if (n > 2) return;
    Timer* t = &s_timers[n];
    switch (addr & 0xC) {
        case 0x0:
            t->start = v & 0xFFFF;
            t->base = s_cycles;
            break;
        case 0x4:
            t->mode = v & 0x3FF;
            t->start = 0;
            t->base = s_cycles;
            t->flags = 0;
            t->fired = 0;
            break;
        case 0x8: t->target = v & 0xFFFF; break;
        default: break;
    }
}

/* ---- BIOS functions ---------------------------------------------------- */

int timing_bios_b0(CPUContext* ctx, uint32_t fn) {
    uint32_t a0 = ctx->r[4];
    Event* e;
    switch (fn) {
        case 0x07: /* DeliverEvent(class, spec) */
            fire_events(a0, ctx->r[5]);
            ctx->r[2] = 1;
            return 1;
        case 0x08: /* OpenEvent(class, spec, mode, func) */
            for (int i = 0; i < MAX_EVENTS; ++i) {
                if (s_events[i].status) continue;
                s_events[i] = (Event){a0, ctx->r[5], ctx->r[6], ctx->r[7], 1, 0};
                ctx->r[2] = 0xF1000000u | (uint32_t)i;
                return 1;
            }
            ctx->r[2] = 0xFFFFFFFFu;
            return 1;
        case 0x09: /* CloseEvent */
            if ((e = event_from_handle(a0)) != NULL) e->status = 0;
            ctx->r[2] = 1;
            return 1;
        case 0x0A: /* WaitEvent */
            e = event_from_handle(a0);
            if (!e || e->status == 1) {
                ctx->r[2] = 0;
                return 1;
            }
            for (int f = 0; f < WAIT_EVENT_FRAMES && e->status != 4; ++f) run_to_vblank();
            if (e->status != 4) {
                rt_log_once("WaitEvent on class %08X never fired; giving up", e->cls);
                ctx->r[2] = 0;
                return 1;
            }
            e->status = 2;
            ctx->r[2] = 1;
            return 1;
        case 0x0B: /* TestEvent */
            e = event_from_handle(a0);
            ctx->r[2] = 0;
            if (e && e->status == 4) {
                e->status = 2;
                ctx->r[2] = 1;
            }
            return 1;
        case 0x0C: /* EnableEvent */
            if ((e = event_from_handle(a0)) != NULL) e->status = 2;
            ctx->r[2] = 1;
            return 1;
        case 0x17: /* ReturnFromException: leaves the hooked dispatcher */
            if (s_in_hook) longjmp(s_hook_exit, 1);
            return 1;
        case 0x18: /* SetDefaultExitFromException (ResetEntryInt) */
            s_hook_buf = 0;
            return 1;
        case 0x19: /* SetCustomExitFromException (HookEntryInt) */
            s_hook_buf = a0;
            return 1;
        case 0x0D: /* DisableEvent */
            if ((e = event_from_handle(a0)) != NULL) e->status = 1;
            ctx->r[2] = 1;
            return 1;
        default:
            return 0;
    }
}

int timing_bios_c0(CPUContext* ctx, uint32_t fn) {
    uint32_t pri = ctx->r[4] & 3, el = ctx->r[5];
    switch (fn) {
        case 0x0A: { /* ChangeClearRCnt(timer, flag): returns the old flag */
            uint32_t old = s_clear_rcnt[pri];
            s_clear_rcnt[pri] = ctx->r[5] ? 1u : 0u;
            ctx->r[2] = old;
            return 1;
        }
        case 0x02: /* SysEnqIntRP(priority, element): push at the head */
            mem_write32(el, s_queue[pri]);
            s_queue[pri] = el;
            ctx->r[2] = 0;
            return 1;
        case 0x03: { /* SysDeqIntRP(priority, element) */
            uint32_t prev = 0, cur = s_queue[pri];
            for (int guard = 0; cur && guard < 64; ++guard) {
                uint32_t next = mem_read32(cur);
                if (cur == el) {
                    if (prev) mem_write32(prev, next);
                    else s_queue[pri] = next;
                    break;
                }
                prev = cur;
                cur = next;
            }
            ctx->r[2] = 0;
            return 1;
        }
        default:
            return 0;
    }
}
