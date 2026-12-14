#include "../testing.h"
#include "mips.h"

TEST(decodes_jal_absolute_target) {
    Insn i = decode(0x0C004000, 0x80010000);
    CHECK(i.op == Op::JAL);
    CHECK_EQ(i.target, 0x80010000u);
    CHECK(has_delay_slot(i.op));
    CHECK(is_jump(i.op));
}

TEST(decodes_beq_backwards_offset) {
    Insn i = decode(0x1000FFFF, 0x80010000);  // beq zero, zero, -1
    CHECK(i.op == Op::BEQ);
    CHECK_EQ(i.target, 0x80010000u);
    CHECK(is_branch(i.op));
}

TEST(decodes_addiu_fields) {
    Insn i = decode(0x27BDFFE8, 0);  // addiu sp, sp, -24
    CHECK(i.op == Op::ADDIU);
    CHECK_EQ(int(i.rs), 29);
    CHECK_EQ(int(i.rt), 29);
    CHECK_EQ(i.simm, -24);
    CHECK_EQ(i.uimm, 0xFFE8u);
}

TEST(decodes_special_ops) {
    CHECK(decode(0x03E00008, 0).op == Op::JR);      // jr ra
    CHECK(decode(0x0040F809, 0).op == Op::JALR);    // jalr v0
    CHECK(decode(0x00851021, 0).op == Op::ADDU);    // addu v0, a0, a1
    Insn sll = decode(0x00041080, 0);               // sll v0, a0, 2
    CHECK(sll.op == Op::SLL);
    CHECK_EQ(int(sll.sa), 2);
    CHECK_EQ(int(sll.rd), 2);
    CHECK(decode(0x0000000C, 0).op == Op::SYSCALL);
    CHECK(decode(0x0085001A, 0).op == Op::DIV);
}

TEST(decodes_regimm_branches) {
    CHECK(decode(0x04800001, 0).op == Op::BLTZ);
    CHECK(decode(0x04810001, 0).op == Op::BGEZ);
    CHECK(decode(0x04900001, 0).op == Op::BLTZAL);
    CHECK(decode(0x04910001, 0).op == Op::BGEZAL);
}

TEST(decodes_loads_and_stores) {
    CHECK(decode(0x8C820004, 0).op == Op::LW);
    CHECK(decode(0x88820003, 0).op == Op::LWL);
    CHECK(decode(0x98820000, 0).op == Op::LWR);
    CHECK(decode(0xAC820004, 0).op == Op::SW);
    CHECK(decode(0xB8820000, 0).op == Op::SWR);
    CHECK(decode(0x90820000, 0).op == Op::LBU);
}

TEST(decodes_coprocessor_ops) {
    CHECK(decode(0x40026000, 0).op == Op::MFC0);  // mfc0 v0, $12
    CHECK(decode(0x40826000, 0).op == Op::MTC0);
    CHECK(decode(0x42000010, 0).op == Op::RFE);
    CHECK(decode(0x48024800, 0).op == Op::MFC2);
    CHECK(decode(0x48C24800, 0).op == Op::CTC2);
    Insn gte = decode(0x4A180001, 0);  // RTPS
    CHECK(gte.op == Op::GTE_CMD);
    CHECK(decode(0xC8820000, 0).op == Op::LWC2);
    CHECK(decode(0xE8820000, 0).op == Op::SWC2);
}

TEST(unknown_encoding_is_invalid) {
    CHECK(decode(0xFC000000, 0).op == Op::INVALID);
    CHECK(decode(0x0000003F, 0).op == Op::INVALID);
}

TEST(classifies_control_flow) {
    CHECK(!has_delay_slot(Op::ADDU));
    CHECK(has_delay_slot(Op::JR));
    CHECK(has_delay_slot(Op::BNE));
    CHECK(!is_branch(Op::J));
    CHECK(is_jump(Op::JALR));
}

int main() { return run_all_tests(); }
