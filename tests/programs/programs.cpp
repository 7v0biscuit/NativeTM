#include "programs.h"

#include <utility>

#include "asm.h"

namespace {

constexpr uint32_t kBase = 0x80010000;
constexpr uint32_t kData = 0x80100000;  // free RAM used as scratch data

// Program skeleton: s7 counts failed checks and becomes v0 at the end.
struct Prog {
    Asm a{kBase};
    int checks = 0;

    void begin() {
        a.addiu(SP, SP, -32);
        a.sw(RA, 28, SP);
        a.move(S7, ZERO);
    }
    void end() {
        a.move(V0, S7);
        a.lw(RA, 28, SP);
        a.jr(RA);
        a.addiu(SP, SP, 32);
    }
    // Counts a failure unless r == value. Uses t9.
    void expect(Reg r, uint32_t value) {
        std::string ok = "check_ok_" + std::to_string(checks++);
        a.li(T9, value);
        a.beq(r, T9, ok);
        a.nop();
        a.addiu(S7, S7, 1);
        a.label(ok);
    }
};

void alu(Prog& p) {
    Asm& a = p.a;
    p.begin();
    a.li(T0, 7); a.li(T1, 6); a.mult(T0, T1); a.mflo(T2);
    p.expect(T2, 42);
    a.li(T0, 0xFFFFFFFD); a.li(T1, 5); a.mult(T0, T1); a.mflo(T2); a.mfhi(T3);
    p.expect(T2, 0xFFFFFFF1); p.expect(T3, 0xFFFFFFFF);
    a.li(T0, 0xFFFFFFFF); a.multu(T0, T0); a.mflo(T2); a.mfhi(T3);
    p.expect(T2, 1); p.expect(T3, 0xFFFFFFFE);
    a.li(T0, 0xFFFFFFF9); a.li(T1, 2); a.div(T0, T1); a.mflo(T2); a.mfhi(T3);
    p.expect(T2, 0xFFFFFFFD); p.expect(T3, 0xFFFFFFFF);
    a.div(T0, ZERO); a.mflo(T2); a.mfhi(T3);  // divide by zero
    p.expect(T2, 1); p.expect(T3, 0xFFFFFFF9);
    a.li(T0, 0x80000000); a.li(T1, 0xFFFFFFFF); a.div(T0, T1); a.mflo(T2); a.mfhi(T3);
    p.expect(T2, 0x80000000); p.expect(T3, 0);
    a.li(T0, 0xFFFFFFFF); a.addiu(T1, ZERO, 16); a.divu(T0, T1); a.mflo(T2); a.mfhi(T3);
    p.expect(T2, 0x0FFFFFFF); p.expect(T3, 15);
    a.li(T0, 0x80000000);
    a.sra(T1, T0, 4); p.expect(T1, 0xF8000000);
    a.srl(T1, T0, 4); p.expect(T1, 0x08000000);
    a.addiu(T2, ZERO, 1); a.sll(T1, T2, 31); p.expect(T1, 0x80000000);
    a.addiu(T3, ZERO, 36);  // variable shifts use the low 5 bits: 36 -> 4
    a.srav(T1, T0, T3); p.expect(T1, 0xF8000000);
    a.srlv(T1, T0, T3); p.expect(T1, 0x08000000);
    a.sllv(T1, T2, T3); p.expect(T1, 16);
    a.addiu(T0, ZERO, -1); a.addiu(T1, ZERO, 1);
    a.slt(T2, T0, T1); p.expect(T2, 1);
    a.sltu(T2, T0, T1); p.expect(T2, 0);
    a.addiu(T0, ZERO, -5); a.slti(T2, T0, -4); p.expect(T2, 1);
    a.addiu(T0, ZERO, 5); a.sltiu(T2, T0, -1); p.expect(T2, 1);  // -1 sign-extends to 0xFFFFFFFF
    a.nor(T2, ZERO, ZERO); p.expect(T2, 0xFFFFFFFF);
    a.ori(T0, ZERO, 0xFF00); a.xori(T2, T0, 0x0FF0); p.expect(T2, 0xF0F0);
    a.li(T0, 0xFFFFFFFF); a.andi(T2, T0, 0x8000); p.expect(T2, 0x8000);  // zero-extended
    a.addiu(T0, ZERO, 5); a.addiu(T2, T0, -10); p.expect(T2, 0xFFFFFFFB);
    a.addi(T2, T0, 3); p.expect(T2, 8);
    a.lui(T2, 0x1234); p.expect(T2, 0x12340000);
    a.addiu(T0, ZERO, 3); a.addiu(T1, ZERO, 5);
    a.subu(T2, T0, T1); p.expect(T2, 0xFFFFFFFE);
    a.sub(T2, T1, T0); p.expect(T2, 2);
    a.add(T2, T0, T1); p.expect(T2, 8);
    a.and_(T2, T0, T1); p.expect(T2, 1);
    a.or_(T2, T0, T1); p.expect(T2, 7);
    a.xor_(T2, T0, T1); p.expect(T2, 6);
    a.mthi(T0); a.mtlo(T1); a.mfhi(T2); a.mflo(T3);
    p.expect(T2, 3); p.expect(T3, 5);
    a.addiu(ZERO, T0, 9);  // writes to $zero are ignored
    p.expect(ZERO, 0);
    p.end();
}

void branches(Prog& p) {
    Asm& a = p.a;
    p.begin();
    // Sum 1..10 with a counted loop.
    a.addiu(T0, ZERO, 10); a.move(T1, ZERO);
    a.label("sum");
    a.addu(T1, T1, T0);
    a.addiu(T0, T0, -1);
    a.bgtz(T0, "sum");
    a.nop();
    p.expect(T1, 55);
    // Each branch kind, taken.
    a.move(T2, ZERO);
    a.blez(ZERO, "b1"); a.nop(); a.addiu(S7, S7, 1); a.label("b1");
    a.addiu(T0, ZERO, -1);
    a.bltz(T0, "b2"); a.nop(); a.addiu(S7, S7, 1); a.label("b2");
    a.bgez(ZERO, "b3"); a.nop(); a.addiu(S7, S7, 1); a.label("b3");
    a.beq(T0, T0, "b4"); a.nop(); a.addiu(S7, S7, 1); a.label("b4");
    a.bne(T0, ZERO, "b5"); a.nop(); a.addiu(S7, S7, 1); a.label("b5");
    // Not taken: the delay slot still runs.
    a.addiu(T1, ZERO, 1);
    a.beq(ZERO, T1, "never");
    a.addiu(T2, T2, 1);
    p.expect(T2, 1);
    // The delay slot overwrites the register the branch tested.
    a.addiu(T0, ZERO, 1);
    a.bne(T0, ZERO, "b6");
    a.move(T0, ZERO);
    a.addiu(S7, S7, 1);
    a.label("b6");
    p.expect(T0, 0);
    // Unconditional jump forward inside the function.
    a.j("b7");
    a.addiu(T3, ZERO, 5);
    a.addiu(S7, S7, 1);
    a.label("b7");
    p.expect(T3, 5);
    // A branch whose target is its own delay slot: the slot runs twice.
    a.move(T4, ZERO);
    a.beq(ZERO, ZERO, "slot");
    a.label("slot");
    a.addiu(T4, T4, 1);
    p.expect(T4, 2);
    p.end();
    a.label("never");
    a.addiu(S7, S7, 100);
    a.jr(RA);
    a.nop();
}

void memory(Prog& p) {
    Asm& a = p.a;
    p.begin();
    a.li(T0, kData);
    a.li(T1, 0xCAFEF00D); a.sw(T1, 0, T0); a.lw(T2, 0, T0); p.expect(T2, 0xCAFEF00D);
    a.li(T1, 0x8001); a.sh(T1, 4, T0);
    a.lh(T2, 4, T0); p.expect(T2, 0xFFFF8001);
    a.lhu(T2, 4, T0); p.expect(T2, 0x8001);
    a.addiu(T1, ZERO, 0x80); a.sb(T1, 6, T0);
    a.lb(T2, 6, T0); p.expect(T2, 0xFFFFFF80);
    a.lbu(T2, 6, T0); p.expect(T2, 0x80);
    a.addiu(T3, T0, 8); a.lw(T2, -8, T3); p.expect(T2, 0xCAFEF00D);  // negative offset
    // Unaligned word load of bytes 11 22 33 44 starting at data+0x11.
    a.li(T1, 0x33221100); a.sw(T1, 0x10, T0);
    a.li(T1, 0x77665544); a.sw(T1, 0x14, T0);
    a.move(T2, ZERO);
    a.lwl(T2, 0x14, T0);
    a.lwr(T2, 0x11, T0);
    p.expect(T2, 0x44332211);
    // Unaligned word store at data+0x21.
    a.sw(ZERO, 0x20, T0); a.sw(ZERO, 0x24, T0);
    a.li(T1, 0xDEADBEEF);
    a.swr(T1, 0x21, T0);
    a.swl(T1, 0x24, T0);
    a.lw(T2, 0x20, T0); p.expect(T2, 0xADBEEF00);
    a.lw(T2, 0x24, T0); p.expect(T2, 0x000000DE);
    // KSEG1 is the same RAM as KSEG0.
    a.li(T3, kData + 0x20000000);
    a.li(T1, 0x5A5A1234); a.sw(T1, 0x30, T3);
    a.lw(T2, 0x30, T0); p.expect(T2, 0x5A5A1234);
    // Scratchpad.
    a.li(T3, 0x1F800000);
    a.li(T1, 0x0BADBEEF); a.sw(T1, 8, T3); a.lw(T2, 8, T3); p.expect(T2, 0x0BADBEEF);
    // Loads into $zero still happen but change nothing.
    a.lw(ZERO, 0, T0); p.expect(ZERO, 0);
    // Coprocessor registers.
    a.li(T1, 0x00001234); a.mtc2(T1, 9); a.mfc2(T2, 9); p.expect(T2, 0x1234);
    a.li(T1, 0x00055555); a.ctc2(T1, 24); a.cfc2(T2, 24); p.expect(T2, 0x55555);
    a.li(T1, 0x10000401); a.mtc0(T1, 12); a.mfc0(T2, 12); p.expect(T2, 0x10000401);
    a.lwc2(0, 0, T0); a.swc2(0, 0x40, T0); a.lw(T2, 0x40, T0); p.expect(T2, 0xCAFEF00D);  // VXY0 holds 32 bits
    p.end();
}

void calls(Prog& p) {
    Asm& a = p.a;
    p.begin();
    a.jal("fact");
    a.addiu(A0, ZERO, 5);
    a.move(T0, V0);
    p.expect(T0, 120);
    a.jal("tail");
    a.addiu(A0, ZERO, 21);
    a.move(T0, V0);
    p.expect(T0, 42);
    a.move(T5, ZERO);
    a.addiu(T0, ZERO, -1);
    a.bltzal(T0, "set77");
    a.nop();
    p.expect(T5, 77);
    a.bgezal(T0, "set77_again");  // not taken
    a.nop();
    p.expect(T5, 77);
    p.end();

    // fact(n) = n <= 1 ? 1 : n * fact(n - 1), recursive with a stack frame.
    a.label("fact");
    a.addiu(SP, SP, -16);
    a.sw(RA, 12, SP);
    a.sw(A0, 8, SP);
    a.slti(T0, A0, 2);
    a.beq(T0, ZERO, "fact_rec");
    a.nop();
    a.addiu(V0, ZERO, 1);
    a.b("fact_out");
    a.nop();
    a.label("fact_rec");
    a.jal("fact");
    a.addiu(A0, A0, -1);
    a.lw(A0, 8, SP);
    a.mult(V0, A0);
    a.mflo(V0);
    a.label("fact_out");
    a.lw(RA, 12, SP);
    a.jr(RA);
    a.addiu(SP, SP, 16);

    // tail(x) jumps straight into twice(x).
    a.label("tail");
    a.j("twice");
    a.nop();
    a.label("twice");
    a.jr(RA);
    a.addu(V0, A0, A0);

    a.label("set77");
    a.jr(RA);
    a.addiu(T5, ZERO, 77);
    a.label("set77_again");
    a.jr(RA);
    a.addiu(T5, ZERO, 99);
}

void indirect(Prog& p) {
    Asm& a = p.a;
    p.begin();
    // Call through a function pointer to a function nothing calls directly.
    a.la(T0, "by_pointer");
    a.jalr(T0);
    a.nop();
    a.move(T1, V1);
    p.expect(T1, 123);
    // A jump table: index 2 selects case2.
    a.la(T1, "table");
    a.lw(T2, 8, T1);
    a.jr(T2);
    a.nop();
    a.label("case0");
    a.addiu(T3, ZERO, 10);
    a.j("switch_done");
    a.nop();
    a.label("case1");
    a.addiu(T3, ZERO, 20);
    a.j("switch_done");
    a.nop();
    a.label("case2");
    a.addiu(T3, ZERO, 30);
    a.label("switch_done");
    p.expect(T3, 30);
    p.end();

    a.label("by_pointer");
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.addiu(V1, ZERO, 123);
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);

