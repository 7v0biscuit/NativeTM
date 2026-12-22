#include "update.h"
#include "inflate.h"

#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <system_error>

namespace fs = std::filesystem;

namespace nativetm::launcher::update {

// ---- versions --------------------------------------------------------------

bool parse_version(const std::string& tag, std::vector<int>& parts) {
    parts.clear();
    size_t i = (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) ? 1 : 0;
    if (i >= tag.size()) return false;
    while (true) {
        if (i >= tag.size() || !std::isdigit(static_cast<unsigned char>(tag[i]))) return false;
        long v = 0;
        while (i < tag.size() && std::isdigit(static_cast<unsigned char>(tag[i]))) {
            v = v * 10 + (tag[i] - '0');
            if (v > 1000000) return false;
            ++i;
        }
        parts.push_back(int(v));
        if (i == tag.size()) return true;
        if (tag[i] != '.') return false;
        ++i;
    }
}

int compare_versions(const std::string& a, const std::string& b) {
    std::vector<int> x, y;
    parse_version(a, x);
    parse_version(b, y);
    for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
        const int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

// ---- a small JSON reader, enough for GitHub's release list ----------------

namespace {

struct Json {
    enum Kind { null, boolean, number, string, array, object } kind = null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;

    const Json* get(const char* key) const {
        for (const auto& f : fields)
            if (f.first == key) return &f.second;
        return nullptr;
    }
    std::string str(const char* key) const {
        const Json* j = get(key);
        return j && j->kind == string ? j->s : std::string();
    }
    bool flag(const char* key) const {
        const Json* j = get(key);
        return j && j->kind == boolean && j->b;
    }
};

class JsonReader {
public:
    explicit JsonReader(const std::string& text) : t_(text) {}
    bool read(Json& out) {
        if (!value(out, 0)) return false;
        space();
        return i_ == t_.size();
    }

private:
    void space() {
        while (i_ < t_.size() && std::isspace(static_cast<unsigned char>(t_[i_]))) ++i_;
    }
    bool literal(const char* word) {
        const size_t n = std::strlen(word);
        if (t_.compare(i_, n, word) != 0) return false;
        i_ += n;
        return true;
    }
    static void put_utf8(std::string& s, uint32_t c) {
        if (c < 0x80) {
            s += char(c);
        } else if (c < 0x800) {
            s += char(0xC0 | (c >> 6));
            s += char(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            s += char(0xE0 | (c >> 12));
            s += char(0x80 | ((c >> 6) & 0x3F));
            s += char(0x80 | (c & 0x3F));
        } else {
            s += char(0xF0 | (c >> 18));
            s += char(0x80 | ((c >> 12) & 0x3F));
            s += char(0x80 | ((c >> 6) & 0x3F));
            s += char(0x80 | (c & 0x3F));
        }
    }
    bool hex4(uint32_t& v) {
        if (i_ + 4 > t_.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = t_[i_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
            else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool text(std::string& out) {
        if (i_ >= t_.size() || t_[i_] != '"') return false;
        ++i_;
        while (i_ < t_.size()) {
            const char c = t_[i_++];
            if (c == '"') return true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= t_.size()) return false;
            const char e = t_[i_++];
            switch (e) {
            case '"': case '\\': case '/': out += e; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t c1;
                if (!hex4(c1)) return false;
                if (c1 >= 0xD800 && c1 < 0xDC00 && t_.compare(i_, 2, "\\u") == 0) {
                    i_ += 2;
                    uint32_t c2;
                    if (!hex4(c2)) return false;
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                }
                put_utf8(out, c1);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool value(Json& out, int depth) {
        if (depth > 64) return false;
        space();
        if (i_ >= t_.size()) return false;
        const char c = t_[i_];
        if (c == '{') {
            out.kind = Json::object;
            ++i_;
            space();
            if (i_ < t_.size() && t_[i_] == '}') return ++i_, true;
            while (true) {
                space();
                std::string key;
                if (!text(key)) return false;
                space();
                if (i_ >= t_.size() || t_[i_] != ':') return false;
                ++i_;
                Json v;
                if (!value(v, depth + 1)) return false;
                out.fields.emplace_back(std::move(key), std::move(v));
                space();
                if (i_ >= t_.size()) return false;
                if (t_[i_] == ',') { ++i_; continue; }
                if (t_[i_] == '}') return ++i_, true;
                return false;
            }
        }
        if (c == '[') {
            out.kind = Json::array;
            ++i_;
            space();
            if (i_ < t_.size() && t_[i_] == ']') return ++i_, true;
            while (true) {
                Json v;
                if (!value(v, depth + 1)) return false;
                out.items.push_back(std::move(v));
                space();
                if (i_ >= t_.size()) return false;
                if (t_[i_] == ',') { ++i_; continue; }
                if (t_[i_] == ']') return ++i_, true;
                return false;
            }
        }
        if (c == '"') {
            out.kind = Json::string;
            return text(out.s);
        }
        if (literal("true")) { out.kind = Json::boolean; out.b = true; return true; }
        if (literal("false")) { out.kind = Json::boolean; return true; }
        if (literal("null")) { out.kind = Json::null; return true; }
        const size_t start = i_;
        while (i_ < t_.size() && std::strchr("+-0123456789.eE", t_[i_])) ++i_;
        if (i_ == start) return false;
        out.kind = Json::number;
        out.n = std::strtod(t_.substr(start, i_ - start).c_str(), nullptr);
        return true;
    }

    const std::string& t_;
    size_t i_ = 0;
};

}  // namespace

bool find_update(const std::string& releases_json, const std::string& current, const std::string& platform,
                 Release& out, std::string& err) {
    Json list;
    if (!JsonReader(releases_json).read(list)) {
        err = "GitHub's release list could not be read";
        return false;
    }
    if (list.kind != Json::array) {
        const std::string message = list.kind == Json::object ? list.str("message") : std::string();
        err = message.empty() ? "GitHub did not send a release list" : "GitHub said: " + message;
        return false;
    }
    std::vector<int> mine;
    if (!parse_version(current, mine)) return false;  // a development build
    const Release* best = nullptr;
    Release found;
    for (const Json& r : list.items) {
        if (r.kind != Json::object || r.flag("draft")) continue;
        const std::string tag = r.str("tag_name");
        std::vector<int> parts;
        if (!parse_version(tag, parts) || compare_versions(tag, current) <= 0) continue;
        if (best && compare_versions(tag, best->tag) <= 0) continue;
        const std::string want = "NativeTM-" + tag + "-" + platform + ".zip";
        const Json* assets = r.get("assets");
        if (!assets || assets->kind != Json::array) continue;
        for (const Json& a : assets->items) {
            if (a.kind != Json::object || a.str("name") != want) continue;
            Release rel;
            rel.tag = tag;
            rel.name = r.str("name");
            rel.asset_name = want;
            rel.asset_url = a.str("browser_download_url");
            if (const Json* size = a.get("size"); size && size->kind == Json::number) rel.size = (long long)size->n;
            const std::string digest = a.str("digest");
            if (digest.rfind("sha256:", 0) == 0) rel.sha256 = digest.substr(7);
            if (rel.asset_url.empty()) break;
            found = rel;
            best = &found;
            break;
        }
    }
    if (!best) return false;
    out = found;
    return true;
}

// ---- SHA-256 ---------------------------------------------------------------

namespace {

constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void sha256_block(uint32_t h[8], const uint8_t* p) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
        w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
        const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const uint32_t ch = (e & f) ^ (~e & g);
        const uint32_t t1 = hh + s1 + ch + kK[i] + w[i];
        const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t t2 = s0 + maj;
        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

}  // namespace

std::string sha256_hex(const uint8_t* data, size_t size) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    size_t i = 0;
    for (; i + 64 <= size; i += 64) sha256_block(h, data + i);
    uint8_t tail[128] = {};
    const size_t rest = size - i;
    if (rest) std::memcpy(tail, data + i, rest);
    tail[rest] = 0x80;
    const size_t blocks = rest + 9 > 64 ? 2 : 1;
    const uint64_t bits = uint64_t(size) * 8;
    for (int k = 0; k < 8; ++k) tail[blocks * 64 - 1 - k] = uint8_t(bits >> (8 * k));
    for (size_t b = 0; b < blocks; ++b) sha256_block(h, tail + 64 * b);
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (uint32_t v : h)
        for (int k = 28; k >= 0; k -= 4) out += digits[(v >> k) & 15];
    return out;
}

// ---- inflate (RFC 1951) ----------------------------------------------------

namespace {


uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// A name from a zip, as a path inside the target folder, or false if it
// could leave it (absolute, a drive letter, or "..").
bool safe_relative(const std::string& name, fs::path& out) {
    if (name.empty() || name[0] == '/' || name[0] == '\\' || name.find(':') != std::string::npos) return false;
    out.clear();
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find_first_of("/\\", start);
        if (end == std::string::npos) end = name.size();
        const std::string part = name.substr(start, end - start);
        if (part == "..") return false;
        if (!part.empty() && part != ".") out /= part;
        start = end + 1;
    }
    return !out.empty();
}

}  // namespace

bool unzip(const std::vector<uint8_t>& zip, const fs::path& dir, std::string& err) {
    const uint8_t* z = zip.data();
    const size_t n = zip.size();
    // The end-of-central-directory record is within the last 64 KiB + 22 bytes.
    size_t eocd = std::string::npos;
    for (size_t i = n >= 22 ? n - 22 : 0; n >= 22; --i) {
        if (rd32(z + i) == 0x06054b50u) {
            eocd = i;
            break;
        }
        if (i == 0 || n - i > 65557) break;
    }
    if (eocd == std::string::npos) {
        err = "The download is not a complete zip file";
        return false;
    }
    const size_t entries = rd16(z + eocd + 10);
    size_t at = rd32(z + eocd + 16);
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (size_t e = 0; e < entries; ++e) {
        if (at + 46 > n || rd32(z + at) != 0x02014b50u) {
            err = "The zip's file list is damaged";
            return false;
        }
        const uint16_t method = rd16(z + at + 10);
        const uint32_t crc = rd32(z + at + 16);
        const uint32_t csize = rd32(z + at + 20), usize = rd32(z + at + 24);
        const uint16_t name_len = rd16(z + at + 28), extra_len = rd16(z + at + 30), comment_len = rd16(z + at + 32);
        const uint8_t made_by = z[at + 5];
        const uint32_t attrs = rd32(z + at + 38);
        const size_t local = rd32(z + at + 42);
        if (at + 46 + name_len > n) {
            err = "The zip's file list is damaged";
            return false;
        }
        const std::string name(reinterpret_cast<const char*>(z + at + 46), name_len);
        at += 46 + size_t(name_len) + extra_len + comment_len;

        fs::path rel;
        if (!safe_relative(name, rel)) {
            err = "The zip has a file that would land outside its folder: " + name;
            return false;
        }
        const fs::path target = dir / rel;
        if (name.back() == '/' || name.back() == '\\') {
            fs::create_directories(target, ec);
            continue;
        }
        if (local + 30 > n || rd32(z + local) != 0x04034b50u) {
            err = "The zip is damaged at " + name;
            return false;
        }
        const size_t data = local + 30 + rd16(z + local + 26) + rd16(z + local + 28);
        if (data + csize > n) {
            err = "The zip is cut short at " + name;
            return false;
        }
        std::vector<uint8_t> out;
        out.reserve(usize);
        if (method == 0) {
            out.assign(z + data, z + data + csize);
        } else if (method == 8) {
            if (!Inflater(z + data, csize, out).run()) {
                err = "The zip is damaged at " + name;
                return false;
            }
        } else {
            err = "The zip uses a kind of compression NativeTM can't unpack: " + name;
            return false;
        }
        if (out.size() != usize || crc32(out.data(), out.size()) != crc) {
            err = "The zip is damaged at " + name;
            return false;
        }
        fs::create_directories(target.parent_path(), ec);
        {
            std::ofstream f(target, std::ios::binary | std::ios::trunc);
            if (!f || !f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()))) {
                err = "Could not write " + target.string();
                return false;
            }
        }
#ifndef _WIN32
        // Unix permissions sit in the top half of the attributes for zips made
        // on Unix (made_by system 3).
        if (made_by == 3 && ((attrs >> 16) & 0100)) {
            fs::permissions(target, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                            fs::perm_options::add, ec);
        }
#else
        (void)made_by;
        (void)attrs;
#endif
    }
    return true;
}

bool package_root(const fs::path& unzipped, fs::path& root) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(unzipped, ec)) {
        if (!entry.is_directory()) continue;
        const std::string name = entry.path().filename().string();
        if (name.rfind("NativeTM-", 0) != 0) continue;
        root = entry.path();
        return true;
    }
    return false;
}

bool install_files(const fs::path& from, const fs::path& to, std::string& err) {
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        const fs::path rel = fs::relative(it->path(), from, ec);
        if (ec) break;
        const fs::path target = to / rel;
        fs::create_directories(target.parent_path(), ec);
        if (fs::exists(target)) {
            fs::path old = target;
            old += ".old";
            std::error_code gone;
            fs::remove(old, gone);
            fs::rename(target, old, ec);
            if (ec) {
                err = "Could not move " + target.string() + " aside: " + ec.message();
                return false;
            }
        }
        fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            err = "Could not copy " + target.string() + ": " + ec.message();
            return false;
        }
    }
    if (ec) {
        err = "Could not read the new files: " + ec.message();
        return false;
    }
    return true;
}

bool remove_leftovers(const fs::path& dir) {
    std::error_code ec;
    std::vector<fs::path> old;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_regular_file() && it->path().extension() == ".old") old.push_back(it->path());
    }
    bool all = !ec;
    for (const auto& p : old) {
        std::error_code gone;
        fs::remove(p, gone);
        if (gone) all = false;
    }
    return all;
}

}  // namespace nativetm::launcher::update
