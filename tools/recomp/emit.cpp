#include "emit.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "mips.h"

namespace fs = std::filesystem;

namespace {

std::string hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof(b), "0x%08Xu", v);
    return b;
}

std::string addr8(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%08X", v);
    return b;
}

const char* const kRegNames[32] = {
    "zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
    "s0",   "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"};
// A register by its MIPS name; register zero is the constant 0.
std::string reg(int n) { return n == 0 ? "0" : std::string("ctx->") + kRegNames[n]; }

// A 16-bit immediate as a value on its own: decimal when non-negative,
// otherwise the 32-bit pattern in hex.
std::string imm_value(int32_t v) { return v >= 0 ? std::to_string(v) : hex(static_cast<uint32_t>(v)); }
// base + a sign-extended immediate, written as plain addition or subtraction.
std::string offset(const std::string& base, int32_t v) {
    if (base == "0") return imm_value(v);
    if (v == 0) return base;
    if (v < 0) return base + " - " + std::to_string(-static_cast<int64_t>(v));
    return base + " + " + std::to_string(v);
}

// Function name prefix: "func_" for the main program, "<module>_func_" for an overlay.
std::string g_prefix = "func_";
std::string fn_name(uint32_t a) { return g_prefix + addr8(a); }

// Checksum of the first bytes of a function, compared against RAM before an
// overlay function runs (the same address can hold different overlays).
constexpr uint32_t kCheckBytes = 64;
uint32_t check_hash(const PsxExe& exe, uint32_t start, uint32_t len) {
    uint32_t h = 2166136261u;
    for (uint32_t a = start; a < start + len; a += 4) {
        h ^= exe.word_at(a);
        h *= 16777619u;
    }
    return h;
}
std::string label(uint32_t a) { return "L_" + addr8(a); }

class FunctionEmitter {
public:
    FunctionEmitter(const PsxExe& exe, const std::set<uint32_t>& starts, Function f, std::ostream& out)
        : exe_(exe), starts_(starts), f_(f), out_(out) {}

    void emit() {
        plan_labels();
        out_ << "void " << fn_name(f_.start) << "(CPUContext* ctx) {\n    (void)ctx;\n";
        uint32_t a = f_.start;
        while (a < f_.end) {
            Insn i = decode(exe_.word_at(a), a);
            if (labels_.count(a)) out_ << label(a) << ":;\n";
            if (has_delay_slot(i.op)) {
                emit_control(i);
                if (labels_.count(a + 4) && a + 4 < f_.end) {
                    // Something jumps straight to the delay slot: give it its own copy.
                    out_ << "    if (0) {\n" << label(a + 4) << ":;\n";
                    emit_plain(insn_at(a + 4), "        ");
                    out_ << "    }\n";
                }
                a += 8;
            } else {
                emit_plain(i, "    ");
                a += 4;
            }
        }
        // Code that runs off the end continues in the next function.
        out_ << "    " << call(f_.end) << "\n}\n\n";
    }

private:
    Insn insn_at(uint32_t a) const { return decode(exe_.contains(a) ? exe_.word_at(a) : 0, a); }
    bool inside(uint32_t a) const { return a >= f_.start && a < f_.end; }

    void plan_labels() {
        bool has_switch = false;
        for (uint32_t a = f_.start; a < f_.end; a += 4) {
            Insn i = insn_at(a);
            if (!has_delay_slot(i.op)) continue;
            delay_slots_.insert(a + 4);
            if ((is_branch(i.op) && i.op != Op::BLTZAL && i.op != Op::BGEZAL) || i.op == Op::J) {
                if (inside(i.target)) labels_.insert(i.target);
            }
            if (i.op == Op::JR && i.rs != 31) has_switch = true;
        }
        if (has_switch) {
            for (uint32_t a = f_.start; a < f_.end; a += 4)
                if (!delay_slots_.count(a)) {
                    labels_.insert(a);
                    switch_cases_.push_back(a);
                }
        }
    }

    // A call to guest code at target, returning here afterwards.
    std::string call(uint32_t target) const {
        if (starts_.count(target)) return fn_name(target) + "(ctx);";
        return "rt_call_indirect(ctx, " + hex(target) + ");";
    }

