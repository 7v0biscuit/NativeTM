#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../programs/asm.h"
#include "../testing.h"
#include "analysis.h"
#include "emit.h"
#include "exe_builder.h"

namespace fs = std::filesystem;

namespace {
constexpr uint32_t kBase = 0x80010000;

std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

struct Emitted {
    bool ok = false;
    fs::path dir;
    std::string code;   // all recomp_code_*.c files concatenated
    std::string table;  // recomp_funcs.c
};

Emitted emit(Asm& a, const EmitOptions& opt = {}, const char* name = "emit") {
    ExeSpec s;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    Emitted e;
    e.dir = fs::temp_directory_path() / (std::string("nativetm_") + name);
    fs::remove_all(e.dir);
    e.ok = emit_c(exe, discover_functions(exe, {}), e.dir.string(), opt, err);
    if (!e.ok) std::printf("emit error: %s\n", err.c_str());
    for (int i = 0; fs::exists(e.dir / ("recomp_code_" + std::string(i < 10 ? "00" : "0") + std::to_string(i) + ".c")); ++i)
        e.code += slurp(e.dir / ("recomp_code_" + std::string(i < 10 ? "00" : "0") + std::to_string(i) + ".c"));
    e.table = slurp(e.dir / "recomp_funcs.c");
    return e;
}

bool contains(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }
}  // namespace

TEST(writes_the_game_default_cpu_speed) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.cpu_speed = 8;
    auto e = emit(a, opt, "speed");
    CHECK(e.ok);
    CHECK(contains(e.table, "const uint32_t recomp_cpu_speed = 8u;"));
    auto d = emit(a, {}, "nospeed");
    CHECK(contains(d.table, "const uint32_t recomp_cpu_speed = 0u;"));  // runtime default
}

TEST(the_game_asks_which_special_a_driver_fires) {
    Asm a(kBase);
    a.lw(T0, 144, A0);
    a.lw(T1, 48, A0);
    a.lw(T2, 52, A0);
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.imports.special = kBase;
    opt.imports.special_computer = kBase + 4;
    auto e = emit(a, opt, "special");
    CHECK(e.ok);
    CHECK(contains(e.code, "ctx->t0 = rt_import_special(ctx->a0, mem_read32(ctx->a0 + 144));"));
    CHECK(contains(e.code, "ctx->t1 = rt_import_special(ctx->a0, mem_read32(ctx->a0 + 48));"));
    CHECK(contains(e.code, "ctx->t2 = mem_read32(ctx->a0 + 52);"));
    CHECK(!contains(emit(a, EmitOptions{}, "nospecial").code, "rt_import_special"));
}

TEST(a_game_with_a_file_for_each_kind_of_car_asks_for_imported_ones) {
    Asm a(kBase);
    a.lw(T0, 24, A0);
    a.lw(T1, 24, A0);
    a.lw(T2, 24, A0);
    a.lw(T3, 24, A0);
    a.lw(T4, 24, A0);
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    ImportCalls& i = opt.imports;
    i.list = i.loaded = i.driver = i.lookup = kBase;
    i.roster = 0x80020000, i.players = 0x80020010, i.kinds = 14, i.in_menu = 0x80020020, i.menu_value = 2;
    i.table = 0x80020030, i.count = 0x80020040, i.names = 0x80020050;
    i.listed = {kBase}, i.file = kBase + 4, i.record = kBase + 8, i.named = {kBase + 12};
    auto e = emit(a, opt, "kinds");
    CHECK(e.ok);
    CHECK(contains(e.code, "rt_import_list(0x80020000u, 0x80020010u, 0x0000000Eu, 0x80020020u, 0x00000002u);"));
    CHECK(contains(e.code, "rt_import_loaded(ctx, 0x80020030u, 0x80020040u);"));
    CHECK(contains(e.code, "rt_import_driver(ctx);") && contains(e.code, "rt_import_lookup(ctx);"));
    CHECK(contains(e.code, "ctx->t0 = rt_import_listed(ctx->a0 + 24);"));
    CHECK(contains(e.code, "ctx->t1 = rt_import_file(ctx->a0 + 24);"));
    CHECK(contains(e.code, "ctx->t2 = rt_import_record(ctx->a0 + 24);"));
    CHECK(contains(e.code, "ctx->t3 = rt_import_name(ctx->a0 + 24, 0x80020050u);"));
    CHECK(contains(e.code, "ctx->t4 = mem_read32(ctx->a0 + 24);"));
}

