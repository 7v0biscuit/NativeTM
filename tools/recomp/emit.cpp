#include "emit.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <map>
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
// Store instructions that set a stat, and the stat's index.
std::map<uint32_t, size_t> g_stat_at;
ImportCalls g_imports;
bool one_of(const std::vector<uint32_t>& list, uint32_t a) { return std::find(list.begin(), list.end(), a) != list.end(); }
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
// The same for a module, without the parts of a word that move with it: two
// bits for each word say which.
uint32_t moving_kind(const CodeModule& m, uint32_t a) {
    const auto it = m.moved.find(a);
    if (it == m.moved.end()) return 0;
    return it->second.how == Moves::word ? 3 : it->second.how == Moves::jump ? 2 : 1;
}
uint32_t still_hash(const CodeModule& m, uint32_t start, uint32_t len, uint32_t& kinds) {
    static constexpr uint32_t still[4] = {0xFFFFFFFFu, 0xFFFF0000u, 0xFC000000u, 0u};
    uint32_t h = 2166136261u;
    kinds = 0;
    for (uint32_t a = 0; a < len; a += 4) {
        const uint32_t kind = moving_kind(m, start + a);
        kinds |= kind << (a / 2);
        h ^= m.code.word_at(start + a) & still[kind];
        h *= 16777619u;
    }
    return h;
}
std::string label(uint32_t a) { return "L_" + addr8(a); }

// Whether instruction d may write general register r (r != 0). Unknown or
// trapping instructions count as writing everything.
bool writes_reg(const Insn& d, int r) {
    switch (d.op) {
        case Op::SLL: case Op::SRL: case Op::SRA: case Op::SLLV: case Op::SRLV: case Op::SRAV:
        case Op::MFHI: case Op::MFLO:
        case Op::ADD: case Op::ADDU: case Op::SUB: case Op::SUBU: case Op::AND: case Op::OR:
        case Op::XOR: case Op::NOR: case Op::SLT: case Op::SLTU:
            return d.rd == r;
        case Op::ADDI: case Op::ADDIU: case Op::SLTI: case Op::SLTIU: case Op::ANDI: case Op::ORI:
        case Op::XORI: case Op::LUI: case Op::LB: case Op::LH: case Op::LW: case Op::LBU: case Op::LHU:
        case Op::LWL: case Op::LWR: case Op::MFC0: case Op::MFC2: case Op::CFC2:
            return d.rt == r;
        case Op::SB: case Op::SH: case Op::SW: case Op::SWL: case Op::SWR:
        case Op::MTHI: case Op::MTLO: case Op::MULT: case Op::MULTU: case Op::DIV: case Op::DIVU:
        case Op::MTC0: case Op::RFE: case Op::MTC2: case Op::CTC2: case Op::GTE_CMD:
        case Op::LWC2: case Op::SWC2:
        case Op::BEQ: case Op::BNE: case Op::BLEZ: case Op::BGTZ: case Op::BLTZ: case Op::BGEZ:
        case Op::J: case Op::JR:
            return false;
        default:
            return true;
    }
}

bool is_conditional(Op op) {
    return op == Op::BEQ || op == Op::BNE || op == Op::BLEZ || op == Op::BGTZ || op == Op::BLTZ ||
           op == Op::BGEZ;
}

class FunctionEmitter {
public:
    FunctionEmitter(const PsxExe& exe, const std::set<uint32_t>& starts, Function f, std::ostream& out,
                    std::string name, const CodeModule* movable = nullptr, std::string unit = "", uint32_t placed = 0, uint32_t link = 0)
        : exe_(exe), starts_(starts), f_(f), out_(out), name_(std::move(name)), movable_(movable), unit_(std::move(unit)), placed_(placed), link_(link) {}

    void emit() {
        plan_labels();
        for (uint32_t a = f_.start; a < f_.end;) {
            Insn i = insn_at(a);
            index_[a] = items_.size();
            items_.push_back({a, i, has_delay_slot(i.op)});
            a += has_delay_slot(i.op) ? 8 : 4;
        }
        find_constructs();
        find_used_labels();

        out_ << "void " << name_ << "(CPUContext* ctx) {\n";
        if (needs_c_) out_ << "    int c;\n";
        if (movable_) out_ << "    const uint32_t at = " << unit_ << "_at;\n";
        {
            // Every call takes time, as on the console: code that recurses
            // without looping still lets interrupts and the CD drive move on.
            const uint32_t n = static_cast<uint32_t>(items_.size());
            out_ << "    rt_loop_tick(" << (n < 64 ? n : 64) << "u);\n";
        }
        import_hooks();
        if (link_ && f_.start == link_) out_ << "    recomp_linking(ctx->a3);\n";
        if (placed_ && f_.start == placed_) out_ << "    recomp_placed(ctx->a0);\n";
        std::vector<const Construct*> open;
        for (size_t k = 0; k < items_.size(); ++k) {
            // Close blocks that end before this item, innermost first.
            while (!open.empty() && close_at(*open.back()) == k) {
                --depth_;
                line("}");
                open.pop_back();
            }
            // Open loops that start here, outermost first.
            for (const Construct* c : loops_at(k)) {
                line(c->kind == Kind::Forever ? "for (;;) {" : "do {");
                ++depth_;
                open.push_back(c);
            }
            const Item& it = items_[k];
            if (used_labels_.count(it.a)) out_ << label(it.a) << ":;\n";
            if (g_imports.show.name_at && it.a == g_imports.show.name_at)
                line("ctx->" + g_imports.show.name_in + " = rt_import_shown_name(ctx->" + g_imports.show.name_in + ");");
            const Construct* role = role_[k];
            if (role && role->head == k && (role->kind == Kind::If || role->kind == Kind::IfElse)) {
                line(test_then(it.i, true) + " {");
                ++depth_;
                open.push_back(role);
            } else if (role && role->kind == Kind::IfElse && role->jump == k) {
                emit_plain(insn_at(it.a + 4), ind());
                --depth_;
                line("} else {");
                ++depth_;
            } else if (role && (role->kind == Kind::Loop || role->kind == Kind::Forever) && role->tail == k) {
                close_loop(*role);
                open.pop_back();
            } else if (it.ctrl) {
                emit_control(it.i);
                if (used_labels_.count(it.a + 4) && it.a + 4 < f_.end) {
                    // Something jumps straight to the delay slot: give it its own copy.
                    line("if (0) {");
                    out_ << label(it.a + 4) << ":;\n";
                    ++depth_;
                    emit_plain(insn_at(it.a + 4), ind());
                    --depth_;
                    line("}");
                }
            } else if (k + 1 < items_.size() && fuses(k)) {
                // lui r, hi; addiu/ori r, r, lo: the whole value in one line.
                const Insn& lo = items_[k + 1].i;
                uint32_t v = it.i.uimm << 16;
                v = lo.op == Op::ORI ? (v | lo.uimm) : v + static_cast<uint32_t>(lo.simm);
                line(reg(it.i.rt) + " = " + (moved(it.a) ? place(v) : hex(v)) + ";");
                ++k;
            } else {
                emit_plain(it.i, ind());
            }
        }
        while (!open.empty()) {
            --depth_;
            line("}");
            open.pop_back();
        }
        // Code that runs off the end continues in the next function.
        out_ << "    " << call(f_.end) << "\n}\n\n";
    }

private:
    struct Item {
        uint32_t a;
        Insn i;
        bool ctrl;  // a jump or branch, with its delay slot
    };
    // If: `if (!cond) { head+1 .. tail-1 }`, the branch at head jumping to tail.
    // IfElse: as If, with the then-part ending in a jump (item `jump`) past an
    // else-part that runs to `end`. Loop / Forever: items head .. tail, the
    // backward branch (or jump) at tail closing a do-while (or for (;;)).
    enum class Kind { If, IfElse, Loop, Forever };
    struct Construct {
        Kind kind;
        size_t head, tail, jump = 0, end = 0;
        size_t os() const { return head; }
        size_t oe() const {
            if (kind == Kind::If) return tail;
            if (kind == Kind::IfElse) return end;
            return tail + 1;
        }
        // Whether the item range [s, e) fits inside one of this block's bodies.
        bool holds(size_t s, size_t e) const {
            switch (kind) {
                case Kind::If: return s > head && e <= tail;
                case Kind::IfElse: return (s > head && e <= jump) || (s > jump && e <= end);
                default: return s >= head && e <= tail;
            }
        }
    };