    // Transfers control to target: a goto inside the function, otherwise a tail call.
    std::string go(uint32_t target) const {
        if (inside(target)) return "goto " + label(target) + ";";
        return "{ " + call(target) + " return; }";
    }

    // A jump back inside the function closes a loop: charge the loop's
    // length in cycles first, so loops that wait on interrupts let time pass.
    // A loop with no stores only reads and compares: it is waiting for
    // something, and keeps the console's timing whatever the CPU speed, so
    // waits that count their passes still last as long as on the console.
    std::string go_charged(const Insn& i) const {
        if (!inside(i.target) || i.target > i.pc) return go(i.target);
        uint32_t cycles = (i.pc - i.target) / 4 + 2;
        const char* tick = stores_between(i.target, i.pc + 4) ? "rt_loop_tick(" : "rt_wait_tick(";
        return std::string("{ ") + tick + std::to_string(cycles) + "u); " + go(i.target) + " }";
    }

    // Whether [from, to] (the delay slot included) stores to memory other
    // than the stack. Stack stores are locals, such as a wait's pass counter.
    bool stores_between(uint32_t from, uint32_t to) const {
        for (uint32_t a = from; a <= to; a += 4) {
            Insn i = insn_at(a);
            switch (i.op) {
                case Op::SB: case Op::SH: case Op::SWL: case Op::SW: case Op::SWR: case Op::SWC2:
                    if (i.rs != 29) return true;
                    break;
                default:
                    break;
            }
        }
        return false;
    }

    std::string condition(const Insn& i) const {
        std::string s = reg(i.rs);
        // "b label" is beq zero, zero: always taken.
        if ((i.op == Op::BEQ || i.op == Op::BNE) && i.rs == i.rt) return i.op == Op::BEQ ? "1" : "0";
        switch (i.op) {
            case Op::BEQ: return s + " == " + reg(i.rt);
            case Op::BNE: return s + " != " + reg(i.rt);
            case Op::BLEZ: return "(int32_t)" + s + " <= 0";
            case Op::BGTZ: return "(int32_t)" + s + " > 0";
            case Op::BLTZ: case Op::BLTZAL: return "(int32_t)" + s + " < 0";
            default: return "(int32_t)" + s + " >= 0";
        }
    }

    void emit_delay(uint32_t at) { emit_plain(insn_at(at + 4), "        "); }

    void emit_control(const Insn& i) {
        uint32_t link = i.pc + 8;
        out_ << "    {\n";
        switch (i.op) {
            case Op::BLTZAL:
            case Op::BGEZAL:
                out_ << "        int c = " << condition(i) << ";\n";
                out_ << "        " << reg(31) << " = " << hex(link) << ";\n";
                emit_delay(i.pc);
                out_ << "        if (c) " << call(i.target) << "\n";
                break;
            case Op::J:
                emit_delay(i.pc);
                out_ << "        " << go_charged(i) << "\n";
                break;
            case Op::JAL:
                out_ << "        " << reg(31) << " = " << hex(link) << ";\n";
                emit_delay(i.pc);
                out_ << "        " << call(i.target) << "\n";
                break;
            case Op::JR:
                if (i.rs == 31) {
                    emit_delay(i.pc);
                    out_ << "        return;\n";
                } else {
                    out_ << "        uint32_t t = " << reg(i.rs) << ";\n";
                    emit_delay(i.pc);
                    out_ << "        switch (t) {\n";
                    for (uint32_t c : switch_cases_)
                        out_ << "        case " << hex(c) << ": goto " << label(c) << ";\n";
                    out_ << "        default: break;\n        }\n";
                    out_ << "        rt_jr_external(ctx, t);\n        return;\n";
                }
                break;
            case Op::JALR:
                out_ << "        uint32_t t = " << reg(i.rs) << ";\n";
                if (i.rd != 0) out_ << "        " << reg(i.rd) << " = " << hex(link) << ";\n";
                emit_delay(i.pc);
                out_ << "        rt_call_indirect(ctx, t);\n";
                break;
            default:  // conditional branches
                out_ << "        int c = " << condition(i) << ";\n";
                emit_delay(i.pc);
                out_ << "        if (c) " << go_charged(i) << "\n";
                break;
        }
        out_ << "    }\n";
    }

