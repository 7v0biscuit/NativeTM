#include "../testing.h"
#include "psx_runtime.h"

namespace {
const uint32_t I_STAT = 0x1F801070, I_MASK = 0x1F801074;
const uint32_t COUNTER = 0x80030000;
const uint32_t HANDLER = 0x80020000;

// A guest interrupt handler: counts calls and clobbers registers.
void handler(CPUContext* c) {
    mem_write32(COUNTER, mem_read32(COUNTER) + 1);
    for (int i = 1; i < 32; ++i) c->r[i] = 0xDEAD0000u + i;
    c->r[2] = 0;
}
// A game's interrupt dispatcher installed with HookEntryInt: counts, notes
// its stack pointer, acknowledges VBlank and leaves via ReturnFromException.
const uint32_t HOOK = 0x80021000;
void hook(CPUContext* c) {
    mem_write32(COUNTER + 4, mem_read32(COUNTER + 4) + 1);
    mem_write32(COUNTER + 8, c->r[29]);
    mem_write32(COUNTER + 16, c->r[2]);  // setjmp's "came back" value
    mem_write32(0x1F801070, ~1u);
    c->r[9] = 0x17;
    rt_bios_call(c, 0xB0);                // ReturnFromException: does not return
    mem_write32(COUNTER + 12, 0xBAD);
}
int frames = 0;
void count_frame() { ++frames; }

CPUContext ctx;

void start(uint32_t sr) {
    mem_reset();
    ctx = CPUContext{};
    ctx.cop0[12] = sr;
    rt_set_context(&ctx);
    frames = 0;
    rt_frame_hook = count_frame;
}
uint32_t bios(uint32_t table, uint32_t fn, uint32_t a0 = 0, uint32_t a1 = 0, uint32_t a2 = 0, uint32_t a3 = 0) {
    ctx.r[9] = fn;
    ctx.r[4] = a0; ctx.r[5] = a1; ctx.r[6] = a2; ctx.r[7] = a3;
    rt_bios_call(&ctx, table);
    return ctx.r[2];
}
void run_frame() {
    uint64_t end = rt_cycles() + 564480;
    while (rt_cycles() < end) rt_safe_point();
}
}  // namespace

extern "C" RecompFunc recomp_lookup(uint32_t addr) {
    if (addr == HANDLER) return handler;
    if (addr == HOOK) return hook;
    return nullptr;
}
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

TEST(game_logic_keeps_the_original_pace_unless_set) {
    CHECK_EQ(int(rt_logic_rate()), 0);
    CHECK_EQ(int(rt_refresh_hz()), 60);
    rt_set_logic_rate(60);
    CHECK_EQ(int(rt_logic_rate()), 60);
    rt_set_logic_rate(45);  // below 60: the original pace
    CHECK_EQ(int(rt_logic_rate()), 0);
    rt_set_logic_rate(300);  // above 240: the original pace
    CHECK_EQ(int(rt_logic_rate()), 0);
    rt_set_logic_rate(0);
}

TEST(game_logic_takes_any_rate_from_60_to_240) {
    for (uint32_t hz : {60u, 120u, 144u, 165u, 240u}) {
        rt_set_logic_rate(hz);
        CHECK_EQ(rt_logic_rate(), hz);
        CHECK_EQ(rt_refresh_hz(), hz);
    }
    rt_set_logic_rate(0);
    CHECK_EQ(int(rt_refresh_hz()), 60);
}

// One second of guest time at a rate: the refresh fires that many times, also
// when the rate does not divide the CPU clock evenly (165).
int refreshes_in_one_second(uint32_t hz) {
    rt_set_logic_rate(hz);
    start(0);
    while (rt_cycles() < 33868800u) rt_safe_point();
    const int n = frames;
    rt_set_logic_rate(0);
    return n;
}

TEST(refresh_fires_at_the_logic_rate) {
    CHECK_EQ(refreshes_in_one_second(0), 60);
    CHECK_EQ(refreshes_in_one_second(60), 60);
    CHECK_EQ(refreshes_in_one_second(120), 120);
    CHECK_EQ(refreshes_in_one_second(144), 144);
    CHECK_EQ(refreshes_in_one_second(165), 165);
    CHECK_EQ(refreshes_in_one_second(240), 240);
}

