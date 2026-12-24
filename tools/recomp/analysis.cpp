#include "analysis.h"

#include <algorithm>
#include <map>
#include <set>

#include "mips.h"

namespace {

constexpr uint32_t kJrRa = 0x03E00008;
constexpr uint32_t kSwRaA0 = 0xAC9F0000;  // sw ra, 0(a0)
constexpr uint32_t kSwSpA0 = 0xAC9D0004;  // sw sp, 4(a0)

// A jump to the BIOS: li r, 0xA0 (or 0xB0, 0xC0); jr r. It returns to the caller.
bool is_bios_call(const PsxExe& exe, uint32_t a) {
    if (!exe.contains(a) || !exe.contains(a - 4)) return false;
    const Insn jr = decode(exe.word_at(a), a), li = decode(exe.word_at(a - 4), a - 4);
    return jr.op == Op::JR && li.op == Op::ADDIU && li.rs == 0 && li.rt == jr.rs && (li.simm == 0xA0 || li.simm == 0xB0 || li.simm == 0xC0);
}

class Discovery {
public:
    explicit Discovery(const PsxExe& exe) : exe_(exe), covered_(exe.text.size() / 4, false), reached_(exe.text.size() / 4, false) {}

    void add(uint32_t addr) {
        if (addr % 4 != 0 || !exe_.contains(addr)) return;
        if (starts_.insert(addr).second) pending_.push_back(addr);
    }

    bool could_start(uint32_t a, bool after_end) const { return a % 4 == 0 && exe_.contains(a) && (!after_end || at_boundary(a)) && plausible(a); }

    void run() {
        for (;;) {
            while (!pending_.empty()) {
                uint32_t s = pending_.back();
                pending_.pop_back();
                ends_[s] = trace(s);
            }
            if (retrace()) continue;
            if (!scan_gaps() && !scan_resumes() && !fix_splits()) break;
        }
    }

    std::vector<Function> result() const {
        std::vector<Function> out;
        for (auto it = starts_.begin(); it != starts_.end(); ++it) {
            uint32_t end = ends_.at(*it);
            auto next = std::next(it);
            if (next != starts_.end()) end = std::min(end, *next);
            out.push_back({*it, std::max(end, *it + 4)});
        }
        // Resume points overlap the function they sit in; that one stays whole.
        for (uint32_t r : resumes_) out.push_back({r, std::max(ends_.at(r), r + 4)});
        std::sort(out.begin(), out.end(), [](const Function& x, const Function& y) { return x.start < y.start; });
        return out;
    }

private:
    // A jump ahead was followed as part of the function, but what it lands on
    // turned out to be one itself: a call at the end. Everything in between
    // looked like part of the first; look again.
    bool retrace() {
        bool again = false;
        for (const auto& [start, targets] : followed_)
            for (uint32_t t : targets) again |= starts_.count(t) != 0;
        if (!again) return false;
        std::fill(covered_.begin(), covered_.end(), false);
        std::fill(reached_.begin(), reached_.end(), false);
        followed_.clear();
        for (uint32_t s : std::vector<uint32_t>(starts_.begin(), starts_.end())) ends_[s] = trace(s);
        for (uint32_t r : resumes_) ends_[r] = trace(r);
        return true;
    }

    // Returns the end (exclusive) of the code reachable from start.
    uint32_t trace(uint32_t start) {
        std::set<uint32_t> seen;
        std::vector<uint32_t> work{start};
        uint32_t last = start;
        bool switches = false;
        while (!work.empty()) {
            uint32_t a = work.back();
            work.pop_back();
            while (exe_.contains(a) && seen.insert(a).second) {
                last = std::max(last, a);
                Insn i = decode(exe_.word_at(a), a);
                if (i.op == Op::INVALID) break;  // data: stop this path
                if (!has_delay_slot(i.op)) {
                    a += 4;
                    continue;
                }
                if (exe_.contains(a + 4)) {
                    seen.insert(a + 4);
                    last = std::max(last, a + 4);
                }
                if (i.op == Op::BLTZAL || i.op == Op::BGEZAL || i.op == Op::JAL) {
                    add(i.target);  // a call: execution continues after it
                    a += 8;
                } else if (is_branch(i.op)) {
                    if (i.target >= start) work.push_back(i.target);
                    a += 8;
                } else if (i.op == Op::J) {
                    if (i.target > start && !starts_.count(i.target) && exe_.contains(i.target)) {
                        work.push_back(i.target);
                        followed_[start].insert(i.target);
                    } else {
                        add(i.target);  // tail call into another function
                    }
                    break;
                } else if (i.op == Op::JALR) {
                    a += 8;
                } else if (is_bios_call(exe_, a)) {
                    break;
                } else if (i.rs != 31) {
                    switches = true;
                    if (!exe_.pc0)
                        for (uint32_t t : table_cases(start, a))
                            if (t > start) work.push_back(t);
                    a += 8;  // jr through a register: a jump table, its cases usually follow
                } else {
                    break;  // jr ra: return
                }
            }
        }
        for (uint32_t a = start; a <= last; a += 4) covered_[(a - exe_.t_addr) / 4] = true;
        for (uint32_t a : seen)
            if (exe_.contains(a)) reached_[(a - exe_.t_addr) / 4] = true;
        if (switches) switches_.insert(start);
        return last + 4;
    }