    void emit_plain(const Insn& i, const std::string& ind) {
        const std::string s = reg(i.rs), t = reg(i.rt), d = reg(i.rd);
        const std::string addr = i.rs == 0 ? hex(static_cast<uint32_t>(i.simm)) : offset(s, i.simm);
        auto set = [&](int r, const std::string& expr) {
            if (r != 0) out_ << ind << reg(r) << " = " << expr << ";\n";
        };
        auto load = [&](const std::string& expr) {
            if (i.rt != 0) out_ << ind << t << " = " << expr << ";\n";
            else out_ << ind << "(void)" << expr << ";\n";
        };
        switch (i.op) {
            case Op::SLL:
                if (i.raw != 0) set(i.rd, t + " << " + std::to_string(i.sa));
                break;
            case Op::SRL: set(i.rd, t + " >> " + std::to_string(i.sa)); break;
            case Op::SRA: set(i.rd, "(uint32_t)((int32_t)" + t + " >> " + std::to_string(i.sa) + ")"); break;
            case Op::SLLV: set(i.rd, t + " << (" + s + " & 31)"); break;
            case Op::SRLV: set(i.rd, t + " >> (" + s + " & 31)"); break;
            case Op::SRAV: set(i.rd, "(uint32_t)((int32_t)" + t + " >> (" + s + " & 31))"); break;
            case Op::SYSCALL: out_ << ind << "rt_syscall(ctx, " << hex(i.pc) << ");\n"; break;
            case Op::BREAK:
                out_ << ind << "rt_break(ctx, " << hex(i.pc) << ", " << hex((i.raw >> 6) & 0xFFFFF) << ");\n";
                break;
            case Op::MFHI: set(i.rd, "ctx->hi"); break;
            case Op::MTHI: out_ << ind << "ctx->hi = " << s << ";\n"; break;
            case Op::MFLO: set(i.rd, "ctx->lo"); break;
            case Op::MTLO: out_ << ind << "ctx->lo = " << s << ";\n"; break;
            case Op::MULT: out_ << ind << "rt_mult(ctx, " << s << ", " << t << ");\n"; break;
            case Op::MULTU: out_ << ind << "rt_multu(ctx, " << s << ", " << t << ");\n"; break;
            case Op::DIV: out_ << ind << "rt_div(ctx, " << s << ", " << t << ");\n"; break;
            case Op::DIVU: out_ << ind << "rt_divu(ctx, " << s << ", " << t << ");\n"; break;
            case Op::ADD: case Op::ADDU:
                if (i.rt == 0) set(i.rd, s);
                else if (i.rs == 0) set(i.rd, t);
                else set(i.rd, s + " + " + t);
                break;
            case Op::SUB: case Op::SUBU: set(i.rd, s + " - " + t); break;
            case Op::AND: set(i.rd, s + " & " + t); break;
            case Op::OR:
                if (i.rt == 0) set(i.rd, s);
                else if (i.rs == 0) set(i.rd, t);
                else set(i.rd, s + " | " + t);
                break;
            case Op::XOR: set(i.rd, s + " ^ " + t); break;
            case Op::NOR: set(i.rd, "~(" + s + " | " + t + ")"); break;
            case Op::SLT: set(i.rd, "(int32_t)" + s + " < (int32_t)" + t); break;
            case Op::SLTU: set(i.rd, s + " < " + t); break;
            case Op::ADDI: case Op::ADDIU: set(i.rt, offset(s, i.simm)); break;
            case Op::SLTI: set(i.rt, "(int32_t)" + s + " < " + std::to_string(i.simm)); break;
            case Op::SLTIU: set(i.rt, s + " < " + hex(static_cast<uint32_t>(i.simm))); break;
            case Op::ANDI: set(i.rt, s + " & " + hex(i.uimm)); break;
            case Op::ORI: set(i.rt, i.rs == 0 ? hex(i.uimm) : s + " | " + hex(i.uimm)); break;
            case Op::XORI: set(i.rt, s + " ^ " + hex(i.uimm)); break;
            case Op::LUI: set(i.rt, hex(i.uimm << 16)); break;
            case Op::LB: load("(uint32_t)(int32_t)(int8_t)mem_read8(" + addr + ")"); break;
            case Op::LH: load("(uint32_t)(int32_t)(int16_t)mem_read16(" + addr + ")"); break;
            case Op::LW: load("mem_read32(" + addr + ")"); break;
            case Op::LBU: load("mem_read8(" + addr + ")"); break;
            case Op::LHU: load("mem_read16(" + addr + ")"); break;
            case Op::LWL: load("rt_lwl(" + t + ", " + addr + ")"); break;
            case Op::LWR: load("rt_lwr(" + t + ", " + addr + ")"); break;
            case Op::SB: out_ << ind << "mem_write8(" << addr << ", (uint8_t)" << t << ");\n"; break;
            case Op::SH: out_ << ind << "mem_write16(" << addr << ", (uint16_t)" << t << ");\n"; break;
            case Op::SW: out_ << ind << "mem_write32(" << addr << ", " << t << ");\n"; break;
            case Op::SWL: out_ << ind << "rt_swl(" << t << ", " << addr << ");\n"; break;
            case Op::SWR: out_ << ind << "rt_swr(" << t << ", " << addr << ");\n"; break;
            case Op::MFC0: set(i.rt, "rt_mfc0(ctx, " + std::to_string(i.rd) + ")"); break;
            case Op::MTC0: out_ << ind << "rt_mtc0(ctx, " << int(i.rd) << ", " << t << ");\n"; break;
            case Op::RFE: out_ << ind << "rt_rfe(ctx);\n"; break;
            case Op::MFC2: set(i.rt, "rt_mfc2(ctx, " + std::to_string(i.rd) + ")"); break;
            case Op::CFC2: set(i.rt, "rt_cfc2(ctx, " + std::to_string(i.rd) + ")"); break;
            case Op::MTC2: out_ << ind << "rt_mtc2(ctx, " << int(i.rd) << ", " << t << ");\n"; break;
            case Op::CTC2: out_ << ind << "rt_ctc2(ctx, " << int(i.rd) << ", " << t << ");\n"; break;
            case Op::GTE_CMD: out_ << ind << "rt_gte_command(ctx, " << hex(i.raw) << ");\n"; break;
            case Op::LWC2: out_ << ind << "rt_mtc2(ctx, " << int(i.rt) << ", mem_read32(" << addr << "));\n"; break;
            case Op::SWC2: out_ << ind << "rt_swc2(ctx, " << int(i.rt) << ", " << addr << ");\n"; break;
            case Op::INVALID:
                out_ << ind << "rt_invalid(ctx, " << hex(i.pc) << ", " << hex(i.raw) << ");\n";
                break;
            default:
                // A jump or branch inside a delay slot: not supported, reported at runtime.
                out_ << ind << "rt_log_once(\"jump in delay slot at %08X ignored\", " << hex(i.pc) << ");\n";
                break;
        }
    }

