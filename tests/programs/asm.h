// A tiny MIPS assembler for building test programs, with labels.
#pragma once
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

enum Reg : uint32_t {
    ZERO = 0, AT, V0, V1, A0, A1, A2, A3,
    T0, T1, T2, T3, T4, T5, T6, T7,
    S0, S1, S2, S3, S4, S5, S6, S7,
    T8, T9, K0, K1, GP, SP, FP, RA,
};

class Asm {
public:
    explicit Asm(uint32_t base) : base_(base) {}

    uint32_t here() const { return base_ + static_cast<uint32_t>(words_.size()) * 4; }
    void label(const std::string& name) { labels_[name] = here(); }
    uint32_t addr_of(const std::string& name) const {
        auto it = labels_.find(name);
        if (it == labels_.end()) throw std::runtime_error("unknown label " + name);
        return it->second;
    }
    void word(uint32_t w) { words_.push_back(w); }
    // A data word holding the address of a label (for jump and pointer tables).
    void address_of(const std::string& name) { fix(name, Fix::Abs32); words_.push_back(0); }

    // R-type
    void sll(Reg d, Reg t, uint32_t sa) { r(0, t, d, sa, 0x00); }
    void srl(Reg d, Reg t, uint32_t sa) { r(0, t, d, sa, 0x02); }
    void sra(Reg d, Reg t, uint32_t sa) { r(0, t, d, sa, 0x03); }
    void sllv(Reg d, Reg t, Reg s) { r(s, t, d, 0, 0x04); }
    void srlv(Reg d, Reg t, Reg s) { r(s, t, d, 0, 0x06); }
    void srav(Reg d, Reg t, Reg s) { r(s, t, d, 0, 0x07); }
    void jr(Reg s) { r(s, 0, 0, 0, 0x08); }
    void jalr(Reg s, Reg d = RA) { r(s, 0, d, 0, 0x09); }
    void syscall() { word(0x0C); }
    void brk(uint32_t code) { word(0x0D | (code << 6)); }
    void mfhi(Reg d) { r(0, 0, d, 0, 0x10); }
    void mthi(Reg s) { r(s, 0, 0, 0, 0x11); }
    void mflo(Reg d) { r(0, 0, d, 0, 0x12); }
    void mtlo(Reg s) { r(s, 0, 0, 0, 0x13); }
    void mult(Reg s, Reg t) { r(s, t, 0, 0, 0x18); }
    void multu(Reg s, Reg t) { r(s, t, 0, 0, 0x19); }
    void div(Reg s, Reg t) { r(s, t, 0, 0, 0x1A); }
    void divu(Reg s, Reg t) { r(s, t, 0, 0, 0x1B); }
    void add(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x20); }
    void addu(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x21); }
    void sub(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x22); }
    void subu(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x23); }
    void and_(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x24); }
    void or_(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x25); }
    void xor_(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x26); }
    void nor(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x27); }
    void slt(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x2A); }
    void sltu(Reg d, Reg s, Reg t) { r(s, t, d, 0, 0x2B); }
    void nop() { word(0); }
    void move(Reg d, Reg s) { addu(d, s, ZERO); }

    // Branches (to labels)
    void bltz(Reg s, const std::string& l) { branch(0x01, s, 0x00, l); }
    void bgez(Reg s, const std::string& l) { branch(0x01, s, 0x01, l); }
    void bltzal(Reg s, const std::string& l) { branch(0x01, s, 0x10, l); }
    void bgezal(Reg s, const std::string& l) { branch(0x01, s, 0x11, l); }
    void beq(Reg s, Reg t, const std::string& l) { branch(0x04, s, t, l); }
    void bne(Reg s, Reg t, const std::string& l) { branch(0x05, s, t, l); }
    void blez(Reg s, const std::string& l) { branch(0x06, s, 0, l); }
    void bgtz(Reg s, const std::string& l) { branch(0x07, s, 0, l); }
    void b(const std::string& l) { beq(ZERO, ZERO, l); }

    // Jumps
    void j(const std::string& l) { fix(l, Fix::Jump); word(0x02u << 26); }
    void jal(const std::string& l) { fix(l, Fix::Jump); word(0x03u << 26); }
    void jal_abs(uint32_t target) { word(0x03u << 26 | ((target >> 2) & 0x03FFFFFF)); }

    // Immediates
    void addi(Reg t, Reg s, int32_t v) { i(0x08, s, t, static_cast<uint32_t>(v)); }
    void addiu(Reg t, Reg s, int32_t v) { i(0x09, s, t, static_cast<uint32_t>(v)); }
    void slti(Reg t, Reg s, int32_t v) { i(0x0A, s, t, static_cast<uint32_t>(v)); }
    void sltiu(Reg t, Reg s, int32_t v) { i(0x0B, s, t, static_cast<uint32_t>(v)); }
    void andi(Reg t, Reg s, uint32_t v) { i(0x0C, s, t, v); }
    void ori(Reg t, Reg s, uint32_t v) { i(0x0D, s, t, v); }
    void xori(Reg t, Reg s, uint32_t v) { i(0x0E, s, t, v); }
    void lui(Reg t, uint32_t v) { i(0x0F, 0, t, v); }
    // Loads the full 32-bit constant v into t (lui + ori).
    void li(Reg t, uint32_t v) { lui(t, v >> 16); ori(t, t, v & 0xFFFF); }
    // Loads the address of a label into t (lui + ori).
    void la(Reg t, const std::string& l) {
        fix(l, Fix::Hi);
        lui(t, 0);
        fix(l, Fix::Lo);
        ori(t, t, 0);
    }

    // Memory
    void lb(Reg t, int32_t off, Reg s) { i(0x20, s, t, static_cast<uint32_t>(off)); }
    void lh(Reg t, int32_t off, Reg s) { i(0x21, s, t, static_cast<uint32_t>(off)); }
    void lwl(Reg t, int32_t off, Reg s) { i(0x22, s, t, static_cast<uint32_t>(off)); }
    void lw(Reg t, int32_t off, Reg s) { i(0x23, s, t, static_cast<uint32_t>(off)); }
    void lbu(Reg t, int32_t off, Reg s) { i(0x24, s, t, static_cast<uint32_t>(off)); }
    void lhu(Reg t, int32_t off, Reg s) { i(0x25, s, t, static_cast<uint32_t>(off)); }
    void lwr(Reg t, int32_t off, Reg s) { i(0x26, s, t, static_cast<uint32_t>(off)); }
    void sb(Reg t, int32_t off, Reg s) { i(0x28, s, t, static_cast<uint32_t>(off)); }
    void sh(Reg t, int32_t off, Reg s) { i(0x29, s, t, static_cast<uint32_t>(off)); }
    void swl(Reg t, int32_t off, Reg s) { i(0x2A, s, t, static_cast<uint32_t>(off)); }
    void sw(Reg t, int32_t off, Reg s) { i(0x2B, s, t, static_cast<uint32_t>(off)); }
    void swr(Reg t, int32_t off, Reg s) { i(0x2E, s, t, static_cast<uint32_t>(off)); }

    // Coprocessors
    void mfc0(Reg t, uint32_t c) { word(0x40000000 | t << 16 | c << 11); }
    void mtc0(Reg t, uint32_t c) { word(0x40800000 | t << 16 | c << 11); }
    void mfc2(Reg t, uint32_t c) { word(0x48000000 | t << 16 | c << 11); }
    void mtc2(Reg t, uint32_t c) { word(0x48800000 | t << 16 | c << 11); }
    void cfc2(Reg t, uint32_t c) { word(0x48400000 | t << 16 | c << 11); }
    void ctc2(Reg t, uint32_t c) { word(0x48C00000 | t << 16 | c << 11); }
    void lwc2(uint32_t c, int32_t off, Reg s) { i(0x32, s, c, static_cast<uint32_t>(off)); }
    void swc2(uint32_t c, int32_t off, Reg s) { i(0x3A, s, c, static_cast<uint32_t>(off)); }

    std::vector<uint32_t> finish() {
        for (auto& f : fixes_) {
            uint32_t target = addr_of(f.label);
            uint32_t& w = words_[f.index];
            uint32_t pc = base_ + static_cast<uint32_t>(f.index) * 4;
            switch (f.kind) {
                case Fix::Branch: w |= ((target - (pc + 4)) >> 2) & 0xFFFF; break;
                case Fix::Jump: w |= (target >> 2) & 0x03FFFFFF; break;
                case Fix::Hi: w |= target >> 16; break;
                case Fix::Lo: w |= target & 0xFFFF; break;
                case Fix::Abs32: w = target; break;
            }
        }
        fixes_.clear();
        return words_;
    }

private:
    enum class Fix { Branch, Jump, Hi, Lo, Abs32 };
    struct Fixup { size_t index; std::string label; Fix kind; };

    void r(uint32_t s, uint32_t t, uint32_t d, uint32_t sa, uint32_t f) {
        word(s << 21 | t << 16 | d << 11 | sa << 6 | f);
    }
    void i(uint32_t op, uint32_t s, uint32_t t, uint32_t imm) {
        word(op << 26 | s << 21 | t << 16 | (imm & 0xFFFF));
    }
    void branch(uint32_t op, uint32_t s, uint32_t t, const std::string& l) {
        fix(l, Fix::Branch);
        i(op, s, t, 0);
    }
    void fix(const std::string& l, Fix k) { fixes_.push_back({words_.size(), l, k}); }

    uint32_t base_;
    std::vector<uint32_t> words_;
    std::map<std::string, uint32_t> labels_;
    std::vector<Fixup> fixes_;
};