TEST(halved_ground_is_put_right) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.imports.halved.at = kBase;
    opt.imports.halved.corners = 0x80012340, opt.imports.halved.middles = 0x80012350;
    auto e = emit(a, opt, "halved");
    CHECK(e.ok);
    CHECK(contains(e.code, "rt_halved(0x80012340u, 0x80012350u);"));
}

TEST(the_games_loader_asks_for_imported_vehicles_first) {
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.imports.load = opt.imports.setup = kBase;
    opt.imports.textures = 0x80012340, opt.imports.computer_textures = 0x80012350;
    opt.imports.models = 0x80012360, opt.imports.computer_models = 0x80012370;
    opt.imports.setup_player = 0x80012380, opt.imports.setup_computer = 0x80012390, opt.imports.drivers = 0x800123A0;
    auto e = emit(a, opt, "imports");
    CHECK(e.ok);
    CHECK(contains(e.code, "if (rt_import(ctx, 0x80012340u, 0x80012350u, 0x80012360u, 0x80012370u)) {"));
    CHECK(contains(e.code, "rt_import_setup(ctx, 0x80012380u, 0x80012390u, 0x800123A0u);"));
    EmitOptions list;
    list.imports.match = list.imports.numbers = list.imports.find = kBase;
    list.imports.first_player = 0x80012340, list.imports.computers = 0x80012350, list.imports.computer_count = 0x80012360;
    list.imports.first_boss = 16;
    list.imports.first_car = 0x80012370, list.imports.car_size = 0x2000;
    e = emit(a, list, "matchimports");
    CHECK(contains(e.code, "rt_import_match(ctx, 0x80012340u, 0x80012350u, 0x80012360u, 0x00000010u);"));
    CHECK(contains(e.code, "rt_import_numbers(ctx, 0x80012370u, 0x00002000u);"));
    CHECK(contains(e.code, "if (rt_import_find(ctx, ctx->a0, ctx->a1)) {"));
    list.imports.take = kBase, list.imports.car_copy = 0x82;
    CHECK(contains(emit(a, list, "take").code, "rt_import_take(ctx, 0x80012370u, 0x00002000u, 0x00000082u, 0);"));
    list.imports.take_computer = kBase, list.imports.take = 0;
    CHECK(contains(emit(a, list, "takecomputer").code, "0x00000082u, 1);"));
    EmitOptions engines;
    engines.imports.engine = kBase, engines.imports.engine_kinds = 3;
    CHECK(contains(emit(a, engines, "engines").code, "rt_import_engine(ctx->a0 - 1u < 0x00000003u ? mem_read32(ctx->s1 + 4) : 0);"));
    engines.imports.engine_from = 0x80012344;
    CHECK(contains(emit(a, engines, "enginesfrom").code, "rt_import_engine(ctx->ra == 0x80012344u ? ctx->s3 : 0);"));
    list.imports.find_name = 1;
    CHECK(contains(emit(a, list, "matchnames").code, "if (rt_import_find(ctx, ctx->a1, ctx->a0)) {"));
    EmitOptions body;
    body.imports.body = kBase, body.imports.body_player = 0x80012340, body.imports.body_computer = 0x80012350;
    body.imports.level = 0x80018000, body.imports.computers = 0x80012360, body.imports.computer_size = 0x560;
    CHECK(contains(emit(a, body, "bodies").code, "rt_import_body(ctx, 0x80012340u, 0x80012350u, 0x80018000u, 0x80012360u, 0x00000560u);"));
    EmitOptions show;
    show.imports.show.car = kBase, show.imports.show.packets = "a0+8";
    show.imports.show.name_at = kBase, show.imports.show.name_in = "v0";
    e = emit(a, show, "show");
    CHECK(contains(e.code, "if (rt_import_show(ctx->a0 + 8u, 0)) {\n        func_80010000(ctx);\n        rt_import_shown();\n        return;"));
    CHECK(contains(e.code, "ctx->v0 = rt_import_shown_name(ctx->v0);"));
    show.imports.show.from = {0x80012344, 0x80012348}, show.imports.show.kind = 0x232D, show.imports.show.only = 0x80012350;
    show.imports.show.when = 0x80012360, show.imports.show.when_value = 2, show.imports.show.packets = "a2", show.imports.show.list = "a1";
    CHECK(contains(emit(a, show, "showwhen").code,
                   "if ((ctx->ra == 0x80012344u || ctx->ra == 0x80012348u) && mem_read16(ctx->a0) == 0x0000232Du && mem_read32(0x80012350u) == ctx->a0 && "
                   "mem_read32(0x80012360u) == 0x00000002u && rt_import_show(ctx->a2, ctx->a1)) {"));
    auto plain = emit(a, EmitOptions{}, "noimports");
    CHECK(!contains(plain.code, "rt_import"));
}