    const PsxExe& exe_;
    const std::set<uint32_t>& starts_;
    Function f_;
    std::ostream& out_;
    std::set<uint32_t> labels_;
    std::set<uint32_t> delay_slots_;
    std::vector<uint32_t> switch_cases_;
};

bool write_text(const fs::path& p, const std::string& text, std::string& err) {
    std::ofstream f(p, std::ios::binary);
    f << text;
    if (!f) {
        err = "cannot write " + p.string();
        return false;
    }
    return true;
}

std::string code_file_name(size_t n) {
    char b[32];
    std::snprintf(b, sizeof(b), "recomp_code_%03zu.c", n);
    return b;
}

}  // namespace

bool emit_c(const PsxExe& exe, const std::vector<Function>& functions, const std::string& out_dir,
            const EmitOptions& options, std::string& err) {
    std::error_code ec;
    fs::create_directories(out_dir, ec);
    if (ec) {
        err = "cannot create " + out_dir + ": " + ec.message();
        return false;
    }
    fs::path dir(out_dir);
    g_prefix = options.module.empty() ? "func_" : options.module + "_func_";
    std::set<uint32_t> starts;
    for (auto& f : functions) starts.insert(f.start);
    std::set<uint32_t> skip(options.skip.begin(), options.skip.end());

    std::ostringstream header;
    header << "/* Generated by nativetm-recomp. Do not edit. */\n"
           << "#ifndef NATIVETM_RECOMP_H\n#define NATIVETM_RECOMP_H\n\n"
           << "#include \"psx_cpu_ops.h\"\n#include \"psx_runtime.h\"\n\n";
    for (auto& f : functions) header << "void " << fn_name(f.start) << "(CPUContext* ctx);\n";
    header << "\n#endif\n";
    if (!write_text(dir / "recomp.h", header.str(), err)) return false;

    std::ostringstream table;
    table << "/* Generated by nativetm-recomp. Do not edit. */\n#include \"recomp.h\"\n\n";
    if (options.module.empty()) {
        table << "const uint32_t recomp_entry_pc = " << hex(exe.pc0) << ";\n\n";
        for (const std::string& m : options.overlay_modules) table << "RecompFunc " << m << "_lookup(uint32_t addr);\n";
        table << "static const struct { uint32_t addr; RecompFunc fn; } recomp_table[] = {\n";
        for (auto& f : functions) table << "    {" << hex(f.start) << ", " << fn_name(f.start) << "},\n";
    } else {
        table << "static const struct { uint32_t addr; RecompFunc fn; uint32_t len; uint32_t hash; } recomp_table[] = {\n";
        for (auto& f : functions) {
            uint32_t len = std::min<uint32_t>(kCheckBytes, f.end - f.start);
            table << "    {" << hex(f.start) << ", " << fn_name(f.start) << ", " << len << "u, "
                  << hex(check_hash(exe, f.start, len)) << "},\n";
        }
    }
    if (functions.empty()) table << (options.module.empty() ? "    {0u, 0},\n" : "    {0u, 0, 0u, 0u},\n");
    table << "};\n\n";
    if (options.module.empty()) table << "RecompFunc recomp_lookup(uint32_t addr) {\n";
    else table << "RecompFunc " << options.module << "_lookup(uint32_t addr) {\n";
    table << "    size_t lo = 0, hi = sizeof(recomp_table) / sizeof(recomp_table[0]);\n"
          << "    while (lo < hi) {\n"
          << "        size_t mid = (lo + hi) / 2;\n"
          << "        if (recomp_table[mid].addr == addr) {\n";
    if (options.module.empty()) {
        table << "            return recomp_table[mid].fn;\n";
    } else {
        table << "            uint32_t h = 2166136261u;\n"
              << "            for (uint32_t a = addr; a < addr + recomp_table[mid].len; a += 4) {\n"
              << "                h ^= mem_read32(a);\n"
              << "                h *= 16777619u;\n"
              << "            }\n"
              << "            return h == recomp_table[mid].hash ? recomp_table[mid].fn : 0;\n";
    }
    table << "        }\n"
          << "        if (recomp_table[mid].addr < addr) lo = mid + 1; else hi = mid;\n"
          << "    }\n";
    if (options.module.empty()) {
        for (const std::string& m : options.overlay_modules) {
            table << "    {\n        RecompFunc fn = " << m << "_lookup(addr);\n"
                  << "        if (fn) return fn;\n    }\n";
        }
    }
    table << "    return 0;\n}\n";
    if (!write_text(dir / "recomp_funcs.c", table.str(), err)) return false;

    std::ostringstream all;
    all << "/* Generated by nativetm-recomp: every generated file in one unit. */\n"
        << "#include \"recomp_funcs.c\"\n";
    size_t per_file = std::max<size_t>(1, options.functions_per_file);
    size_t files = 0;
    for (size_t first = 0; first < functions.size() || files == 0; first += per_file) {
        std::ostringstream code;
        code << "/* Generated by nativetm-recomp. Do not edit. */\n#include \"recomp.h\"\n\n";
        for (size_t k = first; k < std::min(functions.size(), first + per_file); ++k) {
            const Function& f = functions[k];
            if (skip.count(f.start)) {
                code << "void " << fn_name(f.start) << "(CPUContext* ctx) {\n    (void)ctx;\n"
                     << "    rt_log_once(\"skipped function %08X called\", " << hex(f.start) << ");\n}\n\n";
            } else {
                FunctionEmitter(exe, starts, f, code).emit();
            }
        }
        std::string name = code_file_name(files++);
        if (!write_text(dir / name, code.str(), err)) return false;
        all << "#include \"" << name << "\"\n";
        if (functions.empty()) break;
    }
    // Remove code files left over from an earlier, larger run.
    for (size_t n = files;; ++n) {
        fs::path stale = dir / code_file_name(n);
        if (!fs::exists(stale)) break;
        fs::remove(stale, ec);
    }
    return write_text(dir / "recomp_all.c", all.str(), err);
}
