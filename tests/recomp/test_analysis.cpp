#include "../programs/asm.h"
#include "../testing.h"
#include "analysis.h"
#include "exe.h"
#include "exe_builder.h"

namespace {
constexpr uint32_t kBase = 0x80010000;

PsxExe make_exe(Asm& a) {
    ExeSpec s;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    return exe;
}

bool has(const std::vector<Function>& fs, uint32_t start, uint32_t end) {
    for (auto& f : fs)
        if (f.start == start && f.end == end) return true;
    return false;
}
}  // namespace

TEST(follows_jal_to_second_function) {
    Asm a(kBase);
    a.jal("f");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("f");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    auto exe = make_exe(a);
    auto fs = discover_functions(exe, {});
    CHECK_EQ(fs.size(), size_t(2));
    CHECK(has(fs, kBase, kBase + 16));
    CHECK(has(fs, kBase + 16, kBase + 24));
}

TEST(backward_jump_stays_in_function) {
    Asm a(kBase);
    a.addiu(T0, ZERO, 3);
    a.label("loop");
    a.addiu(T0, T0, -1);
    a.beq(T0, ZERO, "done");
    a.nop();
    a.j("loop");
    a.nop();
    a.label("done");
    a.jr(RA);
    a.nop();
    auto exe = make_exe(a);
    auto fs = discover_functions(exe, {});
    CHECK_EQ(fs.size(), size_t(1));
    CHECK(has(fs, kBase, kBase + 32));
}

// A listed function whose last act is a jump to one far ahead was taken for
// one long function, and those in between that only a table names were lost.
TEST(a_jump_to_a_later_function_is_a_call) {
    Asm a(kBase);
    a.jal("far");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("ends_with_a_jump");
    a.addiu(V0, ZERO, 1);
    a.j("far");
    a.nop();
    a.label("named");
    a.addiu(V0, V0, 5);
    a.jr(RA);
    a.addiu(V0, V0, 2);
    a.label("in_a_table");
    a.sll(V0, V0, 2);
    a.jr(RA);
    a.nop();
    a.label("far");
    a.jr(RA);
    a.nop();
    a.address_of("in_a_table");
    const uint32_t jumps = a.addr_of("ends_with_a_jump"), table = a.addr_of("in_a_table"), far = a.addr_of("far");
    auto fs = discover_functions(make_exe(a), {jumps});
    CHECK(has(fs, jumps, jumps + 12));
    CHECK(has(fs, table, table + 12));
    CHECK(has(fs, far, far + 8));
}

TEST(forward_branch_extends_function) {
    Asm a(kBase);
    a.beq(A0, ZERO, "far");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("far");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(1));
    CHECK(has(fs, kBase, kBase + 24));
}

TEST(finds_uncalled_function_by_prologue) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    a.label("g");
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(2));
    CHECK(has(fs, kBase + 8, kBase + 28));
}

TEST(finds_prologue_right_after_text_data) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    a.word(0x6C6C6548);  // "Hell": text with no zero padding before the code
    a.word(0x0000216F);  // "o!" + NUL: the last word ends in zeros but is not 0
    a.label("g");
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    auto fs = discover_functions(make_exe(a), {});
    CHECK(has(fs, kBase + 16, kBase + 36));
}

TEST(prologue_after_a_return_inside_a_long_trace_starts_a_function) {
    Asm a(kBase);
    a.beq(A0, ZERO, "later");  // jumps past g, so the trace runs over it
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("g");  // kBase + 16: nothing calls it in this program
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    a.label("later");  // kBase + 36
    a.jr(RA);
    a.nop();
    auto fs = discover_functions(make_exe(a), {});
    CHECK(has(fs, kBase + 16, kBase + 36));
    // The first function now ends at g, so where it branched past g has to
    // be a function of its own for the tail call to land on.
    CHECK(has(fs, kBase, kBase + 16));
    CHECK(has(fs, kBase + 36, kBase + 44));
}