TEST(stats_wrap_the_store_that_sets_them) {
    Asm a(kBase);
    a.addiu(V0, ZERO, 115);
    a.addiu(V1, ZERO, 7);
    a.sw(V0, 68, A0);
    a.sh(V1, 72, A0);
    a.jr(RA);
    a.nop();
    a.word(12);  // a weapon's damage, in the program's data
    ExeSpec s;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    std::vector<StatDef> stats = {{"truck.armor", 0, kBase + 8, 0}, {"truck.speed", 0, kBase + 12, 0},
                                  {"weapons.missile", 4, kBase + 24, 0}};
    CHECK(resolve_stats(exe, stats, err));
    CHECK_EQ(stats[0].original, 115);
    CHECK_EQ(stats[1].original, 7);
    CHECK_EQ(stats[2].original, 12);
    EmitOptions opt;
    opt.stats = stats;
    auto e = emit(a, opt, "stats");
    CHECK(e.ok);
    CHECK(contains(e.code, "mem_write32(ctx->a0 + 68, rt_stat(0u, ctx->v0));"));
    CHECK(contains(e.code, "mem_write16(ctx->a0 + 72, (uint16_t)rt_stat(1u, ctx->v1));"));
    CHECK(contains(e.table, "{\"truck.armor\", 0u, 0x80010008u, 115, 0, 0u},"));
    CHECK(contains(e.table, "{\"weapons.missile\", 4u, 0x80010018u, 12, 0, 0u},"));
    CHECK(contains(e.table, "const uint32_t recomp_stat_count = 3u;"));
    // A different version of the game: nothing is set there.
    std::vector<StatDef> wrong = {{"truck.armor", 0, kBase + 16, 0}};
    CHECK(!resolve_stats(exe, wrong, err));
    CHECK(contains(err, "truck.armor"));
    wrong = {{"weapons.missile", 4, 0x80100000, 0}};
    CHECK(!resolve_stats(exe, wrong, err));
}

TEST(numbers_in_a_disc_file_are_read) {
    std::vector<uint8_t> file(12, 0);
    file[2] = 0xFE, file[3] = 0xFF;                                    // s16 -2
    file[4] = 0x34, file[5] = 0x12, file[6] = 0x02, file[7] = 0x24;    // addiu v0, zero, 0x1234
    StatDef d;
    CHECK(parse_stat("axel.grip", "s16 2 A.BIN", d));
    CHECK(resolve_file_stat(file, d));
    CHECK_EQ(d.original, -2);
    CHECK(parse_stat("axel.speed", "set 0x80100004 4 A.BIN", d));
    CHECK(resolve_file_stat(file, d));
    CHECK_EQ(d.original, 0x1234);
    d.offset = 8;  // no number is loaded there
    CHECK(!resolve_file_stat(file, d));
    d.offset = 10;  // past the end
    CHECK(!resolve_file_stat(file, d));
}
TEST(stats_can_be_in_a_disc_file) {
    StatDef d;
    CHECK(parse_stat("axel.damage", "s32 0x91DC DATA/AXEL.MR", d));
    CHECK_EQ(d.file, std::string("DATA/AXEL.MR"));
    CHECK_EQ(d.addr, 0x91DCu);
    CHECK(!parse_stat("axel.damage", "set 0x91DC DATA/AXEL.MR", d));  // instructions are in the program
    CHECK(!parse_stat("axel.damage", "s32 0x91DC DATA/AXEL.MR x", d));
    CHECK(!parse_stat("axel.damage", "s32 0x91DC DATA/A\"B", d));
    CHECK(parse_stat("axel.damage", "s32 0x91DC DATA/AXEL.MR", d));
    PsxExe exe;
    exe.t_addr = kBase;
    exe.text.assign(16, 0);
    std::vector<StatDef> stats = {d};
    std::string err;
    CHECK(resolve_stats(exe, stats, err));  // not looked for in the program
    Asm a(kBase);
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.stats = stats;
    auto e = emit(a, opt, "statfile");
    CHECK(contains(e.table, "{\"axel.damage\", " + std::to_string(d.bytes) + "u, 0x000091DCu, 0, \"DATA/AXEL.MR\", 0u},"));
}