    bool is_covered(uint32_t a) const { return covered_[(a - exe_.t_addr) / 4]; }

    // Inside a traced function's span but never run by it (the trace jumped
    // past), in a function without a jump table, whose cases such gaps hold.
    bool in_plain_gap(uint32_t a) const {
        if (reached_[(a - exe_.t_addr) / 4]) return false;
        auto it = starts_.upper_bound(a);
        if (it == starts_.begin()) return false;
        uint32_t s = *std::prev(it);
        return ends_.count(s) && ends_.at(s) > a && !switches_.count(s);
    }

    // The cases of the switches in [s, n): the words of the table each
    // `jr` loads its target from (lui b, hi; ... lw r, lo(b); jr r), as many
    // as the bound check before it allows (which may sit before the cut at s).
    std::vector<uint32_t> switch_targets(uint32_t s, uint32_t n) const {
        std::vector<uint32_t> out;
        for (uint32_t a = s; a < n; a += 4) {
            Insn jr = decode(exe_.word_at(a), a);
            if (jr.op != Op::JR || jr.rs == 31) continue;
            uint32_t offset = 0, base = 0, count = 0;
            bool load = false, high = false;
            for (uint32_t b = a - 4, k = 0; exe_.contains(b) && k < 20 && !count; b -= 4, ++k) {
                Insn i = decode(exe_.word_at(b), b);
                if (!load) {
                    if (i.op == Op::LW && i.rt == jr.rs) {
                        load = true;
                        offset = static_cast<uint32_t>(i.simm);
                    }
                } else if (!high && i.op == Op::ADDIU && i.rs == i.rt && i.rs != 29) {
                    offset += static_cast<uint32_t>(i.simm);
                } else if (!high && i.op == Op::LUI) {
                    high = true;
                    base = i.uimm << 16;
                } else if (i.op == Op::SLTIU) {
                    count = static_cast<uint32_t>(i.simm);
                }
            }
            if (!load || !high || count == 0 || count > 1024) continue;
            for (uint32_t k = 0; k < count; ++k) {
                const uint32_t at = base + offset + 4 * k;
                if ((at & 3) || !exe_.contains(at)) break;
                const uint32_t t = exe_.word_at(at);
                // A case is code of this function: nearby, and it decodes.
                if ((t & 3) || t + 0x10000 < s || t >= s + 0x10000 || !exe_.contains(t) ||
                    decode(exe_.word_at(t), t).op == Op::INVALID)
                    break;
                out.push_back(t);
            }
        }
        return out;
    }

    // The cases of the switch at a, whose table's address may have been put in
    // a register anywhere before it in the function: addu b, i, t; lw r, lo(b);
    // jr r. Each case must be code close by.
    std::vector<uint32_t> table_cases(uint32_t start, uint32_t a) const {
        std::vector<uint32_t> out;
        const int to = decode(exe_.word_at(a), a).rs;
        const auto back = [&](uint32_t from, uint32_t most, const auto& fits) {
            for (uint32_t b = from - 4, k = 0; b >= start && exe_.contains(b) && k < most; b -= 4, ++k)
                if (fits(decode(exe_.word_at(b), b))) return b;
            return 0u;
        };
        const uint32_t load = back(a, 6, [&](const Insn& i) { return i.op == Op::LW && i.rt == to; });
        if (!load) return out;
        const Insn lw = decode(exe_.word_at(load), load);
        const uint32_t sum = back(load, 6, [&](const Insn& i) { return i.op == Op::ADDU && i.rd == lw.rs; });
        const uint32_t check = back(a, 24, [](const Insn& i) { return i.op == Op::SLTIU; });
        if (!sum || !check) return out;
        const Insn add = decode(exe_.word_at(sum), sum);
        const uint32_t count = static_cast<uint32_t>(decode(exe_.word_at(check), check).simm);
        if (!count || count > 1024) return out;
        for (const int r : {int(add.rs), int(add.rt)}) {
            const uint32_t low = back(sum, 1u << 16, [&](const Insn& i) { return (i.op == Op::ADDIU || i.op == Op::ORI) && i.rt == r && i.rs != 0; });
            if (!low) continue;
            const Insn l = decode(exe_.word_at(low), low);
            const uint32_t high = back(low, 1u << 16, [&](const Insn& i) { return i.op == Op::LUI && i.rt == l.rs; });
            if (!high) continue;
            const uint32_t table = (decode(exe_.word_at(high), high).uimm << 16) + (l.op == Op::ORI ? l.uimm : static_cast<uint32_t>(l.simm)) + static_cast<uint32_t>(lw.simm);
            for (uint32_t k = 0; k < count; ++k) {
                const uint32_t at = table + 4 * k, t = at % 4 || !exe_.contains(at) ? 0 : exe_.word_at(at);
                if (t % 4 || !exe_.contains(t) || t + 0x10000 < start || t >= start + 0x10000 || decode(exe_.word_at(t), t).op == Op::INVALID) {
                    out.clear();
                    break;
                }
                out.push_back(t);
            }
            if (!out.empty()) return out;
        }
        return out;
    }

