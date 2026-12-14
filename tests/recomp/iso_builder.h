// Builds small ISO 9660 disc images in memory for tests.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

struct IsoEntry {
    std::string name;  // "SYSTEM.CNF" or "DATA/FILE.BIN"
    std::vector<uint8_t> data;
    bool form2 = false;  // stored as Mode 2 Form 2 sectors in raw images
};

class IsoBuilder {
public:
    void add(const std::string& name, std::vector<uint8_t> data, bool form2 = false) {
        entries_.push_back({name, std::move(data), form2});
    }

    // 2048-byte sectors (a plain .iso).
    std::vector<uint8_t> build_cooked() {
        layout();
        std::vector<uint8_t> out;
        for (auto& s : sectors_) out.insert(out.end(), s.begin(), s.end());
        return out;
    }

    // 2352-byte raw sectors, Mode 1 (data directly after the 16-byte header).
    std::vector<uint8_t> build_raw_mode1() {
        layout();
        std::vector<uint8_t> out;
        for (size_t lba = 0; lba < sectors_.size(); ++lba) {
            uint8_t raw[2352] = {};
            std::memset(raw + 1, 0xFF, 10);
            raw[15] = 1;
            std::memcpy(raw + 16, sectors_[lba].data(), 2048);
            out.insert(out.end(), raw, raw + 2352);
        }
        return out;
    }

    // 2352-byte raw sectors, Mode 2 (XA) like a PlayStation disc.
    std::vector<uint8_t> build_raw_mode2() {
        layout();
        std::vector<uint8_t> out;
        for (size_t lba = 0; lba < sectors_.size(); ++lba) {
            uint8_t raw[2352] = {};
            raw[0] = 0;
            std::memset(raw + 1, 0xFF, 10);
            raw[11] = 0;
            uint32_t abs = static_cast<uint32_t>(lba) + 150;
            raw[12] = bcd(abs / 75 / 60);
            raw[13] = bcd(abs / 75 % 60);
            raw[14] = bcd(abs % 75);
            raw[15] = 2;
            uint8_t submode = form2_[lba] ? 0x20 : 0x08;
            raw[18] = raw[22] = submode;
            std::memcpy(raw + 24, sectors_[lba].data(), 2048);
            if (form2_[lba]) raw[24 + 2048] = 0xF2;  // marks data beyond 2048 in form 2
            out.insert(out.end(), raw, raw + 2352);
        }
        return out;
    }

    uint32_t lba_of(const std::string& name) const {
        for (auto& p : placed_) if (p.name == name) return p.lba;
        return 0;
    }

private:
    struct Placed { std::string name; uint32_t lba; uint32_t size; };
    struct Dir { std::string path; std::vector<std::string> children; uint32_t lba = 0, size = 0; };

    static uint8_t bcd(uint32_t v) { return static_cast<uint8_t>((v / 10) << 4 | (v % 10)); }