    a.label("table");
    a.address_of("case0");
    a.address_of("case1");
    a.address_of("case2");
}

void bios(Prog& p) {
    Asm& a = p.a;
    p.begin();
    a.la(A0, "text");
    a.jal("strlen");
    a.nop();
    a.move(T0, V0);
    p.expect(T0, 6);
    a.li(A0, kData + 0x100);
    a.la(A1, "text");
    a.jal("memcpy");
    a.addiu(A2, ZERO, 8);
    a.li(T1, kData + 0x100);
    a.lw(T0, 0, T1);
    p.expect(T0, 0x64636261);  // "abcd"
    p.end();

    // BIOS call stubs in the usual form: jump to the vector, function in t1.
    a.label("strlen");
    a.addiu(T2, ZERO, 0xA0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x1B);
    a.label("memcpy");
    a.addiu(T2, ZERO, 0xA0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x2A);

    a.label("text");
    a.word(0x64636261);  // "abcd"
    a.word(0x00006665);  // "ef"
}

// Draws through the GPU in a VSync loop and never returns (used by the
// headless launcher test, not the interpreter comparison): clears the screen
// to black, then a green 40x30 rectangle at (100,80), via a DMA linked list.
void display(Prog& p) {
    Asm& a = p.a;
    const uint32_t list = kData;
    a.li(T0, 0x1F801814);  // GP1
    const uint32_t gp1[] = {0x00000000, 0x08000001, 0x05000000, 0x03000000};
    for (uint32_t w : gp1) { a.li(T1, w); a.sw(T1, 0, T0); }
    a.li(T0, 0x1F801810);  // GP0
    const uint32_t env[] = {0xE3000000, 0xE4000000 | (239u << 10) | 319u, 0xE5000000};
    for (uint32_t w : env) { a.li(T1, w); a.sw(T1, 0, T0); }
    const uint32_t words[] = {
        (3u << 24) | ((list + 0x10) & 0xFFFFFF), 0x02000000, 0, (240u << 16) | 320u,
        (3u << 24) | 0xFFFFFF, 0x6000F800, (80u << 16) | 100u, (30u << 16) | 40u,
    };
    a.li(T0, list);
    for (int i = 0; i < 8; ++i) { a.li(T1, words[i]); a.sw(T1, 4 * i, T0); }
    // A looping square-wave tone on sound voice 0.
    a.li(T0, 0x1F801C00);
    const uint16_t tone[] = {0x0704, 0x7777, 0x7777, 0x7777, 0x8877, 0x8888, 0x8888, 0x8888};
    const std::pair<uint32_t, uint16_t> spu_setup[] = {
        {0x1AA, 0xC000}, {0x180, 0x3FFF}, {0x182, 0x3FFF}, {0x1A6, 0x1000 / 8}};
    for (auto& r : spu_setup) { a.li(T1, r.second); a.sh(T1, int32_t(r.first), T0); }
    for (uint16_t h : tone) { a.li(T1, h); a.sh(T1, 0x1A8, T0); }
    const std::pair<uint32_t, uint16_t> voice[] = {
        {0x1AA, 0xC010}, {0x1AA, 0xC000}, {0x000, 0x3FFF}, {0x002, 0x3FFF}, {0x004, 0x0800},
        {0x006, 0x1000 / 8}, {0x008, 0x00FF}, {0x00A, 0x0000}, {0x188, 0x0001}};
    for (auto& r : voice) { a.li(T1, r.second); a.sh(T1, int32_t(r.first), T0); }
    a.li(T2, 0x1F8010A0);  // DMA channel 2
    a.li(T3, 0x1F801070);  // I_STAT
    a.label("frame");
    a.li(T1, list);
    a.sw(T1, 0, T2);
    a.sw(ZERO, 4, T2);
    a.li(T1, 0x01000401);  // linked list, from RAM, start
    a.sw(T1, 8, T2);
    a.label("wait");
    a.lw(T1, 0, T3);
    a.nop();
    a.andi(T1, T1, 1);
    a.beq(T1, ZERO, "wait");
    a.nop();
    a.li(T1, 0xFFFFFFFE);  // acknowledge VBlank
    a.sw(T1, 0, T3);
    a.j("frame");
    a.nop();
}

