#include <stdio.h>
#include <stdlib.h>

#include "psx_runtime.h"

static RtCalls s_calls;
RtCalls* rt_calls = &s_calls;

void rt_return_far(uint32_t ra) {
    for (int d = s_calls.depth - 2; d >= s_calls.base; --d)
        if (s_calls.links[d] == ra) { s_calls.unwind = ra; return; }
}

/* Code the game unpacked at run time, or a switch case the recompiler missed:
   the player asks for it to be saved, recompiles it and starts the game again. */
static void capture_missing(uint32_t target) {
    const char* dir = getenv("NATIVETM_CAPTURE_DIR");
    if (dir && rt_capture_code(target, dir) == 0) {
        printf("[nativetm] captured new game code at %08X\n", target);
        fflush(stdout);
        exit(RT_EXIT_CAPTURED);
    }
}

void rt_call_indirect(CPUContext* ctx, uint32_t target) {
    uint32_t vec = target & 0x1FFFFFFFu;
    if (vec == 0xA0 || vec == 0xB0 || vec == 0xC0) {
        rt_bios_call(ctx, vec);
        return;
    }
    RecompFunc fn = recomp_lookup(target);
    if (!fn) fn = recomp_lookup((target & 0x1FFFFFFFu) | 0x80000000u);
    if (!fn) {
        capture_missing(target);
        fprintf(stderr, "[nativetm] no recompiled function at %08X (add it as an entry in the game config)\n",
                target);
        abort();
    }
    fn(ctx);
}

int rt_jr_is_return(const CPUContext* ctx, uint32_t target) {
    if (ctx->ra == target) return 1;
    int d = s_calls.depth < RT_CALL_DEPTH ? s_calls.depth : RT_CALL_DEPTH;
    while (d-- > 0)
        if (s_calls.links[d] == target) return 1;
    return 0;
}

void rt_jr_external(CPUContext* ctx, uint32_t target) {
    uint32_t vec = target & 0x1FFFFFFFu;
    if (vec == 0xA0 || vec == 0xB0 || vec == 0xC0) {
        rt_bios_call(ctx, vec);
        return;
    }
    RecompFunc fn = recomp_lookup(target);
    if (!fn) fn = recomp_lookup(vec | 0x80000000u);
    if (fn) {
        fn(ctx);
        return;
    }
    if (!rt_jr_is_return(ctx, target)) capture_missing(target);
    rt_return(target);
    rt_log_once("jr to %08X treated as a return", target);
}

void rt_syscall(CPUContext* ctx, uint32_t pc) {
    /* a0 selects the function: 1 = EnterCriticalSection, 2 = ExitCriticalSection. */
    switch (ctx->r[4]) {
        case 1: /* EnterCriticalSection: disable interrupts, report whether they were on */
            ctx->r[2] = (ctx->cop0[12] & 0x401u) == 0x401u;
            ctx->cop0[12] &= ~0x401u;
            break;
        case 2: /* ExitCriticalSection */
            ctx->cop0[12] |= 0x401u;
            break;
        default:
            rt_log_once("unhandled syscall, a0 = %u", ctx->r[4]);
            break;
    }
    (void)pc;
}

void rt_break(CPUContext* ctx, uint32_t pc, uint32_t code) {
    (void)ctx;
    (void)code;
    rt_log_once("break instruction reached at %08X", pc);
}

void rt_invalid(CPUContext* ctx, uint32_t pc, uint32_t raw) {
    (void)ctx;
    fprintf(stderr, "[nativetm] invalid instruction %08X at %08X\n", raw, pc);
    abort();
}
