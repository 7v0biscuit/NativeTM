// Code blocks the runtime captured: sorting them into the main program, and
// keeping them apart from it.
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "../programs/asm.h"
#include "../testing.h"
#include "exe_builder.h"
#include "recompile.h"

namespace fs = std::filesystem;

namespace {
constexpr uint32_t kBase = 0x80010000;

std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool contains(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}

// Writes a capture file as the runtime does.
void write_capture(const fs::path& dir, uint32_t target, uint32_t base, const std::vector<uint8_t>& bytes) {
    fs::create_directories(dir);
    std::vector<uint8_t> v = {'N', 'T', 'M', 'O', 'V', 'L', '1', 0};
    put32(v, target);
    put32(v, base);
    put32(v, static_cast<uint32_t>(bytes.size()));
    v.insert(v.end(), bytes.begin(), bytes.end());
    char name[32];
    std::snprintf(name, sizeof name, "ovl_%08X.bin", target);
    std::ofstream(dir / name, std::ios::binary).write(reinterpret_cast<const char*>(v.data()), v.size());
}

std::vector<uint8_t> words(const std::vector<uint32_t>& w) {
    std::vector<uint8_t> v;
    for (uint32_t x : w) put32(v, x);
    return v;
}

PsxExe program() {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    ExeSpec s;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    return exe;
}

// Code placed at `at`: a leaf function nothing calls, behind a data word so
// that only its address (a capture's target) leads to it.
std::vector<uint32_t> hidden_leaf(uint32_t at, int value) {
    Asm a(at);
    a.word(0x12345678);
    a.addiu(V0, ZERO, value);
    a.jr(RA);
    a.nop();
    return a.finish();
}

std::string table(const fs::path& out, const std::string& module = "") {
    return slurp((module.empty() ? out : out / module) / "recomp_funcs.c");
}

std::vector<std::string> modules(const fs::path& out) {
    std::vector<std::string> v;
    for (const auto& e : fs::directory_iterator(out))
        if (e.is_directory() && e.path().filename().string().rfind("ovl_", 0) == 0)
            v.push_back(e.path().filename().string());
    return v;
}

bool run(const fs::path& root, RecompileResult& r) {
    std::vector<CodeBlock> blocks;
    std::string err;
    if (!load_code_blocks((root / "cap").string(), blocks, err)) return false;
    return recompile_program(program(), {}, {}, blocks, (root / "out").string(), r, err);
}
}  // namespace

TEST(capture_of_unchanged_main_program_code_becomes_a_main_function) {
    fs::path root = fs::temp_directory_path() / "nativetm_cap_main";
    fs::remove_all(root);
    PsxExe exe = program();
    // Code at the program's own address, unchanged, reached only by a pointer.
    std::vector<uint8_t> bytes(exe.text.begin(), exe.text.end());
    std::vector<uint8_t> leaf = words(hidden_leaf(kBase + 8, 7));
    std::copy(leaf.begin(), leaf.end(), bytes.begin() + 8);
    PsxExe patched = exe;
    std::copy(leaf.begin(), leaf.end(), patched.text.begin() + 8);
    write_capture(root / "cap", kBase + 12, kBase, bytes);
    std::vector<CodeBlock> blocks;
    std::string err;
    CHECK(load_code_blocks((root / "cap").string(), blocks, err));
    RecompileResult r;
    CHECK(recompile_program(patched, {}, {}, blocks, (root / "out").string(), r, err));
    CHECK(r.blocks == 0);
    CHECK(modules(root / "out").empty());
    CHECK(contains(table(root / "out"), "{0x8001000Cu, func_8001000C}"));
}

TEST(capture_above_the_program_leaves_the_program_out) {
    fs::path root = fs::temp_directory_path() / "nativetm_cap_clip";
    fs::remove_all(root);
    PsxExe exe = program();
    uint32_t end = exe.t_addr + exe.t_size;
    std::vector<uint8_t> bytes(exe.text.begin(), exe.text.end());
    std::vector<uint8_t> code = words(hidden_leaf(end, 5));
    bytes.insert(bytes.end(), code.begin(), code.end());
    write_capture(root / "cap", end + 4, kBase, bytes);
    RecompileResult r;
    CHECK(run(root, r));
    CHECK(r.blocks == 1);
    auto mods = modules(root / "out");
    CHECK(mods.size() == 1);
    if (mods.size() == 1) {
        std::string t = table(root / "out", mods[0]);
        CHECK(!contains(t, "{0x80010000u"));
        char want[64];
        std::snprintf(want, sizeof want, "{0x%08Xu, %s_func_%08X", end + 4, mods[0].c_str(), end + 4);
        CHECK(contains(t, want));
    }
}

