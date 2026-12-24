// Writes a program that links a small code module into memory itself, twice,
// next to the module's file: make_module_program <folder>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "../programs/asm.h"
#include "exe_builder.h"

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

namespace {

void write(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
void word(Bytes& b, uint32_t v) {
    for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k)));
}
void half(Bytes& b, int v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void text(Bytes& b, std::string s) {
    s.resize(s.size() / 4 * 4 + 4, '\0');
    b.insert(b.end(), s.begin(), s.end());
}

enum : uint32_t { kWord, kHigh, kLow, kJump };
struct Place {
    uint32_t at, how, whole;
    bool outside;
};

struct Module {
    std::vector<uint32_t> code;
    std::vector<Place> places;
};

constexpr uint32_t kPointed = 0x58, kSame = 0x64;  // two functions with the same code

// start: calls its own function, one outside, and one through a pointer.
Module module() {
    Module m;
    Asm a(0);
    const auto moved = [&](uint32_t how, uint32_t whole = 0, bool outside = false) { m.places.push_back({a.here(), how, whole, outside}); };
    constexpr uint32_t kData = kSame + 12, kPointer = kData + 4, kMore = kData + 8;
    a.addiu(SP, SP, -24);
    a.sw(RA, 16, SP);
    moved(kHigh, kMore), a.lui(T2, 0);
    moved(kLow), a.addiu(T2, T2, kMore);
    moved(kHigh, kData), a.lui(A0, 0);
    moved(kJump), a.jal("next");
    moved(kLow), a.addiu(A0, A0, kData);
    moved(kJump, 0, true), a.jal_abs(0);
    a.nop();
    moved(kHigh, kPointer), a.lui(T1, 0);
    moved(kLow), a.lw(T1, kPointer, T1);
    a.nop();
    a.jalr(T1);
    a.nop();
    a.lw(T2, 0, T2);
    a.lw(RA, 16, SP);
    a.addu(V0, V0, T2);
    a.jr(RA);
    a.addiu(SP, SP, 24);
    a.label("next");
    a.lw(V0, 0, A0);
    a.jr(RA);
    a.addiu(V0, V0, 1);
    a.label("pointed");
    a.addiu(V0, V0, 60);
    a.jr(RA);
    a.addiu(V0, V0, 40);
    a.label("same");
    a.addiu(V0, V0, 60);
    a.jr(RA);
    a.addiu(V0, V0, 40);
    if (a.here() != kData) std::fprintf(stderr, "the data is at %X\n", a.here());
    a.word(41);
    moved(kWord), a.address_of("pointed");
    a.word(1000);
    moved(kWord), a.address_of("same");
    m.code = a.finish();
    return m;
}

// As the game's own linker leaves it.
std::vector<uint32_t> linked(const Module& m, uint32_t base, uint32_t outside) {
    std::vector<uint32_t> code = m.code;
    for (const Place& p : m.places) {
        uint32_t& w = code[p.at / 4];
        const uint32_t add = p.outside ? outside : base;
        if (p.how == kWord) w += add;
        else if (p.how == kHigh) w = (w & 0xFFFF0000u) | (p.whole + add + 0x8000u) >> 16;
        else if (p.how == kLow) w = (w & 0xFFFF0000u) | ((w + add) & 0xFFFFu);
        else w = (w & 0xFC000000u) | ((((w & 0x03FFFFFFu) << 2) + add) >> 2 & 0x03FFFFFFu);
    }
    return code;
}

Bytes file(const Module& m, const std::string& name) {
    Bytes b(20), own;
    const auto set = [&](size_t i) {
        for (int k = 0; k < 4; ++k) b[i * 4 + size_t(k)] = uint8_t(b.size() >> (8 * k));
    };
    set(0);
    for (uint32_t w : m.code) word(b, w);
    set(1);
    for (int outside = 0; outside < 2; ++outside) {
        uint32_t n = 0;
        for (const Place& p : m.places) n += p.outside == bool(outside);
        if (outside) {
            set(3);
            word(b, 1), text(b, "Double"), word(b, n);
        }
        for (const Place& p : m.places)
            if (p.outside == bool(outside)) {
                word(b, p.at | p.how);
                if (p.how == kHigh) word(b, p.whole);
            }
        if (!outside) {
            word(b, 0xFFFFFFFFu);
            set(2);
            word(b, 1), word(b, 12), word(b, 0), text(b, "PartStart");
        }
    }
    set(4);
    for (char c : name + "*") b.push_back(uint8_t(c));
    while (b.size() % 4) b.push_back(0);
    return b;
}

void node(Bytes& b, const std::string& name, int nodes, int values) {
    Bytes n;
    text(n, name);
    b.push_back(uint8_t(n.size())), b.push_back(uint8_t(nodes)), half(b, values);
    b.insert(b.end(), n.begin(), n.end());
}
void value(Bytes& b, const std::string& name, const Bytes& v) {
    Bytes n;
    text(n, name);
    b.push_back(uint8_t(n.size())), b.push_back(3), half(b, 0xFFFF);
    word(b, uint32_t(v.size())), word(b, 0);
    b.insert(b.end(), n.begin(), n.end());
    b.insert(b.end(), v.begin(), v.end());
    while (b.size() % 4) b.push_back(0);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path dir = argv[1];
    const Module m = module();
    constexpr uint32_t kOne = 0x80100000u, kTwo = 0x8012B458u, kThree = kTwo - (kSame - kPointed), kList = 0x80140000u, kWhere = 0x80140100u, kCount = 0x80140104u;

    // Each call returns the number of failures so far in s7.
    Asm a(0x80010000u);
    int checks = 0;
    const auto expect = [&](Reg r, uint32_t v) {
        const std::string ok = "ok" + std::to_string(checks++);
        a.li(T9, v), a.beq(r, T9, ok), a.nop(), a.addiu(S7, S7, 1), a.label(ok);
    };
    const auto copy = [&](const std::string& from, uint32_t to) {
        a.la(A0, from), a.li(A1, to), a.jal("copy"), a.nop();
    };
    const auto start = [&](uint32_t base) {
        a.li(T0, base), a.jalr(T0), a.nop();
        expect(V0, (41 + 1) * 2 + 100 + 1000);
    };
    const auto link = [&](const std::string& name, uint32_t base, const std::string& as) {
        a.la(A3, name), a.jal("link"), a.nop();
        copy("raw", base);
        a.li(A0, base), a.la(A1, as), a.jal("placed"), a.nop();
    };
    const auto waiting = [&](uint32_t one, uint32_t two) {
        a.li(T0, kList), a.li(T1, one), a.sw(T1, 0, T0), a.li(T1, two), a.sw(T1, 4, T0);
        a.li(T0, kWhere), a.li(T1, kList), a.sw(T1, 0, T0), a.addiu(T1, ZERO, 2), a.sw(T1, 4, T0);
    };
    const auto left = [&](uint32_t n, uint32_t first) {
        a.li(T0, kCount), a.lw(T1, 0, T0), a.nop();
        expect(T1, n);
        a.li(T0, kList), a.lw(T1, 0, T0), a.nop();
        expect(T1, first);
    };
    a.addiu(SP, SP, -32), a.sw(RA, 28, SP), a.move(S7, ZERO);
    link("part", kOne, "one");
    start(kOne);
    waiting(kOne, 0x80010000u);
    link("twin", kTwo, "two");  // the same code under another name lives beside it
    left(2, kOne);
    start(kTwo), start(kOne);
    link("part", kTwo, "two");   // the same name takes the first one's place
    left(1, 0x80010000u);
    start(kTwo);
    // The next level puts another module over it, and what is waiting there is
    // the new one's, even if the old one had the same code at that address.
    link("twin", kThree, "three");
    waiting(kThree + kSame, 0x80010000u);
    link("part", kOne, "one");
    left(2, kThree + kSame);
    start(kThree), start(kOne);
    a.move(V0, S7), a.lw(RA, 28, SP), a.jr(RA), a.addiu(SP, SP, 32);

    const uint32_t size = uint32_t(m.code.size());
    a.label("copy");
    a.addiu(T3, ZERO, int(size));
    a.label("copying");
    a.lw(T4, 0, A0), a.addiu(A0, A0, 4), a.sw(T4, 0, A1), a.addiu(T3, T3, -1), a.bne(T3, ZERO, "copying"), a.addiu(A1, A1, 4);
    a.jr(RA), a.nop();
    // Moves the module's addresses. It has only its data and stack to itself.
    a.label("placed");
    a.move(T5, RA), a.move(T6, A0), a.move(A0, A1), a.jal("copy"), a.move(A1, T6), a.jr(T5), a.nop();
    a.label("link");
    a.jr(RA), a.nop();
    // Nothing refers to this one but the module, and it follows a jump.
    a.j("copy"), a.nop();
    a.label("double");
    a.jr(RA), a.sll(V0, V0, 1);

    const auto data = [&](const std::string& name, const std::vector<uint32_t>& words) {
        a.label(name);
        for (uint32_t w : words) a.word(w);
    };
    data("raw", m.code);
    const uint32_t outside = a.addr_of("double");
    data("one", linked(m, kOne, outside));
    data("two", linked(m, kTwo, outside));
    data("three", linked(m, kThree, outside));
    Bytes main_file;
    word(main_file, 0xCCCC0067u);
    for (const char* name : {"part", "twin"}) {
        const Bytes b = file(m, name);
        while (a.here() % 4) a.nop();
        std::vector<uint32_t> words;
        for (size_t i = 0; i < b.size(); i += 4) words.push_back(uint32_t(b[i] | b[i + 1] << 8 | b[i + 2] << 16) | uint32_t(b[i + 3]) << 24);
        data(name, words);
    }
    node(main_file, "Root", 1, 2);
    value(main_file, "part.mod", file(m, "part")), value(main_file, "twin.mod", file(m, "twin"));
    node(main_file, "os", 0, 2);
    Bytes at, not_code;
    word(at, outside), word(not_code, a.addr_of("raw") + 4);
    value(main_file, "Double", at), value(main_file, "SomeData", not_code);

    ExeSpec spec;
    spec.words = a.finish();
    write(dir / "GAME.EXE", build_exe(spec));
    write(dir / "DATA" / "MAIN.MR", main_file);
    char numbers[200];
    std::snprintf(numbers, sizeof numbers, "placed = 0x%08X\nlink = 0x%08X\nwaiting = 0x%08X\nwaiting_count = 0x%08X\n", a.addr_of("placed"),
                  a.addr_of("link"), kWhere, kCount);
    std::ofstream(dir / "config.toml") << "[game]\nname = \"Modules\"\nextracted_dir = \".\"\nexecutable = \"GAME.EXE\"\n[output]\ndir = \"gen\"\n"
                                       << "[modules]\nfiles = \"DATA/*.MR\"\nnames = \"DATA/MAIN.MR:os\"\n" << numbers;
    return 0;
}