// Unpacks a function into free RAM at run time and calls it, as games do with
// code stored packed in their executable. The recompiler cannot see it, so the
// player captures it the first time it runs and recompiles it.
void unpack(Prog& p) {
    constexpr uint32_t kDest = kData + 0x10000;
    Asm payload(kDest);
    payload.sll(V0, A0, 1);   // v0 = a0 * 2 + 1
    payload.jr(RA);
    payload.addiu(V0, V0, 1);
    std::vector<uint32_t> code = payload.finish();

    Asm& a = p.a;
    p.begin();
    a.la(T0, "packed");
    a.li(T1, kDest);
    a.addiu(T2, ZERO, static_cast<int32_t>(code.size()));
    a.label("copy");
    a.lw(T3, 0, T0);
    a.addiu(T0, T0, 4);
    a.sw(T3, 0, T1);
    a.addiu(T2, T2, -1);
    a.bne(T2, ZERO, "copy");
    a.addiu(T1, T1, 4);
    a.li(T4, kDest);
    a.jalr(T4);
    a.addiu(A0, ZERO, 20);
    a.move(T5, V0);
    p.expect(T5, 41);
    p.end();

    a.label("packed");
    for (uint32_t w : code) a.word(w);
}

}  // namespace

// A routine that leaves through an outer routine's exit: the inner call never
// returns, and the exit returns straight to the outer routine's caller (as
// hand-written game code does). Nothing after the inner call may run.
// Never ends: adds 1 to a word in RAM and stores it, over and over, so RAM
// changes every frame. For the determinism and online-play tests, which stop
// it after a number of frames.
void spin(Prog& p) {
    Asm& a = p.a;
    p.begin();
    a.li(T0, 0x80100000u);
    a.move(T1, ZERO);
    a.label("spin_loop");
    a.addiu(T1, T1, 1);
    a.sw(T1, 0, T0);
    a.b("spin_loop");
    a.nop();
    p.end();
}