TEST(leaf_function_in_a_gap_of_a_longer_trace_is_found) {
    Asm a(kBase);
    a.beq(A0, ZERO, "later");  // the trace spans h but never runs it
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("h");  // kBase + 16: a leaf with no prologue, called through a pointer made at run time
    a.lui(V0, 0x8006);
    a.lw(V0, 0x10, V0);
    a.jr(RA);
    a.nop();
    a.label("later");  // kBase + 32
    a.jr(RA);
    a.nop();
    auto fs = discover_functions(make_exe(a), {});
    CHECK(has(fs, kBase + 16, kBase + 32));
    CHECK(has(fs, kBase + 32, kBase + 40));
}

TEST(uses_extra_entries) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    a.word(0x12345678);  // data: h doesn't follow a return or padding
    a.label("h");        // no prologue, only reachable through a pointer
    a.jr(RA);
    a.addiu(V0, ZERO, 7);
    auto exe = make_exe(a);
    CHECK_EQ(discover_functions(exe, {}).size(), size_t(1));
    auto fs = discover_functions(exe, {kBase + 12});
    CHECK(has(fs, kBase + 12, kBase + 20));
}

TEST(finds_function_reached_through_a_data_pointer) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    a.label("h");  // no prologue; only a pointer in the data reaches it
    a.jr(RA);
    a.addiu(V0, ZERO, 7);
    a.word(kBase + 8);   // a function table
    a.word(kBase + 4);   // points into the middle of a function: not a start
    a.word(0x12345678);  // not an address
    a.word(kBase + 36);  // points at data below: not code
    a.word(0);           // padding before the data
    a.word(0x24020001);  // data that happens to decode...
    a.word(0xFFFFFFFF);  // ...until it doesn't
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(2));
    CHECK(has(fs, kBase + 8, kBase + 16));
}

TEST(code_after_a_setjmp_call_is_also_an_entry) {
    // The kernel's custom interrupt exit (HookEntryInt) and longjmp resume
    // just after the call to setjmp, so that address needs its own function.
    Asm a(kBase);
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.jal("setjmp");
    a.nop();
    a.beq(V0, ZERO, "skip");  // kBase + 16: where a resumed setjmp lands
    a.nop();
    a.addiu(V1, ZERO, 5);
    a.label("skip");
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    a.label("setjmp");  // kBase + 40
    a.sw(RA, 0, A0);
    a.sw(SP, 4, A0);
    a.sw(S0, 12, A0);
    a.jr(RA);
    a.addu(V0, ZERO, ZERO);
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(3));
    CHECK(has(fs, kBase, kBase + 40));       // the caller stays whole
    CHECK(has(fs, kBase + 16, kBase + 40));  // the resume point
    CHECK(has(fs, kBase + 40, kBase + 60));
}

TEST(code_after_a_call_to_the_bios_setjmp_is_also_an_entry) {
    Asm a(kBase);
    a.addiu(SP, SP, -24);
    a.sw(RA, 16, SP);
    a.jal("setjmp");
    a.nop();
    a.beq(V0, ZERO, "skip");  // kBase + 16
    a.nop();
    a.label("skip");
    a.lw(RA, 16, SP);
    a.nop();
    a.jr(RA);
    a.addiu(SP, SP, 24);
    a.label("setjmp");  // A(0x13)
    a.addiu(T2, ZERO, 0xA0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x13);
    auto fs = discover_functions(make_exe(a), {});
    CHECK(has(fs, kBase + 16, kBase + 40));
}

TEST(a_bios_call_ends_its_function) {
    // B(0x28), then a function only a table points to: the call never comes
    // back here, so what follows it is its own function.
    Asm a(kBase);
    a.jal("stub");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("stub");  // kBase + 16
    a.addiu(T2, ZERO, 0xB0);
    a.jr(T2);
    a.addiu(T1, ZERO, 0x28);
    a.nop();
    a.lui(V1, 0x801F);  // kBase + 32
    a.lw(V1, 0x100, V1);
    a.addiu(SP, SP, -24);
    a.sw(RA, 16, SP);
    a.lw(RA, 16, SP);
    a.nop();
    a.jr(RA);
    a.addiu(SP, SP, 24);
    a.word(kBase + 32);
    auto fs = discover_functions(make_exe(a), {});
    CHECK(has(fs, kBase + 16, kBase + 28));
    CHECK(has(fs, kBase + 32, kBase + 64));
}