TEST(stats_can_be_set_by_code_loaded_from_the_disc) {
    StatDef d;
    CHECK(parse_stat("axel.armor", "set 0x80010004 0x40 BIN/GAME.BIN", d));
    CHECK_EQ(d.bytes, 0u);
    CHECK_EQ(d.addr, kBase + 4);
    CHECK_EQ(d.offset, 0x40u);
    CHECK_EQ(d.file, std::string("BIN/GAME.BIN"));
    StatDef bad;
    CHECK(!parse_stat("axel.armor", "set 0x80010004 0x40", bad));
    CHECK(!parse_stat("axel.armor", "set 0x80010002 0x40 BIN/GAME.BIN", bad));
    CHECK(!parse_stat("axel.armor", "set 0x80010004 0x42 BIN/GAME.BIN", bad));
    CHECK(!parse_stat("axel.armor", "set 0x80010004 0x40 BIN/GAME.BIN x", bad));
    StatDef store = d, sum = d;
    store.addr = kBase + 8;
    sum.addr = kBase + 12;
    Asm a(kBase);
    a.nop();
    a.addiu(V0, ZERO, 750);
    a.sw(V0, 68, A0);
    a.addiu(V1, V0, 750);  // not a number on its own: another program's code
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.stats = {d, store, sum};
    opt.module = "ovl_1";
    auto block = emit(a, opt, "statblock");
    CHECK(contains(block.code, "ctx->v0 = rt_stat(0u, 0x000002EEu);"));
    CHECK(contains(block.code, "mem_write32(ctx->a0 + 68, rt_stat(1u, ctx->v0));"));
    CHECK(contains(block.code, "ctx->v1 = ctx->v0 + 750;"));
    // The program itself has something else at that address.
    opt.module.clear();
    auto main = emit(a, opt, "statblockmain");
    CHECK(!contains(main.code, "rt_stat("));
    CHECK(contains(main.table, "{\"axel.armor\", 0u, 0x80010004u, 0, \"BIN/GAME.BIN\", 64u},"));
}

TEST(stats_wrap_the_load_of_a_number) {
    // A weapon's damage handed to a routine: one load in plain code, one in
    // the delay slot of the call.
    Asm a(kBase);
    a.addiu(A3, ZERO, 15);
    a.jal("sub");
    a.addiu(A1, ZERO, -7);
    a.addiu(V0, V0, 1);  // not a load of a number
    a.jr(RA);
    a.nop();
    a.label("sub");
    a.jr(RA);
    a.nop();
    ExeSpec s;
    s.words = a.finish();
    PsxExe exe;
    std::string err;
    parse_psx_exe(build_exe(s), exe, err);
    std::vector<StatDef> stats = {{"weapons.power", 0, kBase, 0}, {"weapons.ram", 0, kBase + 8, 0}};
    CHECK(resolve_stats(exe, stats, err));
    CHECK_EQ(stats[0].original, 15);
    CHECK_EQ(stats[1].original, -7);
    EmitOptions opt;
    opt.stats = stats;
    auto e = emit(a, opt, "statload");
    CHECK(contains(e.code, "ctx->a3 = rt_stat(0u, 0x0000000Fu);"));
    CHECK(contains(e.code, "ctx->a1 = rt_stat(1u, 0xFFFFFFF9u);"));
    std::vector<StatDef> wrong = {{"weapons.power", 0, kBase + 12, 0}};
    CHECK(!resolve_stats(exe, wrong, err));
}

