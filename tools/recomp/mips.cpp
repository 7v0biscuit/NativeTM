#include "mips.h"

namespace {

Op decode_special(uint32_t funct) {
    switch (funct) {
        case 0x00: return Op::SLL;
        case 0x02: return Op::SRL;
        case 0x03: return Op::SRA;
        case 0x04: return Op::SLLV;
        case 0x06: return Op::SRLV;
        case 0x07: return Op::SRAV;
        case 0x08: return Op::JR;
        case 0x09: return Op::JALR;
        case 0x0C: return Op::SYSCALL;
        case 0x0D: return Op::BREAK;
        case 0x10: return Op::MFHI;
        case 0x11: return Op::MTHI;
        case 0x12: return Op::MFLO;
        case 0x13: return Op::MTLO;
        case 0x18: return Op::MULT;
        case 0x19: return Op::MULTU;
        case 0x1A: return Op::DIV;
        case 0x1B: return Op::DIVU;
        case 0x20: return Op::ADD;
        case 0x21: return Op::ADDU;
        case 0x22: return Op::SUB;
        case 0x23: return Op::SUBU;
        case 0x24: return Op::AND;
        case 0x25: return Op::OR;
        case 0x26: return Op::XOR;
        case 0x27: return Op::NOR;
        case 0x2A: return Op::SLT;
        case 0x2B: return Op::SLTU;
        default: return Op::INVALID;
    }
}

Op decode_regimm(uint32_t rt) {
    switch (rt) {
        case 0x00: return Op::BLTZ;
        case 0x01: return Op::BGEZ;
        case 0x10: return Op::BLTZAL;
        case 0x11: return Op::BGEZAL;
        default: return Op::INVALID;
    }
}

Op decode_cop0(uint32_t raw) {
    uint32_t rs = (raw >> 21) & 0x1F;
    if (rs == 0x00) return Op::MFC0;
    if (rs == 0x04) return Op::MTC0;
    if (rs == 0x10 && (raw & 0x3F) == 0x10) return Op::RFE;
    return Op::INVALID;
}

Op decode_cop2(uint32_t raw) {
    if (raw & (1u << 25)) return Op::GTE_CMD;
    switch ((raw >> 21) & 0x1F) {
        case 0x00: return Op::MFC2;
        case 0x02: return Op::CFC2;
        case 0x04: return Op::MTC2;
        case 0x06: return Op::CTC2;
        default: return Op::INVALID;
    }
}

Op decode_primary(uint32_t raw) {
    switch (raw >> 26) {
        case 0x00: return decode_special(raw & 0x3F);
        case 0x01: return decode_regimm((raw >> 16) & 0x1F);
        case 0x02: return Op::J;
        case 0x03: return Op::JAL;
        case 0x04: return Op::BEQ;
        case 0x05: return Op::BNE;
        case 0x06: return Op::BLEZ;
        case 0x07: return Op::BGTZ;
        case 0x08: return Op::ADDI;
        case 0x09: return Op::ADDIU;
        case 0x0A: return Op::SLTI;
        case 0x0B: return Op::SLTIU;
        case 0x0C: return Op::ANDI;
        case 0x0D: return Op::ORI;
        case 0x0E: return Op::XORI;
        case 0x0F: return Op::LUI;
        case 0x10: return decode_cop0(raw);
        case 0x12: return decode_cop2(raw);
        case 0x20: return Op::LB;
        case 0x21: return Op::LH;
        case 0x22: return Op::LWL;
        case 0x23: return Op::LW;
        case 0x24: return Op::LBU;
        case 0x25: return Op::LHU;
        case 0x26: return Op::LWR;
        case 0x28: return Op::SB;
        case 0x29: return Op::SH;
        case 0x2A: return Op::SWL;
        case 0x2B: return Op::SW;
        case 0x2E: return Op::SWR;
        case 0x32: return Op::LWC2;
        case 0x3A: return Op::SWC2;
        default: return Op::INVALID;
    }
}

}  // namespace

Insn decode(uint32_t raw, uint32_t pc) {
    Insn i;
    i.raw = raw;
    i.pc = pc;
    i.op = decode_primary(raw);
    i.rs = (raw >> 21) & 0x1F;
    i.rt = (raw >> 16) & 0x1F;
    i.rd = (raw >> 11) & 0x1F;
    i.sa = (raw >> 6) & 0x1F;
    i.uimm = raw & 0xFFFF;
    i.simm = static_cast<int16_t>(raw & 0xFFFF);
    if (i.op == Op::J || i.op == Op::JAL) {
        i.target = ((pc + 4) & 0xF0000000u) | ((raw & 0x03FFFFFFu) << 2);
    } else if (is_branch(i.op)) {
        i.target = pc + 4 + (static_cast<uint32_t>(i.simm) << 2);
    }
    return i;
}

bool is_branch(Op op) {
    switch (op) {
        case Op::BEQ: case Op::BNE: case Op::BLEZ: case Op::BGTZ:
        case Op::BLTZ: case Op::BGEZ: case Op::BLTZAL: case Op::BGEZAL:
            return true;
        default:
            return false;
    }
}

bool is_jump(Op op) {
    return op == Op::J || op == Op::JAL || op == Op::JR || op == Op::JALR;
}

bool has_delay_slot(Op op) { return is_branch(op) || is_jump(op); }

const char* op_name(Op op) {
    static const char* const names[] = {
        "invalid",
        "sll", "srl", "sra", "sllv", "srlv", "srav", "jr", "jalr", "syscall", "break",
        "mfhi", "mthi", "mflo", "mtlo", "mult", "multu", "div", "divu",
        "add", "addu", "sub", "subu", "and", "or", "xor", "nor", "slt", "sltu",
        "bltz", "bgez", "bltzal", "bgezal",
        "j", "jal", "beq", "bne", "blez", "bgtz",
        "addi", "addiu", "slti", "sltiu", "andi", "ori", "xori", "lui",
        "lb", "lh", "lwl", "lw", "lbu", "lhu", "lwr", "sb", "sh", "swl", "sw", "swr",
        "mfc0", "mtc0", "rfe",
        "mfc2", "cfc2", "mtc2", "ctc2", "gte", "lwc2", "swc2",
    };
    static_assert(sizeof(names) / sizeof(names[0]) == static_cast<int>(Op::SWC2) + 1,
                  "op_name table out of sync with Op");
    return names[static_cast<int>(op)];
}
