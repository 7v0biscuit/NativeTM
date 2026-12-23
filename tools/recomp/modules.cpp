#include "modules.h"

#include <algorithm>
#include <cctype>

#include "mips.h"
#include "mr.h"

namespace {

// Nothing is there: what calls it goes through memory instead.
constexpr uint32_t kElsewhere = 0x9FFFFFF0u;

struct Reader {
    const std::vector<uint8_t>& b;
    bool ok = true;
    uint32_t word(size_t o) {
        if (o > b.size() || b.size() - o < 4) {
            ok = false;
            return 0;
        }
        return uint32_t(b[o] | b[o + 1] << 8 | b[o + 2] << 16) | uint32_t(b[o + 3]) << 24;
    }
};

void put(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (size_t i = 0; i < 4; ++i) b[o + i] = uint8_t(v >> (8 * i));
}

}  // namespace

uint32_t module_checksum(const std::vector<uint8_t>& bytes, size_t size) {
    uint32_t h = 2166136261u;
    Reader r{bytes};
    for (size_t i = 0; i + 4 <= size && i + 4 <= bytes.size(); i += 4) h = (h ^ r.word(i)) * 16777619u;
    return h;
}

// Five offsets: the code, the list of words to move with the module, what it
// offers others, what it needs from others (by name, and where), its own name.
bool parse_module(const std::string& name, const std::vector<uint8_t>& file, CodeModule& out, std::string& err) {
    out = CodeModule{};
    for (char c : name.substr(0, name.rfind('.'))) out.name += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
    const auto bad = [&] {
        err = name + " is not a code module";
        return false;
    };
    Reader r{file};
    uint32_t at[5];
    for (size_t i = 0; i < 5; ++i) at[i] = r.word(i * 4);
    if (!r.ok || at[0] < 20 || at[0] % 4 || at[1] % 4) return bad();
    for (size_t i = 1; i < 5; ++i)
        if (at[i] < at[i - 1] || at[i] > file.size()) return bad();
    std::vector<uint8_t>& text = out.code.text;
    text.assign(file.begin() + at[0], file.begin() + at[1]);
    if (text.size() < kModuleFirst) return bad();
    out.code.t_addr = kModuleBase;
    out.code.t_size = uint32_t(text.size());
    out.first = module_checksum(text, kModuleFirst);
    out.whole = module_checksum(text, text.size());

    // One entry of either list: the offset of a word, how it moves in the low
    // two bits, and for a high half the whole value it is half of.
    std::vector<uint32_t> targets;
    const auto entry = [&](size_t& o, bool outside) {
        const uint32_t e = r.word(o);
        o += 4;
        const Moves how = Moves(e & 3);
        const uint32_t where = e & ~3u;
        uint32_t whole = 0;
        if (how == Moves::high) whole = r.word(o), o += 4;
        if (!r.ok || where >= text.size() || text.size() - where < 4) return false;
        out.moved[kModuleBase + where] = {how, outside, whole + kModuleBase};
        Reader t{text};
        const uint32_t old = t.word(where);
        const uint32_t base = outside ? kElsewhere : kModuleBase;
        switch (how) {
            case Moves::word: put(text, where, old + base); break;
            case Moves::high: put(text, where, (old & 0xFFFF0000u) | ((whole + base + 0x8000u) >> 16)); break;
            case Moves::low: put(text, where, (old & 0xFFFF0000u) | ((old + base) & 0xFFFFu)); break;
            case Moves::jump: put(text, where, (old & 0xFC000000u) | ((((old & 0x03FFFFFFu) << 2) + base) >> 2 & 0x03FFFFFFu)); break;
        }
        if (!outside && how != Moves::low)
            targets.push_back(how == Moves::word ? old : how == Moves::high ? whole : (old & 0x03FFFFFFu) << 2);
        return true;
    };
    size_t o = at[1];
    while (o < at[2] && r.word(o) != 0xFFFFFFFFu)
        if (!entry(o, false)) return bad();
    const uint32_t offers = r.word(at[2]);
    if (!r.ok || offers > file.size() / 8) return bad();
    std::map<uint32_t, std::string> names;
    for (uint32_t i = 0; i < offers; ++i) {
        const uint32_t to = r.word(at[2] + 8 + size_t(i) * 8);
        targets.push_back(to);
        std::string& n = names[to];
        for (size_t c = size_t(at[2]) + r.word(at[2] + 4 + size_t(i) * 8); c < file.size() && file[c]; ++c) n += char(file[c]);
    }
    if (at[3] != at[4]) {
        o = at[3];
        const uint32_t needs = r.word(o);
        o += 4;
        if (needs > file.size() / 8) return bad();
        for (uint32_t i = 0; i < needs; ++i) {
            while (o < file.size() && file[o]) ++o;
            o = (o + 4) & ~size_t(3);
            const uint32_t places = r.word(o);
            o += 4;
            if (!r.ok || places > file.size() / 4) return bad();
            for (uint32_t k = 0; k < places; ++k)
                if (!entry(o, true)) return bad();
        }
    }
    if (!r.ok) return bad();

    // Data is pointed to as well: a function starts the module or comes right
    // after another one's return.
    Reader t{text};
    for (uint32_t target : targets) {
        if (target % 4 || target >= text.size()) continue;
        if (target == 0 || (target >= 8 && t.word(target - 8) == 0x03E00008u)) out.entries.push_back(kModuleBase + target);
    }
    std::sort(out.entries.begin(), out.entries.end());
    out.entries.erase(std::unique(out.entries.begin(), out.entries.end()), out.entries.end());
    if (out.entries.empty()) out.entries.push_back(kModuleBase);
    out.code.pc0 = out.entries.front();
    for (uint32_t e : out.entries) {
        const auto n = names.find(e - kModuleBase);
        if (n != names.end()) out.names[e] = n->second;
    }
    return true;
}

