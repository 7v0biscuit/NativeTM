/* High-level replacements for the BIOS functions games call through the
   0xA0/0xB0/0xC0 vectors. Function number is in t1, arguments in a0-a3. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpu.h"
#include "psx_io.h"
#include "psx_runtime.h"

#define A0 4
#define A1 5
#define A2 6
#define V0 2
#define T1 9
#define SP 29

static uint32_t guest_strlen(uint32_t s) {
    uint32_t n = 0;
    while (mem_read8(s + n)) ++n;
    return n;
}

/* Argument i of a variadic guest call (O32 ABI: a0-a3, then the stack). */
static uint32_t arg(CPUContext* ctx, int i) {
    if (i < 4) return ctx->r[A0 + i];
    return mem_read32(ctx->r[SP] + 4u * (uint32_t)i);
}

static void append(char* out, size_t cap, size_t* len, const char* s, size_t n) {
    size_t i;
    for (i = 0; i < n; ++i) {
        if (*len + 1 < cap) out[*len] = s[i];
        ++*len;
    }
}

size_t rt_bios_format(CPUContext* ctx, char* out, size_t cap) {
    uint32_t fmt = ctx->r[A0];
    int next = 1;
    size_t len = 0;
    for (;;) {
        char c = (char)mem_read8(fmt++);
        if (!c) break;
        if (c != '%') {
            append(out, cap, &len, &c, 1);
            continue;
        }
        char spec[16] = "%";
        size_t sl = 1;
        for (;;) {
            c = (char)mem_read8(fmt++);
            if (!c) break;
            if (sl < sizeof(spec) - 2) spec[sl++] = c;
            if (strchr("diuxXcsp%", c)) break;
        }
        if (!c) break;
        spec[sl] = 0;
        char buf[256];
        int n = 0;
        if (c == '%') {
            n = snprintf(buf, sizeof(buf), "%%");
        } else if (c == 's') {
            char str[200];
            uint32_t p = arg(ctx, next++), i = 0;
            while (i + 1 < sizeof(str) && (str[i] = (char)mem_read8(p + i)) != 0) ++i;
            str[i] = 0;
            n = snprintf(buf, sizeof(buf), spec, str);
        } else if (c == 'c') {
            n = snprintf(buf, sizeof(buf), spec, (int)(arg(ctx, next++) & 0xFF));
        } else if (c == 'd' || c == 'i') {
            n = snprintf(buf, sizeof(buf), spec, (int)arg(ctx, next++));
        } else if (c == 'p') {
            n = snprintf(buf, sizeof(buf), "%08x", arg(ctx, next++));
        } else {
            n = snprintf(buf, sizeof(buf), spec, (unsigned)arg(ctx, next++));
        }
        if (n > 0) append(out, cap, &len, buf, (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1);
    }
    if (cap) out[len < cap ? len : cap - 1] = 0;
    return len;
}

static void bios_a0(CPUContext* ctx, uint32_t fn) {
    uint32_t a0 = ctx->r[A0], a1 = ctx->r[A1], a2 = ctx->r[A2], i;
    switch (fn) {
        case 0x13: /* setjmp: ra, sp, fp, s0-s7, gp */
            mem_write32(a0 + 0, ctx->r[31]);
            mem_write32(a0 + 4, ctx->r[29]);
            mem_write32(a0 + 8, ctx->r[30]);
            for (i = 0; i < 8; ++i) mem_write32(a0 + 12 + 4 * i, ctx->r[16 + i]);
            mem_write32(a0 + 44, ctx->r[28]);
            ctx->r[V0] = 0;
            break;
        case 0x14: /* longjmp: recompiled code cannot jump into another
                      function's middle, so a game that uses it stops here. */
            fprintf(stderr, "[nativetm] longjmp to %08X is not supported\n", mem_read32(a0));
            abort();
        case 0x17: { /* strcmp */
            for (i = 0;; ++i) {
                uint8_t x = mem_read8(a0 + i), y = mem_read8(a1 + i);
                if (x != y || !x) {
                    ctx->r[V0] = (uint32_t)((int)x - (int)y);
                    break;
                }
            }
            break;
        }
        case 0x19: /* strcpy */
            for (i = 0;; ++i) {
                uint8_t x = mem_read8(a1 + i);
                mem_write8(a0 + i, x);
                if (!x) break;
            }
            ctx->r[V0] = a0;
            break;
        case 0x1B: /* strlen */
            ctx->r[V0] = guest_strlen(a0);
            break;
        case 0x28: /* bzero */
            for (i = 0; i < a1; ++i) mem_write8(a0 + i, 0);
            ctx->r[V0] = a0;
            break;
        case 0x2A: /* memcpy */
            for (i = 0; i < a2; ++i) mem_write8(a0 + i, mem_read8(a1 + i));
            ctx->r[V0] = a0;
            break;
        case 0x2B: /* memset */
            for (i = 0; i < a2; ++i) mem_write8(a0 + i, (uint8_t)a1);
            ctx->r[V0] = a0;
            break;
        case 0x48: /* SendGP1Command */
            gpu_gp1_write(a0);
            break;
        case 0x49: /* GPU_cw: one GP0 command word */
            gpu_gp0_write(a0);
            break;
        case 0x72: /* CdRemove: nothing to undo */
            ctx->r[V0] = 0;
            break;
        case 0x3C: /* putchar */
            putchar((int)(a0 & 0xFF));
            ctx->r[V0] = a0;
            break;
        case 0x3F: { /* printf */
            char out[1024];
            size_t n = rt_bios_format(ctx, out, sizeof(out));
            fputs(out, stdout);
            ctx->r[V0] = (uint32_t)n;
            break;
        }
        default:
            if (bios_libc_a0(ctx, fn) || bios_card_a0(ctx, fn)) break;
            rt_log_once("BIOS function A0:%02X not implemented", fn);
            ctx->r[V0] = 0;
            break;
    }
}

static void bios_b0(CPUContext* ctx, uint32_t fn) {
    uint32_t a0 = ctx->r[A0], i;
    switch (fn) {
        case 0x3D: /* putchar */
            putchar((int)(a0 & 0xFF));
            ctx->r[V0] = a0;
            break;
        case 0x35: { /* write(fd, buf, len): the console's stdout is fd 1 */
            uint32_t buf = ctx->r[A1], len = ctx->r[A2];
            if (a0 == 1)
                for (i = 0; i < len; ++i) putchar(mem_read8(buf + i));
            ctx->r[V0] = len;
            break;
        }
        /* Files: NativeTM has no BIOS devices (games read the disc through the
           CD-ROM library), so installing a driver fails and file calls on any
           device fail cleanly instead of handing back a handle. */
        case 0x47: /* AddDrv */
        case 0x48: /* DelDrv */
            ctx->r[V0] = 0;
            break;
        case 0x32: /* open */
        case 0x33: /* lseek */
        case 0x34: /* read */
        case 0x36: /* close */
            ctx->r[V0] = 0xFFFFFFFFu;
            break;
        case 0x56: /* GetC0Table: where the kernel's C0 table lives */
            ctx->r[V0] = 0x674;
            break;
        case 0x57: /* GetB0Table */
            ctx->r[V0] = 0x874;
            break;
        case 0x3F: /* puts */
            for (i = 0; mem_read8(a0 + i); ++i) putchar(mem_read8(a0 + i));
            putchar('\n');
            ctx->r[V0] = 0;
            break;
        default:
            rt_log_once("BIOS function B0:%02X not implemented", fn);
            ctx->r[V0] = 0;
            break;
    }
}

/* NATIVETM_TRACE_BIOS=1 prints every BIOS call with its arguments and result. */
static int trace_bios(void) {
    static int on = -1;
    if (on < 0) {
        const char* v = getenv("NATIVETM_TRACE_BIOS");
        on = v && *v && *v != '0';
    }
    return on;
}

static void bios_dispatch(CPUContext* ctx, uint32_t table, uint32_t fn);

void rt_bios_call(CPUContext* ctx, uint32_t table) {
    uint32_t fn = ctx->r[T1] & 0xFF;
    if (!trace_bios()) {
        bios_dispatch(ctx, table, fn);
        return;
    }
    uint32_t a0 = ctx->r[A0], a1 = ctx->r[A1], a2 = ctx->r[A2], a3 = ctx->a3, ra = ctx->ra;
    bios_dispatch(ctx, table, fn);
    fprintf(stderr, "[bios] %02X:%02X(%08X, %08X, %08X, %08X) = %08X  from %08X\n", table, fn, a0, a1, a2, a3,
            ctx->r[V0], ra);
}

static void bios_dispatch(CPUContext* ctx, uint32_t table, uint32_t fn) {
    rt_safe_point();
    switch (table) {
        case 0xA0: bios_a0(ctx, fn); break;
        case 0xB0:
            if (!timing_bios_b0(ctx, fn) && !sio_bios_b0(ctx, fn) && !bios_card_b0(ctx, fn)) bios_b0(ctx, fn);
            break;
        default:
            if (timing_bios_c0(ctx, fn)) break;
            rt_log_once("BIOS function C0:%02X not implemented", fn);
            ctx->r[V0] = 0;
            break;
    }
}