    // Whether item k (a lui) and the next (an addiu / ori of the same register)
    // can be written as one assignment: nothing jumps between them and no
    // block opens or closes there.
    bool fuses(size_t k) const {
        const Item& hi = items_[k];
        const Item& lo = items_[k + 1];
        if (hi.ctrl || lo.ctrl || hi.i.op != Op::LUI || hi.i.rt == 0) return false;
        if ((lo.i.op != Op::ADDIU && lo.i.op != Op::ORI) || lo.i.rs != hi.i.rt || lo.i.rt != hi.i.rt) return false;
        const CodeModule::Moved *a = moved(hi.a), *b = moved(lo.a);
        if (!a != !b || (a && (a->outside || b->outside || lo.i.op != Op::ADDIU))) return false;
        if (used_labels_.count(lo.a) || role_[k + 1] || !loops_at(k + 1).empty()) return false;
        for (const Construct& c : constructs_)
            if (close_at(c) == k + 1) return false;
        return true;
    }

    // How the word at a changes when the module moves, or null.
    const CodeModule::Moved* moved(uint32_t a) const {
        if (!movable_) return nullptr;
        const auto it = movable_->moved.find(a);
        return it == movable_->moved.end() ? nullptr : &it->second;
    }
    // An address in this code, wherever the code is.
    std::string place(uint32_t a) const { return movable_ ? "(" + hex(a) + " + at)" : hex(a); }

    std::string ind() const { return std::string(4 * (depth_ + 1), ' '); }
    void line(const std::string& text) { out_ << ind() << text << "\n"; }

    size_t close_at(const Construct& c) const {
        if (c.kind == Kind::If) return c.tail;
        if (c.kind == Kind::IfElse) return c.end;
        return SIZE_MAX;  // loops close at their own branch item
    }

    std::vector<const Construct*> loops_at(size_t k) const {
        std::vector<const Construct*> v;
        for (const Construct& c : constructs_)
            if ((c.kind == Kind::Loop || c.kind == Kind::Forever) && c.head == k) v.push_back(&c);
        std::sort(v.begin(), v.end(), [](const Construct* x, const Construct* y) { return x->tail > y->tail; });
        return v;
    }

    // The delay slot of the branch at pc does not change what its condition reads.
    bool delay_keeps_condition(const Insn& b) const {
        Insn d = insn_at(b.pc + 4);
        if (b.rs != 0 && writes_reg(d, b.rs)) return false;
        if ((b.op == Op::BEQ || b.op == Op::BNE) && b.rt != 0 && writes_reg(d, b.rt)) return false;
        return true;
    }

    // Emits the delay slot and returns the branch's test as a C condition
    // (negated when `negate`), going through `c` when the slot changes it.
    std::string test_then(const Insn& b, bool negate) {
        if (delay_keeps_condition(b)) {
            emit_plain(insn_at(b.pc + 4), ind());
            return "if (" + (negate ? inverse(b) : condition(b)) + ")";
        }
        line("c = " + condition(b) + ";");
        emit_plain(insn_at(b.pc + 4), ind());
        return negate ? "if (!c)" : "if (c)";
    }

    void close_loop(const Construct& c) {
        const Insn& b = items_[c.tail].i;
        uint32_t cycles = (b.pc - b.target) / 4 + 2;
        bool work = stores_between(b.target, b.pc + 4);
        std::string n = std::to_string(cycles) + "u";
        if (c.kind == Kind::Forever) {
            emit_plain(insn_at(b.pc + 4), ind());
            line(std::string(work ? "rt_loop_tick(" : "rt_wait_tick(") + n + ");");
            --depth_;
            line("}");
            return;
        }
        std::string cond;
        if (delay_keeps_condition(b)) {
            emit_plain(insn_at(b.pc + 4), ind());
            cond = condition(b);
        } else {
            line("c = " + condition(b) + ";");
            emit_plain(insn_at(b.pc + 4), ind());
            cond = "c";
        }
        --depth_;
        line(std::string("} while (") + (work ? "rt_loop_while(" : "rt_wait_while(") + cond + ", " + n + "));");
    }

    // A jump or branch whose target is an item of this function, with no
    // label on its delay slot: one that can become part of a block.
    bool structurable(const Insn& i) const {
        if (!inside(i.target) || !index_.count(i.target)) return false;
        if (labels_.count(i.pc + 4)) return false;
        return i.op == Op::J || is_conditional(i.op);
    }
    static bool always_taken(const Insn& i) { return i.op == Op::J || (i.op == Op::BEQ && i.rs == i.rt); }
    static bool never_taken(const Insn& i) { return i.op == Op::BNE && i.rs == i.rt; }