TEST(original_sixtieths_count_guest_time_at_any_rate) {
    rt_set_logic_rate(144);
    start(0);
    CHECK_EQ(int(rt_original_vblanks()), 0);
    while (rt_cycles() < 564480u * 3) rt_safe_point();
    CHECK_EQ(int(rt_original_vblanks()), 3);
    rt_set_logic_rate(0);
}

TEST(cpu_speed_goes_up_to_32) {
    rt_set_cpu_speed(32);
    CHECK_EQ(int(rt_cpu_speed), 32);
    rt_set_cpu_speed(33);
    CHECK_EQ(int(rt_cpu_speed), 1);
    rt_set_cpu_speed(1);
}

TEST(vblank_raised_every_frame) {
    start(0);
    for (int i = 0; i < 281; ++i) rt_safe_point();  // 562 000 cycles
    CHECK_EQ(mem_read32(I_STAT) & 1u, 0u);           // this read is a safe point too: 564 000
    CHECK_EQ(frames, 0);
    rt_safe_point();
    CHECK_EQ(frames, 1);
    CHECK_EQ(mem_read32(I_STAT) & 1u, 1u);
    run_frame();
    CHECK_EQ(frames, 2);
}

TEST(irq_ack_clears_bits) {
    start(0);
    run_frame();
    CHECK_EQ(mem_read32(I_STAT) & 1u, 1u);
    mem_write32(I_STAT, ~1u);
    CHECK_EQ(mem_read32(I_STAT) & 1u, 0u);
    mem_write32(I_MASK, 0x0D);
    CHECK_EQ(mem_read32(I_MASK), 0x0Du);
}

TEST(handler_runs_on_vblank_and_context_restored) {
    start(0x401);
    mem_write32(I_MASK, 1);
    mem_write32(0x80040000, 0);        // next
    mem_write32(0x80040004, 0);        // func2
    mem_write32(0x80040008, HANDLER);  // func1
    bios(0xC0, 0x02, 0, 0x80040000);   // SysEnqIntRP(0, element)
    for (int i = 1; i < 32; ++i) ctx.r[i] = 0x1000u + i;
    run_frame();
    CHECK_EQ(mem_read32(COUNTER), 1u);
    for (int i = 1; i < 32; ++i) CHECK_EQ(ctx.r[i], 0x1000u + i);
    CHECK_EQ(mem_read32(I_STAT) & 1u, 0u);  // acknowledged after the handlers ran
    // Interrupts disabled in SR: the handler does not run.
    ctx.cop0[12] = 0;
    run_frame();
    CHECK_EQ(mem_read32(COUNTER), 1u);
    // Removed from the queue: it no longer runs.
    ctx.cop0[12] = 0x401;
    mem_write32(I_STAT, 0);
    bios(0xC0, 0x03, 0, 0x80040000);
    run_frame();
    CHECK_EQ(mem_read32(COUNTER), 1u);
}

TEST(test_event_reports_vblank) {
    start(0x401);
    uint32_t ev = bios(0xB0, 0x08, 0xF2000003, 2, 0x2000, 0);  // OpenEvent
    CHECK((ev >> 24) == 0xF1);
    bios(0xB0, 0x0C, ev);                                      // EnableEvent
    CHECK_EQ(bios(0xB0, 0x0B, ev), 0u);                        // TestEvent
    run_frame();
    CHECK_EQ(bios(0xB0, 0x0B, ev), 1u);
    CHECK_EQ(bios(0xB0, 0x0B, ev), 0u);
    bios(0xB0, 0x09, ev);                                      // CloseEvent
}

TEST(wait_event_returns_after_vblank) {
    start(0);  // interrupts off
    uint32_t ev = bios(0xB0, 0x08, 0xF2000003, 2, 0x2000, 0);
    bios(0xB0, 0x0C, ev);
    uint64_t before = rt_cycles();
    CHECK_EQ(bios(0xB0, 0x0A, ev), 1u);  // WaitEvent
    CHECK(rt_cycles() > before);
    CHECK(rt_cycles() - before <= 564480 + 4000);
    // A disabled event returns at once.
    bios(0xB0, 0x0D, ev);
    before = rt_cycles();
    CHECK_EQ(bios(0xB0, 0x0A, ev), 0u);
    CHECK(rt_cycles() - before < 564480);
    // An event nothing fires gives up instead of hanging.
    uint32_t cd = bios(0xB0, 0x08, 0xF0000003, 0x10, 0x2000, 0);
    bios(0xB0, 0x0C, cd);
    CHECK_EQ(bios(0xB0, 0x0A, cd), 0u);
}