// A pretend two-player match for the result reader: counts each controller's
// Cross presses, one check per frame (waiting on the vertical blank in the
// interrupt status register), and at frame 300 writes "over" (1) to
// 0x801F0000 and the winner (1 or 2, the controller that pressed Cross more
// often; 2 on a tie) to 0x801F0001. Then spins for ever.
void duel(Prog& p) {
    Asm& a = p.a;
    p.begin();
    // InitPad(buf1, 34, buf2, 34), then StartPad.
    a.li(A0, kData + 0x100);
    a.addiu(A1, ZERO, 34);
    a.li(A2, kData + 0x200);
    a.jal("duel_initpad");
    a.addiu(A3, ZERO, 34);
    a.jal("duel_startpad");
    a.nop();
    a.move(S0, ZERO);  // frame
    a.move(S1, ZERO);  // controller 1's presses
    a.move(S2, ZERO);  // controller 2's presses
    a.move(S3, ZERO);  // Cross held last frame, controller 1
    a.move(S4, ZERO);  // ...controller 2
    a.li(S5, 0x1F801070u);  // interrupt status
    a.label("duel_wait");
    a.lw(T0, 0, S5);
    a.andi(T0, T0, 1);
    a.beq(T0, ZERO, "duel_wait");
    a.nop();
    a.li(T0, 0xFFFFFFFEu);  // acknowledge the vertical blank
    a.sw(T0, 0, S5);
    // Controller 1: buttons are active low; Cross is bit 14.
    a.li(T1, kData + 0x100);
    a.lhu(T0, 2, T1);
    a.nor(T0, T0, ZERO);
    a.andi(T0, T0, 0x4000);
    a.beq(T0, ZERO, "duel_p1_up");
    a.nop();
    a.bne(S3, ZERO, "duel_p1_done");
    a.nop();
    a.addiu(S1, S1, 1);
    a.label("duel_p1_up");
    a.label("duel_p1_done");
    a.move(S3, T0);
    // Controller 2.
    a.li(T1, kData + 0x200);
    a.lhu(T0, 2, T1);
    a.nor(T0, T0, ZERO);
    a.andi(T0, T0, 0x4000);
    a.beq(T0, ZERO, "duel_p2_up");
    a.nop();
    a.bne(S4, ZERO, "duel_p2_done");
    a.nop();
    a.addiu(S2, S2, 1);
    a.label("duel_p2_up");
    a.label("duel_p2_done");
    a.move(S4, T0);
    a.addiu(S0, S0, 1);
    a.addiu(T0, ZERO, 300);
    a.bne(S0, T0, "duel_wait");
    a.nop();
    // Over: the winner, then the flag.
    a.li(T1, 0x801F0000u);
    a.addiu(T2, ZERO, 2);
    a.sltu(T0, S2, S1);  // controller 1 pressed more?
    a.beq(T0, ZERO, "duel_store");
    a.nop();
    a.addiu(T2, ZERO, 1);
    a.label("duel_store");
    a.sb(T2, 1, T1);
    a.addiu(T0, ZERO, 1);
    a.sb(T0, 0, T1);
    a.label("duel_spin");
    a.b("duel_spin");
    a.nop();
    p.end();

    a.label("duel_initpad");
    a.addiu(T2, ZERO, 0xB0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x12);
    a.label("duel_startpad");
    a.addiu(T2, ZERO, 0xB0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x13);
}