    static void both32(uint8_t* p, uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            p[i] = (v >> (8 * i)) & 0xFF;
            p[7 - i] = (v >> (8 * i)) & 0xFF;
        }
    }

    static std::vector<uint8_t> record(const std::string& name, uint32_t lba, uint32_t size, bool dir) {
        size_t len = 33 + name.size();
        if (len & 1) ++len;
        std::vector<uint8_t> r(len, 0);
        r[0] = static_cast<uint8_t>(len);
        both32(&r[2], lba);
        both32(&r[10], size);
        r[25] = dir ? 2 : 0;
        r[28] = 1;
        r[31] = 1;
        r[32] = static_cast<uint8_t>(name.size());
        std::memcpy(&r[33], name.data(), name.size());
        return r;
    }

    static std::string parent_of(const std::string& p) {
        auto pos = p.rfind('/');
        return pos == std::string::npos ? "" : p.substr(0, pos);
    }

    Dir& dir(const std::string& path) {
        for (auto& d : dirs_) if (d.path == path) return d;
        dirs_.push_back({path, {}, 0, 0});
        if (!path.empty()) {
            std::string parent = parent_of(path);
            dir(parent);
            for (auto& d : dirs_) if (d.path == parent) d.children.push_back(path + "/");
        }
        for (auto& d : dirs_) if (d.path == path) return d;
        return dirs_.back();
    }

    std::vector<uint8_t> dir_bytes(const Dir& d) {
        std::vector<std::vector<uint8_t>> recs;
        Dir& parent = dir(parent_of(d.path));
        recs.push_back(record(std::string(1, '\0'), d.lba, d.size, true));
        recs.push_back(record(std::string(1, '\1'), parent.lba, parent.size, true));
        for (auto& c : d.children) {
            if (c.back() == '/') {
                Dir& sub = dir(c.substr(0, c.size() - 1));
                std::string leaf = sub.path.substr(sub.path.rfind('/') + 1);
                if (sub.path.find('/') == std::string::npos) leaf = sub.path;
                recs.push_back(record(leaf, sub.lba, sub.size, true));
            } else {
                for (auto& p : placed_) {
                    if (p.name != c) continue;
                    std::string leaf = c.substr(c.rfind('/') == std::string::npos ? 0 : c.rfind('/') + 1);
                    recs.push_back(record(leaf + ";1", p.lba, p.size, false));
                }
            }
        }
        std::vector<uint8_t> out;
        size_t used = 0;
        for (auto& r : recs) {
            if (used + r.size() > 2048) {  // records never cross a sector boundary
                out.resize(out.size() + (2048 - used), 0);
                used = 0;
            }
            out.insert(out.end(), r.begin(), r.end());
            used += r.size();
        }
        out.resize((out.size() + 2047) / 2048 * 2048, 0);
        return out;
    }

    void layout() {
        dirs_.clear();
        placed_.clear();
        dir("");
        for (auto& e : entries_) dir(parent_of(e.name)).children.push_back(e.name);
        // Size directories with placeholder file records (sizes do not depend on LBAs).
        for (auto& e : entries_) placed_.push_back({e.name, 0, 0});
        for (auto& d : dirs_) d.size = static_cast<uint32_t>(dir_bytes(d).size());
        placed_.clear();
        uint32_t lba = 18;
        for (auto& d : dirs_) {
            d.lba = lba;
            lba += d.size / 2048;
        }
        for (auto& e : entries_) {
            uint32_t size = static_cast<uint32_t>(e.data.size());
            placed_.push_back({e.name, lba, size});
            lba += (size + 2047) / 2048;
        }
        // Recompute sizes now that file records exist.
        for (auto& d : dirs_) d.size = static_cast<uint32_t>(dir_bytes(d).size());
        sectors_.assign(lba, std::vector<uint8_t>(2048, 0));
        form2_.assign(lba, false);
        auto& pvd = sectors_[16];
        pvd[0] = 1;
        std::memcpy(&pvd[1], "CD001", 5);
        pvd[6] = 1;
        auto root = record(std::string(1, '\0'), dirs_[0].lba, dirs_[0].size, true);
        std::memcpy(&pvd[156], root.data(), 34);
        auto& term = sectors_[17];
        term[0] = 255;
        std::memcpy(&term[1], "CD001", 5);
        term[6] = 1;
        for (auto& d : dirs_) {
            auto bytes = dir_bytes(d);
            for (size_t i = 0; i < bytes.size() / 2048; ++i)
                std::memcpy(sectors_[d.lba + i].data(), &bytes[i * 2048], 2048);
        }
        for (size_t i = 0; i < entries_.size(); ++i) {
            auto& e = entries_[i];
            uint32_t at = placed_[i].lba;
            for (size_t off = 0; off < e.data.size(); off += 2048) {
                size_t n = std::min<size_t>(2048, e.data.size() - off);
                std::memcpy(sectors_[at + off / 2048].data(), &e.data[off], n);
                form2_[at + off / 2048] = e.form2;
            }
        }
    }

    std::vector<IsoEntry> entries_;
    std::vector<Dir> dirs_;
    std::vector<Placed> placed_;
    std::vector<std::vector<uint8_t>> sectors_;
    std::vector<bool> form2_;
};