TEST(writes_function_table_and_entry) {
    Asm a(kBase);
    a.jal("f");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("f");
    a.jr(RA);
    a.nop();
    auto e = emit(a);
    CHECK(e.ok);
    CHECK(contains(e.table, "const uint32_t recomp_entry_pc = 0x80010000u;"));
    CHECK(contains(e.table, "{0x80010000u, func_80010000}"));
    CHECK(contains(e.table, "{0x80010010u, func_80010010}"));
    CHECK(contains(e.table, "RecompFunc recomp_lookup(uint32_t addr)"));
    CHECK(contains(slurp(e.dir / "recomp.h"), "void func_80010010(CPUContext* ctx);"));
    CHECK(contains(slurp(e.dir / "recomp_all.c"), "#include \"recomp_code_000.c\""));
    CHECK(contains(e.code, "ctx->ra = 0x80010008u;"));
    CHECK(contains(e.code, "func_80010010(ctx);"));
}

TEST(loops_become_do_while_with_delay_slot_first) {
    Asm a(kBase);
    a.label("loop");
    a.addiu(T0, T0, -1);
    a.bne(T0, ZERO, "loop");
    a.addiu(V0, V0, 1);
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "branch");
    CHECK(contains(e.code,
                   "    do {\n"
                   "        ctx->t0 = ctx->t0 - 1;\n"
                   "        ctx->v0 = ctx->v0 + 1;\n"
                   "    } while (rt_wait_while(ctx->t0 != 0, 3u));\n"));
    CHECK(!contains(e.code, "goto"));
    CHECK(!contains(e.code, "L_80010000:"));
    CHECK(contains(e.code, "return;"));
}

TEST(backward_branches_advance_time_by_the_loop_length) {
    Asm a(kBase);
    a.label("loop");
    a.lw(T1, 0, T0);
    a.addiu(T0, T0, 4);
    a.bne(T1, ZERO, "loop");
    a.nop();
    a.beq(T1, ZERO, "out");  // forward: no time charged
    a.nop();
    a.label("out");
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "loop_tick");
    // The loop only reads: it is waiting, so it keeps the console's timing.
    CHECK(contains(e.code, "} while (rt_wait_while(ctx->t1 != 0, 4u));"));
    CHECK(contains(e.code, "if (ctx->t1 == 0) goto L_80010018;"));
}

TEST(loops_that_only_count_on_the_stack_are_still_waiting) {
    Asm a(kBase);
    a.label("loop");
    a.lw(T1, 0x10, SP);
    a.addiu(T1, T1, -1);
    a.sw(T1, 0x10, SP);
    a.bne(T1, ZERO, "loop");
    a.nop();
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "stack_wait");
    CHECK(contains(e.code, "} while (rt_wait_while(ctx->t1 != 0, 5u));"));
}

TEST(loops_that_store_are_charged_as_work) {
    Asm a(kBase);
    a.label("loop");
    a.sw(ZERO, 0, T0);
    a.addiu(T0, T0, 4);
    a.bne(T0, T1, "loop");
    a.nop();
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "work_tick");
    CHECK(contains(e.code, "} while (rt_loop_while(ctx->t0 != ctx->t1, 4u));"));
}

TEST(writes_to_register_zero_are_dropped) {
    Asm a(kBase);
    a.addiu(ZERO, T0, 5);
    a.lw(ZERO, 0, T0);
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "zero");
    CHECK(!contains(e.code, "ctx->zero ="));
    CHECK(!contains(e.code, "ctx->r["));
    CHECK(contains(e.code, "(void)mem_read32(ctx->t0);"));
}

TEST(indirect_jump_switches_over_function_addresses) {
    Asm a(kBase);
    a.jr(T0);
    a.nop();
    a.label("case1");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    auto e = emit(a, {}, "switch");
    CHECK(contains(e.code, "switch (t)"));
    CHECK(contains(e.code, "case 0x80010008u: goto L_80010008;"));
    CHECK(!contains(e.code, "case 0x80010004u"));  // delay slot is never a target
    CHECK(contains(e.code, "rt_jr_external(ctx, t);"));
}

TEST(skipped_functions_become_logging_stubs) {
    Asm a(kBase);
    a.jal("f");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("f");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    EmitOptions opt;
    opt.skip = {kBase + 16};
    auto e = emit(a, opt, "skip");
    CHECK(contains(e.code, "skipped function"));
    CHECK(!contains(e.code, "ctx->v0 = 1;"));
}