void early_exit(Prog& p) {
    Asm& a = p.a;
    p.begin();
    a.move(T5, ZERO);
    a.move(V1, ZERO);
    a.jal("ee_outer");
    a.nop();
    p.expect(T5, 0);
    p.expect(V1, 99);
    p.end();

    a.label("ee_outer");
    a.move(S1, RA);
    a.move(S0, SP);
    a.addiu(SP, ZERO, 3);  // sp borrowed as a counter
    a.jal("ee_inner");
    a.nop();
    a.addiu(T5, T5, 1);  // never reached: ee_inner does not return
    a.label("ee_exit");
    a.move(SP, S0);
    a.addiu(V1, ZERO, 99);
    a.move(RA, S1);
    a.jr(RA);
    a.nop();

    a.label("ee_inner");
    a.addiu(SP, SP, -1);
    a.bgtz(SP, "ee_inner");
    a.nop();
    a.j("ee_exit");
    a.nop();
}

std::vector<std::string> program_names() {
    return {"alu", "branches", "memory", "calls", "indirect", "bios", "early_exit", "spin", "duel"};
}

bool build_program(const std::string& name, ExeSpec& out) {
    Prog p;
    if (name == "alu") alu(p);
    else if (name == "branches") branches(p);
    else if (name == "memory") memory(p);
    else if (name == "calls") calls(p);
    else if (name == "indirect") indirect(p);
    else if (name == "bios") bios(p);
    else if (name == "early_exit") early_exit(p);
    else if (name == "spin") spin(p);
    else if (name == "duel") duel(p);
    else if (name == "display") display(p);
    else if (name == "unpack") unpack(p);
    else return false;
    out = ExeSpec{};
    out.words = p.a.finish();
    return true;
}