    // What an imported vehicle needs first thing in this function.
    void import_hooks() {
        const ImportCalls& g = g_imports;
        const uint32_t at = f_.start;
        if (g.halved.at && at == g.halved.at)
            out_ << "    rt_halved(" << hex(g.halved.corners) << ", " << hex(g.halved.middles) << ");\n";
        if (g.load && at == g.load)  // a file of an imported vehicle comes from NativeTM
            out_ << "    if (rt_import(ctx, " << hex(g.textures) << ", " << hex(g.computer_textures) << ", " << hex(g.models) << ", "
                 << hex(g.computer_models) << ")) {\n        rt_return(ctx->ra);\n        return;\n    }\n";
        if (g.setup && at == g.setup)
            out_ << "    rt_import_setup(ctx, " << hex(g.setup_player) << ", " << hex(g.setup_computer) << ", " << hex(g.drivers) << ");\n";
        if (g.list && at == g.list)
            out_ << "    rt_import_list(" << hex(g.roster) << ", " << hex(g.players) << ", " << hex(g.kinds) << ", " << hex(g.in_menu) << ", "
                 << hex(g.menu_value) << ");\n";
        if (g.loaded && at == g.loaded) out_ << "    rt_import_loaded(ctx, " << hex(g.table) << ", " << hex(g.count) << ");\n";
        if (g.cars && at == g.cars)
            out_ << "    rt_import_cars(" << hex(g.car_names) << ", " << hex(g.players) << ", " << hex(g.car_count) << ");\n";
        if (g.find && at == g.find)  // the disc has no such file, but NativeTM does
            out_ << "    if (rt_import_find(ctx, ctx->" << (g.find_name ? "a1, ctx->a0" : "a0, ctx->a1") << ")) {\n        rt_return(ctx->ra);\n        return;\n    }\n";
        if (g.match && at == g.match)
            out_ << "    rt_import_match(ctx, " << hex(g.first_player) << ", " << hex(g.computers) << ", " << hex(g.computer_count) << ", " << hex(g.first_boss) << ");\n";
        if (at && (at == g.take || at == g.take_computer))
            out_ << "    rt_import_take(ctx, " << hex(g.first_car) << ", " << hex(g.car_size) << ", " << hex(g.car_copy) << ", " << (at == g.take ? 0 : 1) << ");\n";
        if (g.body && at == g.body)
            out_ << "    rt_import_body(ctx, " << hex(g.body_player) << ", " << hex(g.body_computer) << ", " << hex(g.level) << ", " << hex(g.computers) << ", " << hex(g.computer_size) << ");\n";
        if (g.numbers && at == g.numbers) out_ << "    rt_import_numbers(ctx, " << hex(g.first_car) << ", " << hex(g.car_size) << ");\n";
        if (g.engine && at == g.engine) {
            if (g.engine_from) out_ << "    rt_import_engine(ctx->ra == " << hex(g.engine_from) << " ? ctx->s3 : 0);\n";
            else out_ << "    rt_import_engine(ctx->a0 - 1u < " << hex(g.engine_kinds) << " ? mem_read32(ctx->s1 + 4) : 0);\n";
        }
        if (g.show.car && at == g.show.car) {  // draws itself again, and what it drew is replaced
            out_ << "    if (";
            for (size_t k = 0; k < g.show.from.size(); ++k)
                out_ << (k ? " || " : "(") << "ctx->ra == " << hex(g.show.from[k]) << (k + 1 == g.show.from.size() ? ") && " : "");
            if (g.show.kind) out_ << "mem_read16(ctx->a0) == " << hex(g.show.kind) << " && ";
            if (g.show.only) out_ << "mem_read32(" << hex(g.show.only) << ") == ctx->a0 && ";
            if (g.show.when) out_ << "mem_read32(" << hex(g.show.when) << ") == " << hex(g.show.when_value) << " && ";
            out_ << "rt_import_show(" << packets_place(g.show.packets) << ", " << (g.show.list.empty() ? "0" : packets_place(g.show.list)) << ")) {\n";
            if (movable_) out_ << "        " << unit_ << "_at = at;\n";
            out_ << "        " << name_ << "(ctx);\n        rt_import_shown();\n        return;\n    }\n";
        }
        if (g.driver && at == g.driver) out_ << "    rt_import_driver(ctx);\n";
        if (g.lookup && at == g.lookup) out_ << "    rt_import_lookup(ctx);\n";
    }

    void find_constructs() {
        role_.assign(items_.size(), nullptr);
        std::vector<Construct> cand;
        for (size_t k = 0; k < items_.size(); ++k) {
            const Item& it = items_[k];
            if (!it.ctrl || !structurable(it.i) || never_taken(it.i)) continue;
            size_t t = index_.at(it.i.target);
            if (t <= k) {
                cand.push_back({always_taken(it.i) ? Kind::Forever : Kind::Loop, t, k});
            } else if (!always_taken(it.i) && t > k + 1) {
                // An if whose then-part ends with a jump forward past the else-part.
                const Item& j = items_[t - 1];
                if (t - 1 > k && j.ctrl && always_taken(j.i) && structurable(j.i)) {
                    size_t e = index_.at(j.i.target);
                    if (e > t) cand.push_back({Kind::IfElse, k, t, t - 1, e});
                }
                cand.push_back({Kind::If, k, t});
            }
        }
        // Smallest blocks first; a block is kept when it nests with those kept.
        // An if-else is tried just before the plain if over the same then-part.
        auto key = [](const Construct& x) { return x.kind == Kind::IfElse ? x.tail - x.head : x.oe() - x.os(); };
        std::stable_sort(cand.begin(), cand.end(),
                         [&](const Construct& x, const Construct& y) { return key(x) < key(y); });
        std::set<size_t> used_items;
        constructs_.reserve(cand.size());
        for (const Construct& c : cand) {
            // Each branch item plays at most one part.
            if (used_items.count(c.kind == Kind::Loop || c.kind == Kind::Forever ? c.tail : c.head)) continue;
            if (c.kind == Kind::IfElse && used_items.count(c.jump)) continue;
            bool ok = true;
            for (const Construct& y : constructs_) {
                bool disjoint = c.oe() <= y.os() || y.oe() <= c.os();
                if (!disjoint && !y.holds(c.os(), c.oe()) && !c.holds(y.os(), y.oe())) { ok = false; break; }
                if (c.kind == Kind::IfElse && y.os() <= c.jump && c.jump < y.oe() && !y.holds(c.os(), c.oe())) {
                    ok = false;
                    break;
                }
            }
            if (!ok) continue;
            constructs_.push_back(c);
            used_items.insert(c.kind == Kind::Loop || c.kind == Kind::Forever ? c.tail : c.head);
            if (c.kind == Kind::IfElse) used_items.insert(c.jump);
        }
        for (const Construct& c : constructs_) {
            if (c.kind == Kind::Loop || c.kind == Kind::Forever) role_[c.tail] = &c;
            else role_[c.head] = &c;
            if (c.kind == Kind::IfElse) role_[c.jump] = &c;
            const Insn& b = items_[c.kind == Kind::Loop || c.kind == Kind::Forever ? c.tail : c.head].i;
            if (c.kind != Kind::Forever && !delay_keeps_condition(b)) needs_c_ = true;
        }
    }