TEST(capture_above_the_program_keeps_code_unpacked_over_it) {
    fs::path root = fs::temp_directory_path() / "nativetm_cap_keep";
    fs::remove_all(root);
    PsxExe exe = program();
    uint32_t end = exe.t_addr + exe.t_size;
    // The game unpacked new code over its program as well: that part stays.
    Asm over(kBase);
    over.addiu(SP, SP, -8);
    over.lw(RA, 4, SP);
    over.jr(RA);
    over.addiu(SP, SP, 8);
    std::vector<uint8_t> bytes = words(over.finish());
    bytes.resize(end - kBase, 0);
    std::vector<uint8_t> code = words(hidden_leaf(end, 5));
    bytes.insert(bytes.end(), code.begin(), code.end());
    write_capture(root / "cap", end + 4, kBase, bytes);
    RecompileResult r;
    CHECK(run(root, r));
    auto mods = modules(root / "out");
    CHECK(mods.size() == 1);
    if (mods.size() == 1) CHECK(contains(table(root / "out", mods[0]), "{0x80010000u"));
}

TEST(captures_of_the_same_code_share_their_targets) {
    fs::path root = fs::temp_directory_path() / "nativetm_cap_share";
    fs::remove_all(root);
    PsxExe exe = program();
    uint32_t at = exe.t_addr + exe.t_size;
    std::vector<uint8_t> code = words(hidden_leaf(at, 1));
    std::vector<uint8_t> more = words(hidden_leaf(at + 16, 2));
    code.insert(code.end(), more.begin(), more.end());
    std::vector<uint8_t> a = code, b = code;
    a.push_back(0x11), a.push_back(0), a.push_back(0), a.push_back(0);  // data after the code differs
    b.push_back(0x22), b.push_back(0), b.push_back(0), b.push_back(0);
    write_capture(root / "cap", at + 4, at, a);
    write_capture(root / "cap", at + 20, at, b);
    RecompileResult r;
    CHECK(run(root, r));
    for (const std::string& m : modules(root / "out")) {
        std::string t = table(root / "out", m);
        char f1[32], f2[32];
        std::snprintf(f1, sizeof f1, "{0x%08Xu", at + 4);
        std::snprintf(f2, sizeof f2, "{0x%08Xu", at + 20);
        CHECK(contains(t, f1));
        CHECK(contains(t, f2));
    }
    CHECK(!modules(root / "out").empty());
}

// A function longer than the usual 64-byte check, whose copies in two
// captures differ only after those bytes: each copy must check all of its
// code, or the run time could pick the copy that no longer matches RAM.
TEST(copies_that_differ_late_check_the_whole_function) {
    fs::path root = fs::temp_directory_path() / "nativetm_cap_late";
    fs::remove_all(root);
    PsxExe exe = program();
    uint32_t at = exe.t_addr + exe.t_size;
    auto body = [&](int last) {
        Asm a(at);
        a.word(0x12345678);
        for (int i = 0; i < 18; ++i) a.addiu(V0, V0, 1);
        a.addiu(V0, V0, last);
        a.jr(RA);
        a.nop();
        return words(a.finish());
    };
    write_capture(root / "cap", at + 4, at, body(5));
    write_capture(root / "cap2", at + 4, at, body(7));
    char name[32];
    std::snprintf(name, sizeof name, "ovl_%08X.bin", at + 4);
    fs::rename(root / "cap2" / name, root / "cap" / "ovl_second.bin");
    RecompileResult r;
    CHECK(run(root, r));
    std::vector<std::string> mods = modules(root / "out");
    CHECK(mods.size() == 2);
    for (const std::string& m : mods) {
        char entry[96];
        std::snprintf(entry, sizeof entry, "{0x%08Xu, %s_func_%08X, 84u,", at + 4, m.c_str(), at + 4);
        CHECK(contains(table(root / "out", m), entry));
    }
}