    // A function cut short by the next one's start: where it branched or
    // jumped past that start (or a later piece back before it) becomes a function too, so the tail call the
    // branch turns into lands on one.
    bool fix_splits() {
        std::vector<uint32_t> targets;
        for (auto it = starts_.begin(); it != starts_.end(); ++it) {
            auto next = std::next(it);
            if (next == starts_.end()) break;
            uint32_t s = *it, n = *next;
            if (ends_.at(s) <= n) continue;
            for (uint32_t a = s; a < n; a += 4) {
                Insn i = decode(exe_.word_at(a), a);
                bool links = i.op == Op::BLTZAL || i.op == Op::BGEZAL;
                if (!((is_branch(i.op) && !links) || i.op == Op::J)) continue;
                if (i.target >= n && exe_.contains(i.target) && !starts_.count(i.target)) targets.push_back(i.target);
            }
            if (switches_.count(s))
                for (uint32_t t : switch_targets(s, n))
                    if (t >= n && !starts_.count(t)) targets.push_back(t);
            // The pieces after the cut can go back before it: a loop.
            for (auto piece = next; piece != starts_.end() && *piece < ends_.at(s); ++piece) {
                const auto after = std::next(piece);
                const uint32_t stop = std::min(ends_.at(s), after == starts_.end() ? ends_.at(s) : *after);
                for (uint32_t a = *piece; a < stop; a += 4) {
                    const Insn i = decode(exe_.word_at(a), a);
                    if (!is_branch(i.op) || i.op == Op::BLTZAL || i.op == Op::BGEZAL) continue;
                    if (i.target >= s && i.target < *piece && !starts_.count(i.target)) targets.push_back(i.target);
                }
            }
        }
        for (uint32_t t : targets) add(t);
        return !pending_.empty();
    }

    // setjmp: stores ra, then sp, into the buffer a0 points to, or has the
    // BIOS do it: li t2, 0xA0; jr t2; li t1, 0x13.
    bool is_setjmp(uint32_t s) const {
        if (exe_.contains(s) && exe_.contains(s + 8) && exe_.word_at(s) == 0x240A00A0 && exe_.word_at(s + 4) == 0x01400008 &&
            exe_.word_at(s + 8) == 0x24090013)
            return true;
        if (!exe_.contains(s) || exe_.word_at(s) != kSwRaA0) return false;
        for (uint32_t a = s + 4; a < s + 64 && exe_.contains(a); a += 4)
            if (exe_.word_at(a) == kSwSpA0) return true;
        return false;
    }

    // The instruction after each call to setjmp is where longjmp and the
    // kernel's custom interrupt exit (HookEntryInt) resume, with v0 != 0.
    // Each gets its own function, overlapping the one it sits in.
    bool scan_resumes() {
        std::set<uint32_t> jmps;
        for (uint32_t st : starts_)
            if (is_setjmp(st)) jmps.insert(st);
        bool found = false;
        for (uint32_t a = exe_.t_addr; exe_.contains(a); a += 4) {
            Insn i = decode(exe_.word_at(a), a);
            if (i.op != Op::JAL || !jmps.count(i.target)) continue;
            uint32_t r = a + 8;
            if (!exe_.contains(r) || starts_.count(r) || !resumes_.insert(r).second) continue;
            ends_[r] = trace(r);
            found = true;
        }
        return found || !pending_.empty();
    }