    void find_used_labels() {
        for (size_t k = 0; k < items_.size(); ++k) {
            const Item& it = items_[k];
            if (!it.ctrl || role_[k]) continue;
            const Insn& i = it.i;
            if (((is_branch(i.op) && i.op != Op::BLTZAL && i.op != Op::BGEZAL) || i.op == Op::J) &&
                inside(i.target) && !never_taken(i))
                used_labels_.insert(i.target);
            if (i.op == Op::JR && i.rs != 31)
                for (uint32_t c : switch_cases_) used_labels_.insert(c);
        }
    }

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
        if (!has_switch) return;
        // Each `jr` through a register: the entries of its jump table when the
        // compiler's switch pattern is recognised, otherwise every instruction.
        std::set<uint32_t> cases;
        bool all = false;
        for (uint32_t a = f_.start; a < f_.end && !all; a += 4) {
            Insn i = insn_at(a);
            if (i.op == Op::JR && i.rs != 31 && !delay_slots_.count(a) && !jump_table(i, cases)) all = true;
        }
        if (all) {
            cases.clear();
            for (uint32_t a = f_.start; a < f_.end; a += 4)
                if (!delay_slots_.count(a)) cases.insert(a);
        }
        for (uint32_t a : cases) {
            labels_.insert(a);
            switch_cases_.push_back(a);
        }
    }

    // The nearest instruction before pc (at most `limit` back, inside the
    // function) that may write register r, or 0.
    uint32_t last_write(uint32_t pc, int r, int limit) const {
        for (uint32_t a = pc - 4; a >= f_.start && limit-- > 0; a -= 4)
            if (writes_reg(insn_at(a), r)) return a;
        return 0;
    }

    // The value register r holds just before pc when it was built from
    // constants (lui, then addiu / ori), looking at most `depth` writes back.
    bool constant(int r, uint32_t pc, int depth, uint32_t& value) const {
        if (depth == 0) return false;
        uint32_t w = last_write(pc, r, 8);
        if (!w) return false;
        Insn i = insn_at(w);
        switch (i.op) {
            case Op::LUI: value = i.uimm << 16; return true;
            case Op::ADDIU:
                if (!constant(i.rs, w, depth - 1, value)) return false;
                value += static_cast<uint32_t>(i.simm);
                return true;
            case Op::ORI:
                if (!constant(i.rs, w, depth - 1, value)) return false;
                value |= i.uimm;
                return true;
            default: return false;
        }
    }

    // Recognises the compiler's switch: sltiu t, i, N; beq t, zero, default;
    // sll x, i, 2; lui b, hi; addu b, b, x; lw r, lo(b); jr r. Adds the N
    // table entries to `out`; false when the pattern or the table is not clear.
    bool jump_table(const Insn& jr, std::set<uint32_t>& out) const {
        uint32_t la = last_write(jr.pc, jr.rs, 6);
        if (!la) return false;
        Insn lw = insn_at(la);
        if (lw.op != Op::LW) return false;
        uint32_t aa = last_write(la, lw.rs, 6);
        if (!aa) return false;
        Insn add = insn_at(aa);
        if (add.op != Op::ADDU || (add.rs != lw.rs && add.rt != lw.rs)) return false;
        // One operand holds the table's base, the other the shifted index;
        // compilers put the sum in either register.
        int x = add.rs == lw.rs ? add.rt : add.rs;
        uint32_t base = 0;
        if (!constant(lw.rs, aa, 3, base)) {
            x = lw.rs;
            int b = add.rs == lw.rs ? add.rt : add.rs;
            if (!constant(b, aa, 3, base)) return false;
        }
        uint32_t sa = last_write(aa, x, 8);
        if (!sa) return false;
        Insn sll = insn_at(sa);
        if (sll.op != Op::SLL || sll.sa != 2 || sll.rd != x) return false;
        int index = sll.rt;
        // The bound check before the shift, with the index unchanged since.
        uint32_t n = 0;
        for (uint32_t a = sa - 4, k = 0; a >= f_.start && k < 8; a -= 4, ++k) {
            Insn b = insn_at(a);
            if (b.op == Op::SLTIU && b.rs == index && b.rt != index) {
                if (last_write(sa, index, (sa - a) / 4) != 0 && last_write(sa, index, (sa - a) / 4) > a) return false;
                n = static_cast<uint32_t>(b.simm);
                break;
            }
        }
        if (n == 0 || n > 1024) return false;
        uint32_t table = base + static_cast<uint32_t>(lw.simm);
        for (uint32_t k = 0; k < n; ++k) {
            uint32_t at = table + 4 * k;
            if (!exe_.contains(at)) return false;
            uint32_t target = exe_.word_at(at);
            if (!inside(target) || (target & 3) || delay_slots_.count(target)) return false;
            out.insert(target);
        }
        return true;
    }

    // A call to guest code at target, returning here afterwards.
    std::string call(uint32_t target, uint32_t from = 0) const {
        const CodeModule::Moved* m = from ? moved(from) : nullptr;
        if (m && m->outside)  // where the game's linker made it go
            return "rt_call_indirect(ctx, 0x80000000u | (mem_read32(" + place(from) + ") & 0x03FFFFFFu) << 2);";
        if (starts_.count(target)) return (movable_ ? unit_ + "_at = at; " : "") + fn_name(target) + "(ctx);";
        return "rt_call_indirect(ctx, " + place(target) + ");";
    }

    // Transfers control to target: a goto inside the function, otherwise a tail call.
    std::string go(uint32_t target, uint32_t from = 0) const {
        if (inside(target)) return "goto " + label(target) + ";";
        return "{ " + call(target, from) + " return; }";
    }

    // A jump back inside the function closes a loop: charge the loop's
    // length in cycles first, so loops that wait on interrupts let time pass.
    // A loop with no stores only reads and compares: it is waiting for
    // something, and keeps the console's timing whatever the CPU speed, so
    // waits that count their passes still last as long as on the console.
    std::string go_charged(const Insn& i) const {
        if (!inside(i.target) || i.target > i.pc) return go(i.target, i.pc);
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

    // The opposite of condition(i).
    std::string inverse(const Insn& i) const {
        std::string s = reg(i.rs);
        switch (i.op) {
            case Op::BEQ: return s + " != " + reg(i.rt);
            case Op::BNE: return s + " == " + reg(i.rt);
            case Op::BLEZ: return "(int32_t)" + s + " > 0";
            case Op::BGTZ: return "(int32_t)" + s + " <= 0";
            case Op::BLTZ: return "(int32_t)" + s + " >= 0";
            default: return "(int32_t)" + s + " < 0";
        }
    }

    void emit_delay(const Insn& i) { emit_plain(insn_at(i.pc + 4), ind()); }

    // A jump or branch that is not part of a block, as straight-line C.
    void emit_control(const Insn& i) {
        uint32_t link = i.pc + 8;
        switch (i.op) {
            case Op::BLTZAL:
            case Op::BGEZAL:
                line("{");
                ++depth_;
                line("int c = " + condition(i) + ";");
                line(reg(31) + " = " + place(link) + ";");
                emit_delay(i);
                line("if (c) { rt_push(" + place(link) + "); " + call(i.target, i.pc) + " if (rt_pop(" + place(link) + ")) return; }");
                --depth_;
                line("}");
                break;
            case Op::J:
                emit_delay(i);
                line(go_charged(i));
                break;
            case Op::JAL:
                line(reg(31) + " = " + place(link) + ";");
                emit_delay(i);
                line("rt_push(" + place(link) + ");");
                line(call(i.target, i.pc));
                line("if (rt_pop(" + place(link) + ")) return;");
                break;
            case Op::JR:
                if (i.rs == 31) {
                    emit_delay(i);
                    line("rt_return(" + reg(31) + ");");
                    line("return;");
                } else {
                    line("{");
                    ++depth_;
                    line("uint32_t t = " + reg(i.rs) + ";");
                    emit_delay(i);
                    line(movable_ ? "switch (t - at) {" : "switch (t) {");
                    for (uint32_t c : switch_cases_) line("case " + hex(c) + ": goto " + label(c) + ";");
                    line("default: break;");
                    line("}");
                    line("rt_jr_external(ctx, t);");
                    line("return;");
                    --depth_;
                    line("}");
                }
                break;
            case Op::JALR:
                if (i.rd != i.rs && !writes_reg(insn_at(i.pc + 4), i.rs)) {
                    if (i.rd != 0) line(reg(i.rd) + " = " + place(link) + ";");
                    emit_delay(i);
                    if (i.rd == 31) line("rt_push(" + place(link) + ");");
                    line("rt_call_indirect(ctx, " + reg(i.rs) + ");");
                    if (i.rd == 31) line("if (rt_pop(" + place(link) + ")) return;");
                    break;
                }
                line("{");
                ++depth_;
                line("uint32_t t = " + reg(i.rs) + ";");
                if (i.rd != 0) line(reg(i.rd) + " = " + place(link) + ";");
                emit_delay(i);
                if (i.rd == 31) line("rt_push(" + place(link) + ");");
                line("rt_call_indirect(ctx, t);");
                if (i.rd == 31) line("if (rt_pop(" + place(link) + ")) return;");
                --depth_;
                line("}");
                break;
            default:  // conditional branches
                if (never_taken(i)) {
                    emit_delay(i);
                } else if (always_taken(i)) {
                    emit_delay(i);
                    line(go_charged(i));
                } else if (delay_keeps_condition(i)) {
                    emit_delay(i);
                    line("if (" + condition(i) + ") " + go_charged(i));
                } else {
                    line("{");
                    ++depth_;
                    line("int c = " + condition(i) + ";");
                    emit_delay(i);
                    line("if (c) " + go_charged(i));
                    --depth_;
                    line("}");
                }
                break;
        }
    }

    void emit_plain(const Insn& i, const std::string& ind) {
        const std::string s = reg(i.rs), t = reg(i.rt), d = reg(i.rd);
        std::string addr = i.rs == 0 ? hex(static_cast<uint32_t>(i.simm)) : offset(s, i.simm);
        if (const CodeModule::Moved* m = i.pc ? moved(i.pc) : nullptr) {
            if (m->how == Moves::high && i.op == Op::LUI) {
                const std::string v = m->outside ? "(uint32_t)mem_read16(" + place(i.pc) + ") << 16"
                                                 : "(" + hex(m->value + 0x8000u) + " + at) & 0xFFFF0000u";
                if (i.rt != 0) out_ << ind << t << " = " << v << ";\n";
                return;
            }
            if (m->how == Moves::low) {
                const std::string low = m->outside ? "mem_read16(" + place(i.pc) + ")" : "(" + hex(i.uimm) + " + at)";
                addr = (i.rs == 0 ? "" : s + " + ") + "(uint32_t)(int32_t)(int16_t)" + low;
                if (i.op == Op::ADDIU) {
                    if (i.rt != 0) out_ << ind << t << " = " << addr << ";\n";
                    return;
                }
            }
        }
        const auto stat = g_stat_at.find(i.pc);
        const std::string stored = stat == g_stat_at.end() ? t : "rt_stat(" + std::to_string(stat->second) + "u, " + t + ")";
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
            case Op::SYSCALL: out_ << ind << "rt_syscall(ctx, " << place(i.pc) << ");\n"; break;
            case Op::BREAK:
                out_ << ind << "rt_break(ctx, " << place(i.pc) << ", " << hex((i.raw >> 6) & 0xFFFFF) << ");\n";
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
            case Op::ADDI: case Op::ADDIU:
                if (i.rs == 0 && stat != g_stat_at.end())
                    set(i.rt, "rt_stat(" + std::to_string(stat->second) + "u, " + hex(static_cast<uint32_t>(i.simm)) + ")");
                else
                    set(i.rt, offset(s, i.simm));
                break;
            case Op::SLTI: set(i.rt, "(int32_t)" + s + " < " + std::to_string(i.simm)); break;
            case Op::SLTIU: set(i.rt, s + " < " + hex(static_cast<uint32_t>(i.simm))); break;
            case Op::ANDI: set(i.rt, s + " & " + hex(i.uimm)); break;
            case Op::ORI:
                if (i.rs == 0 && stat != g_stat_at.end())
                    set(i.rt, "rt_stat(" + std::to_string(stat->second) + "u, " + hex(i.uimm) + ")");
                else
                    set(i.rt, i.rs == 0 ? hex(i.uimm) : s + " | " + hex(i.uimm));
                break;
            case Op::XORI: set(i.rt, s + " ^ " + hex(i.uimm)); break;
            case Op::LUI: set(i.rt, hex(i.uimm << 16)); break;
            case Op::LB: load("(uint32_t)(int32_t)(int8_t)mem_read8(" + addr + ")"); break;
            case Op::LH: load("(uint32_t)(int32_t)(int16_t)mem_read16(" + addr + ")"); break;
            case Op::LW:
                if (!i.pc)
                    load("mem_read32(" + addr + ")");
                else if (i.pc == g_imports.special || i.pc == g_imports.special_computer)  // which car's special this driver fires
                    load("rt_import_special(" + reg(i.rs) + ", mem_read32(" + addr + "))");
                else if (one_of(g_imports.listed, i.pc))
                    load("rt_import_listed(" + addr + ")");
                else if (i.pc == g_imports.file)
                    load("rt_import_file(" + addr + ")");
                else if (i.pc == g_imports.record)
                    load("rt_import_record(" + addr + ")");
                else if (one_of(g_imports.named, i.pc))
                    load("rt_import_name(" + addr + ", " + hex(g_imports.names) + ")");
                else
                    load("mem_read32(" + addr + ")");
                break;
            case Op::LBU: load("mem_read8(" + addr + ")"); break;
            case Op::LHU: load("mem_read16(" + addr + ")"); break;
            case Op::LWL: load("rt_lwl(" + t + ", " + addr + ")"); break;
            case Op::LWR: load("rt_lwr(" + t + ", " + addr + ")"); break;
            case Op::SB: out_ << ind << "mem_write8(" << addr << ", (uint8_t)" << stored << ");\n"; break;
            case Op::SH: out_ << ind << "mem_write16(" << addr << ", (uint16_t)" << stored << ");\n"; break;
            case Op::SW: out_ << ind << "mem_write32(" << addr << ", " << stored << ");\n"; break;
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
            case Op::LWC2: out_ << ind << "rt_lwc2(ctx, " << int(i.rt) << ", " << addr << ");\n"; break;
            case Op::SWC2: out_ << ind << "rt_swc2(ctx, " << int(i.rt) << ", " << addr << ");\n"; break;
            case Op::INVALID:
                out_ << ind << "rt_invalid(ctx, " << place(i.pc) << ", " << hex(i.raw) << ");\n";
                break;
            default:
                // A jump or branch inside a delay slot: not supported, reported at runtime.
                out_ << ind << "rt_log_once(\"jump in delay slot at %08X ignored\", " << place(i.pc) << ");\n";
                break;
        }
    }

    const PsxExe& exe_;
    const std::set<uint32_t>& starts_;
    Function f_;
    std::ostream& out_;
    std::string name_;
    std::set<uint32_t> labels_;
    std::set<uint32_t> delay_slots_;
    std::vector<uint32_t> switch_cases_;
    std::vector<Item> items_;
    std::map<uint32_t, size_t> index_;
    std::vector<Construct> constructs_;
    std::vector<const Construct*> role_;
    std::set<uint32_t> used_labels_;
    bool needs_c_ = false;
    int depth_ = 0;
    const CodeModule* movable_ = nullptr;
    std::string unit_;
    uint32_t placed_ = 0, link_ = 0;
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