// A block's own call to such a function goes through the checked lookup,
// so a stale copy is never reached by a direct call either.
TEST(calls_to_copies_that_differ_go_through_the_code_check) {
    fs::path root = fs::temp_directory_path() / "nativetm_cap_call";
    fs::remove_all(root);
    PsxExe exe = program();
    uint32_t at = exe.t_addr + exe.t_size;
    uint32_t callee = at + 20;
    auto body = [&](int last) {
        Asm a(at);
        a.word(0x12345678);
        a.jal_abs(callee);
        a.nop();
        a.jr(RA);
        a.nop();
        for (int i = 0; i < 18; ++i) a.addiu(V0, V0, 1);
        a.addiu(V0, V0, last);
        a.jr(RA);
        a.nop();
        return words(a.finish());
    };
    write_capture(root / "cap", at + 4, at, body(5));
    write_capture(root / "cap2", at + 4, at, body(7));
    char name[32];
    std::snprintf(name, sizeof name, "ovl_%08X.bin", at + 4);
    fs::rename(root / "cap2" / name, root / "cap" / "ovl_second.bin");
    RecompileResult r;
    CHECK(run(root, r));
    std::vector<std::string> mods = modules(root / "out");
    CHECK(mods.size() == 2);
    for (const std::string& m : mods) {
        std::string code = slurp(root / "out" / m / "recomp_code_000.c");
        char indirect[64], direct[64];
        std::snprintf(indirect, sizeof indirect, "rt_call_indirect(ctx, 0x%08Xu);", callee);
        std::snprintf(direct, sizeof direct, "%s_func_%08X(ctx);", m.c_str(), callee);
        CHECK(contains(code, indirect));
        CHECK(!contains(code, direct));
    }
}



// Code the game keeps in files on the disc: built before it ever runs.
namespace {
// Between returns and padding, so nothing but a call leads to it.
void lone_leaf(Asm& a, const std::string& name, int value) {
    a.nop(), a.nop();
    a.label(name);
    a.addiu(V0, ZERO, value), a.nop(), a.jr(RA), a.nop();
}
void caller(Asm& a, uint32_t to) {
    a.addiu(SP, SP, -24), a.sw(RA, 16, SP);
    a.jal_abs(to), a.nop();
    a.lw(RA, 16, SP), a.nop(), a.jr(RA), a.addiu(SP, SP, 24);
}
std::string entry(uint32_t at) {
    char b[32];
    std::snprintf(b, sizeof b, "{0x%08Xu", at);
    return b;
}
}  // namespace

TEST(code_files_are_built_with_what_only_they_call) {
    fs::path root = fs::temp_directory_path() / "nativetm_code_files";
    fs::remove_all(root);
    Asm m(kBase);
    m.jr(RA), m.nop();
    lone_leaf(m, "kept", 3);
    ExeSpec spec;
    spec.words = m.finish();
    PsxExe exe;
    std::string err;
    CHECK(parse_psx_exe(build_exe(spec), exe, err));
    const uint32_t kMenu = 0x80100000u, kLevel = 0x80110000u;
    Asm level(kLevel);
    level.word(0x11), level.word(0x80110001);
    // A table that reads as instructions, with a function straight after it.
    level.address_of("tabled");
    for (int k = 0; k < 6; ++k) level.word(0x801A6098);
    level.label("tabled"), level.word(0x801A6098), level.word(0x801A6098);
    level.label("opened"), caller(level, kLevel + 0x4000);
    lone_leaf(level, "part", 5);
    // Only pointed to, after a jump; and only called, after a number.
    level.j("part"), level.nop();
    level.label("jumped"), level.addiu(V0, ZERO, 6), level.nop(), level.jr(RA), level.nop();
    level.word(0x00470000);
    level.label("numbered"), level.addiu(V0, ZERO, 7), level.nop(), level.jr(RA), level.nop();
    level.address_of("jumped");
    const uint32_t after_jump = level.addr_of("jumped"), after_data = level.addr_of("numbered");
    const uint32_t part = level.addr_of("part"), kept = m.addr_of("kept");
    Asm menu(kMenu);
    menu.word(0x9);
    caller(menu, kept);  // the main program's, which it never calls itself
    caller(menu, part);  // the other file's
    caller(menu, after_data);
    const uint32_t first = kMenu + 4;
    std::map<std::string, std::vector<uint8_t>> disc = {{"BIN/MENU.BIN", words(menu.finish())}, {"BIN/LEVEL.BIN", words(level.finish())}};
    disc["BIN/LEVEL.BIN"].resize(disc["BIN/LEVEL.BIN"].size() + 4096);  // room, not code
    const auto read = [&](const std::string& p, std::vector<uint8_t>& to) { return disc.count(p) && (to = disc[p], true); };
    std::vector<CodeBlock> blocks;
    CHECK(load_code_files({{kMenu, "BIN/MENU.BIN"}, {kLevel, "BIN/LEVEL.BIN"}}, read, blocks, err));
    CHECK(blocks.size() == 2 && blocks[1].bytes.size() < 200);
    // Captured while playing before: the same code isn't built twice.
    std::vector<uint8_t> ram(0x1000);
    const std::vector<uint8_t>& l = disc["BIN/LEVEL.BIN"];
    std::copy(l.begin(), l.begin() + 200, ram.begin() + 0x800);
    CodeBlock seen;
    seen.base = kLevel - 0x800, seen.bytes = ram, seen.targets = {part};
    blocks.push_back(seen);
    RecompileResult r;
    CHECK(recompile_program(exe, {}, {}, blocks, (root / "out").string(), r, err));
    CHECK(r.blocks == 2 && modules(root / "out").size() == 2);
    CHECK(contains(table(root / "out"), entry(kept)));
    std::string all;
    for (const std::string& name : modules(root / "out")) all += table(root / "out", name);
    CHECK(contains(all, entry(part)) && contains(all, entry(first)));
    CHECK(contains(all, entry(level.addr_of("opened"))));
    CHECK(contains(all, entry(after_jump)) && contains(all, entry(after_data)));
    CHECK(!load_code_files({{kMenu, "BIN/GONE.BIN"}}, read, blocks, err) && contains(err, "BIN/GONE.BIN"));
}