TEST(timer_counts_and_wraps) {
    start(0);
    mem_write32(0x1F801104, 0);                // timer 0: system clock, no wrap
    CHECK_EQ(mem_read32(0x1F801100), 16u);     // a read takes 16 cycles
    CHECK_EQ(mem_read32(0x1F801100), 32u);
    rt_safe_point();                           // 2 000 cycles
    CHECK_EQ(mem_read32(0x1F801100), 2048u);
    mem_write32(0x1F801128, 100);              // timer 2 target
    mem_write32(0x1F801124, 0x208);            // clock / 8, wrap at target
    rt_safe_point();
    CHECK_EQ(mem_read32(0x1F801120), 252u % 101u);
    mem_write32(0x1F801114, 0x100);            // timer 1: hblank
    rt_safe_point();
    CHECK_EQ(mem_read32(0x1F801110), 0u);
    rt_safe_point();
    CHECK_EQ(mem_read32(0x1F801110), 1u);      // 4 032 / 2 146
}

// The games' VSync routine reads the scanline counter until two reads in a row
// agree. A read takes next to no time, so nearly every pair must agree.
TEST(two_counter_reads_in_a_row_agree) {
    start(0);
    mem_write32(0x1F801114, 0x100);  // counter 1 counts scanlines
    int differ = 0;
    for (int i = 0; i < 200; ++i) differ += mem_read32(0x1F801110) != mem_read32(0x1F801110);
    CHECK(differ <= 10);
}

TEST(timer_target_interrupt_repeats) {
    start(0x401);
    mem_write32(I_MASK, 1u << 6);
    mem_write32(0x80040000, 0);
    mem_write32(0x80040004, 0);
    mem_write32(0x80040008, HANDLER);
    bios(0xC0, 0x02, 0, 0x80040000);
    mem_write32(0x1F801128, 1000);   // timer 2 target
    mem_write32(0x1F801124, 0x258);  // clock / 8, reset at target, IRQ at target, repeat
    // One target every 1001 * 8 = 8 008 cycles: about 70 a frame.
    run_frame();
    uint32_t calls = mem_read32(COUNTER);
    CHECK(calls >= 69 && calls <= 71);
}

TEST(timer_one_shot_interrupt_fires_once) {
    start(0);
    mem_write32(0x1F801108, 5000);  // timer 0 target
    mem_write32(0x1F801104, 0x18);  // system clock, reset at target, IRQ at target, once
    for (int i = 0; i < 4; ++i) rt_safe_point();
    CHECK_EQ(mem_read32(I_STAT) >> 4 & 1u, 1u);
    // "Reached target" shows once in the mode register, then clears.
    CHECK_EQ(mem_read32(0x1F801104) >> 11 & 1u, 1u);
    CHECK_EQ(mem_read32(0x1F801104) >> 11 & 1u, 0u);
    mem_write32(I_STAT, ~(1u << 4));
    for (int i = 0; i < 20; ++i) rt_safe_point();  // passes the target several more times
    CHECK_EQ(mem_read32(I_STAT) >> 4 & 1u, 0u);
}

TEST(timer_overflow_interrupt) {
    start(0);
    mem_write32(0x1F801114, 0x60);  // timer 1, system clock, IRQ at 0xFFFF, repeat
    for (int i = 0; i < 30; ++i) rt_safe_point();  // 60 000 cycles: not yet
    CHECK_EQ(mem_read32(I_STAT) >> 5 & 1u, 0u);
    for (int i = 0; i < 4; ++i) rt_safe_point();
    CHECK_EQ(mem_read32(I_STAT) >> 5 & 1u, 1u);
    CHECK_EQ(mem_read32(0x1F801114) >> 12 & 1u, 1u);
}

