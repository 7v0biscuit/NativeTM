// Code mods: C files that replace recompiled functions.
#include <filesystem>
#include <fstream>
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

PsxExe program() {
    Asm a(kBase);
    a.jal("f");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("f");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    ExeSpec s;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    return exe;
}
}  // namespace

TEST(finds_the_functions_a_mod_defines) {
    auto names = mod_function_names(
        "#include \"recomp.h\"\n"
        "/* void func_11111111(CPUContext* ctx) { } is only a comment */\n"
        "static int helper(void) { return 2; }\n"
        "void func_8005E3A0(CPUContext* ctx) {\n"
        "    original_func_8005E3A0(ctx);\n"
        "}\n"
        "void ovl_1A2B3C4D_func_800D8CD0(CPUContext *ctx)\n{\n}\n"
        "void func_80010000(CPUContext* ctx);\n");
    CHECK(names.size() == 2);
    CHECK(names.size() == 2 && names[0] == "func_8005E3A0");
    CHECK(names.size() == 2 && names[1] == "ovl_1A2B3C4D_func_800D8CD0");
}

TEST(recompiling_with_mods_copies_them_and_renames_what_they_replace) {
    fs::path root = fs::temp_directory_path() / "nativetm_mods";
    fs::remove_all(root);
    fs::create_directories(root / "mods");
    std::ofstream(root / "mods" / "faster.c")
        << "#include \"recomp.h\"\nvoid func_80010010(CPUContext* ctx) { ctx->v0 = 2; }\n";
    std::ofstream(root / "mods" / "notes.txt") << "not code";
    RecompileResult r;
    std::string err;
    PsxExe exe = program();
    CHECK(recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err, (root / "mods").string()));
    CHECK(r.mods == 1);
    CHECK(fs::exists(root / "out" / "mod_faster.c"));
    CHECK(!fs::exists(root / "out" / "mod_notes.c"));
    CHECK(contains(slurp(root / "out" / "recomp_code_000.c"), "void original_func_80010010(CPUContext* ctx) {"));

    // Without the mod the next run restores the original and drops the copy.
    fs::remove(root / "mods" / "faster.c");
    CHECK(recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err, (root / "mods").string()));
    CHECK(r.mods == 0);
    CHECK(!fs::exists(root / "out" / "mod_faster.c"));
    CHECK(contains(slurp(root / "out" / "recomp_code_000.c"), "void func_80010010(CPUContext* ctx) {"));
}

// Mods that change the same function stack: each one's "original" is the mod
// before it, by file name.
TEST(two_mods_can_change_the_same_function) {
    fs::path root = fs::temp_directory_path() / "nativetm_mods_stack";
    fs::remove_all(root);
    fs::create_directories(root / "mods");
    const char* body = "#include \"recomp.h\"\nvoid func_80010010(CPUContext* ctx) { original_func_80010010(ctx); ctx->v0 *= 2; }\n";
    std::ofstream(root / "mods" / "a.c") << body;
    std::ofstream(root / "mods" / "b.c") << body;
    std::ofstream(root / "mods" / "b!.c") << "static int helper(void) { return 1; }\n";  // same safe name as b_.c
    std::ofstream(root / "mods" / "b_.c") << "static int helper2(void) { return 1; }\n";
    RecompileResult r;
    std::string err;
    PsxExe exe = program();
    CHECK(recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err, (root / "mods").string()));
    CHECK_EQ(int(r.mods), 4);
    const std::string a = slurp(root / "out" / "mod_a.c"), b = slurp(root / "out" / "mod_b.c");
    CHECK(contains(a, "#define func_80010010 mod_a_func_80010010\n"));
    CHECK(!contains(a, "#define original_"));
    CHECK(contains(b, "#define original_func_80010010 mod_a_func_80010010\n"));
    CHECK(!contains(b, "#define func_80010010"));
    CHECK(contains(b, "#undef original_func_80010010\n"));
    CHECK(contains(a, body));
}

// A file that comes with NativeTM for a game (such as its game logic timing)
// is built in first, so a player's mod of the same function wraps it, and it
// does not count as one of the player's mods.
TEST(a_built_in_file_goes_under_the_players_mods) {
    fs::path root = fs::temp_directory_path() / "nativetm_mods_built_in";
    fs::remove_all(root);
    fs::create_directories(root / "mods");
    const char* body = "#include \"recomp.h\"\nvoid func_80010010(CPUContext* ctx) { original_func_80010010(ctx); ctx->v0 += 1; }\n";
    std::ofstream(root / "logic.c") << body;
    std::ofstream(root / "mods" / "a.c") << body;
    RecompileResult r;
    std::string err;
    PsxExe exe = program();
    CHECK(recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err, (root / "mods").string(), 0, ResultReader{},
                            OnlineView{}, {}, ImportCalls{}, ModuleSet{}, {(root / "logic.c").string()}));
    CHECK_EQ(int(r.mods), 1);
    CHECK_EQ(int(r.built_in), 1);
    const std::string logic = slurp(root / "out" / "mod_built_in_logic.c"), a = slurp(root / "out" / "mod_a.c");
    CHECK(contains(logic, "#define func_80010010 mod_built_in_logic_func_80010010\n"));
    CHECK(contains(a, "#define original_func_80010010 mod_built_in_logic_func_80010010\n"));
    CHECK(contains(slurp(root / "out" / "recomp_funcs.c"), "const uint32_t recomp_code_mods = 1u;"));

    // On its own it replaces the function and still is not a player's mod.
    fs::remove(root / "mods" / "a.c");
    CHECK(recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err, (root / "mods").string(), 0, ResultReader{},
                            OnlineView{}, {}, ImportCalls{}, ModuleSet{}, {(root / "logic.c").string()}));
    CHECK_EQ(int(r.mods), 0);
    CHECK_EQ(int(r.built_in), 1);
    CHECK(!fs::exists(root / "out" / "mod_a.c"));
    CHECK(contains(slurp(root / "out" / "recomp_funcs.c"), "const uint32_t recomp_code_mods = 0u;"));
}

TEST(a_mod_that_replaces_nothing_is_an_error) {
    fs::path root = fs::temp_directory_path() / "nativetm_mods_bad";
    fs::remove_all(root);
    fs::create_directories(root / "mods");
    std::ofstream(root / "mods" / "typo.c") << "void func_80019999(CPUContext* ctx) { }\n";
    RecompileResult r;
    std::string err;
    PsxExe exe = program();
    CHECK(!recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err, (root / "mods").string()));
    CHECK(contains(err, "typo.c"));
    CHECK(contains(err, "func_80019999"));
}

TEST(new_mod_copies_a_recompiled_function_ready_to_edit) {
    fs::path root = fs::temp_directory_path() / "nativetm_newmod";
    fs::remove_all(root);
    RecompileResult r;
    std::string err, text;
    PsxExe exe = program();
    CHECK(recompile_program(exe, {}, {}, {}, (root / "out").string(), r, err));
    CHECK(mod_template((root / "out").string(), "func_80010010", text, err));
    CHECK(contains(text, "#include \"recomp.h\""));
    CHECK(contains(text, "void func_80010010(CPUContext* ctx) {\n"));
    CHECK(contains(text, "    ctx->v0 = 1;\n"));
    CHECK(mod_function_names(text).size() == 1);
    // By address too, in either case.
    std::string by_addr;
    CHECK(mod_template((root / "out").string(), "0x80010010", by_addr, err));
    CHECK(by_addr == text);
    CHECK(!mod_template((root / "out").string(), "func_80019999", text, err));
    CHECK(contains(err, "func_80019999"));
}

int main() { return run_all_tests(); }