TEST(switch_cases_in_a_code_file_stay_in_their_function) {
    fs::path root = fs::temp_directory_path() / "nativetm_code_switch";
    fs::remove_all(root);
    const uint32_t kLevel = 0x80110000u;
    Asm a(kLevel);
    a.word(0x12);
    a.address_of("one"), a.address_of("two"), a.address_of("three");  // the table
    a.label("open");
    a.addiu(SP, SP, -24), a.sw(RA, 16, SP);
    a.li(S6, kLevel + 4);  // its address, far from the jump
    a.label("loop");
    for (int k = 0; k < 24; ++k) a.addiu(V1, V1, 1);
    a.sltiu(V0, A0, 3), a.beq(V0, ZERO, "done"), a.sll(V0, A0, 2), a.addu(V0, V0, S6), a.lw(V0, 0, V0), a.nop(), a.jr(V0), a.nop();
    a.label("one"), a.j("done"), a.addiu(V1, ZERO, 1);
    a.label("done"), a.lw(RA, 16, SP), a.nop(), a.jr(RA), a.addiu(SP, SP, 24);
    a.label("two"), a.j("done"), a.addiu(V1, ZERO, 2);
    a.label("three"), a.bne(A1, ZERO, "loop"), a.addiu(V1, ZERO, 3), a.j("done"), a.nop();
    std::map<std::string, uint32_t> at;
    for (const char* n : {"open", "one", "two", "three", "loop"}) at[n] = a.addr_of(n);
    const auto read = [&](const std::string&, std::vector<uint8_t>& to) { return to = words(a.finish()), true; };
    std::vector<CodeBlock> blocks;
    std::string err;
    CHECK(load_code_files({{kLevel, "BIN/LEVEL.BIN"}}, read, blocks, err));
    RecompileResult r;
    CHECK(recompile_program(program(), {}, {}, blocks, (root / "out").string(), r, err));
    CHECK(r.blocks == 1 && r.block_functions == 1);
    const std::string t = table(root / "out", modules(root / "out")[0]);
    CHECK(contains(t, entry(at["open"])));
    for (const char* n : {"one", "two", "three", "loop"}) CHECK(!contains(t, entry(at[n])));
    const std::string code = slurp(root / "out" / modules(root / "out")[0] / "recomp_code_000.c");
    char label[32];
    std::snprintf(label, sizeof label, "case 0x%08Xu", at["three"]);
    CHECK(contains(code, label));
}

int main() { return run_all_tests(); }