std::vector<CodeModule> find_modules(const std::vector<std::vector<uint8_t>>& files) {
    std::vector<CodeModule> out;
    const auto walk = [&](const auto& self, const nativetm::vehicles::MrNode& node) -> void {
        for (const auto& [name, value] : node.values) {
            if (name.size() < 5 || name.compare(name.size() - 4, 4, ".mod") != 0) continue;
            CodeModule m;
            std::string err;
            if (!parse_module(name, value, m, err)) continue;
            const auto same = [&](const CodeModule& o) { return o.whole == m.whole && o.code.text == m.code.text; };
            if (std::any_of(out.begin(), out.end(), same)) continue;
            // Another version under the same name.
            const std::string base = m.name;
            for (int k = 2; std::any_of(out.begin(), out.end(), [&](const CodeModule& o) { return o.name == m.name; }); ++k)
                m.name = base + "_" + std::to_string(k);
            out.push_back(std::move(m));
        }
        for (const auto& [name, child] : node.children) self(self, child);
    };
    for (const std::vector<uint8_t>& f : files) {
        nativetm::vehicles::MrNode root;
        if (nativetm::vehicles::read_mr(f, root)) walk(walk, root);
    }
    std::sort(out.begin(), out.end(), [](const CodeModule& a, const CodeModule& b) { return a.name < b.name; });
    return out;
}

std::map<uint32_t, std::string> listed_functions(const std::vector<uint8_t>& file, const std::string& group, const PsxExe& exe) {
    std::map<uint32_t, std::string> out;
    nativetm::vehicles::MrNode root;
    if (!nativetm::vehicles::read_mr(file, root)) return out;
    const auto node = root.children.find(group);
    if (node == root.children.end()) return out;
    for (const auto& [name, value] : node->second.values) {
        if (value.size() != 4) continue;
        const uint32_t a = Reader{value}.word(0);
        // Data is listed too: a function comes right after a jump.
        if (a % 4 || a < exe.t_addr + 8 || !exe.contains(a)) continue;
        const Insn before = decode(exe.word_at(a - 8), a - 8);
        if (before.op == Op::J || before.op == Op::JR) out[a] = name;
    }
    return out;
}