TEST(finds_function_after_a_return_without_a_leading_prologue) {
    // Registered at run time (an interrupt callback): no call, no pointer in
    // the data, and the stack frame is set up after a global is loaded.
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    a.label("cb");  // kBase + 8
    a.lui(V0, 0x8018);
    a.lw(V0, 0x100, V0);
    a.addiu(SP, SP, -8);
    a.sw(RA, 4, SP);
    a.lw(RA, 4, SP);
    a.jr(RA);
    a.addiu(SP, SP, 8);
    a.word(0);
    a.word(0x8C420000);  // data after padding: a load...
    a.word(0x00000000);
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(2));
    CHECK(has(fs, kBase + 8, kBase + 36));
}

TEST(jump_before_start_is_a_tail_call) {
    Asm a(kBase);
    a.label("first");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    a.label("entry");
    a.j("first");
    a.nop();
    ExeSpec s;
    s.pc0 = kBase + 8;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    auto fs = discover_functions(exe, {});
    CHECK(has(fs, kBase, kBase + 8));
    CHECK(has(fs, kBase + 8, kBase + 16));
}

TEST(jump_table_cases_after_register_jump_stay_in_function) {
    Asm a(kBase);
    a.jr(T0);  // switch dispatch: cases follow
    a.nop();
    a.label("case1");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(1));
    CHECK(has(fs, kBase, kBase + 16));
}

TEST(switch_cases_past_a_split_become_functions) {
    // The function is cut in two at kBase + 40 (an entry of its own), and one
    // of its switch's cases lies after the cut.
    Asm a(kBase);
    a.sltiu(T1, A0, 2);         // 00
    a.beq(T1, ZERO, "out");     // 04
    a.sll(T2, A0, 2);           // 08
    a.lui(T3, kBase >> 16);     // 0C
    a.addu(T3, T3, T2);         // 10
    a.lw(T0, 64, T3);           // 14
    a.nop();                    // 18
    a.jr(T0);                   // 1C
    a.nop();                    // 20
    a.nop();                    // 24: case 0
    a.nop();                    // 28: the cut
    a.nop();                    // 2C
    a.addiu(V0, ZERO, 7);       // 30: case 1
    a.label("out");
    a.jr(RA);                   // 34
    a.nop();                    // 38
    a.nop();                    // 3C
    a.word(kBase + 0x24);       // 40: the table
    a.word(kBase + 0x30);
    PsxExe exe = make_exe(a);
    // Cut after the jump, and between the bound check and the jump.
    for (uint32_t cut : {0x28u, 0x14u}) {
        auto fs = discover_functions(exe, {kBase + cut, kBase + 0x28});
        bool found = false;
        for (auto& f : fs) found = found || f.start == kBase + 0x30;
        CHECK(found);
    }
}

TEST(a_loop_cut_in_two_can_go_round) {
    Asm a(kBase);
    a.nop();                    // 00
    a.label("again");
    a.addiu(A0, A0, -1);        // 04
    a.nop();                    // 08: the cut
    a.nop();                    // 0C: and another
    a.bne(A0, ZERO, "again");   // 10
    a.nop();                    // 14
    a.jr(RA);                   // 18
    a.nop();                    // 1C
    const PsxExe exe = make_exe(a);
    for (const std::vector<uint32_t>& cuts : {std::vector<uint32_t>{kBase + 8}, {kBase + 8, kBase + 12}}) {
        bool found = false;
        for (const auto& f : discover_functions(exe, cuts)) found = found || f.start == kBase + 4;
        CHECK(found);
    }
    // In one piece it needs none.
    CHECK_EQ(discover_functions(exe, {}).size(), size_t(1));
}

TEST(stops_at_invalid_instructions) {
    Asm a(kBase);
    a.addiu(V0, ZERO, 1);
    a.word(0xFC000000);  // not an instruction
    a.word(0xFC000000);
    auto fs = discover_functions(make_exe(a), {});
    CHECK_EQ(fs.size(), size_t(1));
    CHECK(has(fs, kBase, kBase + 8));
}

int main() { return run_all_tests(); }
