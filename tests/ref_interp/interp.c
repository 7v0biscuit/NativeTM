#include "interp.h"

#include "psx_cpu_ops.h"

#define RS ((ins >> 21) & 31)
#define RT ((ins >> 16) & 31)
#define RD ((ins >> 11) & 31)
#define SA ((ins >> 6) & 31)
#define SIMM ((uint32_t)(int32_t)(int16_t)(ins & 0xFFFF))
#define UIMM (ins & 0xFFFF)

int interp_run(CPUContext* ctx, uint32_t exit_pc, uint64_t max_steps) {
    uint32_t* r = ctx->r;
    uint32_t pc = ctx->pc;
    uint32_t next = pc + 4;
    uint64_t steps;
    for (steps = 0; steps < max_steps; ++steps) {
        if (pc == exit_pc) {
            ctx->pc = pc;
            return 0;
        }
        uint32_t vec = pc & 0x1FFFFFFFu;
        if (vec == 0xA0 || vec == 0xB0 || vec == 0xC0) {
            rt_bios_call(ctx, vec);
            pc = r[31];
            next = pc + 4;
            continue;
        }
        uint32_t ins = mem_read32(pc);
        uint32_t after = next + 4; /* where execution goes after this instruction's successor */
        uint32_t addr = r[RS] + SIMM;
        switch (ins >> 26) {
            case 0x00:
                switch (ins & 0x3F) {
                    case 0x00: r[RD] = r[RT] << SA; break;
                    case 0x02: r[RD] = r[RT] >> SA; break;
                    case 0x03: r[RD] = (uint32_t)((int32_t)r[RT] >> SA); break;
                    case 0x04: r[RD] = r[RT] << (r[RS] & 31); break;
                    case 0x06: r[RD] = r[RT] >> (r[RS] & 31); break;
                    case 0x07: r[RD] = (uint32_t)((int32_t)r[RT] >> (r[RS] & 31)); break;
                    case 0x08: after = r[RS]; break;
                    case 0x09: { uint32_t t = r[RS]; r[RD] = pc + 8; after = t; break; }
                    case 0x0C: rt_syscall(ctx, pc); break;
                    case 0x0D: rt_break(ctx, pc, (ins >> 6) & 0xFFFFF); break;
                    case 0x10: r[RD] = ctx->hi; break;
                    case 0x11: ctx->hi = r[RS]; break;
                    case 0x12: r[RD] = ctx->lo; break;
                    case 0x13: ctx->lo = r[RS]; break;
                    case 0x18: rt_mult(ctx, r[RS], r[RT]); break;
                    case 0x19: rt_multu(ctx, r[RS], r[RT]); break;
                    case 0x1A: rt_div(ctx, r[RS], r[RT]); break;
                    case 0x1B: rt_divu(ctx, r[RS], r[RT]); break;
                    case 0x20: case 0x21: r[RD] = r[RS] + r[RT]; break;
                    case 0x22: case 0x23: r[RD] = r[RS] - r[RT]; break;
                    case 0x24: r[RD] = r[RS] & r[RT]; break;
                    case 0x25: r[RD] = r[RS] | r[RT]; break;
                    case 0x26: r[RD] = r[RS] ^ r[RT]; break;
                    case 0x27: r[RD] = ~(r[RS] | r[RT]); break;
                    case 0x2A: r[RD] = (int32_t)r[RS] < (int32_t)r[RT]; break;
                    case 0x2B: r[RD] = r[RS] < r[RT]; break;
                    default: rt_invalid(ctx, pc, ins);
                }
                break;
            case 0x01: {
                uint32_t rt = RT;
                int taken;
                if (rt == 0x00 || rt == 0x10) taken = (int32_t)r[RS] < 0;
                else if (rt == 0x01 || rt == 0x11) taken = (int32_t)r[RS] >= 0;
                else { rt_invalid(ctx, pc, ins); taken = 0; }
                if (rt & 0x10) r[31] = pc + 8;
                if (taken) after = next + (SIMM << 2);
                break;
            }
            case 0x02: after = (next & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;
            case 0x03: r[31] = pc + 8; after = (next & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;
            case 0x04: if (r[RS] == r[RT]) after = next + (SIMM << 2); break;
            case 0x05: if (r[RS] != r[RT]) after = next + (SIMM << 2); break;
            case 0x06: if ((int32_t)r[RS] <= 0) after = next + (SIMM << 2); break;
            case 0x07: if ((int32_t)r[RS] > 0) after = next + (SIMM << 2); break;
            case 0x08: case 0x09: r[RT] = r[RS] + SIMM; break;
            case 0x0A: r[RT] = (int32_t)r[RS] < (int32_t)SIMM; break;
            case 0x0B: r[RT] = r[RS] < SIMM; break;
            case 0x0C: r[RT] = r[RS] & UIMM; break;
            case 0x0D: r[RT] = r[RS] | UIMM; break;
            case 0x0E: r[RT] = r[RS] ^ UIMM; break;
            case 0x0F: r[RT] = UIMM << 16; break;
            case 0x10:
                if (RS == 0x00) r[RT] = rt_mfc0(ctx, (int)RD);
                else if (RS == 0x04) rt_mtc0(ctx, (int)RD, r[RT]);
                else if (RS == 0x10 && (ins & 0x3F) == 0x10) rt_rfe(ctx);
                else rt_invalid(ctx, pc, ins);
                break;
            case 0x12:
                if (ins & (1u << 25)) rt_gte_command(ctx, ins);
                else if (RS == 0x00) r[RT] = rt_mfc2(ctx, (int)RD);
                else if (RS == 0x02) r[RT] = rt_cfc2(ctx, (int)RD);
                else if (RS == 0x04) rt_mtc2(ctx, (int)RD, r[RT]);
                else if (RS == 0x06) rt_ctc2(ctx, (int)RD, r[RT]);
                else rt_invalid(ctx, pc, ins);
                break;
            case 0x20: r[RT] = (uint32_t)(int32_t)(int8_t)mem_read8(addr); break;
            case 0x21: r[RT] = (uint32_t)(int32_t)(int16_t)mem_read16(addr); break;
            case 0x22: r[RT] = rt_lwl(r[RT], addr); break;
            case 0x23: r[RT] = mem_read32(addr); break;
            case 0x24: r[RT] = mem_read8(addr); break;
            case 0x25: r[RT] = mem_read16(addr); break;
            case 0x26: r[RT] = rt_lwr(r[RT], addr); break;
            case 0x28: mem_write8(addr, (uint8_t)r[RT]); break;
            case 0x29: mem_write16(addr, (uint16_t)r[RT]); break;
            case 0x2A: rt_swl(r[RT], addr); break;
            case 0x2B: mem_write32(addr, r[RT]); break;
            case 0x2E: rt_swr(r[RT], addr); break;
            case 0x32: rt_mtc2(ctx, (int)RT, mem_read32(addr)); break;
            case 0x3A: mem_write32(addr, rt_mfc2(ctx, (int)RT)); break;
            default: rt_invalid(ctx, pc, ins);
        }
        r[0] = 0;
        pc = next;
        next = after;
    }
    ctx->pc = pc;
    return -1;
}
