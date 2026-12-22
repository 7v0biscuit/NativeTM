#include "mr.h"

#include <algorithm>

#include "inflate.h"
#include "vram.h"

namespace nativetm::vehicles {

namespace {
constexpr size_t kMaxUnpacked = 8u << 20;

class TreeReader {
public:
    explicit TreeReader(const std::vector<uint8_t>& file) : b_{file} {}

    // A node: how long its name is, how many nodes and values it has, the
    // name, then its values, then its nodes.
    bool node(size_t& o, MrNode& out, std::string& name, int depth) {
        if (depth > 32 || !b_.has(o, 4) || ++nodes_ > 20000) return false;
        const size_t len = b_.b[o], kids = b_.b[o + 1], values = b_.u16(o + 2);
        if (!text(o + 4, len, name)) return false;
        o += 4 + len;
        for (size_t i = 0; i < values; ++i) {
            // A value: name length, type, count, size here, size unpacked (0:
            // it isn't packed), name, contents.
            if (!b_.has(o, 12)) return false;
            const size_t name_len = b_.b[o], size = b_.u32(o + 4), full = b_.u32(o + 8);
            std::string key;
            if (!text(o + 12, name_len, key)) return false;
            o += 12 + name_len;
            if (!b_.has(o, size) || full > kMaxUnpacked) return false;
            std::vector<uint8_t>& v = out.values[key];
            v.clear();
            if (full == 0) {
                v.assign(b_.b.begin() + long(o), b_.b.begin() + long(o + size));
            } else {
                if (size < 6 || !Inflater(&b_.b[o + 2], size - 2, v).run() || v.size() != full) return false;
            }
            o += (size + 3) & ~size_t(3);
        }
        for (size_t i = 0; i < kids; ++i) {
            MrNode child;
            std::string key;
            if (!node(o, child, key, depth + 1)) return false;
            out.children[key] = std::move(child);
        }
        return true;
    }

private:
    bool text(size_t o, size_t len, std::string& out) const {
        if (!b_.has(o, len)) return false;
        const auto from = b_.b.begin() + long(o), to = from + long(len);
        out.assign(from, std::find(from, to, uint8_t(0)));
        return true;
    }
    Bytes b_;
    int nodes_ = 0;
};
}  // namespace

const std::vector<uint8_t>* MrNode::value(const std::string& name) const {
    const auto it = values.find(name);
    return it == values.end() ? nullptr : &it->second;
}

const MrNode* MrNode::child(const std::string& name) const {
    const auto it = children.find(name);
    return it == children.end() ? nullptr : &it->second;
}

bool read_mr(const std::vector<uint8_t>& file, MrNode& out) {
    out = MrNode{};
    if (Bytes{file}.u16(0) != 0x67) return false;
    size_t o = 4;
    std::string name;
    return TreeReader(file).node(o, out, name, 0);
}

bool read_mr_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err) {
    out = Vehicle{};
    MrNode root;
    const MrNode* display = read_mr(file, root) ? root.child("display") : nullptr;
    const MrNode* model = display ? display->child("resolution") : nullptr;
    const MrNode* near = model ? model->child("r0") : nullptr;  // r1 and r2 are for further away
    const MrNode* groups = near ? near->child("Groups") : nullptr;
    const std::vector<uint8_t>* face_list = model ? model->value("FaceList") : nullptr;
    const std::vector<uint8_t>* corner_list = model ? model->value("VertexList") : nullptr;
    if (!groups || !face_list || !corner_list) {
        err = "this isn't a Twisted Metal 4 car file";
        return false;
    }
    VideoMemory vram;
    if (const std::vector<uint8_t>* image = display->value("car.bit")) {
        const Bytes b{*image};
        const int w = b.u16(4), h = b.u16(6);
        if (w <= 1024 && h <= 512 && b.has(8, size_t(w) * size_t(h) * 2)) {
            std::vector<uint16_t> pixels(size_t(w) * size_t(h));
            for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = b.u16(8 + i * 2);
            vram.put(b.u16(0), b.u16(2), w, h, pixels);
        }
    }
    const Bytes f{*face_list}, c{*corner_list};
    for (const auto& [name, value] : groups->values) {
        if (name == "gone") continue;  // the hole a lost part leaves
        // First face and how many, corners, normals; the same once damaged; its
        // middle on the car, and whether its corners are about it.
        const Bytes g{value};
        const size_t face = g.u16(0), count = g.u16(2), corner = g.u16(4), used = g.u16(6);
        if (!c.has(corner * 8, used * 8) || !f.has(face * 24, count * 24)) {
            err = "the car file is damaged";
            return false;
        }
        Part part;
        for (size_t i = 0; i < used; ++i) {
            const size_t at = (corner + i) * 8;  // y is down, z along the car
            part.vertices.push_back({float(c.s16(at)), float(c.s16(at + 4)), -float(c.s16(at + 2))});
        }
        for (size_t i = 0; i < count; ++i) {
            const size_t at = (face + i) * 24;
            const uint8_t command = f.b[at];
            if ((command & 0x74) != 0x24) continue;
            Face out_face;
            out_face.corners = command & 8 ? 4 : 3;
            bool ok = true;
            for (size_t k = 0; k < size_t(out_face.corners); ++k) {
                static constexpr size_t uv[4] = {4, 8, 12, 14};
                out_face.uv[k] = {float(f.b[at + uv[k]]), float(f.b[at + uv[k] + 1])};
                out_face.vertex[k] = f.b[at + 16 + k];
                out_face.colour[k] = {128, 128, 128};
                ok = ok && out_face.vertex[k] < used;
            }
            if (!ok) continue;
            out_face.lit = true;
            out_face.one_sided = f.b[at + 1] != 1;
            out_face.texture = vram.texture(f.u16(at + 6), f.u16(at + 10), 0, out);
            part.faces.push_back(out_face);
        }
        part.wheel = name.find("wheel") != std::string::npos && name.find("wheelwell") == std::string::npos;
        if (g.has(24, 8) && value[30] == 1) part.place.t = {float(g.s16(24)), float(g.s16(28)), -float(g.s16(26))};
        // The dark inside of a wheel arch shares its panel's place; put it behind.
        if (name.find("wheelwell") != std::string::npos)
            for (Vec3& v : part.vertices) v.x *= 0.9f;
        if (!part.faces.empty()) out.parts.push_back(std::move(part));
    }
    if (out.parts.empty()) {
        err = "the car has no shapes in it";
        return false;
    }
    out.measure();
    return true;
}

}  // namespace nativetm::vehicles