    // Whether code at start looks like a real function: every instruction
    // reachable from it decodes, and some path returns with jr ra.
    bool plausible(uint32_t start) const {
        std::set<uint32_t> seen;
        std::vector<uint32_t> work{start};
        bool returns = false;
        while (!work.empty()) {
            uint32_t a = work.back();
            work.pop_back();
            while (seen.insert(a).second) {
                if (!exe_.contains(a) || seen.size() > 16384) return false;
                Insn i = decode(exe_.word_at(a), a);
                if (i.op == Op::INVALID) return false;
                if (!has_delay_slot(i.op)) {
                    a += 4;
                    continue;
                }
                if (!exe_.contains(a + 4) || decode(exe_.word_at(a + 4), a + 4).op == Op::INVALID) return false;
                if (is_branch(i.op) && i.target >= start) work.push_back(i.target);
                if (i.op == Op::J) break;
                if (i.op == Op::JR && i.rs == 31) {
                    returns = true;
                    break;
                }
                a += 8;
            }
        }
        return returns;
    }

    // A function can start at a: just after another one's return or padding.
    bool at_boundary(uint32_t a) const {
        bool after_return = a >= exe_.t_addr + 8 && exe_.word_at(a - 8) == kJrRa;
        bool after_padding = a == exe_.t_addr || exe_.word_at(a - 4) == 0;
        return after_return || after_padding;
    }

    // Whether the function over a has no prologue of its own before it: in a
    // code file, a table that reads as instructions can run into a function.
    bool first_opening(uint32_t a) const {
        auto s = starts_.upper_bound(a);
        if (s == starts_.begin()) return false;
        for (uint32_t b = *--s; b < a; b += 4)
            if (exe_.word_at(b) >> 16 == 0x27BD && exe_.word_at(b) & 0x8000) return false;
        return true;
    }

    // Finds functions no traced code reached: by their "addiu sp, sp, -N"
    // prologue; then, for leaf functions without one, by a pointer to them
    // somewhere in the executable (function tables); then by plausible code
    // right after a return (callbacks registered at run time).
    bool scan_gaps() {
        bool found = false;
        for (uint32_t a = exe_.t_addr; exe_.contains(a); a += 4) {
            if (starts_.count(a)) continue;
            Insn i = decode(exe_.word_at(a), a);
            if (i.op != Op::ADDIU || i.rs != 29 || i.rt != 29 || i.simm >= 0) continue;
            // A prologue straight after a return starts a function even inside
            // a traced one: that trace ran on past its return (a jump to code
            // further on), and the functions after it would be lost in it.
            if (is_covered(a)) {
                if ((a >= exe_.t_addr + 8 && exe_.word_at(a - 8) == kJrRa) || (!exe_.pc0 && first_opening(a) && plausible(a))) {
                    add(a);
                    found = true;
                }
                continue;
            }
            // Right after data that isn't code (text, tables), the code must
            // also hold up on its own. A code file has no start to go by, and
            // the data in front of its code can look like anything.
            bool after_data = !exe_.pc0 || (a > exe_.t_addr && decode(exe_.word_at(a - 4), a - 4).op == Op::INVALID);
            if (at_boundary(a) || (after_data && plausible(a))) {
                add(a);
                found = true;
            }
        }
        if (found) return true;
        for (uint32_t a = exe_.t_addr; exe_.contains(a); a += 4) {
            uint32_t v = exe_.word_at(a);
            if (v % 4 != 0 || !exe_.contains(v) || starts_.count(v) || is_covered(v)) continue;
            if (!at_boundary(v) || !plausible(v)) continue;
            add(v);
            found = true;
        }
        if (found) return true;
        // Last, uncovered code straight after another function's return:
        // callbacks the game registers at run time (no call, no pointer).
        for (uint32_t a = exe_.t_addr + 8; exe_.contains(a); a += 4) {
            if (starts_.count(a) || exe_.word_at(a) == 0) continue;
            if (is_covered(a) && !in_plain_gap(a)) continue;
            if (exe_.word_at(a - 8) != kJrRa || !plausible(a)) continue;
            add(a);
            found = true;
        }
        return found;
    }

    const PsxExe& exe_;
    std::set<uint32_t> starts_;
    std::set<uint32_t> resumes_;  // setjmp resume points (see scan_resumes)
    std::vector<uint32_t> pending_;
    std::map<uint32_t, uint32_t> ends_;
    std::map<uint32_t, std::set<uint32_t>> followed_;  // jumps ahead each trace went along with
    std::vector<bool> covered_;  // one flag per text word: inside a traced function
    std::vector<bool> reached_;  // one flag per text word: run over by a trace
    std::set<uint32_t> switches_;  // starts whose trace jumps through a register
};

}  // namespace

bool starts_function(const PsxExe& exe, uint32_t addr, bool after_end) { return Discovery(exe).could_start(addr, after_end); }

std::vector<Function> discover_functions(const PsxExe& exe, const std::vector<uint32_t>& extra_entries) {
    Discovery d(exe);
    d.add(exe.pc0);
    for (uint32_t e : extra_entries) d.add(e);
    d.run();
    return d.result();
}