TEST(hook_entry_int_runs_the_games_dispatcher) {
    start(0x401);
    mem_write32(I_MASK, 1);
    // jmp_buf: ra, sp, fp, s0-s7, gp
    const uint32_t buf = 0x80050000;
    mem_write32(buf, HOOK);
    mem_write32(buf + 4, 0x801FE000);
    bios(0xB0, 0x19, buf);  // HookEntryInt
    for (int i = 1; i < 32; ++i) ctx.r[i] = 0x2000u + i;
    run_frame();
    CHECK_EQ(mem_read32(COUNTER + 4), 1u);
    CHECK_EQ(mem_read32(COUNTER + 8), 0x801FE000u);
    CHECK_EQ(mem_read32(COUNTER + 16), 1u);
    CHECK_EQ(mem_read32(COUNTER + 12), 0u);  // ReturnFromException left the hook
    for (int i = 1; i < 32; ++i) CHECK_EQ(ctx.r[i], 0x2000u + i);
    run_frame();
    CHECK_EQ(mem_read32(COUNTER + 4), 2u);
    bios(0xB0, 0x18);  // ResetEntryInt: back to the default exit
    run_frame();
    CHECK_EQ(mem_read32(COUNTER + 4), 2u);
    // Outside an interrupt, ReturnFromException does nothing.
    bios(0xB0, 0x17);
}

TEST(deliver_event_readies_matching_events) {
    start(0);
    uint32_t ev = bios(0xB0, 0x08, 0xF0000009, 0x20, 0x2000, 0);  // OpenEvent
    uint32_t other = bios(0xB0, 0x08, 0xF0000009, 0x80, 0x2000, 0);
    bios(0xB0, 0x0C, ev);
    bios(0xB0, 0x0C, other);
    CHECK_EQ(bios(0xB0, 0x0B, ev), 0u);
    bios(0xB0, 0x07, 0xF0000009, 0x20);  // DeliverEvent
    CHECK_EQ(bios(0xB0, 0x0B, ev), 1u);
    CHECK_EQ(bios(0xB0, 0x0B, other), 0u);  // a different spec stays quiet
}

TEST(timer_interrupt_delivers_its_event_callback) {
    start(0x401);
    mem_write32(I_MASK, 1u << 6);
    uint32_t ev = bios(0xB0, 0x08, 0xF2000002, 2, 0x1000, HANDLER);
    bios(0xB0, 0x0C, ev);
    mem_write32(0x1F801128, 1000);
    mem_write32(0x1F801124, 0x258);  // timer 2: clock / 8, IRQ at target, repeat
    run_frame();
    uint32_t calls = mem_read32(COUNTER);
    CHECK(calls >= 60 && calls <= 71);
}

TEST(loop_ticks_add_up_to_safe_points) {
    start(0);
    uint64_t before = rt_cycles();
    for (int i = 0; i < 1000; ++i) rt_loop_tick(4);
    CHECK_EQ(rt_cycles() - before, 4000u);  // two safe points of 2 000 cycles
    rt_loop_tick(1999);
    CHECK_EQ(rt_cycles() - before, 4000u);  // not yet a whole step
    rt_loop_tick(1);
    CHECK_EQ(rt_cycles() - before, 6000u);
}

TEST(faster_cpu_charges_loops_less_time) {
    start(0);
    rt_set_cpu_speed(4);
    uint64_t before = rt_cycles();
    for (int i = 0; i < 1000; ++i) rt_loop_tick(4);
    CHECK_EQ(rt_cycles() - before, 0u);     // 4 000 cycles of work is 1 000 at 4x
    for (int i = 0; i < 1000; ++i) rt_loop_tick(4);
    CHECK_EQ(rt_cycles() - before, 2000u);  // one safe point per 8 000 charged
    rt_set_cpu_speed(0);                    // out of range: back to the console's speed
    rt_loop_tick(2000);
    CHECK_EQ(rt_cycles() - before, 4000u);
    rt_set_cpu_speed(1);
}

TEST(waiting_loops_keep_the_consoles_timing_at_any_cpu_speed) {
    start(0);
    rt_set_cpu_speed(4);
    uint64_t before = rt_cycles();
    for (int i = 0; i < 1000; ++i) rt_wait_tick(4);
    CHECK_EQ(rt_cycles() - before, 4000u);  // as at 1x: two safe points
    rt_set_cpu_speed(1);
}

TEST(change_clear_rcnt_returns_previous_setting) {
    start(0);
    CHECK_EQ(bios(0xC0, 0x0A, 2, 0), 1u);
    CHECK_EQ(bios(0xC0, 0x0A, 2, 1), 0u);
}

int main() { return run_all_tests(); }
