// MIPS R3000A instruction decoder.
#pragma once
#include <cstdint>

enum class Op {
    INVALID,
    // SPECIAL
    SLL, SRL, SRA, SLLV, SRLV, SRAV, JR, JALR, SYSCALL, BREAK,
    MFHI, MTHI, MFLO, MTLO, MULT, MULTU, DIV, DIVU,
    ADD, ADDU, SUB, SUBU, AND, OR, XOR, NOR, SLT, SLTU,
    // REGIMM
    BLTZ, BGEZ, BLTZAL, BGEZAL,
    // Primary
    J, JAL, BEQ, BNE, BLEZ, BGTZ,
    ADDI, ADDIU, SLTI, SLTIU, ANDI, ORI, XORI, LUI,
    LB, LH, LWL, LW, LBU, LHU, LWR, SB, SH, SWL, SW, SWR,
    // Coprocessors
    MFC0, MTC0, RFE,
    MFC2, CFC2, MTC2, CTC2, GTE_CMD, LWC2, SWC2,
};

struct Insn {
    uint32_t raw = 0;
    uint32_t pc = 0;
    Op op = Op::INVALID;
    uint8_t rs = 0, rt = 0, rd = 0, sa = 0;
    int32_t simm = 0;     // sign-extended 16-bit immediate
    uint32_t uimm = 0;    // zero-extended 16-bit immediate
    uint32_t target = 0;  // absolute target for branches and J/JAL
};

Insn decode(uint32_t raw, uint32_t pc);

// Conditional branches (BEQ, BNE, BLEZ, BGTZ, BLTZ, BGEZ, BLTZAL, BGEZAL).
bool is_branch(Op op);
// Unconditional jumps (J, JAL, JR, JALR).
bool is_jump(Op op);
bool has_delay_slot(Op op);
const char* op_name(Op op);