bool resolve_file_stat(const std::vector<uint8_t>& file, StatDef& d) {
    const bool code = d.bytes == 0, sign = (d.bytes & RECOMP_COND_SIGNED) != 0;
    const size_t size = code ? 4 : d.bytes & 0xFFu, at = code ? d.offset : d.addr;
    if (size > 4 || at > file.size() || size > file.size() - at) return false;
    uint32_t v = 0;
    for (size_t i = 0; i < size; ++i) v |= uint32_t(file[at + i]) << (8 * i);
    if (code) {
        const Insn load = decode(v, 0);
        if ((load.op != Op::ADDIU && load.op != Op::ORI) || load.rs != 0) return false;
        d.original = load.op == Op::ORI ? int32_t(load.uimm) : load.simm;
    } else {
        d.original = size == 1 && sign ? int32_t(int8_t(v)) : size == 2 && sign ? int32_t(int16_t(v)) : int32_t(v);
    }
    return true;
}

bool resolve_stats(const PsxExe& exe, std::vector<StatDef>& stats, std::string& err) {
    for (StatDef& d : stats) {
        if (!d.file.empty()) continue;  // the runtime reads it from the disc
        const uint32_t size = d.bytes & 0xFFu;
        auto fail = [&](const char* why) {
            err = "stat " + d.name + " at " + hex(d.addr) + ": " + why + " (is this another version of the game?)";
            return false;
        };
        if (!exe.contains(d.addr) || !exe.contains(d.addr + (size ? size : 4) - 1))
            return fail("not in the program");
        if (size) {
            const uint32_t word = exe.word_at(d.addr & ~3u) >> (8 * (d.addr & 3u));
            const bool sign = (d.bytes & RECOMP_COND_SIGNED) != 0;
            d.original = size == 1 ? (sign ? int32_t(int8_t(word)) : int32_t(uint8_t(word)))
                       : size == 2 ? (sign ? int32_t(int16_t(word)) : int32_t(uint16_t(word)))
                                   : int32_t(word);
            continue;
        }
        const Insn store = decode(exe.word_at(d.addr), d.addr);
        if ((store.op == Op::ADDIU || store.op == Op::ORI) && store.rs == 0 && store.rt != 0) {
            d.original = store.op == Op::ORI ? int32_t(store.uimm) : store.simm;  // it loads the number itself
            continue;
        }
        if (store.op != Op::SB && store.op != Op::SH && store.op != Op::SW)
            return fail("it neither stores nor loads a number");
        // The constant it stores: loaded by an earlier instruction close by.
        bool found = store.rt == 0;
        d.original = 0;
        for (uint32_t back = 4; !found && back <= 400 && exe.contains(d.addr - back); back += 4) {
            const Insn i = decode(exe.word_at(d.addr - back), d.addr - back);
            if (i.op == Op::JR) break;
            const bool constant = (i.op == Op::ADDIU || i.op == Op::ORI) && i.rs == 0 && i.rt == store.rt;
            if (constant) {
                d.original = i.op == Op::ORI ? int32_t(i.uimm) : i.simm;
                found = true;
            } else if ((i.raw >> 26) == 0 ? i.rd == store.rt
                                          : i.rt == store.rt && (i.raw >> 29) != 5 && i.op != Op::BEQ && i.op != Op::BNE) {
                break;  // computed, not a constant
            }
        }
        if (!found) return fail("it does not store a constant");
    }
    return true;
}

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
    g_stat_at.clear();
    g_imports = options.imports;
    for (size_t i = 0; i < options.stats.size(); ++i)
        if (options.stats[i].bytes == 0 && options.stats[i].file.empty() == options.module.empty()) g_stat_at[options.stats[i].addr] = i;
    // Functions called by name. One whose copy in another block differs is
    // called through the lookup instead, which runs the copy that matches RAM.
    std::set<uint32_t> starts;
    for (auto& f : functions)
        if (!options.check_len.count(f.start)) starts.insert(f.start);
    std::set<uint32_t> skip(options.skip.begin(), options.skip.end());

    std::ostringstream header;
    header << "/* Generated by nativetm-recomp; rewritten on every build. To change a\n   function, put an edited copy in a mod (see docs/modding.md). */\n"
           << "#ifndef NATIVETM_RECOMP_H\n#define NATIVETM_RECOMP_H\n\n"
           << "#include \"psx_cpu_ops.h\"\n#include \"psx_runtime.h\"\n\n";
    for (auto& f : functions) {
        header << "void " << fn_name(f.start) << "(CPUContext* ctx);\n";
        if (options.overrides.count(fn_name(f.start)))
            header << "void original_" << fn_name(f.start) << "(CPUContext* ctx);  /* replaced by a mod */\n";
    }
    if (options.movable) header << "\n/* Where it is in memory, less where its addresses say. */\nextern uint32_t " << options.module << "_at;\n";
    if (options.placed) header << "\nvoid recomp_placed(uint32_t base);\nvoid recomp_linking(uint32_t file);\n";
    header << "\n#endif\n";
    if (!write_text(dir / "recomp.h", header.str(), err)) return false;

    std::ostringstream table;
    table << "/* Generated by nativetm-recomp. Do not edit. */\n#include \"recomp.h\"\n\n";
    if (options.module.empty()) {
        table << "const uint32_t recomp_entry_pc = " << hex(exe.pc0) << ";\n";
        table << "const uint32_t recomp_cpu_speed = " << options.cpu_speed << "u;\n";
        table << "const RecompResultReader recomp_result = {";
        for (int i = 0; i < 11; ++i) {
            const bool address = i == 1 || i == 4 || i == 6 || i == 9;
            table << (i ? ", " : "");
            if (address) table << hex(options.result[i]);
            else table << options.result[i] << "u";
        }
        table << "};\n";
        table << "const RecompOnlineView recomp_online = {" << options.online[0] << "u, " << options.online[1] << "u, "
              << hex(options.online[2]) << ", " << options.online[3] << "u, " << options.online[4] << "u, "
              << hex(options.online[5]) << ", " << options.online[6] << "u};\n";
        const ShownCar& show = options.imports.show;
        table << "const RecompShow recomp_show = {" << hex(show.player) << ", " << show.second << "u, " << show.size << ", " << show.up << ", "
              << show.z_up << "u, " << hex(show.flat_page) << ", " << hex(show.flat_corner)
              << ", " << hex(show.flat_name_page) << ", " << hex(show.flat_name_corner) << "};\n";
        table << "const RecompStat recomp_stats[] = {\n";
        for (const StatDef& d : options.stats)
            table << "    {\"" << d.name << "\", " << d.bytes << "u, " << hex(d.addr) << ", " << d.original << ", "
                  << (d.file.empty() ? std::string("0") : "\"" + d.file + "\"") << ", " << d.offset << "u},\n";
        if (options.stats.empty()) table << "    {0, 0u, 0u, 0, 0, 0u},\n";
        table << "};\nconst uint32_t recomp_stat_count = " << options.stats.size() << "u;\n";
        table << "const uint32_t recomp_code_mods = " << options.extra_sources.size() << "u;\n\n";
        for (const std::string& m : options.overlay_modules) table << "RecompFunc " << m << "_lookup(uint32_t addr);\n";
        for (const CodeModule* m : options.units) table << "RecompFunc unit_" << m->name << "_lookup(uint32_t addr, uint32_t at);\n";
        table << "static const struct { uint32_t addr; RecompFunc fn; } recomp_table[] = {\n";
        for (auto& f : functions) table << "    {" << hex(f.start) << ", " << fn_name(f.start) << "},\n";
    } else if (options.movable) {
        table << "uint32_t " << options.module << "_at;\n\n"
              << "static const struct { uint32_t addr; RecompFunc fn; uint32_t len; uint32_t hash; uint32_t moves; } recomp_table[] = {\n";
        for (auto& f : functions) {
            const uint32_t len = std::min<uint32_t>(kCheckBytes, f.end - f.start);
            uint32_t kinds = 0;
            const uint32_t h = still_hash(*options.movable, f.start, len, kinds);
            table << "    {" << hex(f.start) << ", " << fn_name(f.start) << ", " << len << "u, " << hex(h) << ", " << hex(kinds) << "},\n";
        }
    } else {
        table << "static const struct { uint32_t addr; RecompFunc fn; uint32_t len; uint32_t hash; } recomp_table[] = {\n";
        for (auto& f : functions) {
            auto wide = options.check_len.find(f.start);
            uint32_t len = wide != options.check_len.end() ? wide->second
                                                            : std::min<uint32_t>(kCheckBytes, f.end - f.start);
            table << "    {" << hex(f.start) << ", " << fn_name(f.start) << ", " << len << "u, "
                  << hex(check_hash(exe, f.start, len)) << "},\n";
        }
    }
    if (functions.empty()) table << (options.movable ? "    {0u, 0, 0u, 0u, 0u},\n" : options.module.empty() ? "    {0u, 0},\n" : "    {0u, 0, 0u, 0u},\n");
    table << "};\n\n";
    if (options.placed) {
        // Modules the game has linked, the latest last. One stays until another
        // is put over it, and each function is compared with memory before it runs.
        table << "static const struct { RecompFunc (*lookup)(uint32_t addr, uint32_t at); uint32_t size, first, whole; } recomp_units[] = {\n";
        for (const CodeModule* m : options.units)
            table << "    {unit_" << m->name << "_lookup, " << m->code.t_size << "u, " << hex(m->first) << ", " << hex(m->whole) << "},\n";
        if (options.units.empty()) table << "    {0, 0u, 0u, 0u},\n";
        table << "};\nstatic struct { uint32_t base, unit, name; } recomp_places[256];\nstatic uint32_t recomp_place_count, recomp_name;\n\n"
              << "static uint32_t recomp_sum(uint32_t base, uint32_t size) {\n    uint32_t h = 2166136261u;\n"
              << "    for (uint32_t a = 0; a + 4 <= size; a += 4) h = (h ^ mem_read32(base + a)) * 16777619u;\n    return h;\n}\n\n"
              << "void recomp_placed(uint32_t base) {\n"
              << "    const uint32_t first = recomp_sum(base, " << kModuleFirst << "u);\n"
              << "    for (uint32_t u = 0; u < sizeof(recomp_units) / sizeof(recomp_units[0]); ++u) {\n"
              << "        if (!recomp_units[u].size || recomp_units[u].first != first || recomp_sum(base, recomp_units[u].size) != recomp_units[u].whole) continue;\n"
              << "        /* What it covers is gone, like the last level's modules. */\n"
              << "        uint32_t n = 0;\n"
              << "        for (uint32_t k = 0; k < recomp_place_count; ++k)\n"
              << "            if (recomp_places[k].base >= base + recomp_units[u].size || base >= recomp_places[k].base + recomp_units[recomp_places[k].unit].size)\n"
              << "                recomp_places[n++] = recomp_places[k];\n"
              << "        if (n == 256) {  /* the oldest goes */\n"
              << "            for (uint32_t k = 1; k < n; ++k) recomp_places[k - 1] = recomp_places[k];\n            --n;\n        }\n"
              << "        recomp_places[n].base = base;\n        recomp_places[n].unit = u;\n        recomp_places[n].name = recomp_name;\n"
              << "        recomp_place_count = n + 1;\n        return;\n    }\n}\n\n";
    }
    if (options.placed) {
        // A name ends at a star. Two modules can hold the same code under
        // different names, and those live side by side.
        table << "void recomp_linking(uint32_t file) {\n"
              << "    const uint32_t name = file + mem_read32(file + 16u);\n    uint32_t n = 0;\n"
              << "    recomp_name = 2166136261u;\n"
              << "    for (; n < 64 && mem_read8(name + n) && mem_read8(name + n) != '*'; ++n) recomp_name = (recomp_name ^ mem_read8(name + n)) * 16777619u;\n";
        if (options.waiting && options.waiting_count)
            table << "    const uint32_t list = mem_read32(" << hex(options.waiting) << "), count = list ? mem_read32(" << hex(options.waiting_count) << ") : 0;\n"
                  << "    uint32_t kept = 0;\n"
                  << "    for (uint32_t i = 0; i < count && count <= 4096; ++i) {\n"
                  << "        const uint32_t start = mem_read32(list + 4u * i);\n        int gone = 0;\n"
                  << "        for (uint32_t k = 0; k < recomp_place_count && !gone; ++k)\n"
                  << "            gone = recomp_places[k].name == recomp_name && start - recomp_places[k].base < recomp_units[recomp_places[k].unit].size &&\n"
                  << "                   recomp_units[recomp_places[k].unit].lookup(start, recomp_places[k].base - " << hex(kModuleBase) << ") != 0;\n"
                  << "        if (!gone) mem_write32(list + 4u * kept++, start);\n    }\n"
                  << "    if (kept < count && count <= 4096) mem_write32(" << hex(options.waiting_count) << ", kept);\n";
        table << "}\n\n";
    }
    if (options.module.empty()) table << "RecompFunc recomp_lookup(uint32_t addr) {\n";
    else if (options.movable) table << "RecompFunc " << options.module << "_lookup(uint32_t addr, uint32_t at) {\n    addr -= at;\n";
    else table << "RecompFunc " << options.module << "_lookup(uint32_t addr) {\n";
    table << "    size_t lo = 0, hi = sizeof(recomp_table) / sizeof(recomp_table[0]);\n"
          << "    while (lo < hi) {\n"
          << "        size_t mid = (lo + hi) / 2;\n"
          << "        if (recomp_table[mid].addr == addr) {\n";
    if (options.module.empty()) {
        table << "            return recomp_table[mid].fn;\n";
    } else if (options.movable) {
        table << "            static const uint32_t still[4] = {0xFFFFFFFFu, 0xFFFF0000u, 0xFC000000u, 0u};\n"
              << "            uint32_t h = 2166136261u;\n"
              << "            for (uint32_t a = 0; a < recomp_table[mid].len; a += 4) {\n"
              << "                h ^= mem_read32(addr + at + a) & still[recomp_table[mid].moves >> (a / 2) & 3];\n"
              << "                h *= 16777619u;\n"
              << "            }\n"
              << "            if (h != recomp_table[mid].hash) return 0;\n"
              << "            " << options.module << "_at = at;\n"
              << "            return recomp_table[mid].fn;\n";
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
    if (options.placed)
        table << "    for (uint32_t k = recomp_place_count; k-- > 0;) {\n"
              << "        if (addr - recomp_places[k].base >= recomp_units[recomp_places[k].unit].size) continue;\n"
              << "        RecompFunc fn = recomp_units[recomp_places[k].unit].lookup(addr, recomp_places[k].base - " << hex(kModuleBase) << ");\n"
              << "        if (fn) return fn;\n    }\n";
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
            std::string name = fn_name(f.start);
            if (options.overrides.count(name)) name = "original_" + name;
            if (skip.count(f.start)) {
                code << "void " << name << "(CPUContext* ctx) {\n    (void)ctx;\n"
                     << "    rt_log_once(\"skipped function %08X called\", " << hex(f.start) << ");\n}\n\n";
            } else {
                const auto called = options.names.find(f.start);
                if (called != options.names.end()) code << "/* " << called->second << " */\n";
                FunctionEmitter(exe, starts, f, code, name, options.movable, options.module, options.placed, options.link).emit();
            }
        }
        std::string name = code_file_name(files++);
        if (!write_text(dir / name, code.str(), err)) return false;
        all << "#include \"" << name << "\"\n";
        if (functions.empty()) break;
    }
    for (const std::string& extra : options.extra_sources) all << "#include \"" << extra << "\"\n";
    // Remove code files left over from an earlier, larger run.
    for (size_t n = files;; ++n) {
        fs::path stale = dir / code_file_name(n);
        if (!fs::exists(stale)) break;
        fs::remove(stale, ec);
    }
    return write_text(dir / "recomp_all.c", all.str(), err);
}