TEST(splits_code_into_files) {
    Asm a(kBase);
    a.jal("f");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("f");
    a.jr(RA);
    a.nop();
    EmitOptions opt;
    opt.functions_per_file = 1;
    auto e = emit(a, opt, "split");
    CHECK(fs::exists(e.dir / "recomp_code_000.c"));
    CHECK(fs::exists(e.dir / "recomp_code_001.c"));
    CHECK(contains(slurp(e.dir / "recomp_all.c"), "#include \"recomp_code_001.c\""));
}

TEST(label_on_delay_slot_gets_its_own_copy) {
    Asm a(kBase);
    a.beq(A0, ZERO, "slot");
    a.label("slot");
    a.addiu(V0, V0, 1);
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "delaylabel");
    CHECK(contains(e.code, "if (0) {"));
    CHECK(contains(e.code, "L_80010004:"));
}

TEST(lwc2_goes_through_runtime_helper) {
    Asm a(kBase);
    a.lwc2(13, 0x10, T0);
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "lwc2");
    CHECK(e.ok);
    CHECK(contains(e.code, "rt_lwc2(ctx, 13, ctx->t0 + 16);"));
}

TEST(swc2_goes_through_runtime_helper) {
    Asm a(kBase);
    a.swc2(14, 0x10, T0);
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "swc2");
    CHECK(e.ok);
    CHECK(contains(e.code, "rt_swc2(ctx, 14, ctx->t0 + 16);"));
}

TEST(code_reads_like_c) {
    Asm a(kBase);
    a.addiu(SP, SP, -24);
    a.sw(RA, 20, SP);
    a.lw(A0, -4, A1);
    a.addu(S0, A0, ZERO);
    a.addiu(V1, ZERO, -1);
    a.lw(RA, 20, SP);
    a.jr(RA);
    a.addiu(SP, SP, 24);
    auto e = emit(a, {}, "readable");
    CHECK(contains(e.code, "ctx->sp = ctx->sp - 24;"));
    CHECK(contains(e.code, "mem_write32(ctx->sp + 20, ctx->ra);"));
    CHECK(contains(e.code, "ctx->a0 = mem_read32(ctx->a1 - 4);"));
    CHECK(contains(e.code, "ctx->s0 = ctx->a0;"));
    CHECK(contains(e.code, "ctx->v1 = 0xFFFFFFFFu;"));
    CHECK(contains(e.code, "ctx->sp = ctx->sp + 24;"));
}

TEST(forward_branches_become_if_blocks) {
    Asm a(kBase);
    a.beq(A0, ZERO, "skip");
    a.nop();
    a.addiu(V0, ZERO, 1);
    a.label("skip");
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "ifblock");
    CHECK(contains(e.code,
                   "    if (ctx->a0 != 0) {\n"
                   "        ctx->v0 = 1;\n"
                   "    }\n"));
    CHECK(!contains(e.code, "goto"));
}

TEST(if_then_jump_becomes_if_else) {
    Asm a(kBase);
    a.bne(A0, ZERO, "other");
    a.nop();
    a.addiu(V0, ZERO, 1);
    a.b("done");
    a.nop();
    a.label("other");
    a.addiu(V0, ZERO, 2);
    a.label("done");
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "ifelse");
    CHECK(contains(e.code,
                   "    if (ctx->a0 == 0) {\n"
                   "        ctx->v0 = 1;\n"
                   "    } else {\n"
                   "        ctx->v0 = 2;\n"
                   "    }\n"));
    CHECK(!contains(e.code, "goto"));
}

TEST(delay_slot_that_changes_the_condition_runs_after_the_test) {
    Asm a(kBase);
    a.label("loop");
    a.bne(T0, ZERO, "loop");
    a.addiu(T0, T0, -1);
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "delaywrite");
    CHECK(contains(e.code, "c = ctx->t0 != 0;"));
    size_t test = e.code.find("c = ctx->t0 != 0;");
    size_t dec = e.code.find("ctx->t0 = ctx->t0 - 1;");
    CHECK(test < dec);
    CHECK(contains(e.code, "} while (rt_wait_while(c, 2u));"));
}

