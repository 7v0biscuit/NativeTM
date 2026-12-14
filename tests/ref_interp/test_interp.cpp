#include <cstring>

#include "../programs/asm.h"
#include "../testing.h"
#include "interp.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0;

namespace {
constexpr uint32_t kBase = 0x80010000;
constexpr uint32_t kExit = 0xFFFFFFF0;

CPUContext run(Asm& a, uint64_t max_steps = 100000, int* status = nullptr) {
    mem_reset();
    auto words = a.finish();
    for (size_t i = 0; i < words.size(); ++i) mem_write32(kBase + static_cast<uint32_t>(i) * 4, words[i]);
    CPUContext c{};
    c.pc = kBase;
    c.r[SP] = 0x801FFF00;
    c.r[RA] = kExit;
    int s = interp_run(&c, kExit, max_steps);
    if (status) *status = s;
    return c;
}
}  // namespace

TEST(sums_a_loop) {
    Asm a(kBase);
    a.addiu(T0, ZERO, 10);
    a.move(V0, ZERO);
    a.label("loop");
    a.addu(V0, V0, T0);
    a.addiu(T0, T0, -1);
    a.bgtz(T0, "loop");
    a.nop();
    a.jr(RA);
    a.nop();
    int status = -2;
    CPUContext c = run(a, 100000, &status);
    CHECK_EQ(status, 0);
    CHECK_EQ(c.r[V0], 55u);
}

TEST(executes_branch_delay_slot) {
    Asm a(kBase);
    a.b("skip");
    a.addiu(V0, ZERO, 1);  // delay slot: runs
    a.addiu(V0, ZERO, 2);  // skipped
    a.label("skip");
    a.jr(RA);
    a.addiu(V1, ZERO, 3);  // delay slot of the return
    CPUContext c = run(a);
    CHECK_EQ(c.r[V0], 1u);
    CHECK_EQ(c.r[V1], 3u);
}

TEST(branch_uses_register_before_delay_slot_writes_it) {
    Asm a(kBase);
    a.addiu(T0, ZERO, 1);
    a.bne(T0, ZERO, "taken");
    a.move(T0, ZERO);  // delay slot clears t0 after the compare
    a.addiu(V0, ZERO, 0xBAD);
    a.label("taken");
    a.jr(RA);
    a.nop();
    CPUContext c = run(a);
    CHECK_EQ(c.r[V0], 0u);
    CHECK_EQ(c.r[T0], 0u);
}

TEST(calls_and_returns) {
    Asm a(kBase);
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.jal("double");
    a.addiu(A0, ZERO, 21);
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    a.label("double");
    a.jr(RA);
    a.addu(V0, A0, A0);
    CPUContext c = run(a);
    CHECK_EQ(c.r[V0], 42u);
    CHECK_EQ(c.r[SP], 0x801FFF00u);
}

TEST(calls_bios_vectors) {
    Asm a(kBase);
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.la(A0, "text");
    a.jal("strlen");
    a.nop();
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    a.label("strlen");
    a.addiu(T2, ZERO, 0xA0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x1B);
    a.label("text");
    a.word(0x64636261);  // "abcd"
    a.word(0x00006665);  // "ef"
    CPUContext c = run(a);
    CHECK_EQ(c.r[V0], 6u);
}

TEST(stops_at_step_limit) {
    Asm a(kBase);
    a.label("spin");
    a.b("spin");
    a.nop();
    int status = 0;
    run(a, 1000, &status);
    CHECK_EQ(status, -1);
}

TEST(register_zero_stays_zero) {
    Asm a(kBase);
    a.addiu(ZERO, ZERO, 5);
    a.addu(V0, ZERO, ZERO);
    a.jr(RA);
    a.nop();
    CPUContext c = run(a);
    CHECK_EQ(c.r[ZERO], 0u);
    CHECK_EQ(c.r[V0], 0u);
}

int main() { return run_all_tests(); }