TEST(jump_tables_switch_over_their_own_entries) {
    Asm a(kBase);
    a.sltiu(AT, A0, 2);
    a.beq(AT, ZERO, "def");
    a.sll(V0, A0, 2);
    a.lui(AT, 0x8001);
    a.addu(AT, AT, V0);
    a.lw(V0, 0x40, AT);  // table at 0x80010040
    a.jr(V0);
    a.nop();
    a.label("case0");
    a.jr(RA);
    a.addiu(V1, ZERO, 1);
    a.label("case1");
    a.jr(RA);
    a.addiu(V1, ZERO, 2);
    a.label("def");
    a.jr(RA);
    a.nop();
    a.nop();
    a.nop();
    a.address_of("case0");
    a.address_of("case1");
    auto e = emit(a, {}, "jumptable");
    CHECK(contains(e.code, "case 0x80010020u: goto L_80010020;"));
    CHECK(contains(e.code, "case 0x80010028u: goto L_80010028;"));
    CHECK(!contains(e.code, "case 0x80010030u"));
    CHECK(!contains(e.code, "L_8001000C:"));
}

// The same switch as compiled elsewhere: the table base built in the bound
// check's delay slot, then added into the shifted index register.
TEST(jump_tables_with_the_base_added_into_the_index) {
    Asm a(kBase);
    a.sltiu(V0, V1, 2);
    a.beq(V0, ZERO, "def");
    a.lui(V0, 0x8001);  // delay slot
    a.addiu(V0, V0, 0x40);
    a.sll(V1, V1, 2);
    a.addu(V1, V1, V0);
    a.lw(V0, 0, V1);  // table at 0x80010040
    a.jr(V0);
    a.nop();
    a.label("case0");
    a.jr(RA);
    a.addiu(V1, ZERO, 1);
    a.label("case1");
    a.jr(RA);
    a.addiu(V1, ZERO, 2);
    a.label("def");
    a.jr(RA);
    a.nop();
    a.nop();
    a.address_of("case0");
    a.address_of("case1");
    auto e = emit(a, {}, "jumptable2");
    CHECK(contains(e.code, "case 0x80010024u: goto L_80010024;"));
    CHECK(contains(e.code, "case 0x8001002Cu: goto L_8001002C;"));
    CHECK(!contains(e.code, "case 0x80010010u"));  // only the table's entries
}

TEST(functions_a_mod_replaces_keep_the_original_under_a_new_name) {
    Asm a(kBase);
    a.jal("f");
    a.nop();
    a.jr(RA);
    a.nop();
    a.label("f");
    a.jr(RA);
    a.addiu(V0, ZERO, 1);
    EmitOptions opt;
    opt.overrides = {"func_80010010"};
    auto e = emit(a, opt, "override");
    CHECK(contains(e.code, "void original_func_80010010(CPUContext* ctx) {"));
    CHECK(!contains(e.code, "void func_80010010(CPUContext* ctx) {"));
    CHECK(contains(e.code, "func_80010010(ctx);"));  // callers reach the mod
    CHECK(contains(e.table, "{0x80010010u, func_80010010}"));
    std::string h = slurp(e.dir / "recomp.h");
    CHECK(contains(h, "void func_80010010(CPUContext* ctx);"));
    CHECK(contains(h, "void original_func_80010010(CPUContext* ctx);"));
}

TEST(addresses_built_in_two_halves_are_written_whole) {
    Asm a(kBase);
    a.lui(T0, 0x8010);
    a.addiu(T0, T0, -32332);
    a.lui(T1, 0x1F80);
    a.ori(T1, T1, 0x1070);
    a.lui(T2, 0x8001);
    a.addiu(T3, T2, 4);  // a different register: kept as two steps
    a.jr(RA);
    a.nop();
    auto e = emit(a, {}, "fold");
    CHECK(contains(e.code, "    ctx->t0 = 0x800F81B4u;\n"));
    CHECK(!contains(e.code, "ctx->t0 = 0x80100000u;"));
    CHECK(contains(e.code, "    ctx->t1 = 0x1F801070u;\n"));
    CHECK(contains(e.code, "ctx->t2 = 0x80010000u;"));
    CHECK(contains(e.code, "ctx->t3 = ctx->t2 + 4;"));
}

int main() { return run_all_tests(); }
